#pragma once
/* RINGS FX (MESURES §385) — Rings (Émilie Gillet, 2015, MIT: ../rings/mi/LICENSE) as an EFFECT of the
 * card: the module with its IN jack patched and its V/oct left free. The incoming audio (L+R, mono)
 * excites the resonator, through Rings' own noise gate; its attacks strum it (Strummer and its onset
 * detector, as Rings does when only IN is patched); the note is the "pitch" setting (Rings' tonic,
 * which its V/oct would add to). An effect gets no MIDI notes: the pitch is a setting, learnable by CC.
 * Out: Rings' two outputs, odd and even (fully wet, like the module).
 *
 * The sources are those of the rings module (needs: rings, compiled once by ../rings/RingsSources.cpp);
 * the block is sliced in Rings' 24 samples, the pitch moved by 12·log2(48000/rate) — as RingsModule.h.
 * The state (~176 KB) lives in the PSRAM create() is given. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"
#include "../rings/mi/rings_part.h"
#include "../rings/mi/rings_strummer.h"

struct RingsFxModule {
  static constexpr int BLOCK = (int)rings::kMaxBlockSize;
  enum { P_PITCH, P_STRUCTURE, P_BRIGHTNESS, P_DAMPING, P_POSITION, P_MODEL, P_POLYPHONY, P_COUNT };
  static constexpr float GATE = 0.00003f;     // rings.cc's kNoiseGateThreshold

  struct State {
    rings::Part part;
    rings::Strummer strummer;
    uint16_t reverb[32768];
    rings::Patch patch;
    rings::PerformanceState perf;
    float p[P_COUNT];
    int32_t polyphony;
    float tune;
    float level;                   // the noise gate's follower
    float in[BLOCK], out[BLOCK], aux[BLOCK];
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void apply(State* s) {
    s->perf.tonic = s->p[P_PITCH] + s->tune;
    s->patch.structure  = s->p[P_STRUCTURE];
    s->patch.brightness = s->p[P_BRIGHTNESS];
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
    memset(static_cast<void*>(&s->part), 0, sizeof s->part);
    s->part.Init(s->reverb);
    s->polyphony = 1;
    // rings.cc: Init(0.01, kSampleRate / kMaxBlockSize) — the rate of its calls, one per 24 samples.
    s->strummer.Init(0.01f, rings::kSampleRate / rings::kMaxBlockSize);
    memset(&s->perf, 0, sizeof s->perf);
    s->perf.internal_exciter = false;  // IN patched
    s->perf.internal_strum = true;     // STRUM free: the input's attacks strum
    s->perf.internal_note = true;      // V/oct free: note 0, the tonic plays (cv_scaler.cc)
    s->perf.note = 0.0f;
    s->level = 0.0f;
    apply(s);
  }

  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    if (i >= P_COUNT) return;
    s->p[i] = v;
    apply(s);
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    for (int at = 0; at < frames; at += BLOCK) {
      const int n = frames - at < BLOCK ? frames - at : BLOCK;
      for (int i = 0; i < n; i++) {                       // rings.cc: the noise gate
        const float x = 0.5f * (in[0][at + i] + in[1][at + i]);
        const float e = x * x - s->level;
        s->level += e * (e > 0.0f ? 0.1f : 0.0001f);
        s->in[i] = (s->level <= GATE ? s->level * (1.0f / GATE) : 1.0f) * x;
      }
      s->strummer.Process(s->in, (size_t)n, &s->perf);
      s->part.Process(s->perf, s->patch, s->in, s->out, s->aux, (size_t)n);
      for (int i = 0; i < n; i++) {
        out[0][at + i] = s->out[i];
        out[1][at + i] = s->aux[i];
      }
    }
  }
};
