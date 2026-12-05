import os, sys
_g = {}; exec(open(os.path.join(os.path.dirname(sys.argv[1]), 'batch-426-74.py')).read(), _g)
M = dict(_g['MODULES'][0])
M.update(upstream='Infinity2', prefix='awinf2',
  doc='Infinity2: Infinity with its feedback set (Feedback), every line damped, and the allpasses mixed with the dry\n'
      ' * input (Allpass) — four halving allpasses into eight delay lines in two Householder groups.',
  params=[('filter','Filtre',0,1,1,0.01), ('size','Taille',0,1,0.5,0.01), ('damping','Amorti',0,1,0,0.01),
          ('allpass','Allpass',0,1,1,0.01), ('feedback','Réinjection',0,1,1,0.01), ('dry_wet','Mélange',0,1,1,0.01)])
b = M['body']; p = M['pre']
for a, c in [("const float sz = (size * size * 90.0f) + 10.0f;", "const float sz = (size * size * 99.0f) + 1.0f;\n    const float fbk = 1.0f - powf(1.0f - feedback, 4.0f);"),]:
    assert p.count(a) == 1; p = p.replace(a, c)
for a, c in [
  ("float v = infRun(qA, z.sA[c], dry) * dry_wet * 0.5f;", "float v = infRun(qA, z.sA[c], dry);"),
  ("      static const int SRC[8] = {3, 2, 1, 0, 0, 1, 2, 3};\n",
   "      if (allpass != 1.0f) for (int k = 0; k < 4; k++) ap[k] = (ap[k] * allpass) + (dry * (1.0f - allpass));\n"
   "      static const int SRC[8] = {0, 1, 2, 3, 0, 1, 2, 3};\n"),
  ("ap[SRC[k]] + z.fb[c][k];", "ap[SRC[k]] + (z.fb[c][k] * fbk);"),
  ("for (int k = 0; k < 8; k += 4) {", "for (int k = 0; k < 8; k++) {")]:
    assert b.count(a) == 1, a; b = b.replace(a, c)
M['body'] = b; M['pre'] = p
MODULES = [M]
