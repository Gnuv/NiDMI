STONE = '''
// Stonefire's three bands, one channel: « air » (a slew predictor) splits the treble off, a Kalman-like
// predictor splits the bass off the rest; a[16] and k[11] are the channel's state.
static inline void stoneChan(float d, float* a, float* k, float kalman, float os, float& bass, float& mid, float& treble) {
  enum { pA1, pS1, aS1, a2S1, pA2, pS2, aS2, a2S2, pA3, pS3, aS3, pA4, pS4, gnd, oA, gA };
  a[pS4] = a[pA4] - a[pA3]; a[pS3] = a[pA3] - a[pA2];
  a[pS2] = a[pA2] - a[pA1]; a[pS1] = a[pA1] - d;
  a[aS3] = a[pS4] - a[pS3]; a[aS2] = a[pS3] - a[pS2]; a[aS1] = a[pS2] - a[pS1];
  a[a2S2] = a[aS3] - a[aS2]; a[a2S1] = a[aS2] - a[aS1];
  a[oA] = -(a[pA1] + a[pS3] + a[a2S2] - ((a[a2S2] + a[a2S1]) * 0.5f));
  a[gA] *= 0.5f; a[gA] += fabsf(d - a[oA]) * 0.5f;
  const float gMax = 0.3f * sqrtf(os); if (a[gA] > gMax) a[gA] = gMax;
  a[pA4] = a[pA3]; a[pA3] = a[pA2]; a[pA2] = a[pA1]; a[pA1] = (a[gA] * a[oA]) + d;
  float m = d - ((a[oA] * 0.5f) + (d * (0.457f - (0.017f * os))));
  const float t0 = (m + a[gnd]) * 0.5f; a[gnd] = m; m = t0;
  treble = d - m;
  enum { sm1, sl1, as1, sm2, sl2, as2, sm3, sl3, as3, kG, kO };
  const float temp = m * (1.0f - kalman) * 0.777f;
  const float x = temp * (1.0f - kalman);
  k[sl3] += k[sm3] - k[sm2]; k[sl3] *= 0.5f;
  k[sl2] += k[sm2] - k[sm1]; k[sl2] *= 0.5f;
  k[sl1] += k[sm1] - x; k[sl1] *= 0.5f;
  k[as2] += k[sl3] - k[sl2]; k[as2] *= 0.5f;
  k[as1] += k[sl2] - k[sl1]; k[as1] *= 0.5f;
  k[as3] += (k[as2] - k[as1]); k[as3] *= 0.5f;
  k[kO] += k[sm1] + k[sl2] + k[as3]; k[kO] *= 0.5f;
  k[kG] += fabsf(temp - k[kO]) * kalman * 8.0f; k[kG] *= 0.5f;
  if (k[kG] > kalman * 0.5f) k[kG] = kalman * 0.5f;
  k[kO] += (temp * (1.0f - (0.68f + (kalman * 0.157f))));
  k[sm3] = k[sm2]; k[sm2] = k[sm1];
  k[sm1] = (k[kG] * k[kO]) + ((1.0f - k[kG]) * temp);
  if (k[sm1] > 1.0f) k[sm1] = 1.0f; if (k[sm1] < -1.0f) k[sm1] = -1.0f;
  bass = k[kO] * 0.777f;
  mid = m - bass;
}'''
BAXH = '''
static inline float tdf2s(float x, const float* k, float* s) {
  const float y = x * k[0] + s[0];
  s[0] = x * k[1] - y * k[3] + s[1];
  s[1] = x * k[2] - y * k[4];
  return y;
}
static inline void lpCoef(float* k, float f, float q) {
  const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
  k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0];
  k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
}'''
INFH = '''
static inline float bitGain(int b) { if (b < -2) b = -2; if (b > 17) b = 17; return b == 17 ? 0.0f : exp2f((float)-b); }'''
MODULES = [
dict(upstream='Stonefire', prefix='awstf', mesures='§426',
  doc='Stonefire: a three-band tone control with no filters — « Air » the treble a slew predictor splits off,\n'
      ' * « Stone » the bass a Kalman-like predictor splits off (« Range » how low), « Fire » the mids in between;\n'
      ' * each gain from 0 to 2, glided across the block.',
  params=[('air','Air',0,1,0.5,0.01), ('fire','Fire',0,1,0.5,0.01), ('stone','Stone',0,1,0.5,0.01),
          ('range','Plage',0,1,0.5,0.01)],
  helpers=STONE,
  fields='float air[2][16], kal[2][11], tA, tB, mA, mB, bA, bB; bool init;',
  pre='''
    z.tA = z.tB; z.tB = air * 2.0f; z.mA = z.mB; z.mB = fire * 2.0f; z.bA = z.bB; z.bB = stone * 2.0f;
    if (!z.init) { z.tA = z.tB; z.mA = z.mB; z.bA = z.bB; z.init = true; }
    const float kalman = 1.0f - (range * range), tExp = 3.0f + sqrtf(overallscale);
    int n = frames;''',
  body='''
    const float t = (float)n-- / frames;
    float tg = (z.tA * t) + (z.tB * (1.0f - t)), mg = (z.mA * t) + (z.mB * (1.0f - t)), bg = (z.bA * t) + (z.bB * (1.0f - t));
    if (tg > 1.0f) tg = powf(tg, tExp); else if (tg < 1.0f) tg = 1.0f - ((1.0f - tg) * (1.0f - tg));
    if (mg > 1.0f) mg *= mg; else if (mg < 1.0f) mg = 1.0f - ((1.0f - mg) * (1.0f - mg));
    if (bg > 1.0f) bg *= bg; else if (bg < 1.0f) bg = 1.0f - ((1.0f - bg) * (1.0f - bg));
    float b0, m0, t0;
    stoneChan(l, z.air[0], z.kal[0], kalman, overallscale, b0, m0, t0); l = (b0 * bg) + (m0 * mg) + (t0 * tg);
    stoneChan(r, z.air[1], z.kal[1], kalman, overallscale, b0, m0, t0); r = (b0 * bg) + (m0 * mg) + (t0 * tg);'''),
dict(upstream='ADT', prefix='awadt', mesures='§426',
  doc='ADT: artificial double tracking — two taps (up to 4 790 samples each, the fourth power of the control),\n'
      ' * their delays easing toward the setting, each with its level, possibly inverted; a sine soft clip before, its\n'
      ' * arcsine after, « Marge » the headroom around them.',
  params=[('headroom','Marge',0,2,1,0.01), ('a_delay','Retard A',0,1,0.5,0.01), ('a_level','Niveau A',-1,1,0,0.01),
          ('b_delay','Retard B',0,1,0.5,0.01), ('b_level','Niveau B',-1,1,0,0.01), ('output','Sortie',0,2,1,0.01)],
  fields='float pl[2][9602]; int gc; float oA, oB; bool init;',
  pre='''
    const float gain = headroom * 0.636f;
    const float tgA = powf(a_delay, 4.0f) * 4790.0f, tgB = powf(b_delay, 4.0f) * 4790.0f;
    const float inA = a_level * 0.5f, inB = b_level * 0.5f;
    if (!z.init) { z.oA = tgA; z.oB = tgB; z.init = true; }''',
  body='''
    if (fabsf(z.oA - tgA) > 1000.0f) z.oA = tgA;
    z.oA = ((z.oA * 999.0f) + tgA) / 1000.0f;
    const float fA = z.oA - floorf(z.oA), mA = 1.0f - fA;
    if (fabsf(z.oB - tgB) > 1000.0f) z.oB = tgB;
    z.oB = ((z.oB * 999.0f) + tgB) / 1000.0f;
    const float fB = z.oB - floorf(z.oB), mB = 1.0f - fB;
    if (z.gc < 1 || z.gc > 4800) z.gc = 4800;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      if (gain > 0.0f) v /= gain;
      if (v > 1.2533141373f) v = 1.2533141373f; if (v < -1.2533141373f) v = -1.2533141373f;
      const float a = fabsf(v); v = a == 0.0f ? 0.0f : sinf(v * a) / a;
      float* p = z.pl[c];
      p[z.gc + 4800] = p[z.gc] = v;
      float total = 0.0f;
      if (inA != 0.0f) {
        const int k = z.gc + (int)floorf(z.oA);
        float tp = (p[k] * mA) + p[k + 1] + (p[k + 2] * fA);
        tp -= (((p[k] - p[k + 1]) - (p[k + 1] - p[k + 2])) / 50.0f);
        total += tp * inA;
      }
      if (inB != 0.0f) {
        const int k = z.gc + (int)floorf(z.oB);
        float tp = (p[k] * mB) + p[k + 1] + (p[k + 2] * fB);
        tp -= (((p[k] - p[k + 1]) - (p[k + 1] - p[k + 2])) / 50.0f);
        total += tp * inB;
      }
      v += total;
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      v = asinf(v) * gain;
      if (output < 1.0f) v *= output;
      io[c] = v;
    }
    z.gc--;
    l = io[0]; r = io[1];'''),
dict(upstream='Baxandall', prefix='awbax', mesures='§426',
  doc='Baxandall: the classic treble and bass shelving (±15 dB) from two lowpass biquads — the treble the input minus\n'
      ' * one, the bass the other —, each interleaved (two filters taking turns), their corner moving with their gain;\n'
      ' * a sine before, an arcsine after. Gains and corners glide: jumped, the interleaved biquads overshot.',
  params=[('treble','Aigus',-15,15,0,0.1), ('bass','Graves',-15,15,0,0.1), ('output','Sortie',-15,15,0,0.1)],
  helpers=BAXH,
  fields='float tr[2][2][2], bs[2][2][2]; bool flip; float tgS, bgS, tfS, bfS; bool init;',
  pre='''
    float tg = powf(10.0f, treble / 20.0f), bg = powf(10.0f, bass / 20.0f);
    float tf = (4410.0f * tg) / s->rate; if (tf > 0.45f) tf = 0.45f;
    float bf = (8820.0f / bg) / s->rate; if (bf > 0.45f) bf = 0.45f;
    if (!z.init) { z.tgS = tg; z.bgS = bg; z.tfS = tf; z.bfS = bf; z.init = true; }
    tf = tf > z.tfS * 1.1f ? z.tfS * 1.1f : (tf < z.tfS / 1.1f ? z.tfS / 1.1f : tf); z.tfS = tf;
    bf = bf > z.bfS * 1.1f ? z.bfS * 1.1f : (bf < z.bfS / 1.1f ? z.bfS / 1.1f : bf); z.bfS = bf;
    const float tg0 = z.tgS, bg0 = z.bgS; z.tgS = tg; z.bgS = bg;
    float tk[5], bk[5]; lpCoef(tk, tf, 0.4f); lpCoef(bk, bf, 0.2f);
    const float outG = powf(10.0f, output / 20.0f);
    int n = frames;''',
  body='''
    const float t = (float)n-- / frames;
    const float tgain = (tg0 * t) + (tg * (1.0f - t)), bgain = (bg0 * t) + (bg * (1.0f - t));
    const int w = z.flip ? 0 : 1;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      if (outG != 1.0f) v *= outG;
      v = sinf(v);
      const float ts = v - tdf2s(v, tk, z.tr[w][c]);
      const float bs = tdf2s(v, bk, z.bs[w][c]);
      v = (bs * bgain) + (ts * tgain);
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      io[c] = asinf(v);
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
dict(upstream='Inflamer', prefix='awinf', mesures='§426',
  doc='Inflamer: a harmonic exciter — a second-harmonic curve and a softer odd one blended by « Courbe », in power-of-two\n'
      ' * steps as the original, after an input trim in the same steps (« Drive »).',
  params=[('drive','Drive',0,1,0.5,0.01), ('curve','Courbe',0,1,0.5,0.01), ('effect','Effet',0,1,1,0.01)],
  helpers=INFH,
  pre='''
    const float gc = (drive * 0.5f) + 0.05f;
    const float gain = bitGain((int)floorf(1.0f / gc) - 2);
    const float pc = (curve * 2.0f) - 1.0f, att = 1.0f - fabsf(pc);
    const int pb = att > 0.0f ? (int)floorf(1.0f / att) : 20;
    int bl = 1, br = 1;
    if (pc > 0.25f) bl += pb;
    if (pc < -0.25f) br += pb;
    const float nega = bitGain(bl), posi = bitGain(br);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c];
      const float x = d * gain, x2 = x * x;
      const float plus = (x * 2.0f) - x2;
      const float minus = x + (x2 * x * 0.25f) - ((x2 + (x2 * x2)) * 0.0625f);
      io[c] = (((plus * posi) + (minus * nega)) * effect) + (d * (1.0f - effect));
    }
    l = io[0]; r = io[1];'''),
]
