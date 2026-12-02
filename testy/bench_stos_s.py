#!/usr/bin/env python3
"""Compile baseline and current PSF/device model in disposable host fixtures.
No checkout, no worktree, no production build changes; GCC13 -O2, no sanitizers.
"""
from pathlib import Path
import subprocess,tempfile,shlex,json,time,platform
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'docs/bursztynowa-tarcza/dowody/etap5a-s'
ref='273d00455b33336452e123e153c3a61c976384a6'
db=subprocess.run(['make','-qp'],cwd=ROOT,text=True,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL).stdout
inc=shlex.split(next(x.split(':=',1)[1] for x in db.splitlines() if x.startswith('HOST_INCLUDES := ')))
result=[]
with tempfile.TemporaryDirectory(prefix='stack-bench-') as td:
 p=Path(td)
 old_psf=subprocess.check_output(['git','show',ref+':jadro/fs/psf.cpp'],cwd=ROOT)
 old_dev=subprocess.check_output(['git','show',ref+':programy/menedzer_zadan/urzadzenia.h'],cwd=ROOT)
 (p/'psf.cpp').write_bytes(old_psf);(p/'urzadzenia.h').write_bytes(old_dev)
 src=(ROOT/'testy/bench_stos_s.cpp').read_text().replace('../narzedzia/instalator/test_storage.cpp',str(ROOT/'narzedzia/instalator/test_storage.cpp'))
 for name in ('baseline','after'):
  source=src.replace('../programy/menedzer_zadan/urzadzenia.h',str(p/'urzadzenia.h') if name=='baseline' else str(ROOT/'programy/menedzer_zadan/urzadzenia.h'))
  (p/(name+'.cpp')).write_text(source)
  cmd=['g++-13',*inc,'-Iprogramy/menedzer_zadan','-std=c++17','-O2','-g','-DBURSZTYN_PSF_HOST_TEST','-ffunction-sections','-fdata-sections',str(p/(name+'.cpp')),'jadro/fs/storage_format.cpp',str(p/'psf.cpp') if name=='baseline' else 'jadro/fs/psf.cpp','-Wl,--gc-sections','-o',str(p/name)]
  r=subprocess.run(cmd,cwd=ROOT,capture_output=True,text=True);(OUT/('bench-build-'+name+'.txt')).write_text(' '.join(shlex.quote(x) for x in cmd)+'\n'+r.stdout+r.stderr);r.check_returncode()
 for name in ('baseline','after','after','baseline'):
  r=subprocess.check_output([p/name],cwd=ROOT,text=True)
  result.append({'variant':name,'measurements':[json.loads(x) for x in r.splitlines() if x.startswith('{')]})
(OUT/'benchmark-probki.json').write_text(json.dumps({'reference':ref,'clock':'host steady_clock ns; -O2 GCC13; no sanitizers; no CPU pinning; not physical Bursztyn OS','runs':result},indent=2)+'\n')
print(json.dumps(result,indent=2))
