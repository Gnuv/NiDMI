MODULES = [
dict(upstream='NCSeventeen', prefix='awnc17', mesures='§426',
  doc='NCSeventeen: loudness by saturation — lows and highs split, each slammed through a sine shaper whose\n'
      ' * level sensing adds back a Chebyshev second harmonic, then the sum once more; Louder drives it, Output trims.',
  params=[('louder','Plus fort',0,1,0,0.01), ('output','Sortie',0,1,1,0.01)],
  fields='float iA[2], iB[2], bass[2], treb[2], cheb[2]; bool flip;',
  helpers='''
static inline float ncStage(float x, float& lev, float sb, float add, float mf, float lim) {
  float p2 = x * x; if (p2 > 1.0f) p2 = 1.0f;
  const float ch = 2.0f * p2 * lev;
  if (lev > 0.0f) lev -= sb;
  if (lev < 0.0f) lev += sb;
  float br = fabsf(x); if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
  const float dist = x > 0.0f ? br : -br;
  float mi = x - dist, pl = x + dist;
  if (mi > mf) mi = mf; if (mi < -mf) mi = -mf;
  if (pl > mf) pl = mf; if (pl < -mf) pl = -mf;
  if (x > dist) lev += mi * add;
  if (x < -dist) lev -= pl * add;
  if (lev > 1.0f) lev = 1.0f; if (lev < -1.0f) lev = -1.0f;
  return dist / (1.0f + fabsf(lev * lim)) + ch;
}
''',
  pre='''
    const float iirSB = 0.0004716f / overallscale, bassSB = 0.0002364f / overallscale, trebSB = 0.0005484f / overallscale;
    const float addBass = 0.000243f / overallscale, addTreb = 0.000407f / overallscale, addShort = 0.000326f / overallscale;
    const float gain = powf(10.0f, (louder * 24.0f) / 20.0f);
    const float outlevel = output;
    for (int c = 0; c < 2; c++) { if (fabsf(z.iA[c]) < 1e-30f) z.iA[c] = 0; if (fabsf(z.iB[c]) < 1e-30f) z.iB[c] = 0; }''',
  body='''
    float io[2] = {l * gain, r * gain};
    float lo[2];
    for (int c = 0; c < 2; c++) {
      if (z.flip) { z.iA[c] = (z.iA[c] * 0.9f) + (io[c] * 0.1f); lo[c] = z.iA[c]; }
      else { z.iB[c] = (z.iB[c] * 0.9f) + (io[c] * 0.1f); lo[c] = z.iB[c]; }
    }
    z.flip = !z.flip;
    for (int c = 0; c < 2; c++) {
      const float hi = io[c] - lo[c];
      float x = ncStage(lo[c], z.bass[c], bassSB, addBass, 0.972f, 0.39f) + ncStage(hi, z.treb[c], trebSB, addTreb, 0.972f, 0.6f);
      x = ncStage(x, z.cheb[c], iirSB, addShort, 0.975f, 0.36f);
      if (outlevel < 1.0f) x *= outlevel;
      if (x > 0.95f) x = 0.95f; if (x < -0.95f) x = -0.95f;
      io[c] = x;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='StereoDoubler', prefix='awsdbl', mesures='§426',
  doc='StereoDoubler: two pitch-shifting splicers, one per side, detuned in opposite directions — eight read\n'
      ' * heads per side, each splice crossfaded where the waveforms match; Detune sets the spread.',
  params=[('detune','Désaccord',0,1,0.6,0.01), ('dry_wet','Mélange',0,1,0.6,0.01)],
  notes='Runs every sample (upstream undersamples by 2 to 4 at 88.2 kHz and up).',
  fields='''float buf[2][5001]; int gcount[2], lastcount[2], active[2], bestsplice[2], prevwidth;
  float tracking[2][8], temp[2][8], position[2][8], lastposition[2][8];
  float airPrev[2], airEven[2], airOdd[2]; bool flip;''',
  clear='z.prevwidth = 643; z.bestsplice[0] = 4; z.bestsplice[1] = 4;',
  pre='''
    float trim = (detune * 2.0f) - 1.0f;
    trim *= fabsf(trim); trim /= 40.0f;
    float spd[2] = {trim + 1.0f, (-trim) + 1.0f};
    if (spd[0] < 0.0f) spd[0] = 0.0f; if (spd[1] < 0.0f) spd[1] = 0.0f;
    const int width = 2300;
    const float adjust = 1100.0f;
    const float wet = dry_wet;
    if (z.prevwidth != width) {
      for (int c = 0; c < 2; c++) {
        float* P = z.position[c];
        P[0] = 0; P[1] = (int)(width / 3); P[2] = (int)((width / 3) * 2); P[3] = (int)(width / 5);
        P[4] = (int)((width / 5) * 2); P[5] = (int)((width / 5) * 3); P[6] = (int)((width / 5) * 4); P[7] = (int)(width / 2);
      }
      z.prevwidth = width;
    }
    for (int c = 0; c < 2; c++) {
      if (fabsf(z.airEven[c]) < 1e-30f) z.airEven[c] = 0;
      if (fabsf(z.airOdd[c]) < 1e-30f) z.airOdd[c] = 0;
    }''',
  body='''
    float io[2] = {l, r};
    const float dry[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float af = z.airPrev[c] - io[c];
      if (z.flip) { z.airEven[c] += af; z.airOdd[c] -= af; af = z.airEven[c]; }
      else { z.airOdd[c] += af; z.airEven[c] -= af; af = z.airOdd[c]; }
      z.airOdd[c] = (z.airOdd[c] - ((z.airOdd[c] - z.airEven[c]) / 256.0f)) / 1.0001f;
      z.airEven[c] = (z.airEven[c] - ((z.airEven[c] - z.airOdd[c]) / 256.0f)) / 1.0001f;
      z.airPrev[c] = io[c];
      io[c] += af;
    }
    z.flip = !z.flip;
    for (int c = 0; c < 2; c++) {
      float* P = z.position[c]; float* LP = z.lastposition[c]; float* T = z.tracking[c]; float* TM = z.temp[c]; float* B = z.buf[c];
      int& g = z.gcount[c]; int& lc = z.lastcount[c]; int& act = z.active[c]; int& best = z.bestsplice[c];
      g++;
      for (int k = 0; k < 8; k++) P[k] += spd[c];
      int gplus = g + (int)adjust, lastplus = lc + (int)adjust;
      if (gplus > width) gplus -= width;
      if (lastplus > width) lastplus -= width;
      if (T[act] == 0.0f) {
        float posplus = P[act] + adjust, lastposplus = LP[act] + adjust;
        if (posplus > width) posplus -= width;
        if (lastposplus > width) lastposplus -= width;
        if ((gplus > P[act]) && (lastplus < LP[act])) T[act] = 1.0f;
        if ((posplus > g) && (lastposplus < lc)) T[act] = 1.0f;
      }
      for (int k = 0; k < 8; k++) { if (P[k] > width) P[k] -= width; LP[k] = P[k]; }
      if (g < 0 || g > width) g -= width;
      lc = g;
      B[g + width] = B[g] = io[c];
      for (int k = 0; k < 8; k++) {
        const int base = (int)floorf(P[k]);
        const float fr = P[k] - base;
        float t = (B[base] * (1.0f - fr)) + B[base + 1] + (B[base + 2] * fr);
        t -= (((B[base] - B[base + 1]) - (B[base + 1] - B[base + 2])) / 50.0f);
        TM[k] = t * 0.5f;
      }
      float x;
      if (T[act] > 0.0f) {
        const float xf = sinf(T[best] * 1.57f);
        x = (TM[act] * xf) + (TM[best] * (1.0f - xf));
        for (int k = 0; k < 8; k++) {
          const float depth = 0.5f - fabsf(TM[act] - TM[k]);
          if ((depth > 0.0f) && (k != act)) { T[k] -= (depth / adjust); best = k; }
        }
        float bestyet = 1.0f;
        for (int k = 0; k < 8; k++) if ((T[k] < bestyet) && (k != act)) { best = k; bestyet = T[k]; }
        if (T[best] < 0.0f) { for (int k = 0; k < 8; k++) T[k] = 1.0f; act = best; T[act] = 0.0f; }
      } else x = TM[act];
      io[c] = (x * wet) + (dry[c] * (1.0f - wet));
    }
    l = io[0]; r = io[1];'''),
dict(upstream='PodcastDeluxe', prefix='awpcd', mesures='§426',
  doc='PodcastDeluxe: five short allpasses in a row, each followed by a fast gain rider that pushes up and\n'
      ' * snaps down, then a soft clip — a dense, forward broadcast voice; Boost sets how hard it rides.',
  params=[('boost','Poussée',0,1,0.5,0.01)],
  notes='As upstream, its clipper never moves its last sample: anything over 0.999 comes out at 0.56.',
  fields='float d[2][5][503]; float cmp[2][5]; float last[2]; int tap[5];',
  clear='for (int c = 0; c < 2; c++) for (int k = 0; k < 5; k++) z.cmp[c][k] = 2.0f; for (int k = 0; k < 5; k++) z.tap[k] = 1;',
  pre='''
    const float compress = 1.0f + powf(boost * 0.8f, 2.0f);
    float sp[5]; sp[4] = 128.0f / powf(compress, 2.0f) * overallscale;
    sp[3] = sp[4] * 1.4f; sp[2] = sp[3] * 1.5f; sp[1] = sp[2] * 1.6f; sp[0] = sp[1] * 1.7f;
    static const float LEN[5] = {23.0f, 19.0f, 17.0f, 13.0f, 11.0f};
    int maxd[5];
    for (int k = 0; k < 5; k++) { maxd[k] = (int)(LEN[k] * overallscale); if (maxd[k] > 502) maxd[k] = 502; }
    const float oap = 0.618033988749894848204586f;''',
  body='''
    float io[2] = {l, r};
    for (int k = 0; k < 5; k++) {
      int at = z.tap[k] - 1;
      if (at < 0 || at > maxd[k]) at = maxd[k];
      for (int c = 0; c < 2; c++) {
        float* D = z.d[c][k];
        float x = io[c] - D[at] * oap;
        D[z.tap[k]] = x;
        x = x * oap + D[at];
        x *= z.cmp[c][k];
        float trig = fabsf(x) * 4.7f; if (trig > 4.7f) trig = 4.7f;
        trig = sinf(trig);
        if (trig < 0.0f) trig *= 8.0f;
        if (trig < -4.2f) trig = -4.2f;
        z.cmp[c][k] += trig / sp[k];
        if (z.cmp[c][k] > compress) z.cmp[c][k] = compress;
        io[c] = x;
      }
      z.tap[k]--; if (z.tap[k] < 0 || z.tap[k] > maxd[k]) z.tap[k] = maxd[k];
    }
    for (int c = 0; c < 2; c++) {
      float x = io[c];
      if (compress > 1.0f) x /= compress;
      float& ls = z.last[c];
      if (ls >= 0.999f) ls = (x < 0.999f) ? (0.545f + x * 0.435f) : 0.999f;
      if (ls <= -0.999f) ls = (x > -0.999f) ? (-0.545f + x * 0.435f) : -0.999f;
      if (x > 0.999f) x = (ls < 0.999f) ? (0.56f + ls * 0.435f) : 0.999f;
      if (x < -0.999f) x = (ls > -0.999f) ? (-0.56f + ls * 0.435f) : -0.999f;
      io[c] = x;
    }
    l = io[0]; r = io[1];'''),
]
