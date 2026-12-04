#pragma once
/* TALK — the card says things (MESURES §410): a number, its IP address, its MAC, its chip id, the open
 * composition's number. English, letters and numbers only: "ten dot sixty eight dot one hundred eighty dot
 * one". A test signal that speaks: each card of a hall says which it is.
 *
 * The voice: the words of TalkBank.h (CMU Flite's kal16, re-coded in LPC by make_bank.py, in the flash),
 * decoded at 8 kHz by a 10th-order lattice driven by pulses (voiced) or noise, the frame's values glided,
 * then brought to the card's rate (linear interpolation and a one-pole low-pass at 3.4 kHz).
 *
 * A GENERATOR (module.json "generator": true, like test): an effect that ADDS its voice to what comes in, so
 * it speaks as soon as its cue plays, no note. It says its text, waits `interval` seconds, says it again —
 * the text read anew each time (an address that changed is said changed). Side: both, left, right, or
 * each side in turn. What it reads (talk_text.py has the same rules): a run of digits is a NUMBER up to
 * 9 999 (110 → one hundred ten), spelled digit by digit beyond, or with a leading 0, or touching a letter
 * (c7 → see seven); letters spelled; . : - said dot, colon, dash.
 *
 * The card's addresses come from Modules::cardText (Module.h; the firmware's CardText.cpp, published by
 * the loop); without it (the bench, the browser) every choice says the number. */
#include <new>
#include <math.h>
#include <string.h>
#include "../Module.h"
#include "TalkBank.h"

struct TalkModule {
  /* Dire: 0 the number, then Modules::CardText (1 IP, 2 MAC, 3 chip, 4 composition) — the card's text,
     read at the start of each utterance. */
  static constexpr int NUMBER = 0;

  static constexpr int MAX_TOKENS = 64;
  static constexpr int PAUSE = -1;          // a token: a short silence (a space, a comma)
  static constexpr int GAP_FRAMES = 3;      // between two words: 60 ms
  static constexpr int PAUSE_FRAMES = 8;    // a pause: 160 ms

  struct State {
    float what = 0, number = 1, interval = 2, level = -12, side = 0;   // module.json's order
    float sr = 48000, step = 8000.0f / 48000, gain = 0.25f, lpA = 0.5f;
    // The utterance.
    int16_t tok[MAX_TOKENS];
    int ntok = 0, ti = 0;                   // tokens, the one being said
    int frame = -1, frames = 0, first = 0;  // the word's frame (−1: in the gap or pause), its frames
    int gap = 0;                            // 8 kHz samples of silence left
    int sub = 0;                            // sample within the frame (0..FRAME-1)
    int wait = 0;                           // card-rate samples before the next utterance
    int turn = 0;                           // utterances said (alternate side)
    bool speaking = false;
    // The decoder (8 kHz).
    float b[TalkBank::ORDER + 1];
    float de = 0;                           // de-emphasis
    int phase = 0;
    uint32_t rnd = 22222;
    float cur[12], prev[12];                // the frame being said, the one before (glided)
    // To the card's rate.
    float acc = 1, y0 = 0, y1 = 0, lp = 0;
  };

