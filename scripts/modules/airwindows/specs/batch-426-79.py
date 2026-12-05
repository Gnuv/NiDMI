MODULES = [
dict(upstream='SmoothEQ2', prefix='awseq2', mesures='§426',
  doc='SmoothEQ2: a four-band EQ whose crossovers (three lowpasses, Bessel-shaped by three stages, then a one-pole\n'
      ' * pass) move with the four frequency controls; each pass splits, weighs and sums again.',
  params=[('high','Aigus',0,1,0.5,0.01), ('h_mid','Haut-médium',0,1,0.5,0.01), ('l_mid','Bas-médium',0,1,0.5,0.01),
          ('bass','Graves',0,1,0.5,0.01), ('high_f','Fréq. aigus',0,1,0.5,0.01), ('h_mid_f','Fréq. h-méd.',0,1,0.5,0.01),
          ('l_mid_f','Fréq. b-méd.',0,1,0.5,0.01), ('bass_f','Fréq. graves',0,1,0.5,0.01)],
  fields='float st[2][3][3][2]; float iir[2][3];',
  helpers='''
static inline void sq2Low(float* q, float f, float res) {
  const float K = tanf(3.14159265f * f);
  const float norm = 1.0f / (1.0f + K / res + K * K);
  q[0] = K * K * norm; q[1] = 2.0f * q[0]; q[2] = q[0];
  q[3] = 2.0f * (K * K - 1.0f) * norm; q[4] = (1.0f - K / res + K * K) * norm;
}
static inline float sq2Run(const float* q, float* s, float x) {
  const float o = (x * q[0]) + s[0];
  s[0] = (x * q[1]) - (o * q[3]) + s[1];
  s[1] = (x * q[2]) - (o * q[4]);
  return o;
}
static inline float sq2Gain(float x) { x = (x - 0.5f) * 2.0f; return 1.0f + (x * fabsf(x) * fabsf(x)); }
static inline float sq2Coef(float hz, float rate) {
  const float K = 2.0f - cosf(6.28318531f * (hz / rate));
  return -sqrtf((K * K) - 1.0f) + K;
}
''',
  pre='''
    const float g[4] = {sq2Gain(bass), sq2Gain(l_mid), sq2Gain(h_mid), sq2Gain(high)};
    const float tR = high_f - 0.5f, hR = h_mid_f - 0.5f, lR = l_mid_f - 0.5f, bR = bass_f - 0.5f;
    const float hF = 0.75f + ((tR + tR + tR + hR) * 0.125f);
    const float bF = 0.25f + ((lR + bR + bR + bR) * 0.125f);
    const float mF = (hF * 0.5f) + (bF * 0.5f) + ((hR + lR) * 0.125f);
    float Q[3] = {1.0f + (hR - tR), 1.0f + (lR - hR), 1.0f + (bR - lR)};
    for (int k = 0; k < 3; k++) Q[k] = Q[k] > 4.0f ? 4.0f : (Q[k] < 0.125f ? 0.125f : Q[k]);
    const float Fs[3] = {hF, mF, bF};
    static const float RES[3] = {2.24697960f, 0.80193774f, 0.55495813f};
    float q[3][3][5];   // [band high/mid/low][stage A/B/C]
    float coef[3];
    for (int b = 0; b < 3; b++) {
      const float hz = Fs[b] * Fs[b] * Fs[b] * 20000.0f;
      float f = hz / s->rate; f = f > 0.4999f ? 0.4999f : (f < 0.00025f ? 0.00025f : f);
      for (int k = 0; k < 3; k++) sq2Low(q[b][k], f, RES[k] * Q[b]);
      coef[b] = sq2Coef(hz, s->rate);
    }
    for (int c = 0; c < 2; c++) for (int b = 0; b < 3; b++) for (int k = 0; k < 3; k++) for (int j = 0; j < 2; j++)
      if (fabsf(z.st[c][b][k][j]) < 1e-30f) z.st[c][b][k][j] = 0.0f;
    for (int c = 0; c < 2; c++) for (int b = 0; b < 3; b++) if (fabsf(z.iir[c][b]) < 1e-30f) z.iir[c][b] = 0.0f;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      for (int k = 0; k < 3; k++) {
        float tr = v;
        float hm = sq2Run(q[0][k], z.st[c][0][k], tr); tr -= hm;
        float lm = sq2Run(q[1][k], z.st[c][1][k], hm); hm -= lm;
        float bs = sq2Run(q[2][k], z.st[c][2][k], lm); lm -= bs;
        v = (bs * g[0]) + (lm * g[1]) + (hm * g[2]) + (tr * g[3]);
      }
      float* I = z.iir[c];
      float tr = v;
      I[0] = (I[0] * coef[0]) + (tr * (1.0f - coef[0])); float hm = I[0]; tr -= hm;
      I[1] = (I[1] * coef[1]) + (hm * (1.0f - coef[1])); float lm = I[1]; hm -= lm;
      I[2] = (I[2] * coef[2]) + (lm * (1.0f - coef[2])); float bs = I[2]; lm -= bs;
      io[c] = (bs * g[0]) + (lm * g[1]) + (hm * g[2]) + (tr * g[3]);
      if (fabsf(io[c]) < 1e-30f) io[c] = 0.0f;   // a band at zero gain leaves a vanishing residue
    }
    l = io[0]; r = io[1];'''),
]
GS_FIELDS = '''int32_t buf[2][112002]; int32_t offs[2][257], past[2][257], prv[2][257], thd[2][257], fth[2][257];
  int crosses[2], realz[2], since[2]; int32_t tmp[2], lt[2], tt[2], ft[2]; float pos[2]; bool splicing[2];
  float airPrev[2], airEven[2], airOdd[2]; int gcount, lastwidth; bool flip;'''
