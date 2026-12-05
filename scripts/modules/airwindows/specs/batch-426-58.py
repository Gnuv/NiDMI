SIZES = [426, 264, 163, 101, 2916, 1804, 1115, 689, 20000, 12361, 7640, 4722]   # I J K L, A B C D, E F G H
OFFS = [sum(SIZES[:i]) for i in range(12)]
TOTAL = sum(SIZES)
MODULES = [
dict(upstream='Chamber', prefix='awcham', mesures='§426',
  doc='Chamber: a reverb chamber — three stages of four Householder-mixed delay lines in golden-ratio lengths, the\n'
      ' * last feeding the first through a smoothing of its own, run at 44.1 kHz and interpolated back up, then averaged;\n'
      ' * a highpass and a lowpass before, a lowpass after. Wetness adds the reverb over the dry (both full at 0.5).',
  params=[('bigness','Taille',0,1,0.35,0.01), ('longness','Durée',0,1,0.35,0.01), ('liteness','Légèreté',0,1,0.35,0.01),
          ('darkness','Obscurité',0,1,0.35,0.01), ('wetness','Mélange',0,1,0.35,0.01)],
  notes='About 417 KB of delay lines.',
  fields='float a[2][%d]; int cnt[12]; float fb[2][4], prev[2][4]; float iA[2], iB[2], iC[2]; float ref[2][9]; '
         'int cycle; bool init;' % TOTAL,
  pre='''
    static const int OFF[12] = {%s};
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    const float size = (bigness * bigness * 0.9f) + 0.1f;
    const float il = 1.0f - longness, il2 = il * il;
    const float regen = (1.0f - (il2 * il2 * il2)) * 0.123f;
    const float highpass = (liteness * liteness) / sqrtf(overallscale);
    const float lowpass = (1.0f - (darkness * darkness)) / sqrtf(overallscale);
    const float interpolate = size * 0.381966011250105f;
    float wet = wetness * 2.0f, dry = 2.0f - wet;
    if (wet > 1.0f) wet = 1.0f; if (dry > 1.0f) dry = 1.0f;
    int dl[12];
    dl[8] = (int)(19900.0f * size);
    static const int CH[11] = {9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3};
    int prevd = dl[8];
    for (int k = 0; k < 11; k++) { dl[CH[k]] = (int)(prevd * 0.6180339887498948f); prevd = dl[CH[k]]; }
    if (!z.init) { for (int k = 0; k < 12; k++) z.cnt[k] = 1; z.init = true; }''' % ', '.join(map(str, OFFS)),
  body='''
    float io[2] = {l, r};
    float x[2];
    for (int c = 0; c < 2; c++) {
      z.iC[c] = (z.iC[c] * (1.0f - highpass)) + (io[c] * highpass);
      const float v = io[c] - z.iC[c];
      z.iA[c] = (z.iA[c] * (1.0f - lowpass)) + (v * lowpass);
      x[c] = z.iA[c];
    }
    z.cycle++;
    if (z.cycle == cycleEnd) {
      float o[2][4];
      for (int c = 0; c < 2; c++)
        for (int k = 0; k < 4; k++) {
          z.fb[c][k] = (z.fb[c][k] * (1.0f - interpolate)) + (z.prev[c][k] * interpolate);
          z.prev[c][k] = z.fb[c][k];
          z.a[c][OFF[k] + z.cnt[k]] = x[c] + (z.fb[c][k] * regen);
        }
      for (int st = 0; st < 3; st++) {
        const int b = st * 4;
        for (int k = 0; k < 4; k++) { z.cnt[b + k]++; if (z.cnt[b + k] < 0 || z.cnt[b + k] > dl[b + k]) z.cnt[b + k] = 0; }
        for (int c = 0; c < 2; c++) {
          for (int k = 0; k < 4; k++) o[c][k] = z.a[c][OFF[b + k] + z.cnt[b + k]];
          const float sum = o[c][0] + o[c][1] + o[c][2] + o[c][3];
          for (int k = 0; k < 4; k++) {
            const float h = o[c][k] - (sum - o[c][k]);
            if (st < 2) z.a[c][OFF[b + 4 + k] + z.cnt[b + 4 + k]] = h; else z.fb[c][k] = h;
          }
        }
      }
      for (int c = 0; c < 2; c++) {
        const float v = (o[c][0] + o[c][1] + o[c][2] + o[c][3]) / 8.0f;
        float* f = z.ref[c];
        if (cycleEnd == 4) { f[0] = f[4]; f[2] = (f[0] + v) / 2.0f; f[1] = (f[0] + f[2]) / 2.0f; f[3] = (f[2] + v) / 2.0f; f[4] = v; }
        if (cycleEnd == 3) { f[0] = f[3]; f[2] = (f[0] + f[0] + v) / 3.0f; f[1] = (f[0] + v + v) / 3.0f; f[3] = v; }
        if (cycleEnd == 2) { f[0] = f[2]; f[1] = (f[0] + v) / 2.0f; f[2] = v; }
        if (cycleEnd == 1) f[0] = v;
      }
      z.cycle = 0;
    }
    for (int c = 0; c < 2; c++) {
      float* f = z.ref[c];
      float v = f[z.cycle];
      if (cycleEnd >= 4) { f[8] = v; v = (v + f[7]) * 0.5f; f[7] = f[8]; }
      if (cycleEnd >= 3) { f[8] = v; v = (v + f[6]) * 0.5f; f[6] = f[8]; }
      if (cycleEnd >= 2) { f[8] = v; v = (v + f[5]) * 0.5f; f[5] = f[8]; }
      z.iB[c] = (z.iB[c] * (1.0f - lowpass)) + (v * lowpass);
      io[c] = (z.iB[c] * wet) + (io[c] * dry);
    }
    l = io[0]; r = io[1];'''),
]
