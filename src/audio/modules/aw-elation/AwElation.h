#pragma once
/* ELATION (MESURES §426) — Airwindows' Elation (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Elation: a drive into two alternating compressors, a 33-tap nonlinear voicing (Personality) and two
 * more compressors behind it.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwElation {
  enum { P_DRY_WET, P_PERSONA, P_DRIVE, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float comp[2][4]; float prev[2][2]; float b[2][34]; float last[2]; bool flip; uint32_t fpd[2];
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
    for (int c = 0; c < 2; c++) for (int k = 0; k < 4; k++) z.comp[c][k] = 1.0f; z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float eltComp(float v, float& prev, float& cA, float& cB, bool flip, float thr, float rec) {
    const float ab = fabsf(v);
    float t = ab > prev ? prev : ab;
    if (t > 2.0f) { cA = (cA + (1.0f / t)) / 2.0f; cB = (cB + (1.0f / t)) / 2.0f; }
    float& k = flip ? cA : cB;
    v *= k; t *= k;
    if (t > thr) k = (k + k + (thr / t)) / 3.0f;
    else if (k < 1.0f) { const float x = (1.0f - k) * rec; const float x2 = x * x; k += x2 * x2 * x2 * x; }
    prev = ab;
    return v;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float persona = s->p[P_PERSONA]; (void)persona;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float output = s->p[P_OUTPUT]; (void)output;
    static const float K1[34] = {0, 0.25867935358656502f, -0.11509367290253694f, 0.06709853575891785f, -0.01871006356851681f,
      0.00794797957360465f, 0.01956921817394220f, -0.01682120257195205f, 0.03401069039824205f, -0.02369950268232634f,
      0.03477071178117132f, -0.02024369717958201f, 0.02819087729102172f, -0.01147946743141303f, 0.01894777011468867f,
      -0.00301370330346873f, 0.01067147835815486f, 0.00402715397506384f, 0.00502221703392005f, 0.00808788533308497f,
      0.00232696588842683f, 0.00943950821324531f, 0.00193709517200834f, 0.00899713952612659f, 0.00280584331659089f,
      0.00780381001954970f, 0.00400370310490333f, 0.00661527728186928f, 0.00496545526864518f, 0.00580728820997532f,
      0.00549309984725666f, 0.00542194777529239f, 0.00565992080998939f, 0.00532121562846656f};
    static const float K2[34] = {0, -0.00045755657070112f, 0.00017494270657228f, -0.00058913102597723f, 0.00003387358004645f,
      -0.00044224784691203f, -0.00006718936750076f, -0.00032857446292230f, -0.00013634182872897f, -0.00023112685751657f,
      -0.00018029792231600f, -0.00017337813374202f, -0.00021438538665420f, -0.00014424066034649f, -0.00021549146262408f,
      -0.00013527460148394f, -0.00020960689910868f, -0.00014421582712470f, -0.00019805767015024f, -0.00016095444141931f,
      -0.00018384470981829f, -0.00017098987347593f, -0.00018151995939591f, -0.00017385835059948f, -0.00017742164162470f,
      -0.00018002500755708f, -0.00017471691087957f, -0.00018137323370347f, -0.00017681872601767f, -0.00018186220389790f,
      -0.00017722985399075f, -0.00018486900185338f, -0.00018005824393118f, -0.00018643189636216f};
    // upstream subtracts b[k] * (K1 + K2 * |b[k]|) for each tap (its signs folded into the tables)
    float sq = persona * 3.0f; if (sq > 1.0f) sq *= sq; sq = sqrtf(sq);
    float ind = drive * 3.0f;
    const float thr = (6.0f - ind) / 6.0f, rec = ind / 32.0f;
    if (ind > 1.0f) ind *= ind;
    ind *= (1.0f + (0.226f * sq));
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = eltComp(dry * ind, z.prev[c][0], z.comp[c][0], z.comp[c][1], z.flip, thr, rec);
        if (sq > 0.0f) {
          float* B = z.b[c];
          for (int k = 33; k > 0; k--) B[k] = B[k - 1];
          B[0] = v * sq;
          for (int k = 1; k < 34; k++) v -= B[k] * (K1[k] + (K2[k] * fabsf(B[k])));
        }
        v = eltComp(v, z.prev[c][1], z.comp[c][2], z.comp[c][3], z.flip, thr, rec);
        const float randy = ((float)z.fpd[c] / 4294967295.0f) * 0.054f;
        const float o = ((((v * (1.0f - randy)) + (z.last[c] * randy)) * dry_wet) + (dry * (1.0f - dry_wet))) * output;
        z.last[c] = v;
        io[c] = o;
        uint32_t& fp = z.fpd[c]; fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
