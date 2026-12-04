WET = ('dry_wet','Mélange',0,1,1,0.01)
MIXN = 'Upstream has no control: « Mélange » is added (a module needs one).'
MODULES = [
dict(upstream='LRConvolve', prefix='awlrc', mesures='§426',
  doc='LRConvolve: the left times the right, square-rooted — one convolved with the other, sent to both sides.',
  params=[WET], notes=MIXN,
  body='''
    const float d0 = l, d1 = r;
    const float m = sqrtf(fabsf(l) * fabsf(r));
    float o = 0.0f;
    if (l > 0.0f && r > 0.0f) o = m;
    if (l < 0.0f && r > 0.0f) o = -m;
    if (l > 0.0f && r < 0.0f) o = -m;
    if (l < 0.0f && r < 0.0f) o = m;
    l = (d0 * (1.0f - dry_wet)) + (o * dry_wet); r = (d1 * (1.0f - dry_wet)) + (o * dry_wet);'''),
dict(upstream='LRConvolve2', prefix='awlrc2', mesures='§426',
  doc='LRConvolve2: one side shaped by the other, the « Soar » lifting what was nearly silent.',
  params=[('soar','Envol',0,1,0,0.01)],
  pre='''
    const float soarV = 0.3f - (soar * 0.3f);''',
  body='''
    float o = 0.0f;
    const float inL = fabsf(l) + (soarV * soarV), inR = fabsf(r) + (soarV * soarV);
    const float v = sqrtf(inR / inL) * inL;
    if ((l > 0.0f && r > 0.0f) || (l < 0.0f && r < 0.0f)) { o = v - soarV; if (o < 0.0f) o = 0.0f; }
    if ((l < 0.0f && r > 0.0f) || (l > 0.0f && r < 0.0f)) { o = -v + soarV; if (o > 0.0f) o = 0.0f; }
    l = r = o;'''),
dict(upstream='SlewOnly', prefix='awslo', mesures='§426',
  doc='SlewOnly: only the slew of the sound, the difference from one sample to the next — what Slew takes away.',
  params=[WET], notes=MIXN, fields='float last[2];',
  body='''
    const float d0 = l, d1 = r;
    float o0 = (l - z.last[0]) * 2.302585092994045684f, o1 = (r - z.last[1]) * 2.302585092994045684f;
    z.last[0] = l; z.last[1] = r;
    o0 = o0 > 1.0f ? 1.0f : (o0 < -1.0f ? -1.0f : o0);
    o1 = o1 > 1.0f ? 1.0f : (o1 < -1.0f ? -1.0f : o1);
    l = (d0 * (1.0f - dry_wet)) + (o0 * dry_wet); r = (d1 * (1.0f - dry_wet)) + (o1 * dry_wet);'''),
dict(upstream='PurestDualPan', prefix='awpdp', mesures='§426',
  doc='PurestDualPan: a volume and a pan for each side, glided over the block.',
  params=[('l_vol','Volume G',0,1,0.5,0.01), ('l_pan','Pan G',0,1,0,0.01), ('r_vol','Volume D',0,1,0.5,0.01), ('r_pan','Pan D',0,1,1,0.01)],
  fields='float gL[2], pL[2], gR[2], pR[2];',
  clear='z.gL[0] = z.gL[1] = 0.5f; z.gR[0] = z.gR[1] = 0.5f; z.pR[0] = z.pR[1] = 1.0f;',
  pre='''
    z.gL[0] = z.gL[1]; z.gL[1] = l_vol; z.pL[0] = z.pL[1]; z.pL[1] = l_pan;
    z.gR[0] = z.gR[1]; z.gR[1] = r_vol; z.pR[0] = z.pR[1]; z.pR[1] = r_pan;
    int n = frames;''',
  body='''
    const float t = (float)n-- / frames;
    float LpR = ((z.pL[0] * t) + (z.pL[1] * (1.0f - t))) * 1.57079633f; float LpL = 1.57079633f - LpR;
    LpR = sinf(LpR); LpL = sinf(LpL);
    float gl = ((z.gL[0] * t) + (z.gL[1] * (1.0f - t))) * 2.0f; gl = powf(gl, gl + 0.618033988749894848f);
    float RpR = ((z.pR[0] * t) + (z.pR[1] * (1.0f - t))) * 1.57079633f; float RpL = 1.57079633f - RpR;
    RpR = sinf(RpR); RpL = sinf(RpL);
    float gr = ((z.gR[0] * t) + (z.gR[1] * (1.0f - t))) * 2.0f; gr = powf(gr, gr + 0.618033988749894848f);
    const float a = l, b = r;
    l = (LpL * gl * a) + (RpL * gr * b);
    r = (LpR * gl * a) + (RpR * gr * b);'''),
]
