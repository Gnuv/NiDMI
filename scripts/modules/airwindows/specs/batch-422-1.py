# The four X filters of Airwindows (XHighpass, XLowpass, XBandpass, XNotch): one engine — a main biquad, then up to
# four more as « Nuke » rises — each variant its own stage (where it clips, what it feeds back).
XCOMMON = '''
static inline float xdf1(float x, const float* c, float* s) {   // direct form 1: s = x1, x2, y1, y2
  const float o = c[0] * x + c[1] * s[0] + c[2] * s[1] - c[3] * s[2] - c[4] * s[3];
  s[1] = s[0]; s[0] = x; s[3] = s[2];
  return o;
}
static inline float xhalf(float x) { return x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x); }'''
XSTAGES = {
 'hp': '''
static inline float xstage(float x, const float* c, float* s, float th, float, float, bool) {
  float o = xdf1(x, c, s);
  if (o > th) o = th; if (o < -th) o = -th;
  s[2] = o; return o;
}''',
 'lp': '''
static inline float xstage(float x, const float* c, float* s, float, float clipF, float comp, bool) {
  const float o = xhalf(xdf1(x, c, s) * clipF);
  s[2] = sinf(o); return o / comp;
}''',
 'bp': '''
static inline float xstage(float x, const float* c, float* s, float, float clipF, float comp, bool) {
  const float o = xhalf(xdf1(x * clipF, c, s));
  s[2] = sinf(o); return o / comp;
}''',
 'notch': '''
static inline float xstage(float x, const float* c, float* s, float, float clipF, float, bool main) {
  if (!main) x *= clipF;
  const float o = xdf1(sinf(xhalf(x)), c, s);
  s[2] = o; return o;
}'''}
XPARAMS = lambda fdef: [('gain','Gain',0,1,0.5,0.01),('freq','Fréquence',0,1,fdef,0.01),('nuke','Nuke',0,1,0,0.01),('dry_wet','Mélange',0,1,1,0.01)]
def xpre(coefs):
  return '''
    const float g = powf(gain + 0.5f, 4.0f);
    float c[5], th = 1.0f, clipF = 1.0f, comp = 1.0f;
''' + coefs + '''
    float aWet = 1.0f, bWet = 1.0f, cWet = 1.0f, dWet = nuke * 4.0f;
    if (dWet < 1.0f) { aWet = dWet; bWet = 0.0f; cWet = 0.0f; dWet = 0.0f; }
    else if (dWet < 2.0f) { bWet = dWet - 1.0f; cWet = 0.0f; dWet = 0.0f; }
    else if (dWet < 3.0f) { cWet = dWet - 2.0f; dWet = 0.0f; }
    else dWet -= 3.0f;
    const float wets[4] = {aWet, bWet, cWet, dWet};'''
def xbody(final=''):
  return '''
    float x[2] = {l, r};
    for (int ch = 0; ch < 2; ch++) {
      const float dry = x[ch];
      float v = x[ch];
      if (g != 1.0f) v *= g;
      v = xstage(v, c, z.s[ch][0], th, clipF, comp, true);
      for (int k = 0; k < 4; k++) if (wets[k] > 0.0f)
        v = xstage(v, c, z.s[ch][k + 1], th, clipF, comp, false) * wets[k] + v * (1.0f - wets[k]);''' + final + '''
      if (dry_wet < 1.0f) v = dry * (1.0f - dry_wet) + v * dry_wet;
      x[ch] = v;
    }
    l = x[0]; r = x[1];'''
def xmod(up, prefix, kind, fdef, doc, coefs, final=''):
  ps = XPARAMS(fdef)
  return dict(upstream=up, prefix=prefix, mesures='§422', doc=doc,
    notes='The four X filters share one engine (specs/batch-422-1.py); each its own stage.',
    params=ps, fields='float s[2][5][4];', helpers=XCOMMON + XSTAGES[kind], pre=xpre(coefs), body=xbody(final))
BIQ = '''
    float f = powf(freq, %s) * 20000.0f / (float)s->rate; if (f < %s) f = %s;
    const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / 0.7071f + K * K);'''
