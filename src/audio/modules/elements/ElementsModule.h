#pragma once
/* ELEMENTS (MESURES §386) — the modal voice of Mutable Instruments (Émilie Gillet, 2014, MIT: mi/LICENSE),
 * as an INSTRUMENT module of the card (Module.h): bow, blow and strike excite a resonator (modal, one
 * string, or strings), then Elements' own reverb ("space"). Elements is monophonic: ONE voice per block
 * (voices max 1), a note steals it; the GATE is held until the note-off (bow and blow sustain), the
 * velocity is Elements' "strength" (its pressure input). Its external inputs (blow, strike) are silent.
 *
 * The sources in mi/ are Elements' own (eurorack 08460a6, elements/dsp, dsp/fx and resources), the includes
 * flattened, the headers prefixed, the .cc named .inc (ElementsSources.cpp, one unit at -O3), the
 * debug pin's include removed, two set_resolution added (below). stmlib is the firmware's src/stmlib (-DTEST).
 *
 * Elements RUNS AT ITS OWN 32 kHz (§386, Gaël's choice): its tables, its decays, its reverb are computed
 * for that rate, and at the card's 44.1 kHz it cost 120 % of core 1 (its resonator: 52 modes, "runs with
 * 56 extremely tightly" on its own hardware). It renders 16-sample blocks at 32 kHz into a little FIFO;
 * compute() reads them at the host's rate, whatever its block (MODULES_PORTAGE §4 quater), through a
 * 4-point Hermite interpolation — 32 000/rate of an Elements sample per output sample: ×0.73 at 44.1 kHz.
 * Its output is band-limited to 16 kHz, as the hardware's.
 *
 * Even so, the modal resonator with Elements' 52 modes took 94 % of core 1: the guard cut it at the
 * first note. "resolution" sets its modes (8 to 52, 16 by default — Gaël, 02/12): fewer high partials
 * on low and middle notes (high notes already lose the modes above half the rate). Measured on the
 * AMYboard, a note held 3 s: 16 modes 70-72 % of core 1, nothing cut; at 32 and 24 the guard cuts low
 * notes (their partials fill every mode). Even at 16, Elements is alone on core 1. The one change to
 * Elements' sources: Part::set_resolution and Voice::set_resolution, to reach the resonator.
 * The hardware seeds its random details (modulation, reverb colour, exciter signature) with its serial
 * number: here a fixed seed, every card sounds alike. The state (~180 KB) lives in the PSRAM create()
 * is given.
 *
 * Its CLEAR is BACKGROUND work (§387, idle(), core 0): wiping and laying out those 180 KB took 10 to 20 ms
 * in the audio task — a late block at every STOP (the slot drained). clear() resets only what the audio
 * task owns (the note, the resampler) and stays silent (`clearPending`) until core 0 has wiped the Part:
 * while it is set the audio task touches nothing of it, not even a parameter (stored, applied after). */
#include <atomic>
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"
#include "mi/elements_part.h"

struct ElementsModule {
  static constexpr int BLOCK = (int)elements::kMaxBlockSize;
  enum { P_SHAPE, P_BOW, P_BOW_TIMBRE, P_BLOW, P_BLOW_META, P_BLOW_TIMBRE, P_STRIKE, P_STRIKE_META,
         P_STRIKE_TIMBRE, P_GEOMETRY, P_BRIGHTNESS, P_DAMPING, P_POSITION, P_SPACE, P_MODEL, P_RESOLUTION, P_COARSE, P_FINE, P_COUNT };

  struct State {
    elements::Part part;
    uint16_t reverb[32768];
    elements::PerformanceState perf;
    float p[P_COUNT];
    float note;                    // the MIDI note played
    float shift;                   // COARSE + FINE, in semitones about the note, glided (15 ms)
    float step;                    // Elements samples per host sample: 32000 / rate
    float frac;                    // where the host sample falls between hist[1] and hist[2]
    float hist[2][4];              // the last four Elements samples, per channel
    int   at;                      // the next unread sample of the block
    float silence[BLOCK], out[BLOCK], aux[BLOCK];
    std::atomic<bool> clearPending{false};   // cleared by the audio task: the background wipes the Part
    bool  stale;                              // the audio task's: parameters stored while it was set
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void apply(State* s) {
    elements::Patch* q = s->part.mutable_patch();
    q->exciter_envelope_shape = s->p[P_SHAPE];
    q->exciter_bow_level      = s->p[P_BOW];
    q->exciter_bow_timbre     = s->p[P_BOW_TIMBRE];
    q->exciter_blow_level     = s->p[P_BLOW];
    q->exciter_blow_meta      = s->p[P_BLOW_META];
    q->exciter_blow_timbre    = s->p[P_BLOW_TIMBRE];
    q->exciter_strike_level   = s->p[P_STRIKE];
    q->exciter_strike_meta    = s->p[P_STRIKE_META];
    q->exciter_strike_timbre  = s->p[P_STRIKE_TIMBRE];
    q->resonator_geometry     = s->p[P_GEOMETRY];
    q->resonator_brightness   = s->p[P_BRIGHTNESS];
    q->resonator_damping      = s->p[P_DAMPING];
    q->resonator_position     = s->p[P_POSITION];
    q->space                  = s->p[P_SPACE];
    int model = (int)lrintf(s->p[P_MODEL]);
    if (model < 0) model = 0;
    if (model > 2) model = 2;
    s->part.set_resonator_model(static_cast<elements::ResonatorModel>(model));
    int modes = (int)lrintf(s->p[P_RESOLUTION]);
    s->part.set_resolution((size_t)(modes < 8 ? 8 : (modes > 52 ? 52 : modes)));
  }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->step = elements::kSampleRate / (float)(sampleRate > 0 ? sampleRate : 32000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    resetIo(s);
    resetPart(s);
    return s;
  }

