#pragma once
/* BARS — struck and bowed bars, bells and bowls of the Synthesis ToolKit: ModalBar (Perry R. Cook and Gary P. Scavone),
 * a marimba stick's recording through four resonances, and BandedWG (Georg Essl), where each mode turns round a delay line
 * of its own behind a narrow filter, so that a bow can hold it. Under a bow the straight bar keeps as much as the tuned one:
 * with STK's own losses it stays mute. */
#include "../Module.h"
#include "../Waveguide.h"
#include "Stick.h"

struct Bars {
  enum { P_MODEL, P_HARD, P_POS, P_STICK, P_BOW, P_FORCE, P_INERTIA, P_RISE, P_DECAY, P_RELEASE, P_TREM, P_TREMRATE, P_TUNE, P_VELOCITY, P_PRESSURE, P_BEND, P_BENDRANGE, P_COUNT };
  static constexpr int STEP = 32, STRUCK = 9, MODELS = 13, MODES = 12, POOL = 14336;
  struct Mode { float a1, a2, b0, x1, x2, y1, y2, gain, last, ratio; int at, size, length, w; };
  struct State {
    float ring[POOL]; Mode m[MODES]; wg::Slope bow; wg::Rate rate;
    float p[P_COUNT], hz, struck, read, dull, pole, env, tuned, moving, tremor, trem, decayed;
    int model, quiet, modes; bool on, idle, fire;
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    memset(mem, 0, sizeof(State));
    State* s = static_cast<State*>(mem);
    s->rate.at(sampleRate);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }
  static void silence(State* s) {
    memset(s->ring, 0, sizeof s->ring); memset(s->m, 0, sizeof s->m);
    s->read = 1e9f; s->dull = s->env = s->moving = 0.0f; s->tuned = 0.0f; s->bow.v = 0.0f;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    silence(s); s->bow = {0.0f, 0.0f, 0.001f}; s->hz = 220.0f; s->struck = 0.8f; s->trem = 0.0f; s->model = -1; s->modes = 4; s->quiet = 0; s->pole = 0.2f;
    s->on = s->fire = false; s->idle = true; s->decayed = -1.0f;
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

  /* ModalBar's nine tables: the ratio of each mode (below 0, a frequency that never moves), how it rings, how loud. */
  struct Bar { float ratio[4], ring[4], gain; };
  static const Bar& bar(int m) {
    static const Bar B[STRUCK] = {
      {{1.0f, 3.99f, 10.65f, -2443.0f}, {.9996f, .9994f, .9994f, .999f}, .008f}, {{1.0f, 2.01f, 3.9f, 14.37f}, {.99995f, .99991f, .99992f, .9999f}, .015f},
      {{1.0f, 4.08f, 6.669f, -3725.0f}, {.999f, .999f, .999f, .999f}, .02f}, {{1.0f, 2.777f, 7.378f, 15.377f}, {.996f, .994f, .994f, .99f}, .008f},
      {{1.0f, 2.777f, 7.378f, 15.377f}, {.99996f, .99994f, .99994f, .9999f}, .004f}, {{1.0f, 1.777f, 2.378f, 3.377f}, {.996f, .994f, .994f, .99f}, .008f},
      {{1.0f, 1.004f, 1.013f, 2.377f}, {.9999f, .9999f, .9999f, .999f}, .004f}, {{1.0f, 4.0f, -1320.0f, -3960.0f}, {.9996f, .999f, .9994f, .999f}, .008f},
      {{1.0f, 1.217f, 1.475f, 1.729f}, {.999f, .999f, .999f, .999f}, .03f}};
    return B[m];
  }
  /* BandedWG's four: ratios, what a round keeps, how much of the blow each takes. */
  struct Band { int n; float ratio[MODES], keep[MODES], blow[MODES]; };
  static const Band& band(int m) {
    static const Band B[4] = {
      {4, {1.0f, 2.756f, 5.404f, 8.933f}, {.9f, .81f, .729f, .6561f}, {1, 1, 1, 1}},
      {4, {1.0f, 4.019839f, 10.718499f, 18.069705f}, {.999f, .998f, .997f, .996f}, {1, 1, 1, 1}},
      {5, {1.0f, 2.32f, 4.25f, 6.63f, 9.38f}, {.999f, .998f, .997f, .996f, .995f}, {1, 1, 1, 1, 1}},
      {12, {.996108f, 1.003892f, 2.979178f, 2.993298f, 5.704452f, 5.704452f, 8.9982f, 9.015497f, 12.83303f, 12.807382f, 17.280822f, 21.976027f},
        {.99992596f, .99992596f, .99998277f, .99998277f, 1, 1, 1, 1, .9999655f, .9999655f, 1, 1},
        {1.19f, 1.19f, 1.0915f, 1.0915f, 4.2995f, 4.2995f, 4.0063f, 4.0063f, .7063f, .7063f, 5.7063f, 5.7063f}}};
    return B[m];
  }

  static void render(State* s, float* o, int n) {
    const float* p = s->p;
    const int model = kit::option(p[P_MODEL], MODELS);
    if (model != s->model) { s->model = model; silence(s); }
    const float rate = s->rate.hz;
    const float f = kit::clamp(s->hz * kit::semitones(p[P_TUNE] + p[P_BEND] * p[P_BENDRANGE]), 25.0f, model < STRUCK ? 0.4f * rate : 1568.0f);
    float loudest = 0.0f;
    if (model < STRUCK) loudest = struck(s, bar(model), f, o, n); else loudest = banded(s, band(model - STRUCK), f, o, n);
    s->trem += p[P_TREMRATE] / rate * (float)n; s->trem -= (float)(int)s->trem;
    const float to = 1.0f + 0.6f * p[P_TREM] * kit::sinTurn(s->trem), d = (to - s->tremor) / (float)n;
    for (int i = 0; i < n; i++) { s->tremor += d; o[i] = kit::clamp(o[i], -2.0f, 2.0f) * s->tremor; }
    s->fire = false;
    if (loudest < 3e-5f && s->read > 255.0f && s->bow.v <= 0.0f) { if ((s->quiet += n) > (int)(0.1f * rate)) { s->idle = true; silence(s); } } else s->quiet = 0;
  }

  static float struck(State* s, const Bar& b, float f, float* o, int n) {
    const float* p = s->p, r = s->rate.hz;
    /* Four resonances, set again when the note, the ring or the blow's place change. */
    const float mark = s->on ? p[P_DECAY] : -1.0f - p[P_RELEASE];
    const bool moved = f != s->tuned || mark != s->decayed || s->fire;
    if (moved) {
      s->tuned = f; s->decayed = mark;
      const float fade = s->on ? 1.0f : expf(-6.9f / (r * (p[P_RELEASE] + 0.01f)));
      for (int k = 0; k < 4; k++) {
        float hz = b.ratio[k] < 0.0f ? -b.ratio[k] : b.ratio[k] * f;
        while (hz > 0.45f * r) hz *= 0.5f;
        const float ring = kit::exp2(logf(b.ring[k]) * 1.442695f * s->rate.k / (0.25f + 1.5f * p[P_DECAY] * p[P_DECAY])) * fade;
        s->m[k].a2 = ring * ring; s->m[k].a1 = -2.0f * ring * cosf(6.2831853f * hz / r);
      }
    }
    const float x = 3.1415927f * p[P_POS];                   // ModalBar: the place of the blow, for the first three
    s->m[0].gain = 0.12f * sinf(x); s->m[1].gain = -0.03f * sinf(0.05f + 3.9f * x); s->m[2].gain = 0.11f * sinf(-0.05f + 11.0f * x); s->m[3].gain = b.gain;
    if (s->fire) { s->read = 0.0f; s->env = s->struck; s->pole = 1.0f - 0.98f * s->struck; }
    const float step = 0.25f * kit::exp2(2.0f * p[P_HARD]) * s->rate.k, master = (0.1f + 1.8f * p[P_HARD]) * s->env, stick = 0.6f * p[P_STICK];
    float loudest = 0.0f;
    for (int i = 0; i < n; i++) {
      float in = 0.0f;
      if (s->read < 254.0f) { const int k = (int)s->read; const float q = s->read - (float)k; in = (1.0f / 32768.0f) * ((float)STICK[k] + q * (float)(STICK[k + 1] - STICK[k])); s->read += step; } else s->read = 1e9f;
      s->dull = (1.0f - s->pole) * in + s->pole * s->dull;
      const float t = master * s->dull;
      float y = 0.0f;
      for (int k = 0; k < 4; k++) { Mode& m = s->m[k]; const float z = m.gain * (t - m.x2) - m.a1 * m.y1 - m.a2 * m.y2; m.x2 = m.x1; m.x1 = t; m.y2 = m.y1; m.y1 = z; y += z; }
      const float a = fabsf(y); if (a > loudest) loudest = a;
      o[i] = kit::tanhFast(7.0f * (y - y * stick + stick * t));
    }
    /* A resonance retuned by octaves many times a second gains at each jump: past any level it can have, it starts over. */
    for (int k = 0; k < 4; k++) if (!(fabsf(s->m[k].y1) < 8.0f)) s->m[k].y1 = s->m[k].y2 = 0.0f;
    return loudest;
  }

  static float banded(State* s, const Band& b, float f, float* o, int n) {
    const float* p = s->p, r = s->rate.hz;
    const bool bowed = p[P_BOW] > 0.5f;
    if (f != s->tuned) {
      /* Each line is a round of its mode, less the sample a round takes to be read. A line keeps what it holds, so that a
       * bend does not cut the sound; it is emptied only when the length asked for is another note's. */
      s->tuned = f; s->modes = b.n;
      const float radius = 1.0f - 100.53096f / r;
      int at = 0;
      for (int k = 0; k < b.n; k++) {
        Mode& m = s->m[k];
        const float hz = f * b.ratio[k];
        m.size = k < 2 ? 2048 : 1024; m.at = at; at += m.size;
        const int length = (int)(r / hz + 0.5f) - 1;
        if (length < 2 || hz > 0.45f * r) { s->modes = k; break; }
        m.length = length < m.size ? length : m.size - 1;
        m.a2 = radius * radius; m.a1 = -2.0f * radius * cosf(6.2831853f * hz / r); m.b0 = 0.5f - 0.5f * m.a2;
      }
      if (s->modes < 1) s->modes = 1;
    }
    /* The decay moves what each round keeps, as STK's modulation wheel does; once let go, 60 dB in the release. */
    const float whole = 0.9f + 0.1f * kit::unit(p[P_DECAY] * 1.4142136f), off = bowed && !s->on ? -9.9658f / (p[P_RELEASE] + 0.01f) : (s->on ? 0.0f : -9.9658f / (p[P_RELEASE] + 0.01f));
    for (int k = 0; k < s->modes; k++) { Mode& m = s->m[k]; m.gain = (bowed && s->model == STRUCK ? 1.0f - 0.001f * (float)(k + 1) : b.keep[k]) * whole; if (off < 0.0f) m.gain *= kit::exp2(off * (float)(m.length + 240) / r); }
    if (s->fire && !bowed) {                                 // a blow
      const float touch = s->struck / (float)s->modes;
      const int shortest = s->m[s->modes - 1].length;
      for (int k = 0; k < s->modes; k++) {
        Mode& m = s->m[k];
        for (int j = m.length / shortest; j > 0; j--) { s->ring[m.at + m.w] = touch * b.blow[k]; m.w = (m.w + 1) & (m.size - 1); }
      }
    } else if (s->fire) {
      /* A bow alone takes two seconds to wake a bar. As it lands, the first resonance is given the note already sounding,
       * its line and its filter both, at a part of what it will hold: the bow has only to finish. A slower Rise gives less. */
      Mode& m = s->m[0];
      const float given = 0.09f / (1.0f + 4.0f * p[P_RISE]), w = 6.2831853f / (float)(m.length + 1);
      for (int j = 0; j < m.length; j++) s->ring[m.at + ((m.w - m.length + j) & (m.size - 1))] += given * sinf(w * (float)(j + 1));
      m.x1 -= given * sinf(w); m.y1 -= given * sinf(w); m.x2 -= given * sinf(2.0f * w); m.y2 -= given * sinf(2.0f * w);
    }
    s->bow.to = bowed && s->on ? 1.0f : 0.0f; s->bow.step = 1.0f / (r * ((s->on ? p[P_RISE] : p[P_RELEASE]) + 0.002f));
    const float slope = 10.0f - 6.3f * kit::unit(p[P_FORCE] + 0.5f * p[P_PRESSURE]), speed = 0.03f + 0.1f * s->struck, share = 1.0f / (float)s->modes;
    static const float LEVEL[4] = {22.0f, 9.0f, 18.0f, 7.0f};
    const float out = bowed ? 2.2f : LEVEL[s->model - STRUCK];
    float loudest = 0.0f;
    for (int i = 0; i < n; i++) {
      float in = 0.0f;
      if (s->bow.v > 0.0f || s->bow.to > 0.0f) {
        s->moving *= 0.97f * p[P_INERTIA];
        for (int k = 0; k < s->modes; k++) s->moving += 0.999f * s->m[k].last;
        const float hold = s->bow.tick(), d = speed * hold - s->moving;   // a bow half laid neither drives nor brakes fully
        float q = fabsf(d * slope) + 0.75f; q *= q; q = 1.0f / (q * q); q = q < 0.01f ? 0.01f : (q > 0.98f ? 0.98f : q);
        in = d * q * share * hold;
      }
      float y = 0.0f;
      for (int k = 0; k < s->modes; k++) {
        Mode& m = s->m[k];
        const float x = in + m.gain * m.last, z = m.b0 * (x - m.x2) - m.a1 * m.y1 - m.a2 * m.y2;
        m.x2 = m.x1; m.x1 = x; m.y2 = m.y1; m.y1 = z; y += z;
        s->ring[m.at + m.w] = z; m.last = s->ring[m.at + ((m.w - m.length) & (m.size - 1))]; m.w = (m.w + 1) & (m.size - 1);
      }
      const float a = fabsf(y); if (a > loudest) loudest = a;
      o[i] = kit::tanhFast(out * y);
    }
    return loudest;
  }
};
