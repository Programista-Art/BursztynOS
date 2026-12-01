#!/usr/bin/env python3
"""Pelny kontrolowany przebieg GUI; zawsze przywraca zwykle artefakty przez iso-dev."""
from pathlib import Path
import subprocess,sys
ROOT=Path(__file__).resolve().parents[1]
def run(args):subprocess.run(args,cwd=ROOT,check=True)
run(['make','check-tools']);run(['make','-j4','all'])
try:
 run([sys.executable,'testy/tarcza/buduj_proby.py','19090','--sprawdz-bws'])
 run([sys.executable,'testy/test_tarcza_runtime_qemu.py','--autoryzacja'])
finally:
 # Zadne zrodla ani dane uzytkownika nie sa przywracane/odrzucane. To wymuszona regeneracja blobow.
 run(['make','-j4','-W','tarcza_tmp.o','-W','przegladarka_blob.o','-W','test_blob.o','-W','husarz_worker_blob.o','-W','grajek_blob.o','iso-dev'])
