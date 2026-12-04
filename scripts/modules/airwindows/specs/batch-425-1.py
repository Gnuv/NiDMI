HUGE = '''
// Huge: odd Chebyshev harmonics 3 to 13 of the input, each gated off by its own slew limiter, the higher ones
// falling first.
static inline float hgCheb(float x, float* prev, float* lim, float threshold, float attack, float release, float& prevOut) {
  const float x2 = x * x;
  const float p3 = x2 * x, p5 = p3 * x2, p7 = p5 * x2, p9 = p7 * x2, p11 = p9 * x2, p13 = p11 * x2;
  const float o[6] = {
    ((4.0f * p3) - (3.0f * x)) * -0.36f,
    ((16.0f * p5) - (20.0f * p3) + (5.0f * x)) * 0.2025f,
    ((64.0f * p7) - (112.0f * p5) + (56.0f * p3) - (7.0f * x)) * -0.1444f,
    ((256.0f * p9) - (576.0f * p7) + (432.0f * p5) - (120.0f * p3) + (9.0f * x)) * 0.1225f,
    ((1024.0f * p11) - (2816.0f * p9) + (2816.0f * p7) - (1232.0f * p5) + (220.0f * p3) - (11.0f * x)) * -0.1024f,
    ((4096.0f * p13) - (13312.0f * p11) + (16640.0f * p9) - (9984.0f * p7) + (2912.0f * p5) - (364.0f * p3) + (13.0f * x)) * 0.09f};
  for (int k = 0; k < 6; k++) {
    const float slew = fabsf(o[k] - prev[k]); prev[k] = o[k];
    if (slew < threshold) lim[k] += release; else lim[k] -= attack;
  }
  for (int k = 0; k < 6; k++) if (lim[k] > 1.0f) for (int j = 0; j <= k; j++) lim[j] = 1.0f;
  for (int k = 0; k < 6; k++) if (lim[k] < 0.0f) for (int j = k; j < 6; j++) lim[j] = 0.0f;
  float cheb = 0.0f;
  for (int k = 0; k < 6; k++) cheb += o[k] * lim[k];
  const float y = x + (cheb + prevOut) * 0.5f;
  prevOut = cheb;
  return y;
}'''
GROOVE = '''
// GrooveWear: up to four passes of a 20-tap averaging of the slope, the « wear » of a stylus; each pass mixed in turn.
static inline float gwStage(float x, float* mid, float& prev, const float* f, float wet) {
  for (int k = 19; k > 0; k--) mid[k] = mid[k - 1];
  const float slope = x - prev;
  mid[0] = slope;
  float acc = slope * f[0];
  for (int k = 1; k < 20; k++) acc += mid[k] * f[k];
  prev = x;
  const float y = x - (slope - acc);
  return y * wet + x * (1.0f - wet);
}'''

def mixed(body):
  return """
    const float dryL = l, dryR = r;""" + body + """
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }"""
WET = ('dry_wet','Mélange',0,1,1,0.01)
PC2 = """
// PurestConsole2: an ultrasonic lowpass (30 kHz, DF1) before the console curve.
static inline float pc2Biquad(float x, float* b, int o) {
  const float y = b[2] * x + b[3] * b[o] + b[4] * b[o + 1] - b[5] * b[o + 2] - b[6] * b[o + 3];
  b[o + 1] = b[o]; b[o] = x; b[o + 3] = b[o + 2]; b[o + 2] = y;
  return y;
}"""
def pc2(up, prefix, q, doc, curve):
  return dict(upstream=up, prefix=prefix, mesures='§425', doc=doc, params=[WET],
    notes='Upstream has no control: « Mélange » is added (a module needs one).',
    helpers=PC2, fields='float bq[15];',
    pre="""
    z.bq[0] = 30000.0f / s->rate; z.bq[1] = %s;
    { const float K = tanf(3.14159265f * z.bq[0]); const float norm = 1.0f / (1.0f + K / z.bq[1] + K * K);
      z.bq[2] = K * K * norm; z.bq[3] = 2.0f * z.bq[2]; z.bq[4] = z.bq[2];
      z.bq[5] = 2.0f * (K * K - 1.0f) * norm; z.bq[6] = (1.0f - K / z.bq[1] + K * K) * norm; }""" % q,
    body=mixed("""
    if (z.bq[0] < 0.49999f) { l = pc2Biquad(l, z.bq, 7); r = pc2Biquad(r, z.bq, 11); }""" + curve))

