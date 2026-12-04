MODULES = [
dict(upstream='Elliptical', prefix='awell', mesures='§420',
  doc='a high-pass on the SIDE only (mid/side): the lows become mono, as a vinyl cutting engineer\n * would want — « Pente » adds up to six more poles, the last ones far to the right.',
  notes='As upstream, the first pole alternates between two filters sample by sample (fpFlip).',
  params=[('cutoff','Coupure',0,1,0.5,0.01),('slope','Pente',0,1,0.5,0.01)],
  fields='float iir[8]; bool flip;',
  clear='z.flip = true;',
  pre='''
    const float rangescale = 0.1f / overallscale;
    float cut = cutoff * cutoff * cutoff;
    float sl = slope * slope * slope * 6.0f;
    const float g = 0.618033988749894848f;
    float nw[8];
    nw[0] = nw[1] = nw[2] = cut * rangescale;
    for (int k = 3; k < 8; k++) { cut = cut * g + 0.00001f * (1.0f - g); nw[k] = cut * rangescale; }
    float poles[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    for (int k = 2; k < 8; k++) { poles[k] = sl > 1.0f ? 1.0f : sl; sl -= 1.0f; if (sl < 0.0f) sl = 0.0f; }''',
  body='''
    const float mid = l + r;
    float side = l - r;
    float temp = side, correction;
    if (z.flip) { z.iir[0] = z.iir[0] * (1.0f - nw[0]) + temp * nw[0]; temp -= z.iir[0]; correction = z.iir[0]; }
    else        { z.iir[1] = z.iir[1] * (1.0f - nw[1]) + temp * nw[1]; temp -= z.iir[1]; correction = z.iir[1]; }
    for (int k = 2; k < 8; k++) { z.iir[k] = z.iir[k] * (1.0f - nw[k]) + temp * nw[k]; temp -= z.iir[k]; }
    for (int k = 2; k < 8; k++) if (poles[k] > 0.0f) correction += z.iir[k] * poles[k];
    side -= correction;
    z.flip = !z.flip;
    l = (mid + side) * 0.5f;
    r = (mid - side) * 0.5f;'''),
dict(upstream='Dattorro', prefix='awdat', mesures='§420',
  doc='a resonant low-pass after Jon Dattorro’s state-variable filter, its band output folded back\n * through a sine — it sings, and at full resonance rings like a tone.',
  params=[('freq','Fréquence',0,1,0.5,0.01),('reso','Résonance',0,1,0.5,0.01),('output','Sortie',0,1,1,0.01)],
  fields='float low[2], band[2]; float freqA, freqB, resoA, resoB, outA, outB;',
  clear='z.freqA = z.freqB = 0.5f; z.resoA = z.resoB = 0.5f; z.outA = z.outB = 1.0f;',
  pre='''
    z.freqA = z.freqB; z.resoA = z.resoB; z.outA = z.outB;
    z.freqB = powf(freq, overallscale + 1.0f) * 1.225f;
    z.resoB = (1.0f - reso) * (1.0f - reso);
    if (z.resoB < 0.001f) z.resoB = 0.001f;
    z.outB = output / sqrtf(z.resoB);''',
  body='''
    const float t = (float)(frames - 1 - i) / (float)frames;
    const float f = z.freqA * t + z.freqB * (1.0f - t);
    const float q = z.resoA * t + z.resoB * (1.0f - t);
    const float o = z.outA * t + z.outB * (1.0f - t);
    z.low[0] += f * z.band[0]; z.band[0] += f * (q * l - z.low[0] - q * z.band[0]);
    l = (z.low[0] - sinf(z.band[0] * 0.5f)) * o;
    z.low[1] += f * z.band[1]; z.band[1] += f * (q * r - z.low[1] - q * z.band[1]);
    r = (z.low[1] - sinf(z.band[1] * 0.5f)) * o;'''),
dict(upstream='DubSub2', prefix='awds2', mesures='§420',
  doc='the head bump of a tape machine alone: a self-limiting low resonance through two band-passes —\n * a warm sub swell under the sound.',
  notes='Its frequency knob says hertz directly (upstream: B, shown as B²·175+25 Hz).',
  params=[('bump','Bosse',0,1,0.5,0.01),('freq','Fréquence',25,200,68.75,0.5,{'unit':'Hz'}),('dry_wet','Mélange',0,1,0.5,0.01)],
  fields='float bump[2]; float sA[2][2], sB[2][2];',
  pre='''
    const float drive = bump * 0.1f / overallscale;
    const float soft = 0.0618f / sqrtf(overallscale);
    const float reso = 0.618033988749894848f;
    float a0[2], b1[2], b2[2];
    const float fr[2] = {freq / (float)s->rate, freq / (float)s->rate * 0.9375f};
    for (int k = 0; k < 2; k++) {
      const float K = tanf(3.14159265f * fr[k]);
      const float norm = 1.0f / (1.0f + K / reso + K * K);
      a0[k] = K / reso * norm;
      b1[k] = 2.0f * (K * K - 1.0f) * norm;
      b2[k] = (1.0f - K / reso + K * K) * norm;
    }''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      z.bump[c] += x[c] * drive;
      z.bump[c] -= z.bump[c] * z.bump[c] * z.bump[c] * soft;
      const float h = z.bump[c];
      const float y1 = h * a0[0] + z.sA[c][0];
      z.sA[c][0] = -(y1 * b1[0]) + z.sA[c][1];
      z.sA[c][1] = -h * a0[0] - y1 * b2[0];
      const float y2 = y1 * a0[1] + z.sB[c][0];
      z.sB[c][0] = -(y2 * b1[1]) + z.sB[c][1];
      z.sB[c][1] = -y1 * a0[1] - y2 * b2[1];
      x[c] = y2 * dry_wet + x[c] * (1.0f - dry_wet);
    }
    l = x[0]; r = x[1];'''),
]
