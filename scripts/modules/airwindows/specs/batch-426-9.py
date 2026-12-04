CO2 = '''
// ClipOnly2: a clipper that only touches what goes over, softening the sample before and after, delayed by one
// 44.1 kHz sample.
static inline float co2(float x, float& last, float* mid, bool& pos, bool& neg, int spacing) {
  if (x > 4.0f) x = 4.0f; if (x < -4.0f) x = -4.0f;
  if (pos) { if (x < last) last = 0.7058208f + (x * 0.2609148f); else last = 0.2491717f + (last * 0.7390851f); }
  pos = false;
  if (x > 0.9549925859f) { pos = true; x = 0.7058208f + (last * 0.2609148f); }
  if (neg) { if (x > last) last = -0.7058208f + (x * 0.2609148f); else last = -0.2491717f + (last * 0.7390851f); }
  neg = false;
  if (x < -0.9549925859f) { neg = true; x = -0.7058208f + (last * 0.2609148f); }
  mid[spacing] = x;
  const float y = last;
  for (int k = spacing; k > 0; k--) mid[k - 1] = mid[k];
  last = mid[0];
  return y;
}'''
C8OUT = '''
// Console8 out: the sine encode twice around a fixed 24 kHz lowpass (TDF2, only above 49 kHz), the fader glided
// across the block.
static inline float c8Sin(float x) { return sinf(x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x)); }
static inline float c8Fix(float x, const float* f, float& s1, float& s2) {
  const float y = x * f[0] + s1;
  s1 = x * f[1] - y * f[3] + s2;
  s2 = x * f[2] - y * f[4];
  return y;
}'''