MODULES = [
dict(upstream='Huge', prefix='awhug', mesures='§425',
  doc='a dirty distortion that is never too much: odd Chebyshev harmonics added to the sound, each\n * held back by a slew limiter — the more nasty, the more they get through.',
  params=[('huge','Huge',0,1,0.2,0.01), ('nasty','Méchant',0,1,0.2,0.01)],
  helpers=HUGE,
  fields='float prev[2][6], lim[2][6], prevOut[2];',
  clear='for (int c = 0; c < 2; c++) for (int k = 0; k < 6; k++) z.lim[c][k] = 1.0f;',
  pre='''
    const float threshold = (nasty * 0.05f) + 0.05f;
    const float attack = (threshold * 8.0f) / overallscale, release = attack;''',
  body='''
    l = hgCheb(l * huge, z.prev[0], z.lim[0], threshold, attack, release, z.prevOut[0]);
    r = hgCheb(r * huge, z.prev[1], z.lim[1], threshold, attack, release, z.prevOut[1]);'''),
dict(upstream='GrooveWear', prefix='awgrw', mesures='§425',
  doc='the wear of a record groove: the slope of the signal averaged over up to twenty samples,\n * in up to four passes — treble softened the way a stylus does.',
  params=[('wear','Usure',0,1,0.064,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its averaging length follows the knob, not the sample rate (as upstream).',
  helpers=GROOVE,
  fields='float mid[4][2][21], prev[4][2];',
  pre='''
    const float wearScale = (wear * wear * 19.0f) + 1.0f;
    float fMid[20]; float gain = wearScale;
    for (int k = 0; k < 20; k++) { if (gain > 1.0f) { fMid[k] = 1.0f; gain -= 1.0f; } else { fMid[k] = gain; gain = 0.0f; } fMid[k] /= wearScale; }
    float wet[4] = {1.0f, 1.0f, 1.0f, dry_wet * 4.0f};
    if (wet[3] < 1.0f) { wet[0] = wet[3]; wet[1] = wet[2] = wet[3] = 0.0f; }
    else if (wet[3] < 2.0f) { wet[1] = wet[3] - 1.0f; wet[2] = wet[3] = 0.0f; }
    else if (wet[3] < 3.0f) { wet[2] = wet[3] - 2.0f; wet[3] = 0.0f; }
    else wet[3] -= 3.0f;
    for (int k = 0; k < 4; k++) wet[k] *= 0.5f;''',
  body='''
    for (int s = 0; s < 4; s++) if (wet[s] > 0.0f) {
      l = gwStage(l, z.mid[s][0], z.prev[s][0], fMid, wet[s]);
      r = gwStage(r, z.mid[s][1], z.prev[s][1], fMid, wet[s]);
    }'''),

pc2('PurestConsole2Buss', 'awpc2b', '1.618033988749894848204586f', 'the purest console buss, with an ultrasonic lowpass before its arcsine: the decode of the\n * console sum.', """
    l = asinf(l > 1.0f ? 1.0f : (l < -1.0f ? -1.0f : l));
    r = asinf(r > 1.0f ? 1.0f : (r < -1.0f ? -1.0f : r));"""),
pc2('PurestConsole2Channel', 'awpc2c', '0.618033988749894848204586f', 'the purest console channel, with an ultrasonic lowpass before its sine: the encode of each\n * track.', """
    l = sinf(l > 1.57079633f ? 1.57079633f : (l < -1.57079633f ? -1.57079633f : l));
    r = sinf(r > 1.57079633f ? 1.57079633f : (r < -1.57079633f ? -1.57079633f : r));"""),
dict(upstream='PurestConsole3Buss', prefix='awpc3b', mesures='§425',
  doc='the purest console buss, its arcsine as a polynomial: x + x³/4 + x⁵/8 + x⁷/16 + x⁹/32.',
  params=[WET], notes='Upstream has no control: « Mélange » is added (a module needs one).',
  helpers="""
static inline float pc3b(float x) { const float x2 = x * x, x3 = x2 * x, x5 = x3 * x2, x7 = x5 * x2, x9 = x7 * x2;
  return x + x3 / 4.0f + x5 / 8.0f + x7 / 16.0f + x9 / 32.0f; }""",
  body=mixed("""
    l = pc3b(l); r = pc3b(r);""")),
dict(upstream='PurestConsole3Channel', prefix='awpc3c', mesures='§425',
  doc='the purest console channel, its sine as a polynomial: x − x³/8 + x⁵/128 − x⁷/4096 + x⁹/262144.',
  params=[WET], notes='Upstream has no control: « Mélange » is added (a module needs one).',
  helpers="""
static inline float pc3c(float x) { const float x2 = x * x, x3 = x2 * x, x5 = x3 * x2, x7 = x5 * x2, x9 = x7 * x2;
  return x + (x5 / 128.0f + x9 / 262144.0f) - (x3 / 8.0f + x7 / 4096.0f); }""",
  body=mixed("""
    l = pc3c(l); r = pc3c(r);""")),
dict(upstream='Console6Buss', prefix='awc6b', mesures='§425',
  doc='the Console6 buss: x / (1 + √(1 − x)), the decode of a channel’s x(2 − x), clipped at ±1.',
  params=[('input','Entrée',0,1,1,0.01)],
  helpers="""
static inline float c6b(float x) {
  if (x > 1.0f) return 1.0f; if (x > 0.0f) return x / (1.0f + sqrtf(1.0f - x));
  if (x < -1.0f) return -1.0f; if (x < 0.0f) return x / (sqrtf(x + 1.0f) + 1.0f); return x; }""",
  body="""
    l = c6b(l * input); r = c6b(r * input);"""),
dict(upstream='Console6Channel', prefix='awc6c', mesures='§425',
  doc='the Console6 channel: x(2 − x), a gentle bend clipped at ±1, its input trim glided across the\n * block.',
  params=[('input','Entrée',0,1,1,0.01)],
  fields='float trimA, trimB;', clear='z.trimA = z.trimB = 1.0f;',
  helpers="""
static inline float c6c(float x) {
  if (x > 1.0f) return 1.0f; if (x > 0.0f) return x * (2.0f - x);
  if (x < -1.0f) return -1.0f; if (x < 0.0f) return x * (x + 2.0f); return x; }""",
  pre="""
    z.trimA = z.trimB; z.trimB = input; int c6n = frames;""",
  body="""
    const float c6t = (float)c6n-- / (float)frames;
    const float trim = z.trimA * c6t + z.trimB * (1.0f - c6t);
    l = c6c(l * trim); r = c6c(r * trim);"""),
]
