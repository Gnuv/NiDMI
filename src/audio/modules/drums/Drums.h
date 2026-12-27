#pragma once
/* DRUMS — the voices of two drum machines and a few more, one hit a voice, or a whole kit under the notes.
 *
 * The bass drums, snares and hats are Plaits' models of the 808 and the 909 (../plaits, Émilie Gillet, MIT), with every
 * setting of their code brought out. Written here: the clap, the cowbell, the rim shot, and the FM drum in the manner of
 * Peaks. In a kit the note chooses the drum (General MIDI) and its pitch is the drum's own; alone, a drum keeps its pitch
 * whatever the note, unless « Track » says otherwise (the note 60 is then its own). */
#include "../Module.h"
#include "../VoiceKit.h"
#include <new>
#include "plaits/dsp/drums/analog_bass_drum.h"
#include "plaits/dsp/drums/analog_snare_drum.h"
#include "plaits/dsp/drums/hi_hat.h"
#include "plaits/dsp/drums/synthetic_bass_drum.h"
#include "plaits/dsp/drums/synthetic_snare_drum.h"

struct Drums {
  enum { P_MODEL, P_TUNE, P_TRACK, P_DECAY, P_TONE, P_ATTACK, P_SELF, P_FM, P_FM_DECAY, P_DIRT, P_SNAPPY, P_NOISE, P_SPREAD, P_DRIVE, P_VELOCITY, P_COUNT };
  enum { KIT_808, KIT_909, KICK_808, KICK_909, SNARE_808, SNARE_909, HAT_808, HAT_909, CLAP, COWBELL, RIM, FM_DRUM, MODELS };
  static constexpr int STEP = 32;
  struct State {
    plaits::AnalogBassDrum kick8; plaits::SyntheticBassDrum kick9;
    plaits::AnalogSnareDrum snare8; plaits::SyntheticSnareDrum snare9;
    plaits::HiHat<plaits::SquareNoise, plaits::SwingVCA, true, false> hat8;
    plaits::HiHat<plaits::RingModNoise, plaits::LinearVCA, false, true> hat9;
    kit::Svf band, high;
    kit::Noise noise;
    float p[P_COUNT], rate, inv;
    float hz, own, longer, accent, drive;                 // the drum of this hit: its pitch, a kit's own share of the decay
    float t, a, b, env, fm;                               // the hand-written ones: seconds since the hit, phases, envelopes
    int model, quiet;
    bool hit, idle;
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    memset(mem, 0, sizeof(State));
    State* s = new (mem) State;
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    s->inv = 1.0f / s->rate;
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->kick8.Init(); s->kick9.Init(); s->snare8.Init(); s->snare9.Init(); s->hat8.Init(); s->hat9.Init();
    s->band.clear(); s->high.clear(); s->noise.seed(808);
    s->hz = 100.0f; s->own = s->longer = 1.0f; s->accent = 0.8f; s->t = s->a = s->b = s->env = s->fm = 0.0f;
    s->drive = s->p[P_DRIVE]; s->model = KICK_808; s->quiet = 0; s->hit = false; s->idle = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static float own(int model) {                            // Hz: what each machine sounds at
    static const float HZ[MODELS] = {0, 0, 52.0f, 54.0f, 180.0f, 185.0f, 414.0f, 414.0f, 1050.0f, 540.0f, 1680.0f, 90.0f};
    return HZ[model];
  }
  /* The drum under a note, General MIDI. */
  static void fromKit(State* s, int kit, int n) {
    const int at = kit == KIT_909 ? 1 : 0;
    s->longer = 1.0f;
    switch (n) {
      case 35: case 36: s->model = KICK_808 + at; break;
      case 37: s->model = RIM; break;
      case 38: case 40: s->model = SNARE_808 + at; break;
      case 39: s->model = CLAP; break;
      case 42: case 44: s->model = HAT_808 + at; s->longer = 0.45f; break;
      case 46: s->model = HAT_808 + at; s->longer = 1.25f; break;
      case 49: case 51: case 52: case 53: case 55: case 57: case 59: s->model = HAT_808 + at; s->longer = 1.7f; break;
      case 56: s->model = COWBELL; break;
      case 41: case 43: case 45: case 47: case 48: case 50: {
        s->model = KICK_808 + at; s->longer = 0.8f;
        s->own = 78.0f * kit::semitones((float)(n - 41) * 1.6f);
        return;
      }
      default: s->model = FM_DRUM; s->own = kit::noteHz((float)n); return;
    }
    s->own = own(s->model);
  }
  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f || !(freq > 0.0f)) return;            // a drum hit is not held
    const int chosen = kit::option(s->p[P_MODEL], MODELS), was = s->model;
    if (chosen < KICK_808) fromKit(s, chosen, (int)(69.5f + 12.0f * log2f(freq * (1.0f / 440.0f))));
    else {
      s->model = chosen; s->longer = 1.0f;
      const float track = s->p[P_TRACK];
      s->own = own(chosen) * (track > 0.0f ? exp2f(track * log2f(freq * (1.0f / 261.62557f))) : 1.0f);
    }
    if (was != s->model) { s->band.clear(); s->high.clear(); }
    s->accent = kit::unit(1.0f + (kit::unit(gain) - 1.0f) * s->p[P_VELOCITY]);
    s->hit = true; s->idle = false; s->quiet = 0;
    s->t = 0.0f; s->env = 1.0f; s->fm = 1.0f;
    if (s->model == FM_DRUM || s->model == RIM) s->a = s->b = 0.0f;
  }

  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    float* o = out[0];
    if (s->idle) { memset(o, 0, sizeof(float) * (size_t)frames); return; }
    const float decay = kit::unit(s->p[P_DECAY] * s->longer), tone = s->p[P_TONE], snappy = s->p[P_SNAPPY], noise = s->p[P_NOISE];
    const float hz = s->own * kit::semitones(s->p[P_TUNE]), f0 = kit::clamp(hz * s->inv, 0.0002f, 0.4f);
    static const float LEVEL[MODELS] = {0, 0, 1.7f, 0.95f, 0.8f, 0.8f, 0.5f, 0.45f, 0.95f, 0.36f, 0.65f, 0.75f};
    float loudest = 0.0f;
    for (int at = 0; at < frames; at += STEP) {
      const int n = frames - at < STEP ? frames - at : STEP;
      float x[STEP], t1[STEP], t2[STEP];
      const bool hit = s->hit; s->hit = false;
      switch (s->model) {
        case KICK_808: s->kick8.Render(false, hit, s->accent, f0, tone, decay, s->p[P_ATTACK], s->p[P_SELF], x, (size_t)n); break;
        case KICK_909: s->kick9.Render(false, hit, s->accent, f0, tone, decay, s->p[P_DIRT], s->p[P_FM], s->p[P_FM_DECAY], x, (size_t)n); break;
        case SNARE_808: s->snare8.Render(false, hit, s->accent, f0, tone, decay, snappy, x, (size_t)n); break;
        case SNARE_909: s->snare9.Render(false, hit, s->accent, f0, s->p[P_FM], decay, snappy, x, (size_t)n); break;
        case HAT_808: s->hat8.Render(false, hit, s->accent, f0, tone, decay, noise, t1, t2, x, (size_t)n); break;
        case HAT_909: s->hat9.Render(false, hit, s->accent, f0, tone, decay, noise, t1, t2, x, (size_t)n); break;
        case CLAP: clap(s, hz, tone, decay, x, n); break;
        case COWBELL: cowbell(s, hz, tone, decay, x, n); break;
        case RIM: rim(s, hz, tone, decay, x, n); break;
        default: fmDrum(s, hz, tone, decay, noise, x, n);
      }
      const float g = LEVEL[s->model], to = s->p[P_DRIVE], d = (to - s->drive) / (float)n;
      for (int i = 0; i < n; i++) {
        s->drive += d;
        float y = g * x[i];
        if (s->drive > 0.0f) y = kit::tanhFast(y * (1.0f + 8.0f * s->drive * s->drive)) * (1.0f - 0.3f * s->drive) * kit::unit(20.0f * s->drive) + y * (1.0f - kit::unit(20.0f * s->drive));
        o[at + i] = y;
        if (y > loudest) loudest = y; else if (-y > loudest) loudest = -y;
      }
    }
    s->quiet = loudest < 3e-5f ? s->quiet + frames : 0;
    if (s->quiet > (int)(0.06f * s->rate)) s->idle = true;
  }

  static float fall(const State* s, float seconds) { return kit::exp2(-10.0f * s->inv / seconds); }   // 60 dB in so long

  /* Three quick hands and the room after them: a noise band under a saw-toothed envelope. */
  static void clap(State* s, float hz, float tone, float decay, float* x, int n) {
    const float g = kit::tanPi(hz * s->inv), k = 0.9f - 0.45f * tone, gap = 0.004f + 0.016f * s->p[P_SPREAD], last = 3.0f * gap;
    const float room = fall(s, 0.08f + 0.9f * decay * decay), hand = 1.0f / (0.35f * gap), a = s->accent;
    for (int i = 0; i < n; i++) {
      float e;
      if (s->t < last) { float w = s->t; while (w >= gap) w -= gap; e = 1.0f / (1.0f + w * hand * (1.0f + w * hand)); }
      else { s->env *= room; e = 0.75f * s->env; }
      s->t += s->inv;
      s->band.run(s->noise.next() * e, g, k);
      s->high.run(s->band.bp, 2.6f * g, 1.0f);
      x[i] = a * 2.0f * (s->high.lp + tone * (0.35f * s->band.bp + 0.12f * s->band.hp));
    }
  }
  /* Two square waves a hair more than a fifth apart, a band, a stroke then a ring. */
  static void cowbell(State* s, float hz, float tone, float decay, float* x, int n) {
    const float da = kit::clamp(hz * s->inv, 1e-5f, 0.24f), db = kit::clamp(da * 1.4815f, 1e-5f, 0.35f), ia = 1.0f / da, ib = 1.0f / db;
    const float g = kit::tanPi(hz * (1.2f + 1.6f * tone) * s->inv), slow = fall(s, 0.06f + 1.4f * decay * decay), fast = fall(s, 0.03f);
    for (int i = 0; i < n; i++) {
      s->a = kit::wrap(s->a + da); s->b = kit::wrap(s->b + db);
      const float sq = square(s->a, da, ia) + square(s->b, db, ib);
      s->env *= slow; s->fm *= fast;
      s->band.run(sq, g, 0.55f);
      x[i] = s->accent * (0.55f * s->env + 0.45f * s->fm) * (s->band.bp + 0.12f * sq);
    }
  }
  static float square(float p, float d, float inv) { return (p < 0.5f ? 1.0f : -1.0f) + kit::blep(p, d, inv) - kit::blep(kit::wrap(p + 0.5f), d, inv); }
  /* Two short resonances struck together, and clipped. */
  static void rim(State* s, float hz, float tone, float decay, float* x, int n) {
    const float da = kit::clamp(hz * s->inv, 0.0f, 0.4f), db = da * 0.287f, fast = fall(s, 0.02f + 0.12f * decay), slow = fall(s, 0.035f + 0.2f * decay);
    for (int i = 0; i < n; i++) {
      s->a = kit::wrap(s->a + da); s->b = kit::wrap(s->b + db);
      s->env *= fast; s->fm *= slow;
      x[i] = s->accent * kit::tanhFast(3.0f * ((0.4f + tone) * s->env * kit::sinTurn(s->a) + (1.2f - tone) * s->fm * kit::sinTurn(s->b)));
    }
  }
  /* A sine whose pitch falls, a noise that shakes it, a fold. */
  static void fmDrum(State* s, float hz, float tone, float decay, float noise, float* x, int n) {
    const float am = fall(s, 0.04f + 2.5f * decay * decay), fm = fall(s, 0.02f + 0.7f * s->p[P_FM_DECAY] * s->p[P_FM_DECAY]);
    const float base = hz * s->inv, up = base * 12.0f * s->p[P_FM] * s->p[P_FM], fold = 1.0f + 5.0f * tone * tone;
    for (int i = 0; i < n; i++) {
      s->env *= am; s->fm *= fm;
      const float w = s->noise.next();
      s->a += kit::clamp(base + up * s->fm + noise * noise * 0.12f * w * s->env, 0.0f, 0.45f);
      s->a = kit::wrap(s->a);
      const float y = fold * kit::sinTurn(s->a);
      x[i] = s->accent * s->env * (fold > 1.02f ? kit::tanhFast(y) * (1.0f + 0.3f / fold) : y);
    }
  }
};
