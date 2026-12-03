#!/usr/bin/env python3
"""Faza 8-R0: kampania mutacji testow hosta BRB rozruchu zainstalowanego systemu.

Kazdy mutant to JEDNA podmiana tekstu (dokladnie jedno wystapienie) w KOPII zrodel (katalog roboczy podany
argumentem, poza drzewem repozytorium) - drzewo robocze nie jest modyfikowane (kontrola sum przed i po).
Kompilacja: g++ z flagami testow hosta BRB (ASan/UBSan), -DBRB_ZAINSTALOWANY_8R0. Wynik:
  WYKRYTY_ASERCJA   - test zakonczony bledem z liniami FAIL,
  WYKRYTY_SANITIZER - ASan/UBSan,
  PRZEZYL           - test przeszedl (mutant niewykryty),
  KOMPILACJA / LIMIT / INFRASTRUKTURA - NIE liczone jako wykrycie.
Uzycie: mutanty_8r0.py KATALOG_ROBOCZY RAPORT [--limit 300] [--fuzz 2000]
"""
import argparse
import hashlib
import pathlib
import shutil
import subprocess
import sys
import time

KORZEN = pathlib.Path(__file__).resolve().parents[2]
ZRODLA = ['rozruch/brb/wspolne/konfiguracja.cpp', 'rozruch/brb/wspolne/iso9660.cpp',
          'rozruch/brb/wspolne/moduly_rozruchu.cpp', 'rozruch/brb/wspolne/pamiec_podstawowa.cpp',
          'rozruch/brb/wspolne/zainstalowany.cpp', 'rozruch/brb/wspolne/sha256.cpp',
          'rozruch/brb/uefi/cel_zainstalowany.cpp', 'rozruch/brb/wspolne/log_szeregowy.cpp']
