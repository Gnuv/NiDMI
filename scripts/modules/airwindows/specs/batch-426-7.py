MODULES = [
dict(upstream='Baxandall2', prefix='awbax2', mesures='§426',
  doc='Baxandall2: a Baxandall tone control of interleaved biquads — the treble above a lowpass that rises\n * with its gain, the bass under one that falls with it, ±24 dB each.',
  params=[('treble','Aigus',0,1,0.5,0.01), ('bass','Graves',0,1,0.5,0.01)],
  fields='float tr[2][2][9], ba[2][2][9]; bool flip; float tG, bG, tF, bF;',
  notes='Its gains glide over each block and its frequencies by a factor of 1.1 at most per block: jumped, the\n * interleaved biquads overshot to +44 dB.',
  helpers='''
static inline void lpCoef(float* b, float f, float q) {
  const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
  b[2] = K * K * norm; b[3] = 2.0f * b[2]; b[4] = b[2]; b[5] = 2.0f * (K * K - 1.0f) * norm; b[6] = (1.0f - K / q + K * K) * norm;
}
static inline float tdf2(float x, float* b) {
  const float y = (x * b[2]) + b[7];
  b[7] = (x * b[3]) - (y * b[5]) + b[8];
  b[8] = (x * b[4]) - (y * b[6]);
  return y;
}''',
  pre='''
    const float tGt = powf(10.0f, ((treble * 48.0f) - 24.0f) / 20.0f);
    float tF = (4410.0f * tGt) / s->rate; if (tF > 0.45f) tF = 0.45f;
    const float bGt = powf(10.0f, ((bass * 48.0f) - 24.0f) / 20.0f);
    float bF = (8820.0f * powf(10.0f, -((bass * 48.0f) - 24.0f) / 20.0f)) / s->rate; if (bF > 0.45f) bF = 0.45f;
    if (z.tF > 0.0f) {
      tF = tF > z.tF * 1.1f ? z.tF * 1.1f : (tF < z.tF / 1.1f ? z.tF / 1.1f : tF);
      bF = bF > z.bF * 1.1f ? z.bF * 1.1f : (bF < z.bF / 1.1f ? z.bF / 1.1f : bF);
    } else { z.tG = tGt; z.bG = bGt; }
    z.tF = tF; z.bF = bF;
    const float tG0 = z.tG, bG0 = z.bG; z.tG = tGt; z.bG = bGt;
    int n = 0;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 2; k++) { lpCoef(z.tr[c][k], tF, 0.4f); lpCoef(z.ba[c][k], bF, 0.2f); }''',
  body='''
    const float g = (float)(++n) / frames;
    const float tG = tG0 + (tGt - tG0) * g, bG = bG0 + (bGt - bG0) * g;
    float io[2] = {l, r};
    const int k = z.flip ? 0 : 1;
    for (int c = 0; c < 2; c++) {
      const float x = io[c];
      const float t = x - tdf2(x, z.tr[c][k]);
      const float b = tdf2(x, z.ba[c][k]);
      io[c] = (b * bG) + (t * tG);
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
]
BEZ = '''
static inline float bezC(const float* p, float c) {   // p: A, B, C
  const float cb = (p[2] * (1.0f - c)) + (p[1] * c), ba = (p[1] * (1.0f - c)) + (p[0] * c);
  return (p[1] + (cb * (1.0f - c)) + (ba * c)) * 0.5f;
}
static inline float fmx(float a, float b) { return a > b ? a : b; }
static inline float fmn(float a, float b) { return a < b ? a : b; }'''
MODULES += [
dict(upstream='Dynamics2', prefix='awdyn2', mesures='§426',
  doc='Dynamics2: a compressor whose fast and slow envelopes are undersampled Bezier curves, faded into one\n * another, and a gate that opens on peaks.',
  params=[('thresh','Seuil',0,1,1,0.01), ('attack','Attaque',0,1,0.5,0.01), ('release','Relâche',0,1,0.5,0.01), ('gate','Porte',0,1,0,0.01)],
  helpers=BEZ,
  fields='float fA[2][3], fS[2][3], sF[2], sS[2]; float cycF, cycS, maxF, bGate;',
  clear='z.cycF = z.cycS = 1.0f; z.bGate = 2.0f;',
  pre='''
    const float th = powf(1.0f - thresh, 6.0f) * 8.0f;
    float rez = powf(1.0f - attack, 8.0f) / overallscale;
    float slo = powf(1.0f - release, 12.0f) / overallscale;
    slo = fmn(fmx(slo - (rez * 0.5f), 0.00001f), 1.0f);
    rez = fmn(fmx(rez, 0.0001f), 1.0f);
    const float gt = powf(powf(gate, 4.0f), sqrtf(th + 1.0f));''',
  body='''
    float io[2] = {l, r};
    if (fmx(fabsf(l), fabsf(r)) > gt + (slo * z.bGate)) z.bGate = ((z.bGate * overallscale * 3.0f) + 3.0f) * (0.25f / overallscale);
    else z.bGate = fmx(0.0f, z.bGate - (slo * slo));
    if (th > 0.0f) { io[0] *= (th * 0.5f) + 1.0f; io[1] *= (th * 0.5f) + 1.0f; }
    z.cycF += rez;
    for (int c = 0; c < 2; c++) z.sF[c] += fabsf(io[c]) * rez;
    z.maxF = fmx(z.maxF, fmx(fabsf(io[0]), fabsf(io[1])));
    if (z.cycF > 1.0f) {
      z.cycF -= 1.0f;
      for (int c = 0; c < 2; c++) {
        if (z.maxF < gt) z.sF[c] = z.maxF / gt;
        if (z.sF[c] < gt) z.sF[c] = 0.0f;
        z.fA[c][2] = z.fA[c][1]; z.fA[c][1] = z.fA[c][0]; z.fA[c][0] = z.sF[c]; z.sF[c] = 0.0f;
      }
      z.maxF = 0.0f;
    }
    z.cycS += slo;
    for (int c = 0; c < 2; c++) z.sS[c] += fabsf(io[c]) * slo;
    if (z.cycS > 1.0f) {
      z.cycS -= 1.0f;
      for (int c = 0; c < 2; c++) {
        if (z.sS[c] < gt) z.sS[c] = 0.0f;
        z.fS[c][2] = z.fS[c][1]; z.fS[c][1] = z.fS[c][0]; z.fS[c][0] = z.sS[c]; z.sS[c] = 0.0f;
      }
    }
    for (int c = 0; c < 2; c++) {
      const float F = bezC(z.fA[c], z.cycF), S = bezC(z.fS[c], z.cycS);
      float mx = fmx(S, F); if (mx > 0.0f) mx = 1.0f / mx;
      const float fade = ((S * -mx) + (F * mx) + 1.0f) * 0.5f;
      if (th > 0.0f) io[c] *= 1.0f - fmn(((S * (1.0f - fade)) + (F * fade)) * th, 1.0f);
    }
    if (z.bGate < 1.0f && gt > 0.0f) { io[0] *= z.bGate; io[1] *= z.bGate; }
    l = io[0]; r = io[1];'''),
dict(upstream='HighImpact', prefix='awhimp', mesures='§426',
  doc='HighImpact: the Density sine saturation pushed, a sustain of its inverse, and a slew clamp that\n * tames the edges it makes.',
  params=[('impact','Impact',0,1,0,0.01), ('level','Niveau',0,1,0,0.01), ('dry_wet','Mélange',0,1,0,0.01)],
  fields='float last[2];',
  pre='''
    const float dens = impact * 5.0f; float frac = dens / 5.0f; while (frac > 1.0f) frac -= 1.0f;
    const float sus = 1.0f - (1.0f / (1.0f + (dens * impact)));
    const float thr = 1.25f - (dens / 5.0f);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c]; float x = d;
      for (float count = dens; count > 1.0f; count -= 1.0f) {
        float b = fabsf(x) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f;
        b = sinf(b); x = x > 0.0f ? b : -b;
      }
      float b = fabsf(x) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f;
      b = dens > 0.0f ? sinf(b) : 1.0f - cosf(b);
      x = x > 0.0f ? (x * (1.0f - frac)) + (b * frac) : (x * (1.0f - frac)) - (b * frac);
      b = fabsf(x) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f;
      b = 1.0f - cosf(b);
      x = x > 0.0f ? (x * (1.0f - sus)) + (b * sus) : (x * (1.0f - sus)) - (b * sus);
      const float cl = x - z.last[c];
      if (cl > thr) x = z.last[c] + thr;
      if (-cl > thr) x = z.last[c] - thr;
      z.last[c] = x;
      if (level < 1.0f) x *= level;
      if (dry_wet < 1.0f) x = (d * (1.0f - dry_wet)) + (x * dry_wet);
      io[c] = x;
    }
    l = io[0]; r = io[1];'''),
]
