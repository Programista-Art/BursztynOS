#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V6-AUD-R: opakowanie fikstur kampanii mutacji D1/D2/D3 (testy/test_akceptacja_kvm3v6.py).

Runner (mutanty_audytora_6s5a.py) zapisuje zmutowane zrodlo i podaje sciezke. Opakowanie rozpoznaje modul po znaczniku
tresci (dokladnie jedno dopasowanie), tworzy KAT/moduly/ (kopie narzedzia/brb/*.py), podmienia zmutowany modul i uruchamia
test_akceptacja_kvm3v6.py z KATALOG_MODULOW = kopia (wszystkie podprocesy narzedzi tez z kopii). Kod testu = kod opakowania.
"""
import pathlib
import shutil
import subprocess
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
ZNACZNIKI = [("FORMAT_REJESTRU = 'bursztyn-rejestr-akceptacji-kvm3v6'", 'akceptacja_kvm3v6.py'),
             ('MAGIA_OBRAZU, WERSJA_OBRAZU, STRONY_OBRAZU', 'stan_v6_6s5a.py'),
             ("LANCUCH_AKCEPTACJI = 'kvm3v6-aud-r-1'", 'sesja_kvm3_6s5a.py'),
             ('MAGIA_DIAG3 = 0x', 'atrybucja_tablic_6s5a.py'),
             ("RE_PY = re.compile(", 'manifest_narzedzi_kvm3p.py')]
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
r = subprocess.run([sys.executable, '-I', '-u', str(KORZEN / 'testy/test_akceptacja_kvm3v6.py'), str(rob), str(kat)],
                   stdin=subprocess.DEVNULL)
if rob.is_dir():
    shutil.rmtree(rob)
shutil.rmtree(kat)
sys.exit(r.returncode)
