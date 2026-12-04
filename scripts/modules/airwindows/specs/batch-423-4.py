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
BIQ = '''
static inline float biq(float x, const float* c, float* s) {   // transposed direct form 2: c = a0 a1 a2 b1 b2
  const float o = x * c[0] + s[0];
  s[0] = x * c[1] - o * c[3] + s[1];
  s[1] = x * c[2] - o * c[4];
  return o;
}'''
def lowpassQ(freqExpr, qs, param):
  return '''
    static constexpr float kQ[%d] = {%s};
    int qi = (int)lrintf(%s); qi = qi < 0 ? 0 : (qi > %d ? %d : qi);
    float f = %s; if (f > 0.49f) f = 0.49f;
    const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / kQ[qi] + K * K);
    float c[5]; c[0] = K * K * norm; c[1] = 2.0f * c[0]; c[2] = c[0]; c[3] = 2.0f * (K * K - 1.0f) * norm; c[4] = (1.0f - K / kQ[qi] + K * K) * norm;''' % (len(qs), ', '.join('%sf' % q for q in qs), param, len(qs)-1, len(qs)-1, freqExpr)
def console(shape):
  return dict(fields='float avgA[2], avgB[2];', helpers=BITGAIN + shape,
    params=[('vol','Volume',0,1,0.5,0.01),('pan','Pan',0,1,0.5,0.01)],
    pre='''
    float gl, gr; bitPan(vol, pan, gl, gr);''',
    body='''
    float x[2] = {l, r}; const float g[2] = {gl, gr};
    for (int c = 0; c < 2; c++) {
      float t = x[c]; x[c] = (x[c] + z.avgA[c]) * 0.5f; z.avgA[c] = t;
      x[c] = shape(x[c] * g[c]);
      t = x[c]; x[c] = (x[c] + z.avgB[c]) * 0.5f; z.avgB[c] = t;
    }
    l = x[0]; r = x[1];''')
