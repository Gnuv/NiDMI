MODULES = [
dict(upstream='Holt2', prefix='awholt', mesures='§426',
  doc='Holt2: a resonant lowpass made of Holt’s double exponential smoothing (level and trend, forecast one sample\n'
      ' * ahead), cascaded up to eight times — Poles fades the stages in one after another.',
  params=[('freq','Fréquence',0,1,1,0.01), ('reso','Résonance',0,1,0.5,0.01), ('poles','Pôles',0,1,1,0.01),
          ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float ps[2][8], pt[2][8];',
  pre='''
    float alpha = (freq * freq * freq * freq) + 0.00001f;
    if (alpha > 1.0f) alpha = 1.0f;
    const float rc = (reso * 0.15f) + 0.12f;
    const float beta = alpha * rc * rc;
    alpha += (1.0f - beta) * freq * freq * freq;
    if (alpha > 1.0f) alpha = 1.0f;
    float w[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    const float hw = poles * 8.0f;
    int full = (int)hw; if (full > 7) full = 7;
    for (int i = 0; i < full; i++) w[i] = 1.0f;
    w[full] = hw - (float)full;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = dry;
      for (int i = 0; i < 8; i++) {
        if (w[i] <= 0.0f) continue;
        const float trend = (beta * (v - z.ps[c][i])) + ((0.999f - beta) * z.pt[c][i]);
        const float forecast = z.ps[c][i] + z.pt[c][i];
        v = (alpha * v) + ((0.999f - alpha) * forecast);
        z.ps[c][i] = v; z.pt[c][i] = trend;
        v = (v * w[i]) + ((i == 0 ? dry : z.ps[c][i - 1]) * (1.0f - w[i]));
      }
      if (output < 1.0f) v *= output;
      io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
    }
    l = io[0]; r = io[1];'''),
dict(upstream='HipCrush', prefix='awhcr', mesures='§426',
  doc='HipCrush: three resonant bandpasses (high, mid, low) summed in place of the signal — each band split into two\n'
      ' * golden-ratio biquads with a bit crusher between them (negative Crush rounds, positive truncates).',
  params=[('hi_freq','Fréq aigus',0,1,0.5,0.01), ('high','Aigus',0,1,0,0.01), ('hi_crush','Crush aigus',0,1,0.5,0.01),
          ('mid_freq','Fréq médiums',0,1,0.5,0.01), ('mid','Médiums',0,1,0,0.01), ('mid_crush','Crush médiums',0,1,0.5,0.01),
          ('lo_freq','Fréq graves',0,1,0.5,0.01), ('low','Graves',0,1,0,0.01), ('lo_crush','Crush graves',0,1,0.5,0.01),
          ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Faithful to upstream: with its three levels at 0 (the defaults) it is silent until a band is raised.',
  fields='float st[3][2][4];',
  helpers='''
struct HcBand { float level, bit, a0, b1, b2, c0, d1, d2; };
static inline HcBand hcBand(float fq, float gn, float cr, float lo, float span, float minf, float rate) {
  HcBand b;
  const float f2 = fq * fq * fq;
  float f = ((f2 * span) + lo) / rate;
  if (f < minf) f = minf;
  b.bit = (cr * 2.0f) - 1.0f;
  const float ig = 1.0f - gn;
  b.level = (1.0f - (ig * ig)) * 1.618033988749895f;
  const float rs = (gn + 0.618033988749895f) * (gn + 0.618033988749895f);
  const float K = tanf(3.14159265f * f);
  float q = rs * 0.618033988749895f;
  float norm = 1.0f / (1.0f + K / q + K * K);
  b.a0 = K / q * norm; b.b1 = 2.0f * (K * K - 1.0f) * norm; b.b2 = (1.0f - K / q + K * K) * norm;
  q = rs * 1.618033988749895f;
  norm = 1.0f / (1.0f + K / q + K * K);
  b.c0 = K / q * norm; b.d1 = 2.0f * (K * K - 1.0f) * norm; b.d2 = (1.0f - K / q + K * K) * norm;
  return b;
}
static inline float hcRun(const HcBand& b, float* s, float x) {
  float o = x * fabsf(b.level);
  float t = (o * b.a0) + s[0];
  s[0] = s[1] - (t * b.b1);
  s[1] = (o * -b.a0) - (t * b.b2);
  o = t;
  if (b.bit != 0.0f) {
    const bool gate = b.bit < 0.0f;
    float e = (1.0f - fabsf(b.bit)) * 16.0f;
    if (e < 0.5f) e = 0.5f; if (e > 16.0f) e = 16.0f;
    const float bf = powf(2.0f, e);
    o = floorf((o * bf) + (gate ? 0.5f / bf : 0.0f)) / bf;
  }
  t = (o * b.c0) + s[2];
  s[2] = s[3] - (t * b.d1);
  s[3] = (o * -b.c0) - (t * b.d2);
  return t * b.level;
}''',
  pre='''
    const HcBand bd[3] = {
      hcBand(hi_freq, high, hi_crush, 1000.0f, 16000.0f, 0.0001f, s->rate),
      hcBand(mid_freq, mid, mid_crush, 300.0f, 7000.0f, 0.0001f, s->rate),
      hcBand(lo_freq, low, lo_crush, 20.0f, 3000.0f, 0.00001f, s->rate)};''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float p = 0.0f;
      for (int k = 0; k < 3; k++) p += hcRun(bd[k], z.st[k][c], io[c]);
      io[c] = (io[c] * (1.0f - dry_wet)) + (p * dry_wet);
    }
    l = io[0]; r = io[1];'''),
]