  // ── the text ──────────────────────────────────────────────────────────────
  static void push(State* s, int t) { if (s->ntok < MAX_TOKENS) s->tok[s->ntok++] = (int16_t)t; }
  static void number(State* s, int n) {
    using namespace TalkBank;
    if (n < 20) { push(s, NUMBER + n); return; }
    if (n < 100) { push(s, TENS + n / 10 - 2); if (n % 10) push(s, NUMBER + n % 10); return; }
    if (n < 1000) { push(s, NUMBER + n / 100); push(s, HUNDRED); if (n % 100) number(s, n % 100); return; }
    number(s, n / 1000); push(s, THOUSAND); if (n % 1000) number(s, n % 1000);
  }
  static void read(State* s, const char* t) {
    using namespace TalkBank;
    s->ntok = 0;
    const int len = (int)strlen(t);
    for (int i = 0; i < len;) {
      char c = t[i];
      if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
      if (c >= '0' && c <= '9') {
        int j = i;
        while (j < len && t[j] >= '0' && t[j] <= '9') j++;
        auto alpha = [](char x) { return (x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z'); };
        const bool touches = (i > 0 && alpha(t[i - 1])) || (j < len && alpha(t[j]));
        if (touches || (j - i > 1 && t[i] == '0') || j - i > 4) {
          for (int k = i; k < j; k++) push(s, NUMBER + (t[k] - '0'));
        } else {
          int n = 0;
          for (int k = i; k < j; k++) n = n * 10 + (t[k] - '0');
          number(s, n);
        }
        i = j;
        continue;
      }
      if (c >= 'a' && c <= 'z') push(s, LETTER + (c - 'a'));
      else if (c == '.') push(s, DOT);
      else if (c == ':') push(s, COLON);
      else if (c == '-') push(s, DASH);
      else if (s->ntok && s->tok[s->ntok - 1] != PAUSE) push(s, PAUSE);
      i++;
    }
  }
  static void start(State* s) {
    char buf[16];
    const int what = (int)lrintf(s->what);
    const char* t = (what != NUMBER && Modules::cardText) ? Modules::cardText(what) : nullptr;
    if (!t || !*t) {
      const int n = (int)lrintf(s->number);
      int k = 0;
      char rev[12];
      int v = n < 0 ? 0 : n;
      do { rev[k++] = (char)('0' + v % 10); v /= 10; } while (v && k < 11);
      for (int i = 0; i < k; i++) buf[i] = rev[k - 1 - i];
      buf[k] = 0;
      t = buf;
    }
    read(s, t);
    s->ti = 0; s->frame = -1; s->gap = 0; s->speaking = s->ntok > 0;
    s->turn++;
  }

  // ── the decoder, one 8 kHz sample ─────────────────────────────────────────
  static void load(State* s, int f) {
    const uint8_t* d = TalkBank::DATA + (size_t)f * TalkBank::FRAME_BYTES;
    memcpy(s->prev, s->cur, sizeof s->cur);
    s->cur[0] = d[0];
    s->cur[1] = d[1];
    for (int i = 0; i < TalkBank::ORDER; i++) s->cur[2 + i] = (float)(int8_t)d[2 + i] * (1.0f / 127.0f);
  }
  static void silence(State* s) { memset(s->cur, 0, sizeof s->cur); memset(s->prev, 0, sizeof s->prev); }
  /* The next token: a word's frames, or a gap. False when the utterance is over. */
  static bool next(State* s) {
    using namespace TalkBank;
    while (s->ti < s->ntok) {
      const int t = s->tok[s->ti++];
      if (t == PAUSE) { s->gap = PAUSE_FRAMES * FRAME; return true; }
      if (t >= 0 && t < WORDS) {
        s->first = WORD[t][0]; s->frames = WORD[t][1]; s->frame = 0; s->sub = 0;
        if (s->frames) { load(s, s->first); return true; }
      }
    }
    return false;
  }
  static float sample8k(State* s) {
    using namespace TalkBank;
    if (s->gap > 0) { s->gap--; return decay(s); }
    if (s->frame < 0) {
      if (!next(s)) { s->speaking = false; return decay(s); }
      if (s->gap > 0) { s->gap--; return decay(s); }
    }
    const float t = (float)s->sub / FRAME;
    const float* c = s->cur; const float* p = s->prev;
    const float level = p[0] + (c[0] - p[0]) * t;
    const int per = (int)c[1];
    const float g = c[0] == 0 ? 0.0f : expf(level * (0.05f * 2.302585f / 2.5f)) * (1.0f / 32768.0f);
    float e;
    if (per) {
      if (++s->phase >= per) { s->phase = 0; e = sqrtf((float)per); } else e = 0;
    } else {
      s->rnd = s->rnd * 1664525u + 1013904223u;
      e = ((float)(s->rnd >> 8) * (1.0f / 8388608.0f) - 1.0f) * 1.732f;
    }
    float u = e * g;
    for (int i = ORDER; i > 0; i--) {
      const float k = p[1 + i] + (c[1 + i] - p[1 + i]) * t;
      u += k * s->b[i - 1];
      s->b[i] = s->b[i - 1] - k * u;
    }
    s->b[0] = u;
    s->de = u + PRE * s->de;
    if (++s->sub >= FRAME) {
      s->sub = 0;
      if (++s->frame >= s->frames) { s->frame = -1; s->gap = GAP_FRAMES * FRAME; load0(s); }
      else load(s, s->first + s->frame);
    }
    return s->de;
  }
  static void load0(State* s) { memcpy(s->prev, s->cur, sizeof s->cur); memset(s->cur, 0, sizeof s->cur); }
  /* In a gap: the filter rings out, nothing drives it. */
  static float decay(State* s) {
    s->de *= 0.98f;
    for (int i = 0; i <= TalkBank::ORDER; i++) s->b[i] *= 0.9f;
    return s->de;
  }

  // ── the module ────────────────────────────────────────────────────────────
  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->sr = (float)sampleRate;
    s->step = 8000.0f / s->sr;
    s->lpA = 1.0f - expf(-2.0f * 3.14159265f * 3400.0f / s->sr);
    for (uint8_t i = 0; i < self.paramCount && i < 5; i++) set(s, i, self.params[i].def);
    clear(s);
    return s;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const int side = (int)lrintf(s->side);
    const bool alt = side == 3;
    const float onL = side == 2 || (alt && (s->turn & 1) == 0) ? 0.0f : 1.0f;
    const float onR = side == 1 || (alt && (s->turn & 1) == 1) ? 0.0f : 1.0f;
    for (int n = 0; n < frames; n++) {
      if (!s->speaking) {
        if (s->wait > 0) s->wait--;
        else { start(s); }
      }
      s->acc += s->step;
      while (s->acc >= 1.0f) {
        s->acc -= 1.0f;
        s->y0 = s->y1;
        s->y1 = s->speaking ? sample8k(s) : decay(s);
        if (!s->speaking && s->wait == 0) s->wait = (int)(s->interval * s->sr);
      }
      const float y = s->y0 + (s->y1 - s->y0) * s->acc;
      s->lp += s->lpA * (y - s->lp);
      const float v = s->lp * s->gain;
      out[0][n] = in[0][n] + v * onL;
      out[1][n] = in[1][n] + v * onR;
    }
    if (fabsf(s->lp) < 1e-9f) s->lp = 0;
    if (fabsf(s->de) < 1e-9f) s->de = 0;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    memset(s->b, 0, sizeof s->b);
    silence(s);
    s->de = s->lp = s->y0 = s->y1 = 0; s->acc = 1;
    s->speaking = false; s->wait = 0; s->ntok = 0; s->frame = -1; s->gap = 0; s->turn = 0; s->phase = 0;
  }
  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    switch (i) {
      case 0: s->what = v; break;
      case 1: s->number = v; break;
      case 2: s->interval = v; break;
      case 3: s->level = v; s->gain = powf(10.0f, v / 20.0f) * 2.4f; break;   // the bank peaks near −7.6 dBFS: Level is the peak
      case 4: s->side = v; break;
    }
  }
  static constexpr uint32_t bytes() { return (uint32_t)sizeof(State); }
};
