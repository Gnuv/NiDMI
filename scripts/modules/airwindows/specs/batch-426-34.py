MODULES = [
dict(upstream='DubPlate2', prefix='awdbp2', mesures='§426',
  doc='DubPlate2: a cutting-lathe chain — a sine input drive, Baxandall-style treble and bass shelves from two\n'
      ' * interleaved Bessel biquads, an arcsine, the side highpassed and the mid kept off DC (sines of their lows taken\n'
      ' * out), then two slew limiters per side.',
  params=[('input','Entrée',0,1,0.5,0.01), ('treble','Aigus',0,1,0.5,0.01), ('bass','Graves',0,1,0.5,0.01)],
  helpers='''
static inline float bq2(const float* k, float* m, float x) {
  const float o = (x * k[0]) + m[0];
  m[0] = (x * k[1]) - (o * k[3]) + m[1];
  m[1] = (x * k[2]) - (o * k[4]);
  return o;
}
static inline void besCoef(float* k, float f) {
  if (f > 0.45f) f = 0.45f;
  const float q = 0.57735026919f, K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
  k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0]; k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
}
static inline float sinew(float v, float& last, float th) {
  float t = v;
  const float sw = th * cosf(last * last);
  if (v - last > sw) t = last + sw;
  if (-(v - last) > sw) t = last - sw;
  last = t;
  if (last > 1.0f) last = 1.0f;
  if (last < -1.0f) last = -1.0f;
  return (v * 0.5f) + (last * 0.5f);
}''',
  fields='float kh[5], kl[5]; float mh[2][2][2], ml[2][2][2]; float iA, iB, iC, iD; float sA[2], sB[2]; bool flip;',
  pre='''
    const float inputGain = (input * 2.0f) * (input * 2.0f);
    const float trebleGain = (treble * 2.0f) * (treble * 2.0f);
    besCoef(z.kh, ((2000.0f * trebleGain) + 200.0f) / s->rate);
    const float bassGain = (bass * 2.0f) * (bass * 2.0f);
    const float bf = ((1.0f - bass) * 2.0f) * ((1.0f - bass) * 2.0f);
    besCoef(z.kl, ((2000.0f * bf) + 200.0f) / s->rate);
    const float iirSide = 0.01862f / overallscale, iirMid = 0.01102f / overallscale;
    const float thA = 0.1442f / overallscale, thB = 0.0274f / overallscale;''',
  body='''
    const int f = z.flip ? 0 : 1;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c] * inputGain;
      if (v > 1.57079633f) v = 1.57079633f;
      if (v < -1.57079633f) v = -1.57079633f;
      v = sinf(v);
      const float tr = (v - bq2(z.kh, z.mh[f][c], v)) * trebleGain;
      const float bs = bq2(z.kl, z.ml[f][c], v) * bassGain;
      v = tr + bs;
      if (v > 0.99999f) v = 0.99999f;
      if (v < -0.99999f) v = -0.99999f;
      io[c] = asinf(v);
    }
    float mid = io[0] + io[1], side = io[0] - io[1], temp = side, corr;
    if (z.flip) { z.iA = (z.iA * (1.0f - iirSide)) + (temp * iirSide); temp -= z.iA; corr = z.iA; }
    else { z.iB = (z.iB * (1.0f - iirSide)) + (temp * iirSide); temp -= z.iB; corr = z.iB; }
    z.iC = (z.iC * (1.0f - iirSide)) + (temp * iirSide); corr += z.iC * 0.162f;
    side -= sinf(corr);
    z.iD = (z.iD * (1.0f - iirMid)) + (mid * iirMid);
    mid -= sinf(z.iD);
    l = (mid + side) / 2.0f; r = (mid - side) / 2.0f;
    l = sinew(sinew(l, z.sA[0], thA), z.sB[0], thB);
    r = sinew(sinew(r, z.sA[1], thA), z.sB[1], thB);
    z.flip = !z.flip;'''),
dict(upstream='DeNoise', prefix='awdnz', mesures='§426',
  doc='DeNoise: a six-band downward expander — the signal split by five cascaded « pear » lowpasses (one-pole with slew\n'
      ' * memory, nine poles deep), each band gated by its own threshold with a level that opens fast and closes at\n'
      ' * « Vitesse »; at Mélange 0 it lets out only what it removed (the clicks).',
  params=[('high','Aigus',0,1,0,0.01), ('hmid','Haut-médium',0,1,0,0.01), ('mid','Médium',0,1,0,0.01),
          ('lmid','Bas-médium',0,1,0,0.01), ('bass','Graves',0,1,0,0.01), ('sub','Sub',0,1,0,0.01),
          ('speed','Vitesse',0,1,0.25,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Heavy: 45 filter steps and 54 gates per sample and side, as upstream.',
  fields='float ps[5][2][9][2]; float lev[2][6]; bool init;',
  pre='''
    float th[6];
    const float tv[6] = {high, hmid, mid, lmid, bass, sub};
    for (int i = 0; i < 6; i++) { const float q = tv[i] * 0.25f; th[i] = q * q * q * q; }
    const float spd = (speed * speed * speed) / overallscale;
    const float ff = sqrtf(overallscale) + (overallscale * 0.5f);
    float fq[6];
    fq[0] = 1.0f;
    static constexpr float OFF[5] = {0.85f, 1.9f, 4.1f, 6.2f, 7.7f};
    for (int i = 0; i < 5; i++) fq[i + 1] = powf(0.564f, ff + OFF[i]);
    if (!z.init) { for (int c = 0; c < 2; c++) for (int i = 0; i < 6; i++) z.lev[c][i] = 1.0f; z.init = true; }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      const float dry = v;
      float fig[6];
      for (int x = 0; x < 9; x++) {
        fig[0] = v;
        float prev = v;
        for (int k = 0; k < 5; k++) {
          float* st = z.ps[k][c][x];
          const float f = fq[k + 1];
          const float sl = ((prev - st[0]) + st[1]) * f * 0.5f;
          st[0] = (f * prev) + ((1.0f - f) * (st[0] + st[1]));
          st[1] = sl;
          fig[k + 1] = st[0];
          prev = st[0];
        }
        v -= fig[1];
        for (int k = 1; k < 5; k++) fig[k] -= fig[k + 1];
        z.lev[c][0] *= (1.0f - spd);
        z.lev[c][0] += fabsf(v) < th[0] ? 0.0f : spd * 2.0f;
        v *= z.lev[c][0] < 1.0f ? z.lev[c][0] : 1.0f;
        for (int k = 1; k < 6; k++) {
          z.lev[c][k] *= (1.0f - (spd * fq[k]));
          z.lev[c][k] += fabsf(fig[k]) < th[k] ? 0.0f : spd * 2.0f * fq[k];
          v += fig[k] * (z.lev[c][k] < 1.0f ? z.lev[c][k] : 1.0f);
        }
      }
      const float d = dry_wet == 0.0f ? v - dry : dry;
      io[c] = (v * dry_wet) + (d * (1.0f - dry_wet));
    }
    l = io[0]; r = io[1];'''),
]
