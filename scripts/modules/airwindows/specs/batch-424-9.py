BIQ = '''
static inline float biq(float x, const float* c, float* s) {   // transposed direct form 2: c = a0 a1 a2 b1 b2
  const float o = x * c[0] + s[0];
  s[0] = x * c[1] - o * c[3] + s[1];
  s[1] = x * c[2] - o * c[4];
  return o;
}'''
MODULES = [
dict(upstream='Dynamics3', prefix='awdy3', mesures='§424',
  doc='the Bézier compressor of ConsoleX alone: a linked gain smoothed by an undersampled Bézier\n * curve, and a Taylor-series sine after it — compression to one side, expansion to the other.',
  params=[('thresh','Seuil',0,1,1,0.01),('attack','Attaque',0,1,0.382,0.01),('release','Relâchement',0,1,0.618,0.01),('amount','Expansion/Compression',-1,1,1,0.01)],
  notes='Its last knob says −1 (expansion) to 1 (compression) (upstream: 0-1, ×2 − 1). At the threshold’s top it is bypassed, as upstream.',
  helpers='''
static inline float dy3Sine(float x) {
  x = x > 2.305929007734908f ? 2.305929007734908f : (x < -2.305929007734908f ? -2.305929007734908f : x);
  const float a2 = x * x; float e = x * a2;
  x -= e / 6.0f; e *= a2; x += e / 69.0f; e *= a2; x -= e / 2530.08f; e *= a2; x += e / 224985.6f; e *= a2; x -= e / 9979200.0f;
  return x;
}''',
  fields='float bez[7];',   # A B C Ctrl cycle min comp
  pre='''
    const float bezThresh = (thresh + 0.6180339887498949f) * (thresh + 0.6180339887498949f) * 1.6180339887498949f;
    const float sqrThresh = sqrtf(bezThresh);
    const float sc = 2.0f / powf(overallscale, 0.5f - (overallscale - 1.0f) * 0.0375f);
    float a4 = (1.0f - attack) * 0.4f; a4 *= a4; a4 *= a4;
    float bezRez = a4 / overallscale; if (bezRez < 0.0001f) bezRez = 0.0001f;
    bezRez /= sc;
    int stepped = 999999; if (bezRez > 0.000001f) stepped = (int)(1.0f / bezRez);
    bezRez = 0.99999999f / (float)stepped;
    const float bezTrim = 1.0f - bezRez * ((float)stepped / (stepped + 1.0f));
    float r4 = (1.0f - release) * 0.4f; r4 *= r4; r4 *= r4;
    float sloRez = r4 / overallscale; if (sloRez < 0.00001f) sloRez = 0.00001f;
    sloRez /= sc;
    const float invDry = powf(1.0f - fabsf(amount), 1.6180339887498949f);
    const bool compress = amount > -0.000002f;
    const bool bypass = bezThresh > 4.236f;''',
  body='''
    if (!bypass) {
      float* b = z.bez;
      const float dryL = l, dryR = r;
      if (compress) { l *= b[6] / bezThresh; r *= b[6] / bezThresh; }
      else { l /= bezThresh; r /= bezThresh; }
      float ctrl = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
      const float cap = sqrThresh * b[6] * 0.6180339887498949f; if (ctrl > cap) ctrl = cap;
      b[5] -= sloRez; if (b[5] < ctrl) b[5] = ctrl;
      b[3] += b[5] * bezRez;
      b[4] += bezRez;
      if (b[4] > bezTrim) { b[4] = 0.0f; b[2] = b[1]; b[1] = b[0]; b[0] = b[3]; b[3] = 0.0f; }
      const float X = b[4];
      float cmp = b[1] + b[2] * (1.0f - X) * (1.0f - X) + b[1] * 2.0f * (1.0f - X) * X + b[0] * X * X;
      b[6] = 1.0f - (cmp < 0.9999f ? cmp : 0.9999f);
      const float keep = invDry * (1.0f - b[6] * (1.0f - invDry));
      if (compress) {
        l = dy3Sine(l * (1.0f - invDry) * b[6] * bezThresh) + dryL * keep;
        r = dy3Sine(r * (1.0f - invDry) * b[6] * bezThresh) + dryR * keep;
      } else {
        l = dy3Sine(l / (0.1f + bezThresh) * (1.0f - invDry) / b[6]) + dryL * keep;
        r = dy3Sine(r / (0.1f + bezThresh) * (1.0f - invDry) / b[6]) + dryR * keep;
      }
    }'''),
dict(upstream='Edge', prefix='awedg', mesures='§424',
  doc='seven Butterworth lowpass stages with a gain and a hard clip between each: an edge of\n * distortion that stays smooth, its highs rolled off where you set them.',
  params=[('gain','Gain',0.5,4.5,0.9,0.01),('lowpass','Passe-bas',0,1,1,0.01),('highpass','Passe-haut',0,1,0,0.01),('output','Sortie',0,1,1,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its gain says its gain directly, 0.5 to 4.5 (upstream: 0-1, ×4 + 0.5). Its lowpass glides from block to block (an eighth of the way each): its seven stages, retuned from one end to the other at each block, pumped themselves up to infinity.',
  helpers=BIQ,
  fields='float iir[2], st[2][7][2], lps; bool primed;',
  pre='''
    static constexpr float kQ[7] = {4.46570214f, 1.51387132f, 0.93979296f, 0.70710678f, 0.59051105f, 0.52972649f, 0.50316379f};
    if (!z.primed) { z.lps = lowpass; z.primed = true; }
    z.lps += (lowpass - z.lps) * 0.125f;
    float cutoff = z.lps * 25000.0f / (float)s->rate;
    if (cutoff > 0.49f) cutoff = 0.49f; if (cutoff < 0.001f) cutoff = 0.001f;
    float iirAmount = highpass * highpass * highpass * 0.5f; if (iirAmount < 0.00000001f) iirAmount = 0.00000001f;
    iirAmount /= overallscale;
    const float K = tanf(3.14159265f * cutoff);
    float cc[7][5];
    for (int k = 0; k < 7; k++) {
      const float norm = 1.0f / (1.0f + K / kQ[k] + K * K);
      cc[k][0] = K * K * norm; cc[k][1] = 2.0f * cc[k][0]; cc[k][2] = cc[k][0];
      cc[k][3] = 2.0f * (K * K - 1.0f) * norm; cc[k][4] = (1.0f - K / kQ[k] + K * K) * norm;
    }''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      z.iir[c] = z.iir[c] * (1.0f - iirAmount) + x[c] * iirAmount;
      float v = x[c] - z.iir[c];
      for (int k = 0; k < 7; k++) {
        v = biq(v, cc[k], z.st[c][k]);
        if (k < 6) { v *= gain; v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v); }
      }
      x[c] = v * dry_wet * output + d[c] * (1.0f - dry_wet);
    }
    l = x[0]; r = x[1];'''),
]
