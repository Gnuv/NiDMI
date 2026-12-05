import os, sys
_g = {}
exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-49.py')).read(), _g)
_s1 = [m for m in _g['MODULES'] if m['upstream'] == 'Srsly'][0]
HELP = _s1['helpers'] + '''
static inline float srRunNl(const SrBp& c, float* s, float x, float nl) {
  float a = fabsf(c.a0 * (1.0f + (x * nl))); if (a > 1.0f) a = 1.0f;
  const float t = (x * a) + s[0];
  s[0] = (-t * c.b1) + s[1];
  s[1] = (x * -a) - (t * c.b2);
  return t;
}'''
def srs(up, prefix, v3):
  run = (lambda f, st, x: 'srRunNl(%s, z.%s, %s, nl)' % (f, st, x)) if v3 else (lambda f, st, x: 'srRun(%s, z.%s, %s)' % (f, st, x))
  params = [('center','Centre',0,1,0.5,0.01), ('space','Espace',0,1,0.5,0.01), ('level','Niveau',0,1,1,0.01),
            ('q','Q',0,1,0.5,0.01)]
  if v3: params.append(('nonlin','Non-linéaire',0,1,0.5,0.01))
  params.append(('dry_wet','Mélange',0,1,1,0.01))
  pre = _s1['pre'] + '''
    float gainM = center * 2.0f, gainS = space * 2.0f;
    if (gainS > 1.0f) { gainM /= gainS; %s }
    if (gainM > 1.0f) gainM = 1.0f;''' % ('gainS *= gainS;' if v3 else '')
  if v3: pre += '\n    const float nl = nonlin * nonlin;'
  ins = ('l', 'r') if v3 else ('sinf(l)', 'sinf(r)')
  body = ('''
    const float dl = l, dr = r;
    const float sl = %s, sr2 = %s;
    float mid = sl + sr2;
    const float rawmid = mid * 0.5f;
    float side = sl - sr2;
    const float boostside = side * depthS;
    const float m2v = %s;
    const float m7v = -%s * 2.0f;
    const float m10v = -%s * 2.0f;
    const float s3v = %s * 2.0f;
    const float s5v = -%s * 5.0f;
    mid = (m2v + m7v + m10v) * depthM;
    side = (s3v + s5v + boostside) * depthS;
    const float isoL = sl - rawmid, isoR = sr2 - rawmid;
    const float L3 = %s, R3 = %s;
    const float L7 = %s * 3.0f, R7 = %s * 3.0f;
    const float pl = ((mid + side) / 2.0f) + ((L3 + L7) * depthS);
    const float pr = ((mid - side) / 2.0f) + ((R3 + R7) * depthS);
    const float om = (sl + sr2) * gainM;
    float os = (sl - sr2) * gainS;''' % (ins[0], ins[1],
      run('M2','m2','mid'), run('M7','m7','mid'), run('M10','m10','mid'), run('S3','s3','side'), run('S5','s5','side'),
      run('B3','l3','isoL'), run('B3','r3','isoR'), run('B7','l7','isoL'), run('B7','r7','isoR')))
  if v3:
    body += '''
    float ol = ((om + os) / 2.0f) + pl, orr = ((om - os) / 2.0f) + pr;
    if (level < 1.0f) { ol *= level; orr *= level; }
    l = (ol * dry_wet) + (dl * (1.0f - dry_wet));
    r = (orr * dry_wet) + (dr * (1.0f - dry_wet));'''
  else:
    body += '''
    if (os > 1.57079633f) os = 1.57079633f; if (os < -1.57079633f) os = -1.57079633f;
    os = sinf(os) * gainS;
    float ol = ((om + os) / 2.0f) + pl, orr = ((om - os) / 2.0f) + pr;
    if (level < 1.0f) { ol *= level; orr *= level; }
    if (ol > 1.0f) ol = 1.0f; if (ol < -1.0f) ol = -1.0f;
    if (orr > 1.0f) orr = 1.0f; if (orr < -1.0f) orr = -1.0f;
    l = (asinf(ol) * dry_wet) + (dl * (1.0f - dry_wet));
    r = (asinf(orr) * dry_wet) + (dr * (1.0f - dry_wet));'''
  doc = (_s1['doc'].replace('Srsly:', up + ':') +
         ('\n * Here the mid and side levels are set too (Center, Space), and each bandpass’s gain follows its own input\n'
          ' * (Nonlin); no sine/arcsine frame.' if v3 else
          '\n * Here the mid and side levels are set too (Center, Space), the side sine-saturated.'))
  return dict(upstream=up, prefix=prefix, mesures='§426', doc=doc, params=params, helpers=HELP,
              fields=_s1['fields'], pre=pre, body=body)
MODULES = [srs('Srsly2', 'awsrs2', False), srs('Srsly3', 'awsrs3', True)]
