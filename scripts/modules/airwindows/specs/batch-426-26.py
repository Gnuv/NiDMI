AIR = '''
static inline float airBright(float v, float& prev, float& even, float& odd, bool flip) {
  float af = prev - v;
  if (flip) { even += af; odd -= af; af = even; } else { odd += af; even -= af; af = odd; }
  odd = (odd - ((odd - even) / 256.0f)) / 1.0001f;
  even = (even - ((even - odd) / 256.0f)) / 1.0001f;
  prev = v;
  return af;
}
static inline float tapRead(const float* p, int k, float fl) {
  return (p[k] * (1.0f - fl)) + p[k + 1] + (p[k + 2] * fl) - (((p[k] - p[k + 1]) - (p[k + 1] - p[k + 2])) / 50.0f);
}'''
MODULES = [
dict(upstream='Ensemble', prefix='awens', mesures='§426',
  doc='Ensemble: up to 48 voices of a chorus, each a tap swept by its own slow sine (spread over half a turn, each a little\n'
      ' * slower), « Plénitude » the speed and depth; an « air » brightener before. Its delay line is 2 048 samples (the\n'
      ' * original kept 32 767; the deepest tap reaches ~950 at 44.1 kHz).',
  params=[('voices','Voix',2,48,25,1), ('fullness','Plénitude',0,1,0,0.01), ('brighten','Éclat',0,1,1,0.01),
          ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float d[2][4100]; float sw[49]; int gc; float ap[2], ae[2], ao[2]; bool flip, init;',
  pre='''
    float spd = powf(0.4f + (fullness / 12.0f), 10.0f) * overallscale;
    const float depth = 0.002f / spd;
    int taps = (int)lrintf(voices); if (taps < 2) taps = 2; if (taps > 48) taps = 48;
    const float hapi = 3.14159265f / taps, tupi = 6.2831853f;
    float st[49], so[49], sp[49];
    for (int c = 1; c <= taps; c++) { st[c] = depth * c; so[c] = hapi * (c - 1); sp[c] = spd / (1.0f + ((float)c / taps)); }
    if (!z.init) { for (int c = 0; c < 49; c++) z.sw[c] = 1.5707963f; z.flip = true; z.init = true; }
    const float norm = 1.0f / (4.0f * sqrtf((float)taps));''',
  body='''
    float io[2] = {l, r}, tmp[2];
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      float af = z.ap[c] - v;
      if (z.flip) { z.ae[c] += af; z.ao[c] -= af; af = z.ae[c]; }
      else { z.ao[c] += af; z.ae[c] -= af; af = z.ao[c]; }
      z.ao[c] = (z.ao[c] - ((z.ao[c] - z.ae[c]) / 256.0f)) / 1.0001f;
      z.ae[c] = (z.ae[c] - ((z.ae[c] - z.ao[c]) / 256.0f)) / 1.0001f;
      z.ap[c] = v;
      io[c] = v + (af * brighten);
    }
    z.flip = !z.flip;
    if (z.gc < 1 || z.gc > 2048) z.gc = 2048;
    for (int c = 0; c < 2; c++) { z.d[c][z.gc + 2048] = z.d[c][z.gc] = io[c]; tmp[c] = io[c]; }
    for (int e = 1; e <= taps; e++) {
      float off = st[e] + (depth * sinf(z.sw[e] + so[e]));
      if (off > 2045.0f) off = 2045.0f; if (off < 0.0f) off = 0.0f;
      const float fl = off - floorf(off);
      const int k = z.gc + (int)floorf(off);
      for (int c = 0; c < 2; c++) {
        const float* p = z.d[c];
        tmp[c] += (p[k] * (1.0f - fl)) + p[k + 1] + (p[k + 2] * fl);
        tmp[c] -= ((p[k] - p[k + 1]) - (p[k + 1] - p[k + 2])) / 50.0f;
      }
      z.sw[e] += sp[e]; if (z.sw[e] > tupi) z.sw[e] -= tupi;
    }
    z.gc--;
    l = dry_wet != 1.0f ? (tmp[0] * norm * dry_wet) + (l * (1.0f - dry_wet)) : tmp[0] * norm;
    r = dry_wet != 1.0f ? (tmp[1] * norm * dry_wet) + (r * (1.0f - dry_wet)) : tmp[1] * norm;'''),
dict(upstream='StereoChorus', prefix='awstc', mesures='§426',
  doc='StereoChorus: one swept tap per side, the two sweeps out of phase (π/2.7 and π), an « air » brightener before;\n'
      ' * above 88.2 kHz it runs undersampled and interpolates back, as the original. Its delay line is 4 096 samples of\n'
      ' * float (the original: 32 760 of 24-bit integers; the deepest tap reaches ~2 950).',
  params=[('speed','Vitesse',0,1,0,0.01), ('depth','Profondeur',0,1,0,0.01)],
  helpers=AIR,
  fields='float d[2][8200]; float sw[2]; int gc, cyc; float ap[2], ae[2], ao[2]; float ref[2][5]; bool flip, init;',
  pre='''
    int cycEnd = (int)floorf(overallscale); if (cycEnd < 1) cycEnd = 1; if (cycEnd > 4) cycEnd = 4;
    if (z.cyc > cycEnd - 1) z.cyc = cycEnd - 1;
    const float spd = powf(0.32f + (speed / 6.0f), 10.0f);
    const float dep = (depth / 60.0f) / spd;
    if (!z.init) { z.sw[0] = 3.14159265f / 2.7f; z.sw[1] = 3.14159265f; z.init = true; }''',
  body='''
    z.cyc++;
    if (z.cyc == cycEnd) {
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) io[c] += airBright(io[c], z.ap[c], z.ae[c], z.ao[c], z.flip);
      z.flip = !z.flip;
      if (z.gc < 1 || z.gc > 4096) z.gc = 4096;
      for (int c = 0; c < 2; c++) {
        z.d[c][z.gc + 4096] = z.d[c][z.gc] = io[c];
        float off = dep + (dep * sinf(z.sw[c])); if (off > 4093.0f) off = 4093.0f;
        io[c] = tapRead(z.d[c], z.gc + (int)floorf(off), off - floorf(off)) * 0.5f;
        z.sw[c] += spd; if (z.sw[c] > 6.2831853f) z.sw[c] -= 6.2831853f;
      }
      z.gc--;
      for (int c = 0; c < 2; c++) {
        float* f = z.ref[c]; const float v = io[c];
        if (cycEnd == 4) { f[0] = f[4]; f[2] = (f[0] + v) / 2.0f; f[1] = (f[0] + f[2]) / 2.0f; f[3] = (f[2] + v) / 2.0f; f[4] = v; }
        if (cycEnd == 3) { f[0] = f[3]; f[2] = (f[0] + f[0] + v) / 3.0f; f[1] = (f[0] + v + v) / 3.0f; f[3] = v; }
        if (cycEnd == 2) { f[0] = f[2]; f[1] = (f[0] + v) / 2.0f; f[2] = v; }
        if (cycEnd == 1) f[0] = v;
      }
      z.cyc = 0;
    }
    l = z.ref[0][z.cyc]; r = z.ref[1][z.cyc];'''),
dict(upstream='ChorusEnsemble', prefix='awche', mesures='§426',
  doc='ChorusEnsemble: four taps at one, two, three and four times « Plage », swept by one sine at four phases, an « air »\n'
      ' * brightener before; « Mélange » also sets how much the taps sweep. 128 KB of PSRAM.',
  params=[('speed','Vitesse',0,1,0.5,0.01), ('range','Plage',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,0.8,0.01)],
  helpers=AIR,
  fields='float d[2][16386]; float sw; int gc; float ap[2], ae[2], ao[2]; bool flip, init;',
  pre='''
    const float spd = powf(speed, 3.0f) * 0.001f * overallscale;
    const int lim = (int)(16386 * 0.499f);
    const float rg = powf(range, 3.0f) * lim * 0.12f;
    const float mod = rg * dry_wet;
    if (!z.init) { z.sw = 1.5707963f; z.flip = true; z.init = true; }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) io[c] += airBright(io[c], z.ap[c], z.ae[c], z.ao[c], z.flip) * dry_wet;
    z.flip = !z.flip;
    if (z.gc < 1 || z.gc > lim) z.gc = lim;
    for (int c = 0; c < 2; c++) z.d[c][z.gc + lim] = z.d[c][z.gc] = io[c];
    z.gc--;
    float acc[2] = {0.0f, 0.0f};
    for (int k = 0; k < 4; k++) {
      float off = (rg * (k + 1)) + (mod * sinf(z.sw + (float)k)); if (off < 0.0f) off = 0.0f;
      const int at = z.gc + (int)floorf(off); const float fl = off - floorf(off);
      for (int c = 0; c < 2; c++) acc[c] += tapRead(z.d[c], at, fl);
    }
    z.sw += spd; if (z.sw > 6.2831853f) z.sw -= 6.2831853f;
    for (int c = 0; c < 2; c++) { acc[c] *= 0.125f; }
    l = dry_wet != 1.0f ? (acc[0] * dry_wet) + (l * (1.0f - dry_wet)) : acc[0];
    r = dry_wet != 1.0f ? (acc[1] * dry_wet) + (r * (1.0f - dry_wet)) : acc[1];'''),
]
