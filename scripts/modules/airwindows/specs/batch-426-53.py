MODULES = [
dict(upstream='MultiBandDistortion', prefix='awmbd', mesures='§426',
  doc='MultiBandDistortion: a two-band distortion — a one-pole crossover, each band gained and sine-clipped above its\n'
      ' * own threshold (Hard: softer to harder), the bands and the dry mixed by their matrix levels; run twice, on\n'
      ' * the sample and on a halfway sample, the difference smoothed by an Atari-style anti-alias (ATA).',
  params=[('freq','Fréquence',0,1,0.5,0.01), ('h_gain','Gain aigus',0,1,0,0.01), ('l_gain','Gain graves',0,1,0,0.01),
          ('h_hard','Dureté aigus',0,1,0,0.01), ('l_hard','Dureté graves',0,1,0,0.01),
          ('h_mix','Matrice aigus',0,1,1,0.01), ('l_mix','Matrice graves',0,1,1,0.01),
          ('stable','Stable',0,1,1,0.01), ('output','Sortie',0,1,0.75,0.01)],
  helpers='''
static inline float mbdClip(float t, float th, float hard) {
  if (fabsf(t) > th) {
    float b = (fabsf(t) - th) * hard;
    if (b > 1.5707963267949f) b = 1.5707963267949f;
    b = sinf(b) / hard;
    t = t > 0.0f ? b + th : -(b + th);
  }
  return t;
}
static inline float mbdAta(float* A, float* B, bool flip, float c, float decay) {
  if (flip) { *A *= decay; *B *= decay; *A += c; *B -= c; c = *A; }
  else { *B *= decay; *A *= decay; *B += c; *A -= c; c = *B; }
  return c * decay;
}''',
  fields='float l1[2], l2[2], l3[2]; float iA[2], iB[2]; float aA[2], aB[2]; bool flip;',
  pre='''
    const float iirAmount = (freq * freq * freq) / overallscale;
    const float gainH = powf(10.0f, (h_gain * 48.0f) / 20.0f), gainL = powf(10.0f, (l_gain * 48.0f) / 20.0f);
    const float thH = h_hard, thL = l_hard;
    const float hardH = thH < 1.0f ? 1.0f / (1.0f - thH) : 1.0e21f;
    const float hardL = thL < 1.0f ? 1.0f / (1.0f - thL) : 1.0e21f;
    float oH = h_mix, oL = l_mix, oD = stable * 0.597f;
    const float trim = oH + oL + oD;
    oH *= trim; oL *= trim; oD *= trim;
    const float og = powf(10.0f, ((output - 1.0f) * 48.0f) / 20.0f);
    const float tweak = 0.0414213562373095f, decay = 0.915965594177219f;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float v = io[c];
      const float half = (v + z.l1[c] + ((-z.l2[c] + z.l3[c]) * tweak)) / 2.0f;
      z.l3[c] = z.l2[c]; z.l2[c] = z.l1[c]; z.l1[c] = v;
      z.iA[c] = (z.iA[c] * (1.0f - iirAmount)) + (half * iirAmount);
      const float hw = (mbdClip(z.iA[c] * gainL, thL, hardL) * oL) + (mbdClip((half - z.iA[c]) * gainH, thH, hardH) * oH);
      z.iB[c] = (z.iB[c] * (1.0f - iirAmount)) + (v * iirAmount);
      const float w = (mbdClip(z.iB[c] * gainL, thL, hardL) * oL) + (mbdClip((v - z.iB[c]) * gainH, thH, hardH) * oH);
      const float hd = mbdAta(&z.aA[c], &z.aB[c], z.flip, hw - half, decay);
      const float dd = mbdAta(&z.aA[c], &z.aB[c], z.flip, w - v, decay);
      io[c] = ((v * oD) + dd + hd) * og;
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
]
