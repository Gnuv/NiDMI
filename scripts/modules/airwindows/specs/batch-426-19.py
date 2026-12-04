YH = '''
// The Y filters: a 20 kHz Butterworth before and after, a biquad between a power curve and its inverse
// (« ResEdge » the power: the resonance pushed into the edges).
static inline float tdf2s(float x, const float* k, float* s) {
  const float y = x * k[0] + s[0];
  s[0] = x * k[1] - y * k[3] + s[1];
  s[1] = x * k[2] - y * k[4];
  return y;
}
static inline void yCoef(float* k, int kind, float f, float q) {
  const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
  if (kind == 0) { k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0]; }
  if (kind == 1) { k[0] = norm; k[1] = -2.0f * k[0]; k[2] = k[0]; }
  if (kind == 2) { k[0] = K / q * norm; k[1] = 0.0f; k[2] = -k[0]; }
  k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
  if (kind == 3) { k[0] = (1.0f + K * K) * norm; k[1] = 2.0f * (K * K - 1.0f) * norm; k[2] = k[0]; k[3] = k[1]; }
}'''
NAMES = ['lowpass', 'highpass', 'bandpass', 'notch']
def yfilt(up, prefix, kind, interp):
  name = NAMES[kind]
  doc = ('%s: a %s biquad between a power curve and its inverse — « ResEdge » pushing the resonance into the\n * edges —, a 20 kHz Butterworth around it%s.' %
         (up, name, ', its coefficients glided across each block' if interp else ''))
  return dict(upstream=up, prefix=prefix, mesures='§426', doc=doc,
    params=[('gain','Gain',0,1,0.1,0.01), ('freq','Fréquence',0,1,0.5,0.01), ('reson8','Résonance',0,1,0.1,0.01),
            ('res_edge','Bord',0,1,0.1,0.01), ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
    helpers=YH,
    fields='float kA[5], kB[5], pfA, pfB, itA, itB, otA, otB; bool init; float fA[2][2], bq[2][2], fB[2][2];',
    pre='''
    float fq = powf(freq, 3.0f) * 20000.0f; if (fq < 15.0f) fq = 15.0f; fq /= s->rate;
    const float q = (reson8 * reson8 * 15.0f) + %s;
    for (int i = 0; i < 5; i++) z.kA[i] = z.kB[i];
    z.pfA = z.pfB; z.itA = z.itB; z.otA = z.otB;
    yCoef(z.kB, %d, fq, q);
    z.pfB = powf(res_edge + 0.9f, 4.0f); z.itB = gain * 10.0f; z.otB = output;
    if (!z.init || !%s) { for (int i = 0; i < 5; i++) z.kA[i] = z.kB[i]; z.pfA = z.pfB; z.itA = z.itB; z.otA = z.otB; z.init = true; }
    float fix[5]; yCoef(fix, 0, 20000.0f / s->rate, 0.7071f);
    int n = frames;''' % ('0.0001f' if kind == 3 else '0.5571f', kind, 'true' if interp else 'false'),
    body='''
    const float t = (float)n-- / frames;
    float k[5]; for (int i = 0; i < 5; i++) k[i] = (z.kA[i] * t) + (z.kB[i] * (1.0f - t));
    const float pf = (z.pfA * t) + (z.pfB * (1.0f - t)), it = (z.itA * t) + (z.itB * (1.0f - t)), ot = (z.otA * t) + (z.otB * (1.0f - t));
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c];
      float x = tdf2s(d * it, fix, z.fA[c]);
      if (x > 1.0f) x = 1.0f; else if (x > 0.0f) x = 1.0f - powf(1.0f - x, pf);
      if (x < -1.0f) x = -1.0f; else if (x < 0.0f) x = -1.0f + powf(1.0f + x, pf);
      x = tdf2s(x, k, z.bq[c]);
      if (x > 1.0f) x = 1.0f; else if (x > 0.0f) x = 1.0f - powf(1.0f - x, 1.0f / pf);
      if (x < -1.0f) x = -1.0f; else if (x < 0.0f) x = -1.0f + powf(1.0f + x, 1.0f / pf);
      x = tdf2s(x * ot, fix, z.fB[c]);
      io[c] = dry_wet < 1.0f ? (x * dry_wet) + (d * (1.0f - dry_wet)) : x;
    }
    l = io[0]; r = io[1];''')
MODULES = [
yfilt('YNotLowpass', 'awynlp', 0, False), yfilt('YNotHighpass', 'awynhp', 1, False),
yfilt('YNotBandpass', 'awynbp', 2, False), yfilt('YNotNotch', 'awynnt', 3, False),
yfilt('YLowpass', 'awylp', 0, True), yfilt('YHighpass', 'awyhp', 1, True),
yfilt('YBandpass', 'awybp', 2, True), yfilt('YNotch', 'awynch', 3, True),
]
