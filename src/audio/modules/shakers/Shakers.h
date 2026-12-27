#pragma once
/* SHAKERS — twenty-three things that rattle, scrape and drip, after PhISEM and PhOLIES (Perry R. Cook, with Gary P. Scavone:
 * the Synthesis ToolKit). Nothing is followed bead by bead: an energy falls, chance says when two beads meet, each meeting
 * adds to a burst of noise, and the shell's resonances colour it. A note shakes; STK chose the thing by the note, a menu
 * does here, and a note held can go on shaking. */
#include "../Module.h"
#include "../Waveguide.h"

struct Shakers {
  enum { P_MODEL, P_BEANS, P_DECAY, P_SHAKE, P_TEETH, P_TUNE, P_TRACK, P_CHOKE, P_VELOCITY, P_PRESSURE, P_COUNT };
  enum { GUIRO = 19, WRENCH = 20, WATER = 21, ANGKLUNG = 22, MODELS = 23 };
  static constexpr int STEP = 32, RES = 7;
  /* How many resonances; the last filter (0 none, 1 one sample's difference, 2 two samples'); how a burst and the shaking
   * fall at 44,1 kHz; its level, its beads, how far the decay goes, how much a meeting moves the resonances. */
  struct Thing { int n, slope; float sound, system, gain, beans, scale, vary, f[RES], r[RES], g[RES]; };
  static const Thing& thing(int m) {
    static const Thing T[MODELS] = {
      {1, 1, 0.95f, 0.999f, 4.0f, 25.0f, 0.97f, 0.0f, {3200.0f}, {0.96f}, {1.0f}},  // maraca
      {1, 1, 0.96f, 0.997f, 8.0f, 512.0f, 0.97f, 0.0f, {3000.0f}, {0.7f}, {1.0f}},  // cabasa
      {1, 2, 0.96f, 0.999f, 4.0f, 64.0f, 0.94f, 0.0f, {5500.0f}, {0.6f}, {1.0f}},  // sekere
      {3, 2, 0.95f, 0.9985f, 1.0f, 32.0f, 0.95f, 0.05f, {2300.0f, 5600.0f, 8100.0f}, {0.96f, 0.99f, 0.99f}, {0.1f, 0.8f, 1.0f}},  // tambourine
      {5, 2, 0.97f, 0.9994f, 1.0f, 32.0f, 0.9f, 0.03f, {2500.0f, 5300.0f, 6500.0f, 8300.0f, 9800.0f}, {0.99f, 0.99f, 0.99f, 0.99f, 0.99f}, {1.0f, 1.0f, 1.0f, 0.5f, 0.3f}},  // sleigh
      {3, 0, 0.9f, 0.9999f, 0.4f, 1.2f, 0.7f, 0.2f, {2800.0f, 2240.0f, 3360.0f}, {0.995f, 0.995f, 0.995f}, {1.0f, 1.0f, 1.0f}},  // bamboo
      {1, 2, 0.999f, 0.999f, 0.5f, 128.0f, 0.97f, 0.0f, {4500.0f}, {0.6f}, {1.0f}},  // sandpaper
      {5, 2, 0.97f, 0.999f, 0.5f, 48.0f, 0.95f, 0.0f, {370.0f, 1025.0f, 1424.0f, 2149.0f, 3596.0f}, {0.99f, 0.992f, 0.992f, 0.992f, 0.992f}, {1.0f, 1.8f, 1.8f, 1.8f, 1.8f}},  // cokecan
      {1, 2, 0.96f, 0.998f, 6.0f, 2.0f, 0.96f, 0.0f, {5500.0f}, {0.6f}, {1.0f}},  // stix1
      {1, 1, 0.95f, 0.99806f, 4.0f, 7.0f, 0.96f, 0.0f, {800.0f}, {0.95f}, {1.0f}},  // crunch1
      {1, 2, 0.98f, 0.9965f, 4.0f, 23.0f, 0.95f, 0.11f, {6460.0f}, {0.932f}, {1.0f}},  // bigrocks
      {1, 2, 0.98f, 0.99586f, 4.0f, 1600.0f, 0.95f, 0.18f, {9000.0f}, {0.843f}, {1.0f}},  // littlerocks
      {4, 2, 0.97f, 0.9995f, 0.8f, 3.0f, 0.95f, 0.0f, {2123.0f, 4518.0f, 8856.0f, 10753.0f}, {0.997f, 0.997f, 0.997f, 0.997f}, {1.0f, 0.8f, 0.6f, 0.4f}},  // nextmug
      {7, 2, 0.97f, 0.9995f, 0.8f, 3.0f, 0.95f, 0.0f, {2123.0f, 4518.0f, 8856.0f, 10753.0f, 11000.0f, 5200.0f, 3835.0f}, {0.997f, 0.997f, 0.997f, 0.997f, 0.999f, 0.999f, 0.999f}, {1.0f, 0.8f, 0.6f, 0.4f, 1.0f, 0.8f, 0.5f}},  // penny
      {7, 2, 0.97f, 0.9995f, 0.8f, 3.0f, 0.95f, 0.0f, {2123.0f, 4518.0f, 8856.0f, 10753.0f, 5583.0f, 9255.0f, 9805.0f}, {0.997f, 0.997f, 0.997f, 0.997f, 0.9992f, 0.9992f, 0.9992f}, {1.0f, 0.8f, 0.6f, 0.4f, 1.0f, 0.8f, 0.5f}},  // nickel
      {7, 2, 0.97f, 0.9995f, 0.8f, 3.0f, 0.95f, 0.0f, {2123.0f, 4518.0f, 8856.0f, 10753.0f, 4450.0f, 4974.0f, 9945.0f}, {0.997f, 0.997f, 0.997f, 0.997f, 0.9993f, 0.9993f, 0.9993f}, {1.0f, 0.8f, 0.6f, 0.4f, 1.0f, 0.8f, 0.5f}},  // dime
      {7, 2, 0.97f, 0.9995f, 0.8f, 3.0f, 0.95f, 0.0f, {2123.0f, 4518.0f, 8856.0f, 10753.0f, 1708.0f, 8863.0f, 9045.0f}, {0.997f, 0.997f, 0.997f, 0.997f, 0.9995f, 0.9995f, 0.9995f}, {1.0f, 0.8f, 0.6f, 0.4f, 1.0f, 0.8f, 0.5f}},  // quarter
      {7, 2, 0.97f, 0.9995f, 0.8f, 3.0f, 0.95f, 0.0f, {2123.0f, 4518.0f, 8856.0f, 10753.0f, 5583.0f, 11010.0f, 1917.0f}, {0.997f, 0.997f, 0.997f, 0.997f, 0.9995f, 0.9995f, 0.9995f}, {1.0f, 0.8f, 0.6f, 0.4f, 0.7f, 0.4f, 0.3f}},  // franc
      {7, 2, 0.97f, 0.9995f, 0.8f, 3.0f, 0.95f, 0.0f, {2123.0f, 4518.0f, 8856.0f, 10753.0f, 7250.0f, 8150.0f, 10060.0f}, {0.997f, 0.997f, 0.997f, 0.997f, 0.9996f, 0.9996f, 0.9996f}, {1.0f, 0.8f, 0.6f, 0.4f, 1.0f, 1.2f, 0.7f}},  // peso
      {2, 2, 0.95f, 1.0f, 0.4f, 128.0f, 0.0f, 0.0f, {2500.0f, 4000.0f}, {0.97f, 0.97f}, {1.0f, 1.0f}},  // guiro
      {2, 2, 0.95f, 1.0f, 0.4f, 128.0f, 0.0f, 0.0f, {3200.0f, 8000.0f}, {0.99f, 0.992f}, {1.0f, 1.0f}},  // wrench
      {3, 2, 0.95f, 0.996f, 1.0f, 10.0f, 0.8f, 0.0f, {450.0f, 600.0f, 750.0f}, {0.9985f, 0.9985f, 0.9985f}, {1.0f, 1.0f, 1.0f}},  // water
      {7, 2, 0.95f, 0.9999f, 0.5f, 1.2f, 0.7f, 0.0f, {1046.6f, 1174.8f, 1397.0f, 1568.0f, 1760.0f, 2093.3f, 2350.0f}, {0.996f, 0.996f, 0.996f, 0.996f, 0.996f, 0.996f, 0.996f}, {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f}},  // angklung
    };
    return T[m];
  }
  /* What brings the twenty-three to about one level, measured on render.py. */
  static float trim(int m) { static const float L[MODELS] = {0.88f, 0.76f, 1.23f, 1.19f, 0.41f, 2.26f, 0.39f, 0.38f, 3.20f, 2.40f, 1.26f, 1.71f, 0.76f, 0.41f, 0.40f, 0.39f, 0.34f, 0.49f, 0.28f, 2.09f, 1.21f, 0.25f, 3.94f}; return L[m]; }
  struct Res { float a1, a2, y1, y2, gain, f; };
  struct State { Res v[RES]; wg::Rate rate; kit::Noise noise; float p[P_COUNT], hz, struck, energy, level, x1, x2, next, delta; int model, teeth, quiet; bool on, idle, first; };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    memset(mem, 0, sizeof(State));
    State* s = static_cast<State*>(mem);
    s->rate.at(sampleRate);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    s->noise.seed(2024);
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    memset(s->v, 0, sizeof s->v); s->energy = s->level = s->x1 = s->x2 = s->next = 0.0f; s->delta = 0.001f; s->hz = 261.63f; s->struck = 0.8f;
    s->model = -1; s->teeth = s->quiet = 0; s->on = s->first = false; s->idle = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static void shake(State* s, float a) {
    const int m = kit::option(s->p[P_MODEL], MODELS);
    if (m == GUIRO || m == WRENCH) {                         // a scrape: so many teeth, passed faster by a harder stroke
      s->teeth = (int)(s->p[P_TEETH] + 0.5f); s->delta = (m == GUIRO ? 0.0001f : 0.00015f) * (4.0f + 28.0f * a) * s->rate.k; s->energy = 1.0f;
    } else s->energy = a > s->energy ? a : s->energy + 0.1f * a > 1.0f ? 1.0f : s->energy + 0.1f * a;
    s->struck = a; s->first = true; s->idle = false; s->quiet = 0;
  }
  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f || !(freq > 0.0f)) { s->on = false; if (s->p[P_CHOKE] > 0.5f) { s->energy = 0.0f; s->teeth = 0; } return; }
    s->hz = freq; s->on = true; s->next = 1.0f;
    shake(s, 1.0f + (kit::unit(gain) - 1.0f) * s->p[P_VELOCITY]);
  }
  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    if (s->idle) { memset(out[0], 0, sizeof(float) * (size_t)frames); return; }
    for (int at = 0; at < frames; at += STEP) render(s, out[0] + at, frames - at < STEP ? frames - at : STEP);
  }
  static float turnCos(float f) { return kit::sinTurn(kit::wrap(0.25f + kit::clamp(f, 0.0f, 0.49f))); }

  static void render(State* s, float* o, int n) {
    const float* p = s->p;
    const int model = kit::option(p[P_MODEL], MODELS);
    const Thing& t = thing(model);
    const float r = s->rate.hz, inv = 1.0f / r;
    if (model != s->model) {
      s->model = model; memset(s->v, 0, sizeof s->v); s->level = 0.0f;
      for (int k = 0; k < t.n; k++) { s->v[k].f = t.f[k]; s->v[k].gain = model == WATER ? 0.0f : t.g[k]; }
    }
    /* Held, it is shaken again so many times a second; the pressure of the key shakes it too. */
    if (s->on && p[P_SHAKE] > 0.0f && (s->next -= p[P_SHAKE] * inv * (float)n) <= 0.0f) { s->next += 1.0f; shake(s, s->struck * (0.85f + 0.15f * s->noise.next())); }
    if (s->on && p[P_PRESSURE] > 0.0f && s->energy < p[P_PRESSURE]) s->energy += 0.02f * (p[P_PRESSURE] - s->energy);
    const float move = kit::exp2(p[P_TUNE] * (1.0f / 12.0f)) * (p[P_TRACK] > 0.0f ? expf(p[P_TRACK] * logf(s->hz * 0.00382225f)) : 1.0f);
    const float beans = p[P_BEANS] == 0.5f ? t.beans : 2.0f * p[P_BEANS] * t.beans + 1.1f;
    const float level = logf(beans > 1.05f ? beans : 1.05f) * t.gain / beans * trim(model), chance = beans * (1.0f / 1024.0f) * s->rate.k;
    const float system = s->rate.decay(t.system + 2.0f * (p[P_DECAY] - 0.5f) * t.scale * (1.0f - t.system)), sound = s->rate.decay(t.sound);
    float radius[RES];
    for (int k = 0; k < t.n; k++) {
      Res& v = s->v[k]; radius[k] = 1.0f - (1.0f - t.r[k]) * s->rate.k; v.a2 = radius[k] * radius[k];
      if (t.vary == 0.0f && model != WATER) v.f = t.f[k];
      v.a1 = -2.0f * radius[k] * turnCos(v.f * move * inv);
    }
    const bool scraped = model == GUIRO || model == WRENCH;
    float loudest = 0.0f;
    for (int i = 0; i < n; i++) {
      float in = 0.0f; int tube = -1;
      if (scraped) {
        if (s->teeth > 0) {
          s->energy -= s->delta + 0.002f * s->energy * s->rate.k;
          if (s->energy < 0.0f) { s->energy = 1.0f; s->teeth--; }
          if (chanceOf(s) < chance) s->level += s->energy * s->energy;
          in = s->level * s->noise.next() * s->energy;
        }
      } else if (s->energy > 0.001f) {
        s->energy *= system;
        if (model == WATER) { drop(s, t, beans, radius, move * inv); in = s->level; }
        else if (chanceOf(s) < chance) {
          s->level += s->energy; in = s->level;
          if (t.vary > 0.0f) for (int k = model == 3 ? 1 : 0; k < t.n; k++) { Res& v = s->v[k]; v.f = t.f[k] * (1.0f + t.vary * s->noise.next()); v.a1 = -2.0f * radius[k] * turnCos(v.f * move * inv); }
          if (model == ANGKLUNG) tube = (int)(chanceOf(s) * 6.99f);
        }
      }
      s->level *= sound;
      float y = 0.0f;
      for (int k = 0; k < t.n; k++) {
        Res& v = s->v[k];
        const float x = model == ANGKLUNG && k != tube ? 0.0f : in * v.gain * level, z = x - v.a1 * v.y1 - v.a2 * v.y2;
        v.y2 = v.y1; v.y1 = z; y += z;
      }
      const float e = t.slope == 0 ? y : t.slope == 1 ? y - s->x1 : y - s->x2;
      s->x2 = s->x1; s->x1 = y;
      o[i] = 0.95f * kit::tanhFast(0.7f * e);                // chance alone sets the peaks: they are rounded
      const float a = fabsf(e); if (a > loudest) loudest = a;
    }
    const bool over = scraped ? s->teeth <= 0 : s->energy <= 0.001f;
    if (over && loudest < 3e-5f) { if ((s->quiet += n) > (int)(0.1f * r) && !(s->on && p[P_SHAKE] > 0.0f) && !(s->on && p[P_PRESSURE] > 0.0f)) s->idle = true; } else s->quiet = 0;
  }
  static float chanceOf(State* s) { return 0.5f + 0.5f * s->noise.next(); }
  /* A drop: one of three bubbles, its pitch rising as it closes. */
  static void drop(State* s, const Thing& t, float drops, const float* radius, float inv) {
    if (s->first || chanceOf(s) * 32767.0f < drops * s->rate.k) {   // a shake always lets one go
      s->first = false; s->level = s->energy;
      const int k = (int)(chanceOf(s) * 2.99f);
      static const float AT[3] = {0.75f, 1.0f, 1.25f};
      const int to = s->v[k].gain == 0.0f ? k : 2;
      if (s->v[to].gain == 0.0f) { s->v[to].f = t.f[1] * (AT[to] + 0.25f * s->noise.next()); s->v[to].gain = fabsf(s->noise.next()); }
    }
    for (int k = 0; k < 3; k++) {
      Res& v = s->v[k];
      v.gain *= radius[k];
      if (v.gain > 0.001f) { v.f *= 1.0001f; v.a1 = -2.0f * radius[k] * turnCos(v.f * inv); } else v.gain = 0.0f;
    }
  }
};
