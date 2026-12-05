# Galactic: lines I J K L (stage 1), A B C D (stage 2), E F G H (stage 3); sizes per side
SIZES = [6480, 3660, 1720, 680, 9700, 6000, 2320, 940, 15220, 8460, 4540, 3200]
BASES = [3407, 1823, 859, 331, 4801, 2909, 1153, 461, 7607, 4217, 2269, 1597]
OFFS = [sum(SIZES[:i]) for i in range(12)]
TOTAL = sum(SIZES)
MODULES = [
dict(upstream='Galactic', prefix='awgal', mesures='§426',
  doc='Galactic: a huge, dark stereo reverb — a slow chorus of drifting delay first, then three stages of four\n'
      ' * Householder-mixed delay lines (the last stage feeding the first, crossed between sides), run at 44.1 kHz\n'
      ' * and interpolated back up, lowpassed before and after.',
  params=[('replace','Remplacement',0,1,0.5,0.01), ('bright','Brillance',0,1,0.5,0.01), ('detune','Désaccord',0,1,0.5,0.01),
          ('bigness','Taille',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='About 520 KB of delay lines. Its chorus drift rate is a xorshift (upstream: the dither state).',
  fields='float a[2][%d]; float m[2][260]; int cnt[12]; int cm; float fb[2][4]; float iA[2], iB[2]; '
         'float ref[2][5]; int cycle; float vib, oldfpd; uint32_t seed; bool init;' % TOTAL,
  pre='''
    static const int OFF[12] = {%s};
    static const float BASE[12] = {%s};
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    const float regen = 0.0625f + ((1.0f - replace) * 0.0625f);
    const float attenuate = (1.0f - (regen / 0.125f)) * 1.333f;
    const float lpb = 1.00001f - (1.0f - bright);
    const float lowpass = (lpb * lpb) / sqrtf(overallscale);
    const float drift = detune * detune * detune * 0.001f;
    const float size = (bigness * 1.77f) + 0.1f;
    const float iw = 1.0f - dry_wet;
    const float wet = 1.0f - (iw * iw * iw);
    int dl[12];
    for (int k = 0; k < 12; k++) dl[k] = (int)(BASE[k] * size);
    const int delayM = 256;
    if (!z.init) {
      for (int k = 0; k < 12; k++) z.cnt[k] = 1;
      z.cm = 1; z.vib = 3.0f; z.oldfpd = 429496.7295f; z.seed = 0x9E3779B9u; z.init = true;
    }''' % (', '.join(map(str, OFFS)), ', '.join(map(str, BASES))),
  body='''
    const float dryl = l, dryr = r;
    z.vib += z.oldfpd * drift;
    if (z.vib > 6.283185307f) {
      z.vib = 0.0f;
      z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
      z.oldfpd = 0.4294967295f + ((float)z.seed * 0.0000000000618f);
    }
    z.m[0][z.cm] = l * attenuate; z.m[1][z.cm] = r * attenuate;
    z.cm++; if (z.cm < 0 || z.cm > delayM) z.cm = 0;
    float in2[2];
    for (int c = 0; c < 2; c++) {
      const float off = (sinf(z.vib + (c ? 1.5707963268f : 0.0f)) + 1.0f) * 127.0f;
      const int w = z.cm + (int)off;
      const float fr = off - floorf(off);
      const float* mm = z.m[c];
      float v = mm[w - (w > delayM ? delayM + 1 : 0)] * (1.0f - fr);
      v += mm[w + 1 - (w + 1 > delayM ? delayM + 1 : 0)] * fr;
      z.iA[c] = (z.iA[c] * (1.0f - lowpass)) + (v * lowpass);
      in2[c] = z.iA[c];
    }
    z.cycle++;
    if (z.cycle == cycleEnd) {
      float o[2][4];
      for (int c = 0; c < 2; c++)
        for (int k = 0; k < 4; k++) z.a[c][OFF[k] + z.cnt[k]] = in2[c] + (z.fb[1 - c][k] * regen);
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
    float outv[2];
    for (int c = 0; c < 2; c++) {
      z.iB[c] = (z.iB[c] * (1.0f - lowpass)) + (z.ref[c][z.cycle] * lowpass);
      outv[c] = z.iB[c];
    }
    if (wet < 1.0f) { outv[0] = (outv[0] * wet) + (dryl * (1.0f - wet)); outv[1] = (outv[1] * wet) + (dryr * (1.0f - wet)); }
    l = outv[0]; r = outv[1];'''),
]
