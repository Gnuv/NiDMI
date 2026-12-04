BQ = '''
static inline float bqLp(float x, float* s, const float* c) {   // c: a0 a1 a2 b1 b2 — transposed direct form II
  const float y = x * c[0] + s[0];
  s[0] = x * c[1] - y * c[3] + s[1];
  s[1] = x * c[2] - y * c[4];
  return y;
}
static inline void bqLpSet(float* c, float fc, float q) {
  if (fc > 0.49f) fc = 0.49f;
  const float K = tanf(3.14159265f * fc), norm = 1.0f / (1.0f + K / q + K * K);
  c[0] = K * K * norm; c[1] = 2.0f * c[0]; c[2] = c[0];
  c[3] = 2.0f * (K * K - 1.0f) * norm; c[4] = (1.0f - K / q + K * K) * norm;
}'''
MODULES = [
dict(upstream='Acceleration2', prefix='awac2', mesures='§424',
  doc='an acceleration limiter: where the slope of the wave changes fast (harsh, spitty highs), it\n * crossfades into a lowpassed copy — de-essing by curvature, then a 20 kHz smoothing.',
  params=[('limit','Limite',0,1,0.32,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  helpers=BQ,
  fields='float s[2][34], bqA[2][2], bqB[2][2];',
  pre='''
    const float intensity = limit * limit * limit * 32.0f;
    int spacing = (int)(1.73f * overallscale) + 1; if (spacing > 16) spacing = 16;
    float ca[5], cb[5];
    bqLpSet(ca, 20000.0f * (1.0f - limit * 0.618033988749894848f) / (float)s->rate, 0.7071f);
    bqLpSet(cb, 20000.0f / (float)s->rate, 0.7071f);''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float smooth = bqLp(x[c], z.bqA[c], ca);
      float* q = z.s[c];
      for (int k = spacing * 2; k >= 0; k--) q[k + 1] = q[k];
      q[0] = x[c];
      const float d1 = q[0] - q[spacing], d2 = q[spacing] - q[spacing * 2];
      const float m1 = d1 * fabsf(d1), m2 = d2 * fabsf(d2);
      float sense = intensity * intensity * fabsf(m1 - m2); if (sense > 1.0f) sense = 1.0f;
      float v = x[c] * (1.0f - sense) + smooth * sense;
      v = bqLp(v, z.bqB[c], cb);
      if (dry_wet < 1.0f) v = v * dry_wet + d[c] * (1.0f - dry_wet);
      x[c] = v;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Donut', prefix='awdon', mesures='§424',
  doc='an envelope filter: a state-variable lowpass whose cutoff and resonance follow the level\n * through a Bézier-smoothed follower (attack, release), its band folded back by a sine.',
  params=[('attack','Attaque',0,1,0.5,0.01),('release','Relâchement',0,1,0.5,0.01),('base_freq','Fréquence',0,1,1,0.01),('move_freq','Suivi de fréquence',-1,1,0,0.01),
          ('base_reso','Résonance',0,1,0,0.01),('move_reso','Suivi de résonance',-1,1,0,0.01),('output','Sortie',0,1,1,0.01)],
  notes='Its follow knobs say −1 to 1 (upstream: 0-1, ×2 − 1; the resonance’s sign kept: upstream turns it). Its frequency, resonance and gain glide on a one-pole of 64 samples (upstream: linearly over the block).',
  fields='float bez[2][5], bezMin[2], low[2], band[2], fs, rs, os; bool primed;',
  clear='z.bez[0][4] = z.bez[1][4] = 1.0f;',
  pre='''
    float bezRez = powf(1.0f - attack, 6.0f) / overallscale, sloRez = powf(1.0f - release, 6.0f) / overallscale;
    bezRez = bezRez < 0.00001f ? 0.00001f : (bezRez > 1.0f ? 1.0f : bezRez);
    sloRez = sloRez < 0.00001f ? 0.00001f : (sloRez > 1.0f ? 1.0f : sloRez);
    const float freq = powf(base_freq, overallscale + 1.0f) * 1.225f;
    float reso = (1.0f - base_reso) * (1.0f - base_reso); if (reso < 0.001f) reso = 0.001f;
    const float movReso = -move_reso;
    const float outT = output / sqrtf(reso);
    if (!z.primed) { z.fs = freq; z.rs = reso; z.os = outT; z.primed = true; }
    const float fMin = 0.004f / overallscale;''',
  body='''
    z.fs += (freq - z.fs) * 0.015625f; z.rs += (reso - z.rs) * 0.015625f; z.os += (outT - z.os) * 0.015625f;
    const float outG = z.os;
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* b = z.bez[c];   // A B C Ctrl cycle
      const float ctrl = fabsf(x[c]);
      z.bezMin[c] -= sloRez; if (z.bezMin[c] < ctrl) z.bezMin[c] = ctrl;
      b[4] += bezRez;
      b[3] += z.bezMin[c] * bezRez;
      if (b[4] > 1.0f) { b[4] -= 1.0f; b[2] = b[1]; b[1] = b[0]; b[0] = b[3]; b[3] = 0.0f; }
      const float CB = b[2] * (1.0f - b[4]) + b[1] * b[4];
      const float BA = b[1] * (1.0f - b[4]) + b[0] * b[4];
      const float CBA = (b[1] + CB * (1.0f - b[4]) + BA * b[4]) * 0.5f;
      float mF = z.fs + CBA * move_freq; mF = mF < fMin ? fMin : (mF > 1.225f ? 1.225f : mF);
      float mR = z.rs + CBA * movReso; mR = mR < 0.001f ? 0.001f : (mR > 1.0f ? 1.0f : mR);
      z.low[c] += mF * z.band[c];
      z.band[c] += mF * (mR * x[c] - z.low[c] - mR * z.band[c]);
      x[c] = (z.low[c] - sinf(z.band[c] * 0.5f)) * outG;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Discontinuity', prefix='awdsc', mesures='§424',
  doc='the distortion of air itself at very loud levels: three short delays whose length follows the\n * waveform (a loud wave travels at its own speed) — set the dB that full scale stands for.',
  params=[('top_db','Niveau de référence',70,140,105,0.5,{'unit':'dB'})],
  notes='Its knob says dB directly (upstream: 0-1, ×70 + 70). Its delay lines hold the scaled wave: rescaled when the level changes (upstream: a change made a sample 60 dB too loud).',
  fields='float buf[2][3][95]; float pos[2][3]; int at[2][3]; float lastTop;',
  clear='for (int c = 0; c < 2; c++) for (int k = 0; k < 3; k++) z.at[c][k] = 1;',
  pre='''
    const int N = 90;
    const float topdB = 0.000000075f * powf(10.0f, top_db / 20.0f) * overallscale;
    if (z.lastTop != topdB) {
      if (z.lastTop > 0.0f) {
        const float k = topdB / z.lastTop;
        for (int c = 0; c < 2; c++) for (int j = 0; j < 3; j++) for (int i = 0; i < N; i++) {
          float v = z.buf[c][j][i] * k; z.buf[c][j][i] = v < -0.222f ? -0.222f : (v > 0.222f ? 0.222f : v);
        }
      }
      z.lastTop = topdB;
    }''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = x[c] * topdB;
      v = v < -0.222f ? -0.222f : (v > 0.222f ? 0.222f : v);
      for (int k = 0; k < 3; k++) {
        float* b = z.buf[c][k]; int& at = z.at[c][k]; float& p = z.pos[c][k];
        b[at] = v; p *= 0.5f; p += fabsf((v * ((v * 0.25f) - 0.5f)) * 0.5f);
        int dly = (int)floorf(p * (float)N);
        const float fr = p * (float)N - (float)dly;
        int i0 = at - dly; if (i0 < 0) i0 += N;
        int i1 = at - dly - 1; if (i1 < 0) i1 += N;
        v = b[i0] * (1.0f - fr) + b[i1] * fr;
        at++; if (at < 0 || at >= N) at = 0;
      }
      x[c] = v / topdB;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Density3', prefix='awde3', mesures='§424',
  doc='Density as Taylor series: above 1 a sine saturation to the 11th power, below 1 a cosine\n * expansion that thins the sound, beyond 2 all of it — with a highpass before.',
  params=[('density','Densité',0,5,0,0.01),('highpass','Passe-haut',0,1,0,0.01),('output','Sortie',0,1,1,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its first knob says the density directly, 0 to 5 (upstream: 0-1, ×5).',
  fields='float iir[2];',
  helpers='''
static inline float d3Alter(float x, float density) {
  float a = x;
  if (density > 1.0f) {
    a = x * density * 1.57079633f; a = a > 1.57079633f ? 1.57079633f : (a < -1.57079633f ? -1.57079633f : a);
    const float X = a * a; float t = a * X;
    a -= t / 6.0f; t *= X; a += t / 120.0f; t *= X; a -= t / 5040.0f; t *= X; a += t / 362880.0f; t *= X; a -= t / 39916800.0f;
  }
  if (density < 1.0f) {
    a = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
    const float pol = a; const float X = x * a; float t = X;
    a = t / 2.0f; t *= X; a -= t / 24.0f; t *= X; a += t / 720.0f; t *= X; a -= t / 40320.0f; t *= X; a += t / 3628800.0f;
    if (pol < 0.0f) a = -a;
  }
  if (density > 2.0f) return a;
  const float m = fabsf(density - 1.0f);
  return x * (1.0f - m) + a * m;
}''',
  pre='''
    const float iirAmount = highpass * highpass * highpass / overallscale;
    if (iirAmount == 0.0f) { z.iir[0] = z.iir[1] = 0.0f; }''',
  body='''
    const float dryL = l, dryR = r;
    z.iir[0] = z.iir[0] * (1.0f - iirAmount) + l * iirAmount; l -= z.iir[0];
    z.iir[1] = z.iir[1] * (1.0f - iirAmount) + r * iirAmount; r -= z.iir[1];
    l = d3Alter(l, density); r = d3Alter(r, density);
    l = dryL * (1.0f - dry_wet) + l * output * dry_wet;
    r = dryR * (1.0f - dry_wet) + r * output * dry_wet;'''),
dict(upstream='Hermepass', prefix='awhpa', mesures='§424',
  doc='a highpass of up to seven one-pole stages at golden-ratio spacings, the slope (number of\n * poles) continuous — a subsonic cleaner as steep as asked.',
  params=[('cutoff','Coupure',0,1,0.5,0.01),('slope','Pente',0,1,0.5,0.01)],
  fields='float iir[2][8]; bool flip;',
  clear='z.flip = true;',
  pre='''
    const float fpOld = 0.618033988749894848f, fpNew = 1.0f - fpOld;
    const float rangescale = 0.1f / overallscale;
    float cut = cutoff * cutoff * cutoff;
    float nw[8]; nw[0] = nw[1] = nw[2] = cut * rangescale;
    for (int k = 3; k < 8; k++) { cut = cut * fpOld + 0.00001f * fpNew; nw[k] = cut * rangescale; }
    float sl = slope * slope * slope * 6.0f, poles[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    for (int k = 2; k < 8; k++) { poles[k] = sl > 1.0f ? 1.0f : sl; sl -= 1.0f; if (sl < 0.0f) sl = 0.0f; }''',
  body='''
    float x[2] = {l, r};
    const int a = z.flip ? 0 : 1;
    for (int c = 0; c < 2; c++) {
      float* q = z.iir[c]; float t = x[c];
      q[a] = q[a] * (1.0f - nw[a]) + t * nw[a]; t -= q[a];
      float corr = q[a];
      for (int k = 2; k < 8; k++) { q[k] = q[k] * (1.0f - nw[k]) + t * nw[k]; t -= q[k]; }
      for (int k = 2; k < 8; k++) if (poles[k] > 0.0f) corr += q[k] * poles[k];
      x[c] -= corr;
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];'''),
]