GS_HELPERS = '''
static inline int gsWrap(int x, int w) { while (x < 0) x += w; while (x > w) x -= w; return x; }
'''
def gs_body(fb, invert):
    return '''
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
    if (z.lastwidth != width) { z.crosses[0] = z.crosses[1] = 0; z.realz[0] = z.realz[1] = 0; z.lastwidth = width; }
    z.gcount++;
    if (z.gcount < 0 || z.gcount > width) z.gcount = 0;
    const int count = gsWrap(z.gcount, width), c1 = gsWrap(z.gcount - 1, width), c2 = gsWrap(z.gcount - 2, width);
    for (int c = 0; c < 2; c++) {
      int32_t* P = z.buf[c];
      P[count + width] = P[count] = (int32_t)((io[c] * 8388352.0f)''' + (' + (float)z.lt[c] * fbk' if fb else '') + ''');
      if ((P[c1] > 0 && P[count] < 0) || (P[c1] < 0 && P[count] > 0)) {
        z.crosses[c]++; z.realz[c]++;
        if (z.crosses[c] > 256) z.crosses[c] = 0;
        if (z.realz[c] > 256) z.realz[c] = 256;
        z.offs[c][z.crosses[c]] = count; z.past[c][z.crosses[c]] = P[count];
        z.prv[c][z.crosses[c]] = P[c1]; z.thd[c][z.crosses[c]] = P[c2];
      }
      z.pos[c] ''' + ('+= (c == 0 ? -speed : speed);' if invert else '-= speed;') + '''
      for (int edge = 0; edge < 2; edge++) {
        if (edge == 0 ? !(z.pos[c] > width) : !(z.pos[c] < 0.0f)) continue;
        if (z.realz[c] > 0) {
          float diff = 99999999.0f; int best = 0;
          for (int sc = z.realz[c] - 1; sc >= 0; sc--) {
            int s1 = sc + z.crosses[c]; if (s1 > 256) s1 -= 256;
            float hd = (float)((z.tmp[c] - z.past[c][s1]) + (z.lt[c] - z.prv[c][s1]) + (z.tt[c] - z.thd[c][s1]) + (z.ft[c] - z.fth[c][s1]));
            hd -= (float)sc * bias;
            if (hd < diff) { diff = hd; best = s1; }
          }
          z.pos[c] = (float)(z.offs[c][best] - z.since[c]);
        } else z.pos[c] += (edge == 0 ? -width : width);
        z.crosses[c] = 0; z.realz[c] = 0; z.splicing[c] = true;
      }
      const float fl = floorf(z.pos[c]), fr = z.pos[c] - fl;
      const int k = gsWrap(z.gcount - (int)fl, width);
      int32_t t = 0;
      t += (int32_t)(P[k] * (1.0f - fr));
      t += P[k + 1];
      t += (int32_t)(P[k + 2] * fr);
      t -= (int32_t)(((P[k] - P[k + 1]) - (P[k + 1] - P[k + 2])) / 50);
      t /= 2;
      if (abs(t) > 8388352) t = z.lt[c] + (z.lt[c] - z.tt[c]);
      z.since[c]++;
      if (z.since[c] < 0 || z.since[c] > width) z.since[c] = 0;
      if (z.splicing[c]) { t = (t + (z.lt[c] + (z.lt[c] - z.tt[c]))) / 2; z.splicing[c] = false; }
      if ((z.lt[c] > 0 && t < 0) || (z.lt[c] < 0 && t > 0)) z.since[c] = 0;
      z.tmp[c] = t;
      z.ft[c] = z.tt[c]; z.tt[c] = z.lt[c]; z.lt[c] = t;
      float v = (dry[c] * (1.0f - wet)) + (((float)t / 8388352.0f) * wet);
      io[c] = v > 4.0f ? 4.0f : (v < -4.0f ? -4.0f : v);
    }
    l = io[0]; r = io[1];'''