  // What the audio task owns, from silence: the note, the resampler.
  static void resetIo(State* s) {
    s->perf.gate = false;
    s->note = 69.0f;
    s->shift = s->p[P_COARSE] + s->p[P_FINE];
    s->perf.modulation = 0.0f;
    s->perf.strength = 0.5f;
    memset(s->silence, 0, sizeof s->silence);
    memset(s->hist, 0, sizeof s->hist);
    s->frac = 0.0f;
    s->at = BLOCK;                     // empty: the first sample renders a block
    s->stale = false;
  }

  // The Part and its reverb, from silence: the background's (or the writer's, at create).
  static void resetPart(State* s) {
    memset(s->reverb, 0, sizeof s->reverb);
    memset(static_cast<void*>(&s->part), 0, sizeof s->part);   // its voice and reverb too: silence
    s->part.Init(s->reverb);
    uint32_t seed[3] = { 0x4e69444du, 0x49656c65u, 0x6d656e74u };   // "NiDM", "Iele", "ment"
    s->part.Seed(seed, 3);
    apply(s);
  }

  // The audio task: its own state now, the Part by the background — silent until it is done.
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    resetIo(s);
    s->clearPending.store(true);
  }

  // THE BACKGROUND WORK (§387): only the wipe a clear() asked for.
  static void idle(void* h) {
    State* s = static_cast<State*>(h);
    if (!s->clearPending.load()) return;
    resetPart(s);
    s->clearPending.store(false);
  }


  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    if (i >= P_COUNT) return;
    s->p[i] = v;
    if (s->clearPending.load()) s->stale = true;   // the background is in the Part: applied after
    else apply(s);
  }

  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f) { s->perf.gate = false; return; }
    if (!(freq > 0.0f)) return;
    s->note = 69.0f + 12.0f * log2f(freq / 440.0f);
    s->shift = s->p[P_COARSE] + s->p[P_FINE];   // a note starts at its pitch, never on the way to it
    s->perf.strength = gain < 0.0f ? 0.0f : (gain > 1.0f ? 1.0f : gain);
    s->perf.gate = true;
  }

  // One more Elements sample into the history (a block rendered at 32 kHz when the last is read).
  static void push(State* s) {
    if (s->at >= BLOCK) {
      s->shift += 0.033f * (s->p[P_COARSE] + s->p[P_FINE] - s->shift);
      s->perf.note = s->note + s->shift;
      s->part.Process(s->perf, s->silence, s->silence, s->out, s->aux, (size_t)BLOCK);
      s->at = 0;
    }
    const float v[2] = { s->out[s->at], s->aux[s->at] };
    s->at++;
    for (int c = 0; c < 2; c++) {
      float* h = s->hist[c];
      h[0] = h[1]; h[1] = h[2]; h[2] = h[3]; h[3] = v[c];
    }
  }

  static inline float hermite(const float* h, float t) {   // between h[1] and h[2]
    const float c1 = 0.5f * (h[2] - h[0]);
    const float c2 = h[0] - 2.5f * h[1] + 2.0f * h[2] - 0.5f * h[3];
    const float c3 = 0.5f * (h[3] - h[0]) + 1.5f * (h[1] - h[2]);
    return ((c3 * t + c2) * t + c1) * t + h[1];
  }

  static void compute(void* h, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(h);
    if (s->clearPending.load()) {                  // the background wipes: silence
      for (int i = 0; i < frames; i++) out[0][i] = out[1][i] = 0.0f;
      return;
    }
    if (s->stale) { s->stale = false; apply(s); }
    for (int i = 0; i < frames; i++) {
      while (s->frac >= 1.0f) { push(s); s->frac -= 1.0f; }
      out[0][i] = hermite(s->hist[0], s->frac);
      out[1][i] = hermite(s->hist[1], s->frac);
      s->frac += s->step;
    }
  }
};
