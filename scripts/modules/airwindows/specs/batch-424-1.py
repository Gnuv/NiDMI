def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
WET = ('dry_wet','Mélange',0,1,1,0.01)
MODULES = [
dict(upstream='ShortBuss', prefix='awsbu', mesures='§424',
  doc='a buss that tames the energy of its low end: a slow sine-folded memory of what the signal\n * did, pushed back into it — the knob says which way.',
  params=[('amount','ShortBuss',-1,1,0,0.01), WET],
  notes='Its knob says the amount directly, −1 to 1 (upstream: 0-1, ×2 − 1).',
  fields='float sb[2];',
  pre='''
    const float sbScale = amount * amount * amount * 0.001f / sqrtf(overallscale);''',
  body=mixed('''
    l += (2.0f * l * l) * z.sb[0];
    z.sb[0] += (l - sinf(l)) * sbScale;
    z.sb[0] = sinf(z.sb[0] * 0.015625f) * 64.0f;
    r += (2.0f * r * r) * z.sb[1];
    z.sb[1] += (r - sinf(r)) * sbScale;
    z.sb[1] = sinf(z.sb[1] * 0.015625f) * 64.0f;''')),
dict(upstream='DustBunny', prefix='awdbu', mesures='§424',
  doc='dust in the bits: a sample whose low mantissa bits under a mask are all zero is dropped, then\n * an antialiasing smooths what is left — crackle and fizz.',
  params=[('bunny','Lapin',0,1,0,0.01)],
  notes='The mask reads the float’s bits through a union (upstream: a pointer cast).',
  helpers='''
static inline uint32_t dbBits(float x) { union { float f; uint32_t u; } v; v.f = x; return v.u; }''',
  fields='float last3[2], last2[2], last1[2], halfway[2], halfDry[2], halfDiff[2], a[2], b[2], c[2], diff[2], prevDiff[2]; bool flip[2];',
  pre='''
    uint32_t mask = (uint32_t)(powf(1.255f - bunny, 5.0f) * 1000.0f);
    mask = mask * mask;
    const float decay = 0.915965594177219015f, tweak = 0.0414213562373095048801688f;''',
  body='''
    float x[2] = {l, r};
    for (int ch = 0; ch < 2; ch++) {
      float in = x[ch];
      const float dry = in;
      z.halfDry[ch] = z.halfway[ch] = (in + z.last1[ch] + (-z.last2[ch] + z.last3[ch]) * tweak) / 2.0f;
      z.last3[ch] = z.last2[ch]; z.last2[ch] = z.last1[ch]; z.last1[ch] = in;
      if ((dbBits(z.halfway[ch]) & mask) == 0) z.halfway[ch] = 0.0f;
      z.c[ch] = z.halfway[ch] - z.halfDry[ch];
      if (z.flip[ch]) { z.a[ch] *= decay; z.b[ch] *= decay; z.a[ch] += z.c[ch]; z.b[ch] -= z.c[ch]; z.c[ch] = z.a[ch]; }
      else { z.b[ch] *= decay; z.a[ch] *= decay; z.b[ch] += z.c[ch]; z.a[ch] -= z.c[ch]; z.c[ch] = z.b[ch]; }
      z.halfDiff[ch] = z.c[ch] * decay; z.flip[ch] = !z.flip[ch];
      if ((dbBits(in) & mask) == 0) in = 0.0f;
      z.c[ch] = in - dry;
      if (z.flip[ch]) { z.a[ch] *= decay; z.b[ch] *= decay; z.a[ch] += z.c[ch]; z.b[ch] -= z.c[ch]; z.c[ch] = z.a[ch]; }
      else { z.b[ch] *= decay; z.a[ch] *= decay; z.b[ch] += z.c[ch]; z.a[ch] -= z.c[ch]; z.c[ch] = z.b[ch]; }
      z.diff[ch] = z.c[ch] * decay; z.flip[ch] = !z.flip[ch];
      x[ch] = dry + (z.diff[ch] + z.halfDiff[ch] + z.prevDiff[ch]) / 2.5f;
      z.prevDiff[ch] = z.diff[ch] / 2.0f;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Gringer', prefix='awgri', mesures='§424',
  doc='a full-wave rectifier between two wide bandpasses: the sound an octave up, ring-like and\n * grainy.',
  params=[WET],
  notes='Upstream has no control: « Mélange » is added (a module needs one).',
  fields='float inb[2][2], outb[2][2];',
  pre='''
    const float K = tanf(3.14159265f * 0.025f / overallscale);
    const float norm = 1.0f / (1.0f + K / 0.001f + K * K);
    const float a0 = K / 0.001f * norm, a2 = -a0;
    const float b1 = 2.0f * (K * K - 1.0f) * norm, b2 = (1.0f - K / 0.001f + K * K) * norm;''',
  body=mixed('''
    float x[2] = {sinf(l), sinf(r)};
    for (int c = 0; c < 2; c++) {
      float t = x[c] * a0 + z.inb[c][0];
      z.inb[c][0] = -(t * b1) + z.inb[c][1];
      z.inb[c][1] = x[c] * a2 - t * b2;
      x[c] = fabsf(t);
      t = x[c] * a0 + z.outb[c][0];
      z.outb[c][0] = -(t * b1) + z.outb[c][1];
      z.outb[c][1] = x[c] * a2 - t * b2;
      x[c] = t > 1.0f ? 1.0f : (t < -1.0f ? -1.0f : t);
      x[c] = asinf(x[c]);
    }
    l = x[0]; r = x[1];''')),
dict(upstream='EverySlew', prefix='awesl', mesures='§424',
  doc='ten golden-ratio slew limiters in a row, each with a « halo » that lets it overshoot a little —\n * a highpass by its inverse.',
  params=[('slew','Pente',0,1,0,0.01),('depth','Profondeur',0,1,1,0.01),('halo','Halo',0,1,0.16,0.01),('inv_wet','Inv/Mélange',-1,1,1,0.01)],
  notes='Its last knob says −1 (inverted: a highpass) to 1 (upstream: 0-1, ×2 − 1).',
  fields='float g[50];',
  pre='''
    float src = powf(1.0f - slew, 4.0f) / overallscale;
    int stages = (int)((1.0f - depth) * 9.99f) * 5;
    for (int k = 9; k >= 0; k--) { z.g[k * 5 + 4] = src; src *= 1.618033988749894848f; }
    const float wet = inv_wet;
    float dry = 1.0f - inv_wet; if (dry > 1.0f) dry = 1.0f;''',
  body='''
    const float dryL = l, dryR = r;
    for (int x = stages; x < 50; x += 5) {
      if (((l - z.g[x]) - ((z.g[x] - z.g[x + 2]) * 0.618033988749894848f)) > z.g[x + 4])
        l = (z.g[x] - ((z.g[x] - z.g[x + 2]) * halo)) + (z.g[x + 4] * (1.0f - halo));
      if (-((l - z.g[x]) - ((z.g[x] - z.g[x + 2]) * 0.618033988749894848f)) > z.g[x + 4])
        l = (z.g[x] - ((z.g[x] - z.g[x + 2]) * halo * 0.78f)) - (z.g[x + 4] * (1.0f - (halo * 0.78f)));
      z.g[x + 2] = z.g[x] * (1.0f - halo);
      z.g[x] = l;
      if (((r - z.g[x + 1]) - ((z.g[x + 1] - z.g[x + 3]) * 0.618033988749894848f)) > z.g[x + 4])
        r = (z.g[x + 1] - ((z.g[x + 1] - z.g[x + 3]) * halo)) + (z.g[x + 4] * (1.0f - halo));
      if (-((r - z.g[x + 1]) - ((z.g[x + 1] - z.g[x + 3]) * 0.618033988749894848f)) > z.g[x + 4])
        r = (z.g[x + 1] - ((z.g[x + 1] - z.g[x + 3]) * halo * 0.78f)) - (z.g[x + 4] * (1.0f - (halo * 0.78f)));
      z.g[x + 3] = z.g[x + 1] * (1.0f - halo);
      z.g[x + 1] = r;
    }
    l = l * wet + dryL * dry; r = r * wet + dryR * dry;'''),
dict(upstream='Zoom', prefix='awzoo', mesures='§424',
  doc='zoom in: Density’s sine fattens the body; zoom out: the hottest peaks rise and the soft parts\n * fall back — up to five passes.',
  params=[('amount','Zoom',-1,1,0,0.01)],
  notes='Its knob says −1 to 1 (upstream: 0-1, ×2 − 1).',
  pre='''
    float zm = amount;
    const float stages = fabsf(zm) * 4.0f + 1.0f;
    for (int k = 0; k < sqrtf(stages); k++) zm *= fabsf(zm);''',
  helpers='''
static inline float zoomOne(float x, float zm) {
  if (zm > 0.0f) {
    float c = x * 1.57079633f; if (c > 1.57079633f) c = 1.57079633f; if (c < -1.57079633f) c = -1.57079633f;
    return x * (1.0f - zm) + sinf(c) * zm;
  }
  if (zm < 0.0f) {
    float f = fabsf(x) * 1.57079633f;
    f = f > 1.57079633f ? 1.0f : 1.0f - cosf(f);
    if (x > 0.0f) return x * (1.0f + zm) - f * zm * 1.57079633f;
    if (x < 0.0f) return x * (1.0f + zm) + f * zm * 1.57079633f;
  }
  return x;
}''',
  body='''
    for (int k = 0; k < stages; k++) { l = zoomOne(l, zm); r = zoomOne(r, zm); }'''),
dict(upstream='Pear2', prefix='awpe2', mesures='§424',
  doc='a « pear » filter: up to sixteen one-pole-and-slew stages whose cutoff bends with the signal\n * (non-linear), and an inverse that makes it a highpass.',
  params=[('freq','Fréquence',0,1,1,0.01),('nonlin','Non-linéarité',0,1,0.5,0.01),('poles','Pôles',0,1,0.5,0.01),('inv_wet','Inv/Mélange',-1,1,1,0.01)],
  notes='Its last knob says −1 (inverted) to 1 (upstream: 0-1, ×2 − 1). Its settings jump at a block’s start (upstream: glided over the block).',
  fields='float pear[64];',
  pre='''
    float fr = freq * freq; if (fr < 0.0001f) fr = 0.0001f;
    const float nl = nonlin * nonlin;
    const float maxPoles = poles * poles * poles * 64.0f;
    const float wet = inv_wet;
    float dry = 1.0f - inv_wet; if (dry > 1.0f) dry = 1.0f;''',
  body='''
    const float dryL = l, dryR = r;
    for (int x = 0; x < maxPoles; x += 4) {
      float di = fabsf(fr * (1.0f + l * nl)); if (di > 1.0f) di = 1.0f;
      float slew = ((l - z.pear[x]) + z.pear[x + 1]) * di * 0.5f;
      z.pear[x] = l = di * l + (1.0f - di) * (z.pear[x] + z.pear[x + 1]);
      z.pear[x + 1] = slew;
      di = fabsf(fr * (1.0f + r * nl)); if (di > 1.0f) di = 1.0f;
      slew = ((r - z.pear[x + 2]) + z.pear[x + 3]) * di * 0.5f;
      z.pear[x + 2] = r = di * r + (1.0f - di) * (z.pear[x + 2] + z.pear[x + 3]);
      z.pear[x + 3] = slew;
    }
    l = l * wet + dryL * dry; r = r * wet + dryR * dry;'''),
dict(upstream='Bite', prefix='awbit', mesures='§424',
  doc='a nine-sample window whose curvature, multiplied with itself, makes a sine « bite » added to\n * the middle sample — edge and grit on transients.',
  params=[('bite','Morsure',-1,1,0,0.01),('output','Sortie',0,1,1,0.01)],
  notes='Its first knob says −1 to 1 (upstream: 0-1, ×2 − 1). Like upstream it delays the sound by four samples.',
  fields='float s[2][9];',
  pre='''
    const float g = bite * 1.3f;''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* q = z.s[c];
      for (int k = 8; k > 0; k--) q[k] = q[k - 1];
      q[0] = x[c];
      float mA = q[0] - q[4], mB = q[8] - q[4], mC = q[2] - q[4], mD = q[6] - q[4];
      mA *= ((q[1] + q[2] + q[3]) / 3.0f - (q[0] + q[4]) / 2.0f) * g;
      mB *= ((q[5] + q[6] + q[7]) / 3.0f - (q[4] + q[8]) / 2.0f) * g;
      mC *= (q[3] - (q[2] + q[4]) / 2.0f) * g;
      mD *= (q[5] - (q[4] + q[6]) / 2.0f) * g;
      x[c] = q[4] + sinf(mA + mB + mC + mD) * 8.0f;
    }
    l = x[0] * output; r = x[1] * output;'''),
dict(upstream='Average', prefix='awavg', mesures='§424',
  doc='a moving average of one to ten taps, the last one partial — the gentlest lowpass, with a\n * comb’s notches.',
  params=[('taps','Prises',1,10,1,0.01), WET],
  notes='Its knob says the taps directly, 1 to 10 (upstream: 0-1, ×9 + 1).',
  fields='float b[2][10];',
  pre='''
    float f[10]; float gn = taps;
    for (int k = 0; k < 10; k++) { if (gn > 1.0f) { f[k] = 1.0f; gn -= 1.0f; } else { f[k] = gn; gn = 0.0f; } }
    for (int k = 0; k < 10; k++) f[k] /= taps < 1.0f ? 1.0f : taps;''',
  body=mixed('''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* q = z.b[c];
      for (int k = 9; k > 0; k--) q[k] = q[k - 1];
      q[0] = x[c];
      float acc = 0.0f;
      for (int k = 0; k < 10; k++) acc += q[k] * f[k];
      x[c] = acc;
    }
    l = x[0]; r = x[1];''')),
dict(upstream='Spiral2', prefix='awsp2', mesures='§424',
  doc='Spiral’s smooth sine saturation — sin(x·|x|)/|x| — with a gain, a highpass before it and a\n * « presence » that saturates against the previous sample.',
  params=[('input','Entrée',0,1,0.5,0.01),('highpass','Passe-haut',0,1,0,0.01),('presence','Présence',0,1,0.5,0.01),('output','Sortie',0,1,1,0.01), WET],
  fields='float iirA[2], iirB[2], prev[2]; bool flip;',
  clear='z.flip = true;',
  pre='''
    const float g = (input * 2.0f) * (input * 2.0f);
    const float iirAmount = highpass * highpass * highpass / overallscale;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      if (g != 1.0f) { x[c] *= g; z.prev[c] *= g; }
      if (z.flip) { z.iirA[c] = z.iirA[c] * (1.0f - iirAmount) + x[c] * iirAmount; x[c] -= z.iirA[c]; }
      else { z.iirB[c] = z.iirB[c] * (1.0f - iirAmount) + x[c] * iirAmount; x[c] -= z.iirB[c]; }
      const float ap = fabsf(z.prev[c]);
      float pres = sinf(x[c] * ap) / (z.prev[c] == 0.0f ? 1.0f : ap);
      const float ax = fabsf(x[c]);
      x[c] = sinf(x[c] * ax) / (ax == 0.0f ? 1.0f : ax);
      if (output < 1.0f) { x[c] *= output; pres *= output; }
      if (presence > 0.0f) x[c] = x[c] * (1.0f - presence) + pres * presence;
      if (dry_wet < 1.0f) x[c] = d[c] * (1.0f - dry_wet) + x[c] * dry_wet;
      z.prev[c] = d[c];
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];'''),
# OrbitKick: a SOURCE of the catalogue (family percussion), kept for the instruments, with ElectroHat.
]
