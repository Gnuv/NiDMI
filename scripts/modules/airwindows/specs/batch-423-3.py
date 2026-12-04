MIX = ('dry_wet','Mélange',0,1,1,0.01)
MIXNOTE = 'Upstream has no control; a module needs one: « Mélange » (1, the default, is upstream).'
def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
LATENCY = '''
static inline float latency(float x, float& last, float* inter, int spacing) {
  inter[spacing] = x; x = last;
  for (int k = spacing; k > 0; k--) inter[k - 1] = inter[k];
  last = inter[0];
  return x;
}'''
SWITCH = '''      case 4: z.acc[3] = 0.9f; z.swing[3] = 0.0f; break;
      case 5: z.acc[4] = 0.9f; z.swing[4] = 0.0f; break;
      case 6: z.acc[4] = 0.9f; z.swing[4] = 0.0f; break;
      case 7: z.acc[5] = 0.9f; z.swing[5] = 0.0f; break;
      case 8: z.acc[5] = 0.9f; z.swing[5] = 0.0f; break;
      case 9: z.acc[4] = 0.9f; z.swing[4] = 0.0f; z.acc[7] = 0.8f; z.swing[7] = 0.0f; break;
      case 10: z.acc[6] = 0.9f; z.swing[6] = 0.0f; break;
      case 11: z.acc[4] = 0.9f; z.swing[4] = 0.0f; z.acc[7] = 0.8f; z.swing[7] = 0.0f; z.acc[10] = 0.7f; z.swing[10] = 0.0f; break;
      case 12: z.acc[5] = 0.9f; z.swing[5] = 0.0f; z.acc[9] = 0.8f; z.swing[9] = 0.0f; break;
      case 13: z.acc[6] = 0.9f; z.swing[6] = 0.0f; z.acc[11] = 0.8f; z.swing[11] = 0.0f; break;
      case 14: z.acc[7] = 0.9f; z.swing[7] = 0.0f; break;
      case 15: z.acc[4] = 0.9f; z.swing[4] = 0.0f; z.acc[7] = 0.8f; z.swing[7] = 0.0f; z.acc[10] = 0.7f; z.swing[10] = 0.0f; break;
      case 16: z.acc[9] = 0.9f; z.swing[9] = 0.0f; break;
      case 17: z.acc[5] = 0.9f; z.swing[5] = 0.0f; z.acc[9] = 0.8f; z.swing[9] = 0.0f; break;
      case 18: z.acc[6] = 0.9f; z.swing[6] = 0.0f; z.acc[11] = 0.8f; z.swing[11] = 0.0f; break;
      case 19: z.acc[5] = 0.9f; z.swing[5] = 0.0f; z.acc[9] = 0.85f; z.swing[9] = 0.0f; z.acc[13] = 0.8f; z.swing[13] = 0.0f; z.acc[17] = 0.75f; z.swing[17] = 0.0f; break;
      case 20: z.acc[6] = 0.9f; z.swing[6] = 0.0f; z.acc[11] = 0.8f; z.swing[11] = 0.0f; z.acc[16] = 0.7f; z.swing[16] = 0.0f; break;
      case 21: z.acc[8] = 0.9f; z.swing[8] = 0.0f; z.acc[15] = 0.8f; z.swing[15] = 0.0f; break;
      case 22: z.acc[9] = 0.9f; z.swing[9] = 0.0f; z.acc[17] = 0.8f; z.swing[17] = 0.0f; break;
      case 23: z.acc[5] = 0.9f; z.swing[5] = 0.0f; z.acc[9] = 0.85f; z.swing[9] = 0.0f; z.acc[13] = 0.8f; z.swing[13] = 0.0f; z.acc[17] = 0.75f; z.swing[17] = 0.0f; break;
      case 24: z.acc[9] = 0.9f; z.swing[9] = 0.0f; z.acc[17] = 0.8f; z.swing[17] = 0.0f; break;
      case 25: z.acc[6] = 0.9f; z.swing[6] = 0.0f; z.acc[11] = 0.8f; z.swing[11] = 0.0f; z.acc[16] = 0.7f; z.swing[16] = 0.0f; break;
      case 26: z.acc[8] = 0.9f; z.swing[8] = 0.0f; z.acc[15] = 0.8f; z.swing[15] = 0.0f; break;
      case 27: z.acc[9] = 0.9f; z.swing[9] = 0.0f; z.acc[17] = 0.8f; z.swing[17] = 0.0f; break;
      case 28: z.acc[5] = 0.9f; z.swing[5] = 0.0f; z.acc[9] = 0.85f; z.swing[9] = 0.0f; z.acc[13] = 0.8f; z.swing[13] = 0.0f; z.acc[17] = 0.75f; z.swing[17] = 0.0f; z.acc[21] = 0.7f; z.swing[21] = 0.0f; break;
      case 29: z.acc[6] = 0.9f; z.swing[6] = 0.0f; z.acc[11] = 0.8f; z.swing[11] = 0.0f; z.acc[16] = 0.7f; z.swing[16] = 0.0f; break;
      case 30: z.acc[8] = 0.9f; z.swing[8] = 0.0f; z.acc[15] = 0.8f; z.swing[15] = 0.0f; z.acc[22] = 0.7f; z.swing[22] = 0.0f; break;
      case 31: z.acc[9] = 0.9f; z.swing[9] = 0.0f; z.acc[17] = 0.8f; z.swing[17] = 0.0f; break;
      case 32: z.acc[9] = 0.9f; z.swing[9] = 0.0f; z.acc[17] = 0.8f; z.swing[17] = 0.0f; z.acc[25] = 0.7f; z.swing[25] = 0.0f; break;'''
