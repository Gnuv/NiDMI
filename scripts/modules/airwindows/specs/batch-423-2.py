MIX = ('dry_wet','Mélange',0,1,1,0.01)
MIXNOTE = 'Upstream has no control; a module needs one: « Mélange » (1, the default, is upstream).'
def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
CURVE = '''
static inline float curveGain(float x) { const float a = fabsf(x * 4.0f); const float x2 = x * x; return sinf(a > 1.0f ? 4.0f : a) * x2 * x2; }'''
FINAL = '''
static inline float finalSide(float x, float& last, float* inter, bool& pos, bool& neg, int spacing) {
  if (x > 4.0f) x = 4.0f; if (x < -4.0f) x = -4.0f;
  if (x - last > 0.618033988749894f) x = last + 0.618033988749894f;
  if (x - last < -0.618033988749894f) x = last - 0.618033988749894f;
  if (pos) { if (x < last) last = 1.0f + x * 0.381966011250105f; else last = 0.618033988749894f + last * 0.618033988749894f; }
  pos = false;
  if (x > 1.618033988749894f) { pos = true; x = 1.0f + last * 0.381966011250105f; }
  if (neg) { if (x > last) last = -1.0f + x * 0.381966011250105f; else last = -0.618033988749894f + last * 0.618033988749894f; }
  neg = false;
  if (x < -1.618033988749894f) { neg = true; x = -1.0f + last * 0.381966011250105f; }
  inter[spacing] = x;
  x = last;
  for (int k = spacing; k > 0; k--) inter[k - 1] = inter[k];
  last = inter[0];
  return x;
}'''
MODULES = [
dict(upstream='Hype', prefix='awhyp', mesures='§423', notes=MIXNOTE,
  doc='a treble softener that takes the hype off digital highs: a delayed sample plus the sine of a\n * second difference.',
  params=[MIX], fields='float soft[2][10];',
  pre='''
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd == 3) cycleEnd = 4; if (cycleEnd > 4) cycleEnd = 4;''',
  body=mixed('''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* s = z.soft[c];
      if (cycleEnd == 4) { for (int k = 8; k > 0; k--) s[k] = s[k - 1]; }
      else if (cycleEnd == 2) { s[8] = s[6]; s[6] = s[4]; s[4] = s[2]; s[2] = s[0]; }
      else { s[8] = s[4]; s[4] = s[0]; }
      s[0] = x[c];
      float d = (s[0] - s[4]) - (s[4] - s[8]);
      d = d < -1.57079633f ? -1.57079633f : (d > 1.57079633f ? 1.57079633f : d);
      x[c] = s[8] + sinf(d) * 0.61803398f;
    }
    l = x[0]; r = x[1];''')),
dict(upstream='Balanced', prefix='awbal', mesures='§423',
  doc='reads a balanced pair: the difference of the two inputs, on both sides, raised by whole bits.',
  notes='Bounded at 6 bits (×32, +30 dB): upstream goes to 8 (×128), past the +36 dB the bench allows.',
  params=[('bitshift','Décalage',0,6,0,1,{'unit':'bits'})],
  pre='''
    const float gain = exp2f((float)((int)lrintf(bitshift) - 1));''',
  body='''
    const float side = (l - r) * gain;
    l = side; r = side;'''),
dict(upstream='EdIsDim', prefix='aweid', mesures='§423',
  doc='a mid/side DECODER, the reverse of MidSide: mid on the left in, side on the right in — the\n * knob trades one for the other.',
  params=[('mid_side','Mid/Side',0,1,0.5,0.01)],
  pre='''
    const float midGain = mid_side * 2.0f, sideGain = 2.0f - midGain;''',
  body='''
    const float a = l * midGain, b = r * sideGain;
    l = (a + b) * 0.5f; r = (a - b) * 0.5f;'''),
dict(upstream='MoNoam', prefix='awmno', mesures='§423',
  doc='monitoring checks: mono, side, either alone on one speaker, the side made in phase.',
  params=[('monitor','Écoute',0,7,0,1,{'options':['Tel quel','Mono','Mono à droite','Mono à gauche','Side','Side en phase','Side à droite','Side à gauche']})],
  pre='''
    const int mode = (int)lrintf(monitor);''',
  body='''
    if (mode != 0) {
      float mid = l + r, side = l - r;
      if (mode >= 1 && mode <= 3) side = 0.0f;
      if (mode >= 4) mid = 0.0f;
      l = (mid + side) * 0.5f; r = (mid - side) * 0.5f;
      if (mode >= 5) l = -l;
      if (mode == 2 || mode == 6) l = 0.0f;
      if (mode == 3 || mode == 7) r = 0.0f;
    }'''),
dict(upstream='Facet', prefix='awfac', mesures='§423',
  doc='a corner in the transfer curve: above the knob’s level, the slope bends to the knob — an edge\n * that adds its own artifact.',
  params=[('facet','Facette',0,1,1,0.01)],
  body='''
    if (l > facet) l = (l - facet) * facet + facet;
    if (l < -facet) l = (l + facet) * facet - facet;
    if (r > facet) r = (r - facet) * facet + facet;
    if (r < -facet) r = (r + facet) * facet - facet;'''),
dict(upstream='curve', prefix='awcrv', mesures='§423', notes=MIXNOTE,
  doc='the simplest compressor: a gain that loud samples pull down and quiet time lets back up.',
  params=[MIX], fields='float gain;', clear='z.gain = 1.0f;', helpers=CURVE,
  body=mixed('''
    l *= 0.5f; r *= 0.5f;
    if (z.gain < 0.0078125f) z.gain = 0.0078125f; if (z.gain > 1.0f) z.gain = 1.0f;
    l *= z.gain; r *= z.gain;
    z.gain += curveGain(l) + curveGain(r);
    l *= 2.0f; r *= 2.0f;''')),
dict(upstream='FinalClip', prefix='awfcl', mesures='§423', notes=MIXNOTE,
  doc='the last clipper of a chain: slew-limited, then ClipOnly2’s soft corners, with a latency of\n * one 44.1 kHz sample.',
  params=[MIX], fields='float last[2], inter[2][17]; bool pos[2], neg[2];', helpers=FINAL,
  pre='''
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;''',
  body=mixed('''
    l = finalSide(l, z.last[0], z.inter[0], z.pos[0], z.neg[0], spacing);
    r = finalSide(r, z.last[1], z.inter[1], z.pos[1], z.neg[1], spacing);''')),
dict(upstream='Recurve', prefix='awrcv', mesures='§423', notes=MIXNOTE,
  doc='curve with more headroom, and a hard ceiling just under full scale.',
  params=[MIX], fields='float gain;', clear='z.gain = 2.0f;', helpers=CURVE,
  body=mixed('''
    l *= 0.5f; r *= 0.5f;
    if (z.gain < 0.0078125f) z.gain = 0.0078125f; if (z.gain > 2.0f) z.gain = 2.0f;
    l *= z.gain; r *= z.gain;
    z.gain += curveGain(l) + curveGain(r);
    l *= 2.0f; r *= 2.0f;
    l = l > 0.9999f ? 0.9999f : (l < -0.9999f ? -0.9999f : l);
    r = r > 0.9999f ? 0.9999f : (r < -0.9999f ? -0.9999f : r);''')),
dict(upstream='Swell', prefix='awswl', mesures='§423',
  doc='an auto-swell: a note above the threshold fades in slowly, and fades away when it falls below.',
  params=[('thresh','Seuil',0,1,0.9,0.01),('swell','Gonflement',0,1,0.5,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  fields='float sw[2]; bool louder[2];',
  pre='''
    const float on = thresh * thresh * swell;
    const float speedOn = swell * swell * 0.001f / overallscale;
    const float off = on * swell;
    const float speedOff = sinf(swell) * 0.01f / overallscale;''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = x[c];
      if (fabsf(x[c]) > on && !z.louder[c]) z.louder[c] = true;
      if (fabsf(x[c]) < off && z.louder[c]) z.louder[c] = false;
      if (z.louder[c]) z.sw[c] = z.sw[c] * (1.0f - speedOn) + speedOn; else z.sw[c] *= 1.0f - speedOff;
      x[c] *= z.sw[c];
      if (dry_wet != 1.0f) x[c] = x[c] * dry_wet + dry * (1.0f - dry_wet);
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Dyno', prefix='awdyn', mesures='§423',
  doc='a waveshaper that turns loud peaks over: sin(x·|x|⁴)/|x|⁴ — transparent when quiet, folding\n * when pushed.',
  notes='Its knob says decibels directly (upstream: 0-1, shown ×24 − 12); below |x|⁴ = 1e-12 it takes the limit, x·1.165 (float).',
  params=[('input','Entrée',-12,12,0,0.1,{'unit':'dB'})],
  pre='''
    const float gain = powf(10.0f, input / 20.0f);''',
  body='''
    l *= gain; r *= gain;
    float d = l * l; d *= d;
    l = d > 1e-12f ? sinf(l * d) / d * 1.1654321f : l * 1.1654321f;
    d = r * r; d *= d;
    r = d > 1e-12f ? sinf(r * d) / d * 1.1654321f : r * 1.1654321f;'''),
]
