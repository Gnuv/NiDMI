BH = '''
// The Biquad family: Airwindows' transposed direct form II biquad, shared coefficients, a state per channel.
static inline float tdf2s(float x, const float* k, float* s) {
  const float y = x * k[0] + s[0];
  s[0] = x * k[1] - y * k[3] + s[1];
  s[1] = x * k[2] - y * k[4];
  return y;
}
static inline void bqCoef(float* k, int kind, float f, float q) {
  const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
  if (kind == 0) { k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0]; }
  if (kind == 1) { k[0] = norm; k[1] = -2.0f * k[0]; k[2] = k[0]; }
  if (kind == 2) { k[0] = K / q * norm; k[1] = 0.0f; k[2] = -k[0]; }
  k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
  if (kind == 3) { k[0] = (1.0f + K * K) * norm; k[1] = 2.0f * (K * K - 1.0f) * norm; k[2] = k[0]; k[3] = k[1]; }
}
static inline float bqClampAsin(float x) { if (x > 1.0f) x = 1.0f; if (x < -1.0f) x = -1.0f; return asinf(x); }'''
TYPE = ('type','Type',0,3,0,1,{'options':['Passe-bas','Passe-haut','Passe-bande','Coupe-bande']})
FREQ = ('freq','Fréquence',0,1,0.5,0.01)
Q = ('q','Q',0,1,0.5,0.01)
WET = ('wet','Inv/Mélange',-1,1,1,0.01)
PRE = '''
    float fq = ((freq * freq * freq * 0.9999f) + 0.0001f) * 0.499f; if (fq < 20.0f / s->rate) fq = 20.0f / s->rate;
    float q0 = (q * q * q * 29.99f) + 0.01f; if (q0 < 0.0001f) q0 = 0.0001f;
    if (z.fqS <= 0.0f) { z.fqS = fq; z.qS = q0; }
    else {
      fq = fq > z.fqS * 1.1f ? z.fqS * 1.1f : (fq < z.fqS / 1.1f ? z.fqS / 1.1f : fq); z.fqS = fq;
      q0 = q0 > z.qS * 1.1f ? z.qS * 1.1f : (q0 < z.qS / 1.1f ? z.qS / 1.1f : q0); z.qS = q0;
    }
    float k[5]; bqCoef(k, (int)lrintf(type), fq, q0);'''
MIX = '''
    if (wet < 1.0f) { l = (l * wet) + (dl * (1.0f - fabsf(wet))); r = (r * wet) + (dr * (1.0f - fabsf(wet))); }'''
def stacked(up, prefix, n):
  doc = ('%s: %s biquad%s in series on a sine-shaped input, the arcsine after — Airwindows\' filter as a\n'
         ' * saturating stage; « Inv/Mélange » below 0 inverts the filtered part (lowpass into highpass). Its frequency\n'
         ' * and Q move by a factor of 1.1 per block at most: jumped, the biquad diverged.' %
         (up, ['one', 'two', 'three'][n - 1], '' if n == 1 else 's'))
  body = '    const float dl = l, dr = r;\n    l = sinf(l); r = sinf(r);\n'
  for i in range(n):
    body += '    l = tdf2s(l, k, z.s[%d][0]); r = tdf2s(r, k, z.s[%d][1]);\n' % (i, i)
  body += '    l = bqClampAsin(l); r = bqClampAsin(r);' + MIX
  return dict(upstream=up, prefix=prefix, mesures='§426', doc=doc, params=[TYPE, FREQ, Q, WET], helpers=BH,
    fields='float s[%d][2][2]; float fqS, qS;' % n, pre=PRE, body=body)
