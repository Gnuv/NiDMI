MODULES = [
dict(upstream='Tremolo', prefix='awtrem', mesures='§426',
  doc='Tremolo: a tremolo whose dips also thicken the sound — the gain follows a shaped sine, the\n * waveform saturated or thinned with it; speed and depth chased smoothly.',
  params=[('speed','Vitesse',0,1,0.5,0.01), ('depth','Profondeur',0,1,1,0.01)],
  fields='float sweep, spA, dpA, lastS, lastD;',
  clear='z.sweep = 1.570796327f; z.spA = 1.0f; z.lastS = z.lastD = 1000.0f;',
  pre='''
    const float spC = powf(speed, 4.0f), dpC = depth;
    const float spS = 300.0f / (fabsf(z.lastS - spC) + 1.0f), dpS = 300.0f / (fabsf(z.lastD - dpC) + 1.0f);
    z.lastS = spC; z.lastD = dpC;''',
  body='''
    z.spA = ((z.spA * spS) + spC) / (spS + 1.0f);
    z.dpA = ((z.dpA * dpS) + dpC) / (dpS + 1.0f);
    const float sp = (0.0001f + (z.spA / 1000.0f)) / overallscale;
    const float dp = 1.0f - powf(1.0f - z.dpA, 5.0f), skew = 1.0f + powf(z.dpA, 9.0f);
    const float dens = ((1.0f - z.dpA) * 2.0f) - 1.0f;
    const float off = sinf(z.sweep);
    z.sweep += sp; if (z.sweep > 3.141592653589793f) z.sweep -= 3.141592653589793f;
    float ctl = fabsf(off);
    if (dens > 0.0f) ctl = (ctl * (1.0f - dens)) + (sinf(ctl) * dens);
    else ctl = (ctl * (1.0f + dens)) + ((1.0f - cosf(ctl)) * -dens);
    const float th = ((ctl * 2.0f) - 1.0f) * skew, thick = fabsf(th);
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c]; float x = d;
      float b = fabsf(x); if (b > 1.57079633f) b = 1.57079633f;
      b = th > 0.0f ? sinf(b) : 1.0f - cosf(b);
      x = x > 0.0f ? (x * (1.0f - thick)) + (b * thick) : (x * (1.0f - thick)) - (b * thick);
      x *= (1.0f - ctl) * 2.0f;
      io[c] = (d * (1.0f - dp)) + (x * dp);
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Weave', prefix='awweav', mesures='§426',
  doc='Weave: the Spiral saturation woven with a square root (x·√|x| into the sine series), between an input and\n * an output glided by Bezier curves, its edges eased by derivatives (BIP).',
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
        x *= 1.27f;
        const float wv = sqrtf(fabsf(x));
        float sp = x * wv; const float X = sp * sp; float t = sp * X;
        sp -= t * 0.16666666666666666f; t *= X;
        sp += t * 0.00833333333333333f; t *= X;
        sp -= t * 0.00019841269841269f; t *= X;
        sp += t * 0.00000275573192239f; t *= X;
        sp -= t * 0.00000002505210838f; t *= X;
        sp += t * 0.00000000016059043f;
        x = sp / wv;
      }
      float* b = z.bip[c];
      b[0] = delta - x;
      b[1] = b[4] - b[0]; b[4] = b[0];
      b[2] = b[5] - b[1]; b[5] = b[1];
      b[3] = b[6] - b[2]; b[6] = b[2];
      const float dvE = b[7] - b[3]; b[7] = b[3];
      x *= (1.0f + (fabsf(b[2]) * 0.0618f) + (fabsf(b[3]) * -0.05982f) + (fabsf(dvE) * 0.0206f));
      io[c] = x * gOut;
    }
    l = io[0]; r = io[1];"""),
dict(upstream='ADClip8', prefix='awadc8', mesures='§426',
  doc='ADClip8: a loudness clipper of up to six stages, each softening the samples around an over (one\n * 44.1 kHz sample of latency each), with its listening modes.',
  params=[('boost','Gain',0,1,0,0.01), ('ceiling','Plafond',0,1,0.883,0.01),
          ('mode','Mode',0,7,0,1,{'options':['Normal','Gain égalisé','Écrêté seul','Afterburner','Explode','Nuke','Apocalypse','Apotheosis']})],
  fields='float last[2][8], inter[2][17][8]; bool wp[2][8], wn[2][8];',
  pre='''
    int sp = (int)floorf(overallscale); if (sp < 1) sp = 1; if (sp > 16) sp = 16;
    float gain = powf(10.0f, (boost * 18.0f) / 20.0f);
    const float ceil = (1.0f + (ceiling * 0.23594733f)) * 0.5f;
    const int md = (int)lrintf(mode) + 1;
    int stages = md - 2; if (stages < 1) stages = 1;
    gain = ((gain - 1.0f) / stages) + 1.0f;
    const float P = 1.618033988749894f, Q = 0.618033988749894f, R = 0.381966011250105f;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float x = io[c] * P, over = 0.0f;
      for (int st = 0; st < stages; st++) {
        if (gain != 1.0f) x *= gain;
        if (st == 0) { over = fabsf(x) - P; if (over < 0.0f) over = 0.0f; }
        x = x > 4.0f ? 4.0f : (x < -4.0f ? -4.0f : x);
        float& ls = z.last[c][st];
        if (x - ls > Q) x = ls + Q;
        if (x - ls < -Q) x = ls - Q;
        if (z.wp[c][st]) { if (x < ls) ls = 1.0f + (x * R); else ls = Q + (ls * Q); }
        z.wp[c][st] = false;
        if (x > P) { z.wp[c][st] = true; x = 1.0f + (ls * R); }
        if (z.wn[c][st]) { if (x > ls) ls = -1.0f + (x * R); else ls = -Q + (ls * Q); }
        z.wn[c][st] = false;
        if (x < -P) { z.wn[c][st] = true; x = -1.0f + (ls * R); }
        z.inter[c][sp][st] = x;
        x = ls;
        for (int k = sp; k > 0; k--) z.inter[c][k - 1][st] = z.inter[c][k][st];
        ls = z.inter[c][0][st];
      }
      if (md == 2) x /= gain;
      if (md == 3) x = over;
      io[c] = x * ceil;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Baxandall3', prefix='awbax3', mesures='§426',
  doc='Baxandall3: a Baxandall tone control between a sine encode and its arcsine — Bessel biquads,\n * interleaved, an input gain before.',
  params=[('input','Entrée',0,1,0.5,0.01), ('treble','Aigus',0,1,0.5,0.01), ('bass','Graves',0,1,0.5,0.01)],
  fields='float h[2][2][2], lo[2][2][2]; bool flip;',
  helpers='''
static inline void besselLp(float* k, float f) {
  const float q = 0.57735026919f, K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
  k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0]; k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
}
static inline float tdf2k(float x, const float* k, float* s) {
  const float y = x * k[0] + s[0];
  s[0] = x * k[1] - y * k[3] + s[1];
  s[1] = x * k[2] - y * k[4];
  return y;
}''',
  pre='''
    const float inG = powf(input * 2.0f, 2.0f), trG = powf(treble * 2.0f, 2.0f), baG = powf(bass * 2.0f, 2.0f);
    float trF = ((2000.0f * trG) + 200.0f) / s->rate; if (trF > 0.45f) trF = 0.45f;
    float baF = ((2000.0f * powf((1.0f - bass) * 2.0f, 2.0f)) + 200.0f) / s->rate; if (baF > 0.45f) baF = 0.45f;
    float kH[5], kL[5]; besselLp(kH, trF); besselLp(kL, baF);''',
  body='''
    float io[2] = {l, r};
    const int k = z.flip ? 0 : 1;
    for (int c = 0; c < 2; c++) {
      float x = io[c] * inG;
      x = sinf(x > 1.570796327f ? 1.570796327f : (x < -1.570796327f ? -1.570796327f : x));
      const float t = x - tdf2k(x, kH, z.h[c][k]);
      const float b = tdf2k(x, kL, z.lo[c][k]);
      x = (b * baG) + (t * trG);
      io[c] = asinf(x > 0.99999f ? 0.99999f : (x < -0.99999f ? -0.99999f : x));
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
]
