WET = ('dry_wet','Mélange',0,1,1,0.01)
MODULES = [
dict(upstream='ResEQ2', prefix='awreq2', mesures='§426',
  doc='ResEQ2: a mid boost made by a short FIR of up to 64 resonant taps, swept in frequency, its boost\n * deepening the resonance.',
  params=[('m_sweep','Balayage',0,1,0.5,0.01), ('m_boost','Accent',0,1,0,0.01)],
  notes='Heavy: up to 64 taps per sample and side (× the rate over 44.1 kHz).',
  fields='float mpk[2][2005]; float f[66]; float pf, pa; int mpc;',
  clear='z.pf = z.pa = -1.0f; z.mpc = 1;',
  pre='''
    int ce = (int)floorf(overallscale); if (ce < 1) ce = 1; if (ce > 4) ce = 4;
    const float fq = powf(m_sweep + 0.15f, 3.0f), am = m_boost * m_boost;
    const int mx = (int)(am * 63.0f) + 1;
    if (fq != z.pf || am != z.pa) {
      for (int x = 0; x < mx; x++) {
        const float env = sinf(((float)(mx - x) / (float)mx) * 1.570796327f);
        z.f[x] = ((float)x * fq < 0.785398163f) ? sinf(((float)x * fq) * 4.0f) * fq * env : cosf((float)x * fq) * fq * env;
      }
      z.pf = fq; z.pa = am;
    }
    const float wgt = ce == 1 ? 1.0f : (ce == 2 ? 0.5f : (ce == 3 ? 0.333f : 0.25f));''',
  body='''
    z.mpc++; if (z.mpc < 1 || z.mpc > 2001) z.mpc = 1;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* m = z.mpk[c]; m[z.mpc] = io[c];
      float acc = 0.0f;
      for (int x = 0; x < mx; x++) {
        int y = x * ce;
        for (int j = 0; j < ce; j++, y--) { const int i = z.mpc - y; acc += m[i + (i < 1 ? 2001 : 0)] * z.f[x] * wgt; }
      }
      io[c] = (acc * am) + ((1.5f - am > 1.0f) ? io[c] : io[c] * (1.5f - am));
    }
    l = io[0]; r = io[1];'''),
dict(upstream='RingModulator', prefix='awring', mesures='§426',
  doc='RingModulator: each side shaped by its own sine, the way LRConvolve2 shapes one side by the other —\n * two frequencies, a « Soar » that lifts the quiet, a mix.',
  params=[('freq_l','Fréquence G',0,1,0.5,0.01), ('freq_r','Fréquence D',0,1,0.5,0.01), ('soar','Envol',0,1,0,0.01), ('dry_wet','Mélange',0,1,0,0.01)],
  fields='float pos[2], incA[2], incB[2];',
  helpers='''
static inline float ringOne(float x, float sn, float soar) {
  float snM = fabsf(sn) + (soar * soar), inM = fabsf(x);
  if (inM < snM) { inM = fabsf(sn); snM = fabsf(x) + (soar * soar); }
  const float v = sqrtf(inM / snM) * snM;
  float o = 0.0f;
  if ((x > 0.0f && sn > 0.0f) || (x < 0.0f && sn < 0.0f)) { o = v - soar; if (o < 0.0f) o = 0.0f; }
  if ((x < 0.0f && sn > 0.0f) || (x > 0.0f && sn < 0.0f)) { o = -v + soar; if (o > 0.0f) o = 0.0f; }
  return o;
}''',
  pre='''
    z.incA[0] = z.incB[0]; z.incB[0] = powf(freq_l, 5.0f) / overallscale;
    z.incA[1] = z.incB[1]; z.incB[1] = powf(freq_r, 5.0f) / overallscale;
    const float sr = 0.3f - (soar * 0.3f), wet = dry_wet * dry_wet;
    int n = frames;''',
  body='''
    const float t = (float)n-- / frames;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      z.pos[c] += (z.incA[c] * t) + (z.incB[c] * (1.0f - t));
      if (z.pos[c] > 6.283185307f) z.pos[c] -= 6.283185307f;
      const float o = ringOne(io[c], sinf(z.pos[c]), sr);
      io[c] = wet != 1.0f ? (o * wet) + (io[c] * (1.0f - wet)) : o;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Vibrato', prefix='awvib', mesures='§426',
  doc='Vibrato: a vibrato whose sweep is itself frequency-modulated (through zero), an « air » treble\n * restored before it, Inv/Wet after.',
  params=[('speed','Vitesse',0,1,0.3,0.01), ('depth','Profondeur',0,1,0,0.01), ('fm_speed','Vitesse FM',0,1,0.4,0.01),
          ('fm_depth','Profondeur FM',0,1,0,0.01), ('inv_wet','Inv/Mélange',0,1,1,0.01)],
  fields='float buf[2][16386]; float sweep, sweepB; int gcount; float aPrev[2], aEven[2], aOdd[2]; bool flip;',
  clear='z.sweep = z.sweepB = 1.570796327f;',
  pre='''
    const float sp = powf(0.1f + speed, 6.0f), dp = (depth * depth * depth / sqrtf(sp)) * 4.0f;
    const float spB = powf(0.1f + fm_speed, 6.0f), dpB = fm_depth * fm_depth * fm_depth / sqrtf(spB);
    const float wet = (inv_wet * 2.0f) - 1.0f;''',
  body='''
    float io[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float f = z.aPrev[c] - io[c];
      if (z.flip) { z.aEven[c] += f; z.aOdd[c] -= f; f = z.aEven[c]; } else { z.aOdd[c] += f; z.aEven[c] -= f; f = z.aOdd[c]; }
      z.aOdd[c] = (z.aOdd[c] - ((z.aOdd[c] - z.aEven[c]) / 256.0f)) / 1.0001f;
      z.aEven[c] = (z.aEven[c] - ((z.aEven[c] - z.aOdd[c]) / 256.0f)) / 1.0001f;
      z.aPrev[c] = io[c];
      io[c] += f;
    }
    z.flip = !z.flip;
    if (z.gcount < 1 || z.gcount > 8192) z.gcount = 8192;
    const float off = dp + (dp * sinf(z.sweep));
    const int cnt = z.gcount + (int)floorf(off); const float fr = off - floorf(off);
    for (int c = 0; c < 2; c++) {
      float* p = z.buf[c];
      p[z.gcount + 8192] = p[z.gcount] = io[c];
      float x = p[cnt] * (1.0f - fr) + p[cnt + 1] + p[cnt + 2] * fr;
      x -= ((p[cnt] - p[cnt + 1]) - (p[cnt + 1] - p[cnt + 2])) / 50.0f;
      x *= 0.5f;
      io[c] = wet != 1.0f ? (x * wet) + (d[c] * (1.0f - fabsf(wet))) : x;
    }
    z.sweep += sp + (spB * sinf(z.sweepB) * dpB);
    z.sweepB += spB;
    if (z.sweep > 6.283185307f) z.sweep -= 6.283185307f;
    if (z.sweep < 0.0f) z.sweep += 6.283185307f;
    if (z.sweepB > 6.283185307f) z.sweepB -= 6.283185307f;
    z.gcount--;
    l = io[0]; r = io[1];'''),
dict(upstream='DubPlate', prefix='awdubp', mesures='§426',
  doc='DubPlate: what cutting a dub plate does — the side bass taken away, the mid deep bass softened,\n * two slew clamps softening the highs.',
  params=[WET], notes='Upstream has no control: « Mélange » is added (a module needs one).',
  fields='float iA, iB, iC, iD; bool flip; float sA[2], sB[2];',
  clear='z.flip = true;',
  pre='''
    const float rs = 0.1f / overallscale, iSide = 0.287496f * rs, iMid = 0.20123f * rs;
    const float thA = 0.15f / overallscale, thB = 0.127f / overallscale;''',
  body='''
    const float d0 = l, d1 = r;
    float mid = l + r, side = l - r;
    float t = side, corr;
    if (z.flip) { z.iA = (z.iA * (1.0f - iSide)) + (t * iSide); t -= z.iA; corr = z.iA; }
    else { z.iB = (z.iB * (1.0f - iSide)) + (t * iSide); t -= z.iB; corr = z.iB; }
    z.iC = (z.iC * (1.0f - iSide)) + (t * iSide); corr += z.iC * 0.162f;
    side -= sinf(corr);
    z.flip = !z.flip;
    z.iD = (z.iD * (1.0f - iMid)) + (mid * iMid);
    mid -= sinf(z.iD);
    float io[2] = {(mid + side) / 2.0f, (mid - side) / 2.0f};
    for (int c = 0; c < 2; c++) {
      float x = io[c], tmp = x;
      float s = thA * cosf(z.sA[c] * z.sA[c]);
      if (x - z.sA[c] > s) tmp = z.sA[c] + s;
      if (-(x - z.sA[c]) > s) tmp = z.sA[c] - s;
      z.sA[c] = tmp > 1.0f ? 1.0f : (tmp < -1.0f ? -1.0f : tmp);
      x = (x * 0.5f) + (z.sA[c] * 0.5f);
      s = thB * cosf(z.sB[c] * z.sB[c]);
      if (x - z.sB[c] > s) tmp = z.sB[c] + s;
      if (-(x - z.sB[c]) > s) tmp = z.sB[c] - s;
      z.sB[c] = tmp > 1.0f ? 1.0f : (tmp < -1.0f ? -1.0f : tmp);
      io[c] = (x * 0.414f) + (z.sB[c] * 0.586f);
    }
    l = (d0 * (1.0f - dry_wet)) + (io[0] * dry_wet); r = (d1 * (1.0f - dry_wet)) + (io[1] * dry_wet);'''),
]
