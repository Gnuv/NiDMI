CON9 = '''
static inline float con9Pan(float& a, float& b, float t, float& gl, float& gr) { const float p = a * t + b * (1.0f - t); gr = sinf(p); gl = sinf(1.57079633f - p); return p; }
static inline float con9Gain(float a, float b, float t) {
  float g = a * t + b * (1.0f - t);
  if (g > 1.0f) g *= g;
  if (g < 1.0f) g = 1.0f - (1.0f - g) * (1.0f - g);
  return g;
}
static inline float con9Curve(float x, float k) {   // upstream: ∓expm1(log1p(∓x)·k), i.e. ±(1 − (1 − |x|)^k)
  if (x > 1.0f) return 1.0f;
  if (x < -1.0f) return -1.0f;
  if (x > 0.0f) return 1.0f - powf(1.0f - x, k);
  if (x < 0.0f) return powf(1.0f + x, k) - 1.0f;
  return 0.0f;
}'''
CON9FIELDS = 'float panA, panB, trimA, trimB;'
CON9CLEAR = 'z.panA = z.panB = 0.5f; z.trimA = z.trimB = 0.5f;'
CON9PRE = '''
    z.panA = z.panB; z.panB = pan * 1.57079633f;
    z.trimA = z.trimB; z.trimB = fader * 2.0f;'''
CON9NOTE = 'expm1/log1p are not among the externals’ imports: written ±(1 − (1 − |x|)^k), the same curve.'
def flipTimer(doc, body):
  return dict(mesures='§423', doc=doc, notes='Its knob says minutes directly (upstream: 0-1, shown ×9 + 1).',
    params=[('minutes','Minutes',1,10,1,0.1,{'unit':'min'})], fields='uint32_t tick;',
    pre='''
    const uint32_t time = (uint32_t)(minutes * 60.0f * (float)s->rate);
    const uint32_t transition = (uint32_t)((float)s->rate * 0.1f);''', body=body)
