#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V5: opakowanie fikstur dla kampanii mutacji "przygotowanie" (przygotowanie_kvm3v5.py).

Runner (mutanty_audytora_6s5a.py) zapisuje zmutowane zrodlo i podaje sciezke. Opakowanie rozpoznaje modul po znaczniku
tresci (dokladnie jedno dopasowanie), tworzy KAT/moduly/ (kopie narzedzia/brb/*.py), podmienia zmutowany modul i uruchamia
testy/test_przygotowanie_kvm3v5.py. Wyjscie bez filtrowania; kod wyjscia testu = kod opakowania. Katalogi robocze usuwane po
przebiegu (odtwarzalne; pamiec podreczna stron w zakresie obciazenia). Opakowania AUD / AUD-R pozostaja bez zmian.
"""
import pathlib
import shutil
import subprocess
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
ZNACZNIKI = [("WERSJA = 'przygotowanie-kvm3v5-1'", 'przygotowanie_kvm3v5.py')]
mut = pathlib.Path(sys.argv[1])
tekst = mut.read_text(encoding='utf-8')
traf = [m for z, m in ZNACZNIKI if z in tekst]
if len(traf) != 1:
    print(f'opakowanie: nie rozpoznano modulu ({len(traf)} dopasowan)')
    sys.exit(3)
kat = mut.parent / 'moduly'
kat.mkdir()
for p in (KORZEN / 'narzedzia/brb').glob('*.py'):
    shutil.copy2(p, kat / p.name)
(kat / traf[0]).write_text(tekst, encoding='utf-8')
rob = mut.parent / 'rob'
r = subprocess.run([sys.executable, '-I', '-u', str(KORZEN / 'testy/test_przygotowanie_kvm3v5.py'), str(rob), str(kat)],
                   stdin=subprocess.DEVNULL)
if rob.is_dir():
    shutil.rmtree(rob)
shutil.rmtree(kat)
sys.exit(r.returncode)
