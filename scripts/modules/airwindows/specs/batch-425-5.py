BEZ = '''
// PurestConsole4: the fader and the pan chased along a quadratic Bezier, a new target every « stepped » samples.
static inline void pc4Gains(float* b, float rez, float trim, float fad, float pan) {
  b[8] += rez;
  if (b[8] > trim) {
    b[8] = 0.0f;
    b[2] = b[1]; b[1] = b[0]; b[6] = b[5]; b[5] = b[4];
    const float gain = fad * fad * 1.414213562373094f;
    b[0] = gain * sinf(1.57079633f - pan * 1.57079633f);
    b[4] = gain * sinf(pan * 1.57079633f);
  }
  const float t = b[8];
  b[3] = b[1] + (b[2] * (1.0f - t) * (1.0f - t)) + (b[1] * 2.0f * (1.0f - t) * t) + (b[0] * t * t);
  b[7] = b[5] + (b[6] * (1.0f - t) * (1.0f - t)) + (b[5] * 2.0f * (1.0f - t) * t) + (b[4] * t * t);
}
static inline float pc4Asin(float x) {
  x = x > 1.1f ? 1.1f : (x < -1.1f ? -1.1f : x);
  const float X = x * x; float t = x * X;
  static const float k[10] = {0.16666666666666666f, 0.075f, 0.04464285714285714f, 0.03038194444444444f, 0.02237215909090909f,
    0.01735276442307692f, 0.01396484375f, 0.01155180089613970f, 0.00976160952919407f, 0.00839033580961681f};
  for (int i = 0; i < 10; i++) { x += t * k[i]; t *= X; }
  return x;
}
static inline float pc4Sin(float x) {
  x = x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x);
  const float X = x * x; float t = x * X;
  static const float k[10] = {-0.16666666666666666f, 0.00833333333333333f, -0.00019841269841269f, 0.00000275573192239f,
    -0.00000002505210838f, 0.00000000016059043f, -0.00000000000076471f, 0.00000000000000281f, -0.00000000000000000822f, 0.0f};
  for (int i = 0; i < 9; i++) { x += t * k[i]; t *= X; }
  return x;
}'''
BEZPRE = '''
    float rez = powf((1.0f - smooth) * 0.25f, 3.0f) / overallscale; if (rez < 0.00001f) rez = 0.00001f;
    int stepped = 999999; if (rez > 0.000001f) stepped = (int)(1.0f / rez); rez = 0.99999999f / (float)stepped;
    const float bTrim = 1.0f - (rez * ((float)stepped / (stepped + 1.0f)));'''
