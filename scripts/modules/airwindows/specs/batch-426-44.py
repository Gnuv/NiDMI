MODULES = [
dict(upstream='Desk4', prefix='awdk4', mesures='§426',
  doc='Desk4: a desk emulation — an averaged envelope of the input sets the « thickness » (sine or cosine shaping),\n'
      ' * the envelope over one sags the level (Power Sag), a sine-limited slew softens the highs (Hi Choke) under a\n'
      ' * leaky integrator, and a final sine overdrive with its make-up gain.',
  params=[('drive','Overdrive',0,1,0.27,0.01), ('hi_choke','Hi Choke',0,1,0.18,0.01),
          ('sag','Power Sag',0,1,0.26,0.01), ('freq','Fréquence',0,1,0.54,0.01),
          ('trim','Sortie',0,1,0.84,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float d[2][9802]; float control[2], lastSample[2], lastOut[2], lastSlew[2]; int gcount;',
  pre='''
    const float gain = (drive * drive * 10.0f) + 0.0001f;
    const float gaintrim = (drive * drive * 2.0f) + 1.0f;
    const float slewgain = ((hi_choke * hi_choke * hi_choke * 40.0f) + 0.0001f) * overallscale;
    const float prevslew = 0.105f * overallscale;
    const float ps2 = sag * sag;
    const float intensity = (ps2 * ps2 * ps2 * 15.0f) + 0.0001f;
    const float f2 = freq * freq;
    int offsetA = (int)(((f2 * f2 * 940.0f) + 0.00001f) * overallscale);
    if (offsetA < 1) offsetA = 1;
    if (offsetA > 4880) offsetA = 4880;
    const float balanceB = 0.0001f / overallscale, balanceA = 1.0f - balanceB;''',
  body='''
    if (z.gcount < 0 || z.gcount > 4900) z.gcount = 4900;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      const float dry = v;
      float* d = z.d[c];
      d[z.gcount + 4900] = d[z.gcount] = fabsf(v) * intensity;
      z.control[c] += d[z.gcount] / offsetA;
      z.control[c] -= d[z.gcount + offsetA] / offsetA;
      z.control[c] -= 0.000001f;
      float clamp = 1.0f;
      if (z.control[c] < 0.0f) z.control[c] = 0.0f;
      if (z.control[c] > 1.0f) { clamp -= (z.control[c] - 1.0f); z.control[c] = 1.0f; }
      if (clamp < 0.5f) clamp = 0.5f;
      const float thick = ((1.0f - z.control[c]) * 2.0f) - 1.0f;
      const float o = fabsf(thick);
      float br = fabsf(v);
      if (br > 1.57079633f) br = 1.57079633f;
      br = thick > 0.0f ? sinf(br) : 1.0f - cosf(br);
      v = v > 0.0f ? (v * (1.0f - o)) + (br * o) : (v * (1.0f - o)) - (br * o);
      v *= clamp;
      float slew = v - z.lastSample[c];
      z.lastSample[c] = v;
      br = fabsf(slew * slewgain);
      br = br > 1.57079633f ? 1.0f : sinf(br);
      slew = slew > 0.0f ? br / slewgain : -(br / slewgain);
      v = (z.lastOut[c] * balanceA) + (z.lastSample[c] * balanceB) + slew;
      z.lastOut[c] = v;
      float comb = fabsf(dry * z.lastSample[c]);
      if (comb > 1.0f) comb = 1.0f;
      v -= z.lastSlew[c] * comb * prevslew;
      z.lastSlew[c] = slew;
      v *= gain;
      br = fabsf(v);
      br = br > 1.57079633f ? 1.0f : sinf(br);
      v = v > 0.0f ? br : -br;
      v = (v / gain) * gaintrim * trim;
      io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
    }
    z.gcount--;
    l = io[0]; r = io[1];'''),
dict(upstream='DrumSlam', prefix='awdslm', mesures='§426',
  doc='DrumSlam: a three-band drum smasher — lows and highs cubic-limited, the mids through a skewed double sine\n'
      ' * clipper driven by their own slope; two filter sets alternate sample by sample.',
  params=[('drive','Drive',0,1,0,0.01), ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float iir[2][8]; float last[2]; bool flip;',
  pre='''
    const float aL = 0.0819f / overallscale, aH = 0.377933067f / overallscale;
    const float dr = (drive * 3.0f) + 1.0f;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* s = z.iir[c] + (z.flip ? 0 : 2);
      float* h = z.iir[c] + (z.flip ? 4 : 6);
      const float dry = io[c];
      const float v = dry * dr;
      s[0] = (s[0] * (1.0f - aL)) + (v * aL);
      s[1] = (s[1] * (1.0f - aL)) + (s[0] * aL);
      float lo = s[1];
      h[0] = (h[0] * (1.0f - aH)) + (v * aH);
      h[1] = (h[1] * (1.0f - aH)) + (h[0] * aH);
      float mid = h[1] - s[1];
      float hi = v - h[1];
      if (lo > 1.0f) lo = 1.0f; if (lo < -1.0f) lo = -1.0f;
      lo -= lo * (fabsf(lo) * 0.448f) * (fabsf(lo) * 0.448f);
      lo *= dr;
      if (hi > 1.0f) hi = 1.0f; if (hi < -1.0f) hi = -1.0f;
      hi -= hi * (fabsf(hi) * 0.599f) * (fabsf(hi) * 0.599f);
      hi *= dr;
      mid *= dr;
      float skew = mid - z.last[c];
      z.last[c] = mid;
      float br = fabsf(skew);
      if (br > 3.1415926f) br = 3.1415926f;
      br = sinf(br);
      skew = (skew > 0.0f ? br : -br) * 3.1415926f;
      skew *= mid * 1.557079633f;
      br = fabsf(mid) + skew;
      if (br > 1.57079633f) br = 1.57079633f;
      br = sinf(br) * dr + skew;
      if (br > 1.57079633f) br = 1.57079633f;
      br = sinf(br);
      mid = mid > 0.0f ? br : -br;
      const float w = ((lo + mid + hi) / dr) * output;
      io[c] = (w * dry_wet) + (dry * (1.0f - dry_wet));
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
]
