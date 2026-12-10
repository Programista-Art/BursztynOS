#!/usr/bin/env python3
"""Faza 6-S.5a-AUD-R: latka wariantu diagnostycznego KVM-3 na IZOLOWANEJ kopii zrodel (nigdy na repozytorium).

Uzycie: zastosuj_latke_r.py KATALOG_KOPII
Krok 1: latka 6-S.5a (narzedzia/fixtures/diag6s5a/zastosuj_latke.py) - punkty kontrolne, okno audytu, fikstura Ring 3.
Krok 2: rejestrator zdarzen ramek (diag6s5ar_zdarzenia.h), wylacznie pod BURSZTYN_DIAG_6S5A_R:
  jadro/mm/pmm.cpp     - definicja bufora (bss) i diag6s5ar_uzbroj(); opakowania ZaalokujRamke, ZaalokujRamkeWZakresie,
                         ZaalokujCiagleRamki, ZwolnijRamke, ZwolnijCiagleRamki (cialo oryginalu bez zmian, przemianowane);
  jadro/mm/vmm.cpp     - opakowania alokuj_tabele_stron i zwolnij_ramke_tablicy (adres powrotu = funkcja wywolujaca);
  jadro/rdzen/kernel.cpp - diag6s5ar_uzbroj() bezposrednio przed Diag6s5a::przebieg() (przed punktem K0).
Kazda kotwica musi wystapic DOKLADNIE raz (inaczej blad - brak cichego dryfu wzgledem HEAD).
"""
import pathlib
import subprocess
import sys

F = 'narzedzia/fixtures/diag6s5a_r/'
NAGLOWEK = f'#include "{F}diag6s5ar_zdarzenia.h"   // 6-S.5a-AUD-R (wariant diagnostyczny)\n'


def wstaw(tekst, kotwica, nowy, przed=False, zamien=False):
    if tekst.count(kotwica) != 1:
        raise SystemExit(f'kotwica nie jest jednoznaczna ({tekst.count(kotwica)}): {kotwica[:70]!r}')
    if zamien:
        return tekst.replace(kotwica, nowy)
    return tekst.replace(kotwica, nowy + kotwica if przed else kotwica + nowy)


def opakuj(tekst, kotwica, deklaracja_wewn, opakowanie, naglowek_wewn):
    """kotwica = linia otwierajaca definicje; zastepowana przez: deklaracja wewn + opakowanie + naglowek wewn (#else oryginal)."""
    nowy = (f'#if BURSZTYN_DIAG_6S5A_R\n{deklaracja_wewn}\n{opakowanie}\n{naglowek_wewn}\n#else\n{kotwica}#endif\n')
    return wstaw(tekst, kotwica, nowy, zamien=True)


