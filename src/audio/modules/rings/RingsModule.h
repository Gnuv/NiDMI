#pragma once
/* RINGS (MESURES §384) — the resonator of Mutable Instruments (Émilie Gillet, 2015, MIT: mi/LICENSE),
 * as an INSTRUMENT module of the card (Module.h): ONE voice whose note strums the resonator. Rings has
 * its own polyphony (1, 2 or 4 resonators: the "polyphony" parameter) and lets the previous notes ring
 * on while a new one is struck — so the card plays ONE voice of it per block (voices max 1): a note
 * steals the voice, Rings keeps the others ringing.
 *
 * The sources in mi/ are Rings' own (eurorack 08460a6, rings/dsp and rings/resources), the includes
 * flattened, the headers prefixed (rings_*.h: a local string.h would shadow the system one) and the .cc
 * named .inc (compiled -O3 by RingsSources.cpp, one unit), nothing else changed; stmlib is the firmware's own (src/stmlib, -DTEST: its portable C).
 *
 * Rings is written for 48 kHz and blocks of 24 samples (kMaxBlockSize). The block of the host is never
 * assumed (MODULES_PORTAGE §4 quater): compute() slices whatever it is given into 24-sample pieces. At
 * another rate (the AMYboard runs at 44.1 kHz) the note is moved by 12·log2(48000/rate) semitones, so
 * that it sounds in tune; its time constants (decays, reverb) stretch by the same ratio — said, not
 * corrected.
 *
 * The strum has no level (its pulse is fixed): the velocity goes where a player patches it on the hardware,
 * the BRIGHTNESS CV (§416) — « Vélocité → brillance », an attenuator: brightness − amount × (1 − velocity),
 * taken at the note (a CV sampled at the strum). A soft note is darker, its exciter low-passed lower; as on
 * the hardware the brightness is the Part's, the notes still ringing follow it. Gate 0 does nothing — a
 * resonator rings out by its damping. The state (the Part, ~110 KB, and its reverb's 64 KB) lives in the PSRAM create() is given. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"
#include "mi/rings_part.h"

struct RingsModule {
  static constexpr int BLOCK = (int)rings::kMaxBlockSize;
  enum { P_STRUCTURE, P_BRIGHTNESS, P_DAMPING, P_POSITION, P_MODEL, P_POLYPHONY, P_VELOCITY, P_FREQUENCY, P_COUNT };

  struct State {
    rings::Part part;
    uint16_t reverb[32768];
    rings::Patch patch;
    rings::PerformanceState perf;
    float p[P_COUNT];
    int32_t polyphony;             // what Part was given: set_polyphony() reconfigures every time
    float tune;                    // semitones: 12·log2(48000 / rate)
    float note;                    // the MIDI note it plays, tuned
    bool  strum;                   // a note arrived: strum at the next piece
    float velocity;                // the last note's, 0..1
    float in[BLOCK], out[BLOCK], aux[BLOCK];
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void apply(State* s) {
    s->patch.structure  = s->p[P_STRUCTURE];
    const float b = s->p[P_BRIGHTNESS] - s->p[P_VELOCITY] * (1.0f - s->velocity);
    s->patch.brightness = b < 0.0f ? 0.0f : (b > 1.0f ? 1.0f : b);
    s->patch.damping    = s->p[P_DAMPING];
    s->patch.position   = s->p[P_POSITION];
    int model = (int)lrintf(s->p[P_MODEL]);
    if (model < 0) model = 0;
    if (model > 5) model = 5;
    s->part.set_model(static_cast<rings::ResonatorModel>(model));
    const float v = s->p[P_POLYPHONY];
    const int32_t poly = v >= 3.5f ? 4 : (v >= 1.5f ? 2 : 1);
    if (poly != s->polyphony) { s->polyphony = poly; s->part.set_polyphony(poly); }
  }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->tune = 12.0f * log2f(48000.0f / (float)(sampleRate > 0 ? sampleRate : 48000));
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }

  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    memset(s->reverb, 0, sizeof s->reverb);
    memset(static_cast<void*>(&s->part), 0, sizeof s->part);   // its strings and resonators too: silence
    s->part.Init(s->reverb);
    s->polyphony = 1;                  // Part::Init's
    memset(&s->perf, 0, sizeof s->perf);
    s->perf.internal_exciter = true;   // an instrument: Rings excites itself
    s->perf.internal_strum = false;    // the strum is the note's
    s->perf.internal_note = false;
    s->perf.tonic = s->p[P_FREQUENCY];   // FREQUENCY, in semitones: Rings adds it to the note, on every string
    s->note = 60.0f + s->tune;
    s->strum = false;
    s->velocity = 1.0f;
    memset(s->in, 0, sizeof s->in);
    apply(s);
  }

  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    if (i >= P_COUNT) return;
    s->p[i] = v;
    apply(s);
  }

  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f || !(freq > 0.0f)) return;      // a resonator rings out by its damping
    s->note = 69.0f + 12.0f * log2f(freq / 440.0f) + s->tune;
    s->velocity = gain < 0.0f ? 0.0f : (gain > 1.0f ? 1.0f : gain);
    s->perf.tonic = s->p[P_FREQUENCY];   // a note starts at its pitch, never on the way to it
    apply(s);
    s->strum = true;
  }

  static void compute(void* h, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(h);
    for (int at = 0; at < frames; at += BLOCK) {
      const int n = frames - at < BLOCK ? frames - at : BLOCK;
      s->perf.tonic += 0.033f * (s->p[P_FREQUENCY] - s->perf.tonic);   // 15 ms: turned without a step
      s->perf.note = s->note;
      s->perf.strum = s->strum;
      s->strum = false;
      s->part.Process(s->perf, s->patch, s->in, s->out, s->aux, (size_t)n);
      for (int i = 0; i < n; i++) {
        out[0][at + i] = s->out[i];
        out[1][at + i] = s->aux[i];
      }
    }
  }
};
