#pragma once
/* E-PIANO — the four-operator voices of the Synthesis ToolKit (Perry R. Cook and Gary P. Scavone), after the TX81Z: a tine
 * piano, a reed piano, tubular bells, a percussive flute, an organ, a distorted guitar. The fourth operator feeds itself
 * back, two samples late, and reads two half sines; each has its line up, down and out. */
#include "../Module.h"
#include "../VoiceKit.h"
#include "Wave.h"

struct EPiano {
  enum { P_MODEL, P_INDEX, P_MIX, P_FEEDBACK, P_DECAY, P_RELEASE, P_TREM, P_TREMRATE, P_TUNE, P_VELOCITY, P_PRESSURE, P_BEND, P_BENDRANGE, P_COUNT };
  enum { TINE, REED, ORGAN, BELLS, FLUTE, METAL, MODELS };
  static constexpr int STEP = 32;
  /* Per operator: its ratio (below 0, a fixed frequency), its level, and its four times as STK sets them. */
  struct Op { float ratio, level, a, d, s, r; };
  struct Tone { Op op[4]; float back, out; };
  static const Tone& tone(int m) {
#define FM(n) FMG##n
    static constexpr float G99 = 1.0f, G95 = 0.757858f, G94 = 0.707107f, G93 = 0.659754f, G92 = 0.615572f, G91 = 0.574349f, G90 = 0.535886f, G85 = 0.378929f,
      G82 = 0.307786f, G76 = 0.203063f, G71 = 0.143587f, G68 = 0.116629f, G67 = 0.108819f;
    static const Tone T[MODELS] = {
      {{{2.0f, G99, .001f, 1.5f, 0, .04f}, {1.0f, G90, .001f, 1.5f, 0, .04f}, {2.0f, G99, .001f, 1.0f, 0, .04f}, {30.0f, G67, .001f, .25f, 0, .04f}}, 1.0f, 0.5f},
      {{{1.0f, G99, .001f, 1.5f, 0, .04f}, {4.0f, G82, .001f, 1.5f, 0, .04f}, {-510.0f, G82, .001f, .25f, 0, .04f}, {-510.0f, G68, .001f, .15f, 0, .04f}}, 2.0f, 0.5f},
      {{{.999f, G95, .005f, .003f, 1, .01f}, {1.997f, G95, .005f, .003f, 1, .01f}, {3.006f, G99, .005f, .003f, 1, .01f}, {6.009f, G95, .005f, .001f, .4f, .03f}}, 0.1f, 0.13f},
      {{{.995f, G94, .005f, 4.0f, 0, .04f}, {1.40693f, G76, .005f, 4.0f, 0, .04f}, {1.005f, G99, .001f, 2.0f, 0, .04f}, {1.414f, G71, .004f, 4.0f, 0, .04f}}, 0.5f, 0.5f},
      /* STK's flute sounds a fifth above the note asked for; its ratios are brought back to it. */
      {{{1.0f, .5f * G99, .05f, .05f, .707f, .05f}, {1.99f, .5f * G71, .02f, .5f, .5f, .5f}, {2.00331f, .5f * G93, .02f, .3f, .25f, .05f}, {3.988f, .5f * G85, .02f, .05f, .5f, .01f}}, 0.0f, 0.9f},
      {{{1.0f, G92, .001f, .001f, 1, .01f}, {3.996f, G76, .001f, .01f, 1, .5f}, {3.003f, G91, .01f, .005f, 1, .2f}, {.501f, G68, .03f, .01f, .2f, .2f}}, 2.0f, 0.5f},
    };
#undef FM
    return T[m];
  }
  struct Env { float v; int stage; };
  struct State { float phase[4], x1, x2, back, p[P_COUNT], hz, struck, lfo, rate; Env env[4]; int model; bool on, idle; };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    memset(mem, 0, sizeof(State));
    State* s = static_cast<State*>(mem);
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    for (int i = 0; i < 4; i++) { s->phase[i] = 0.0f; s->env[i] = {0.0f, 3}; }
    s->x1 = s->x2 = s->back = s->lfo = 0.0f; s->hz = 220.0f; s->struck = 0.8f; s->model = 0; s->on = false; s->idle = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f || !(freq > 0.0f)) { s->on = false; for (Env& e : s->env) e.stage = 3; return; }
    s->hz = freq; s->struck = 1.0f + (kit::unit(gain) - 1.0f) * s->p[P_VELOCITY]; s->model = kit::option(s->p[P_MODEL], MODELS);
    for (Env& e : s->env) e.stage = 0;
    s->on = true; s->idle = false;
  }
  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    if (s->idle) { memset(out[0], 0, sizeof(float) * (size_t)frames); return; }
    for (int at = 0; at < frames; at += STEP) render(s, out[0] + at, frames - at < STEP ? frames - at : STEP);
  }

  static float turn(float x) { x -= (float)(int)x; return x < 0.0f ? x + 1.0f : x; }
  static float half(float x) {
    x = turn(x) * 256.0f; const int i = (int)x & 255; const float f = x - (float)(int)x;
    return (1.0f / 32768.0f) * ((float)HALF_WAVE[i] + f * (float)(HALF_WAVE[(i + 1) & 255] - HALF_WAVE[i]));
  }
  static float walk(Env& e, const Op& o, float up, float down, float out) {
    if (e.stage == 0) { if ((e.v += up) >= 1.0f) { e.v = 1.0f; e.stage = 1; } }
    else if (e.stage == 1) { if ((e.v -= down) <= o.s) { e.v = o.s; e.stage = 2; } }
    else if (e.stage == 3) { if ((e.v -= out) < 0.0f) e.v = 0.0f; }
    return e.v;
  }

  static void render(State* s, float* o, int n) {
    const float* p = s->p;
    const Tone& t = tone(s->model);
    const float inv = 1.0f / s->rate, bent = kit::semitones(p[P_TUNE] + p[P_BEND] * p[P_BENDRANGE]);
    const float index = p[P_INDEX] + p[P_PRESSURE], mix = 0.5f * p[P_MIX], back = t.back * p[P_FEEDBACK];
    const bool sways = s->model == ORGAN || s->model >= FLUTE; // these waver in pitch, the pianos and the bells in level
    const float wob = p[P_TREM] * kit::sinTurn(s->lfo), depth = sways ? 1.0f + 0.03f * wob : 1.0f;
    s->lfo += p[P_TREMRATE] * inv * (float)n; s->lfo -= (float)(int)s->lfo;
    const float loud = t.out * (sways ? 1.0f : 1.0f + wob);
    float step[4], up[4], down[4], out[4], g[4];
    for (int i = 0; i < 4; i++) {
      const Op& q = t.op[i];
      step[i] = kit::clamp((q.ratio > 0.0f ? s->hz * q.ratio * depth : -q.ratio) * bent * inv, 0.0f, 0.49f);
      up[i] = inv / q.a; down[i] = (1.0f - q.s) * inv / (q.d * p[P_DECAY]); out[i] = inv / (q.r * p[P_RELEASE]);
      g[i] = q.level * s->struck;
    }
    /* An operator too high for the rate would fold: it is let go as it nears it. */
    for (int i = 0; i < 4; i++) if (step[i] > 0.4f) g[i] *= (0.49f - step[i]) * 11.1f;
    float alive = 0.0f;
    for (int i = 0; i < n; i++) {
      float e[4];
      for (int k = 0; k < 4; k++) { e[k] = g[k] * walk(s->env[k], t.op[k], up[k], down[k], out[k]); s->phase[k] = kit::wrap(s->phase[k] + step[k]); }
      const float four = e[3] * half(s->phase[3] + s->back);
      float y, fed = four;
      switch (s->model) {
        case FLUTE: {
          float x = (1.0f - mix) * e[2] * kit::sinTurn(turn(s->phase[2] + four)) + mix * e[1] * kit::sinTurn(s->phase[1]);
          y = e[0] * kit::sinTurn(turn(s->phase[0] + index * x));
          break;
        }
        case ORGAN:
          fed = 2.0f * index * four;
          y = fed + 4.0f * mix * e[2] * kit::sinTurn(s->phase[2]) + e[1] * kit::sinTurn(s->phase[1]) + e[0] * kit::sinTurn(s->phase[0]);
          break;
        case METAL: {
          fed = (1.0f - mix) * four;
          const float x = fed + mix * e[1] * kit::sinTurn(turn(s->phase[1] + e[2] * kit::sinTurn(s->phase[2])));
          y = e[0] * kit::sinTurn(turn(s->phase[0] + index * x));
          break;
        }
        default:                                             // two pairs side by side, 2 > 1 and 4 > 3
          y = (1.0f - mix) * e[0] * kit::sinTurn(turn(s->phase[0] + index * e[1] * kit::sinTurn(s->phase[1])))
            + mix * e[2] * kit::sinTurn(turn(s->phase[2] + four));
      }
      s->back = back * (fed - s->x2); s->x2 = s->x1; s->x1 = fed;
      o[i] = loud * y;
    }
    for (int k = 0; k < 4; k++) alive += s->env[k].v;
    if (alive <= 0.0f) s->idle = true;
  }
};
