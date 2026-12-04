MODULES = [
dict(upstream='ADClip9', prefix='awad9', mesures='§424',
  doc='the ninth ADClip: ClipOnly’s rounded clip under a ceiling, with a boost before it and three\n * modes — boost, matched loudness, or the clipped part only (to hear what it takes).',
  params=[('boost','Gain',0,18,0,0.1,{'unit':'dB'}),('match','Compensation',0,18,0,0.1,{'unit':'dB'}),('noise','Bruit',0,1,0.7,0.01),('ceiling','Plafond',0,1,0.75,0.01),
          ('kind','Mode',0,2,0,1,{'options':['Gain','Compensé','Clip seul']})],
  notes='Its gains say dB directly (upstream: 0-1, ×18). Its noise, upstream drawn from the dither state, is a xorshift of the state.',
  fields='float last[2], lastDry[2]; float inter[2][18]; float slew[2][34]; bool pos[2], neg[2]; uint32_t seed;',
  clear='z.seed = 0x6C8E9CF5u;',
  helpers='''
static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
static inline float side(float x, float& last, float* inter, float* slew, bool& pos, bool& neg, float noise, float level, float ceil, int spacing) {
  if (pos) { if (x < last) last = level * noise + x * (1.0f - noise); else last = ceil; }
  pos = false;
  if (x > level) { pos = true; x = level * noise + last * (1.0f - noise); }
  if (neg) { if (x > last) last = -level * noise + x * (1.0f - noise); else last = -ceil; }
  neg = false;
  if (x < -level) { neg = true; x = -level * noise + last * (1.0f - noise); }
  slew[spacing * 2] = fabsf(last - x);
  for (int k = spacing * 2; k > 0; k--) slew[k - 1] = slew[k];
  inter[spacing] = x; x = last;
  for (int k = spacing; k > 0; k--) inter[k - 1] = inter[k];
  last = inter[0];
  if (pos || neg) { for (int k = spacing; k > 0; k--) last += inter[k]; last /= (float)spacing; }
  float finalSlew = 0.0f;
  for (int k = spacing * 2; k >= 0; k--) if (finalSlew < slew[k]) finalSlew = slew[k];
  const float post = ceil / (1.0f + finalSlew * 1.3986013f);
  if (x > post) x = post; if (x < -post) x = -post;
  return x;
}''',
  pre='''
    int spacing = (int)floorf(overallscale);
    if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    const float inputGain = powf(10.0f, boost / 20.0f), matchGain = powf(10.0f, match / 20.0f);
    const float level = 1.0f - (1.0f - noise) * (1.0f - noise);
    const float ceil = 1.0f - (1.0f - ceiling) * (1.0f - ceiling);
    const int md = (int)lrintf(kind);
    const float g = md == 1 ? matchGain : inputGain;''',
  body='''
    l *= g; r *= g;
    const float overL = z.lastDry[0], overR = z.lastDry[1];
    z.lastDry[0] = l; z.lastDry[1] = r;
    l = side(l, z.last[0], z.inter[0], z.slew[0], z.pos[0], z.neg[0], 1.0f - rnd(z.seed) * (1.0f - level), level, ceil, spacing);
    r = side(r, z.last[1], z.inter[1], z.slew[1], z.pos[1], z.neg[1], 1.0f - rnd(z.seed) * (1.0f - level), level, ceil, spacing);
    if (md == 1) { l /= matchGain; r /= matchGain; }
    else if (md == 2) { l = (l - overL) / inputGain; r = (r - overR) / inputGain; }'''),
dict(upstream='DeHiss', prefix='awdhs', mesures='§424',
  doc='a hiss gate: under the threshold, the sample is replaced by the previous one plus a\n * smoothed slope — the hiss averaged away, the sound left alone above it.',
  params=[('thresh','Seuil',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its last mean carries over from one block to the next (upstream: reset at each block).',
  fields='float stored[2][2], diff[2][6], gate[2], raw[2], meanOut[2];',
  clear='z.gate[0] = z.gate[1] = 1.0f; z.raw[0] = z.raw[1] = 2.0f;',
  pre='''
    const float t2 = thresh * thresh, t4 = t2 * t2; const float threshold = t4 * t4 * thresh;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* st = z.stored[c]; float* df = z.diff[c];
      st[1] = st[0]; st[0] = x[c];
      for (int k = 5; k > 0; k--) df[k] = df[k - 1];
      df[0] = st[0] - st[1];
      float av[5]; av[0] = df[0] + df[1];
      for (int k = 1; k < 5; k++) av[k] = av[k - 1] + df[k + 1];
      for (int k = 0; k < 5; k++) av[k] /= (float)(k + 2);
      float mA = df[0], mB = df[0];
      for (int k = 4; k >= 0; k--) if (fabsf(av[k]) < fabsf(mB)) { mA = mB; mB = av[k]; }
      const float meanLast = z.meanOut[c];
      z.meanOut[c] = (mA + mB) / 2.0f;
      if (z.raw[c] > 0.0f) z.raw[c] -= 0.001f;
      if (fabsf(x[c]) > threshold) { z.gate[c] = 1.0f; z.raw[c] = 2.0f; }
      else { z.gate[c] *= 0.999f; if (threshold > 0.0f) z.gate[c] += fabsf(x[c]) / threshold * 0.001f; }
      if (!(fabsf(z.meanOut[c]) > threshold || fabsf(meanLast) > threshold)) st[0] = st[1] + z.meanOut[c] * z.gate[c];
      if (z.raw[c] < 1.0f) x[c] = x[c] * z.raw[c] + st[0] * (1.0f - z.raw[c]);
      if (dry_wet < 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
    }
    l = x[0]; r = x[1];'''),
dict(upstream='AngleFilter', prefix='awang', mesures='§424',
  doc='a lowpass of up to 32 « angle » stages — each follows both the position and the slope of the\n * wave —, its cutoff bent by the level (hardness), a resonance, then a sine fold.',
  params=[('freq','Fréquence',0,1,0.5,0.01),('hard','Dureté',0,1,0.5,0.01),('reso','Résonance',0,1,0,0.01),('poles','Pôles',0,1,0.5,0.01)],
  notes='Its settings jump at a block’s start (upstream: glided over the block). fmin/fmax written as comparisons.',
  fields='float pos[2][32], ang[2][32];',
  pre='''
    const float primary = powf(freq, overallscale + 2.0f);
    float tertiary = primary + reso; if (tertiary > 1.0f) tertiary = 1.0f;
    const float stages = poles * 32.0f;''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = x[c];
      for (int k = 0; k < stages; k++) {
        float FT = primary + fabsf(v) * (hard - 0.5f); if (FT < 0.0f) FT = 0.0f;
        const float FR = FT * (1.0f - tertiary) + tertiary;
        z.ang[c][k] = z.ang[c][k] * (1.0f - FT) + (v - z.pos[c][k]) * FT;
        v = (z.pos[c][k] + z.ang[c][k] * FT * FR) * (1.0f - FT) + v * FT;
        z.pos[c][k] = (z.pos[c][k] + z.ang[c][k] * FT * FR) * (1.0f - FT) + v * FT;
      }
      x[c] = sinf(v);
    }
    l = x[0]; r = x[1];'''),
dict(upstream='ButterComp2', prefix='awbc2', mesures='§424',
  doc='the « butter » compressor: the positive and negative halves of the wave each squeezed by\n * their own slow gains, two sets interleaved — a soft, even glue.',
  params=[('compress','Compression',0,1,0,0.01),('output','Sortie',0,2,1,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its output says its gain directly, 0 to 2 (upstream: 0-1, ×2). Upstream’s 1e-16 residue against denormals is left out.',
  fields='float ctl[2][4], tpos[2], tneg[2], lastOut[2]; bool flip;',
  clear='for (int c = 0; c < 2; c++) { for (int k = 0; k < 4; k++) z.ctl[c][k] = 1.0f; z.tpos[c] = z.tneg[c] = 1.0f; }',
  pre='''
    const float inputgain = powf(10.0f, compress * 14.0f / 20.0f);
    const float compfactor = 0.012f * (compress / 135.0f);
    const float outputgain = (inputgain - 1.0f) / 1.5f + 1.0f;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    const int a = z.flip ? 0 : 1;   // ctl: A pos, B pos, A neg, B neg
    for (int c = 0; c < 2; c++) {
      float v = x[c] * inputgain;
      float divisor = compfactor / (1.0f + fabsf(z.lastOut[c])) / overallscale;
      const float rem = divisor; divisor = 1.0f - divisor;
      float ip = v + 1.0f; if (ip < 0.0f) ip = 0.0f;
      float op = ip / 2.0f; if (op > 1.0f) op = 1.0f;
      ip *= ip; z.tpos[c] = z.tpos[c] * divisor + ip * rem;
      const float cp = 1.0f / (z.tpos[c] * z.tpos[c]);
      float in = -v + 1.0f; if (in < 0.0f) in = 0.0f;
      float on = in / 2.0f; if (on > 1.0f) on = 1.0f;
      in *= in; z.tneg[c] = z.tneg[c] * divisor + in * rem;
      const float cn = 1.0f / (z.tneg[c] * z.tneg[c]);
      if (v > 0.0f) z.ctl[c][a] = z.ctl[c][a] * divisor + cp * rem;
      else z.ctl[c][2 + a] = z.ctl[c][2 + a] * divisor + cn * rem;
      v *= z.ctl[c][a] * op + z.ctl[c][2 + a] * on;
      v /= outputgain;
      v *= output;
      if (dry_wet < 1.0f) v = v * dry_wet + d[c] * (1.0f - dry_wet);
      z.lastOut[c] = v; x[c] = v;
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];'''),
dict(upstream='ZOutputStage', prefix='awzos', mesures='§424',
  doc='the output stage of the Z filters alone: a DC blocker, a 15.5 kHz lowpass, a fifth-power soft\n * clip, the lowpass again.',
  params=[('input','Entrée',0,1,0.1,0.01),('output','Sortie',0,1,1,0.01)],
  fields='float iir[2], e[2][4], f[2][4];',
  helpers='''
static inline float zosBq(float x, float* s, float a0, float a1, float a2, float b1, float b2) {
  const float y = a0 * x + a1 * s[0] + a2 * s[1] - b1 * s[2] - b2 * s[3];
  s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = y; return y;
}''',
  pre='''
    float inTrim = input * 10.0f; inTrim *= inTrim; inTrim *= inTrim;
    const float iirAmountA = 0.00069f / overallscale;
    float fc = 15500.0f / (float)s->rate; if (fc > 0.49f) fc = 0.49f;
    const float K = tanf(3.14159265f * fc);
    const float norm = 1.0f / (1.0f + K / 0.935f + K * K);
    const float a0 = K * K * norm, a1 = 2.0f * a0, a2 = a0;
    const float b1 = 2.0f * (K * K - 1.0f) * norm, b2 = (1.0f - K / 0.935f + K * K) * norm;''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = x[c] * inTrim;
      z.iir[c] = z.iir[c] * (1.0f - iirAmountA) + v * iirAmountA;
      v -= z.iir[c];
      v = zosBq(v, z.e[c], a0, a1, a2, b1, b2);
      v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
      v -= v * v * v * v * v * 0.1768f;
      v = zosBq(v, z.f[c], a0, a1, a2, b1, b2);
      x[c] = v * output;
    }
    l = x[0]; r = x[1];'''),
]
