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
 * WHAT KEEPS IT AFFORDABLE on the card (MESURES §518): no libm on the audio path (distortion/CurveMath.h), no division nor
 * square root called (recip, root: the S3 has only the seeds), and one machine at a time over 32 samples, its state in
 * hand — chosen at each sample and one side after the other, it cost twice as much. */
#include <new>
#include "../Module.h"
#include "../distortion/CurveMath.h"

struct Tape {
  enum { P_MACHINE, P_INPUT, P_LOWS, P_HIGHS, P_FLUTTER, P_WEAR, P_OUTPUT, P_MIX, P_COUNT };
  enum { CLEAN, WARM, CLASSIC, MODERN, CHROME, MACHINES };
  enum { G_DRIVE, G_LOWS, G_HIGHS, G_FLUTTER, G_DUST, G_DUSTLVL, G_HISS, G_WEAR, G_SHELF, G_LOWSHELF, G_OUT, G_MIX, G_COUNT };   // what ramps
  static constexpr int CHUNK = 32;            // samples a machine runs at once
  static constexpr int LINE = 1024;           // the transport's delay, frames

  /* Both sides at once: the same arithmetic on the left and the right, so that one's work fills the other's waits (a
   * multiply gives its result cycles later) and a constant is loaded once. */
  struct Two {
    float l, r;
    Two() = default;
    Two(float v) : l(v), r(v) {}
    Two(float a, float b) : l(a), r(b) {}
    friend Two operator+(Two a, Two b) { return {a.l + b.l, a.r + b.r}; }
    friend Two operator-(Two a, Two b) { return {a.l - b.l, a.r - b.r}; }
    friend Two operator*(Two a, Two b) { return {a.l * b.l, a.r * b.r}; }
    Two operator-() const { return {-l, -r}; }
    void operator+=(Two b) { l += b.l; r += b.r; }
    void operator-=(Two b) { l -= b.l; r -= b.r; }
  };
  template <class F> static inline __attribute__((always_inline)) Two each(Two a, F f) { return {f(a.l), f(a.r)}; }
  template <class F> static inline __attribute__((always_inline)) Two each(Two a, Two b, F f) { return {f(a.l, b.l), f(a.r, b.r)}; }
  static inline Two size(Two a) { return {fabsf(a.l), fabsf(a.r)}; }
  static inline Two clip(Two a, float m) { return each(a, [m](float x) { return curve::clip(x, m); }); }
  static inline Two top(Two a, float m) { return each(a, [m](float x) { return x > m ? m : x; }); }

