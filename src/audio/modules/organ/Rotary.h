#pragma once
/* A rotary cabinet: a horn above 800 Hz, a drum below, two microphones about them. The turning is computed every 16
 * frames and drawn in straight lines between: per microphone a delay (the Doppler), a level, and for the horn how much
 * treble it sends this way. Used by the organ and by the leslie module. */
#include "../VoiceKit.h"

struct Rotary {
  static constexpr int TICK = 16, SIZE = 256;                              // SIZE: 5 ms at 48 kHz
  enum { BRAKE, SLOW, FAST };
  struct Path { float delay, dDelay, gain, dGain, tone, dTone, lp; };
  float horn[SIZE], drum[SIZE];
  Path h[2], d[2];
  kit::Svf cross;
  float rate, g, darkK, hornAt, drumAt, hornHz, drumHz;
  uint32_t w;

  void init(float sampleRate) {
    memset(this, 0, sizeof *this);
    rate = sampleRate; g = kit::tanPi(800.0f / rate); darkK = 1.0f - expf(-6.28318531f * 1800.0f / rate);
    drumAt = 0.37f; hornHz = 0.8f; drumHz = 0.67f;
    aim(0.5f, 1.0f, 1.0f); land();
  }
  void silence() { memset(horn, 0, sizeof horn); memset(drum, 0, sizeof drum); cross.clear(); h[0].lp = h[1].lp = 0.0f; }

  void target(Path& p, float turn, float radius, float deep, float per) {
    const float c = kit::sinTurn(turn - (float)(int)turn);                 // 1: it faces the microphone
    p.dDelay = (4.0f + radius * rate * (1.0f - c) - p.delay) * per;
    p.dGain = (1.0f - 0.5f * deep * (1.0f - c) - p.gain) * per;
    p.dTone = (0.35f + 0.65f * 0.5f * (1.0f + c) - p.tone) * per;
  }
  /* width: the microphones, 0 together, 1 opposite each other. doppler, depth: 1 is the cabinet's own. */
  void aim(float width, float doppler, float depth, float per = 1.0f / TICK) {
    for (int m = 0; m < 2; m++) {
      const float side = (m ? 0.25f : -0.25f) * width;
      target(h[m], hornAt + 1.25f + side, 0.00052f * doppler, 0.8f * depth, per);
      target(d[m], 2.25f - drumAt + side, 0.00045f * doppler, 0.45f * depth, per);          // it turns the other way
    }
  }
  void land(Path& p) { p.delay += p.dDelay * TICK; p.gain += p.dGain * TICK; p.tone += p.dTone * TICK; p.dDelay = p.dGain = p.dTone = 0.0f; }
  void land() { for (int m = 0; m < 2; m++) { land(h[m]); land(d[m]); } }

  /* Up to TICK frames. speed: BRAKE, SLOW, FAST; inertia 1 is the cabinet's: a second for the horn, five for the drum. */
  void run(const float* in, float* left, float* right, int n, int speed, float slowHz, float fastHz, float inertia,
           float width, float doppler, float depth, float hornLevel, float drumLevel) {
    const float t = (float)n / rate, to = speed == BRAKE ? 0.0f : (speed == SLOW ? slowHz : fastHz), soft = t / (0.02f + inertia);
    hornHz += (to - hornHz) * kit::unit(3.0f * soft);
    drumHz += (0.85f * to - drumHz) * kit::unit((to > drumHz ? 0.7f : 1.1f) * soft);
    hornAt = kit::wrap(hornAt + hornHz * t); drumAt = kit::wrap(drumAt + drumHz * t);
    aim(width, doppler, depth, 1.0f / (float)n);
    float* out[2] = {left, right};
    for (int i = 0; i < n; i++, w++) {
      cross.run(in[i] + 1e-15f, g, 1.41421356f);   // no denormals in the tail
      horn[w & (SIZE - 1)] = cross.hp; drum[w & (SIZE - 1)] = cross.lp;
      for (int m = 0; m < 2; m++) {
        Path &a = h[m], &b = d[m];
        a.delay += a.dDelay; a.gain += a.dGain; a.tone += a.dTone; b.delay += b.dDelay; b.gain += b.dGain;
        const float x = read(horn, a.delay);
        a.lp += (x - a.lp) * darkK;
        out[m][i] = hornLevel * a.gain * (a.lp + a.tone * (x - a.lp)) - drumLevel * b.gain * read(drum, b.delay);
      }
    }
  }
  float read(const float* line, float delay) const {
    const int k = (int)delay; const float f = delay - (float)k;
    const float a = line[(w - (uint32_t)k) & (SIZE - 1)];
    return a + f * (line[(w - (uint32_t)k - 1u) & (SIZE - 1)] - a);
  }
};
