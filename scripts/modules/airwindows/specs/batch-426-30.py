import os, re, sys
_g = {}
exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-27.py')).read(), _g)
_h = _g['MODULES'][0]['helpers']
_ka = [float(x.rstrip('f')) for x in re.search(r'KA\[33\] = \{([^}]*)\}', _h).group(1).split(', ')]
_kb = [float(x.rstrip('f')) for x in re.search(r'KB\[33\] = \{([^}]*)\}', _h).group(1).split(', ')]
_lux = _g['character']('Luxor', 'awlux', 'a console (« Luxor »)', 1.0, '* (1.0f + (0.1935f * sq))', 0.031, False, 0.7, _ka, _kb)
MODULES = [
_lux,
dict(upstream='DeRez2', prefix='awdrz2', mesures='§426',
  doc='DeRez2: a sample-rate reducer (held samples, interpolated at the new rate and softened) and a bit crusher in the\n'
      ' * µ-law domain, « Dur » blending a raw quantizer with the µ-law one. The quantizing loop of the original is\n'
      ' * written in closed form (ceil).',
  params=[('rate','Fréquence',0,1,1,0.01), ('rez','Résolution',0,1,1,0.01), ('hard','Dur',0,1,1,0.01),
          ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float held[2], last[2], lastOut[2], lastDry[2]; float incA, incB, pos;',
  pre='''
    float targetA = (rate * rate * rate) + 0.0005f; if (targetA > 1.0f) targetA = 1.0f;
    const float soften = (1.0f + targetA) / 2.0f;
    const float targetB = ((1.0f - rez) * (1.0f - rez) * (1.0f - rez)) / 3.0f;
    targetA /= overallscale;
    constexpr float L256 = 5.545177444479562f;''',
  body='''
    z.incA = ((z.incA * 999.0f) + targetA) / 1000.0f;
    z.incB = ((z.incB * 999.0f) + targetB) / 1000.0f;
    z.pos += z.incA;
    const bool tick = z.pos > 1.0f;
    if (tick) z.pos -= 1.0f;
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = z.held[c];
      if (tick) {
        z.held[c] = (z.last[c] * z.pos) + (dry * (1.0f - z.pos));
        v = (v * (1.0f - soften)) + (z.held[c] * soften);
      }
      if (v != z.lastOut[c]) { const float t = v; v = (v * hard) + (z.lastDry[c] * (1.0f - hard)); z.lastOut[c] = t; }
      else z.lastOut[c] = v;
      z.lastDry[c] = dry;
      float t = v;
      if (v > 1.0f) v = 1.0f;
      if (v < -1.0f) v = -1.0f;
      if (v > 0.0f) v = logf(1.0f + (255.0f * v)) / L256;
      else if (v < 0.0f) v = -logf(1.0f + (255.0f * -v)) / L256;
      v = (t * hard) + (v * (1.0f - hard));
      if (z.incB > 0.0005f) {
        if (v > 0.0f) v = z.incB * ceilf(v / z.incB);
        else if (v < 0.0f) v = -z.incB * ceilf(-v / z.incB);
        v *= (1.0f - z.incB);
      }
      t = v;
      if (v > 1.0f) v = 1.0f;
      if (v < -1.0f) v = -1.0f;
      if (v > 0.0f) v = (powf(256.0f, v) - 1.0f) / 255.0f;
      else if (v < 0.0f) v = -(powf(256.0f, -v) - 1.0f) / 255.0f;
      v = (t * hard) + (v * (1.0f - hard));
      io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
      z.last[c] = dry;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Pressure4', prefix='awprs4', mesures='§426',
  doc='Pressure4: a linked « mu » compressor — its speed itself follows the level (fast on loud, slow on quiet),\n'
      ' * « Mu » bending the gain curve either way; a makeup gain from the threshold and a sine clip at the output.',
  params=[('pressure','Pression',0,1,0,0.01), ('speed','Vitesse',0,1,0.2,0.01), ('mu','Mu',0,1,1,0.01),
          ('output','Sortie',0,1,1,0.01)],
  fields='float muSpeed, muCoef; bool init;',
  pre='''
    const float threshold = 1.0f - (pressure * 0.95f);
    const float makeup = 1.0f / threshold;
    const float release = powf(1.28f - speed, 5.0f) * 32768.0f / overallscale;
    const float fastest = sqrtf(release);
    float mew = (mu * 2.0f) - 1.0f;
    const bool positive = mew >= 0.0f;
    if (!positive) mew = -mew;
    const float unmew = 1.0f - mew;
    if (!z.init) { z.muSpeed = 10000.0f; z.muCoef = 1.0f; z.init = true; }''',
  body='''
    l *= makeup; r *= makeup;
    float sense = fabsf(l); if (fabsf(r) > sense) sense = fabsf(r);
    if (sense > threshold) {
      const float vary = threshold / sense;
      const float att = sqrtf(fabsf(z.muSpeed));
      z.muCoef = ((z.muCoef * (att - 1.0f)) + (vary < threshold ? threshold : vary)) / att;
    } else {
      const float sq = z.muSpeed * z.muSpeed;
      z.muCoef = ((z.muCoef * (sq - 1.0f)) + 1.0f) / sq;
    }
    z.muSpeed = ((z.muSpeed * (z.muSpeed - 1.0f)) + fabsf(sense * release) + fastest) / z.muSpeed;
    float coef = positive ? z.muCoef * z.muCoef : sqrtf(fabsf(z.muCoef));
    coef = (coef * mew) + (z.muCoef * unmew);
    l *= coef * output; r *= coef * output;
    float br = fabsf(l); br = br > 1.57079633f ? 1.0f : sinf(br); l = l > 0.0f ? br : -br;
    br = fabsf(r); br = br > 1.57079633f ? 1.0f : sinf(br); r = r > 0.0f ? br : -br;'''),
]
