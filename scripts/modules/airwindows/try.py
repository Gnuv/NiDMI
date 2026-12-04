import json,os,subprocess,sys
FW=os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','..','src','audio','modules'))
import tempfile
d=tempfile.mkdtemp()
for mid in sys.argv[1:]:
    m=json.load(open(f'{FW}/{mid}/module.json'));cls=m['class']
    ps=m['params']
    # settings: defaults, then each param at max (others default)
    sets=[('def',{})]+[(p['id']+'=max',{i:p['max']}) for i,p in enumerate(ps)]
    src=f'''#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "{FW}/{mid}/{m['header']}"
int main(){{
  static Modules::Param P[{len(ps)}]; 
  {''.join(f'P[{i}].def=(float)({p["def"]});' for i,p in enumerate(ps))}
  Modules::Module M{{}}; M.params=P; M.paramCount={len(ps)};
  void* mem=calloc(1,{cls}::bytes());
  const int SR=44100,N=SR,B=64; static float a[2][44100],o[2][44100];
  for(int i=0;i<N;i++){{float t=(float)i/SR; a[0][i]=0.5f*sinf(6.2831853f*110*t)+0.2f*sinf(6.2831853f*2500*t)*(i%8000<4000); a[1][i]=a[0][i]*0.8f;}}
  float ri=0; for(int i=0;i<N;i++) ri+=a[0][i]*a[0][i]; ri=sqrtf(ri/N);
  struct S{{const char*n;int k;float v;}} sets[]={{ {",".join('{"%s",%d,(float)(%g)}'%(n,(list(c.keys())[0] if c else -1),(list(c.values())[0] if c else 0)) for n,c in sets)} }};
  for(auto& s: sets){{
    void* h={cls}::create(mem,SR,M);
    if(s.k>=0) {cls}::set(h,s.k,s.v);
    for(int i=0;i<N;i+=B){{float* in[2]={{a[0]+i,a[1]+i}}; float* out[2]={{o[0]+i,o[1]+i}}; {cls}::compute(h,B,in,out);}}
    double e=0,df=0,pk=0; for(int i=N/2;i<N;i++){{e+=o[0][i]*o[0][i]; df+=(o[0][i]-a[0][i])*(o[0][i]-a[0][i]); if(fabs(o[0][i])>pk)pk=fabs(o[0][i]);}}
    printf("  %-16s rms %.3f (in %.3f)  diff %.3f  peak %.2f\\n",s.n,sqrt(e/(N/2)),ri,sqrt(df/(N/2)),pk);
  }}
}}'''
    open(f'{d}/t.cpp','w').write(src)
    r=subprocess.run(['c++','-std=c++17','-O1','-w','-I',FW,f'{d}/t.cpp','-o',f'{d}/t'],capture_output=True,text=True)
    if r.returncode: print(mid,'COMPILE',r.stderr[:500]); continue
    print(mid); print(subprocess.run([f'{d}/t'],capture_output=True,text=True).stdout,end='')
