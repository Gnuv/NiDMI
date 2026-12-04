def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
WET = ('dry_wet','Mélange',0,1,1,0.01)
def clampf(x, lo, hi): return f'({x} < {lo} ? {lo} : ({x} > {hi} ? {hi} : {x}))'
MODULES = [
dict(upstream='Pressure6', prefix='awpr6', mesures='§424',
  doc='a mu-compressor of the Pressure family, reduced to its core: one linked gain that rides the\n * louder side at a self-adjusting speed, then a sine clip.',
  params=[('compress','Compression',0,1,0,0.01),('ratio','Ratio',0,1,1,0.01)],
  notes='fmin/fmax are not among the externals’ imports: written as comparisons.',
  fields='float muComp, muSpd;',
  clear='z.muComp = 1.0f; z.muSpd = 100.0f;',
  pre='''
    const float t = compress * 0.9f;
    const float threshold = 1.0f - t * t * t;
    const float adjSpd = (compress * 92.0f + 92.0f) * overallscale;
    const float wet = ratio * 0.9f;''',
  body='''
    const float dryL = l, dryR = r;
    float in = fabsf(l); if (fabsf(r) > in) in = fabsf(r);
    in *= z.muComp / threshold; l *= z.muComp / threshold; r *= z.muComp / threshold;
    if (in > threshold) {
      z.muComp *= z.muSpd;
      if (threshold / in < threshold) z.muComp += threshold * in; else z.muComp -= threshold / in;
      z.muComp /= z.muSpd;
    } else {
      z.muComp *= z.muSpd * z.muSpd;
      z.muComp += (1.1f + threshold) - in;
      z.muComp /= z.muSpd * z.muSpd;
    }
    if (z.muComp > 1.0f) z.muComp = 1.0f; if (z.muComp < threshold) z.muComp = threshold;
    const float m2 = z.muComp * z.muComp;
    in *= m2; l *= m2; r *= m2;
    float sp = ((z.muSpd * (z.muSpd - 1.0f)) + fabsf(in * adjSpd)) / z.muSpd;
    if (sp > adjSpd * 2.0f) sp = adjSpd * 2.0f; if (sp < adjSpd) sp = adjSpd;
    z.muSpd = sp;
    float a = l * wet; a = a > 1.57079633f ? 1.57079633f : (a < -1.57079633f ? -1.57079633f : a);
    float b = r * wet; b = b > 1.57079633f ? 1.57079633f : (b < -1.57079633f ? -1.57079633f : b);
    l = dryL * (1.0f - wet * 1.1f) + sinf(a) * wet;
    r = dryR * (1.0f - wet * 1.1f) + sinf(b) * wet;'''),
dict(upstream='Interstage', prefix='awint', mesures='§424',
  doc='the interstage transformer between two amplifier stages: a soft average, slow lowpasses\n * subtracted, and a slew bound at the golden ratio — a subtle glue.',
  params=[WET],
  notes='Upstream has no control: « Mélange » is added (a module needs one).',
  fields='float iir[2][6], last[2]; bool flip;',
  clear='z.flip = true;',
  pre='''
    const float firstStage = 0.381966011250105f / overallscale;
    const float iirAmount = 0.00295f / overallscale;
    const float threshold = 0.381966011250105f;''',
  body=mixed('''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = x[c];
      float v = (x[c] + z.last[c]) * 0.5f;
      float* q = z.iir[c] + (z.flip ? 0 : 1);   // A C E on a flip, B D F on the other
      q[0] = q[0] * (1.0f - firstStage) + v * firstStage; v = q[0];
      q[2] = q[2] * (1.0f - iirAmount) + v * iirAmount; v = q[2];
      q[4] = q[4] * (1.0f - iirAmount) + v * iirAmount; v = q[4];
      v = dry - v;
      if (v - q[0] > threshold) v = q[0] + threshold;
      if (v - q[0] < -threshold) v = q[0] - threshold;
      x[c] = v;
    }
    z.flip = !z.flip;
    z.last[0] = x[0]; z.last[1] = x[1];
    l = x[0]; r = x[1];''')),
dict(upstream='Longhand', prefix='awlon', mesures='§424',
  doc='a wavefolder written as the long Taylor series of the sine, to the 21st power — past its\n * range the series itself folds the wave back.',
  params=[('input','Entrée',0,1,0.445,0.01),('output','Sortie',0,1,1,0.01), WET],
  notes='Computed in float (upstream: long double).',
  helpers='''
static inline float longhand(float x) {
  const float X = x * x; float t = x * X; float y = x;
  y -= t * 0.16666666666666666f; t *= X;
  y += t * 0.00833333333333333f; t *= X;
  y -= t * 0.00019841269841269841f; t *= X;
  y += t * 0.0000027557319223985891f; t *= X;
  y -= t * 0.000000025052108385441719f; t *= X;
  y += t * 1.6059043836821615e-10f; t *= X;
  y -= t * 7.6471637318198165e-13f; t *= X;
  y += t * 2.8114572543455208e-15f; t *= X;
  y -= t * 8.2206352466243297e-18f; t *= X;
  y += t * 1.9572941063391261e-20f;
  return y;
}''',
  pre='''
    const float g = input * input * 7.72f;''',
  body='''
    l = l > 1.0f ? 1.0f : (l < -1.0f ? -1.0f : l);
    r = r > 1.0f ? 1.0f : (r < -1.0f ? -1.0f : r);
    const float dryL = l * g, dryR = r * g;
    l = longhand(l * g) * output; r = longhand(r * g) * output;
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''),
dict(upstream='Point', prefix='awpoi', mesures='§424',
  doc='a transient designer: two envelope followers of different speeds, their ratio as the gain —\n * more point, or more sustain.',
  params=[('trim','Gain d’entrée',-12,12,0,0.1,{'unit':'dB'}),('point','Pointe',-1,0.9,0,0.01),('reaction','Réaction',0,1,0.5,0.01)],
  notes='Its first knob says dB directly, its second −1 to 0.9 (upstream: 0-1, ×2 − 1; past 0.9 a note after silence came out up to 60 dB louder, the slow follower near zero).',
  fields='float nib[2][2], nob[2][2]; bool flip;',
  clear='z.flip = true;',
  pre='''
    const float gaintrim = powf(10.0f, trim / 20.0f);
    float nibDiv = 1.0f / powf(reaction + 0.2f, 7.0f); nibDiv /= overallscale;
    float nobDiv;
    if (point > 0.0f) nobDiv = nibDiv / (1.001f - point);
    else nobDiv = nibDiv * (1.001f - (point * 0.75f) * (point * 0.75f));''',
  body='''
    float x[2] = {l, r};
    float factor = 0.0f;
    const int k = z.flip ? 0 : 1;
    for (int c = 0; c < 2; c++) {
      x[c] *= gaintrim;
      const float a = fabsf(x[c]);
      z.nib[c][k] = (z.nib[c][k] + a / nibDiv) / (1.0f + 1.0f / nibDiv);
      z.nob[c][k] = (z.nob[c][k] + a / nobDiv) / (1.0f + 1.0f / nobDiv);
      if (z.nob[c][k] > 0.0f) factor = z.nib[c][k] / z.nob[c][k];
      x[c] *= factor;
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];'''),
dict(upstream='Drive', prefix='awdrv', mesures='§424',
  doc='the oldest Airwindows overdrive: a highpass, then the cubic soft-clip stage repeated as many\n * times as the drive asks.',
  params=[('drive','Saturation',0,1,0,0.01,{'unit':'%'}),('highpass','Passe-haut',0,1,0,0.01),('output','Sortie',0,1,1,0.01), WET],
  fields='float iirA[2], iirB[2]; bool flip;',
  clear='z.flip = true;',
  pre='''
    const float driveone = (drive * 2.0f) * (drive * 2.0f);
    const float iirAmount = highpass * highpass * highpass / overallscale;
    const float glitch = 0.60f;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* q = z.flip ? z.iirA : z.iirB;
      q[c] = q[c] * (1.0f - iirAmount) + x[c] * iirAmount;
      float v = x[c] - q[c];
      v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
      float o = driveone;
      while (o > glitch) { o -= glitch; v -= v * (fabsf(v) * glitch) * (fabsf(v) * glitch); v *= 1.0f + glitch; }
      v -= v * (fabsf(v) * o) * (fabsf(v) * o); v *= 1.0f + o;
      if (output < 1.0f) v *= output;
      if (dry_wet < 1.0f) v = d[c] * (1.0f - dry_wet) + v * dry_wet;
      x[c] = v;
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];'''),
dict(upstream='StereoFX', prefix='awsfx', mesures='§424',
  doc='a stereo widener: the side saturated louder by Density’s sine and sustained, its lows taken\n * out (« mono bass »), the middle squeezed.',
  params=[('wide','Largeur',0,1,0,0.01),('mono_bass','Graves mono',0,1,0,0.01),('squish','Écrasement du centre',0,1,0,0.01)],
  notes='Like upstream, its flip never toggles: one of its two filters only.',
  fields='float iirB;',
  pre='''
    const float density = wide * 2.4f;
    const float sustain = 1.0f - 1.0f / (1.0f + density / 7.0f);
    const float iirAmount = mono_bass * mono_bass * mono_bass / overallscale;''',
  body='''
    float mid = l + r, side = l - r;
    float count = density, b;
    while (count > 1.0f) {
      b = fabsf(side) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f; b = sinf(b);
      side = side > 0.0f ? b : -b;
      count -= 1.0f;
    }
    b = fabsf(side) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f; b = sinf(b);
    if (side > 0.0f) side = side * (1.0f - count) + b * count; else side = side * (1.0f - count) - b * count;
    b = fabsf(side) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f; b = (1.0f - cosf(b)) * 3.141592653589793f;
    if (side > 0.0f) side = side * (1.0f - sustain) + b * sustain; else side = side * (1.0f - sustain) - b * sustain;
    float offset = 0.666666666666666f + (1.0f - fabsf(side)) * -0.33333333333333f;
    offset = offset < 0.0f ? 0.0f : (offset > 1.0f ? 1.0f : offset);
    z.iirB = z.iirB * (1.0f - offset * iirAmount) + side * (offset * iirAmount);
    side -= z.iirB;
    b = fabsf(mid) / 1.273239544735162f; if (b > 1.57079633f) b = 1.57079633f; b = sinf(b) * 1.273239544735162f;
    if (mid > 0.0f) mid = mid * (1.0f - squish) + b * squish; else mid = mid * (1.0f - squish) - b * squish;
    l = (mid + side) / 2.0f; r = (mid - side) / 2.0f;'''),
]
