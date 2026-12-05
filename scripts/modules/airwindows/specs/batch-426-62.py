MODULES = [
dict(upstream='Melt', prefix='awmelt', mesures='§426',
  doc='Melt: a wobbling, smearing ensemble — thirty taps on prime multiples of a base delay, each crawling slowly\n'
      ' * between its own bounds one step at a time, summed in alternating signs through a leaky, self-levelling\n'
      ' * accumulator.',
  params=[('depth','Profondeur',0,1,0.25,0.01), ('range','Étendue',0,1,0.75,0.01), ('output','Sortie',0,1,1,0.01),
          ('dry_wet','Mélange',0,1,1,0.01)],
  notes='About 256 KB of delay line.',
  fields='float d[2][32002]; float comb[2], scale[2]; int pos[31], step[31]; int stepCount, slowCount, gcount; bool init;',
  pre='''
    static const int PR[31] = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97,
                               101, 103, 107, 109, 113, 117};
    const float rate = 1.0f / ((depth * depth) + 0.001f);
    const float depthB = (range * 139.5f) + 2.0f;
    const float depthA = depthB * (1.0f - depth);
    const float og = output * 0.05f;
    int minT[31], maxT[31];
    for (int k = 0; k < 31; k++) { minT[k] = (int)floorf(PR[k] * depthA); maxT[k] = (int)floorf(PR[k] * depthB); }
    if (!z.init) {
      for (int k = 0; k < 31; k++) { z.pos[k] = 1; z.step[k] = 1; }
      z.scale[0] = z.scale[1] = 0.999f; z.init = true;
    }''',
  body='''
    if (z.gcount < 0 || z.gcount > 16000) z.gcount = 16000;
    z.d[0][z.gcount + 16000] = z.d[0][z.gcount] = l;
    z.d[1][z.gcount + 16000] = z.d[1][z.gcount] = r;
    if (z.slowCount > rate || z.slowCount < 0) {
      z.slowCount = 0;
      z.stepCount++;
      if (z.stepCount > 29 || z.stepCount < 0) z.stepCount = 0;
      const int s = z.stepCount;
      z.pos[s] += z.step[s];
      if (z.pos[s] < minT[s]) { z.pos[s] = minT[s]; z.step[s] = 1; }
      if (z.pos[s] > maxT[s]) { z.pos[s] = maxT[s]; z.step[s] = -1; }
    }
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float* d = z.d[c] + z.gcount;
      float& cb = z.comb[c];
      float& sf = z.scale[c];
      sf *= 0.9999f;
      sf += (100.0f - fabsf(cb)) * 0.000001f;
      for (int k = 29; k > 0; k -= 2) {
        cb *= sf;
        cb -= d[z.pos[k]];
        cb += d[z.pos[k - 1]];
      }
      float v = cb;
      if (og < 1.0f) v *= og;
      io[c] = dry_wet < 1.0f ? (io[c] * (1.0f - dry_wet)) + (v * dry_wet) : v;
    }
    z.gcount--;
    z.slowCount++;
    l = io[0]; r = io[1];'''),
]
