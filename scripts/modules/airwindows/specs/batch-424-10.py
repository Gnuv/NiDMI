PASS = '''
// Highpass2 / Lowpass2: up to four one-pole stages (poles 0-4, the last partial), two sets interleaved; the cutoff
// bends with the level (soft / hard).
static inline float p2Stage(float x, float& iir, float amt, float w, bool high) {
  iir = iir * (1.0f - amt) + x * amt;
  return ((high ? x - iir : iir) * w) + x * (1.0f - w);
}'''
def pass2(up, prefix, high, doc, label, fdef=0, fnote=''):
  return dict(upstream=up, prefix=prefix, mesures='§424', doc=doc,
    params=[('freq', label, 0, 1, fdef, 0.01), ('tight', 'Doux/Dur', -1, 1, 0, 0.01), ('poles', 'Pôles', 0, 4, 1, 0.01), ('dry_wet', 'Mélange', 0, 1, 1, 0.01)],
    notes='Its knobs say −1 to 1 (softness) and 0 to 4 (poles) directly (upstream: 0-1).' + fnote,
    helpers=PASS,
    fields='float iir[2][8]; bool flip;', clear='z.flip = true;',
    pre='''
    float iirAmount = freq; if (iirAmount < 0.0000001f) iirAmount = 0.0000001f; if (iirAmount > 1.0f) iirAmount = 1.0f;
    float tt = tight; if (tt < 0.0f) tt *= 0.5f;
    float w[4] = {1.0f, 1.0f, 1.0f, poles};
    if (w[3] < 1.0f) { w[0] = w[3]; w[1] = w[2] = w[3] = 0.0f; }
    else if (w[3] < 2.0f) { w[1] = w[3] - 1.0f; w[2] = w[3] = 0.0f; }
    else if (w[3] < 3.0f) { w[2] = w[3] - 2.0f; w[3] = 0.0f; }
    else w[3] -= 3.0f;''',
    body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    const int a = z.flip ? 0 : 1;
    for (int c = 0; c < 2; c++) {
      float off = tt > 0.0f ? (1.0f - tt) + fabsf(x[c]) * tt : (1.0f + tt) + (1.0f - fabsf(x[c])) * tt;
      off = off < 0.0000001f ? 0.0000001f : (off > 1.0f ? 1.0f : off);
      const float amt = off * iirAmount;
      for (int k = 0; k < 4; k++) if (w[k] > 0.0f) x[c] = p2Stage(x[c], z.iir[c][k * 2 + a], amt, w[k], %s);
      if (dry_wet < 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];''' % ('true' if high else 'false'))
MODULES = [
pass2('Highpass2', 'awhp2', True, 'the simplest highpass, made better: up to four one-pole stages, the cutoff bending with the\n * level — loose or tight.', 'Passe-haut'),
pass2('Lowpass2', 'awlp2', False, 'the simplest lowpass, made better: up to four one-pole stages, the cutoff bending with the\n * level — soft or hard.', 'Passe-bas', 1, ' Its cutoff opens fully by default (upstream: closed, the sound silenced until set).'),
dict(upstream='Capacitor2', prefix='awca2', mesures='§424',
  doc='a highpass and a lowpass of one-pole stages taken in turn from a set of six — the « capacitor »\n * whose cutoff bends with the level (non-linearity), its settings chased smoothly.',
  params=[('lowpass','Passe-bas',0,1,1,0.01),('highpass','Passe-haut',0,1,0,0.01),('nonlin','Non-linéarité',0,1,0,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  notes='cbrt is not among the externals’ imports: powf(x, 1/3).',
  fields='float hp[2][6], lp[2][6], lowBase, highBase, wet, lastLow, lastHigh, lastWet; int count;',
  clear='z.lowBase = 1.0f; z.wet = 1.0f; z.lastLow = z.lastHigh = z.lastWet = 1000.0f;',
  pre='''
    static constexpr uint8_t kPair[6][2] = {{1, 3}, {2, 4}, {1, 5}, {2, 3}, {1, 4}, {2, 5}};
    const float lowChase = lowpass * lowpass, highChase = highpass * highpass;
    const float nl = 1.0f + (1.0f - nonlin) * 6.0f;
    const float nonLinTrim = 1.5f / powf(nl, 1.0f / 3.0f);
    const float lowSpeed = 300.0f / (fabsf(z.lastLow - lowChase) + 1.0f);
    const float highSpeed = 300.0f / (fabsf(z.lastHigh - highChase) + 1.0f);
    const float wetSpeed = 300.0f / (fabsf(z.lastWet - dry_wet) + 1.0f);
    z.lastLow = lowChase; z.lastHigh = highChase; z.lastWet = dry_wet;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    z.lowBase = (z.lowBase * lowSpeed + lowChase) / (lowSpeed + 1.0f);
    z.highBase = (z.highBase * highSpeed + highChase) / (highSpeed + 1.0f);
    z.wet = (z.wet * wetSpeed + dry_wet) / (wetSpeed + 1.0f);
    z.count++; if (z.count > 5) z.count = 0;
    const uint8_t st[3] = {0, kPair[z.count][0], kPair[z.count][1]};
    for (int c = 0; c < 2; c++) {
      const float diel = fabsf(2.0f - ((x[c] + nl) / nl));
      const float la = z.lowBase * diel, ha = z.highBase * diel;
      float v = x[c];
      for (int k = 0; k < 3; k++) {
        float& h = z.hp[c][st[k]]; h = h * (1.0f - ha) + v * ha; v -= h;
        float& q = z.lp[c][st[k]]; q = q * (1.0f - la) + v * la; v = q;
      }
      x[c] = d[c] * (1.0f - z.wet) + v * nonLinTrim * z.wet;
    }
    l = x[0]; r = x[1];'''),
]
