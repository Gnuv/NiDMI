MODULES = [
dict(upstream='FromTape', prefix='awftp', mesures='§426',
  doc='FromTape: the playback side of a tape — a 26-pole sub-sonic correction (« Poids » how low), a mid roller of three\n'
      ' * one-poles taking turns with a random cross-blend (« Douceur »), the highs it leaves bent by a cosine curve and\n'
      ' * taken back out.',
  params=[('louder','Plus fort',0,1,0.5,0.01), ('softer','Douceur',0,1,0.5,0.01), ('weight','Poids',0,1,0.5,0.01),
          ('output','Sortie',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its random blend is a xorshift (upstream: the dither state).',
  fields='float hp[2][26]; float roll[2][3]; int flip; uint32_t seed;',
  pre='''
    const float inputgain = louder * 2.0f;
    const float roll = (1.0f - softer) / overallscale;
    const float iirAmount = (0.004f * (1.0f - weight)) / overallscale, alt = 1.0f - iirAmount;
    const float outputgain = output * 2.0f;
    if (!z.seed) z.seed = 0x9E3779B9u;''',
  body='''
    z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
    float randy = ((float)z.seed / 4294967295.0f) * softer;
    const float inv = 1.0f - randy; randy /= 2.0f;
    if (z.flip < 1 || z.flip > 3) z.flip = 1;
    const int k = z.flip - 1;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = io[c] * inputgain;
      float t = v, sub = 0.0f;
      for (int i = 0; i < 26; i++) { z.hp[c][i] = (z.hp[c][i] * alt) + (t * iirAmount); t -= z.hp[c][i]; sub += z.hp[c][i]; }
      v -= sub;
      float* m = z.roll[c];
      m[k] = (m[k] * (1.0f - roll)) + (v * roll);
      float b = inv * m[k];
      for (int i = 0; i < 3; i++) if (i != k) b += randy * m[i];
      m[k] = b;
      const float hi = v - m[k];
      float br = fabsf(hi) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
      br = 1.0f - cosf(br);
      if (hi > 0.0f) v -= br; else if (hi < 0.0f) v += br;
      v *= outputgain;
      io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
    }
    z.flip++;
    l = io[0]; r = io[1];'''),
dict(upstream='SubsOnly', prefix='awsub', mesures='§426',
  doc='SubsOnly: only the subs — 26 one-pole lowpasses at a fixed corner, a gain that decays from 1.42 towards 1 between\n'
      ' * them and a hard clamp after each, to hear what lives below the bass. No control upstream: a Mélange added.',
  params=[('dry_wet','Mélange',0,1,1,0.01)],
  fields='float lp[2][26];',
  pre='''
    const float iirAmount = (2250.0f / 44100.0f) / overallscale, alt = 1.0f - iirAmount;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float g = 1.42f, v = io[c];
      v *= g; g = ((g - 1.0f) * 0.75f) + 1.0f;
      for (int i = 0; i < 26; i++) {
        z.lp[c][i] = (z.lp[c][i] * alt) + (v * iirAmount); v = z.lp[c][i];
        if (i < 25) { v *= g; g = ((g - 1.0f) * 0.75f) + 1.0f; }
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
      }
      io[c] = (v * dry_wet) + (io[c] * (1.0f - dry_wet));
    }
    l = io[0]; r = io[1];'''),
]
