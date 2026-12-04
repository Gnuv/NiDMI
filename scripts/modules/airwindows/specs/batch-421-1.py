# The four Z filters of Airwindows (ZLowpass2, ZHighpass2, ZBandpass2, ZNotch2): one engine, four coefficient sets.
ZHELP = '''
static inline float zclamp(float x) { return x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x); }
static inline float zstage(float x, const float* c, float* s) {   // a biquad whose output is clipped, as the Emu's
  const float o = zclamp(x * c[0] + s[0]);
  s[0] = x * c[1] - o * c[3] + s[1];
  s[1] = x * c[2] - o * c[4];
  return o;
}
static inline float zfix(float x, const float* c, float* s) {
  const float o = x * c[0] + s[0];
  s[0] = x * c[1] - o * c[3] + s[1];
  s[1] = x * c[2] - o * c[4];
  return o;
}'''
ZFIELDS = 'float ca[5], cb[5]; float st[2][4][2]; float fs[2][2][2]; float iir[2]; float inA, inB, outA, outB, wetA, wetB;'
ZCLEAR = 'z.inA = z.inB = 0.1f; z.outA = z.outB = 1.0f; z.wetA = z.wetB = 0.5f;'
ZPARAMS = [('input','Entrée',0,1,0.1,0.01),('freq','Fréquence',0,1,0.5,0.01),('output','Sortie',0,1,1,0.01),('poles','Pôles',0,1,0.5,0.01)]
def zpre(coefs):
  return '''
    float K, norm, nb[5];
''' + coefs + '''
    for (int k = 0; k < 5; k++) { z.ca[k] = z.cb[k]; z.cb[k] = nb[k]; }
    z.inA = z.inB; z.inB = input * 10.0f; z.inB *= z.inB; z.inB *= z.inB;
    z.outA = z.outB; z.outB = output * 10.0f;
    z.wetA = z.wetB; z.wetB = poles * poles;
    const float iirAmount = 0.00069f / overallscale;
    float fc[5];
    K = tanf(3.14159265f * 15500.0f / (float)s->rate);
    norm = 1.0f / (1.0f + K / 0.935f + K * K);
    fc[0] = K * K * norm; fc[1] = 2.0f * fc[0]; fc[2] = fc[0];
    fc[3] = 2.0f * (K * K - 1.0f) * norm; fc[4] = (1.0f - K / 0.935f + K * K) * norm;
    const float trim = 0.1f + 3.712f * freqN;'''
ZBODY = '''
    const float t = (float)(frames - 1 - i) / (float)frames;
    float c[5];
    for (int k = 0; k < 5; k++) c[k] = z.ca[k] * t + z.cb[k] * (1.0f - t);
    const float inTrim = z.inA * t + z.inB * (1.0f - t);
    const float outTrim = z.outA * t + z.outB * (1.0f - t);
    const float wet = z.wetA * t + z.wetB * (1.0f - t);
    float aWet = 1.0f, bWet = 1.0f, cWet = 1.0f, dWet = wet * 4.0f;
    if (dWet < 1.0f) { aWet = dWet; bWet = 0.0f; cWet = 0.0f; dWet = 0.0f; }
    else if (dWet < 2.0f) { bWet = dWet - 1.0f; cWet = 0.0f; dWet = 0.0f; }
    else if (dWet < 3.0f) { cWet = dWet - 2.0f; dWet = 0.0f; }
    else dWet -= 3.0f;
    const float wets[3] = {bWet, cWet, dWet};
    float x[2] = {l, r};
    for (int ch = 0; ch < 2; ch++) {
      const float overall = x[ch];
      float v = x[ch];
      if (inTrim != 1.0f) v *= inTrim;
      v = zclamp(v) * trim / clip;
      v = zstage(v, c, z.st[ch][0]);
      float dry = v;
      for (int k = 0; k < 3; k++) if (wets[k] > 0.0f) {
        v /= clip;
        const float o = zstage(v, c, z.st[ch][k + 1]);
        dry = v = o * wets[k] + dry * (1.0f - wets[k]);
      }
      v /= clip;
      z.iir[ch] = z.iir[ch] * (1.0f - iirAmount) + v * iirAmount;
      v -= z.iir[ch];
      v = zclamp(zfix(v, fc, z.fs[ch][0]));
      v -= v * v * v * v * v * 0.1768f;
      v = zfix(v, fc, z.fs[ch][1]);
      if (outTrim != 1.0f) v *= outTrim;
      if (aWet != 1.0f) v = v * aWet + overall * (1.0f - aWet);
      x[ch] = v;
    }
    l = x[0]; r = x[1];'''
