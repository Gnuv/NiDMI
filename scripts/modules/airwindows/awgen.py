#!/usr/bin/env python3
"""awgen: write Airwindows modules (module.json, LICENSE, <Class>.h) from a spec (MESURES §419).
Usage: awgen.py specs/<batch>.py — the spec lists MODULES: upstream name, prefix, doc, params, state fields, starting
values, per-block code (pre) and per-sample code (body: l, r in and out). The module's id, label and family come from
its planned entry of the catalogue (app/shared/catalogue.json). The generated header is the module's source: edit the
spec and generate again, never the header by hand. awdump.sh <Plugin> shows what to port; try.py <id>… measures each
setting on a test signal (a transcription error shows as a setting that does nothing)."""
import json, os, re, shutil, sys
FW = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'src', 'audio', 'modules'))
APP = os.environ.get('NIDMI_APP', os.path.expanduser('~/Documents/OSC CRReaM/nidmi'))
COMMIT = '3db867bb543dc19a334e77736873a3010e7ffa97'
cat = json.load(open(os.path.join(APP, 'app/shared/catalogue.json')))
def walk(o):
    if isinstance(o, dict):
        if str(o.get('id', '')).startswith('aw-') and o.get('upstream'): yield o
        for v in o.values(): yield from walk(v)
    elif isinstance(o, list):
        for v in o: yield from walk(v)
BY = {e['upstream']: e for e in walk(cat)}
# a module already made has left the catalogue: its own module.json says the same
for d in os.listdir(FW):
    j = os.path.join(FW, d, 'module.json')
    if d.startswith('aw-') and os.path.isfile(j):
        mj = json.load(open(j))
        up = mj.get('provenance', {}).get('upstreamModule')
        if up and up not in BY:
            BY[up] = {'id': mj['id'], 'fxFamily': mj['family'], 'labelFr': mj['label']}

def gen(m):
    up = m['upstream']; e = BY[up]
    mid = e['id']; cls = 'Aw' + up
    label = m.get('label') or re.sub(r'\s*\(Airwindows\)$', '', e['labelFr'])
    folder = os.path.join(FW, mid); os.makedirs(folder, exist_ok=True)
    shutil.copy(os.path.join(FW, 'aw-de-rez', 'LICENSE'), folder)
    params = []
    for p in m['params']:
        q = {'id': p[0], 'label': p[1], 'min': p[2], 'max': p[3], 'def': p[4], 'step': p[5]}
        if len(p) > 6: q.update(p[6])
        params.append(q)
    mj = {'id': mid, 'label': label, 'role': 'fx', 'family': m.get('family') or e.get('fxFamily'), 'external': True, 'kind': 'cpp',
          'class': cls, 'header': cls + '.h', 'sources': [], 'prefix': m['prefix'], 'inputs': 2, 'outputs': 2,
          'params': params,
          'provenance': {'tool': 'cpp', 'origin': 'upstream', 'upstream': 'https://github.com/airwindows/airwindows',
                         'upstreamModule': up, 'commit': COMMIT, 'license': 'mit', 'author': 'Chris Johnson',
                         'notes': 'Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, the rate the card\'s.' + (' ' + m['notes'] if m.get('notes') else '')}}
    with open(os.path.join(folder, 'module.json'), 'w') as f:
        json.dump(mj, f, ensure_ascii=False, indent=2); f.write('\n')
    names = [p[0].upper() for p in m['params']]
    enum = ', '.join('P_' + n for n in names) + ', P_COUNT'
    pv = '\n'.join(f'    const float {p[0]} = s->p[P_{p[0].upper()}]; (void){p[0]};' for p in m['params'])
    fields = '\n'.join('    ' + l.strip() for l in m.get('fields', '').strip().splitlines() if l.strip())
    clear = '\n'.join('    ' + l.strip() for l in m.get('clear', '').strip().splitlines() if l.strip())
    ind = lambda code, n: '\n'.join((' ' * n + l) if l.strip() else '' for l in code.strip('\n').splitlines())
    import textwrap
    pre = ind(textwrap.dedent(m.get('pre', '')), 4)
    body = ind(textwrap.dedent(m['body']), 6)
    helpers = ind(textwrap.dedent(m.get('helpers', '')), 2)
    doc = m['doc'].strip()
    h = f'''#pragma once
/* {up.upper()} (MESURES {m.get('mesures', '§419')}) — Airwindows' {up} (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: {doc}
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct {cls} {{
  enum {{ {enum} }};
  struct State {{
    float p[P_COUNT]; float rate;
{fields}
  }};

  static constexpr uint32_t bytes() {{ return sizeof(State); }}

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {{
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }}
  static void clear(void* h) {{
    State* s = static_cast<State*>(h);
    float keep[P_COUNT]; memcpy(keep, s->p, sizeof keep);
    const float rate = s->rate;
    new (s) State();                     // the state from zero, then upstream's starting values
    memcpy(s->p, keep, sizeof keep); s->rate = rate;
    State& z = *s; (void)z;
{clear}
  }}
  static void set(void* h, uint8_t i, float v) {{ if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }}
{helpers}
  static void compute(void* h, int frames, float** in, float** out) {{
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
{pv}
{pre}
    for (int i = 0; i < frames; i++) {{
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
{body}
      out[0][i] = l; out[1][i] = r;
    }}
  }}
}};
'''
    h = re.sub(r'\n{3,}', '\n\n', h)
    open(os.path.join(folder, cls + '.h'), 'w').write(h)
    print(mid)

ns = {}
exec(open(sys.argv[1]).read(), ns)
for m in ns['MODULES']:
    gen(m)
