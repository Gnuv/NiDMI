DF1 = '''
static inline void lpSet(float* b, float freq, float q) {
  b[0] = freq; b[1] = q;
  const float K = tanf(3.14159265f * b[0]); const float norm = 1.0f / (1.0f + K / b[1] + K * K);
  b[2] = K * K * norm; b[3] = 2.0f * b[2]; b[4] = b[2]; b[5] = 2.0f * (K * K - 1.0f) * norm; b[6] = (1.0f - K / b[1] + K * K) * norm;
}
static inline float df1(float x, float* b, int o) {
  const float y = b[2] * x + b[3] * b[o] + b[4] * b[o + 1] - b[5] * b[o + 2] - b[6] * b[o + 3];
  b[o + 1] = b[o]; b[o] = x; b[o + 3] = b[o + 2]; b[o + 2] = y; return y;
}'''
CORE = '''
      const float diel = fabsf(2.0f - ((x[c] + nonLin) / nonLin));
      float& i = z.flip ? z.iA[c] : z.iB[c];
      i = (i * (1.0f - (liir * diel))) + (x[c] * liir * diel);
      x[c] -= i;
      x[c] = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
      const float phat = sinf(x[c] * 1.57079633f);
      x[c] *= 1.2533141373155f;
      const float a = fabsf(x[c]);
      const float dist = sinf(x[c] * a) / (a == 0.0f ? 1.0f : a);
      x[c] = dist;
      if (density < 1.0f) x[c] = (d[c] * (1.0f - density)) + (dist * density);
      if (phattity > 0.0f) x[c] = (x[c] * (1.0f - phattity)) + (phat * phattity);
      float clamp = (z.b[c] - z.cc[c]) * 0.381966011250105f;
      clamp -= (z.a[c] - z.b[c]) * 0.6180339887498948482045f;
      clamp += x[c] - z.a[c];
      z.cc[c] = z.b[c]; z.b[c] = z.a[c]; z.a[c] = x[c];
      if (clamp > threshold) x[c] = z.b[c] + threshold;
      if (-clamp > threshold) x[c] = z.b[c] - threshold;
      z.a[c] = (z.a[c] * 0.381966011250105f) + (x[c] * 0.6180339887498948482045f);
      if (output < 1.0f) x[c] *= output;'''
DPRE = '''
    const float liir = iirAmount / overallscale;
    float density = drive * 2.0f, phattity = density - 1.0f;
    if (density > 1.0f) density = 1.0f; if (phattity < 0.0f) phattity = 0.0f;
    const float nonLin = 5.0f - density;'''
MODULES = [
dict(upstream='Channel8', prefix='awch8', mesures='§425',
  doc='a console channel: a highpass whose cutoff bends with the level, Console7’s saturation and a\n * fat sine past its middle, Slew3’s clamp — a Neve, an API or an SSL.',
  params=[('console','Console',0,2,0,1,{'options':['Neve','API','SSL']}), ('drive','Drive',0,1,0,0.01), ('output','Sortie',0,1,1,0.01)],
  fields='float iA[2], iB[2], a[2], b[2], cc[2]; bool flip;',
  pre='''
    const int ct = (int)console;
    const float iirAmount = ct == 1 ? 0.004096f : (ct == 2 ? 0.004913f : 0.005832f);
    const float threshold = ct == 1 ? 0.59969536f : (ct == 2 ? 0.84934656f : 0.33362176f);''' + DPRE,
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {''' + CORE + '''
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];'''),
dict(upstream='Channel9', prefix='awch9', mesures='§425',
  doc='Channel8 between two ultrasonic lowpasses tuned to each desk — a Neve, an API, an SSL, a Teac\n * or a Mackie.',
  params=[('console','Console',0,4,0,1,{'options':['Neve','API','SSL','Teac','Mackie']}), ('drive','Drive',0,1,0,0.01), ('output','Sortie',0,1,1,0.01)],
  helpers=DF1, fields='float iA[2], iB[2], a[2], b[2], cc[2], bqA[15], bqB[15]; bool flip;',
  pre='''
    const int ct = (int)console;
    static const float kIir[5] = {0.005832f, 0.004096f, 0.004913f, 0.009216f, 0.011449f};
    static const float kThr[5] = {0.33362176f, 0.59969536f, 0.84934656f, 0.149f, 0.092f};
    static const float kCut[5] = {28811.0f, 27216.0f, 23011.0f, 18544.0f, 19748.0f};
    const int ci = ct < 0 ? 0 : (ct > 4 ? 4 : ct);
    const float iirAmount = kIir[ci], threshold = kThr[ci];
    lpSet(z.bqA, kCut[ci] / s->rate, 1.618033988749894848204586f);
    lpSet(z.bqB, kCut[ci] / s->rate, 0.618033988749894848204586f);''' + DPRE,
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      if (z.bqA[0] < 0.49999f) x[c] = df1(x[c], z.bqA, c ? 11 : 7);''' + CORE + '''
      if (z.bqB[0] < 0.49999f) x[c] = df1(x[c], z.bqB, c ? 11 : 7);
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];'''),
]
