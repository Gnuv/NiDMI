import os, sys
_g = {}
exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-11.py')).read(), _g)
PRIMES = _g['PRIMES']
BEZ = '''
// DeRez4's Bezier stage: an accumulator sampled every 1/derez samples, three of its points drawn as a Bezier curve.
// st: cycle, A[2], B[2], C[2], D[2]. Returns the curve of each side through cL/cR.
static inline void bezStage(float* st, float derez, float trim, float inScale, float l, float r, float& cL, float& cR) {
  st[0] += derez;
  st[1] += l * inScale * derez; st[2] += r * inScale * derez;
  if (st[0] > trim) {
    for (int c = 0; c < 2; c++) {
      st[7 + c] = st[5 + c]; st[5 + c] = st[3 + c]; st[3 + c] = st[1 + c] * (0.5f - (derez * 0.082f)); st[1 + c] = 0.0f;
    }
    st[0] = 0.0f;
  }
  const float X = st[0], Y = 1.0f - X;
  cL = st[5] + (st[7] * Y * Y) + (st[5] * 2.0f * Y * X) + (st[3] * X * X);
  cR = st[6] + (st[8] * Y * Y) + (st[6] * 2.0f * Y * X) + (st[4] * X * X);
}'''
MODULES = [
dict(upstream='Compresaturator', prefix='awcsat', mesures='§426',
  doc='Compresaturator: a sine saturator whose overspill (what the clip cut off) feeds a running sum over a window\n'
      ' * that wanders at random up to « Expansion » samples (shrinking fast on hard clips); that sum turns the drive\n'
      ' * down — saturation becoming compression.',
  params=[('drive','Drive',0,1,0.5,0.01), ('clamp','Serrage',0,1,0.5,0.01), ('expand','Expansion',0,1,0.5,0.01),
          ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Each side keeps its own overspill (upstream one variable served both, the right one winning); its random window '
        'walk is a xorshift (upstream: the dither state). 88 KB of state, in PSRAM.',
  fields='float d[2][10992]; float pad[2], over[2]; int lastW[2]; int dCount; uint32_t seed[2]; bool init;',
  pre='''
    const float inputgain = powf(10.0f, ((drive * 24.0f) - 12.0f) / 20.0f);
    float satComp = clamp * 2.0f;
    int widest = (int)(expand * expand * expand * 5000.0f); if (widest < 50) widest = 50;
    satComp += ((float)widest / 3000.0f) * satComp;
    if (!z.init) { z.lastW[0] = z.lastW[1] = 500; z.seed[0] = 0x9E3779B9u; z.seed[1] = 0x7F4A7C15u; z.init = true; }''',
  body='''
    if (z.dCount < 1 || z.dCount > 5000) z.dCount = 5000;
    float io[2] = {l, r};
    int target[2];
    for (int c = 0; c < 2; c++) {
      float v = io[c], temp = v;
      float vs = 1.0f + ((z.pad[c] / (float)z.lastW[c]) * satComp); if (vs < 1.0f) vs = 1.0f;
      const float tg = inputgain / vs;
      v *= tg; if (tg < 1.0f) temp *= tg;
      float br = fabsf(v);
      target[c] = widest;
      if (br < 0.01f) z.pad[c] *= 0.9999f;
      if (br > 1.57079633f) { br = 1.57079633f; target[c] = 8; }
      br = sinf(br);
      if (v > 0.0f) { z.over[c] = temp - br; v = br; }
      else if (v < 0.0f) { z.over[c] = -temp - br; v = -br; }
      io[c] = v;
    }
    for (int c = 0; c < 2; c++) z.d[c][z.dCount + 5000] = z.d[c][z.dCount] = z.over[c] * satComp;
    z.dCount--;
    for (int c = 0; c < 2; c++) {
      z.pad[c] += z.d[c][z.dCount];
      uint32_t x = z.seed[c]; x ^= x << 13; x ^= x >> 17; x ^= x << 5; z.seed[c] = x;
      const float randy = (float)x / 4294967295.0f;
      if ((float)target[c] * randy > (float)z.lastW[c]) z.lastW[c] += 1;
      else {
        z.pad[c] -= z.d[c][z.dCount + z.lastW[c]];
        if (target[c] < z.lastW[c]) {
          z.lastW[c] -= 1; if (z.lastW[c] < 2) z.lastW[c] = 2;
          z.pad[c] -= z.d[c][z.dCount + z.lastW[c]];
        }
      }
      if (z.lastW[c] > 5000) z.lastW[c] = 5000;
      if (z.pad[c] < 0.0f) z.pad[c] = 0.0f;
    }
    const float d0 = l, d1 = r;
    l = io[0]; r = io[1];
    if (output < 1.0f) { l *= output; r *= output; }
    if (dry_wet < 1.0f) { l = (l * dry_wet) + (d0 * (1.0f - dry_wet)); r = (r * dry_wet) + (d1 * (1.0f - dry_wet)); }'''),
dict(upstream='DeRez4', prefix='awdrz4', mesures='§426',
  doc='DeRez4: a sample-rate reducer by linear interpolation between held points, framed by Bezier-curve filters —\n'
      ' * « Brillance » a lowpass drawn through the curve, « Basses » a curve taken out (the lows thinned), both twice.',
  params=[('downrez','Réduction',0,1,0.618,0.01), ('bright','Brillance',0,1,0.618,0.01), ('bassis','Basses',0,1,0.382,0.01),
          ('output','Sortie',0,1,1,0.01)],
  helpers=BEZ,
  fields='float hm[2][9], lm[2][9]; float pCycle, pA[2], pB[2];',
  pre='''
    float Sderez = powf(downrez, 2.0f + overallscale);
    int stepped = 999999; if (Sderez > 0.000001f) stepped = (int)(1.0f / Sderez);
    if (Sderez > 0.0f) Sderez = 0.99999999f / (float)stepped;
    const float Strim = 1.0f - (Sderez * ((float)stepped / ((float)stepped + 1.0f)));
    float brightD = (1.0f - (bright * bright)) * 4.0f * overallscale;
    stepped = 999999;
    if (brightD > 1.0f) { stepped = (int)brightD; brightD = 0.99999999f / (float)stepped; } else brightD = 1.1f;
    const float brightTrim = 1.0f - (brightD * ((float)stepped / ((float)stepped + 1.0f)));
    const float b4 = bassis * bassis * bassis * bassis;
    float bassD = (b4 * 0.25f) / overallscale;
    stepped = 999999; if (bassD > 0.000001f) stepped = (int)(1.0f / bassD);
    if (bassD > 0.0f) bassD = 0.99999999f / (float)stepped;
    const float bassTrim = 1.0f - (bassD * ((float)stepped / ((float)stepped + 1.0f)));''',
  body='''
    float cL, cR;
    for (int k = 0; k < 2; k++) {
      if (k == 1 && Sderez < 1.0f) {
        z.pCycle += Sderez;
        if (z.pCycle > 0.9999999f) { z.pA[0] = z.pB[0]; z.pB[0] = l; z.pA[1] = z.pB[1]; z.pB[1] = r; z.pCycle = 0.0f; }
        const float X = z.pCycle * Strim;
        if (Sderez > 0.0f) { l = (z.pA[0] + ((z.pB[0] - z.pA[0]) * X)) / Strim; r = (z.pA[1] + ((z.pB[1] - z.pA[1]) * X)) / Strim; }
      }
      if (brightD < 1.0f) {
        bezStage(z.hm[k], brightD, brightTrim, k == 0 ? 0.5f : 1.0f, l, r, cL, cR);
        l = cL / brightTrim; r = cR / brightTrim;
      }
      if (bassD > 0.0f) {
        bezStage(z.lm[k], bassD, bassTrim, 1.0f, l, r, cL, cR);
        l = (l - (cL * 0.5f)) / bassTrim; r = (r - (cR * 0.5f)) / bassTrim;
      }
    }
    if (output < 1.0f) { l *= output; r *= output; }'''),
dict(upstream='BrightAmbience3', prefix='awbam3', mesures='§426',
  doc='BrightAmbience3: BrightAmbience2\'s prime-spaced taps (a window of them by start and length), the sum fed back\n'
      ' * crosswise through a resonant bandpass and a sine; undersampled above 88 kHz, as upstream.',
  params=[('start','Début',0,1,1,0.01), ('length','Longueur',0,1,0,0.01), ('feedback','Réinjection',0,1,0,0.01),
          ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Heavy: up to 488 taps per sample and side. 256 KB of state, in PSRAM.',
  helpers=PRIMES,
  fields='float pL[32768], pR[32768]; float fig[2][2]; float fbA, fbB; float ref[2][9]; int gcount, cycle;',
  pre='''
    int cycleEnd = (int)floorf(overallscale); if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    int st = (int)(start * 400.0f) + 88;
    const int len = (int)(length * length * 487.0f) + 1;
    if (st + len > 488) st = 488 - len;
    const float fbAmt = feedback * 0.25f;
    const float f0 = 1000.0f / s->rate;
    const float rq = powf((float)len * 0.037f * fbAmt, 2.0f) + 0.01f;
    const float K = tanf(3.14159265f * f0);
    const float norm = 1.0f / (1.0f + K / rq + K * K);
    const float b0 = K / rq * norm, b2 = -b0, a1 = 2.0f * (K * K - 1.0f) * norm, a2 = (1.0f - K / rq + K * K) * norm;
    const float icl = 1.0f / powf((float)len, 1.0f / 3.0f);''',
  body='''
    const float d0 = l, d1 = r;
    z.cycle++;
    if (z.cycle >= cycleEnd) {
      if (z.gcount < 0 || z.gcount > 32767) z.gcount = 32767;
      const int c = z.gcount;
      z.pL[c] = l + z.fbB; z.pR[c] = r + z.fbA;
      float tL = 0.0f, tR = 0.0f;
      for (int o = st; o < st + len; o++) {
        const int a = c + kPrimeL[o], b = c + kPrimeR[o];
        tL += z.pL[a - (a > 32767 ? 32768 : 0)];
        tR += z.pR[b - (b > 32767 ? 32768 : 0)];
      }
      float vL = tL * icl, vR = tR * icl;
      float t = (vL * b0) + z.fig[0][0];
      z.fig[0][0] = -(t * a1) + z.fig[0][1]; z.fig[0][1] = (vL * b2) - (t * a2);
      z.fbA = sinf(t) * fbAmt;
      t = (vR * b0) + z.fig[1][0];
      z.fig[1][0] = -(t * a1) + z.fig[1][1]; z.fig[1][1] = (vR * b2) - (t * a2);
      z.fbB = sinf(t) * fbAmt;
      z.gcount--;
      float vv[2] = {vL, vR};
      for (int s2 = 0; s2 < 2; s2++) {
        float* R = z.ref[s2]; const float v = vv[s2];
        if (cycleEnd == 4) { R[0] = R[4]; R[2] = (R[0] + v) / 2.0f; R[1] = (R[0] + R[2]) / 2.0f; R[3] = (R[2] + v) / 2.0f; R[4] = v; }
        else if (cycleEnd == 3) { R[0] = R[3]; R[2] = (R[0] + R[0] + v) / 3.0f; R[1] = (R[0] + v + v) / 3.0f; R[3] = v; }
        else if (cycleEnd == 2) { R[0] = R[2]; R[1] = (R[0] + v) / 2.0f; R[2] = v; }
        else R[0] = v;
      }
      z.cycle = 0;
    }
    float io[2] = {z.ref[0][z.cycle], z.ref[1][z.cycle]};
    for (int s2 = 0; s2 < 2; s2++) {
      float* R = z.ref[s2]; float v = io[s2];
      if (cycleEnd >= 4) { R[8] = v; v = (v + R[7]) * 0.5f; R[7] = R[8]; }
      if (cycleEnd >= 3) { R[8] = v; v = (v + R[6]) * 0.5f; R[6] = R[8]; }
      if (cycleEnd >= 2) { R[8] = v; v = (v + R[5]) * 0.5f; R[5] = R[8]; }
      io[s2] = v;
    }
    l = io[0]; r = io[1];
    if (dry_wet != 1.0f) { l = (l * dry_wet) + (d0 * (1.0f - dry_wet)); r = (r * dry_wet) + (d1 * (1.0f - dry_wet)); }'''),
]
