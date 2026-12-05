MODULES = [
dict(upstream='Pop', prefix='awpop', mesures='§426',
  doc='Pop: a punchy « mu » compressor — the gain reads the quietest of the last six samples, two interleaved followers\n'
      ' * squared, a sine-curve clip blended by the gain, and a short delay that thickens the input as it compresses.',
  params=[('intensity','Intensité',0,1,0.3,0.01), ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float d[2][10000]; float prev[2][5]; float sp[2][2], co[2][2]; float thicken[2]; int delay; bool flip, init;',
  notes='80 KB of state (two delays of 10 000 samples, as upstream), in PSRAM.',
  pre='''
    const float hgo = intensity * intensity * 0.023f;
    const float inv = 1.0f - intensity;
    const float threshold = 1.001f - (1.0f - (inv * inv * inv * inv * inv));
    const float mk = sqrtf(1.0f / threshold);
    const float release = ((intensity * 100000.0f) + 300000.0f) / overallscale;
    int maxdelay = (int)(1450.0f * overallscale); if (maxdelay > 9999) maxdelay = 9999;
    const float fastest = sqrtf(release);
    if (!z.init) { for (int c = 0; c < 2; c++) { z.thicken[c] = 1.0f; for (int a = 0; a < 2; a++) { z.sp[c][a] = 10000.0f; z.co[c][a] = 1.0f; } } z.init = true; }''',
  body='''
    const int f = z.flip ? 0 : 1;
    const int wr = z.delay;
    z.delay--;
    if (z.delay < 0 || z.delay > maxdelay) z.delay = maxdelay;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = io[c];
      z.d[c][wr < 0 || wr > 9999 ? 0 : wr] = v;
      v = (v * z.thicken[c]) + (z.d[c][z.delay] * (1.0f - z.thicken[c]));
      float* p = z.prev[c];
      float low = v;
      if (fabsf(v) > fabsf(p[0])) low = p[0];
      if (fabsf(low) > fabsf(p[1])) low = (low + p[1]) / 1.99f;
      if (fabsf(low) > fabsf(p[2])) low = (low + p[2]) / 1.98f;
      if (fabsf(low) > fabsf(p[3])) low = (low + p[3]) / 1.97f;
      if (fabsf(low) > fabsf(p[4])) low = (low + p[4]) / 1.96f;
      p[4] = p[3]; p[3] = p[2]; p[2] = p[1]; p[1] = p[0]; p[0] = v;
      v *= mk;
      float punch = 0.95f - fabsf(v * 0.08f); if (punch < 0.65f) punch = 0.65f;
      float& s_ = z.sp[c][f]; float& k = z.co[c][f];
      if (fabsf(low) > threshold) {
        const float vary = threshold / fabsf(low);
        const float att = sqrtf(fabsf(s_));
        k = ((k * (att - 1.0f)) + (vary < threshold ? threshold : vary)) / att;
      } else {
        const float q = s_ * s_;
        k = ((k * (q - 1.0f)) + 1.0f) / q;
      }
      s_ = ((s_ * (s_ - 1.0f)) + fabsf(low * release) + fastest) / s_;
      const float coef = hgo + (k * k);
      v *= coef;
      z.thicken[c] = (1.0f - dry_wet) + (dry_wet * ((coef / 5.0f) + punch));
      float br = fabsf(v); if (br > 1.2533141373155f) br = 1.2533141373155f;
      br = br == 0.0f ? 0.0f : sinf(br * br) / br;
      v = v > 0.0f ? (v * coef) + (br * (1.0f - coef)) : (v * coef) - (br * (1.0f - coef));
      v *= output;
      io[c] = dry_wet < 1.0f ? (dry * (1.0f - dry_wet)) + (v * dry_wet) : v;
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
dict(upstream='Air', prefix='awair', mesures='§426',
  doc='Air: three « taps » of brightness — each a pair of even/odd difference accumulators running at 1, 1/2 and 1/3 of\n'
      ' * the rate (around 22, 11 and 15 kHz at 44.1), each boosted or cut by its own bipolar control; « Q » how much they\n'
      ' * ring.',
  params=[('hi','Prise 22k',0,1,0.5,0.01), ('triplet','Prise 15k',0,1,0.5,0.01), ('air','Prise 11k',0,1,0.5,0.01),
          ('filter_q','Q',0,1,0,0.01), ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers='''
// One air tap: an even/odd pair of accumulators of the difference from the last sample it saw.
static inline float airTap(float* t, float v, bool even, float intensity, float q) {
  float f = t[0] - v;                // t: prev, even, odd
  if (even) { t[1] += f; t[2] -= f; f = t[1] * intensity; }
  else { t[2] += f; t[1] -= f; f = t[2] * intensity; }
  t[2] = (t[2] - ((t[2] - t[1]) / 256.0f)) / q;
  t[1] = (t[1] - ((t[1] - t[2]) / 256.0f)) / q;
  t[0] = v;
  return f;
}''',
  fields='float ta[2][3], tb[2][3], tc[2][3]; float tri[2][5]; int count; bool flipA, flipB, flop;',
  pre='''
    const float hv = (hi * 2.0f) - 1.0f, tv = (triplet * 2.0f) - 1.0f, av = (air * 2.0f) - 1.0f;
    const float hiI = -(hv * hv * hv) * 2.0f, triI = -(tv * tv * tv), airI = -(av * av * av) / 2.0f;
    const float q = 2.1f - filter_q;''',
  body='''
    if (z.count < 1 || z.count > 3) z.count = 1;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = io[c], corr = 0.0f;
      float* t = z.tri[c];          // prev, mid, A, B, C
      float tf = t[0] - v;
      const int plus = z.count + 1, minus = z.count == 1 ? 4 : z.count;  // 1: A+ C-, 2: B+ A-, 3: C+ B-
      t[plus] += tf; t[minus] -= tf; tf = t[plus] * triI;
      t[0] = t[1]; t[1] = v;
      t[2] /= q; t[3] /= q; t[4] /= q;
      corr += tf;
      if (z.flop) corr += airTap(z.ta[c], v, z.flipA, airI, q);
      else corr += airTap(z.tb[c], v, z.flipB, airI, q);
      corr += airTap(z.tc[c], v, z.flop, hiI, q);
      v += corr;
      if (output < 1.0f) v *= output;
      io[c] = dry_wet < 1.0f ? (dry * (1.0f - dry_wet)) + (v * dry_wet) : v;
    }
    z.count++;
    if (z.flop) z.flipA = !z.flipA; else z.flipB = !z.flipB;
    z.flop = !z.flop;
    l = io[0]; r = io[1];'''),
]
