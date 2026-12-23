#!/usr/bin/env python3
"""Faza 6-S.5a-AUD: opakowanie fikstur dla kampanii mutacji modulow migawki / audytu offline / inspekcji IST.

Runner (mutanty_audytora_6s5a.py) zapisuje zmutowane zrodlo jako KAT/audyt_tablic.py i podaje sciezke. Opakowanie
rozpoznaje modul po znaczniku tresci, tworzy KAT/moduly/ (kopie narzedzia/brb/*.py), podmienia zmutowany modul i uruchamia
wlasciwe fikstury (wyjscie przekazywane bez filtrowania; kod wyjscia fikstur = kod opakowania).
"""
import pathlib
import shutil
import subprocess
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
ZNACZNIKI = [("FORMAT = 'bursztyn-migawka-6s5a'", 'migawka_6s5a.py', 'test_migawka_6s5a.py'),
             ('def zapisz(sciezka, wynik):', 'audyt_offline_6s5a.py', 'test_migawka_6s5a.py'),
             ('def inspekcja_ist(', 'inspekcja_ist_6s5a.py', 'test_inspekcja_ist_6s5a.py')]
mut = pathlib.Path(sys.argv[1])
tekst = mut.read_text(encoding='utf-8')
traf = [(m, t) for z, m, t in ZNACZNIKI if z in tekst]
if len(traf) != 1:
    print(f'opakowanie: nie rozpoznano modulu ({len(traf)} dopasowan)')
    sys.exit(3)
modul, test = traf[0]
kat = mut.parent / 'moduly'
kat.mkdir()
for p in (KORZEN / 'narzedzia/brb').glob('*.py'):
    shutil.copy2(p, kat / p.name)
(kat / modul).write_text(tekst, encoding='utf-8')
arg = [str(mut.parent / 'rob'), str(kat)] if test == 'test_migawka_6s5a.py' else [str(kat)]
r = subprocess.run([sys.executable, '-I', '-u', str(KORZEN / 'testy' / test), *arg], stdin=subprocess.DEVNULL)
sys.exit(r.returncode)
