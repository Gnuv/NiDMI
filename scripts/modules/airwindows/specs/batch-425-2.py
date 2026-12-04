def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
CHASE = '''
// Console4: the gain chased at a speed that doubles when it moves, back to 350 as it settles.
static inline float c4Chase(float gain, float& chase, float& setting, float& speed) {
  speed *= 0.9999f; speed -= 0.01f; if (speed < 350.0f) speed = 350.0f;
  chase = ((chase * speed) + gain) / (speed + 1.0f);
  return chase;
}'''
C4PRE = '''
    if (z.setting != gain) { z.speed *= 2.0f; z.setting = gain; }
    if (z.speed > 2500.0f) z.speed = 2500.0f;
    if (z.chase < 0.0f) z.chase = gain;'''
MODULES = [
dict(upstream='Hypersoft', prefix='awhys', mesures='§425',
  doc='a soft saturation of stacked sines — the more depth, the more harmonics, each faded out as\n * the signal slews (bright: how much).',
  params=[('input','Entrée',0,1,0.5,0.01), ('depth','Profondeur',0,1,0.5,0.01), ('bright','Brillance',0,1,0.5,0.01), ('output','Sortie',0,1,0.5,0.01)],
  fields='float last[2];',
  pre='''
    float inputGain = input * 2.0f;
    if (inputGain > 1.0f) inputGain *= inputGain; else inputGain = 1.0f - (1.0f - inputGain) * (1.0f - inputGain);
    const int stages = (int)(depth * 12.0f) + 2;
    const float brightK = (1.0f - bright) * 0.15f;
    float outputGain = output * 2.0f;
    if (outputGain > 1.0f) outputGain *= outputGain; else outputGain = 1.0f - (1.0f - outputGain) * (1.0f - outputGain);
    outputGain *= 0.68f;''',
  body='''
    float x[2] = {l * inputGain, r * inputGain};
    for (int c = 0; c < 2; c++) {
      x[c] = sinf(x[c]); x[c] += sinf(x[c] * 2.0f) / 2.0f;
      for (int k = 2; k < stages; k++) {
        float fade = 1.0f - fabsf((x[c] - z.last[c]) * brightK * (float)(k * k)); if (fade < 0.0f) fade = 0.0f;
        x[c] += (sinf(x[c] * (float)k) / (float)(k * k * k)) * fade;
      }
      z.last[c] = x[c];
    }
    l = x[0] * outputGain; r = x[1] * outputGain;'''),
dict(upstream='Console4Buss', prefix='awc4b', mesures='§425',
  doc='the Console4 buss: adds x·|x|² back, less as the signal slews — the decode of Console4Channel.',
  params=[('gain','Gain',0,1,1,0.01)],
  helpers=CHASE, fields='float chase, setting, speed, last[2];',
  clear='z.chase = z.setting = -90.0f; z.speed = 350.0f;',
  pre=C4PRE,
  body='''
    const float g = c4Chase(gain, z.chase, z.setting, z.speed);
    if (g != 1.0f) { l *= g; r *= g; }
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float half = x[c] * fabsf(x[c]) * fabsf(x[c]);
      float slew = fabsf(x[c] - z.last[c]) * overallscale; if (slew > 1.0f) slew = 1.0f;
      half *= (1.0f - slew);
      z.last[c] = x[c];
      x[c] += half;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Console4Channel', prefix='awc4c', mesures='§425',
  doc='the Console4 channel: takes x·|x|² away from each track, the encode its buss undoes.',
  params=[('gain','Gain',0,1,1,0.01)],
  helpers=CHASE, fields='float chase, setting, speed;',
  clear='z.chase = z.setting = -90.0f; z.speed = 350.0f;',
  pre=C4PRE,
  body='''
    const float g = c4Chase(gain, z.chase, z.setting, z.speed);
    if (g != 1.0f) { l *= g; r *= g; }
    l -= l * fabsf(l) * fabsf(l);
    r -= r * fabsf(r) * fabsf(r);'''),
dict(upstream='C5RawBuss', prefix='awc5b', mesures='§425',
  doc='the raw Console5 buss: the arcsine of the sum, its slope taken through a sine and summed back —\n * « center » lets the sum drift back to zero.',
  params=[('center','Centrage',0,1,0,0.01)],
  fields='float lastFX[2], lastS[2];',
  pre='''
    float centering = center * 0.5f; centering = 1.0f - centering * centering * centering * centering * centering;''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
      v = asinf(v);
      float d = z.lastS[c] - v; z.lastS[c] = v;
      d = d > 1.57079633f ? 1.57079633f : (d < -1.57079633f ? -1.57079633f : d);
      v = z.lastFX[c] + sinf(d);
      z.lastFX[c] = v;
      if (centering < 1.0f) z.lastFX[c] *= centering;
      z.lastFX[c] = z.lastFX[c] > 1.0f ? 1.0f : (z.lastFX[c] < -1.0f ? -1.0f : z.lastFX[c]);
      x[c] = v;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='C5RawChannel', prefix='awc5c', mesures='§425',
  doc='the raw Console5 channel: the slope of each track through an arcsine, summed back, then a\n * sine — « center » lets it drift back to zero.',
  params=[('center','Centrage',0,1,0,0.01)],
  fields='float lastFX[2], lastS[2];',
  pre='''
    float centering = center * 0.5f; centering = 1.0f - centering * centering * centering * centering * centering;''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float d = z.lastS[c] - x[c]; z.lastS[c] = x[c];
      d = d > 1.0f ? 1.0f : (d < -1.0f ? -1.0f : d);
      float v = z.lastFX[c] + asinf(d);
      z.lastFX[c] = v;
      if (centering < 1.0f) z.lastFX[c] *= centering;
      z.lastFX[c] = z.lastFX[c] > 1.0f ? 1.0f : (z.lastFX[c] < -1.0f ? -1.0f : z.lastFX[c]);
      v = v > 1.57079633f ? 1.57079633f : (v < -1.57079633f ? -1.57079633f : v);
      x[c] = sinf(v);
    }
    l = x[0]; r = x[1];'''),
]
