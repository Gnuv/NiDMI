MODULES = [
dict(upstream='EveryConsole', prefix='awevc', mesures='§426',
  doc='EveryConsole: the console curves of the family in one place, chosen by type — the original channel and buss\n'
      ' * (x ∓ x³), sine and arcsine, their crude parabolic forms, Console7 channel and buss, the polynomial sine and\n'
      ' * arcsine, ConsoleZero channel and buss — between an input and an output trim.',
  params=[('type','Type',0,11,0,1,{'options':['Channel','Buss','Sin','Asin','Sin grossier','Asin grossier',
                                              'Console7 Channel','Console7 Buss','Sin polynôme','Asin polynôme',
                                              'Zero Channel','Zero Buss']}),
          ('in_trim','Entrée',0,1,0.5,0.01), ('out_trim','Sortie',0,1,0.5,0.01)],
  notes='Its type is a selector of the twelve curves (upstream: (int)A*11.999 casts before multiplying, so only the\n'
        ' * first and the last are reachable).',
  helpers='''
static inline float evcCurve(int t, float x) {
  float h, f;
  switch (t) {
    case 0: h = x * 0.83f; f = fabsf(h); return x - (h * f * f);
    case 1: h = x * 0.885f; f = fabsf(h); return x + (h * f * f);
    case 2: if (x > 1.5707963f) x = 1.5707963f; if (x < -1.5707963f) x = -1.5707963f; return sinf(x);
    case 3: if (x > 1.0f) x = 1.0f; if (x < -1.0f) x = -1.0f; return asinf(x);
    case 4:
      if (x > 1.0f) x = 1.0f; else if (x > 0.0f) x = 1.0f - ((1.0f - x) * (1.0f - x));
      if (x < -1.0f) x = -1.0f; else if (x < 0.0f) x = -1.0f + ((1.0f + x) * (1.0f + x));
      return x;
    case 5:
      if (x > 1.0f) x = 1.0f; else if (x > 0.0f) x = 1.0f - sqrtf(1.0f - x);
      if (x < -1.0f) x = -1.0f; else if (x < 0.0f) x = -1.0f + sqrtf(1.0f + x);
      return x;
    case 6:
      if (x > 1.097f) x = 1.097f; if (x < -1.097f) x = -1.097f;
      return ((sinf(x * fabsf(x)) / (fabsf(x) == 0.0f ? 1.0f : fabsf(x))) * 0.8f) + (sinf(x) * 0.2f);
    case 7:
      if (x > 1.0f) x = 1.0f; if (x < -1.0f) x = -1.0f;
      return ((asinf(x * fabsf(x)) / (fabsf(x) == 0.0f ? 1.0f : fabsf(x))) * 0.618033988749895f) + (asinf(x) * 0.381966011250105f);
    case 8: { const float x2 = x * x, x3 = x2 * x, x5 = x3 * x2, x7 = x5 * x2, x9 = x7 * x2;
      return x + ((x5 / 128.0f) + (x9 / 262144.0f)) - ((x3 / 8.0f) + (x7 / 4096.0f)); }
    case 9: { const float x2 = x * x, x3 = x2 * x, x5 = x3 * x2, x7 = x5 * x2, x9 = x7 * x2;
      return x + (x3 / 4.0f) + (x5 / 8.0f) + (x7 / 16.0f) + (x9 / 32.0f); }
    case 10:
      if (x > 1.4137166941154f) x = 1.4137166941154f; if (x < -1.4137166941154f) x = -1.4137166941154f;
      return x > 0.0f ? (x / 2.0f) * (2.8274333882308f - x) : -(x / -2.0f) * (2.8274333882308f + x);
    default:
      if (x > 2.8f) x = 2.8f; if (x < -2.8f) x = -2.8f;
      return x > 0.0f ? (x * 2.0f) / (3.0f - x) : -(x * -2.0f) / (3.0f + x);
  }
}''',
  fields='float unused;',
  pre='''
    int t = (int)(type + 0.5f); if (t < 0) t = 0; if (t > 11) t = 11;
    const float inT = in_trim * 2.0f, outT = out_trim * 2.0f;''',
  body='''
    l = evcCurve(t, l * inT) * outT;
    r = evcCurve(t, r * inT) * outT;'''),
]
