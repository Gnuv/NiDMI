MODULES = [
dict(upstream='ToneSlant', prefix='awts',
  doc='a tilt of the tone — the sound minus twice its average over 1 to 100 taps (a triangular\n * window), added back by « Aigus » from −1 to +1.',
  params=[('voicing','Prises',1,100,1,1),('highs','Aigus',-1,1,0,0.01)],
  fields='float bL[102], bR[102]; float f[102];',
  helpers='''
static inline float side(float x, float* b, const float* f, int taps, float slant) {
  for (int k = taps; k >= 0; k--) b[k + 1] = b[k];
  b[0] = x;
  float acc = x * f[0];
  for (int k = 1; k < taps; k++) acc += b[k] * f[k];
  return x + (x - acc * 2.0f) * slant;
}''',
  pre='''
    int taps = (int)lrintf(voicing); if (taps < 1) taps = 1; if (taps > 100) taps = 100;
    const float n = (float)taps;
    z.f[0] = 1.0f / n;
    for (int k = 1; k < 102; k++) {
      if (k <= taps) z.f[k] = (1.0f - k / n) / n;
      else { z.bL[k] = 0.0f; z.bR[k] = 0.0f; }   // blank the unused taps: no pop when they return
    }''',
  body='''
    l = side(l, z.bL, z.f, taps, highs);
    r = side(r, z.bR, z.f, taps, highs);'''),
dict(upstream='Weight', prefix='awwt',
  doc='a weight under the sound — eight stacked trend-following (Holt) low-passes at 20 to 120 Hz,\n * their sum added to the dry sound.',
  params=[('freq','Fréquence',20,120,70,1,{'unit':'Hz'}),('weight','Poids',0,1,0,0.01)],
  fields='float prevL[8], trendL[8], prevR[8], trendR[8];',
  helpers='''
static inline float side(float x, float* prev, float* trend, float alpha, float beta, float out) {
  const float dry = x;
  for (int k = 0; k < 8; k++) {
    const float t = beta * (x - prev[k]) + (0.999f - beta) * trend[k];
    const float forecast = prev[k] + trend[k];
    x = alpha * x + (0.999f - alpha) * forecast;
    prev[k] = x; trend[k] = t;
  }
  return x * out + dry;
}''',
  pre='''
    const float target = ((freq - 20.0f) / 100.0f + 0.53f) * 0.2f / sqrtf(overallscale);
    float alpha = powf(target, 4.0f);
    const float res = weight * 0.05f + 0.2f;
    const float beta = alpha * res * res;
    alpha += (1.0f - beta) * target * target * target;''',
  body='''
    l = side(l, z.prevL, z.trendL, alpha, beta, weight);
    r = side(r, z.prevR, z.trendR, alpha, beta, weight);'''),
dict(upstream='Slew2', prefix='awsl2',
  doc='a slew clipper — the sound may only move so far per sample, checked at twice the rate\n * (an interpolated half-sample), its correction smoothed by an antialiasing stage.',
  params=[('clamping','Limitation',0,1,0,0.01)],
  fields='float last3[2], last2[2], last1[2], a[2], b[2], prevDiff[2], last[2]; bool flip[2];',
  helpers='''
static inline void slew(float& c, float& a, float& b, bool& flip) {
  const float decay = 0.915965594177219015f;   // Catalan's constant
  if (flip) { a *= decay; b *= decay; a += c; b -= c; c = a; }
  else { b *= decay; a *= decay; b += c; a -= c; c = b; }
  flip = !flip;
}''',
  pre='''
    const float o2 = overallscale * 2.0f;
    const float u = 1.0f - clamping;
    const float threshold = u * u * u * u / o2;
    const float tweak = 0.0414213562373095f;''',
  body='''
    float x[2] = {l, r};
    for (int k = 0; k < 2; k++) {
      const float dry = x[k];
      const float halfDry = (x[k] + z.last1[k] + (-z.last2[k] + z.last3[k]) * tweak) / 2.0f;
      float half = halfDry;
      z.last3[k] = z.last2[k]; z.last2[k] = z.last1[k]; z.last1[k] = x[k];
      float clamp = half - halfDry;
      if (clamp > threshold) half = z.last[k] + threshold;
      if (-clamp > threshold) half = z.last[k] - threshold;
      z.last[k] = half;
      float c = half - halfDry;
      slew(c, z.a[k], z.b[k], z.flip[k]);
      const float halfDiff = c * 0.915965594177219015f;
      float v = x[k];
      clamp = v - z.last[k];
      if (clamp > threshold) v = z.last[k] + threshold;
      if (-clamp > threshold) v = z.last[k] - threshold;
      z.last[k] = v;
      c = v - dry;
      slew(c, z.a[k], z.b[k], z.flip[k]);
      const float diff = c * 0.915965594177219015f;
      x[k] = dry + (diff + halfDiff + z.prevDiff[k]) / 0.734f;
      z.prevDiff[k] = diff / 2.0f;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='RetroBass', prefix='awrb',
  doc='a retro bass — the sound saturated by its own low-passed self (a cubic, its aliasing\n * corrected by derivatives: « BIP »), then that low end taken back out.',
  params=[('freq','Fréquence',0,1,0.5,0.01)],
  fields='float rb[2]; float d[2][4], pd[2][4];',
  helpers='''
static inline float side(float x, float& rb, float* d, float* p, float amount) {
  rb = rb * (1.0f - amount) + x * amount;
  if (fabsf(rb) > 1.18e-37f) {
    const float delta = x;
    x *= rb * 0.96f;
    x = (x * x) * -0.166666666666666f * (x * x) + x;
    x /= rb * 0.96f;
    d[0] = delta - x;
    d[1] = p[0] - d[0]; p[0] = d[0];
    d[2] = p[1] - d[1]; p[1] = d[1];
    d[3] = p[2] - d[2]; p[2] = d[2];
    const float e = p[3] - d[3]; p[3] = d[3];
    x *= 1.0f + fabsf(d[2]) * 0.0618f + fabsf(d[3]) * -0.05982f + fabsf(e) * 0.0206f;
  }
  return x - rb * 0.92f;
}''',
  pre='''
    const float amount = (freq * 0.5f) * (freq * 0.5f) / overallscale;''',
  body='''
    l = side(l, z.rb[0], z.d[0], z.pd[0], amount);
    r = side(r, z.rb[1], z.d[1], z.pd[1], amount);'''),
dict(upstream='PearLiteEQ', prefix='awpe',
  doc='a four-band EQ of « pear » filters — three cascades of eight slew-aware one-poles split the\n * sound into highs, high mids, low mids and bass, each at its own level.',
  params=[('high','Aigus',0,1,0.5,0.01),('hmid','Haut-médium',0,1,0.5,0.01),('lmid','Bas-médium',0,1,0.5,0.01),('bass','Graves',0,1,0.5,0.01)],
  fields='float st[2][3][8][2];   // side, band, stage, {sample, slew}',
  helpers='''
static inline float pear(float x, float* sv, float f) {
  const float slew = ((x - sv[0]) + sv[1]) * f * 0.5f;
  sv[0] = f * x + (1.0f - f) * (sv[0] + sv[1]);
  sv[1] = slew;
  return sv[0];
}''',
  pre='''
    const float top = sqrtf(high + 0.5f);
    const float lv[3] = {sqrtf(hmid + 0.5f), sqrtf(lmid + 0.5f), sqrtf(bass + 0.5f)};
    const float ff = sqrtf(overallscale) + overallscale * 0.5f;
    const float fr[3] = {powf(0.564f, ff + 0.85f), powf(0.564f, ff + 4.1f), powf(0.564f, ff + 7.1f)};''',
  body='''
    float x[2] = {l, r};
    for (int k = 0; k < 2; k++) {
      for (int stg = 0; stg < 8; stg++) {
        const float a = pear(x[k], z.st[k][0][stg], fr[0]);
        x[k] -= a;
        const float b = pear(a, z.st[k][1][stg], fr[1]);
        const float c = pear(b, z.st[k][2][stg], fr[2]);
        x[k] = x[k] * top + (a - b) * lv[0] + (b - c) * lv[1] + c * lv[2];
      }
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Sinew', prefix='awsn',
  doc='a slew limiter that tightens toward full scale — its limit shrinks as the cosine of the\n * square of where the sound is.',
  params=[('sinew','Sinew',0,1,0.5,0.01)],
  fields='float last[2];',
  helpers='''
static inline float side(float x, float& last, float th) {
  float t = x;
  const float clamp = x - last;
  const float s = th * cosf(last * last);
  if (clamp > s) t = last + s;
  if (-clamp > s) t = last - s;
  last = t;
  if (last > 1.0f) last = 1.0f; if (last < -1.0f) last = -1.0f;
  return t;
}''',
  pre='''
    const float u = 1.0f - sinew;
    const float th = u * u * u * u / overallscale;''',
  body='''
    l = side(l, z.last[0], th);
    r = side(r, z.last[1], th);'''),
dict(upstream='BitShiftPan', prefix='awbsp',
  doc='volume and pan by bit shifts only — every gain an exact power of two, the pan a shift of\n * the far side past a quarter of the way.',
  params=[('vol','Volume',0,1,0.5,0.01),('pan','Panoramique',-1,1,0,0.01)],
  helpers='''
static inline float pow2neg(int bits) {   // 2^-bits, bits -2..17 (17: silence)
  if (bits >= 17) return 0.0f;
  float g = 1.0f;
  for (int b = 0; b < bits; b++) g *= 0.5f;
  for (int b = 0; b > bits; b--) g *= 2.0f;
  return g;
}''',
  pre='''
    const float gainControl = vol * 0.5f + 0.05f;
    const int gainBits = (int)floorf(1.0f / gainControl);
    int shL = gainBits - 3, shR = gainBits - 3;
    const float att = 1.0f - fabsf(pan);
    const int panBits = att > 0.0f ? (int)floorf(1.0f / att) : 20;
    if (pan > 0.25f) shL += panBits;
    if (pan < -0.25f) shR += panBits;
    if (shL < -2) shL = -2; if (shL > 17) shL = 17;
    if (shR < -2) shR = -2; if (shR > 17) shR = 17;
    const float gL = pow2neg(shL), gR = pow2neg(shR);''',
  body='''
    l *= gL; r *= gR;'''),
]
