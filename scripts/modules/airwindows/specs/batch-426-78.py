MODULES = [
dict(upstream='ToTape5', prefix='awtt5', mesures='§426',
  doc='ToTape5: input drive, a softened high roll-off in three randomly blended rollers, a sine saturation, a head\n'
      ' * bump through a short allpass (Fatter), flutter, and 26 very slow highpasses taking out the subsonics.',
  params=[('louder','Plus fort',0,1,0.25,0.01), ('softer','Plus doux',0,1,0,0.01), ('fatter','Plus gras',0,1,0,0.01),
          ('flutter','Pleurage',0,1,0,0.01), ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='''float d[2][1000]; float e[2][1000]; float roll[2][3], bump[2][3]; float minBump[2]; float iir[2][26];
  float tmp[4]; int gcount, hcount, flip; float rateof, sweep, nextmax; uint32_t fpd[2];''',
  clear='z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u; z.nextmax = 0.5f; z.flip = 1;',
  pre='''
    const float fpOld = 0.618033988749894848f, trim = 0.211324865405187117f;
    const float inputgain = powf(louder + 1.0f, 3.0f);
    const float soft = softer * softer;
    const float tempRandy = 0.06f + (soft / 10.0f);
    const float roll = (1.0f - (soft * 0.45f)) / overallscale;
    float hb = fatter * fatter;
    const int maxdelay = (int)floorf(((hb + 0.3f) * 2.2f) * overallscale);
    hb *= fabsf(hb);
    const float hbFreq = 0.044f / overallscale;
    const float iirAmount = 0.000001f / overallscale, altAmount = 1.0f - iirAmount;
    const float iirHB = 0.0001f / overallscale, altHB = 1.0f - iirAmount;
    const float dep = flutter * flutter * overallscale;
    const float fluttertrim = 0.005f / overallscale, sweeptrim = (0.0006f * dep) / overallscale;
    const float newrate = 0.005f / overallscale, oldrate = 1.0f - newrate;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 26; k++) if (fabsf(z.iir[c][k]) < 1e-30f) z.iir[c][k] = 0.0f;''',
  body='''
    float io[2] = {l, r};
    const float dry[2] = {l, r};
    const float flr = (float)z.fpd[0] / 4294967295.0f;
    float randy = flr * tempRandy;
    const float invrandy = 1.0f - randy;
    randy /= 2.0f;
    if (z.gcount < 0 || z.gcount > 300) z.gcount = 300;
    int count = z.gcount;
    for (int c = 0; c < 2; c++) z.d[c][count + 301] = z.d[c][count] = io[c];
    z.gcount--;
    if (dep != 0.0f) {
      const float offset = (1.0f + sinf(z.sweep)) * dep;
      count += (int)floorf(offset);
      const float fr = offset - floorf(offset);
      for (int c = 0; c < 2; c++) {
        const float* D = z.d[c];
        io[c] = (D[count] * (1.0f - fr)) + (D[count + 1] * fr) - ((D[count + 2] * fr) * trim);
      }
      z.rateof = (z.nextmax * newrate) + (z.rateof * oldrate);
      z.sweep += z.rateof * fluttertrim;
      z.sweep += z.sweep * sweeptrim;
      if (z.sweep >= 6.28318531f) { z.sweep = 0.0f; z.nextmax = 0.02f + (flr * 0.98f); }
    }
    if (z.flip < 1 || z.flip > 3) z.flip = 1;
    const int a = z.flip - 1;
    for (int c = 0; c < 2; c++) {
      float v = io[c] * inputgain;
      float* R = z.roll[c]; float* B = z.bump[c];
      R[a] = (R[a] * (1.0f - roll)) + (v * roll);
      float sR = 0.0f, sB = 0.0f;
      for (int k = 0; k < 3; k++) { sR += (k == a ? invrandy : randy) * R[k]; }
      R[a] = sR;
      const float highs = v - R[a];
      B[a] += v * 0.05f;
      B[a] -= B[a] * B[a] * B[a] * hbFreq;
      for (int k = 0; k < 3; k++) { sB += (k == a ? invrandy : randy) * B[k]; }
      B[a] = sB;
      float sub = highs;
      float br = fabsf(sub) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
      br = 1.0f - cosf(br);
      if (sub > 0.0f) sub = br; else if (sub < 0.0f) sub = -br;
      v -= sub;
      br = fabsf(v); if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
      v = v > 0.0f ? br : (v < 0.0f ? -br : v);
      float head = B[0] + B[1] + B[2];
      int ap = z.hcount - 1;
      if (ap < 0 || ap > maxdelay) ap = maxdelay;
      head -= z.e[c][ap] * fpOld;
      z.e[c][z.hcount] = head;
      v *= fpOld;
      io[c] = v;
      z.tmp[c * 2] = head; z.tmp[c * 2 + 1] = sub;   // the allpass steps once both channels have written
    }
    z.hcount--; if (z.hcount < 0 || z.hcount > maxdelay) z.hcount = maxdelay;
    for (int c = 0; c < 2; c++) {
      float head = z.tmp[c * 2] + z.e[c][z.hcount];
      float sub = z.tmp[c * 2 + 1] - (head * (hb + z.minBump[c]));
      float t = io[c];
      z.minBump[c] = (z.minBump[c] * altHB) + (fabsf(io[c]) * iirHB);
      if (z.minBump[c] > 0.01f) z.minBump[c] = 0.01f;
      float* I = z.iir[c];
      for (int k = 0; k < 26; k++) { I[k] = (I[k] * altAmount) + (t * iirAmount); t -= I[k]; sub += I[k]; }
      float v = (io[c] - sub) * output;
      io[c] = (v * dry_wet) + (dry[c] * (1.0f - dry_wet));
      uint32_t& fp = z.fpd[c]; fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
    }
    z.flip++;
    l = io[0]; r = io[1];'''),
]
MODULES.append(
dict(upstream='ToTape6', prefix='awtt6', mesures='§426',
  doc='ToTape6: input in dB, flutter, a softened high roll-off, a head bump through a wide bandpass in the sine\n'
      ' * domain, the tape body the same way, Mojo saturation, the flutter\'s own difference added back (UnBox), and ADClip.',
  params=[('input','Entrée',0,1,0.5,0.01), ('soften','Adoucir',0,1,0.5,0.01), ('head_b','Bosse tête',0,1,0.5,0.01),
          ('flutter','Pleurage',0,1,0.5,0.01), ('output','Sortie',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='''float d[2][502]; float roll[2][2], bump[2][2]; float sb[2][2][2], si[2][2][2]; float last[2];
  int gcount; float rateof, sweep, nextmax; bool flip; uint32_t fpd[2];''',
  clear='z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u; z.rateof = 0.5f; z.sweep = 3.14159265f; z.nextmax = 0.5f;',
  helpers='''
static inline void tt6Coef(float* q, float f, float res) {
  const float K = tanf(3.14159265f * f);
  const float norm = 1.0f / (1.0f + K / res + K * K);
  q[0] = K / res * norm; q[1] = -q[0];
  q[2] = 2.0f * (K * K - 1.0f) * norm; q[3] = (1.0f - K / res + K * K) * norm;
}
static inline float tt6Bq(const float* q, float* s, float x) {   // bandpass, its middle term zero
  const float o = (x * q[0]) + s[0];
  s[0] = -(o * q[2]) + s[1];
  s[1] = (x * q[1]) - (o * q[3]);
  return o;
}
static inline float tt6Asin(float x) { x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x); return asinf(x); }
''',
  pre='''
    const float inputgain = powf(10.0f, ((input - 0.5f) * 24.0f) / 20.0f);
    const float soft = soften * soften;
    const float roll = (1.0f - (soft * 0.45f)) / overallscale;
    const float hbCtl = head_b * 0.25f * inputgain;
    const float hbFreq = 0.12f / overallscale;
    float qB[4], qT[4];
    tt6Coef(qB, 0.007f / overallscale, 0.0009f);
    tt6Coef(qT, 0.032f / overallscale, 0.0007f);
    const float dep = flutter * flutter * overallscale * 70.0f;
    const float fluttertrim = (0.0024f * flutter * flutter) / overallscale;
    const float outputgain = powf(10.0f, ((output - 0.5f) * 24.0f) / 20.0f);
    const float refclip = 0.99f, softness = 0.618033988749894848f;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 2; k++) for (int j = 0; j < 2; j++) {
      if (fabsf(z.sb[c][k][j]) < 1e-30f) z.sb[c][k][j] = 0.0f;
      if (fabsf(z.si[c][k][j]) < 1e-30f) z.si[c][k][j] = 0.0f;
    }''',
  body='''
    float io[2] = {l, r};
    const float dry[2] = {l, r};
    if (inputgain < 1.0f) { io[0] *= inputgain; io[1] *= inputgain; }
    const float flr = (float)z.fpd[0] / 4294967295.0f;
    if (z.gcount < 0 || z.gcount > 499) z.gcount = 499;
    z.d[0][z.gcount] = io[0]; z.d[1][z.gcount] = io[1];
    int count = z.gcount;
    if (dep != 0.0f) {
      const float offset = dep + (dep * z.rateof * z.rateof * sinf(z.sweep));
      count += (int)floorf(offset);
      const float fr = offset - floorf(offset);
      for (int c = 0; c < 2; c++) {
        const float* D = z.d[c];
        io[c] = (D[count - ((count > 499) ? 500 : 0)] * (1.0f - fr)) + (D[count + 1 - ((count + 1 > 499) ? 500 : 0)] * fr);
      }
      z.rateof = (z.rateof * (1.0f - fluttertrim)) + (z.nextmax * fluttertrim);
      z.sweep += z.rateof * fluttertrim;
      if (z.sweep >= 6.28318531f) { z.sweep -= 3.14159265f; z.nextmax = 0.24f + (flr * 0.74f); }
    }
    z.gcount--;
    const int a = z.flip ? 0 : 1;
    for (int c = 0; c < 2; c++) {
      const float vib = io[c];
      float v = vib;
      float& R = z.roll[c][a];
      R = (R * (1.0f - roll)) + (v * roll);
      const float highs = v - R;
      float& H = z.bump[c][a];
      H += v * 0.05f;
      H -= H * H * H * hbFreq;
      H = tt6Asin(tt6Bq(qB, z.sb[c][a], sinf(H)));
      v = tt6Asin(tt6Bq(qT, z.si[c][a], sinf(v)));
      const float ground = vib - v;
      if (inputgain > 1.0f) v *= inputgain;
      float sf = fabsf(highs) * 1.57079633f; if (sf > 1.57079633f) sf = 1.57079633f;
      sf = 1.0f - cosf(sf);
      if (highs > 0.0f) v -= sf; else if (highs < 0.0f) v += sf;
      const float sup = (1.0f - fabsf(v)) * 0.00013f;
      for (int k = 0; k < 2; k++) {
        float& B = z.bump[c][k];
        if (B > sup) B -= sup;
        if (B < -sup) B += sup;
      }
      v += (z.bump[c][0] + z.bump[c][1]) * hbCtl;
      v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
      const float mojo = powf(fabsf(v), 0.25f);
      if (mojo > 0.0f) v = sinf(v * mojo * 1.57079633f) / mojo;
      v += ground;
      v *= outputgain;
      float& L = z.last[c];
      if (L >= refclip) L = (v < refclip) ? (refclip * softness) + (v * (1.0f - softness)) : refclip;
      if (L <= -refclip) L = (v > -refclip) ? (-refclip * softness) + (v * (1.0f - softness)) : -refclip;
      if (v > refclip) v = (L < refclip) ? (refclip * softness) + (L * (1.0f - softness)) : refclip;
      if (v < -refclip) v = (L > -refclip) ? (-refclip * softness) + (L * (1.0f - softness)) : -refclip;
      L = v;
      v = v > refclip ? refclip : (v < -refclip ? -refclip : v);
      io[c] = (v * dry_wet) + (dry[c] * (1.0f - dry_wet));
      uint32_t& fp = z.fpd[c]; fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''))
TAPE_HELPERS = '''
static inline void ttCoef(float* q, float f, float res) {   // bandpass a0, a2, b1, b2 (a1 zero)
  const float K = tanf(3.14159265f * f);
  const float norm = 1.0f / (1.0f + K / res + K * K);
  q[0] = K / res * norm; q[1] = -q[0];
  q[2] = 2.0f * (K * K - 1.0f) * norm; q[3] = (1.0f - K / res + K * K) * norm;
}
static inline float ttBq(const float* q, float* s, float x) {
  const float o = (x * q[0]) + s[0];
  s[0] = -(o * q[2]) + s[1];
  s[1] = (x * q[1]) - (o * q[3]);
  return o;
}
static inline float ttDubly(float x) {   // upstream's mu-law of the highs
  x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
  const float m = logf(1.0f + (255.0f * fabsf(x))) / 2.40823996531f;
  return x > 0.0f ? m : (x < 0.0f ? -m : 0.0f);
}
static inline float ttClip2(float v, float& last, bool& wasPos, bool& wasNeg, float* inter, int spacing) {   // ClipOnly2
  v = v > 4.0f ? 4.0f : (v < -4.0f ? -4.0f : v);
  if (wasPos) { if (v < last) last = 0.7058208f + (v * 0.2609148f); else last = 0.2491717f + (last * 0.7390851f); }
  wasPos = false;
  if (v > 0.9549925859f) { wasPos = true; v = 0.7058208f + (last * 0.2609148f); }
  if (wasNeg) { if (v > last) last = -0.7058208f + (v * 0.2609148f); else last = -0.2491717f + (last * 0.7390851f); }
  wasNeg = false;
  if (v < -0.9549925859f) { wasNeg = true; v = -0.7058208f + (last * 0.2609148f); }
  inter[spacing] = v;
  v = last;
  for (int k = spacing; k > 0; k--) inter[k - 1] = inter[k];
  last = inter[0];
  return v;
}
'''
MODULES.append(
dict(upstream='ToTape7', prefix='awtt7', mesures='§426',
  doc='ToTape7: a mu-law encode of the highs, input drive, flutter on two sides that avoid each other, tape bias\n'
      ' * (slew limits and sticking), a high roll-off and a sine on the lows, a head bump through two bandpasses, the\n'
      ' * decode, and ClipOnly2.',
  params=[('enc_amt','Encodage',0,1,0.5,0.01), ('enc_freq','Fréq. enc.',0,1,0.5,0.01), ('tape_drv','Saturation',0,1,0.5,0.01),
          ('flutter','Pleurage',0,1,0.5,0.01), ('flut_spd','Vit. pleurage',0,1,0.5,0.01), ('bias','Biais',0,1,0.5,0.01),
          ('head_bmp','Bosse tête',0,1,0.5,0.01), ('head_frq','Fréq. bosse',0,1,0.5,0.01), ('dec_amt','Décodage',0,1,0.5,0.01),
          ('dec_freq','Fréq. déc.',0,1,0.5,0.01)],
  fields='''float enc[2]; float d[2][1002]; float sweep[2], nextmax[2]; int gcount; float gs[9][2];
  float mid[2], lowcut[2], hb[2]; float sA[2][2], sB[2][2]; float dec[2];
  float last[2]; float inter[2][16]; bool wasPos[2], wasNeg[2]; uint32_t fpd[2];''',
  clear='z.sweep[0] = z.sweep[1] = 3.14159265f; z.nextmax[0] = z.nextmax[1] = 0.5f; z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u;',
  helpers=TAPE_HELPERS,
  pre='''
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 15) spacing = 15;
    const float dubly = powf(enc_amt, 3.0f) * 0.105468f;
    const float encF = enc_freq / overallscale;
    const float midF = ((enc_freq * 0.618f) + 0.382f) / overallscale;
    const float inGain = powf(tape_drv * 2.0f, 2.0f);
    float flutDepth = powf(flutter, 6.0f) * overallscale * 50.0f; if (flutDepth > 498.0f) flutDepth = 498.0f;
    const float flutF = (0.02f * powf(flut_spd, 3.0f)) / overallscale;
    const float bs = (bias * 2.0f) - 1.0f;
    float under = (powf(bs, 4.0f) * 0.25f) / overallscale;
    float over = powf(1.0f - bs, 3.0f) / overallscale;
    if (bs > 0.0f) under = 0.0f;
    if (bs < 0.0f) over = 1.0f / overallscale;
    float thr[9];
    for (int k = 8; k >= 0; k--) { thr[k] = over; over *= 1.618033988749894848f; }
    const float hbDrive = (head_bmp * 0.1f) / overallscale, hbMix = head_bmp * 0.5f;
    const float hf = (((head_frq * head_frq) * 175.0f) + 25.0f) / s->rate;
    float qA[4], qB[4];
    ttCoef(qA, hf, 0.618033988749894848f);
    ttCoef(qB, hf * 0.9375f, 0.618033988749894848f);
    const float outly = powf(dec_amt, 3.0f) * 0.109744f;
    const float decF = dec_freq / overallscale;
    const float subF = (sinf(head_bmp * 3.14159265f) * 0.008f) / overallscale;
    const float hbK = 0.0618f / sqrtf(overallscale);
    for (int c = 0; c < 2; c++) for (int j = 0; j < 2; j++) {
      if (fabsf(z.sA[c][j]) < 1e-30f) z.sA[c][j] = 0.0f;
      if (fabsf(z.sB[c][j]) < 1e-30f) z.sB[c][j] = 0.0f;
    }''',
  body='''
    float io[2] = {l, r};
    if (dubly > 0.0f) for (int c = 0; c < 2; c++) {
      z.enc[c] = (z.enc[c] * (1.0f - encF)) + (io[c] * encF);
      io[c] += ttDubly(io[c] - z.enc[c]) * dubly;
    }
    io[0] *= inGain; io[1] *= inGain;
    if (flutDepth > 0.0f) {
      if (z.gcount < 0 || z.gcount > 999) z.gcount = 999;
      for (int c = 0; c < 2; c++) {
        z.d[c][z.gcount] = io[c];
        int count = z.gcount;
        const float offset = flutDepth + (flutDepth * sinf(z.sweep[c]));
        z.sweep[c] += z.nextmax[c] * flutF;
        if (z.sweep[c] > 6.28318531f) {
          z.sweep[c] -= 6.28318531f;
          uint32_t& fp = z.fpd[c];
          const float fa = 0.24f + ((float)fp / 4294967295.0f * 0.74f);
          fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
          const float fb = 0.24f + ((float)fp / 4294967295.0f * 0.74f);
          const float other = sinf(z.sweep[1 - c] + z.nextmax[1 - c]);
          z.nextmax[c] = (fabsf(fa - other) < fabsf(fb - other)) ? fa : fb;
        }
        count += (int)floorf(offset);
        const float fr = offset - floorf(offset);
        const float* D = z.d[c];
        io[c] = (D[count - ((count > 999) ? 1000 : 0)] * (1.0f - fr)) + (D[count + 1 - ((count + 1 > 999) ? 1000 : 0)] * fr);
      }
      z.gcount--;
    }
    if (fabsf(bs) > 0.001f) for (int k = 0; k < 9; k++) for (int c = 0; c < 2; c++) {
      float& g = z.gs[k][c];
      if (under > 0.0f) {
        const float stuck = fabsf(io[c] - (g / 0.975f)) / under;
        if (stuck < 1.0f) io[c] = (io[c] * stuck) + ((g / 0.975f) * (1.0f - stuck));
      }
      if ((io[c] - g) > thr[k]) io[c] = g + thr[k];
      if (-(io[c] - g) > thr[k]) io[c] = g - thr[k];
      g = io[c] * 0.975f;
    }
    for (int c = 0; c < 2; c++) {
      z.mid[c] = (z.mid[c] * (1.0f - midF)) + (io[c] * midF);
      float highs = io[c] - z.mid[c];
      float lows = z.mid[c];
      if (subF > 0.0f) { z.lowcut[c] = (z.lowcut[c] * (1.0f - subF)) + (lows * subF); lows -= z.lowcut[c]; }
      lows = lows > 1.57079633f ? 1.57079633f : (lows < -1.57079633f ? -1.57079633f : lows);
      lows = sinf(lows);
      float th = fabsf(highs) * 1.57079633f; if (th > 1.57079633f) th = 1.57079633f;
      th = 1.0f - cosf(th);
      if (highs < 0.0f) th = -th;
      highs -= th;
      float bump = 0.0f;
      if (hbMix > 0.0f) {
        z.hb[c] += lows * hbDrive;
        z.hb[c] -= z.hb[c] * z.hb[c] * z.hb[c] * hbK;
        bump = ttBq(qB, z.sB[c], ttBq(qA, z.sA[c], z.hb[c]));
      }
      float v = lows + highs + (bump * hbMix);
      if (outly > 0.0f) { z.dec[c] = (z.dec[c] * (1.0f - decF)) + (v * decF); v -= ttDubly(v - z.dec[c]) * outly; }
      io[c] = ttClip2(v, z.last[c], z.wasPos[c], z.wasNeg[c], z.inter[c], spacing);
    }
    l = io[0]; r = io[1];'''))
TAPE8_HELPERS = TAPE_HELPERS + '''
static inline float ttDubly2(float v, float& iir, float& avg, float& comp, float F, float k1, float k2, float amt) {
  iir = (iir * (1.0f - F)) + (v * F);
  float hp = ((v - iir) * k1) + avg;
  avg = (v - iir) * k2;
  hp = hp > 1.0f ? 1.0f : (hp < -1.0f ? -1.0f : hp);
  float d = fabsf(hp);
  if (d > 0.0f) {
    const float adj = logf(1.0f + (255.0f * d)) / 2.40823996531f;
    if (adj > 0.0f) d /= adj;
    comp = (comp * (1.0f - F)) + (d * F);
    v += (hp * comp) * amt;
  }
  return v;
}
'''
T8_FLUTTER_BIAS = MODULES[-1]['body'].split("    for (int c = 0; c < 2; c++) {\n      z.mid[c]")[0].split("    io[0] *= inGain; io[1] *= inGain;\n")[1]
T8_TONE = "    for (int c = 0; c < 2; c++) {\n      z.mid[c]" + MODULES[-1]['body'].split("    for (int c = 0; c < 2; c++) {\n      z.mid[c]")[1].split("      if (outly > 0.0f)")[0]
MODULES.append(
dict(upstream='ToTape8', prefix='awtt8', mesures='§426',
  doc='ToTape8: input drive, a companding encode of the highs (Tilt), flutter, tape bias, a high roll-off and a\n'
      ' * sine on the lows, a head bump through two bandpasses, the matching decode, output, and ClipOnly2.',
  params=[('input','Entrée',0,1,0.5,0.01), ('tilt','Inclinaison',0,1,0.5,0.01), ('shape','Forme',0,1,0.5,0.01),
          ('flutter','Pleurage',0,1,0.5,0.01), ('flut_spd','Vit. pleurage',0,1,0.5,0.01), ('bias','Biais',0,1,0.5,0.01),
          ('head_bmp','Bosse tête',0,1,0.5,0.01), ('head_frq','Fréq. bosse',0,1,0.5,0.01), ('output','Sortie',0,1,0.5,0.01)],
  fields='''float enc[2], encAvg[2], encComp[2], dec[2], decAvg[2], decComp[2]; float d[2][1002]; float sweep[2], nextmax[2];
  int gcount; float gs[9][2]; float mid[2], lowcut[2], hb[2]; float sA[2][2], sB[2][2];
  float last[2]; float inter[2][16]; bool wasPos[2], wasNeg[2]; uint32_t fpd[2];''',
  clear='''z.sweep[0] = z.sweep[1] = 3.14159265f; z.nextmax[0] = z.nextmax[1] = 0.5f; z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u;
  z.encComp[0] = z.encComp[1] = z.decComp[0] = z.decComp[1] = 1.0f;''',
  helpers=TAPE8_HELPERS,
  pre='''
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 15) spacing = 15;
    const float inGain = powf(input * 2.0f, 2.0f);
    const float dublyAmt = tilt * 2.0f;
    float outlyAmt = (1.0f - tilt) * -2.0f; if (outlyAmt < -1.0f) outlyAmt = -1.0f;
    const float encF = (1.0f - shape) / overallscale, decF = shape / overallscale;
    const float midF = ((shape * 0.618f) + 0.382f) / overallscale;
    float flutDepth = powf(flutter, 6.0f) * overallscale * 50.0f; if (flutDepth > 498.0f) flutDepth = 498.0f;
    const float flutF = (0.02f * powf(flut_spd, 3.0f)) / overallscale;
    const float bs = (bias * 2.0f) - 1.0f;
    float under = (powf(bs, 4.0f) * 0.25f) / overallscale;
    float over = powf(1.0f - bs, 3.0f) / overallscale;
    if (bs > 0.0f) under = 0.0f;
    if (bs < 0.0f) over = 1.0f / overallscale;
    float thr[9];
    for (int k = 8; k >= 0; k--) { thr[k] = over; over *= 1.618033988749894848f; }
    const float hbDrive = (head_bmp * 0.1f) / overallscale, hbMix = head_bmp * 0.5f;
    const float subF = (sinf(head_bmp * 3.14159265f) * 0.008f) / overallscale;
    const float hf = (((head_frq * head_frq) * 175.0f) + 25.0f) / s->rate;
    float qA[4], qB[4];
    ttCoef(qA, hf, 0.618033988749894848f);
    ttCoef(qB, hf * 0.9375f, 0.618033988749894848f);
    const float outGain = output * 2.0f;
    const float hbK = 0.0618f / sqrtf(overallscale);
    for (int c = 0; c < 2; c++) for (int j = 0; j < 2; j++) {
      if (fabsf(z.sA[c][j]) < 1e-30f) z.sA[c][j] = 0.0f;
      if (fabsf(z.sB[c][j]) < 1e-30f) z.sB[c][j] = 0.0f;
    }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) io[c] = ttDubly2(io[c] * inGain, z.enc[c], z.encAvg[c], z.encComp[c], encF, 2.848f, 1.152f, dublyAmt);
''' + T8_FLUTTER_BIAS + T8_TONE + '''      v = ttDubly2(v, z.dec[c], z.decAvg[c], z.decComp[c], decF, 2.628f, 1.372f, outlyAmt);
      io[c] = ttClip2(v * outGain, z.last[c], z.wasPos[c], z.wasNeg[c], z.inter[c], spacing);
    }
    l = io[0]; r = io[1];'''))
T9 = dict(MODULES[-1])
T9.update(upstream='ToTape9', prefix='awtt9',
  doc='ToTape9: ToTape8 with hysteresis, the highs darkened by slew around a polynomial saturation instead of\n'
      ' * the roll-off and the sine, the head bump on everything, and ClipOnly3 (a noisy, slew-aware clip).',
  fields='''float enc[2], encAvg[2], encComp[2], dec[2], decAvg[2], decComp[2]; float d[2][1002]; float sweep[2], nextmax[2];
  int gcount; float gs[9][2]; float hys[2]; float av[2][5][32], po[2][5][32]; float lastDark[2]; int avgPos; float hb[2];
  float sA[2][2], sB[2][2]; float last[2]; float inter[2][18]; float slew[2][34]; bool wasPos[2], wasNeg[2]; uint32_t fpd[2];''',
  helpers=TAPE8_HELPERS + '''
static inline float tt9Dark(float (*a)[32], float v, int slewsing, int pos) {   // the averages of 32, 16, 8, 4, 2
  static const int N[5] = {32, 16, 8, 4, 2};
  for (int k = 0; k < 5; k++) if (slewsing > N[k] - 1) {
    a[k][pos % N[k]] = v;
    float s = 0.0f; for (int x = 0; x < N[k]; x++) s += a[k][x];
    v = s / N[k];
  }
  return v;
}
''')
p = T9['pre']
p = p.replace("    const float midF = ((shape * 0.618f) + 0.382f) / overallscale;\n", "")
p = p.replace("    const float subF = (sinf(head_bmp * 3.14159265f) * 0.008f) / overallscale;\n",
  "    int slewsing = (int)floorf(overallscale * 2.0f); if (slewsing < 2) slewsing = 2; if (slewsing > 32) slewsing = 32;\n")
T9['pre'] = p
b = T9['body']
head, rest = b.split("    for (int c = 0; c < 2; c++) {\n      z.mid[c]")
T9['body'] = head + '''    if (z.avgPos > 31) z.avgPos = 0;
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      const float ah = (1.0f - fabsf(v)) * (1.0f - fabsf(v)) * 0.012f;
      float h = z.hys[c] + (v * fabsf(v)); h = h > 0.011449f ? 0.011449f : (h < -0.011449f ? -0.011449f : h);
      z.hys[c] = h * 0.999f;
      v += z.hys[c] * ah;
      float dark = tt9Dark(z.av[c], v, slewsing, z.avgPos);
      float as = fabsf(z.lastDark[c] - v) * 0.12f * overallscale; if (as > 1.0f) as = 1.0f;
      as = 1.0f - (1.0f - as * 1.0f - as);   // upstream's, as written: twice the slew
      v = (v * (1.0f - as)) + (dark * as);
      z.lastDark[c] = dark;
      v = v > 2.305929007734908f ? 2.305929007734908f : (v < -2.305929007734908f ? -2.305929007734908f : v);
      const float a2 = v * v; float e = v * a2;
      v -= e / 6.0f; e *= a2; v += e / 69.0f; e *= a2; v -= e / 2530.08f; e *= a2; v += e / 224985.6f; e *= a2; v -= e / 9979200.0f;
      dark = tt9Dark(z.po[c], v, slewsing, z.avgPos);
      v = (v * (1.0f - as)) + (dark * as);
      float bump = 0.0f;
      if (hbMix > 0.0f) {
        z.hb[c] += v * hbDrive;
        z.hb[c] -= z.hb[c] * z.hb[c] * z.hb[c] * hbK;
        bump = ttBq(qB, z.sB[c], ttBq(qA, z.sA[c], z.hb[c]));
      }
      v += bump * hbMix;
      v = ttDubly2(v, z.dec[c], z.decAvg[c], z.decComp[c], decF, 2.628f, 1.372f, outlyAmt) * outGain;
      // ClipOnly3
      const float noise = 1.0f - (((float)z.fpd[c] / 4294967295.0f) * 0.076f);
      float& L = z.last[c];
      if (z.wasPos[c]) { if (v < L) L = (0.9085097f * noise) + (v * (1.0f - noise)); else L = 0.94f; }
      z.wasPos[c] = false;
      if (v > 0.9085097f) { z.wasPos[c] = true; v = (0.9085097f * noise) + (L * (1.0f - noise)); }
      if (z.wasNeg[c]) { if (v > L) L = (-0.9085097f * noise) + (v * (1.0f - noise)); else L = -0.94f; }
      z.wasNeg[c] = false;
      if (v < -0.9085097f) { z.wasNeg[c] = true; v = (-0.9085097f * noise) + (L * (1.0f - noise)); }
      float* S = z.slew[c]; float* I = z.inter[c];
      S[spacing * 2] = fabsf(L - v);
      for (int x = spacing * 2; x > 0; x--) S[x - 1] = S[x];
      I[spacing] = v; v = L;
      for (int x = spacing; x > 0; x--) I[x - 1] = I[x];
      L = I[0];
      if (z.wasPos[c] || z.wasNeg[c]) { for (int x = spacing; x > 0; x--) L += I[x]; L /= spacing; }
      float fs = 0.0f; for (int x = spacing * 2; x >= 0; x--) if (fs < S[x]) fs = S[x];
      const float pc = 0.94f / (1.0f + (fs * 1.3986013f));
      v = v > pc ? pc : (v < -pc ? -pc : v);
      io[c] = v;
      uint32_t& fp = z.fpd[c]; fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
    }
    z.avgPos++;
    l = io[0]; r = io[1];'''
MODULES.append(T9)
