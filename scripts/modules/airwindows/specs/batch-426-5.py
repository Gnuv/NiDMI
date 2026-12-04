MODULES = [
dict(upstream='Air4', prefix='awair4', mesures='§426',
  doc='Air4: the air band from a predictor of the next sample (slews and accelerations of four past ones),\n * its ground below it, and a slew clamp (« Sinew ») that darkens what is too steep.',
  params=[('air','Air',0,1,0.5,0.01), ('gnd','Sol',0,1,0.5,0.01), ('dark_f','Fréq. sombre',0,1,0.52,0.01), ('ratio','Taux',0,1,0,0.01)],
  fields='float pvA[2][4], gain[2], gndavg[2], last[2];',
  pre='''
    float airGain = air * 2.0f;
    if (airGain > 1.0f) airGain = powf(airGain, 3.0f + sqrtf(overallscale));
    const float gndGain = gnd * 2.0f, thresh = dark_f * dark_f / overallscale, depth = ratio;
    const float gainMax = 0.3f * sqrtf(overallscale);''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      const float d = io[c]; float* a = z.pvA[c];
      const float s4 = a[3] - a[2], s3 = a[2] - a[1], s2 = a[1] - a[0], s1 = a[0] - d;
      const float ac3 = s4 - s3, ac2 = s3 - s2, ac1 = s2 - s1;
      const float b2 = ac3 - ac2, b1 = ac2 - ac1;
      const float o = -(a[0] + s3 + b2 - ((b2 + b1) * 0.5f));
      z.gain[c] *= 0.5f; z.gain[c] += fabsf(d - o) * 0.5f;
      if (z.gain[c] > gainMax) z.gain[c] = gainMax;
      a[3] = a[2]; a[2] = a[1]; a[1] = a[0];
      a[0] = (z.gain[c] * o) + d;
      float g = d - ((o * 0.5f) + (d * (0.457f - (0.017f * overallscale))));
      const float t = (g + z.gndavg[c]) * 0.5f; z.gndavg[c] = g; g = t;
      io[c] = ((d - g) * airGain) + (g * gndGain);
    }
    for (int c = 0; c < 2; c++) {
      float t = io[c] > 1.0f ? 1.0f : (io[c] < -1.0f ? -1.0f : io[c]);
      float& ls = z.last[c];
      const float sinew = thresh * cosf(ls * ls);
      if (t - ls > sinew) t = ls + sinew;
      if (-(t - ls) > sinew) t = ls - sinew;
      ls = t > 1.0f ? 1.0f : (t < -1.0f ? -1.0f : t);
      io[c] = (io[c] * (1.0f - depth)) + (ls * depth);
    }
    l = io[0]; r = io[1];'''),
dict(upstream='Dubly3', prefix='awdub3', mesures='§426',
  doc='Dubly3: a Dolby-like encode, a sine saturation, then the decode — its tilt from more Dubly to\n * its inverse, its shape the split between the two filters.',
  params=[('input','Entrée',0,1,0.5,0.01), ('tilt','Pente',0,1,0.5,0.01), ('shape','Forme',0,1,0.5,0.01), ('output','Sortie',0,1,0.5,0.01)],
  fields='float iirE[2], iirD[2], compE[2], compD[2], avgE[2], avgD[2];',
  clear='z.compE[0] = z.compE[1] = z.compD[0] = z.compD[1] = 1.0f;',
  helpers='''
static inline float dublyStage(float x, float f, float k1, float k2, float amt, float& iir, float& avg, float& comp) {
  iir = (iir * (1.0f - f)) + (x * f);
  float hp = (x - iir) * k1;
  hp += avg; avg = (x - iir) * k2;
  hp = hp > 1.0f ? 1.0f : (hp < -1.0f ? -1.0f : hp);
  float d = fabsf(hp);
  if (d > 0.0f) {
    const float adj = logf(1.0f + (255.0f * d)) / 2.40823996531f;
    if (adj > 0.0f) d /= adj;
    comp = (comp * (1.0f - f)) + (d * f);
    x += (hp * comp) * amt;
  }
  return x;
}''',
  pre='''
    const float inGain = powf(input * 2.0f, 2.0f), dubAmt = tilt * 2.0f;
    float outAmt = (1.0f - tilt) * -2.0f; if (outAmt < -1.0f) outAmt = -1.0f;
    const float fE = (1.0f - shape) / overallscale, fD = shape / overallscale, outGain = output * 2.0f;''',
  body='''
    float io[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float x = io[c] * inGain;
      x = dublyStage(x, fE, 2.848f, 1.152f, dubAmt, z.iirE[c], z.avgE[c], z.compE[c]);
      x = x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x);
      x = sinf(x);
      x = dublyStage(x, fD, 2.628f, 1.372f, outAmt, z.iirD[c], z.avgD[c], z.compD[c]);
      io[c] = x * outGain;
    }
    l = io[0]; r = io[1];'''),
]
