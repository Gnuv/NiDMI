MODULES = [
dict(upstream='BezEQ', prefix='awbezq', mesures='§426',
  doc='BezEQ: a three-band EQ whose splits are undersampled Bezier reconstructions — a coarse one under the\n * treble, a coarser one under the mids.',
  params=[('treble','Aigus',0,1,0.5,0.01), ('treble_x','Coupure aigus',0,1,0.618,0.01), ('mid','Médiums',0,1,0.5,0.01),
          ('bass_x','Coupure graves',0,1,0.382,0.01), ('bass','Graves',0,1,0.5,0.01)],
  notes='The bass reconstruction takes its points from the input, not the mids, as upstream does.',
  fields='float pa[2][3], pb[2][3]; float cycA, cycB;',
  clear='z.cycA = z.cycB = 1.0f;',
  helpers='''
static inline float bez(const float* p, float c) {
  const float cb = (p[2] * (1.0f - c)) + (p[1] * c), ba = (p[1] * (1.0f - c)) + (p[0] * c);
  return (p[1] + (cb * (1.0f - c)) + (ba * c)) * 0.5f;
}''',
  pre='''
    const float tG = (treble * 2.0f) * (treble * 2.0f), mG = (mid * 2.0f) * (mid * 2.0f), bG = (bass * 2.0f) * (bass * 2.0f);
    float dA = treble_x / overallscale; dA = dA < 0.01f ? 0.01f : (dA > 1.0f ? 1.0f : dA); dA = 1.0f / (float)(int)(1.0f / dA);
    float dB = powf(bass_x, 4.0f) / overallscale; dB = dB < 0.0001f ? 0.0001f : (dB > 1.0f ? 1.0f : dB); dB = 1.0f / (float)(int)(1.0f / dB);''',
  body='''
    const float in[2] = {l, r}; float o[2];
    z.cycA += dA;
    const bool hitA = z.cycA > 1.0f; if (hitA) z.cycA = 0.0f;
    float m[2], t[2];
    for (int c = 0; c < 2; c++) {
      if (hitA) { z.pa[c][2] = z.pa[c][1]; z.pa[c][1] = z.pa[c][0]; z.pa[c][0] = in[c]; }
      m[c] = bez(z.pa[c], z.cycA); t[c] = in[c] - m[c];
    }
    z.cycB += dB;
    const bool hitB = z.cycB > 1.0f; if (hitB) z.cycB = 0.0f;
    for (int c = 0; c < 2; c++) {
      if (hitB) { z.pb[c][2] = z.pb[c][1]; z.pb[c][1] = z.pb[c][0]; z.pb[c][0] = in[c]; }
      const float b = bez(z.pb[c], z.cycB);
      o[c] = (b * bG) + ((m[c] - b) * mG) + (t[c] * tG);
    }
    l = o[0]; r = o[1];'''),
dict(upstream='Density', prefix='awdens', mesures='§426',
  doc='Density: a sine saturation applied again and again (up to fifteen times), or its inverse below zero to\n * thin the sound out — a highpass before it, a level and a mix after.',
  params=[('density','Densité',0,1,0.2,0.01), ('highpass','Passe-haut',0,1,0,0.01), ('level','Niveau',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float iirA[2], iirB[2]; bool flip;',
  clear='z.flip = true;',
  pre='''
    float dens = (density * 5.0f) - 1.0f;
    const float iirAmt = powf(highpass, 3.0f) / overallscale;
    float frac = fabsf(dens); while (frac > 1.0f) frac -= 1.0f;
    dens = dens * fabsf(dens);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c]; float x = d;
      float& iir = z.flip ? z.iirA[c] : z.iirB[c];
      iir = (iir * (1.0f - iirAmt)) + (x * iirAmt); x -= iir;
      for (float count = dens; count > 1.0f; count -= 1.0f) {
        float b = fabsf(x) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f;
        b = sinf(b); x = x > 0.0f ? b : -b;
      }
      float b = fabsf(x) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f;
      b = dens > 0.0f ? sinf(b) : 1.0f - cosf(b);
      x = x > 0.0f ? (x * (1.0f - frac)) + (b * frac) : (x * (1.0f - frac)) - (b * frac);
      if (level < 1.0f) x *= level;
      if (dry_wet < 1.0f) x = (d * (1.0f - dry_wet)) + (x * dry_wet);
      io[c] = x;
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
]
