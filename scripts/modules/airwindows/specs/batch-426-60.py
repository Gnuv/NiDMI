import os, sys
_g = {}
exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-58.py')).read(), _g)
_m = dict(_g['MODULES'][0])
SIZES = [6480, 3660, 1720, 680, 9700, 6000, 2320, 940, 15220, 8460, 4540, 3200]
BASES = [3407, 1823, 859, 331, 4801, 2909, 1153, 461, 7607, 4217, 2269, 1597]
OFFS = [sum(SIZES[:i]) for i in range(12)]
pre = '''
    static const int OFF[12] = {%s};
    static const float BASE[12] = {%s};
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    const float size = (bigness * 1.77f) + 0.1f;
    const float regen = 0.0625f + (longness * 0.03125f);
    const float lowpass = (1.0f - (darkness * darkness)) / sqrtf(overallscale);
    const float interpolate = darkness * darkness * 0.6180339887498948f;
    const float thunderAmount = (0.3f - (longness * 0.22f)) * darkness * 0.1f;
    float wet = wetness * 2.0f, dry = 2.0f - wet;
    if (wet > 1.0f) wet = 1.0f; if (dry > 1.0f) dry = 1.0f;
    int dl[12];
    for (int k = 0; k < 12; k++) dl[k] = (int)(BASE[k] * size);
    if (!z.init) { for (int k = 0; k < 12; k++) z.cnt[k] = 1; z.init = true; }''' % (', '.join(map(str, OFFS)), ', '.join(map(str, BASES)))
body = _m['body']
a = body.index('      z.iC[c] = '); b = body.index('      z.iA[c] = ')
body = body[:a] + '      const float v = io[c];\n' + body[b:]
body = body.replace('''          z.prev[c][k] = z.fb[c][k];
          z.a[c][OFF[k] + z.cnt[k]] = x[c] + (z.fb[c][k] * regen);''', '''          z.prev[c][k] = z.fb[c][k];
          if (k == 0) z.th[c] = (z.th[c] * 0.99f) - (z.fb[c][0] * thunderAmount);
          z.a[c][OFF[k] + z.cnt[k]] = x[c] + ((z.fb[c][k] + (k == 0 ? z.th[c] : 0.0f)) * regen);''')
a = body.index('      if (cycleEnd >= 4)'); b = body.index('      z.iB[c] = ')
body = body[:a] + body[b:]
_m.update(upstream='Verbity', prefix='awverb',
  doc='Verbity: a dark, smooth reverb — three stages of four Householder-mixed delay lines (Galactic’s lengths),\n'
      ' * the feedback smoothed by Darkness and given a slow sub-sonic « thunder » on its first line, run at 44.1 kHz\n'
      ' * and interpolated back up, lowpassed before and after. Wetness adds the reverb over the dry (both full at 0.5).',
  params=[('bigness','Taille',0,1,0.25,0.01), ('longness','Durée',0,1,0,0.01), ('darkness','Obscurité',0,1,0.25,0.01),
          ('wetness','Mélange',0,1,0.25,0.01)],
  notes='About 520 KB of delay lines.',
  fields=__import__('re').sub(r'float a\[2\]\[\d+\]', 'float a[2][%d]' % sum(SIZES), _m['fields']).replace('iC[2];', 'iC[2]; float th[2];'),
  pre=pre, body=body)
MODULES = [_m]
