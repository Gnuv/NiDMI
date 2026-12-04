#pragma once
/* CLOUDS (MESURES §387) — the texture synthesizer of Mutable Instruments (Émilie Gillet, 2014, MIT:
 * mi/LICENSE), as an EFFECT of the card: granular, stretch (WSOLA), looping delay, spectral (phase
 * vocoder), its diffuser, pitch shifter and reverb, its own dry/wet ("Mélange").
 *
 * The sources in mi/ are Clouds' own (eurorack 08460a6: clouds/dsp, dsp/fx, dsp/pvoc, resources), the
 * includes flattened, the headers prefixed, the .cc named .inc (CloudsSources.cpp, one unit at -O3),
 * the debug pin's include removed; and stmlib's shy_fft.h (the firmware's src/stmlib has no fft/). One fix: in
 * clouds_window.h, Window::Start() arms the window (done_ = false) — as written, the stretch mode was silent.
 *
 * Clouds RUNS AT ITS OWN 32 kHz, as Elements (§386): what comes in is low-passed at 14 kHz (two biquads,
 * Butterworth), read at 32 kHz by a 4-point Hermite interpolation, processed in Clouds' blocks of 32
 * samples, and read back at the host's rate the same way — 32 000/rate of a Clouds sample per host
 * sample, and 1 ms of latency more (a block, kept in a little ring). Its buffers are those of the
 * hardware (118 784 and 65 408 bytes), in the PSRAM create() is given, with the rest of its state.
 *
 * Its MAIN LOOP's work — GranularProcessor::Prepare(): the reallocation on a change of mode or quality,
 * the phase vocoder's FFTs, the WSOLA correlator — is its BACKGROUND work (§387, idle()), as on the
 * hardware, where Process() runs in the interrupt and Prepare() in the main loop: the card runs it on
 * core 0 (Effects), once per Clouds block rendered. The spectral mode's FFTs took 20 to 40 ms in a
 * row in the audio task and made the card deaf. What may not overlap is guarded here, by atomics:
 * a change of mode or quality reallocates while Process() is held out (`exclusive`: its blocks are
 * silent, a block or two), and a clear() is the background's too: the audio task resets only its
 * own little buffers and stays silent (`clearPending`) until core 0 has wiped and laid out the 180 KB
 * of Clouds' state — 10 to 25 ms in the audio task, a late block at every cue (§387). The rest overlaps as on the hardware: Process() feeds the
 * vocoder's frames, Prepare() transforms them. No trigger and no gate inputs.
 */
#include <atomic>
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"
#include "mi/clouds_granular_processor.h"

struct CloudsModule {
  static constexpr int BLOCK = (int)clouds::kMaxBlockSize;   // 32
  static constexpr int RING = 128, PRIME = 40;               // the output ring: a block and some
  // Clouds' output is half its level (SoftConvert: ×0.5 before the 16 bits, a headroom the hardware's
  // output stage gives back), and its dry signal, fully dry, is 0.707 of that (an equal-power fade):
  // ×2√2 here, so that the dry signal comes out at unity (×√2 alone left it at -6 dB, §387).
  static constexpr float GAIN = 2.0f * 1.41421356f / 32768.0f;
  enum { P_POSITION, P_SIZE, P_PITCH, P_DENSITY, P_TEXTURE, P_DRYWET, P_SPREAD, P_FEEDBACK, P_REVERB,
         P_MODE, P_FREEZE, P_QUALITY, P_COUNT };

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
    clouds::GranularProcessor proc;
    uint8_t large[118784];
    uint8_t small[65536 - 128];
    clouds::ShortFrame cin[BLOCK], cout[BLOCK];
    int nin;
    float p[P_COUNT];
    float ratio;                   // host samples per Clouds sample: rate / 32000
    float fin, fout;               // where the next Clouds sample (in), host sample (out) falls
    float hin[2][4], hout[2][4];   // the last four samples, per channel, each side
    float ring[2][RING];
    int rd, count;
    Biquad aa[2][2];               // the anti-aliasing low-pass, per channel, two sections
    // The background work (§387), across the cores:
    std::atomic<bool> clearPending{false};   // cleared by the audio task: the background wipes, silent until then
    std::atomic<bool> inProcess{false};      // the audio task is in Process()
    std::atomic<bool> exclusive{false};      // the background reallocates: Process() stays out
    std::atomic<uint32_t> blocks{0};         // Clouds blocks rendered (the audio task's count)
    uint32_t handled;                        // of which the background has prepared (its own)
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void lowpass(Biquad& f, float fc, float rate, float q) {
    const float w = 2.0f * (float)M_PI * fc / rate, c = cosf(w), a = sinf(w) / (2.0f * q), n = 1.0f + a;
    f.b0 = f.b2 = (1.0f - c) * 0.5f / n; f.b1 = (1.0f - c) / n; f.a1 = -2.0f * c / n; f.a2 = (1.0f - a) / n;
    f.z1 = f.z2 = 0.0f;
  }

