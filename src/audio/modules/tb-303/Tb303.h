#pragma once
/* TB-303 — the bass line of Roland (1982), from Open303 (Robin Schmidt, MIT: LICENSE), one mono voice.
 *
 * Kept from Open303: its filter (TeeBeeFilter, mode TB_303: a diode ladder with a 150 Hz high-pass in its feedback),
 * the measured mapping of Cutoff and Env Mod, the two envelopes, the accent's 15 ms RC on the filter and its share of
 * the amplitude, the small high-passes after the filter, four times the rate in the oscillator and the filter.
 * Written again for the card: single precision; the two wavetables (24 tables of 2048) by a corrected saw, and by the
 * same tanh over it for the square, as the machine makes it; the 12th-order elliptic decimator, which single precision
 * does not hold, by two half-bands; the 7.5 Hz notch by a trapezoidal filter, for the same reason; no libm in the sample.
 *
 * SLIDE AND ACCENT need the notes themselves (Module.h, MIDI_PARAM): a note played while another is held slides to it
 * without starting the envelopes again, the last let go slides back; a velocity past « Accent at » is an accented step. */
#include "../Module.h"
#include "../VoiceKit.h"

struct Tb303 {
  enum { P_WAVE, P_TUNING, P_CUTOFF, P_RESONANCE, P_ENVMOD, P_DECAY, P_ACCENT, P_ACCENT_AT, P_ACCENT_DECAY, P_AMP_DECAY, P_SLIDE, P_MIDI, P_COUNT };
  static constexpr int HELD = 16;
  struct State {
    float p[P_COUNT], rate, inv;
    float phase, hz, hzTo, slide, bend;
    kit::Ramp wave, cutoff, scaler, offset, reso;
    float env, envK, rc, rcK, amp, ampK, relK, accent;     // the main envelope, the accent's RC, the amplifier's
    float y1, y2, y3, y4, fbx, fby, fbK;                   // the ladder, its feedback's high-pass
    float h1x, h1y, h1K, apx, apy, apK, h2x, h2y, h2K;
    float notchG, clickG;
    kit::Svf notch, click;
    kit::Half half[2];
    uint8_t held[HELD], n;
    bool on, idle;
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  /* Cutoff and Env Mod to the depth and the offset of the envelope, in octaves: Open303's measured mapping. */
  static void sweep(const State* s, float& scaler, float& offset, float& cutoff) {
    const float e = s->p[P_ENVMOD], hz = s->p[P_CUTOFF], c = logf(hz / 313.8152786f) * 0.49208f;   // 1 / ln(c1 / c0)
    scaler = (1.0f - c) * (3.773996325f * e + 0.736965594f) + c * (4.194548788f * e + 0.8643449f);
    offset = 0.048292931f * c + 0.294391201f;
    cutoff = hz;
  }
  static float skewed(float r) { return (1.0f - expf(-3.0f * r)) * 1.05239555f; }
  static float fall(const State* s, float ms) { return expf(-1000.0f * s->inv / ms); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = static_cast<State*>(mem);
    memset(s, 0, sizeof *s);
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    s->inv = 1.0f / s->rate;
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    const float over = 4.0f * s->rate;
    s->fbK = expf(-6.28318531f * 150.0f / over);
    s->h1K = expf(-6.28318531f * 44.486f / over);
    s->h2K = expf(-6.28318531f * 24.167f * s->inv);
    const float t = tanf(3.14159265f * 14.008f * s->inv);
    s->apK = (t - 1.0f) / (t + 1.0f);
    s->notchG = tanf(3.14159265f * 7.5164f * s->inv);
    s->clickG = tanf(3.14159265f * 200.0f * s->inv);
    s->rcK = fall(s, 15.0f);
    s->ampK = fall(s, s->p[P_AMP_DECAY]);
    s->slide = fall(s, 0.2f * s->p[P_SLIDE] + 0.01f);
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->phase = s->env = s->rc = s->amp = s->accent = s->bend = 0.0f;
    s->hz = s->hzTo = 110.0f;
    s->n = 0; s->on = false; s->idle = true;
    quiet(s);
    settle(s);
  }
  static void quiet(State* s) {
    s->y1 = s->y2 = s->y3 = s->y4 = s->fbx = s->fby = 0.0f;
    s->h1x = s->h1y = s->apx = s->apy = s->h2x = s->h2y = 0.0f;
    s->notch.clear(); s->click.clear(); s->half[0].clear(); s->half[1].clear();
  }
  static void settle(State* s) {
    float a, b, c;
    sweep(s, a, b, c);
    s->scaler.at(a); s->offset.at(b); s->cutoff.at(c); s->reso.at(skewed(s->p[P_RESONANCE])); s->wave.at(s->p[P_WAVE]);
  }
  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    if (i >= P_COUNT) return;
    if (i == P_MIDI) { if (v > 0.0f) hear(s, kit::midi(v)); return; }
    s->p[i] = v;
    if (i == P_AMP_DECAY) s->ampK = fall(s, v);
    if (i == P_SLIDE) s->slide = fall(s, 0.2f * v + 0.01f);
    if (i == P_DECAY || i == P_ACCENT_DECAY) s->envK = fall(s, s->accent > 0.0f ? s->p[P_ACCENT_DECAY] : s->p[P_DECAY]);
    if (i == P_TUNING && s->n) s->hzTo = pitch(s, s->held[s->n - 1]);
  }
  static float pitch(const State* s, int note) { return kit::noteHz((float)note + s->p[P_TUNING] * 0.01f); }

