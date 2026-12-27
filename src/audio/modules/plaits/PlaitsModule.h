#pragma once
/* PLAITS (MESURES §414) — the macro-oscillator of Mutable Instruments (Émilie Gillet, 2016, MIT: plaits/LICENSE), as
 * an INSTRUMENT module of the card (Module.h): ONE voice whose note triggers Plaits. An EXTERNAL only (module.json
 * "external": true, Gaël 04/12: « Plaits ne doit être qu'en external, pas ailleurs »): no firmware carries it, it is
 * built apart (scripts/externals/build.sh plaits) and loaded from storage when a composition names it. Its code and
 * tables run from PSRAM: all 24 engines, never the light image the firmware once carried (-DPLAITS_LEGER, gone with it).
 *
 * The sources in plaits/ are Plaits' own (eurorack 08460a6, plaits/dsp and plaits/resources), untouched, but for
 * user_data.h's printf (the -DTEST mocks call it without including it); stmlib is the firmware's (src/stmlib, -DTEST: its portable C).
 *
 * What the voice does, as the synth voice of the card did (§209-214):
 *   - monophonic, a note retriggers it (the card plays `voices` of them, 1 or 2 taking turns);
 *   - the TRIG input is the note's GATE, as a sequencer's (§416): high while the note is held. The LPG and the
 *     internal envelopes start on its rising edge and make the release; only the 6-op FM banks read it held
 *     (a DX7's envelope: its release at the note-off) — given one block, as before, they were all but silent;
 *   - no velocity by default (Plaits' LEVEL input is not patched): every note at the same level. The « Vélocité »
 *     option plays it (§416), from the sample where Plaits starts the note (it delays its trigger by kTriggerDelay
 *     blocks: 60 samples), as a cable in the LEVEL input would where Plaits allows it:
 *       · the engines that make their own envelope — the three 6-op FM banks, the string, the modal, the three
 *         drums (voice.cc registers them `already_enveloped`; they alone read the accent) — get LEVEL patched
 *         at the velocity: their ACCENT (1.3·v / (0.3 + v)), which sets their level AND their timbre (a soft
 *         kick is duller, a 6-op patch its velocity sensitivity). Their LPG is bypassed anyway: never a drone;
 *       · the others keep the LPG's ping — LEVEL patched would hold their LPG open at the velocity, a drone — and
 *         the velocity sets the level of the whole voice, as before;
 *   - « Sortie »: Plaits' main output, its auxiliary one, or their mix — mono, both sides.
 * Plaits is written for 48 kHz: at another rate (the AMYboard runs at 44.1 kHz) the note is moved by
 * 12·log2(48000/rate) semitones, so that it sounds in tune; its time constants stretch by the same ratio — said, not
 * corrected. Plaits renders 16-bit samples: ±1 (-90 dBFS, a closed LPG's rounding) is silence. compute() renders whatever block it is given in pieces of kBlockSize (12). The state (the Voice and the
 * 16 KB pool its engines share) lives in the PSRAM create() is given. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"
#include "plaits/dsp/voice.h"

struct PlaitsModule {
  static constexpr int BLOCK = (int)plaits::kBlockSize;
  static constexpr int POOL = 16384;                     // plaits.cc's shared_buffer: the largest engine's
  static constexpr int TRIGGER_AT = plaits::kTriggerDelay * plaits::kBlockSize;
  enum { P_ENGINE, P_HARMONICS, P_TIMBRE, P_MORPH, P_DECAY, P_LPG_COLOUR, P_OUTPUT, P_VELOCITY, P_FREQUENCY, P_COUNT };

  struct State {
    plaits::Voice voice;
    char pool[POOL];
    plaits::Patch patch;
    plaits::Modulations mod;
    plaits::Voice::Frame frames[BLOCK];
    float p[P_COUNT];
    float tune;                    // semitones: 12·log2(48000 / rate)
    float note;                    // the MIDI note played, tuned
    float shift;                   // FREQUENCY, in semitones about the note, glided (15 ms): turned without a step
    bool  gate;                    // the note's gate: the TRIG input, held
    bool  retrigger;               // a note on a gate already high: low for one piece, then high
    float level, levelNext;        // the velocity's gain, now and from the note's start
    float accent;                  // the velocity into LEVEL (the accent): read by the engine at its trigger
    int   until;                   // samples before levelNext takes over (-1: none pending)
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static inline float unit(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

  static void apply(State* s) {
    int e = (int)lrintf(s->p[P_ENGINE]);
    s->patch.engine = e < 0 ? 0 : (e > plaits::kMaxEngines - 1 ? plaits::kMaxEngines - 1 : e);
    s->patch.harmonics  = unit(s->p[P_HARMONICS]);
    s->patch.timbre     = unit(s->p[P_TIMBRE]);
    s->patch.morph      = unit(s->p[P_MORPH]);
    s->patch.decay      = unit(s->p[P_DECAY]);
    s->patch.lpg_colour = unit(s->p[P_LPG_COLOUR]);
  }

  /* The engines that envelope themselves and read the accent (voice.cc's registry, already_enveloped: true). */
  static bool accented(const State* s) {
    switch (s->patch.engine) {
      case 2: case 3: case 4: case 19: case 20: case 21: case 22: case 23: return true;
      default: return false;
    }
  }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = static_cast<State*>(mem);
    memset(static_cast<void*>(s), 0, sizeof *s);
    new (&s->voice) plaits::Voice();
    s->tune = 12.0f * log2f(48000.0f / (float)(sampleRate > 0 ? sampleRate : 48000));
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }

  /* Its engines' state built again in its pool: the next block starts from silence. */
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->voice.~Voice();
    new (&s->voice) plaits::Voice();
    stmlib::BufferAllocator allocator(s->pool, POOL);
    s->voice.Init(&allocator);
    s->patch = plaits::Patch{};
    s->note = 60.0f + s->tune;
    s->mod = plaits::Modulations{};
    s->mod.trigger_patched = true;   // the note triggers it: the LPG makes the envelope
    s->gate = s->retrigger = false;
    s->level = s->levelNext = 1.0f;
    s->accent = 1.0f;
    s->until = -1;
    s->shift = s->p[P_FREQUENCY];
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
    if (gate <= 0.0f) { s->gate = false; return; }         // the release: the LPG's, or a 6-op's envelope
    if (!(freq > 0.0f)) return;
    s->note = 69.0f + 12.0f * log2f(freq / 440.0f) + s->tune;
    s->shift = s->p[P_FREQUENCY];     // a note starts at its pitch, never on the way to it
    if (s->gate) s->retrigger = true;
    s->gate = true;
    s->accent = unit(gain);           // Plaits delays the trigger, not LEVEL: the engine reads it then
    s->levelNext = s->p[P_VELOCITY] >= 0.5f && !accented(s) ? unit(gain) : 1.0f;
    s->until = TRIGGER_AT;
  }

  static void compute(void* h, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(h);
    constexpr float K = 1.0f / 32768.0f;
    const int which = (int)lrintf(s->p[P_OUTPUT]);        // 0 main, 1 aux, 2 their mix
    for (int at = 0; at < frames; at += BLOCK) {
      const int n = frames - at < BLOCK ? frames - at : BLOCK;
      s->shift += 0.0165f * (s->p[P_FREQUENCY] - s->shift);
      s->patch.note = s->note + s->shift;
      s->mod.trigger = s->gate && !s->retrigger ? 1.0f : 0.0f;
      s->retrigger = false;
      s->mod.level_patched = s->p[P_VELOCITY] >= 0.5f && accented(s);
      s->mod.level = s->accent;
      s->voice.Render(s->patch, s->mod, s->frames, (size_t)n);
      for (int i = 0; i < n; i++) {
        if (s->until >= 0 && s->until-- == 0) s->level = s->levelNext;
        const plaits::Voice::Frame& f = s->frames[i];
        float v = which == 1 ? f.aux : (which == 2 ? 0.5f * (f.out + f.aux) : f.out);
        if (v >= -1.0f && v <= 1.0f) v = 0.0f;           // its 16-bit rounding: a closed LPG gives ±1, not 0
        out[0][at + i] = v * s->level * K;
      }
    }
  }
};
