MODULES = [
dict(upstream='BassKit', prefix='awbkit', mesures='§426',
  doc='BassKit: a bass enhancer on the mono sum — a resonant « head bump » (three cubic-limited integrators taking turns,\n'
      ' * their random cross-blend the fuzz) after a 22-pole highpass, and a sub-octave made by flipping its sign at every\n'
      ' * second zero crossing; both added back at their own (bipolar) levels.',
  params=[('drive','Drive',0,1,0.5,0.01), ('voicing','Voicing',0,1,0.5,0.01), ('bass_out','Basses',0,1,0.5,0.01),
          ('sub_out','Sub',0,1,0.5,0.01)],
  notes='Its fuzz is a xorshift (upstream: the dither state).',
  fields='float dA, dB, dC, dD, dE, dF; float hb[3], sb[3]; float hp[22]; float w, x, y, zz; float gate; '
         'bool wasNeg, subOct, init; int bflip; uint32_t seed;',
  pre='''
    const float bassGain = drive * 0.1f;
    const float hbf = ((voicing * 0.1f) + 0.02f) / overallscale;
    const float iirAmount = hbf / 44.1f;
    float bo = (bass_out * 2.0f) - 1.0f; bo *= fabsf(bo);
    float so = (sub_out * 2.0f) - 1.0f; so *= fabsf(so) * 4.0f;
    if (!z.init) { z.gate = 1.0f; z.bflip = 1; z.seed = 0x9E3779B9u; z.init = true; }''',
  helpers='''
static inline float bump(float* b, int k, float add, float hbf, float randy, float inv, float clamp) {
  b[k] += add;
  b[k] -= b[k] * b[k] * b[k] * hbf;
  float v = inv * b[k];
  for (int i = 0; i < 3; i++) if (i != k) v += randy * b[i];
  b[k] = v;
  if (b[k] > 0.0f) b[k] -= clamp;
  if (b[k] < 0.0f) b[k] += clamp;
  return b[k];
}''',
  body='''
    float a = (l + r) / 2.0f;
    z.dA = (z.dA * (1.0f - hbf)) + (a * hbf); a = z.dA;
    z.dB = (z.dB * (1.0f - hbf)) + (a * hbf); a = z.dB;
    z.gate += fabsf(a * 10.0f); z.gate -= 0.001f;
    if (z.gate > 1.0f) z.gate = 1.0f;
    if (z.gate < 0.0f) z.gate = 0.0f;
    const float clamp = (1.0f - z.gate) * 0.00001f;
    if (a > 0.0f) { if (z.wasNeg) z.subOct = !z.subOct; z.wasNeg = false; } else z.wasNeg = true;
    z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
    float randy = ((float)z.seed / 4294967295.0f) * 0.111f;
    const float inv = 1.0f - randy; randy /= 2.0f;
    for (int i = 0; i < 22; i++) { z.hp[i] = (z.hp[i] * (1.0f - iirAmount)) + (a * iirAmount); a -= z.hp[i]; }
    const int k = (z.bflip < 1 || z.bflip > 3 ? 1 : z.bflip) - 1;
    float head = bump(z.hb, k, a * bassGain, hbf, randy, inv, clamp);
    z.w = (z.w * (1.0f - iirAmount)) + (head * iirAmount); head -= z.w;
    z.x = (z.x * (1.0f - iirAmount)) + (head * iirAmount); head -= z.x;
    float sub = head;
    z.y = (z.y * (1.0f - iirAmount)) + (sub * iirAmount); sub -= z.y;
    z.dC = (z.dC * (1.0f - hbf)) + (sub * hbf); sub = z.dC;
    z.dD = (z.dD * (1.0f - hbf)) + (sub * hbf); sub = z.dD;
    sub = fabsf(sub); if (!z.subOct) sub = -sub;
    sub = bump(z.sb, k, sub, hbf, randy, inv, clamp);
    z.zz = (z.zz * (1.0f - hbf)) + (sub * hbf); sub = z.zz;
    z.dE = (z.dE * (1.0f - iirAmount)) + (sub * iirAmount); sub = z.dE;
    z.dF = (z.dF * (1.0f - iirAmount)) + (sub * iirAmount); sub = z.dF;
    const float add = (head * bo) + (sub * so);
    l += add; r += add;
    z.bflip++; if (z.bflip < 1 || z.bflip > 3) z.bflip = 1;'''),
dict(upstream='Deckwrecka', prefix='awdkw', mesures='§426',
  doc='Deckwrecka: a fattening, degraded « head bump » — three cubic-limited integrators fed in turn at random levels,\n'
      ' * their sum kept off its lows by a 26-pole sub-sonic correction, sine-clipped and blended in by « Ravage ».',
  params=[('wreck','Ravage',0,1,0,0.01)],
  notes='Its random levels are a xorshift (upstream: the dither state).',
  fields='float hb[2][3]; float hp[2][26]; int bflip; uint32_t seed[2]; bool init;',
  pre='''
    const float wreck2 = wreck * wreck;
    const float hbf = 0.01f / overallscale;
    const float hpa = 0.0000014f / overallscale, alt = 1.0f - hpa;
    if (!z.init) { z.bflip = 1; z.seed[0] = 0x9E3779B9u; z.seed[1] = 0x7F4A7C15u; z.init = true; }''',
  body='''
    z.bflip++; if (z.bflip < 1 || z.bflip > 3) z.bflip = 1;
    const int k = z.bflip - 1;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      uint32_t x = z.seed[c]; x ^= x << 13; x ^= x >> 17; x ^= x << 5; z.seed[c] = x;
      const float randy = ((float)x / 4294967295.0f) * wreck2;
      float* b = z.hb[c];
      b[k] += io[c] * randy;
      b[k] -= b[k] * b[k] * b[k] * hbf;
      float head = b[0] + b[1] + b[2];
      float t = head, corr = 0.0f;
      for (int i = 0; i < 26; i++) { z.hp[c][i] = (z.hp[c][i] * alt) + (t * hpa); t -= z.hp[c][i]; corr += z.hp[c][i]; }
      head -= corr;
      head *= (1.0f - (wreck2 / 2.0f));
      float br = fabsf(head); if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
      head = head > 0.0f ? br : -br;
      io[c] = (io[c] * (1.0f - wreck2)) + (head * wreck2);
    }
    l = io[0]; r = io[1];'''),
]
