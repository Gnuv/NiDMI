WET = ('dry_wet','Mélange',0,1,1,0.01)
C8IN = '''
// Console8 channel in/hype: a DC blocker that follows the level, a "soft" second difference over the last 44.1 kHz
// samples, a fixed 24 kHz lowpass (TDF2, only above 49 kHz).
static inline float c8Fix(float x, const float* f, float& s1, float& s2) {
  const float y = x * f[0] + s1;
  s1 = x * f[1] - y * f[3] + s2;
  s2 = x * f[2] - y * f[4];
  return y;
}
static inline void c8Push(float* s, float x, int ce) {
  if (ce == 4) { s[8] = s[7]; s[7] = s[6]; s[6] = s[5]; s[5] = s[4]; s[4] = s[3]; s[3] = s[2]; s[2] = s[1]; s[1] = s[0]; }
  if (ce == 2) { s[8] = s[6]; s[6] = s[4]; s[4] = s[2]; s[2] = s[0]; }
  if (ce == 1) { s[8] = s[4]; s[4] = s[0]; }
  s[0] = x;
}'''
def c8in(up, prefix, doc, hype, reso='0.76352112f', th='0.91416342f', k='0.08583658f', decode=False):
  shape = '''
      if (sf[9] < -1.57079633f) sf[9] = -1.57079633f;
      if (sf[9] > 1.57079633f) sf[9] = 1.57079633f;
      x = sf[8] + (sinf(sf[9]) * 0.61803398f);''' if hype else '''
      if (sf[9] > TH) x = sf[4] + (fabsf(sf[4]) * sinf(sf[9] - TH) * KK);
      if (-sf[9] > TH) x = sf[4] - (fabsf(sf[4]) * sinf(-sf[9] - TH) * KK);
      x = x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x);'''
  shape = shape.replace('TH', th).replace('KK', k)
  dec = '''
      x = asinf(x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x));''' if decode else ''
  d = dict(upstream=up, prefix=prefix, mesures='§426', doc=doc, params=[WET], helpers=C8IN,
    notes='Upstream has no control: « Mélange » is added (a module needs one). Its ultrasonic lowpass only runs above 49 kHz, as upstream.',
    fields='float iA[2], iB[2], soft[2][11], f[5], s1[2], s2[2];',
    pre='''
    const bool hsr = s->rate > 49000.0f;
    { const float K = tanf(3.14159265f * (24000.0f / s->rate)); const float q = RESO;
      const float norm = 1.0f / (1.0f + K / q + K * K);
      z.f[0] = K * K * norm; z.f[1] = 2.0f * z.f[0]; z.f[2] = z.f[0]; z.f[3] = 2.0f * (K * K - 1.0f) * norm; z.f[4] = (1.0f - K / q + K * K) * norm; }
    int ce = (int)floorf(overallscale); if (ce < 1) ce = 1; if (ce == 3) ce = 4; if (ce > 4) ce = 4;
    const float iirA = 12.66f / s->rate;
    for (int c = 0; c < 2; c++) { if (fabsf(z.iA[c]) < 1.18e-37f) z.iA[c] = 0.0f; if (fabsf(z.iB[c]) < 1.18e-37f) z.iB[c] = 0.0f; }''',
    body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c]; float x = d;
      z.iA[c] = (z.iA[c] * (1.0f - iirA)) + (x * iirA);
      const float iirB = fabsf(z.iA[c]) + 0.00001f;
      z.iB[c] = (z.iB[c] * (1.0f - iirB)) + (z.iA[c] * iirB);
      x -= z.iB[c];
      float* sf = z.soft[c];
      c8Push(sf, x, ce);
      sf[9] = ((sf[0] - sf[4]) - (sf[4] - sf[8]));%s
      if (hsr) x = c8Fix(x, z.f, z.s1[c], z.s2[c]);DECODE
      io[c] = (d * (1.0f - dry_wet)) + (x * dry_wet);
    }
    l = io[0]; r = io[1];''' % shape)
  d['pre'] = d['pre'].replace('RESO', reso)
  d['body'] = d['body'].replace('DECODE', dec)
  d['mesures'] = '§426'
  return d
MODULES = [
c8in('Console8BussIn', 'awc8bi', 'the input of a Console8 bus: a DC blocker, a soft clip of the second difference, an ultrasonic lowpass, the Console8 decode.', False, '0.5f', '0.56852180f', '0.4314782f', True),
c8in('Console8SubIn', 'awc8si', 'the input of a Console8 submix: a DC blocker, a soft clip of the second difference, an ultrasonic lowpass, the Console8 decode.', False, '0.59435114f', '0.73824539f', '0.26175461f', True),
c8in('Console8BussHype', 'awc8bh', 'the hyped input of a Console8 bus: a DC blocker, the sine of the second difference added to an older sample, an ultrasonic lowpass, the Console8 decode.', True, '0.5f', decode=True),
c8in('Console8SubHype', 'awc8sh', 'the hyped input of a Console8 submix: a DC blocker, the sine of the second difference added to an older sample, an ultrasonic lowpass, the Console8 decode.', True, '0.59435114f', decode=True),
]