  static int modeOf(const State* s) {
    const int mode = (int)lrintf(s->p[P_MODE]);
    return mode < 0 ? 0 : (mode > 3 ? 3 : mode);
  }
  static int qualityOf(const State* s) {
    const int quality = (int)lrintf(s->p[P_QUALITY]);
    return quality < 0 ? 0 : (quality > 3 ? 3 : quality);
  }

  // What Process() reads: the audio task's, before each block (the hardware's main loop sets them).
  static void applyLive(State* s) {
    clouds::Parameters* q = s->proc.mutable_parameters();
    q->position = s->p[P_POSITION];
    q->size = s->p[P_SIZE];
    q->pitch = s->p[P_PITCH];
    q->density = s->p[P_DENSITY];
    q->texture = s->p[P_TEXTURE];
    q->dry_wet = s->p[P_DRYWET];
    q->stereo_spread = s->p[P_SPREAD];
    q->feedback = s->p[P_FEEDBACK];
    q->reverb = s->p[P_REVERB];
    q->trigger = false;
    q->gate = false;
    s->proc.set_freeze(s->p[P_FREEZE] >= 0.5f);
  }

  // What reallocates: only where Process() cannot run (reset, or the background held exclusive).
  static void applyLayout(State* s) {
    s->proc.set_playback_mode(static_cast<clouds::PlaybackMode>(modeOf(s)));
    s->proc.set_quality(qualityOf(s));
  }
  static bool layoutChanged(const State* s) {
    return (int)s->proc.playback_mode() != modeOf(s) || (int)s->proc.quality() != qualityOf(s);
  }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    const float rate = (float)(sampleRate > 0 ? sampleRate : 32000);
    s->ratio = rate / 32000.0f;
    for (int c = 0; c < 2; c++) {
      lowpass(s->aa[c][0], 14000.0f, rate, 0.5412f);
      lowpass(s->aa[c][1], 14000.0f, rate, 1.3066f);
    }
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    resetIo(s);
    resetProc(s);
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

  // Clouds' own state, from silence: the background's (or the writer's, at create) — Process() held out.
  static void resetProc(State* s) {
    memset(static_cast<void*>(&s->proc), 0, sizeof s->proc);
    memset(s->large, 0, sizeof s->large);
    memset(s->small, 0, sizeof s->small);
    s->proc.Init(s->large, sizeof s->large, s->small, sizeof s->small);
    s->proc.set_silence(false);
    applyLive(s);
    applyLayout(s);
    s->proc.Prepare();                 // its buffers laid out for that mode
    s->handled = s->blocks.load();
  }

  // The audio task: its buffers now, Clouds' state by the background — silent until it is done.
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

  static inline short toShort(float v) {
    v *= 32768.0f;
    return (short)(v > 32767.0f ? 32767 : (v < -32768.0f ? -32768 : (int)v));
  }

  // A Clouds block (the audio task): Process() — its main loop's work is idle()'s; its output into the ring.
  static void block(State* s) {
    bool silent = s->clearPending.load();              // the background wipes Clouds' state
    if (!silent) {
      s->inProcess.store(true);
      if (s->exclusive.load()) silent = true;          // the background reallocates
      else {
        applyLive(s);
        s->proc.Process(s->cin, s->cout, (size_t)BLOCK);
      }
      s->inProcess.store(false);
    }
    int w = (s->rd + s->count) % RING;
    for (int i = 0; i < BLOCK && s->count < RING; i++, s->count++, w = (w + 1) % RING) {
      s->ring[0][w] = silent ? 0.0f : s->cout[i].l * GAIN;
      s->ring[1][w] = silent ? 0.0f : s->cout[i].r * GAIN;
    }
    s->nin = 0;
    s->blocks.fetch_add(1);
  }

  /* THE BACKGROUND WORK (§387): a task of core 0, after the audio task rendered — once per Clouds block
   * rendered since, eight at most (behind, the rest is let go: the vocoder skips frames, as the hardware
   * would). A change of mode or quality first: Process() held out, then reallocated. */
  static void idle(void* h) {
    State* s = static_cast<State*>(h);
    if (s->clearPending.load()) {                     // Process() is out while it is set
      resetProc(s);
      s->clearPending.store(false);
      return;
    }
    const uint32_t now = s->blocks.load();
    uint32_t n = now - s->handled;
    s->handled = now;
    if (n > 8) n = 8;
    if (n && layoutChanged(s)) {
      s->exclusive.store(true);
      while (s->inProcess.load()) {}                  // a Process() under way: well under a block
      applyLayout(s);
      s->proc.Prepare();
      s->exclusive.store(false);
      n--;
    }
    while (n--) s->proc.Prepare();
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float step = 1.0f / s->ratio;
    for (int i = 0; i < frames; i++) {
      // In: low-passed, then read at 32 kHz.
      for (int c = 0; c < 2; c++) shift(s->hin[c], s->aa[c][1].run(s->aa[c][0].run(in[c][i])));
      s->fin -= 1.0f;
      while (s->fin < 1.0f) {
        s->cin[s->nin].l = toShort(hermite(s->hin[0], s->fin));
        s->cin[s->nin].r = toShort(hermite(s->hin[1], s->fin));
        if (++s->nin == BLOCK) block(s);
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
