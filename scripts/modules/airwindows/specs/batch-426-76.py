MODULES = [
dict(upstream='Isolator2', prefix='awiso2', mesures='§426',
  doc='Isolator2: a steep lowpass of seven resonant stages (Freq, Reso), its lows (Low) and the highs it took away\n'
      ' * (High) mixed back, all gliding across each block.',
  params=[('freq','Fréq.',0,1,1,0.01), ('reso','Réso.',0,1,0,0.01), ('high','Aigus',0,1,0,0.01), ('low','Graves',0,1,1,0.01)],
  fields='float qa[7][3]; float hiA, loA; float st[2][7][2]; bool init;',
  helpers='''
// Upstream's lowpass biquad, as a state-variable filter: the same response, but stable while it glides
// (upstream's direct form, coefficients swept from one block to the next, blows up on a jump with resonance).
static inline void isoLow(float* q, float f, float res) {
  const float g = tanf(3.14159265f * f);
  q[0] = 1.0f / (1.0f + g * (g + 1.0f / res)); q[1] = g * q[0]; q[2] = g * q[1];
}
''',
  pre='''
    static const float RES[7] = {4.46570214f, 1.51387132f, 0.93979296f, 0.70710678f, 0.59051105f, 0.52972649f, 0.50316379f};
    float f = powf(freq, 2.0f * sqrtf(overallscale)) * 0.4999f; if (f < 0.0005f) f = 0.0005f;
    float rs = reso * reso;
    const float boost = rs + 1.0f;
    rs = 1.0f - rs;
    float qb[7][3];
    for (int k = 0; k < 7; k++) isoLow(qb[k], f, RES[k] * boost);
    const float hiB = high * rs, loB = low * rs;
    bool bypass = (freq == 1.0f) && !(hiB > 0.0f) && !(loB < 1.0f);
    if (!z.init) { memcpy(z.qa, qb, sizeof qb); z.hiA = hiB; z.loA = loB; z.init = true; }
    float qa[7][3]; memcpy(qa, z.qa, sizeof qa);
    const float hiA = z.hiA, loA = z.loA;
    memcpy(z.qa, qb, sizeof qb); z.hiA = hiB; z.loA = loB;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 7; k++) for (int j = 0; j < 2; j++)
      if (fabsf(z.st[c][k][j]) < 1e-30f) z.st[c][k][j] = 0.0f;''',
  body='''
    const float tm = (float)(frames - 1 - i) / (float)frames;
    float q[7][3];
    for (int k = 0; k < 7; k++) for (int j = 0; j < 3; j++) q[k][j] = (qa[k][j] * tm) + (qb[k][j] * (1.0f - tm));
    const float hi = (hiA * tm) + (hiB * (1.0f - tm)), lo = (loA * tm) + (loB * (1.0f - tm));
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = dry;
      for (int k = 0; k < 7; k++) {
        float* S = z.st[c][k];
        const float v3 = v - S[1];
        const float v1 = (q[k][0] * S[0]) + (q[k][1] * v3);
        const float v2 = S[1] + (q[k][1] * S[0]) + (q[k][2] * v3);
        S[0] = (2.0f * v1) - S[0]; S[1] = (2.0f * v2) - S[1];
        v = v2;
      }
      io[c] = bypass ? dry : (v * lo) + ((dry - v) * hi);
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Air2', prefix='awair2', mesures='§426',
  doc='Air2: three air bands made by alternating sample differences — Hiss at the top, Glitter on a triplet, Air\n'
      ' * an octave down — through a sine (Silk), added to the dry signal.',
  params=[('hiss','Souffle',0,1,0.5,0.01), ('glitter','Paillettes',0,1,0.5,0.01), ('air','Air',0,1,0.5,0.01),
          ('silk','Soie',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its bands sit where upstream put them at 44.1 kHz: above twice that rate it computes them every other sample\n'
        ' * and smooths between, as upstream.',
  fields='float hC[2][3]; float tri[2][5]; float aA[2][3], aB[2][3]; float refs[2][9]; bool flop, flipA, flipB; int count, cycle;',
  pre='''
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    float hiI = (hiss * 2.0f) - 1.0f, trI = (glitter * 2.0f) - 1.0f, airI = (air * 2.0f) - 1.0f;
    if (hiI < 0.0f) hiI *= 0.57525f; if (trI < 0.0f) trI *= 0.71325f; if (airI < 0.0f) airI *= 0.5712f;
    hiI = -(hiI * hiI * hiI); trI = -(trI * trI * trI); airI = -(airI * airI * airI);
    const float hiQ = 1.5f + fabsf(hiI * 0.5f), trQ = 1.5f + fabsf(trI * 0.5f), airQ = 1.5f + fabsf(airI * 0.5f);
    const float intensity = (silk * silk * silk * 4.0f) + 0.0001f;
    const float postsine = 0.8414709848f;''',
  helpers='''
static inline float airPair(float* p, float in, bool even, float amt, float q) {
  // p: previous input, even, odd — the alternating difference that lives at half the rate
  float f = p[0] - in;
  if (even) { p[1] += f; p[2] -= f; f = p[1] * amt; } else { p[2] += f; p[1] -= f; f = p[2] * amt; }
  p[2] = (p[2] - ((p[2] - p[1]) / 256.0f)) / q;
  p[1] = (p[1] - ((p[1] - p[2]) / 256.0f)) / q;
  p[0] = in;
  return f;
}
''',
  body='''
    float io[2] = {l, r};
    z.cycle++;
    if (z.cycle == cycleEnd) {
      float corr[2] = {0.0f, 0.0f};
      if (fabsf(hiI) > 0.0001f) {
        for (int c = 0; c < 2; c++) corr[c] += airPair(z.hC[c], io[c], z.flop, hiI, hiQ);
        z.flop = !z.flop;
      }
      if (fabsf(trI) > 0.0001f) {
        if (z.count < 1 || z.count > 3) z.count = 1;
        for (int c = 0; c < 2; c++) {
          float* T = z.tri[c];   // A B C, prev, mid
          float f = T[3] - io[c];
          const int a = z.count - 1, b = (z.count + 1) % 3;
          T[a] += f; T[b] -= f; f = T[a] * trI;
          T[3] = T[4]; T[4] = io[c];
          T[0] /= trQ; T[1] /= trQ; T[2] /= trQ;
          corr[c] += f;
        }
        z.count++;
      }
      if (fabsf(airI) > 0.0001f) {
        if (z.flop) { for (int c = 0; c < 2; c++) corr[c] += airPair(z.aA[c], io[c], z.flipA, airI, airQ); z.flipA = !z.flipA; }
        else { for (int c = 0; c < 2; c++) corr[c] += airPair(z.aB[c], io[c], z.flipB, airI, airQ); z.flipB = !z.flipB; }
      }
      for (int c = 0; c < 2; c++) {
        float k = corr[c] * intensity - 1.0f;
        float br = fabsf(k); if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
        k = k > 0.0f ? br : -br;
        k = (k + postsine) / intensity;
        const float v = k * 4.0f * dry_wet;
        float* R = z.refs[c];
        if (cycleEnd == 4) { R[0] = R[4]; R[2] = (R[0] + v) / 2; R[1] = (R[0] + R[2]) / 2; R[3] = (R[2] + v) / 2; R[4] = v; }
        if (cycleEnd == 3) { R[0] = R[3]; R[2] = (R[0] + R[0] + v) / 3; R[1] = (R[0] + v + v) / 3; R[3] = v; }
        if (cycleEnd == 2) { R[0] = R[2]; R[1] = (R[0] + v) / 2; R[2] = v; }
        if (cycleEnd == 1) R[0] = v;
      }
      z.cycle = 0;
    }
    for (int c = 0; c < 2; c++) {
      float* R = z.refs[c];
      float v = R[z.cycle];
      if (cycleEnd >= 4) { R[8] = v; v = (v + R[7]) * 0.5f; R[7] = R[8]; }
      if (cycleEnd >= 3) { R[8] = v; v = (v + R[6]) * 0.5f; R[6] = R[8]; }
      if (cycleEnd >= 2) { R[8] = v; v = (v + R[5]) * 0.5f; R[5] = R[8]; }
      io[c] += v;
    }
    l = io[0]; r = io[1];'''),
]
