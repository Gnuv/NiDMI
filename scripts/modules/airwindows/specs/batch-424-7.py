def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
WET = ('dry_wet','Mélange',0,1,1,0.01)
BIQ = '''
static inline float biq(float x, const float* c, float* s) {   // transposed direct form 2: c = a0 a1 a2 b1 b2
  const float o = x * c[0] + s[0];
  s[0] = x * c[1] - o * c[3] + s[1];
  s[1] = x * c[2] - o * c[4];
  return o;
}'''
def cascade(freqExpr, qs):
  n = len(qs)
  return dict(fields='float st[2][%d][2];' % n, helpers=BIQ,
    pre='''
    static constexpr float kQ[%d] = {%s};
    float f = %s; if (f > 0.49f) f = 0.49f;
    const float K = tanf(3.14159265f * f);
    float cc[%d][5];
    for (int k = 0; k < %d; k++) {
      const float norm = 1.0f / (1.0f + K / kQ[k] + K * K);
      cc[k][0] = K * K * norm; cc[k][1] = 2.0f * cc[k][0]; cc[k][2] = cc[k][0];
      cc[k][3] = 2.0f * (K * K - 1.0f) * norm; cc[k][4] = (1.0f - K / kQ[k] + K * K) * norm;
    }''' % (n, ', '.join(q + 'f' for q in qs), freqExpr, n, n),
    body=mixed('''
    for (int k = 0; k < %d; k++) { l = biq(l, cc[k], z.st[0][k]); r = biq(r, cc[k], z.st[1][k]); }''' % n))
