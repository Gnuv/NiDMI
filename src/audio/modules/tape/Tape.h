#pragma once
/* TAPE — ONE engine, five tape machines, the SAME knobs: Input, Lows, Highs, Flutter, Wear, Output, Mix. After
 * Airwindows (Chris Johnson, MIT: LICENSE): FromTape, Tape, ToTape6, ToTape9, ChromeOxide, their arithmetic kept — with
 * the knobs in the middle a machine IS the original (hardware/bench/dsp/tape.sh of the app holds it to that). Shared:
 *   - ONE transport for both sides (slow wow and quicker flutter), so a mono sound stays mono;
 *   - Wear is TapeDust, a gain torn at each sample; on Modern it also starves the bias (TapeBias), on Chrome it also
 *     loosens the highs;
 *   - the level is worked out from the machine's own curve (makeup), so Input and the menu change the colour, not the
 *     loudness;
 *   - the machine changes while it plays, by a 20 ms crossfade, the new one starting from silence.
 * No libm on the audio path (distortion/CurveMath.h). */
#include <new>
#include "../Module.h"
#include "../distortion/CurveMath.h"

struct Tape {
  enum { P_MACHINE, P_INPUT, P_LOWS, P_HIGHS, P_FLUTTER, P_WEAR, P_OUTPUT, P_MIX, P_COUNT };
  enum { CLEAN, WARM, CLASSIC, MODERN, CHROME, MACHINES };
  enum { G_DRIVE, G_LOWS, G_HIGHS, G_WOW, G_FLUT, G_DUST, G_DUSTLVL, G_HISS, G_WEAR, G_SHELF, G_LOWSHELF, G_OUT, G_MIX, G_COUNT };   // what ramps
  static constexpr int LINE = 1024;           // the transport's delay, frames

