import os, sys
_g = {}
exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-56.py')).read(), _g)
_m = dict(_g['MODULES'][0])
pre = _m['pre']
a = pre.index('    int cycleEnd'); b = pre.index('    const float regen')
pre = pre[:a] + '''    float dz = derez / overallscale;
    if (dz < 0.0005f) dz = 0.0005f; if (dz > 1.0f) dz = 1.0f;
    dz = 1.0f / (float)((int)(1.0f / dz));
''' + pre[b:]
body = _m['body']
a = body.index('    z.cycle++;'); b = body.index('    float outv[2];')
body = body[:a] + '''    z.bc += dz;
    for (int c = 0; c < 2; c++) { z.bs[c] += (in2[c] + z.bin[c]) * dz; z.bin[c] = in2[c]; }
    if (z.bc > 1.0f) {
      z.bc = 0.0f;
      float o[2][4];
      for (int c = 0; c < 2; c++) {
        const float x = z.bs[c] + z.bun[c];
        for (int k = 0; k < 4; k++) z.a[c][OFF[k] + z.cnt[k]] = x + (z.fb[1 - c][k] * regen);
        z.bun[c] = z.bs[c];
      }
      for (int st = 0; st < 3; st++) {
        const int b = st * 4;
        for (int k = 0; k < 4; k++) { z.cnt[b + k]++; if (z.cnt[b + k] < 0 || z.cnt[b + k] > dl[b + k]) z.cnt[b + k] = 0; }
        for (int c = 0; c < 2; c++) {
          for (int k = 0; k < 4; k++) o[c][k] = z.a[c][OFF[b + k] + z.cnt[b + k]];
          const float sum = o[c][0] + o[c][1] + o[c][2] + o[c][3];
          for (int k = 0; k < 4; k++) {
            const float h = o[c][k] - (sum - o[c][k]);
            if (st < 2) z.a[c][OFF[b + 4 + k] + z.cnt[b + 4 + k]] = h; else z.fb[c][k] = h;
          }
        }
      }
      for (int c = 0; c < 2; c++) {
        z.bz[c][2] = z.bz[c][1]; z.bz[c][1] = z.bz[c][0];
        z.bz[c][0] = (o[c][0] + o[c][1] + o[c][2] + o[c][3]) / 8.0f;
        z.bs[c] = 0.0f;
      }
    }
    for (int c = 0; c < 2; c++) {
      const float X = z.bc, *q = z.bz[c];
      const float CB = (q[2] * (1.0f - X)) + (q[1] * X);
      const float BA = (q[1] * (1.0f - X)) + (q[0] * X);
      z.ref[c][0] = (q[1] + (CB * (1.0f - X)) + (BA * X)) * 0.125f;
    }
''' + body[b:].replace('z.ref[c][z.cycle]', 'z.ref[c][0]')
_m.update(upstream='Galactic3', prefix='awgal3',
  doc=_m['doc'].replace('Galactic:', 'Galactic3:').replace(', run at 44.1 kHz\n * and interpolated back up,',
      ', run at a reduced rate (Derez) and\n * rebuilt by a Bezier curve,'),
  params=[p if p[0] != 'bigness' else p for p in _m['params'][:3]] + [('derez','Derez',0,1,1,0.01)] + _m['params'][3:],
  fields=_m['fields'].replace('int cycle;', 'float bc, bs[2], bin[2], bun[2], bz[2][3];'),
  pre=pre, body=body)
MODULES = [_m]
