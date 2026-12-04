#pragma once
/* PRECIOUS (MESURES §426) — Airwindows' Precious (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Precious: the « Character » of a console (« Precious ») — a 33-tap convolution whose weights follow the level of each tap (« Personnalité »
 * how much), before a sine overdrive above « Dureté », and a tiny random blend with the previous output (xorshift here,
 * the dither of the original).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPrecious {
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
  static constexpr float KA[33] = {0.5918844027455189f, -0.24439750948076133f, 0.14109876103205621f, -0.10053507128157971f, 0.058592878806262377f, -0.043374068898236598f, 0.015899006805310971f, -0.01087234854973281f, -0.0084578242967917605f, 0.00662278586618295f, -0.020005921937601551f, 0.013211577771675651f, -0.022499553629882381f, 0.011964920775815039f, -0.019059174270000971f, 0.0076190948210807302f, -0.013627447802562391f, 0.00200183122683721f, -0.0083304263723931495f, -0.0025848117520722402f, -0.0045974447971224401f, -0.0053427703099382003f, -0.0027233291960567499f, -0.00637243782359372f, -0.0023300159032750398f, -0.0062329672779304103f, -0.0027617709637680499f, -0.0055918475486626401f, -0.0034318014439591901f, -0.0049332542886170103f, -0.0039614082768082296f, -0.0044849787990249301f, -0.0042514688877207602f};
  static constexpr float KB[33] = {-8.3614696684049998e-05f, -2.6516783968479999e-05f, -8.4048718137200008e-06f, -1.7681009645980001e-05f, -3.6139806598899998e-06f, -7.3594118211700002e-06f, 2.0734738798700002e-06f, -7.3212341202899999e-06f, 1.33058605071e-06f, -4.2459473061099997e-06f, -6.3289687906800001e-06f, -1.42117159257e-05f, -1.6393712731699999e-06f, -5.3538522067599996e-06f, -1.2167288203000001e-06f, -3.2624289511500002e-06f, -3.5927421600300002e-06f, -8.9207452791000003e-07f, -9.4676767729400008e-06f, 8.7429351464000001e-07f, 4.9519758701000004e-07f, -3.9754784715500003e-06f, -4.0077229097000001e-07f, 1.3941907217599999e-06f, -4.2012991574700001e-06f, -1.9010664855999999e-07f, -5.8030190138499997e-06f, -8.0597287792000004e-07f, 2.4370114208500002e-06f, -3.0098574090000002e-06f, 5.1459681788999997e-07f, -7.4441284174300002e-06f, 8.2346016541999997e-07f};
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
    float ind = drive; if (ind > 1.0f) ind *= ind; ind = ind * (1.0f - (0.2095f * sq));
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
        const float rd = ((float)x / 4294967295.0f) * 0.017;
        v = ((v * (1.0f - rd)) + (z.last[c] * rd)) * output;
        z.last[c] = v;
        io[c] = v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
