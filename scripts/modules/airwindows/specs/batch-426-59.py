import os, sys
_g = {}
exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-58.py')).read(), _g)
_m = dict(_g['MODULES'][0])
LINE = 9901
OFFS = [LINE * i for i in range(12)]
pre = '''
    static const int OFF[12] = {%s};
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    const float size = (delay * 0.9f) + 0.1f;
    const float ir = 1.0f - regen;
    const float rgn = (1.0f - (ir * ir)) * 0.123f;
    const float echo = 0.6180339887498948f + ((1.0f - 0.6180339887498948f) * (1.0f - thick));
    const float interpolate = (1.0f - echo) * 0.381966011250105f;
    float wt = wet * 2.0f, dry = 2.0f - wt;
    if (wt > 1.0f) wt = 1.0f; if (dry > 1.0f) dry = 1.0f;
    const int delayM = (int)sqrtf(9900.0f * size);
    int dl[12];
    dl[8] = (int)(9900.0f * size);
    static const int CH[11] = {9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3};
    int prevd = dl[8];
    for (int k = 0; k < 11; k++) { dl[CH[k]] = (int)(prevd * echo); prevd = dl[CH[k]]; }
    if (!z.init) { for (int k = 0; k < 12; k++) z.cnt[k] = 1; z.cm = 1; z.init = true; }''' % ', '.join(map(str, OFFS))
body = _m['body']
a = body.index('    float x[2];'); b = body.index('    z.cycle++;')
body = body[:a] + '    float x[2] = {l, r};\n' + body[b:]
body = body.replace('''    if (z.cycle == cycleEnd) {
      float o[2][4];''', '''    if (z.cycle == cycleEnd) {
      float o[2][4];
      for (int c = 0; c < 2; c++) z.m[c][z.cm] = x[c];
      z.cm++; if (z.cm < 0 || z.cm > delayM) z.cm = 0;
      for (int c = 0; c < 2; c++) x[c] = z.m[c][z.cm];''')
body = body.replace('if (st < 2) z.a[c][OFF[b + 4 + k] + z.cnt[b + 4 + k]] = h; else z.fb[c][k] = h;',
                    'if (st < 2) z.a[c][OFF[b + 4 + k] + z.cnt[b + 4 + k]] = h; else z.fb[(k & 1) ? c : 1 - c][k] = h;')
a = body.index('      z.iB[c] = '); b = body.index('      io[c] = ')
body = (body[:a] + body[b:].replace('(z.iB[c] * wet)', '(v * wt)', 1)).replace('* regen)', '* rgn)')
_m.update(upstream='Chamber2', prefix='awcha2',
  doc='Chamber2: a reverb chamber — a short predelay, then three stages of four Householder-mixed delay lines whose\n'
      ' * lengths shrink by « echo » (Thick: from equal lengths to the golden ratio), the last feeding the first through\n'
      ' * a smoothing of its own (two of the four crossed between sides), run at 44.1 kHz and interpolated back up.\n'
      ' * Wet adds the reverb over the dry (both full at 0.5).',
  params=[('delay','Délai',0,1,0.34,0.01), ('regen','Régén.',0,1,0.31,0.01), ('thick','Épaisseur',0,1,0.28,0.01),
          ('wet','Mélange',0,1,0.25,0.01)],
  notes='About 950 KB of delay lines: with Thick at 0 the twelve lines are all 9 900 samples long.',
  fields='float a[2][%d]; float m[2][101]; int cnt[12]; int cm; float fb[2][4], prev[2][4]; float ref[2][9]; '
         'int cycle; bool init;' % (LINE * 12),
  pre=pre, body=body)
MODULES = [_m]
