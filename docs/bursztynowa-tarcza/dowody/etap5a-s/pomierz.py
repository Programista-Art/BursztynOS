#!/usr/bin/env python3
import json,subprocess,re,hashlib,platform
from pathlib import Path
ROOT=Path(__file__).resolve().parents[4]
p=Path(__file__).resolve().parent
for cmd,name in [(['size','-A','system_operacyjny.bin'],'final-size.txt'),(['readelf','-lW','system_operacyjny.bin'],'final-ptload.txt'),(['nm','-n','system_operacyjny.bin'],'final-nm.txt')]:
 (p/name).write_bytes(subprocess.check_output(cmd,cwd=ROOT))
def sections(file):return {line.split()[0]:int(line.split()[1]) for line in (p/file).read_text().splitlines() if re.match(r'^\.(text|rodata|data|bss)\s',line)}
def end(file):return int(re.search(r'^([0-9a-f]+)\s+\w\s+__kernel_end$',(p/file).read_text(),re.M)[1],16)
def sha(file):return hashlib.sha256((ROOT/file).read_bytes()).hexdigest()
a=sections('baseline-size.txt');b=sections('final-size.txt');x=end('baseline-nm.txt');y=end('final-nm.txt')
paths=['tarcza.bin','menedzer_zadan.bin','menedzer_okien.bin','shell.bin','przegladarka.bin','husarz_worker.bin']
r={'baseline_head':'273d00455b33336452e123e153c3a61c976384a6','baseline_end':hex(x),'final_end':hex(y),'end_delta':y-x,'headroom_E00000':0xe00000-y,'headroom_F00000':0xf00000-y,'sections':{n:{'before':a[n],'after':b[n],'delta':b[n]-a[n]} for n in a},'kernel_sha256':sha('system_operacyjny.bin'),'iso_sha256':sha('BursztynOS-dev.iso'),'apps':[{ 'path':n,'sha256':sha(n),'bytes':(ROOT/n).stat().st_size,'v2_stack_bytes':int.from_bytes((ROOT/n).read_bytes()[126:128],'little')*4096} for n in paths]}
(p/'pamiec.json').write_text(json.dumps(r,indent=2)+'\n')
s={'platform':platform.platform(),'gcc':subprocess.check_output(['gcc-13','--version'],text=True).splitlines()[0],'g++':subprocess.check_output(['g++-13','--version'],text=True).splitlines()[0],'qemu':subprocess.check_output(['qemu-system-x86_64','--version'],text=True).splitlines()[0],'cpu':next(s.split(':',1)[1].strip() for s in Path('/proc/cpuinfo').read_text().splitlines() if s.startswith('model name')),'physical_Bursztyn_OS':'NOT RUN','QEMU':'TCG, single CPU, disposable or RAM only, no user disk','benchmark':'host GCC13 -O2 without sanitizers, steady_clock; 32 warmup + 256 samples per run; baseline,after,after,baseline; no affinity or frequency lock'}
(p/'srodowisko.json').write_text(json.dumps(s,ensure_ascii=False,indent=2)+'\n');print(json.dumps(r,indent=2))