MODULES = [
dict(upstream='Preponderant', prefix='awpre', mesures='§424',
  doc='three resonant bandpasses whose balance chases itself: whichever band is loudest is turned\n * down, the others up — a self-leveling, singing resonance.',
  params=[('narrow','Étroit',0,1,0.25,0.01),('medium','Moyen',0,1,0.5,0.01),('wide','Large',0,1,0.75,0.01),('reso','Résonance',0,1,0.5,0.01), WET],
  notes='cbrt is not among the externals’ imports: powf(x, 1/3). Its frequencies and resonance glide from block to block (an eighth of the way each): a jump rang 37 dB over.',
  fields='float st[2][3][2], bal[2][3], track[2][3], quick[2], rs, fs[3]; bool primed;',
  clear='for (int c = 0; c < 2; c++) { for (int k = 0; k < 3; k++) z.bal[c][k] = 1.0f; z.quick[c] = 0.0001f; }',
  pre='''
    const float chase = 0.00005f / overallscale;
    const float ex = 3.0f * powf(overallscale, 1.0f / 3.0f);
    const float target[3] = {narrow, medium, wide};
    if (!z.primed) { z.rs = reso; for (int k = 0; k < 3; k++) z.fs[k] = target[k]; z.primed = true; }
    z.rs += (reso - z.rs) * 0.125f;
    for (int k = 0; k < 3; k++) z.fs[k] += (target[k] - z.fs[k]) * 0.125f;
    const float* fr = z.fs;
    const float q0 = z.rs * z.rs * z.rs * 8.0f + 0.33f;
    const float qs[3] = {q0, q0 / 2.0f, q0 / 4.0f};
    const float volumeCompensation = sqrtf(q0);
    float bc[3][3];   // a0, b1, b2 of each bandpass (a2 = −a0)
    for (int k = 0; k < 3; k++) {
      float f = powf(fr[k], ex) * 0.42f; if (f < 0.0001f) f = 0.0001f;
      const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / qs[k] + K * K);
      bc[k][0] = K / qs[k] * norm; bc[k][1] = 2.0f * (K * K - 1.0f) * norm; bc[k][2] = (1.0f - K / qs[k] + K * K) * norm;
    }''',
  body=mixed('''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float band[3];
      for (int k = 0; k < 3; k++) {
        float* s2 = z.st[c][k];
        const float t = x[c] * bc[k][0] + s2[0];
        s2[0] = -(t * bc[k][1]) + s2[1];
        s2[1] = -x[c] * bc[k][0] - t * bc[k][2];
        band[k] = t;
      }
      float* bal = z.bal[c]; float* tr = z.track[c]; float& qk = z.quick[c];
      for (int k = 0; k < 3; k++) { bal[k] = bal[k] < 0.00125f ? 0.00125f : (bal[k] > 1.0f ? 1.0f : bal[k]); band[k] *= bal[k]; }
      for (int k = 0; k < 3; k++) { if (tr[k] < fabsf(band[k])) tr[k] = fabsf(band[k]); if (tr[k] > qk) tr[k] -= qk; }
      float disparity = fabsf(tr[0] - tr[1]);
      if (disparity < fabsf(tr[0] - tr[2])) disparity = fabsf(tr[0] - tr[2]);
      if (disparity < fabsf(tr[1] - tr[2])) disparity = fabsf(tr[1] - tr[2]);
      qk *= 1.0f - chase; qk += (1.0f + disparity) * 0.0001f * chase;
      if (tr[0] > tr[1]) { bal[0] -= qk; bal[1] += qk; } else { bal[0] += qk; bal[1] -= qk; }
      if (tr[1] > tr[2]) { bal[1] -= qk; bal[2] += qk; } else { bal[1] += qk; bal[2] -= qk; }
      if (tr[2] > tr[0]) { bal[2] -= qk; bal[0] += qk; } else { bal[2] += qk; bal[0] -= qk; }
      for (int k = 0; k < 3; k++) { if (bal[k] > 0.618033988749894848f) bal[k] -= qk * 0.001f; else bal[k] += qk * 0.001f; }
      x[c] = (band[0] + band[1] + band[2]) * volumeCompensation;
    }
    l = x[0]; r = x[1];''')),
dict(upstream='ChromeOxide', prefix='awcox', mesures='§424',
  doc='the sound of chrome tape: highs pushed through a jittery, randomly interpolated delay and a\n * dense saturation, lows split off and saturated apart — intensity and bias.',
  params=[('intensity','Intensité',0,1,0.5,0.01),('bias','Polarisation',0,1,0.5,0.01)],
  notes='Its noise, upstream drawn from the dither state, is a xorshift of the state.',
  fields='float iir[2][4], hist[2][4]; bool flip; uint32_t seed;',
  clear='z.seed = 0x9E3779B9u;',
  helpers='''
static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }''',
  pre='''
    float bs = bias / 1.31578947368421f;
    const float inten = 0.9f + intensity * intensity;
    const float iq = 1.0f - inten / (10.0f + bs * 4.0f);
    const float iirAmount = iq * iq / overallscale;
    float trebleGainTrim = 1.0f, indrive = 1.0f, bassGainTrim = 1.0f, glitch = 0.0f;
    const float densityA = inten * 80.0f + 1.0f;
    float noise = inten / (1.0f + bs);
    bs *= overallscale; noise *= overallscale;
    if (inten > 1.0f) { glitch = inten - 1.0f; indrive = inten * inten; bassGainTrim /= inten * inten; trebleGainTrim = (inten + 1.0f) / 2.0f; }''',
  body='''
    float x[2] = {l, r};
    const int a = z.flip ? 0 : 1;
    for (int c = 0; c < 2; c++) {
      float v = x[c] * indrive;
      float bass = v;
      z.iir[c][a] = z.iir[c][a] * (1.0f - iirAmount) + v * iirAmount; v -= z.iir[c][a];
      bass -= v * (fabsf(v) * glitch) * (fabsf(v) * glitch);
      z.iir[c][2 + a] = z.iir[c][2 + a] * (1.0f - iirAmount) + bass * iirAmount; bass = z.iir[c][2 + a];
      float* h = z.hist[c];   // second, third, fourth, fifth
      const float randy = bs + rnd(z.seed) * noise;
      float br = v;
      if (randy >= 0.0f && randy < 1.0f) br = v * randy + h[0] * (1.0f - randy);
      else if (randy >= 1.0f && randy < 2.0f) br = h[0] * (randy - 1.0f) + h[1] * (2.0f - randy);
      else if (randy >= 2.0f && randy < 3.0f) br = h[1] * (randy - 2.0f) + h[2] * (3.0f - randy);
      else if (randy >= 3.0f && randy < 4.0f) br = h[2] * (randy - 3.0f) + h[3] * (4.0f - randy);
      h[3] = h[2]; h[2] = h[1]; h[1] = h[0]; h[0] = v;
      v = br;
      float b = fabsf(v) * densityA; if (b > 1.57079633f) b = 1.57079633f; b = sinf(b);
      v = v > 0.0f ? b / densityA : -b / densityA;
      x[c] = v * trebleGainTrim + bass * bassGainTrim;
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];'''),
dict(upstream='Ultrasonic', prefix='awuls', mesures='§424', params=[WET],
  doc='a tenth-order Butterworth lowpass at 20 kHz, five biquads — takes the ultrasonics out before a\n * saturation.',
  notes='Upstream has no control: « Mélange » is added (a module needs one). At 44.1 kHz its cutoff is 0.45 of the rate.',
  **cascade('20000.0f / (float)s->rate', ['0.50623256','0.56116312','0.70710678','1.10134463','3.19622661'])),
dict(upstream='Hypersonic', prefix='awhys', mesures='§424', params=[WET],
  doc='a fourteenth-order Butterworth lowpass at 25 kHz (or just under Nyquist), seven biquads.',
  notes='Upstream has no control: « Mélange » is added (a module needs one). At 44.1 or 48 kHz its cutoff is capped at 0.49 of the rate, as upstream.',
  **cascade('25000.0f / (float)s->rate', ['4.46570214','1.51387132','0.93979296','0.70710678','0.59051105','0.52972649','0.50316379'])),
]
