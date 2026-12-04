C7 = '''
// Console7 Cascade / Crunch: five DF1 Butterworth lowpasses at 20 kHz (a tenth order), a console sine saturation
// after each, the gain glided towards the control.
static inline float c7sat(float v) {
  if (v > 1.097f) v = 1.097f;
  if (v < -1.097f) v = -1.097f;
  const float a = fabsf(v);
  return ((sinf(v * a) / (a == 0.0f ? 1.0f : a)) * 0.8f) + (sinf(v) * 0.2f);
}
static inline float df1(const float* k, float* m, float v) {
  const float o = k[0] * v + k[1] * m[0] + k[2] * m[1] - k[3] * m[2] - k[4] * m[3];
  m[1] = m[0]; m[0] = v; m[3] = m[2]; m[2] = o; return o;
}'''
def console7(up, prefix, qs, what):
  return dict(upstream=up, prefix=prefix, mesures='§426',
    doc='%s: Console7\'s %s — five Butterworth lowpasses at 20 kHz (a tenth order, the Q %s), a console sine\n'
        ' * saturation after each, the level glided as upstream.' % (up, what, 'rising' if qs[0] < qs[-1] else 'falling'),
    params=[('amount', 'Quantité', 0, 1, 0.39, 0.01)], helpers=C7,
    fields='float k[5][5]; float m[2][5][4]; float gainchase, chasespeed; bool init;',
    pre='''
    static constexpr float QS[5] = {%s};
    const float inputgain = 1.0f - ((1.0f - amount) * (1.0f - amount));
    if (!z.init) { z.gainchase = inputgain; z.chasespeed = 64.0f; z.init = true; }
    if (z.gainchase != inputgain) z.chasespeed *= 2.0f;
    if (z.chasespeed > (float)frames) z.chasespeed = (float)frames;
    {
      float f = 20000.0f / s->rate; if (f > 0.49f) f = 0.49f;
      const float K = tanf(3.14159265f * f);
      for (int i = 0; i < 5; i++) {
        const float norm = 1.0f / (1.0f + K / QS[i] + K * K);
        z.k[i][0] = K * K * norm; z.k[i][1] = 2.0f * z.k[i][0]; z.k[i][2] = z.k[i][0];
        z.k[i][3] = 2.0f * (K * K - 1.0f) * norm; z.k[i][4] = (1.0f - K / QS[i] + K * K) * norm;
      }
    }''' % ', '.join('%.8ff' % q for q in qs),
    body='''
    z.chasespeed *= 0.9999f; z.chasespeed -= 0.01f; if (z.chasespeed < 64.0f) z.chasespeed = 64.0f;
    z.gainchase = ((z.gainchase * z.chasespeed) + inputgain) / (z.chasespeed + 1.0f);
    const float cascade = z.gainchase + (z.gainchase * 0.62f);
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      for (int i = 0; i < 5; i++) { v = df1(z.k[i], z.m[c][i], v); v = c7sat(v * cascade); }
      if (cascade > 1.0f) v /= cascade;
      io[c] = v;
    }
    l = io[0]; r = io[1];''')