def zmod(up, prefix, doc, coefs):
  return dict(upstream=up, prefix=prefix, mesures='§421', doc=doc,
    notes='The four Z filters share one engine (specs/batch-421-1.py); only their coefficients and clip factor differ.',
    params=ZPARAMS, fields=ZFIELDS, clear=ZCLEAR, helpers=ZHELP, pre=zpre(coefs), body=ZBODY)
MODULES = [
zmod('ZLowpass2', 'awzl2', 'the low-pass of an E-mu e6400 Ultra as Airwindows hears it: up to four clipped biquads\n * (« Pôles »), an input drive that pushes them, a soft clip between two ultrasonic filters.', '''
    const float freqN = powf(freq, 3.0f) * 18930.0f / (float)s->rate + 0.00162f;
    const float clip = 1.212f - (1.0f - freq) * 0.496f;
    const float reso = 0.7071f;
    K = tanf(3.14159265f * freqN); norm = 1.0f / (1.0f + K / reso + K * K);
    nb[0] = K * K * norm; nb[1] = 2.0f * nb[0]; nb[2] = nb[0];
    nb[3] = 2.0f * (K * K - 1.0f) * norm; nb[4] = (1.0f - K / reso + K * K) * norm;'''),
zmod('ZHighpass2', 'awzh2', 'the high-pass of an E-mu e6400 Ultra as Airwindows hears it: up to four clipped biquads\n * (« Pôles »), an input drive that pushes them, a soft clip between two ultrasonic filters.', '''
    const float freqN = powf(freq, 4.0f) * 9500.0f / (float)s->rate + 0.00076f;
    const float clip = 1.0f;
    const float reso = 1.0f;
    K = tanf(3.14159265f * freqN); norm = 1.0f / (1.0f + K / reso + K * K);
    nb[0] = norm; nb[1] = -2.0f * nb[0]; nb[2] = nb[0];
    nb[3] = 2.0f * (K * K - 1.0f) * norm; nb[4] = (1.0f - K / reso + K * K) * norm;'''),
zmod('ZBandpass2', 'awzb2', 'the band-pass of an E-mu e6400 Ultra as Airwindows hears it: up to four clipped biquads\n * (« Pôles »), an input drive that pushes them, a soft clip between two ultrasonic filters.', '''
    const float freqN = powf(freq, 4.0f) * 14300.0f / (float)s->rate + 0.00079f;
    const float clip = 1.0f - (1.0f - freq) * 0.304f;
    const float reso = 0.314f;
    K = tanf(3.14159265f * freqN); norm = 1.0f / (1.0f + K / reso + K * K);
    nb[0] = K / reso * norm; nb[1] = 0.0f; nb[2] = -nb[0];
    nb[3] = 2.0f * (K * K - 1.0f) * norm; nb[4] = (1.0f - K / reso + K * K) * norm;'''),
zmod('ZNotch2', 'awzn2', 'the notch of an E-mu e6400 Ultra as Airwindows hears it — a phaser when it moves: up to\n * four clipped biquads (« Pôles »), an input drive that pushes them, a soft clip between two ultrasonic filters.', '''
    const float freqN = powf(freq, 3.0f) * 4700.0f / (float)s->rate + 0.0009963f;
    const float clip = 0.91f - (1.0f - freq) * 0.15f;
    const float reso = 0.618033988749894848f;
    K = tanf(3.14159265f * freqN); norm = 1.0f / (1.0f + K / reso + K * K);
    nb[0] = (1.0f + K * K) * norm; nb[1] = 2.0f * (K * K - 1.0f) * norm; nb[2] = nb[0];
    nb[3] = nb[1]; nb[4] = (1.0f - K / reso + K * K) * norm;'''),
dict(upstream='SmoothEQ3', prefix='awse3', mesures='§421',
  doc='a three-band EQ (crossovers 200 Hz and 4 kHz): a Bessel split, the gains, then a one-pole split\n * and the gains again — no ringing, whatever the setting.',
  params=[('high','Aigus',0,1,0.5,0.01),('mid','Médiums',0,1,0.5,0.01),('bass','Graves',0,1,0.5,0.01)],
  fields='float hs[2][2], ls[2][2]; float hiir[2], liir[2];',
  pre='''
    float tg = (high - 0.5f) * 2.0f; tg = 1.0f + tg * fabsf(tg) * fabsf(tg);
    float mg = (mid - 0.5f) * 2.0f;  mg = 1.0f + mg * fabsf(mg) * fabsf(mg);
    float bg = (bass - 0.5f) * 2.0f; bg = 1.0f + bg * fabsf(bg) * fabsf(bg);
    const float sr = (float)s->rate;
    float K = 2.0f - cosf(6.2831853f * 4000.0f / sr);
    const float highCoef = -sqrtf(K * K - 1.0f) + K;
    K = 2.0f - cosf(6.2831853f * 200.0f / sr);
    const float lowCoef = -sqrtf(K * K - 1.0f) + K;
    float hc[5], lc[5];
    K = tanf(3.14159265f * 4000.0f / sr); float norm = 1.0f / (1.0f + K + K * K);
    hc[0] = K * K * norm; hc[1] = 2.0f * hc[0]; hc[2] = hc[0]; hc[3] = 2.0f * (K * K - 1.0f) * norm; hc[4] = (1.0f - K + K * K) * norm;
    K = tanf(3.14159265f * 200.0f / sr); norm = 1.0f / (1.0f + K + K * K);
    lc[0] = K * K * norm; lc[1] = 2.0f * lc[0]; lc[2] = lc[0]; lc[3] = 2.0f * (K * K - 1.0f) * norm; lc[4] = (1.0f - K + K * K) * norm;''',
  body='''
    float x[2] = {l, r};
    for (int ch = 0; ch < 2; ch++) {
      float tr = x[ch];
      float o = tr * hc[0] + z.hs[ch][0];
      z.hs[ch][0] = tr * hc[1] - o * hc[3] + z.hs[ch][1];
      z.hs[ch][1] = tr * hc[2] - o * hc[4];
      float md = o; tr -= md;
      o = md * lc[0] + z.ls[ch][0];
      z.ls[ch][0] = md * lc[1] - o * lc[3] + z.ls[ch][1];
      z.ls[ch][1] = md * lc[2] - o * lc[4];
      float bs = o; md -= bs;
      tr = bs * bg + md * mg + tr * tg;
      z.hiir[ch] = z.hiir[ch] * highCoef + tr * (1.0f - highCoef);
      md = z.hiir[ch]; tr -= md;
      z.liir[ch] = z.liir[ch] * lowCoef + md * (1.0f - lowCoef);
      bs = z.liir[ch]; md -= bs;
      x[ch] = bs * bg + md * mg + tr * tg;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='BiquadStack', prefix='awbqs', mesures='§421',
  doc='a parametric EQ band out of three stacked band-pass biquads (a Butterworth cascade), in\n * parallel with the dry sound — « Niveau » below the middle cuts, above it boosts and drives the filters.',
  params=[('freq','Fréquence',0,1,0.5,0.01),('level','Niveau',0,1,0.5,0.01),('reso','Résonance',0,1,0.5,0.01)],
  fields='float ca[10], cb[10]; float st[2][3][2]; bool started;',
  helpers='''
static inline float bqsStage(float x, float a0, float b1, float b2, float nonlin, float* s) {
  float dis = fabsf(a0 * (1.0f + x * nonlin)); if (dis > 1.0f) dis = 1.0f;
  const float t = x * dis + s[0];
  s[0] = s[1] - t * b1;
  s[1] = x * -dis - t * b2;
  return t;
}''',
  pre='''
    for (int k = 0; k < 10; k++) z.ca[k] = z.cb[k];
    const float f = (powf(freq, 4.0f) * 19980.0f + 20.0f) / (float)s->rate;
    const float nonlin = level;
    float lv = nonlin * 2.0f - 1.0f; if (lv > 0.0f) lv *= 2.0f;
    z.cb[0] = lv;
    const float rr = (0.5f + nonlin * 0.5f + sqrtf(f)) - (1.0f - (1.0f - reso) * (1.0f - reso)) + 0.5f + nonlin * 0.5f;
    const float K = tanf(3.14159265f * f);
    const float qs[3] = {1.93185165f, 0.70710678f, 0.51763809f};
    for (int k = 0; k < 3; k++) {
      const float q = rr * qs[k];
      const float norm = 1.0f / (1.0f + K / q + K * K);
      z.cb[1 + 3 * k] = K / q * norm;
      z.cb[2 + 3 * k] = 2.0f * (K * K - 1.0f) * norm;
      z.cb[3 + 3 * k] = (1.0f - K / q + K * K) * norm;
    }
    if (!z.started) { for (int k = 0; k < 10; k++) z.ca[k] = z.cb[k]; z.started = true; }''',
  body='''
    const float t = (float)(frames - 1 - i) / (float)frames;
    float c[10];
    for (int k = 0; k < 10; k++) c[k] = z.ca[k] * t + z.cb[k] * (1.0f - t);
    float x[2] = {l, r};
    for (int ch = 0; ch < 2; ch++) {
      float o = x[ch] * fabsf(c[0]);
      for (int k = 0; k < 3; k++) o = bqsStage(o, c[1 + 3 * k], c[2 + 3 * k], c[3 + 3 * k], nonlin, z.st[ch][k]);
      o *= c[0];
      if (c[0] > 1.0f) o *= c[0];
      x[ch] += o;
    }
    l = x[0]; r = x[1];'''),
]
