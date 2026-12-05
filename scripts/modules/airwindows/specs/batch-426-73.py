_HELP = '''
static inline float dubDrive(float v, float drive) {
  // the grind: soft cubic folds, one per 0.6 of drive, then the rest
  const float glitch = 0.6f;
  float out = drive;
  while (out > glitch) { out -= glitch; v -= v * (fabsf(v) * glitch) * (fabsf(v) * glitch); v *= 1.0f + glitch; }
  v -= v * (fabsf(v) * out) * (fabsf(v) * out);
  return v * (1.0f + out);
}
static inline void dubBass(State::DubBass& d, float ata, int bflip, float randy, float clamp, float iirB, float altB, float iirC,
                           float altC, float bassGain, float hbFreq, float subGain, float sbFreq, float& head, float& sub) {
  if (ata > 0.0f) { if (d.wasNeg) d.subOct = !d.subOct; d.wasNeg = false; } else d.wasNeg = true;
  const float inv = 1.0f - randy; randy *= 0.5f;
  for (int k = 0; k < 22; k++) { d.iir[k] = (d.iir[k] * altB) + (ata * iirB); ata -= d.iir[k]; }
  const int b = bflip - 1;
  float* H = d.hb;
  H[b] += ata * bassGain;
  H[b] -= H[b] * H[b] * H[b] * hbFreq;
  H[b] = (H[0] * (b == 0 ? inv : randy)) + (H[1] * (b == 1 ? inv : randy)) + (H[2] * (b == 2 ? inv : randy));
  if (H[b] > 0.0f) H[b] -= clamp;
  if (H[b] < 0.0f) H[b] += clamp;
  float hbv = H[b];
  d.w = (d.w * altB) + (hbv * iirB); hbv -= d.w;
  d.x = (d.x * altB) + (hbv * iirB); hbv -= d.x;
  float sbv = hbv;
  d.y = (d.y * altC) + (sbv * iirC); sbv -= d.y;
  sbv = fabsf(sbv);
  if (!d.subOct) sbv = -sbv;
  float* S = d.sb;
  S[b] += sbv * subGain;
  S[b] -= S[b] * S[b] * S[b] * sbFreq;
  S[b] = (S[0] * (b == 0 ? inv : randy)) + (S[1] * (b == 1 ? inv : randy)) + (S[2] * (b == 2 ? inv : randy));
  if (S[b] > 0.0f) S[b] -= clamp;
  if (S[b] < 0.0f) S[b] += clamp;
  sbv = S[b];
  d.zz = (d.zz * altC) + (sbv * iirC); sbv -= d.zz;
  head = hbv; sub = sbv;
}
static inline float dubRand(unsigned int& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)s / 4294967295.0f; }
'''
_PARAMS = [('grind','Grain',0,1,0.9,0.01), ('grd_out','Grain sortie',0,1,0.5,0.01), ('xover','Coupure',0,1,0.74,0.01),
           ('bs_drive','Graves drive',0,1,1,0.01), ('bs_voice','Graves voix',0,1,0.95,0.01), ('bs_out','Graves sortie',0,1,0.5,0.01),
           ('sb_drive','Sub drive',0,1,0.2,0.01), ('sb_voice','Sub voix',0,1,0.2,0.01), ('sb_out','Sub sortie',0,1,0.5,0.01),
           ('dry_wet','Mélange',0,1,1,0.01)]
_PRE = '''
    const float driveone = (grind * 3.0f) * (grind * 3.0f);
    const float driveoutput = (grd_out * 2.0f) - 1.0f;
    const float iirAmount = ((xover * 0.33f) + 0.1f) / overallscale;
    const float bassGain = bs_drive * 0.1f;
    const float hbFreq = ((bs_voice * 0.1f) + 0.0001f) / overallscale;
    const float iirB = hbFreq / 44.1f, altB = 1.0f - iirB;
    const float bassOut = (bs_out * 2.0f) - 1.0f;
    const float subGain = sb_drive * 0.1f;
    const float sbFreq = ((sb_voice * 0.1f) + 0.0001f) / overallscale;
    const float iirC = sbFreq / 44.1f, altC = 1.0f - iirC;
    const float subOut = (sb_out * 2.0f) - 1.0f;
    if (z.rng == 0) z.rng = 2463534242u;
    if (z.bflip < 1 || z.bflip > 3) z.bflip = 1;'''
