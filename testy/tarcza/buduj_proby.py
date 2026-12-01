#!/usr/bin/env python3
"""Kontrolowane zwykle aplikacje, przez iso-dev. Bez zmiany zrodel i autoryzacji kernela.
Po testach konieczne make -W test_blob.o -W przegladarka_blob.o -W husarz_worker_blob.o iso-dev.
"""
from pathlib import Path
import subprocess,shlex,sys,json
ROOT=Path(__file__).resolve().parents[2]
out=ROOT/'.tarcza-test/etap3/proby';out.mkdir(parents=True,exist_ok=True)
port=int(sys.argv[1]) if len(sys.argv)>1 and sys.argv[1].isdigit() else 19090
recipe=subprocess.check_output(['make','-n','-W','programy/tarcza/tarcza.cpp','tarcza_blob.o'],cwd=ROOT,text=True).splitlines()
cc=next(shlex.split(s) for s in recipe if s.startswith('x86_64-linux-gnu-g++-13 ') and ' -c programy/tarcza/tarcza.cpp ' in s)
ld=next(shlex.split(s) for s in recipe if s.startswith('x86_64-linux-gnu-ld ') and ' -o tarcza.elf' in s)
objs=subprocess.check_output(['make','-s','--eval=tarcza-lista-objs:;@echo $(OBJS)','tarcza-lista-objs'],cwd=ROOT,text=True).strip().split()
for name,role,original in [('przegladarka',0,'przegladarka_blob.o'),('test',1,'test_blob.o'),('husarz_worker',2,'husarz_worker_blob.o'),('grajek',3,'grajek_blob.o')]:
 obj=out/(name+'.o');elf=out/(name+'.elf');bur=out/(name+'.bin');blob=out/(name+'_blob.o')
 cmd=[str(ROOT/'testy/tarcza/proba_runtime.cpp') if x=='programy/tarcza/tarcza.cpp' else str(obj) if x=='tarcza_tmp.o' else x for x in cc]
 cmd+=['-DPROBA_ROLA='+str(role),'-DPROBA_PORT='+str(port)]
 subprocess.run(cmd,cwd=ROOT,check=True)
 cmd=[str(obj) if x=='tarcza_tmp.o' else str(elf) if x=='tarcza.elf' else x for x in ld];subprocess.run(cmd,cwd=ROOT,check=True)
 subprocess.run(['python3','narzedzia/elftoburv2.py',str(elf),str(bur)],cwd=ROOT,check=True)
 subprocess.run(['python3','narzedzia/kompresuj_blob.py',str(bur),str(bur)+'.bz'],cwd=ROOT,check=True)
 subprocess.run(['x86_64-linux-gnu-ld','-r','-b','binary',bur.name+'.bz','-o',str(blob)],cwd=out,check=True)
 objs=[str(blob.relative_to(ROOT)) if x==original else x for x in objs]
if '--sprawdz-bws' in sys.argv:
 # Zmieniamy tylko wygenerowane artefakty: normalna Tarcza + testowe wejscie przed oryginalnym _start.
 # Zwykla kontrola SHA-256 obejmuje caly ten obraz; brak fixture przyznajacego uprawnienia.
 subprocess.run(['x86_64-linux-gnu-objcopy','--redefine-sym','_start=tarcza_start','tarcza_tmp.o',str(out/'tarcza-original.o')],cwd=ROOT,check=True)
 cmd=[str(ROOT/'testy/tarcza/wskazniki.cpp') if x=='programy/tarcza/tarcza.cpp' else str(out/'wskazniki.o') if x=='tarcza_tmp.o' else x for x in cc]
 subprocess.run(cmd,cwd=ROOT,check=True)
 cmd=[]
 for x in ld:
  cmd+= [str(out/'tarcza-original.o'),str(out/'wskazniki.o')] if x=='tarcza_tmp.o' else [x]
 subprocess.run(cmd,cwd=ROOT,check=True)
 subprocess.run(['python3','narzedzia/elftoburv2.py','tarcza.elf','tarcza.bin'],cwd=ROOT,check=True)
 subprocess.run(['python3','narzedzia/kompresuj_blob.py','tarcza.bin','tarcza.bin.bz'],cwd=ROOT,check=True)
 subprocess.run(['x86_64-linux-gnu-ld','-r','-b','binary','tarcza.bin.bz','-o','tarcza_blob.o'],cwd=ROOT,check=True)
 import shutil
 shutil.copyfile(ROOT/'tarcza.elf',out/'tarcza-autoryzowana.elf')
args=['make','-j4','iso-dev','OBJS='+' '.join(objs)]
(out/'polecenie.json').write_text(json.dumps(args,indent=2)+'\n')
subprocess.run(args,cwd=ROOT,check=True)
