#pragma once
/* What the warps instrument and the warps-fx effect share: the cross-modulations of Mutable Instruments Warps
 * (modulator.cc, Émilie Gillet, MIT) and its 20-band vocoder, along one dial.
 *
 * The module runs at 96 kHz and oversamples its modulations six times. Here they run four times over the card's rate, by
 * Warps' own filters; the vocoder, whose bands are made for 96 kHz, runs at twice the card's rate. */
#include "../Module.h"
#include "../VoiceKit.h"
#include <new>
#include "stmlib/dsp/dsp.h"
#include "stmlib/dsp/parameter_interpolator.h"
#include "warps/dsp/sample_rate_converter.h"
#include "warps/dsp/vocoder.h"
#include "warps/resources.h"

struct WarpsCore {
  static constexpr int BLOCK = 24, OVER = 4;
  warps::SampleRateConverter<warps::SRC_UP, OVER, 48> up[2];
  warps::SampleRateConverter<warps::SRC_DOWN, OVER, 48> down;
  warps::Vocoder vocoder;
  kit::Half twice[2], back;
  float algorithm, timbre, drive[2], pre[2], post[2];
  float high[2][BLOCK * OVER];

  void clear(float rate) {
    for (int i = 0; i < 2; i++) { up[i].Init(); twice[i].clear(); drive[i] = pre[i] = post[i] = 0.0f; }
    down.Init(); back.clear(); vocoder.Init(2.0f * rate);
    algorithm = timbre = 0.0f;
  }
  /* An input's VCA, that saturates past its middle: `limit` 0 leaves it linear (the vocoder's case). */
  void amplify(int which, float d, float limit, float* x) {
    const float d2 = d * d, soft = d * 0.5f, hard = d2 * d2 * d * 24.0f, g = soft + (hard - soft) * d2, s = d * (2.0f - d);
    stmlib::ParameterInterpolator a(&pre[which], g, (size_t)BLOCK), b(&post[which], 1.0f / stmlib::SoftClip(0.33f + s * (g - 0.33f)), (size_t)BLOCK);
    for (int i = 0; i < BLOCK; i++) { const float p = a.Next() * x[i], q = stmlib::SoftClip(p) * b.Next(); x[i] = p + (q - p) * limit; }
  }
  static float vocoding(float dial) { return kit::unit((dial * 0.125f - 0.7f) * 20.0f + 0.5f); }

