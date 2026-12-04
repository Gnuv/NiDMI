#pragma once
/* NEVERLAND (MESURES §426) — Airwindows' Neverland (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Neverland: the « Character » of a Neve console — a 33-tap convolution whose weights follow the level of each tap (« Personnalité »
 * how much), after a sine overdrive above « Dureté », and a tiny random blend with the previous output (xorshift here,
 * the dither of the original).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwNeverland {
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
  static constexpr float KA[33] = {0.20641602693167951f, -0.076018167024598265f, 0.039297655600192848f, 0.0029833315771110301f, -0.0072400628230461003f, 0.030731089635060362f, -0.023324346925330509f, 0.037926068690612137f, -0.02437059376675688f, 0.034167643119795213f, -0.017616698681021271f, 0.025382377535230521f, -0.0077073734072837701f, 0.015807062284828029f, 0.00055119240005586001f, 0.0081855214343876798f, 0.0066184270354830398f, 0.00362447476272098f, 0.0095709802722574507f, 0.0019362177401665999f, 0.01005433027357935f, 0.0022171242880200401f, 0.0091125563920799492f, 0.0033966716903490899f, 0.0077409694824992397f, 0.0046390762677379401f, 0.0065822299726037798f, 0.00550347079924993f, 0.0058875498137532503f, 0.0059029389841989202f, 0.005589520104418f, 0.0059818355763429504f, 0.0055522392971411498f};
  static constexpr float KB[33] = {-0.00078952185394897995f, -0.00022786334179951f, -0.00054517993246352005f, -0.00033083756545638002f, -0.00045483683460811999f, -0.00038190060537422998f, -0.00040347288688932f, -0.00039673687335891998f, -0.00037221210539535002f, -0.00040314850796952997f, -0.00035989484330131f, -0.00040149119125394001f, -0.00035462118723554999f, -0.00037563141307594001f, -0.00035409299268971003f, -0.00036507661042180001f, -0.00034550528559056001f, -0.00035553012761239998f, -0.00034091691045337998f, -0.00034554529131667998f, -0.00033878223153845002f, -0.00033481410137711f, -0.00033263425232666f, -0.00032634428038429998f, -0.00032599868802996002f, -0.00032131993173361f, -0.00032014977430210999f, -0.00031557153256653f, -0.00032041307242303f, -0.00030457857428713999f, -0.00030448053548086f, -0.00030715064323181f, -0.00030319367948553001f};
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
    float sq = personal * 0.788; if (sq > 1.0f) sq *= sq; sq = sqrtf(sq);
    float ind = drive; if (ind > 1.0f) ind *= ind; ind = ind / (1.0f + (0.2f * sq));
    const float hard = th < 1.0f ? 1.0f / (1.0f - th) : 1.0e20f;
    if (!z.seed[0]) { z.seed[0] = 0x9E3779B9u; z.seed[1] = 0x7F4A7C15u; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c] * ind;
        v = charClip(v, th, hard, breakup);
        if (sq > 0.0f) v += charKernel(z.b[c], v * sq, KA, KB);
        uint32_t x = z.seed[c]; x ^= x << 13; x ^= x >> 17; x ^= x << 5; z.seed[c] = x;
        const float rd = ((float)x / 4294967295.0f) * 0.034;
        v = ((v * (1.0f - rd)) + (z.last[c] * rd)) * output;
        z.last[c] = v;
        io[c] = v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
