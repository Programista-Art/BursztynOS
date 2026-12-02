#!/usr/bin/env python3
"""Temporary copies, control run, assert-only kills; infrastructure is an error."""
from pathlib import Path
import subprocess,json,tempfile,os,resource,time
ROOT=Path(__file__).resolve().parents[1];OUT=ROOT/'.tarcza-test/etap5b2';EVID=ROOT/'docs/bursztynowa-tarcza/dowody/etap5b2'
resource.setrlimit(resource.RLIMIT_CORE,(0,0));build=json.loads((OUT/'build.json').read_text())
env=dict(os.environ,ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
subprocess.run([OUT/'host',OUT],cwd=ROOT,check=True,capture_output=True,env=env,timeout=60)
mutations=[
 ('candidate bounds','tozsamosc_produktu.cpp','if(n>MAKS_KANDYDATOW)','if(false)'),
 ('parser bounds','tozsamosc_produktu.cpp','b.rozmiar>MAKS_DOKUMENT','false'),
 ('signature check','tozsamosc_produktu.cpp','++rsa;s=weryfikuj(v,*key);','++rsa;s=Stan::Ok;'),
 ('domain separation','tozsamosc_produktu.cpp','{release?D_RELEASE:D_SIGNATURE,32}','{release?D_RELEASE:D_SIGNATURE,31}'),
 ('all component scopes','tozsamosc_produktu.cpp','i<v.liczba();++i){Wpis e;v.wpis(i,e);bool found=false;','i<1;++i){Wpis e;v.wpis(i,e);bool found=false;'),
 ('product scope','tozsamosc_produktu.cpp','rowne(r.produkt,h.produkt,32)&&','true&&'),
 ('actual ABI','tozsamosc_produktu.cpp','e.abi==image.abi&&','true&&'),
 ('release key separation','tozsamosc_produktu.cpp','if(rowne(k.publiczny.n,AKTUALIZACJA_KLUCZ_N,256)&&rowne(k.publiczny.e,release_e,3))','if(false)'),
 ('conflict detection','tozsamosc_produktu.cpp','else if(valid>1)','else if(false)'),
 ('indeterminate suppresses valid','tozsamosc_produktu.cpp','if(uncertain)r.stan=worst;','if(false)r.stan=worst;'),
 ('zero failed output','tozsamosc_produktu.cpp','if(r.stan!=Stan::Uwierzytelniona)r.tozsamosc={};','if(false)r.tozsamosc={};'),
 ('channel preservation','tozsamosc_produktu.cpp','out.kanal=h.kanal;','out.kanal=0;'),
 ('crypto cleanup','krypto_weryfikacja.h','mbedtls_rsa_free(&c);return result;','return result;'),
 ('checked SHA error','tozsamosc_produktu.cpp','auto s=skrot_dokumentu(v,false,digest);if(s!=Stan::Ok)return s;','auto s=skrot_dokumentu(v,false,digest);'),
 ('component order','tozsamosc_produktu.cpp','(i&&!mniej(e-128,e,16))','false'),
 ('duplicate image','tozsamosc_produktu.cpp','if(le(a+24,8)==size&&rowne(a+32,e+32,32))return Stan::ZlyFormat;','if(false)return Stan::ZlyFormat;'),
 ('header reserved zero','tozsamosc_produktu.cpp','if(!zera(p+152,104))return Stan::ZlyFormat;','if(false)return Stan::ZlyFormat;'),
]
results=[]
for name,file,old,new in mutations:
 with tempfile.TemporaryDirectory(prefix='identity5b2-mut-') as td:
  d=Path(td)
  for filename in ['tozsamosc_produktu.h','tozsamosc_produktu.cpp','krypto_weryfikacja.h']:
   text=(ROOT/'jadro/fs'/filename).read_text()
   text=text.replace('../aktualizacja/aktualizacja_klucz.h',str(ROOT/'jadro/aktualizacja/aktualizacja_klucz.h'))
   if filename==file:
    assert text.count(old)==1,(name,text.count(old));text=text.replace(old,new)
    if name=='parser bounds':text=text.replace('count>MAKS_KOMPONENTOW','false')
   (d/filename).write_text(text)
  cmd=[build['cpp'][0],'-I'+td,*build['cpp'][1:],'testy/tozsamosc_produktu/host.cpp','testy/tozsamosc_produktu/hooks.cpp',str(d/'tozsamosc_produktu.cpp'),*build['link'],'-o',str(d/'host')]
  c=subprocess.run(cmd,cwd=ROOT,capture_output=True,env=env,timeout=120)
  if c.returncode:raise RuntimeError('INFRA compilation '+name+' '+c.stderr.decode()[-1500:])
  r=subprocess.run([d/'host',OUT],cwd=ROOT,capture_output=True,env=env,timeout=60)
  killed=r.returncode!=0 and b'Assertion' in r.stderr
  results.append(dict(name=name,compiled=True,killed_by_assertion=killed,returncode=r.returncode,stderr=r.stderr.decode()[:600]))
  (EVID/'mutacje-nowe.json').write_text(json.dumps(results,indent=2)+'\n')
  assert killed,(name,r.returncode,r.stdout,r.stderr)
  print('PASS assertion killed:',name,flush=True)