MODULES = [
dict(upstream='Cojones', prefix='awcoj', mesures='§423',
  doc='splits a sound into its body, its breath and its « cojones » by averaged slews — three faders\n * for three textures of the same note.',
  params=[('breathy','Souffle',0,2,1,0.01),('cojones','Cojones',0,2,1,0.01),('body','Corps',0,2,1,0.01),('output','Sortie',0,1,1,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its first three knobs say their gain directly, 0 to 2 (upstream: 0-1, ×2).',
  fields='float stored[2][2], diff[2][6];',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* st = z.stored[c]; float* d = z.diff[c];
      const float in = x[c];
      st[1] = st[0]; st[0] = in;
      for (int k = 5; k > 0; k--) d[k] = d[k - 1];
      d[0] = st[0] - st[1];
      float av[5]; av[0] = d[0] + d[1];
      for (int k = 1; k < 5; k++) av[k] = av[k - 1] + d[k + 1];
      for (int k = 0; k < 5; k++) av[k] /= (float)(k + 2);
      float mA = d[0], mB = d[0];
      for (int k = 4; k >= 0; k--) if (fabsf(av[k]) < fabsf(mB)) { mA = mB; mB = av[k]; }
      st[0] = st[1] + (mA + mB) * 0.5f;
      x[c] = st[0] * body + ((in - st[0]) - av[1]) * cojones + av[1] * breathy;
    }
    if (output < 1.0f) { x[0] *= output; x[1] *= output; }
    if (dry_wet < 1.0f) { x[0] = x[0] * dry_wet + l * (1.0f - dry_wet); x[1] = x[1] * dry_wet + r * (1.0f - dry_wet); }
    l = x[0]; r = x[1];'''),
dict(upstream='TapeBias', prefix='awtbi', mesures='§423',
  doc='the bias of a tape machine: under-biased, the signal sticks to where it was; over-biased, nine\n * golden-ratio slew limits round its highs.',
  params=[('bias','Polarisation',-1,1,0,0.01)],
  notes='Its knob says the bias directly, −1 to 1 (upstream: 0-1, ×2 − 1).',
  fields='float g[27];',
  pre='''
    float under = bias * bias * bias * bias * 0.25f / overallscale;
    float over = powf(1.0f - bias, 3.0f) / overallscale;
    if (bias > 0.0f) under = 0.0f;
    if (bias < 0.0f) over = 1.0f / overallscale;
    for (int k = 8; k >= 0; k--) { z.g[k * 3 + 2] = over; over *= 1.618033988749894848f; }''',
  body='''
    for (int x = 0; x < 27; x += 3) {
      if (under > 0.0f) {
        float st = fabsf(l - z.g[x] / 0.975f) / under;
        if (st < 1.0f) l = l * st + (z.g[x] / 0.975f) * (1.0f - st);
        st = fabsf(r - z.g[x + 1] / 0.975f) / under;
        if (st < 1.0f) r = r * st + (z.g[x + 1] / 0.975f) * (1.0f - st);
      }
      if (l - z.g[x] > z.g[x + 2]) l = z.g[x] + z.g[x + 2];
      if (-(l - z.g[x]) > z.g[x + 2]) l = z.g[x] - z.g[x + 2];
      z.g[x] = l * 0.975f;
      if (r - z.g[x + 1] > z.g[x + 2]) r = z.g[x + 1] + z.g[x + 2];
      if (-(r - z.g[x + 1]) > z.g[x + 2]) r = z.g[x + 1] - z.g[x + 2];
      z.g[x + 1] = r * 0.975f;
    }'''),
dict(upstream='Console9Buss', prefix='awc9b', mesures='§423', notes=CON9NOTE,
  doc='the summing of ConsoleX, buss side: a golden-ratio curve that undoes the channels’, then\n * pan and fader.',
  params=[('pan','Pan',0,1,0.5,0.01),('fader','Fader',0,1,0.5,0.01)],
  fields=CON9FIELDS, clear=CON9CLEAR, helpers=CON9, pre=CON9PRE,
  body='''
    l = con9Curve(l, 0.6180339887498949f); r = con9Curve(r, 0.6180339887498949f);
    const float t = (float)(frames - 1 - i) / (float)frames;
    float gl, gr; con9Pan(z.panA, z.panB, t, gl, gr);
    const float g = con9Gain(z.trimA, z.trimB, t) * 2.0f;
    l *= gl * g; r *= gr * g;'''),
dict(upstream='Console9Channel', prefix='awc9c', mesures='§423', notes=CON9NOTE,
  doc='the summing of ConsoleX, channel side: pan and fader, then a golden-ratio curve the buss undoes.',
  params=[('pan','Pan',0,1,0.5,0.01),('fader','Fader',0,1,0.5,0.01)],
  fields=CON9FIELDS, clear=CON9CLEAR, helpers=CON9, pre=CON9PRE,
  body='''
    const float t = (float)(frames - 1 - i) / (float)frames;
    float gl, gr; con9Pan(z.panA, z.panB, t, gl, gr);
    const float g = con9Gain(z.trimA, z.trimB, t) * 0.763932022500211f;
    l = con9Curve(l * gl * g * 0.618033988749895f, 1.618033988749895f);
    r = con9Curve(r * gr * g * 0.618033988749895f, 1.618033988749895f);'''),
dict(upstream='PurestSaturation', prefix='awpsa', mesures='§423',
  doc='a saturation from a Taylor series of the sine, powers of two only — the purest curve.',
  params=[('input','Entrée',0,1,0.1,0.01),('output','Sortie',0,1,1,0.01)],
  helpers='''
static inline float pureSat(float x) {
  x = x > 2.032610446872596f ? 2.032610446872596f : (x < -2.032610446872596f ? -2.032610446872596f : x);
  const float X = x * x; float t = x * X;
  x -= t * 0.125f; t *= X;
  x += t * 0.0078125f; t *= X;
  x -= t * 0.000244140625f; t *= X;
  x += t * 0.000003814697265625f; t *= X;
  x -= t * 0.0000000298023223876953125f;
  return x;
}''',
  pre='''
    const float gain = input * 10.0f;''',
  body='''
    l = pureSat(l * gain); r = pureSat(r * gain);
    if (output < 1.0f) { l *= output; r *= output; }'''),
dict(upstream='SquareRoot', prefix='awsqr', mesures='§423',
  doc='a square-root waveshaper: quiet sounds come up, loud ones barely move — « Envol » softens the\n * knee near zero.',
  params=[('input','Entrée',0,1,0.5,0.01),('soar','Envol',0,1,0,0.01),('output','Sortie',0,1,0.5,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  pre='''
    float gin = input * 2.0f; gin *= gin;
    const float sr = 0.3f - soar * 0.3f;
    float gout = output * 2.0f; gout *= gout;''',
  body='''
    const float dl = l, dr = r;
    l *= gin; r *= gin;
    float t = fabsf(l) + sr * sr;
    if (l > 0.0f) { l = sqrtf(1.0f / t) * t - sr; if (l < 0.0f) l = 0.0f; }
    else if (l < 0.0f) { l = -sqrtf(1.0f / t) * t + sr; if (l > 0.0f) l = 0.0f; }
    t = fabsf(r) + sr * sr;
    if (r > 0.0f) { r = sqrtf(1.0f / t) * t - sr; if (r < 0.0f) r = 0.0f; }
    else if (r < 0.0f) { r = -sqrtf(1.0f / t) * t + sr; if (r > 0.0f) r = 0.0f; }
    l *= gout; r *= gout;
    if (dry_wet != 1.0f) { l = l * dry_wet + dl * (1.0f - dry_wet); r = r * dry_wet + dr * (1.0f - dry_wet); }'''),
dict(upstream='Silhouette', prefix='awsil', mesures='§423',
  doc='replaces the sound by noise that follows its shape — a silhouette of it, eerie and grainy.',
  notes='Its noise is a xorshift of the state (upstream: its dither state). As upstream, the knob is wet⁵: 0 is dry.',
  params=[('dry_wet','Mélange',0,1,0,0.01)],
  fields='float last[2], out[2]; uint32_t seed;', clear='z.seed = 0x9e3779b9u;',
  pre='''
    const float wet = dry_wet * dry_wet * dry_wet * dry_wet * dry_wet;''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = x[c];
      z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
      const float n = ((float)(z.seed >> 8) * (1.0f / 16777216.0f) - 0.5f) * 2.0f;
      float br = fabsf(x[c]) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
      br = 1.0f - cosf(br);
      x[c] = x[c] > 0.0f ? br : -br;
      float sil = n * fabsf(x[c]) + n * fabsf(z.last[c]);
      z.last[c] = x[c];
      br = fabsf(sil) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
      br = sinf(br);
      sil = sil > 0.0f ? br : -br;
      x[c] = (sil + z.out[c]) * 0.5f;
      z.out[c] = sil;
      if (wet != 1.0f) x[c] = x[c] * wet + dry * (1.0f - wet);
    }
    l = x[0]; r = x[1];'''),
dict(flipTimer('goes from stereo to mono and back every few minutes, with a 0.1 s crossfade — to check a mix\n * both ways.', '''
    const float il = l, ir = r, mono = (l + r) * 0.5f;
    z.tick++;
    if (z.tick > time * 2) z.tick = 0;
    const bool toMono = z.tick >= time;
    const uint32_t t = toMono ? z.tick - time : z.tick;
    if (t < transition) {
      float cf = (float)t / (float)transition;
      // first half: from mono to stereo; second: from stereo to mono
      float wS = cf < 0.5f ? cf : 1.0f - fabsf(cf - 1.0f);
      if (toMono) wS = 1.0f - wS;
      l = il * wS + mono * (1.0f - wS); r = ir * wS + mono * (1.0f - wS);
    } else if (toMono) { l = r = mono; }'''), upstream='MSFlipTimer', prefix='awmsf'),
dict(upstream='SweetWide', prefix='awswd', mesures='§423',
  doc='each channel shaped by the square root of the other’s level: wider, or narrower past the middle.',
  params=[('soar','Envol',0,1,0,0.01),('width','Étroit/Large',0,1,0.5,0.01)],
  pre='''
    const float sr = 0.3f - soar * 0.3f;
    const float blend = -(width - 0.5f);''',
  body='''
    float oL = 0.0f, oR = 0.0f;
    const float iL = fabsf(l) + sr * sr, iR = fabsf(r) + sr * sr;
    if (l > 0.0f) { oL = sqrtf(iR / iL) * iL - sr; if (oL < 0.0f) oL = 0.0f; }
    if (l < 0.0f) { oL = -sqrtf(iR / iL) * iL + sr; if (oL > 0.0f) oL = 0.0f; }
    if (r > 0.0f) { oR = sqrtf(iL / iR) * iR - sr; if (oR < 0.0f) oR = 0.0f; }
    if (r < 0.0f) { oR = -sqrtf(iL / iR) * iR + sr; if (oR > 0.0f) oR = 0.0f; }
    l = oL * blend + l * (1.0f - blend);
    r = oR * blend + r * (1.0f - blend);'''),
dict(upstream='Remap', prefix='awrmp', mesures='§423',
  doc='remaps loudness: takes a sine of the level back off the signal — a fattening that keeps peaks.',
  params=[('remap','Remap',0,1,0.5,0.01),('output','Sortie',0,1,1,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  pre='''
    const float drive = remap * 0.5f;
    const float gain = (drive + 0.2f) * 8.0f;''',
  body='''
    const float dl = l, dr = r;
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float gt = fabsf(x[c]);
      const float br = sinf(gt * gain);
      gt = gt > 1.0f ? 1.0f : gt * gt;
      if (x[c] > 0.0f) x[c] -= br * gt * drive; else x[c] += br * gt * drive;
    }
    l = x[0]; r = x[1];
    if (output < 1.0f) { l *= output; r *= output; }
    if (dry_wet < 1.0f) { l = l * dry_wet + dl * (1.0f - dry_wet); r = r * dry_wet + dr * (1.0f - dry_wet); }'''),
]