  struct Turn { Two roll, bump, qa[2], qb[2]; };
  struct Head { Turn turn[2]; Two last; };                 // Warm, Classic
  struct Modern {
    Two enc, encAvg, encComp, dec, decAvg, decComp, stick[9], hys, lastDark, hb, qa[2], qb[2], last;
    Two pre[3][8], post[3][8];
  };
  struct Clean { float hp[26], roll[3]; };
  struct Chrome { float iir[4], hist[4], low; };
  struct Side { Clean clean; Chrome chrome; float shelf; };
  struct State {
    float p[P_COUNT], glide[P_COUNT];
    float rate, scale, inv, fadeStep, shelfK, lowK, wowHz, flutHz;    // the rates in turns a sample
    float qBump[4], qBody[4], qA[4], qB[4];
    int machine, from; float fade, makeup, fromMakeup;
    bool started;
    float g[G_COUNT];
    int head, pos; bool flip; uint8_t third;
    float wow, flut, wowNext, flutNext, at;                // where the transport is, how fast this turn goes, its delay
    uint32_t seed;
    Head warm, classic; Modern modern; Side side[2];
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
    s->scale = s->rate / 44100.0f; s->inv = 44100.0f / s->rate;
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
    switch (machine) {
      case WARM: s->warm = Head{}; break;
      case CLASSIC: s->classic = Head{}; break;
      case MODERN: s->modern = Modern{}; s->modern.encComp = s->modern.decComp = Two(1.0f); break;
      default: for (Side& c : s->side) { if (machine == CLEAN) c.clean = Clean(); else c.chrome = Chrome(); }
    }
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    for (int m = 0; m < MACHINES; m++) rest(s, m);
    s->side[0].shelf = s->side[1].shelf = 0.0f;
    memset(s->line, 0, sizeof s->line);
    s->head = s->pos = 0; s->flip = false; s->third = 0;
    s->wow = s->flut = 0.0f; s->wowNext = s->flutNext = 0.7f; s->seed = 0x9E3779B9u;
    s->started = false; s->fade = 1.0f; s->at = -1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
  static inline float recip(float x) {
#ifdef __XTENSA__
    float y, e;
    asm("recip0.s %0,%2\n const.s %1,1\n msub.s %1,%2,%0\n madd.s %0,%0,%1\n const.s %1,1\n msub.s %1,%2,%0\n madd.s %0,%0,%1"
        : "=&f"(y), "=&f"(e) : "f"(x));
    return y;
#else
    return 1.0f / x;
#endif
  }
  static inline float root(float x) {                      // x >= 0
#ifdef __XTENSA__
    if (x < 1.0e-30f) return 0.0f;
    float y; asm("rsqrt0.s %0,%1" : "=f"(y) : "f"(x));
    const float h = 0.5f * x;
    y *= 1.5f - h * y * y; y *= 1.5f - h * y * y;
    return x * y;
#else
    return sqrtf(x);
#endif
  }
  static inline Two sinc2(Two z) { return Two(1.0f) + z * (Two(-0.16666667f) + z * (Two(0.0083333310f) + z * (Two(-0.00019840874f) + z * Two(0.0000027525562f)))); }
  static inline Two sine(Two x) {
    if (fabsf(x.l) > curve::HALF_PI || fabsf(x.r) > curve::HALF_PI) return each(x, [](float v) { return curve::sinAny(v); });
    return x * sinc2(x * x);
  }
  /* asin within ±0.5 (Cephes' five terms, 1e-7), the half-angle above */
  static inline Two arcSmall(Two x) {
    const Two z = x * x;
    return x + x * z * (Two(0.16666752f) + z * (Two(0.074953003f) + z * (Two(0.045470026f) + z * (Two(0.024181311f) + z * Two(0.042163199f)))));
  }
  static inline Two arcsine(Two x) {
    const Two a = size(x);
    if (a.l <= 0.5f && a.r <= 0.5f) return arcSmall(x);
    const Two h = each(a, [](float v) { return v <= 0.5f ? v : root(v >= 1.0f ? 0.0f : (1.0f - v) * 0.5f); }), y = arcSmall(h);
    const auto back = [](float w, float x) { return x < 0.0f ? -w : w; };
    return {back(a.l <= 0.5f ? y.l : curve::HALF_PI - 2.0f * y.l, x.l), back(a.r <= 0.5f ? y.r : curve::HALF_PI - 2.0f * y.r, x.r)};
  }
  static inline Two run(const float* q, Two* z, Two x) {
    const Two o = x * q[0] + z[0];
    z[0] = z[1] - o * q[2]; z[1] = x * q[1] - o * q[3];
    return o;
  }
  /* 1 − cos(|x|·π/2), its sign x's: the bend of the highs that Airwindows' tapes take away. */
  static inline Two bend(Two x) {
    const Two y = top(size(x) * curve::HALF_PI, curve::HALF_PI), z = y * y;
    const Two b = z * (Two(0.5f) - z * (Two(0.041666667f) - z * (Two(0.0013888889f) - z * Two(0.0000245f))));
    return each(b, x, [](float v, float s) { return s > 0.0f ? v : -v; });
  }
  static inline Two spiral(Two v) { v = clip(v, 1.25331414f); const Two z = v * v; return v * sinc2(z * z); }
  static inline Two mojo(Two v) { v = clip(v, 1.0f); const Two a = v * curve::HALF_PI; return a * sinc2(a * a * each(size(v), root)); }
  static inline Two hack(Two v) {                          // TapeHack: about a sine, that lets go later
    v = clip(v, 2.305929007734908f);
    const Two z = v * v;
    return v * (Two(1.0f) - z * (Two(0.16666667f) - z * (Two(0.014492754f) - z * (Two(0.00039524442f) - z * (Two(0.0000044447288f) - z * Two(1.0020844e-7f))))));
  }
  static inline float hack1(float v) {
    v = curve::clip(v, 2.305929007734908f);
    const float z = v * v;
    return v * (1.0f - z * (0.16666667f - z * (0.014492754f - z * (0.00039524442f - z * (0.0000044447288f - z * 1.0020844e-7f)))));
  }
  static inline Two adclip(Two v, Two& last) {             // rarely more than a look at each
    const auto hot = [](float x) { return fabsf(x) > 0.98f; };
    if (hot(v.l) || hot(last.l)) v.l = adclip1(v.l, last.l); else last.l = v.l;
    if (hot(v.r) || hot(last.r)) v.r = adclip1(v.r, last.r); else last.r = v.r;
    return v;
  }
  static float adclip1(float v, float& last) {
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
    const float t = (m - 1.0f) * recip(m + 1.0f), t2 = t * t;
    return ((float)e * 0.693147181f + t * (2.0f + t2 * (0.66666667f + t2 * (0.4f + t2 * 0.2857143f)))) * 0.415240282f;
  }
  static inline Two dubly(Two v, Two& iir, Two& avg, Two& comp, float f, float k1, float k2, float amount) {
    iir += (v - iir) * f;
    const Two hi = v - iir, x = clip(hi * k1 + avg, 1.0f);
    avg = hi * k2;
    const Two d = size(x) + Two(1.0e-9f);
    comp += (d * each(d, [](float a) { return recip(mulaw(a)); }) - comp) * f;
    return v + x * comp * amount;
  }
  static inline Two dark(Two (*a)[8], Two v, int n, int pos) {   // the averages of 8, 4, 2: by the sample rate
    if (n < 4) {                                           // up to 88 kHz: with the sample before
      const Two was = a[2][0]; a[2][0] = v; return n < 2 ? v : (v + was) * 0.5f;
    }
    static constexpr int N[3] = {8, 4, 2};
    for (int k = 0; k < 3; k++) if (n >= N[k]) {
      a[k][pos & (N[k] - 1)] = v;
      Two s = 0.0f; for (int i = 0; i < N[k]; i++) s += a[k][i];
      v = s * (1.0f / (float)N[k]);
    }
    return v;
  }

