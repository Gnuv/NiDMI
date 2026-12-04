CGH = '''
static inline float fmx(float a, float b) { return a > b ? a : b; }
static inline float fmn(float a, float b) { return a < b ? a : b; }'''
PARAMS = [('compress','Compression',0,1,0.5,0.01), ('presence','Présence',0,1,0.8,0.01), ('high','Aigus',0,1,0.7,0.01),
          ('mid','Médiums',0,1,0.5,0.01), ('low','Graves',0,1,0.7,0.01), ('sub','Sub',0,1,0.4,0.01),
          ('h_spk','HP aigus',0,1,0.8,0.01), ('l_spk','HP graves',0,1,0.4,0.01), ('speed','Vitesse',0,1,0.3,0.01),
          ('output','Sortie',0,1,1,0.01)]
GPRE = '''
    float g[10];
    g[0] = sqrtf(presence * 2.0f); g[2] = sqrtf(high * 2.0f); g[4] = sqrtf(mid * 2.0f); g[6] = sqrtf(low * 2.0f); g[8] = sqrtf(sub * 2.0f);
    g[1] = (g[0] + g[2]) * 0.5f; g[3] = (g[2] + g[4]) * 0.5f; g[5] = (g[4] + g[6]) * 0.5f; g[7] = (g[6] + g[8]) * 0.5f; g[9] = g[8];
    const float hF = powf(h_spk, overallscale), lF = powf(l_spk, overallscale + 3.0f);
    const int lN = (int)ceilf(3.0f + (lF * 32.0f)), hN = (int)ceilf(3.0f + (hF * 32.0f));
    const float lInv = 1.0f / (3.0f + (lF * 32.0f));
    const float fr0 = 0.9f / overallscale;'''
SPEAK = '''
      float lo = v;
      for (int k = 0; k < lN; k++) {
        z.bA[c][k] = (z.bA[c][k] * (1.0f - lF)) + ((lo - z.bP[c][k]) * lF);
        lo = ((z.bP[c][k] + (z.bA[c][k] * lF)) * (1.0f - lF)) + (lo * lF);
        z.bP[c][k] = ((z.bP[c][k] + (z.bA[c][k] * lF)) * (1.0f - lF)) + (lo * lF);
        v -= lo * lInv;
      }
      for (int k = 0; k < hN; k++) {
        z.hA[c][k] = (z.hA[c][k] * (1.0f - hF)) + ((v - z.hP[c][k]) * hF);
        v = ((z.hP[c][k] + (z.hA[c][k] * hF)) * (1.0f - hF)) + (v * hF);
        z.hP[c][k] = ((z.hP[c][k] + (z.hA[c][k] * hF)) * (1.0f - hF)) + (v * hF);
      }
      io[c] = v * output;
    }
    l = io[0]; r = io[1];'''
STAGE = '''
          float& A = z.aA[c][x][y]; float& S = z.aS[c][x][y];
          A = (A * (1.0f - fr)) + ((band - S) * fr);
          const float tmp = band; band = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
          S = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
          v += (tmp - band) * g[y];
          fr *= 0.618033988749894f;'''
FIELDS = 'float aS[2][20][9], aA[2][20][9]; float bP[2][36], bA[2][36], hP[2][36], hA[2][36];'
MODULES = [
dict(upstream='ChimeyGuitar', prefix='awchg', mesures='§426',
  doc='ChimeyGuitar: a guitar amp and cabinet — up to twenty stages of a nine-band splitter (bands by the golden ratio),\n'
      ' * the five tone controls their gains, a Bézier-smoothed compression inside each band (« Vitesse » its speed), a\n'
      ' * sine, then the speaker: a low cut and a high cut of up to 35 poles. Heavy.',
  params=PARAMS, helpers=CGH,
  fields=FIELDS + ' float bz[2][4][9], cy[2][9]; float rA, rB; bool init;',
  pre=GPRE + '''
    const int poles = (int)(compress * compress * 20.0f);
    z.rA = z.rB; z.rB = ((powf(speed, 4.0f) * 0.5f) + 0.0002f) / overallscale; if (z.rB > 1.0f) z.rB = 1.0f;
    if (!z.init) { z.rA = z.rB; for (int c = 0; c < 2; c++) for (int y = 0; y < 9; y++) z.cy[c][y] = 1.0f; z.init = true; }
    int n = frames;''',
  body='''
    const float t = (float)n-- / frames;
    const float rez = (z.rA * t) + (z.rB * (1.0f - t));
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c], cba = 0.0f;
      for (int x = 0; x < poles; x++) {
        float fr = fr0, band = v; v = 0.0f;
        for (int y = 0; y < 9; y++) {''' + STAGE + '''
          float* b = z.bz[c][y]; float& cy = z.cy[c][y];   // b: A, B, C, the sum
          cy += rez; b[3] += fabsf(v) * rez;
          if (cy > 1.0f) { cy -= 1.0f; b[2] = b[1]; b[1] = b[0]; b[0] = b[3]; b[3] = 0.0f; }
          const float CB = (b[2] * (1.0f - cy)) + (b[1] * cy), BA = (b[1] * (1.0f - cy)) + (b[0] * cy);
          cba += (b[1] + (CB * (1.0f - cy)) + (BA * cy)) * 0.5f;
          v *= 1.0f - fmn(cba * 0.01f, 1.0f);
        }
        v += band * g[9];
      }
      v = sinf(v);''' + SPEAK),
dict(upstream='ChimeyGuitar2', prefix='awchg2', mesures='§426',
  doc='ChimeyGuitar2: ChimeyGuitar with a mu compressor after each stage instead of the Bézier one (« Vitesse » its\n'
      ' * speed, « Compression » its threshold and the number of stages), a sine clip at ±π/2 before the speaker. Heavy.',
  params=[('compress','Compression',0,1,0.6,0.01)] + PARAMS[1:8] + [('speed','Vitesse',0,1,0.8,0.01), ('output','Sortie',0,1,0.8,0.01)],
  helpers=CGH,
  fields=FIELDS + ' float mc[2], ms[2]; bool init;',
  pre=GPRE + '''
    const int poles = (int)(powf(compress, 3.0f) * 20.0f);
    const float th = 1.0f - powf(compress * 0.9f, 2.0f);
    const float adj = ((speed * 180.0f) + 20.0f) * overallscale;
    if (!z.init) { z.mc[0] = z.mc[1] = 1.0f; z.ms[0] = z.ms[1] = 100.0f; z.init = true; }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      float& mc = z.mc[c]; float& ms = z.ms[c];
      for (int x = 0; x < poles; x++) {
        float fr = fr0, band = v; v = 0.0f;
        for (int y = 0; y < 9; y++) {''' + STAGE + '''
        }
        v += band * g[9];
        v *= mc / th;
        const float a = fabsf(v);
        if (a > th) {
          mc *= ms;
          if (th / a < th) mc += th * a; else mc -= th / a;
          mc /= ms;
        } else {
          mc *= ms * ms; mc += (1.1f + th) - a; mc /= ms * ms;
        }
        mc = fmx(fmn(mc, 1.0f), th);
        v *= mc * mc;
        ms = fmx(fmn(((ms * (ms - 1.0f)) + fabsf(v * adj)) / ms, adj * 2.0f), adj);
      }
      v = sinf(fmn(fmx(v, -1.5707963f), 1.5707963f));''' + SPEAK),
]
