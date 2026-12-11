#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V6: opakowanie fikstur dla kampanii mutacji atrybucja-v6 / stan-v6 / migawka-v6 / uklad-v6 (testy/test_kvm3v6.py).

Runner (mutanty_audytora_6s5a.py) zapisuje zmutowane zrodlo i podaje sciezke. Opakowanie rozpoznaje modul po znaczniku
tresci (dokladnie jedno dopasowanie), tworzy KAT/moduly/ (kopie narzedzia/brb/*.py), podmienia zmutowany modul i uruchamia
testy/test_kvm3v6.py. Wyjscie bez filtrowania; kod wyjscia testu = kod opakowania. Katalogi robocze usuwane po
przebiegu (odtwarzalne; pamiec podreczna stron w zakresie obciazenia). Opakowania AUD / AUD-R pozostaja bez zmian.
"""
import pathlib
import shutil
import subprocess
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
ZNACZNIKI = [('MAGIA_DIAG3 = 0x', 'atrybucja_tablic_6s5a.py'),
             ("WERSJA_ADAPTERA = 'kvm3-3'", 'sesja_kvm3_6s5a.py'),
             ("FORMAT = 'bursztyn-migawka-6s5a'", 'migawka_6s5a.py'),
             ("WERSJA = 'granica-kvm3v4-1'", 'granica_obrazu_kvm3v4.py'),
             ("WERSJA_UKLADU = 'kvm3-1'", 'uklad_jadra_kvm3.py'),
             ('MAGIA_OBRAZU, WERSJA_OBRAZU', 'stan_v6_6s5a.py')]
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
r = subprocess.run([sys.executable, '-I', '-u', str(KORZEN / 'testy/test_kvm3v6.py'), str(rob), str(kat)],
                   stdin=subprocess.DEVNULL)
if rob.is_dir():
    shutil.rmtree(rob)
shutil.rmtree(kat)
sys.exit(r.returncode)
