BIQ = '''
static inline void lowpass(float* c, float f, float q) {   // c: a0 a1 a2 b1 b2 (upstream's biquad[2..6])
  const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
  c[0] = K * K * norm; c[1] = 2.0f * c[0]; c[2] = c[0];
  c[3] = 2.0f * (K * K - 1.0f) * norm; c[4] = (1.0f - K / q + K * K) * norm;
}'''
MODULES = [
dict(upstream='Mackity', prefix='awmk',
  doc='the input stage of a Mackie console — a DC trap, a 19.16 kHz low-pass, a fifth-power\n * saturation, a second low-pass and a second trap.',
  params=[('in_trim','Gain d\'entrée',0,1,0.1,0.01),('out_pad','Atténuation de sortie',0,1,1,0.01)],
  fields='float iirAL, iirBL, iirAR, iirBR; float hA[2][4], hB[2][4];   // DF1 history: x1 x2 y1 y2, per side',
  helpers=BIQ + '''
static inline float df1(const float* c, float* h, float x) {
  const float y = c[0] * x + c[1] * h[0] + c[2] * h[1] - c[3] * h[2] - c[4] * h[3];
  h[1] = h[0]; h[0] = x; h[3] = h[2]; h[2] = y;
  return y;
}
static inline float side(float x, float& iirA, float& iirB, float* hA, float* hB, const float* cA, const float* cB,
                         float amtA, float amtB, float inTrim, float outPad) {
  if (inTrim != 1.0f) x *= inTrim;
  iirA = iirA * (1.0f - amtA) + x * amtA; x -= iirA;
  x = df1(cA, hA, x);
  if (x > 1.0f) x = 1.0f; if (x < -1.0f) x = -1.0f;
  const float x2 = x * x; x -= x2 * x2 * x * 0.1768f;
  x = df1(cB, hB, x);
  iirB = iirB * (1.0f - amtB) + x * amtB; x -= iirB;
  if (outPad != 1.0f) x *= outPad;
  return x;
}''',
  pre='''
    float inTrim = in_trim * 10.0f; inTrim *= inTrim;
    const float amtA = 0.001860867f / overallscale, amtB = 0.000287496f / overallscale;
    float cA[5], cB[5];
    lowpass(cA, 19160.0f / s->rate, 0.431684981684982f);
    lowpass(cB, 19160.0f / s->rate, 1.1582298f);''',
  body='''
    l = side(l, z.iirAL, z.iirBL, z.hA[0], z.hB[0], cA, cB, amtA, amtB, inTrim, out_pad);
    r = side(r, z.iirAR, z.iirBR, z.hA[1], z.hB[1], cA, cB, amtA, amtB, inTrim, out_pad);'''),
dict(upstream='SingleEndedTriode', prefix='awset',
  doc='a single-ended triode (an asymmetric sine saturation) and class-AB / class-B crossover\n * distortions, each at its own amount.',
  params=[('triode','Triode',0,1,0,0.01),('class_ab','Classe AB',0,1,0,0.01),('class_b','Classe B',0,1,0,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  helpers='''
static inline float side(float x, float triode, float intensity, float soft, float hard, float wet, float postsine) {
  const float dry = x;
  if (triode > 0.0f) {
    x = x * intensity - 0.5f;
    float b = fabsf(x); if (b > 1.57079633f) b = 1.57079633f;
    b = sinf(b);
    x = x > 0.0f ? b : -b;
    x = (x + postsine) / intensity;
  }
  if (soft > 0.0f) {
    float b = fabsf(x);
    if (b > 0.0f) b -= soft * (b + sqrtf(b));
    if (b < 0.0f) b = 0.0f;
    x = x > 0.0f ? b : -b;
  }
  if (hard > 0.0f) {
    float b = fabsf(x) - hard;
    if (b < 0.0f) b = 0.0f;
    x = x > 0.0f ? b : -b;
  }
  return x * wet + dry * (1.0f - wet);
}''',
  pre='''
    const float t = triode * triode * 8.0f;
    const float intensity = t + 0.001f;
    const float soft = class_ab * class_ab * class_ab / 8.0f;
    const float hard = powf(class_b, 7.0f) / 8.0f;
    const float postsine = 0.47942554f;   // sin(0.5)''',
  body='''
    l = side(l, t, intensity, soft, hard, dry_wet, postsine);
    r = side(r, t, intensity, soft, hard, dry_wet, postsine);'''),
dict(upstream='Shape', prefix='awshp',
  doc='a waveshaper between asin (« Forme » below the middle) and sin (above), with an offset\n * that makes it asymmetric; a fixed 25 kHz Butterworth low-pass before it.',
  notes='Its ultrasonic filter keeps its state across blocks (upstream zeroes it at every host buffer).',
  params=[('shape','Forme',0,1,0.5,0.01),('neg_pos','Négatif/Positif',0,1,0.5,0.01)],
  fields='float s1[2], s2[2];',
  helpers=BIQ,
  pre='''
    const float sh = -(shape * 2.0f - 1.0f);
    float gainstage = fabsf(sh) + 0.01f;
    const float offset = neg_pos * 2.0f - 1.0f;
    float postOffset = 0.0f;
    if (sh > 0.0f) { gainstage += 0.99f; postOffset = sinf(offset); }
    if (sh < 0.0f) postOffset = asinf(offset);
    float cutoff = 25000.0f / s->rate; if (cutoff > 0.49f) cutoff = 0.49f;
    float c[5]; lowpass(c, cutoff, 0.70710678f);
    const float amount = fabsf(sh);''',
  body='''
    float x[2] = {l, r};
    for (int k = 0; k < 2; k++) {
      const float dry = x[k];
      const float o = x[k] * c[0] + z.s1[k];
      z.s1[k] = x[k] * c[1] - o * c[3] + z.s2[k];
      z.s2[k] = x[k] * c[2] - o * c[4];
      float v = o * gainstage + offset;
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      if (sh > 0.0f) v = sinf(v);
      if (sh < 0.0f) v = asinf(v);
      v -= postOffset;
      x[k] = v / gainstage * amount + dry * (1.0f - amount);
    }
    l = x[0]; r = x[1];'''),
dict(upstream='TapeDust', prefix='awtd',
  doc='the noise of tape dust — a random gain on the sound and a hiss that rises where the sound\n * stands still, its sign flipped every sample.',
  notes='Upstream\'s history shift never runs (its loop counts down from 9 while < 0): only the current sample is weighted, as here. rand() is a xorshift of the state.',
  params=[('dust','Poussière',0,1,0,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  fields='uint32_t seed; bool flip;',
  clear='z.seed = 0x9E3779B9u; z.flip = true;',
  helpers='''
static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
static inline float side(float x, uint32_t& seed, bool flip, float rRange, float rOffset, float xfuzz, float wet) {
  const float dry = x;
  float n = rnd(seed);
  const float depth = n * rRange + rOffset;
  const float f = (depth > 1.0f ? 1.0f : depth) / depth;
  n *= (1.0f - fabsf(x)) * xfuzz;      // |b[0] - b[1]|, b[1] never set upstream
  if (flip) n = -n;
  const float y = n + x * f;
  return wet < 1.0f ? y * wet + dry * (1.0f - wet) : y;
}''',
  pre='''
    const float rRange = dust * dust * 5.0f;
    const float xfuzz = rRange * 0.002f;
    const float rOffset = rRange * 0.4f + 1.0f;''',
  body='''
    l = side(l, z.seed, z.flip, rRange, rOffset, xfuzz, dry_wet);
    r = side(r, z.seed, z.flip, rRange, rOffset, xfuzz, dry_wet);
    z.flip = !z.flip;'''),
dict(upstream='Flutter2', prefix='awfl2',
  doc='the flutter of a tape transport — a delay of up to 1 000 samples swept by a sine.',
  params=[('flutter','Pleurage',0,1,0.5,0.01),('speed','Vitesse',0,1,0.5,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  fields='float dL[1002], dR[1002]; float sweepL, sweepR, nextL, nextR; int gcount; uint32_t seed;',
  clear='z.sweepL = z.sweepR = 3.14159265f; z.nextL = z.nextR = 0.5f; z.gcount = 0; z.seed = 0x2545F491u;',
  notes='Its new speed at each turn of the sweep, upstream drawn from its dither state, is a xorshift of the state.',
  helpers='''
static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
static inline float tap(const float* d, int gcount, float offset) {
  const int count = gcount + (int)floorf(offset);
  const float frac = offset - floorf(offset);
  return d[count - (count > 999 ? 1000 : 0)] * (1.0f - frac) + d[count + 1 - (count + 1 > 999 ? 1000 : 0)] * frac;
}''',
  pre='''
    float flutDepth = powf(flutter, 4.0f) * overallscale * 90.0f; if (flutDepth > 498.0f) flutDepth = 498.0f;
    const float flutFrequency = 0.02f * speed * speed * speed / overallscale;
''',
  body='''
    const float dryL = l, dryR = r;
    if (z.gcount < 0 || z.gcount > 999) z.gcount = 999;
    z.dL[z.gcount] = l;
    float offset = flutDepth + flutDepth * sinf(z.sweepL);
    z.sweepL += z.nextL * flutFrequency;
    if (z.sweepL > 6.28318531f) { z.sweepL -= 6.28318531f; z.nextL = 0.24f + rnd(z.seed) * 0.74f; }
    l = tap(z.dL, z.gcount, offset);
    z.dR[z.gcount] = r;
    offset = flutDepth + flutDepth * sinf(z.sweepR);
    z.sweepR += z.nextR * flutFrequency;
    if (z.sweepR > 6.28318531f) { z.sweepR -= 6.28318531f; z.nextR = 0.24f + rnd(z.seed) * 0.74f; }
    r = tap(z.dR, z.gcount, offset);
    z.gcount--;
    l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet);'''),
dict(upstream='Sweeten', prefix='awsw',
  doc='a second harmonic taken away — the square of the sound, averaged before and after (more at\n * high rates), trimmed by a power of two and subtracted.',
  params=[('sweeten','Adoucissement',0,1,0,0.1)],
  fields='float savg[16];',
  helpers='''
static inline float avg(float x, float* a, int n) { for (int k = 0; k < n; k++) { const float v = x; x = (x + a[k]) * 0.5f; a[k] = v; } return x; }''',
  pre='''
    int cycleEnd = (int)floorf(overallscale); if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    int bits = 10 - (int)floorf(sweeten * 10.0f + 0.001f); if (bits < 0) bits = 0;
    float sweet = 1.0f; for (int b = 0; b < bits; b++) sweet *= 0.5f;''',
  body='''
    float v = avg(l, z.savg, cycleEnd); v = avg(v * v * sweet, z.savg + 4, cycleEnd); l -= v;
    v = avg(r, z.savg + 8, cycleEnd); v = avg(v * v * sweet, z.savg + 12, cycleEnd); r -= v;'''),
]