  static void hear(State* s, kit::Midi m) {
    if (m.kind == 0x90 && m.b) {
      const bool legato = s->n > 0;
      drop(s, m.a);
      if (s->n == HELD) { memmove(s->held, s->held + 1, HELD - 1); s->n--; }
      s->held[s->n++] = m.a;
      const bool loud = m.b >= (int)s->p[P_ACCENT_AT];
      s->accent = loud ? s->p[P_ACCENT] : 0.0f;
      s->envK = fall(s, loud ? s->p[P_ACCENT_DECAY] : s->p[P_DECAY]);
      s->relK = fall(s, loud ? 50.0f : 1.0f);
      s->hzTo = pitch(s, m.a);
      if (legato) return;
      if (s->idle) { quiet(s); settle(s); s->phase = 0.0f; }
      s->hz = s->hzTo;
      s->env = s->amp = 1.0f;
      s->on = true; s->idle = false;
    } else if (m.kind == 0x80 || m.kind == 0x90) {
      drop(s, m.a);
      if (s->n) s->hzTo = pitch(s, s->held[s->n - 1]);
      else s->on = false;
    } else if (m.kind == 0xE0) s->bend = (float)((m.b << 7 | m.a) - 8192) * (2.0f / 8192.0f);
    else if (m.kind == 0xB0 && (m.a == 123 || m.a == 120)) { s->n = 0; s->on = false; }
  }
  static void drop(State* s, uint8_t note) {
    uint8_t k = 0;
    for (uint8_t i = 0; i < s->n; i++) if (s->held[i] != note) s->held[k++] = s->held[i];
    s->n = k;
  }
  static void note(void*, float, float, float) {}               // it hears the messages (hear)

  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    float* o = out[0];
    if (s->idle) { memset(o, 0, sizeof(float) * (size_t)frames); return; }
    const float per = 1.0f / (float)frames, turn = kit::semitones(s->bend) * 0.25f * s->inv, wK = 6.28318531f * 0.25f * s->inv;
    float a, b, c;
    sweep(s, a, b, c);
    s->scaler.to(a, per); s->offset.to(b, per); s->cutoff.to(c, per);
    s->reso.to(skewed(s->p[P_RESONANCE]), per); s->wave.to(s->p[P_WAVE], per);
    const float hi1 = 0.5f * (1.0f + s->h1K), hi2 = 0.5f * (1.0f + s->h2K), hiF = 0.5f * (1.0f + s->fbK);
    for (int i = 0; i < frames; i++) {
      s->hz = s->hzTo + s->slide * (s->hz - s->hzTo);
      const float dt = kit::clamp(s->hz * turn, 1e-6f, 0.12f), inv = 1.0f / dt, wave = s->wave.next();
      s->env *= s->envK;
      const float hit = s->accent > 0.0f ? s->env : 0.0f;
      s->rc = hit + s->rcK * (s->rc - hit);
      const float cut = kit::clamp(s->cutoff.next() * kit::exp2(s->scaler.next() * (s->env - s->offset.next()) + s->accent * s->rc), 200.0f, 20000.0f);
      // TeeBeeFilter::calculateCoefficientsApprox4, mode TB_303
      const float f = cut * wK * 0.112539540f, r = s->reso.next();
      const float b0 = (0.00045522346f + 6.1922189f * f) / (1.0f + f * (12.358354f + 4.4156345f * f));
      float k = f * (f * (f * (f * (f * (f + 7198.6997f) - 5837.7917f) - 476.47308f) + 614.95611f) + 213.87126f) + 16.998792f;
      const float g = 2.0f * ((k * 0.0588235294f - 1.0f) * r + 1.0f) * (1.0f + r);
      k *= r;
      float four[4];
      for (int j = 0; j < 4; j++) {
        s->phase = kit::wrap(s->phase + dt);
        const float edge = kit::blep(s->phase, dt, inv), saw = 2.0f * s->phase - 1.0f;
        // the square: the saw through a transistor, half a turn later; its steep side corrected, its soft one is the tanh's
        const float x = -((1.0f - wave) * (saw - edge) + 0.5f * wave * (edge - kit::tanhFast(69.98f * saw + 4.37f)));
        const float y = hi1 * (x - s->h1x) + s->h1K * s->h1y;
        s->h1x = x; s->h1y = y;
        const float back = k * s->y4, fb = hiF * (back - s->fbx) + s->fbK * s->fby;
        s->fbx = back; s->fby = fb;
        const float y0 = y - fb;
        s->y1 += 2.0f * b0 * (y0 - s->y1 + s->y2);
        s->y2 += b0 * (s->y1 - 2.0f * s->y2 + s->y3);
        s->y3 += b0 * (s->y2 - 2.0f * s->y3 + s->y4);
        s->y4 += b0 * (s->y3 - 2.0f * s->y4);
        four[j] = g * s->y4;
      }
      float x = s->half[1].down(s->half[0].down(four[0], four[1]), s->half[0].down(four[2], four[3]));
      const float ap = s->apK * x + s->apx - s->apK * s->apy;
      s->apx = x; s->apy = ap;
      const float hp = hi2 * (ap - s->h2x) + s->h2K * s->h2y;
      s->h2x = ap; s->h2y = hp;
      s->notch.run(hp, s->notchG, 4.89f);
      x = hp - 4.89f * s->notch.bp;
      s->amp *= s->on ? s->ampK : s->relK;
      s->click.run(s->amp + (s->on ? s->env * (0.45f + 4.0f * s->accent) : 0.0f), s->clickG, 1.41421356f);
      o[i] = 0.251188643f * x * s->click.lp;
    }
    if (s->amp < 1e-5f && (!s->on || s->env < 1e-5f) && fabsf(s->click.lp) < 1e-5f) { s->idle = true; s->env = s->amp = 0.0f; }
  }
};