MODULES = [
dict(upstream='Exciter', prefix='awexc', mesures='§423',
  doc='an exciter that subtracts a sine-folded band of highs — the edge of the top end, made brighter\n * by taking away.',
  params=[('freq','Fréquence',0,1,0.6,0.01),('excite','Excitation',0,1,0,0.01)],
  fields='float st[2][2];', helpers=BIQ,
  pre='''
    const float f = (freq * 7000.0f + 8000.0f) / (float)s->rate;
    const float q = freq + excite + 0.7071f;
    const float boost = excite * excite * 16.0f;
    const float K = tanf(3.14159265f * (f > 0.49f ? 0.49f : f)), norm = 1.0f / (1.0f + K / q + K * K);
    float c[5]; c[0] = K / 0.7071f * norm; c[1] = 0.0f; c[2] = -c[0]; c[3] = 2.0f * (K * K - 1.0f) * norm; c[4] = (1.0f - K / q + K * K) * norm;''',
  body='''
    float x[2] = {l, r};
    for (int ch = 0; ch < 2; ch++) {
      float o = biq(x[ch], c, z.st[ch]) * boost;
      o = o > 3.14159265f ? 3.14159265f : (o < -3.14159265f ? -3.14159265f : o);
      o -= sinf(o);
      o *= boost;
      o = o > 3.14159265f ? 3.14159265f : (o < -3.14159265f ? -3.14159265f : o);
      x[ch] -= sinf(o);
      x[ch] = x[ch] > 1.0f ? 1.0f : (x[ch] < -1.0f ? -1.0f : x[ch]);
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Mojo', prefix='awmoj', mesures='§423',
  doc='a waveshaper that thickens quiet sounds and leaves loud ones open: sin(x·|x|^¼·π/2)/|x|^¼.',
  notes='Its knob says decibels directly (upstream: 0-1, shown ×24 − 12).',
  params=[('input','Entrée',-12,12,0,0.1,{'unit':'dB'})],
  pre='''
    const float gain = powf(10.0f, input / 20.0f);''',
  body='''
    l *= gain; r *= gain;
    float m = sqrtf(sqrtf(fabsf(l)));
    if (m > 0.0f) l = sinf(l * m * 1.57079633f) / m * 0.987654321f;
    m = sqrtf(sqrtf(fabsf(r)));
    if (m > 0.0f) r = sinf(r * m * 1.57079633f) / m * 0.987654321f;'''),
dict(upstream='AverMatrix', prefix='awavm', mesures='§423',
  doc='moving averages in series: « Moyenne » sets their taps, « Profondeur » how many in a row — a\n * low-pass of odd, comb-like character; the last knob goes from inverted to wet.',
  params=[('average','Moyenne',0,1,0,0.01),('depth','Profondeur',0,1,0,0.01),('inv_wet','Inversé/Mélange',-1,1,1,0.01)],
  fields='float b[2][11][11];',
  pre='''
    float overalltaps = average * 9.0f + 1.0f, taps = overalltaps;
    const float overallpoles = depth * 9.0f + 1.0f;
    const int yLimit = (int)floorf(overallpoles) + 1;
    const float yPartial = overallpoles - floorf(overallpoles);
    const float wet = inv_wet;                                 // upstream: C·2 − 1, its knob 0..1
    float f[11]; int xLimit = 1;
    for (int x = 0; x < 11; x++) { if (taps > 1.0f) { f[x] = 1.0f; taps -= 1.0f; xLimit++; } else { f[x] = taps; taps = 0.0f; } }
    if (xLimit > 9) xLimit = 9;
    if (overalltaps < 1.0f) overalltaps = 1.0f;
    for (int x = 0; x < xLimit; x++) f[x] /= overalltaps;''',
  body='''
    float v[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = v[c];
      float prev = 0.0f;
      for (int y = 0; y < yLimit; y++) {
        for (int x = xLimit; x >= 0; x--) z.b[c][x + 1][y] = z.b[c][x][y];
        z.b[c][0][y] = prev = v[c];
        v[c] = 0.0f;
        for (int x = 0; x < xLimit; x++) v[c] += z.b[c][x][y] * f[x];
      }
      v[c] = prev * (1.0f - yPartial) + v[c] * yPartial;
      v[c] = v[c] * wet + dry * (1.0f - wet);
    }
    l = v[0]; r = v[1];'''),
dict(upstream='HypersonX', prefix='awhsx', mesures='§423',
  doc='a fixed low-pass at 25 kHz (or just under Nyquist), its Q from a ringing peak to a soft\n * rolloff — the ultrasonic filter of the Airwindows consoles, alone.',
  params=[('q','Q',0,6,0,1,{'options':['4,47','1,51','0,94','0,71 Butterworth','0,59','0,53','0,50']})],
  fields='float st[2][2];', helpers=BIQ,
  pre=lowpassQ('25000.0f / (float)s->rate', ['4.46570214','1.51387132','0.93979296','0.70710678','0.59051105','0.52972649','0.50316379'], 'q'),
  body='''
    l = biq(l, c, z.st[0]); r = biq(r, c, z.st[1]);'''),
dict(upstream='SubTight', prefix='awsbt', mesures='§423',
  doc='tightens the sub-bass: a chain of sine-slew stages finds the deep lows, and they are taken away.',
  params=[('trim','Réglage',0,1,0.3,0.01),('steep','Pente',0,1,0.5,0.01)],
  fields='float sub[2][22];',
  pre='''
    int stages = (int)(steep * steep * 16.0f); if (stages < 1) stages = 1;
    const float subTrim = powf(trim * 0.3f + steep * steep * 0.2f, (float)stages) / overallscale;''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float sv = x[c] * subTrim;
      for (int k = 0; k < stages; k++) {
        const float sc = 0.5f + fabsf(sv * 0.5f);
        sv = z.sub[c][k] + sinf(z.sub[c][k] - sv) * sc;
        z.sub[c][k] = sv * sc;
      }
      if (stages % 2 > 0) sv = -sv;
      sv = sv > 0.25f ? 0.25f : (sv < -0.25f ? -0.25f : sv);
      x[c] -= sv * 16.0f;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='UltrasonX', prefix='awusx', mesures='§423',
  doc='a fixed low-pass at 21 kHz, its Q from a ringing peak to a soft rolloff.',
  params=[('q','Q',0,4,2,1,{'options':['3,20','1,10','0,71 Butterworth','0,56','0,51']})],
  fields='float st[2][2];', helpers=BIQ,
  pre=lowpassQ('21000.0f / (float)s->rate', ['3.19622661','1.10134463','0.70710678','0.56116312','0.50623256'], 'q'),
  body='''
    l = biq(l, c, z.st[0]); r = biq(r, c, z.st[1]);'''),
dict(upstream='AutoPan', prefix='awapn', mesures='§423',
  doc='a panner that drifts: the two channels swing in opposite phase at a rate that wanders a little\n * each cycle.',
  notes='Its drift is drawn from a xorshift of the state (upstream: its dither state).',
  params=[('rate','Vitesse',0,1,0.1,0.01),('phase','Phase',0,1,0.5,0.01),('wide','Largeur',0,1,0,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  fields='float pos, drift; uint32_t seed;', clear='z.pos = 3.0f; z.drift = 0.4294967295f; z.seed = 0x9e3779b9u;',
  pre='''
    const float dr = rate * rate * rate * rate * 0.01f / overallscale;
    const float offset = 3.14159265f + phase * 6.283185307f;
    const float panlaw = 1.0f - wide * wide;''',
  body='''
    const float dl = l, drr = r;
    z.pos += z.drift * dr;
    if (z.pos > 6.283185307f || z.pos < 0.0f) {
      z.pos = z.pos > 6.283185307f ? 0.0f : 6.283185307f;
      z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
      z.drift = 0.4294967295f + (float)z.seed * 0.0000000000618f;
    }
    l *= sinf(z.pos) + 1.0f; r *= sinf(z.pos + offset) + 1.0f;
    const float mid = (l + r) * panlaw, side = l - r;
    l = (mid + side) * 0.25f; r = (mid - side) * 0.25f;
    if (dry_wet != 1.0f) { l = l * dry_wet + dl * (1.0f - dry_wet); r = r * dry_wet + drr * (1.0f - dry_wet); }'''),
dict(upstream='LRFlipTimer', prefix='awlrf', mesures='§423',
  doc='swaps left and right every few minutes, with a 0.1 s crossfade — for listening fatigue.',
  notes='Its knob says minutes directly (upstream: 0-1, shown ×9 + 1).',
  params=[('minutes','Minutes',1,10,1,0.1,{'unit':'min'})],
  fields='uint32_t tick;',
  pre='''
    const uint32_t time = (uint32_t)(minutes * 60.0f * (float)s->rate);
    const uint32_t transition = (uint32_t)((float)s->rate * 0.1f);''',
  body='''
    const float il = l, ir = r;
    z.tick++;
    if (z.tick > time * 2) z.tick = 0;
    const bool second = z.tick >= time;
    const uint32_t t = second ? z.tick - time : z.tick;
    const float a = second ? ir : il, b = second ? il : ir;     // the side the fade ends on
    if (t < transition) {
      float cf = (float)t / (float)transition;
      if (cf < 0.5f) { l = a * cf + b * (1.0f - cf); r = b * cf + a * (1.0f - cf); }
      else { cf = fabsf(cf - 1.0f); l = b * cf + a * (1.0f - cf); r = a * cf + b * (1.0f - cf); }
    } else { l = a; r = b; }'''),
dict(console('''
static inline float shape(float x) {
  x = x > 2.8f ? 2.8f : (x < -2.8f ? -2.8f : x);
  return x > 0.0f ? x * 2.0f / (3.0f - x) : -(x * -2.0f) / (3.0f + x);
}'''), upstream='Console0Buss', prefix='awc0b', mesures='§423',
  doc='the buss of Console0, the minimal console: a two-point average, a volume and pan by bits, a\n * rational expander, another average.'),
dict(console('''
static inline float shape(float x) {
  x = x > 1.4137166941154f ? 1.4137166941154f : (x < -1.4137166941154f ? -1.4137166941154f : x);
  return x > 0.0f ? (x / 2.0f) * (2.8274333882308f - x) : -(x / -2.0f) * (2.8274333882308f + x);
}'''), upstream='Console0Channel', prefix='awc0c', mesures='§423',
  doc='the channel of Console0, the minimal console: a two-point average, a volume and pan by bits,\n * a parabolic saturation, another average.'),
]
