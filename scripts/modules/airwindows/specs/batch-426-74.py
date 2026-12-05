_SIZES = [8111, 7511, 7311, 6911, 6311, 6111, 5511, 4911, 4511, 4311, 3911, 3311]
_OFF = [sum(_SIZES[:k]) for k in range(12)]
_TOT = sum(_SIZES)
_HELP = '''
static inline float infAp(float* a, int& c, int d, float v) {   // a halving allpass on a delay line
  int t = c + 1; if (t < 0 || t > d) t = 0;
  v -= a[t] * 0.5f;
  a[c] = v;
  v *= 0.5f;
  c++; if (c < 0 || c > d) c = 0;
  return v + a[c];
}
static inline float infTap(const float* a, int c, int d) { return a[c - ((c > d) ? d + 1 : 0)]; }
static inline float infRun(const float* q, float* s, float v) {   // transposed direct form 2, q = b0 b1 b2 a1 a2
  const float o = (v * q[0]) + s[0];
  s[0] = (v * q[1]) - (o * q[3]) + s[1];
  s[1] = (v * q[2]) - (o * q[4]);
  return o;
}
static inline void infLow(float* q, float f, float res) {
  const float K = tanf(3.14159265f * f);
  const float norm = 1.0f / (1.0f + K / res + K * K);
  q[0] = K * K * norm; q[1] = 2.0f * q[0]; q[2] = q[0];
  q[3] = 2.0f * (K * K - 1.0f) * norm; q[4] = (1.0f - K / res + K * K) * norm;
}
'''
MODULES = [
dict(upstream='Infinity', prefix='awinf', mesures='§426',
  doc='Infinity: a reverb that never dies — four halving allpasses into eight delay lines in two Householder groups,\n'
      ' * the feedback pulled back only when it grows loud; lowpassed before and after, an arcsine between.',
  params=[('filter','Filtre',0,1,1,0.01), ('damping','Amorti',0,1,0,0.01), ('size','Taille',0,1,0.5,0.01),
          ('dry_wet','Mélange',0,1,1,0.01)],
  notes='About %d KB of delay lines. Delay lengths are in samples, as upstream (longer rooms at lower rates).' % (_TOT * 8 // 1024),
  helpers=_HELP,
  fields='float a[2][%d]; float fb[2][8]; float sA[2][2], sB[2][2], sC[2][2]; int cnt[12];' % _TOT,
  pre='''
    static const int OF[12] = {%s};
    static const int PR[12] = {79, 73, 71, 67, 61, 59, 53, 47, 43, 41, 37, 31};
    float f = ((filter * filter * 9900.0f) + 100.0f) / s->rate; if (f > 0.49f) f = 0.49f;
    float qA[5], qB[5], qC[5];
    infLow(qA, f, 0.618033988749894848f);
    infLow(qB, f, (filter * 0.5f) + 0.118033988749894848f);
    infLow(qC, f, 0.5f);
    const float damp = damping * damping * 0.5f;
    const float sz = (size * size * 90.0f) + 10.0f;
    int dl[12]; for (int k = 0; k < 12; k++) dl[k] = (int)(PR[k] * sz);''' % ','.join(map(str, _OFF)),
  body='''
    float io[2] = {l, r};
    int cn[12];
    float o[2];
    for (int c = 0; c < 2; c++) {
      for (int k = 0; k < 12; k++) cn[k] = z.cnt[k];
      float* A = z.a[c];
      const float dry = io[c];
      float v = infRun(qA, z.sA[c], dry) * dry_wet * 0.5f;
      float ap[4];
      for (int k = 0; k < 4; k++) ap[k] = infAp(A + OF[8 + k], cn[8 + k], dl[8 + k], v);
      static const int SRC[8] = {3, 2, 1, 0, 0, 1, 2, 3};
      for (int k = 0; k < 8; k++) { A[OF[k] + cn[k]] = ap[SRC[k]] + z.fb[c][k]; cn[k]++; if (cn[k] < 0 || cn[k] > dl[k]) cn[k] = 0; }
      float in8[8];
      for (int k = 0; k < 8; k++) in8[k] = infTap(A + OF[k], cn[k], dl[k]);
      for (int k = 0; k < 8; k += 4) {
        int n = cn[k] + 1; n -= (n > dl[k]) ? dl[k] + 1 : 0;
        in8[k] = (in8[k] * (1.0f - damp)) + (A[OF[k] + n] * damp);
      }
      float dbA = 0.5f, dbE = 0.5f, dbDry = 0.5f;
      if (fabsf(in8[0]) > 0.4f) dbA -= (fabsf(in8[0]) - 0.4f) * 0.2f;
      if (fabsf(in8[4]) > 0.4f) dbE -= (fabsf(in8[4]) - 0.4f) * 0.2f;
      if (fabsf(dry) > 0.4f) dbDry -= (fabsf(dry) - 0.4f) * 0.2f;
      if (dbA < 0.0f) dbA = 0.0f; if (dbE < 0.0f) dbE = 0.0f; if (dbDry < 0.0f) dbDry = 0.0f;   // upstream turns negative past 2.9
      for (int g = 0; g < 8; g += 4) {
        const float sum = in8[g] + in8[g + 1] + in8[g + 2] + in8[g + 3];
        for (int j = 0; j < 4; j++) z.fb[c][g + j] = (in8[g + j] * 2.0f - sum) * (j == 0 ? (g == 0 ? dbA : dbE) : dbDry);
      }
      v = (in8[0] + in8[1] + in8[2] + in8[3] + in8[4] + in8[5] + in8[6] + in8[7]) / 8.0f;
      v = infRun(qB, z.sB[c], v);
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      v = asinf(v);
      v = infRun(qC, z.sC[c], v);
      o[c] = dry_wet != 1.0f ? (v * dry_wet) + (dry * (1.0f - dry_wet)) : v;
    }
    for (int k = 0; k < 12; k++) z.cnt[k] = cn[k];
    l = o[0]; r = o[1];'''),
]
