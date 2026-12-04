DUB = '''
static inline float dbLog(float d) {
  if (d > 1.0f) d = 1.0f; if (d < -1.0f) d = -1.0f;
  if (d > 0.0f) return logf(1.0f + 255.0f * d) / 2.40823996531f;
  if (d < 0.0f) return -logf(1.0f - 255.0f * d) / 2.40823996531f;
  return 0.0f;
}'''
def pass1(up, prefix, high, doc, label, fdef, iir, tl):
  return dict(upstream=up, prefix=prefix, mesures='§425', doc=doc,
    params=[('freq', label, 0, 1, fdef, 0.01), ('tight', tl, -1, 1, 0, 0.01), ('dry_wet','Mélange',0,1,1,0.01)],
    notes='Its second knob says −1 to 1 directly (upstream: 0-1, ×2 − 1).',
    fields='float iA[2], iB[2]; bool flip;', clear='z.flip = true;',
    pre='''
    float iirAmount = %s;
    float tt = tight;
    iirAmount += (iirAmount * tt * tt);
    if (tt > 0.0f) tt /= 1.5f; else tt /= 3.0f;
    if (iirAmount <= 0.0f) iirAmount = 0.0f; if (iirAmount > 1.0f) iirAmount = 1.0f;''' % iir,
    body='''
    float x[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      float off = tt > 0.0f ? (1.0f - tt) + (fabsf(x[c]) * tt) : (1.0f + tt) + ((1.0f - fabsf(x[c])) * tt);
      off = off < 0.0f ? 0.0f : (off > 1.0f ? 1.0f : off);
      float& i = z.flip ? z.iA[c] : z.iB[c];
      i = (i * (1.0f - (off * iirAmount))) + (x[c] * (off * iirAmount));
      const float y = %s;
      x[c] = dry_wet < 1.0f ? y * dry_wet + x[c] * (1.0f - dry_wet) : y;
    }
    z.flip = !z.flip;
    l = x[0]; r = x[1];''' % ('x[c] - i' if high else 'i'))
MODULES = [
pass1('Highpass', 'awhpf', True, 'the simplest highpass: one pole whose cutoff bends with the level — loose or tight.', 'Passe-haut', 0, 'powf(freq, 3.0f) / overallscale', 'Lâche/Serré'),
pass1('Lowpass', 'awlpf', False, 'the simplest lowpass: one pole whose cutoff bends with the level — soft or hard.', 'Passe-bas', 1, '((freq * freq + freq) / 2.0f) / overallscale', 'Doux/Dur'),
dict(upstream='Dubly2', prefix='awdb2', mesures='§425',
  doc='Dubly with its every stage at hand: how much and where the encode boosts, a tape drive between,\n * how much and where the decode cuts, a pad.',
  params=[('enc_amt','Encodage',0,1,0.5,0.01), ('enc_freq','Fréq. encodage',0,1,0.5,0.01), ('tape_drv','Bande',0,1,0,0.01),
          ('dec_amt','Décodage',0,1,0.5,0.01), ('dec_freq','Fréq. décodage',0,1,0.5,0.01), ('out_pad','Atténuation',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  helpers=DUB, fields='float enc[2], dec[2];',
  pre='''
    const float dublyAmount = enc_amt * enc_amt * enc_amt * 0.25f, iirEnc = enc_freq / overallscale;
    const float tapeDrv = (tape_drv * 2.0f) + 1.0f;
    const float outlyAmount = dec_amt * dec_amt * dec_amt * 0.25f, iirDec = dec_freq / overallscale;
    float outPad = (out_pad * 2.0f) + 1.0f; if (tapeDrv > 1.0f) outPad += 0.005f;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      z.enc[c] = (z.enc[c] * (1.0f - iirEnc)) + (x[c] * iirEnc);
      x[c] += dbLog(x[c] - z.enc[c]) * dublyAmount;
      if (tapeDrv > 1.0f) x[c] *= tapeDrv;
      x[c] = sinf(x[c] > 1.57079633f ? 1.57079633f : (x[c] < -1.57079633f ? -1.57079633f : x[c]));
      if (outPad > 1.0f) x[c] /= outPad;
      z.dec[c] = (z.dec[c] * (1.0f - iirDec)) + (x[c] * iirDec);
      x[c] -= dbLog(x[c] - z.dec[c]) * outlyAmount;
      if (dry_wet != 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
    }
    l = x[0]; r = x[1];'''),
dict(upstream='PurestAir', prefix='awpai', mesures='§425',
  doc='a treble booster (or cutter) that takes the highest highs a slew clamp would remove and adds them\n * back — less where they get harsh (limit).',
  params=[('boost','Air',-1,1,0,0.01), ('limit','Limite',0,1,0,0.01), ('dry_wet','Mélange',0,1,1,0.01)],
  notes='Its boost says −1 to 1 directly (upstream: 0-1, ×2 − 1).',
  fields='float last1[2], hw[2], hd[2], hdiff[2], diff[2], last[2], s1[2], s2[2], s3[2], apply[2];',
  pre='''
    float applyTarget = boost;
    const float threshold = powf(1.0f - fabsf(applyTarget), 3.0f);
    if (applyTarget > 0.0f) applyTarget *= 3.0f;
    const float intensity = limit * limit * 5.0f;''',
  body='''
    float x[2] = {l, r}; const float d[2] = {l, r};
    for (int c = 0; c < 2; c++) {
      z.hd[c] = z.hw[c] = (x[c] + z.last1[c]) / 2.0f;
      z.last1[c] = x[c];
      z.s3[c] = z.s2[c]; z.s2[c] = z.s1[c]; z.s1[c] = x[c];
      const float m1 = (z.s1[c] - z.s2[c]) * ((z.s1[c] - z.s2[c]) / 1.3f);
      const float m2 = (z.s2[c] - z.s3[c]) * ((z.s1[c] - z.s2[c]) / 1.3f);
      const float sense = fabsf((m1 - m2) * ((m1 - m2) / 1.3f)) * intensity;
      z.apply[c] += applyTarget - sense; z.apply[c] *= 0.5f;
      if (z.apply[c] < -1.0f) z.apply[c] = -1.0f;
      float clamp = z.hw[c] - z.hd[c];
      if (clamp > threshold) z.hw[c] = z.last[c] + threshold;
      if (-clamp > threshold) z.hw[c] = z.last[c] - threshold;
      z.last[c] = z.hw[c];
      clamp = x[c] - z.last[c];
      if (clamp > threshold) x[c] = z.last[c] + threshold;
      if (-clamp > threshold) x[c] = z.last[c] - threshold;
      z.last[c] = x[c];
      z.diff[c] = d[c] - x[c];
      z.hdiff[c] = z.hd[c] - z.hw[c];
      x[c] = d[c] + ((z.diff[c] + z.hdiff[c]) * z.apply[c]);
      if (dry_wet != 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
    }
    l = x[0]; r = x[1];'''),
]
