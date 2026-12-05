MODULES = [
dict(upstream='Dynamics', prefix='awdyn', mesures='§426',
  doc='Dynamics: ButterComp\'s bipolar interleaved compressor (« Compression » up to 35×, « Vitesse ») and a gate that\n'
      ' * closes along a cosine curve, its hold set by the spacing of zero crossings.',
  params=[('comp','Compression',0,1,0,0.01), ('speed','Vitesse',0,1,0.5,0.01), ('gate','Porte',0,1,0,0.01),
          ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float ctl[2][2][2]; float tp[2], tn[2]; float zc[2], roller[2], gt[2]; bool wasNeg[2], flip, init;',
  pre='''
    const float inputgain = (comp * comp * comp * comp * comp * 35.0f) + 1.0f;
    float divisor = ((speed * speed * speed * speed) * 0.01f) + 0.0005f;
    divisor /= overallscale;
    const float remainder = divisor; divisor = 1.0f - divisor;
    const float onth = ((gate * gate * gate) / 3.0f) + 0.00018f, offth = onth * 1.1f;
    const float release = 0.028331119964586f, absmax = 220.9f;
    if (!z.init) { for (int c = 0; c < 2; c++) { z.tp[c] = z.tn[c] = 1.0f; for (int a = 0; a < 2; a++) z.ctl[c][a][0] = z.ctl[c][a][1] = 1.0f; } z.init = true; }''',
  body='''
    const int f = z.flip ? 0 : 1;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = io[c] * inputgain;
      float ip = v + 1.0f; if (ip < 0.0f) ip = 0.0f;
      float op = ip / 2.0f; if (op > 1.0f) op = 1.0f;
      ip *= ip; z.tp[c] = (z.tp[c] * divisor) + (ip * remainder);
      const float cp = 1.0f / z.tp[c];
      float in_ = -v + 1.0f; if (in_ < 0.0f) in_ = 0.0f;
      float on = in_ / 2.0f; if (on > 1.0f) on = 1.0f;
      in_ *= in_; z.tn[c] = (z.tn[c] * divisor) + (in_ * remainder);
      const float cn = 1.0f / z.tn[c];
      float* k = z.ctl[c][f];
      if (v > 0.0f) k[0] = (k[0] * divisor) + (cp * remainder);
      else k[1] = (k[1] * divisor) + (cn * remainder);
      v *= (k[0] * op) + (k[1] * on);
      v /= inputgain;
      if (dry > 0.0f) { if (z.wasNeg[c]) z.zc[c] = absmax * 0.3f; z.wasNeg[c] = false; }
      else { z.zc[c] += 1.0f; z.wasNeg[c] = true; }
      if (z.zc[c] > absmax) z.zc[c] = absmax;
      if (z.gt[c] == 0.0f) {
        if (fabsf(dry) > onth) { if (z.roller[c] == 0.0f) z.roller[c] = z.zc[c]; else z.roller[c] -= release; }
        else z.roller[c] -= release;
      } else {
        if (fabsf(dry) > offth) { if (z.roller[c] < z.zc[c]) z.roller[c] = z.zc[c]; else z.roller[c] -= release; }
        else z.roller[c] -= release;
      }
      if (z.roller[c] < 0.0f) z.roller[c] = 0.0f;
      if (z.roller[c] < 1.0f) {
        z.gt[c] = z.roller[c];
        const float br = 1.0f - cosf(fabsf(v));
        v = v > 0.0f ? (v * z.gt[c]) + (br * (1.0f - z.gt[c])) : (v * z.gt[c]) - (br * (1.0f - z.gt[c]));
        if (z.gt[c] == 0.0f) v = 0.0f;
      } else z.gt[c] = 1.0f;
      io[c] = dry_wet != 1.0f ? (v * dry_wet) + (dry * (1.0f - dry_wet)) : v;
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
dict(upstream='VariMu', prefix='awvmu', mesures='§426',
  doc='VariMu: a « mu » compressor on the squared signal (the smaller of this sample and the last), two interleaved\n'
      ' * gain followers whose speed follows the level, the gain curve half linear and half squared, and an automatic\n'
      ' * makeup.',
  params=[('intensity','Intensité',0,1,0,0.01), ('speed','Vitesse',0,1,0.5,0.01), ('output','Sortie',0,1,1,0.01),
          ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Upstream adds a tiny residue against denormals; the guard of the generator does that here.',
  fields='float sp[2][2], co[2][2]; float prev[2]; bool flip, init;',
  pre='''
    const float os2 = overallscale * 2.0f;
    const float inv = 1.0f - intensity;
    const float threshold = 1.001f - (1.0f - (inv * inv * inv));
    float mk = sqrtf(1.0f / threshold);
    mk = sqrtf((mk + sqrtf(mk)) / 2.0f);
    const float outv = sqrtf(mk) * output;
    const float release = powf(1.15f - speed, 5.0f) * 32768.0f / os2;
    const float fastest = sqrtf(release);
    if (!z.init) { for (int c = 0; c < 2; c++) for (int a = 0; a < 2; a++) { z.sp[c][a] = 10000.0f; z.co[c][a] = 1.0f; } z.init = true; }''',
  body='''
    const int f = z.flip ? 0 : 1;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = io[c];
      const float sq = fabsf(v) > fabsf(z.prev[c]) ? z.prev[c] * z.prev[c] : v * v;
      z.prev[c] = v;
      v *= mk;
      float& s_ = z.sp[c][f]; float& k = z.co[c][f];
      if (fabsf(sq) > threshold) {
        const float vary = threshold / fabsf(sq);
        const float att = sqrtf(fabsf(s_));
        k = ((k * (att - 1.0f)) + (vary < threshold ? threshold : vary)) / att;
      } else {
        const float q = s_ * s_;
        k = ((k * (q - 1.0f)) + 1.0f) / q;
      }
      s_ = ((s_ * (s_ - 1.0f)) + fabsf(sq * release) + fastest) / s_;
      v *= (k + (k * k)) / 2.0f;
      if (outv < 1.0f) v *= outv;
      io[c] = dry_wet < 1.0f ? (dry * (1.0f - dry_wet)) + (v * dry_wet) : v;
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
]
