#!/usr/bin/env python3
"""Rozszerza istniejący scenariusz: zwykłe obrazy zawsze regenerowane w finally."""
from pathlib import Path
import hashlib,json,os,subprocess,sys
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'.tarcza-test/etap4';OUT.mkdir(parents=True,exist_ok=True)
def run(args):subprocess.run(args,cwd=ROOT,check=True,env=dict(os.environ,TARCZA_QEMU_OUTPUT=str(OUT/'qemu')))
def images():return {n:hashlib.sha256((ROOT/n).read_bytes()).hexdigest() for n in ['tarcza.bin','przegladarka.bin','test.bin','husarz_worker.bin','grajek.bin']}
run(['make','check-tools']);run(['make','-j4','all']);run(['make','-j4','iso-dev'])
before=images()
try:
 run([sys.executable,'testy/tarcza/buduj_proby.py','19090','--sprawdz-bws'])
 run([sys.executable,'testy/test_tarcza_runtime_qemu.py','--autoryzacja','--etap4'])
finally:
 run(['make','-j4','-W','tarcza_tmp.o','-W','przegladarka_blob.o','-W','test_blob.o','-W','husarz_worker_blob.o','-W','grajek_blob.o','iso-dev'])
 after=images();(OUT/'zwykle-obrazy.json').write_text(json.dumps(dict(przed=before,po=after,zgodne=before==after),indent=2)+'\n')
 if before!=after:raise RuntimeError('Zwykłe obrazy aplikacji różnią się po regeneracji')
