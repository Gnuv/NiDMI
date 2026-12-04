def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
WET = ('dry_wet','Mélange',0,1,1,0.01)
NOCTL = 'Upstream has no control: « Mélange » is added (a module needs one).'
MODULES = [
dict(upstream='Pear', prefix='awpea', mesures='§425',
  doc='a lowpass of up to ten « pear » poles — each a one-pole that also follows the slope — at a\n * cutoff set in octaves; inverted, a highpass.',
  params=[('bit_freq','Fréquence',0,1,1,0.01), ('poles','Pôles',0,1,0.5,0.01), ('inv_wet','Inv/Mélange',-1,1,1,0.01)],
  notes='Its last knob says −1 to 1 directly (upstream: 0-1, ×2 − 1).',
  fields='float pear[2][20];',
  pre='''
    int cycleEnd = (int)floorf(overallscale); if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 3) cycleEnd = 3; cycleEnd--;
    const int shift = (int)(10.0f - (bit_freq * 10.0f)) + cycleEnd;
    const float freq = (shift >= 0 && shift <= 16) ? 1.0f / (float)(1 << shift) : 1.0f;
    const float maxPoles = poles * 40.0f;
    float dry = 1.0f - inv_wet; if (dry > 1.0f) dry = 1.0f;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      for (int k = 0; k < maxPoles; k += 4) {
        float* p = &z.pear[c][k / 2];
        const float slew = ((x[c] - p[0]) + p[1]) * freq * 0.5f;
        p[0] = x[c] = (freq * x[c]) + ((1.0f - freq) * (p[0] + p[1]));
        p[1] = slew;
      }
      x[c] = x[c] * inv_wet + d[c] * dry;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='TapeFat', prefix='awtft', mesures='§425',
  doc='the fat of tape: an average over up to thirty-two taps at prime spacings, added (fat) or taken\n * away (lean).',
  params=[('lean_fat','Maigre/Gras',-1,1,1,0.01), ('depth','Profondeur',0,1,0,0.01)],
  notes='Its first knob says −1 to 1 directly (upstream: 0-1, ×2 − 1). Its integer taps take the input within ±8 (beyond, upstream overflows).',
  fields='int32_t pL[258], pR[258]; int gc;',
  pre='''
    static const uint8_t kTap[33] = {0, 1, 2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97, 101, 103, 107, 109, 113, 127};
    const float wet = fabsf(lean_fat);
    const int fatness = (int)floorf((depth * 29.0f) + 3.0f);''',
  body='''
    if (z.gc < 0 || z.gc > 128) z.gc = 128;
    const int count = z.gc;
    const float cl = l > 8.0f ? 8.0f : (l < -8.0f ? -8.0f : l), cr = r > 8.0f ? 8.0f : (r < -8.0f ? -8.0f : r);
    int32_t sL = z.pL[count + 128] = z.pL[count] = (int32_t)(cl * 8388608.0f);
    int32_t sR = z.pR[count + 128] = z.pR[count] = (int32_t)(cr * 8388608.0f);
    for (int k = fatness; k >= 1; k--) { sL += z.pL[count + kTap[k]]; sR += z.pR[count + kTap[k]]; }
    const float fL = ((float)(sL / fatness + 1) / 8388608.0f) * wet, fR = ((float)(sR / fatness + 1) / 8388608.0f) * wet;
    if (lean_fat < 0.0f) { l -= fL; r -= fR; } else { l = l * (1.0f - wet) + fL; r = r * (1.0f - wet) + fR; }
    z.gc--;'''),
dict(upstream='Desk', prefix='awdsk', mesures='§425',
  doc='the sound of an analog desk: the slope through a sine, a whisper of the last output, a\n * saturation — no control, as the desk had none.',
  params=[WET], notes=NOCTL,
  fields='float last[2], lastOut[2], lastSlew[2];',
  pre='''
    const float gain = 0.135f, slewgain = 0.208f * overallscale, prevslew = 0.333f * overallscale;
    const float balanceB = 0.0001f / overallscale, balanceA = 1.0f - balanceB;''',
  helpers='''
static inline float dskSin(float v) { const float b = fabsf(v); return b > 1.57079633f ? 1.0f : sinf(b); }''',
  body=mixed('''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float slew = x[c] - z.last[c];
      z.last[c] = x[c];
      const float b = dskSin(slew * slewgain);
      slew = slew > 0.0f ? b / slewgain : -(b / slewgain);
      x[c] = (z.lastOut[c] * balanceA) + (z.last[c] * balanceB) + slew;
      z.lastOut[c] = x[c];
      float comb = fabsf(d[c] * z.last[c]); if (comb > 1.0f) comb = 1.0f;
      x[c] -= z.lastSlew[c] * comb * prevslew;
      z.lastSlew[c] = slew;
      x[c] *= gain;
      const float s2 = dskSin(x[c]);
      x[c] = (x[c] > 0.0f ? s2 : -s2) / gain;
    }
    l = x[0]; r = x[1];''')),
dict(upstream='Infrasonic', prefix='awinf', mesures='§425',
  doc='a steep subsonic filter: a tenth-order Butterworth highpass at 20 Hz, five biquads deep.',
  params=[WET], notes=NOCTL,
  fields='float bq[5][15];',
  helpers='''
static inline void hpSet(float* b, float freq, float q) {
  b[0] = freq; b[1] = q;
  const float K = tanf(3.14159265f * b[0]); const float norm = 1.0f / (1.0f + K / b[1] + K * K);
  b[2] = norm; b[3] = -2.0f * b[2]; b[4] = b[2]; b[5] = 2.0f * (K * K - 1.0f) * norm; b[6] = (1.0f - K / b[1] + K * K) * norm;
}
static inline float df1(float x, float* b, int o) {
  const float y = b[2] * x + b[3] * b[o] + b[4] * b[o + 1] - b[5] * b[o + 2] - b[6] * b[o + 3];
  b[o + 1] = b[o]; b[o] = x; b[o + 3] = b[o + 2]; b[o + 2] = y; return y;
}''',
  pre='''
    { static const float kQ[5] = {0.50623256f, 0.56116312f, 0.70710678f, 1.10134463f, 3.19622661f};
      for (int k = 0; k < 5; k++) hpSet(z.bq[k], 20.0f / s->rate, kQ[k]); }''',
  body=mixed('''
    for (int k = 0; k < 5; k++) { l = df1(l, z.bq[k], 7); r = df1(r, z.bq[k], 11); }''')),
]
