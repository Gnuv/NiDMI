DESK = '''
// TubeDesk / TransDesk, one channel: a slow envelope (a running mean of |x| over the window) thins or thickens a
// sine shaper, a slew clip rebuilds the signal through a leaky integrator, then a sine soft clip at « gain ».
static inline float deskChan(float v, float* d, int gc, int half, int win, float intensity, float& ctl, float& last,
                             float& lastOut, float& lastSlew, float slewgain, float prevslew, float balA, float balB, float gain) {
  const float dry = v;
  d[gc + half] = d[gc] = fabsf(v) * intensity;
  ctl += d[gc] / win; ctl -= d[gc + win] / win; ctl -= 0.000001f;
  float clamp = 1.0f;
  if (ctl < 0.0f) ctl = 0.0f;
  if (ctl > 1.0f) { clamp -= ctl - 1.0f; ctl = 1.0f; }
  if (clamp < 0.5f) clamp = 0.5f;
  const float thick = ((1.0f - ctl) * 2.0f) - 1.0f, o = fabsf(thick);
  float br = fabsf(v); if (br > 1.57079633f) br = 1.57079633f;
  br = thick > 0.0f ? sinf(br) : 1.0f - cosf(br);
  v = v > 0.0f ? (v * (1.0f - o)) + (br * o) : (v * (1.0f - o)) - (br * o);
  v *= clamp;
  float slew = v - last; last = v;
  br = fabsf(slew * slewgain); br = br > 1.57079633f ? 1.0f : sinf(br);
  slew = slew > 0.0f ? br / slewgain : -(br / slewgain);
  v = (lastOut * balA) + (last * balB) + slew;
  lastOut = v;
  float comb = fabsf(dry * last); if (comb > 1.0f) comb = 1.0f;
  v -= lastSlew * comb * prevslew;
  lastSlew = slew;
  v *= gain;
  br = fabsf(v); br = br > 1.57079633f ? 1.0f : sinf(br);
  v = v > 0.0f ? br : -br;
  return v / gain;
}'''
def desk(up, prefix, what, intensity, depth, maxoff, half, gain, slewgain, prevslew):
  return dict(upstream=up, prefix=prefix, mesures='§426',
    doc='%s: the %s of a desk — a level-dependent sine shaper (an envelope over %d samples at 44.1 kHz), a slew clip and a\n'
        ' * soft clip. No control upstream: a Mélange added.' % (up, what, depth),
    params=[('dry_wet','Mélange',0,1,1,0.01)], helpers=DESK,
    fields='float d[2][%d]; int gc; float ctl[2], last[2], lastOut[2], lastSlew[2];' % (2 * half + 2),
    pre='''
    int win = (int)(%r * overallscale); if (win < 1) win = 1; if (win > %d) win = %d;
    const float slewgain = %r * overallscale, prevslew = %r * overallscale;
    const float balB = 0.0001f / overallscale, balA = 1.0f - balB;''' % (float(depth), maxoff, maxoff, slewgain, prevslew),
    body='''
    if (z.gc < 0 || z.gc > %d) z.gc = %d;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float v = deskChan(io[c], z.d[c], z.gc, %d, win, %r, z.ctl[c], z.last[c], z.lastOut[c], z.lastSlew[c],
                               slewgain, prevslew, balA, balB, %r);
      io[c] = dry_wet != 1.0f ? (v * dry_wet) + (io[c] * (1.0f - dry_wet)) : v;
    }
    z.gc--;
    l = io[0]; r = io[1];''' % (half, half, half, intensity, gain))
