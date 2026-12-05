import os, sys
_g = {}; exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-65.py')).read(), _g)
_HELP = _g['_HELP'] + '''
static inline float rgStageT(const RgBq& q, float* s, float v, float clip, float comp) {
  // the same stage in transposed direct form 2, as ZRegion2
  v *= clip;
  if (v > 1.57079633f) v = 1.57079633f; if (v < -1.57079633f) v = -1.57079633f;
  v = sinf(v);
  const float o = v * q.b0 + s[0];
  s[0] = -(o * q.a1) + s[1];
  s[1] = (v * q.b2) - (o * q.a2);
  return o / comp;
}
'''
MODULES = [
dict(upstream='ZRegion2', prefix='awzrg2', mesures='§426',
  doc='ZRegion2: ZRegion in transposed biquads, its filters, input trim, Poles and Dry/Wet gliding across each block\n'
      ' * from their last values — five sine-clipped bandpasses swept from First to Last, then the opamp stage.',
  params=[('input','Entrée',0,1,0.1,0.01), ('first','Premier',0,1,0.5,0.01), ('last','Dernier',0,1,0.5,0.01),
          ('poles','Pôles',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Band frequencies are kept under 0.49 of the sample rate.',
  helpers=_HELP, fields='float qa[5][4]; float tA, pA, wA; float bq[2][5][2]; float iir[2]; float e[2][2], f[2][2]; bool init;',
  pre='''
    const float mid = (first + last) * 0.5f;
    const float spread = 1.001f - fabsf(first - last);
    const float fq[5] = {first, (first + mid) * 0.5f, mid, (mid + last) * 0.5f, last};
    RgBq qb[5]; float comp[5], clip[5];
    for (int k = 0; k < 5; k++) {
      float f = (fq[k] * fq[k] * fq[k] * 20000.0f) / s->rate;
      if (f < 0.00009f) f = 0.00009f;
      if (f > 0.49f) f = 0.49f;
      comp[k] = sqrtf(f) * 6.4f * spread;
      clip[k] = 0.75f + (f * poles * 37.0f);
      rgBand(qb[k], f);
    }
    float tB = input * 10.0f; tB *= tB; tB *= tB;
    if (!z.init) { for (int k = 0; k < 5; k++) { z.qa[k][0] = qb[k].b0; z.qa[k][1] = qb[k].b2; z.qa[k][2] = qb[k].a1; z.qa[k][3] = qb[k].a2; } z.tA = tB; z.pA = poles; z.wA = dry_wet; z.init = true; }
    RgBq qa[5]; for (int k = 0; k < 5; k++) { qa[k].b0 = z.qa[k][0]; qa[k].b2 = z.qa[k][1]; qa[k].a1 = z.qa[k][2]; qa[k].a2 = z.qa[k][3]; }
    const float tA = z.tA, pA = z.pA, wA = z.wA;
    for (int k = 0; k < 5; k++) { z.qa[k][0] = qb[k].b0; z.qa[k][1] = qb[k].b2; z.qa[k][2] = qb[k].a1; z.qa[k][3] = qb[k].a2; }
    z.tA = tB; z.pA = poles; z.wA = dry_wet;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 5; k++) for (int j = 0; j < 2; j++)
      if (fabsf(z.bq[c][k][j]) < 1e-30f) z.bq[c][k][j] = 0.0f;
    for (int c = 0; c < 2; c++) for (int j = 0; j < 2; j++) {
      if (fabsf(z.e[c][j]) < 1e-30f) z.e[c][j] = 0.0f; if (fabsf(z.f[c][j]) < 1e-30f) z.f[c][j] = 0.0f;
    }
    const float iirAmt = 0.00069f / overallscale;
    float fe = 15500.0f / s->rate; if (fe > 0.49f) fe = 0.49f;
    const float K = tanf(3.14159265f * fe);
    const float norm = 1.0f / (1.0f + K / 0.935f + K * K);
    const float e0 = K * K * norm, e1 = 2.0f * e0, e3 = 2.0f * (K * K - 1.0f) * norm, e4 = (1.0f - K / 0.935f + K * K) * norm;''',
  body='''
    const float tm = (float)(frames - 1 - i) / (float)frames;
    RgBq q[5];
    for (int k = 0; k < 5; k++) {
      q[k].b0 = (qa[k].b0 * tm) + (qb[k].b0 * (1.0f - tm)); q[k].b2 = (qa[k].b2 * tm) + (qb[k].b2 * (1.0f - tm));
      q[k].a1 = (qa[k].a1 * tm) + (qb[k].a1 * (1.0f - tm)); q[k].a2 = (qa[k].a2 * tm) + (qb[k].a2 * (1.0f - tm));
    }
    const float trim = (tA * tm) + (tB * (1.0f - tm));
    float sw[5] = {1.0f, 1.0f, 1.0f, 1.0f, ((pA * tm) + (poles * (1.0f - tm))) * 4.0f};
    if (sw[4] < 1.0f) { sw[1] = sw[4]; sw[2] = sw[3] = sw[4] = 0.0f; }
    else if (sw[4] < 2.0f) { sw[2] = sw[4] - 1.0f; sw[3] = sw[4] = 0.0f; }
    else if (sw[4] < 3.0f) { sw[3] = sw[4] - 2.0f; sw[4] = 0.0f; }
    else sw[4] -= 3.0f;
    const float wet = (wA * tm) + (dry_wet * (1.0f - tm));
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = dry * trim;
      v = rgStageT(q[0], z.bq[c][0], v, clip[0], comp[0]);
      for (int k = 1; k < 5; k++)
        if (sw[k] > 0.0f) v = (rgStageT(q[k], z.bq[c][k], v, clip[k], comp[k]) * sw[k]) + (v * (1.0f - sw[k]));
      if (fabsf(z.iir[c]) < 1.18e-37f) z.iir[c] = 0.0f;
      z.iir[c] = (z.iir[c] * (1.0f - iirAmt)) + (v * iirAmt);
      v -= z.iir[c];
      float* E = z.e[c];
      float o = (v * e0) + E[0];
      E[0] = (v * e1) - (o * e3) + E[1];
      E[1] = (v * e0) - (o * e4); v = o;
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      v -= v * v * v * v * v * 0.1768f;
      float* F = z.f[c];
      o = (v * e0) + F[0];
      F[0] = (v * e1) - (o * e3) + F[1];
      F[1] = (v * e0) - (o * e4); v = o;
      io[c] = wet != 1.0f ? (v * wet) + (dry * (1.0f - wet)) : v;
    }
    l = io[0]; r = io[1];'''),
]