BEZP = [('smooth','Lissage',0,1,0.5,0.01), ('pan','Pan',0,1,0.5,0.01), ('fader','Fader',0,1,1,0.01)]
MODULES = [
dict(upstream='ConsoleMDBuss', prefix='awcmdb', mesures='§425',
  doc='the ConsoleMD buss: Console7’s arcsine decode, then a slew clamp whose ceiling falls as the\n * signal rises (« sinew »), the master fader at three places.',
  params=[('master','Master',0,1,1,0.01)],
  fields='float sinew[2], gainA, gainB;', clear='z.gainA = z.gainB = 1.0f;',
  pre='''
    z.gainA = z.gainB; z.gainB = sqrtf(master); int mdn = frames;
    const float threshSinew = 0.5171104f / overallscale;''',
  body='''
    const float mdt = (float)mdn-- / (float)frames;
    const float gain = z.gainA * mdt + z.gainB * (1.0f - mdt);
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      if (gain < 1.0f) x[c] *= gain;
      float v = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
      const float a = fabsf(v);
      v = (asinf(v * a) / (a == 0.0f ? 1.0f : a)) * 0.618033988749894848204586f + asinf(v) * 0.381966011250105f;
      if (gain < 1.0f) v *= gain;
      float t = v; const float clamp = v - z.sinew[c];
      if (z.sinew[c] > 1.0f) z.sinew[c] = 1.0f; if (z.sinew[c] < -1.0f) z.sinew[c] = -1.0f;
      const float sw = threshSinew * cosf(z.sinew[c]);
      if (clamp > sw) t = z.sinew[c] + sw;
      if (-clamp > sw) t = z.sinew[c] - sw;
      v = z.sinew[c] = t;
      if (gain < 1.0f) v *= gain;
      x[c] = v;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Fracture2', prefix='awfr2', mesures='§425',
  doc='a wavefolder: the signal driven, made hotter in up to eight stages, then folded through a\n * sine — past ±π/2 the threshold says how far the fold goes.',
  params=[('drive','Drive',0,1,0.1,0.01), ('stages','Fracture',0,8,0,1), ('thresh','Seuil',0,1,0.5,0.01), ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its stage count says 0 to 8 directly (upstream: 0-1, ×8). Its stages stop past 10¹⁵ (float would overflow; upstream’s double goes on to 10²⁶¹ — its sine of either is as arbitrary).',
  fields='float dA, dB, tA, tB, oA, oB, wA, wB;', clear='z.dA = z.dB = 1.0f; z.tA = z.tB = 0.5f; z.oA = z.oB = 1.0f; z.wA = z.wB = 1.0f;',
  pre='''
    z.dA = z.dB; z.dB = drive * 10.0f; z.tA = z.tB; z.tB = thresh; z.oA = z.oB; z.oB = output; z.wA = z.wB; z.wB = dry_wet;
    const int nst = (int)stages; int frn = frames;''',
  body='''
    const float ft = (float)frn-- / (float)frames;
    const float density = z.dA * ft + z.dB * (1.0f - ft), threshold = z.tA * ft + z.tB * (1.0f - ft);
    const float outG = z.oA * ft + z.oB * (1.0f - ft), wet = z.wA * ft + z.wB * (1.0f - ft);
    float x[2] = {l * density, r * density}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      for (int k = 0; k < nst && fabsf(x[c]) < 1.0e15f; k++) x[c] *= (fabsf(x[c]) + 1.0f);
      if (x[c] > 1.57079633f) x[c] = sinf(x[c]) * threshold + (1.0f - threshold);
      else if (x[c] < -1.57079633f) x[c] = sinf(x[c]) * threshold - (1.0f - threshold);
      else x[c] = sinf(x[c]);
      x[c] *= outG;
      if (wet != 1.0f) x[c] = x[c] * wet + d[c] * (1.0f - wet);
    }
    l = x[0]; r = x[1];'''),
dict(upstream='PurestConsole4Buss', prefix='awpc4b', mesures='§425',
  doc='the PurestConsole4 buss: the arcsine as its series (ten terms), then a fader and a pan chased\n * smoothly along a curve.',
  params=BEZP, helpers=BEZ, fields='float bz[9];', pre=BEZPRE,
  notes='Its arcsine series runs in float (upstream: long double).',
  body='''
    l = pc4Asin(l); r = pc4Asin(r);
    pc4Gains(z.bz, rez, bTrim, fader, pan);
    l *= z.bz[3]; r *= z.bz[7];'''),
dict(upstream='PurestConsole4Channel', prefix='awpc4c', mesures='§425',
  doc='the PurestConsole4 channel: a fader and a pan chased smoothly along a curve, then the sine as\n * its series (ten terms).',
  params=BEZP, helpers=BEZ, fields='float bz[9];', pre=BEZPRE,
  notes='Its sine series runs in float (upstream: long double); its last term, 2·10⁻²⁰, is below float and left out.',
  body='''
    pc4Gains(z.bz, rez, bTrim, fader, pan);
    l = pc4Sin(l * z.bz[3]); r = pc4Sin(r * z.bz[7]);'''),
dict(upstream='Disintegrate', prefix='awdis', mesures='§425',
  doc='up to twenty layers of short delays whose length follows the level of what passes — the sound\n * crumbling into grains.',
  params=[('top_db','Top dB',0,1,0.5,0.01), ('buf','Tampon',0,1,0.5,0.01), ('layers','Couches',0,1,0.2,0.01), ('filter','Filtre',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its delays are kept for twenty layers, those its knob reaches (upstream: twenty-two). When Top dB changes, what its delays hold is rescaled to it (upstream: a jump came out up to 70 dB too loud).',
  fields='float buf_[2][185][21], pos[2][21], posB[2][21], filt[2]; int xi[2][21]; float lastTop;',
  clear='for (int c = 0; c < 2; c++) for (int k = 0; k < 21; k++) z.xi[c][k] = 1;',
  pre='''
    const float refdB = 60.0f + (top_db * 80.0f);
    const float topdB = 0.000000064f * powf(10.0f, refdB / 20.0f) * overallscale;
    int dscBuf = (int)(buf * 179.0f) + 1;
    int nl = (int)(layers * 20.0f);
    float f = filter * filter;
    const float boost = 1.0f + (f / (nl + 1));
    if (f == 0.0f) f = 0.000001f;
    if (z.lastTop > 0.0f && z.lastTop != topdB) {
      const float k = topdB / z.lastTop;
      for (int c = 0; c < 2; c++) { for (int i = 0; i < 185; i++) for (int j = 0; j < 21; j++) z.buf_[c][i][j] *= k; z.filt[c] *= k; }
    }
    z.lastTop = topdB;''',
  body='''
    float x[2] = {l * topdB, r * topdB}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      for (int k = 0; k < nl; k++) {
        x[c] *= boost;
        if (x[c] < -0.222f) x[c] = -0.222f; if (x[c] > 0.222f) x[c] = 0.222f;
        int& xi = z.xi[c][k]; if (xi < 0 || xi >= dscBuf) xi = 0;
        z.buf_[c][xi][k] = x[c];
        z.pos[c][k] *= (1.0f - f); z.pos[c][k] += z.posB[c][k] * f;
        z.posB[c][k] *= (1.0f - f); z.posB[c][k] += fabsf((x[c] * ((x[c] * 0.25f) - 0.5f)) * f);
        int dly = (int)floorf(z.pos[c][k] * dscBuf);
        const float fr = (z.pos[c][k] * dscBuf) - dly;
        int at = xi - dly; while (at < 0) at += dscBuf; if (at >= dscBuf) at %= dscBuf;
        x[c] = z.buf_[c][at][k] * (1.0f - fr);
        at = xi - dly - 1; while (at < 0) at += dscBuf; if (at >= dscBuf) at %= dscBuf;
        x[c] += z.buf_[c][at][k] * fr;
        xi++; if (xi >= dscBuf) xi = 0;
      }
      z.filt[c] *= f; z.filt[c] += x[c] * (1.0f - f); x[c] = z.filt[c];
      x[c] /= topdB;
      x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
    }
    l = x[0]; r = x[1];'''),
]