  struct Head { float roll[2], bump[2], qa[2][2], qb[2][2], last; };                       // Warm, Classic
  struct Modern {
    float enc, encAvg, encComp, dec, decAvg, decComp, stick[9], hys, lastDark, hb, qa[2], qb[2], last;
    float pre[3][8], post[3][8];
  };
  struct Clean { float hp[26], roll[3]; };
  struct Chrome { float iir[4], hist[4], low; };
  struct Side { Head warm, classic; Modern modern; Clean clean; Chrome chrome; float shelf; };
  struct State {
    float p[P_COUNT], glide[P_COUNT];
    float rate, scale, fadeStep, shelfK, lowK, wowHz, flutHz;    // the rates in turns a sample
    float qBump[4], qBody[4], qA[4], qB[4];
    int machine, from; float fade, makeup, fromMakeup;
    bool started;
    float g[G_COUNT];
    int head, pos; bool flip; uint8_t third;
    float wow, flut, wowNext, flutNext;                    // where the transport is, and how fast this turn goes
    uint32_t seed;
    Side side[2];
    float line[LINE][2];
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void band(float* q, float f, float res) {         // a bandpass: b0, b2, a1, a2
    const float k = tanf(3.14159265f * f), n = 1.0f / (1.0f + k / res + k * k);
    q[0] = k / res * n; q[1] = -q[0]; q[2] = 2.0f * (k * k - 1.0f) * n; q[3] = (1.0f - k / res + k * k) * n;
  }
  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    s->scale = s->rate / 44100.0f;
    s->fadeStep = 1.0f / (0.020f * s->rate);
    s->shelfK = 1.0f - expf(-6.2831853f * 3000.0f / s->rate);
    s->lowK = 1.0f - expf(-6.2831853f * 140.0f / s->rate);
    s->wowHz = 1.1f / s->rate; s->flutHz = 11.0f / s->rate;
    band(s->qBump, 0.0072f / s->scale, 0.0009f); band(s->qBody, 0.032f / s->scale, 0.0007f);
    band(s->qA, 68.75f / s->rate, 0.618033989f); band(s->qB, 68.75f * 0.9375f / s->rate, 0.618033989f);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }
  static void rest(State* s, int machine) {                // one machine, from silence
    for (Side& c : s->side) switch (machine) {
      case CLEAN: c.clean = Clean(); break;
      case WARM: c.warm = Head(); break;
      case CLASSIC: c.classic = Head(); break;
      case MODERN: c.modern = Modern(); c.modern.encComp = c.modern.decComp = 1.0f; break;
      default: c.chrome = Chrome(); break;
    }
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    for (int m = 0; m < MACHINES; m++) rest(s, m);
    s->side[0].shelf = s->side[1].shelf = 0.0f;
    memset(s->line, 0, sizeof s->line);
    s->head = s->pos = 0; s->flip = false; s->third = 0;
    s->wow = s->flut = 0.0f; s->wowNext = s->flutNext = 0.7f; s->seed = 0x9E3779B9u;
    s->started = false; s->fade = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
  static inline float run(const float* q, float* z, float x) {
    const float o = x * q[0] + z[0];
    z[0] = z[1] - o * q[2]; z[1] = x * q[1] - o * q[3];
    return o;
  }
  /* 1 − cos(|x|·π/2), its sign x's: the bend of the highs that Airwindows' tapes take away. */
  static inline float bend(float x) {
    float y = fabsf(x) * curve::HALF_PI; if (y > curve::HALF_PI) y = curve::HALF_PI;
    const float z = y * y, b = z * (0.5f - z * (0.041666667f - z * (0.0013888889f - z * 0.0000245f)));
    return x > 0.0f ? b : -b;
  }
  static inline float spiral(float v) { v = curve::clip(v, 1.25331414f); const float v2 = v * v; return v * curve::sinc2(v2 * v2); }
  static inline float mojo(float v) { v = curve::clip(v, 1.0f); const float a = v * curve::HALF_PI; return a * curve::sinc2(a * a * sqrtf(fabsf(v))); }
  static inline float hack(float v) {                      // TapeHack: about a sine, that lets go later
    v = curve::clip(v, 2.305929007734908f);
    const float z = v * v;
    return v * (1.0f - z * (0.16666667f - z * (0.014492754f - z * (0.00039524442f - z * (0.0000044447288f - z * 1.0020844e-7f)))));
  }
  static inline float adclip(float v, float& last) {
    constexpr float R = 0.99f, S = 0.618033989f;
    if (last >= R) last = v < R ? R * S + v * (1.0f - S) : R;
    if (last <= -R) last = v > -R ? -R * S + v * (1.0f - S) : -R;
    if (v > R) v = last < R ? R * S + last * (1.0f - S) : R;
    if (v < -R) v = last > -R ? -R * S + last * (1.0f - S) : -R;
    last = v = curve::clip(v, R);
    return v;
  }
  /* ln(1 + 255·d)/2.408, d in 0..1: by its bits */
  static inline float mulaw(float d) {
    const float v = 1.0f + 255.0f * d;
    uint32_t b; memcpy(&b, &v, 4);
    int32_t e = (int32_t)(b >> 23) - 127;
    b = (b & 0x7FFFFFu) | 0x3F800000u;
    float m; memcpy(&m, &b, 4);
    if (m > 1.41421356f) { m *= 0.5f; e++; }
    const float t = (m - 1.0f) / (m + 1.0f), t2 = t * t;
    return ((float)e * 0.693147181f + t * (2.0f + t2 * (0.66666667f + t2 * (0.4f + t2 * 0.2857143f)))) * 0.415240282f;
  }
  static inline float dubly(float v, float& iir, float& avg, float& comp, float f, float k1, float k2, float amount) {
    iir += (v - iir) * f;
    const float hi = v - iir, x = curve::clip(hi * k1 + avg, 1.0f);
    avg = hi * k2;
    const float d = fabsf(x);
    if (d > 1.0e-9f) { const float a = mulaw(d); comp += ((a > 0.0f ? d / a : d) - comp) * f; v += x * comp * amount; }
    return v;
  }
  static inline float dark(float (*a)[8], float v, int n, int pos) {   // the averages of 8, 4, 2: by the sample rate
    static constexpr int N[3] = {8, 4, 2};
    for (int k = 0; k < 3; k++) if (n >= N[k]) {
      a[k][pos & (N[k] - 1)] = v;
      float s = 0.0f; for (int i = 0; i < N[k]; i++) s += a[k][i];
      v = s / (float)N[k];
    }
    return v;
  }

  /* What a machine needs worked out once a block. */
  struct Job { float cut, roll, under, overInv, glitch, noise, density, treble; };

  /* Warm (Tape) and Classic (ToTape6): the sound through a sine, a very wide band and an arcsine; what that takes away
   * is given back undriven; two head bumps, taking turns. */
  static inline float heads(const State* s, Head& h, float x, const float* g, bool classic, float roll) {
    const int f = s->flip ? 0 : 1;
    h.roll[f] += (x - h.roll[f]) * roll;
    const float highs = x - h.roll[f];
    float b = h.bump[f] + x * 0.05f;
    b -= b * b * b * (0.12f / s->scale);
    h.bump[f] = curve::asinFast(run(s->qBump, h.qa[f], curve::sinAny(b)));
    float v = curve::asinFast(run(s->qBody, h.qb[f], curve::sinAny(x)));
    const float ground = x - v;
    v = v * g[G_DRIVE] - bend(highs) * (classic ? 1.0f : 2.0f - 2.0f * g[G_HIGHS]);
    if (!classic) v = spiral(v);
    const float sup = (1.0f - fabsf(v)) * 0.00013f;
    for (float& k : h.bump) { if (k > sup) k -= sup; if (k < -sup) k += sup; }
    const float bump = (h.bump[0] + h.bump[1]) * g[G_LOWS] * (classic ? 0.25f : 0.1f) * g[G_DRIVE];
    v = classic ? mojo(v + bump) + ground : v + ground + bump;
    return adclip(v, h.last);
  }
  static inline float modern(const State* s, Modern& m, float x, const float* g, float under, float overInv) {
    const float f = 0.5f / s->scale;
    float v = dubly(x * g[G_DRIVE], m.enc, m.encAvg, m.encComp, f, 2.848f, 1.152f, g[G_HIGHS] * 2.0f);
    if (under > 0.0f) for (float& k : m.stick) {           // a starved bias: the slow parts of the wave stick
      const float was = k * 1.02564103f, stuck = fabsf(v - was) * overInv;
      if (stuck < 1.0f) v = was + (v - was) * stuck;
      k = v * 0.975f;
    }
    const float a = 1.0f - fabsf(v);
    m.hys = curve::clip(m.hys + v * fabsf(v), 0.011449f) * 0.999f;
    v += m.hys * a * a * 0.012f;
    const int n = (int)(s->scale * 2.0f);
    float d = dark(m.pre, v, n, s->pos);
    float slew = fabsf(m.lastDark - v) * 0.12f * s->scale; if (slew > 1.0f) slew = 1.0f;
    slew *= 2.0f; m.lastDark = d;
    v = hack(v + (d - v) * slew);
    d = dark(m.post, v, n, s->pos);
    v += (d - v) * slew;
    m.hb += v * g[G_LOWS] * 0.1f / s->scale;
    m.hb -= m.hb * m.hb * m.hb * 0.0618f / s->scale;
    v += run(s->qB, m.qb, run(s->qA, m.qa, m.hb)) * g[G_LOWS] * 0.5f;
    float out = (g[G_HIGHS] - 1.0f) * 2.0f; if (out < -1.0f) out = -1.0f;
    return adclip(dubly(v, m.dec, m.decAvg, m.decComp, f, 2.628f, 1.372f, out), m.last);
  }
  /* FromTape: 26 gentle low cuts in a row, and highs averaged at random over three samples. */
  static inline float clean(State* s, Clean& c, float x, const float* g, float randy) {
    float v = x * g[G_DRIVE], t = v;
    const float cut = 0.004f * (1.0f - g[G_LOWS]) / s->scale;
    const float roll = (g[G_HIGHS] < 0.5f ? 0.15f + 0.7f * g[G_HIGHS] : g[G_HIGHS]) / s->scale;   // never stopped
    for (float& k : c.hp) { k += (t - k) * cut; t -= k; }
    v = t;
    const int k = s->third;
    float* m = c.roll;
    m[k] += (v - m[k]) * roll;
    float b = (1.0f - 2.0f * randy) * m[k];
    b += randy * (m[0] + m[1] + m[2] - m[k]);
    m[k] = b;
    return v - bend(v - b);
  }
  /* ChromeOxide: the highs, thin, their arrival wandering by up to four samples; the lows through the tape's curve. */
  static inline float chrome(State* s, Chrome& c, float x, const float* g, const Job& j) {
    const int a = s->flip ? 0 : 1;
    const float bias = 0.38f * s->scale;
    c.iir[a] += (x - c.iir[a]) * j.cut;
    float v = x - c.iir[a];
    const float e = fabsf(v) * j.glitch;
    c.iir[2 + a] += (x - v * e * e - c.iir[2 + a]) * j.cut;
    const float r = bias + rnd(s->seed) * j.noise;
    float* h = c.hist;
    float t = v;
    if (r < 1.0f) t = v * r + h[0] * (1.0f - r);
    else if (r < 2.0f) t = h[0] * (r - 1.0f) + h[1] * (2.0f - r);
    else if (r < 3.0f) t = h[1] * (r - 2.0f) + h[2] * (3.0f - r);
    else if (r < 4.0f) t = h[2] * (r - 3.0f) + h[3] * (4.0f - r);
    h[3] = h[2]; h[2] = h[1]; h[1] = h[0]; h[0] = v;
    t = curve::sinHalf(curve::clip(t * j.density, curve::HALF_PI)) * j.treble * g[G_HIGHS];
    c.low += (c.iir[2 + a] - c.low) * s->lowK;
    return t * g[G_DRIVE] + hack((c.iir[2 + a] + c.low * g[G_LOWSHELF]) * g[G_DRIVE] * 0.5f) * 2.0f;
  }

  /* The gain that gives back the level that came in: the machine's curve on 8 values spread as a sound at −18 dB is. */
  static float makeup(int machine, float drive) {
    if (machine == CLEAN) return 1.12f / drive;                  // its low cut given back
    static constexpr float Q[8] = {0.0784f, 0.2372f, 0.4023f, 0.5791f, 0.7764f, 1.0100f, 1.3180f, 1.8627f};
    float in = 0.0f, sq = 0.0f;
    for (float q : Q) {
      const float x = q * 0.126f, y = machine == WARM ? spiral(x * drive) : machine == CLASSIC ? mojo(x * drive)
                    : machine == MODERN ? hack(x * drive) : hack(x * drive * 0.5f) * 2.0f;
      in += x * x; sq += y * y;
    }
    return sqrtf(in / (sq + 1.0e-12f));
  }
  static inline float db(float v) { return expf(v * 0.115129255f); }

  static void target(const float* v, float* g) {
    g[G_DRIVE] = db(v[P_INPUT]); g[G_LOWS] = v[P_LOWS]; g[G_HIGHS] = v[P_HIGHS];
    const float f = v[P_FLUTTER] * v[P_FLUTTER];           // wow up to ±2.5 % of the speed, flutter ±1 %
    g[G_WOW] = f; g[G_FLUT] = f;
    g[G_DUST] = v[P_WEAR] * v[P_WEAR] * 5.0f;              // TapeDust: a division by 1 + 0.4·r + (0..1)·r
    const float o = 1.0f + 0.4f * g[G_DUST];
    g[G_DUSTLVL] = sqrtf(o * (o + g[G_DUST]));             // and the level it takes, given back
    g[G_HISS] = g[G_DUST] * 0.0006f;
    g[G_WEAR] = v[P_WEAR];
    g[G_SHELF] = db((v[P_HIGHS] - 0.5f) * 12.0f) - 1.0f;   // Highs, for quiet sounds too: ±6 dB above 3 kHz
    g[G_LOWSHELF] = db((v[P_LOWS] - 0.5f) * 18.0f) - 1.0f; // Lows on Chrome, that has no head bump
    g[G_OUT] = db(v[P_OUTPUT]); g[G_MIX] = v[P_MIX];
  }

  static Job job(const State* s, int machine, const float* g) {
    Job j = {};
    const float soft = 1.0f - g[G_HIGHS];
    switch (machine) {
      case CLEAN: break;
      case WARM: j.roll = 0.381966f / s->scale; break;
      case CLASSIC: j.roll = (1.0f - soft * soft * 0.45f) / s->scale; break;
      case MODERN: {
        const float w = g[G_WEAR] * 0.8f, w2 = w * w;
        j.under = w2 * w2 * 0.25f / s->scale; if (j.under < 1.0e-7f) j.under = 0.0f; else j.overInv = 1.0f / j.under;
        break;
      }
      default: {
        const float inten = 1.15f + g[G_WEAR] * 1.6f, q = 1.0f - inten / 11.52f;
        j.cut = q * q / s->scale; j.glitch = (inten - 1.0f) * inten * inten;
        j.noise = inten / 1.38f * s->scale; j.density = (inten * 80.0f + 1.0f) * inten * inten;
        j.treble = (inten + 1.0f) / (inten * 80.0f + 1.0f);
        break;
      }
    }
    return j;
  }
  static inline float machine(State* s, int which, int c, float x, const float* g, const Job& j, float randy) {
    Side& d = s->side[c];
    switch (which) {
      case CLEAN: return clean(s, d.clean, x, g, randy);
      case WARM: return heads(s, d.warm, x, g, false, j.roll);
      case CLASSIC: return heads(s, d.classic, x, g, true, j.roll);
      case MODERN: return modern(s, d.modern, x, g, j.under, j.overInv);
      default: return chrome(s, d.chrome, x, g, j);
    }
  }
  /* What rings below hearing is put out: a denormal costs the processor dear. */
  static void settle(float* v, int n) { for (int i = 0; i < n; i++) if (fabsf(v[i]) < 1.0e-20f) v[i] = 0.0f; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    if (frames <= 0) return;
    int want = (int)(s->p[P_MACHINE] + 0.5f); want = want < 0 ? 0 : (want >= MACHINES ? MACHINES - 1 : want);
    if (!s->started) {                                     // from silence: at once where the knobs are
      memcpy(s->glide, s->p, sizeof s->p);
      s->machine = s->from = want; s->fade = 1.0f; target(s->glide, s->g);
      s->makeup = s->fromMakeup = makeup(want, s->g[G_DRIVE]); s->started = true;
    }
    const float k = (float)frames / ((float)frames + 0.015f * s->rate);     // knobs glide, 15 ms;
    const float slow = (float)frames / ((float)frames + 0.3f * s->rate);    // the transport, 300: a delay moved is a pitch
    bool moves = false;
    for (int i = 1; i < P_COUNT; i++) {
      const float d = s->p[i] - s->glide[i];
      if (d == 0.0f) continue;
      moves = true;
      if (fabsf(d) < 1.0e-5f) s->glide[i] = s->p[i]; else s->glide[i] += d * (i == P_FLUTTER ? slow : k);
    }
    if (want != s->machine && s->fade >= 1.0f) {
      s->from = s->machine; s->fromMakeup = s->makeup; s->machine = want; s->fade = 0.0f;
      rest(s, want); s->makeup = makeup(want, s->g[G_DRIVE]);
    }
    float g[G_COUNT], step[G_COUNT];
    memcpy(g, s->g, sizeof g);
    const float n = 1.0f / (float)frames;
    float mk = s->makeup, fmk = s->fromMakeup, mkStep = 0.0f, fmkStep = 0.0f;
    if (moves) {
      target(s->glide, s->g);
      for (int i = 0; i < G_COUNT; i++) step[i] = (s->g[i] - g[i]) * n;
      s->makeup = makeup(s->machine, s->g[G_DRIVE]); s->fromMakeup = makeup(s->from, s->g[G_DRIVE]);
      mkStep = (s->makeup - mk) * n; fmkStep = (s->fromMakeup - fmk) * n;
    }
    const Job now = job(s, s->machine, s->g), old = s->fade < 1.0f ? job(s, s->from, s->g) : now;
    settle(&s->side[0].warm.roll[0], (sizeof s->side) / (sizeof(float)));
    float wowDepth = 0.025f * s->rate / (6.2831853f * 0.77f), flutDepth = 0.010f * s->rate / (6.2831853f * 7.7f);
    const float fit = (LINE - 2) * 0.5f / (wowDepth + flutDepth); if (fit < 1.0f) { wowDepth *= fit; flutDepth *= fit; }
    for (int i = 0; i < frames; i++) {
      if (moves) { for (int j = 0; j < G_COUNT; j++) g[j] += step[j]; mk += mkStep; fmk += fmkStep; }
      s->head = (s->head - 1) & (LINE - 1);
      s->line[s->head][0] = in[0][i]; s->line[s->head][1] = in[1][i];
      // the transport: each turn of the wow and of the flutter goes at its own speed
      s->wow += s->wowHz * s->wowNext; if (s->wow >= 1.0f) { s->wow -= 1.0f; s->wowNext = 0.4f + 0.6f * rnd(s->seed); }
      s->flut += s->flutHz * s->flutNext; if (s->flut >= 1.0f) { s->flut -= 1.0f; s->flutNext = 0.4f + 0.6f * rnd(s->seed); }
      float at = 0.0f;
      if (g[G_WOW] > 0.0f) at = g[G_WOW] * wowDepth * (1.0f + curve::sinAny(s->wow * 6.2831853f)) + g[G_FLUT] * flutDepth * (1.0f + curve::sinAny(s->flut * 6.2831853f));
      const int whole = (int)at; const float part = at - (float)whole;
      const float* a = s->line[(s->head + whole) & (LINE - 1)]; const float* b = s->line[(s->head + whole + 1) & (LINE - 1)];
      const float randy = rnd(s->seed) * (1.0f - g[G_HIGHS]) * 0.5f;
      const bool fading = s->fade < 1.0f;
      for (int c = 0; c < 2; c++) {
        const float x = a[c] + (b[c] - a[c]) * part;
        float y = machine(s, s->machine, c, x, g, now, randy) * mk;
        if (fading) { const float o = machine(s, s->from, c, x, g, old, randy) * fmk; y = o + (y - o) * s->fade; }
        float& low = s->side[c].shelf;
        low += (y - low) * s->shelfK;
        y += (y - low) * g[G_SHELF];
        if (g[G_DUST] > 0.0f) {
          const float r = rnd(s->seed), torn = (s->flip ? 0.5f - r : r - 0.5f) * g[G_HISS];
          y = y * g[G_DUSTLVL] / (1.0f + g[G_DUST] * (0.4f + r)) + torn;
        }
        y *= g[G_OUT];
        const float dry = in[c][i];
        out[c][i] = dry + (y - dry) * g[G_MIX];
      }
      if (fading) s->fade += s->fadeStep;
      s->pos = (s->pos + 1) & 7; s->flip = !s->flip; s->third = s->third == 2 ? 0 : s->third + 1;
    }
  }
};
