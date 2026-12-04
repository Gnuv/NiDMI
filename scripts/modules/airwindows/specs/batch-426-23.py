CRYH = '''
static constexpr float CRY[23] = {
  0.38856694371895023f, -0.17469488984546111f, 0.11643521461774288f, -0.08874416268268183f, 0.07222999223073785f,
  -0.06103207678880003f, 0.05277389277465404f, -0.04631144388636078f, 0.04102721072495113f, -0.03656047655964371f,
  0.03268677450573373f, -0.02926012259262895f, 0.02618257163789973f, -0.02338568277879992f, 0.02082142324645262f,
  -0.01845525966656259f, 0.01626113504980445f, -0.01422084088669267f, 0.01231993595709338f, -0.01054774630451013f,
  0.00889548162355088f, -0.00735749099304526f, 0.00592812350468000f};
static constexpr float CRYN[23] = {
  0.14001177830115491f, -0.05204541941091459f, -0.01193121216518472f, 0.05867502375036486f, -0.08519974113692971f,
  0.09230674983449150f, -0.08487342372497046f, 0.06976851898821038f, -0.05337974329110802f, 0.03990914278458497f,
  -0.03090433934018759f, 0.02585223214266682f, -0.02326667039588473f, 0.02167067760829789f, -0.02013392273267951f,
  0.01833038930966512f, -0.01631893218593511f, 0.01427828125219885f, -0.01233991521342998f, 0.01054774630542346f,
  -0.00889548162263755f, 0.00735749099395860f, -0.00592812350376666f};'''
