#pragma once
/* BEADS (MESURES §415) — the granular texture synthesizer of Mutable Instruments (Émilie Gillet, 2017-2021,
 * MIT: beads/LICENSE), Clouds' successor, as an EFFECT of the card: grains of the recording buffer, a delay
 * (Taille at its far right), its four media (bande sale, bande propre, numérique d'époque, numérique), its
 * reverb, its own dry/wet. An EXTERNAL only (module.json "external": true, Gaël 04/12: « tout en externals »):
 * no firmware carries it, it is built apart (scripts/externals/build.sh beads).
 *
 * The sources in beads/ are Beads' own (eurorack d8f4739: beads/dsp and beads/resources), untouched; its
 * synth mode (Beads without an input: a wavetable oscillator) is left out — the card always feeds it.
 * stmlib is the firmware's (src/stmlib, -DTEST: its portable C).
 *
 * Beads RUNS AT ITS OWN RATE, as Clouds (§387): its codec runs at 48 kHz, 32 kHz for « numérique d'époque »,
 * 24 kHz for « bande sale » (processor.h, ENABLE_HARDWARE_24K). What comes in is low-passed under the lower
 * of the two Nyquists (two biquads, Butterworth), read at Beads' rate by a 4-point Hermite interpolation,
 * processed in Beads' blocks (its rate / 4000: 12, 8 or 6 samples), and read back at the host's rate the
 * same way — half a millisecond of latency more (a ring). Its buffers are those of the hardware (512 + 256 KB
 * and the reverb's 64 KB), in the PSRAM create() is given, with the rest of its state: ~0.9 MB.
 *
 * The hardware's knobs: TIME, SIZE, SHAPE, PITCH with their attenuverters — unpatched, an attenuverter is
 * the amount of RANDOMNESS (right: a random walk, left: a random value per grain), as on the hardware with
 * no CV; DENSITY (noon: no grain, left: random, right: regular); FEEDBACK, DRY/WET, REVERB; FREEZE; SEED
 * (« Graine »): held, grains come by DENSITY; stopped, none comes — the module has no trigger input. The
 * quality button is « Support » (its media) and « Canaux » (mono: twice the buffer's length). No input
 * gain control: the card's signal is already at its level.
 *
 * What may not run in the audio task — wiping its 832 KB (clear()), reconfiguring for another medium — is
 * its BACKGROUND work (§387, idle()), on core 0, while Process() is held out (`exclusive`, a block or two
 * silent) or before it may run again (`clearPending`, silent until done).
 */
#include <atomic>
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"
#include "beads/dsp/processor.h"

struct BeadsModule {
  static constexpr int MAX_BLOCK = 12;                       // 48 kHz / 4000
  static constexpr int RING = 128, PRIME = 24;               // the output ring: two blocks and some
  static constexpr int BUFFER = 768 * 1024, REVERB = 32768;
  enum { P_TIME, P_SIZE, P_SHAPE, P_PITCH, P_TIME_RND, P_SIZE_RND, P_SHAPE_RND, P_PITCH_RND, P_DENSITY,
         P_FEEDBACK, P_DRYWET, P_REVERB, P_FREEZE, P_SEED, P_MEDIA, P_MONO, P_COUNT };

  struct Biquad {
    float b0, b1, b2, a1, a2, z1, z2;
    inline float run(float x) {
      const float y = b0 * x + z1;
      z1 = b1 * x - a1 * y + z2;
      z2 = b2 * x - a2 * y;
      return y;
    }
  };

