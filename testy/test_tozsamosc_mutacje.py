#!/usr/bin/env python3
"""Stage 5A mutations in temporary source copies. Compile/timeout errors never count."""
from pathlib import Path
import subprocess,tempfile,shlex,resource
ROOT=Path(__file__).resolve().parents[1]
resource.setrlimit(resource.RLIMIT_CORE,(0,0))
subprocess.run(['make','test-tozsamosc-obrazu-host','test-package-signature-host'],cwd=ROOT,check=True,capture_output=True,timeout=180)
recipe=subprocess.check_output(['make','-n','test-tozsamosc-obrazu-host'],cwd=ROOT,text=True)
base=next(shlex.split(line) for line in recipe.splitlines() if line.startswith('g++-13 '))
mutations=[
 ('caller rights','jadro/bws/syscalls.cpp','if(!Tarcza::uprawniony(p.uprawnienia,p.poziom_zaufania))return BRAK_UPRAWNIEN;','if(false)return BRAK_UPRAWNIEN;'),
 ('complete output range','jadro/bws/syscalls.cpp','!czy_bezpieczny_zakres_uzytkownika_do_zapisu(reinterpret_cast<void*>(ptr),sizeof(Inspekcja))','!czy_bezpieczny_zakres_uzytkownika_do_zapisu(reinterpret_cast<void*>(ptr),8)'),
 ('write mapping','jadro/bws/syscalls.cpp','!bws_vmm_sprawdz_zakres_uzytkownika(reinterpret_cast<const void*>(ptr),sizeof(Inspekcja),true)','false'),
 ('ABI version','jadro/bws/syscalls.cpp','if(version!=WERSJA)return ZLA_WERSJA;','if(false)return ZLA_WERSJA;'),
 ('request size','jadro/bws/syscalls.cpp','bytes!=sizeof(Inspekcja)','bytes<sizeof(Inspekcja)'),
 ('live generation','jadro/bws/syscalls.cpp','if(scheduler_generacja_procesu(int(q.pid))!=q.generacja)','if(false)'),
 ('process state','jadro/bws/syscalls.cpp','if(stan==PROCES_PUSTY||stan==PROCES_KONCZACY||stan==PROCES_ZABLOKOWANY)return BRAK_CELU;','if(false)return BRAK_CELU;'),
 ('sidecar generation','jadro/fs/tozsamosc_runtime.h','sloty_[pid].generacja!=gen','false'),
 ('sidecar cleanup','jadro/fs/tozsamosc_runtime.h','if(pid<PZB_MAKS_PROCESOW)sloty_[pid]={};','if(false)sloty_[pid]={};'),
]
for name,path,old,new in mutations:
 with tempfile.TemporaryDirectory(prefix='identity-mut-') as td:
  d=Path(td);source=(ROOT/path).read_text();assert old in source,name
  mutated=source.replace(old,new,1)
  if name=='complete output range':mutated=mutated.replace('reinterpret_cast<const void*>(ptr),sizeof(Inspekcja),true','reinterpret_cast<const void*>(ptr),8,true',1)
  (d/Path(path).name).write_text(mutated)
  test=(ROOT/'testy/test_tozsamosc_inspekcja.cpp').read_text()
  if path.endswith('syscalls.cpp'):test=test.replace('../jadro/bws/syscalls.cpp',str(d/'syscalls.cpp'))
  else:test=test.replace('../jadro/bws/syscalls.cpp',str(ROOT/'jadro/bws/syscalls.cpp'))
  # runtime header is found via include path; syscalls has no local fs copy.
  (d/'test.cpp').write_text(test)
  cmd=[str(d/'test.cpp') if x=='testy/test_tozsamosc_inspekcja.cpp' else x for x in base]
  cmd[1:1]=['-I'+td];cmd[cmd.index('-o')+1]=str(d/'test')
  subprocess.run(cmd,cwd=ROOT,check=True,capture_output=True,timeout=90)
  r=subprocess.run([d/'test'],cwd=ROOT,capture_output=True,timeout=30)
  assert r.returncode!=0 and b'Assertion' in r.stderr,(name,r.returncode,r.stderr)
  print('PASS: assertion detected mutation — '+name,flush=True)
# Real crypto verifier + successful-digest cache. Same test key and vendored sanitizer objects.
db=subprocess.run(['make','-qp'],cwd=ROOT,text=True,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL).stdout
inc=shlex.split(next(x.split(':=',1)[1] for x in db.splitlines() if x.startswith('HOST_INCLUDES := ')))
for name,path,old,new in [
 ('successful cache reused','jadro/fs/podpis_paczki.h','if(skrot_ok)return true;','if(false)return true;'),
 ('complete original buffer','jadro/fs/podpis_paczki.h','podpis_sha256(dane,rozmiar,wynik)','podpis_sha256(dane+160,rozmiar-160,wynik)'),
 ('signature grants no role','jadro/fs/podpis_paczki.cpp','kontekst.podpis_ok=true;','kontekst.podpis_ok=true;kontekst.wbudowany=true;')]:
 with tempfile.TemporaryDirectory(prefix='identity-crypto-mut-') as td:
  d=Path(td)
  for file in ('podpis_paczki.cpp','podpis_paczki.h'):(d/file).write_text((ROOT/'jadro/fs'/file).read_text())
  p=d/Path(path).name;source=p.read_text();assert old in source;p.write_text(source.replace(old,new,1))
  source=(ROOT/'testy/test_podpis_paczki_host.cpp').read_text().replace('../jadro/fs/podpis_paczki.cpp',str(d/'podpis_paczki.cpp'))
  (d/'test.cpp').write_text(source)
  cmd=['g++-13','-std=c++17','-O1','-g','-fno-pie','-no-pie','-fsanitize=address,undefined','-I'+td,'-I.signature-test',*inc,'-DMBEDTLS_CONFIG_FILE="podpis_host_config.h"','-Ibiblioteki/mbedtls/include',str(d/'test.cpp'),*[str(p) for p in (ROOT/'.signature-test').glob('*-host.o')],'-Wl,--gc-sections','-o',str(d/'test')]
  subprocess.run(cmd,cwd=ROOT,check=True,capture_output=True,timeout=90)
  r=subprocess.run([d/'test','test_dzwieku.bin','.signature-test/test.podpis'],cwd=ROOT,capture_output=True,timeout=30)
  assert r.returncode!=0 and b'Assertion' in r.stderr,(name,r.returncode,r.stderr)
  print('PASS: assertion detected mutation — '+name,flush=True)