CAPH = '''
static inline float capStage(float v, float* hp, float* lp, int k, float hA, float ihA, float lA, float ilA) {
  hp[k] = (hp[k] * ihA) + (v * hA); v -= hp[k];
  lp[k] = (lp[k] * ilA) + (v * lA); return lp[k];
}'''
MODULES = [
dict(upstream='ButterComp', prefix='awbtc', mesures='§426',
  doc='ButterComp: a bipolar, interleaved soft compressor — the positive and negative halves each with their own slow gain,\n'
      ' * following how far the signal swings from each rail; « Compression » the input gain (up to 14 dB) and the speed.',
  params=[('compress','Compression',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float cAp[2], cAn[2], tp[2], tn[2]; bool init;',
  pre='''
    const float ing = powf(10.0f, (compress * 14.0f) / 20.0f);
    const float outg = ((ing - 1.0f) / 1.5f) + 1.0f;
    const float rem = (0.012f * (compress / 135.0f)) / overallscale, div = 1.0f - rem;
    if (!z.init) { for (int c = 0; c < 2; c++) { z.cAp[c] = z.cAn[c] = z.tp[c] = z.tn[c] = 1.0f; } z.init = true; }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c];
      float v = d * ing;
      float ip = v + 1.0f, op = ip / 2.0f; if (op > 1.0f) op = 1.0f;
      ip *= ip; z.tp[c] = (z.tp[c] * div) + (ip * rem);
      const float cp = 1.0f / (z.tp[c] * z.tp[c]);
      float in_ = -v + 1.0f, on = in_ / 2.0f; if (on > 1.0f) on = 1.0f;
      in_ *= in_; z.tn[c] = (z.tn[c] * div) + (in_ * rem);
      const float cn = 1.0f / (z.tn[c] * z.tn[c]);
      if (v > 0.0f) z.cAp[c] = (z.cAp[c] * div) + (cp * rem);
      else z.cAn[c] = (z.cAn[c] * div) + (cn * rem);
      v *= (z.cAp[c] * op) + (z.cAn[c] * on);
      v /= outg;
      io[c] = dry_wet != 1.0f ? (v * dry_wet) + (d * (1.0f - dry_wet)) : v;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Capacitor', prefix='awcap', mesures='§426',
  doc='Capacitor: a one-pole highpass and lowpass, three of each in series, the second and third of six filters taking turns\n'
      ' * (a pattern of six samples: the « capacitors »); the controls chase their settings.',
  params=[('lowpass','Passe-bas',0,1,1,0.01), ('highpass','Passe-haut',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers=CAPH,
  fields='float hp[2][6], lp[2][6]; float lA, hA, wA, lastL, lastH, lastW; int cnt; bool init;',
  pre='''
    const float lC = lowpass * lowpass, hC = highpass * highpass, wC = dry_wet;
    if (!z.init) { z.lA = 1.0f; z.hA = 0.0f; z.wA = 1.0f; z.lastL = z.lastH = z.lastW = 1000.0f; z.init = true; }
    const float lS = 300.0f / (fabsf(z.lastL - lC) + 1.0f), hS = 300.0f / (fabsf(z.lastH - hC) + 1.0f), wS = 300.0f / (fabsf(z.lastW - wC) + 1.0f);
    z.lastL = lC; z.lastH = hC; z.lastW = wC;
    static constexpr int PAT[6][2] = {{1, 3}, {2, 4}, {1, 5}, {2, 3}, {1, 4}, {2, 5}};''',
  body='''
    z.lA = ((z.lA * lS) + lC) / (lS + 1.0f); const float ilA = 1.0f - z.lA;
    z.hA = ((z.hA * hS) + hC) / (hS + 1.0f); const float ihA = 1.0f - z.hA;
    z.wA = ((z.wA * wS) + wC) / (wS + 1.0f); const float dry = 1.0f - z.wA;
    z.cnt++; if (z.cnt > 5) z.cnt = 0;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      v = capStage(v, z.hp[c], z.lp[c], 0, z.hA, ihA, z.lA, ilA);
      v = capStage(v, z.hp[c], z.lp[c], PAT[z.cnt][0], z.hA, ihA, z.lA, ilA);
      v = capStage(v, z.hp[c], z.lp[c], PAT[z.cnt][1], z.hA, ihA, z.lA, ilA);
      io[c] = (io[c] * dry) + (v * z.wA);
    }
    l = io[0]; r = io[1];'''),
desk('TubeDesk', 'awtbd', 'tube colour', 0.4384938, 549, 2440, 2450, 0.5, 0.128, 0.105),
desk('TransDesk', 'awtrd', 'transistor colour', 0.02198359, 3, 8, 9, 0.130, 0.197, 0.255),
dict(upstream='DeEss', prefix='awdes', mesures='§426',
  doc='DeEss: a de-esser that hears sibilance as the second difference of the signal — the faster the change of slope, the\n'
      ' * more it splits the highs off (a level-dependent one-pole, « Fréquence ») and turns them down, by up to « Max DS »;\n'
      ' * two interleaved paths, as the original. Its tiny noise source (a denormal guard) is left out.',
  params=[('intensity','Intensité',0,1,0,0.01), ('max_ds','Max DS',-48,0,-24,0.1), ('freq','Fréquence',0,1,0.5,0.01)],
  fields='float s1[2], s2[2], s3[2]; float iA[2], iB[2], rA[2], rB[2]; bool flip, init;',
  pre='''
    const float inten = powf(intensity, 5.0f) * (8192.0f / overallscale);
    const float maxd = 1.0f / powf(10.0f, max_ds / 20.0f);
    const float iirAmt = (freq * freq) / overallscale;
    if (!z.init) { for (int c = 0; c < 2; c++) z.rA[c] = z.rB[c] = 1.0f; z.init = true; }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      z.s3[c] = z.s2[c]; z.s2[c] = z.s1[c]; z.s1[c] = v;
      const float m1 = (z.s1[c] - z.s2[c]) * ((z.s1[c] - z.s2[c]) / 1.3f);
      const float m2 = (z.s2[c] - z.s3[c]) * ((z.s1[c] - z.s2[c]) / 1.3f);
      float sense = fabsf((m1 - m2) * ((m1 - m2) / 1.3f));
      const float atk = 7.0f + (sense * 1024.0f);
      sense = 1.0f + (inten * inten * sense);
      if (sense > inten) sense = inten;
      const float rec = 1.0f + (0.01f / (sense > 1.0e-9f ? sense : 1.0e-9f));
      const float off = 1.0f - fabsf(v);
      float& iir = z.flip ? z.iA[c] : z.iB[c];
      float& ratio = z.flip ? z.rA[c] : z.rB[c];
      iir = (iir * (1.0f - (off * iirAmt))) + (v * (off * iirAmt));
      if (ratio < sense) ratio = ((ratio * atk) + sense) / (atk + 1.0f);
      else ratio = 1.0f + ((ratio - 1.0f) / rec);
      if (ratio > maxd) ratio = maxd;
      io[c] = iir + ((v - iir) / ratio);
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
]
