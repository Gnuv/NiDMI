#pragma once
/* STRINGS — six strings of the Synthesis ToolKit (Perry R. Cook and Gary P. Scavone): plucked (Karplus and Strong), stiff
 * (Jaffe and Smith), a guitar's, a mandolin's pair and its body, a sitar's that slides to its pitch, and bowed (after
 * McIntyre, Schumacher and Woodhouse, its body by Esteban Maestre). A string is a delay line that loses a little each round.
 * Not here: the guitar's strings do not sound through one another, each note being a voice. */
#include "../Module.h"
#include "../Waveguide.h"
#include "Mandolin.h"

struct Strings {
  enum { P_MODEL, P_POS, P_DAMP, P_STIFF, P_PICK, P_DETUNE, P_BODY, P_MIC, P_FORCE, P_VIB, P_VIBRATE, P_RISE, P_RELEASE, P_TUNE, P_VELOCITY, P_PRESSURE, P_BEND, P_BENDRANGE, P_COUNT };
  enum { PLUCKED, STIFF, GUITAR, MANDOLIN_PAIR, SITAR, BOWED, MODELS };
  static constexpr int STEP = 32, PICKED = 256;
  struct Section { float b1, b2, a1, a2, x1, x2, y1, y2;
    float tick(float x) { const float y = x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; } };
  struct State {
    wg::Line<4096> a, b; wg::Mean ma, mb; wg::OnePole pole; wg::Slope bow; wg::Wobble vib; Section sec[6];
    kit::Noise noise; wg::Rate rate;
    float pick[PICKED], p[P_COUNT], hz, struck, gain, read, slide, env, x1, tuned, stiffened, late, beta;
    int model, quiet, picked, fill;
    bool on, idle, fire;
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    memset(mem, 0, sizeof(State));
    State* s = static_cast<State*>(mem);
    s->rate.at(sampleRate);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    s->noise.seed(4321);
    clear(s);
    return s;
  }
  static void silence(State* s) {
    s->a.clear(); s->b.clear(); s->ma.x = s->mb.x = s->pole.y = s->x1 = s->env = 0.0f; s->picked = s->fill = 0; s->read = 1e9f;
    for (Section& q : s->sec) q.x1 = q.x2 = q.y1 = q.y2 = 0.0f;
    s->tuned = 0.0f; s->bow.v = 0.0f;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    silence(s); s->vib.t = 0.0f; s->bow = {0.0f, 0.0f, 0.001f};
    s->hz = 220.0f; s->struck = 0.8f; s->model = -1; s->quiet = 0; s->gain = 0.99f; s->slide = 1.0f; s->on = s->fire = false; s->idle = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f || !(freq > 0.0f)) { s->on = false; return; }
    s->hz = freq; s->struck = 1.0f + (kit::unit(gain) - 1.0f) * s->p[P_VELOCITY];
    s->on = s->fire = true; s->idle = false; s->quiet = 0;
  }
  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    if (s->idle) { memset(out[0], 0, sizeof(float) * (size_t)frames); return; }
    for (int at = 0; at < frames; at += STEP) render(s, out[0] + at, frames - at < STEP ? frames - at : STEP);
  }

  /* StifKarp: four all-passes from twice the note up, that make the high partials early; how late they make the note. */
  static void stiffen(State* s, float f, float amount) {
    const float r = s->rate.hz, w = 6.2831853f * f / r, step = (0.5f * r - 2.0f * f) * 0.25f, t = kit::clamp(1.0f - 0.05f * amount, 0.5f, 0.99999f);
    float at = 2.0f * f; s->late = 0.0f;
    for (int i = 0; i < 4; i++, at += step) {
      Section& q = s->sec[i];
      q.a2 = t * t; q.a1 = -2.0f * t * cosf(6.2831853f * at / r);
      const float re = 1.0f + q.a1 * cosf(w) + q.a2 * cosf(2.0f * w), im = -q.a1 * sinf(w) - q.a2 * sinf(2.0f * w);
      s->late += 2.0f + 2.0f * atan2f(im, re) / w;
    }
  }
  static float allpass(Section& q, float x) {
    const float y = q.a2 * x + q.a1 * q.x1 + q.x2 - q.a1 * q.y1 - q.a2 * q.y2;
    q.x2 = q.x1; q.x1 = x; q.y2 = q.y1; q.y1 = y; return y;
  }
  static void body(State* s) {                               // Bowed: a violin's, six sections in a row
    static const float B[6][4] = {{1.5667f, 0.3133f, -0.5509f, -0.3925f}, {-1.9537f, 0.9542f, -1.6357f, 0.8697f}, {-1.6683f, 0.8852f, -1.7674f, 0.8735f},
      {-1.8585f, 0.9653f, -1.8498f, 0.9516f}, {-1.9299f, 0.9621f, -1.9354f, 0.9590f}, {-1.9800f, 0.9888f, -1.9867f, 0.9923f}};
    for (int i = 0; i < 6; i++) { s->sec[i].b1 = B[i][0]; s->sec[i].b2 = B[i][1]; s->sec[i].a1 = B[i][2]; s->sec[i].a2 = B[i][3]; }
  }

  static void render(State* s, float* o, int n) {
    const float* p = s->p;
    const int model = kit::option(p[P_MODEL], MODELS);
    if (model != s->model) { s->model = model; silence(s); if (model == BOWED) body(s); }
    const float rate = s->rate.hz, vibStep = p[P_VIBRATE] / rate;
    float wob = 0.0f;
    if (model != BOWED) { s->vib.t += vibStep * (float)n; s->vib.t -= (float)(int)s->vib.t; wob = 0.5f * p[P_VIB] * kit::sinTurn(s->vib.t); }
    const float f = kit::clamp(s->hz * kit::semitones(p[P_TUNE] + p[P_BEND] * p[P_BENDRANGE] + wob), 25.0f, 0.2f * rate), period = rate / f;
    /* What a round keeps: the sustain, and once let go, enough to fall by 60 dB in the release. */
    float keep = 0.97f + 0.03f * p[P_DAMP] + f * (model == SITAR ? 0.0000005f : 0.000005f);
    const float most = model == SITAR ? 0.9995f : 0.99999f;
    if (keep > most) keep = most;
    if (!s->on) keep *= kit::exp2(-9.9658f / (f * (p[P_RELEASE] + 0.01f)));
    const float a = s->struck;
    bool still = true;

    if (model == PLUCKED || model == STIFF || model == GUITAR) {
      if (model == STIFF && (f != s->tuned || p[P_STIFF] != s->stiffened)) { stiffen(s, f, p[P_STIFF]); s->tuned = f; s->stiffened = p[P_STIFF]; }
      const float d = period - 1.5f - (model == STIFF ? s->late : 0.0f), back = 0.5f * p[P_POS] * period;
      s->a.setAllpass(d);
      if (s->fire) {
        s->pole.y = 0.0f;
        if (model == GUITAR) pluckGuitar(s, a);
        else {                                               // the line filled with noise, over what it still holds
          s->pole.p = 0.999f - a * 0.15f;
          for (int i = (int)period; i > 0; i--) s->a.tickAllpass(0.6f * s->a.last + (model == STIFF ? 0.4f * a * s->noise.next() : 0.5f * a * s->pole.tick(s->noise.next())));
        }
      }
      const float comb = d + 1.0f + back;
      if (model == PLUCKED) for (int i = 0; i < n; i++) o[i] = 1.8f * s->a.tickAllpass(s->ma.tick(s->a.last * keep));
      else if (model == STIFF) for (int i = 0; i < n; i++) {
        float x = s->a.last * keep;
        for (int k = 0; k < 4; k++) x = allpass(s->sec[k], x);
        const float y = s->a.tickAllpass(s->ma.tick(x));
        o[i] = 0.6f * (y - s->a.tap(comb));
      } else for (int i = 0; i < n; i++) {
        const float in = s->picked < s->fill ? s->pick[s->picked++] : 0.0f, y = s->a.tickAllpass(in + keep * s->ma.tick(s->a.last));
        o[i] = 1.2f * (y - s->a.tap(comb));
      }
    } else if (model == MANDOLIN_PAIR) {
      const float ratio = 1.0f - 0.1f * p[P_DETUNE], d0 = period - 1.5f, d1 = period / ratio - 1.5f, back = 0.5f * p[P_POS] * period;
      s->a.setAllpass(d0); s->b.setAllpass(d1);
      if (s->fire) { s->read = 0.0f; s->gain = a; }
      const int16_t* wave = MANDOLIN[kit::option(p[P_MIC], 12)];
      const float step = (0.2f + 1.6f * p[P_BODY]) * 22050.0f / rate, c0 = d0 + 1.0f + back, c1 = d1 + 1.0f + back;
      for (int i = 0; i < n; i++) {
        float in = 0.0f;
        if (s->read < 1022.0f) { const int k = (int)s->read; const float x = s->read - (float)k; in = s->gain * (1.0f / 32768.0f) * ((float)wave[k] + x * (float)(wave[k + 1] - wave[k])); s->read += step; still = false; }
        const float y = s->a.tickAllpass(in + keep * s->ma.tick(s->a.last)), z = s->b.tickAllpass(in + keep * s->mb.tick(s->b.last));
        o[i] = 0.5f * (y - s->a.tap(c0) + z - s->b.tap(c1));
      }
    } else if (model == SITAR) {
      if (s->fire) { s->slide = 1.0f + 0.05f * s->noise.next(); s->env = 1.0f; s->gain = 0.1f * a; }
      const float move = 0.00001f * s->rate.k * (float)n;
      s->slide += s->slide > 1.0f ? (s->slide - 1.0f > move ? -move : 1.0f - s->slide) : (1.0f - s->slide > move ? move : 1.0f - s->slide);
      s->a.setAllpass(period * s->slide - 1.0f);
      const float fall = 1.0f / (0.04f * rate);
      for (int i = 0; i < n; i++) {
        const float x = s->a.last * keep, y = (x - 0.01f * s->x1) * 0.990099f; s->x1 = x;
        const float z = s->a.tickAllpass(y + s->gain * s->env * s->noise.next());
        s->env -= fall; if (s->env < 0.0f) s->env = 0.0f;
        o[i] = 0.9f * z;
      }
    } else {
      const float base = period - 4.0f, beta = 0.02f + 0.268f * p[P_POS], slope = 5.0f - 4.0f * kit::unit(p[P_FORCE] + 0.5f * p[P_PRESSURE]);
      if (s->fire) s->gain = 0.03f + 0.2f * a;
      s->bow.to = s->on ? 1.0f : 0.0f; s->bow.step = 1.0f / (rate * ((s->on ? p[P_RISE] : p[P_RELEASE]) + 0.002f));
      s->pole.p = 0.75f - 0.2f * 22050.0f / rate;
      s->b.set(base * beta); s->a.set(base * (1.0f - beta));
      const float sway = 0.03f * p[P_VIB];
      for (int i = 0; i < n; i++) {
        const float v = s->gain * s->bow.tick(), bridge = -0.95f * s->pole.tick(s->b.last), nut = -s->a.last, d = v - bridge - nut;
        float q = fabsf((d + 0.001f) * slope) + 0.75f; q *= q; q = 1.0f / (q * q); q = q < 0.01f ? 0.01f : (q > 0.98f ? 0.98f : q);
        const float in = s->bow.v > 0.0f ? d * q : 0.0f;
        if (sway > 0.0f) s->a.set(base * (1.0f - beta + sway * s->vib.tick(vibStep)));
        s->a.tick(bridge + in);
        float y = s->b.tick(nut + in);
        for (Section& c : s->sec) y = c.tick(y);
        o[i] = 0.8f * kit::tanhFast(0.3f * y);
      }
      still = s->bow.v <= 0.0f;
    }
    s->fire = false;
    float loudest = 0.0f;
    for (int i = 0; i < n; i++) { o[i] = kit::tanhFast(o[i]); const float m = fabsf(o[i]); if (m > loudest) loudest = m; }
    if (still && loudest < 3e-5f) { if ((s->quiet += n) > (int)(0.1f * rate)) { s->idle = true; silence(s); if (model == BOWED) body(s); } } else s->quiet = 0;
  }

  /* Guitar: a puff of noise, its ends rounded, dulled by a soft pick, with no offset left. */
  static void pluckGuitar(State* s, float a) {
    const int n = 200, edge = 40; s->fill = n; s->picked = 0;
    s->pole.p = 0.95f * (1.0f - s->p[P_PICK]);
    float mean = 0.0f;
    for (int i = 0; i < n; i++) {
      const int e = i < edge ? i : (i >= n - edge ? n - 1 - i : edge);
      const float w = e >= edge ? 1.0f : 0.5f - 0.5f * kit::sinTurn(kit::wrap(0.25f + 0.5f * (float)e / (float)edge));
      mean += s->pick[i] = s->pole.tick(w * s->noise.next());
    }
    mean /= (float)n;
    for (int i = 0; i < n; i++) s->pick[i] = a * (s->pick[i] - mean);
  }
};
