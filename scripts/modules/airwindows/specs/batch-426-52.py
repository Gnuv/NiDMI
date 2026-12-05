MODULES = [
dict(upstream='Parametric', prefix='awparm', mesures='§426',
  doc='Parametric: a three-band parallel EQ (treble, high mid, low mid) — each band a sixth-order Butterworth-shaped\n'
      ' * bandpass of three biquads whose input gain follows the signal (its « nonlin », the band’s level), added to\n'
      ' * the dry signal; cut below the middle, boost above it.',
  params=[('tr_freq','Fréq aigus',0,1,0.5,0.01), ('treble','Aigus',0,1,0.5,0.01), ('tr_reso','Réso aigus',0,1,0.5,0.01),
          ('hm_freq','Fréq méd. hauts',0,1,0.5,0.01), ('high_mid','Médiums hauts',0,1,0.5,0.01),
          ('hm_reso','Réso méd. hauts',0,1,0.5,0.01),
          ('lm_freq','Fréq méd. bas',0,1,0.5,0.01), ('low_mid','Médiums bas',0,1,0.5,0.01),
          ('lm_reso','Réso méd. bas',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers='''
struct PmBand { float level, nl, a[3], b1[3], b2[3]; };
static inline PmBand pmBand(float fq, float gn, float rs, float lo, float span, float minf, float rate) {
  PmBand b;
  float f = ((fq * fq * fq * span) + lo) / rate;
  if (f < minf) f = minf;
  b.nl = gn;
  b.level = (gn * 2.0f) - 1.0f;
  if (b.level > 0.0f) b.level *= 2.0f;
  const float ir = 1.0f - rs;
  const float reso = ((0.5f + (gn * 0.5f) + sqrtf(f)) - (1.0f - (ir * ir))) + 0.5f + (gn * 0.5f);
  const float K = tanf(3.14159265f * f);
  static const float QM[3] = {1.93185165f, 0.70710678f, 0.51763809f};
  for (int k = 0; k < 3; k++) {
    const float q = reso * QM[k];
    const float norm = 1.0f / (1.0f + K / q + K * K);
    b.a[k] = K / q * norm; b.b1[k] = 2.0f * (K * K - 1.0f) * norm; b.b2[k] = (1.0f - K / q + K * K) * norm;
  }
  return b;
}
static inline float pmRun(const PmBand& b, float* s, float x) {
  float o = x * fabsf(b.level);
  for (int k = 0; k < 3; k++) {
    float dis = fabsf(b.a[k] * (1.0f + (o * b.nl)));
    if (dis > 1.0f) dis = 1.0f;
    const float t = (o * dis) + s[2 * k];
    s[2 * k] = s[2 * k + 1] - (t * b.b1[k]);
    s[2 * k + 1] = (o * -dis) - (t * b.b2[k]);
    o = t;
  }
  o *= b.level;
  if (b.level > 1.0f) o *= b.level;
  return o;
}''',
  fields='float st[3][2][6];',
  pre='''
    const PmBand bd[3] = {
      pmBand(tr_freq, treble, tr_reso, 1500.0f, 14500.0f, 0.0001f, s->rate),
      pmBand(hm_freq, high_mid, hm_reso, 600.0f, 6400.0f, 0.0001f, s->rate),
      pmBand(lm_freq, low_mid, lm_reso, 20.0f, 2200.0f, 0.00001f, s->rate)};''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float p = 0.0f;
      for (int k = 0; k < 3; k++) p += pmRun(bd[k], z.st[k][c], io[c]);
      io[c] += p * dry_wet;
    }
    l = io[0]; r = io[1];'''),
]