# SoftClock3 left out: a generator (clicks on silence), the bench refuses it as an effect — an instrument, later.
MODULES = [
dict(upstream='Creature', prefix='awcre', mesures='§423',
  doc='a chain of up to 33 sine-slew stages: a soft, living distortion — its last knob goes from\n * inverted through dry to wet.',
  params=[('drive','Drive',0,1,0.26,0.01),('depth','Profondeur',0,1,0.26,0.01),('inv_wet','Inversé/Mélange',-1,1,1,0.01)],
  fields='float slew[2][102];',
  pre='''
    const float source = 1.0f - powf(1.0f - drive, 5.0f);
    int stages = (int)(depth * depth * 32.0f * sqrtf(overallscale)) + 1; if (stages > 101) stages = 101;
    const float wet = inv_wet;                     // upstream: C·2 − 1, its knob 0..1
    float dry = 1.0f - inv_wet; if (dry > 1.0f) dry = 1.0f;''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = x[c];
      for (int k = 0; k < stages; k++) { x[c] = (z.slew[c][k] + sinf(z.slew[c][k] - x[c]) * 0.5f) * source; z.slew[c][k] = x[c] * 0.5f; }
      if (stages % 2 > 0) x[c] = -x[c];
      x[c] = x[c] * wet + d * dry;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='LRConvolve3', prefix='awlrc', mesures='§423',
  doc='one channel shaped by the other: the carrier’s square root times the modulator’s level — a crude\n * cross-synthesis, mono out.',
  notes='As upstream, its peak memory never falls back (« Lissage » mixes in the loudest level heard so far).',
  params=[('smooth','Lissage',0,1,0,0.01),('channel','Porteuse',0,1,0,1,{'options':['Gauche','Droite']})],
  fields='float peak;',
  pre='''
    const float sm = smooth * smooth * smooth * smooth * (0.5f / overallscale);''',
  body='''
    float carrier = l, mod = fabsf(r);
    if (channel > 0.5f) { carrier = r; mod = fabsf(l); }
    if (z.peak < mod) z.peak = mod;
    mod = z.peak * sm + mod * (1.0f - sm);
    if (carrier > 0.0f && mod > 0.0f) carrier = sqrtf(carrier / mod) * mod;
    else if (carrier < 0.0f && mod > 0.0f) carrier = -sqrtf(-carrier / mod) * mod;
    l = r = carrier;'''),
dict(upstream='SideDull', prefix='awsdl', mesures='§423',
  doc='a low-pass on the side only: the stereo highs narrow, the mid is untouched.',
  notes='As upstream, its flip never flips: one filter only.',
  params=[('cutoff','Coupure',0,1,0,0.01)], fields='float iir;',
  pre='''
    const float amt = cutoff * cutoff * cutoff / overallscale;''',
  body='''
    const float mid = l + r;
    z.iir = z.iir * (1.0f - amt) + (l - r) * amt;
    const float side = z.iir;
    l = (mid + side) * 0.5f; r = (mid - side) * 0.5f;'''),
dict(upstream='Sidepass', prefix='awsdp', mesures='§423',
  doc='a high-pass on the side only: the stereo lows become mono, the mid is untouched.',
  notes='As upstream, its flip never flips: one filter only.',
  params=[('cutoff','Coupure',0,1,0,0.01)], fields='float iir;',
  pre='''
    const float amt = cutoff * cutoff * cutoff / overallscale;''',
  body='''
    const float mid = l + r;
    float side = l - r;
    z.iir = z.iir * (1.0f - amt) + side * amt;
    side -= z.iir;
    l = (mid + side) * 0.5f; r = (mid - side) * 0.5f;'''),
dict(upstream='ClipSoftly', prefix='awcls', mesures='§423', notes=MIXNOTE,
  doc='a sine clipper that slows down as it clips — softer than ClipOnly, one 44.1 kHz sample late.',
  params=[MIX], fields='float last[2], inter[2][17];', helpers=LATENCY,
  pre='''
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;''',
  body=mixed('''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float sp = fabsf(x[c]); sp = sp < 1.0f ? 1.0f : 1.0f / sp;
      float v = x[c] > 1.57079633f ? 1.57079633f : (x[c] < -1.57079633f ? -1.57079633f : x[c]);
      v = sinf(v) * 0.9549925859f;
      v = v * sp + z.last[c] * (1.0f - sp);
      x[c] = latency(v, z.last[c], z.inter[c], spacing);
    }
    l = x[0]; r = x[1];''')),
dict(upstream='SurgeTide', prefix='awsgt', mesures='§423',
  doc='a surge suppressor with a slow tide: a level follower of second order that subtracts the swell.',
  params=[('node','Nœud',0,1,0.5,0.01),('rate','Vitesse',0,1,0.3,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  fields='float chaseA, chaseB, chaseC;',
  pre='''
    const float attack = (rate + 0.1f) * 0.0005f / overallscale;
    const float decay = (rate + 0.001f) * 0.00005f / overallscale;''',
  body='''
    const float dl = l, dr = r;
    float il = l * 8.0f * node, ir = r * 8.0f * node;
    float sense = fabsf(il); if (fabsf(ir) > sense) sense = fabsf(ir);
    if (z.chaseC < sense) z.chaseA += attack;
    if (z.chaseC > sense) z.chaseA -= decay;
    if (z.chaseA > decay) z.chaseA = decay; if (z.chaseA < -attack) z.chaseA = -attack;
    z.chaseB += z.chaseA / overallscale;
    if (z.chaseB > decay) z.chaseB = decay; if (z.chaseB < -attack) z.chaseB = -attack;
    z.chaseC += z.chaseB / overallscale;
    if (z.chaseC > 1.0f) z.chaseC = 1.0f; if (z.chaseC < 0.0f) z.chaseC = 0.0f;
    l = dl - il * z.chaseC * node; r = dr - ir * z.chaseC * node;
    l = dl * (1.0f - dry_wet) + l * dry_wet; r = dr * (1.0f - dry_wet) + r * dry_wet;'''),
dict(upstream='Loud', prefix='awlod', mesures='§423',
  doc='a slew clipper that gets louder by refusing to let a wave turn fast near the top: pushed by\n * « Boost », it fattens and distorts.',
  params=[('boost','Boost',0,1,0,0.01),('output','Sortie',0,1,1,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  fields='float last[2];',
  helpers='''
static inline float loudSide(float x, float& last, float os) {
  float clamp = x - last;
  if (clamp > 0.0f) { float v = -(x - 1.0f) * 1.2566108f; v = v < 0.0f ? 0.0f : (v > 3.141527f ? 3.141527f : v); v = sinf(v) * os; if (clamp > v) clamp = v; }
  if (clamp < 0.0f) { float v = (x + 1.0f) * 1.2566108f; v = v < 0.0f ? 0.0f : (v > 3.141527f ? 3.141527f : v); v = -sinf(v) * os; if (clamp < v) clamp = v; }
  last = last + clamp;
  return last;
}''',
  pre='''
    const float b = powf(boost + 1.0f, 5.0f);''',
  body='''
    const float dl = l, dr = r;
    l = loudSide(l * b, z.last[0], overallscale);
    r = loudSide(r * b, z.last[1], overallscale);
    if (output < 1.0f) { l *= output; r *= output; }
    if (dry_wet < 1.0f) { l = dl * (1.0f - dry_wet) + l * dry_wet; r = dr * (1.0f - dry_wet) + r * dry_wet; }'''),
dict(upstream='uLawDecode', prefix='awuld', mesures='§423',
  doc='the µ-law expander: undoes uLawEncode — pair them around a lo-fi stage to hear its noise\n * shaped like a telephone’s.',
  params=[('gain','Gain',0,1,1,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  body='''
    const float dl = l, dr = r;
    l *= gain; r *= gain;
    l = l > 1.0f ? 1.0f : (l < -1.0f ? -1.0f : l);
    r = r > 1.0f ? 1.0f : (r < -1.0f ? -1.0f : r);
    l = l > 0.0f ? (powf(256.0f, l) - 1.0f) / 255.0f : (l < 0.0f ? -(powf(256.0f, -l) - 1.0f) / 255.0f : 0.0f);
    r = r > 0.0f ? (powf(256.0f, r) - 1.0f) / 255.0f : (r < 0.0f ? -(powf(256.0f, -r) - 1.0f) / 255.0f : 0.0f);
    if (dry_wet != 1.0f) { l = l * dry_wet + dl * (1.0f - dry_wet); r = r * dry_wet + dr * (1.0f - dry_wet); }'''),
dict(upstream='Overheads', prefix='awovh', mesures='§423',
  doc='a compressor for drum overheads that hears the slope over a short span: transients duck the\n * gain, « Netteté » sets the span.',
  params=[('compr','Compression',0,1,0,0.01),('sharp','Netteté',0,1,0.5,0.01),('dry_wet','Mélange',0,1,1,0.01)],
  fields='float buf[2][130]; float gain; int count;', clear='z.gain = 1.0f;',
  pre='''
    float trim = compr * compr * compr + 1.0f; trim *= trim;
    const int offset = (int)(powf(sharp, 7.0f) * 16.0f * overallscale) + 1;''',
  body='''
    const float dl = l, dr = r;
    l *= trim; r *= trim;
    z.count--; if (z.count < 0 || z.count > 128) z.count = 128;
    z.buf[0][z.count] = l; z.buf[1][z.count] = r;
    int at = z.count + offset; if (at > 128) at -= 129;
    float cl = sinf(fabsf(l - z.buf[0][at]) * (trim - 1.0f) * 64.0f);
    z.gain *= 1.0f - cl; z.gain += (1.0f - cl) * cl;
    cl = sinf(fabsf(r - z.buf[1][at]) * (trim - 1.0f) * 64.0f);
    z.gain *= 1.0f - cl; z.gain += (1.0f - cl) * cl;
    if (z.gain > 1.0f) z.gain = 1.0f; if (z.gain < 0.0f) z.gain = 0.0f;
    l *= z.gain; r *= z.gain;
    if (dry_wet != 1.0f) { l = l * dry_wet + dl * (1.0f - dry_wet); r = r * dry_wet + dr * (1.0f - dry_wet); }'''),
]
