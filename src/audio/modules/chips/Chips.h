#pragma once
/* « Puces » — four sound chips of the eighties, one note a voice. What each does to a sound is kept: its waves, its
 * steps of pitch and of level, its noise, its envelope; what a bus asks of it (registers, ports, the mixing of three
 * channels) is not here, the card has its own voices.
 *
 *   AY-3-8910  tone, 17-bit noise and the envelope of 8 shapes that plays as a second oscillator (the « buzzer »);
 *   SN76489    tone and its 16-bit noise, white or periodic;
 *   YM2413     Opll.h, step by step;
 *   SID 6581   its four waves and their combinations, ring modulation and sync by a second oscillator, the envelope of
 *              exact rates with its three-piece fall, the filter with its curve of cutoffs.
 *
 * Their behaviour is read from « chips » by Andre Weissflog (zlib: LICENSE.chips) and emu2413 by Mitsutaka Okazaki (MIT:
 * LICENSE.emu2413); the emulation tick by tick (22 a sample for the SID) is written again as four sub-samples a sample,
 * the edges of the plain waves corrected. Arpeggio, vibrato and slide are the player routine of the machines: they
 * step at its frame rate. Liberty taken: below 109 Hz the SN76489 keeps going down, where the real one has no bits left. */
#include "../Module.h"
#include "../VoiceKit.h"
#include "Opll.h"

namespace chips {
constexpr float AY_LEVEL[16] = {0.0f, 0.00999465934f, 0.0144502937f, 0.0210574502f, 0.0307011521f, 0.0455481804f, 0.0644998856f, 0.107362478f,
                                0.126588846f, 0.20498970f, 0.292210269f, 0.372838941f, 0.492530709f, 0.635324636f, 0.805584802f, 1.0f};
constexpr float SN_LEVEL[16] = {0.0f, 0.0398107f, 0.0501187f, 0.0630957f, 0.0794328f, 0.1f, 0.1258925f, 0.1584893f,
                                0.1995262f, 0.2511886f, 0.3162278f, 0.3981072f, 0.5011872f, 0.6309573f, 0.7943282f, 1.0f};
/* The SID's rates: seconds of an attack; decay and release take three times as long. */
constexpr float SID_ATTACK[16] = {0.002f, 0.008f, 0.016f, 0.024f, 0.038f, 0.056f, 0.068f, 0.08f, 0.1f, 0.25f, 0.5f, 0.8f, 1.0f, 3.0f, 5.0f, 8.0f};
constexpr int8_t ARP[8][4] = {{0, 0, 0, 0}, {0, 12, 0, 12}, {0, 7, 12, 7}, {0, 4, 7, 12}, {0, 3, 7, 12}, {0, 5, 7, 12}, {0, 3, 6, 9}, {0, 12, 24, 12}};
constexpr float FRAME[4] = {50.0f, 60.0f, 100.0f, 200.0f};
}  // namespace chips

