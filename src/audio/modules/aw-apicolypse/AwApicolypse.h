#pragma once
/* APICOLYPSE (MESURES §426) — Airwindows' Apicolypse (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Apicolypse: the « Character » of an API console — a 33-tap convolution whose weights follow the level of each tap (« Personnalité »
 * how much), before a sine overdrive above « Dureté », and a tiny random blend with the previous output (xorshift here,
 * the dither of the original).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwApicolypse {
  enum { P_HARDNESS, P_PERSONAL, P_DRIVE, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float b[2][34]; float last[2]; uint32_t seed[2];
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
  static inline float charKernel(float* b, float x, const float* ka, const float* kb) {
    for (int i = 33; i > 0; i--) b[i] = b[i - 1];
    b[0] = x;
    float acc = 0.0f;
    for (int i = 1; i < 34; i++) acc += b[i] * (ka[i - 1] + (kb[i - 1] * fabsf(b[i])));
    return acc;
  }
  static inline float charClip(float v, float th, float hard, float breakup) {
    if (fabsf(v) <= th) return v;
    float br = (fabsf(v) - th) * hard; if (br > breakup) br = breakup;
    br = sinf(br) / hard;
    return v > 0.0f ? br + th : -(br + th);
  }
  static constexpr float KA[33] = {0.09299870608542582f, -0.11947847710741009f, 0.090716062647617945f, -0.085619827708369803f, 0.06440549220820363f, -0.059879918128407462f, 0.039802331358393818f, -0.036484026308969249f, 0.018268608695252479f, -0.01723968622495364f, 0.0018758881231672399f, -0.0038179642395723698f, -0.00852092214496733f, 0.00315560292270588f, -0.01258630914496868f, 0.0053643564896357502f, -0.01272975658159178f, 0.0040381897517275502f, -0.010426173668974831f, 0.0012659958339005699f, -0.0074787620768833902f, -0.0014987368917532399f, -0.0050322130948803299f, -0.0034299822465582099f, -0.0035558597790311701f, -0.0043720179293481702f, -0.0029921787445155602f, -0.0045792465248724896f, -0.0029818293489202699f, -0.0043883844154058403f, -0.00323984218794705f, -0.00407693981307314f, -0.00350435348467321f};
  static constexpr float KB[33] = {-9.5823623688729996e-05f, 4.5008916027700003e-05f, 5.639498984741e-05f, 4.964855606916e-05f, 2.428052139507e-05f, -1.0186708228999999e-06f, 3.3124300490409997e-05f, 2.1161863811419999e-05f, 3.1151100253960001e-05f, 2.4506341217180002e-05f, 2.8382061989680001e-05f, 3.1558154994620002e-05f, 1.702651162392e-05f, 2.5478616760469999e-05f, 4.555319243213e-05f, 1.8123936571009998e-05f, 4.1037753061210003e-05f, 3.7646154928710003e-05f, 3.6052104260409998e-05f, 4.3054586688520002e-05f, 3.7312070189770003e-05f, 5.086601800791e-05f, 3.6360867827830001e-05f, 4.1030911805060002e-05f, 3.6989821453999997e-05f, 2.7202356669390001e-05f, 4.4469547279559999e-05f, 3.8590657788599999e-05f, 2.064710931733e-05f, 5.2230084248660003e-05f, 3.3979875358869999e-05f, 3.9357724368940003e-05f, 5.5254639353380002e-05f};
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float hardness = s->p[P_HARDNESS]; (void)hardness;
    const float personal = s->p[P_PERSONAL]; (void)personal;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float th = hardness;
    const float breakup = (1.0f - (th / 2.0f)) * 3.14159265f;
    float sq = personal * 1.0; if (sq > 1.0f) sq *= sq; sq = sqrtf(sq);
    float ind = drive; if (ind > 1.0f) ind *= ind; ind = ind * (1.0f - (0.008f * sq));
    const float hard = th < 1.0f ? 1.0f / (1.0f - th) : 1.0e20f;
    if (!z.seed[0]) { z.seed[0] = 0x9E3779B9u; z.seed[1] = 0x7F4A7C15u; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c] * ind;
        if (sq > 0.0f) v += charKernel(z.b[c], v * sq, KA, KB);
        v = charClip(v, th, hard, breakup);
        uint32_t x = z.seed[c]; x ^= x << 13; x ^= x >> 17; x ^= x << 5; z.seed[c] = x;
        const float rd = ((float)x / 4294967295.0f) * 0.033;
        v = ((v * (1.0f - rd)) + (z.last[c] * rd)) * output;
        z.last[c] = v;
        io[c] = v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