  struct State {
    beads::Processor proc;
    uint8_t buffer[BUFFER];
    uint16_t reverb[REVERB];
    beads::FloatFrame bin[MAX_BLOCK], bout[MAX_BLOCK];
    bool freeze[MAX_BLOCK];
    int nin;
    int block;                     // Beads' block now: its rate / 4000
    float p[P_COUNT];
    float host;                    // the host's rate
    float rate;                    // Beads' rate the resampling is set for
    float ratio;                   // host samples per Beads sample: host / rate
    float fin, fout;               // where the next Beads sample (in), host sample (out) falls
    float hin[2][4], hout[2][4];   // the last four samples, per channel, each side
    float ring[2][RING];
    int rd, count;
    Biquad aa[2][2];               // the anti-aliasing low-pass, per channel, two sections
    // The background work (§387), across the cores:
    std::atomic<bool> clearPending{false};   // the background wipes, silent until then
    std::atomic<bool> inProcess{false};      // the audio task is in Process()
    std::atomic<bool> exclusive{false};      // the background reconfigures: Process() stays out
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void lowpass(Biquad& f, float fc, float rate, float q) {
    const float w = 2.0f * (float)M_PI * fc / rate, c = cosf(w), a = sinf(w) / (2.0f * q), n = 1.0f + a;
    f.b0 = f.b2 = (1.0f - c) * 0.5f / n; f.b1 = (1.0f - c) / n; f.a1 = -2.0f * c / n; f.a2 = (1.0f - a) / n;
  }

  static beads::Processor::Media mediaOf(const State* s) {
    const int m = (int)lrintf(s->p[P_MEDIA]);
    return static_cast<beads::Processor::Media>(m < 0 ? 0 : (m > 3 ? 3 : m));
  }
  static bool monoOf(const State* s) { return s->p[P_MONO] >= 0.5f; }
  static bool layoutChanged(const State* s) {
    return s->proc.media() != mediaOf(s) || s->proc.mono() != monoOf(s);
  }

  // The resampling for Beads' rate now: the audio task's, when it changed (create, a new medium).
  static void tune(State* s) {
    const float rate = s->proc.sample_rate();
    if (rate == s->rate) return;
    s->rate = rate;
    s->ratio = s->host / rate;
    s->block = (int)(rate / 4000.0f);
    if (s->block > MAX_BLOCK) s->block = MAX_BLOCK;
    const float fc = 0.45f * (rate < s->host ? rate : s->host);
    for (int c = 0; c < 2; c++) {
      lowpass(s->aa[c][0], fc, s->host, 0.5412f);
      lowpass(s->aa[c][1], fc, s->host, 1.3066f);
    }
    s->nin = 0;
  }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->host = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    resetIo(s);
    resetProc(s);
    s->rate = 0.0f;
    tune(s);
    return s;
  }

  // What compute() alone touches, from silence: the audio task's (or the writer's, at create).
  static void resetIo(State* s) {
    s->nin = 0;
    s->fin = 1.0f;
    s->fout = 0.0f;
    memset(s->hin, 0, sizeof s->hin);
    memset(s->hout, 0, sizeof s->hout);
    memset(s->ring, 0, sizeof s->ring);
    s->rd = 0;
    s->count = PRIME;                  // silence ahead: the output never waits for a block
    for (int c = 0; c < 2; c++) for (int k = 0; k < 2; k++) s->aa[c][k].z1 = s->aa[c][k].z2 = 0.0f;
  }

  // Beads' own state, from silence: the background's (or the writer's, at create) — Process() held out.
  static void resetProc(State* s) {
    memset(s->buffer, 0, sizeof s->buffer);
    memset(s->reverb, 0, sizeof s->reverb);
    new (&s->proc) beads::Processor();
    uint8_t* buffers[3] = {s->buffer, s->buffer + 256 * 1024, s->buffer + 512 * 1024};
    s->proc.Init(buffers, s->reverb);
    s->proc.Configure(mediaOf(s), monoOf(s));
  }

