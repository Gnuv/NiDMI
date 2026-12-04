MODULES = [
dict(upstream='DeRez3', prefix='awdr3', mesures='§425',
  doc='a bitcrusher and sample-rate reducer whose held samples are joined back by a Bezier curve —\n * crunch without the harsh steps.',
  params=[('rate','Taux',0,1,1,0.01), ('rez','Résolution',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its last knob keeps upstream’s scale: up to half the wet rises over the full dry, beyond it the dry fades away.',
  fields='float rA, rB, bA, bB, wA, wB, bz[2][3], cycle;',
  clear='z.rA = z.rB = z.bA = z.bB = z.wA = z.wB = 1.0f; z.cycle = 1.0f;',
  pre='''
    z.rA = z.rB; z.rB = (rate * rate * rate) / overallscale;
    z.bA = z.bB; z.bB = (rez * 15.0f) + 1.0f;
    z.wA = z.wB; z.wB = dry_wet * 2.0f;
    int drn = frames;''',
  body='''
    const float t = (float)drn-- / (float)frames;
    float rz = z.rA * t + z.rB * (1.0f - t); const float bit = z.bA * t + z.bB * (1.0f - t);
    float wet = z.wA * t + z.wB * (1.0f - t);
    if (rz < 0.0005f) rz = 0.0005f;
    const float bitFactor = exp2f(bit);
    float dry = 2.0f - wet;
    wet = wet > 1.0f ? 1.0f : (wet < 0.0f ? 0.0f : wet); dry = dry > 1.0f ? 1.0f : (dry < 0.0f ? 0.0f : dry);
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) x[c] = floorf(x[c] * bitFactor + (0.5f / bitFactor)) / bitFactor;
    z.cycle += rz;
    if (z.cycle > 1.0f) {
      z.cycle -= 1.0f;
      for (int c = 0; c < 2; c++) { z.bz[c][2] = z.bz[c][1]; z.bz[c][1] = z.bz[c][0]; z.bz[c][0] = x[c]; }
    }
    for (int c = 0; c < 2; c++) {
      const float* b = z.bz[c]; const float cy = z.cycle;
      const float CB = (b[2] * (1.0f - cy)) + (b[1] * cy);
      const float BA = (b[1] * (1.0f - cy)) + (b[0] * cy);
      const float CBA = (b[1] + (CB * (1.0f - cy)) + (BA * cy)) * 0.5f;
      x[c] = (wet * CBA) + (dry * d[c]);
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Distance', prefix='awdst', mesures='§425',
  doc='the sound of distance: highs that slew too fast are held back, then two lowpasses — far, the\n * further it softens.',
  params=[('distance','Distance',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float lastclamp[2], clamp[2], third[2], prev[2], last[2];',
  pre='''
    float softslew = (powf(distance * 2.0f, 3.0f) * 12.0f) + 0.6f; softslew *= overallscale;
    const float filtercorrect = softslew / 2.0f, thirdfilter = softslew / 3.0f, levelcorrect = 1.0f + (softslew / 6.0f);''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      x[c] *= softslew;
      z.lastclamp[c] = z.clamp[c];
      z.clamp[c] = x[c] - z.last[c];
      float change = fabsf(z.clamp[c] - z.lastclamp[c]);
      const float postfilter = change + filtercorrect;
      if (change > 1.5707963267949f) change = 1.5707963267949f;
      float br = 1.0f - sinf(change); if (br < 0.0f) br = 0.0f;
      x[c] = z.last[c] + (z.clamp[c] * br);
      z.last[c] = x[c];
      x[c] /= softslew;
      x[c] += z.third[c] * thirdfilter; x[c] /= (thirdfilter + 1.0f);
      x[c] += z.prev[c] * postfilter; x[c] /= (postfilter + 1.0f);
      z.third[c] = z.prev[c]; z.prev[c] = x[c];
      x[c] *= levelcorrect;
      if (dry_wet < 1.0f) x[c] = d[c] * (1.0f - dry_wet) + x[c] * dry_wet;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Acceleration', prefix='awacc', mesures='§425',
  doc='a limiter of acceleration: where the slope changes too fast, the sample is pulled toward the\n * average of the last three — harsh highs tamed, the rest left alone.',
  params=[('limit','Limite',0,1,0.32,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float lastOut[2], s1[2], s2[2], s3[2], o1[2], o2[2], o3[2];',
  pre='''
    const float intensity = limit * limit * limit * (32.0f / overallscale);''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      z.s3[c] = z.s2[c]; z.s2[c] = z.s1[c]; z.s1[c] = x[c];
      const float smooth = (z.s3[c] + z.s2[c] + z.s1[c]) / 3.0f;
      const float m1 = (z.s1[c] - z.s2[c]) * ((z.s1[c] - z.s2[c]) / 1.3f);
      const float m2 = (z.s2[c] - z.s3[c]) * ((z.s1[c] - z.s2[c]) / 1.3f);
      float sense = intensity * intensity * fabsf(m1 - m2);
      z.o3[c] = z.o2[c]; z.o2[c] = z.o1[c]; z.o1[c] = sense;
      if (z.o2[c] > sense) sense = z.o2[c];
      if (z.o3[c] > sense) sense = z.o3[c];
      if (sense > 1.0f) sense = 1.0f;
      x[c] = x[c] * (1.0f - sense) + smooth * sense;
      sense /= 2.0f;
      const float acc = (z.lastOut[c] * sense) + (x[c] * (1.0f - sense));
      z.lastOut[c] = x[c];
      x[c] = acc;
      if (dry_wet != 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
    }
    l = x[0]; r = x[1];'''),
]
