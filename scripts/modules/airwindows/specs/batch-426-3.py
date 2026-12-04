RND = '''
static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
// Texturize: one channel of its noise — a random walk turned at each zero crossing, let through where it slews.
static inline float texOne(float x, float slewAmount, float dyn, float wet, float* st, bool* fl, uint32_t& seed) {
  // st: 0 last, 1 iir, 2 nA, 3 nB, 4 nC; fl: 0 polarity, 1 flip
  const float d = x;
  if (x < 0.0f) { if (fl[0]) fl[1] = st[2] < 0.0f; fl[0] = false; } else fl[0] = true;
  const float n = rnd(seed);
  if (fl[1]) st[2] += n; else st[2] -= n;
  fl[1] = !fl[1];
  x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
  if (dyn < 0.4999f) x = (x * dyn * 2.0f) + (sinf(x) * (1.0f - (dyn * 2.0f)));
  if (dyn > 0.5001f) x = (asinf(x) * ((dyn * 2.0f) - 1.0f)) + (x * (1.0f - ((dyn * 2.0f) - 1.0f)));
  st[3] = sinf(st[2] * (0.2f - (dyn * 0.125f)) * fabsf(x));
  float slew = fabsf(x - st[0]) * slewAmount;
  st[0] = x * (0.86f - (dyn * 0.125f));
  if (slew > 1.0f) slew = 1.0f;
  float ii = slew * 2.472f; ii *= ii; if (ii > 1.0f) ii = 1.0f;
  st[1] = (st[1] * (1.0f - ii)) + (st[3] * ii);
  st[3] = (st[1] * slew) + (st[4] * (1.0f - slew));
  st[4] = st[3];
  return (st[4] * wet) + (d * (1.0f - wet));
}'''
MODULES = [
dict(upstream='TexturizeMS', prefix='awtms', mesures='§426',
  doc='Texturize on the mid and the side apart: a noise that follows each, its brightness, punch and\n * amount set for each.',
  params=[('bright_m','Brillance M',0,1,0.5,0.01), ('punchy_m','Punch M',0,1,0.5,0.01), ('wet_m','Mélange M',0,1,0.5,0.01),
          ('bright_s','Brillance S',0,1,0.5,0.01), ('punchy_s','Punch S',0,1,0.5,0.01), ('wet_s','Mélange S',0,1,0.5,0.01)],
  notes='Its noise is a xorshift (upstream: the dither state).',
  helpers=RND,
  fields='float st[2][5]; bool fl[2][2]; uint32_t seed[2];',
  clear='z.fl[0][1] = z.fl[1][1] = true; z.seed[0] = 2463534242u; z.seed[1] = 88675123u;',
  pre='''
    const float slM = ((bright_m * bright_m * 4.0f) + 0.71f) / overallscale, dyM = punchy_m * punchy_m, wM = powf(wet_m, 5.0f);
    const float slS = ((bright_s * bright_s * 4.0f) + 0.71f) / overallscale, dyS = punchy_s * punchy_s, wS = powf(wet_s, 5.0f);''',
  body='''
    float mid = l + r, side = l - r;
    mid = texOne(mid, slM, dyM, wM, z.st[0], z.fl[0], z.seed[0]);
    side = texOne(side, slS, dyS, wS, z.st[1], z.fl[1], z.seed[1]);
    l = (mid + side) / 2.0f; r = (mid - side) / 2.0f;'''),
dict(upstream='Isolator', prefix='awiso', mesures='§426',
  doc='an isolator: a steep lowpass (three biquads inside a sine and its arcsine), the low band and\n * what lies above it mixed at will — shelves, or a crossover.',
  params=[('freq','Fréquence',0,1,1,0.01), ('high','Aigus',0,1,0,0.01), ('low','Graves',0,1,1,0.01)],
  fields='float bq[3][15]; float fs;',
  notes='Its frequency glides from block to block (a factor of 1.1 at most): jumped from the bottom to the top, its three\n * biquads rang at Nyquist until they overflowed.',
  helpers='''
static inline void lpSet(float* b, float freq, float q) {
  b[0] = freq; b[1] = q;
  const float K = tanf(3.14159265f * b[0]); const float norm = 1.0f / (1.0f + K / b[1] + K * K);
  b[2] = K * K * norm; b[3] = 2.0f * b[2]; b[4] = b[2]; b[5] = 2.0f * (K * K - 1.0f) * norm; b[6] = (1.0f - K / b[1] + K * K) * norm;
}
static inline float df1(float x, float* b, int o) {
  const float y = b[2] * x + b[3] * b[o] + b[4] * b[o + 1] - b[5] * b[o + 2] - b[6] * b[o + 3];
  b[o + 1] = b[o]; b[o] = x; b[o + 3] = b[o + 2]; b[o + 2] = y; return y;
}''',
  pre='''
    bool bypass = (freq == 1.0f);
    if (high > 0.0f) bypass = false;
    if (low < 1.0f) bypass = false;
    float f = powf(freq, 2.0f * sqrtf(overallscale)) * 0.4999f; if (f < 0.001f) f = 0.001f;
    if (z.fs > 0.0f) { const float hi = z.fs * 1.1f, lo = z.fs / 1.1f; f = f > hi ? hi : (f < lo ? lo : f); }
    z.fs = f;
    lpSet(z.bq[0], f, 0.5f); lpSet(z.bq[1], f, 0.618033988749894848204586f); lpSet(z.bq[2], f, 1.618033988749894848204586f);''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = sinf(x[c]);
      for (int k = 0; k < 3; k++) v = df1(v, z.bq[k], c ? 11 : 7);
      v = asinf(v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v));
      x[c] = bypass ? d[c] : (v * low) + ((d[c] - v) * high);
    }
    l = x[0]; r = x[1];'''),
]
