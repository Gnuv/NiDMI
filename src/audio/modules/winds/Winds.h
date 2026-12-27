#pragma once
/* WINDS — six blown instruments of the Synthesis ToolKit (Perry R. Cook and Gary P. Scavone): a clarinet, a clarinet with a
 * tone hole and a register vent, a saxophone, a flute, a brass, a bottle. A tube is a delay line; what excites it — a reed,
 * a jet, lips — is a curve that the breath crosses. The numbers are STK's, the ends of the reed's two settings drawn in to where it still speaks; `reed` and the like are its MIDI controls. */
#include "../Module.h"
#include "../Waveguide.h"

struct Winds {
  enum { P_MODEL, P_BREATH, P_REED, P_APERTURE, P_POSITION, P_HOLE, P_VENT, P_NOISE, P_VIB, P_VIBRATE, P_ATTACK, P_RELEASE, P_TUNE, P_VELOCITY, P_PRESSURE, P_BEND, P_BENDRANGE, P_COUNT };
  enum { CLARINET, HOLED, SAX, FLUTE, BRASS, BOTTLE, MODELS };
  static constexpr int STEP = 32;
  struct State {
    wg::Line<4096> bore; wg::Line<4096> jet; wg::Line<32> neck, foot;
    wg::Mean mean; wg::OnePole pole; wg::DcBlock dc; wg::Resonance lips; wg::Slope breath; wg::Wobble vib;
    kit::Noise noise; wg::Rate rate;
    float p[P_COUNT], hz, struck, level, loud, x1, y1, vx, vy, thCoeff, scatter, rhCoeff, rhGain;
    int model, quiet;
    bool on, idle;
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    memset(mem, 0, sizeof(State));
    State* s = static_cast<State*>(mem);
    s->rate.at(sampleRate);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    const float r = s->rate.hz;                              // BlowHole: a bore of 7.5 mm, a hole of 3 mm, a vent of 1.5 mm
    s->scatter = -9.0f / (9.0f + 2.0f * 56.25f);
    const float te = 1.4f * 0.003f * 2.0f * r; s->thCoeff = (te - 347.23f) / (te + 347.23f);
    const float psi = 2.0f * 0.0075f * 0.0075f * 1.4f * 0.0015f / (0.0015f * 0.0015f);
    s->rhCoeff = (347.23f - 2.0f * r * psi) / (347.23f + 2.0f * r * psi); s->rhGain = -347.23f / (347.23f + 2.0f * r * psi);
    clear(s);
    return s;
  }
  static void silence(State* s) {
    s->bore.clear(); s->jet.clear(); s->neck.clear(); s->foot.clear(); s->mean.x = s->pole.y = 0.0f; s->dc.clear(); s->lips.clear();
    s->x1 = s->y1 = s->vx = s->vy = 0.0f;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    silence(s); s->noise.seed(77); s->vib.t = 0.0f; s->breath = {0.0f, 0.0f, 0.001f};
    s->hz = 220.0f; s->struck = 0.8f; s->level = 0.0f; s->loud = 0.0f; s->model = -1; s->quiet = 0; s->on = false; s->idle = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f || !(freq > 0.0f)) { s->on = false; return; }
    s->hz = freq; s->struck = 1.0f + (kit::unit(gain) - 1.0f) * s->p[P_VELOCITY];
    s->on = true; s->idle = false; s->quiet = 0;
  }

  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    if (s->idle) { memset(out[0], 0, sizeof(float) * (size_t)frames); return; }
    for (int at = 0; at < frames; at += STEP) render(s, out[0] + at, frames - at < STEP ? frames - at : STEP);
  }

  static void render(State* s, float* o, int n) {
    const float* p = s->p;
    const int model = kit::option(p[P_MODEL], MODELS);
    if (model != s->model) { s->model = model; silence(s); }
    const float rate = s->rate.hz, reed = p[P_REED];
    const float f = kit::clamp(s->hz * kit::semitones(p[P_TUNE] + p[P_BEND] * p[P_BENDRANGE]), 20.0f, 0.2f * rate), period = rate / f;
    /* The breath: how hard, then as far as each model's own range. */
    const float a = kit::unit(s->struck * (0.4f + p[P_BREATH]) + p[P_PRESSURE]);
    static const float BASE[MODELS] = {0.55f, 0.55f, 0.63f, 1.1f, 0.5f, 1.1f}, SPAN[MODELS] = {0.30f, 0.30f, 0.22f, 0.20f, 0.5f, 0.20f};
    const float full = BASE[model] + SPAN[model] * a;
    s->breath.to = s->on ? full : 0.0f;
    s->breath.step = full / (rate * ((s->on ? p[P_ATTACK] : p[P_RELEASE]) + 0.002f));
    const float vibStep = p[P_VIBRATE] / rate, vib = p[P_VIB], hiss = 0.4f * p[P_NOISE], loudTo = a + 0.001f, dl = (loudTo - s->loud) / (float)n;
    float loudest = 0.0f;

    switch (model) {
      case CLARINET: {
        s->bore.set(0.5f * period - 1.5f);
        const float slope = -0.40f + 0.20f * reed, offset = 0.6f + 0.14f * p[P_APERTURE];
        for (int i = 0; i < n; i++) {
          float b = s->breath.tick(); b += b * (hiss * s->noise.next() + 0.5f * vib * s->vib.tick(vibStep));
          const float d = -0.95f * s->mean.tick(s->bore.last) - b;
          o[i] = 0.55f * s->bore.tick(b + d * table(offset + slope * d));
        }
        break;
      }
      case HOLED: {
        const float head = 5.0f * rate / 22050.0f, end = 4.0f * rate / 22050.0f;
        s->neck.set(head); s->foot.set(end); s->bore.set(kit::clamp(0.5f * period - 3.5f - head - end, 1.0f, 4000.0f));
        const float slope = -0.40f + 0.20f * reed, offset = 0.6f + 0.14f * p[P_APERTURE], vent = p[P_VENT] * s->rhGain;
        const float th = p[P_HOLE] * (s->thCoeff - 0.9995f) + 0.9995f;
        for (int i = 0; i < n; i++) {
          float b = s->breath.tick(); b += b * (hiss * s->noise.next() + 0.5f * vib * s->vib.tick(vibStep));
          const float d = s->neck.last - b;
          const float pa = b + d * table(offset + slope * d);
          const float back = s->bore.last;                   // what comes back from the hole
          const float in = pa + back, v = vent * (in + s->vx) - s->rhCoeff * s->vy; s->vx = in; s->vy = v;
          o[i] = 0.55f * s->neck.tick(v + back);
          /* The three-port junction at the tone hole. */
          const float down = pa + v, up = s->foot.last, hole = s->y1, j = s->scatter * (down + up - 2.0f * hole);
          s->foot.tick(-0.95f * s->mean.tick(down + j));
          s->bore.tick(up + j);
          const float th_in = down + up - hole + j; s->y1 = th * th_in - s->x1 + th * s->y1; s->x1 = th_in;
        }
        break;
      }
      case SAX: {
        const float d = period - 2.5f, at = 0.02f + 0.96f * p[P_POSITION], slope = 0.12f + 0.3f * reed, offset = 0.6f + 0.14f * p[P_APERTURE];
        s->bore.set((1.0f - at) * d); s->jet.set(at * d);
        for (int i = 0; i < n; i++) {
          float b = s->breath.tick(); b += b * (hiss * s->noise.next() + 0.5f * vib * s->vib.tick(vibStep));
          const float t = -0.95f * s->mean.tick(s->bore.last), y = t - s->jet.last, diff = b - y;
          s->jet.tick(t); s->bore.tick(b - diff * table(offset + slope * diff) - t);
          o[i] = 0.55f * y;
        }
        break;
      }
      case FLUTE: {
        s->pole.p = 0.7f - 0.1f * 22050.0f / rate;
        const float low = f * 0.659f, d = rate / low - wg::OnePole::late(s->pole.p, 6.2831853f * low / rate) - 1.0f;
        s->bore.set(d); s->jet.set(d * (0.08f + 0.48f * reed));
        for (int i = 0; i < n; i++) {
          float b = s->breath.tick(); b += b * (hiss * s->noise.next() + 0.4f * vib * s->vib.tick(vibStep));
          const float t = -s->pole.tick(s->bore.last), j = s->jet.tick(b - 0.5f * t);
          o[i] = 0.45f * s->bore.tick(s->dc.tick(kit::clamp(j * (j * j - 1.0f), -1.0f, 1.0f)) + 0.5f * t);
        }
        break;
      }
      case BRASS: {
        /* STK's tube is an octave too long, and its lips only speak from about C5 up, with several notes at once. The model
         * is its own, the numbers are ours, found by search: a tube of one period, lips half as sharp, a little below the
         * note, and their weight following it. What it plays is then one note, all along the keyboard. */
        const float at = f * 0.963f, size = at * (1.0f / 523.25f) * s->rate.k;
        s->bore.setAllpass(rate / at - 1.0f);
        s->lips.set(kit::clamp(0.85f * at * kit::exp2(0.6f * (reed - 0.5f)), 10.0f, 0.45f * rate) / rate, 1.0f - 0.006f * size);
        const float weight = 0.01f * size * size;
        for (int i = 0; i < n; i++) {
          const float b = s->breath.tick() * (1.0f + hiss * s->noise.next()) + 0.2f * vib * s->vib.tick(vibStep) * a;
          const float mouth = 0.3f * b, back = 0.85f * s->bore.last;
          float d = s->lips.open(weight * (mouth - back)); d *= d; if (d > 1.0f) d = 1.0f;
          o[i] = 1.6f * s->bore.tickAllpass(s->dc.tick(d * mouth + (1.0f - d) * back));
        }
        break;
      }
      default: {
        s->lips.set(f / rate, s->rate.decay(0.999f));
        for (int i = 0; i < n; i++) {
          const float b = s->breath.tick() + 0.4f * vib * s->vib.tick(vibStep) * a, d = b - s->lips.y1;
          const float r = 30.0f * p[P_NOISE] * s->noise.next() * b * (1.0f + d);
          s->lips.flat(b + r - kit::clamp(d * (d * d - 1.0f), -1.0f, 1.0f) * d);
          o[i] = 0.6f * kit::tanhFast(0.28f * s->dc.tick(d));
        }
      }
    }
    for (int i = 0; i < n; i++) {
      s->loud += dl;
      o[i] = s->loud * kit::clamp(o[i], -2.0f, 2.0f);
      const float m = fabsf(o[i]); if (m > loudest) loudest = m;
    }
    if (!s->on && loudest < 3e-5f && s->breath.v <= 0.0f) { if ((s->quiet += n) > (int)(0.1f * rate)) { s->idle = true; silence(s); } } else s->quiet = 0;
  }
  static float table(float x) { return x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x); }
};
