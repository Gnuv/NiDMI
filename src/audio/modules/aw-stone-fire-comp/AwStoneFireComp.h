#pragma once
/* STONEFIRECOMP (MESURES §424) — Airwindows' StoneFireComp (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a two-band compressor split by a Kalman filter: « stone » the lows, « fire » the rest, each
 * with its threshold, attack, release and gain, the two sides linked.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwStoneFireComp {
  enum { P_F_THRESH, P_F_ATTACK, P_F_RELEASE, P_FIRE, P_S_THRESH, P_S_ATTACK, P_S_RELEASE, P_STONE, P_RANGE, P_RATIO, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float kal[2][11], fireComp[2], stoneComp[2];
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
    z.fireComp[0] = z.fireComp[1] = z.stoneComp[0] = z.stoneComp[1] = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  // k: prevSamp1, prevSlew1, accSlew1, prevSamp2, prevSlew2, accSlew2, prevSamp3, prevSlew3, accSlew3, gain, out
  static inline float kalman(float* k, float x, float kal) {
    const float dryKal = x * (1.0f - kal) * 0.777f;
    x = dryKal * (1.0f - kal);
    k[7] += k[6] - k[3]; k[7] *= 0.5f;
    k[4] += k[3] - k[0]; k[4] *= 0.5f;
    k[1] += k[0] - x;    k[1] *= 0.5f;
    k[5] += k[7] - k[4]; k[5] *= 0.5f;
    k[2] += k[4] - k[1]; k[2] *= 0.5f;
    k[8] += k[5] - k[2]; k[8] *= 0.5f;
    k[10] += k[0] + k[4] + k[8]; k[10] *= 0.5f;
    k[9] += fabsf(dryKal - k[10]) * kal * 8.0f; k[9] *= 0.5f;
    if (k[9] > kal * 0.5f) k[9] = kal * 0.5f;
    k[10] += dryKal * (1.0f - (0.68f + kal * 0.157f));
    k[6] = k[3]; k[3] = k[0];
    k[0] = k[9] * k[10] + (1.0f - k[9]) * dryKal;
    if (k[0] > 1.0f) k[0] = 1.0f; if (k[0] < -1.0f) k[0] = -1.0f;
    return k[10];
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float f_thresh = s->p[P_F_THRESH]; (void)f_thresh;
    const float f_attack = s->p[P_F_ATTACK]; (void)f_attack;
    const float f_release = s->p[P_F_RELEASE]; (void)f_release;
    const float fire = s->p[P_FIRE]; (void)fire;
    const float s_thresh = s->p[P_S_THRESH]; (void)s_thresh;
    const float s_attack = s->p[P_S_ATTACK]; (void)s_attack;
    const float s_release = s->p[P_S_RELEASE]; (void)s_release;
    const float stone = s->p[P_STONE]; (void)stone;
    const float range = s->p[P_RANGE]; (void)range;
    const float ratio = s->p[P_RATIO]; (void)ratio;
    const float compFThresh = f_thresh * f_thresh * f_thresh * f_thresh;
    const float compFAttack = 1.0f / ((f_attack * f_attack * f_attack * 5000.0f + 500.0f) * overallscale);
    const float compFRelease = 1.0f / ((powf(f_release, 5.0f) * 50000.0f + 500.0f) * overallscale);
    float fireGain = fire * 2.0f; fireGain = fireGain * fireGain * fireGain;
    const float firePad = fireGain > 1.0f ? 1.0f : fireGain;
    const float compSThresh = s_thresh * s_thresh * s_thresh * s_thresh;
    const float compSAttack = 1.0f / ((s_attack * s_attack * s_attack * 5000.0f + 500.0f) * overallscale);
    const float compSRelease = 1.0f / ((powf(s_release, 5.0f) * 50000.0f + 500.0f) * overallscale);
    float stoneGain = stone * 2.0f; stoneGain = stoneGain * stoneGain * stoneGain;
    const float stonePad = stoneGain > 1.0f ? 1.0f : stoneGain;
    const float kalman1 = 1.0f - range * range / overallscale;
    const float compRatio = 1.0f - (1.0f - ratio) * (1.0f - ratio);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float st[2], fi[2]; const float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        st[c] = kalman(z.kal[c], x[c], kalman1) * 0.777f;
        fi[c] = x[c] - st[c];
        if (fabsf(fi[c]) > compFThresh) { z.fireComp[c] -= z.fireComp[c] * compFAttack; z.fireComp[c] += compFThresh / fabsf(fi[c]) * compFAttack; }
        else z.fireComp[c] = z.fireComp[c] * (1.0f - compFRelease) + compFRelease;
      }
      if (z.fireComp[0] > z.fireComp[1]) z.fireComp[0] -= z.fireComp[0] * compFAttack;
      if (z.fireComp[1] > z.fireComp[0]) z.fireComp[1] -= z.fireComp[1] * compFAttack;
      for (int c = 0; c < 2; c++) {
        z.fireComp[c] = z.fireComp[c] > 1.0f ? 1.0f : (z.fireComp[c] < 0.0f ? 0.0f : z.fireComp[c]);
        fi[c] *= (1.0f - compRatio) * firePad + z.fireComp[c] * compRatio * fireGain;
        if (fabsf(st[c]) > compSThresh) { z.stoneComp[c] -= z.stoneComp[c] * compSAttack; z.stoneComp[c] += compSThresh / fabsf(st[c]) * compSAttack; }
        else z.stoneComp[c] = z.stoneComp[c] * (1.0f - compSRelease) + compSRelease;
      }
      if (z.stoneComp[0] > z.stoneComp[1]) z.stoneComp[0] -= z.stoneComp[0] * compSAttack;
      if (z.stoneComp[1] > z.stoneComp[0]) z.stoneComp[1] -= z.stoneComp[1] * compSAttack;
      for (int c = 0; c < 2; c++) {
        z.stoneComp[c] = z.stoneComp[c] > 1.0f ? 1.0f : (z.stoneComp[c] < 0.0f ? 0.0f : z.stoneComp[c]);
        st[c] *= (1.0f - compRatio) * stonePad + z.stoneComp[c] * compRatio * stoneGain;
      }
      l = st[0] + fi[0]; r = st[1] + fi[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
