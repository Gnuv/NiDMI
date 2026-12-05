SIZES = [7491, 7533, 5789, 5747, 4841, 4871, 3119, 3089, 2213, 2223, 1337, 1331]
OFFS = [sum(SIZES[:i]) for i in range(12)]
MODULES = [
dict(upstream='StereoEnsemble', prefix='awsens', mesures='§426',
  doc='StereoEnsemble: twelve fixed delays (from about 30 to 170 ms, scaled by Depth), six per side at their own\n'
      ' * levels — each right tap also carries the left tap before it — mixed against the dry, run at 44.1 kHz and\n'
      ' * interpolated back up.',
  params=[('depth','Profondeur',0,1,0.5,0.01), ('fx_level','Niveau effet',0,1,1,0.01)],
  notes='About 198 KB of delay lines.',
  fields='float d[%d]; int one[12]; float refL[5], refR[5]; int cycle; bool init;' % sum(SIZES),
  pre='''
    static const int OFF[12] = {%s};
    static const float BASE[12] = {7481, 7523, 5779, 5737, 4831, 4861, 3109, 3079, 2203, 2213, 1327, 1321};
    static const float LEV[12] = {0.75f, 0.15f, 0.15f, 0.75f, 0.63f, 0.27f, 0.27f, 0.63f, 0.48f, 0.32f, 0.32f, 0.48f};
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    const float delayfactor = 0.66f + (depth / 3.0f);
    const float dryG = 1.0f - (fx_level * 0.65f);
    int maxd[12];
    for (int k = 0; k < 12; k++) maxd[k] = (int)(BASE[k] * delayfactor);
    if (!z.init) { for (int k = 0; k < 12; k++) z.one[k] = 1; z.init = true; }''' % ', '.join(map(str, OFFS)),
  body='''
    z.cycle++;
    if (z.cycle == cycleEnd) {
      float oL = 0.0f, oR = 0.0f, temp = 0.0f;
      for (int k = 0; k < 12; k++) {
        float* dl = z.d + OFF[k];
        dl[z.one[k]] = (k & 1) ? r : l;
        z.one[k]--; if (z.one[k] < 0 || z.one[k] > maxd[k]) z.one[k] = maxd[k];
        if (k & 1) { temp += dl[z.one[k]]; oR += temp * LEV[k]; }
        else { temp = dl[z.one[k]]; oL += temp * LEV[k]; }
      }
      const float vl = (oL * fx_level) + (l * dryG), vr = (oR * fx_level) + (r * dryG);
      float* R[2] = {z.refL, z.refR};
      const float v[2] = {vl, vr};
      for (int c = 0; c < 2; c++) {
        float* f = R[c];
        if (cycleEnd == 4) { f[0] = f[4]; f[2] = (f[0] + v[c]) / 2.0f; f[1] = (f[0] + f[2]) / 2.0f; f[3] = (f[2] + v[c]) / 2.0f; f[4] = v[c]; }
        if (cycleEnd == 3) { f[0] = f[3]; f[2] = (f[0] + f[0] + v[c]) / 3.0f; f[1] = (f[0] + v[c] + v[c]) / 3.0f; f[3] = v[c]; }
        if (cycleEnd == 2) { f[0] = f[2]; f[1] = (f[0] + v[c]) / 2.0f; f[2] = v[c]; }
        if (cycleEnd == 1) f[0] = v[c];
      }
      z.cycle = 0;
    }
    l = z.refL[z.cycle]; r = z.refR[z.cycle];'''),
]
