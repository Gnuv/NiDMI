LPH = '''
struct Lp2 { float a0, a1, a2, b1, b2; };
static inline Lp2 lp2Make(float f, float q) {
  Lp2 c; const float K = tanf(3.14159265f * f);
  const float norm = 1.0f / (1.0f + K / q + K * K);
  c.a0 = K * K * norm; c.a1 = 2.0f * c.a0; c.a2 = c.a0;
  c.b1 = 2.0f * (K * K - 1.0f) * norm; c.b2 = (1.0f - K / q + K * K) * norm;
  return c;
}'''
MODULES = [
dict(upstream='Dirt', prefix='awdirt', mesures='§426',
  doc='Dirt: a gentle highpass, then seven Butterworth-tuned lowpass stages with a soft square-law clip between each,\n'
      ' * the gain (Gain) pushing every stage a little harder.',
  params=[('gain','Gain',0,1,0.1,0.01), ('lowpass','Passe-bas',0,1,1,0.01), ('highpass','Passe-haut',0,1,0,0.01),
          ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Each square-law stage is fed within ±1 (upstream: unbounded, it turns over past ±2 and ran away), its biquads are direct form I and its cutoff glides block by block (upstream: transposed II, set at once — a cutoff jumping back and forth pumped it without bound).',
  helpers=LPH + '''
static inline float tdf2(const Lp2& c, float* s, float x) {
  const float o = (c.a0 * x) + (c.a1 * s[0]) + (c.a2 * s[1]) - (c.b1 * s[2]) - (c.b2 * s[3]);
  s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = o;
  return o;
}''',
  fields='float st[7][2][4]; float iir[2]; float cut;',
  pre='''
    const float ig = 1.0f - gain;
    const float inTrim = (1.0f - (ig * ig)) + 1.0f;
    float cutoff = (lowpass * 25000.0f) / s->rate;
    if (cutoff > 0.49f) cutoff = 0.49f; if (cutoff < 0.001f) cutoff = 0.001f;
    float iirAmount = highpass * highpass * highpass * 0.5f;
    if (iirAmount < 0.00000001f) iirAmount = 0.00000001f;
    iirAmount /= overallscale;
    if (z.cut <= 0.0f) z.cut = cutoff;
    z.cut *= powf(cutoff / z.cut, 0.1f);
    cutoff = z.cut;
    static const float RESO[7] = {4.46570214f, 1.51387132f, 0.93979296f, 0.70710678f, 0.59051105f, 0.52972649f, 0.50316379f};
    Lp2 f[7];
    for (int i = 0; i < 7; i++) f[i] = lp2Make(cutoff, RESO[i]);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      z.iir[c] = (z.iir[c] * (1.0f - iirAmount)) + (dry * iirAmount);
      float v = dry - z.iir[c];
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      for (int i = 0; i < 7; i++) {
        v = tdf2(f[i], z.st[i][c], v);
        if (i < 6) { if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f; v = (v - (v * fabsf(v) * 0.5f)) * inTrim; }
      }
      io[c] = (v * dry_wet * output) + (dry * (1.0f - dry_wet));
    }
    l = io[0]; r = io[1];'''),
dict(upstream='MackEQ', prefix='awmack', mesures='§426',
  doc='MackEQ: a small-desk EQ — a trimmed input through a 19 kHz lowpass and a fifth-power clip, then bass and treble\n'
      ' * split off by one-pole filters, each boosted and clipped on its own, summed and driven through two more\n'
      ' * lowpass-and-clip stages.',
  params=[('trim','Trim',0,1,0.1,0.01), ('hi','Aigus',0,1,0.5,0.01), ('lo','Graves',0,1,0.5,0.01),
          ('gain','Gain',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers=LPH + '''
static inline float df1(const Lp2& c, float* s, float x) {
  const float o = (c.a0 * x) + (c.a1 * s[0]) + (c.a2 * s[1]) - (c.b1 * s[2]) - (c.b2 * s[3]);
  s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = o;
  return o;
}
static inline float mackClip(float v) {
  if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
  const float v2 = v * v;
  return v - (v2 * v2 * v * 0.1768f);
}''',
  fields='float bq[4][2][4]; float iir[2][6];',
  pre='''
    float inTrim = trim * 10.0f; inTrim *= inTrim;
    const float gainHigh = hi * hi * 4.0f, outHigh = sqrtf(hi);
    const float gainBass = lo * lo * 4.0f, outBass = sqrtf(lo);
    const float aA = 0.001860867f / overallscale, aB = 0.000287496f / overallscale;
    const float bm = 0.159f / overallscale, mh = 0.236f / overallscale;
    const float fq = 19160.0f / s->rate;
    const Lp2 f[4] = {lp2Make(fq, 0.431684981684982f), lp2Make(fq, 1.1582298f),
                      lp2Make(fq, 0.657027382751269f), lp2Make(fq, 1.076210852946577f)};''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float* ii = z.iir[c];
      ii[0] = (ii[0] * (1.0f - aA)) + (dry * aA);
      float v = (dry - ii[0]) * inTrim;
      v = mackClip(df1(f[0], z.bq[0][c], v));
      v = df1(f[1], z.bq[1][c], v);
      ii[1] = (ii[1] * (1.0f - aB)) + (v * aB);
      v -= ii[1];
      ii[2] = (ii[2] * (1.0f - bm)) + (v * bm);
      float bass = ii[2];
      float midS = v - bass;
      bass = mackClip(bass * gainBass);
      ii[3] = (ii[3] * (1.0f - bm)) + (bass * bm);
      bass = ii[3];
      ii[4] = (ii[4] * (1.0f - mh)) + (midS * mh);
      float high = midS - ii[4];
      midS = ii[4];
      ii[5] = (ii[5] * (1.0f - mh)) + (high * mh);
      high -= ii[5];
      high = mackClip(high * gainHigh);
      v = ((bass * outBass) + midS + (high * outHigh)) * 4.0f;
      v = mackClip(df1(f[2], z.bq[2][c], v));
      v = df1(f[3], z.bq[3][c], v) * gain;
      io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
    }
    l = io[0]; r = io[1];'''),
]
