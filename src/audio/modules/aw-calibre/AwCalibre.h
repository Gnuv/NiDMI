#pragma once
/* CALIBRE (MESURES §426) — Airwindows' Calibre (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Calibre: the « Character » of a console (« Calibre ») — a 33-tap convolution whose weights follow the level of each tap (« Personnalité »
 * how much), before a sine overdrive above « Dureté », and a tiny random blend with the previous output (xorshift here,
 * the dither of the original).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCalibre {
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
  static constexpr float KA[33] = {-0.23505923670562212f, 0.081884367045776368f, -0.05075798481700617f, -0.00455811821873093f, -0.00027610521433660002f, -0.035292462803466262f, 0.017841115855861359f, -0.043949507002982981f, 0.019907707805476061f, -0.040736295697417817f, 0.01349648572795252f, -0.031915902480037173f, 0.0034879552792476602f, -0.021984962814817668f, -0.0050477115250508898f, -0.01391075698598491f, -0.011427625040817169f, -0.0089354181502125495f, -0.01459704973464936f, -0.0069475513522628202f, -0.01516695630808575f, -0.0070591731811365096f, -0.014205012091775909f, -0.0081590565680870093f, -0.01274326525552961f, -0.0093714692784548793f, -0.01146573981165209f, -0.010212943594090069f, -0.01065217095323532f, -0.010587511966997511f, -0.01026557827762401f, -0.01060929183604604f, -0.01014533525058528f};
  static constexpr float KB[33] = {0.00028312859289244998f, -8.8177213513410002e-05f, 0.00018817166632483f, -1.9229029952959999e-05f, 0.00013252525469291f, 2.772989223299e-05f, 0.00010230276997291f, 5.9106071269440002e-05f, 7.640328340556e-05f, 7.7123271170899998e-05f, 5.9591305759170003e-05f, 8.4180005751509997e-05f, 5.4891563182379997e-05f, 8.4716011875809994e-05f, 5.5250605879169997e-05f, 7.9296307326069996e-05f, 5.9670367377419999e-05f, 7.5356977581410002e-05f, 5.9691996028409999e-05f, 6.9301270978650007e-05f, 6.3658000698260005e-05f, 6.4972090965390006e-05f, 6.5556545761129994e-05f, 6.1056225347610004e-05f, 6.5426528570169994e-05f, 6.0512678687220003e-05f, 6.3815116077489998e-05f, 5.9303978563980001e-05f, 6.3715054383190004e-05f, 6.0428574802329999e-05f, 6.0077761638710001e-05f, 6.1147030127259996e-05f, 5.963567932887e-05f};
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
    float ind = drive; if (ind > 1.0f) ind *= ind; ind = ind * (1.0f + (0.1935f * sq));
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
        const float rd = ((float)x / 4294967295.0f) * 0.042;
        v = ((v * (1.0f - rd)) + (z.last[c] * rd)) * output;
        z.last[c] = v;
        io[c] = v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
