WET = ('dry_wet','Mélange',0,1,1,0.01)
CO2 = '''
// ClipOnly2: a clipper that only touches what goes over, softening the sample before and after, delayed by one
// 44.1 kHz sample.
static inline float co2(float x, float& last, float* mid, bool& pos, bool& neg, int spacing) {
  if (x > 4.0f) x = 4.0f; if (x < -4.0f) x = -4.0f;
  if (pos) { if (x < last) last = 0.7058208f + (x * 0.2609148f); else last = 0.2491717f + (last * 0.7390851f); }
  pos = false;
  if (x > 0.9549925859f) { pos = true; x = 0.7058208f + (last * 0.2609148f); }
  if (neg) { if (x > last) last = -0.7058208f + (x * 0.2609148f); else last = -0.2491717f + (last * 0.7390851f); }
  neg = false;
  if (x < -0.9549925859f) { neg = true; x = -0.7058208f + (last * 0.2609148f); }
  mid[spacing] = x;
  const float y = last;
  for (int k = spacing; k > 0; k--) mid[k - 1] = mid[k];
  last = mid[0];
  return y;
}'''
C8OUT = '''
// Console8 out: the sine encode twice around a fixed 24 kHz lowpass (TDF2, only above 49 kHz), the fader glided
// across the block.
static inline float c8Sin(float x) { return sinf(x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x)); }
static inline float c8Fix(float x, const float* f, float& s1, float& s2) {
  const float y = x * f[0] + s1;
  s1 = x * f[1] - y * f[3] + s2;
  s2 = x * f[2] - y * f[4];
  return y;
}'''
def c8out(up, prefix, reso, doc):
  return dict(upstream=up, prefix=prefix, mesures='§425', doc=doc,
    params=[('fader','Fader',0,1,0.5,0.01)], helpers=C8OUT,
    fields='float trimA, trimB, f[5], sL[2], sR[2];', clear='z.trimA = z.trimB = 0.5f;',
    notes='Its ultrasonic lowpass only runs above 49 kHz, as upstream: not at the card’s 48 or 44.1 kHz.',
    pre='''
    const bool hsr = s->rate > 49000.0f;
    { const float K = tanf(3.14159265f * (24000.0f / s->rate)); const float q = %s;
      const float norm = 1.0f / (1.0f + K / q + K * K);
      z.f[0] = K * K * norm; z.f[1] = 2.0f * z.f[0]; z.f[2] = z.f[0]; z.f[3] = 2.0f * (K * K - 1.0f) * norm; z.f[4] = (1.0f - K / q + K * K) * norm; }
    z.trimA = z.trimB; z.trimB = fader * 2.0f; int c8n = frames;''' % reso,
    body='''
    const float c8t = (float)c8n-- / (float)frames;
    const float trim = z.trimA * c8t + z.trimB * (1.0f - c8t);
    l = c8Sin(l * trim); r = c8Sin(r * trim);
    if (hsr) { l = c8Fix(l, z.f, z.sL[0], z.sL[1]); r = c8Fix(r, z.f, z.sR[0], z.sR[1]); }
    l = c8Sin(l * trim); r = c8Sin(r * trim);''')
MODULES = [
dict(upstream='ClipOnly2', prefix='awco2', mesures='§425',
  doc='a clipper that does nothing until the signal goes over −0.4 dB, and then only softens the\n * samples around the over — one 44.1 kHz sample of latency.',
  params=[WET], notes='Upstream has no control: « Mélange » is added (a module needs one); its dry is not delayed.',
  helpers=CO2, fields='float last[2], mid[2][17]; bool pos[2], neg[2];',
  pre='''
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;''',
  body='''
    const float dryL = l, dryR = r;
    l = co2(l, z.last[0], z.mid[0], z.pos[0], z.neg[0], spacing);
    r = co2(r, z.last[1], z.mid[1], z.pos[1], z.neg[1], spacing);
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''),
c8out('Console8ChannelOut', 'awc8co', '3.51333709f', 'the output of a Console8 channel: its fader into a sine, an ultrasonic lowpass, the sine again.'),
c8out('Console8SubOut', 'awc8so', '1.20361562f', 'the output of a Console8 submix: its fader into a sine, an ultrasonic lowpass, the sine again.'),
dict(upstream='Surge', prefix='awsrg', mesures='§425',
  doc='a compressor whose gain reduction is chased through four integrators — a surge that\n * swells and recedes rather than clamping.',
  params=[('surge','Surge',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float cA, cB, cC, cD;',
  notes='Its chase maximum starts each block at zero, as upstream.',
  pre='''
    float chaseMax = 0.0f;
    const float intensity = (1.0f - (1.0f - surge) * (1.0f - surge)) * 0.7f;
    const float attack = ((intensity + 0.1f) * 0.0005f) / overallscale;
    const float decay = ((intensity + 0.001f) * 0.00005f) / overallscale;''',
  body='''
    const float dryL = l, dryR = r;
    float xl = l * 8.0f * intensity, xr = r * 8.0f * intensity;
    float sense = fabsf(xl); if (fabsf(xr) > sense) sense = fabsf(xr);
    if (chaseMax < sense) z.cA += attack;
    if (chaseMax > sense) z.cA -= decay;
    if (z.cA > decay) z.cA = decay; if (z.cA < -attack) z.cA = -attack;
    z.cB += z.cA / overallscale; if (z.cB > decay) z.cB = decay; if (z.cB < -attack) z.cB = -attack;
    z.cC += z.cB / overallscale; if (z.cC > decay) z.cC = decay; if (z.cC < -attack) z.cC = -attack;
    z.cD += z.cC / overallscale; if (z.cD > 1.0f) z.cD = 1.0f; if (z.cD < 0.0f) z.cD = 0.0f;
    chaseMax = z.cA; if (chaseMax < z.cB) chaseMax = z.cB; if (chaseMax < z.cC) chaseMax = z.cC; if (chaseMax < z.cD) chaseMax = z.cD;
    xl = dryL - (xl * chaseMax * intensity); xr = dryR - (xr * chaseMax * intensity);
    l = dryL * (1.0f - dry_wet) + xl * dry_wet; r = dryR * (1.0f - dry_wet) + xr * dry_wet;'''),
]
