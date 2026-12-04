WET = ('dry_wet','Mélange',0,1,1,0.01)
RND = '''
static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }'''
MODULES = [
dict(upstream='PhaseNudge', prefix='awpnu', mesures='§426',
  doc='a golden-ratio allpass of up to 1500 samples between a soft saturation and its undoing — the\n * phase nudged, the sound loosened.',
  params=[('nudge','Décalage',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float dL[1503], dR[1503]; int one, maxdelay;', clear='z.one = 1; z.maxdelay = 9001;',
  pre='''
    const float outAll = 0.618033988749894848204586f;
    const int target = (int)(nudge * nudge * nudge * 1501.0f);''',
  helpers='''
static inline float pnIn(float x) { x /= 4.0f; const float b = sinf(fabsf(x)); return x > 0.0f ? b : -b; }
static inline float pnOut(float x) { const float b = 1.0f - cosf(fabsf(x)); return (x > 0.0f ? x - b : x + b) * 4.0f; }''',
  body='''
    const float dryL = l, dryR = r;
    l = pnIn(l); r = pnIn(r);
    if (abs(z.maxdelay - target) > 1500) z.maxdelay = target;
    if (z.maxdelay < target) { z.maxdelay++; z.dL[z.maxdelay] = (z.dL[0] + z.dL[z.maxdelay - 1]) / 2.0f; z.dR[z.maxdelay] = (z.dR[0] + z.dR[z.maxdelay - 1]) / 2.0f; }
    if (z.maxdelay > target) { z.maxdelay--; z.dL[z.maxdelay] = (z.dL[0] + z.dL[z.maxdelay]) / 2.0f; z.dR[z.maxdelay] = (z.dR[0] + z.dR[z.maxdelay]) / 2.0f; }
    int ap = z.one - 1; if (ap < 0 || ap > z.maxdelay) ap = z.maxdelay;
    l -= z.dL[ap] * outAll; r -= z.dR[ap] * outAll;
    if (z.one < 0 || z.one > 1502) z.one = 0;
    z.dL[z.one] = l; z.dR[z.one] = r;
    l *= outAll; r *= outAll;
    z.one--; if (z.one < 0 || z.one > z.maxdelay) z.one = z.maxdelay;
    l += z.dL[z.one]; r += z.dR[z.one];
    l = pnOut(l); r = pnOut(r);
    if (dry_wet < 1.0f) { l = dryL * (1.0f - dry_wet) + l * dry_wet; r = dryR * (1.0f - dry_wet) + r * dry_wet; }'''),
dict(upstream='ClipOnly', prefix='awco1', mesures='§426',
  doc='the first ClipOnly: nothing until the signal goes over −0.2 dB, then only the samples around the\n * over softened — one sample of latency.',
  params=[WET], notes='Upstream has no control: « Mélange » is added (a module needs one); its dry is not delayed.',
  fields='float last[2]; bool pos[2], neg[2];',
  helpers='''
static inline float co1(float x, float& last, bool& pos, bool& neg) {
  const float h = 0.7390851332151606f, sf = 1.0f - h, rc = 0.9549925859f;
  if (x > 4.0f) x = 4.0f; if (x < -4.0f) x = -4.0f;
  if (pos) { if (x < last) last = (rc * h) + (x * sf); else last = (last * h) + (rc * sf); }
  pos = false;
  if (x > rc) { pos = true; x = (rc * h) + (last * sf); }
  if (neg) { if (x > last) last = (-rc * h) + (x * sf); else last = (last * h) + (-rc * sf); }
  neg = false;
  if (x < -rc) { neg = true; x = (-rc * h) + (last * sf); }
  const float y = last;
  last = x;
  return y;
}''',
  body='''
    const float dryL = l, dryR = r;
    l = co1(l, z.last[0], z.pos[0], z.neg[0]); r = co1(r, z.last[1], z.pos[1], z.neg[1]);
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''),
dict(upstream='Texturize', prefix='awtex', mesures='§426',
  doc='a noise that follows the sound: a random walk turned at each zero crossing, shaped by the level\n * and let through where the signal slews — texture, bright or punchy.',
  params=[('bright','Brillance',0,1,0.5,0.01), ('punchy','Punch',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,0.5,0.01)],
  notes='Its noise is a xorshift (upstream: the dither state).',
  helpers=RND,
  fields='float last[2], iir[2], nA[2], nB[2], nC[2]; bool pol[2], flip[2]; uint32_t seed[2];',
  clear='z.flip[0] = z.flip[1] = true; z.seed[0] = 2463534242u; z.seed[1] = 88675123u;',
  pre='''
    const float slewAmount = ((bright * bright * 4.0f) + 0.71f) / overallscale;
    const float dyn = punchy * punchy;
    const float wet = powf(dry_wet, 5.0f);''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      if (x[c] < 0.0f) { if (z.pol[c]) z.flip[c] = z.nA[c] < 0.0f; z.pol[c] = false; } else z.pol[c] = true;
      const float n = rnd(z.seed[c]);
      if (z.flip[c]) z.nA[c] += n; else z.nA[c] -= n;
      z.flip[c] = !z.flip[c];
      x[c] = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
      if (dyn < 0.4999f) x[c] = (x[c] * dyn * 2.0f) + (sinf(x[c]) * (1.0f - (dyn * 2.0f)));
      if (dyn > 0.5001f) x[c] = (asinf(x[c]) * ((dyn * 2.0f) - 1.0f)) + (x[c] * (1.0f - ((dyn * 2.0f) - 1.0f)));
      z.nB[c] = sinf(z.nA[c] * (0.2f - (dyn * 0.125f)) * fabsf(x[c]));
      float slew = fabsf(x[c] - z.last[c]) * slewAmount;
      z.last[c] = x[c] * (0.86f - (dyn * 0.125f));
      if (slew > 1.0f) slew = 1.0f;
      float ii = slew * 2.472f; ii *= ii; if (ii > 1.0f) ii = 1.0f;
      z.iir[c] = (z.iir[c] * (1.0f - ii)) + (z.nB[c] * ii);
      z.nB[c] = (z.iir[c] * slew) + (z.nC[c] * (1.0f - slew));
      z.nC[c] = z.nB[c];
      x[c] = (z.nC[c] * wet) + (d[c] * (1.0f - wet));
    }
    l = x[0]; r = x[1];'''),
]
