MODULES = [
dict(upstream='Floor', prefix='awflr', mesures='§426',
  doc='Floor: a sub-bass « floor » — five one-pole lowpasses in a row, each one’s lows taken out, sine-saturated and\n'
      ' * put back (the lowpass tighter on loud samples), then a Density-like sine drive.',
  params=[('floor','Plancher',0,1,0,0.01), ('drive','Drive',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float iir[2][5];',
  pre='''
    const float setting = floor * floor;
    float iirAmount = ((setting / 4.0f) / overallscale) * 2.0f;
    if (iirAmount > 1.0f) iirAmount = 1.0f;
    const float tight = -1.0f / 3.0f;
    const float gaintrim = 1.0f + (setting / 4.0f);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = dry;
      for (int k = 0; k < 5; k++) {
        float off = (1.0f + tight) + ((1.0f - fabsf(v)) * tight);
        if (off < 0.0f) off = 0.0f; if (off > 1.0f) off = 1.0f;
        z.iir[c][k] = (z.iir[c][k] * (1.0f - (off * iirAmount))) + (v * (off * iirAmount));
        const float lows = z.iir[c][k];
        v -= lows;
        float sat = lows < 0.0f ? -sinf(-lows * 1.5707963267949f) : (lows > 0.0f ? sinf(lows * 1.5707963267949f) : lows);
        v += sat;
        v *= gaintrim;
      }
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      float br = sinf(fabsf(v) * 1.57079633f) * 1.57079633f;
      br = sinf((fabsf(v) * (1.0f - drive)) + (br * drive));
      v = v > 0.0f ? (v * (1.0f - drive)) + (br * drive) : (v * (1.0f - drive)) - (br * drive);
      io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Srsly', prefix='awsrs', mesures='§426',
  doc='Srsly: a psychoacoustic stereo widener — resonant bandpasses shape the mid (2, 7 and 10 kHz), the side (3 and\n'
      ' * 5 kHz) and each side isolated from the mid (3 and 7 kHz), the result added inside a sine/arcsine frame.',
  params=[('center','Centre',0,1,0,0.01), ('space','Espace',0,1,0,0.01), ('level','Niveau',0,1,1,0.01),
          ('q','Q',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers='''
struct SrBp { float a0, b1, b2; };
static inline SrBp srBp(float f, float q) {
  SrBp c; const float K = tanf(3.14159265f * f);
  const float norm = 1.0f / (1.0f + K / q + K * K);
  c.a0 = K / q * norm; c.b1 = 2.0f * (K * K - 1.0f) * norm; c.b2 = (1.0f - K / q + K * K) * norm;
  return c;
}
static inline float srRun(const SrBp& c, float* s, float x) {
  const float t = (x * c.a0) + s[0];
  s[0] = (-t * c.b1) + s[1];
  s[1] = (x * -c.a0) - (t * c.b2);
  return t;
}''',
  fields='float m2[2], m7[2], m10[2], s3[2], s5[2], l3[2], l7[2], r3[2], r7[2];',
  pre='''
    float sr = s->rate; if (sr < 22000.0f) sr = 22000.0f;
    const float qq = q + 0.25f;
    const float fM = (15.0f - (center * 10.0f)) * qq, fS = (21.0f - (space * 15.0f)) * qq;
    const SrBp M2 = srBp(2000.0f / sr, fM * 0.25f), M7 = srBp(7000.0f / sr, fM), M10 = srBp(10000.0f / sr, fM);
    const SrBp S3 = srBp(3000.0f / sr, fM), S5 = srBp(5000.0f / sr, fM);
    const SrBp B3 = srBp(3000.0f / sr, fS), B7 = srBp(7000.0f / sr, fS);
    const float depthM = center * center * 2.0f, depthS = space * space * 2.0f;''',
  body='''
    const float dl = l, dr = r;
    const float sl = sinf(l), sr2 = sinf(r);
    float mid = sl + sr2;
    const float rawmid = mid * 0.5f;
    float side = sl - sr2;
    const float boostside = side * depthS;
    const float m2v = srRun(M2, z.m2, mid);
    const float m7v = -srRun(M7, z.m7, mid) * 2.0f;
    const float m10v = -srRun(M10, z.m10, mid) * 2.0f;
    const float s3v = srRun(S3, z.s3, side) * 2.0f;
    const float s5v = -srRun(S5, z.s5, side) * 5.0f;
    mid = (m2v + m7v + m10v) * depthM;
    side = (s3v + s5v + boostside) * depthS;
    const float isoL = sl - rawmid, isoR = sr2 - rawmid;
    const float L3 = srRun(B3, z.l3, isoL), R3 = srRun(B3, z.r3, isoR);
    const float L7 = srRun(B7, z.l7, isoL) * 3.0f, R7 = srRun(B7, z.r7, isoR) * 3.0f;
    float ol = sl + ((mid + side) / 2.0f) + ((L3 + L7) * depthS);
    float orr = sr2 + ((mid - side) / 2.0f) + ((R3 + R7) * depthS);
    if (level < 1.0f) { ol *= level; orr *= level; }
    if (ol > 1.0f) ol = 1.0f; if (ol < -1.0f) ol = -1.0f;
    if (orr > 1.0f) orr = 1.0f; if (orr < -1.0f) orr = -1.0f;
    l = (asinf(ol) * dry_wet) + (dl * (1.0f - dry_wet));
    r = (asinf(orr) * dry_wet) + (dr * (1.0f - dry_wet));'''),
]
