#!/usr/bin/env python3
"""Faza 4C-D: kontrola negatywna i pozytywna analizatora ramek stosu (narzedzia/analiza_stosu.py).

Nieniszczace: fixture'y powstaja WYLACZNIE w izolowanym katalogu (domyslnie .stos-test/), nigdy w katalogu
glownym repozytorium; skrypt niczego nie usuwa poza wlasnym katalogiem roboczym. Sprawdza, ze analizator:
  1. przepuszcza poprawny zestaw (kod 0),
  2. ODRZUCA ramke powyzej 6144 B (kod 1) - kontrola negatywna,
  3. ODRZUCA brakujacy .su przy --fail-on-missing,
  4. ODRZUCA .su starszy od .o przy --sprawdz-swiezosc,
  5. akceptuje ramke rowna limitowi (granica: > limit, nie >=).
"""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ANALIZATOR = ROOT / 'narzedzia/analiza_stosu.py'
OUT = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / '.stos-test'
if OUT == ROOT or ROOT not in OUT.parents:
    sys.exit('[TEST STOSU] katalog roboczy musi byc podkatalogiem repozytorium (nie korzeniem)')

MAKEFILE = 'OBJS := \\\n\talfa.o \\\n\tbeta.o \\\n\tboot.o\n\nwszystko:\n\t@true\n'


def zestaw(nazwa, su, swieze=True):
    d = OUT / nazwa
    d.mkdir(parents=True, exist_ok=True)
    (d / 'Makefile').write_text(MAKEFILE)
    for f in d.glob('*.su'):
        f.unlink()   # tylko wlasne fixture'y w izolowanym katalogu
    for obj in ('alfa.o', 'beta.o'):
        (d / obj).write_bytes(b'\0')
    for plik, linie in su.items():
        (d / plik).write_text(''.join(f'{l}\n' for l in linie))
    if not swieze:
        t = os.path.getmtime(d / 'alfa.o')
        os.utime(d / 'alfa.su', (t - 100, t - 100))
    else:
        t = os.path.getmtime(d / 'alfa.o') + 1
        for plik in su:
            os.utime(d / plik, (t, t))
    return d


def analizuj(d, *dodatkowe):
    r = subprocess.run([sys.executable, str(ANALIZATOR), '--dir', str(d), '--makefile', str(d / 'Makefile'),
                        '--max-frame', '6144', '--warn-frame', '3072', *dodatkowe], capture_output=True, text=True)
    (d / 'wynik.txt').write_text(r.stdout + r.stderr)
    return r.returncode, r.stdout


bledy = 0


def sprawdz(opis, warunek):
    global bledy
    print(('PASS ' if warunek else 'FAIL ') + opis)
    bledy += 0 if warunek else 1


ok = {'alfa.su': ['a.cpp:1:1:void f()\t1024\tstatic'], 'beta.su': ['b.cpp:2:1:void g()\t512\tdynamic,bounded']}
kod, _ = analizuj(zestaw('poprawny', ok), '--fail-on-missing', '--sprawdz-swiezosc')
sprawdz('poprawny zestaw przyjety (kod 0)', kod == 0)

zly = {'alfa.su': ['a.cpp:1:1:void za_duza()\t7000\tstatic'], 'beta.su': ok['beta.su']}
kod, out = analizuj(zestaw('za_duza_ramka', zly), '--fail-on-missing')
sprawdz('kontrola negatywna: ramka 7000 B odrzucona (kod 1)', kod == 1 and 'za_duza' in out and 'BLAD KRYTYCZNY' in out)

zly_b = {'alfa.su': ok['alfa.su'], 'beta.su': ['b.cpp:2:1:void wielka()\t6200\tdynamic,bounded']}
kod, _ = analizuj(zestaw('za_duza_bounded', zly_b), '--fail-on-missing')
sprawdz('kontrola negatywna: dynamic,bounded 6200 B odrzucona', kod == 1)

kod, out = analizuj(zestaw('brak_su', {'alfa.su': ok['alfa.su']}), '--fail-on-missing')
sprawdz('brakujacy beta.su odrzucony przy --fail-on-missing', kod == 1 and 'beta.su' in out)

kod, out = analizuj(zestaw('nieswiezy', ok, swieze=False), '--fail-on-missing', '--sprawdz-swiezosc')
sprawdz('.su starszy niz .o odrzucony przy --sprawdz-swiezosc', kod == 1 and 'SWIEZOSCI' in out)

granica = {'alfa.su': ['a.cpp:1:1:void rowna()\t6144\tstatic'], 'beta.su': ok['beta.su']}
kod, _ = analizuj(zestaw('granica', granica), '--fail-on-missing')
sprawdz('ramka rowna limitowi 6144 B przyjeta', kod == 0)

print(f'TEST ANALIZY STOSU: {"PASS" if not bledy else f"FAIL ({bledy})"}; katalog: {OUT.relative_to(ROOT)}')
sys.exit(1 if bledy else 0)