MODULES = [
stacked('Biquad', 'awbq', 1), stacked('BiquadDouble', 'awbq2', 2), stacked('BiquadTriple', 'awbq3', 3),
dict(upstream='BiquadOneHalf', prefix='awbqh', mesures='§426',
  doc='BiquadOneHalf: two biquads taking turns, one sample each — each runs at half the rate, so its response is\n'
      ' * folded around the quarter of the rate: a deliberately aliased filter, sine before and arcsine after.\n'
      ' * Its frequency and Q move by a factor of 1.1 per block at most: jumped, the biquads diverged.',
  params=[TYPE, FREQ, Q, WET], helpers=BH, fields='float s[2][2][2]; bool flip; float fqS, qS;', pre=PRE,
  body='''
    const float dl = l, dr = r;
    l = sinf(l); r = sinf(r);
    const int w = z.flip ? 0 : 1;
    l = tdf2s(l, k, z.s[w][0]); r = tdf2s(r, k, z.s[w][1]);
    z.flip = !z.flip;
    l = bqClampAsin(l); r = bqClampAsin(r);''' + MIX),
dict(upstream='BiquadPlus', prefix='awbqp', mesures='§426',
  doc='BiquadPlus: the clean biquad — no sine around it —, its frequency in hertz (cube of the control, up to 20 kHz),\n'
      ' * its coefficients glided across each block.',
  params=[TYPE, FREQ, Q, WET], helpers=BH, fields='float kA[5], kB[5]; bool init; float s[2][2];',
  pre='''
    float fq = (freq * freq * freq * 20000.0f) / s->rate; if (fq < 0.0001f) fq = 0.0001f; if (fq > 0.49f) fq = 0.49f;
    float q0 = (q * q * q * 29.99f) + 0.01f; if (q0 < 0.0001f) q0 = 0.0001f;
    for (int i = 0; i < 5; i++) z.kA[i] = z.kB[i];
    bqCoef(z.kB, (int)lrintf(type), fq, q0);
    if (!z.init) { for (int i = 0; i < 5; i++) z.kA[i] = z.kB[i]; z.init = true; }
    int n = frames;''',
  body='''
    const float dl = l, dr = r;
    const float t = (float)n-- / frames;
    float k[5]; for (int i = 0; i < 5; i++) k[i] = (z.kA[i] * t) + (z.kB[i] * (1.0f - t));
    l = tdf2s(l, k, z.s[0]); r = tdf2s(r, k, z.s[1]);''' + MIX),
dict(upstream='BiquadHiLo', prefix='awbqhl', mesures='§426',
  doc='BiquadHiLo: a stacked highpass (20 to 350 Hz) and a stacked lowpass (20 kHz down to 3 kHz), each three\n'
      ' * biquads of a sixth-order Butterworth; at 0 each is out of the path.',
  params=[('highpass','Passe-haut',0,1,0,0.01), ('lowpass','Passe-bas',0,1,0,0.01)], helpers=BH,
  fields='float hs[3][2][2], ls[3][2][2];',
  pre='''
    static constexpr float QS[3] = {1.93185165f, 0.70710678f, 0.51763809f};
    float hk[3][5], lk[3][5];
    const float hf = ((highpass * 330.0f) + 20.0f) / s->rate;
    float lf = ((powf(1.0f - lowpass, 2.0f) * 17000.0f) + 3000.0f) / s->rate; if (lf > 0.49f) lf = 0.49f;
    for (int i = 0; i < 3; i++) { bqCoef(hk[i], 1, hf, QS[i]); bqCoef(lk[i], 0, lf, QS[i]); }
    const bool hOn = highpass > 0.0f, lOn = lowpass > 0.0f;
    if (!hOn) memset(z.hs, 0, sizeof z.hs);
    if (!lOn) memset(z.ls, 0, sizeof z.ls);''',
  body='''
    if (hOn) for (int i = 0; i < 3; i++) { l = tdf2s(l, hk[i], z.hs[i][0]); r = tdf2s(r, hk[i], z.hs[i][1]); }
    if (lOn) for (int i = 0; i < 3; i++) { l = tdf2s(l, lk[i], z.ls[i][0]); r = tdf2s(r, lk[i], z.ls[i][1]); }'''),
dict(upstream='BiquadNonLin', prefix='awbqnl', mesures='§426',
  doc='BiquadNonLin: a lowpass or bandpass biquad whose input coefficient follows the signal (« NonLin »): louder\n'
      ' * samples pass the filter differently, a filter that distorts; coefficients glided across each block.\n'
      ' * « Inv/Mélange » below 0 adds the dry signal whole: lowpass into highpass, bandpass into notch.',
  params=[('type','Type',0,1,0,1,{'options':['Passe-bas','Passe-bande']}), FREQ, ('q','Q',0,1,0.7071,0.01),
          ('nonlin','Non-linéarité',0,1,0,0.01), WET], helpers=BH,
  fields='float kA[5], kB[5]; bool init; float s[2][2];',
  pre='''
    const int kind = type >= 0.5f ? 2 : 0;
    float fq = ((freq * freq * freq * 0.9999f) + 0.0001f) * 0.499f; if (fq < 0.0001f) fq = 0.0001f;
    float q0 = (q * q * q * 29.99f) + 0.01f; if (q0 < 0.0001f) q0 = 0.0001f;
    const float nl = nonlin * nonlin;
    for (int i = 0; i < 5; i++) z.kA[i] = z.kB[i];
    bqCoef(z.kB, kind, fq, q0);
    if (!z.init) { for (int i = 0; i < 5; i++) z.kA[i] = z.kB[i]; z.init = true; }
    int n = frames;''',
  body='''
    const float t = (float)n-- / frames;
    float k[5]; for (int i = 0; i < 5; i++) k[i] = (z.kA[i] * t) + (z.kB[i] * (1.0f - t));
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float x = io[c];
      float d0 = fabsf(k[0] * (1.0f + (x * nl))); if (d0 > 1.0f) d0 = 1.0f;
      const float kk[5] = {d0, k[1], kind == 2 ? -d0 : d0, k[3], k[4]};
      float y = tdf2s(x, kk, z.s[c]) * wet;
      y += wet > 0.0f ? x * (1.0f - wet) : x;
      io[c] = y;
    }
    l = io[0]; r = io[1];'''),
]
