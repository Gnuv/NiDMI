MODULES = [
dict(upstream='SoftGate', prefix='awsg',
  doc='a gate that mutes hiss and smooths sample tails — under the threshold the sound is slewed\n * toward its last value as the gate closes, and « Silence » sets the floor it closes to.',
  params=[('thresh','Seuil',0,1,0.5,0.01),('darken','Assombrir',0,1,0.5,0.01),('silence','Silence',0,1,0,0.01)],
  fields='float storedL[2], storedR[2]; float gate;',
  clear='z.gate = 1.1f;',
  pre='''
    const float threshold = powf(thresh, 6.0f);
    float recovery = powf(darken * 0.5f, 6.0f) / overallscale;
    const float baseline = powf(silence, 6.0f);
    const float invrec = 1.0f - recovery;''',
  body='''
    z.storedL[1] = z.storedL[0]; z.storedL[0] = l; const float diffL = z.storedL[0] - z.storedL[1];
    z.storedR[1] = z.storedR[0]; z.storedR[0] = r; const float diffR = z.storedR[0] - z.storedR[1];
    if (z.gate > 0.0f) z.gate = (z.gate - baseline) * invrec + baseline;
    if (fabsf(diffR) > threshold || fabsf(diffL) > threshold) z.gate = 1.1f;
    else {
      z.gate *= invrec;
      if (threshold > 0.0f) { z.gate += fabsf(l) / threshold * recovery; z.gate += fabsf(r) / threshold * recovery; }
    }
    if (z.gate < 0.0f) z.gate = 0.0f;
    if (z.gate < 1.0f) {
      z.storedL[0] = z.storedL[1] + diffL * z.gate;
      z.storedR[0] = z.storedR[1] + diffR * z.gate;
      l = l * z.gate + z.storedL[0] * (1.0f - z.gate);
      r = r * z.gate + z.storedR[0] * (1.0f - z.gate);
    }'''),
dict(upstream='Trianglizer', prefix='awtri',
  doc='a waveshaper that turns a sine toward a triangle (« Tri/Fat » at 0) or fattens it (at 1).',
  notes='expm1/log1p written with expf/logf (not among the imports).',
  params=[('tri_fat','Triangle/Gras',0,1,0,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  pre='''
    const float offset = (tri_fat + 1.0f) * 0.5f;
    const float inverter = offset * 2.0f - 1.0f;''',
  helpers='''
static inline float shape(float x, float offset, float inverter) {
  if (x > 1.0f) return 1.0f;
  if (x > 0.0f) return -(expf(logf(1.0f - x) * (offset + x * inverter)) - 1.0f);
  if (x < -1.0f) return -1.0f;
  if (x < 0.0f) return expf(logf(1.0f + x) * (offset - x * inverter)) - 1.0f;
  return x;
}''',
  body='''
    const float dryL = l, dryR = r;
    l = shape(l, offset, inverter); r = shape(r, offset, inverter);
    l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet);'''),
dict(upstream='BeziComp', prefix='awbz',
  doc='a radical compressor without aliasing — the level read at a slow rate and rebuilt by a\n * Bézier curve; ClipOnly2 after it, its latency one 44.1 kHz sample.',
  params=[('comp','Compression',0,1,0.5,0.01),('speed','Vitesse',0,1,0.5,0.01),('dry_wet','Mélange',0,1,0.5,0.01)],
  fields='''
float bezA, bezB, bezC, bezSamp, bezCycle;
float lastL, lastR; float interL[17], interR[17];
bool posL, negL, posR, negR;''',
  clear='z.bezCycle = 1.0f;',
  helpers='''
static inline float clipOnly(float x, float& last, bool& pos, bool& neg, float* inter, int spacing) {
  if (x > 4.0f) x = 4.0f; if (x < -4.0f) x = -4.0f;
  if (pos) { if (x < last) last = 0.7058208f + x * 0.2609148f; else last = 0.2491717f + last * 0.7390851f; }
  pos = false;
  if (x > 0.9549925859f) { pos = true; x = 0.7058208f + last * 0.2609148f; }
  if (neg) { if (x > last) last = -0.7058208f + x * 0.2609148f; else last = -0.2491717f + last * 0.7390851f; }
  neg = false;
  if (x < -0.9549925859f) { neg = true; x = -0.7058208f + last * 0.2609148f; }
  inter[spacing] = x;
  x = last;
  for (int k = spacing; k > 0; k--) inter[k - 1] = inter[k];
  last = inter[0];
  return x;
}''',
  pre='''
    int spacing = (int)floorf(overallscale);
    if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    const float thresh = comp * comp * 64.0f;
    const float makeUp = sqrtf(thresh + 1.0f);
    float rez = (powf(speed, 6.0f) + 0.0001f) / overallscale; if (rez > 1.0f) rez = 1.0f;''',
  body='''
    const float dryL = l, dryR = r;
    z.bezCycle += rez;
    z.bezSamp += (fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r)) * rez;   // fmaxf/fminf: not among the imports
    if (z.bezCycle > 1.0f) {
      z.bezCycle -= 1.0f;
      z.bezC = z.bezB; z.bezB = z.bezA; z.bezA = z.bezSamp; z.bezSamp = 0.0f;
    }
    const float CB = z.bezC * (1.0f - z.bezCycle) + z.bezB * z.bezCycle;
    const float BA = z.bezB * (1.0f - z.bezCycle) + z.bezA * z.bezCycle;
    const float CBA = (z.bezB + CB * (1.0f - z.bezCycle) + BA * z.bezCycle) * 0.5f;
    const float g = (1.0f - (CBA * thresh < 1.0f ? CBA * thresh : 1.0f)) * makeUp;
    l *= g; r *= g;
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
    l = clipOnly(l, z.lastL, z.posL, z.negL, z.interL, spacing);
    r = clipOnly(r, z.lastR, z.posR, z.negR, z.interR, spacing);'''),
dict(upstream='Pyewacket', prefix='awpw',
  doc='an old-school compressor for high-definition transients — its gain follows the level, and\n * the louder, the more a rectified, blurred copy of the sound replaces it.',
  params=[('input','Gain d\'entrée',-12,12,0,0.1,{'unit':'dB'}),('release','Relâchement',0,1,0.5,0.01),('output','Gain de sortie',-12,12,0,0.1,{'unit':'dB'})],
  fields='float chase, lastrectL, lastrectR;',
  clear='z.chase = 1.0f;',
  helpers='''
static inline float rect(float x, float& lastrect, float maxblur, float blurdry, float dry, float out) {
  if (x > 1.57079633f) x = 1.57079633f; if (x < -1.57079633f) x = -1.57079633f;
  float b = fabsf(x);
  const float t = 1.0f - cosf(b);
  b = lastrect * maxblur + t * blurdry;
  lastrect = t;
  return x > 0.0f ? x * dry + b * out : x * dry - b * out;
}''',
  pre='''
    const float fpOld = 0.618033988749894848f, fpNew = 1.0f - fpOld;
    const float inputGain = powf(10.0f, input / 20.0f);
    const float attack = (release + 0.5f) * 0.006f / overallscale;
    const float decay = (release + 0.01f) * 0.0004f / overallscale;
    const float outputGain = powf(10.0f, output / 20.0f);''',
  body='''
    l *= inputGain; r *= inputGain;
    float sense = fabsf(l); if (fabsf(r) > sense) sense = fabsf(r);
    if (z.chase < sense) z.chase += attack;
    if (z.chase > 1.0f) z.chase = 1.0f;
    if (z.chase > sense) z.chase -= decay;
    if (z.chase < 0.0f) z.chase = 0.0f;
    float o = z.chase, wet = z.chase;
    if (wet > 1.0f) wet = 1.0f;
    const float maxblur = wet * fpNew, blurdry = 1.0f - maxblur;
    if (o > fpOld) o = fpOld - (o - fpOld);
    if (o < 0.0f) o = 0.0f;
    const float dry = 1.0f - wet;
    l = rect(l, z.lastrectL, maxblur, blurdry, dry, o) * outputGain;
    r = rect(r, z.lastrectR, maxblur, blurdry, dry, o) * outputGain;'''),
dict(upstream='DigitalBlack', prefix='awdb',
  doc='a quick, staccato gate — it opens by whole half-waves (counted from the last zero crossing)\n * and closes into a rectified ghost of the sound.',
  params=[('thresh','Seuil',0,1,0,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  fields='bool negL, negR; int crossL, crossR; float rollL, rollR;',
  helpers='''
static inline float gateSide(float x, bool& neg, int& cross, float& roll, float threshold, float release) {
  if (x > 0.0f) { if (neg) cross = 0; neg = false; } else { cross += 1; neg = true; }
  if (cross > 6000) cross = 6000;
  if (fabsf(x) > threshold) { if (roll < (float)cross) roll = (float)cross; } else roll -= release;
  if (roll < 0.0f) roll = 0.0f;
  const float gate = roll < 1.0f ? roll : 1.0f;
  const float b = 1.0f - cosf(fabsf(x));
  x = x > 0.0f ? x * gate + b * (1.0f - gate) : x * gate - b * (1.0f - gate);
  if (gate == 0.0f && fabsf(x * 3.0f) < threshold) x = 0.0f;
  return x;
}''',
  pre='''
    const float threshold = powf(thresh, 4.0f) / 3.0f + 0.00018f;
    const float release = 0.0064f / overallscale;''',
  body='''
    const float dryL = l, dryR = r;
    l = gateSide(l, z.negL, z.crossL, z.rollL, threshold, release);
    r = gateSide(r, z.negR, z.crossR, z.rollR, threshold, release);
    l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet);'''),
]
