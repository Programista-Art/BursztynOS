#!/usr/bin/env python3
"""Build ordinary PZB-4 diagnostic BURs and isolated Live ISO; no security bypass."""
import json,shlex,shutil,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
out=ROOT/'.stage2b-build/integracja-etap2-pzb'
if out.exists():raise SystemExit('Refusing to overwrite previous evidence')
if shutil.disk_usage(ROOT).free < 700*1024**2:raise SystemExit('Insufficient free space for isolated staging')
out.mkdir(parents=True);probes=out/'proby';probes.mkdir()
base=['make','-j1','CXX=g++-13','CC=gcc-13']
recipe=subprocess.check_output(base+['-n','-W','programy/tarcza/tarcza.cpp','tarcza_blob.o'],cwd=ROOT,text=True).splitlines()
cc=next(shlex.split(s) for s in recipe if s.startswith('g++-13 ') and ' -c programy/tarcza/tarcza.cpp ' in s)
ld=next(shlex.split(s) for s in recipe if s.startswith('x86_64-linux-gnu-ld ') and ' -o tarcza.elf' in s)
objs=subprocess.check_output(base+['-s','--eval=tarcza-lista-objs:;@echo $(OBJS)','tarcza-lista-objs'],cwd=ROOT,text=True).strip().split()
for name,role in [('przegladarka',0),('test',1),('husarz_worker',2),('grajek',3)]:
 obj=probes/(name+'.o');elf=probes/(name+'.elf');bur=probes/(name+'.bin');blob=probes/(name+'_blob.o')
 cmd=[str(ROOT/'testy/tarcza/proba_runtime.cpp') if x=='programy/tarcza/tarcza.cpp' else str(obj) if x=='tarcza_tmp.o' else x for x in cc]
 subprocess.run(cmd+['-DPROBA_ROLA='+str(role),'-DPROBA_PORT=19090'],cwd=ROOT,check=True)
 subprocess.run([str(obj) if x=='tarcza_tmp.o' else str(elf) if x=='tarcza.elf' else x for x in ld],cwd=ROOT,check=True)
 subprocess.run(['python3','narzedzia/elftoburv2.py',str(elf),str(bur)],cwd=ROOT,check=True)
 subprocess.run(['python3','narzedzia/kompresuj_blob.py',str(bur),str(bur)+'.bz'],cwd=ROOT,check=True)
 subprocess.run(['x86_64-linux-gnu-ld','-r','-b','binary',bur.name+'.bz','-o',str(blob)],cwd=probes,check=True)
 objs=[str(blob.relative_to(ROOT)) if x==name+'_blob.o' else x for x in objs]
rel=out.relative_to(ROOT).as_posix()
args=base+[f'KERNEL={rel}/system_operacyjny.bin',f'ISO={rel}/diagnostic.iso',f'ISO_DIR={rel}/isodir',f'GRUB_CFG={rel}/isodir/boot/grub/grub.cfg','OBJS='+' '.join(objs),'iso']
(out/'command.json').write_text(json.dumps(args,indent=2)+'\n')
subprocess.run(args,cwd=ROOT,check=True)
for n in ('tarcza','shell','ustawienia'):
 shutil.copyfile(ROOT/(n+'.elf'),out/(n+'.elf'))
