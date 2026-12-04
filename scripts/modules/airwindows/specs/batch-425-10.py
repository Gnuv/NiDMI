CONS = "('console','Console',0,2,0,1,{'options':['Neve','API','SSL']})"
PRE = '''
    const int ct = (int)console;
    const float iirAmount = ct == 1 ? 0.004096f : (ct == 2 ? 0.004913f : 0.005832f);
    const float threshold = ct == 1 ? 0.59969536f : (ct == 2 ? 0.84934656f : 0.33362176f);
    const float liir = iirAmount / overallscale;'''
HP = '''
      float& i = z.flip ? z.iA[c] : z.iB[c];
      i = (i * (1.0f - liir)) + (x[c] * liir);
      x[c] -= i;'''
SLEW = '''
      const float clamp = x[c] - z.last[c];
      if (clamp > lthr) x[c] = z.last[c] + lthr;
      if (-clamp > lthr) x[c] = z.last[c] - lthr;
      z.last[c] = x[c];'''
DENS = '''
      float b = fabsf(x[c]) * 1.57079633f;
      b = b > 1.57079633f ? 1.0f : sinf(b);
      x[c] = x[c] > 0.0f ? x[c] * (1.0f - density) + b * density : x[c] * (1.0f - density) - b * density;'''
def chan(up, prefix, doc, output, mid, pre2, note=None):
  params = [eval(CONS), ('drive','Drive',0,1,0,0.01)] + ([('output','Sortie',0,1,1,0.01)] if output else [])
  d = dict(upstream=up, prefix=prefix, mesures='§425', doc=doc, params=params,
    fields='float iA[2], iB[2], last[2]; bool flip;', pre=PRE + pre2,
    body='''
    float x[2] = {l, r}; const float d[2] = {l, r}; (void)d;
    for (int c = 0; c < 2; c++) {''' + HP + mid + SLEW + ('''
      if (output < 1.0f) x[c] *= output;''' if output else '') + '''
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];''')
  if note: d['notes'] = note
  return d
MODULES = [
chan('Channel4', 'awch4', 'a console channel: a gentle highpass, a sine saturation by the drive, a slew clamp — the\n * flavour of a Neve, an API or an SSL.', False, DENS, '''
    const float lthr = threshold / overallscale; const float density = drive * drive;''',
  'Its noise shaping to 32-bit float is left out (the card’s float path needs none).'),
chan('Channel5', 'awch5', 'Channel4 with an output: a gentle highpass, a sine saturation by the drive, a slew clamp —\n * a Neve, an API or an SSL.', True, DENS, '''
    const float lthr = threshold / overallscale; const float density = drive * drive;''',
  'Its noise shaping to 32-bit float is left out (the card’s float path needs none).'),
chan('Channel7', 'awch7', 'a console channel: a gentle highpass, Console7’s saturation by the drive and a fat sine past\n * its middle, a slew clamp not scaled by the rate — a Neve, an API or an SSL.', True, '''
      x[c] = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
      const float phat = sinf(x[c] * 1.57079633f);
      x[c] *= 1.2533141373155f;
      const float a = fabsf(x[c]);
      const float dist = sinf(x[c] * a) / (a == 0.0f ? 1.0f : a);
      x[c] = dist;
      if (density < 1.0f) x[c] = (d[c] * (1.0f - density)) + (dist * density);
      if (phattity > 0.0f) x[c] = (x[c] * (1.0f - phattity)) + (phat * phattity);''', '''
    const float lthr = threshold;
    float density = drive * 2.0f, phattity = density - 1.0f;
    if (density > 1.0f) density = 1.0f; if (phattity < 0.0f) phattity = 0.0f;''',
  'Its drive goes to 2 within the knob (0-1 → 0-2), as upstream.'),
]