MODULES.append(
dict(upstream='GlitchShifter', prefix='awgsh', mesures='§426',
  doc='GlitchShifter: a pitch shifter that splices its delay tap at zero crossings, choosing the one that best\n'
      ' * matches (Tighten biases the choice), with feedback — and the glitches when no crossing fits.',
  params=[('note','Note',0,1,0.5,0.01), ('trim','Ajuste',0,1,0.5,0.01), ('tighten','Resserrer',0,1,0,0.01),
          ('feedback','Réinjection',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its buffer holds 56 000 samples (upstream: 65 536), Tighten scaled to it — 0.9 MB, under the 1 MB a module may take.',
  fields=GS_FIELDS, helpers=GS_HELPERS,
  pre='''
    const int noteN = (int)(note * 24.999f) - 12;
    float speed = ((1.0f / 12.0f) * noteN) + ((trim * 2.0f) - 1.0f);
    if (speed < 0.0f) speed *= 0.5f;
    const int width = (int)(56000.0f - ((1.0f - powf(1.0f - tighten, 2.0f)) * 55994.0f));
    const float bias = powf(tighten, 3.0f);
    const float fbk = feedback / 1.5f;
    const float wet = dry_wet;''',
  body=gs_body(True, False)))
MODULES.append(
dict(upstream='TripleSpread', prefix='awtsp', mesures='§426',
  doc='TripleSpread: GlitchShifter\'s zero-crossing splicer detuning left down and right up (Spread), without feedback.',
  params=[('spread','Écart',0,1,0.5,0.01), ('tighten','Resserrer',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its buffer holds 56 000 samples (upstream: 65 536), Tighten scaled to it — 0.9 MB, under the 1 MB a module may take.',
  fields=GS_FIELDS, helpers=GS_HELPERS,
  pre='''
    const float speed = ((spread * 2.0f) - 1.0f) * 0.041666666666667f;
    const int width = (int)(56000.0f - ((1.0f - powf(1.0f - tighten, 2.0f)) * 55994.0f));
    const float bias = powf(tighten, 3.0f);
    const float wet = dry_wet;''',
  body=gs_body(False, True)))