MODULES = [
dict(upstream='Console8BussOut', prefix='awc8bo', mesures='§426',
  doc='the output of a Console8 bus: its fader into a sine, an ultrasonic lowpass, then ClipOnly2.',
  params=[('fader','Fader',0,1,0.5,0.01)], helpers=CO2 + C8OUT,
  fields='float trimA, trimB, f[5], sL[2], sR[2], last[2], mid[2][17]; bool pos[2], neg[2];', clear='z.trimA = z.trimB = 0.5f;',
  notes='Its ultrasonic lowpass only runs above 49 kHz, as upstream. One 44.1 kHz sample of latency (ClipOnly2).',
  pre="""
    const bool hsr = s->rate > 49000.0f;
    { const float K = tanf(3.14159265f * (24000.0f / s->rate)); const float q = 0.52110856f;
      const float norm = 1.0f / (1.0f + K / q + K * K);
      z.f[0] = K * K * norm; z.f[1] = 2.0f * z.f[0]; z.f[2] = z.f[0]; z.f[3] = 2.0f * (K * K - 1.0f) * norm; z.f[4] = (1.0f - K / q + K * K) * norm; }
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    z.trimA = z.trimB; z.trimB = fader * 2.0f; int c8n = frames;""",
  body="""
    const float c8t = (float)c8n-- / (float)frames;
    const float trim = z.trimA * c8t + z.trimB * (1.0f - c8t);
    l = c8Sin(l * trim); r = c8Sin(r * trim);
    if (hsr) { l = c8Fix(l, z.f, z.sL[0], z.sL[1]); r = c8Fix(r, z.f, z.sR[0], z.sR[1]); }
    l = co2(l, z.last[0], z.mid[0], z.pos[0], z.neg[0], spacing);
    r = co2(r, z.last[1], z.mid[1], z.pos[1], z.neg[1], spacing);"""),
dict(upstream='Tube2', prefix='awtub2', mesures='§426',
  doc='Tube2: an asymmetric tube saturation — a sharpened soft clip, a power curve whose order the Tube\n * control sets, a slew-dependent squash, averaged at high rates.',
  params=[('input','Entrée',0,1,0.5,0.01), ('tube','Tube',0,1,0.5,0.01)],
  fields='float pA[2], pC[2], pE[2];',
  pre="""
    const int pf = (int)((9.0f * (1.0f - tube)) + 1.0f);
    const float asym = (float)pf, gs = 1.0f / (float)(pf + 1), os = 1.0f + (1.0f / (float)pf);""",
  body="""
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float x = io[c];
      if (input < 1.0f) x *= input;
      if (overallscale > 1.9f) { const float st = x; x += z.pA[c]; z.pA[c] = st; x *= 0.5f; }
      x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
      x /= asym;
      float sh = -x; sh = sh > 0.0f ? 1.0f + sqrtf(sh) : 1.0f - sqrtf(-sh);
      x -= x * fabsf(x) * sh * 0.25f;
      x *= asym;
      float fac = x;
      for (int k = 0; k < pf; k++) fac *= x;
      if ((pf % 2 == 1) && (x != 0.0f)) fac = (fac / x) * fabsf(x);
      fac *= gs; x -= fac; x *= os;
      if (overallscale > 1.9f) { const float st = x; x += z.pC[c]; z.pC[c] = st; x *= 0.5f; }
      float slew = z.pE[c] - x;
      if (overallscale > 1.9f) { const float st = x; x += z.pE[c]; z.pE[c] = st; x *= 0.5f; } else z.pE[c] = x;
      slew = slew > 0.0f ? 1.0f + (sqrtf(slew) * 0.5f) : 1.0f - (sqrtf(-slew) * 0.5f);
      x -= x * fabsf(x) * slew * gs;
      x = x > 0.52f ? 0.52f : (x < -0.52f ? -0.52f : x);
      io[c] = x * 1.923076923076923f;
    }
    l = io[0]; r = io[1];"""),
dict(upstream='Spiral3', prefix='awspi3', mesures='§426',
  doc='Spiral3: the Spiral saturation (a sine series of x·|x|) between an input and an output glided by\n * Bezier curves, its edges eased by derivatives (BIP).',
  params=[('input','Entrée',0,1,0.1,0.01), ('smooth','Lissage',0,1,0.5,0.01), ('output','Sortie',0,1,1,0.01)],
  fields='float bz[8]; float cyc; float bip[2][8];',
  pre="""
    float rez = powf((1.0f - smooth) * 0.25f, 3.0f) / overallscale; if (rez < 0.00001f) rez = 0.00001f;
    int stepped = 999999; if (rez > 0.000001f) stepped = (int)(1.0f / rez);
    rez = 0.99999999f / stepped;
    const float trimB = 1.0f - (rez * ((float)stepped / (stepped + 1.0f)));""",
  body="""
    z.cyc += rez;
    if (z.cyc > trimB) { z.cyc = 0.0f;
      z.bz[2] = z.bz[1]; z.bz[1] = z.bz[0]; z.bz[6] = z.bz[5]; z.bz[5] = z.bz[4];
      z.bz[0] = input * 10.0f; z.bz[4] = output; }
    const float lp = z.cyc;
    const float gIn = (z.bz[1] + (z.bz[2] * (1.0f - lp) * (1.0f - lp)) + (z.bz[1] * 2.0f * (1.0f - lp) * lp) + (z.bz[0] * lp * lp)) * 0.5f;
    const float gOut = (z.bz[5] + (z.bz[6] * (1.0f - lp) * (1.0f - lp)) + (z.bz[5] * 2.0f * (1.0f - lp) * lp) + (z.bz[4] * lp * lp)) * 0.5f;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float x = io[c] * gIn;
      const float delta = x;
      if (x != 0.0f) {
        x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
        x *= 1.0795f;
        float sp = x * fabsf(x); const float X = sp * sp; float t = sp * X;
        sp -= t * 0.16666666666666666f; t *= X;
        sp += t * 0.00833333333333333f; t *= X;
        sp -= t * 0.00019841269841269f; t *= X;
        sp += t * 0.00000275573192239f; t *= X;
        sp -= t * 0.00000002505210838f; t *= X;
        sp += t * 0.00000000016059043f;
        x = sp / fabsf(x);
      }
      float* b = z.bip[c];   // dvA dvB dvC dvD pvA pvB pvC pvD
      b[0] = delta - x;
      b[1] = b[4] - b[0]; b[4] = b[0];
      b[2] = b[5] - b[1]; b[5] = b[1];
      b[3] = b[6] - b[2]; b[6] = b[2];
      const float dvE = b[7] - b[3]; b[7] = b[3];
      x *= (1.0f + (fabsf(b[2]) * 0.0618f) + (fabsf(b[3]) * -0.05982f) + (fabsf(dvE) * 0.0206f));
      io[c] = x * gOut;
    }
    l = io[0]; r = io[1];"""),
]
