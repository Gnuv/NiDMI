#pragma once
/* ORGAN — a tonewheel organ and its rotary cabinet, one instance that hears the keys (Module.h, MIDI_PARAM).
 *
 * From roto (Peter Teichman, MIT: LICENSE): the frequencies of the 91 wheels, the wheel of each key and drawbar with its
 * foldback, the wheels' levels, the resistances that thin the low keys. Written for the card: a wheel is two
 * multiplications a frame and only those that sound turn; the nine contacts of a key close one after another, which is
 * the click; the percussion (one trigger, until every key is up), the scanner vibrato, the preamplifier, the cabinet. */
#include "../Module.h"
#include "../VoiceKit.h"
#include "Rotary.h"

struct Organ {
  enum { P_BAR, P_CLICK = P_BAR + 9, P_LEAK, P_PERC, P_PERC_VOL, P_PERC_FAST, P_PERC_THIRD, P_VIBRATO, P_SWELL, P_DRIVE,
         P_ROTOR, P_SLOW, P_FAST, P_INERTIA, P_BALANCE, P_WIDTH, P_DOPPLER, P_TUNING, P_MIDI, P_COUNT };
  static constexpr int KEYS = 61, FIRST = 36, WHEELS = 92, TICK = Rotary::TICK, LINE = 128;
  struct Wheel { float s, c, e, g, to, p, pTo; };
  struct State {
    Rotary rotary;
    Wheel wheel[WHEELS];
    float p[P_COUNT], line[LINE];
    float rate, scan, perc, percK, dcX, dcY, tone, swell, drive;
    uint8_t level[KEYS][9];                       // wire and wheel of each key and drawbar, in 1/32
    uint8_t closed[KEYS], order[KEYS];            // contacts closed; the order they close in
    uint8_t down[KEYS], held[KEYS];               // the key; what the sustain pedal keeps
    uint32_t w;
    int keys, quiet;
    bool pedal, dirty, idle;
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static float wheelHz(int t) {                   // 1..91: the gears of the generator
    static const float low[12] = {32.6923f, 34.6341f, 36.7123f, 38.8889f, 41.2f, 43.6364f, 46.25f, 49.0f, 51.8919f, 55.0f, 58.2609f, 61.7143f};
    static const float top[7] = {4189.0909f, 4440.0f, 4704.0f, 4981.6216f, 5280.0f, 5593.0435f, 5924.5714f};
    return t > 84 ? top[t - 85] : low[(t - 1) % 12] * (float)(1 << ((t - 1) / 12));
  }
  static int wheelOf(int key, int bar) {          // key 0..60
    static const uint8_t up[9] = {0, 19, 12, 24, 31, 36, 40, 43, 48};
    int t = key + 1 + up[bar];
    while (t < 13) t += 12;
    while (t > 91) t -= 12;
    return t;
  }
  static float wheelLevel(int t) {                // volts, peak to peak
    return t < 25 ? 15.0f - 0.33f * (float)(t - 13) : (t < 37 ? 11.0f : (t < 73 ? 11.0f + 0.25f * (float)(t - 36) : (t < 86 ? 20.0f : 20.0f - 0.33f * (float)(t - 85))));
  }
  static float wire(int key, int bar) {           // ohms: { up to this key, this wire }
    static const uint8_t T[9][12] = {
      {10, 100, 16, 50, 24, 34, 36, 24, 48, 15, 99, 10}, {14, 34, 38, 24, 49, 15, 99, 10}, {15, 50, 23, 34, 37, 24, 49, 15, 99, 10},
      {13, 34, 39, 24, 99, 34}, {12, 10, 20, 15, 40, 24, 52, 34, 99, 50}, {11, 10, 20, 15, 41, 24, 55, 34, 99, 50},
      {18, 10, 42, 24, 51, 34, 99, 50}, {43, 24, 48, 34, 99, 50}, {43, 24, 99, 50}};
    const uint8_t* t = T[bar];
    while (key + 1 > t[0]) t += 2;
    return (float)t[1];
  }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = static_cast<State*>(mem);
    memset(s, 0, sizeof *s);
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    kit::Noise r; r.seed(7);
    for (int k = 0; k < KEYS; k++) {
      s->order[k] = (uint8_t)(9.0f * 0.4999f * (1.0f + r.next()));
      for (int b = 0; b < 9; b++) {
        const float g = 32.0f * wheelLevel(wheelOf(k, b)) * 1.6f / wire(k, b);
        s->level[k][b] = (uint8_t)(g > 255.0f ? 255.0f : g);
      }
    }
    clear(s);
    return s;
  }
  static void tune(State* s) {
    const float by = kit::exp2(s->p[P_TUNING] * (1.0f / 1200.0f)) * 3.14159265f / s->rate;
    for (int t = 13; t < WHEELS; t++) s->wheel[t].e = 2.0f * sinf(wheelHz(t) * by);
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->rotary.init(s->rate);
    memset(s->line, 0, sizeof s->line); memset(s->closed, 0, sizeof s->closed); memset(s->down, 0, sizeof s->down); memset(s->held, 0, sizeof s->held);
    for (int t = 0; t < WHEELS; t++) { Wheel& x = s->wheel[t]; x.g = x.to = x.p = x.pTo = 0.0f; x.s = 0.0f; x.c = 1.0f; }
    tune(s);
    s->scan = s->perc = s->dcX = s->dcY = s->tone = 0.0f; s->percK = 1.0f;
    s->swell = s->p[P_SWELL]; s->drive = s->p[P_DRIVE];
    s->w = 0; s->keys = s->quiet = 0; s->pedal = false; s->dirty = false; s->idle = true;
  }
  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    if (i >= P_COUNT) return;
    if (i == P_MIDI) { if (v > 0.0f) hear(s, kit::midi(v)); return; }
    s->p[i] = v;
    if (i == P_TUNING) tune(s);
    if (i < P_VIBRATO) s->dirty = true;
  }
  static void note(void*, float, float, float) {}                          // it hears the messages (hear)

  static void hear(State* s, kit::Midi m) {
    if (m.kind == 0x90 || m.kind == 0x80) {
      int k = (int)m.a - FIRST;                                            // a key past the manual plays its octave
      while (k < 0) k += 12;
      while (k >= KEYS) k -= 12;
      if (m.kind == 0x90 && m.b) {
        if (!s->keys) { s->perc = 1.0f; s->percK = expf(-6.9f * (float)TICK / (s->rate * (s->p[P_PERC_FAST] > 0.5f ? 0.35f : 1.6f))); }
        if (!s->down[k]) s->keys++;
        s->down[k] = 1; s->held[k] = 0;
      } else if (s->down[k]) { s->down[k] = 0; s->keys--; if (s->pedal) s->held[k] = 1; }
      s->dirty = true; s->idle = false; s->quiet = 0;
    } else if (m.kind == 0xB0 && m.a == 64) {
      s->pedal = m.b >= 64;
      if (!s->pedal) { memset(s->held, 0, sizeof s->held); s->dirty = true; }
    } else if (m.kind == 0xB0 && (m.a == 120 || m.a == 123)) {
      memset(s->held, 0, sizeof s->held); memset(s->down, 0, sizeof s->down); s->keys = 0; s->dirty = true;
    }
  }

  /* The keys to the wheels: once a tick, and only while something moves. */
  static void patch(State* s) {
    static const float STEP[9] = {0.0f, 0.088f, 0.125f, 0.177f, 0.25f, 0.354f, 0.5f, 0.707f, 1.0f};     // 3 dB each
    float bar[9];
    const bool perc = s->p[P_PERC] > 0.5f;
    for (int b = 0; b < 9; b++) {
      const float v = kit::clamp(s->p[P_BAR + b], 0.0f, 8.0f); const int k = (int)v;
      bar[b] = (STEP[k] + (k < 8 ? (v - (float)k) * (STEP[k + 1] - STEP[k]) : 0.0f)) * (1.0f / 32.0f);
      if (perc && s->p[P_PERC_VOL] < 0.5f) bar[b] *= 0.7f;                  // « Normal » steps the drawbars back
    }
    if (perc) bar[8] = 0.0f;                                                // the percussion takes the 1' contact
    for (int t = 13; t < WHEELS; t++) s->wheel[t].to = s->wheel[t].pTo = 0.0f;
    bool moving = false;
    const int tap = s->p[P_PERC_THIRD] > 0.5f ? 4 : 3;
    for (int k = 0; k < KEYS; k++) {
      const uint8_t want = s->down[k] || s->held[k] ? 9 : 0;
      uint8_t& c = s->closed[k];
      if (!want && !c) continue;
      if (c < want) c = (uint8_t)(c + 2 > 9 ? 9 : c + 2); else if (c > want) c = (uint8_t)(c < 2 ? 0 : c - 2);
      if (c != want) moving = true;
      for (int i = 0; i < c; i++) {
        const int b = (s->order[k] + i * 4) % 9;
        s->wheel[wheelOf(k, b)].to += bar[b] * (float)s->level[k][b];
      }
      if (perc && c == 9) s->wheel[wheelOf(k, tap)].pTo += (float)s->level[k][tap] * (1.0f / 32.0f);
    }
    if (const float leak = 0.03f * s->p[P_LEAK]; leak > 0.0f) {             // the neighbours of a wheel, through the coils
      float before = 0.0f;
      for (int t = 13; t < WHEELS; t++) {
        const float own = s->wheel[t].to, after = t + 1 < WHEELS ? s->wheel[t + 1].to : 0.0f;
        s->wheel[t].to = own + leak * (before + after);
        before = own;
      }
    }
    s->dirty = moving;
  }

  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    if (s->idle) { memset(out[0], 0, sizeof(float) * (size_t)frames); memset(out[1], 0, sizeof(float) * (size_t)frames); return; }
    const float click = s->p[P_CLICK], follow = 0.15f + 0.85f * click * click;
    const float percLevel = s->p[P_PERC] > 0.5f ? (s->p[P_PERC_VOL] > 0.5f ? 0.45f : 0.8f) : 0.0f;
    const int vib = kit::option(s->p[P_VIBRATO], 7), rotor = kit::option(s->p[P_ROTOR], 4);
    static const float DEPTH[4] = {0.0f, 0.00035f, 0.00062f, 0.0011f};
    const float swing = 0.5f * DEPTH[(vib + 1) / 2] * s->rate;
    const bool chorus = vib && !(vib & 1);
    float loudest = 0.0f;
    for (int at = 0; at < frames; at += TICK) {
      const int n = frames - at < TICK ? frames - at : TICK;
      const float per = 1.0f / (float)n;
      if (s->dirty) patch(s);
      float dry[TICK] = {0}, hit[TICK] = {0};
      const bool struck = percLevel > 0.0f && s->perc > 1e-4f;
      for (int t = 13; t < WHEELS; t++) {
        Wheel& x = s->wheel[t];
        if (x.to == 0.0f && x.pTo == 0.0f && x.g < 1e-5f && x.p < 1e-5f) { x.g = x.p = 0.0f; continue; }
        const float dg = (x.to - x.g) * follow * per, dp = (x.pTo - x.p) * per;
        float a = x.s, c = x.c, g = x.g;
        if (struck && (x.p > 0.0f || dp != 0.0f)) {
          float p = x.p;
          for (int i = 0; i < n; i++) { a += x.e * c; c -= x.e * a; g += dg; p += dp; dry[i] += a * g; hit[i] += a * p; }
        } else for (int i = 0; i < n; i++) { a += x.e * c; c -= x.e * a; g += dg; dry[i] += a * g; }
        x.s = a; x.c = c; x.g = g; x.p += dp * (float)n;
      }
      const float percNext = s->perc * s->percK, dPerc = (percNext - s->perc) * per * percLevel, swell = s->p[P_SWELL], dSwell = (swell - s->swell) * per;
      const float drive = s->p[P_DRIVE], dDrive = (drive - s->drive) * per;
      float perc = s->perc * percLevel;
      // the scanner: a delay line, its tap going to and fro 6.9 times a second
      const float was = tri(s->scan) * swing; s->scan = kit::wrap(s->scan + 6.87f * (float)n / s->rate);
      const float is = tri(s->scan) * swing, dTap = (is - was) * per; float tapAt = was;
      for (int i = 0; i < n; i++, s->w++) {
        float x = dry[i];
        s->line[s->w & (LINE - 1)] = x;
        if (vib) {
          tapAt += dTap;
          const float d = swing + tapAt; const int k = (int)d; const float f = d - (float)k;
          const float a = s->line[(s->w - (uint32_t)k) & (LINE - 1)], v = a + f * (s->line[(s->w - (uint32_t)k - 1u) & (LINE - 1)] - a);
          x = chorus ? 0.65f * (x + v) : v;
        }
        perc += dPerc; s->swell += dSwell; s->drive += dDrive;
        x = 0.1f * (x + perc * hit[i]) * s->swell * (1.0f + 11.0f * s->drive * s->drive);
        // the valves: rounder on one side, then what that leaves of a steady level taken off
        x += 0.12f * s->drive * x * x;
        const float y = kit::tanhFast(x) * (1.0f - 0.35f * s->drive);
        s->dcY = y - s->dcX + 0.9985f * s->dcY; s->dcX = y;
        dry[i] = 1.4f * s->dcY;
        const float m = s->dcY < 0.0f ? -s->dcY : s->dcY; if (m > loudest) loudest = m;
      }
      s->perc = percNext; s->swell = swell; s->drive = drive;
      if (rotor) {
        const float b = s->p[P_BALANCE];
        s->rotary.run(dry, out[0] + at, out[1] + at, n, rotor - 1, s->p[P_SLOW], s->p[P_FAST], s->p[P_INERTIA], s->p[P_WIDTH], s->p[P_DOPPLER], 1.0f,
                      b < 0.5f ? 2.0f * b : 1.0f, b > 0.5f ? 2.0f - 2.0f * b : 1.0f);
      } else for (int i = 0; i < n; i++) out[0][at + i] = out[1][at + i] = 0.8f * dry[i];
    }
    s->quiet = !s->keys && !s->pedal && loudest < 2e-5f ? s->quiet + frames : 0;
    if (s->quiet > (int)(0.05f * s->rate)) { s->idle = true; s->rotary.silence(); }
  }
  static float tri(float t) { return t < 0.5f ? 4.0f * t - 1.0f : 3.0f - 4.0f * t; }
};
