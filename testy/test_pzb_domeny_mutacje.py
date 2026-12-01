#!/usr/bin/env python3
"""Mutacje kopii modelu, bez modyfikowania źródeł jądra i testów bazowych."""
import resource, subprocess, tempfile
from pathlib import Path
resource.setrlimit(resource.RLIMIT_CORE,(0,0))
ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'jadro/bws/pzb_domeny.h').read_text()
# Mutant jest porównywany wyłącznie z przechodzącym testem bazowym.
subprocess.run(['make', 'test-pzb-domeny-host', 'test-pzb-socket-host'],cwd=ROOT,check=True,capture_output=True)
mutations={
 'pominięcie ograniczeń domeny':('p->bazowe & ~ograniczenia(t)','p->bazowe'),
 'pominięcie generacji procesu':('procesy_[t.pid].generacja==t.generacja','true'),
 'ponowne użycie identyfikatora domeny':('nastepna_++,0,0,zarzadzalna','1,0,0,zarzadzalna'),
 'przekroczenie pułapu bazowego':('p->bazowe & ~ograniczenia(t)','uint64_t(PRAWA_ZNANE) & ~ograniczenia(t)'),
 'przyjęcie starego kontekstu IPC':('return zywy && p&&p->domena==id;','return true;'),
}
for name,(old,new) in mutations.items():
 assert old in source
 with tempfile.TemporaryDirectory(prefix='pzb-mutacja-') as d:
  path=Path(d);(path/'pzb_domeny.h').write_text(source.replace(old,new))
  subprocess.run(['g++-13','-std=c++17','-O1','-I'+d,'-I'+str(ROOT/'jadro/bws'),str(ROOT/'testy/test_pzb_domeny_host.cpp'),'-o',str(path/'test')],check=True)
  r=subprocess.run([str(path/'test')],capture_output=True)
  assert r.returncode!=0 and b'Assertion' in r.stderr,'Mutacja przeżyła: '+name
  print('PASS: wykryto mutację — '+name)

def mutation_cpp(name,source_path,old,new,target,test_source):
 source_path=ROOT/source_path
 text=source_path.read_text();assert old in text
 with tempfile.TemporaryDirectory(prefix='pzb-runtime-mutacja-') as d:
  import shlex
  d=Path(d);mutated=d/'mutant.cpp';mutated.write_text(text.replace(old,new))
  recipe=subprocess.check_output(['make','-n',target],cwd=ROOT,text=True).splitlines()
  command=next(shlex.split(line) for line in recipe if line.startswith('g++-13 ') and test_source in line)
  if 'test_pzb_socket_host.cpp' in test_source:
   test=d/'test.cpp';test.write_text((ROOT/test_source).read_text().replace('../jadro/bws/bws_nowoczesne.cpp',str(mutated)))
   command=[str(test) if x==test_source else x for x in command]
  else:
   command=[str(mutated) if x==str(source_path.relative_to(ROOT)) else x for x in command]
  command[command.index('-o')+1]=str(d/'test')
  subprocess.run(command,cwd=ROOT,check=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
  r=subprocess.run([str(d/'test')],cwd=ROOT,capture_output=True)
  assert r.returncode!=0 and b'Assertion' in r.stderr,'Mutacja nie została wykryta asercją: '+name
  print('PASS: wykryto mutację — '+name)
mutation_cpp('pominięcie generacji właściciela przy cofnięciu TCP','jadro/bws/bws_nowoczesne.cpp',
             'socket_stan.owner_generacja!=generacja','false','test-pzb-socket-host','testy/test_pzb_socket_host.cpp')
mutation_cpp('przyjęcie uchwytu TCP innej generacji procesu','jadro/bws/bws_nowoczesne.cpp',
             'socket_stan.owner_generacja == scheduler_generacja_procesu(aktualny_pid)','true','test-pzb-socket-host','testy/test_pzb_socket_host.cpp')
mutation_cpp('zmiana domeny podczas zajętej operacji sieciowej','jadro/bws/pzb_domeny.cpp',
             'if(siec_operacja_trwa())return ZAJETY;','if(false)return ZAJETY;','test-pzb-domeny-host','testy/test_pzb_domeny_runtime.cpp')
