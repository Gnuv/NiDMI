def mixed(body):
  return '''
    const float dryL = l, dryR = r;''' + body + '''
    if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }'''
WET = ('dry_wet','Mélange',0,1,1,0.01)
MODULES = [
dict(upstream='BitGlitter', prefix='awbgl', mesures='§424',
  doc='a sample-rate and bit crusher of two interleaved holds (one at the golden ratio), each\n * quantised away from zero — the glitter of an old sampler.',
  params=[('input','Entrée',-18,18,0,0.1,{'unit':'dB'}),('glitter','Paillettes',0,1,0,0.01),('output','Sortie',-18,18,0,0.1,{'unit':'dB'}), WET],
  notes='Its gains say dB directly (upstream: 0-1, ×36 − 18, read over 14 rather than 20 — kept). Its quantisation is a floor (upstream: a loop subtracting the step, up to 600 turns a sample).',
  fields='float ataLast[2], ataHalf[2], last[2], heldA[2], heldB[2], posA[2], posB[2], lastOut[2];',
  helpers='''
static inline float bgQuant(float x, float rez) {
  if (x > 0.0f) x = -floorf(-x / rez) * rez;        // upward to the next step
  else if (x < 0.0f) x = floorf(x / rez) * rez;
  x *= 1.0f - rez;
  return fabsf(x) < rez ? 0.0f : x;
}''',
  pre='''
    float factor = glitter + 1.0f; factor = powf(factor, 7.0f) + 2.0f;
    int divvy = (int)(factor * overallscale); if (divvy < 1) divvy = 1;
    const float rateA = 1.0f / (float)divvy, rezA = 0.0016666666666667f;
    const float rateB = 1.61803398875f / (float)divvy, rezB = 0.0026666666666667f;
    const float ingain = powf(10.0f, input / 14.0f), outgain = powf(10.0f, output / 14.0f);''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float v = x[c] * ingain;
      v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
      v *= 1.2533141373155f;
      const float av = fabsf(v);
      v = sinf(v * av) / (av == 0.0f ? 1.0f : av);
      z.ataHalf[c] = (v + z.ataLast[c]) / 2.0f;
      z.ataLast[c] = v;
      z.posA[c] += rateA;
      float o = z.heldA[c];
      if (z.posA[c] > 1.0f) { z.posA[c] -= 1.0f; z.heldA[c] = z.last[c] * z.posA[c] + v * (1.0f - z.posA[c]); o = o * 0.5f + z.heldA[c] * 0.5f; }
      v = bgQuant(o, rezA);
      z.posB[c] += rateB;
      o = z.heldB[c];
      if (z.posB[c] > 1.0f) { z.posB[c] -= 1.0f; z.heldB[c] = z.last[c] * z.posB[c] + z.ataHalf[c] * (1.0f - z.posB[c]); o = o * 0.5f + z.heldB[c] * 0.5f; }
      z.ataHalf[c] = bgQuant(o, rezB);
      v = (v + z.ataHalf[c]) / 2.0f;
      o = v * (1.0f - dry_wet / 2.0f) + z.lastOut[c] * (dry_wet / 2.0f);
      z.lastOut[c] = v;
      o *= outgain;
      if (dry_wet < 1.0f) o = d[c] * (1.0f - dry_wet) + o * dry_wet;
      x[c] = o;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='GuitarConditioner', prefix='awgco', mesures='§424',
  doc='a guitar’s tone, conditioned: the signal split into a treble and a bass band by\n * level-dependent highpasses, each slew-limited at its own rate, then merged.',
  params=[WET],
  notes='Upstream has no control: « Mélange » is added (a module needs one). Like upstream its last sample of each slew is never updated from the input: it holds the slew-limited value.',
  fields='float lastT[2], lastB[2], iirT[2][2], iirB[2][2]; bool flip;',
  clear='z.flip = true;',
  pre='''
    const float iirTreble = 2.0f * 0.287496f / overallscale, iirBass = 2.0f * 0.085184f / overallscale;
    const float threshTreble = 0.0081f / overallscale, threshBass = 0.0256f / overallscale;''',
  body=mixed('''
    float x[2] = {l, r};
    const int k = z.flip ? 0 : 1;
    for (int c = 0; c < 2; c++) {
      float t = x[c] * 2.0f, b = x[c];
      float off = (1.0f - 0.3333333333f) + (1.0f - fabsf(t)) * -0.3333333333f;
      off = off < 0.0f ? 0.0f : (off > 1.0f ? 1.0f : off);
      z.iirT[c][k] = z.iirT[c][k] * (1.0f - off * iirTreble) + t * (off * iirTreble); t -= z.iirT[c][k];
      off = (1.0f - 0.6666666666f) + fabsf(b) * 0.6666666666f;
      off = off < 0.0f ? 0.0f : (off > 1.0f ? 1.0f : off);
      z.iirB[c][k] = z.iirB[c][k] * (1.0f - off * iirBass) + b * (off * iirBass); b -= z.iirB[c][k];
      float cl = t - z.lastT[c];
      if (cl > threshTreble) t = z.lastT[c] + threshTreble;
      if (-cl > threshTreble) t = z.lastT[c] - threshTreble;
      z.lastT[c] = t;
      cl = b - z.lastB[c];
      if (cl > threshBass) b = z.lastB[c] + threshBass;
      if (-cl > threshBass) b = z.lastB[c] - threshBass;
      z.lastB[c] = b;
      x[c] = t + b;
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];''')),
dict(upstream='Hull2', prefix='awhu2', mesures='§424',
  doc='a three-band tone control built from the Hull moving average: treble, mid and bass, each a\n * gain from 0 to 2, the bands summing back to the input at 1.',
  params=[('treble','Aigus',0,2,1,0.01),('mid','Médiums',0,2,1,0.01),('bass','Graves',0,2,1,0.01)],
  notes='Its knobs say their gain directly, 0 to 2 (upstream: 0-1, ×2).',
  fields='float hull[2][180], hb[2][3]; int hp;',
  clear='z.hp = 1;',
  pre='''
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    const float iirAmount = 0.125f / (float)cycleEnd;
    const int limit = 4 * cycleEnd;
    const float divisor = 2.0f / (float)limit;''',
  body='''
    float x[2] = {l, r};
    z.hp--; if (z.hp < 0) z.hp += 60;
    const int p = z.hp;
    for (int c = 0; c < 2; c++) {
      float* h = z.hull[c];
      const float dry = x[c];
      h[p] = h[p + 60] = dry;
      float m = 0.0f;
      for (int st = 0; st < 3; st++) {
        const int o = p + st * 20;
        int q = o; m = 0.0f;
        while (q < o + limit / 2) { m += h[q] * divisor; q++; }
        m += m * 0.125f;
        while (q < o + limit) { m -= h[q] * 0.125f * divisor; q++; }
        if (st < 2) h[o + 20] = h[o + 80] = m;
      }
      const float tr = dry - m;
      float bs = m;
      for (int k = 0; k < 3; k++) { z.hb[c][k] = z.hb[c][k] * (1.0f - iirAmount) + bs * iirAmount; bs = z.hb[c][k]; }
      m -= bs;
      x[c] = bs * bass + m * mid + tr * treble;
    }
    l = x[0]; r = x[1];'''),
]
