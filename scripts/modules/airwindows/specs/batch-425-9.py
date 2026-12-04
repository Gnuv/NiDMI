MODULES = [
dict(upstream='PowerSag', prefix='awpsg', mesures='§425',
  doc='the sag of a power supply: a running average of the level thickens the sound through a sine\n * or thins it through a cosine, and clamps it when it is too much.',
  params=[('depth','Profondeur',0,1,0,0.01), ('speed','Vitesse',0,1,0.3,0.01)],
  fields='float dL[9000], dR[9000], ctl[2]; int gc;',
  pre='''
    const float intensity = powf(depth, 5.0f) * 80.0f;
    const int offsetA = (int)(speed * speed * 3900.0f) + 1;''',
  body='''
    if (z.gc < 0 || z.gc > 4000) z.gc = 4000;
    float x[2] = {l, r}; float* d[2] = {z.dL, z.dR};
    for (int c = 0; c < 2; c++) {
      d[c][z.gc + 4000] = d[c][z.gc] = fabsf(x[c]) * intensity;
      z.ctl[c] += d[c][z.gc] / offsetA;
      z.ctl[c] -= d[c][z.gc + offsetA] / offsetA;
      z.ctl[c] -= 0.000001f;
      float clamp = 1.0f;
      if (z.ctl[c] < 0.0f) z.ctl[c] = 0.0f;
      if (z.ctl[c] > 1.0f) { clamp -= (z.ctl[c] - 1.0f); z.ctl[c] = 1.0f; }
      if (clamp < 0.5f) clamp = 0.5f;
      const float thick = ((1.0f - z.ctl[c]) * 2.0f) - 1.0f, out = fabsf(thick);
      float b = fabsf(x[c]); if (b > 1.57079633f) b = 1.57079633f;
      b = thick > 0.0f ? sinf(b) : 1.0f - cosf(b);
      x[c] = x[c] > 0.0f ? x[c] * (1.0f - out) + b * out : x[c] * (1.0f - out) - b * out;
      x[c] *= clamp;
    }
    z.gc--;
    l = x[0]; r = x[1];'''),
dict(upstream='Air3', prefix='awai3', mesures='§425',
  doc='the air of a sound and its ground, apart: a predictor of the slope and its changes takes out the\n * highest highs (air), the rest is the ground — each with its own gain.',
  params=[('air','Air',0,1,0.5,0.01), ('gnd','Sol',0,1,0.5,0.01)],
  helpers='''
// Air3, a[] as upstream: 0 pvA1, 1 pvS1, 2 accS1, 3 acc2S1, 4 pvA2, 5 pvS2, 6 accS2, 7 acc2S2, 8 pvA3, 9 pvS3, 10 accS3,
// 11 pvA4, 12 pvS4, 13 gndavg, 14 outA, 15 gainA.
static inline float air3(float dry, float* a, float os, float airGain, float gndGain) {
  a[12] = a[11] - a[8]; a[9] = a[8] - a[4]; a[5] = a[4] - a[0]; a[1] = a[0] - dry;
  a[10] = a[12] - a[9]; a[6] = a[9] - a[5]; a[2] = a[5] - a[1];
  a[7] = a[10] - a[6]; a[3] = a[6] - a[2];
  a[14] = -(a[0] + a[9] + a[7] - ((a[7] + a[3]) * 0.5f));
  a[15] *= 0.5f; a[15] += fabsf(dry - a[14]) * 0.5f;
  const float lim = 0.3f * sqrtf(os); if (a[15] > lim) a[15] = lim;
  a[11] = a[8]; a[8] = a[4]; a[4] = a[0];
  a[0] = (a[15] * a[14]) + dry;
  float gnd = dry - ((a[14] * 0.5f) + (dry * (0.457f - (0.017f * os))));
  const float t = (gnd + a[13]) * 0.5f; a[13] = gnd; gnd = t;
  return ((dry - gnd) * airGain) + (gnd * gndGain);
}''',
  fields='float a[2][16];',
  pre='''
    float airGain = air * 2.0f; if (airGain > 1.0f) airGain = powf(airGain, 3.0f + sqrtf(overallscale));
    const float gndGain = gnd * 2.0f;''',
  body='''
    l = air3(l, z.a[0], overallscale, airGain, gndGain);
    r = air3(r, z.a[1], overallscale, airGain, gndGain);'''),
dict(upstream='FathomFive', prefix='awff5', mesures='§425',
  doc='a bass synthesizer: a sub-octave from the zero crossings, the root and the sub through a\n * cubic saturation of the lows and two lowpasses.',
  notes='Its DC block stops at zero (upstream: it steps across zero forever, a −80 dB buzz in silence).',
  params=[('root','Fondamentale',0,1,1,0.01), ('sub','Sous-octave',0,1,0,0.01), ('freq','Fréquence',0,1,0.5,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  fields='float iA[2], iB[2], iC[2], iD[2]; bool neg[2], subOct[2];',
  pre='''
    const float EQ = 0.01f + ((powf(freq, 4.0f) / s->rate) * 32000.0f);
    const float dcblock = EQ / 320.0f, basstrim = (0.01f / EQ) + 1.0f;
    float wet = dry_wet * 2.0f, dry = 2.0f - wet; if (wet > 1.0f) wet = 1.0f; if (dry > 1.0f) dry = 1.0f;''',
  body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      if (x[c] > 0.0f) { if (z.neg[c]) z.subOct[c] = !z.subOct[c]; z.neg[c] = false; } else z.neg[c] = true;
      z.iD[c] = (z.iD[c] * (1.0f - EQ)) + (x[c] * EQ);
      const float b = fabsf(z.iD[c]);
      float t = z.subOct[c] ? b * sub : -b * sub;
      t += x[c] * root;
      z.iA[c] += t * EQ;
      z.iA[c] -= z.iA[c] * z.iA[c] * z.iA[c] * EQ;
      if (z.iA[c] > dcblock) z.iA[c] -= dcblock; else if (z.iA[c] < -dcblock) z.iA[c] += dcblock; else z.iA[c] = 0.0f;
      t = z.iA[c] * basstrim;
      z.iB[c] = (z.iB[c] * (1.0f - EQ)) + (t * EQ);
      z.iC[c] = (z.iC[c] * (1.0f - EQ)) + (z.iB[c] * EQ);
      x[c] = x[c] * dry + z.iC[c] * wet;
    }
    l = x[0]; r = x[1];'''),
dict(upstream='Channel6', prefix='awch6', mesures='§425',
  doc='a console channel: a gentle highpass, Console7’s saturation by the drive, a slew clamp — the\n * flavour of a Neve, an API or an SSL.',
  params=[('console','Console',0,2,0,1,{'options':['Neve','API','SSL']}), ('drive','Drive',0,1,0,0.01), ('output','Sortie',0,1,1,0.01)],
  fields='float iA[2], iB[2], last[2]; bool flip;',
  pre='''
    const int ct = (int)console;
    const float iirAmount = ct == 1 ? 0.004096f : (ct == 2 ? 0.004913f : 0.005832f);
    const float threshold = ct == 1 ? 0.59969536f : (ct == 2 ? 0.84934656f : 0.33362176f);
    const float liir = iirAmount / overallscale, lthr = threshold / overallscale;
    const float density = drive * drive;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float& i = z.flip ? z.iA[c] : z.iB[c];
      i = (i * (1.0f - liir)) + (x[c] * liir);
      x[c] -= i;
      x[c] = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
      x[c] *= 1.2533141373155f;
      const float a = fabsf(x[c]);
      const float dist = sinf(x[c] * a) / (a == 0.0f ? 1.0f : a);
      x[c] = (d[c] * (1.0f - density)) + (dist * density);
      const float clamp = x[c] - z.last[c];
      if (clamp > lthr) x[c] = z.last[c] + lthr;
      if (-clamp > lthr) x[c] = z.last[c] - lthr;
      z.last[c] = x[c];
      if (output < 1.0f) x[c] *= output;
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];'''),
]
