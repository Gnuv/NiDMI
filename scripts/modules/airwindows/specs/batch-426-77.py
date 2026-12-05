MODULES = [
dict(upstream='Noise', prefix='awnse', mesures='§426',
  doc='Noise: a noise that follows the input — its level opens a lowpass (HighCut) that a surge holds and lets\n'
      ' * fall (Decay); a pseudo-random centring force shapes its lows (LowCut, LShape), Distance softens it.',
  params=[('high_cut','Coupe haut',0,1,0.5,0.01), ('low_cut','Coupe bas',0,1,0.5,0.01), ('l_shape','Forme bas',0,1,0.5,0.01),
          ('decay','Déclin',0,1,1,0.01), ('distance','Distance',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float nA[2], nB[2], nC[2], rA[2], rB[2], surge[2]; float b[2][10]; uint32_t fpd[2]; int position, quadratic; bool flip[2], filterflip;',
  family='other', clear='z.position = 99999999; z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u;',
  helpers='''
static inline int32_t nseSq(int32_t x) { return (int32_t)((uint32_t)x * (uint32_t)x); }  // upstream's int wraps
''',
  pre='''
    static const int16_t DCUT[38] = {3, 3, 5, 7, 11, 13, 17, 19, 23, 27, 31, 53, 71, 113, 131, 173, 191, 233, 293, 311,
      373, 419, 431, 479, 541, 593, 613, 673, 719, 733, 797, 839, 907, 971, 1013, 1031, 1087, 1091};
    const float target = high_cut * 3.5f;
    const float rumble = target * 0.005f;
    int lc = (int)floorf(l_shape * 38.0f);
    const int dcut = lc > 37 ? 1151 : DCUT[lc < 0 ? 0 : lc];
    const int lowcut = (int)floorf(low_cut * 22.0f) + 1;
    float decayK = 0.001f - ((1.0f - powf(1.0f - decay, 3.0f)) * 0.001f);
    if (decayK == 0.001f) decayK = 0.1f;
    const float wet = dry_wet * 0.01f;
    float scale = (distance * 9.0f) + 1.0f;
    float g = scale, fk[10];
    for (int k = 0; k < 10; k++) { if (g > 1.0f) { fk[k] = 1.0f; g -= 1.0f; } else { fk[k] = g; g = 0.0f; } }
    for (int k = 0; k < 10; k++) fk[k] /= scale;''',
  body='''
    float io[2] = {l, r};
    float co[2], inv[2];
    for (int c = 0; c < 2; c++) {
      const float a = fabsf(io[c]);
      const float rn = (float)z.fpd[c] / 4294967295.0f;
      if (z.surge[c] < a) { z.surge[c] += rn * (a - z.surge[c]); if (z.surge[c] > 1.0f) z.surge[c] = 1.0f; }
      else { z.surge[c] -= rn * (z.surge[c] - a) * decayK; if (z.surge[c] < 0.0f) z.surge[c] = 0.0f; }
      const float t = target * z.surge[c];
      co[c] = t * t * t * t * t; if (co[c] > 1.0f) co[c] = 1.0f;
      inv[c] = 1.0f - co[c];
      z.flip[c] = !z.flip[c];
    }
    z.filterflip = !z.filterflip;
    z.quadratic -= 1;
    if (z.quadratic < 0) {
      z.position += 1;
      int32_t q = nseSq(z.position) % 170003;
      q = nseSq(q) % 17011;
      q = nseSq(q) % dcut;
      q = nseSq(q) % lowcut;
      z.quadratic = q;
      for (int c = 0; c < 2; c++) z.flip[c] = z.nA[c] < 0.0f;
    }
    for (int c = 0; c < 2; c++) {
      uint32_t& fp = z.fpd[c];
      fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
      const float rn = (float)fp / 4294967295.0f;
      if (z.flip[c]) z.nA[c] += rn; else z.nA[c] -= rn;
      float v;
      if (z.filterflip) { z.nB[c] = (z.nB[c] * inv[c]) + (z.nA[c] * co[c]); v = z.nB[c] + z.nC[c]; z.rA[c] = (z.rA[c] * (1.0f - rumble)) + (v * rumble); }
      else { z.nC[c] = (z.nC[c] * inv[c]) + (z.nA[c] * co[c]); v = z.nB[c] + z.nC[c]; z.rB[c] = (z.rB[c] * (1.0f - rumble)) + (v * rumble); }
      v -= (z.rA[c] + z.rB[c]);
      v *= (1.0f - rumble);
      v = (v * wet) + (io[c] * (1.0f - wet));
      float* B = z.b[c];
      for (int k = 9; k > 0; k--) B[k] = B[k - 1];
      B[0] = v;
      float acc = 0.0f;
      for (int k = 0; k < 10; k++) acc += B[k] * fk[k];
      io[c] = acc;
    }
    l = io[0]; r = io[1];'''),
]
MODULES.append(
dict(upstream='TakeCare', prefix='awtkc', mesures='§426',
  doc='TakeCare: a reverb of nine vibrating delay lines per side, three by three crossed, run at a lower rate\n'
      ' * (Derez, stepped to the left of centre, smooth to the right) — Speed and Rando move them, Depth sets how far,\n'
      ' * Regen feeds back, Buffer sets their length.',
  params=[('speed','Vitesse',0,1,0.15,0.01), ('rando','Hasard',0,1,0.5,0.01), ('depth','Profondeur',0,1,0.5,0.01),
          ('regen','Réinjection',0,1,0.5,0.01), ('derez','Dérés.',0,1,0.5,0.01), ('buffer','Tampon',0,1,0.5,0.01),
          ('output','Sortie',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its lines hold 13 000 samples (upstream: 32 767), Buffer scaled to them: 0.94 MB instead of 2.4 (the card refuses a module over 1 MB).',
  fields='''float a[2][9][13005]; int cc[2][9]; float f3[2][3]; float avg[2];
  float bz[2][9]; float cyc; float rotate, oldfpd, vibDepth, derezA, outA, wetA; int buf; bool init;
  float lastS[2]; bool wasPos[2], wasNeg[2]; uint32_t fpd[2];''',
  clear='''for (int c = 0; c < 2; c++) for (int k = 0; k < 9; k++) z.cc[c][k] = 1;
  z.cyc = 1.0f; z.oldfpd = 0.4294967295f; z.buf = 8192; z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u;''',
  helpers='''
static inline int tcStep(int c, int buf) { c++; return (c < 0 || c > buf) ? 0 : c; }
static inline float tcRead(const float* a, int c, float m, int buf) {
  const float fr = m - floorf(m);
  const float p = c + m, p1 = p + 1.0f;
  return (a[(int)(p - ((p > buf) ? buf + 1 : 0))] * (1.0f - fr)) + (a[(int)(p1 - ((p1 > buf) ? buf + 1 : 0))] * fr);
}
static inline float tcClip(float v, float& last, bool& wasPos, bool& wasNeg) {
  v = v < -4.0f ? -4.0f : (v > 4.0f ? 4.0f : v);
  if (wasPos) { if (v < last) last = 0.79f + (v * 0.2f); else last = 0.2f + (last * 0.79f); }
  wasPos = false;
  if (v > 0.99f) { wasPos = true; v = 0.79f + (last * 0.2f); }
  if (wasNeg) { if (v > last) last = -0.79f + (v * 0.2f); else last = -0.2f + (last * 0.79f); }
  wasNeg = false;
  if (v < -0.99f) { wasNeg = true; v = -0.79f + (last * 0.2f); }
  last = v;
  return v;
}
''',
  pre='''
    const float vibSpeed = powf(speed, 5.0f) * 0.1f;
    const float vibRandom = powf(rando, 3.0f) * 0.99f;
    const float targetDepth = depth * depth * 0.5f;
    const float reg3n = regen * 0.0625f;
    float derezB = derez * 2.0f;
    bool stepped = true;
    if (derezB > 1.0f) { stepped = false; derezB = 1.0f - (derezB - 1.0f); }
    derezB = derezB / overallscale; derezB = derezB < 0.0005f ? 0.0005f : (derezB > 1.0f ? 1.0f : derezB);
    const int bezFraction = (int)(1.0f / derezB);
    float bezTrim = (float)bezFraction / (bezFraction + 1.0f);
    if (stepped) { derezB = 1.0f / bezFraction; bezTrim = 1.0f - (derezB * bezTrim); }
    else { derezB /= (2.0f / powf(overallscale, 0.5f - ((overallscale - 1.0f) * 0.0375f))); bezTrim = 1.0f - powf(derezB * 0.5f, 1.0f / (derezB * 0.5f)); }
    const int targetBuf = (int)(powf(buffer, 3.0f) * 12744.0f) + 256;
    const float wetB = 1.0f - ((1.0f - dry_wet) * (1.0f - dry_wet));
    if (!z.init) { z.derezA = derezB; z.outA = output; z.wetA = wetB; z.init = true; }
    const float derezA = z.derezA, outA = z.outA, wetA = z.wetA;
    z.derezA = derezB; z.outA = output; z.wetA = wetB;''',
  body='''
    const float tm = (float)(frames - 1 - i) / (float)frames;
    const float dz = (derezA * tm) + (derezB * (1.0f - tm));
    const float gain = (outA * tm) + (output * (1.0f - tm));
    const float wet = (wetA * tm) + (wetB * (1.0f - tm));
    float io[2] = {l, r};
    const float dry[2] = {l, r};
    for (int c = 0; c < 2; c++) { uint32_t& fp = z.fpd[c]; fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5; }
    // bz per side: Samp, In, AvgInSamp, A, B, C, AvgOutSamp
    z.cyc += dz;
    for (int c = 0; c < 2; c++) { z.bz[c][0] += (io[c] + z.bz[c][1]) * dz; z.bz[c][1] = io[c]; }
    if (z.cyc > 1.0f) {
      if (stepped) z.cyc = 0.0f; else z.cyc -= 1.0f;
      float v[2];
      for (int c = 0; c < 2; c++) { v[c] = (z.bz[c][0] + z.bz[c][2]) * 0.5f; z.bz[c][2] = z.bz[c][0]; }
      z.rotate += z.oldfpd * vibSpeed;
      if (z.rotate > 6.28318531f) { z.rotate -= 6.28318531f; z.oldfpd = (1.0f - vibRandom) + (((float)z.fpd[0] * 0.000000000618f) * vibRandom); }
      z.vibDepth = (z.vibDepth * 0.99f) + (targetDepth * 0.01f);
      if (z.buf < targetBuf) z.buf++;
      if (z.buf > targetBuf) z.buf--;
      const int buf = z.buf;
      float m[9];
      for (int k = 0; k < 9; k++) m[k] = (sinf(z.rotate + (0.34906585f * k)) + 1.0f) * z.vibDepth * buf;
      for (int c = 0; c < 2; c++) { float x = v[c] * 0.5f; x = x < -1.57079633f ? -1.57079633f : (x > 1.57079633f ? 1.57079633f : x); v[c] = sinf(x); }
      // the lines, upstream's letters: L A..I = a[0][0..8], R A..I = a[1][0..8]; m by letter
      float (*L)[13005] = z.a[0]; float (*R)[13005] = z.a[1]; int* cl = z.cc[0]; int* cr = z.cc[1];
      #define TC_FB(x) ((x) * reg3n < -3.14159265f ? -3.14159265f : ((x) * reg3n > 3.14159265f ? 3.14159265f : (x) * reg3n))
      L[0][cl[0]] = v[0] + TC_FB(z.f3[0][0]); L[1][cl[1]] = v[0] + TC_FB(z.f3[0][1]); L[2][cl[2]] = v[0] + TC_FB(z.f3[0][2]);
      R[2][cr[2]] = v[1] + TC_FB(z.f3[1][0]); R[5][cr[5]] = v[1] + TC_FB(z.f3[1][1]); R[8][cr[8]] = v[1] + TC_FB(z.f3[1][2]);
      #undef TC_FB
      cl[0] = tcStep(cl[0], buf); cl[1] = tcStep(cl[1], buf); cl[2] = tcStep(cl[2], buf);
      cr[2] = tcStep(cr[2], buf); cr[5] = tcStep(cr[5], buf); cr[8] = tcStep(cr[8], buf);
      const float oAL = tcRead(L[0], cl[0], m[0], buf), oBL = tcRead(L[1], cl[1], m[1], buf), oCL = tcRead(L[2], cl[2], m[2], buf);
      const float oCR = tcRead(R[2], cr[2], m[2], buf), oFR = tcRead(R[5], cr[5], m[5], buf), oIR = tcRead(R[8], cr[8], m[8], buf);
      L[3][cl[3]] = ((oBL + oCL) * -2.0f) + oAL; L[4][cl[4]] = ((oAL + oCL) * -2.0f) + oBL; L[5][cl[5]] = ((oAL + oBL) * -2.0f) + oCL;
      R[1][cr[1]] = ((oFR + oIR) * -2.0f) + oCR; R[4][cr[4]] = ((oCR + oIR) * -2.0f) + oFR; R[7][cr[7]] = ((oCR + oFR) * -2.0f) + oIR;
      cl[3] = tcStep(cl[3], buf); cl[4] = tcStep(cl[4], buf); cl[5] = tcStep(cl[5], buf);
      cr[1] = tcStep(cr[1], buf); cr[4] = tcStep(cr[4], buf); cr[7] = tcStep(cr[7], buf);
      const float oDL = tcRead(L[3], cl[3], m[3], buf), oEL = tcRead(L[4], cl[4], m[4], buf), oFL = tcRead(L[5], cl[5], m[5], buf);
      const float oBR = tcRead(R[1], cr[1], m[1], buf), oER = tcRead(R[4], cr[4], m[4], buf), oHR = tcRead(R[7], cr[7], m[7], buf);
      L[6][cl[6]] = ((oEL + oFL) * -2.0f) + oDL; L[7][cl[7]] = ((oDL + oFL) * -2.0f) + oEL; L[8][cl[8]] = ((oDL + oEL) * -2.0f) + oFL;
      R[0][cr[0]] = ((oER + oHR) * -2.0f) + oBR; R[3][cr[3]] = ((oBR + oHR) * -2.0f) + oER; R[6][cr[6]] = ((oBR + oER) * -2.0f) + oHR;
      cl[6] = tcStep(cl[6], buf); cl[7] = tcStep(cl[7], buf); cl[8] = tcStep(cl[8], buf);
      cr[0] = tcStep(cr[0], buf); cr[3] = tcStep(cr[3], buf); cr[6] = tcStep(cr[6], buf);
      const float oGL = tcRead(L[6], cl[6], m[6], buf), oHL = tcRead(L[7], cl[7], m[7], buf), oIL = tcRead(L[8], cl[8], m[8], buf);
      const float oAR = tcRead(R[0], cr[0], m[0], buf), oDR = tcRead(R[3], cr[3], m[3], buf), oGR = tcRead(R[6], cr[6], m[6], buf);
      const float fL = ((oGR + oHR) * -2.0f) + oIR, fR = ((oAL + oDL) * -2.0f) + oGL;
      z.f3[0][0] = z.f3[0][1] = z.f3[0][2] = fL;
      z.f3[1][0] = z.f3[1][1] = z.f3[1][2] = fR;
      v[0] = (oGL + oHL + oIL) * 0.03125f;
      v[1] = (oAR + oDR + oGR) * 0.03125f;
      for (int c = 0; c < 2; c++) {
        z.f3[c][0] = (z.f3[c][0] * 3.0f + fabsf(z.avg[c])) * 0.25f; z.avg[c] = z.f3[c][0];
        v[c] = tcClip(v[c], z.lastS[c], z.wasPos[c], z.wasNeg[c]);
        v[c] = asinf(v[c] * 0.7f);
        float* B = z.bz[c];
        B[5] = B[4]; B[4] = B[3]; B[3] = v[c]; B[0] = 0.0f;
      }
    }
    const float X = z.cyc * bezTrim;
    for (int c = 0; c < 2; c++) {
      float* B = z.bz[c];
      const float CB = (B[5] * (1.0f - X)) + (B[4] * X);
      const float BA = (B[4] * (1.0f - X)) + (B[3] * X);
      const float CBA = (B[4] + (CB * (1.0f - X)) + (BA * X)) * -0.25f;
      float v = CBA + B[6]; B[6] = CBA;
      v *= gain;
      io[c] = (v * wet) + (dry[c] * (1.0f - wet));
    }
    l = io[0]; r = io[1];'''))
MODULES.append(
dict(upstream='Elation', prefix='awelt', mesures='§426',
  doc='Elation: a drive into two alternating compressors, a 33-tap nonlinear voicing (Personality) and two\n'
      ' * more compressors behind it.',
  params=[('dry_wet','Mélange',0,1,1,0.01), ('persona','Caractère',0,1,0.3333333,0.01),
          ('drive','Saturation',0,1,0.3333333,0.01), ('output','Sortie',0,1,1,0.01)],
  fields='float comp[2][4]; float prev[2][2]; float b[2][34]; float last[2]; bool flip; uint32_t fpd[2];',
  clear='for (int c = 0; c < 2; c++) for (int k = 0; k < 4; k++) z.comp[c][k] = 1.0f; z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u;',
  helpers='''
static inline float eltComp(float v, float& prev, float& cA, float& cB, bool flip, float thr, float rec) {
  const float ab = fabsf(v);
  float t = ab > prev ? prev : ab;
  if (t > 2.0f) { cA = (cA + (1.0f / t)) / 2.0f; cB = (cB + (1.0f / t)) / 2.0f; }
  float& k = flip ? cA : cB;
  v *= k; t *= k;
  if (t > thr) k = (k + k + (thr / t)) / 3.0f;
  else if (k < 1.0f) { const float x = (1.0f - k) * rec; const float x2 = x * x; k += x2 * x2 * x2 * x; }
  prev = ab;
  return v;
}
''',
  pre='''
    static const float K1[34] = {0, 0.25867935358656502f, -0.11509367290253694f, 0.06709853575891785f, -0.01871006356851681f,
      0.00794797957360465f, 0.01956921817394220f, -0.01682120257195205f, 0.03401069039824205f, -0.02369950268232634f,
      0.03477071178117132f, -0.02024369717958201f, 0.02819087729102172f, -0.01147946743141303f, 0.01894777011468867f,
      -0.00301370330346873f, 0.01067147835815486f, 0.00402715397506384f, 0.00502221703392005f, 0.00808788533308497f,
      0.00232696588842683f, 0.00943950821324531f, 0.00193709517200834f, 0.00899713952612659f, 0.00280584331659089f,
      0.00780381001954970f, 0.00400370310490333f, 0.00661527728186928f, 0.00496545526864518f, 0.00580728820997532f,
      0.00549309984725666f, 0.00542194777529239f, 0.00565992080998939f, 0.00532121562846656f};
    static const float K2[34] = {0, -0.00045755657070112f, 0.00017494270657228f, -0.00058913102597723f, 0.00003387358004645f,
      -0.00044224784691203f, -0.00006718936750076f, -0.00032857446292230f, -0.00013634182872897f, -0.00023112685751657f,
      -0.00018029792231600f, -0.00017337813374202f, -0.00021438538665420f, -0.00014424066034649f, -0.00021549146262408f,
      -0.00013527460148394f, -0.00020960689910868f, -0.00014421582712470f, -0.00019805767015024f, -0.00016095444141931f,
      -0.00018384470981829f, -0.00017098987347593f, -0.00018151995939591f, -0.00017385835059948f, -0.00017742164162470f,
      -0.00018002500755708f, -0.00017471691087957f, -0.00018137323370347f, -0.00017681872601767f, -0.00018186220389790f,
      -0.00017722985399075f, -0.00018486900185338f, -0.00018005824393118f, -0.00018643189636216f};
    // upstream subtracts b[k] * (K1 + K2 * |b[k]|) for each tap (its signs folded into the tables)
    float sq = persona * 3.0f; if (sq > 1.0f) sq *= sq; sq = sqrtf(sq);
    float ind = drive * 3.0f;
    const float thr = (6.0f - ind) / 6.0f, rec = ind / 32.0f;
    if (ind > 1.0f) ind *= ind;
    ind *= (1.0f + (0.226f * sq));''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float dry = io[c];
      float v = eltComp(dry * ind, z.prev[c][0], z.comp[c][0], z.comp[c][1], z.flip, thr, rec);
      if (sq > 0.0f) {
        float* B = z.b[c];
        for (int k = 33; k > 0; k--) B[k] = B[k - 1];
        B[0] = v * sq;
        for (int k = 1; k < 34; k++) v -= B[k] * (K1[k] + (K2[k] * fabsf(B[k])));
      }
      v = eltComp(v, z.prev[c][1], z.comp[c][2], z.comp[c][3], z.flip, thr, rec);
      const float randy = ((float)z.fpd[c] / 4294967295.0f) * 0.054f;
      const float o = ((((v * (1.0f - randy)) + (z.last[c] * randy)) * dry_wet) + (dry * (1.0f - dry_wet))) * output;
      z.last[c] = v;
      io[c] = o;
      uint32_t& fp = z.fpd[c]; fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
    }
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''))
MODULES.append(
dict(upstream='FatEQ', prefix='awfeq', mesures='§426',
  doc='FatEQ: three pear filters split the signal into four bands, six times over, each band saturated (above\n'
      ' * centre) or softened (below) by its own level, then ClipOnly2.',
  params=[('high','Aigus',0,1,0.5,0.01), ('h_mid','Haut-médium',0,1,0.5,0.01), ('l_mid','Bas-médium',0,1,0.5,0.01),
          ('bass','Graves',0,1,0.5,0.01), ('output','Sortie',0,1,1,0.01)],
  fields='float pr[3][2][6][2]; float last[2]; float inter[2][16]; bool wasPos[2], wasNeg[2];',
  helpers='''
static inline float feqPear(float* p, float x, float f) {
  const float slew = ((x - p[0]) + p[1]) * f * 0.5f;
  p[0] = (f * x) + ((1.0f - f) * (p[0] + p[1]));
  p[1] = slew;
  return p[0];
}
static inline float feqSat(float x, float lev) {
  float alt = x;
  if (lev > 1.0f) {
    alt = x * 1.57079633f; alt = alt > 1.57079633f ? 1.57079633f : (alt < -1.57079633f ? -1.57079633f : alt);
    const float X = alt * alt; float t = alt * X;
    alt -= t / 6.0f; t *= X; alt += t / 120.0f; t *= X; alt -= t / 5040.0f; t *= X; alt += t / 362880.0f; t *= X; alt -= t / 39916800.0f;
  }
  if (lev < 1.0f) {
    alt = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
    const float pol = alt; const float X = x * alt; float t = X;
    alt = t / 2.0f; t *= X; alt -= t / 24.0f; t *= X; alt += t / 720.0f; t *= X; alt -= t / 40320.0f; t *= X; alt += t / 3628800.0f;
    if (pol < 0.0f) alt = -alt;
  }
  const float d = fabsf(lev - 1.0f);
  return (x * (1.0f - d)) + (alt * d);
}
''',
  pre='''
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 15) spacing = 15;
    float top = high * 2.0f; if (top < 1.0f) top = sqrtf(top);
    float lv[3] = {h_mid * 2.0f, l_mid * 2.0f, bass * 2.0f};
    for (int k = 0; k < 3; k++) if (lv[k] < 1.0f) lv[k] = sqrtf(lv[k]);
    const float ff = sqrtf(overallscale) + (overallscale * 0.5f);
    const float fq[3] = {powf(0.564f, ff + 0.85f), powf(0.564f, ff + 4.1f), powf(0.564f, ff + 7.1f)};
    for (int k = 0; k < 3; k++) for (int c = 0; c < 2; c++) for (int x = 0; x < 6; x++) for (int j = 0; j < 2; j++)
      if (fabsf(z.pr[k][c][x][j]) < 1e-30f) z.pr[k][c][x][j] = 0.0f;''',
  body='''
    float io[2] = {l, r};
    for (int x = 0; x < 6; x++) {
      float bA[2], bB[2], bC[2];
      for (int c = 0; c < 2; c++) {
        bA[c] = feqPear(z.pr[0][c][x], io[c], fq[0]);
        io[c] -= bA[c];
        bB[c] = feqPear(z.pr[1][c][x], bA[c], fq[1]);
        bA[c] -= bB[c];
        bC[c] = feqPear(z.pr[2][c][x], bB[c], fq[2]);
        bB[c] -= bC[c];
      }
      for (int c = 0; c < 2; c++) {
        io[c] = feqSat(io[c], top);
        io[c] += feqSat(bA[c], lv[0]);
        io[c] += feqSat(bB[c], lv[1]);
        io[c] += feqSat(bC[c], lv[2]);
      }
    }
    for (int c = 0; c < 2; c++) {
      float v = io[c] * output;
      v = v > 4.0f ? 4.0f : (v < -4.0f ? -4.0f : v);
      float& last = z.last[c];
      if (z.wasPos[c]) { if (v < last) last = 0.7058208f + (v * 0.2609148f); else last = 0.2491717f + (last * 0.7390851f); }
      z.wasPos[c] = false;
      if (v > 0.9549925859f) { z.wasPos[c] = true; v = 0.7058208f + (last * 0.2609148f); }
      if (z.wasNeg[c]) { if (v > last) last = -0.7058208f + (v * 0.2609148f); else last = -0.2491717f + (last * 0.7390851f); }
      z.wasNeg[c] = false;
      if (v < -0.9549925859f) { z.wasNeg[c] = true; v = -0.7058208f + (last * 0.2609148f); }
      float* I = z.inter[c];
      I[spacing] = v;
      v = last;
      for (int k = spacing; k > 0; k--) I[k - 1] = I[k];
      last = I[0];
      io[c] = v;
    }
    l = io[0]; r = io[1];'''))