struct Chips {
  enum { P_CHIP, P_AY_MODE, P_AY_SHAPE, P_AY_RATIO, P_AY_NOISE, P_SN_MODE, P_SN_NOISE, P_OPLL, P_WAVE, P_WIDTH, P_PWM_RATE, P_PWM, P_MOD, P_MOD_TUNE,
         P_FILTER, P_CUTOFF, P_RESONANCE, P_SWEEP, P_ATTACK, P_DECAY, P_SUSTAIN, P_RELEASE, P_ARP, P_ARP_RATE, P_VIB_RATE, P_VIB, P_SLIDE, P_SLIDE_TIME, P_FRAME, P_COUNT };
  enum { AY, SN, OPLL, SID };
  struct State {
    float p[P_COUNT], rate, inv;
    float note, gain, age, frame, hz, lfo, pwm;
    float phase, phase2, noisePhase, envPhase, level;
    uint32_t lfsr;
    uint8_t arpAt, stage, chip;
    float arpPhase;
    bool gate, idle;
    kit::Half half[2];
    kit::Svf filter;
    kit::Ramp width, cutoff, reso, amp;
    float dcx, dcy, dcK;
    float up, fall, rel;                      // the SID's and the player's envelope, a step a sample
    opll::Channel fm;
    float fmAt, w[4];
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = static_cast<State*>(mem);
    memset(s, 0, sizeof *s);
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    s->inv = 1.0f / s->rate;
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    s->dcK = expf(-6.28318531f * 12.0f * s->inv);
    s->note = 60.0f;
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->phase = s->phase2 = s->noisePhase = s->envPhase = s->level = s->lfo = s->pwm = s->age = s->frame = s->arpPhase = s->dcx = s->dcy = s->fmAt = 0.0f;
    s->lfsr = 0x1FFFF; s->arpAt = 0; s->stage = 0; s->gate = false; s->idle = true; s->gain = 1.0f;
    s->half[0].clear(); s->half[1].clear(); s->filter.clear();
    for (float& v : s->w) v = 0.0f;
    s->fm.clear();
    settle(s); envelope(s);
    s->hz = kit::noteHz(s->note);
  }
  static void settle(State* s) {
    s->width.at(s->p[P_WIDTH]); s->cutoff.at(s->p[P_CUTOFF]); s->reso.at(s->p[P_RESONANCE]); s->amp.at(s->gain);
  }
  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    if (i >= P_COUNT) return;
    s->p[i] = v;
    if ((i >= P_ATTACK && i <= P_RELEASE) || i == P_CHIP) envelope(s);
  }
  static float sidTime(float seconds) {
    int best = 0;
    for (int i = 1; i < 16; i++) if (fabsf(logf(chips::SID_ATTACK[i] / seconds)) < fabsf(logf(chips::SID_ATTACK[best] / seconds))) best = i;
    return chips::SID_ATTACK[best];
  }
  static void envelope(State* s) {
    s->chip = (uint8_t)kit::option(s->p[P_CHIP], 4);
    float a = 0.001f * s->p[P_ATTACK], d = 0.001f * s->p[P_DECAY], r = 0.001f * s->p[P_RELEASE];
    if (s->chip == SID) { a = sidTime(a); d = 3.0f * sidTime(d * 0.33333333f); r = 3.0f * sidTime(r * 0.33333333f); }
    s->up = s->inv / kit::clamp(a, 0.0005f, 30.0f);
    s->fall = s->inv / kit::clamp(d, 0.0005f, 30.0f);
    s->rel = s->inv / kit::clamp(r, 0.0005f, 30.0f);
  }
  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f) { s->gate = false; if (s->stage) s->stage = 3; s->fm.gate(false); return; }
    if (!(freq > 0.0f)) return;
    s->note = 69.0f + 12.0f * log2f(freq * (1.0f / 440.0f));
    s->gain = kit::unit(gain);
    if (s->idle) {
      s->phase = s->phase2 = s->level = s->dcx = s->dcy = 0.0f;
      s->filter.clear(); s->half[0].clear(); s->half[1].clear();
      settle(s);
    }
    s->age = 0.0f; s->frame = 1.0f; s->arpPhase = 0.0f; s->arpAt = 0; s->envPhase = 0.0f;
    s->stage = 1; s->gate = true; s->idle = false;
    if (s->chip == SN) s->lfsr = 0x8000;                             // writing its noise register empties it
    if (s->chip == OPLL) { s->fm.load((uint8_t)kit::option(s->p[P_OPLL], 15)); s->fm.pitch(kit::noteHz(s->note)); s->fm.gate(true); }
  }
  /* One frame of the player routine: arpeggio, slide and vibrato, then the chip's own steps of pitch. */
  static void play(State* s, float dt) {
    const int arp = kit::option(s->p[P_ARP], 8);
    float n = s->note + (float)chips::ARP[arp][s->arpAt & 3];
    s->arpPhase += s->p[P_ARP_RATE] * dt;
    if (s->arpPhase >= 1.0f) { s->arpPhase -= (float)(int)s->arpPhase; s->arpAt++; }
    const float t = 0.001f * s->p[P_SLIDE_TIME];
    if (s->age < t) n += s->p[P_SLIDE] * (1.0f - s->age / t);
    s->lfo += s->p[P_VIB_RATE] * dt; s->lfo -= (float)(int)s->lfo;
    n += s->p[P_VIB] * 0.01f * kit::sinTurn(s->lfo);
    s->age += dt;
    float f = kit::clamp(kit::noteHz(n), 8.0f, 12000.0f);
    if (s->chip == AY) f = 125000.0f / (float)(int)kit::clamp(125000.0f / f + 0.5f, 1.0f, 4095.0f);
    else if (s->chip == SN) f = 111860.78f / (float)(int)(111860.78f / f + 0.5f);
    else if (s->chip == SID) f = 0.058724503f * (float)(int)(f * 17.028666f + 0.5f);     // 985 248 Hz / 2^24
    s->hz = f;
    if (s->chip == OPLL) s->fm.pitch(f);
  }

  /* The 8 shapes of the AY's envelope, t in ramps of 16 steps since the note. */
  static int shape(int kind, float t) {
    const int ramp = (int)t, step = (int)((t - (float)ramp) * 16.0f) & 15;
    switch (kind) {
      case 0: return 15 - step;                                    // saw down
      case 1: return ramp ? 0 : 15 - step;                         // one fall
      case 2: return ramp & 1 ? step : 15 - step;                  // triangle, falling first
      case 3: return ramp ? 15 : 15 - step;                        // fall, then full
      case 4: return step;                                         // saw up
      case 5: return ramp ? 15 : step;                             // rise, then full
      case 6: return ramp & 1 ? 15 - step : step;                  // triangle, rising first
      default: return ramp ? 0 : step;                             // one rise
    }
  }
  static float square(float t, float dt, float inv, float w) {      // ±1, its two edges rounded; w the high part
    return (t < w ? 1.0f : -1.0f) + kit::blep(t, dt, inv) - kit::blep(kit::wrap(t + 1.0f - w), dt, inv);
  }

  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    float* o = out[0];
    if (s->idle) { memset(o, 0, sizeof(float) * (size_t)frames); return; }
    if (s->chip == OPLL) return fmBlock(s, frames, o);
    const float per = 1.0f / (float)frames, sustain = kit::unit(s->p[P_SUSTAIN]);
    const float frameHz = chips::FRAME[kit::option(s->p[P_FRAME], 4)], frameStep = frameHz * s->inv;
    s->width.to(s->p[P_WIDTH], per); s->cutoff.to(s->p[P_CUTOFF], per); s->reso.to(s->p[P_RESONANCE], per); s->amp.to(s->gain, per);
    const int ayMode = kit::option(s->p[P_AY_MODE], 5), ayShape = kit::option(s->p[P_AY_SHAPE], 8), snMode = kit::option(s->p[P_SN_MODE], 3);
    const int snNoise = kit::option(s->p[P_SN_NOISE], 4), wave = kit::option(s->p[P_WAVE], 8), mod = kit::option(s->p[P_MOD], 4), filter = kit::option(s->p[P_FILTER], 5);
    const float ratio = s->p[P_AY_RATIO], modK = kit::semitones(s->p[P_MOD_TUNE]);
    const float ayNoise = 125000.0f / kit::clamp((float)(int)(s->p[P_AY_NOISE] + 0.5f), 1.0f, 31.0f);
    const float sub = 0.25f * s->inv;
    for (int i = 0; i < frames; i++) {
      s->frame += frameStep;
      if (s->frame >= 1.0f) { s->frame -= 1.0f; if (s->frame >= 1.0f) s->frame = 0.0f; play(s, 1.0f / frameHz); }
      step(s, sustain);
      const float dt = s->hz * sub, inv = 1.0f / dt;
      float four[4], level;
      if (s->chip == AY) {
        const int now = (int)(s->level * 15.0f + 0.5f);
        level = chips::AY_LEVEL[now];
        const bool tone = ayMode == 0 || ayMode == 2 || ayMode == 4, hiss = ayMode == 1 || ayMode == 2, buzz = ayMode >= 3;
        const float edt = 2.0f * dt * ratio, ndt = ayNoise * sub;    // a ramp is half a turn of a triangle
        for (int j = 0; j < 4; j++) {
          s->phase = kit::wrap(s->phase + dt);
          float x = 1.0f;
          if (tone) x = 0.5f + 0.5f * square(s->phase, dt, inv, 0.5f);
          if (hiss) {
            s->noisePhase += ndt;
            if (s->noisePhase >= 1.0f) { s->noisePhase -= 1.0f; s->lfsr = (s->lfsr >> 1) | (((s->lfsr ^ s->lfsr >> 3) & 1u) << 16); }
            if (!(s->lfsr & 1u)) x = 0.0f;
          }
          if (buzz) {
            s->envPhase += edt;
            if (s->envPhase >= 4096.0f) s->envPhase -= 4094.0f;      // still past its first ramps
            x *= chips::AY_LEVEL[shape(ayShape, s->envPhase)];
          }
          four[j] = x;
        }
      } else if (s->chip == SN) {
        level = chips::SN_LEVEL[(int)(s->level * 15.0f + 0.5f)];
        const float ndt = (snNoise < 3 ? 6991.3f / (float)(1 << snNoise) : 16.0f * s->hz) * sub;
        for (int j = 0; j < 4; j++) {
          if (snMode == 0) { s->phase = kit::wrap(s->phase + dt); four[j] = 0.5f + 0.5f * square(s->phase, dt, inv, 0.5f); continue; }
          s->noisePhase += ndt;
          if (s->noisePhase >= 1.0f) {
            s->noisePhase -= (float)(int)s->noisePhase;
            const uint32_t l = s->lfsr & 0xFFFFu, bit = snMode == 1 ? (l ^ l >> 3) & 1u : l & 1u;
            s->lfsr = l >> 1 | bit << 15;
          }
          four[j] = (float)(s->lfsr & 1u);
        }
      } else {
        level = (float)(int)(s->level * 255.0f + 0.5f) * (1.0f / 255.0f);
        s->pwm += s->p[P_PWM_RATE] * s->inv; s->pwm = kit::wrap(s->pwm);
        const float w = kit::clamp(s->width.next() + s->p[P_PWM] * 0.5f * kit::sinTurn(s->pwm), 0.01f, 0.99f);
        const float dt2 = dt * modK;
        for (int j = 0; j < 4; j++) four[j] = sid(s, wave, mod, dt, inv, dt2, w);
      }
      float x = s->half[1].down(s->half[0].down(four[0], four[1]), s->half[0].down(four[2], four[3]));
      const float dc = x - s->dcx + s->dcK * s->dcy;                 // the coupling capacitor after the chip
      s->dcx = x; s->dcy = dc;
      x = dc * level;
      if (s->chip == SID && filter) {
        const float cut = kit::clamp(s->cutoff.next() * kit::exp2(s->p[P_SWEEP] * s->level), 30.0f, 16000.0f);
        s->filter.run(x, kit::tanPi(cut * s->inv), 1.0f / (0.707f + 1.9f * s->reso.next()));
        x = filter == 1 ? s->filter.lp : filter == 2 ? s->filter.bp : filter == 3 ? s->filter.hp : s->filter.lp + s->filter.hp;
      }
      o[i] = 0.6f * x * s->amp.next();
    }
    if (s->stage == 0) s->idle = true;
  }
  /* The envelope. The SID's falls in three straight pieces, near enough: its divider doubles at 93, 54, 26, 14 and 6. */
  static void step(State* s, float sustain) {
    if (s->stage == 1) { s->level += s->up; if (s->level >= 1.0f) { s->level = 1.0f; s->stage = 2; } }
    else if (s->stage == 2) { if (s->level > sustain) { s->level -= s->fall * slope(s); if (s->level < sustain) s->level = sustain; } else s->level += (sustain - s->level) * 0.002f; }
    else if (s->stage == 3) { s->level -= s->rel * slope(s); if (s->level <= 0.0f) { s->level = 0.0f; s->stage = 0; } }
  }
  static float slope(const State* s) {
    if (s->chip != SID) return 1.0f;
    const float l = s->level * 255.0f;                               // 3 for the first piece: a fall takes the time of the table
    return l > 93.0f ? 3.0f : l > 54.0f ? 1.5f : l > 26.0f ? 0.75f : l > 14.0f ? 0.375f : l > 6.0f ? 0.1875f : 0.1f;
  }
  static float sid(State* s, int wave, int mod, float dt, float inv, float dt2, float w) {
    s->phase2 += dt2;
    bool sync = false;
    if (s->phase2 >= 1.0f) { s->phase2 -= (float)(int)s->phase2; sync = true; }
    s->phase += dt;
    if (s->phase >= 1.0f) s->phase -= 1.0f;
    if (sync && mod >= 2) s->phase = 0.0f;
    const float t = s->phase;
    const bool ring = mod & 1, high = (t >= 0.5f) != (ring && s->phase2 >= 0.5f);
    if (wave == 0) return high ? 3.0f - 4.0f * (t >= 0.5f ? t : t + 0.5f) : 4.0f * (t >= 0.5f ? t - 0.5f : t) - 1.0f;
    if (wave == 1) return 2.0f * t - 1.0f - (mod >= 2 ? 0.0f : kit::blep(t, dt, inv));
    if (wave == 2) return mod >= 2 ? (t < w ? -1.0f : 1.0f) : -square(t, dt, inv, w);
    if (wave == 3) {                                                 // the noise: a 23-bit register, 16 shifts a turn
      s->noisePhase += 16.0f * dt;
      if (s->noisePhase >= 1.0f) {
        s->noisePhase -= (float)(int)s->noisePhase;
        if (!(s->lfsr & 0x7FFFFFu)) s->lfsr = 0x7FFFFCu;
        s->lfsr = (s->lfsr << 1 | ((s->lfsr >> 22 ^ s->lfsr >> 17) & 1u)) & 0x7FFFFFu;
      }
      const uint32_t l = s->lfsr;
      const int n = (int)((l >> 22 & 1) << 7 | (l >> 20 & 1) << 6 | (l >> 16 & 1) << 5 | (l >> 13 & 1) << 4 | (l >> 11 & 1) << 3 | (l >> 7 & 1) << 2 | (l >> 4 & 1) << 1 | (l >> 2 & 1));
      return (float)n * (1.0f / 127.5f) - 1.0f;
    }
    // several waves at once: their bits pull each other down
    const uint32_t a = (uint32_t)(t * 16777215.0f), saw = a >> 12, tri = ((high ? ~a : a) >> 11) & 0xFFF, pulse = t >= w ? 0xFFF : 0;
    const uint32_t v = wave == 4 ? tri & saw : wave == 5 ? tri & pulse : wave == 6 ? saw & pulse : tri & saw & pulse;
    return (float)((v >> 1) & (v << 1) & 0xFFF) * (1.0f / 1024.0f) - 1.0f;
  }

  static void fmBlock(State* s, int frames, float* o) {
    const float stepAt = opll::RATE * s->inv, frameHz = chips::FRAME[kit::option(s->p[P_FRAME], 4)], frameStep = frameHz * s->inv;
    s->amp.to(s->gain, 1.0f / (float)frames);
    s->fm.load((uint8_t)kit::option(s->p[P_OPLL], 15));
    for (int i = 0; i < frames; i++) {
      s->frame += frameStep;
      if (s->frame >= 1.0f) { s->frame -= 1.0f; if (s->frame >= 1.0f) s->frame = 0.0f; play(s, 1.0f / frameHz); }
      s->fmAt += stepAt;
      while (s->fmAt >= 1.0f) { s->fmAt -= 1.0f; s->w[0] = s->w[1]; s->w[1] = s->w[2]; s->w[2] = s->w[3]; s->w[3] = s->fm.next(); }
      const float t = s->fmAt, a = s->w[0], b = s->w[1], c = s->w[2], d = s->w[3];
      const float y = b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
      o[i] = 0.6f * y * s->amp.next();
    }
    if (s->fm.silent()) { s->idle = true; s->stage = 0; }
  }
};
