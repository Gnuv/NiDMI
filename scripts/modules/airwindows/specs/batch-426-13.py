AIR = '''
// Airwindows' "air" treble restoration (Chorus, Vibrato): an odd/even split of the slew.
static inline float airOne(float x, float& prev, float& even, float& odd, bool flip, float amt) {
  float f = prev - x;
  if (flip) { even += f; odd -= f; f = even; } else { odd += f; even -= f; f = odd; }
  odd = (odd - ((odd - even) / 256.0f)) / 1.0001f;
  even = (even - ((even - odd) / 256.0f)) / 1.0001f;
  prev = x;
  return x + f * amt;
}'''
MODULES = [
dict(upstream='Coils2', prefix='awcoi2', mesures='§426',
  doc='Coils2: the saturation of a transformer core — what a bandpass leaves behind, lowpassed, saturated with\n * hysteresis, added back; « Cheapness » the smaller core.',
  params=[('saturate','Saturation',0,1,0,0.01), ('cheap','Bon marché',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float bA[2][2], bB[2][2], hyst[2];',
  pre='''
    float dist = (1.0f - saturate) * (1.0f - saturate); if (dist < 0.0001f) dist = 0.0001f;
    const float fA = 600.0f / s->rate, qA = 0.01f + (cheap * cheap * 0.5f);
    const float iirAmt = qA / overallscale;
    float K = tanf(3.14159265f * fA), norm = 1.0f / (1.0f + K / qA + K * K);
    const float a2 = K / qA * norm, a4 = -a2, a5 = 2.0f * (K * K - 1.0f) * norm, a6 = (1.0f - K / qA + K * K) * norm;
    const float fB = (21890.0f - (qA * 890.0f)) / s->rate, qB = 0.89f;
    K = tanf(3.14159265f * fB); norm = 1.0f / (1.0f + K / qB + K * K);
    const float b2 = K * K * norm, b3 = 2.0f * b2, b4 = b2, b5 = 2.0f * (K * K - 1.0f) * norm, b6 = (1.0f - K / qB + K * K) * norm;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c]; float x = d;
      if (fA < 0.49999f) {
        const float t = (x * a2) + z.bA[c][0];
        z.bA[c][0] = -(t * a5) + z.bA[c][1];
        z.bA[c][1] = (x * a4) - (t * a6);
        x = t;
      }
      float diff = (d - x) / dist;
      if (fB < 0.49999f) {
        const float t = (diff * b2) + z.bB[c][0];
        z.bB[c][0] = (diff * b3) - (t * b5) + z.bB[c][1];
        z.bB[c][1] = (diff * b4) - (t * b6);
        diff = t;
      }
      float& h = z.hyst[c];
      h = (h * (1.0f - iirAmt)) + (diff * iirAmt);
      if (fabsf(h) < 1.18e-37f) h = 0.0f; else diff -= h;
      diff = diff > 1.571f ? 1.571f : (diff < -1.571f ? -1.571f : diff);
      h = h > 1.571f ? 1.571f : (h < -1.571f ? -1.571f : h);
      x += (sinf(diff) - sinf(h)) * dist;
      io[c] = dry_wet != 1.0f ? (x * dry_wet) + (d * (1.0f - dry_wet)) : x;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='uLawEncode', prefix='awulen', mesures='§426',
  doc='uLawEncode: the µ-law encode alone — loud gets quieter, quiet louder; uLawDecode undoes it.',
  params=[('gain','Gain',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its denormal noise (a residue added and taken away) is left out.',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c]; float x = d;
      if (gain != 1.0f) x *= gain;
      x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
      if (x > 0.0f) x = logf(1.0f + (255.0f * fabsf(x))) / 5.545177444f;
      else if (x < 0.0f) x = -logf(1.0f + (255.0f * fabsf(x))) / 5.545177444f;
      io[c] = dry_wet != 1.0f ? (x * dry_wet) + (d * (1.0f - dry_wet)) : x;
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Chorus', prefix='awchor', mesures='§426',
  doc='Chorus: a chorus of one sine-swept delay, the « air » treble restored before it.',
  params=[('speed','Vitesse',0,1,0.5,0.01), ('range','Ampleur',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,0.5,0.01)],
  helpers=AIR,
  fields='float dl[2][16386]; float sweep; int gcount; float aPrev[2], aEven[2], aOdd[2]; bool flip;',
  clear='z.sweep = 1.570796327f; z.flip = true;',
  pre='''
    const float sp = powf(speed, 4.0f) * 0.001f * overallscale;
    const int lim = (int)(16386 * 0.499f);
    const float rg = powf(range, 4.0f) * lim * 0.499f, mod = rg * dry_wet;''',
  body='''
    float io[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) io[c] = airOne(io[c], z.aPrev[c], z.aEven[c], z.aOdd[c], z.flip, dry_wet);
    if (z.gcount < 1 || z.gcount > lim) z.gcount = lim;
    int cnt = z.gcount;
    for (int c = 0; c < 2; c++) z.dl[c][cnt + lim] = z.dl[c][cnt] = io[c];
    z.gcount--;
    const float off = rg + (mod * sinf(z.sweep));
    cnt += (int)floorf(off); const float fr = off - floorf(off);
    for (int c = 0; c < 2; c++) {
      const float* p = z.dl[c];
      float x = p[cnt] * (1.0f - fr) + p[cnt + 1] + (p[cnt + 2] * fr);
      x -= ((p[cnt] - p[cnt + 1]) - (p[cnt + 1] - p[cnt + 2])) / 50.0f;
      x *= 0.5f;
      io[c] = dry_wet != 1.0f ? (x * dry_wet) + (d[c] * (1.0f - dry_wet)) : x;
    }
    z.sweep += sp; if (z.sweep > 6.283185307f) z.sweep -= 6.283185307f;
    z.flip = !z.flip;
    l = io[0]; r = io[1];'''),
dict(upstream='Hombre', prefix='awhomb', mesures='§426',
  doc='Hombre: the voicing of an old tape machine\'s playback — two comb-like taps whose spacing glides with\n * « Voicing », one added, one taken away.',
  params=[('voicing','Voix',0,1,0.421,0.01), ('amount','Intensité',0,1,0.5,0.01)],
  fields='float buf[2][4001]; float slide; int gcount;',
  clear='z.slide = 0.421f;',
  pre='''
    const int wA = (int)(1.0f * overallscale), wB = (int)(7.0f * overallscale);''',
  body='''
    z.slide = (z.slide * 0.9997f) + (voicing * 0.0003f);
    float oA = ((z.slide * z.slide) * 77.0f) + 3.2f;
    float oB = (3.85f * oA) + 41.0f;
    oA *= overallscale; oB *= overallscale;
    if (z.gcount < 1 || z.gcount > 2000) z.gcount = 2000;
    const int ca = (int)(z.gcount + floorf(oA)), cb = (int)(z.gcount + floorf(oB));
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float* p = z.buf[c]; const float d = io[c]; float x = d;
      p[z.gcount + 2000] = p[z.gcount] = x;
      float t = p[ca] * 0.391f + p[ca + wA] + p[ca + wA + wA] * 0.391f;
      x += t * 0.274f;
      t = p[cb] * 0.918f + p[cb + wB] + p[cb + wB + wB] * 0.918f;
      x -= t * 0.629f;
      x /= 4.0f;
      io[c] = amount != 1.0f ? (x * amount) + (d * (1.0f - amount)) : x;
    }
    z.gcount--;
    l = io[0]; r = io[1];'''),
]
