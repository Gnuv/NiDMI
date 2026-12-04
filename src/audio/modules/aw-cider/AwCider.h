#pragma once
/* CIDER (MESURES §426) — Airwindows' Cider (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Cider: the « Character » of a console (« Cider ») — a 33-tap convolution whose weights follow the level of each tap (« Personnalité »
 * how much), before a sine overdrive above « Dureté », and a tiny random blend with the previous output (xorshift here,
 * the dither of the original).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCider {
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
  static constexpr float KA[33] = {0.61283288942201319f, -0.24036380659761222f, 0.091046697617179165f, -0.023782907685540249f, -0.028328184902759651f, 0.032687976792159373f, -0.040244642026555859f, 0.018648900743186959f, -0.016327319541003221f, -0.0031890709055558898f, -0.0020857346522186902f, -0.0090703390151961397f, -0.0019945879414801299f, -0.00705979153201755f, -0.0042948897541272204f, -0.0049772487870493598f, -0.0050605930556235296f, -0.0048343222328562103f, -0.0049510042088600501f, -0.0048931952055511502f, -0.0048917765797030803f, -0.0048790089470704401f, -0.0048623400933556103f, -0.0048573749028873597f, -0.0048410607056345503f, -0.0048321942940840997f, -0.0048201359743755001f, -0.0048094962805149697f, -0.0047999205560404897f, -0.0047875075798698699f, -0.0047782865118573999f, -0.0047690654438449403f, -0.0047570071241363398f};
  static constexpr float KB[33] = {0.00024011410669522f, 0.00020789518206241f, 0.00012829642741548001f, 0.0001767364647044f, 0.00013536187747384f, 0.00015035126653359f, 0.00015034923056735f, 0.00014513281680641999f, 0.00015509089075614f, 0.00014784812076549999f, 0.00015350520779464999f, 0.0001544296415725f, 0.00015595640046297f, 0.00015730069418051001f, 0.00015743697943504999f, 0.00016014760011860999f, 0.00016194824072465999f, 0.00016329050124225001f, 0.00016297509798748999f, 0.00016472839684660999f, 0.0001679187586663f, 0.00016755993898533999f, 0.00016968157345446f, 0.00017180713324431001f, 0.00017251073661092001f, 0.00017321683790891f, 0.00017392186866487999f, 0.00017569098775602001f, 0.00017746046369449f, 0.00017745630047554f, 0.00017958043287604001f, 0.00018170456527652999f, 0.00018099144598088f};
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
    float ind = drive; if (ind > 1.0f) ind *= ind; ind = ind * (1.0f - (0.216f * sq));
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
        const float rd = ((float)x / 4294967295.0f) * 0.057;
        v = ((v * (1.0f - rd)) + (z.last[c] * rd)) * output;
        z.last[c] = v;
        io[c] = v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
