MODULES = [
dict(upstream='Pop2', prefix='awpop2', mesures='§426',
  doc='Pop2: a punchy vari-mu compressor — two coefficient sets taking turns, attack and release as speeds, a squared\n'
      ' * gain, then ClipOnly2 (the clip held one 44.1 kHz sample late, its overshoot rounded).',
  params=[('compress','Compression',0,1,0.5,0.01), ('attack','Attaque',0,1,0.5,0.01),
          ('release','Relâchement',0,1,0.5,0.01), ('drive','Drive',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float coefA[2], coefB[2], speedA[2], speedB[2]; float last[2]; float inter[2][17]; '
         'bool posClip[2], negClip[2]; bool flip, init;',
  pre='''
    int spacing = (int)floorf(overallscale);
    if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    const float ic = 1.0f - compress;
    const float threshold = 1.0f - ((1.0f - (ic * ic)) * 0.9f);
    const float a2 = attack * attack;
    const float atk = ((a2 * a2 * 100000.0f) + 10.0f) * overallscale;
    const float r2 = release * release;
    const float rel = ((r2 * r2 * release * 2000000.0f) + 20.0f) * overallscale;
    const float maxRelease = rel * 4.0f;
    const float preGain = 1.0f / threshold;
    const float makeup = sqrtf(1.0f / threshold) * drive;
    if (!z.init) {
      for (int c = 0; c < 2; c++) { z.coefA[c] = z.coefB[c] = 1.0f; z.speedA[c] = z.speedB[c] = 1000.0f; }
      z.init = true;
    }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = dry * preGain;
      float& co = z.flip ? z.coefA[c] : z.coefB[c];
      float& sp = z.flip ? z.speedA[c] : z.speedB[c];
      if (fabsf(v) > threshold) {
        const float vary = threshold / fabsf(v);
        const float ma = sqrtf(fabsf(sp));
        co = co * (ma - 1.0f);
        co += vary < threshold ? threshold : vary;
        co /= ma;
        sp = ((sp * (sp - 1.0f)) + rel) / sp;
        if (sp > maxRelease) sp = maxRelease;
      } else {
        co = co * ((sp * sp) - 1.0f);
        co = (co + 1.0f) / (sp * sp);
        sp = ((sp * (sp - 1.0f)) + atk) / sp;
      }
      v *= co * co;
      v *= makeup;
      if (v > 4.0f) v = 4.0f; if (v < -4.0f) v = -4.0f;
      float& ls = z.last[c];
      if (z.posClip[c]) {
        if (v < ls) ls = 0.7058208f + (v * 0.2609148f);
        else ls = 0.2491717f + (ls * 0.7390851f);
      }
      z.posClip[c] = false;
      if (v > 0.9549925859f) { z.posClip[c] = true; v = 0.7058208f + (ls * 0.2609148f); }
      if (z.negClip[c]) {
        if (v > ls) ls = -0.7058208f + (v * 0.2609148f);
        else ls = -0.2491717f + (ls * 0.7390851f);
      }
      z.negClip[c] = false;
      if (v < -0.9549925859f) { z.negClip[c] = true; v = -0.7058208f + (ls * 0.2609148f); }
      float* im = z.inter[c];
      im[spacing] = v;
      v = ls;
      for (int x = spacing; x > 0; x--) im[x - 1] = im[x];
      ls = im[0];
      io[c] = (dry * (1.0f - dry_wet)) + (v * dry_wet);
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
dict(upstream='Thunder', prefix='awthun', mesures='§426',
  doc='Thunder: a bass-protecting compressor — the lows of each side, and of their sum, are taken out by a gated\n'
      ' * cubic-limited integrator, the rest is levelled by a linked vari-mu, then the lows come back modulated by the\n'
      ' * sum’s own bass.',
  params=[('thunder','Tonnerre',0,1,0,0.01), ('trim','Sortie',0,1,1,0.01)],
  notes='Faithful to upstream: only the first of its two coefficient sets ever runs (its turn flag never flips).',
  fields='float coef, speed; float gate[2], ia[2], ib[2]; float am, bm, cm; bool init;',
  pre='''
    const float th = thunder * 0.4f;
    float threshold = 1.0f - (th * 2.0f);
    if (threshold < 0.01f) threshold = 0.01f;
    const float makeup = 1.0f / threshold;
    const float rb = 1.28f - th;
    const float rel = (rb * rb * rb * rb * rb * 32768.0f) / overallscale;
    const float fastest = sqrtf(rel);
    const float EQ = (0.0275f / s->rate) * 32000.0f;
    const float dcblock = EQ / 300.0f;
    const float basstrim = (0.01f / EQ) + 1.0f;
    if (!z.init) { z.speed = 10000.0f; z.coef = 1.0f; z.init = true; }''',
  body='''
    float io[2] = {l * makeup, r * makeup};
    float res[2];
    for (int c = 0; c < 2; c++) {
      const float v = io[c];
      if (z.gate[c] < fabsf(v)) z.gate[c] = v; else z.gate[c] -= dcblock;
      z.ia[c] += v * EQ * th;
      z.ia[c] -= z.ia[c] * z.ia[c] * z.ia[c] * EQ;
      if (z.ia[c] > z.gate[c]) z.ia[c] -= dcblock;
      if (z.ia[c] < -z.gate[c]) z.ia[c] += dcblock;
      z.ib[c] = (z.ib[c] * (1.0f - EQ)) + (z.ia[c] * basstrim * EQ);
      res[c] = z.ib[c];
    }
    z.am += (io[0] + io[1]) * EQ * th;
    z.am -= z.am * z.am * z.am * EQ;
    z.bm = (z.bm * (1.0f - EQ)) + (z.am * basstrim * EQ);
    z.cm = (z.cm * (1.0f - EQ)) + (z.bm * EQ);
    const float rm = fabsf(z.cm);
    io[0] -= z.ib[0] * th; io[1] -= z.ib[1] * th;
    float sense = fabsf(io[0]);
    if (fabsf(io[1]) > sense) sense = fabsf(io[1]);
    if (sense > threshold) {
      const float vary = threshold / sense;
      const float ma = sqrtf(fabsf(z.speed));
      z.coef = z.coef * (ma - 1.0f);
      z.coef += vary < threshold ? threshold : vary;
      z.coef /= ma;
    } else {
      z.coef = z.coef * ((z.speed * z.speed) - 1.0f);
      z.coef = (z.coef + 1.0f) / (z.speed * z.speed);
    }
    z.speed = ((z.speed * (z.speed - 1.0f)) + fabsf(sense * rel) + fastest) / z.speed;
    const float g = z.coef * z.coef;
    l = ((io[0] * g) + (res[0] * rm)) * trim;
    r = ((io[1] * g) + (res[1] * rm)) * trim;'''),
]
