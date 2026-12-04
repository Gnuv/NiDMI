KAL = '''
// k: prevSamp1, prevSlew1, accSlew1, prevSamp2, prevSlew2, accSlew2, prevSamp3, prevSlew3, accSlew3, gain, out
static inline float kalman(float* k, float x, float kal) {
  const float dryKal = x * (1.0f - kal) * 0.777f;
  x = dryKal * (1.0f - kal);
  k[7] += k[6] - k[3]; k[7] *= 0.5f;
  k[4] += k[3] - k[0]; k[4] *= 0.5f;
  k[1] += k[0] - x;    k[1] *= 0.5f;
  k[5] += k[7] - k[4]; k[5] *= 0.5f;
  k[2] += k[4] - k[1]; k[2] *= 0.5f;
  k[8] += k[5] - k[2]; k[8] *= 0.5f;
  k[10] += k[0] + k[4] + k[8]; k[10] *= 0.5f;
  k[9] += fabsf(dryKal - k[10]) * kal * 8.0f; k[9] *= 0.5f;
  if (k[9] > kal * 0.5f) k[9] = kal * 0.5f;
  k[10] += dryKal * (1.0f - (0.68f + kal * 0.157f));
  k[6] = k[3]; k[3] = k[0];
  k[0] = k[9] * k[10] + (1.0f - k[9]) * dryKal;
  if (k[0] > 1.0f) k[0] = 1.0f; if (k[0] < -1.0f) k[0] = -1.0f;
  return k[10];
}'''
MODULES = [
dict(upstream='StoneFireComp', prefix='awsfc', mesures='§424',
  doc='a two-band compressor split by a Kalman filter: « stone » the lows, « fire » the rest, each\n * with its threshold, attack, release and gain, the two sides linked.',
  params=[('f_thresh','Seuil Feu',0,1,1,0.01),('f_attack','Attaque Feu',0,1,0.5,0.01),('f_release','Relâchement Feu',0,1,0.5,0.01),('fire','Feu',0,1,0.5,0.01),
          ('s_thresh','Seuil Pierre',0,1,1,0.01),('s_attack','Attaque Pierre',0,1,0.5,0.01),('s_release','Relâchement Pierre',0,1,0.5,0.01),('stone','Pierre',0,1,0.5,0.01),
          ('range','Partage',0,1,0.5,0.01),('ratio','Ratio',0,1,1,0.01)],
  helpers=KAL,
  fields='float kal[2][11], fireComp[2], stoneComp[2];',
  clear='z.fireComp[0] = z.fireComp[1] = z.stoneComp[0] = z.stoneComp[1] = 1.0f;',
  pre='''
    const float compFThresh = f_thresh * f_thresh * f_thresh * f_thresh;
    const float compFAttack = 1.0f / ((f_attack * f_attack * f_attack * 5000.0f + 500.0f) * overallscale);
    const float compFRelease = 1.0f / ((powf(f_release, 5.0f) * 50000.0f + 500.0f) * overallscale);
    float fireGain = fire * 2.0f; fireGain = fireGain * fireGain * fireGain;
    const float firePad = fireGain > 1.0f ? 1.0f : fireGain;
    const float compSThresh = s_thresh * s_thresh * s_thresh * s_thresh;
    const float compSAttack = 1.0f / ((s_attack * s_attack * s_attack * 5000.0f + 500.0f) * overallscale);
    const float compSRelease = 1.0f / ((powf(s_release, 5.0f) * 50000.0f + 500.0f) * overallscale);
    float stoneGain = stone * 2.0f; stoneGain = stoneGain * stoneGain * stoneGain;
    const float stonePad = stoneGain > 1.0f ? 1.0f : stoneGain;
    const float kalman1 = 1.0f - range * range / overallscale;
    const float compRatio = 1.0f - (1.0f - ratio) * (1.0f - ratio);''',
  body='''
    float st[2], fi[2]; const float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      st[c] = kalman(z.kal[c], x[c], kalman1) * 0.777f;
      fi[c] = x[c] - st[c];
      if (fabsf(fi[c]) > compFThresh) { z.fireComp[c] -= z.fireComp[c] * compFAttack; z.fireComp[c] += compFThresh / fabsf(fi[c]) * compFAttack; }
      else z.fireComp[c] = z.fireComp[c] * (1.0f - compFRelease) + compFRelease;
    }
    if (z.fireComp[0] > z.fireComp[1]) z.fireComp[0] -= z.fireComp[0] * compFAttack;
    if (z.fireComp[1] > z.fireComp[0]) z.fireComp[1] -= z.fireComp[1] * compFAttack;
    for (int c = 0; c < 2; c++) {
      z.fireComp[c] = z.fireComp[c] > 1.0f ? 1.0f : (z.fireComp[c] < 0.0f ? 0.0f : z.fireComp[c]);
      fi[c] *= (1.0f - compRatio) * firePad + z.fireComp[c] * compRatio * fireGain;
      if (fabsf(st[c]) > compSThresh) { z.stoneComp[c] -= z.stoneComp[c] * compSAttack; z.stoneComp[c] += compSThresh / fabsf(st[c]) * compSAttack; }
      else z.stoneComp[c] = z.stoneComp[c] * (1.0f - compSRelease) + compSRelease;
    }
    if (z.stoneComp[0] > z.stoneComp[1]) z.stoneComp[0] -= z.stoneComp[0] * compSAttack;
    if (z.stoneComp[1] > z.stoneComp[0]) z.stoneComp[1] -= z.stoneComp[1] * compSAttack;
    for (int c = 0; c < 2; c++) {
      z.stoneComp[c] = z.stoneComp[c] > 1.0f ? 1.0f : (z.stoneComp[c] < 0.0f ? 0.0f : z.stoneComp[c]);
      st[c] *= (1.0f - compRatio) * stonePad + z.stoneComp[c] * compRatio * stoneGain;
    }
    l = st[0] + fi[0]; r = st[1] + fi[1];'''),
dict(upstream='Distance3', prefix='awds3', mesures='§424',
  doc='sound heard from far away: three stages of air absorption (a slew-dependent lowpass), each\n * followed by Discontinuity’s loud-air distortion — miles, and the dB full scale stands for.',
  params=[('distance','Distance',0,1,0.5,0.01),('top_db','Niveau de référence',70,140,105,0.5,{'unit':'dB'}),('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its level says dB directly (upstream: 0-1, ×70 + 70); its delay lines are rescaled when it changes (Discontinuity, §424). Like upstream, its first stage never updates its last sample.',
  fields='float lastclamp[2][3], clampv[2][3], prev[2][3], last[2][3], buf[2][3][95], pos[2][3]; int at[2][3]; float lastTop;',
  clear='for (int c = 0; c < 2; c++) for (int k = 0; k < 3; k++) z.at[c][k] = 1;',
  pre='''
    const int N = 90;
    const float softslew = (distance * 100.0f + 0.5f) * overallscale;
    const float outslew = softslew * (1.0f - distance * 0.333f);
    const float topdB = 0.000000075f * powf(10.0f, top_db / 20.0f) * overallscale;
    if (z.lastTop != topdB) {
      if (z.lastTop > 0.0f) {
        const float k = topdB / z.lastTop;
        for (int c = 0; c < 2; c++) for (int j = 0; j < 3; j++) for (int i = 0; i < N; i++) {
          float v = z.buf[c][j][i] * k; z.buf[c][j][i] = v < -0.222f ? -0.222f : (v > 0.222f ? 0.222f : v);
        }
      }
      z.lastTop = topdB;
    }''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = x[c];
      for (int k = 0; k < 3; k++) {
        v *= softslew;
        z.lastclamp[c][k] = z.clampv[c][k]; z.clampv[c][k] = v - z.last[c][k];
        const float post = fabsf(z.clampv[c][k] - z.lastclamp[c][k]) + softslew / 2.0f;
        if (k > 0) z.last[c][k] = v;
        v /= k == 2 ? softslew : outslew;
        v += z.prev[c][k] * post;
        v /= post + 1.0f;
        z.prev[c][k] = v;
        v *= topdB;
        v = v < -0.222f ? -0.222f : (v > 0.222f ? 0.222f : v);
        float* b = z.buf[c][k]; int& at = z.at[c][k]; float& p = z.pos[c][k];
        b[at] = v; p *= 0.5f; p += fabsf((v * ((v * 0.25f) - 0.5f)) * 0.5f);
        int dly = (int)floorf(p * (float)N);
        const float fr = p * (float)N - (float)dly;
        int i0 = at - dly; if (i0 < 0) i0 += N;
        int i1 = at - dly - 1; if (i1 < 0) i1 += N;
        v = b[i0] * (1.0f - fr) + b[i1] * fr;
        at++; if (at < 0 || at >= N) at = 0;
        v /= topdB;
      }
      if (dry_wet < 1.0f) v = d[c] * (1.0f - dry_wet) + v * dry_wet;
      x[c] = v;
    }
    l = x[0]; r = x[1];'''),
]
