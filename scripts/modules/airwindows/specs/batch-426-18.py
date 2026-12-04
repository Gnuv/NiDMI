BEZ4 = '''
// BezEQ3/4: one band split by an undersampled Bezier curve (four points), run three times in series.
// k: A, B, C, D (each L, R), then the cycle.
static inline void bezStep(float* k, const float in[2], float derez, float hit, float* out, float trimX, bool x4) {
  float *A = k, *B = k + 2, *C = k + 4, *D = k + 6, &cyc = k[8];
  cyc += derez;
  for (int c = 0; c < 2; c++) A[c] += in[c] * derez;
  if (cyc > hit) {
    for (int c = 0; c < 2; c++) { D[c] = C[c]; C[c] = B[c]; B[c] = A[c] * (0.5f - (derez * 0.082f)); A[c] = 0.0f; }
    cyc = 0.0f;
  }
  const float X = x4 ? cyc : cyc * trimX;
  for (int c = 0; c < 2; c++) out[c] = C[c] + (D[c] * (1.0f - X) * (1.0f - X)) + (C[c] * 2.0f * (1.0f - X) * X) + (B[c] * X * X);
}'''
def bezeq(up, prefix, v4, doc):
  pre3 = '''
    const float hiG = (powf(high + 0.5f, 3.0f) + 3.0f) * 0.25f, hmG = (powf(hmid + 0.5f, 3.0f) + 3.0f) * 0.25f;
    const float lmG = (powf(lmid + 0.5f, 3.0f) + 3.0f) * 0.25f, baG = (powf(bass + 0.5f, 3.0f) + 3.0f) * 0.25f;
    const float tR = (1.0f - (1.0f - high_f) * (1.0f - high_f)) - 0.5f, hR = hmid_f - 0.5f, lR = lmid_f - 0.5f, bR = bass_f * bass_f - 0.5f;
    float HM = powf(0.75f + ((tR + tR + tR + hR) * 0.125f), 1.618f) / overallscale;
    float LM = powf(0.25f + ((lR + bR + bR + bR) * 0.125f), 1.618f) / overallscale;
    float M = powf((HM * 0.5f) + (LM * 0.5f) + ((hR + lR) * 0.125f), 1.618f) / overallscale;
    const float qH = 1.0f, qM = 1.0f, qL = 1.0f; const float num = 1.0f; const bool x4 = false;'''
  pre4 = '''
    const float hiG = (powf(high + 0.5f, 3.0f) + 2.0f) * 0.3333333f, hmG = (powf(hmid + 0.5f, 3.0f) + 2.0f) * 0.3333333f;
    const float lmG = (powf(lmid + 0.5f, 3.0f) + 2.0f) * 0.3333333f, baG = (powf(bass + 0.5f, 3.0f) + 2.0f) * 0.3333333f;
    const float tR = high_f - 0.3f, hR = hmid_f - 0.5f, lR = lmid_f - 0.7f, bR = bass_f - 0.9f;
    float HM = 0.75f + (tR * 0.25f), LM = 0.25f + (bR * 0.25f);
    float M = (HM + LM + hR + lR) * 0.25f;
    HM /= overallscale; M /= overallscale; LM /= overallscale;
    if (HM > 1.0f) HM = 1.0f;
    const float qH = 0.84f + ((hR - tR) * 0.1666666f), qM = 0.84f + ((lR - hR) * 0.1666666f), qL = 0.84f + ((bR - lR) * 0.1666666f);
    const float num = 0.99999999f; const bool x4 = true;'''
  return dict(upstream=up, prefix=prefix, mesures='§426', doc=doc,
    params=[('high','Aigus',0,1,0.5,0.01), ('hmid','Méd. aigus',0,1,0.5,0.01), ('lmid','Méd. graves',0,1,0.5,0.01), ('bass','Graves',0,1,0.5,0.01),
            ('high_f','Fréq. aigus',0,1,0.5,0.01), ('hmid_f','Fréq. méd. aigus',0,1,0.5,0.01), ('lmid_f','Fréq. méd. graves',0,1,0.5,0.01), ('bass_f','Fréq. graves',0,1,0.5,0.01)],
    helpers=BEZ4, fields='float hm[3][9], md[3][9], lm[3][9];',
    pre=(pre4 if v4 else pre3) + '''
    float tr[3]; float* dz[3] = {&HM, &M, &LM};
    for (int k = 0; k < 3; k++) {
      int st = 999999; if (*dz[k] > 0.000001f) st = (int)(1.0f / *dz[k]);
      *dz[k] = num / st;
      tr[k] = 1.0f - (*dz[k] * ((float)st / (st + 1.0f)));
    }
    const float hitH = x4 ? tr[0] : 1.0f, hitM = x4 ? tr[1] : 1.0f, hitL = x4 ? tr[2] : 1.0f;''',
    body='''
    float io[2] = {l, r};
    for (int p = 0; p < 3; p++) {
      float hi[2] = {io[0], io[1]}, hm2[2], lm2[2], ba[2];
      bezStep(z.hm[p], hi, HM, hitH, hm2, tr[0], x4);
      for (int c = 0; c < 2; c++) { hm2[c] *= qH; hi[c] -= hm2[c]; }
      bezStep(z.md[p], hm2, M, hitM, lm2, tr[1], x4);
      for (int c = 0; c < 2; c++) { lm2[c] *= qM; hm2[c] -= lm2[c]; }
      bezStep(z.lm[p], lm2, LM, hitL, ba, tr[2], x4);
      for (int c = 0; c < 2; c++) { ba[c] *= qL; lm2[c] -= ba[c]; io[c] = (hi[c] * hiG) + (hm2[c] * hmG) + (lm2[c] * lmG) + (ba[c] * baG); }
    }
    l = io[0]; r = io[1];''')