MODULES = [
dict(upstream='Density2', prefix='awden2', mesures='§426',
  doc='Density2: Density at two sample positions (the input and a half-sample interpolation), each through the sine\n'
      ' * shaper (boosted or starved by « Densité »), their differences averaged through Airwindows\' anti-alias\n'
      ' * trick; a one-pole highpass before each.',
  params=[('dens','Densité',0,1,0.2,0.01), ('highpass','Passe-haut',0,1,0,0.01), ('output','Sortie',0,1,1,0.01),
          ('dry_wet','Mélange',0,1,1,0.01)],
  helpers='''
static inline float densShape(float v, float density, float o) {
  float count = density, br;
  while (count > 1.0f) {
    br = fabsf(v) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
    br = sinf(br); v = v > 0.0f ? br : -br; count -= 1.0f;
  }
  br = fabsf(v) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
  br = density > 0.0f ? sinf(br) : 1.0f - cosf(br);
  return v > 0.0f ? (v * (1.0f - o)) + (br * o) : (v * (1.0f - o)) - (br * o);
}''',
  fields='float l1[2], l2[2], l3[2], iA[2], iB[2], ataA[2], ataB[2], lastDiff[2];',
  pre='''
    float density = (dens * 5.0f) - 1.0f;
    float o = fabsf(density); while (o > 1.0f) o -= 1.0f;
    density = density * fabsf(density);
    const float iirAmount = (highpass * highpass * highpass) / overallscale;
    constexpr float K = 0.915965594177219015f;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      const float dry = v;
      float half = (v + z.l1[c] + ((-z.l2[c] + z.l3[c]) * 0.0414213562373095f)) / 2.0f;
      const float halfDry = half;
      z.l3[c] = z.l2[c]; z.l2[c] = z.l1[c]; z.l1[c] = v;
      z.iB[c] = (z.iB[c] * (1.0f - iirAmount)) + (half * iirAmount); half -= z.iB[c];
      half = densShape(half, density, o);
      float ata = half - halfDry;
      z.ataA[c] *= K; z.ataB[c] *= K; z.ataB[c] += ata; z.ataA[c] -= ata; ata = z.ataB[c];
      const float halfDiff = ata * K;
      z.iA[c] = (z.iA[c] * (1.0f - iirAmount)) + (v * iirAmount); v -= z.iA[c];
      v = densShape(v, density, o);
      ata = v - dry;
      z.ataA[c] *= K; z.ataB[c] *= K; z.ataA[c] += ata; z.ataB[c] -= ata; ata = z.ataA[c];
      const float diff = ata * K;
      v = dry + ((diff + halfDiff + z.lastDiff[c]) / 1.187f);
      z.lastDiff[c] = diff / 2.0f;
      v *= output;
      io[c] = (dry * (1.0f - dry_wet)) + (v * dry_wet);
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Smooth', prefix='awsmo', mesures='§426',
  doc='Smooth: five chained slew-sensitive gains per side — each ducks when the signal jumps from its last sample,\n'
      ' * recovering at a rate set by « Lissage » — a de-harsher, with a makeup gain.',
  params=[('smooth','Lissage',0,1,0,0.01), ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers='static inline float fmn(float a, float b) { return a < b ? a : b; }',
  fields='float last[2][5], gain[2][5]; bool init;',
  pre='''
    float chase = smooth * smooth;
    const float makeup = (1.0f + (chase * 1.6f)) * output;
    const float ratio = chase * 24.0f;
    chase = (chase / overallscale) * 0.083f;
    if (!z.init) { for (int c = 0; c < 2; c++) for (int i = 0; i < 5; i++) z.gain[c][i] = 1.0f; z.init = true; }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      const float dry = v;
      for (int i = 0; i < 5; i++) {
        float clamp = fabsf(v - z.last[c][i]);
        clamp = sinf(fmn(clamp * ratio, 1.57079633f));
        z.last[c][i] = v;
        z.gain[c][i] *= (1.0f - chase);
        z.gain[c][i] += (1.0f - clamp) * chase;
        if (z.gain[c][i] > 1.0f) z.gain[c][i] = 1.0f;
        v *= z.gain[c][i];
      }
      v *= makeup;
      io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Podcast', prefix='awpod', mesures='§426',
  doc='Podcast: five chained compressor gains per side, each faster than the last, riding the level up to « Boost »;\n'
      ' * a hard ceiling at 0.999.',
  params=[('boost','Gain',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float cg[2][5]; bool init;',
  pre='''
    const float compress = 1.0f + (boost * boost);
    float sp[5];
    sp[0] = (64.0f / (compress * compress)) * overallscale;
    sp[1] = sp[0] * 1.4f; sp[2] = sp[1] * 1.5f; sp[3] = sp[2] * 1.6f; sp[4] = sp[3] * 1.7f;
    if (!z.init) { for (int c = 0; c < 2; c++) for (int i = 0; i < 5; i++) z.cg[c][i] = 2.0f; z.init = true; }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      const float dry = v;
      for (int i = 0; i < 5; i++) {
        v *= z.cg[c][i];
        float t = fabsf(v) * 4.7f; if (t > 4.7f) t = 4.7f;
        t = sinf(t);
        if (t < 0.0f) t *= 8.0f;
        if (t < -4.2f) t = -4.2f;
        z.cg[c][i] += t / sp[4 - i];
        if (z.cg[c][i] > compress) z.cg[c][i] = compress;
      }
      if (compress > 1.0f) v /= compress;
      v = (v * dry_wet) + (dry * (1.0f - dry_wet));
      if (v > 0.999f) v = 0.999f;
      if (v < -0.999f) v = -0.999f;
      io[c] = v;
    }
    l = io[0]; r = io[1];'''),
console7('Console7Cascade', 'awc7ca', [3.19622661, 1.10134463, 0.70710678, 0.56116312, 0.50623256], 'Cascade'),
console7('Console7Crunch', 'awc7cr', [0.50623256, 0.56116312, 0.70710678, 1.10134463, 3.19622661], 'Crunch'),
]
