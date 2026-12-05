MODULES = [
dict(upstream='PitchDelay', prefix='awpdl', mesures='§426',
  doc='PitchDelay: a tape-style delay whose head speed is the delay time (1 to 21 samples per step, filled in\n'
      ' * between), read by two crossfading taps swept by a vibrato that bends the pitch, resonant bandpasses in the\n'
      ' * regeneration and at the output, sine-saturated feedback; run at 44.1 kHz and interpolated back up. Dry and\n'
      ' * wet both full at 0.5.',
  params=[('time','Temps',0,1,1,0.01), ('regen','Régén.',0,1,0,0.01), ('freq','Fréquence',0,1,0.5,0.01),
          ('reso','Résonance',0,1,0,0.01), ('pitch','Hauteur',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='About 706 KB of delay line (two seconds at 44.1 kHz per side).',
  helpers='''
struct PdBp { float a0, b1, b2; };
static inline PdBp pdBp(float f, float q) {
  PdBp c; const float K = tanf(3.14159265f * f);
  const float norm = 1.0f / (1.0f + K / q + K * K);
  c.a0 = K / q * norm; c.b1 = 2.0f * (K * K - 1.0f) * norm; c.b2 = (1.0f - K / q + K * K) * norm;
  return c;
}
static inline float pdRun(const PdBp& c, float* s, float x) {
  const float t = (x * c.a0) + s[0];
  s[0] = -(t * c.b1) + s[1];
  s[1] = (x * -c.a0) - (t * c.b2);
  return t;
}''',
  fields='float d[2][88211]; float prev[2], regenS[2], dly[2], sweep[2]; float rf[2][2], of[2][2]; float ref[2][9]; int cycle;',
  pre='''
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    const float t2 = time * time;
    const float baseSpeed = (t2 * t2 * 20.0f) + 1.0f;
    const float ff = (freq * freq * freq * 0.4f) + 0.0001f;
    const float rq = (reso * reso) + 0.01f;
    const PdBp RF = pdBp(ff, rq), OF = pdBp(ff, rq * 1.6180339887498948f);
    const float vibSpeed = (pitch - 0.5f) * 61.8f;
    const float vibDepth = (fabsf(vibSpeed) * 20.0f * baseSpeed) + 1.0f;
    float wet = dry_wet * 2.0f, dry = 2.0f - wet;
    if (wet > 1.0f) wet = 1.0f; if (dry > 1.0f) dry = 1.0f;
    float feedback[2];
    for (int c = 0; c < 2; c++) feedback[c] = regen * (3.0f - fabsf(z.regenS[c] * 2.0f));''',
  body='''
    float io[2] = {l, r};
    z.cycle++;
    if (z.cycle == cycleEnd) {
      for (int c = 0; c < 2; c++) {
        float* d = z.d[c];
        int pos = (int)floorf(z.dly[c]);
        const float ns = pdRun(RF, z.rf[c], io[c] + (z.regenS[c] * feedback[c]));
        z.dly[c] -= baseSpeed; if (z.dly[c] < 0.0f) z.dly[c] += 88200.0f;
        const float inc = (ns - z.prev[c]) / baseSpeed;
        d[pos] = z.prev[c];
        const int target = (int)floorf(z.dly[c]);
        int guard = 0;
        while (pos != target && guard++ < 64) {
          d[pos] = z.prev[c];
          z.prev[c] += inc;
          pos--; if (pos < 0) pos += 88200;
        }
        z.prev[c] = ns;
        z.sweep[c] += 0.0001f * vibSpeed;
        if (z.sweep[c] < 0.0f) z.sweep[c] += 6.283185307179586f;
        if (z.sweep[c] > 6.283185307179586f) z.sweep[c] -= 6.283185307179586f;
        float so = z.sweep[c] + 3.14159265f; if (so > 6.283185307179586f) so -= 6.283185307179586f;
        float ta = z.dly[c] - (z.sweep[c] * vibDepth); if (ta < 0.0f) ta += 88200.0f;
        float tb = z.dly[c] - (so * vibDepth); if (tb < 0.0f) tb += 88200.0f;
        const float aa = (sinf(z.sweep[c] + 4.71238898f) + 1.0f) * 0.25f;
        const float ab = (sinf(so + 4.71238898f) + 1.0f) * 0.25f;
        int ia = (int)floorf(ta), ib = (int)floorf(tb);
        if (ia > 88200) ia = 88200; if (ib > 88200) ib = 88200;
        float v = (d[ia] * aa) + (d[ib] * ab);
        z.regenS[c] = sinf(v);
        v = pdRun(OF, z.of[c], v);
        float* f = z.ref[c];
        if (cycleEnd == 4) { f[0] = f[4]; f[2] = (f[0] + v) / 2.0f; f[1] = (f[0] + f[2]) / 2.0f; f[3] = (f[2] + v) / 2.0f; f[4] = v; }
        if (cycleEnd == 3) { f[0] = f[3]; f[2] = (f[0] + f[0] + v) / 3.0f; f[1] = (f[0] + v + v) / 3.0f; f[3] = v; }
        if (cycleEnd == 2) { f[0] = f[2]; f[1] = (f[0] + v) / 2.0f; f[2] = v; }
        if (cycleEnd == 1) f[0] = v;
      }
      z.cycle = 0;
    }
    for (int c = 0; c < 2; c++) {
      float* f = z.ref[c];
      float v = f[z.cycle];
      if (cycleEnd >= 4) { f[8] = v; v = (v + f[7]) * 0.5f; f[7] = f[8]; }
      if (cycleEnd >= 3) { f[8] = v; v = (v + f[6]) * 0.5f; f[6] = f[8]; }
      if (cycleEnd >= 2) { f[8] = v; v = (v + f[5]) * 0.5f; f[5] = f[8]; }
      io[c] = (v * wet) + (io[c] * dry);
    }
    l = io[0]; r = io[1];'''),
]