DCH = '''
static inline float fmx(float a, float b) { return a > b ? a : b; }
static inline float fmn(float a, float b) { return a < b ? a : b; }
static inline int wrapIdx(int i, int n) { return i % n; }'''
MODULES = [
dict(upstream='Crystal', prefix='awcry', mesures='§426',
  doc='Crystal: the « Character » convolution of a console (23 taps whose weights follow the level, « Personnalité »\n'
      ' * how much), then a sine overdrive above « Dureté », and a tiny random blend with the previous sample (a fuzz\n'
      ' * of the highs; xorshift here, the dither of the original).',
  params=[('hardness','Dureté',0,1,0.7,0.01), ('personal','Personnalité',0,1,1,0.01), ('drive','Drive',0,3,1,0.01),
          ('output','Sortie',0,1,1,0.01)],
  helpers=CRYH,
  fields='float b[2][24]; float last[2]; uint32_t seed[2];',
  pre='''
    const float th = hardness;
    const float breakup = (1.0f - (th / 2.0f)) * 3.14159265f;
    float sq = personal; if (sq > 1.0f) sq *= sq; sq = sqrtf(sq);
    float ind = drive; if (ind > 1.0f) ind *= ind; ind *= (1.0f - (0.1695f * sq));
    const float hard = th < 1.0f ? 1.0f / (1.0f - th) : 1.0e20f;
    if (!z.seed[0]) { z.seed[0] = 0x9E3779B9u; z.seed[1] = 0x7F4A7C15u; }''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = io[c] * ind;
      if (sq > 0.0f) {
        float* b = z.b[c];
        for (int i = 23; i > 0; i--) b[i] = b[i - 1];
        b[0] = v * sq;
        for (int i = 1; i < 24; i++) v += b[i] * (CRY[i - 1] + (CRYN[i - 1] * fabsf(b[i])));
      }
      if (fabsf(v) > th) {
        float br = (fabsf(v) - th) * hard; if (br > breakup) br = breakup;
        br = sinf(br) / hard;
        v = v > 0.0f ? br + th : -(br + th);
      }
      uint32_t x = z.seed[c]; x ^= x << 13; x ^= x >> 17; x ^= x << 5; z.seed[c] = x;
      const float randy = ((float)x / 4294967295.0f) * 0.022f;
      const float o = ((v * (1.0f - randy)) + (z.last[c] * randy)) * output;
      z.last[c] = v;
      io[c] = o;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='ZAcidLowpass', prefix='awzal', mesures='§426',
  doc='ZAcidLowpass: an « undersampling » lowpass — the signal averaged over each period of « Coupure » and rebuilt by a\n'
      ' * Bézier curve (« Fonte » mixes in the raw sample at each point) —, « Sous » the lowpassed part, « Sur » the rest;\n'
      ' * then a drive into a fifth-power soft clip between two 15.5 kHz lowpasses. Every control glided across the block.',
  params=[('cutoff','Coupure',0,1,0.5,0.01), ('over','Sur',0,1,0,0.01), ('under','Sous',0,1,1,0.01),
          ('meltdown','Fonte',0,1,0,0.01), ('drive','Drive',0,1,0.1,0.01), ('output','Sortie',0,1,1,0.01)],
  fields='float bz[11]; float iir[2]; float bE[15], bF[15]; float cA, cB, oA, oB, uA, uB, mA, mB, iA, iB, tA, tB; bool init;',
  pre='''
    z.cA = z.cB; z.cB = powf(cutoff, 3.0f) / overallscale;
    z.cB /= (2.0f / powf(overallscale, 0.5f - ((overallscale - 1.0f) * 0.0375f)));
    if (z.cB < 0.0001f) z.cB = 0.0001f; if (z.cB > 1.0f) z.cB = 1.0f;
    z.oA = z.oB; z.oB = over; z.uA = z.uB; z.uB = under; z.mA = z.mB; z.mB = meltdown;
    z.iA = z.iB; z.iB = drive * 10.0f; z.iB *= z.iB; z.iB *= z.iB;
    z.tA = z.tB; z.tB = output;
    if (!z.init) { z.cA = z.cB; z.oA = z.oB; z.uA = z.uB; z.mA = z.mB; z.iA = z.iB; z.tA = z.tB; z.bz[10] = 1.0f; z.init = true; }
    const float iirAmt = 0.00069f / overallscale;
    {
      float f = 15500.0f / s->rate; if (f > 0.45f) f = 0.45f;
      const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / 0.935f + K * K);
      z.bE[2] = K * K * norm; z.bE[3] = 2.0f * z.bE[2]; z.bE[4] = z.bE[2];
      z.bE[5] = 2.0f * (K * K - 1.0f) * norm; z.bE[6] = (1.0f - K / 0.935f + K * K) * norm;
      for (int x = 2; x < 7; x++) z.bF[x] = z.bE[x];
    }
    int n = frames;''',
  body='''
    enum { AL, AR, BL, BR, CL, CR, DL, DR, SL, SR, CY };
    const float t = (float)n-- / frames;
    const float cut = (z.cA * t) + (z.cB * (1.0f - t)), ov = (z.oA * t) + (z.oB * (1.0f - t));
    const float un = (z.uA * t) + (z.uB * (1.0f - t)), me = (z.mA * t) + (z.mB * (1.0f - t));
    const float it = (z.iA * t) + (z.iB * (1.0f - t)), ot = (z.tA * t) + (z.tB * (1.0f - t));
    const float acidTrim = 1.0f - powf(cut * 0.5f, 1.0f / (cut * 0.5f));
    float* bz = z.bz;
    bz[CY] += cut; bz[SL] += l * cut; bz[SR] += r * cut;
    if (bz[CY] > 1.0f) {
      bz[CY] -= 1.0f;
      bz[DL] = bz[CL]; bz[CL] = bz[BL]; bz[BL] = bz[AL]; bz[AL] = (bz[SL] * (1.0f - me)) + (l * me);
      bz[DR] = bz[CR]; bz[CR] = bz[BR]; bz[BR] = bz[AR]; bz[AR] = (bz[SR] * (1.0f - me)) + (r * me);
    }
    const float X = bz[CY] * acidTrim, Y = 1.0f - X;
    const float midL = (bz[DL] * Y * Y * Y) + (bz[CL] * 3.0f * Y * Y * X) + (bz[BL] * 3.0f * Y * X * X) + (bz[AL] * X * X * X);
    const float midR = (bz[DR] * Y * Y * Y) + (bz[CR] * 3.0f * Y * Y * X) + (bz[BR] * 3.0f * Y * X * X) + (bz[AR] * X * X * X);
    float io[2] = {(midL * un) + ((l - midL) * ov), (midR * un) + ((r - midR) * ov)};
    for (int c = 0; c < 2; c++) {
      float v = io[c];
      if (it != 1.0f) v *= it;
      if (fabsf(z.iir[c]) < 1.18e-37f) z.iir[c] = 0.0f;
      z.iir[c] = (z.iir[c] * (1.0f - iirAmt)) + (v * iirAmt);
      v -= z.iir[c];
      float* e = z.bE + 7 + c * 4;
      float o = z.bE[2] * v + z.bE[3] * e[0] + z.bE[4] * e[1] - z.bE[5] * e[2] - z.bE[6] * e[3];
      e[1] = e[0]; e[0] = v; e[3] = e[2]; e[2] = o; v = o;
      if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
      v -= v * v * v * v * v * 0.1768f;
      float* f = z.bF + 7 + c * 4;
      o = z.bF[2] * v + z.bF[3] * f[0] + z.bF[4] * f[1] - z.bF[5] * f[2] - z.bF[6] * f[3];
      f[1] = f[0]; f[0] = v; f[3] = f[2]; f[2] = o; v = o;
      if (ot != 1.0f) v *= ot;
      io[c] = v;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='DeCrackle', prefix='awdcr', mesures='§426',
  doc='DeCrackle: a vinyl declicker — a click is a peak above the rectified program (« Seuil »), seen in a window\n'
      ' * (« Fenêtre », the delay of the effect) and replaced by a six-pole lowpassed copy (« Filtre »); « Surface »\n'
      ' * also smooths the quiet surface noise. At Mélange 0, the clicks alone. A window under two samples is held at one\n'
      ' * (the original indexed before its buffers there).',
  params=[('filter','Filtre',0,1,0.5,0.01), ('window','Fenêtre',0,1,0.5,0.01), ('threshold','Seuil',0,1,0.5,0.01),
          ('surface','Surface',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers=DCH,
  fields='float aA[2][1605], aB[2][1605], aC[1605]; int cnt; float iS[2][6], iAn[2][6], iC[6]; float tg[2], ck[2], prev[2], po[2];',
  pre='''
    const int offset = (int)(overallscale * 1.1f);
    const float maxH = overallscale;
    const float fOut = powf((filter * 0.618f) + 0.1f, 2.0f) / overallscale;
    const float fRef = powf(((1.0f - window) * 0.618f) + 0.1f, 2.0f) / overallscale;
    const float iirCut = (powf(1.0f - window, 2.0f) * 0.2f) / overallscale;
    int adj = (int)(window * (200.0f * overallscale)) - 2;
    if (adj > 1599) adj = 1599; if (adj < 1) adj = 1;
    const int len = adj + 1;
    const int halfTrig = (int)(fmn(0.5f + powf(window, 3.0f), 0.999f) * adj);
    const int halfRaw = adj / 2;
    const float th = powf(threshold * 0.618f, 2.0f) - 0.1f;
    const float surf = (1.0f - powf(1.0f - surface, 3.0f)) * 0.9f;''',
  body='''
    const float d[2] = {l, r};
    float bez[2];
    for (int c = 0; c < 2; c++) {
      z.prev[c] = d[c];
      float b = d[c];
      for (int x = 0; x < 6; x++) {
        z.iAn[c][x] = (z.iAn[c][x] * (1.0f - fOut)) + ((b - z.iS[c][x]) * fOut);
        b = ((z.iS[c][x] + (z.iAn[c][x] * fOut)) * (1.0f - fOut)) + (b * fOut);
        z.iS[c][x] = ((z.iS[c][x] + (z.iAn[c][x] * fOut)) * (1.0f - fOut)) + (b * fOut);
      }
      bez[c] = b;
    }
    float rect = fabsf(l * r * 64.0f);
    for (int x = 0; x < 6; x++) {
      rect = fabsf((z.iC[x] * (1.0f - fRef)) + (rect * fRef));
      z.iC[x] = (z.iC[x] * (1.0f - fRef)) + (rect * fRef);
    }
    if (z.cnt < 0 || z.cnt > adj) z.cnt = 0;
    z.aA[0][z.cnt] = l; z.aA[1][z.cnt] = r; z.aB[0][z.cnt] = bez[0]; z.aB[1][z.cnt] = bez[1]; z.aC[z.cnt] = rect;
    z.cnt++; if (z.cnt > adj) z.cnt = 0;
    const float nearV = rect, farV = z.aC[z.cnt];
    float pv[2], ov[2], ob[2], tr[2], dc[2];
    for (int c = 0; c < 2; c++) {
      pv[c] = z.aA[c][wrapIdx(z.cnt + halfRaw + offset, len)];
      ov[c] = z.aA[c][wrapIdx(z.cnt + halfRaw, len)];
      ob[c] = z.aB[c][wrapIdx(z.cnt + halfRaw, len)];
      tr[c] = z.aA[c][wrapIdx(z.cnt + halfTrig, len)];
      dc[c] = powf(fmx((fabsf(tr[c]) - th) - fmx(nearV, farV), 0.0f) * 16.0f, 3.0f);
      z.tg[c] = fmx(z.tg[c] - iirCut, 0.0f);
    }
    for (int c = 0; c < 2; c++) {
      if (dc[c] > z.tg[c]) z.tg[c] = fmn(dc[c], maxH);
      if (dc[1 - c] * 0.618f > z.tg[c]) z.tg[c] = fmn(dc[1 - c] * 0.618f, maxH);
    }
    const float recVol = fmx(fmx(nearV, farV), fmx(pv[0], pv[1])) + 0.001f;
    const float gate = fmx(surf - (recVol * surf * 4.0f), 0.0f);
    float io[2];
    for (int c = 0; c < 2; c++) {
      z.ck[c] = fmn(z.ck[c] + iirCut, z.tg[c]);
      const float k = fmn(z.ck[c], 1.0f);
      float v = (ob[c] * k) + (ov[c] * (1.0f - k));
      if (dry_wet < 1.0f && dry_wet > 0.0f) v = (v * dry_wet) + (ov[c] * (1.0f - dry_wet));
      if (dry_wet == 0.0f) v = ov[c] - v;
      const float sf = sinf(fmn((fabsf(ov[c] - pv[c]) / recVol) * surf, 3.14159265f)) * 0.5f;
      if (surf > 0.0f && dry_wet > 0.0f) {
        v = (z.po[c] * sf) + (v * (1.0f - sf));
        v = (z.po[c] * gate) + (v * (1.0f - gate));
        z.po[c] = (z.po[c] * gate) + (v * (1.0f - gate));
      }
      io[c] = v;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='TapeDelay', prefix='awtpd', mesures='§426',
  doc='TapeDelay: a delay of up to a second whose length « chases » the setting a sample at a time (the pitch bend\n'
      ' * of a tape machine), its repeats thinned (« Maigre/Gras » below 0) or thickened (above) by an average of up to 32\n'
      ' * prime taps. Heavy: 352 KB of PSRAM. The repeat is held within ±2 (the original, in integers, wrapped around).',
  params=[('dry','Direct',0,1,1,0.01), ('wet','Écho',0,1,0,0.01), ('delay','Retard',0,1,0.5,0.01),
          ('feedback','Réinjection',0,1.3,0,0.01), ('lean_fat','Maigre/Gras',-1,1,1,0.01), ('depth','Prises',3,32,3,1)],
  fields='int tp[2][258]; float d[2][44100]; int gc, dl, mx, chase;',
  pre='''
    static constexpr int TAPS[31] = {1, 2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73,
                                     79, 83, 89, 97, 101, 103, 107, 109, 113};
    const float dryG = dry * dry, wetG = wet * wet;
    const int target = (int)(44000.0f * delay);
    const float fatwet = fabsf(lean_fat);
    int fat = (int)lrintf(depth); if (fat < 3) fat = 3; if (fat > 32) fat = 32;''',
  body='''
    if (z.gc < 0 || z.gc > 128) z.gc = 128;
    const int cn = z.gc;
    if (z.dl < 0 || z.dl > z.mx) z.dl = z.mx;
    float io[2] = {l, r}, store[2];
    for (int c = 0; c < 2; c++) {
      float sum = io[c] + (z.d[c][z.dl] * feedback);
      if (sum > 2.0f) sum = 2.0f; if (sum < -2.0f) sum = -2.0f;
      int tot = (int)(sum * 8388608.0f);
      z.tp[c][cn + 128] = z.tp[c][cn] = tot;
      if (fat == 32) tot += z.tp[c][cn + 127];
      for (int i = (fat < 32 ? fat : 32) - 1; i >= 1; i--) tot += z.tp[c][cn + TAPS[i - 1]];
      float ft = (float)(tot / fat + 1) / 8388608.0f * fatwet;
      store[c] = lean_fat < 0.0f ? sum - ft : (sum * (1.0f - fatwet)) + ft;
    }
    z.chase += z.mx > target ? z.mx - target : target - z.mx;
    if (z.chase > 9000) {
      if (z.mx > target) {
        z.d[0][z.dl] = store[0]; z.d[1][z.dl] = store[1];
        z.mx -= 1; z.dl -= 1; if (z.dl < 0) z.dl = z.mx;
        z.d[0][z.dl] = store[0]; z.d[1][z.dl] = store[1];
      }
      if (z.mx < target) {
        z.mx += 1; z.dl += 1; if (z.dl > z.mx) z.dl = 0;
        z.d[0][z.dl] = store[0]; z.d[1][z.dl] = store[1];
      }
      z.chase = 0;
    } else { z.d[0][z.dl] = store[0]; z.d[1][z.dl] = store[1]; }
    z.gc--;
    z.dl--;
    if (z.dl < 0 || z.dl > z.mx) z.dl = z.mx;
    l = (l * dryG) + (z.d[0][z.dl] * wetG);
    r = (r * dryG) + (z.d[1][z.dl] * wetG);'''),
]