  /* dial: 0 to 8, as on the panel. The modulator and the carrier, BLOCK samples each, are overwritten. */
  void run(float* mod, float* car, float* out, float dial, float timbreTo) {
    const float v = vocoding(dial);
    if (v < 0.5f) {
      up[0].Process(car, high[0], BLOCK); up[1].Process(mod, high[1], BLOCK);
      const float to = kit::clamp(dial, 0.0f, 5.999f); const int k = (int)to;
      float from = (int)algorithm == k ? algorithm : to, p = timbre;
      const float step = 1.0f / (float)(BLOCK * OVER), db = (to - from) * step;
      const float pTo = skewed(timbreTo, dial * 0.125f), dp = (pTo - p) * step;
      float b = from - (float)k;
      for (int i = 0; i < BLOCK * OVER; i++) {
        const float m = high[1][i], c = high[0][i];
        const float x = xmod(k, m, c, p), y = xmod(k + 1, m, c, p);
        high[0][i] = x + (y - x) * b;
        p += dp; b += db;
      }
      down.Process(high[0], out, BLOCK * OVER);
      timbre = pTo;
    } else {
      const float r = kit::unit(4.0f * (dial * 0.125f - 0.75f));
      vocoder.set_release_time(r * (2.0f - r)); vocoder.set_formant_shift(timbreTo);
      for (int i = 0; i < BLOCK; i++) { doubled(0, mod[i], &high[1][2 * i]); doubled(1, car[i], &high[0][2 * i]); }
      vocoder.Process(high[1], high[0], high[1], 2 * BLOCK);
      for (int i = 0; i < BLOCK; i++) out[i] = back.down(high[1][2 * i], high[1][2 * i + 1]);
      timbre = timbreTo;
    }
    algorithm = dial;
    const float through = 2.0f * (v < 0.5f ? v : 1.0f - v);       // from one kind to the other, by the bare modulator
    if (through > 0.0f) for (int i = 0; i < BLOCK; i++) out[i] += through * (mod[i] - out[i]);
  }
  void doubled(int which, float x, float* o) {
    kit::Half& h = twice[which];
    o[0] = h.pass(1, h.pass(0, x, 0.12073211751675449f), 0.6632020224193995f);
    o[1] = h.pass(3, h.pass(2, x, 0.3903621872345006f), 0.890786832653497f);
  }
  static float skewed(float p, float algorithm) {                 // parameters.h
    return p * (1.0f + kit::unit(algorithm) * (p - 1.0f));
  }
  static float diode(float x) {                                   // Julian Parker's diode ring modulator, DAFx-11
    float d = fabsf(x) - 0.667f; d += fabsf(d); d *= d;
    return x > 0.0f ? 0.04324765822726063f * d : -0.04324765822726063f * d;
  }
  static float xmod(int kind, float m, float c, float p) {
    switch (kind) {
      case 0: return m * stmlib::Interpolate(warps::lut_xfade_in, p, 256.0f) + c * stmlib::Interpolate(warps::lut_xfade_out, p, 256.0f);
      case 1: return stmlib::Interpolate(warps::lut_bipolar_fold + 2048, kit::clamp((m + c + m * c * 0.25f) * (0.02f + p), -2.29f, 2.29f), 2048.0f / (2.25f * 1.02f));
      case 2: { const float w = 2.0f * c; return stmlib::SoftLimit((diode(m + w) + diode(m - w)) * (4.0f + p * 24.0f)); }
      case 3: { const float r = 4.0f * m * c * (1.0f + p * 8.0f); return r / (1.0f + fabsf(r)); }
      case 4: {
        const int a = (int)(kit::clamp(m, -1.0f, 0.99996f) * 32768.0f), b = (int)(kit::clamp(c, -1.0f, 0.99996f) * 32768.0f);
        const float x = (float)(int16_t)(a ^ b) * (1.0f / 32768.0f), s = (m + c) * 0.7f;
        return s + (x - s) * p;
      }
      case 5: {
        const float x = p * 2.995f; const int i = (int)x; const float am = fabsf(m), ac = fabsf(c);
        const float seq[4] = {m < c ? m : c, c > 0.05f ? c : m, am > ac ? m : c, am > ac ? am : -ac};
        return seq[i] + (seq[i + 1] - seq[i]) * (x - (float)i);
      }
      default: return m;
    }
  }
};

/* Five waves, that another may push in phase. */
struct WarpsOsc {
  float phase, step;
  kit::Noise noise; kit::Svf colour;
  void clear(uint32_t seed) { phase = 0.0f; step = 0.001f; noise.seed(seed); colour.clear(); }
  void render(int shape, float to, const float* push, float* o, int n) {
    to = kit::clamp(to, 0.0f, 0.24f);
    const float d = (to - step) / (float)n;
    if (shape == 4) {
      const float g = kit::tanPi(4.0f * to);
      for (int i = 0; i < n; i++) { colour.run(noise.next(), g, 1.0f); o[i] = 0.9f * colour.lp; }
      step = to; return;
    }
    const float inv = 1.0f / (to > 1e-6f ? to : 1e-6f);
    for (int i = 0; i < n; i++) {
      step += d; phase = kit::wrap(phase + step);
      float t = phase;
      if (push) { t += 0.5f * push[i]; t -= (float)(int)t; if (t < 0.0f) t += 1.0f; }
      switch (shape) {
        case 0: o[i] = kit::sinTurn(t); break;
        case 1: o[i] = t < 0.5f ? 4.0f * t - 1.0f : 3.0f - 4.0f * t; break;
        case 2: o[i] = 2.0f * t - 1.0f - kit::blep(t, to, inv); break;
        default: { const float u = kit::wrap(t + 0.9f); o[i] = (t < 0.1f ? 1.6f : -0.18f) + 0.89f * (kit::blep(t, to, inv) - kit::blep(u, to, inv)); }
      }
    }
    step = to;
  }
};
