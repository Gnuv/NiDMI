CONSOLE_HELPERS = '''
static inline float cnPear(float* p, float x, float f) {
  const float slew = ((x - p[0]) + p[1]) * f * 0.5f;
  p[0] = (f * x) + ((1.0f - f) * (p[0] + p[1]));
  p[1] = slew;
  return p[0];
}
static inline float cnSine3(float x, float amt, float k1, float k2, float k3) {   // up to three sine stages
  float w = amt > 1.0f ? 1.0f : amt;
  x = (x * (1.0f - w)) + (sinf(x * 1.57079633f) * w * k1);
  if (amt > 1.0f) {
    w = amt - 1.0f; if (w > 1.0f) w = 1.0f;
    x = (x * (1.0f - w)) + (sinf(x * 1.57079633f) * w * k2);
    if (amt > 2.0f) { w = amt - 2.0f; x = (x * (1.0f - w)) + (sinf(x * 1.57079633f) * w * k3); }
  }
  return x;
}
static inline float cnCos(float x, float amt) {   // the cosine stage: expansion
  float w = amt > 1.0f ? 1.0f : amt;
  return x > 0.0f ? (x * (1.0f - w)) + ((1.0f - cosf(x)) * sinf(w)) : (x * (1.0f - w)) + ((-1.0f + cosf(-x)) * sinf(w));
}
static inline float cnPanGain(int bits) { return bits >= 17 ? 0.0f : 1.0f / (float)(1 << bits); }
'''
MODULES = [
dict(upstream='ConsoleMDChannel', prefix='awcmd', mesures='§426',
  doc='ConsoleMDChannel: a console channel — treble and bass by sine (boost) or cosine (cut) stages, a mid peak\n'
      ' * made by a short resonant FIR (MidFreq, MidPeak), a pan by bit shifts, a smoothed fader, and a sine at the end.',
  params=[('treble','Aigus',0,1,0.5,0.01), ('mid_freq','Fréq. médium',0,1,0.25,0.01), ('mid_peak','Pic médium',0,1,0,0.01),
          ('bass','Graves',0,1,0.5,0.01), ('pan','Pan',0,1,0.5,0.01), ('fader','Fader',0,1,0.5,0.01)],
  fields='float pA[2][4][2], pB[2][5][2]; float mpk[2][2002]; int mpc; float f[64]; float prevF, prevA; float bassA, gainA; bool init;',
  clear='z.prevF = -1.0f;',
  helpers=CONSOLE_HELPERS,
  pre='''
    int cycleEnd = (int)floorf(overallscale); if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 3) cycleEnd = 3;
    float fatTreble = (treble * 6.0f) - 3.0f; if (fatTreble < 0.0f) fatTreble /= 3.0f;
    float bassB = (bass * 6.0f) - 3.0f; if (bassB < 0.0f) bassB /= 3.0f;
    const float fT = 0.853f / cycleEnd, fM = 0.026912f / cycleEnd;
    const float fq = powf(mid_freq + 0.16f, 3.0f), am = mid_peak * mid_peak;
    const int maxM = (int)(am * 63.0f) + 1;
    if (fq != z.prevF || am != z.prevA) {
      for (int x = 0; x < maxM; x++) {
        const float env = sinf(((float)(maxM - x) / (float)maxM) * 1.57079633f);
        z.f[x] = (((float)x * fq) < 0.78539816f) ? sinf(((float)x * fq) * 4.0f) * fq * env : cosf((float)x * fq) * fq * env;
      }
      z.prevF = fq; z.prevA = am;
    }
    const float panC = (pan * 2.0f) - 1.0f, panAtt = 1.0f - fabsf(panC);
    int panBits = 20; if (panAtt > 0.0f) panBits = (int)floorf(1.0f / panAtt);
    int bl = 0, br = 0; if (panC > 0.25f) bl += panBits; if (panC < -0.25f) br += panBits;
    bl = bl > 17 ? 17 : bl; br = br > 17 ? 17 : br;
    const float pg[2] = {cnPanGain(bl), cnPanGain(br)};
    const float gainB = fader * 2.0f;
    if (!z.init) { z.bassA = bassB; z.gainA = gainB; z.init = true; }
    const float bassA = z.bassA, gainA = z.gainA;
    z.bassA = bassB; z.gainA = gainB;''',
  body='''
    const float tm = (float)(frames - 1 - i) / (float)frames;
    const float gain = (gainA * tm) + (gainB * (1.0f - tm));
    const float bs = (bassA * tm) + (bassB * (1.0f - tm));
    z.mpc++; if (z.mpc < 1 || z.mpc > 2001) z.mpc = 1;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c] * gain;
      float b = v;
      for (int k = 0; k < 4; k++) b = cnPear(z.pA[c][k], b, fT);
      float tr = v - b; v = b;
      for (int k = 0; k < 5; k++) b = cnPear(z.pB[c][k], b, fM);
      float mid = v - b;
      if (fatTreble > 0.0f) tr = cnSine3(tr, fatTreble, 1.0f, 1.0f, 1.0f);
      if (fatTreble < 0.0f) { tr = tr > 1.0f ? 1.0f : (tr < -1.0f ? -1.0f : tr); tr = cnCos(tr, -fatTreble); }
      float* M = z.mpk[c];
      M[z.mpc] = mid;
      float pk = 0.0f;
      for (int x = 0; x < maxM; x++) {
        int y = x * cycleEnd;
        float acc = 0.0f;
        for (int n = 0; n < cycleEnd; n++, y--) acc += M[(z.mpc - y) + ((z.mpc - y < 1) ? 2001 : 0)];
        pk += acc * z.f[x] * (cycleEnd == 1 ? 1.0f : (cycleEnd == 2 ? 0.5f : 0.333f));
      }
      mid = (pk * am) + ((1.5f - am > 1.0f) ? mid : mid * (1.5f - am));
      b = b > 1.0f ? 1.0f : (b < -1.0f ? -1.0f : b);
      if (bs > 0.0f) b = cnSine3(b, bs, 1.6f, 1.4f, 1.2f);
      if (bs < 0.0f) b = cnCos(b, -bs);
      v = (b + mid + tr) * pg[c];
      v = v > 1.57079633f ? 1.57079633f : (v < -1.57079633f ? -1.57079633f : v);
      io[c] = sinf(v);
    }
    l = io[0]; r = io[1];'''),
]
LA_HELPERS = CONSOLE_HELPERS + '''
static inline float claBand(float x, float amt) {   // one sine stage up, one cosine stage down
  if (amt > 0.0f) { const float w = amt > 1.0f ? 1.0f : amt; return (x * (1.0f - w)) + (sinf(x * 1.57079633f) * amt); }
  if (amt < 0.0f) {
    float w = -amt; if (w > 1.0f) w = 1.0f;
    return x > 0.0f ? (x * (1.0f - w)) + ((1.0f - cosf(x * w)) * (1.0f - w)) : (x * (1.0f - w)) + ((-1.0f + cosf(-x * w)) * (1.0f - w));
  }
  return x;
}
static inline float claHull(const float* h, int from, int limit, float divisor) {
  int x = from; float b = 0.0f;
  while (x < from + (limit / 2)) { b += h[x] * divisor; x++; }
  b += b * 0.125f;
  while (x < from + limit) { b -= h[x] * 0.125f * divisor; x++; }
  return b;
}
static inline float claSub(float s, float& st) {
  const float scale = 0.5f + fabsf(s * 0.5f);
  s = st + (sinf(st - s) * scale);
  st = s * scale;
  return s;
}
'''
MODULES.append(
dict(upstream='ConsoleLAChannel', prefix='awcla', mesures='§426',
  doc='ConsoleLAChannel: a console channel — a hull filter splits off the treble, pear filters the mid from the\n'
      ' * bass, each by one sine (boost) or cosine (cut) stage; a bit-shift pan, a smoothed fader, a subsonic\n'
      ' * follower added back, and its own saturation.',
  params=[('treble','Aigus',0,1,0.5,0.01), ('mid','Médium',0,1,0.5,0.01), ('bass','Graves',0,1,0.5,0.01),
          ('pan','Pan',0,1,0.5,0.01), ('fader','Fader',0,1,0.5,0.01)],
  fields='float hull[2][225]; int hullp; float pB[2][5][2]; float sub[2][3]; float midA, bassA, gainA; bool init;',
  helpers=LA_HELPERS,
  pre='''
    int cycleEnd = (int)floorf(overallscale); if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    const int limit = 4 * cycleEnd;
    const float divisor = 2.0f / limit;
    float tre = (treble * 6.0f) - 3.0f; if (tre < 0.0f) tre /= 3.0f;
    float midB = (mid * 6.0f) - 3.0f; if (midB < 0.0f) midB /= 3.0f;
    float bassB = (bass * 6.0f) - 3.0f; if (bassB < 0.0f) bassB /= 3.0f;
    const float fM = cycleEnd == 1 ? 0.024f : (cycleEnd == 2 ? 0.012f : 0.006f);
    const float panC = (pan * 2.0f) - 1.0f, panAtt = 1.0f - fabsf(panC);
    int panBits = 20; if (panAtt > 0.0f) panBits = (int)floorf(1.0f / panAtt);
    int bl = 0, br = 0; if (panC > 0.25f) bl += panBits; if (panC < -0.25f) br += panBits;
    bl = bl > 17 ? 17 : bl; br = br > 17 ? 17 : br;
    const float pg[2] = {cnPanGain(bl), cnPanGain(br)};
    const float gainB = fader * 2.0f;
    const float subTrim = 0.0011f / overallscale;
    if (!z.init) { z.midA = midB; z.bassA = bassB; z.gainA = gainB; z.init = true; }
    const float midA = z.midA, bassA = z.bassA, gainA = z.gainA;
    z.midA = midB; z.bassA = bassB; z.gainA = gainB;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 3; k++) if (fabsf(z.sub[c][k]) < 1e-30f) z.sub[c][k] = 0.0f;''',
  body='''
    const float tm = (float)(frames - 1 - i) / (float)frames;
    const float gain = (gainA * tm) + (gainB * (1.0f - tm));
    const float md = (midA * tm) + (midB * (1.0f - tm));
    const float bs = (bassA * tm) + (bassB * (1.0f - tm));
    z.hullp--; if (z.hullp < 0) z.hullp += 60;
    const int hp = z.hullp;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* H = z.hull[c];
      H[hp] = H[hp + 60] = io[c];
      float b = claHull(H, hp, limit, divisor);
      H[hp + 20] = H[hp + 80] = b;
      b = claHull(H, hp + 20, limit, divisor);
      H[hp + 40] = H[hp + 100] = b;
      b = claHull(H, hp + 40, limit, divisor);
      float tr = io[c] - b; float v = b;
      for (int k = 0; k < 5; k++) b = cnPear(z.pB[c][k], b, fM);
      float mi = v - b;
      if (tre < 0.0f) tr = tr > 1.0f ? 1.0f : (tr < -1.0f ? -1.0f : tr);
      tr = claBand(tr, tre);
      mi = mi > 1.0f ? 1.0f : (mi < -1.0f ? -1.0f : mi);
      mi = claBand(mi, md);
      b = b > 1.0f ? 1.0f : (b < -1.0f ? -1.0f : b);
      b = claBand(b, bs);
      v = (b + mi + tr) * pg[c] * gain;
      float s = v * subTrim;
      for (int k = 0; k < 3; k++) s = claSub(s, z.sub[c][k]);
      s = s > 0.25f ? 0.25f : (s < -0.25f ? -0.25f : s);
      v += s * 16.0f;
      v = v > 1.097f ? 1.097f : (v < -1.097f ? -1.097f : v);
      const float a = fabsf(v);
      io[c] = ((sinf(v * a) / (a == 0.0f ? 1.0f : a)) * 0.8f) + (sinf(v) * 0.2f);
    }
    l = io[0]; r = io[1];'''))
