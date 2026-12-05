import os, sys
_g = {}
exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-32.py')).read(), _g)
ZH = _g['ZH']
def zfilter(up, prefix, what, f0, clipf, coef, firstClip, shaper):
  return dict(upstream=up, prefix=prefix, mesures='§426',
    doc='%s: a %s of up to four clamped DF1 stages (« Pôles » blends them in one after another), each driven into its\n'
        ' * ±1 clamp by a frequency-dependent factor, its input driven and clipped, then a DC blocker, a fixed 15 kHz\n'
        ' * lowpass with a soft shaper between two of its passes.' % (up, what),
    params=[('input','Entrée',0,1,0.1,0.01), ('freq','Fréquence',0,1,0.5,0.01), ('output','Sortie',0,1,1,0.01),
            ('poles','Pôles',0,1,0.5,0.01)],
    helpers=ZH,
    fields='float k[5], ke[5]; float m[4][2][4], me[2][2][4]; float iir[2];',
    pre='''
    const float f0 = %s;
    const float cf = 1.0f / (%s);
    {
      const float K = tanf(3.14159265f * f0);
      %s
      float fe = 15160.0f / s->rate; if (fe > 0.49f) fe = 0.49f;
      const float Ke = tanf(3.14159265f * fe), ne = 1.0f / (1.0f + Ke / 0.7071f + Ke * Ke);
      z.ke[0] = Ke * Ke * ne; z.ke[1] = 2.0f * z.ke[0]; z.ke[2] = z.ke[0]; z.ke[3] = 2.0f * (Ke * Ke - 1.0f) * ne;
      z.ke[4] = (1.0f - Ke / 0.7071f + Ke * Ke) * ne;
    }
    float inTrim = input * 10.0f; inTrim *= inTrim; inTrim *= inTrim;
    const float outPad = output * 10.0f;
    const float iirAmt = 0.00069f / overallscale;
    const float trim = 0.1f + (3.712f * f0);
    float w[4] = {1.0f, 1.0f, 1.0f, poles * poles * 4.0f};
    if (w[3] < 1.0f) { w[0] = w[3]; w[1] = w[2] = w[3] = 0.0f; }
    else if (w[3] < 2.0f) { w[1] = w[3] - 1.0f; w[2] = w[3] = 0.0f; }
    else if (w[3] < 3.0f) { w[2] = w[3] - 2.0f; w[3] = 0.0f; }
    else w[3] -= 3.0f;''' % (f0, clipf, coef),
    body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float overallDry = io[c];
      float v = io[c] * inTrim;
      if (v > 1.0f) v = 1.0f;
      if (v < -1.0f) v = -1.0f;
      v *= trim;%s
      v = zdf1(z.k, z.m[0][c], v);
      for (int i = 1; i < 4; i++) if (w[i] > 0.0f) v = (zdf1(z.k, z.m[i][c], v * cf) * w[i]) + (v * (1.0f - w[i]));
      v *= cf;
      z.iir[c] = (z.iir[c] * (1.0f - iirAmt)) + (v * iirAmt); v -= z.iir[c];
      v = zdf1n(z.ke, z.me[0][c], v);
      if (v > 1.0f) v = 1.0f;
      if (v < -1.0f) v = -1.0f;
      v -= %s * 0.1768f;
      v = zdf1n(z.ke, z.me[1][c], v);
      v *= outPad;
      io[c] = w[0] != 1.0f ? (v * w[0]) + (overallDry * (1.0f - w[0])) : v;
    }
    l = io[0]; r = io[1];''' % ('\n      v *= cf;' if firstClip else '', shaper))
X5 = 'v * v * v * v * v'
MODULES = [
zfilter('ZLowpass', 'awzlp', 'lowpass', '((freq * freq * freq * 18930.0f) / s->rate) + 0.00162f', '1.212f - ((1.0f - freq) * 0.496f)',
  'const float q = 0.7071f, norm = 1.0f / (1.0f + K / q + K * K);\n      z.k[0] = K * K * norm; z.k[1] = 2.0f * z.k[0]; z.k[2] = z.k[0]; z.k[3] = 2.0f * (K * K - 1.0f) * norm; z.k[4] = (1.0f - K / q + K * K) * norm;',
  True, X5),
zfilter('ZBandpass', 'awzbp', 'bandpass', '((freq * freq * freq * freq * 14300.0f) / s->rate) + 0.00079f', '1.0f - ((1.0f - freq) * 0.304f)',
  'const float q = 0.314f, norm = 1.0f / (1.0f + K / q + K * K);\n      z.k[0] = K / q * norm; z.k[1] = 0.0f; z.k[2] = -z.k[0]; z.k[3] = 2.0f * (K * K - 1.0f) * norm; z.k[4] = (1.0f - K / q + K * K) * norm;',
  False, X5),
zfilter('ZNotch', 'awznt', 'notch', '((freq * freq * freq * 4700.0f) / s->rate) + 0.0009963f', '0.91f - ((1.0f - freq) * 0.15f)',
  'const float q = 0.618033988749894848f, norm = 1.0f / (1.0f + K / q + K * K);\n      z.k[0] = (1.0f + K * K) * norm; z.k[1] = 2.0f * (K * K - 1.0f) * norm; z.k[2] = z.k[0]; z.k[3] = z.k[1]; z.k[4] = (1.0f - K / q + K * K) * norm;',
  True, X5),
]