  // The audio task: its buffers now, Beads' state by the background — silent until it is done.
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    resetIo(s);
    s->clearPending.store(true);
  }

  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    if (i >= P_COUNT) return;
    s->p[i] = v;
  }

  static inline float hermite(const float* h, float t) {   // between h[1] and h[2]
    const float c1 = 0.5f * (h[2] - h[0]);
    const float c2 = h[0] - 2.5f * h[1] + 2.0f * h[2] - 0.5f * h[3];
    const float c3 = 0.5f * (h[3] - h[0]) + 1.5f * (h[1] - h[2]);
    return ((c3 * t + c2) * t + c1) * t + h[1];
  }

  static inline void shift(float* h, float v) { h[0] = h[1]; h[1] = h[2]; h[2] = h[3]; h[3] = v; }

  static void knob(beads::RandomizedParameter& r, float base, float rnd) {
    r.base = base;
    r.attenuverter = rnd;
    r.cv = 0.0f;
    r.has_cv = false;
  }

  // A Beads block (the audio task): Process(), its output into the ring.
  static void block(State* s) {
    const int n = s->nin;
    bool silent = s->clearPending.load();
    if (!silent) {
      s->inProcess.store(true);
      if (s->exclusive.load()) silent = true;          // the background reconfigures
      else {
        beads::Parameters q;
        knob(q.time, s->p[P_TIME], s->p[P_TIME_RND]);
        knob(q.size, s->p[P_SIZE], s->p[P_SIZE_RND]);
        knob(q.shape, s->p[P_SHAPE], s->p[P_SHAPE_RND]);
        knob(q.pitch, s->p[P_PITCH], s->p[P_PITCH_RND]);
        q.monophonic_mode = false;
        beads::ModulatedParameter d;
        d.base = s->p[P_DENSITY];
        d.cv = 0.0f;
        beads::Processor::MixParameters m;
        m.feedback = s->p[P_FEEDBACK];
        m.dry_wet = s->p[P_DRYWET];
        m.reverb_amount = s->p[P_REVERB];
        m.output_gate = false;
        const bool fz = s->p[P_FREEZE] >= 0.5f;
        for (int i = 0; i < n; i++) s->freeze[i] = fz;
        s->proc.Process(s->p[P_SEED] >= 0.5f ? beads::SEED_BUTTON_STATE_LOCKED : beads::SEED_BUTTON_STATE_OFF,
                        nullptr, s->freeze, d, q, m, s->bin, s->bout, (size_t)n);
      }
      s->inProcess.store(false);
    }
    int w = (s->rd + s->count) % RING;
    for (int i = 0; i < n && s->count < RING; i++, s->count++, w = (w + 1) % RING) {
      s->ring[0][w] = silent ? 0.0f : s->bout[i].l;
      s->ring[1][w] = silent ? 0.0f : s->bout[i].r;
    }
    s->nin = 0;
    if (!s->exclusive.load() && !s->clearPending.load()) tune(s);   // a medium the background set
  }

  /* THE BACKGROUND WORK (§387): a task of core 0. A wipe first (Process() is out while it is pending),
   * then a change of medium or channels: Process() held out, then reconfigured. */
  static void idle(void* h) {
    State* s = static_cast<State*>(h);
    if (s->clearPending.load()) {
      resetProc(s);
      s->clearPending.store(false);
      return;
    }
    if (layoutChanged(s)) {
      s->exclusive.store(true);
      while (s->inProcess.load()) {}                  // a Process() under way: well under a block
      s->proc.Configure(mediaOf(s), monoOf(s));
      s->exclusive.store(false);
    }
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float step = 1.0f / s->ratio;
    for (int i = 0; i < frames; i++) {
      // In: low-passed, then read at Beads' rate.
      for (int c = 0; c < 2; c++) shift(s->hin[c], s->aa[c][1].run(s->aa[c][0].run(in[c][i])));
      s->fin -= 1.0f;
      while (s->fin < 1.0f) {
        s->bin[s->nin].l = hermite(s->hin[0], s->fin);
        s->bin[s->nin].r = hermite(s->hin[1], s->fin);
        if (++s->nin >= s->block) block(s);
        s->fin += s->ratio;
      }
      // Out: the ring, read at the host's rate.
      while (s->fout >= 1.0f) {
        float l = 0.0f, r = 0.0f;
        if (s->count > 0) {
          l = s->ring[0][s->rd]; r = s->ring[1][s->rd];
          s->rd = (s->rd + 1) % RING; s->count--;
        }
        shift(s->hout[0], l); shift(s->hout[1], r);
        s->fout -= 1.0f;
      }
      out[0][i] = hermite(s->hout[0], s->fout);
      out[1][i] = hermite(s->hout[1], s->fout);
      s->fout += step;
    }
  }
};
