#pragma once
/* BRAIDS — the macro oscillator of Mutable Instruments (Émilie Gillet, MIT), its 47 models, as its own code renders them:
 * 24 samples at a time, at twice the rate of the card, brought back by a half-band filter.
 *
 * What the module's main loop did is here: the attack-decay envelope and where it goes, the quantizer, the drift, the
 * flattening, the bits and the rate taken away, the signature. Ours: a gate, so that a held note holds and a released one
 * fades; the module itself never fell silent. */
#include "../Module.h"
#include "../VoiceKit.h"
#include <new>
#include "braids/envelope.h"
#include "braids/macro_oscillator.h"
#include "braids/quantizer.h"
#include "braids/quantizer_scales.h"
#include "braids/signature_waveshaper.h"
#include "braids/vco_jitter_source.h"

struct Braids {
  enum { P_MODEL, P_TIMBRE, P_COLOUR, P_TUNE, P_ATTACK, P_DECAY, P_AD_TIMBRE, P_AD_COLOUR, P_AD_FM, P_AD_VCA, P_RELEASE, P_BITS, P_RATE, P_SIGNATURE, P_DRIFT, P_FLAT, P_SCALE, P_ROOT, P_VELOCITY, P_BEND, P_BENDRANGE, P_COUNT };
  static constexpr int BLOCK = 24;
  struct State {
    braids::MacroOscillator osc;
    braids::Envelope envelope;
    braids::Quantizer quantizer;
    braids::SignatureWaveshaper shaper;
    braids::VcoJitterSource jitter;
    kit::Half half;
    float p[P_COUNT], rate, shift, noteAt, level, gate;
    float ready[BLOCK / 2];
    uint8_t zero[BLOCK];
    int scale, left, held;
    uint16_t gain;
    bool on, strike;
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    memset(mem, 0, sizeof(State));
    State* s = new (mem) State;
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    s->shift = 12.0f * log2f(48000.0f / s->rate);           // its tables are made for 96 kHz
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    s->shaper.Init(0x1D17);
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->osc.Init(); s->envelope.Init(); s->envelope.Update(0, 0); s->envelope.Trigger(braids::ENV_SEGMENT_DEAD);
    s->quantizer.Init(); s->jitter.Init(); s->half.clear();
    s->scale = -1; s->left = 0; s->held = 0; s->gain = 0; s->gate = 0.0f; s->level = 0.8f; s->noteAt = 60.0f; s->on = s->strike = false;
    memset(s->ready, 0, sizeof s->ready);
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f || !(freq > 0.0f)) { s->on = false; return; }
    s->noteAt = 69.0f + 12.0f * log2f(freq * (1.0f / 440.0f));
    s->level = 1.0f + (kit::unit(gain) - 1.0f) * s->p[P_VELOCITY];
    s->on = s->strike = true;
  }

  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    float* o = out[0];
    for (int i = 0; i < frames; i++) {
      if (!s->left) { render(s); s->left = BLOCK / 2; }
      o[i] = s->ready[BLOCK / 2 - s->left--];
    }
  }

  static void render(State* s) {
    const float* p = s->p;
    const bool vca = p[P_AD_VCA] > 0.5f;
    if (s->on) s->gate = 1.0f;
    else if (s->gate > 0.0f) {                              // 60 dB in the release time
      s->gate *= kit::exp2(-10.0f * (float)(BLOCK / 2) / (s->rate * (0.004f + p[P_RELEASE])));
      if (s->gate < 0.0005f) s->gate = 0.0f;
    }
    s->envelope.Update((int32_t)(120.0f * kit::unit(p[P_ATTACK])), (int32_t)(120.0f * kit::unit(p[P_DECAY])));
    const int32_t ad = s->envelope.Render();
    if (!s->strike && (vca ? s->envelope.segment() == braids::ENV_SEGMENT_DEAD : s->gate == 0.0f) && s->gain < 24) {
      s->gain = 0; memset(s->ready, 0, sizeof s->ready); s->half.clear();
      return;
    }
    s->osc.set_shape((braids::MacroOscillatorShape)kit::option(p[P_MODEL], braids::MACRO_OSC_SHAPE_LAST_ACCESSIBLE_FROM_META + 1));
    const int32_t timbre = (int32_t)(32767.0f * p[P_TIMBRE] + 0.46875f * p[P_AD_TIMBRE] * (float)ad);
    const int32_t colour = (int32_t)(32767.0f * p[P_COLOUR] + 0.46875f * p[P_AD_COLOUR] * (float)ad);
    s->osc.set_parameters((int16_t)word(timbre), (int16_t)word(colour));

    const int scale = kit::option(p[P_SCALE], (int)(sizeof(braids::scales) / sizeof(braids::scales[0])));
    if (scale != s->scale) { s->scale = scale; s->quantizer.Init(); s->quantizer.Configure(braids::scales[scale]); }
    int32_t pitch = s->quantizer.Process((int32_t)(128.0f * s->noteAt + 0.5f), (60 + kit::option(p[P_ROOT], 12)) << 7);
    pitch += (int32_t)(128.0f * (p[P_TUNE] + p[P_BEND] * p[P_BENDRANGE] + s->shift));
    pitch += s->jitter.Render((int32_t)(p[P_DRIFT] * 4.0f + 0.5f));
    pitch += (int32_t)((float)ad * p[P_AD_FM] * (15.0f / 128.0f));
    pitch = pitch > 16383 ? 16383 : (pitch < 0 ? 0 : pitch);
    if (p[P_FLAT] > 0.5f) pitch = stmlib::Interpolate88(braids::lut_vco_detune, (uint16_t)(pitch << 2));
    s->osc.set_pitch((int16_t)pitch);
    if (s->strike) { s->osc.Strike(); s->envelope.Trigger(braids::ENV_SEGMENT_ATTACK); s->strike = false; }

    int16_t x[BLOCK];
    s->osc.Render(s->zero, x, BLOCK);

    static const uint16_t MASK[7] = {0xc000, 0xe000, 0xf000, 0xf800, 0xff00, 0xfff0, 0xffff};
    static const uint8_t EVERY[7] = {24, 12, 6, 4, 3, 2, 1};
    const uint16_t mask = MASK[kit::option(p[P_BITS], 7)];
    const int every = EVERY[kit::option(p[P_RATE], 7)];
    const int32_t gain = vca ? ad : (int32_t)(65535.0f * s->gate);
    const uint16_t signature = (uint16_t)(65520.0f * p[P_SIGNATURE] * p[P_SIGNATURE]);
    float pair = 0.0f;
    for (int i = 0; i < BLOCK; i++) {
      if (i % every == 0) s->held = (int16_t)(x[i] & mask);
      const int16_t a = (int16_t)((s->held * (int32_t)s->gain) >> 16);
      s->gain = (uint16_t)(s->gain + ((gain - (int32_t)s->gain) >> 4));
      const float y = signature ? (float)stmlib::Mix(a, (int16_t)s->shaper.Transform(a), signature) : (float)a;
      if (i & 1) s->ready[i >> 1] = s->level * (0.5f / 32768.0f) * s->half.down(pair, y); else pair = y;
    }
  }
  static int32_t word(int32_t v) { return v < 0 ? 0 : (v > 32767 ? 32767 : v); }
};
