DF1 = '''
// A DF1 lowpass biquad as Airwindows writes it: b[0] freq, b[1] Q, b[2..6] coefficients, 7-10 left, 11-14 right.
static inline void lpSet(float* b, float freq, float q) {
  b[0] = freq; b[1] = q;
  const float K = tanf(3.14159265f * b[0]); const float norm = 1.0f / (1.0f + K / b[1] + K * K);
  b[2] = K * K * norm; b[3] = 2.0f * b[2]; b[4] = b[2]; b[5] = 2.0f * (K * K - 1.0f) * norm; b[6] = (1.0f - K / b[1] + K * K) * norm;
}
static inline float df1(float x, float* b, int o) {
  const float y = b[2] * x + b[3] * b[o] + b[4] * b[o + 1] - b[5] * b[o + 2] - b[6] * b[o + 3];
  b[o + 1] = b[o]; b[o] = x; b[o + 3] = b[o + 2]; b[o + 2] = y;
  return y;
}'''
PDCHASE = '''
    if (z.setting != gain) { z.speed *= 2.0f; z.setting = gain; }
    if (z.speed > 2500.0f) z.speed = 2500.0f;
    if (z.chase < 0.0f) z.chase = gain;'''
def pd(up, prefix, doc, buss):
  return dict(upstream=up, prefix=prefix, mesures='§425', doc=doc,
    params=[('gain','Gain',0,1,1,0.01), ('drive','Drive',0,1,1,0.01)],
    fields='float chase, setting, speed, prev[2];', clear='z.chase = z.setting = -90.0f; z.speed = 350.0f;',
    pre=PDCHASE,
    body='''
    z.speed *= 0.9999f; z.speed -= 0.01f; if (z.speed < 350.0f) z.speed = 350.0f;
    z.chase = ((z.chase * z.speed) + gain) / (z.speed + 1.0f);
    if (z.chase != 1.0f) { l *= z.chase; r *= z.chase; }
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      %s
      const float dry = x[c];
      x[c] = sinf(x[c]);
      const float apply = (fabsf(z.prev[c] + x[c]) / 2.0f) * drive;
      x[c] = dry * (1.0f - apply) + x[c] * apply;
      z.prev[c] = sinf(dry);
    }
    l = x[0]; r = x[1];''' % ('x[c] = asinf(x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]));' if buss else 'x[c] = sinf(x[c]);'))
MODULES = [
dict(upstream='Console7Channel', prefix='awc7c', mesures='§425',
  doc='the Console7 channel: a 20 kHz lowpass, then a fader that drives a sine of x·|x| into the\n * encode, and comes back out the other side.',
  params=[('fader','Fader',0,1,0.772,0.01)],
  helpers=DF1, fields='float chase, speed, bq[15];', clear='z.chase = -1.0f; z.speed = 64.0f;',
  pre='''
    const float inputgain = fader * 1.272019649514069f;
    if (z.chase != inputgain) z.speed *= 2.0f;
    if (z.speed > (float)frames) z.speed = (float)frames;
    if (z.chase < 0.0f) z.chase = inputgain;
    lpSet(z.bq, 20000.0f / s->rate, 1.618033988749894848204586f);''',
  body='''
    l = df1(l, z.bq, 7); r = df1(r, z.bq, 11);
    z.speed *= 0.9999f; z.speed -= 0.01f; if (z.speed < 64.0f) z.speed = 64.0f;
    z.chase = ((z.chase * z.speed) + inputgain) / (z.speed + 1.0f);
    const float g3 = z.chase * z.chase * z.chase;
    if (z.chase != 1.0f) { l *= g3; r *= g3; }
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = x[c] > 1.097f ? 1.097f : (x[c] < -1.097f ? -1.097f : x[c]);
      const float a = fabsf(v);
      x[c] = (sinf(v * a) / (a == 0.0f ? 1.0f : a)) * 0.8f + sinf(v) * 0.2f;
    }
    if (z.chase != 1.0f && z.chase != 0.0f) { x[0] /= z.chase; x[1] /= z.chase; }
    l = x[0]; r = x[1];'''),
dict(upstream='Console7Buss', prefix='awc7b', mesures='§425',
  doc='the Console7 buss: a 20 kHz lowpass, the arcsine decode of x·|x| and x, a second lowpass, the\n * master gain split around it.',
  params=[('master','Master',0,1,1,0.01)],
  helpers=DF1, fields='float chase, speed, bqA[15], bqB[15];', clear='z.chase = -1.0f; z.speed = 64.0f;',
  pre='''
    const float inputgain = master * 1.03f;
    if (z.chase != inputgain) z.speed *= 2.0f;
    if (z.speed > (float)frames) z.speed = (float)frames;
    if (z.chase < 0.0f) z.chase = inputgain;
    lpSet(z.bqA, 20000.0f / s->rate, 0.618033988749894848204586f);
    lpSet(z.bqB, 20000.0f / s->rate, 0.5f);''',
  body='''
    l = df1(l, z.bqA, 7); r = df1(r, z.bqA, 11);
    z.speed *= 0.9999f; z.speed -= 0.01f; if (z.speed < 64.0f) z.speed = 64.0f;
    z.chase = ((z.chase * z.speed) + inputgain) / (z.speed + 1.0f);
    const float sg = sqrtf(z.chase);
    if (z.chase != 1.0f) { l *= sg; r *= sg; }
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
      const float a = fabsf(v);
      x[c] = (asinf(v * a) / (a == 0.0f ? 1.0f : a)) * 0.618033988749894848204586f + asinf(v) * 0.381966011250105f;
    }
    x[0] = df1(x[0], z.bqB, 7); x[1] = df1(x[1], z.bqB, 11);
    if (z.chase != 1.0f) { x[0] *= sg; x[1] *= sg; }
    l = x[0]; r = x[1];'''),
pd('PDBuss', 'awpdb', 'the PurestDrive buss: the arcsine decode, with a sine pushed in as far as the signal and its\n * previous sample are loud — drive says how much.', True),
pd('PDChannel', 'awpdc', 'the PurestDrive channel: the sine encode, with a second sine pushed in as far as the signal and\n * its previous sample are loud — drive says how much.', False),
]
