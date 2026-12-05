MODULES = [
dict(upstream='PointyGuitar', prefix='awptg', mesures='§426',
  doc='PointyGuitar: a guitar amp voiced by a cascade of golden-ratio band splits — each of up to 16 driven poles splits\n'
      ' * the signal into ten bands weighted by Presence/High/Mid/Low/Sub and soft-clips it; then a zero-crossing gate,\n'
      ' * a speaker’s bass roll-off and its treble lowpass.',
  params=[('drive','Drive',0,1,0.6,0.01), ('presence','Présence',0,1,0.5,0.01), ('high','Aigus',0,1,0.8,0.01),
          ('mid','Médiums',0,1,0.6,0.01), ('low','Graves',0,1,0.4,0.01), ('sub','Sub',0,1,0.5,0.01),
          ('h_speaker','HP aigu',0,1,0.7,0.01), ('l_speaker','HP grave',0,1,0.4,0.01),
          ('gate','Porte',0,1,0,0.01), ('output','Sortie',0,1,0.7,0.01)],
  notes='Heavy: up to 16 × 9 band splits per sample and side.',
  fields='float angS[2][16][9], angA[2][16][9]; float hP[2][37], hA[2][37], bP[2][37], bA[2][37]; '
         'bool wasNeg[2]; float zc[2]; float roller[2], gt[2];',
  pre='''
    const float dr = drive + 0.618033988749894f;
    float g[10];
    g[0] = sqrtf(presence * 2.0f); g[2] = sqrtf(high * 2.0f); g[4] = sqrtf(mid * 2.0f);
    g[6] = sqrtf(low * 2.0f); g[8] = sqrtf(sub * 2.0f);
    g[1] = (g[0] + g[2]) * 0.5f; g[3] = (g[2] + g[4]) * 0.5f; g[5] = (g[4] + g[6]) * 0.5f;
    g[7] = (g[6] + g[8]) * 0.5f; g[9] = g[8];
    int poles = (int)(dr * 10.0f); if (poles > 16) poles = 16;
    const float hF = powf(h_speaker, overallscale);
    const float lF = powf(l_speaker, overallscale + 3.0f);
    const float onth = ((gate * gate * gate) / 3.0f) + 0.00018f, offth = onth * 1.1f;
    const float release = 0.028331119964586f, absmax = 220.9f;
    const int nL = (int)ceilf(3.0f + (lF * 32.0f)), nH = (int)ceilf(3.0f + (hF * 32.0f));
    const float lDiv = 1.0f / (3.0f + (lF * 32.0f));
    for (int c = 0; c < 2; c++) for (int n = 0; n < 37; n++) {   // the speaker filters fade into denormals in silence
      if (fabsf(z.hP[c][n]) < 1e-30f) z.hP[c][n] = 0.0f; if (fabsf(z.hA[c][n]) < 1e-30f) z.hA[c][n] = 0.0f;
      if (fabsf(z.bP[c][n]) < 1e-30f) z.bP[c][n] = 0.0f; if (fabsf(z.bA[c][n]) < 1e-30f) z.bA[c][n] = 0.0f;
    }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      if (v > 0.0f) { if (z.wasNeg[c]) z.zc[c] = (float)(int)(absmax * 0.3f); z.wasNeg[c] = false; }
      else { z.zc[c] += 1.0f; z.wasNeg[c] = true; }
      if (z.zc[c] > absmax) z.zc[c] = (float)(int)absmax;
      float& ro = z.roller[c];
      if (z.gt[c] == 0.0f) {
        if (fabsf(v) > onth) { if (ro == 0.0f) ro = z.zc[c]; else ro -= release; }
        else ro -= release;
      } else {
        if (fabsf(v) > offth) { if (ro < z.zc[c]) ro = z.zc[c]; else ro -= release; }
        else ro -= release;
      }
      if (ro < 0.0f) ro = 0.0f;
      for (int x = 0; x < poles; x++) {
        float fr = 0.9f / overallscale;
        float band = v; v = 0.0f;
        float* S = z.angS[c][x]; float* A = z.angA[c][x];
        for (int y = 0; y < 9; y++) {
          A[y] = (A[y] * (1.0f - fr)) + ((band - S[y]) * fr);
          const float q = (S[y] + (A[y] * fr)) * (1.0f - fr);
          const float temp = band;
          band = q + (band * fr);
          S[y] = q + (band * fr);
          v += (temp - band) * g[y];
          fr *= 0.618033988749894f;
        }
        v += band * g[9];
        v *= dr;
        float k = v * (fabsf(v) * 0.654f) * (fabsf(v) * 0.654f);
        if (k > 1.0f) k = 1.0f; if (k < -1.0f) k = -1.0f;
        v -= k;
      }
      if (ro < 1.0f) {
        z.gt[c] = ro;
        const float br = 1.0f - cosf(fabsf(v));
        v = v > 0.0f ? (v * z.gt[c]) + (br * (1.0f - z.gt[c])) : (v * z.gt[c]) - (br * (1.0f - z.gt[c]));
        if (z.gt[c] == 0.0f) v = 0.0f;
      } else z.gt[c] = 1.0f;
      float lo = v;
      for (int n = 0; n < nL; n++) {
        z.bA[c][n] = (z.bA[c][n] * (1.0f - lF)) + ((lo - z.bP[c][n]) * lF);
        const float q = (z.bP[c][n] + (z.bA[c][n] * lF)) * (1.0f - lF);
        lo = q + (lo * lF);
        z.bP[c][n] = q + (lo * lF);
        v -= lo * lDiv;
      }
      for (int n = 0; n < nH; n++) {
        z.hA[c][n] = (z.hA[c][n] * (1.0f - hF)) + ((v - z.hP[c][n]) * hF);
        const float q = (z.hP[c][n] + (z.hA[c][n] * hF)) * (1.0f - hF);
        v = q + (v * hF);
        z.hP[c][n] = q + (v * hF);
      }
      io[c] = v * output;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='DeRez5', prefix='awdrz5', mesures='§426',
  doc='DeRez5: a sample-rate crusher that follows the waveform — the hold lasts as long as the signal keeps its\n'
      ' * direction (Trim), linear or square steps; Bright and Bassis are Bezier-undersampled lowpass and low cut,\n'
      ' * placed before and after the crush.',
  params=[('derez','Derez',0,1,1,0.01), ('trim','Trim',0,1,1,0.01), ('square','Carré',0,1,0,0.01),
          ('bright','Brillance',0,1,1,0.01), ('bassis','Bassis',0,1,0,0.01), ('output','Sortie',0,1,1,0.01)],
  fields='float hm[2][2][4], hc[2], lm[2][2][4], lc[2]; float pc[2], pa[2], pb[2], sd[2]; float last[2], dir[2]; bool up[2], init;',
  helpers='''
static inline float drz5Bez(float (*m)[4], float& cyc, float* io, float step, float trim, float gainIn) {
  cyc += step;
  for (int c = 0; c < 2; c++) m[c][0] += io[c] * gainIn * step;
  if (cyc > trim) {
    for (int c = 0; c < 2; c++) { m[c][3] = m[c][2]; m[c][2] = m[c][1]; m[c][1] = m[c][0] * (0.5f - (step * 0.082f)); m[c][0] = 0.0f; }
    cyc = 0.0f;
  }
  return cyc;
}''',
  pre='''
    const float applyDerez = 1.0f - powf(derez, 2.0f + overallscale);
    const float trimDerez = (1.0f - trim) * 16.0f * overallscale;
    const float sq = 1.0f - (square * square * square);
    float brightBez = (1.0f - (bright * bright)) * 4.0f * overallscale;
    int stepped = 999999;
    if (brightBez > 1.0f) { stepped = (int)brightBez; brightBez = 0.99999999f / stepped; } else brightBez = 1.1f;
    const float brightTrim = 1.0f - (brightBez * ((float)stepped / (stepped + 1.0f)));
    const float b2 = bassis * bassis;
    float bassisBez = (b2 * b2 * 0.25f) / overallscale;
    stepped = 999999; if (bassisBez > 0.000001f) stepped = (int)(1.0f / bassisBez);
    if (bassisBez > 0.0f) bassisBez = 0.99999999f / stepped;
    const float bassisTrim = 1.0f - (bassisBez * ((float)stepped / (stepped + 1.0f)));
    if (!z.init) { z.sd[0] = z.sd[1] = 1.0f; z.dir[0] = z.dir[1] = 1.0f; z.init = true; }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      if ((io[c] > z.last[c]) == z.up[c]) z.dir[c] += applyDerez + trimDerez;
      else z.dir[c] = trimDerez + 1.0f;
      z.up[c] = io[c] > z.last[c]; z.last[c] = io[c];
    }
    for (int st = 0; st < 2; st++) {
      if (brightBez < 1.0f) {
        const float X = drz5Bez(z.hm[st], z.hc[st], io, brightBez, brightTrim, st == 0 ? 0.5f : 1.0f);
        for (int c = 0; c < 2; c++) {
          const float* m = z.hm[st][c];
          io[c] = (m[2] + (m[3] * (1.0f - X) * (1.0f - X)) + (m[2] * 2.0f * (1.0f - X) * X) + (m[1] * X * X)) / brightTrim;
        }
      }
      if (bassisBez > 0.0f) {
        const float X = drz5Bez(z.lm[st], z.lc[st], io, bassisBez, bassisTrim, 1.0f);
        for (int c = 0; c < 2; c++) {
          const float* m = z.lm[st][c];
          io[c] -= (m[2] + (m[3] * (1.0f - X) * (1.0f - X))) * 0.5f;
          io[c] -= ((m[2] * 2.0f * (1.0f - X) * X) + (m[1] * X * X)) * 0.5f;
          io[c] /= bassisTrim;
        }
      }
      if (st == 0 && applyDerez + trimDerez > 0.0f) {
        for (int c = 0; c < 2; c++) {
          z.pc[c] += z.sd[c];
          if (z.pc[c] > 0.9999999f) {
            z.pa[c] = z.pb[c]; z.pb[c] = io[c]; z.pc[c] = 0.0f;
            int stp = 999999;
            if (applyDerez < 0.999999f) stp = (int)(1.0f / (1.0f - applyDerez));
            if (stp > z.dir[c]) stp = (int)z.dir[c];
            if (stp < 1) stp = 1;
            z.sd[c] = 0.99999999f / stp;
          }
          io[c] = z.sd[c] > 0.0f ? z.pa[c] + ((z.pb[c] - z.pa[c]) * (z.pc[c] * sq)) : 0.0f;
        }
      }
    }
    l = io[0] * output; r = io[1] * output;'''),
]
