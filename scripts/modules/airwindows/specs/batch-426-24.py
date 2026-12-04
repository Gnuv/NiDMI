FOCH = '''
static inline float tdf2bp(float x, const float* k, float* s) {
  const float y = x * k[0] + s[0];
  s[0] = -(y * k[3]) + s[1];
  s[1] = (x * k[2]) - (y * k[4]);
  return y;
}'''
CLIP2 = '''
static inline float fmx(float a, float b) { return a > b ? a : b; }
static inline float fmn(float a, float b) { return a < b ? a : b; }
// ClipOnly2, one channel: a clipper that only acts on the samples that clip, with the latency of one 44.1 kHz sample.
static inline float clipOnly2(float v, float& last, float* inter, bool& pos, bool& neg, int spacing) {
  if (v > 4.0f) v = 4.0f; if (v < -4.0f) v = -4.0f;
  if (pos) { if (v < last) last = 0.7058208f + (v * 0.2609148f); else last = 0.2491717f + (last * 0.7390851f); }
  pos = false;
  if (v > 0.9549925859f) { pos = true; v = 0.7058208f + (last * 0.2609148f); }
  if (neg) { if (v > last) last = -0.7058208f + (v * 0.2609148f); else last = -0.2491717f + (last * 0.7390851f); }
  neg = false;
  if (v < -0.9549925859f) { neg = true; v = -0.7058208f + (last * 0.2609148f); }
  inter[spacing] = v;
  v = last;
  for (int x = spacing; x > 0; x--) inter[x - 1] = inter[x];
  last = inter[0];
  return v;
}'''
BANDS10 = [('hell','Hell'), ('fizz','Fizz'), ('pick','Pick'), ('satan','Satan'), ('danger','Danger'),
           ('critical','Critical'), ('h_meat','H Meat'), ('l_meat','L Meat'), ('swing','Swing'), ('rarely','Rarely')]
GSET = '''
    const float ctl[10] = {hell, fizz, pick, satan, danger, critical, h_meat, l_meat, swing, rarely};
    float g[13]; float drive = 1.0f, pad = 1.0f;
    for (int i = 0; i < 10; i++) { g[i + 1] = %s; if (pad > g[i + 1]) pad = g[i + 1]; if (drive < g[i + 1]) drive = g[i + 1]; }
    g[0] = (1.0f + g[1]) * 0.5f; if (g[0] > g[1]) g[0] = g[1];'''
