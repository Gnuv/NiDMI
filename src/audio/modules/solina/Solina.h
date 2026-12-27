#pragma once
/* SOLINA — a string ensemble of 1974: every key sounds, twelve notes divided down, six stops, three bucket-brigade
 * lines that make a section of it. One instance that hears the keys (Module.h, MIDI_PARAM).
 *
 * The ensemble is the one of string-machine (Jean Pierre Cimalando, Boost: LICENSE): 5 ms ± 1, two low-frequency
 * oscillators of three phases, its two sums of the lines, left and right. Ours: the divider — twelve phases, an octave
 * is a shift, so the octaves of a note never beat —, the keyers, the stops (fixed filters over all the keys at once). */
#include "../Module.h"
#include "../VoiceKit.h"

struct Solina {
  enum { P_CONTRABASS, P_CELLO, P_VIOLA, P_VIOLIN, P_TRUMPET, P_HORN, P_SPLIT, P_CRESCENDO, P_SUSTAIN, P_BRIGHT, P_WOBBLE,
         P_ENSEMBLE, P_SLOW, P_SLOW_DEPTH, P_FAST, P_FAST_DEPTH, P_WIDTH, P_TUNING, P_MIDI, P_COUNT };
  static constexpr int VOICES = 16, TICK = 16, LINE = 512;                 // LINE: 10 ms at 48 kHz
  struct Voice { float v; uint8_t note; bool down, held; };
  struct State {
    float p[P_COUNT], rate, line[LINE], lp1, lp2, wet;
    uint32_t phase[12], step[12];
    float drift[12];
    Voice voice[VOICES];
    kit::Svf bassLow, celloBand, viola, violin, trumpet, horn;
    float gBass, gCello, gViola, gViolin, gTrumpet, gHorn, darkK, shelfK, shelf;
    kit::Ramp stop[6];
    float slow, fast;
    kit::Noise noise;
    uint32_t w;
    int quiet;
    bool pedal, idle;
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = static_cast<State*>(mem);
    memset(s, 0, sizeof *s);
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    const float inv = 1.0f / s->rate;
    s->gBass = kit::tanPi(320.0f * inv); s->gCello = kit::tanPi(620.0f * inv); s->gViola = kit::tanPi(1150.0f * inv);
    s->gViolin = kit::tanPi(1900.0f * inv); s->gTrumpet = kit::tanPi(1250.0f * inv); s->gHorn = kit::tanPi(520.0f * inv);
    s->darkK = 1.0f - expf(-6.28318531f * 9000.0f * inv); s->shelfK = 1.0f - expf(-6.28318531f * 1500.0f * inv);
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->noise.seed(1974);
    for (int i = 0; i < 12; i++) { s->phase[i] = (uint32_t)(int32_t)(s->noise.next() * 2.0e9f); s->drift[i] = 0.0f; }
    for (Voice& v : s->voice) { v.v = 0.0f; v.note = 0; v.down = v.held = false; }
    for (int i = 0; i < 6; i++) s->stop[i].at(s->p[i]);
    s->slow = s->fast = 0.0f; s->wet = s->p[P_ENSEMBLE] > 0.5f ? 1.0f : 0.0f;
    s->pedal = false;
    hush(s); tune(s);
  }
  static void hush(State* s) {
    s->bassLow.clear(); s->celloBand.clear(); s->viola.clear(); s->violin.clear(); s->trumpet.clear(); s->horn.clear();
    memset(s->line, 0, sizeof s->line);
    s->lp1 = s->lp2 = s->shelf = 0.0f; s->quiet = 0; s->idle = true;
  }
  /* The step of the twelve notes, two octaves below MIDI 0's: a note is its step shifted. */
  static void tune(State* s) {
    for (int i = 0; i < 12; i++)
      s->step[i] = (uint32_t)(kit::noteHz((float)(i - 12) + 0.01f * s->p[P_TUNING] + 0.25f * s->p[P_WOBBLE] * s->drift[i]) * 4294967296.0f / s->rate);
  }
  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    if (i >= P_COUNT) return;
    if (i == P_MIDI) { if (v > 0.0f) hear(s, kit::midi(v)); return; }
    s->p[i] = v;
    if (i == P_TUNING) tune(s);
  }
  static void note(void*, float, float, float) {}                          // it hears the messages (hear)

  static void hear(State* s, kit::Midi m) {
    if (m.kind == 0x90 && m.b) {
      Voice* to = nullptr;
      for (Voice& v : s->voice) if (v.note == m.a && (v.v > 0.0f || v.down)) { to = &v; break; }
      if (!to) { float least = 1e9f; for (Voice& v : s->voice) { const float x = v.v + (v.down ? 10.0f : 0.0f); if (x < least) { least = x; to = &v; } } to->v = 0.0f; }
      to->note = m.a; to->down = true; to->held = false;
      s->idle = false; s->quiet = 0;
    } else if (m.kind == 0x90 || m.kind == 0x80) {
      for (Voice& v : s->voice) if (v.down && v.note == m.a) { v.down = false; v.held = s->pedal; }
    } else if (m.kind == 0xB0 && m.a == 64) {
      s->pedal = m.b >= 64;
      if (!s->pedal) for (Voice& v : s->voice) v.held = false;
    } else if (m.kind == 0xB0 && (m.a == 120 || m.a == 123)) for (Voice& v : s->voice) v.down = v.held = false;
  }
  static float saw(uint32_t p, float dt, float inv) {
    const float t = (float)p * 2.32830643e-10f;
    return 2.0f * t - 1.0f - kit::blep(t < 1.0f ? t : 0.0f, dt, inv);
  }

  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    if (s->idle) { memset(out[0], 0, sizeof(float) * (size_t)frames); memset(out[1], 0, sizeof(float) * (size_t)frames); return; }
    if (s->p[P_WOBBLE] > 0.0f) {                                            // twelve oscillators, none quite steady
      const float k = (float)frames / s->rate;
      for (int i = 0; i < 12; i++) s->drift[i] += -1.5f * k * s->drift[i] + 1.7f * sqrtf(k) * s->noise.next();
      tune(s);
    }
    const float whole = 1.0f / (float)frames;
    for (int i = 0; i < 6; i++) s->stop[i].to(s->p[i], whole);
    const float up = 1.0f - expf(-2.2f * (float)TICK * 1000.0f / (s->rate * s->p[P_CRESCENDO]));
    const float off = 1.0f - expf(-4.6f * (float)TICK * 1000.0f / (s->rate * s->p[P_SUSTAIN]));
    const float bright = s->p[P_BRIGHT], width = s->p[P_WIDTH], ms = 0.001f * s->rate;
    const int split = (int)s->p[P_SPLIT];
    float loudest = 0.0f;
    for (int at = 0; at < frames; at += TICK) {
      const int n = frames - at < TICK ? frames - at : TICK;
      const float per = 1.0f / (float)n;
      float b16[TICK] = {0}, b8[TICK] = {0}, t8[TICK] = {0}, t4[TICK] = {0};
      for (Voice& v : s->voice) {
        const bool on = v.down || v.held;
        if (!on && v.v <= 0.0f) continue;
        float to = v.v + ((on ? 1.02f : -0.001f) - v.v) * (on ? up : off);  // from above and below: it arrives
        if (to > 1.0f) to = 1.0f; else if (to < 0.0f) to = 0.0f;
        const float d = (to - v.v) * per;
        const int pc = v.note % 12, oct = v.note / 12;
        const uint32_t step = s->step[pc] << oct;                           // 16'
        uint32_t p = s->phase[pc] << oct;
        const float dt = (float)step * 2.32830643e-10f, inv = 1.0f / dt;
        float g = v.v;
        if (v.note < split) for (int i = 0; i < n; i++) { p += step; g += d; b16[i] += g * saw(p, dt, inv); b8[i] += g * saw(p << 1, 2.0f * dt, 0.5f * inv); }
        else for (int i = 0; i < n; i++) { p += step; g += d; t8[i] += g * saw(p << 1, 2.0f * dt, 0.5f * inv); t4[i] += g * saw(p << 2, 4.0f * dt, 0.25f * inv); }
        v.v = to;
      }
      for (int i = 0; i < 12; i++) s->phase[i] += s->step[i] * (uint32_t)n;
      // the two oscillators of the ensemble, three phases each: a delay for each line
      const float sd = s->p[P_SLOW_DEPTH], fd = 0.22f * s->p[P_FAST_DEPTH];
      float tap[3], dTap[3];
      for (int l = 0; l < 3; l++) tap[l] = lag(s, l, sd, fd, ms);
      s->slow = kit::wrap(s->slow + s->p[P_SLOW] * (float)n / s->rate); s->fast = kit::wrap(s->fast + s->p[P_FAST] * (float)n / s->rate);
      for (int l = 0; l < 3; l++) dTap[l] = (lag(s, l, sd, fd, ms) - tap[l]) * per;
      const float dWet = ((s->p[P_ENSEMBLE] > 0.5f ? 1.0f : 0.0f) - s->wet) * 0.05f * per;
      for (int i = 0; i < n; i++, s->w++) {
        const float gb = s->stop[0].next(), gc = s->stop[1].next(), gva = s->stop[2].next(), gvn = s->stop[3].next(), gt = s->stop[4].next(), gh = s->stop[5].next();
        s->bassLow.run(b16[i], s->gBass, 1.0f);
        s->celloBand.run(b8[i], s->gCello, 1.3f);
        s->viola.run(t8[i], s->gViola, 1.2f);
        s->violin.run(t4[i], s->gViolin, 1.1f);
        s->trumpet.run(t8[i], s->gTrumpet, 0.42f);
        s->horn.run(t8[i], s->gHorn, 0.9f);
        float x = gb * 0.9f * s->bassLow.lp + gc * (0.8f * s->celloBand.bp + 0.35f * s->celloBand.hp) + gva * (s->viola.hp + 0.7f * s->viola.bp)
                + gvn * (s->violin.hp + 0.6f * s->violin.bp) + gt * (0.55f * s->trumpet.bp + 0.12f * t8[i]) + gh * 0.9f * s->horn.lp;
        x += 1e-15f;                                                        // no denormals in the tail
        s->shelf += (x - s->shelf) * s->shelfK;
        x = 0.22f * (x + bright * (x - s->shelf) * (bright > 0.0f ? 1.6f : 0.85f));
        s->lp1 += (x - s->lp1) * s->darkK; s->lp2 += (s->lp1 - s->lp2) * s->darkK;                       // before the buckets
        s->line[s->w & (LINE - 1)] = s->lp2;
        float a[3];
        for (int l = 0; l < 3; l++) {
          tap[l] += dTap[l];
          const int k = (int)tap[l]; const float f = tap[l] - (float)k;
          const float y = s->line[(s->w - (uint32_t)k) & (LINE - 1)];
          a[l] = y + f * (s->line[(s->w - (uint32_t)k - 1u) & (LINE - 1)] - y);
        }
        s->wet += dWet;
        const float sum = 0.7f * (a[0] - a[2]), side = 0.7f * a[1], dry = (1.0f - s->wet) * x;
        const float mid = sum + (1.0f - width) * side;
        float l = dry + s->wet * (mid + width * side), r = dry + s->wet * (mid - width * side);
        out[0][at + i] = l; out[1][at + i] = r;
        l = l < 0.0f ? -l : l; if (l > loudest) loudest = l;
      }
    }
    bool any = false;
    for (const Voice& v : s->voice) if (v.down || v.held || v.v > 0.0f) any = true;
    s->quiet = !any && loudest < 2e-5f ? s->quiet + frames : 0;
    if (s->quiet > (int)(0.03f * s->rate)) hush(s);
  }
  static float lag(const State* s, int l, float slow, float fast, float ms) {
    static const float THIRD[3] = {0.0f, 0.33333333f, 0.66666667f};
    const float m = slow * kit::sinTurn(kit::wrap(s->slow + THIRD[l])) + fast * kit::sinTurn(kit::wrap(s->fast + THIRD[l]));
    return (5.0f + 1.4f * m) * ms;
  }
};
