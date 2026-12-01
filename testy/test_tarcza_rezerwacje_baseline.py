#!/usr/bin/env python3
"""Porównanie zapisanego modelu Stage 3 i Stage 4. Tylko pliki tymczasowe, bez repo/worktree."""
from pathlib import Path
import hashlib,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
path='jadro/bws/pzb_domeny.h'
diff=(ROOT/'docs/bursztynowa-tarcza/dowody/etap4/baseline.diff').read_text()
chunk=next('diff --git '+x for x in diff.split('diff --git ')[1:] if x.startswith('a/'+path+' b/'+path+'\n'))
code='''#define BURSZTYN_PZB_MODEL_TEST
#include "pzb_domeny.h"
#include <cassert>
#include <cstdio>
int main(){using namespace PzbDomeny;Tabela t;assert(t.dodaj({2,1},{0,0},PRAWO_SIEC,true,false));unsigned n=0;
for(uint64_t g=1;g<=1000;++g){if(!t.dodaj({1,g},{0,0},PRAWO_SIEC,true,true))break;++n;auto id=t.proces({1,g})->domena;assert(t.zarejestruj_delegacje({1,g},{2,1},PRAWO_SIEC));assert(!t.ustaw_domeny({1,g},id,PRAWO_SIEC));t.usun({1,g});}
printf("Generacje: %u; wolne domeny: %u\\n",n,t.wolne_domeny());}
'''
with tempfile.TemporaryDirectory(prefix='tarcza-baseline-model-') as td:
 p=Path(td);(p/path).parent.mkdir(parents=True)
 (p/path).write_bytes(subprocess.check_output(['git','show','6879a9c7f4f27813b13fb2e44dfc71383387672d:'+path],cwd=ROOT))
 subprocess.run(['patch','--silent','-p1','-d',td],input=chunk,text=True,check=True)
 import json
 baseline=json.loads((ROOT/'docs/bursztynowa-tarcza/dowody/etap4/baseline.json').read_text())
 assert hashlib.sha256((p/path).read_bytes()).hexdigest()==baseline['sha256'][path]
 (p/'repro.cpp').write_text(code)
 for name,includes in [('baseline',[p/'jadro/bws',ROOT/'jadro/bws']),('etap4',[ROOT/'jadro/bws'])]:
  subprocess.run(['g++-13','-std=c++17','-O1',*[a for i in includes for a in ['-I',str(i)]],str(p/'repro.cpp'),'-o',str(p/'test')],check=True)
  result=subprocess.check_output([str(p/'test')],text=True);assert result==('Generacje: 15; wolne domeny: 0\n' if name=='baseline' else 'Generacje: 1000; wolne domeny: 15\n')
  print(name+': '+result.strip())
