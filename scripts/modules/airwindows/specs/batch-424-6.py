def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
WET = ('dry_wet','Mélange',0,1,1,0.01)
TAPS = '''
static inline void tapWeights(float* f, int n, float gain, float div) {
  for (int k = 0; k < n; k++) { if (gain > 1.0f) { f[k] = 1.0f; gain -= 1.0f; } else { f[k] = gain; gain = 0.0f; } }
  if (div < 1.0f) div = 1.0f;
  for (int k = 0; k < n; k++) f[k] /= div;
}'''
MODULES = [
dict(upstream='Aura', prefix='awaur', mesures='§424',
  doc='a « velocity » filter: the change of slope is averaged over up to twenty taps and fed back\n * through a momentum — a voicing that softens and rounds the highs.',
  params=[('voicing','Couleur',0,1,0.5,0.01), WET],
  helpers=TAPS,
  fields='float b[2][20], last[2], prevVel[2];',
  pre='''
    const float w3 = dry_wet * dry_wet * dry_wet * 0.187859642462067f;
    const float scale = voicing * 10.0f;
    float gain = scale + w3; if (gain < 1.0f) gain = 1.0f;
    const float trim = voicing * (1.0f - w3);
    float f[20]; tapWeights(f, 20, gain, scale);''',
  body=mixed('''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* q = z.b[c];
      float vel = z.last[c] - x[c];
      const float corr = z.prevVel[c] - vel;
      for (int k = 19; k > 0; k--) q[k] = q[k - 1];
      q[0] = corr;
      float acc = 0.0f;
      for (int k = 0; k < 20; k++) acc += q[k] * f[k];
      vel = z.prevVel[c] + acc;
      x[c] = z.last[c] + vel;
      z.last[c] = x[c];
      z.prevVel[c] = -vel * trim * trim;
    }
    l = x[0]; r = x[1];''')),
dict(upstream='UnBox', prefix='awunb', mesures='§424',
  doc='takes the « box » out of a saturated sound: the saturation is computed on averaged highs, and\n * only its low-mid difference is put back — the warmth without the fizz.',
  params=[('input','Entrée',0,2,1,0.01),('unbox','UnBox',0,1,0,0.01),('output','Sortie',0,2,1,0.01)],
  notes='Its gains say their gain directly, 0 to 2 (upstream: 0-1, ×2).',
  helpers=TAPS,
  fields='float a[2][5], b[2][5], c[2][10], iirA[2], iirB[2];',
  pre='''
    float ub = unbox + 1.0f; ub *= ub;
    const float iirAmount = ub * 0.00052f / overallscale;
    float e[5], f[10];
    tapWeights(e, 5, ub, ub);
    tapWeights(f, 10, ub * 2.0f, ub * 2.0f);''',
  body='''
    float x[2] = {l, r};
    for (int ch = 0; ch < 2; ch++) {
      float v = x[ch] * input;
      const float dry = v;
      float* qa = z.a[ch];
      for (int k = 4; k > 0; k--) qa[k] = qa[k - 1];
      qa[0] = v; v = 0.0f; for (int k = 0; k < 5; k++) v += qa[k] * e[k];
      float* qb = z.b[ch];
      for (int k = 4; k > 0; k--) qb[k] = qb[k - 1];
      qb[0] = v; v = 0.0f; for (int k = 0; k < 5; k++) v += qb[k] * e[k];
      v *= ub;
      v = v > 1.2533141373155f ? 1.2533141373155f : (v < -1.2533141373155f ? -1.2533141373155f : v);
      const float av = fabsf(v);
      v = sinf(v * av) / (av == 0.0f ? 1.0f : av);
      v /= ub;
      float acc = dry - v;
      float* qc = z.c[ch];
      for (int k = 9; k > 0; k--) qc[k] = qc[k - 1];
      qc[0] = acc; acc = 0.0f; for (int k = 0; k < 10; k++) acc += qc[k] * f[k];
      z.iirA[ch] = z.iirA[ch] * (1.0f - iirAmount) + acc * iirAmount; acc -= z.iirA[ch];
      z.iirB[ch] = z.iirB[ch] * (1.0f - iirAmount) + acc * iirAmount; acc -= z.iirB[ch];
      x[ch] = (dry - acc) * output;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Wolfbot', prefix='awwol', mesures='§424',
  doc='a fixed bandpass made of two Kalman filters — one taking the lows out, one keeping them — a\n * guitar cabinet’s band, soft-clipped by a sine.',
  params=[WET],
  notes='Upstream has no control: « Mélange » is added (a module needs one).',
  fields='float hp[2][11], lp[2][11];',
  helpers='''
// k: prevSamp1, prevSlew1, accSlew1, prevSamp2, prevSlew2, accSlew2, prevSamp3, prevSlew3, accSlew3, gain, out
static inline float kalman(float* k, float x, float kal) {
  const float dryKal = x * (1.0f - kal) * 0.777f;
  x = dryKal * (1.0f - kal);
  k[7] += k[6] - k[3]; k[7] *= 0.5f;
  k[4] += k[3] - k[0]; k[4] *= 0.5f;
  k[1] += k[0] - x;    k[1] *= 0.5f;
  k[5] += k[7] - k[4]; k[5] *= 0.5f;
  k[2] += k[4] - k[1]; k[2] *= 0.5f;
  k[8] += k[5] - k[2]; k[8] *= 0.5f;
  k[10] += k[0] + k[4] + k[8]; k[10] *= 0.5f;
  k[9] += fabsf(dryKal - k[10]) * kal * 8.0f; k[9] *= 0.5f;
  if (k[9] > kal * 0.5f) k[9] = kal * 0.5f;
  k[10] += dryKal * (1.0f - (0.68f + kal * 0.157f));
  k[6] = k[3]; k[3] = k[0];
  k[0] = k[9] * k[10] + (1.0f - k[9]) * dryKal;
  if (k[0] > 1.0f) k[0] = 1.0f; if (k[0] < -1.0f) k[0] = -1.0f;
  return k[10];
}''',
  pre='''
    const float kalHP = 1.0f - 0.004225f / overallscale, kalLP = 1.0f - 0.954529f / overallscale;''',
  body=mixed('''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = x[c] + kalman(z.hp[c], x[c], kalHP) * -0.777f;
      x[c] = sinf(kalman(z.lp[c], v, kalLP) * 0.7943f) * 1.2589f;
    }
    l = x[0]; r = x[1];''')),
]
