#!/usr/bin/env python3
"""Mutacje tylko kopii, udana kompilacja i asercja sa wymagane."""
from pathlib import Path
import subprocess,tempfile,shlex,resource
ROOT=Path(__file__).resolve().parents[1]
resource.setrlimit(resource.RLIMIT_CORE,(0,0))
# Mutant jest porównywany wyłącznie z przechodzącym testem bazowym.
subprocess.run(['make', 'test-pzb-operator-host', 'test-pzb-zarzadzanie-host', 'test-pzb-delegacja-host'],cwd=ROOT,check=True,capture_output=True)
for name,old,new in [
 ('brak nowej interakcji','s->wejscie<=s->przygotowane_wejscie||s->pochodzenie<=s->chwila_przygotowania||!akcja(*s,tick,fokus)','false'),
 ('brak zwiazania celu','z.pid!=a.pid||z.generacja!=a.generacja||z.domena!=a.domena||z.rewizja!=a.rewizja||z.ograniczenia!=a.ograniczenia','false'),
 ('stare zdarzenie z kolejki jako potwierdzenie','s->pochodzenie<=s->chwila_przygotowania','false'),
 ('brak TTL','tick>s->termin','false'),
 ('utrata fokusu nie uniewaznia tokenu','epoka!=s->epoka_fokusu','false'),
 ('ponowne uzycie potwierdzenia','s->token=0; // jednorazowe rowniez przy odmowie','/* brak zuzycia */'),
]:
 src=(ROOT/'jadro/bws/pzb_operator.h').read_text();assert old in src
 with tempfile.TemporaryDirectory(prefix='pzb-operator-mut-') as td:
  d=Path(td);(d/'pzb_operator.h').write_text(src.replace(old,new))
  subprocess.run(['g++-13','-std=c++17','-O1','-I'+td,'-I'+str(ROOT/'jadro/bws'),str(ROOT/'testy/test_pzb_operator_host.cpp'),'-o',str(d/'test')],check=True,capture_output=True)
  r=subprocess.run([str(d/'test')],capture_output=True);assert r.returncode!=0 and b'Assertion' in r.stderr,name
  print('PASS: mutacja wykryta — '+name,flush=True)
for name,old,new in [
 ('inspekcja daje mutacje','pzb_ma_prawa(&p,PRAWO_ZARZADZANIE_POLITYKA)','pzb_ma_prawa(&p,PRAWO_INSPEKCJA_BEZPIECZENSTWA)'),
 ('pominięcie tozsamosci obrazu','loader_tarcza_zweryfikowana(uint32_t(p.pid),g)','true'),
 ('pominięcie rewizji domeny','d->rewizja!=z.rewizja || !z.rewizja','false'),
]:
 src=(ROOT/'jadro/bws/syscalls.cpp').read_text();assert old in src
 with tempfile.TemporaryDirectory(prefix='pzb-api-mut-') as td:
  d=Path(td);(d/'syscalls.cpp').write_text(src.replace(old,new))
  fixture=(ROOT/'testy/pzb_fs_harness.h').read_text().replace('../jadro/bws/syscalls.cpp',str(d/'syscalls.cpp')).replace('../jadro/fs/tozsamosc_systemowa.h',str(ROOT/'jadro/fs/tozsamosc_systemowa.h'))
  (d/'fixture.h').write_text(fixture)
  test=(ROOT/'testy/test_pzb_zarzadzanie_host.cpp').read_text().replace('"pzb_fs_harness.h"','"'+str(d/'fixture.h')+'"').replace('../jadro/bws/rozliczanie_io.h',str(ROOT/'jadro/bws/rozliczanie_io.h'))
  (d/'test.cpp').write_text(test)
  recipe=subprocess.check_output(['make','-n','test-pzb-zarzadzanie-host'],cwd=ROOT,text=True).splitlines()
  cmd=next(shlex.split(s) for s in recipe if s.startswith('g++-13 ') and 'test_pzb_zarzadzanie_host.cpp' in s)
  cmd=[str(d/'test.cpp') if s=='testy/test_pzb_zarzadzanie_host.cpp' else s for s in cmd];cmd[cmd.index('-o')+1]=str(d/'test')
  subprocess.run(cmd,cwd=ROOT,check=True,capture_output=True)
  r=subprocess.run([str(d/'test')],capture_output=True);assert r.returncode!=0 and b'Assertion' in r.stderr,name
  print('PASS: mutacja wykryta — '+name,flush=True)

for name,old,new in [
 ('completion nie przywraca bazowych praw','wpisy_[t.pid].generacja=t.generacja;',''),
 ('samodzielnie wystawione zlecenie','if(nadawca.pid==odbiorca.pid&&nadawca.generacja==odbiorca.generacja)status=NIEOBSLUGIWANY;',''),
 ('stara epoka po przywroceniu','d->epoka!=k->epoka','false'),
 ('pomijanie statusu zagniezdzenia','k->status!=DOZWOLONA','false'),
 ('pomijanie zakonczenia nadawcy','!zywy','false'),
 ('obcy token zakonczenia','wpisy_[t.pid].token!=token','false'),
]:
 src=(ROOT/'jadro/bws/pzb_delegacja.h').read_text();assert old in src
 with tempfile.TemporaryDirectory(prefix='pzb-zlecenie-mut-') as td:
  d=Path(td);(d/'pzb_delegacja.h').write_text(src.replace(old,new))
  subprocess.run(['g++-13','-std=c++17','-O1','-I'+td,'-I'+str(ROOT/'jadro/bws'),str(ROOT/'testy/test_pzb_delegacja_host.cpp'),'-o',str(d/'test')],check=True,capture_output=True)
  r=subprocess.run([str(d/'test')],capture_output=True);assert r.returncode!=0 and b'Assertion' in r.stderr,name
  print('PASS: mutacja wykryta — '+name,flush=True)
