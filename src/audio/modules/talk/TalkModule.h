#pragma once
/* TALK — the card says things (MESURES §410): a number, its IP address, its MAC, its chip id, the open
 * composition's number. English, letters and numbers only: "ten dot sixty eight dot one hundred eighty dot
 * one". A test signal that speaks: each card of a hall says which it is.
 *
 * The voice: the words of TalkBank.h (CMU Flite's awb, in IMA ADPCM at 8 kHz, in the flash — §411: the LPC
 * of §410 lost the consonants), decoded a sample at a time, then brought to the card's rate (linear
 * interpolation and a one-pole low-pass at 3.4 kHz). The silences (talk_text.py has the same): the words
 * of ONE number joined (30 ms: "one hundred ninety two"), 150 ms between two items, 200 ms before a
 * dot / colon / dash and 350 ms after it, 300 ms more for a pause.
 *
 * A GENERATOR (module.json "generator": true, like test): an effect that ADDS its voice to what comes in, so
 * it speaks as soon as its cue plays, no note. It says its text, waits `interval` seconds, says it again —
 * the text read anew each time (an address that changed is said changed). Side: both, left, right, or
 * each side in turn. What it reads (talk_text.py has the same rules): a run of digits is a NUMBER up to
 * 9 999 (110 → one hundred ten), spelled digit by digit beyond, or with a leading 0, or touching a letter
 * (c7 → see seven); letters spelled; . : - said dot, colon, dash.
 *
 * AN EXTERNAL (MESURES §515): not in the firmware; loaded when a cue names it, or by the test lane while it speaks.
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
  static constexpr int SAY_NUMBER = 0;     // never NUMBER: it hid TalkBank::NUMBER, and every digit was said a letter (§411)

  static constexpr int MAX_TOKENS = 64;
  static constexpr int PAUSE = -1;            // a token: a silence (a space, a comma)
  static constexpr int JOINED = 0x100;        // a token's flag: a word of the same number as the one before
  // The silences, in 8 kHz samples.
  static constexpr int GAP_JOIN = 240, GAP_WORD = 1200, GAP_BEFORE_SIGN = 1600, GAP_AFTER_SIGN = 2800,
                       GAP_PAUSE = 2400;

  struct State {
    float what = 0, number = 1, interval = 2, level = -12, side = 0;   // module.json's order
    float sr = 48000, step = 8000.0f / 48000, gain = 0.25f, lpA = 0.5f;
    // The utterance.
    int16_t tok[MAX_TOKENS];
    int ntok = 0, ti = 0;                   // tokens, the next one
    int word = -1;                          // the word being said (−1: none)
    uint32_t pos = 0, len = 0;              // its sample, its samples
    int gap = 0;                            // 8 kHz samples of silence left
    int wait = 0;                           // card-rate samples before the next utterance
    int turn = 0;                           // utterances said (alternate side)
    bool speaking = false;
    // The decoder (8 kHz).
    int pred = 0, index = 0;
    // To the card's rate.
    float acc = 1, y0 = 0, y1 = 0, lp = 0;
  };

  // ── the text ──────────────────────────────────────────────────────────────
  static void push(State* s, int t) { if (s->ntok < MAX_TOKENS) s->tok[s->ntok++] = (int16_t)t; }
  static void number(State* s, int n) {
    using namespace TalkBank;
    if (n < 20) { push(s, TalkBank::NUMBER + n); return; }
    if (n < 100) { push(s, TENS + n / 10 - 2); if (n % 10) push(s, JOINED | (TalkBank::NUMBER + n % 10)); return; }
    if (n < 1000) { push(s, TalkBank::NUMBER + n / 100); push(s, JOINED | HUNDRED); if (n % 100) joined(s, n % 100); return; }
    number(s, n / 1000); push(s, JOINED | THOUSAND); if (n % 1000) joined(s, n % 1000);
  }
  /* The rest of a number: its first word joined too. */
  static void joined(State* s, int n) { const int a = s->ntok; number(s, n); if (s->ntok > a) s->tok[a] |= JOINED; }
  static void read(State* s, const char* t) {
    using namespace TalkBank;
    s->ntok = 0;
    int len = 0;
    while (t[len]) len++;                   // strlen is not an import
    for (int i = 0; i < len;) {
      char c = t[i];
      if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
      if (c >= '0' && c <= '9') {
        int j = i;
        while (j < len && t[j] >= '0' && t[j] <= '9') j++;
        auto alpha = [](char x) { return (x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z'); };
        const bool touches = (i > 0 && alpha(t[i - 1])) || (j < len && alpha(t[j]));
        if (touches || (j - i > 1 && t[i] == '0') || j - i > 4) {
          for (int k = i; k < j; k++) push(s, TalkBank::NUMBER + (t[k] - '0'));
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
    const char* t = (what != SAY_NUMBER && Modules::cardText) ? Modules::cardText(what) : nullptr;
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
    s->ti = 0; s->word = -1; s->gap = 0; s->pred = 0; s->index = 0; s->speaking = s->ntok > 0;
    s->turn++;
  }

  // ── the decoder, one 8 kHz sample ─────────────────────────────────────────
  static bool sign(int w) { return w == TalkBank::DOT || w == TalkBank::COLON || w == TalkBank::DASH; }
  /* The silence after the word `w`, before the next token that is not a pause (talk_text.gap_after). */
  static int gapAfter(const State* s, int w) {
    int k = s->ti;
    while (k < s->ntok && s->tok[k] == PAUSE) k++;
    if (k >= s->ntok) return 0;
    if (sign(w)) return GAP_AFTER_SIGN;
    if (s->tok[k] & JOINED) return GAP_JOIN;
    if (sign(s->tok[k])) return GAP_BEFORE_SIGN;
    return GAP_WORD;
  }
  /* The next token: a word, or a pause. False when the utterance is over. */
  static bool next(State* s) {
    while (s->ti < s->ntok) {
      const int t = s->tok[s->ti++];
      if (t == PAUSE) { s->gap += GAP_PAUSE; return true; }
      const int w = t & ~JOINED;
      if (w >= 0 && w < TalkBank::WORDS && TalkBank::WORD[w][1]) {
        s->word = w; s->pos = 0; s->len = TalkBank::WORD[w][1]; s->pred = 0; s->index = 0;
        return true;
      }
    }
    return false;
  }
  static float sample8k(State* s) {
    using namespace TalkBank;
    for (;;) {
      if (s->gap > 0) { s->gap--; return 0; }
      if (s->word >= 0) break;
      if (!next(s)) { s->speaking = false; return 0; }
    }
    const uint8_t byte = DATA[WORD[s->word][0] + (s->pos >> 1)];
    const int code = (s->pos & 1) ? byte >> 4 : byte & 15;
    const int st = STEPS[s->index];
    int diff = st >> 3;
    if (code & 4) diff += st;
    if (code & 2) diff += st >> 1;
    if (code & 1) diff += st >> 2;
    int p = (code & 8) ? s->pred - diff : s->pred + diff;
    s->pred = p < -32768 ? -32768 : (p > 32767 ? 32767 : p);
    const int i = s->index + INDEX[code & 7];
    s->index = i < 0 ? 0 : (i > 88 ? 88 : i);
    if (++s->pos >= s->len) { s->gap = gapAfter(s, s->word); s->word = -1; }
    return (float)s->pred * (1.0f / 32768.0f);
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
        s->y1 = s->speaking ? sample8k(s) : 0.0f;
        if (!s->speaking && s->wait == 0) s->wait = (int)(s->interval * s->sr);
      }
      const float y = s->y0 + (s->y1 - s->y0) * s->acc;
      s->lp += s->lpA * (y - s->lp);
      const float v = s->lp * s->gain;
      out[0][n] = in[0][n] + v * onL;
      out[1][n] = in[1][n] + v * onR;
    }
    if (fabsf(s->lp) < 1e-9f) s->lp = 0;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->lp = s->y0 = s->y1 = 0; s->acc = 1;
    s->speaking = false; s->wait = 0; s->ntok = 0; s->word = -1; s->gap = 0; s->turn = 0; s->pred = s->index = 0;
  }
  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    switch (i) {
      case 0: s->what = v; break;
      case 1: s->number = v; break;
      case 2: s->interval = v; break;
      case 3: s->level = v; s->gain = powf(10.0f, v / 20.0f) / 0.9f; break;   // the bank peaks at 0.9: Level is the peak
      case 4: s->side = v; break;
    }
  }
  static constexpr uint32_t bytes() { return (uint32_t)sizeof(State); }
};
