TAPE = '''
static inline float tapeSat(float x) {   // Airwindows' TapeHack: a Taylor series of sin, clamped where it turns back
  if (x > 2.305929007734908f) x = 2.305929007734908f; if (x < -2.305929007734908f) x = -2.305929007734908f;
  const float a2 = x * x;
  float e = x * a2; x -= e / 6.0f;
  e *= a2; x += e / 69.0f;
  e *= a2; x -= e / 2530.08f;
  e *= a2; x += e / 224985.6f;
  e *= a2; x -= e / 9979200.0f;
  return x;
}'''
MODULES = [
dict(upstream='DeBess', prefix='awdbs', mesures='§420',
  doc='a de-esser that hears an « s » as slews of slews multiplied together — it leaves the rest\n * of the sound alone; « Écoute » plays only what it takes away.',
  notes='As upstream, its second filter set tests the first set’s ratio — kept.',
  params=[('intense','Intensité',0,1,0,0.01),('sharp','Netteté',0,1,0.5,0.01),('depth','Profondeur',0,1,0.5,0.01),('filter','Filtre',0,1,0.5,0.01),
          ('sense','Écoute',0,1,0,1,{'options':['Non','Oui']})],
  fields='float s[2][41], m[2][41]; float ratioA[2], ratioB[2], iirA[2], iirB[2]; bool flip;',
  clear='z.ratioA[0] = z.ratioA[1] = z.ratioB[0] = z.ratioB[1] = 1.0f;',
  helpers='''
static inline float detect(float x, float* s, float* m, int sharp, float intensity) {
  s[0] = x;
  for (int k = sharp; k > 0; k--) s[k] = s[k - 1];
  m[1] = (s[1] - s[2]) * ((s[1] - s[2]) / 1.3f);
  for (int k = sharp - 1; k > 1; k--) m[k] = (s[k] - s[k + 1]) * ((s[k - 1] - s[k]) / 1.3f);
  const float sh2 = (float)(sharp * sharp);
  float v = fabsf(m[1] - m[2]) * sh2;
  for (int k = sharp - 1; k > 0; k--) { const float mult = fabsf(m[k] - m[k + 1]) * sh2; if (mult < 1.0f) v *= mult; }
  v = 1.0f + intensity * intensity * v;
  return v > intensity ? intensity : v;
}''',
  pre='''
    const float intensity = powf(intense, 5.0f) * (8192.0f / overallscale);
    int sharpness = (int)(sharp * 40.0f); if (sharpness < 2) sharpness = 2;
    const float speed = 0.1f / (float)sharpness;
    const float dep = 1.0f / (depth + 0.0001f);''',
  body='''
    const float dryL = l, dryR = r;
    float x[2] = {l, r};
    float sn[2] = {detect(l, z.s[0], z.m[0], sharpness, intensity), detect(r, z.s[1], z.m[1], sharpness, intensity)};
    for (int k = 0; k < 2; k++) {
      if (z.flip) {
        z.iirA[k] = z.iirA[k] * (1.0f - filter) + x[k] * filter;
        z.ratioA[k] = z.ratioA[k] * (1.0f - speed) + sn[k] * speed;
        if (z.ratioA[k] > dep) z.ratioA[k] = dep;
        if (z.ratioA[k] > 1.0f) x[k] = z.iirA[k] + (x[k] - z.iirA[k]) / z.ratioA[k];
      } else {
        z.iirB[k] = z.iirB[k] * (1.0f - filter) + x[k] * filter;
        z.ratioB[k] = z.ratioB[k] * (1.0f - speed) + sn[k] * speed;
        if (z.ratioB[k] > dep) z.ratioB[k] = dep;
        if (z.ratioA[k] > 1.0f) x[k] = z.iirB[k] + (x[k] - z.iirB[k]) / z.ratioB[k];
      }
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];
    if (sense > 0.49999f) { l = dryL - l; r = dryR - r; }'''),
dict(upstream='DeBez', prefix='awdbz', mesures='§420',
  doc='a sample-rate and bit-depth reducer rebuilt by Bézier curves — « DeBez » left of centre steps\n * to exact divisions, right of it glides; « DeRez » below the middle rounds (a gate on quiet sounds); the\n * last knob goes from inverted to wet.',
  params=[('debez','DeBez',0,1,0.5,0.01),('derez','DeRez',0,1,0.5,0.01),('inv_wet','Inversé/Mélange',-1,1,1,0.01)],
  fields='float A[2], B[2], C[2], samp[2], avgIn[2], avgOut[2]; float cycle; float rezA, rezB, bitA, bitB, wetA, wetB;',
  clear='z.cycle = 1.0f; z.rezA = z.rezB = 0.5f; z.bitA = z.bitB = 0.5f; z.wetA = z.wetB = 1.0f;',
  pre='''
    z.rezA = z.rezB; z.rezB = debez * 2.0f;
    z.bitA = z.bitB; z.bitB = derez * 2.0f;
    z.wetA = z.wetB; z.wetB = inv_wet + 1.0f;      // upstream: C·2, its knob 0..1
    bool stepped = true;
    if (z.rezB > 1.0f) { stepped = false; z.rezB = 1.0f - (z.rezB - 1.0f); }
    float rb = z.rezB * z.rezB * z.rezB; rb = rb < 0.0005f ? 0.0005f : (rb > 1.0f ? 1.0f : rb);
    z.rezB = rb;
    const int frac = (int)(1.0f / z.rezB);
    float trim = (float)frac / (frac + 1.0f);
    if (stepped) { z.rezB = 1.0f / frac; trim = 1.0f - z.rezB * trim; }
    else trim = 1.0f - powf(z.rezB * 0.5f, 1.0f / (z.rezB * 0.5f));''',
  body='''
    const float dryL = l, dryR = r;
    const float t = (float)(frames - 1 - i) / (float)frames;
    const float rez = z.rezA * t + z.rezB * (1.0f - t);
    float bit = z.bitA * t + z.bitB * (1.0f - t) - 1.0f;
    float wet = z.wetA * t + z.wetB * (1.0f - t) - 1.0f;
    float dry = 1.0f - wet;
    if (wet > 1.0f) wet = 1.0f; if (wet < -1.0f) wet = -1.0f;
    if (dry > 1.0f) dry = 1.0f; if (dry < 0.0f) dry = 0.0f;
    z.cycle += rez;
    z.samp[0] += l * rez; z.samp[1] += r * rez;
    if (z.cycle > 1.0f) {
      if (stepped) z.cycle = 0.0f; else z.cycle -= 1.0f;
      const bool crushGate = bit < 0.0f;
      bit = 1.0f - fabsf(bit);
      bit = bit * 16.0f; bit = bit < 0.5f ? 0.5f : (bit > 16.0f ? 16.0f : bit);
      const float bitFactor = exp2f(bit);
      for (int k = 0; k < 2; k++) {
        float v = (z.samp[k] + z.avgIn[k]) * 0.5f;
        z.avgIn[k] = z.samp[k];
        v = floorf(v * bitFactor + (crushGate ? 0.5f / bitFactor : 0.0f)) / bitFactor;
        z.C[k] = z.B[k]; z.B[k] = z.A[k]; z.A[k] = v; z.samp[k] = 0.0f;
      }
    }
    const float X = z.cycle * trim;
    float o[2];
    for (int k = 0; k < 2; k++) {
      const float CB = z.C[k] * (1.0f - X) + z.B[k] * X;
      const float BA = z.B[k] * (1.0f - X) + z.A[k] * X;
      const float CBA = (z.B[k] + CB * (1.0f - X) + BA * X) * 0.125f;
      o[k] = CBA + z.avgOut[k]; z.avgOut[k] = CBA;
    }
    l = wet * o[0] + dry * dryL;
    r = wet * o[1] + dry * dryR;'''),
dict(upstream='Discontapeity', prefix='awdct', mesures='§420',
  doc='the discontinuity of air at loud levels — a delay whose length follows the level (a\n * Doppler of the loud parts), then a tape saturation. One knob, « Plus ».',
  notes='Its delay index wraps safely (upstream reads one sample before its buffer at the longest delay).',
  params=[('more','Plus',0,1,0,0.01)],
  fields='float buf[2][261]; float pos[2]; int x[2];',
  clear='z.x[0] = z.x[1] = 1;',
  helpers=TAPE + '''
static inline float side(float v, float* b, float& pos, int& x, float disc, float hack) {
  constexpr int N = 256;
  v *= disc;
  b[x] = v; pos *= 0.5f; pos += fabsf(v * (v * 0.25f - 0.5f) * 0.5f);
  if (pos > 1.0f) pos = 1.0f;
  int d = (int)floorf(pos * N);
  const float fr = pos * N - d;
  int k = x - d; while (k < 0) k += N;
  v = b[k] * (1.0f - fr);
  k = x - d - 1; while (k < 0) k += N;
  v += b[k] * fr;
  x++; if (x < 0 || x >= N) x = 0;
  v /= disc;
  return tapeSat(v * hack) * 0.9239f;
}''',
  pre='''
    float disc = powf(more * 0.42f, 3.0f) * overallscale; if (disc < 0.00001f) disc = 0.00001f;
    const float hack = more * 1.4152481f + 1.2f;''',
  body='''
    l = side(l, z.buf[0], z.pos[0], z.x[0], disc, hack);
    r = side(r, z.buf[1], z.pos[1], z.x[1], disc, hack);'''),
dict(upstream='TapeHack2', prefix='awth2', mesures='§420',
  doc='a tape saturation that darkens where the sound moves fast — averages of 2 to 32 samples\n * (more at high rates) blended in by the slew, before and after the saturation.',
  params=[('input','Entrée',0,1,0.1,0.01),('output','Sortie',0,1,1,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  fields='float avg[2][5][32], post[2][5][32]; float lastDark[2]; int avgPos;',
  helpers=TAPE + '''
static inline float dark(float v, float (*a)[32], int spacing, int pos) {
  static const int SIZES[5] = {32, 16, 8, 4, 2};
  for (int b = 0; b < 5; b++) {
    const int n = SIZES[b];
    if (spacing > n - 1) {
      a[b][pos % n] = v;
      v = 0.0f;
      for (int k = 0; k < n; k++) v += a[b][k];
      v /= (float)n;
    }
  }
  return v;
}''',
  pre='''
    int spacing = (int)floorf(overallscale * 2.0f); if (spacing < 2) spacing = 2; if (spacing > 32) spacing = 32;
    const float inputGain = input * 10.0f;
    const float outputGain = output * 0.9239f;''',
  body='''
    if (z.avgPos > 31) z.avgPos = 0;
    float x[2] = {l, r};
    for (int k = 0; k < 2; k++) {
      const float dry = x[k];
      float v = x[k] * inputGain;
      const float d = dark(v, z.avg[k], spacing, z.avgPos);
      float slew = fabsf(z.lastDark[k] - v) * 0.12f * overallscale; if (slew > 1.0f) slew = 1.0f;
      slew = 1.0f - (1.0f - slew * 1.0f - slew);      // as written upstream: twice the slew
      v = v * (1.0f - slew) + d * slew;
      z.lastDark[k] = d;
      v = tapeSat(v);
      const float d2 = dark(v, z.post[k], spacing, z.avgPos);
      v = v * (1.0f - slew) + d2 * slew;
      x[k] = v * outputGain * dry_wet + dry * (1.0f - dry_wet);
    }
    z.avgPos++;
    l = x[0]; r = x[1];'''),
]
