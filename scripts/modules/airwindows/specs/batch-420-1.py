CHASE = '''
    const float inputgain = gain;
    if (z.settingchase != inputgain) { z.chasespeed *= 2.0f; z.settingchase = inputgain; }
    if (z.chasespeed > 2500.0f) z.chasespeed = 2500.0f;
    if (z.gainchase < -60.0f) z.gainchase = powf(10.0f, inputgain / 20.0f);
    const float targetgain = powf(10.0f, z.settingchase / 20.0f);'''
CHASE_SAMPLE = '''
    z.chasespeed *= 0.9999f; z.chasespeed -= 0.01f;
    if (z.chasespeed < 350.0f) z.chasespeed = 350.0f;
    z.gainchase = (z.gainchase * z.chasespeed + targetgain) / (z.chasespeed + 1.0f);'''
MODULES = [
dict(upstream='PurestGain', prefix='awpg', mesures='§420',
  notes='Its gain bounded at +24 dB (upstream +40: beyond the bench\'s +36 dB).',
  doc='the purest gain — −40 to +24 dB, chased smoothly when it moves (faster the more it moves), and a\n * slow fader after it.',
  params=[('gain','Gain',-40,24,0,0.1,{'unit':'dB'}),('slow_fade','Fondu lent',0,1,1,0.01)],
  fields='float gainchase, settingchase, gainBchase, chasespeed;',
  clear='z.gainchase = z.settingchase = z.gainBchase = -90.0f; z.chasespeed = 350.0f;',
  pre=CHASE + '''
    if (z.gainBchase < 0.0f) z.gainBchase = slow_fade;''',
  body=CHASE_SAMPLE + '''
    z.gainBchase = (z.gainBchase * 4000.0f + slow_fade) / 4001.0f;
    const float g = z.gainchase * z.gainBchase;
    l *= g; r *= g;'''),
dict(upstream='PurestFade', prefix='awpf', mesures='§420',
  notes='Its gain bounded at +24 dB (upstream +40: beyond the bench\'s +36 dB).',
  doc='PurestGain with a fader whose own value sets its speed — a low fade moves slowly.',
  params=[('gain','Gain',-40,24,0,0.1,{'unit':'dB'}),('fade','Fondu',0,1,1,0.01)],
  fields='float gainchase, settingchase, gainBchase, chasespeed;',
  clear='z.gainchase = z.settingchase = z.gainBchase = -90.0f; z.chasespeed = 350.0f;',
  pre=CHASE + '''
    if (z.gainBchase < 0.0f) z.gainBchase = fade;
    float fadeSpeed = fade < 0.0027f ? 0.0027f : fade;
    fadeSpeed = s->rate * 0.004f / fadeSpeed;''',
  body=CHASE_SAMPLE + '''
    z.gainBchase = (z.gainBchase * fadeSpeed + fade) / (fadeSpeed + 1.0f);
    const float g = z.gainchase * z.gainBchase;
    l *= g; r *= g;'''),
dict(upstream='PurestWarm3', prefix='awpw3', mesures='§420',
  doc='a warmth with one knob — an asymmetric cubic, its aliasing corrected by derivatives (« BIP »);\n * at the middle, nothing.',
  params=[('asym','Asymétrie',0,1,0.5,0.01)],
  fields='float dv[2][4], pv[2][4];',
  helpers='''
static inline float side(float x, float asym, float* dv, float* pv) {
  const float delta = x;
  x *= asym;
  x = (x * x) * -0.166666666666666f * (x * x) + x;
  x /= asym;
  dv[0] = delta - x;
  dv[1] = pv[0] - dv[0]; pv[0] = dv[0];
  dv[2] = pv[1] - dv[1]; pv[1] = dv[1];
  dv[3] = pv[2] - dv[2]; pv[2] = dv[2];
  const float e = pv[3] - dv[3]; pv[3] = dv[3];
  return x * (1.0f + fabsf(dv[2]) * 0.0618f + fabsf(dv[3]) * -0.05982f + fabsf(e) * 0.0206f);
}''',
  pre='''
    const float a = (asym - 0.5f) * 8.0f;''',
  body='''
    if (a != 0.0f) { l = side(l, a, z.dv[0], z.pv[0]); r = side(r, a, z.dv[1], z.pv[1]); }'''),
dict(upstream='ClipOnly3', prefix='awco3', mesures='§420',
  doc='a safety clipper at −0.8 dB — its clipped samples rounded off by the next one (ClipOnly),\n * a slew-aware ceiling after it, its latency one 44.1 kHz sample.',
  notes='Its noise, upstream drawn from the dither state, is a xorshift of the state. Upstream has no knob: a dry/wet is added (a module needs one).',
  params=[('dry_wet','Mélange',0,1,1,0.01)],
  fields='float last[2]; float inter[2][18]; float slew[2][34]; bool pos[2], neg[2]; uint32_t seed;',
  clear='z.seed = 0x6C8E9CF5u;',
  helpers='''
static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
static inline float side(float x, float& last, float* inter, float* slew, bool& pos, bool& neg, float noise, int spacing) {
  if (pos) { if (x < last) last = 0.9085097f * noise + x * (1.0f - noise); else last = 0.94f; }
  pos = false;
  if (x > 0.9085097f) { pos = true; x = 0.9085097f * noise + last * (1.0f - noise); }
  if (neg) { if (x > last) last = -0.9085097f * noise + x * (1.0f - noise); else last = -0.94f; }
  neg = false;
  if (x < -0.9085097f) { neg = true; x = -0.9085097f * noise + last * (1.0f - noise); }
  slew[spacing * 2] = fabsf(last - x);
  for (int k = spacing * 2; k > 0; k--) slew[k - 1] = slew[k];
  inter[spacing] = x; x = last;
  for (int k = spacing; k > 0; k--) inter[k - 1] = inter[k];
  last = inter[0];
  if (pos || neg) { for (int k = spacing; k > 0; k--) last += inter[k]; last /= (float)spacing; }
  float finalSlew = 0.0f;
  for (int k = spacing * 2; k >= 0; k--) if (finalSlew < slew[k]) finalSlew = slew[k];
  const float post = 0.94f / (1.0f + finalSlew * 1.3986013f);
  if (x > post) x = post; if (x < -post) x = -post;
  return x;
}''',
  pre='''
    int spacing = (int)floorf(overallscale);
    if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;''',
  body='''
    const float dryL = l, dryR = r;
    l = side(l, z.last[0], z.inter[0], z.slew[0], z.pos[0], z.neg[0], 1.0f - rnd(z.seed) * 0.076f, spacing);
    r = side(r, z.last[1], z.inter[1], z.slew[1], z.pos[1], z.neg[1], 1.0f - rnd(z.seed) * 0.076f, spacing);
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''),
dict(upstream='Gatelope', prefix='awgl', mesures='§420',
  doc='a gate that closes through filters — when the sound falls under the threshold the treble\n * and the bass decay at their own speeds (a band that narrows to nothing), and an attack that opens slowly.',
  params=[('thresh','Seuil',0,1,0,0.01),('treb_sus','Tenue des aigus',0,1,1,0.01),('bass_sus','Tenue des graves',0,1,0.5,0.01),('attack','Attaque lente',0,1,0,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  fields='float lpL[2], lpR[2], hpL[2], hpR[2]; float treble, bass; bool flip;',
  clear='z.treble = 1.0f;',
  pre='''
    const float threshold = thresh * thresh;
    float trebledecay = (1.0f - treb_sus) * (1.0f - treb_sus) / 4196.0f / overallscale + 1.0f;
    float bassdecay = (1.0f - bass_sus) * (1.0f - bass_sus) / 8192.0f / overallscale + 1.0f;
    const float slowAttack = (attack * attack * attack * 3.0f + 0.003f) / overallscale;''',
  body='''
    const float dryL = l, dryR = r;
    const float hi = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
    float attackSpeed = slowAttack - hi * slowAttack * 0.5f;
    if (attackSpeed < 0.0f) attackSpeed = 0.0f;
    const int k = z.flip ? 0 : 1;                      // upstream's two filter sets, A and B, taking turns
    if (hi > threshold) {
      z.treble += attackSpeed; if (z.treble > 2.0f) z.treble = 2.0f;
      z.bass -= attackSpeed * 2.0f; if (z.bass < 0.0f) z.bass = 0.0f;
      z.lpL[k] = l; z.hpL[k] = 0.0f; z.lpR[k] = r; z.hpR[k] = 0.0f;
    } else {
      z.treble -= z.bass; z.treble /= trebledecay; z.treble += z.bass;
      z.bass -= z.treble; z.bass /= bassdecay; z.bass += z.treble;
    }
    if (z.treble >= 1.0f) { z.lpL[k] = l; z.lpR[k] = r; }
    else { z.lpL[k] = z.lpL[k] * (1.0f - z.treble) + l * z.treble; z.lpR[k] = z.lpR[k] * (1.0f - z.treble) + r * z.treble; }
    if (z.bass > 1.0f) z.bass = 1.0f;
    if (z.bass > 0.0f) { z.hpL[k] = z.hpL[k] * (1.0f - z.bass) + l * z.bass; z.hpR[k] = z.hpR[k] * (1.0f - z.bass) + r * z.bass; }
    else { z.hpL[k] = 0.0f; z.hpR[k] = 0.0f; }
    if (z.treble > z.bass) { l = z.lpL[k] - z.hpL[k]; r = z.lpR[k] - z.hpR[k]; }
    else { l = 0.0f; r = 0.0f; }
    l = (1.0f - dry_wet) * dryL + dry_wet * l;
    r = (1.0f - dry_wet) * dryR + dry_wet * r;
    z.flip = !z.flip;'''),
dict(upstream='Pop3', prefix='awpo3', mesures='§420',
  doc='the dynamics of ConsoleX — a compressor (threshold, ratio, attack, release) and a gate\n * whose sustain holds it open, then closes it along a quarter sine.',
  params=[('c_thresh','Seuil comp.',0,1,1,0.01),('c_ratio','Taux comp.',0,1,0.5,0.01),('c_attack','Attaque comp.',0,1,0.5,0.01),('c_release','Relâchement comp.',0,1,0.5,0.01),
          ('g_thresh','Seuil porte',0,1,0,0.01),('g_ratio','Taux porte',0,1,0.5,0.01),('g_sustain','Tenue porte',0,1,0.5,0.01),('g_release','Relâchement porte',0,1,0.5,0.01)],
  fields='float compL, compR, gate;',
  clear='z.compL = z.compR = z.gate = 1.0f;',
  pre='''
    const float compThresh = powf(c_thresh, 4.0f);
    const float compRatio = 1.0f - (1.0f - c_ratio) * (1.0f - c_ratio);
    const float compAttack = 1.0f / ((c_attack * c_attack * c_attack * 5000.0f + 500.0f) * overallscale);
    const float compRelease = 1.0f / ((powf(c_release, 5.0f) * 50000.0f + 500.0f) * overallscale);
    const float gateThresh = powf(g_thresh, 4.0f);
    const float gateRatio = 1.0f - (1.0f - g_ratio) * (1.0f - g_ratio);
    const float gateSustain = 1.57079633f * powf(g_sustain + 1.0f, 4.0f);
    const float gateRelease = 1.0f / ((powf(g_release, 5.0f) * 500000.0f + 500.0f) * overallscale);''',
  body='''
    if (fabsf(l) > compThresh) { z.compL -= z.compL * compAttack; z.compL += compThresh / fabsf(l) * compAttack; }
    else z.compL = z.compL * (1.0f - compRelease) + compRelease;
    if (fabsf(r) > compThresh) { z.compR -= z.compR * compAttack; z.compR += compThresh / fabsf(r) * compAttack; }
    else z.compR = z.compR * (1.0f - compRelease) + compRelease;
    if (z.compL > z.compR) z.compL -= z.compL * compAttack;
    if (z.compR > z.compL) z.compR -= z.compR * compAttack;
    if (fabsf(l) > gateThresh || fabsf(r) > gateThresh) z.gate = gateSustain;
    else z.gate *= 1.0f - gateRelease;
    if (z.gate < 0.0f) z.gate = 0.0f;
    z.compL = z.compL > 1.0f ? 1.0f : (z.compL < 0.0f ? 0.0f : z.compL);
    z.compR = z.compR > 1.0f ? 1.0f : (z.compR < 0.0f ? 0.0f : z.compR);
    l *= (1.0f - compRatio) + z.compL * compRatio;
    r *= (1.0f - compRatio) + z.compR * compRatio;
    if (z.gate < 1.57079633f) {
      const float g = (1.0f - gateRatio) + sinf(z.gate) * gateRatio;
      l *= g; r *= g;
    }'''),
]
