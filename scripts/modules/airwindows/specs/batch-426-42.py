import os, sys
_g = {}
exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-24.py')).read(), _g)
MODULES = [
dict(upstream='Pressure5', prefix='awprs5', mesures='§426',
  doc='Pressure5: Pressure4\'s linked « mu » compressor, its mu curve now steered by the slew of the output (« Patte/Griffe »\n'
      ' * pushes it either way), up to 4× output gain and ClipOnly2 at the end; above 48 kHz fixed lowpasses at 24 kHz.',
  params=[('pressure','Pression',0,1,0,0.01), ('speed','Vitesse',0,1,0.25,0.01), ('mu','Mu',0,1,1,0.01),
          ('pawclaw','Patte/Griffe',0,1,0.5,0.01), ('output','Sortie',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers=_g['CLIP2'],
  fields='float k[5]; float ma[2][2], mb[2][2]; float muSpeed[2], muCoef[2]; float slewMax; '
         'float last[2], inter[2][17]; bool wp[2], wn[2]; bool flip, init;',
  pre='''
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    const float threshold = 1.0f - (pressure * 0.95f);
    const float makeup = 1.0f / threshold;
    float release = powf(1.28f - speed, 5.0f) * 32768.0f;
    const float fastest = sqrtf(release) / overallscale;
    release /= overallscale;
    const float paws = -(pawclaw - 0.5f) * 1.618033988749894f;
    const float outputGain = (output * 2.0f) * (output * 2.0f);
    const float ff = 24000.0f / s->rate;
    const bool fix = ff < 0.4999f;
    if (fix) {
      const float K = tanf(3.14159265f * ff), norm = 1.0f / (1.0f + K / 0.7071f + K * K);
      z.k[0] = K * K * norm; z.k[1] = 2.0f * z.k[0]; z.k[2] = z.k[0]; z.k[3] = 2.0f * (K * K - 1.0f) * norm; z.k[4] = (1.0f - K / 0.7071f + K * K) * norm;
    }
    if (!z.init) { z.muSpeed[0] = z.muSpeed[1] = 10000.0f; z.muCoef[0] = z.muCoef[1] = 1.0f; z.init = true; }''',
  body='''
    const float dry0 = l, dry1 = r;
    float io[2] = {l * makeup, r * makeup};
    if (fix) for (int c = 0; c < 2; c++) {
      const float t = (io[c] * z.k[0]) + z.ma[c][0];
      z.ma[c][0] = (io[c] * z.k[1]) - (t * z.k[3]) + z.ma[c][1];
      z.ma[c][1] = (io[c] * z.k[2]) - (t * z.k[4]);
      io[c] = t;
    }
    float sense = fabsf(io[0]); if (fabsf(io[1]) > sense) sense = fabsf(io[1]);
    float mew = sinf(mu + (z.slewMax * paws));
    const bool positive = mew >= 0.0f; if (!positive) mew = -mew;
    const int f = z.flip ? 0 : 1;
    float& sp = z.muSpeed[f]; float& kc = z.muCoef[f];
    if (sense > threshold) {
      const float vary = threshold / sense;
      const float att = sqrtf(fabsf(sp));
      kc = ((kc * (att - 1.0f)) + (vary < threshold ? threshold : vary)) / att;
    } else {
      const float q = sp * sp;
      kc = ((kc * (q - 1.0f)) + 1.0f) / q;
    }
    sp = ((sp * (sp - 1.0f)) + fabsf(sense * release) + fastest) / sp;
    float coef = positive ? kc * kc : sqrtf(fabsf(kc));
    coef = (coef * mew) + (kc * (1.0f - mew));
    z.flip = !z.flip;
    const float dry[2] = {dry0, dry1};
    float sm = 0.0f;
    for (int c = 0; c < 2; c++) {
      float v = io[c] * coef * outputGain;
      if (fix) {
        const float t = (v * z.k[0]) + z.mb[c][0];
        z.mb[c][0] = (v * z.k[1]) - (t * z.k[3]) + z.mb[c][1];
        z.mb[c][1] = (v * z.k[2]) - (t * z.k[4]);
        v = t;
      }
      if (dry_wet != 1.0f) v = (v * dry_wet) + (dry[c] * (1.0f - dry_wet));
      const float sl = fabsf(v - z.last[c]); if (sl > sm) sm = sl;
      io[c] = clipOnly2(v, z.last[c], z.inter[c], z.wp[c], z.wn[c], spacing);
    }
    z.slewMax = sm;
    l = io[0]; r = io[1];'''),
]
