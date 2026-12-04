MIX = ('dry_wet','Mélange',0,1,1,0.01)
MIXNOTE = 'Upstream has no control; a module needs one: « Mélange » (1, the default, is upstream).'
def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
BITGAIN = '''
static inline void bitPan(float vol, float pan, float& gl, float& gr) {   // gains by whole bit shifts, as upstream
  const float g = vol * 0.5f + 0.05f;
  const int bits = (int)floorf(1.0f / g);
  int sl = bits - 3, sr = bits - 3;
  const float pc = pan * 2.0f - 1.0f;
  const float att = 1.0f - fabsf(pc);
  int panBits = 20; if (att > 0.0f) panBits = (int)floorf(1.0f / att);
  if (pc > 0.25f) sl += panBits;
  if (pc < -0.25f) sr += panBits;
  sl = sl < -2 ? -2 : (sl > 17 ? 17 : sl); sr = sr < -2 ? -2 : (sr > 17 ? 17 : sr);
  gl = sl == 17 ? 0.0f : exp2f((float)-sl);
  gr = sr == 17 ? 0.0f : exp2f((float)-sr);
}'''
MODULES = [
dict(upstream='DCVoltage', prefix='awdcv', mesures='§423',
  doc='adds a constant voltage — a DC offset, for control voltages or tests; ±1 at the ends.',
  params=[('voltage','Tension',-1,1,0,0.01)],
  body='''
    l += voltage; r += voltage;'''),
dict(upstream='LeftoMono', prefix='awlmo', mesures='§423', notes=MIXNOTE,
  doc='the left channel on both sides.', params=[MIX], body=mixed('''
    r = l;''')),
dict(upstream='RightoMono', prefix='awrmo', mesures='§423', notes=MIXNOTE,
  doc='the right channel on both sides.', params=[MIX], body=mixed('''
    l = r;''')),
dict(upstream='BitDualPan', prefix='awbdp', mesures='§423',
  doc='a volume and a pan for each input channel, in whole bit shifts (6 dB steps): clean,\n * exact, and coarse on purpose.',
  params=[('l_vol','Volume G',0,1,0.5,0.01),('l_pan','Pan G',0,1,0,0.01),('r_vol','Volume D',0,1,0.5,0.01),('r_pan','Pan D',0,1,1,0.01)],
  helpers=BITGAIN,
  pre='''
    float LgL, LgR, RgL, RgR;
    bitPan(l_vol, l_pan, LgL, LgR);
    bitPan(r_vol, r_pan, RgL, RgR);''',
  body='''
    const float ml = l, mr = r;
    l = ml * LgL + mr * RgL;
    r = ml * LgR + mr * RgR;'''),
dict(upstream='PurestConsoleBuss', prefix='awpcb', mesures='§423', notes=MIXNOTE,
  doc='the buss of the most uncoloured Console: arcsine of the sum, to undo the channels’ sine.',
  params=[MIX], body=mixed('''
    l = asinf(l > 1.0f ? 1.0f : (l < -1.0f ? -1.0f : l));
    r = asinf(r > 1.0f ? 1.0f : (r < -1.0f ? -1.0f : r));''')),
dict(upstream='PurestConsoleChannel', prefix='awpcc', mesures='§423', notes=MIXNOTE,
  doc='the channel of the most uncoloured Console: a sine on each channel, undone by the buss.',
  params=[MIX], body=mixed('''
    l = sinf(l); r = sinf(r);''')),
dict(upstream='ContentHideD', prefix='awchd', mesures='§423', notes=MIXNOTE + ' Its random timer is a xorshift of the state.',
  doc='hides the content now and then: a short duck to silence every two to three seconds, at\n * random — for demos that must not be ripped.',
  params=[MIX], fields='float timer; uint32_t seed;', clear='z.seed = 0x9e3779b9u;',
  body=mixed('''
    float duck = 0.0f;
    z.timer -= 1.0f / overallscale;
    if (z.timer < 441.0f) duck = 1.0f - z.timer / 441.0f;
    if (z.timer > 44100.0f) duck = (z.timer - 44100.0f) / 441.0f;
    if (duck > 1.0f) duck = 1.0f;
    duck = sinf((1.0f - duck) * 1.57f);
    if (z.timer < 1.0f || z.timer > 441000.0f) {
      z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
      z.timer = 100000.0f * ((float)(z.seed >> 8) * (1.0f / 16777216.0f) + 2.0f);
    }
    l *= duck; r *= duck;''')),
dict(upstream='MidSide', prefix='awmsd', mesures='§423',
  doc='a mid/side ENCODER: mid on the left, side on the right — the knob trades one for the other.',
  params=[('mid_side','Mid/Side',0,1,0.5,0.01)],
  pre='''
    const float sideGain = mid_side * 2.0f, midGain = 2.0f - sideGain;''',
  body='''
    const float mid = (l + r) * midGain, side = (l - r) * sideGain;
    l = mid; r = side;'''),
dict(upstream='EveryTrim', prefix='awetr', mesures='§423',
  doc='left, right, mid, side and master trims, ±12 dB each.',
  notes='Its knobs say decibels directly (upstream: 0-1, shown ×24 − 12).',
  params=[('left','Gauche',-12,12,0,0.1,{'unit':'dB'}),('right','Droite',-12,12,0,0.1,{'unit':'dB'}),('mid','Mid',-12,12,0,0.1,{'unit':'dB'}),
          ('side','Side',-12,12,0,0.1,{'unit':'dB'}),('master','Général',-12,12,0,0.1,{'unit':'dB'})],
  pre='''
    const float mg = powf(10.0f, master / 20.0f) * 0.5f;
    const float lg = powf(10.0f, left / 20.0f) * mg, rg = powf(10.0f, right / 20.0f) * mg;
    const float midg = powf(10.0f, mid / 20.0f), sideg = powf(10.0f, side / 20.0f);''',
  body='''
    const float m = (l + r) * midg, sd = (l - r) * sideg;
    l = (m + sd) * lg; r = (m - sd) * rg;'''),
dict(upstream='HermeTrim', prefix='awhtr', mesures='§423',
  doc='EveryTrim for fine work: left, right, mid, side and master, ±1.5 dB each.',
  notes='Its knobs say decibels directly (upstream: 0-1, shown ×3 − 1.5).',
  params=[('left','Gauche',-1.5,1.5,0,0.01,{'unit':'dB'}),('right','Droite',-1.5,1.5,0,0.01,{'unit':'dB'}),('mid','Mid',-1.5,1.5,0,0.01,{'unit':'dB'}),
          ('side','Side',-1.5,1.5,0,0.01,{'unit':'dB'}),('master','Général',-1.5,1.5,0,0.01,{'unit':'dB'})],
  pre='''
    const float mg = powf(10.0f, master / 20.0f) * 0.5f;
    const float lg = powf(10.0f, left / 20.0f) * mg, rg = powf(10.0f, right / 20.0f) * mg;
    const float midg = powf(10.0f, mid / 20.0f), sideg = powf(10.0f, side / 20.0f);''',
  body='''
    const float m = (l + r) * midg, sd = (l - r) * sideg;
    l = (m + sd) * lg; r = (m - sd) * rg;'''),
]
