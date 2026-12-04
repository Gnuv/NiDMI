def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
WET = ('dry_wet','Mélange',0,1,1,0.01)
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
MODULES = [
dict(upstream='Slew3', prefix='aws3', mesures='§425',
  doc='a slew clipper that looks two samples back, its memory half smoothed — gentler on what it\n * clamps than Slew.',
  params=[('clamping','Limitation',0,1,0,0.01)],
  fields='float a[2], b[2], c[2];',
  pre='''
    const float threshold = powf(1.0f - clamping, 4.0f) / overallscale;''',
  body='''
    float x[2] = {l, r};
    for (int k = 0; k < 2; k++) {
      float clamp = (z.b[k] - z.c[k]) * 0.381966011250105f;
      clamp -= (z.a[k] - z.b[k]) * 0.6180339887498948482045f;
      clamp += x[k] - z.a[k];
      z.c[k] = z.b[k]; z.b[k] = z.a[k]; z.a[k] = x[k];
      if (clamp > threshold) x[k] = z.b[k] + threshold;
      if (-clamp > threshold) x[k] = z.b[k] - threshold;
      z.a[k] = (z.a[k] * 0.381966011250105f) + (x[k] * 0.6180339887498948482045f);
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Coils', prefix='awcoi', mesures='§425',
  doc='the saturation of a transformer’s core: a 600 Hz bandpass, and what lies outside it bent\n * through an offset sine — « core DC » sets the asymmetry.',
  params=[('saturate','Saturation',0,1,0,0.01), ('core_dc','Core DC',-1,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its core DC says −1 to 1 directly (upstream: 0-1, ×2 − 1).',
  fields='float fig[2][9];',
  pre='''
    float boost = 1.0f - saturate * saturate; if (boost < 0.001f) boost = 0.001f;
    const float sinOffset = sinf(core_dc);
    const float fq = 600.0f / s->rate, rq = 0.023f;
    const float K = tanf(3.14159265f * fq); const float norm = 1.0f / (1.0f + K / rq + K * K);
    const float a0 = K / rq * norm, a2 = -a0, b1 = 2.0f * (K * K - 1.0f) * norm, b2 = (1.0f - K / rq + K * K) * norm;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* f = z.fig[c];
      const float t = (x[c] * a0) + f[7];
      f[7] = -(t * b1) + f[8];
      f[8] = (x[c] * a2) - (t * b2);
      x[c] = t + ((sinf(((d[c] - t) / boost) + core_dc) - sinOffset) * boost);
      if (dry_wet != 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
    }
    l = x[0]; r = x[1];'''),
dict(upstream='UltrasonicMed', prefix='awusm', mesures='§425',
  doc='two ultrasonic lowpasses in series (21 and 20 kHz below 88 kHz), a steeper guard against what\n * folds back.',
  params=[WET], notes='Upstream has no control: « Mélange » is added (a module needs one).',
  helpers=DF1, fields='float bA[15], bB[15];',
  pre='''
    lpSet(z.bA, (s->rate < 88000.0f ? 21000.0f : 24000.0f) / s->rate, 0.70710678f);
    lpSet(z.bB, (s->rate < 88000.0f ? 20000.0f : 22000.0f) / s->rate, 0.70710678f);''',
  body=mixed('''
    l = df1(df1(l, z.bA, 7), z.bB, 7); r = df1(df1(r, z.bA, 11), z.bB, 11);''')),
dict(upstream='Fracture', prefix='awfra', mesures='§425',
  doc='a wavefolder: the level through a sine stretched over one to three half-turns — the harder you\n * drive, the more it folds.',
  params=[('drive','Drive',0,4,1,0.01), ('fracture','Fracture',1,3,2,1), ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its drive says 0 to 4 and its fracture 1 to 3 directly (upstream: 0-1).',
  pre='''
    const float density = drive * fabsf(drive);
    const float frac = floorf(fracture) * 3.14159265358979f;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      x[c] *= density;
      float b = fabsf(x[c]) * frac; if (b > frac) b = frac;
      b = sinf(b);
      x[c] = (x[c] > 0.0f ? b : -b) * output;
      x[c] = d[c] * (1.0f - dry_wet) + x[c] * dry_wet;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='PowerSag2', prefix='awps2', mesures='§425',
  doc='the sag of a power supply: a long running sum of the level pulls the gain down after loud\n * passages — inverted, only what it took away.',
  params=[('range','Durée',0,1,0.3,0.01), ('inv_wet','Inv/Mélange',-1,1,0,0.01)],
  notes='Its last knob says −1 to 1 directly (upstream: 0-1, ×2 − 1).',
  fields='float dL[16386], dR[16386], ctl[2]; int gc;',
  pre='''
    const float depth = range * range * range * range;
    const int offset = (int)(depth * 16383.0f) + 1;
    const float sq = sqrtf((float)offset);''',
  body='''
    if (z.gc < 0 || z.gc > 16384) z.gc = 16384;
    float x[2] = {l, r}; float d[2] = {l, r};
    float* buf[2] = {z.dL, z.dR};
    int at = z.gc + offset; if (at > 16384) at -= 16384;
    for (int c = 0; c < 2; c++) {
      buf[c][z.gc] = fabsf(x[c]);
      z.ctl[c] += buf[c][z.gc];
      z.ctl[c] -= buf[c][at];
      if (z.ctl[c] > offset) z.ctl[c] = (float)offset; if (z.ctl[c] < 0.0f) z.ctl[c] = 0.0f;
      const float burst = x[c] * (z.ctl[c] / sq);
      float clamp = x[c] / (burst == 0.0f ? 1.0f : burst);
      if (clamp > 1.0f) clamp = 1.0f; if (clamp < 0.0f) clamp = 0.0f;
      x[c] *= clamp;
      const float diff = d[c] - x[c];
      if (inv_wet < 0.0f) d[c] *= (inv_wet + 1.0f);
      x[c] = d[c] - (diff * inv_wet);
    }
    z.gc--;
    l = x[0]; r = x[1];'''),
dict(upstream='PurestWarm2', prefix='awpw2', mesures='§425',
  doc='PurestWarm with a knob for each half of the wave: how far a sine bends the positive side, how\n * far the negative — after an ultrasonic lowpass.',
  params=[('pos','Sec/Positif',0,1,0,0.01), ('neg','Sec/Négatif',0,1,0,0.01)],
  notes='Its lowpass keeps its state from block to block (upstream clears it at each block: a click every block).',
  fields='float f[5], sL[2], sR[2];',
  pre='''
    { float cutoff = 25000.0f / s->rate; if (cutoff > 0.49f) cutoff = 0.49f;
      const float K = tanf(3.14159265f * cutoff); const float q = 0.70710678f; const float norm = 1.0f / (1.0f + K / q + K * K);
      z.f[0] = K * K * norm; z.f[1] = 2.0f * z.f[0]; z.f[2] = z.f[0]; z.f[3] = 2.0f * (K * K - 1.0f) * norm; z.f[4] = (1.0f - K / q + K * K) * norm; }''',
  helpers='''
static inline float pw2(float x, const float* f, float* st, float pos, float neg) {
  const float y = x * f[0] + st[0];
  st[0] = x * f[1] - y * f[3] + st[1];
  st[1] = x * f[2] - y * f[4];
  x = y;
  if (x > 0.0f) x = (sinf(x * 1.57079634f * pos) / 1.57079634f) + (x * (1.0f - pos));
  if (x < 0.0f) x = (sinf(x * 1.57079634f * neg) / 1.57079634f) + (x * (1.0f - neg));
  return x;
}''',
  body='''
    l = pw2(l, z.f, z.sL, pos, neg); r = pw2(r, z.f, z.sR, pos, neg);'''),
dict(upstream='TapeHack', prefix='awthk', mesures='§425',
  doc='the saturation of tape as a sine’s series, clipped where it turns: an input that slams it,\n * an output that sets it back.',
  params=[('input','Entrée',0,1,0.1,0.01), ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers='''
static inline float thk(float x) {
  x = x > 2.305929007734908f ? 2.305929007734908f : (x < -2.305929007734908f ? -2.305929007734908f : x);
  const float a2 = x * x; float e = x * a2;
  x -= e / 6.0f; e *= a2; x += e / 69.0f; e *= a2; x -= e / 2530.08f; e *= a2; x += e / 224985.6f; e *= a2; x -= e / 9979200.0f;
  return x;
}''',
  pre='''
    const float inputGain = input * 10.0f, outputGain = output * 0.9239f;''',
  body='''
    const float dryL = l, dryR = r;
    l = thk(l * inputGain) * outputGain * dry_wet + dryL * (1.0f - dry_wet);
    r = thk(r * inputGain) * outputGain * dry_wet + dryR * (1.0f - dry_wet);'''),
]