MODULES = [
dict(upstream='BezEQ2', prefix='awbzq2', mesures='§426',
  doc='BezEQ2: a three-band EQ split by undersampled Bezier curves, each band delayed to line up with the\n * curve that splits it.',
  params=[('treble','Aigus',0,1,0.5,0.01), ('treble_x','Coupure aigus',0,1,0.75,0.01), ('mid','Médiums',0,1,0.5,0.01),
          ('bass_x','Coupure graves',0,1,0.25,0.01), ('bass','Graves',0,1,0.5,0.01)],
  fields='float pa[2][3], sa[2], pb[2][3], sb[2]; float cycA, cycB; float aL[2][4101], bL[2][4101]; int cA, cB;',
  helpers='''
static inline float bez3(const float* p, float X) {   // A, B, C
  const float cb = (p[2] * (1.0f - X)) + (p[1] * X), ba = (p[1] * (1.0f - X)) + (p[0] * X);
  return (p[1] + (cb * (1.0f - X)) + (ba * X)) * 0.25f;
}''',
  pre='''
    const float tG = treble * 2.0f, mG = mid * 2.0f, bG = bass * 2.0f;
    float dA = treble_x / overallscale; dA = dA < 0.00001f ? 0.00001f : (dA > 1.0f ? 1.0f : dA);
    int mD = (int)(1.0f / dA); if (mD > 4096) mD = 4096; dA = 1.0f / mD;
    const float mT = 1.0f - (dA * ((float)mD / (mD + 1.0f))); mD = (int)(mD * 0.5f * mT);
    float dB = bass_x * bass_x / overallscale; dB = dB < 0.00001f ? 0.00001f : (dB > 1.0f ? 1.0f : dB);
    int bD = (int)(1.0f / dB); if (bD > 4096) bD = 4096; dB = 1.0f / bD;
    const float bT = 1.0f - (dB * ((float)bD / (bD + 1.0f))); bD = (int)(bD * 0.5f * bT);''',
  body='''
    float io[2] = {l, r};
    z.cycA += dA; for (int c = 0; c < 2; c++) z.sa[c] += io[c] * dA;
    if (z.cycA > 1.0f) { z.cycA = 0.0f; for (int c = 0; c < 2; c++) { z.pa[c][2] = z.pa[c][1]; z.pa[c][1] = z.pa[c][0]; z.pa[c][0] = z.sa[c]; z.sa[c] = 0.0f; } }
    float m[2], tr[2];
    for (int c = 0; c < 2; c++) m[c] = bez3(z.pa[c], z.cycA * mT);
    for (int c = 0; c < 2; c++) z.aL[c][z.cA] = io[c];
    z.cA++; if (z.cA < 0 || z.cA > mD) z.cA = 0;
    for (int c = 0; c < 2; c++) { io[c] = z.aL[c][z.cA - (z.cA > mD ? mD + 1 : 0)]; tr[c] = io[c] - m[c]; }
    z.cycB += dB; for (int c = 0; c < 2; c++) z.sb[c] += m[c] * dB;
    if (z.cycB > 1.0f) { z.cycB = 0.0f; for (int c = 0; c < 2; c++) { z.pb[c][2] = z.pb[c][1]; z.pb[c][1] = z.pb[c][0]; z.pb[c][0] = z.sb[c]; z.sb[c] = 0.0f; } }
    float b[2];
    for (int c = 0; c < 2; c++) { b[c] = bez3(z.pb[c], z.cycB * bT); if (mG > 0.0001f) m[c] += tr[c] * (tG / mG); z.bL[c][z.cB] = m[c]; }
    z.cB++; if (z.cB < 0 || z.cB > bD) z.cB = 0;
    for (int c = 0; c < 2; c++) { m[c] = z.bL[c][z.cB - (z.cB > bD ? bD + 1 : 0)] - b[c]; io[c] = (b[c] * bG) + (m[c] * mG); }
    l = io[0]; r = io[1];'''),
bezeq('BezEQ3', 'awbzq3', False, 'BezEQ3: a four-band EQ of undersampled Bezier curves (three splits, run three times over), each band at\n * its level, each split movable.'),
bezeq('BezEQ4', 'awbzq4', True, 'BezEQ4: BezEQ3 refined — its splits resonate a little (their Q follows the spacing of the bands),\n * gentler gains.'),
]
