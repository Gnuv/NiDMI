def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
WET = ('dry_wet','Mélange',0,1,1,0.01)
NOCTL = 'Upstream has no control: « Mélange » is added (a module needs one).'
MODULES = [
dict(upstream='Spiral', prefix='awspi', mesures='§425',
  doc='the smoothest saturation: sin(x·|x|)/|x| — Console7’s curve alone.',
  params=[WET], notes=NOCTL,
  helpers='''
static inline float spiral(float x) { const float a = fabsf(x); return sinf(x * a) / (a == 0.0f ? 1.0f : a); }''',
  body=mixed('''
    l = spiral(l); r = spiral(r);''')),
dict(upstream='UltrasonicLite', prefix='awusl', mesures='§425',
  doc='one ultrasonic lowpass (21 kHz below 88 kHz, Butterworth) to keep what is inaudible from\n * folding back.',
  params=[WET], notes=NOCTL,
  fields='float bq[15];',
  pre='''
    { z.bq[0] = (s->rate < 88000.0f ? 21000.0f : 24000.0f) / s->rate; z.bq[1] = 0.70710678f;
      const float K = tanf(3.14159265f * z.bq[0]); const float norm = 1.0f / (1.0f + K / z.bq[1] + K * K);
      z.bq[2] = K * K * norm; z.bq[3] = 2.0f * z.bq[2]; z.bq[4] = z.bq[2]; z.bq[5] = 2.0f * (K * K - 1.0f) * norm; z.bq[6] = (1.0f - K / z.bq[1] + K * K) * norm; }''',
  helpers='''
static inline float uslDf1(float x, float* b, int o) {
  const float y = b[2] * x + b[3] * b[o] + b[4] * b[o + 1] - b[5] * b[o + 2] - b[6] * b[o + 3];
  b[o + 1] = b[o]; b[o] = x; b[o + 3] = b[o + 2]; b[o + 2] = y; return y; }''',
  body=mixed('''
    l = uslDf1(l, z.bq, 7); r = uslDf1(r, z.bq, 11);''')),
dict(upstream='Flutter', prefix='awflu', mesures='§425',
  doc='the flutter of a tape transport: a short delay swept by a sine whose speed and depth wander to a\n * new random target each turn.',
  params=[('flutter','Flutter',0,1,0,0.01)],
  notes='Its random targets are a xorshift (upstream: the dither state).',
  helpers='''
static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }''',
  fields='float dL[1002], dR[1002], rateof, sweep, nextmax; int gc; uint32_t seed;',
  clear='z.sweep = 3.14159265f; z.rateof = 0.5f; z.nextmax = 0.5f; z.seed = 2463534242u;',
  pre='''
    const float depth = flutter * flutter * overallscale * 70.0f;
    const float trim = (0.0024f * flutter * flutter) / overallscale;''',
  body='''
    if (z.gc < 0 || z.gc > 999) z.gc = 999;
    z.dL[z.gc] = l; z.dR[z.gc] = r;
    const float offset = depth + (depth * z.rateof * z.rateof * sinf(z.sweep));
    const float fl = floorf(offset), fr = offset - fl;
    int c0 = z.gc + (int)fl; while (c0 > 999) c0 -= 1000;
    int c1 = c0 + 1; if (c1 > 999) c1 -= 1000;
    l = z.dL[c0] * (1.0f - fr) + z.dL[c1] * fr;
    r = z.dR[c0] * (1.0f - fr) + z.dR[c1] * fr;
    z.rateof = (z.rateof * (1.0f - trim)) + (z.nextmax * trim);
    z.sweep += z.rateof * trim;
    if (z.sweep >= 6.28318531f) { z.sweep -= 3.14159265f; z.nextmax = 0.24f + rnd(z.seed) * 0.74f; }
    z.gc--;'''),
dict(upstream='PurestWarm', prefix='awpuw', mesures='§425',
  doc='the warmth of one half of the wave: a sine bends the positive side (or the negative one) and\n * leaves the other untouched.',
  params=[('polarity','Polarité',0,1,0,1,{'options':['Positive','Négative']})],
  helpers='''
static inline float pwHalf(float x, bool neg) {
  if (neg) { if (x < 0.0f) x = -(sinf(-x * 1.57079634f) / 1.57079634f); }
  else if (x > 0.0f) x = sinf(x * 1.57079634f) / 1.57079634f;
  return x; }''',
  body='''
    const bool neg = polarity >= 0.5f;
    l = pwHalf(l, neg); r = pwHalf(r, neg);'''),
dict(upstream='Slew', prefix='awslw', mesures='§425',
  doc='a slew clipper: no sample moves from the last by more than a threshold — treble that is too\n * fast is cut to a ramp.',
  params=[('clamping','Limitation',0,1,0,0.01)],
  fields='float last[2];',
  pre='''
    const float threshold = powf(1.0f - clamping, 4.0f) / overallscale;''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float clamp = x[c] - z.last[c];
      if (clamp > threshold) x[c] = z.last[c] + threshold;
      if (-clamp > threshold) x[c] = z.last[c] - threshold;
      z.last[c] = x[c];
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Suzan', prefix='awsuz', mesures='§425',
  doc='three state-variable lowpasses in series that feed each other’s bandpass through sines — a\n * resonant filter with a voice of its own.',
  params=[('freq','Fréquence',0,1,0.5,0.01), ('reso','Résonance',0,1,0.5,0.01), ('output','Sortie',0,1,1,0.01)],
  notes='Its third stage reads the second’s bandpass, as upstream.',
  fields='float lo[2][3], bd[2][3], fA, fB, rA, rB, oA, oB;', clear='z.fA = z.fB = 0.5f; z.rA = z.rB = 0.5f; z.oA = z.oB = 1.0f;',
  pre='''
    z.fA = z.fB; z.rA = z.rB; z.oA = z.oB;
    z.fB = powf(freq, overallscale + 1.0f) * 1.22f;
    z.rB = (1.0f - reso) * (1.0f - reso); if (z.rB < 0.001f) z.rB = 0.001f;
    z.oB = output / sqrtf(z.rB);
    int szn = frames;''',
  body='''
    const float st = (float)szn-- / (float)frames;
    const float f = z.fA * st + z.fB * (1.0f - st), q = z.rA * st + z.rB * (1.0f - st), o = z.oA * st + z.oB * (1.0f - st);
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* lo = z.lo[c]; float* bd = z.bd[c];
      lo[0] += f * bd[0]; bd[0] += f * ((q * x[c]) - lo[0] - (q * bd[0]));
      x[c] = lo[0] - sinf(bd[2] * 0.5f);
      lo[1] += f * bd[1]; bd[1] += f * ((q * x[c]) - lo[1] - (q * bd[1]));
      x[c] = lo[1] - sinf(bd[0] * 0.5f);
      lo[2] += f * bd[1]; bd[2] += f * ((q * x[c]) - lo[2] - (q * bd[2]));
      x[c] = (lo[2] + sinf(bd[1])) * o;
    }
    l = x[0]; r = x[1];'''),
]
