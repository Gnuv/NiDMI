import os, sys
_g = {}
exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-24.py')).read(), _g)
_z = {}
exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-32.py')).read(), _z)
CHEB = [  # Chebyshev polynomials T2..T13 as (power, coefficient) lists
  [(2,2)], [(3,4),(1,-3)], [(4,8),(2,-8)], [(5,16),(3,-20),(1,5)], [(6,32),(4,-48),(2,18)],
  [(7,64),(5,-112),(3,56),(1,-7)], [(8,128),(6,-256),(4,160),(2,-32)], [(9,256),(7,-576),(5,432),(3,-120),(1,9)],
  [(10,512),(8,-1280),(6,1120),(4,-400),(2,50)], [(11,1024),(9,-2816),(7,2816),(5,-1232),(3,220),(1,-11)],
  [(12,2048),(10,-6144),(8,6912),(6,-3584),(4,840),(2,-72)],
  [(13,4096),(11,-13312),(9,16640),(7,-9984),(5,2912),(3,-364),(1,13)]]
SCALE = [1.0, -0.60, -0.60, 0.45, 0.45, -0.38, -0.38, 0.35, 0.35, -0.32, -0.32, 0.30]
LABELS = ['2e','3e','4e','5e','6e','7e','8e','9e','10e','11e','12e','13e']
def poly(i):
  return ' + '.join('(%.1ff * p[%d])' % (c, e) for e, c in CHEB[i])
MODULES = [
dict(upstream='Pafnuty', prefix='awpaf', mesures='§426',
  doc='Pafnuty: harmonics two to thirteen added by Chebyshev polynomials, each with its own signed amount, the sum blended\n'
      ' * in (or out: « Mélange » is bipolar). The polynomials read the input clamped to ±1, where they are defined.',
  params=[('h%d' % (i + 2), LABELS[i], 0, 1, 0.5, 0.01) for i in range(12)] + [('amount','Inv/Mélange',0,1,0.5,0.01)],
  pre='''
    const float pv[12] = {%s};
    static constexpr float SC[12] = {%s};
    float g[12];
    for (int i = 0; i < 12; i++) { const float v = ((pv[i] * 2.0f) - 1.0f) * SC[i]; g[i] = v * fabsf(v); }
    float amt = (amount * 2.0f) - 1.0f; amt = amt * fabsf(amt);''' % (
      ', '.join('h%d' % (i + 2) for i in range(12)), ', '.join('%.2ff' % v for v in SCALE)),
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float x = io[c]; if (x > 1.0f) x = 1.0f; if (x < -1.0f) x = -1.0f;
      float p[14]; p[0] = 1.0f; for (int i = 1; i < 14; i++) p[i] = p[i - 1] * x;
      float e = 0.0f;
''' + '\n'.join('      e += (%s) * g[%d];' % (poly(i), i) for i in range(12)) + '''
      io[c] += e * amt;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Console8LiteBuss', prefix='awc8lb', mesures='§426',
  doc='Console8LiteBuss: Console8\'s buss, light — a level-following DC blocker, a slew limiter on the second\n'
      ' * difference, the Console8 decode (arcsine), the fader (ramped through each block) with a sine, the fader again and\n'
      ' * ClipOnly2; above 49 kHz two fixed lowpasses at 24 kHz, as upstream.',
  params=[('fader','Fader',0,1,0.5,0.01)],
  helpers=_g['CLIP2'] + _z['ZH'],
  fields='float fx[5], fxb[5]; float mf[2][4], mfb[2][4]; float iA[2], iB[2], soft[2][10]; float trA, trB; '
         'float last[2], inter[2][17]; bool wp[2], wn[2]; bool init;',
  pre='''
    const float iirAmountA = 12.66f / s->rate;
    const bool hsr = s->rate > 49000.0f;
    if (hsr) {
      float f = 24000.0f / s->rate; if (f > 0.49f) f = 0.49f;
      const float K = tanf(3.14159265f * f);
      const float q[2] = {0.55495813f, 0.5f};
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
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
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
      if (sf[9] > 0.56852180f) v = sf[4] + (fabsf(sf[4]) * sinf(sf[9] - 0.56852180f) * 0.4314782f);
      if (-sf[9] > 0.56852180f) v = sf[4] - (fabsf(sf[4]) * sinf(-sf[9] - 0.56852180f) * 0.4314782f);
      if (v > 1.57079633f) v = 1.57079633f;
      if (v < -1.57079633f) v = -1.57079633f;
      if (hsr) v = zdf1n(z.fx, z.mf[c], v);
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      v = asinf(v);
      v *= inTrim; if (v > 1.57079633f) v = 1.57079633f; if (v < -1.57079633f) v = -1.57079633f; v = sinf(v);
      if (hsr) v = zdf1n(z.fxb, z.mfb[c], v);
      v *= inTrim;
      io[c] = clipOnly2(v, z.last[c], z.inter[c], z.wp[c], z.wn[c], spacing);
    }
    l = io[0]; r = io[1];'''),
]
