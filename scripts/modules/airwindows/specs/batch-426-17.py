MODULES = [
dict(upstream='Distortion', prefix='awdist', mesures='§426',
  doc='Distortion: five distortions to choose — Density, Drive, Spiral, Mojo, Dyno — between averaging\n * stages that grow with the sample rate.',
  params=[('input','Entrée',0,1,0.5,0.01), ('mode','Mode',0,4,0,1,{'options':['Density','Drive','Spiral','Mojo','Dyno']}),
          ('output','Sortie',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float pIn[2][9], pOut[2][9];',
  pre='''
    int stages = (int)floorf(s->rate / 25000.0f); if (stages > 8) stages = 8;
    const float inG = powf(10.0f, ((input - 0.5f) * 24.0f) / 20.0f), outG = powf(10.0f, ((output - 0.5f) * 24.0f) / 20.0f);
    const int md = (int)lrintf(mode);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c]; float x = d * inG;
      for (int k = 0; k < stages; k++) { const float t = (x + z.pIn[c][k]) * 0.5f; z.pIn[c][k] = x; x = t; }
      switch (md) {
        case 0: x = sinf(x > 1.570796327f ? 1.570796327f : (x < -1.570796327f ? -1.570796327f : x)); break;
        case 1: x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
                x -= x * (fabsf(x) * 0.6f) * (fabsf(x) * 0.6f); x *= 1.5f; break;
        case 2: x = x > 1.2533141373155f ? 1.2533141373155f : (x < -1.2533141373155f ? -1.2533141373155f : x);
                x = sinf(x * fabsf(x)) / (fabsf(x) == 0.0f ? 1.0f : fabsf(x)); break;
        case 3: { const float mj = powf(fabsf(x), 0.25f); if (mj > 0.0f) x = (sinf(x * mj * 1.570796327f) / mj) * 0.987654321f; } break;
        default: { const float dy = powf(fabsf(x), 4.0f); if (dy > 0.0f) x = (sinf(x * dy) / dy) * 1.1654321f; } break;
      }
      for (int k = 1; k < stages / 2; k++) { const float t = (x + z.pOut[c][k]) * 0.5f; z.pOut[c][k] = x; x = t; }
      if (outG != 1.0f) x *= outG;
      io[c] = dry_wet != 1.0f ? (x * dry_wet) + (d * (1.0f - dry_wet)) : x;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='PurestEcho', prefix='awpech', mesures='§426',
  doc='PurestEcho: an echo of four taps at a quarter, half, three quarters and the whole of its time,\n * each at its level — no feedback, nothing but the taps.',
  params=[('time','Temps',0,1,1,0.01), ('tap1','Prise 1',0,1,1,0.01), ('tap2','Prise 2',0,1,0,0.01), ('tap3','Prise 3',0,1,0,0.01), ('tap4','Prise 4',0,1,0,0.01)],
  notes='Its buffer is a ring (upstream: a doubled one): 256 KB of state, in PSRAM. Its taps are counted in samples, as upstream.',
  fields='float dl[2][32768]; int gcount;',
  pre='''
    const int lim = (int)(65535 * 0.499f);
    const float tm = time * time * 0.999f;
    const float gT = 1.0f / (1.0f + tap1 + tap2 + tap3 + tap4), tT = gT * 0.5f;
    const float tap[4] = {tap1, tap2, tap3, tap4};
    int pos[4], bef[4], aft[4]; float vb[4], va[4];
    for (int k = 0; k < 4; k++) {
      const float at = lim * tm * 0.25f * (k + 1);
      pos[k] = (int)at; const float frac = at - pos[k];
      vb[k] = (1.0f - frac) * tap[k]; va[k] = frac * tap[k];
      bef[k] = pos[k] - 1 < 0 ? 0 : pos[k] - 1; aft[k] = pos[k] + 1;
    }
    const int N = lim;   // upstream mirrors each write lim samples on''',
  body='''
    if (z.gcount < 0 || z.gcount > lim) z.gcount = lim;
    const int g = z.gcount;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* b = z.dl[c]; b[g] = io[c] * tT;
      float acc = 0.0f;
      for (int k = 3; k >= 0; k--) {
        int i = g + bef[k]; acc += b[i >= N ? i - N : i] * vb[k];
        i = g + aft[k]; acc += b[i >= N ? i - N : i] * va[k];
      }
      for (int k = 3; k >= 0; k--) { const int i = g + pos[k]; acc += b[i >= N ? i - N : i] * tap[k]; }
      io[c] = (io[c] * gT) + acc;
    }
    z.gcount--;
    l = io[0]; r = io[1];'''),
dict(upstream='ConsoleMCBuss', prefix='awcmcb', mesures='§426',
  doc='the bus of ConsoleMC: a sub-bass trim, a blend of two arcsines, a slew clamp, its master fader glided\n * and set three times along the way.',
  params=[('master','Master',0,1,1,0.01)],
  fields='float lastS[2], sub[2][4]; float gA, gB;',
  clear='z.gA = z.gB = 1.0f;',
  pre='''
    z.gA = z.gB; z.gB = sqrtf(master);
    const float thresh = 0.5171104f / overallscale, subTrim = 0.001f / overallscale;
    int n = frames;''',
  body='''
    const float t = (float)n-- / frames;
    const float gain = (z.gA * t) + (z.gB * (1.0f - t));
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float x = io[c];
      float sb = x * subTrim;
      for (int k = 0; k < 4; k++) {
        const float sc = 0.5f + fabsf(sb * 0.5f);
        sb = z.sub[c][k] + (sinf(z.sub[c][k] - sb) * sc); z.sub[c][k] = sb * sc;
      }
      sb = sb > 0.25f ? 0.25f : (sb < -0.25f ? -0.25f : sb);
      x -= sb * 16.0f;
      if (gain < 1.0f) x *= gain;
      x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
      x = ((asinf(x * fabsf(x)) / (fabsf(x) == 0.0f ? 1.0f : fabsf(x))) * 0.618033988749894848f) + (asinf(x) * 0.381966011250105f);
      if (gain < 1.0f) x *= gain;
      float& ls = z.lastS[c];
      float tmp = x; const float clamp = x - ls;
      if (ls > 1.0f) ls = 1.0f; if (ls < -1.0f) ls = -1.0f;
      const float sinew = thresh * cosf(ls);
      if (clamp > sinew) tmp = ls + sinew;
      if (-clamp > sinew) tmp = ls - sinew;
      x = ls = tmp;
      if (gain < 1.0f) x *= gain;
      io[c] = x;
    }
    l = io[0]; r = io[1];'''),
]