def main():
    k = pathlib.Path(sys.argv[1])
    r = subprocess.run([sys.executable, '-I', str(k / 'narzedzia/fixtures/diag6s5a/zastosuj_latke.py'), str(k)])
    if r.returncode:
        raise SystemExit('latka 6-S.5a nie zostala zastosowana')
    # ---- pmm.cpp
    p = k / 'jadro/mm/pmm.cpp'
    t = p.read_text()
    t = wstaw(t, '#include "kontrakt_pamieci.h"\n', NAGLOWEK +
              '#if BURSZTYN_DIAG_6S5A_R\n'
              '__attribute__((used, aligned(64))) Diag6s5aRBufor g_diag6s5ar_bufor;   // extern "C" z naglowka\n'
              'extern "C" __attribute__((noinline)) void diag6s5ar_uzbroj() {\n'
              '    uint64_t fl; asm volatile("pushfq; pop %0; cli" : "=r"(fl) :: "memory");\n'
              '    g_diag6s5ar_bufor.magia = DIAG6S5AR_MAGIA; g_diag6s5ar_bufor.wersja = 1;\n'
              '    g_diag6s5ar_bufor.pojemnosc = DIAG6S5AR_POJEMNOSC; g_diag6s5ar_bufor.zapisane = 0;\n'
              '    g_diag6s5ar_bufor.przepelnienie = 0; asm volatile("" ::: "memory"); g_diag6s5ar_bufor.uzbrojony = 1;\n'
              '    if (fl & (1ULL << 9)) asm volatile("sti" ::: "memory");\n'
              '}\n#endif\n')
    t = opakuj(t, 'void* ZaalokujRamke() {\n', 'static void* diag6s5ar_wewn_ZaalokujRamke();',
               '__attribute__((noinline)) void* ZaalokujRamke() {\n'
               '    void* r = diag6s5ar_wewn_ZaalokujRamke();\n'
               '    if (r) diag6s5ar_zapisz(DIAG6S5AR_PMM_PRZYDZIAL, reinterpret_cast<uint64_t>(r), DIAG6S5AR_POWROT(), 0);\n'
               '    return r;\n}', 'static void* diag6s5ar_wewn_ZaalokujRamke() {')
    t = opakuj(t, 'void* ZaalokujRamkeWZakresie(uint64_t pa_od, uint64_t pa_do) {\n',
               'static void* diag6s5ar_wewn_ZaalokujRamkeWZakresie(uint64_t pa_od, uint64_t pa_do);',
               '__attribute__((noinline)) void* ZaalokujRamkeWZakresie(uint64_t pa_od, uint64_t pa_do) {\n'
               '    void* r = diag6s5ar_wewn_ZaalokujRamkeWZakresie(pa_od, pa_do);\n'
               '    if (r) diag6s5ar_zapisz(DIAG6S5AR_PMM_PRZYDZIAL, reinterpret_cast<uint64_t>(r), DIAG6S5AR_POWROT(), 0);\n'
               '    return r;\n}', 'static void* diag6s5ar_wewn_ZaalokujRamkeWZakresie(uint64_t pa_od, uint64_t pa_do) {')
    t = opakuj(t, 'void* ZaalokujCiagleRamki(size_t liczba_ramek) {\n',
               'static void* diag6s5ar_wewn_ZaalokujCiagleRamki(size_t liczba_ramek);',
               '__attribute__((noinline)) void* ZaalokujCiagleRamki(size_t liczba_ramek) {\n'
               '    void* r = diag6s5ar_wewn_ZaalokujCiagleRamki(liczba_ramek);\n'
               '    if (r) diag6s5ar_zapisz(DIAG6S5AR_PMM_CIAGLE, reinterpret_cast<uint64_t>(r), DIAG6S5AR_POWROT(),\n'
               '                            static_cast<uint32_t>(liczba_ramek));\n'
               '    return r;\n}', 'static void* diag6s5ar_wewn_ZaalokujCiagleRamki(size_t liczba_ramek) {')
    t = opakuj(t, 'void ZwolnijRamke(\n    void* adres_fizyczny\n) {\n',
               'static void diag6s5ar_wewn_ZwolnijRamke(void* adres_fizyczny);',
               '__attribute__((noinline)) void ZwolnijRamke(void* adres_fizyczny) {\n'
               '    if (adres_fizyczny) diag6s5ar_zapisz(DIAG6S5AR_PMM_ZWOLNIENIE, reinterpret_cast<uint64_t>(adres_fizyczny),\n'
               '                                         DIAG6S5AR_POWROT(), 0);\n'
               '    diag6s5ar_wewn_ZwolnijRamke(adres_fizyczny);\n}',
               'static void diag6s5ar_wewn_ZwolnijRamke(void* adres_fizyczny) {')
    t = opakuj(t, 'void ZwolnijCiagleRamki(void* adres_fizyczny, size_t liczba_ramek) {\n',
               'static void diag6s5ar_wewn_ZwolnijCiagleRamki(void* adres_fizyczny, size_t liczba_ramek);',
               '__attribute__((noinline)) void ZwolnijCiagleRamki(void* adres_fizyczny, size_t liczba_ramek) {\n'
               '    if (adres_fizyczny && liczba_ramek)\n'
               '        diag6s5ar_zapisz(DIAG6S5AR_PMM_CIAGLE_ZWOLNIENIE, reinterpret_cast<uint64_t>(adres_fizyczny), DIAG6S5AR_POWROT(),\n'
               '                         static_cast<uint32_t>(liczba_ramek));\n'
               '    diag6s5ar_wewn_ZwolnijCiagleRamki(adres_fizyczny, liczba_ramek);\n}',
               'static void diag6s5ar_wewn_ZwolnijCiagleRamki(void* adres_fizyczny, size_t liczba_ramek) {')
    p.write_text(t)
    # ---- vmm.cpp
    p = k / 'jadro/mm/vmm.cpp'
    t = p.read_text()
    t = wstaw(t, '#include "vmm_odmapowanie_shm.h"\n', NAGLOWEK)
    t = opakuj(t, 'static void zwolnij_ramke_tablicy(uint64_t fiz) {\n',
               'static void diag6s5ar_wewn_zwolnij_ramke_tablicy(uint64_t fiz);',
               '__attribute__((noinline)) static void zwolnij_ramke_tablicy(uint64_t fiz) {\n'
               '    if (fiz) diag6s5ar_zapisz(DIAG6S5AR_VMM_TABLICA_ZWOLNIENIE, fiz, DIAG6S5AR_POWROT(), 0);\n'
               '    diag6s5ar_wewn_zwolnij_ramke_tablicy(fiz);\n}',
               'static void diag6s5ar_wewn_zwolnij_ramke_tablicy(uint64_t fiz) {')
    t = opakuj(t, 'static uint64_t* alokuj_tabele_stron() {\n',
               'static uint64_t* diag6s5ar_wewn_alokuj_tabele_stron();',
               '__attribute__((noinline)) static uint64_t* alokuj_tabele_stron() {\n'
               '    uint64_t* t = diag6s5ar_wewn_alokuj_tabele_stron();\n'
               '    uint64_t pa = 0;\n'
               '    if (t && WirtualnyDoFizycznego(t, &pa)) diag6s5ar_zapisz(DIAG6S5AR_VMM_TABLICA, pa, DIAG6S5AR_POWROT(), 0);\n'
               '    return t;\n}', 'static uint64_t* diag6s5ar_wewn_alokuj_tabele_stron() {')
    p.write_text(t)
    # ---- kernel.cpp
    p = k / 'jadro/rdzen/kernel.cpp'
    t = p.read_text()
    t = wstaw(t, '#if BURSZTYN_DIAG_6S5A\n            Diag6s5a::przebieg();\n',
              '#if BURSZTYN_DIAG_6S5A_R\n            diag6s5ar_uzbroj();\n#endif\n', przed=True)
    t = NAGLOWEK + t
    p.write_text(t)
    print('latka 6-S.5a-AUD-R zastosowana:', k)


if __name__ == '__main__':
    main()