TEST = 'testy/test_brb_8r0_host.cpp'
FLAGI = ['-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Wpedantic', '-Wshadow', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all', '-fno-omit-frame-pointer', '-DBRB_TEST_HOSTA', '-DBRB_ZAINSTALOWANY_8R0']
Z = 'rozruch/brb/wspolne/zainstalowany.cpp'
K = 'rozruch/brb/wspolne/konfiguracja.cpp'
C = 'rozruch/brb/uefi/cel_zainstalowany.cpp'
S = 'rozruch/brb/wspolne/sha256.cpp'

MUTANTY = [
    ('G1-bez-crc-naglowka', Z, 'if (rozruch_oblicz_crc32(kopia, rozmiar) != le32(s + 16)) return BladGpt::CrcNaglowka;', ''),
    ('G2-bez-crc-wpisow', Z, 'if (rozruch_oblicz_crc32(w, n.bajty_tablicy) != n.crc_wpisow) return BladGpt::CrcWpisow;', ''),
    ('G3-bez-alternate-lba', Z, 'if (le64(s + 32) != ostatni_blok) return BladGpt::AlternateLba;', ''),
    ('G4-bez-mylba', Z, 'if (le64(s + 24) != 1) return BladGpt::MyLba;', ''),
    ('G5-bez-nakladania', Z, 'if (zakresy_nakladaja(a, b, le64(f + 32), le64(f + 40))) return BladGpt::Nakladanie;', ''),
    ('G6-bez-kolizji-stanu', Z, 'if (zakresy_nakladaja(a, b, LBA_STANU_0, LBA_STANU_1)) return BladGpt::KolizjaStanu;', ''),
    ('G7-bez-typu-esp', Z, 'if (!guid_rowne(typ, GUID_TYP_ESP)) return BladGpt::TypEsp;', ''),
    ('G8-bez-duplikatow-guid', Z, 'if (guid_rowne(uni, uni2)) return BladGpt::GuidPowtorzony;', ''),
    ('G9-wpis-poza-zakresem', Z, '|| b > n.ostatni_uzytkowy ', ''),
    ('G10-liczba-wpisow-bez-limitu', Z, 'if (liczba == 0 || liczba > GPT_MAKS_WPISOW) return BladGpt::LiczbaWpisow;',
     'if (liczba == 0) return BladGpt::LiczbaWpisow;'),
    ('S1-niejednoznacznosc-rozstrzygana', Z, 'if (p0 && p1 && k0.generacja == k1.generacja', 'if (false && p0 && p1 && k0.generacja == k1.generacja'),
    ('S2-slot-oczekujacy-akceptowany', Z, 'if (wybrana.slot_oczekujacy != BURSZTYN_SLOT_NIEZNANY) {', 'if (false) {'),
    ('S3-domyslnie-A', Z, 'w.slot = wybrana.slot_potwierdzony;', 'w.slot = 0;'),
    ('S4-obie-uszkodzone-akceptowane', Z, 'if (!p0 && !p1) return w;', ''),
    ('P1-hd-bez-prefiksu-dysku', Z, 'if (s.ostatni != dl_dysku || !dysk || brb_memcmp(dp, dysk, dl_dysku) != 0) return DopasowanieHd::TenGuidInnyDysk;', ''),
    ('P2-hd-bez-zakresu', Z, 'if (le64(h + 8) != pierwszy ||', 'if (false && le64(h + 8) != pierwszy ||'),
    ('P3-prefiks-bez-granicy-wezla', Z, '    return o == na;\n}', '    return true;\n}'),
    ('P4-wieloinstancyjna-akceptowana', Z, 'if (dp[o] == 0x7F) return false;', ''),
    ('U1-guid-wielkie-litery', Z, "    if (c >= 'a' && c <= 'f') return c - 'a' + 10;",
     "    if (c >= 'a' && c <= 'f') return c - 'a' + 10;\n    if (c >= 'A' && c <= 'F') return c - 'A' + 10;"),
    ('U2-guid-zerowy', Z, '    if (guid_zerowy(g)) return false;\n    *wy = g;', '    *wy = g;'),
    ('U3-skrot-zerowy', Z, '    if (lub == 0) return false;', ''),
    ('H1-sha-stala', S, '0x428a2f98u', '0x428a2f99u'),
    ('H2-sha-rowne-zawsze', S, '    return r == 0;\n}', '    return r == 0 || true;\n}'),
    ('H3-sha-dlugosc-bitow', S, 'const uint64_t bity = s->dlugosc * 8;', 'const uint64_t bity = s->dlugosc;'),
    ('C1-nosnik-brb-jako-cel', C, 'return porazka(log, BladCelu::DyskJestNosnikiemBrb);', 'continue;'),
    ('C2-pierwszy-z-wielu-dyskow', C, 'if (pasujace > 1) return porazka(log, BladCelu::WieleDyskow);', ''),
    ('C3-esp-niejednoznaczna-ignorowana', C,
     'if (d == DopasowanieHd::TenGuidInnyDysk || d == DopasowanieHd::TenGuidInnyZakres)\n                return porazka(log, BladCelu::EspNiejednoznaczna);', ''),
    ('C4-wiele-esp', C, 'if (++ile > 1) return porazka(log, BladCelu::WieleEsp);', '++ile;'),
    ('C5-bez-bsp', C, 'if (ile_bsp == 0) return porazka(log, BladCelu::BrakBsp);', ''),
    ('C6-partycje-jako-dyski', C, '|| m->LogicalPartition) continue;', ') continue;'),
    ('C7-stan-ignorowany', C, 'if (wy->stan.blad != BladStanu::Brak) return porazka(log, BladCelu::Stan, opis_bledu_stanu(wy->stan.blad));', ''),
    ('C8-bez-kontroli-media-id', C, '|| m->MediaId != media ', ''),
    ('C9-bsp-niejednoznaczna-ignorowana', C,
     'if (d == DopasowanieHd::TenGuidInnyDysk || d == DopasowanieHd::TenGuidInnyZakres)\n            return porazka(log, BladCelu::BspNiejednoznaczna);', ''),
    ('K1-bez-wymogu-installed', K, 'if (!token_jest(e.linia, "bursztyn.installed=1"))', 'if (false)'),
    ('K2-moduly-dozwolone', K, 'if (w_jadro || e.liczba_modulow) return WynikKonfiguracji{BladKonfiguracji::PoleZakazane, nr};',
     'if (w_jadro) return WynikKonfiguracji{BladKonfiguracji::PoleZakazane, nr};'),
    ('K3-klucze-celu-w-systemie', K, 'if (!zainst && (w_dysk || w_esp || w_bsp || w_sha[0] || w_sha[1]))', 'if (false)'),
    ('K4-installed-dla-systemu', K, '{"bursztyn.installed", W_JEDEN, 1, R_ZAINST},', '{"bursztyn.installed", W_JEDEN, 1, R_ZAINST | R_SYSTEM},'),
    ('K5-bez-skrotu', K, '(!w_sha[0] && !w_sha[1]) || ', ''),
    ('K6-guidy-rowne', K, '!brb_memcmp(e.cel_esp, e.cel_bsp, 16))', 'false)'),
    ('K7-slot-dowolny', K, 'const char* const W_SLOT[] = {"A", "B"};', 'const char* const W_SLOT[] = {"A", "C"};'),
]

# Mutanty rownowazne (przezycie oczekiwane, uzasadnienie w raporcie 8-R0):
#   S4 - po usunieciu wczesnego powrotu rozruch_wybierz_poprawna_kopie() zwraca false dla dwoch blednych kopii,
#        a nastepny warunek zwraca ten sam wynik (ObieKopieUszkodzone) - kontrola nadmiarowa, zachowanie identyczne.
ROWNOWAZNE = {'S4-obie-uszkodzone-akceptowane'}


def suma_drzewa():
    h = hashlib.sha256()
    for p in sorted(ZRODLA + [TEST, 'rozruch/brb/wspolne/zainstalowany.h', 'rozruch/brb/uefi/cel_zainstalowany.h',
                              'rozruch/brb/wspolne/konfiguracja.h', 'rozruch/brb/wspolne/sha256.h']):
        h.update(p.encode() + b'\0' + (KORZEN / p).read_bytes())
    return h.hexdigest()


def main():
    a = argparse.ArgumentParser()
    a.add_argument('katalog')
    a.add_argument('raport')
    a.add_argument('--limit', type=int, default=300)
    a.add_argument('--fuzz', type=int, default=2000)
    o = a.parse_args()
    rob = pathlib.Path(o.katalog).resolve()
    if KORZEN in rob.parents or rob == KORZEN:
        print('katalog roboczy musi lezec poza repozytorium')
        return 2
    przed = suma_drzewa()
    wyniki = []
    for nazwa, plik, stare, nowe in [('kontrola', Z, None, None)] + MUTANTY:
        if rob.exists():
            shutil.rmtree(rob)
        for d in ('rozruch/brb', 'jadro/aktualizacja'):
            shutil.copytree(KORZEN / d, rob / d)
        (rob / 'testy').mkdir(parents=True)
        shutil.copy(KORZEN / TEST, rob / TEST)
        if stare is not None:
            t = (rob / plik).read_text()
            if t.count(stare) != 1:
                wyniki.append((nazwa, 'INFRASTRUKTURA', f'wzorzec wystepuje {t.count(stare)} razy'))
                print(nazwa, wyniki[-1][1], flush=True)
                continue
            (rob / plik).write_text(t.replace(stare, nowe))
        exe = rob / 'test'
        k = subprocess.run(['g++', *FLAGI, f'-I{rob}', str(rob / TEST), *[str(rob / z) for z in ZRODLA], '-o', str(exe)],
                           capture_output=True, text=True)
        if k.returncode != 0:
            wyniki.append((nazwa, 'KOMPILACJA', k.stderr.strip().splitlines()[-1][:160] if k.stderr.strip() else ''))
            print(nazwa, 'KOMPILACJA', flush=True)
            continue
        t0 = time.monotonic()
        try:
            r = subprocess.run([str(exe), str(o.fuzz)], capture_output=True, text=True, timeout=o.limit,
                               env={'ASAN_OPTIONS': 'detect_leaks=1', 'UBSAN_OPTIONS': 'halt_on_error=1'})
        except subprocess.TimeoutExpired:
            wyniki.append((nazwa, 'LIMIT', f'> {o.limit} s'))
            print(nazwa, 'LIMIT', flush=True)
            continue
        fail = sum(1 for l in r.stdout.splitlines() if l.startswith('FAIL '))
        if r.returncode == 0:
            stan = 'PRZEZYL'
        elif fail:
            stan = 'WYKRYTY_ASERCJA'
        elif 'Sanitizer' in r.stderr or 'runtime error' in r.stderr:
            stan = 'WYKRYTY_SANITIZER'
        else:
            stan = 'INFRASTRUKTURA'
        wyniki.append((nazwa, stan, f'{fail} FAIL, {time.monotonic() - t0:.1f} s'))
        print(nazwa, stan, wyniki[-1][2], flush=True)
    po = suma_drzewa()
    shutil.rmtree(rob, ignore_errors=True)
    kontrola_ok = wyniki[0][1] == 'PRZEZYL'
    zabite = sum(1 for w in wyniki[1:] if w[1].startswith('WYKRYTY'))
    rown = [w for w in wyniki[1:] if w[0] in ROWNOWAZNE]
    rown_ok = all(w[1] == 'PRZEZYL' for w in rown)
    oczekiwane = len(MUTANTY) - len(ROWNOWAZNE)
    linie = [f'# 8-R0 mutanty {time.strftime("%Y%m%d-%H%M%S")}; limit {o.limit} s; fuzz {o.fuzz}',
             *[f'{n}: {s} {x}' for n, s, x in wyniki],
             f'kontrola przeszla: {kontrola_ok}; wykryte {zabite}/{len(MUTANTY)} '
             f'(nierownowaznych {oczekiwane}; rownowazne przezyly zgodnie z analiza: {rown_ok}); '
             f'zrodla drzewa roboczego niezmienione: {przed == po}']
    pathlib.Path(o.raport).write_text('\n'.join(linie) + '\n')
    print(linie[-1])
    return 0 if kontrola_ok and zabite == oczekiwane and rown_ok and przed == po else 1


if __name__ == '__main__':
    sys.exit(main())
