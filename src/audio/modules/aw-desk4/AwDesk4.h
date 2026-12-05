#pragma once
/* DESK4 (MESURES §426) — Airwindows' Desk4 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Desk4: a desk emulation — an averaged envelope of the input sets the « thickness » (sine or cosine shaping),
 * the envelope over one sags the level (Power Sag), a sine-limited slew softens the highs (Hi Choke) under a
 * leaky integrator, and a final sine overdrive with its make-up gain.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDesk4 {
  enum { P_DRIVE, P_HI_CHOKE, P_SAG, P_FREQ, P_TRIM, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[2][9802]; float control[2], lastSample[2], lastOut[2], lastSlew[2]; int gcount;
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
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float hi_choke = s->p[P_HI_CHOKE]; (void)hi_choke;
    const float sag = s->p[P_SAG]; (void)sag;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float trim = s->p[P_TRIM]; (void)trim;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float gain = (drive * drive * 10.0f) + 0.0001f;
    const float gaintrim = (drive * drive * 2.0f) + 1.0f;
    const float slewgain = ((hi_choke * hi_choke * hi_choke * 40.0f) + 0.0001f) * overallscale;
    const float prevslew = 0.105f * overallscale;
    const float ps2 = sag * sag;
    const float intensity = (ps2 * ps2 * ps2 * 15.0f) + 0.0001f;
    const float f2 = freq * freq;
    int offsetA = (int)(((f2 * f2 * 940.0f) + 0.00001f) * overallscale);
    if (offsetA < 1) offsetA = 1;
    if (offsetA > 4880) offsetA = 4880;
    const float balanceB = 0.0001f / overallscale, balanceA = 1.0f - balanceB;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.gcount < 0 || z.gcount > 4900) z.gcount = 4900;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        const float dry = v;
        float* d = z.d[c];
        d[z.gcount + 4900] = d[z.gcount] = fabsf(v) * intensity;
        z.control[c] += d[z.gcount] / offsetA;
        z.control[c] -= d[z.gcount + offsetA] / offsetA;
        z.control[c] -= 0.000001f;
        float clamp = 1.0f;
        if (z.control[c] < 0.0f) z.control[c] = 0.0f;
        if (z.control[c] > 1.0f) { clamp -= (z.control[c] - 1.0f); z.control[c] = 1.0f; }
        if (clamp < 0.5f) clamp = 0.5f;
        const float thick = ((1.0f - z.control[c]) * 2.0f) - 1.0f;
        const float o = fabsf(thick);
        float br = fabsf(v);
        if (br > 1.57079633f) br = 1.57079633f;
        br = thick > 0.0f ? sinf(br) : 1.0f - cosf(br);
        v = v > 0.0f ? (v * (1.0f - o)) + (br * o) : (v * (1.0f - o)) - (br * o);
        v *= clamp;
        float slew = v - z.lastSample[c];
        z.lastSample[c] = v;
        br = fabsf(slew * slewgain);
        br = br > 1.57079633f ? 1.0f : sinf(br);
        slew = slew > 0.0f ? br / slewgain : -(br / slewgain);
        v = (z.lastOut[c] * balanceA) + (z.lastSample[c] * balanceB) + slew;
        z.lastOut[c] = v;
        float comb = fabsf(dry * z.lastSample[c]);
        if (comb > 1.0f) comb = 1.0f;
        v -= z.lastSlew[c] * comb * prevslew;
        z.lastSlew[c] = slew;
        v *= gain;
        br = fabsf(v);
        br = br > 1.57079633f ? 1.0f : sinf(br);
        v = v > 0.0f ? br : -br;
        v = (v / gain) * gaintrim * trim;
        io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
      }
      z.gcount--;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
