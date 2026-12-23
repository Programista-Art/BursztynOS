#!/usr/bin/env python3
"""Faza 6-S.5a-V6-OBS-R: opakowanie fikstur kampanii mutacji (runner mutanty_audytora_6s5a.py, bez zmian).

Rozpoznaje modul po znaczniku tresci (dokladnie jedno dopasowanie), tworzy KAT/moduly/ (kopie narzedzia/brb/*.py),
podmienia zmutowany modul i uruchamia testy: zawsze testy/test_kontekst_v6_6s5a.py; dla akceptacja_kvm3v6.py takze
testy/test_akceptacja_kvm3v6.py; dla sesja_kvm3_6s5a.py takze testy/test_sesja_kvm3_6s5a.py. Kod: 1 gdy ktorykolwiek
test zwrocil 1 (wykrycie liczy runner + analiza linii FAIL), inaczej najwyzszy kod. Bez QEMU.
"""
import pathlib
import shutil
import subprocess
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
ZNACZNIKI = [("WERSJA = 'v6-obs-r-1'", 'kontekst_v6_6s5a.py', ()),
             ("FORMAT_REJESTRU = 'bursztyn-rejestr-akceptacji-kvm3v6'", 'akceptacja_kvm3v6.py', ('test_akceptacja_kvm3v6',)),
             ("LANCUCH_AKCEPTACJI = 'kvm3v6-obs-r-1'", 'sesja_kvm3_6s5a.py', ('test_sesja_kvm3_6s5a',))]
mut = pathlib.Path(sys.argv[1])
tekst = mut.read_text(encoding='utf-8')
traf = [(m, t) for z, m, t in ZNACZNIKI if z in tekst]
if len(traf) != 1:
    print(f'opakowanie: nie rozpoznano modulu ({len(traf)} dopasowan)')
    sys.exit(3)
kat = mut.parent / 'moduly'
kat.mkdir()
for p in (KORZEN / 'narzedzia/brb').glob('*.py'):
    shutil.copy2(p, kat / p.name)
(kat / traf[0][0]).write_text(tekst, encoding='utf-8')
kody = []
for i, t in enumerate(('test_kontekst_v6_6s5a',) + traf[0][1]):
    rob = mut.parent / f'rob-{i}'
    kody.append(subprocess.run([sys.executable, '-I', '-u', str(KORZEN / f'testy/{t}.py'), str(rob), str(kat)],
                               stdin=subprocess.DEVNULL).returncode)
    if rob.is_dir():
        shutil.rmtree(rob)
shutil.rmtree(kat)
sys.exit(1 if 1 in kody else max(kody))
