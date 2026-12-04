MODULES = [
dict(upstream='AngleEQ', prefix='awaeq', mesures='§426',
  doc='a three-band EQ of "angle" filters: chains of up to 35 one-pole stages tracking position and angle,\n * the treble, the mids and the lows split by them and set apart, with Inv/Wet.',
  params=[('high','Aigus',0,1,0.5,0.01), ('mid','Médiums',0,1,0.4,0.01), ('low','Graves',0,1,0.5,0.01),
          ('hi_freq','Fréq. aigus',0,1,0.8,0.01), ('mhi_freq','Fréq. méd. haut',0,1,0.8,0.01),
          ('mlo_freq','Fréq. méd. bas',0,1,0.2,0.01), ('lo_freq','Fréq. graves',0,1,0.2,0.01), ('inv_wet','Inv/Mélange',0,1,1,0.01)],
  notes='Heavy: up to 4 × 35 stages per sample and side.',
  fields='float hp[2][37], ha[2][37], mhp[2][37], mha[2][37], mlp[2][37], mla[2][37], lp[2][37], la[2][37];',
  helpers='''
static inline float angle(float x, float f, float* pos, float* ang, int n, float* sub, float k = 1.0f) {
  for (int c = 0; c < n; c++) {
    ang[c] = (ang[c] * (1.0f - f)) + ((x - pos[c]) * f);
    x = ((pos[c] + (ang[c] * f)) * (1.0f - f)) + (x * f);
    pos[c] = ((pos[c] + (ang[c] * f)) * (1.0f - f)) + (x * f);
    if (sub) *sub -= x * k;
  }
  return x;
}''',
  pre='''
    const float highVol = powf(high * 2.0f, 2.0f), midVol = powf(mid * 2.0f, 2.0f), lowVol = powf(low * 2.0f, 2.0f);
    const float hF = powf(hi_freq, overallscale), mhF = powf(mhi_freq, overallscale);
    const float mlF = powf(mlo_freq, overallscale + 3.0f), lF = powf(lo_freq, overallscale + 3.0f);
    float dry = 2.0f - (inv_wet * 2.0f); if (dry > 1.0f) dry = 1.0f;
    const float wet = (inv_wet * 2.0f) - 1.0f;
    const int nH = (int)ceilf(3.0f + hF * 32.0f), nMH = (int)ceilf(3.0f + mhF * 32.0f);
    const int nML = (int)ceilf(3.0f + mlF * 32.0f), nL = (int)ceilf(3.0f + lF * 32.0f);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c];
      float hs = d, ms = d;
      angle(d, hF, z.hp[c], z.ha[c], nH, &hs, 1.0f / (3.0f + hF * 32.0f));
      const float lo = angle(d, mlF, z.mhp[c], z.mha[c], nML, &ms, 1.0f / (3.0f + mlF * 32.0f));
      ms = angle(ms, mhF, z.mlp[c], z.mla[c], nMH, nullptr);
      const float ls = angle(lo, lF, z.lp[c], z.la[c], nL, nullptr);
      io[c] = (d * dry) + (((hs * highVol) + (ms * midVol) + (ls * lowVol)) * wet);
    }
    l = io[0]; r = io[1];'''),
dict(upstream='PearEQ', prefix='awpeq', mesures='§426',
  doc='a six-band EQ of "pear" filters: five slew-tracking lowpasses split the sound into bands, nine times\n * over, each band at its level.',
  params=[('high','Aigus',0,1,0.5,0.01), ('hmid','Méd. aigus',0,1,0.5,0.01), ('mid','Médiums',0,1,0.5,0.01),
          ('lmid','Méd. graves',0,1,0.5,0.01), ('bass','Basses',0,1,0.5,0.01), ('sub','Sub',0,1,0.5,0.01)],
  fields='float st[2][5][18];',
  pre='''
    const float top = sqrtf(high + 0.5f);
    const float lev[5] = {sqrtf(hmid + 0.5f), sqrtf(mid + 0.5f), sqrtf(lmid + 0.5f), sqrtf(bass + 0.5f), sqrtf(sub + 0.5f)};
    const float ff = sqrtf(overallscale) + (overallscale * 0.5f);
    const float fr[5] = {powf(0.564f, ff + 0.85f), powf(0.564f, ff + 1.9f), powf(0.564f, ff + 4.1f), powf(0.564f, ff + 6.2f), powf(0.564f, ff + 7.7f)};''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float x = io[c];
      for (int k = 0; k < 9; k++) {
        float fig[5];
        for (int b = 0; b < 5; b++) {
          float* s = &z.st[c][b][2 * k];
          const float in = b ? fig[b - 1] : x;
          const float slew = ((in - s[0]) + s[1]) * fr[b] * 0.5f;
          s[0] = fig[b] = (fr[b] * in) + ((1.0f - fr[b]) * (s[0] + s[1]));
          s[1] = slew;
          if (b) fig[b - 1] -= fig[b]; else x -= fig[0];
        }
        x *= top;
        for (int b = 0; b < 5; b++) x += fig[b] * lev[b];
      }
      io[c] = x;
    }
    l = io[0]; r = io[1];'''),
]
