ZH = '''
// One DF1 biquad (k: a0 a1 a2 b1 b2; m: x1 x2 y1 y2), its output clamped to ±1 as in the Z filters.
static inline float zdf1(const float* k, float* m, float x) {
  float o = k[0] * x + k[1] * m[0] + k[2] * m[1] - k[3] * m[2] - k[4] * m[3];
  if (o > 1.0f) o = 1.0f;
  if (o < -1.0f) o = -1.0f;
  m[1] = m[0]; m[0] = x; m[3] = m[2]; m[2] = o; return o;
}
static inline float zdf1n(const float* k, float* m, float x) {
  const float o = k[0] * x + k[1] * m[0] + k[2] * m[1] - k[3] * m[2] - k[4] * m[3];
  m[1] = m[0]; m[0] = x; m[3] = m[2]; m[2] = o; return o;
}'''
MODULES = [
dict(upstream='ZHighpass', prefix='awzhp', mesures='§426',
  doc='ZHighpass: a highpass of up to four clamped DF1 stages (« Pôles » blends them in one after another), its input\n'
      ' * driven and clipped, then a DC blocker, a fixed 15 kHz lowpass with a soft shaper between two of its passes.',
  params=[('input','Entrée',0,1,0.1,0.01), ('freq','Fréquence',0,1,0.5,0.01), ('output','Sortie',0,1,1,0.01),
          ('poles','Pôles',0,1,0.5,0.01)],
  helpers=ZH,
  fields='float k[5], ke[5]; float m[4][2][4], me[2][2][4]; float iir[2];',
  pre='''
    const float f0 = ((freq * freq * freq * freq * 9500.0f) / s->rate) + 0.00076f;
    {
      const float K = tanf(3.14159265f * f0), norm = 1.0f / (1.0f + K + K * K);
      z.k[0] = norm; z.k[1] = -2.0f * norm; z.k[2] = norm; z.k[3] = 2.0f * (K * K - 1.0f) * norm; z.k[4] = (1.0f - K + K * K) * norm;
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
    else w[3] -= 3.0f;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float overallDry = io[c];
      float v = io[c] * inTrim;
      if (v > 1.0f) v = 1.0f;
      if (v < -1.0f) v = -1.0f;
      v *= trim;
      v = zdf1(z.k, z.m[0][c], v);
      for (int i = 1; i < 4; i++) if (w[i] > 0.0f) v = (zdf1(z.k, z.m[i][c], v) * w[i]) + (v * (1.0f - w[i]));
      z.iir[c] = (z.iir[c] * (1.0f - iirAmt)) + (v * iirAmt); v -= z.iir[c];
      v = zdf1n(z.ke, z.me[0][c], v);
      if (v > 1.0f) v = 1.0f;
      if (v < -1.0f) v = -1.0f;
      v -= v * v * v * fabsf(v) * 0.1768f;
      v = zdf1n(z.ke, z.me[1][c], v);
      v *= outPad;
      io[c] = w[0] != 1.0f ? (v * w[0]) + (overallDry * (1.0f - w[0])) : v;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Console8LiteChannel', prefix='awc8lc', mesures='§426',
  doc='Console8LiteChannel: Console8\'s channel, light — a level-following DC blocker, a slew limiter on the second\n'
      ' * difference, the fader (ramped through each block) and two sine saturations; above 49 kHz two fixed lowpasses\n'
      ' * at 24 kHz, as upstream.',
  params=[('fader','Fader',0,1,0.5,0.01)],
  helpers=ZH,
  fields='float fx[5], fxb[5]; float mf[2][4], mfb[2][4]; float iA[2], iB[2], soft[2][10]; float trA, trB; bool init;',
  pre='''
    const float iirAmountA = 12.66f / s->rate;
    const bool hsr = s->rate > 49000.0f;
    if (hsr) {
      float f = 24000.0f / s->rate; if (f > 0.49f) f = 0.49f;
      const float K = tanf(3.14159265f * f);
      const float q[2] = {2.24697960f, 0.80193774f};
      float* kk[2] = {z.fx, z.fxb};
      for (int i = 0; i < 2; i++) {
        const float norm = 1.0f / (1.0f + K / q[i] + K * K);
        kk[i][0] = K * K * norm; kk[i][1] = 2.0f * kk[i][0]; kk[i][2] = kk[i][0];
        kk[i][3] = 2.0f * (K * K - 1.0f) * norm; kk[i][4] = (1.0f - K / q[i] + K * K) * norm;
      }
    }
    if (!z.init) { z.trA = z.trB = 0.5f; z.init = true; }
    z.trA = z.trB; z.trB = fader * 2.0f;
    int cycleEnd = (int)floorf(overallscale); if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd == 3) cycleEnd = 4; if (cycleEnd > 4) cycleEnd = 4;
    int left = frames;''',
  body='''
    left--;
    const float position = (float)left / (float)frames;
    const float inTrim = (z.trA * position) + (z.trB * (1.0f - position));
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      z.iA[c] = (z.iA[c] * (1.0f - iirAmountA)) + (v * iirAmountA);
      const float ab = fabsf(z.iA[c]) + 0.00001f;
      z.iB[c] = (z.iB[c] * (1.0f - ab)) + (z.iA[c] * ab);
      v -= z.iB[c];
      float* sf = z.soft[c];
      if (cycleEnd == 4) { for (int i = 8; i > 0; i--) sf[i] = sf[i - 1]; }
      else if (cycleEnd == 2) { sf[8] = sf[6]; sf[6] = sf[4]; sf[4] = sf[2]; sf[2] = sf[0]; }
      else { sf[8] = sf[4]; sf[4] = sf[0]; }
      sf[0] = v;
      sf[9] = (sf[0] - sf[4]) - (sf[4] - sf[8]);
      if (sf[9] > 0.91416342f) v = sf[4] + (fabsf(sf[4]) * sinf(sf[9] - 0.91416342f) * 0.08583658f);
      if (-sf[9] > 0.91416342f) v = sf[4] - (fabsf(sf[4]) * sinf(-sf[9] - 0.91416342f) * 0.08583658f);
      if (v > 1.57079633f) v = 1.57079633f;
      if (v < -1.57079633f) v = -1.57079633f;
      if (hsr) v = zdf1n(z.fx, z.mf[c], v);
      v *= inTrim; if (v > 1.57079633f) v = 1.57079633f; if (v < -1.57079633f) v = -1.57079633f; v = sinf(v);
      if (hsr) v = zdf1n(z.fxb, z.mfb[c], v);
      v *= inTrim; if (v > 1.57079633f) v = 1.57079633f; if (v < -1.57079633f) v = -1.57079633f; v = sinf(v);
      io[c] = v;
    }
    l = io[0]; r = io[1];'''),
]
