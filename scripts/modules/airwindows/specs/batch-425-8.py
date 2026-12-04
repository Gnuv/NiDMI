SLEWP = [('slew','Slew',0,1,0,0.01)]
THRESH = '''
    float thr[10]; { float src = powf(1.0f - slew, 4.0f) / overallscale; for (int k = 9; k >= 0; k--) { thr[k] = src; src *= 1.618033988749894848204586f; } }'''
DUB = '''
static inline float dbLog(float d) {
  if (d > 1.0f) d = 1.0f; if (d < -1.0f) d = -1.0f;
  if (d > 0.0f) return logf(1.0f + 255.0f * d) / 2.40823996531f;
  if (d < 0.0f) return -logf(1.0f - 255.0f * d) / 2.40823996531f;
  return 0.0f;
}'''
MODULES = [
dict(upstream='GoldenSlew', prefix='awgsl', mesures='§425',
  doc='ten slew clippers in series, their thresholds a golden ratio apart — a slew limit that bends\n * rather than breaks.',
  params=SLEWP, fields='float prev[2][10];', pre=THRESH,
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) for (int k = 0; k < 10; k++) {
      float& p = z.prev[c][k];
      if ((x[c] - p) > thr[k]) x[c] = p + thr[k];
      if (-(x[c] - p) > thr[k]) x[c] = p - thr[k];
      p = x[c];
    }
    l = x[0]; r = x[1];'''),
dict(upstream='PlatinumSlew', prefix='awpsl', mesures='§425',
  doc='GoldenSlew’s ten slew clippers, each looking one more sample back and landing short of its\n * limit — smoother still.',
  params=SLEWP, fields='float prev[2][10], inv[2][10];', pre=THRESH,
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) for (int k = 0; k < 10; k++) {
      float& p = z.prev[c][k]; float& q = z.inv[c][k];
      if (((x[c] - p) - ((p - q) * 0.618033988749894848204586f)) > thr[k]) x[c] = (p - ((p - q) * 0.156f)) + (thr[k] * 0.844f);
      if (-((x[c] - p) - ((p - q) * 0.618033988749894848204586f)) > thr[k]) x[c] = (p - ((p - q) * 0.2f)) - (thr[k] * 0.8f);
      q = p * 0.844f;
      p = x[c];
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Dubly', prefix='awdub', mesures='§425',
  doc='the tape noise reduction as a color: the highs boosted through a µ-law curve before a sine\n * saturation, cut the same way after.',
  params=[('dubly','Dubly',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers=DUB, fields='float iA[2], iB[2];',
  pre='''
    const float a3 = dubly * dubly * dubly;
    const float dublyAmount = a3 * 0.16f, outlyAmount = a3 * 0.160618f, gain = outlyAmount + 1.0f;
    const float iirAmount = 0.4275f / overallscale;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      z.iA[c] = (z.iA[c] * (1.0f - iirAmount)) + (x[c] * iirAmount);
      x[c] += dbLog(x[c] - z.iA[c]) * dublyAmount;
      x[c] = sinf(x[c] * gain) / gain;
      z.iB[c] = (z.iB[c] * (1.0f - iirAmount)) + (x[c] * iirAmount);
      x[c] -= dbLog(x[c] - z.iB[c]) * outlyAmount;
      if (dry_wet != 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Kalman', prefix='awkal', mesures='§425',
  doc='a lowpass from a Kalman-like predictor: what the slope and its change foresee, trusted as far\n * as it was right — inverted, a highpass.',
  params=[('kalman','Kalman',0,1,0.5,0.01), ('inv_wet','Inv/Mélange',-1,1,1,0.01)],
  notes='Its last knob says −1 to 1 directly (upstream: 0-1, ×2 − 1).',
  fields='float k[2][11];',
  helpers='''
// Kalman: kal[] as upstream: 0-2 prevSamp/prevSlew/accSlew 1, 3-5 the same 2, 6-8 the same 3, 9 gain, 10 out.
static inline float kalStep(float x, float* k, float kalman) {
  const float dryKal = x * (1.0f - kalman) * 0.777f;
  x = dryKal * (1.0f - kalman);
  k[7] += k[6] - k[3]; k[7] *= 0.5f;
  k[4] += k[3] - k[0]; k[4] *= 0.5f;
  k[1] += k[0] - x; k[1] *= 0.5f;
  k[5] += k[7] - k[4]; k[5] *= 0.5f;
  k[2] += k[4] - k[1]; k[2] *= 0.5f;
  k[8] += k[5] - k[2]; k[8] *= 0.5f;
  k[10] += k[0] + k[4] + k[8]; k[10] *= 0.5f;
  k[9] += fabsf(dryKal - k[10]) * kalman * 8.0f; k[9] *= 0.5f;
  if (k[9] > kalman * 0.5f) k[9] = kalman * 0.5f;
  k[10] += dryKal * (1.0f - (0.68f + (kalman * 0.157f)));
  k[6] = k[3]; k[3] = k[0];
  k[0] = (k[9] * k[10]) + ((1.0f - k[9]) * dryKal);
  if (k[0] > 1.0f) k[0] = 1.0f; if (k[0] < -1.0f) k[0] = -1.0f;
  return k[10];
}''',
  pre='''
    const float kk = 1.0f - kalman * kalman;
    float dry = 1.0f - inv_wet; if (dry > 1.0f) dry = 1.0f;''',
  body='''
    l = l * dry + kalStep(l, z.k[0], kk) * inv_wet * 0.777f;
    r = r * dry + kalStep(r, z.k[1], kk) * inv_wet * 0.777f;'''),
]
