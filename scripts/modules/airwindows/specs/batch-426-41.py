MODULES = [
dict(upstream='Distance2', prefix='awdst2', mesures='§426',
  doc='Distance2: Atmosphere\'s cascade of thirteen slew clamps (a golden-ratio ladder of thresholds) as air absorption,\n'
      ' * an offset like Loud\'s, then two averaging lowpasses — a sound moved further away.',
  notes='Its offset drops the constant term of the original (offsetScale² in, the same out, with a gain between: a DC on silence).',
  params=[('distance','Distance',0,1,0.85,0.01), ('dark','Sombre',0,1,0.618,0.01), ('dry_wet','Mélange',0,1,0.618,0.01)],
  fields='float last[2][13]; float third[2], lastS[2];',
  pre='''
    static constexpr float TH[13] = {0.618033988749894f, 0.679837387624884f, 0.747821126387373f, 0.82260323902611f,
      0.904863562928721f, 0.995349919221593f, 1.094884911143752f, 1.204373402258128f, 1.32481074248394f,
      1.457291816732335f, 1.603020998405568f, 1.763323098246125f, 1.939655408070737f};
    const float itos = 1.0f / overallscale;
    float softslew = (distance * distance * distance * 24.0f) + 0.6f;
    softslew *= overallscale;
    const float filt = softslew * dark, second = filt / 3.0f, thirdf = filt / 5.0f;
    const float offsetScale = distance * 0.1618f;
    const float levelcorrect = 1.0f + ((filt / 12.0f) * distance);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = io[c];
      const float off = -(z.lastS[c] - v);
      v += off * offsetScale;
      v *= dry_wet;
      v *= softslew;
      float* ls = z.last[c];
      for (int i = 0; i < 13; i++) {
        const float th = TH[i] * itos, cl = v - ls[i];
        if (cl > th) v = ls[i] + th;
        if (-cl > th) v = ls[i] - th;
      }
      for (int i = 12; i > 0; i--) ls[i] = ls[i - 1];
      ls[0] = dry;
      v *= levelcorrect;
      v /= softslew;
      v -= off * offsetScale;
      v += z.third[c] * thirdf; v /= (thirdf + 1.0f);
      v += z.lastS[c] * second; v /= (second + 1.0f);
      z.third[c] = z.lastS[c];
      z.lastS[c] = v;
      v *= levelcorrect;
      io[c] = dry_wet != 1.0f ? (v * dry_wet) + (dry * (1.0f - dry_wet)) : v;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Biquad2', prefix='awbqd2', mesures='§426',
  doc='Biquad2: Biquad with its settings chased smoothly (the frequency slowly, faster upward), a sine before and an\n'
      ' * arcsine after, and for low corners an average of up to ten taps after the filter; « Inv/Mélange » bipolar.',
  params=[('type','Type',0,3,0,1,{'options':['Passe-bas','Passe-haut','Passe-bande','Coupe-bande']}),
          ('freq','Fréquence',0,1,0.5,0.01), ('q','Q',0,1,0.5,0.01), ('output','Sortie',0,1,1,0.01),
          ('inv_wet','Inv/Mélange',0,1,1,0.01)],
  fields='float fc, rc, oc, wc; float m[2][4]; float b[2][10]; bool init;',
  pre='''
    const int t = (int)lrintf(type) + 1;
    float average = freq * freq;
    float ftarget = (average * 0.39f) / overallscale;
    if (ftarget < 0.0015f / overallscale) ftarget = 0.0015f / overallscale;
    float rtarget = (q * q * 49.99f) + 0.01f; if (rtarget < 1.0f) rtarget = 1.0f;
    float otarget = output; if (t < 3) otarget /= sqrtf(rtarget);
    const float wtarget = (inv_wet * 2.0f) - 1.0f;
    average = (1.0f - average) * 10.0f;
    if (t == 1 || t == 3) average = 1.0f;
    float fw[10]; float gain = average;
    for (int i = 0; i < 10; i++) { if (gain > 1.0f) { fw[i] = 1.0f; gain -= 1.0f; } else { fw[i] = gain; gain = 0.0f; } }
    if (average < 1.0f) average = 1.0f;
    for (int i = 0; i < 10; i++) fw[i] /= average;
    if (!z.init) { z.fc = 0.0015f; z.rc = 0.001f; z.oc = 1.0f; z.wc = 1.0f; z.init = true; }''',
  body='''
    float cs = z.fc < ftarget ? 500000.0f : 50000.0f;
    cs /= z.rc; cs *= overallscale;
    z.fc = ((z.fc * cs) + ftarget) / (cs + 1.0f);
    const float fast = 1000.0f * overallscale;
    z.rc = ((z.rc * fast) + rtarget) / (fast + 1.0f);
    z.oc = ((z.oc * fast) + otarget) / (fast + 1.0f);
    z.wc = ((z.wc * fast) + wtarget) / (fast + 1.0f);
    float fcc = z.fc; if (fcc > 0.49f) fcc = 0.49f;
    const float K = tanf(3.14159265f * fcc), norm = 1.0f / (1.0f + K / z.rc + K * K);
    float k0, k1, k2, k3;
    if (t == 1) { k0 = K * K * norm; k1 = 2.0f * k0; k2 = k0; k3 = 2.0f * (K * K - 1.0f) * norm; }
    else if (t == 2) { k0 = norm; k1 = -2.0f * k0; k2 = k0; k3 = 2.0f * (K * K - 1.0f) * norm; }
    else if (t == 3) { k0 = K / z.rc * norm; k1 = 0.0f; k2 = -k0; k3 = 2.0f * (K * K - 1.0f) * norm; }
    else { k0 = (1.0f + K * K) * norm; k1 = 2.0f * (K * K - 1.0f) * norm; k2 = k0; k3 = k1; }
    const float k4 = (1.0f - K / z.rc + K * K) * norm;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = sinf(io[c]);
      float* m = z.m[c];
      const float o = k0 * v + k1 * m[0] + k2 * m[1] - k3 * m[2] - k4 * m[3];
      m[1] = m[0]; m[0] = v; m[3] = m[2]; m[2] = o;
      v = o;
      if (v > 1.0f) v = 1.0f;
      if (v < -1.0f) v = -1.0f;
      float* bb = z.b[c];
      for (int i = 9; i > 0; i--) bb[i] = bb[i - 1];
      bb[0] = v;
      v *= fw[0];
      for (int i = 1; i < 10; i++) v += bb[i] * fw[i];
      if (v > 1.0f) v = 1.0f;
      if (v < -1.0f) v = -1.0f;
      v = asinf(v);
      if (z.oc < 1.0f) v *= z.oc;
      if (z.wc < 1.0f) v = (v * z.wc) + (dry * (1.0f - fabsf(z.wc)));
      io[c] = v;
    }
    l = io[0]; r = io[1];'''),
]
