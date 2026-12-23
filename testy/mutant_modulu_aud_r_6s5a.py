#!/usr/bin/env python3
"""Faza 6-S.5a-AUD-R: opakowanie fikstur dla kampanii mutacji (migawka-r / offline-r / atrybucja-r / sesja-r).

Runner (mutanty_audytora_6s5a.py) zapisuje zmutowane zrodlo i podaje sciezke. Opakowanie rozpoznaje modul po znaczniku
tresci (dokladnie jedno dopasowanie), tworzy KAT/moduly/ (kopie narzedzia/brb/*.py), podmienia zmutowany modul i
uruchamia fikstury AUD-R: test_aud_r_6s5a.py (migawka, offline, atrybucja) albo test_sesja_kvm3_6s5a.py (adapter).
Wyjscie fikstur bez filtrowania; kod wyjscia fikstur = kod opakowania. Po przebiegu katalogi rob/ i moduly/
sa usuwane (odtwarzalne; ograniczenie pamieci podrecznej stron w zakresie obciazenia). Historyczne opakowanie
(mutant_modulu_aud_6s5a.py) pozostaje bez zmian.
"""
import pathlib
import shutil
import subprocess
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
ZNACZNIKI = [("FORMAT = 'bursztyn-migawka-6s5a'", 'migawka_6s5a.py', 'test_aud_r_6s5a.py'),
             ("'PASS-SYNTETYCZNY': ", 'audyt_offline_6s5a.py', 'test_aud_r_6s5a.py'),
             ('OGRANICZENIA = (', 'atrybucja_tablic_6s5a.py', 'test_aud_r_6s5a.py'),
             ("WERSJA_ADAPTERA = 'kvm3-1'", 'sesja_kvm3_6s5a.py', 'test_sesja_kvm3_6s5a.py')]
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
rob = mut.parent / 'rob'
r = subprocess.run([sys.executable, '-I', '-u', str(KORZEN / 'testy' / test), str(rob), str(kat)], stdin=subprocess.DEVNULL)
# Katalog roboczy fikstur (~120 MB, w pelni odtwarzalny) usuwany po przebiegu: pamiec podreczna stron zapisanych
# plikow jest liczona do zakresu obciazenia i bez tego narasta miedzy mutantami (strażnik W6). Dowod mutanta =
# wyjscie.log + kod wyjscia (runner); rozmiar usunietego katalogu zapisany obok.
if rob.is_dir():
    rozm = sum(p.stat().st_size for p in rob.rglob('*') if p.is_file())
    shutil.rmtree(rob)
    (mut.parent / 'rob-usuniety.txt').write_text(f'{rozm} B usunietych po przebiegu fikstur\n')
shutil.rmtree(kat)
sys.exit(r.returncode)
