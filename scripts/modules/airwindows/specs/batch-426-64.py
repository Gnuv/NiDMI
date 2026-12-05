import os, sys
_g = {}; exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-46.py')).read(), _g)

def _clip(name):
    return '''
static inline float %s(float v, float* d) {
  // a sine soft clip, then the clipped part's derivatives (velocity, acceleration, jerk, snap) shape the gain
  const float delta = v;
  if (v > 1.5707963f) v = 1.5707963f; if (v < -1.5707963f) v = -1.5707963f;
  v = sinf(v);
  d[0] = delta - v;
  d[1] = d[4] - d[0]; d[4] = d[0];
  d[2] = d[5] - d[1]; d[5] = d[1];
  d[3] = d[6] - d[2]; d[6] = d[2];
  const float e = d[7] - d[3]; d[7] = d[3];
  return v * (1.0f + (fabsf(d[2]) * 0.0618f) - (fabsf(d[3]) * 0.05982f) + (fabsf(e) * 0.0206f));
}
''' % name

pg = dict(_g['MODULES'][0])
pg.update(upstream='PunchyGuitar', prefix='awpgt',
  doc='PunchyGuitar: PointyGuitar’s amp — golden-ratio band splits weighted by Presence/High/Mid/Low/Sub over up\n'
      ' * to 16 driven poles — with a sine clip on each pole whose derivatives shape the attack; then the gate and\n'
      ' * the speaker filters.',
  params=[('drive','Drive',0,1,0.7,0.01), ('presence','Présence',0,1,0.1,0.01), ('high','Aigus',0,1,0.8,0.01),
          ('mid','Médiums',0,1,0.6,0.01), ('low','Graves',0,1,0.4,0.01), ('sub','Sub',0,1,0.1,0.01),
          ('h_speaker','HP aigu',0,1,0.8,0.01), ('l_speaker','HP grave',0,1,0.5,0.01),
          ('gate','Porte',0,1,0,0.01), ('output','Sortie',0,1,0.3,0.01)],
  notes='Heavy: up to 16 × 9 band splits and 16 sines per sample and side. Upstream keeps derivatives for 12 poles\n'
        ' * only and writes past them above Drive 0.58; here all 16 have theirs.',
  helpers=_clip('pgtClip'),
  fields=pg['fields'] + ' float bip[2][16][8];')
old = '''        float k = v * (fabsf(v) * 0.654f) * (fabsf(v) * 0.654f);
        if (k > 1.0f) k = 1.0f; if (k < -1.0f) k = -1.0f;
        v -= k;'''
assert pg['body'].count(old) == 1
pg['body'] = pg['body'].replace(old, '        v = pgtClip(v, z.bip[c][x]);')

MODULES = [
dict(upstream='PunchyDeluxe', prefix='awpdx', mesures='§426',
  doc='PunchyDeluxe: a saturation voiced in twelve golden-ratio bands — ten weights, Hell to Rarely, from the top\n'
      ' * down — repeated over 11 to 15 driven poles, each with a sine clip whose derivatives shape the attack; the\n'
      ' * weakest weight pads the result before a last clip.',
  params=[('hell','Hell',0,1,0.5,0.01), ('fizz','Fizz',0,1,0.5,0.01), ('pick','Pick',0,1,0.5,0.01),
          ('satan','Satan',0,1,0.5,0.01), ('danger','Danger',0,1,0.5,0.01), ('critical','Critical',0,1,0.5,0.01),
          ('h_meat','H Meat',0,1,0.5,0.01), ('l_meat','L Meat',0,1,0.5,0.01), ('swing','Swing',0,1,0.5,0.01),
          ('rarely','Rarely',0,1,0.5,0.01)],
  notes='Heavy: 11 to 15 poles of 12 band splits and a sine, per sample and side.',
  helpers=_clip('pdxClip'),
  fields='float angS[2][16][12], angA[2][16][12]; float bip[2][16][8]; float bop[2][8];',
  pre='''
    float g[12];
    const float in10[10] = {hell, fizz, pick, satan, danger, critical, h_meat, l_meat, swing, rarely};
    float drive = 1.0f, pad = 1.0f;
    for (int k = 0; k < 10; k++) {
      g[k + 1] = sqrtf(in10[k] * 2.0f);
      if (pad > g[k + 1]) pad = g[k + 1];
      if (drive < g[k + 1]) drive = g[k + 1];
    }
    g[0] = (1.0f + g[1]) * 0.5f; if (g[0] > g[1]) g[0] = g[1];
    g[11] = 1.0f;
    pad = sqrtf(pad);
    int poles = (int)(drive * 11.0f); if (poles > 16) poles = 16;
    const float tune = 0.618f + (overallscale * 0.0055f);
    const float fr0 = (0.92f / overallscale) + (overallscale * 0.01f);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      for (int x = 0; x < poles; x++) {
        float fr = fr0;
        float band = v; v = 0.0f;
        float* S = z.angS[c][x]; float* A = z.angA[c][x];
        for (int y = 0; y < 12; y++) {
          A[y] = (A[y] * (1.0f - fr)) + ((band - S[y]) * fr);
          const float q = (S[y] + (A[y] * fr)) * (1.0f - fr);
          const float temp = band;
          band = q + (band * fr);
          S[y] = q + (band * fr);
          v += (temp - band) * g[y];
          fr *= tune;
        }
        v += band;
        v *= drive;
        v = pdxClip(v, z.bip[c][x]);
      }
      if (pad < 1.0f) v *= pad;
      io[c] = pdxClip(v, z.bop[c]);
    }
    l = io[0]; r = io[1];'''),
pg,
]
