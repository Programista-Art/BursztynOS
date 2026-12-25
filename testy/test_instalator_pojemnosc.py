#!/usr/bin/env python3
"""Pojemność planu instalatora: buduje test hosta z niezmienionych fragmentów kernel.cpp i uruchamia jego części po kolei.

Użycie: test_instalator_pojemnosc.py [MANIFEST.tsv]   (bez manifestu: część produkcyjna jest pominięta i wypisana)
Nie uruchamia QEMU i nie dotyka istniejących dysków; obrazy testowe powstają w .installertest/pojemnosc-*.
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'testy'))
from test_dzwieku_repair import function  # noqa: E402

OUT = ROOT / '.installertest/pojemnosc'
CZESCI = {0: 'odrzucenia i geometria', 1: 'błędy i anulowanie', 2: '1–640 plików', 3: 'manifest produkcyjny'}


def fragmenty(kernel):
    a = kernel[kernel.index('bool scisla_instalacja='):kernel.index('/* =========================================================================\n * SYSTEM PLIKOW')]
    b = kernel[kernel.index('const InstalacjaPlikow::Diagnoza* kernel_diagnoza_instalacji(){'):kernel.index('static uint64_t t_kernel_ready_us')]
    # Galeria: od odczytu modulu do konca funkcji kopiujacych (bez importow systemu live, ktore sa w tym samym bloku).
    g = kernel[kernel.index('void galeria_log_liczba('):kernel.index('#include "bsf/bootstrap.inc"')]
    c = '\n'.join(re.findall(r'^extern "C" (?:bool|void) galeria_instaluj_\w+\(.*\}$', kernel, re.M))
    pomoc = [function(kernel, n) for n in ('tekst_rowny', 'uint_do_str', 'dolacz_tekst', 'dlugosc_tekstu_u32', 'pobierz_rozmiar_bloba')]
    return '\n'.join(pomoc + [a, g, c, b])


def uruchom_po_kolei(zadania, env):
    """Jeden proces z sanitizerami naraz: kilka jednocześnie przekraczało pamięć hosta. Log każdej części zostaje na dysku.
    zadania: (opis, plik logu, polecenie, dodatkowe zmienne środowiska). Zwraca liczbę nieudanych części."""
    zle = 0
    for opis, plik, polecenie, dodatki in zadania:
        start = time.monotonic()
        with plik.open('w', encoding='utf-8') as log:
            p = subprocess.Popen(polecenie, cwd=ROOT, env={**env, **dodatki}, stdout=log, stderr=subprocess.STDOUT)
            _, stan, zuzycie = os.wait4(p.pid, 0)
        p.returncode = kod = os.waitstatus_to_exitcode(stan)
        print(f'--- {opis} (kod {kod}, {time.monotonic() - start:.0f} s, szczyt pamięci procesu {zuzycie.ru_maxrss // 1024} MiB)\n'
              + plik.read_text(encoding='utf-8', errors='replace'), flush=True)
        zle += kod != 0
    return zle


def main():
    kernel = (ROOT / 'jadro/rdzen/kernel.cpp').read_text(encoding='utf-8')
    if re.search(r'MAKS_PLANOWANYCH_PLIKOW|MAKS_PLIKOW_KONTROLNYCH', kernel):
        raise SystemExit('kernel.cpp: wróciła stała pojemność planu')
    if re.search(r'(PlanowanyPlik|PlikKontrolny|uint32_t)\s+(planowane_pliki|pliki_kontrolne|segmenty_kontrolne)\s*\[', kernel):
        raise SystemExit('kernel.cpp: plan znowu jest tablicą statyczną')
    inst = (ROOT / 'jadro/gui/instalator.cpp').read_text(encoding='utf-8')
    podglad = inst[inst.index('r.operacja==INST_PODGLAD'):inst.index('r.operacja==INST_POTWIERDZ')]
    potwierdz = inst[inst.index('r.operacja==INST_POTWIERDZ'):inst.index('r.operacja==INST_KROK')]
    if 'kernel_przygotuj_plan_instalacji(' not in podglad or 'kernel_plan_instalacji_gotowy()' not in potwierdz:
        raise SystemExit('instalator.cpp: plan nie jest sprawdzany przed pierwszym zapisem')
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / 'instalator_jadro.inc').write_text(fragmenty(kernel), encoding='utf-8')
    inkl = ['-I.', '-I' + str(OUT), *('-Ijadro/' + d for d in ('arch', 'mm', 'fs', 'bws', 'gui', 'siec', 'aktualizacja', 'diag', 'rdzen')),
            '-Isterowniki/magazyn', '-Isterowniki/czas']
    flagi = [os.environ.get('HOST_CXX', 'g++-13'), '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-fno-omit-frame-pointer', *inkl,
             '-DBURSZTYN_PSF_HOST_TEST', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined']
    prog = OUT / 'test'
    subprocess.run([*flagi, 'testy/test_instalator_pojemnosc.cpp', 'jadro/fs/storage_format.cpp', 'jadro/fs/psf.cpp', '-o', prog],
                   cwd=ROOT, check=True)
    manifest = sys.argv[1] if len(sys.argv) > 1 else None
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
    zadania = []
    for nr, opis in CZESCI.items():
        if nr == 3 and not manifest:
            print('POMINIĘTO: manifest produkcyjny (nie podano ścieżki)')
            continue
        kat = OUT.parent / f'pojemnosc-{nr}'
        kat.mkdir(exist_ok=True)
        zadania.append((opis, kat / 'log.txt', [prog, manifest or '-', ROOT / 'kalkulator.bin.bz', kat, str(nr)], {}))
    return 1 if uruchom_po_kolei(zadania, env) else 0


if __name__ == '__main__':
    sys.exit(main())
