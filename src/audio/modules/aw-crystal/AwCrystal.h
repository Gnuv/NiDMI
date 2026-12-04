#pragma once
/* CRYSTAL (MESURES §426) — Airwindows' Crystal (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Crystal: the « Character » convolution of a console (23 taps whose weights follow the level, « Personnalité »
 * how much), then a sine overdrive above « Dureté », and a tiny random blend with the previous sample (a fuzz
 * of the highs; xorshift here, the dither of the original).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCrystal {
  enum { P_HARDNESS, P_PERSONAL, P_DRIVE, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float b[2][24]; float last[2]; uint32_t seed[2];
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
  static constexpr float CRY[23] = {
    0.38856694371895023f, -0.17469488984546111f, 0.11643521461774288f, -0.08874416268268183f, 0.07222999223073785f,
    -0.06103207678880003f, 0.05277389277465404f, -0.04631144388636078f, 0.04102721072495113f, -0.03656047655964371f,
    0.03268677450573373f, -0.02926012259262895f, 0.02618257163789973f, -0.02338568277879992f, 0.02082142324645262f,
    -0.01845525966656259f, 0.01626113504980445f, -0.01422084088669267f, 0.01231993595709338f, -0.01054774630451013f,
    0.00889548162355088f, -0.00735749099304526f, 0.00592812350468000f};
  static constexpr float CRYN[23] = {
    0.14001177830115491f, -0.05204541941091459f, -0.01193121216518472f, 0.05867502375036486f, -0.08519974113692971f,
    0.09230674983449150f, -0.08487342372497046f, 0.06976851898821038f, -0.05337974329110802f, 0.03990914278458497f,
    -0.03090433934018759f, 0.02585223214266682f, -0.02326667039588473f, 0.02167067760829789f, -0.02013392273267951f,
    0.01833038930966512f, -0.01631893218593511f, 0.01427828125219885f, -0.01233991521342998f, 0.01054774630542346f,
    -0.00889548162263755f, 0.00735749099395860f, -0.00592812350376666f};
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
    float sq = personal; if (sq > 1.0f) sq *= sq; sq = sqrtf(sq);
    float ind = drive; if (ind > 1.0f) ind *= ind; ind *= (1.0f - (0.1695f * sq));
    const float hard = th < 1.0f ? 1.0f / (1.0f - th) : 1.0e20f;
    if (!z.seed[0]) { z.seed[0] = 0x9E3779B9u; z.seed[1] = 0x7F4A7C15u; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c] * ind;
        if (sq > 0.0f) {
          float* b = z.b[c];
          for (int i = 23; i > 0; i--) b[i] = b[i - 1];
          b[0] = v * sq;
          for (int i = 1; i < 24; i++) v += b[i] * (CRY[i - 1] + (CRYN[i - 1] * fabsf(b[i])));
        }
        if (fabsf(v) > th) {
          float br = (fabsf(v) - th) * hard; if (br > breakup) br = breakup;
          br = sinf(br) / hard;
          v = v > 0.0f ? br + th : -(br + th);
        }
        uint32_t x = z.seed[c]; x ^= x << 13; x ^= x >> 17; x ^= x << 5; z.seed[c] = x;
        const float randy = ((float)x / 4294967295.0f) * 0.022f;
        const float o = ((v * (1.0f - randy)) + (z.last[c] * randy)) * output;
        z.last[c] = v;
        io[c] = o;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
