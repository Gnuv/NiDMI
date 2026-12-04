MODULES = [
dict(upstream='PeaksOnly', prefix='awpko', mesures='§426',
  doc='PeaksOnly: four allpasses (149, 179, 191 and 223 samples at 44.1 kHz, primes) each behind an arcsine — the\n'
      ' * transients smeared, only the peaks left standing. No control. A Mélange added (upstream has none).',
  params=[('dry_wet','Mélange',0,1,1,0.01)],
  fields='float ap[4][2][512]; int x[4];',
  pre='''
    static constexpr float LEN[4] = {149.0f, 179.0f, 191.0f, 223.0f};
    int m[4];
    for (int i = 0; i < 4; i++) { m[i] = (int)(LEN[i] * overallscale); if (m[i] > 511) m[i] = 511; if (m[i] < 1) m[i] = 1; }''',
  body='''
    float io[2] = {l, r};
    for (int st = 0; st < 4; st++) {
      int prev = z.x[st] - 1; if (prev < 0 || prev > m[st]) prev = m[st];
      for (int c = 0; c < 2; c++) {
        float v = io[c]; if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f; v = asinf(v);
        v -= z.ap[st][c][prev] * 0.5f;
        z.ap[st][c][z.x[st]] = v;
        io[c] = v * 0.5f;
      }
      z.x[st]--; if (z.x[st] < 0 || z.x[st] > m[st]) z.x[st] = m[st];
      for (int c = 0; c < 2; c++) io[c] += z.ap[st][c][z.x[st]];
    }
    for (int c = 0; c < 2; c++) { float v = io[c]; if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f; io[c] = asinf(v) * 0.63679f; }
    if (dry_wet < 1.0f) { io[0] = (io[0] * dry_wet) + (l * (1.0f - dry_wet)); io[1] = (io[1] * dry_wet) + (r * (1.0f - dry_wet)); }
    l = io[0]; r = io[1];'''),
dict(upstream='Pockey', prefix='awpky', mesures='§426',
  doc='Pockey: a lo-fi sampler — the signal µ-law encoded, quantized (« DeRez »), decoded, then sample-and-held at a\n'
      ' * lower rate (« DeFreq ») with a slew that softens the steps. The quantizing loop of the original (up to\n'
      ' * 4 096 subtractions a sample) is written as its closed form: a ceiling (a floor below zero) on the step.',
  params=[('defreq','DeFreq',0,1,0,0.01), ('derez','DeRez',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float last[2], held[2], soft[2], pos[2], fA, fB, rA, rB; bool init;',
  pre='''
    const float fMin = 0.08f / overallscale;
    z.fA = z.fB; z.fB = (powf(1.0f - defreq, 3.0f) * (0.6180339887f - fMin)) + fMin;
    z.rA = z.rB; z.rB = powf(derez * 0.6180339887f, 3.0f) + 0.000244140625f;
    if (!z.init) { z.fA = z.fB; z.rA = z.rB; z.init = true; }
    const float LN255 = 1.0f / logf(255.0f);
    int n = frames;''',
  body='''
    const float t = (float)n-- / frames;
    const float fr = (z.fA * t) + (z.fB * (1.0f - t)), rz = (z.rA * t) + (z.rB * (1.0f - t));
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c];
      float v = d; if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      if (v > 0.0f) v = logf(1.0f + (255.0f * v)) * LN255; else if (v < 0.0f) v = -logf(1.0f - (255.0f * v)) * LN255;
      if (v > 0.0f) v = ceilf(v / rz) * rz; else if (v < 0.0f) v = floorf(v / rz) * rz;
      v *= (1.0f - rz);
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      if (v > 0.0f) v = (exp2f(8.0f * v) - 1.0f) / 255.0f; else if (v < 0.0f) v = -(exp2f(-8.0f * v) - 1.0f) / 255.0f;
      z.pos[c] += fr;
      float o = z.held[c];
      if (z.pos[c] > 1.0f) {
        z.pos[c] -= 1.0f;
        z.held[c] = (z.last[c] * z.pos[c]) + (v * (1.0f - z.pos[c]));
        o = (z.held[c] * (1.0f - z.pos[c])) + (o * z.pos[c]);
      }
      float slew = fabsf(o - z.soft[c]) * fr; if (slew > 0.5f) slew = 0.5f;
      v = (o * slew) + (z.soft[c] * (1.0f - slew));
      z.last[c] = d; z.soft[c] = o;
      io[c] = dry_wet != 1.0f ? (v * dry_wet) + (d * (1.0f - dry_wet)) : v;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Holt', prefix='awholt', mesures='§426',
  doc='Holt: a lowpass made of Holt\'s double exponential smoothing (level and trend, the forecasting method), up to\n'
      ' * four poles in series (« Pôles », continuous), a sine soft clip after.',
  params=[('freq','Fréquence',0,1,1,0.01), ('reso','Résonance',0,1,0.5,0.01), ('poles','Pôles',0,1,1,0.01),
          ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float ps[4][2], pt[4][2];',
  pre='''
    float alpha = powf(freq, 4.0f) + 0.00001f; if (alpha > 1.0f) alpha = 1.0f;
    const float beta = (alpha * reso * reso) + 0.00001f;
    alpha += ((1.0f - beta) * powf(freq, 3.0f)); if (alpha > 1.0f) alpha = 1.0f;
    float w[4] = {1.0f, 1.0f, 1.0f, poles * 4.0f};
    if (w[3] < 1.0f) { w[0] = w[3]; w[1] = 0.0f; w[2] = 0.0f; w[3] = 0.0f; }
    else if (w[3] < 2.0f) { w[1] = w[3] - 1.0f; w[2] = 0.0f; w[3] = 0.0f; }
    else if (w[3] < 3.0f) { w[2] = w[3] - 2.0f; w[3] = 0.0f; }
    else w[3] -= 3.0f;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c];
      float v = d;
      for (int st = 0; st < 4; st++) {
        if (w[st] <= 0.0f) continue;
        const float trend = (beta * (v - z.ps[st][c])) + ((0.999f - beta) * z.pt[st][c]);
        const float fc = z.ps[st][c] + z.pt[st][c];
        v = (alpha * v) + ((0.999f - alpha) * fc);
        z.ps[st][c] = v; z.pt[st][c] = trend;
        v = (v * w[st]) + ((st == 0 ? d : z.ps[st - 1][c]) * (1.0f - w[st]));
      }
      if (output < 1.0f) v *= output;
      if (v > 1.2533141373f) v = 1.2533141373f; if (v < -1.2533141373f) v = -1.2533141373f;
      const float a = fabsf(v);
      v = a == 0.0f ? 0.0f : sinf(v * a) / a;
      io[c] = dry_wet < 1.0f ? (v * dry_wet) + (d * (1.0f - dry_wet)) : v;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='HardVacuum', prefix='awhvac', mesures='§426',
  doc='HardVacuum: a tube-like distortion in stages (up to four, « Drive »), « Warmth » making it asymmetrical, « Aura »\n'
      ' * a skew from the slew of the signal that brightens what moves.',
  params=[('drive','Drive',0,1,0,0.01), ('warmth','Chaleur',0,1,0,0.01), ('aura','Aura',0,1,0,0.01),
          ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float last[2];',
  pre='''
    float multistage = drive * 2.0f; if (multistage > 1.0f) multistage *= multistage;
    const float invwarmth = 1.0f - warmth, warm = warmth / 1.57079633f, auraV = aura * 3.1415926f;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c];
      float v = d;
      float skew = v - z.last[c]; z.last[c] = v;
      float br = fabsf(skew); if (br > 3.1415926f) br = 3.1415926f; br = sinf(br);
      skew = (skew > 0.0f ? br : -br) * auraV;
      skew *= v * 1.557079633f;
      for (float cd = multistage; cd > 0.0f; cd -= 1.0f) {
        const float dr = cd > 1.0f ? 1.557079633f : cd * (1.0f + (0.557079633f * invwarmth));
        const float pos = dr - warm, neg = dr + warm;
        br = fabsf(v) + skew; if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
        br = (br * dr) + skew; if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
        v = v > 0.0f ? (v * (1.0f - pos + skew)) + (br * (pos + skew)) : (v * (1.0f - neg + skew)) - (br * (neg + skew));
      }
      if (output != 1.0f) v *= output;
      io[c] = dry_wet != 1.0f ? (v * dry_wet) + (d * (1.0f - dry_wet)) : v;
    }
    l = io[0]; r = io[1];'''),
]
