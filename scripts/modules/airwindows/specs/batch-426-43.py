def atmo(up, prefix, channel):
  return dict(upstream=up, prefix=prefix, mesures='§426',
    doc='%s: Atmosphere\'s %s — the input level glided, %s thirteen slew clamps on a golden-ratio ladder of\n'
        ' * thresholds against the last thirteen inputs%s.' % (up, 'channel' if channel else 'buss',
        'a sine encode, then' if channel else '', '' if channel else ', then the arcsine decode'),
    params=[('input','Entrée',0,1,1,0.01)],
    fields='float last[2][13]; float gainchase, setting, chasespeed; bool init;',
    pre='''
    static constexpr float TH[13] = {0.618033988749894f, 0.679837387624884f, 0.747821126387373f, 0.82260323902611f,
      0.904863562928721f, 0.995349919221593f, 1.094884911143752f, 1.204373402258128f, 1.32481074248394f,
      1.457291816732335f, 1.603020998405568f, 1.763323098246125f, 1.939655408070737f};
    const float itos = 1.0f / overallscale;
    if (!z.init) { z.gainchase = -90.0f; z.setting = -90.0f; z.chasespeed = 350.0f; z.init = true; }
    if (z.setting != input) { z.chasespeed *= 2.0f; z.setting = input; }
    if (z.chasespeed > 2500.0f) z.chasespeed = 2500.0f;
    if (z.gainchase < 0.0f) z.gainchase = input;''',
    body='''
    z.chasespeed *= 0.9999f; z.chasespeed -= 0.01f; if (z.chasespeed < 350.0f) z.chasespeed = 350.0f;
    z.gainchase = ((z.gainchase * z.chasespeed) + input) / (z.chasespeed + 1.0f);
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c] * z.gainchase;
      const float dry = v;%s
      float* ls = z.last[c];
      for (int i = 0; i < 13; i++) {
        const float th = TH[i] * itos, cl = v - ls[i];
        if (cl > th) v = ls[i] + th;
        if (-cl > th) v = ls[i] - th;
      }
      for (int i = 12; i > 0; i--) ls[i] = ls[i - 1];
      ls[0] = dry;%s
      io[c] = v;
    }
    l = io[0]; r = io[1];''' % ('\n      v = sinf(v);' if channel else '',
      '' if channel else '\n      if (v > 1.0f) v = 1.0f;\n      if (v < -1.0f) v = -1.0f;\n      v = asinf(v);'))
MODULES = [atmo('AtmosphereChannel', 'awatmc', True), atmo('AtmosphereBuss', 'awatmb', False)]
