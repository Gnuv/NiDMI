SEQ = '''
// SmoothEQ: a lowpass TDF2 biquad (k: a0 a1 a2 b1 b2; m: s1 s2).
static inline float lp2(const float* k, float* m, float x) {
  const float o = (x * k[0]) + m[0];
  m[0] = (x * k[1]) - (o * k[3]) + m[1];
  m[1] = (x * k[2]) - (o * k[4]);
  return o;
}
static inline void lpCoef(float* k, float f, float q) {
  if (f < 0.00025f) f = 0.00025f;
  if (f > 0.4999f) f = 0.4999f;
  const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
  k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0]; k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
}'''
MODULES = [
dict(upstream='Pafnuty2', prefix='awpaf2', mesures='§426',
  doc='Pafnuty2: harmonics two to ten added by Chebyshev polynomials, each with its own signed amount, the sum blended\n'
      ' * in (or out: « Mélange » is bipolar). The polynomials read the input clamped to ±1, where they are defined.',
  params=[('h2','2e',0,1,0.5,0.01), ('h3','3e',0,1,0.5,0.01), ('h4','4e',0,1,0.5,0.01), ('h5','5e',0,1,0.5,0.01),
          ('h6','6e',0,1,0.5,0.01), ('h7','7e',0,1,0.5,0.01), ('h8','8e',0,1,0.5,0.01), ('h9','9e',0,1,0.5,0.01),
          ('h10','10e',0,1,0.5,0.01), ('amount','Inv/Mélange',0,1,0.5,0.01)],
  pre='''
    float g[11];
    const float sc[11] = {0, 0, 1.0f, -0.60f, -0.60f, 0.45f, 0.45f, -0.38f, -0.38f, 0.35f, 0.35f};
    const float pv[11] = {0, 0, h2, h3, h4, h5, h6, h7, h8, h9, h10};
    for (int i = 2; i <= 10; i++) { const float v = ((pv[i] * 2.0f) - 1.0f) * sc[i]; g[i] = v * fabsf(v); }
    float amt = (amount * 2.0f) - 1.0f; amt = amt * fabsf(amt);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float x = io[c]; if (x > 1.0f) x = 1.0f; if (x < -1.0f) x = -1.0f;
      const float p2 = x * x, p3 = p2 * x, p4 = p3 * x, p5 = p4 * x, p6 = p5 * x, p7 = p6 * x, p8 = p7 * x, p9 = p8 * x, p10 = p9 * x;
      float e = 0.0f;
      e += (2.0f * p2) * g[2];
      e += ((4.0f * p3) - (3.0f * x)) * g[3];
      e += ((8.0f * p4) - (8.0f * p2)) * g[4];
      e += ((16.0f * p5) - (20.0f * p3) + (5.0f * x)) * g[5];
      e += ((32.0f * p6) - (48.0f * p4) + (18.0f * p2)) * g[6];
      e += ((64.0f * p7) - (112.0f * p5) + (56.0f * p3) - (7.0f * x)) * g[7];
      e += ((128.0f * p8) - (256.0f * p6) + (160.0f * p4) - (32.0f * p2)) * g[8];
      e += ((256.0f * p9) - (576.0f * p7) + (432.0f * p5) - (120.0f * p3) + (9.0f * x)) * g[9];
      e += ((512.0f * p10) - (1280.0f * p8) + (1120.0f * p6) - (400.0f * p4) + (50.0f * p2)) * g[10];
      io[c] += e * amt;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='SmoothEQ', prefix='awseq', mesures='§426',
  doc='SmoothEQ: a three-band EQ split three times by Bessel lowpasses (two crossovers, each a cascade of three\n'
      ' * biquads), the bands re-weighted after each split — gentle, phase-coherent shelving.',
  params=[('high','Aigus',0,1,0.5,0.01), ('mid','Médiums',0,1,0.5,0.01), ('low','Graves',0,1,0.5,0.01),
          ('xover_h','Coupure haute',0,1,0.6,0.01), ('xover_l','Coupure basse',0,1,0.4,0.01)],
  helpers=SEQ,
  fields='float k[6][5]; float m[6][2][2];',
  pre='''
    const float tg = high * 2.0f, mg = mid * 2.0f, bg = low * 2.0f;
    const float fh = xover_h * xover_h * (0.25f / overallscale), fl = xover_l * xover_l * xover_l * xover_l * (0.25f / overallscale);
    static constexpr float MUL[3] = {1.9047076123f, 1.68916826762f, 1.60391912877f};
    static constexpr float Q[3] = {1.02331395383f, 0.611194546878f, 0.510317824749f};
    for (int i = 0; i < 3; i++) { lpCoef(z.k[i], fh * MUL[i], Q[i]); lpCoef(z.k[3 + i], fl * MUL[i], Q[i]); }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float t = io[c];
      for (int i = 0; i < 3; i++) {
        float m = lp2(z.k[i], z.m[i][c], t); t -= m;
        const float b = lp2(z.k[3 + i], z.m[3 + i][c], m); m -= b;
        t = (b * bg) + (m * mg) + (t * tg);
      }
      io[c] = t;
    }
    l = io[0]; r = io[1];'''),
]
