#pragma once
/* TAPEDELAY (MESURES §426) — Airwindows' TapeDelay (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: TapeDelay: a delay of up to a second whose length « chases » the setting a sample at a time (the pitch bend
 * of a tape machine), its repeats thinned (« Maigre/Gras » below 0) or thickened (above) by an average of up to 32
 * prime taps. Heavy: 352 KB of PSRAM. The repeat is held within ±2 (the original, in integers, wrapped around).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTapeDelay {
  enum { P_DRY, P_WET, P_DELAY, P_FEEDBACK, P_LEAN_FAT, P_DEPTH, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    int tp[2][258]; float d[2][44100]; int gc, dl, mx, chase;
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    float keep[P_COUNT]; memcpy(keep, s->p, sizeof keep);
    const float rate = s->rate;
    new (s) State();                     // the state from zero, then upstream's starting values
    memcpy(s->p, keep, sizeof keep); s->rate = rate;
    State& z = *s; (void)z;

  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry = s->p[P_DRY]; (void)dry;
    const float wet = s->p[P_WET]; (void)wet;
    const float delay = s->p[P_DELAY]; (void)delay;
    const float feedback = s->p[P_FEEDBACK]; (void)feedback;
    const float lean_fat = s->p[P_LEAN_FAT]; (void)lean_fat;
    const float depth = s->p[P_DEPTH]; (void)depth;
    static constexpr int TAPS[31] = {1, 2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73,
                                     79, 83, 89, 97, 101, 103, 107, 109, 113};
    const float dryG = dry * dry, wetG = wet * wet;
    const int target = (int)(44000.0f * delay);
    const float fatwet = fabsf(lean_fat);
    int fat = (int)lrintf(depth); if (fat < 3) fat = 3; if (fat > 32) fat = 32;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.gc < 0 || z.gc > 128) z.gc = 128;
      const int cn = z.gc;
      if (z.dl < 0 || z.dl > z.mx) z.dl = z.mx;
      float io[2] = {l, r}, store[2];
      for (int c = 0; c < 2; c++) {
        float sum = io[c] + (z.d[c][z.dl] * feedback);
        if (sum > 2.0f) sum = 2.0f; if (sum < -2.0f) sum = -2.0f;
        int tot = (int)(sum * 8388608.0f);
        z.tp[c][cn + 128] = z.tp[c][cn] = tot;
        if (fat == 32) tot += z.tp[c][cn + 127];
        for (int i = (fat < 32 ? fat : 32) - 1; i >= 1; i--) tot += z.tp[c][cn + TAPS[i - 1]];
        float ft = (float)(tot / fat + 1) / 8388608.0f * fatwet;
        store[c] = lean_fat < 0.0f ? sum - ft : (sum * (1.0f - fatwet)) + ft;
      }
      z.chase += z.mx > target ? z.mx - target : target - z.mx;
      if (z.chase > 9000) {
        if (z.mx > target) {
          z.d[0][z.dl] = store[0]; z.d[1][z.dl] = store[1];
          z.mx -= 1; z.dl -= 1; if (z.dl < 0) z.dl = z.mx;
          z.d[0][z.dl] = store[0]; z.d[1][z.dl] = store[1];
        }
        if (z.mx < target) {
          z.mx += 1; z.dl += 1; if (z.dl > z.mx) z.dl = 0;
          z.d[0][z.dl] = store[0]; z.d[1][z.dl] = store[1];
        }
        z.chase = 0;
      } else { z.d[0][z.dl] = store[0]; z.d[1][z.dl] = store[1]; }
      z.gc--;
      z.dl--;
      if (z.dl < 0 || z.dl > z.mx) z.dl = z.mx;
      l = (l * dryG) + (z.d[0][z.dl] * wetG);
      r = (r * dryG) + (z.d[1][z.dl] * wetG);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
