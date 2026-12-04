MODULES = [
dict(upstream='Pockey2', prefix='awpk2', mesures='§426',
  doc='a 12-bit sampler’s grit: µ-law, the bits reduced, a sample-and-hold whose steps are blurred where\n * they jump.',
  params=[('de_freq','Fréquence',0,1,0,0.01), ('de_rez','Résolution',0,1,0.66,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float last[2], held[2], prevHeld[2], position;',
  pre='''
    const int freq = (int)floorf(de_freq * de_freq * de_freq * 32.0f * overallscale);
    const float rezFactor = (float)(int)exp2f(4.0f + (de_rez * 12.0f));
    const float log255 = logf(255.0f);''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    const bool hold = z.position < 1.0f;
    if (hold) z.position = (float)freq;
    for (int c = 0; c < 2; c++) {
      float v = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
      if (v > 0.0f) v = logf(1.0f + 255.0f * v) / log255; else if (v < 0.0f) v = -logf(1.0f - 255.0f * v) / log255;
      v *= rezFactor;
      v = v > 0.0f ? floorf(v) : -floorf(-v);
      v /= rezFactor;
      v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
      if (v > 0.0f) v = (powf(256.0f, v) - 1.0f) / 255.0f; else if (v < 0.0f) v = -(powf(256.0f, -v) - 1.0f) / 255.0f;
      float blur = 0.618033988749894848204586f - (fabsf(v - z.last[c]) * overallscale); if (blur < 0.0f) blur = 0.0f;
      if (hold) z.held[c] = v;
      v = z.held[c];
      z.last[c] = d[c];
      v = (v * blur) + (z.prevHeld[c] * (1.0f - blur));
      z.prevHeld[c] = z.held[c];
      x[c] = dry_wet != 1.0f ? v * dry_wet + d[c] * (1.0f - dry_wet) : v;
    }
    z.position -= 1.0f;
    l = x[0]; r = x[1];'''),
dict(upstream='Hull', prefix='awhul', mesures='§426',
  doc='a filter of averages: a short average sharpened against a long one, then averaged again — dark\n * one way, bright (what it removes) the other.',
  params=[('freq','Fréquence',0,1,0,0.01), ('bright','Sombre/Brillant',-1,1,0,0.01)],
  notes='Its averages are running sums, recounted whenever their length changes and every 2000 samples (upstream: summed again at each sample, up to two thousand terms). Its second knob says −1 to 1 directly (upstream: 0-1, ×2 − 1, and inverted).',
  fields='float b[2][4005], cc[2][105], sumA[2], sumB[2], sumC[2]; int bp, cp, lA, lB, lC, recount;',
  clear='z.bp = 1; z.cp = 1; z.lA = z.lB = z.lC = -1;',
  pre='''
    float os96 = s->rate / 96000.0f; if (os96 > 1.0f) os96 = 1.0f;
    const float hs = freq * freq * freq * os96;
    const int limitA = (int)((hs * 2000.0f) + 1.0f), limitB = (int)((hs * 1000.0f) + 1.0f), limitC = (int)(sqrtf(hs * 2000.0f) + 1.0f);
    const float divA = 1.0f / limitA, divB = 1.0f / limitB, divC = 1.0f / limitC;
    const float wet = -bright;
    if (limitA != z.lA || limitB != z.lB || limitC != z.lC) { z.lA = limitA; z.lB = limitB; z.lC = limitC; z.recount = 0; }''',
  body='''
    z.bp--; if (z.bp < 0) z.bp += 2000;
    z.cp--; if (z.cp < 0) z.cp += 50;
    const bool full = z.recount-- <= 0;
    if (full) z.recount = 2000;
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* b = z.b[c];
      b[z.bp] = b[z.bp + 2000] = x[c];
      if (full) {
        z.sumA[c] = z.sumB[c] = 0.0f;
        for (int k = 0; k < limitB; k++) z.sumB[c] += b[z.bp + k];
        for (int k = 0; k < limitA; k++) z.sumA[c] += b[z.bp + k];
      } else {
        z.sumA[c] += b[z.bp] - b[z.bp + limitA];
        z.sumB[c] += b[z.bp] - b[z.bp + limitB];
      }
      const float lo = z.sumA[c] * divA, sh = z.sumB[c] * divB;
      float* q = z.cc[c];
      q[z.cp] = q[z.cp + 50] = sh + (sh - lo);
      if (full) { z.sumC[c] = 0.0f; for (int k = 0; k < limitC; k++) z.sumC[c] += q[z.cp + k]; }
      else z.sumC[c] += q[z.cp] - q[z.cp + limitC];
      const float st = z.sumC[c] * divC;
      if (wet > 0.0f) x[c] = (st * wet) + (d[c] * (1.0f - wet));
      else x[c] = ((x[c] - st) * fabsf(wet)) + (d[c] * (1.0f + wet));
    }
    l = x[0]; r = x[1];'''),
]