MODULES = [
dict(upstream='Focus', prefix='awfoc', mesures='§426',
  doc='Focus: a bandpass at 3.5 kHz (its width « Focus ») pulled out of the signal, boosted (up to 12 dB) and driven\n'
      ' * through one of five saturations (Density, Drive, Spiral, Mojo, Dyno), then put back — the rest untouched.\n'
      ' * Dyno below 1e-5 passes the sample (float would lose it in 1/x⁴).',
  params=[('boost','Gain',0,12,0,0.1), ('focus','Focus',0,1,0.5,0.01),
          ('mode','Mode',0,4,2,1,{'options':['Density','Drive','Spiral','Mojo','Dyno']}),
          ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers=FOCH,
  fields='float fg[2][2];',
  pre='''
    const float bst = powf(10.0f, boost / 20.0f);
    float f = 3515.775f / s->rate; if (f > 0.45f) f = 0.45f;
    const float q = powf(powf(focus, 3.0f) * 2.0f, 2.0f) + 0.0001f;
    const int md = (int)lrintf(mode);
    const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
    float k[5]; k[0] = K / q * norm; k[1] = 0.0f; k[2] = -k[0]; k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c];
      float v = tdf2bp(sinf(d), k, z.fg[c]);
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      v = asinf(v);
      const float ground = d - v;
      v *= bst;
      if (md == 0) { if (v > 1.5707963f) v = 1.5707963f; if (v < -1.5707963f) v = -1.5707963f; v = sinf(v); }
      else if (md == 1) { if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f; const float a = fabsf(v) * 0.6f; v -= v * a * a; v *= 1.6f; }
      else if (md == 2) { if (v > 1.2533141373f) v = 1.2533141373f; if (v < -1.2533141373f) v = -1.2533141373f; const float a = fabsf(v); v = a == 0.0f ? 0.0f : sinf(v * a) / a; }
      else if (md == 3) { const float mj = powf(fabsf(v), 0.25f); if (mj > 0.0f) v = (sinf(v * mj * 1.5707963f) / mj) * 0.987654321f; }
      else { const float a = fabsf(v), dy = a * a * a * a; v = a > 1.0e-5f ? (sinf(v * dy) / dy) * 1.1654321f : v * 1.1654321f; }
      if (output != 1.0f) v *= output;
      v += ground;
      io[c] = dry_wet != 1.0f ? (v * dry_wet) + (d * (1.0f - dry_wet)) : v;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='ChimeyDeluxe', prefix='awchd', mesures='§426',
  doc='ChimeyDeluxe: a guitar-amp voicing — sixteen stages of a twelve-band splitter (bands spaced by 0.618), each band\n'
      ' * with its gain (the ten controls, the top ones shared), each stage followed by a Bézier-smoothed level that\n'
      ' * presses the signal down (the compression of a chimey clean amp). Heavy: 384 one-pole steps a sample.',
  params=[(i, lb, 0, 1, 0.5, 0.01) for i, lb in BANDS10],
  helpers=CLIP2,
  fields='float aS[2][16][12], aA[2][16][12]; float bz[16][13]; bool init;',
  pre=GSET % '(ctl[i] + 1.5f) * 0.5f' + '''
    g[12] = g[11] = g[10];
    if (drive > 1.0f) drive = powf(drive, drive * 2.0f);
    const float tune = 0.618f + (overallscale * 0.0055f);
    float bezRez = (pad * drive * 0.0005f) / overallscale;
    const int bff = (int)(1.0f / bezRez);
    float bft = (float)bff / (bff + 1.0f);
    bezRez = 1.0f / bff;
    bft = 1.0f - (bezRez * bft);
    if (!z.init) { for (int x = 0; x < 16; x++) z.bz[x][12] = 1.0f; z.init = true; }
    const float fr0 = (0.92f / overallscale) + (overallscale * 0.01f);''',
  body='''
    enum { AL, BL, CL, SL, AR, BR, CR, SR, CY = 12 };
    float io[2] = {l, r};
    for (int x = 0; x < 16; x++) {
      for (int c = 0; c < 2; c++) {
        float fr = fr0, band = io[c], acc = 0.0f;
        for (int y = 0; y < 12; y++) {
          float& A = z.aA[c][x][y]; float& S = z.aS[c][x][y];
          A = (A * (1.0f - fr)) + ((band - S) * fr);
          const float tmp = band; band = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
          S = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
          acc += (tmp - band) * g[y];
          fr *= tune;
        }
        io[c] = acc + band;
      }
      float* b = z.bz[x];
      b[CY] += bezRez;
      b[SL] += fabsf(io[0]) * bezRez; b[SR] += fabsf(io[1]) * bezRez;
      if (b[CY] > 1.0f) {
        b[CY] = 0.0f;
        b[CL] = b[BL]; b[BL] = b[AL]; b[AL] = b[SL]; b[SL] = 0.0f;
        b[CR] = b[BR]; b[BR] = b[AR]; b[AR] = b[SR]; b[SR] = 0.0f;
      }
      const float zz = b[CY] * bft;
      const float CBL = (b[CL] * (1.0f - zz)) + (b[BL] * zz), BAL = (b[BL] * (1.0f - zz)) + (b[AL] * zz);
      const float CBR = (b[CR] * (1.0f - zz)) + (b[BR] * zz), BAR = (b[BR] * (1.0f - zz)) + (b[AR] * zz);
      const float cl = fmn(fmx((b[BL] + (CBL * (1.0f - zz)) + (BAL * zz)) * drive * 0.23f, 0.0f), 1.5707963f);
      const float cr = fmn(fmx((b[BR] + (CBR * (1.0f - zz)) + (BAR * zz)) * drive * 0.23f, 0.0f), 1.5707963f);
      io[0] *= 1.0f - sinf(cl); io[1] *= 1.0f - sinf(cr);
    }
    l = fmn(fmx((io[0] / drive) * pad, -1.0f), 1.0f);
    r = fmn(fmx((io[1] / drive) * pad, -1.0f), 1.0f);'''),
dict(upstream='PointyDeluxe', prefix='awptd', mesures='§426',
  doc='PointyDeluxe: the same twelve-band voicing as ChimeyDeluxe, its stages (up to eleven, as many as the loudest band\n'
      ' * asks) each driven into a cubic soft clip — a pointy, gainy amp —, ClipOnly2 at the end. Heavy.',
  params=[(i, lb, 0, 1, 0.5, 0.01) for i, lb in BANDS10],
  helpers=CLIP2,
  fields='float aS[2][11][12], aA[2][11][12]; float last[2], inter[2][17]; bool wp[2], wn[2];',
  pre=GSET % 'sqrtf(ctl[i] * 2.0f)' + '''
    g[11] = 1.0f; g[12] = 1.0f;
    pad = sqrtf(pad);
    int poles = (int)(drive * 11.0f); if (poles > 11) poles = 11;
    const float tune = 0.618f + (overallscale * 0.0055f);
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    const float fr0 = (0.92f / overallscale) + (overallscale * 0.01f);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      for (int x = 0; x < poles; x++) {
        float fr = fr0, band = v; v = 0.0f;
        for (int y = 0; y < 12; y++) {
          float& A = z.aA[c][x][y]; float& S = z.aS[c][x][y];
          A = (A * (1.0f - fr)) + ((band - S) * fr);
          const float tmp = band; band = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
          S = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
          v += (tmp - band) * g[y];
          fr *= tune;
        }
        v += band;
        v *= drive;
        const float a = fabsf(v) * 0.654f;
        v -= fmn(fmx(v * a * a, -1.0f), 1.0f);
      }
      if (pad < 1.0f) v *= pad;
      io[c] = clipOnly2(v, z.last[c], z.inter[c], z.wp[c], z.wn[c], spacing);
    }
    l = io[0]; r = io[1];'''),
]
