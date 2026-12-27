#pragma once
/* DX7 — Yamaha's FM synthesizer (1983): six operators, thirty-two algorithms, one note a voice.
 *
 * The voice is Plaits' (dx7_voice.h, fm/: Émilie Gillet, MIT), its three banks too. What is ours: a program edited by
 * offsets, as one plays it (level and ratio of each operator, algorithm, feedback, speeds of the envelopes, LFO), and a
 * cartridge — a .syx of 32 voices, /dx7/<name>.syx on the SD, that the card hands over (nidmi_inst_data, Imports.cpp).
 * Without one, its thirty-two places play the DX7's « INIT VOICE », a sine. */
#include "../Module.h"
#include "../VoiceKit.h"
#include <new>
#include "plaits/dsp/fm/algorithms.h"
#include "plaits/dsp/fm/lfo.h"
#include "plaits/resources.h"
#include "dx7_voice.h"

extern "C" const void* nidmi_inst_data(uint32_t* bytes);

struct Dx7 {
  enum { P_PATCH, P_ALGORITHM, P_FEEDBACK, P_LEVEL, P_RATIO = P_LEVEL + 6, P_MOD = P_RATIO + 6, P_MOD_ATTACK, P_MOD_DECAY, P_ATTACK, P_DECAY, P_RELEASE,
         P_LFO_WAVE, P_LFO_SPEED, P_LFO_PITCH, P_LFO_AMP, P_VELOCITY, P_TUNE, P_BEND, P_BEND_RANGE, P_PRESSURE, P_COUNT };
  static constexpr int MAX = 128, STEP = 32;
  struct State {
    plaits::fm::Algorithms<6> algorithms;
    nidmi_dx7::Voice<6> voice;
    plaits::fm::Lfo lfo;
    plaits::fm::Patch patch, played;
    float p[P_COUNT], buf[3][STEP];
    float note, velocity, bend, rate;
    const void* data;
    int quiet;
    bool gate, retrigger, idle, edited;
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    memset(mem, 0, sizeof(State));
    State* s = new (mem) State;
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    s->algorithms.Init();
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->voice.Init(&s->algorithms, s->rate);
    s->lfo.Init(s->rate);
    s->note = 60.0f; s->velocity = 0.8f; s->bend = 0.0f; s->data = nullptr; s->quiet = 0;
    s->gate = s->retrigger = false; s->idle = true;
    load(s); edit(s);
  }
  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    if (i >= P_COUNT) return;
    if (s->p[i] == v) return;
    s->p[i] = v;
    if (i < P_MOD || (i > P_MOD && i < P_VELOCITY)) s->edited = true;
  }
  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f) { s->gate = false; return; }
    if (!(freq > 0.0f)) return;
    s->note = 69.0f + 12.0f * log2f(freq * (1.0f / 440.0f));
    s->velocity = kit::unit(gain);
    s->retrigger = s->gate || !s->idle;
    s->gate = true; s->idle = false; s->quiet = 0;
    load(s); edit(s);
    s->lfo.Reset();
  }

  /* The program: a bank of Plaits, the cartridge, or the DX7's initial voice. */
  static void load(State* s) {
    const int n = kit::option(s->p[P_PATCH], 128);
    if (n < 96) { s->patch.Unpack(plaits::fm_patches_table[n >> 5] + (n & 31) * plaits::fm::Patch::SYX_SIZE); return; }
    uint32_t size = 0;
    const uint8_t* d = static_cast<const uint8_t*>(nidmi_inst_data(&size));
    if (d && size >= 4102 && d[0] == 0xF0 && d[1] == 0x43 && d[3] == 0x09) { d += 6; size -= 6; }   // its header: 32 voices
    if (d && size >= 4096 && !(d[0] & 0x80)) { s->patch.Unpack(d + (n - 96) * plaits::fm::Patch::SYX_SIZE); return; }
    memset(&s->patch, 0, sizeof s->patch);
    for (int i = 0; i < 6; i++) {
      plaits::fm::Patch::Operator& o = s->patch.op[i];
      for (int k = 0; k < 4; k++) { o.envelope.rate[k] = 99; o.envelope.level[k] = k < 3 ? 99 : 0; }
      o.coarse = 1; o.detune = 7; o.level = i == 5 ? 99 : 0;
    }
    for (int k = 0; k < 4; k++) { s->patch.pitch_envelope.rate[k] = 99; s->patch.pitch_envelope.level[k] = 50; }
    s->patch.reset_phase = 1; s->patch.transpose = 24; s->patch.modulations.rate = 35; s->patch.active_operators = 0x3F;
  }
  static uint8_t moved(uint8_t v, float by, int top = 99) { const int x = (int)v + (int)(by + (by < 0.0f ? -0.5f : 0.5f)); return (uint8_t)(x < 0 ? 0 : (x > top ? top : x)); }
  /* The settings over the program. Longer is slower: a DX7 counts rates. */
  static void edit(State* s) {
    s->edited = false;
    s->played = s->patch;
    plaits::fm::Patch& t = s->played;
    if (const int a = kit::option(s->p[P_ALGORITHM], 33)) t.algorithm = (uint8_t)(a - 1);
    t.feedback = moved(t.feedback, s->p[P_FEEDBACK], 7);
    for (int i = 0; i < 6; i++) {                                    // the cartridge begins with the sixth operator
      plaits::fm::Patch::Operator& o = t.op[i];
      const int n = 5 - i;
      o.level = moved(o.level, s->p[P_LEVEL + n]);
      if (const int r = kit::option(s->p[P_RATIO + n], 33)) { o.mode = 0; o.coarse = (uint8_t)(r - 1); o.fine = 0; }
      const bool mod = s->algorithms.is_modulator(t.algorithm, i);
      const float a = -60.0f * s->p[mod ? P_MOD_ATTACK : P_ATTACK], d = -60.0f * s->p[mod ? P_MOD_DECAY : P_DECAY];
      o.envelope.rate[0] = moved(o.envelope.rate[0], a);
      o.envelope.rate[1] = moved(o.envelope.rate[1], d);
      o.envelope.rate[2] = moved(o.envelope.rate[2], d);
      o.envelope.rate[3] = moved(o.envelope.rate[3], -60.0f * s->p[P_RELEASE]);
    }
    if (const int w = kit::option(s->p[P_LFO_WAVE], 7)) t.modulations.waveform = (uint8_t)(w - 1);
    t.modulations.rate = moved(t.modulations.rate, s->p[P_LFO_SPEED]);
    if (s->p[P_LFO_AMP] > 0.0f) {                                    // it moves what the program left still
      t.modulations.amp_mod_depth = moved(t.modulations.amp_mod_depth, 99.0f * s->p[P_LFO_AMP]);
      for (int i = 0; i < 6; i++) if (!t.op[i].amp_mod_sensitivity && !s->algorithms.is_modulator(t.algorithm, i)) t.op[i].amp_mod_sensitivity = 2;
    }
    s->voice.SetPatch(&s->played);
    s->lfo.Set(t.modulations);
  }

  static void compute(void* h, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(h);
    float* o = out[0];
    if (s->idle) { memset(o, 0, sizeof(float) * (size_t)frames); return; }
    if (s->edited) edit(s);
    const float bend = s->p[P_BEND] * s->p[P_BEND_RANGE], press = s->p[P_PRESSURE], per = 1.0f / (float)frames;
    nidmi_dx7::Voice<6>::Parameters q;
    q.velocity = kit::unit(0.6f + (s->velocity - 0.6f) * s->p[P_VELOCITY]);
    q.brightness = kit::unit(s->p[P_MOD] + 0.35f * press);
    float loudest = 0.0f;
    for (int at = 0; at < frames;) {
      int n = frames - at; if (n > STEP) n = STEP;
      q.gate = s->gate && !s->retrigger;
      if (s->retrigger) { if (n > 4) n = 4; s->retrigger = false; }   // a gate down, and up again
      s->bend += (bend - s->bend) * (at + n >= frames ? 1.0f : (float)n * per);
      s->lfo.Step((float)n);
      q.note = s->note + s->p[P_TUNE] + s->bend + (float)s->played.transpose - 24.0f;
      q.pitch_mod = s->lfo.pitch_mod() + (s->p[P_LFO_PITCH] + 0.25f * press) * (s->lfo.value() - 0.5f) * 0.16666667f;
      q.amp_mod = s->lfo.amp_mod();
      float* buffers[4] = {s->buf[0], s->buf[1], s->buf[2], s->buf[2]};
      memset(s->buf, 0, sizeof s->buf);
      s->voice.Render(q, buffers, (size_t)n);
      for (int i = 0; i < n; i++) {
        float x = 0.17f * s->buf[0][i];
        x = x / (1.0f + 0.28f * x * x);                              // four carriers at once stay under the ceiling
        o[at + i] = x;
        if (x > loudest) loudest = x; else if (-x > loudest) loudest = -x;
      }
      at += n;
    }
    s->quiet = !s->gate && loudest < 3e-5f ? s->quiet + frames : 0;
    if (s->quiet > (int)(0.1f * s->rate)) s->idle = true;
  }
};