MODULES = [
xmod('XHighpass', 'awxhp', 'hp', 1.0, 'a high-pass in the manner of a retro sampler’s DSP: a clipped biquad, and up to four more\n * as « Nuke » rises, each clipping lower.', BIQ % ('5.0f','0.001f','0.001f') + '''
    th = 1.0f - nuke * sqrtf(freq);
    c[0] = norm; c[1] = -2.0f * norm; c[2] = norm; c[3] = 2.0f * (K * K - 1.0f) * norm; c[4] = (1.0f - K / 0.7071f + K * K) * norm;'''),
xmod('XLowpass', 'awxlp', 'lp', 1.0, 'a low-pass in the manner of a retro sampler’s DSP: a biquad that feeds back a sine of its\n * clipped output, and up to four more as « Nuke » rises.', BIQ % ('2.0f','0.001f','0.001f') + '''
    comp = sqrtf(f) * 6.4f;
    clipF = 1.0f + f * f * nuke * 32.0f;
    c[0] = K * K * norm; c[1] = 2.0f * c[0]; c[2] = c[0]; c[3] = 2.0f * (K * K - 1.0f) * norm; c[4] = (1.0f - K / 0.7071f + K * K) * norm;'''),
xmod('XBandpass', 'awxbp', 'bp', 0.5, 'a band-pass in the manner of a retro sampler’s DSP: a biquad that feeds back a sine of its\n * clipped output, and up to four more as « Nuke » rises.', BIQ % ('4.0f','0.00005f','0.00005f') + '''
    comp = sqrtf(f) * 6.4f;
    clipF = 0.768f + f * nuke * 37.0f;
    c[0] = K / 0.7071f * norm; c[1] = 0.0f; c[2] = -c[0]; c[3] = 2.0f * (K * K - 1.0f) * norm; c[4] = (1.0f - K / 0.7071f + K * K) * norm;'''),
xmod('XNotch', 'awxnt', 'notch', 1.0, 'a notch in the manner of a retro sampler’s DSP, less glitchy than its siblings: a sine\n * saturation before each biquad, up to four more as « Nuke » rises, and one more at the end.', BIQ % ('3.0f','0.0003f','0.0003f') + '''
    clipF = 1.0f + nuke * nuke * nuke * 2.0f;
    c[0] = (1.0f + K * K) * norm; c[1] = 2.0f * (K * K - 1.0f) * norm; c[2] = c[0]; c[3] = c[1]; c[4] = (1.0f - K / 0.7071f + K * K) * norm;''',
  final='''
      v = sinf(xhalf(v));'''),
dict(upstream='SlewSonic', prefix='awssn', mesures='§422',
  doc='SlewOnly behind a tenth-order ultrasonic low-pass: it solos the brightness — « Éclat » adds\n * up to three slew stages, « Coupure » sets where the ultrasonics are muted.',
  params=[('mute','Coupure',5,25,15,0.1,{'unit':'kHz'}),('bright','Éclat',0,1,0,0.01)],
  fields='float s[4][2][4]; float last[3][2];',
  helpers='''
static inline float sdf1(float x, const float* c, float* s) {
  const float o = c[0] * x + c[1] * s[0] + c[2] * s[1] - c[3] * s[2] - c[4] * s[3];
  s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = o;
  return o;
}''',
  pre='''
    const float trim = 2.302585093f;
    float f = mute * 1000.0f / (float)s->rate; if (f > 0.499f) f = 0.499f;
    const float qs[4] = {2.24697960f, 0.80193774f, 0.55495813f, 0.5f};
    float c[4][5];
    const float K = tanf(3.14159265f * f);
    for (int k = 0; k < 4; k++) {
      const float norm = 1.0f / (1.0f + K / qs[k] + K * K);
      c[k][0] = K * K * norm; c[k][1] = 2.0f * c[k][0]; c[k][2] = c[k][0];
      c[k][3] = 2.0f * (K * K - 1.0f) * norm; c[k][4] = (1.0f - K / qs[k] + K * K) * norm;
    }
    float aWet = 0.0f, bWet = 0.0f, cWet = bright * 3.0f;
    if (cWet < 1.0f) { aWet = cWet; cWet = 0.0f; }
    else if (cWet < 2.0f) { bWet = cWet - 1.0f; aWet = 1.0f; cWet = 0.0f; }
    else { cWet -= 2.0f; bWet = aWet = 1.0f; }
    const float wets[3] = {aWet, bWet, cWet};''',
  body='''
    float x[2] = {l, r};
    for (int ch = 0; ch < 2; ch++) {
      float v = x[ch], prev = x[ch], stage[3] = {0.0f, 0.0f, 0.0f};
      for (int k = 0; k < 3; k++) if (wets[k] > 0.0f) {
        const float y = sdf1(v, c[k], z.s[k][ch]);
        const float o = (y - z.last[k][ch]) * trim;
        z.last[k][ch] = y;
        v = stage[k] = o * wets[k] + prev * (1.0f - wets[k]);
        prev = v;
      }
      if (aWet > 0.0f) v = sdf1(v, c[3], z.s[3][ch]) * aWet + v * (1.0f - aWet);
      x[ch] = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
    }
    l = x[0]; r = x[1];'''),
]