  /* What a machine needs worked out once a block, and the three knobs that ramp inside it. */
  struct Job { float cut, roll, under, overInv, glitch, noise, density, treble; };
  struct Knobs { float drive, lows, highs, lowShelf, dDrive, dLows, dHighs, dLowShelf; void next() { drive += dDrive; lows += dLows; highs += dHighs; } };

  /* Warm (Tape) and Classic (ToTape6): the sound through a sine, a very wide band and an arcsine; what that takes away
   * is given back undriven; two head bumps, taking turns. */
  template <bool CLASSIC> static void heads(const State* s, Head& kept, const float (*x)[CHUNK], float (*y)[CHUNK], int n, Knobs g, const Job& j) {
    Head h = kept;
    const float squash = 0.12f * s->inv, roll = j.roll;
    int f = s->flip ? 0 : 1;
    for (int i = 0; i < n; i++, f ^= 1) {
      g.next();
      Turn& t = h.turn[f]; Turn& u = h.turn[f ^ 1];
      const Two in = {x[0][i], x[1][i]};
      t.roll += (in - t.roll) * roll;
      const Two highs = in - t.roll;
      Two b = t.bump + in * 0.05f;
      b -= b * b * b * squash;
      b = arcsine(run(s->qBump, t.qa, sine(b)));
      Two v = arcsine(run(s->qBody, t.qb, sine(in)));
      const Two ground = in - v;
      v = v * g.drive - bend(highs) * (CLASSIC ? 1.0f : 2.0f - 2.0f * g.highs);
      if (!CLASSIC) v = spiral(v);
      const Two sup = (Two(1.0f) - size(v)) * 0.00013f;
      const auto less = [](float v, float s) { return v > s ? v - s : (v < -s ? v + s : v); };
      t.bump = b = each(b, sup, less); u.bump = each(u.bump, sup, less);
      const Two bump = (b + u.bump) * (g.lows * (CLASSIC ? 0.25f : 0.1f) * g.drive);
      v = CLASSIC ? mojo(v + bump) + ground : v + ground + bump;
      v = adclip(v, h.last); y[0][i] = v.l; y[1][i] = v.r;
    }
    kept = h;
  }
  static void modern(const State* s, Modern& kept, const float (*x)[CHUNK], float (*y)[CHUNK], int count, Knobs g, const Job& j) {
    Modern m = kept;
    const float f = 0.5f * s->inv, slewK = 0.12f * s->scale, hbDrive = 0.1f * s->inv, hbK = 0.0618f * s->inv;
    const int n = (int)(s->scale * 2.0f);
    for (int i = 0; i < count; i++) {
      g.next();
      Two v = dubly(Two(x[0][i], x[1][i]) * g.drive, m.enc, m.encAvg, m.encComp, f, 2.848f, 1.152f, g.highs * 2.0f);
      if (j.under > 0.0f) for (Two& k : m.stick) {       // a starved bias: the slow parts of the wave stick
        const Two was = k * 1.02564103f;
        v = was + (v - was) * top(size(v - was) * j.overInv, 1.0f);
        k = v * 0.975f;
      }
      const Two a = Two(1.0f) - size(v);
      m.hys = clip(m.hys + v * size(v), 0.011449f) * 0.999f;
      v += m.hys * a * a * 0.012f;
      Two d = dark(m.pre, v, n, s->pos + i);
      const Two slew = top(size(m.lastDark - v) * slewK, 1.0f) * 2.0f; m.lastDark = d;
      v = hack(v + (d - v) * slew);
      d = dark(m.post, v, n, s->pos + i);
      v += (d - v) * slew;
      m.hb += v * (g.lows * hbDrive);
      m.hb -= m.hb * m.hb * m.hb * hbK;
      v += run(s->qB, m.qb, run(s->qA, m.qa, m.hb)) * (g.lows * 0.5f);
      float out = (g.highs - 1.0f) * 2.0f; if (out < -1.0f) out = -1.0f;
      v = adclip(dubly(v, m.dec, m.decAvg, m.decComp, f, 2.628f, 1.372f, out), m.last); y[0][i] = v.l; y[1][i] = v.r;
    }
    kept = m;
  }
  /* FromTape: 26 gentle low cuts in a row, and highs averaged at random over three samples. Both sides at once: the
   * one's arithmetic fills the other's waits. */
  static void clean(State* s, Clean& a, Clean& b, const float* xl, const float* xr, float* yl, float* yr, int n, Knobs g) {
    float pole[26][2], ma[3], mb[3];
    for (int k = 0; k < 26; k++) { pole[k][0] = a.hp[k]; pole[k][1] = b.hp[k]; }
    memcpy(ma, a.roll, sizeof ma); memcpy(mb, b.roll, sizeof mb);
    int k = s->third; uint32_t seed = s->seed;
    const float inv = s->inv;
    for (int i = 0; i < n; i++) {
      g.next();
      float l = xl[i] * g.drive, r = xr[i] * g.drive;
      const float keep = 1.0f - 0.004f * (1.0f - g.lows) * inv;
      for (float (&p)[2] : pole) {
        const float u = (l - p[0]) * keep, v = (r - p[1]) * keep;
        p[0] = l - u; p[1] = r - v; l = u; r = v;
      }
      const float roll = (g.highs < 0.5f ? 0.15f + 0.7f * g.highs : g.highs) * inv;   // never stopped
      const float randy = rnd(seed) * (1.0f - g.highs) * 0.5f, own = 1.0f - 2.0f * randy;
      const int k1 = k == 2 ? 0 : k + 1, k2 = k1 == 2 ? 0 : k1 + 1;
      const Two v(l, r), w(ma[k], mb[k]), h = (w + (v - w) * roll) * own + Two(ma[k1] + ma[k2], mb[k1] + mb[k2]) * randy;
      ma[k] = h.l; mb[k] = h.r; k = k1;
      const Two e = v - bend(v - h); yl[i] = e.l; yr[i] = e.r;
    }
    for (int q = 0; q < 26; q++) { a.hp[q] = pole[q][0]; b.hp[q] = pole[q][1]; }
    memcpy(a.roll, ma, sizeof ma); memcpy(b.roll, mb, sizeof mb);
    s->seed = seed;
  }
  /* ChromeOxide: the highs, thin, their arrival wandering by up to four samples; the lows through the tape's curve. */
  static void chrome(State* s, Chrome& kept, const float* x, float* y, int n, Knobs g, const Job& j) {
    Chrome c = kept; uint32_t seed = s->seed;
    const float bias = 0.38f * s->scale, lowK = s->lowK;
    int a = s->flip ? 0 : 1;
    float* h = c.hist;
    for (int i = 0; i < n; i++, a ^= 1) {
      g.next(); g.lowShelf += g.dLowShelf;
      const float in = x[i];
      c.iir[a] += (in - c.iir[a]) * j.cut;
      float v = in - c.iir[a];
      const float e = fabsf(v) * j.glitch;
      c.iir[2 + a] += (in - v * e * e - c.iir[2 + a]) * j.cut;
      const float r = bias + rnd(seed) * j.noise;
      float t = v;
      if (r < 1.0f) t = h[0] + (v - h[0]) * r;
      else if (r < 2.0f) t = h[1] * (2.0f - r) + h[0] * (r - 1.0f);
      else if (r < 3.0f) t = h[1] * (r - 2.0f) + h[2] * (3.0f - r);
      else if (r < 4.0f) t = h[2] * (r - 3.0f) + h[3] * (4.0f - r);
      h[3] = h[2]; h[2] = h[1]; h[1] = h[0]; h[0] = v;
      t = curve::sinHalf(curve::clip(t * j.density, curve::HALF_PI)) * j.treble * g.highs;
      c.low += (c.iir[2 + a] - c.low) * lowK;
      y[i] = t * g.drive + hack1((c.iir[2 + a] + c.low * g.lowShelf) * g.drive * 0.5f) * 2.0f;
    }
    kept = c; s->seed = seed;
  }

