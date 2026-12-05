_HELP = '''
struct RgBq { float b0, b2, a1, a2; };
static inline void rgBand(RgBq& q, float f) {   // the upstream bandpass, Q 0.7071
  const float K = tanf(3.14159265f * f);
  const float norm = 1.0f / (1.0f + K / 0.7071f + K * K);
  q.b0 = K / 0.7071f * norm; q.b2 = -q.b0;
  q.a1 = 2.0f * (K * K - 1.0f) * norm; q.a2 = (1.0f - K / 0.7071f + K * K) * norm;
}
static inline float rgStage(const RgBq& q, float* s, float v, float clip, float comp) {
  // gain into a sine clip, then the bandpass (direct form 1), back to level
  v *= clip;
  if (v > 1.57079633f) v = 1.57079633f; if (v < -1.57079633f) v = -1.57079633f;
  v = sinf(v);
  const float o = q.b0 * v + q.b2 * s[1] - q.a1 * s[2] - q.a2 * s[3];
  s[1] = s[0]; s[0] = v; s[3] = s[2]; s[2] = o;
  return o / comp;
}
'''
_PRE = '''
    const float mid = (first + last) * 0.5f;
    const float spread = 1.001f - fabsf(first - last);
    const float fq[5] = {first, (first + mid) * 0.5f, mid, (mid + last) * 0.5f, last};
    RgBq q[5]; float comp[5], clip[5];
    for (int k = 0; k < 5; k++) {
      float f = (fq[k] * fq[k] * fq[k] * 20000.0f) / s->rate;
      if (f < 0.00009f) f = 0.00009f;
      if (f > 0.49f) f = 0.49f;
      comp[k] = sqrtf(f) * 6.4f * spread;
      clip[k] = 0.75f + (f * %(amt)s * 37.0f);
      rgBand(q[k], f);
    }
    float sw[5] = {1.0f, 1.0f, 1.0f, 1.0f, %(amt)s * 4.0f};
    if (sw[4] < 1.0f) { sw[1] = sw[4]; sw[2] = sw[3] = sw[4] = 0.0f; }
    else if (sw[4] < 2.0f) { sw[2] = sw[4] - 1.0f; sw[3] = sw[4] = 0.0f; }
    else if (sw[4] < 3.0f) { sw[3] = sw[4] - 2.0f; sw[4] = 0.0f; }
    else sw[4] -= 3.0f;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 5; k++) for (int j = 0; j < 4; j++)   // decays into denormals in silence
      if (fabsf(z.bq[c][k][j]) < 1e-30f) z.bq[c][k][j] = 0.0f;'''
_CORE = '''
      v = rgStage(q[0], z.bq[c][0], v, clip[0], comp[0]);
      for (int k = 1; k < 5; k++)
        if (sw[k] > 0.0f) v = (rgStage(q[k], z.bq[c][k], v, clip[k], comp[k]) * sw[k]) + (v * (1.0f - sw[k]));'''
MODULES = [
dict(upstream='XRegion', prefix='awxrg', mesures='§426',
  doc='XRegion: five sine-clipped bandpasses in series, swept from First to Last; Nuke brings in the later ones one\n'
      ' * by one and drives them harder.',
  params=[('gain','Gain',0,1,0.5,0.01), ('first','Premier',0,1,0.5,0.01), ('last','Dernier',0,1,0.5,0.01),
          ('nuke','Nuke',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Band frequencies are kept under 0.49 of the sample rate (upstream lets First and Last reach 20 kHz).',
  helpers=_HELP, fields='float bq[2][5][4];',
  pre=_PRE % {'amt': 'nuke'} + '''
    const float g = (gain + 0.5f) * (gain + 0.5f) * (gain + 0.5f) * (gain + 0.5f);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = dry * g;''' + _CORE + '''
      if (v > 1.57079633f) v = 1.57079633f; if (v < -1.57079633f) v = -1.57079633f;
      v = sinf(v);
      io[c] = dry_wet < 1.0f ? (dry * (1.0f - dry_wet)) + (v * dry_wet) : v;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='ZRegion', prefix='awzrg', mesures='§426',
  doc='ZRegion: XRegion’s five sine-clipped bandpasses swept from First to Last, Poles bringing in the later ones;\n'
      ' * then an opamp stage — a slow highpass, a lowpass at 15.5 kHz, a soft clip, the lowpass again.',
  params=[('input','Entrée',0,1,0.1,0.01), ('first','Premier',0,1,0.5,0.01), ('last','Dernier',0,1,0.5,0.01),
          ('poles','Pôles',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Band frequencies are kept under 0.49 of the sample rate.',
  helpers=_HELP, fields='float bq[2][5][4]; float iir[2]; float e[2][4], f[2][4];',
  pre=_PRE % {'amt': 'poles'} + '''
    float inTrim = input * 10.0f; inTrim *= inTrim; inTrim *= inTrim;
    const float iirAmt = 0.00069f / overallscale;
    float fe = 15500.0f / s->rate; if (fe > 0.49f) fe = 0.49f;
    const float K = tanf(3.14159265f * fe);
    const float norm = 1.0f / (1.0f + K / 0.935f + K * K);
    for (int c = 0; c < 2; c++) for (int j = 0; j < 4; j++) {
      if (fabsf(z.e[c][j]) < 1e-30f) z.e[c][j] = 0.0f; if (fabsf(z.f[c][j]) < 1e-30f) z.f[c][j] = 0.0f;
    }
    const float e0 = K * K * norm, e1 = 2.0f * e0, e3 = 2.0f * (K * K - 1.0f) * norm, e4 = (1.0f - K / 0.935f + K * K) * norm;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = dry * inTrim;''' + _CORE + '''
      if (fabsf(z.iir[c]) < 1.18e-37f) z.iir[c] = 0.0f;
      z.iir[c] = (z.iir[c] * (1.0f - iirAmt)) + (v * iirAmt);
      v -= z.iir[c];
      float* E = z.e[c];
      float o = e0 * v + e1 * E[0] + e0 * E[1] - e3 * E[2] - e4 * E[3];
      E[1] = E[0]; E[0] = v; E[3] = E[2]; E[2] = o; v = o;
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      v -= v * v * v * v * v * 0.1768f;
      float* F = z.f[c];
      o = e0 * v + e1 * F[0] + e0 * F[1] - e3 * F[2] - e4 * F[3];
      F[1] = F[0]; F[0] = v; F[3] = F[2]; F[2] = o; v = o;
      io[c] = dry_wet != 1.0f ? (v * dry_wet) + (dry * (1.0f - dry_wet)) : v;
    }
    l = io[0]; r = io[1];'''),
]