_SPLIT = '''
    float ata[2], v[2];
    const int f = z.flip ? 0 : 1;
    for (int c = 0; c < 2; c++) {
      float s = io[c];
      for (int k = 0; k < 3; k++) { float& d = z.drv[c][f][k]; d = (d * (1.0f - iirAmount)) + (s * iirAmount); s -= d; }
      ata[c] = io[c] - s;
      if (s > 1.0f) s = 1.0f; if (s < -1.0f) s = -1.0f;
      v[c] = dubDrive(s, driveone);
    }'''
_END = '''
    z.flip = !z.flip;
    z.bflip++; if (z.bflip < 1 || z.bflip > 3) z.bflip = 1;
    l = o[0]; r = o[1];'''
MODULES = [
dict(upstream='DubCenter', prefix='awdbc', mesures='§426',
  doc='DubCenter: DubSub on the centre — highs ground by soft folds, the lows of both sides together through a\n'
      ' * head-bump resonance and a sub-octave made of it, both added back to each side.',
  params=_PARAMS, helpers=_HELP,
  notes='Its slight randomness comes from a xorshift of its own.',
  fields='struct DubBass { float iir[22]; float hb[3], sb[3]; float w, x, y, zz; bool wasNeg, subOct; float lastHB, lastSB; }; float drv[2][2][3]; DubBass bass; float gate; unsigned int rng; bool flip; int bflip;',
  pre=_PRE, body='''
    float io[2] = {l, r};
    z.gate += fabsf((l + r) * 5.0f); z.gate -= 0.001f;
    if (z.gate > 1.0f) z.gate = 1.0f; if (z.gate < 0.0f) z.gate = 0.0f;
    const float clamp = (1.0f - z.gate) * 0.00001f;''' + _SPLIT + '''
    float head, sub;
    dubBass(z.bass, (ata[0] + ata[1]) * 0.5f, z.bflip, dubRand(z.rng) * 0.111f, clamp, iirB, altB, iirC, altC,
            bassGain, hbFreq, subGain, sbFreq, head, sub);
    float o[2];
    for (int c = 0; c < 2; c++) {
      float w = v[c] * driveoutput;
      w += (head + z.bass.lastHB) * bassOut;
      w += (sub + z.bass.lastSB) * subOut;
      o[c] = dry_wet != 1.0f ? (w * dry_wet) + (io[c] * (1.0f - dry_wet)) : w;
    }
    z.bass.lastHB = head; z.bass.lastSB = sub;''' + _END),
dict(upstream='DubSub', prefix='awdbs', mesures='§426',
  doc='DubSub: a bass enhancer — highs ground by soft folds, each side’s lows through a head-bump resonance and a\n'
      ' * sub-octave made of it, both added back.',
  params=_PARAMS, helpers=_HELP,
  notes='Its slight randomness comes from a xorshift of its own.',
  fields='struct DubBass { float iir[22]; float hb[3], sb[3]; float w, x, y, zz; bool wasNeg, subOct; float lastHB, lastSB; }; float drv[2][2][3]; DubBass bass[2]; float gate[2]; unsigned int rng; bool flip; int bflip;',
  pre=_PRE, body='''
    float io[2] = {l, r};
    float clamp[2];
    for (int c = 0; c < 2; c++) {
      z.gate[c] += fabsf(io[c] * 10.0f); z.gate[c] -= 0.001f;
      if (z.gate[c] > 1.0f) z.gate[c] = 1.0f; if (z.gate[c] < 0.0f) z.gate[c] = 0.0f;
      clamp[c] = (1.0f - z.gate[c]) * 0.00001f;
    }''' + _SPLIT + '''
    float o[2];
    for (int c = 0; c < 2; c++) {
      float head, sub;
      dubBass(z.bass[c], ata[c], z.bflip, dubRand(z.rng) * 0.111f, clamp[c], iirB, altB, iirC, altC,
              bassGain, hbFreq, subGain, sbFreq, head, sub);
      float w = v[c] * driveoutput;
      w += (head + z.bass[c].lastHB) * bassOut;
      w += (sub + z.bass[c].lastSB) * subOut;
      z.bass[c].lastHB = head; z.bass[c].lastSB = sub;
      o[c] = dry_wet != 1.0f ? (w * dry_wet) + (io[c] * (1.0f - dry_wet)) : w;
    }''' + _END),
]