MC = dict(MODULES[0])
MC.update(upstream='ConsoleMCChannel', prefix='awcmc',
  doc='ConsoleMCChannel: ConsoleMDChannel with its treble averaged around the sine stages above 48 kHz and a\n'
      ' * subsonic follower taken out of the bass.',
  fields=MC_FIELDS if False else 'float pA[2][4][2], pB[2][5][2]; float mpk[2][2002]; int mpc; float f[64]; float prevF, prevA; float bassA, gainA; bool init; float avg[2][3]; float sub[2][2];',
  helpers=MODULES[1]['helpers'])
p = MC['pre'] + "\n    const float subTrim = 0.0046999f / overallscale;\n    for (int c = 0; c < 2; c++) for (int k = 0; k < 2; k++) if (fabsf(z.sub[c][k]) < 1e-30f) z.sub[c][k] = 0.0f;"
MC['pre'] = p
b = MC['body']
for a, c in [
  ("      if (fatTreble > 0.0f) tr = cnSine3",
   "      if (overallscale > 1.1f) {\n        float av = (tr + z.avg[c][0]) * 0.5f; z.avg[c][0] = tr; tr = av;\n"
   "        if (overallscale > 2.1f) { av = (tr + z.avg[c][1]) * 0.5f; z.avg[c][1] = tr; tr = av; }\n      }\n"
   "      if (fatTreble > 0.0f) tr = cnSine3"),
  ("      float* M = z.mpk[c];",
   "      if (overallscale > 1.1f) { const float av = (tr + z.avg[c][2]) * 0.5f; z.avg[c][2] = tr; tr = av; }\n      float* M = z.mpk[c];"),
  ("      v = (b + mid + tr) * pg[c];",
   "      float sb = b * subTrim;\n      for (int k = 0; k < 2; k++) sb = claSub(sb, z.sub[c][k]);\n"
   "      sb = sb > 0.25f ? 0.25f : (sb < -0.25f ? -0.25f : sb);\n      b -= sb * 16.0f;\n      v = (b + mid + tr) * pg[c];")]:
    assert b.count(a) == 1, a; b = b.replace(a, c)
MC['body'] = b
MODULES.append(MC)
