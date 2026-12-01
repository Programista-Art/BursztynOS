#!/usr/bin/env python3
"""Mutacje agregacji i blokady cleanup. Nieudana kompilacja zawsze jest FAIL."""
from pathlib import Path
import resource,shlex,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
resource.setrlimit(resource.RLIMIT_CORE,(0,0))
# Mutant jest porównywany wyłącznie z przechodzącym testem bazowym.
subprocess.run(['make', 'test-tarcza-dziennik-v2-host', 'test-pzb-domeny-host', 'test-pzb-socket-host'],cwd=ROOT,check=True,capture_output=True)
def run_test(cmd):
 subprocess.run(cmd,cwd=ROOT,check=True,capture_output=True)
 r=subprocess.run([cmd[cmd.index('-o')+1]],cwd=ROOT,capture_output=True)
 assert r.returncode!=0 and b'Assertion' in r.stderr,'Mutant nie wykryty asercją'
for name,old,new in [
 ('laczenie generacji','a.generacja==b.generacja','true'),
 ('laczenie domen','a.domena==b.domena','true'),
 ('laczenie celow','a.generacja_celu==b.generacja_celu','true'),
 ('utrata licznika powtorzen','nasyc(a.wystapienia,1)','(void)0'),
 ('flood nieuprawnionego zarzadzania wypiera polityke','(e.bws==115&&e.pzb<=PZB_ZAUFANE&&e.kategoria!=ZARZADZANIE_ODMOWA)','(e.bws==115)'),
 ('identyczna odmowa PZB3 wypiera polityke','&&e.kategoria!=ZARZADZANIE_ODMOWA',''),
 ('flood usuwa polityke','(e.bws==115&&e.pzb<=PZB_ZAUFANE&&e.kategoria!=ZARZADZANIE_ODMOWA)||e.kategoria==ZMIANA_POLITYKI||e.kategoria==PRZYWROCENIE','false'),
]:
 with tempfile.TemporaryDirectory(prefix='tarcza-v2-mut-') as td:
  d=Path(td);s=(ROOT/'jadro/bws/tarcza.h').read_text();assert old in s
  # Hash fixed only in mutants testing equivalence, to force collision of differing identities.
  if name.startswith('laczenie'):s=s.replace('return uint32_t(h^(h>>32))&1023U;','return 0;')
  (d/'tarcza.h').write_text(s.replace(old,new))
  run_test(['g++-13','-std=c++17','-O1','-I'+td,'-I'+str(ROOT/'jadro/bws'),str(ROOT/'testy/test_tarcza_dziennik_v2.cpp'),'-o',str(d/'test')])
  print('PASS: mutacja wykryta — '+name,flush=True)
for name,old,new in [
 ('brak blokady domeny podczas cleanup','if(!tabela.rozpocznij_zmiane(id))return ZAJETY;','if(false)return ZAJETY;'),
 ('brak ponownej autoryzacji','if(autoryzacja&&!autoryzacja(kontekst))','if(false)'),
 ('brak kontroli konca celu','stan==PROCES_PUSTY||stan==PROCES_KONCZACY||stan==PROCES_ZABLOKOWANY','false'),
]:
 with tempfile.TemporaryDirectory(prefix='tarcza-cleanup-mut-') as td:
  d=Path(td);s=(ROOT/'jadro/bws/pzb_domeny.cpp').read_text();assert old in s
  (d/'pzb_domeny.cpp').write_text(s.replace(old,new))
  lines=subprocess.check_output(['make','-n','test-pzb-domeny-host'],cwd=ROOT,text=True).splitlines()
  cmd=next(shlex.split(x) for x in lines if x.startswith('g++-13 ') and 'test_pzb_domeny_runtime.cpp' in x)
  cmd=[str(d/'pzb_domeny.cpp') if x=='jadro/bws/pzb_domeny.cpp' else x for x in cmd];cmd[cmd.index('-o')+1]=str(d/'test')
  run_test(cmd);print('PASS: mutacja wykryta — '+name,flush=True)

with tempfile.TemporaryDirectory(prefix='tarcza-idle-mut-') as td:
 d=Path(td);s=(ROOT/'jadro/bws/pzb_delegacja.cpp').read_text();old='if(!k)return false;';assert old in s
 (d/'pzb_delegacja.cpp').write_text(s.replace(old,'if(!k)return true;'))
 lines=subprocess.check_output(['make','-n','test-pzb-socket-host'],cwd=ROOT,text=True).splitlines()
 cmd=next(shlex.split(x) for x in lines if x.startswith('g++-13 ') and 'test_pzb_socket_host.cpp' in x)
 cmd=[str(d/'pzb_delegacja.cpp') if x=='jadro/bws/pzb_delegacja.cpp' else x for x in cmd];cmd[cmd.index('-o')+1]=str(d/'test')
 run_test(cmd);print('PASS: mutacja wykryta — adapter po completion przywraca bazowe prawa',flush=True)