  /* The gain that gives back the level that came in: the machine's curve on 8 values spread as a sound at −18 dB is. */
  static float makeup(int machine, float drive) {
    if (machine == CLEAN) return 1.12f / drive;                  // its low cut given back
    static constexpr float Q[8] = {0.0784f, 0.2372f, 0.4023f, 0.5791f, 0.7764f, 1.0100f, 1.3180f, 1.8627f};
    float in = 0.0f, sq = 0.0f;
    for (float q : Q) {
      const float x = q * 0.126f, y = machine == WARM ? spiral(x * drive).l : machine == CLASSIC ? mojo(x * drive).l
                    : machine == MODERN ? hack1(x * drive) : hack1(x * drive * 0.5f) * 2.0f;
      in += x * x; sq += y * y;
    }
    return sqrtf(in / (sq + 1.0e-12f));   // once a block, and only when a knob moves
  }
  static inline float db(float v) { return expf(v * 0.115129255f); }

  static void target(const float* v, float* g) {
    g[G_DRIVE] = db(v[P_INPUT]); g[G_LOWS] = v[P_LOWS]; g[G_HIGHS] = v[P_HIGHS];
    g[G_FLUTTER] = v[P_FLUTTER] * v[P_FLUTTER];            // wow up to ±2.5 % of the speed, flutter ±1 %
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
  static void machine(State* s, int which, const float (*x)[CHUNK], float (*y)[CHUNK], int n, const Knobs& g, const Job& j) {
    Side* d = s->side;
    switch (which) {
      case CLEAN: clean(s, d[0].clean, d[1].clean, x[0], x[1], y[0], y[1], n, g); break;
      case WARM: heads<false>(s, s->warm, x, y, n, g, j); break;
      case CLASSIC: heads<true>(s, s->classic, x, y, n, g, j); break;
      case MODERN: modern(s, s->modern, x, y, n, g, j); break;
      default: for (int c = 0; c < 2; c++) chrome(s, d[c].chrome, x[c], y[c], n, g, j); break;
    }
  }
  /* The transport over n samples: its delay goes in a straight line from where it was to where the wow and the flutter
   * have it at the end. */
  static void transport(State* s, const float* l, const float* r, float (*x)[CHUNK], int n, float wow, float flut) {
    s->wow += s->wowHz * s->wowNext * n; if (s->wow >= 1.0f) { s->wow -= 1.0f; s->wowNext = 0.4f + 0.6f * rnd(s->seed); }
    s->flut += s->flutHz * s->flutNext * n; if (s->flut >= 1.0f) { s->flut -= 1.0f; s->flutNext = 0.4f + 0.6f * rnd(s->seed); }
    const float to = wow > 0.0f || flut > 0.0f ? wow * (1.0f + curve::sinAny(s->wow * 6.2831853f)) + flut * (1.0f + curve::sinAny(s->flut * 6.2831853f)) : 0.0f;
    if (s->at < 0.0f) s->at = to;
    float at = s->at; const float step = (to - at) * recip((float)n);
    int head = s->head;
    for (int i = 0; i < n; i++) {
      head = (head - 1) & (LINE - 1);
      s->line[head][0] = l[i]; s->line[head][1] = r[i];
      at += step;
      const int whole = (int)at; const float part = at - (float)whole;
      const float* a = s->line[(head + whole) & (LINE - 1)]; const float* b = s->line[(head + whole + 1) & (LINE - 1)];
      x[0][i] = a[0] + (b[0] - a[0]) * part; x[1][i] = a[1] + (b[1] - a[1]) * part;
    }
    s->head = head; s->at = to;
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
    float g[G_COUNT], step[G_COUNT] = {};
    memcpy(g, s->g, sizeof g);
    const float inv = 1.0f / (float)frames;
    float mk = s->makeup, fmk = s->fromMakeup, mkStep = 0.0f, fmkStep = 0.0f;
    if (moves) {
      target(s->glide, s->g);
      for (int i = 0; i < G_COUNT; i++) step[i] = (s->g[i] - g[i]) * inv;
      s->makeup = makeup(s->machine, s->g[G_DRIVE]); s->fromMakeup = makeup(s->from, s->g[G_DRIVE]);
      mkStep = (s->makeup - mk) * inv; fmkStep = (s->fromMakeup - fmk) * inv;
    }
    const Job now = job(s, s->machine, s->g), old = s->fade < 1.0f ? job(s, s->from, s->g) : now;
    const auto quiet = [](auto& state) { settle((float*)&state, sizeof state / sizeof(float)); };
    const int live[2] = {s->machine, s->from};
    for (int m : live) switch (m) {
      case WARM: quiet(s->warm); break;
      case CLASSIC: quiet(s->classic); break;
      case MODERN: quiet(s->modern); break;
      default: quiet(s->side); break;
    }
    quiet(s->side[0].shelf); quiet(s->side[1].shelf);
    float wowDepth = 0.025f * s->rate / (6.2831853f * 0.77f), flutDepth = 0.010f * s->rate / (6.2831853f * 7.7f);
    const float fit = (LINE - 2) * 0.5f / (wowDepth + flutDepth); if (fit < 1.0f) { wowDepth *= fit; flutDepth *= fit; }

    float x[2][CHUNK], y[2][CHUNK], o[2][CHUNK];
    for (int from = 0; from < frames; from += CHUNK) {
      const int n = frames - from < CHUNK ? frames - from : CHUNK;
      const float turn = g[G_FLUTTER] + step[G_FLUTTER] * n;
      transport(s, in[0] + from, in[1] + from, x, n, turn * wowDepth, turn * flutDepth);
      const Knobs k = {g[G_DRIVE], g[G_LOWS], g[G_HIGHS], g[G_LOWSHELF], step[G_DRIVE], step[G_LOWS], step[G_HIGHS], step[G_LOWSHELF]};
      machine(s, s->machine, x, y, n, k, now);
      const bool fading = s->fade < 1.0f;
      if (fading) machine(s, s->from, x, o, n, k, old);
      const bool dusty = g[G_DUST] > 0.0f || step[G_DUST] > 0.0f;
      for (int c = 0; c < 2; c++) {
        const float* dry = in[c] + from; float* to = out[c] + from;
        float m = mk, fm = fmk, shelf = g[G_SHELF], lvl = g[G_OUT], mix = g[G_MIX], low = s->side[c].shelf, fade = s->fade;
        float dust = g[G_DUST], dustLvl = g[G_DUSTLVL], hiss = g[G_HISS];
        bool flip = s->flip;
        for (int i = 0; i < n; i++) {
          m += mkStep; shelf += step[G_SHELF]; lvl += step[G_OUT]; mix += step[G_MIX];
          float v = y[c][i] * m;
          if (fading) { fm += fmkStep; const float w = o[c][i] * fm; v = w + (v - w) * (fade < 1.0f ? fade : 1.0f); fade += s->fadeStep; }
          low += (v - low) * s->shelfK;
          v += (v - low) * shelf;
          if (dusty) {
            dust += step[G_DUST]; dustLvl += step[G_DUSTLVL]; hiss += step[G_HISS];
            const float r = rnd(s->seed);
            v = v * dustLvl * recip(1.0f + dust * (0.4f + r)) + (flip ? 0.5f - r : r - 0.5f) * hiss;
            flip = !flip;
          }
          to[i] = dry[i] + (v * lvl - dry[i]) * mix;
        }
        s->side[c].shelf = low;
      }
      if (fading) s->fade += s->fadeStep * n;
      mk += mkStep * n; fmk += fmkStep * n;
      for (int i = 0; i < G_COUNT; i++) g[i] += step[i] * n;
      s->pos = (s->pos + n) & 7; if (n & 1) s->flip = !s->flip; s->third = (s->third + n) % 3;
    }
  }
};
