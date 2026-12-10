#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V4: latka wariantu diagnostycznego v4 na IZOLOWANEJ kopii zrodel (nigdy na repozytorium).

Uzycie: zastosuj_latke_r4.py KATALOG_KOPII
Krok 1: latka 6-S.5a (narzedzia/fixtures/diag6s5a/zastosuj_latke.py, bez zmian) - punkty kontrolne, okno, fikstura.
Krok 2 (wylacznie pod BURSZTYN_DIAG_6S5A_R4): rejestrator zdarzen z EPOKAMI (diag6s5ar4_epoki.h):
  jadro/mm/pmm.cpp     - DESKRYPTOR (bss, 256 B) + magazyn rekordow POZA obrazem: diag6s5ar4_uzbroj przydziela jednorazowo
                         80 ramek ciaglych (wewnetrzna, nierejestrujaca sciezka PMM), weryfikuje HHDM i efektywne
                         mapowanie kazdej strony (obecna, supervisor, RW, NX, PA), zeruje, publikuje GOTOWY i dopiero
                         wtedy uzbraja; porazka = BLAD (ramki zwrocone, rejestrator wylaczony); _zamknij/_otworz_epoke;
                         opakowania ZaalokujRamke,
                         ZaalokujRamkeWZakresie, ZaalokujCiagleRamki (udany = 1/5, nieudany = 7), ZwolnijRamke
                         (zadanie 2 + wynik 8 w jednej sekcji IF = 0), ZwolnijCiagleRamki (zadanie 6 + wynik 9);
                         cialo oryginalu bez zmian (przemianowane);
  jadro/mm/vmm.cpp     - opakowania alokuj_tabele_stron (3) i zwolnij_ramke_tablicy (4); zdarzenia PMM zachowane;
                         akcesor tylko do odczytu diag6s5ar4_vmm_gotowy() (stan inicjalizacji VMM, przestrzen anonimowa);
  jadro/rdzen/kernel.cpp - diag6s5ar4_uzbroj() bezposrednio przed Diag6s5a::przebieg() (przed K0; PMM/VMM/HHDM juz
                         dzialaja) + jedna linia COM1 ze stanem alokacji magazynu;
  narzedzia/fixtures/diag6s5a/diag6s5a_sterownik.inc (KOPIA w drzewie budowy):
    - punkt(): zamkniecie epoki PRZED oknem audytu, otwarcie nastepnej PO oknie (tryb nastepnej epoki parametrem);
    - punkty dodatkowe: K2b-po-zakonczeniu-B (margines bufora), T1-po-klonach-odniesienia, T2/T3/T4-po-aktywacji-k0/1/2
      (granice operacji atrybucji); K0-K6 bez zmian;
    - po K5 (ostatni punkt atrybucji): nastepna epoka w trybie TYLKO_STAN (pomiary wydajnosci i obciazenie - celowo
      bez rejestracji per operacja; K6 nadal przechwytuje pelny stan pamieci).
Kazda kotwica musi wystapic DOKLADNIE raz (inaczej blad - brak cichego dryfu wzgledem zrodla).
"""
import pathlib
import subprocess
import sys

F = 'narzedzia/fixtures/diag6s5a_r4/'
NAGLOWEK = f'#include "{F}diag6s5ar4_epoki.h"   // 6-S.5a-KVM3-V4 (wariant diagnostyczny v4)\n'
PUNKTY_V3 = ('K0-baza', 'K1-A-B-zywe', 'K2-po-zakonczeniu-A', 'K2b-po-zakonczeniu-B', 'K3-po-F1', 'K4-F2-stan-terminalny',
             'T1-po-klonach-odniesienia', 'T2-po-aktywacji-k0', 'T3-po-aktywacji-k1', 'T4-po-aktywacji-k2',
             'K5-po-aktywacjach-regionow', 'K6-koniec')


def wstaw(tekst, kotwica, nowy, przed=False, zamien=False):
    if tekst.count(kotwica) != 1:
        raise SystemExit(f'kotwica nie jest jednoznaczna ({tekst.count(kotwica)}): {kotwica[:70]!r}')
    if zamien:
        return tekst.replace(kotwica, nowy)
    return tekst.replace(kotwica, nowy + kotwica if przed else kotwica + nowy)


def opakuj(tekst, kotwica, deklaracja_wewn, opakowanie, naglowek_wewn):
    nowy = (f'#if BURSZTYN_DIAG_6S5A_R4\n{deklaracja_wewn}\n{opakowanie}\n{naglowek_wewn}\n#else\n{kotwica}#endif\n')
    return wstaw(tekst, kotwica, nowy, zamien=True)


CLI = '    uint64_t fl; asm volatile("pushfq; pop %0; cli" : "=r"(fl) :: "memory");\n'
STI = '    if (fl & (1ULL << 9)) asm volatile("sti" ::: "memory");\n'

DESKRYPTOR = ('#if BURSZTYN_DIAG_6S5A_R4\n'
              '__attribute__((used, aligned(64))) Diag6s5aR4Deskryptor g_diag6s5ar4_deskryptor;   // extern "C" z naglowka\n'
              '#endif\n')
# Funkcje na KONCU pmm.cpp: korzystaja z pmm_zainicjalizowany / ROZMIAR_STRONY (przestrzen anonimowa, zdefiniowane nizej
# niz naglowki) i z wewnetrznych (nierejestrujacych) cial alokatora ciaglego.
BUFOR = ('\n#if BURSZTYN_DIAG_6S5A_R4\n'
         'static void* diag6s5ar4_wewn_ZaalokujCiagleRamki(size_t liczba_ramek);\n'
         'static void diag6s5ar4_wewn_ZwolnijCiagleRamki(void* adres_fizyczny, size_t liczba_ramek);\n'
         'extern "C" bool diag6s5ar4_vmm_gotowy();\n'
         '/* Jednorazowa, transakcyjna alokacja magazynu: rejestrator NIEUZBROJONY przez caly czas (brak rekursji: sciezka\n'
         ' * wewnetrzna alokatora nie rejestruje), publikacja GOTOWY dopiero po weryfikacji; kazda porazka = BLAD + zwrot\n'
         ' * ramek (deskryptor nigdy na nie nie wskazywal; jedynym aliasem jest staly HHDM), rejestrator pozostaje wylaczony. */\n'
         'static uint32_t diag6s5ar4_przydziel_magazyn(Diag6s5aR4Deskryptor& b) {\n'
         '    if (!pmm_zainicjalizowany || !diag6s5ar4_vmm_gotowy()) return 1;\n'
         '    void* f = diag6s5ar4_wewn_ZaalokujCiagleRamki(DIAG6S5AR4_STRONY_MAGAZYNU);\n'
         '    if (!f) return 2;\n'
         '    const uint64_t pa = reinterpret_cast<uint64_t>(f);\n'
         '    void* va = FizycznyZakresDoWirtualnego(pa, DIAG6S5AR4_STRONY_MAGAZYNU * ROZMIAR_STRONY);\n'
         '    if (!va || reinterpret_cast<uint64_t>(va) != BAZA_MAPOWANIA_FIZYCZNEGO + pa) {\n'
         '        diag6s5ar4_wewn_ZwolnijCiagleRamki(f, DIAG6S5AR4_STRONY_MAGAZYNU); return 3;\n'
         '    }\n'
         '    void* korzen = PobierzAktualnePML4();\n'
         '    const bool nx = VmmNxGotowy();\n'
         '    for (uint64_t i = 0; i < DIAG6S5AR4_STRONY_MAGAZYNU; ++i) {\n'
         '        const uint64_t v = reinterpret_cast<uint64_t>(va) + i * ROZMIAR_STRONY;\n'
         '        VmmEfektywneMapowanie m{};\n'
         '        uint64_t rozm = ROZMIAR_STRONY;\n'
         '        const bool jest = korzen && VmmDiagEfektywneMapowanie(korzen, v, &m) && m.obecna;\n'
         '        if (jest && m.duza) rozm = m.poziomy == 2 ? (1ULL << 30) : (1ULL << 21);\n'
         '        const uint64_t tl = (m.pa & ~(rozm - 1ULL)) | (v & (rozm - 1ULL));\n'
         '        if (!jest || m.user || !m.zapis || (nx && !m.nx) || tl != pa + i * ROZMIAR_STRONY) {\n'
         '            diag6s5ar4_wewn_ZwolnijCiagleRamki(f, DIAG6S5AR4_STRONY_MAGAZYNU); return 4;\n'
         '        }\n'
         '    }\n'
         '    volatile uint64_t* w = static_cast<volatile uint64_t*>(va);\n'
         '    for (uint64_t i = 0; i < DIAG6S5AR4_ROZMIAR_MAGAZYNU / 8; ++i) w[i] = 0;\n'
         '    b.pa_magazynu = pa; b.rozmiar_magazynu = DIAG6S5AR4_ROZMIAR_MAGAZYNU; b.strony_magazynu = DIAG6S5AR4_STRONY_MAGAZYNU;\n'
         '    b.magazyn = static_cast<Diag6s5aR4Magazyn*>(va);\n'
         '    return 0;\n'
         '}\n'
         'extern "C" __attribute__((noinline)) void diag6s5ar4_uzbroj() {\n' + CLI +
         '    Diag6s5aR4Deskryptor& b = g_diag6s5ar4_deskryptor;\n'
         '    b.uzbrojony = 0; asm volatile("" ::: "memory");\n'
         '    b.magia = DIAG6S5AR4_MAGIA; b.wersja = DIAG6S5AR4_WERSJA; b.pojemnosc = DIAG6S5AR4_POJEMNOSC;\n'
         '    b.rozmiar_rekordu = sizeof(Diag6s5aR4Zdarzenie);\n'
         '    b.epoka = 0; b.punkt_poczatku = DIAG6S5AR4_BRAK_PUNKTU; b.punkt_konca = DIAG6S5AR4_BRAK_PUNKTU;\n'
         '    b.sekwencja = 0; b.baza_sekwencji = 0; b.zapisane = 0; b.odrzucone = 0; b.odrzucone_lacznie = 0;\n'
         '    b.epoki_przepelnione = 0; b.maska_przepelnionych = 0; b.nieobserwowane = 0;\n'
         '    for (int i = 0; i < 64; ++i) b.punkt_nazwa[i] = 0;\n'
         '    b.stan = DIAG6S5AR4_STAN_OTWARTA; b.tryb = DIAG6S5AR4_TRYB_PELNY;\n'
         '    if (b.stan_alokacji != DIAG6S5AR4_ALOKACJA_BRAK) {   // jednorazowo: ponowne uzbrojenie = blad (bez drugiej alokacji)\n'
         '        b.stan_alokacji = DIAG6S5AR4_ALOKACJA_BLAD; b.kod_bledu = 5;\n' + STI + '        return;\n    }\n'
         '    b.pa_magazynu = 0; b.magazyn = nullptr; b.rozmiar_magazynu = 0; b.strony_magazynu = 0;\n'
         '    const uint32_t kod = diag6s5ar4_przydziel_magazyn(b);\n'
         '    asm volatile("" ::: "memory");\n'
         '    if (kod) { b.kod_bledu = kod; b.stan_alokacji = DIAG6S5AR4_ALOKACJA_BLAD;' + STI.strip() + ' return; }\n'
         '    b.kod_bledu = 0; b.stan_alokacji = DIAG6S5AR4_ALOKACJA_GOTOWY;\n'
         '    asm volatile("" ::: "memory"); b.uzbrojony = 1;\n' + STI +
         '}\n'
         'extern "C" __attribute__((noinline)) void diag6s5ar4_zamknij_epoke(uint64_t numer_punktu, const char* nazwa) {\n' + CLI +
         '    Diag6s5aR4Deskryptor& b = g_diag6s5ar4_deskryptor;\n'
         '    int i = 0;\n'
         '    for (; nazwa && nazwa[i] && i < 63; ++i) b.punkt_nazwa[i] = nazwa[i];\n'
         '    for (; i < 64; ++i) b.punkt_nazwa[i] = 0;\n'
         '    b.punkt_konca = numer_punktu;\n'
         '    asm volatile("" ::: "memory"); b.stan = DIAG6S5AR4_STAN_ZAMKNIETA;\n' + STI +
         '}\n'
         'extern "C" __attribute__((noinline)) void diag6s5ar4_otworz_epoke(uint64_t numer_punktu, uint32_t tryb) {\n' + CLI +
         '    Diag6s5aR4Deskryptor& b = g_diag6s5ar4_deskryptor;\n'
         '    if (b.uzbrojony) {\n'
         '        b.epoka = b.epoka + 1; b.punkt_poczatku = numer_punktu; b.punkt_konca = DIAG6S5AR4_BRAK_PUNKTU;\n'
         '        for (int i = 0; i < 64; ++i) b.punkt_nazwa[i] = 0;\n'
         '        b.baza_sekwencji = b.sekwencja; b.zapisane = 0; b.odrzucone = 0; b.nieobserwowane = 0;\n'
         '        b.tryb = tryb; asm volatile("" ::: "memory"); b.stan = DIAG6S5AR4_STAN_OTWARTA;\n'
         '    }\n' + STI +
         '}\n#endif\n')


def main():
    k = pathlib.Path(sys.argv[1])
    r = subprocess.run([sys.executable, '-I', str(k / 'narzedzia/fixtures/diag6s5a/zastosuj_latke.py'), str(k)])
    if r.returncode:
        raise SystemExit('latka 6-S.5a nie zostala zastosowana')
    # ---- pmm.cpp
    p = k / 'jadro/mm/pmm.cpp'
    t = p.read_text()
    t = wstaw(t, '#include "kontrakt_pamieci.h"\n', NAGLOWEK + DESKRYPTOR)
    t = opakuj(t, 'void* ZaalokujRamke() {\n', 'static void* diag6s5ar4_wewn_ZaalokujRamke();',
               '__attribute__((noinline)) void* ZaalokujRamke() {\n'
               '    void* r = diag6s5ar4_wewn_ZaalokujRamke();\n'
               '    if (r) diag6s5ar4_zapisz(DIAG6S5AR4_PMM_PRZYDZIAL, reinterpret_cast<uint64_t>(r), DIAG6S5AR4_POWROT(), 0);\n'
               '    else diag6s5ar4_zapisz(DIAG6S5AR4_PMM_PRZYDZIAL_NIEUDANY, 0, DIAG6S5AR4_POWROT(), 1);\n'
               '    return r;\n}', 'static void* diag6s5ar4_wewn_ZaalokujRamke() {')
    t = opakuj(t, 'void* ZaalokujRamkeWZakresie(uint64_t pa_od, uint64_t pa_do) {\n',
               'static void* diag6s5ar4_wewn_ZaalokujRamkeWZakresie(uint64_t pa_od, uint64_t pa_do);',
               '__attribute__((noinline)) void* ZaalokujRamkeWZakresie(uint64_t pa_od, uint64_t pa_do) {\n'
               '    void* r = diag6s5ar4_wewn_ZaalokujRamkeWZakresie(pa_od, pa_do);\n'
               '    if (r) diag6s5ar4_zapisz(DIAG6S5AR4_PMM_PRZYDZIAL, reinterpret_cast<uint64_t>(r), DIAG6S5AR4_POWROT(), 0);\n'
               '    else diag6s5ar4_zapisz(DIAG6S5AR4_PMM_PRZYDZIAL_NIEUDANY, pa_od, DIAG6S5AR4_POWROT(), 1);\n'
               '    return r;\n}', 'static void* diag6s5ar4_wewn_ZaalokujRamkeWZakresie(uint64_t pa_od, uint64_t pa_do) {')
    t = opakuj(t, 'void* ZaalokujCiagleRamki(size_t liczba_ramek) {\n',
               'static void* diag6s5ar4_wewn_ZaalokujCiagleRamki(size_t liczba_ramek);',
               '__attribute__((noinline)) void* ZaalokujCiagleRamki(size_t liczba_ramek) {\n'
               '    void* r = diag6s5ar4_wewn_ZaalokujCiagleRamki(liczba_ramek);\n'
               '    const uint32_t n = liczba_ramek > 0xFFFFFFFFULL ? 0xFFFFFFFFU : static_cast<uint32_t>(liczba_ramek);\n'
               '    if (r) diag6s5ar4_zapisz(DIAG6S5AR4_PMM_CIAGLE, reinterpret_cast<uint64_t>(r), DIAG6S5AR4_POWROT(), n);\n'
               '    else diag6s5ar4_zapisz(DIAG6S5AR4_PMM_PRZYDZIAL_NIEUDANY, 0, DIAG6S5AR4_POWROT(), n);\n'
               '    return r;\n}', 'static void* diag6s5ar4_wewn_ZaalokujCiagleRamki(size_t liczba_ramek) {')
    t = opakuj(t, 'void ZwolnijRamke(\n    void* adres_fizyczny\n) {\n',
               'static void diag6s5ar4_wewn_ZwolnijRamke(void* adres_fizyczny);',
               '__attribute__((noinline)) void ZwolnijRamke(void* adres_fizyczny) {\n'
               '    if (!adres_fizyczny) { diag6s5ar4_wewn_ZwolnijRamke(adres_fizyczny); return; }\n' + CLI +
               '    const uint64_t pa = reinterpret_cast<uint64_t>(adres_fizyczny);\n'
               '    diag6s5ar4_zapisz(DIAG6S5AR4_PMM_ZADANIE_ZWOLNIENIA, pa, DIAG6S5AR4_POWROT(), 0);\n'
               '    uint64_t nr = 0;\n'
               '    const bool adres_ok = pmm_zainicjalizowany && (pa & (ROZMIAR_STRONY - 1ULL)) == 0 && adres_na_numer_ramki(pa, &nr);\n'
               '    const bool zajeta_przed = adres_ok && ramka_dostepna(nr) && !ramka_wolna(nr);\n'
               '    diag6s5ar4_wewn_ZwolnijRamke(adres_fizyczny);\n'
               '    const bool wolna_po = adres_ok && ramka_dostepna(nr) && ramka_wolna(nr);\n'
               '    diag6s5ar4_zapisz(DIAG6S5AR4_PMM_WYNIK_ZWOLNIENIA, pa, DIAG6S5AR4_POWROT(), (zajeta_przed && wolna_po) ? 1U : 0U);\n'
               + STI + '}',
               'static void diag6s5ar4_wewn_ZwolnijRamke(void* adres_fizyczny) {')
    t = opakuj(t, 'void ZwolnijCiagleRamki(void* adres_fizyczny, size_t liczba_ramek) {\n',
               'static void diag6s5ar4_wewn_ZwolnijCiagleRamki(void* adres_fizyczny, size_t liczba_ramek);',
               '__attribute__((noinline)) void ZwolnijCiagleRamki(void* adres_fizyczny, size_t liczba_ramek) {\n'
               '    if (!adres_fizyczny || !liczba_ramek) { diag6s5ar4_wewn_ZwolnijCiagleRamki(adres_fizyczny, liczba_ramek); return; }\n'
               + CLI +
               '    const uint64_t pa = reinterpret_cast<uint64_t>(adres_fizyczny);\n'
               '    const uint32_t n32 = liczba_ramek > 0xFFFFFFFFULL ? 0xFFFFFFFFU : static_cast<uint32_t>(liczba_ramek);\n'
               '    diag6s5ar4_zapisz(DIAG6S5AR4_PMM_ZADANIE_ZWOLNIENIA_CIAGLEGO, pa, DIAG6S5AR4_POWROT(), n32);\n'
               '    const uint64_t start = pa / ROZMIAR_STRONY, n = static_cast<uint64_t>(liczba_ramek);\n'
               '    const bool zakres_ok = pmm_zainicjalizowany && (pa & (ROZMIAR_STRONY - 1ULL)) == 0 &&\n'
               '                           start < MAX_RAMEK_ALOKOWALNYCH && n <= MAX_RAMEK_ALOKOWALNYCH - start;\n'
               '    uint64_t zajete_przed = 0;\n'
               '    for (uint64_t i = 0; zakres_ok && i < n; ++i) zajete_przed += (ramka_dostepna(start + i) && !ramka_wolna(start + i)) ? 1U : 0U;\n'
               '    diag6s5ar4_wewn_ZwolnijCiagleRamki(adres_fizyczny, liczba_ramek);\n'
               '    uint32_t zwolnione = 0;\n'
               '    for (uint64_t i = 0; zakres_ok && zajete_przed == n && i < n; ++i) zwolnione += (ramka_dostepna(start + i) && ramka_wolna(start + i)) ? 1U : 0U;\n'
               '    diag6s5ar4_zapisz(DIAG6S5AR4_PMM_WYNIK_ZWOLNIENIA_CIAGLEGO, pa, DIAG6S5AR4_POWROT(), zwolnione);\n'
               + STI + '}',
               'static void diag6s5ar4_wewn_ZwolnijCiagleRamki(void* adres_fizyczny, size_t liczba_ramek) {')
    t = t + BUFOR
    p.write_text(t)
    # ---- vmm.cpp
    p = k / 'jadro/mm/vmm.cpp'
    t = p.read_text()
    t = wstaw(t, '#include "vmm_odmapowanie_shm.h"\n', NAGLOWEK)
    t = opakuj(t, 'static void zwolnij_ramke_tablicy(uint64_t fiz) {\n',
               'static void diag6s5ar4_wewn_zwolnij_ramke_tablicy(uint64_t fiz);',
               '__attribute__((noinline)) static void zwolnij_ramke_tablicy(uint64_t fiz) {\n'
               '    if (fiz) diag6s5ar4_zapisz(DIAG6S5AR4_VMM_TABLICA_ZADANIE_ZWOLNIENIA, fiz, DIAG6S5AR4_POWROT(), 0);\n'
               '    diag6s5ar4_wewn_zwolnij_ramke_tablicy(fiz);\n}',
               'static void diag6s5ar4_wewn_zwolnij_ramke_tablicy(uint64_t fiz) {')
    t = opakuj(t, 'static uint64_t* alokuj_tabele_stron() {\n',
               'static uint64_t* diag6s5ar4_wewn_alokuj_tabele_stron();',
               '__attribute__((noinline)) static uint64_t* alokuj_tabele_stron() {\n'
               '    uint64_t* t = diag6s5ar4_wewn_alokuj_tabele_stron();\n'
               '    uint64_t pa = 0;\n'
               '    if (t && WirtualnyDoFizycznego(t, &pa)) diag6s5ar4_zapisz(DIAG6S5AR4_VMM_TABLICA, pa, DIAG6S5AR4_POWROT(), 0);\n'
               '    return t;\n}', 'static uint64_t* diag6s5ar4_wewn_alokuj_tabele_stron() {')
    # akcesor TYLKO DO ODCZYTU stanu inicjalizacji VMM (zmienna w przestrzeni anonimowej vmm.cpp); na koncu pliku
    t = t + ('\n#if BURSZTYN_DIAG_6S5A_R4\n'
             'extern "C" bool diag6s5ar4_vmm_gotowy() { return vmm_zainicjalizowany; }   // diag v4: odczyt, bez zmiany stanu\n'
             '#endif\n')
    p.write_text(t)
    # ---- kernel.cpp
    p = k / 'jadro/rdzen/kernel.cpp'
    t = p.read_text()
    t = wstaw(t, '#if BURSZTYN_DIAG_6S5A\n            Diag6s5a::przebieg();\n',
              '#if BURSZTYN_DIAG_6S5A_R4\n            diag6s5ar4_uzbroj();\n'
              '            serial_wypisz(g_diag6s5ar4_deskryptor.stan_alokacji == DIAG6S5AR4_ALOKACJA_GOTOWY ?\n'
              '                "[6S5A-R4] magazyn zdarzen: GOTOWY (80 stron, HHDM, uzbrojony)\\n" :\n'
              '                "[6S5A-R4] magazyn zdarzen: BLAD ALOKACJI - rejestrator nieuzbrojony (brak akceptacji)\\n");\n'
              '#endif\n', przed=True)
    t = NAGLOWEK + t
    p.write_text(t)
    # ---- sterownik punktow (kopia w drzewie budowy)
    p = k / 'narzedzia/fixtures/diag6s5a/diag6s5a_sterownik.inc'
    t = p.read_text()
    t = wstaw(t, 'static void punkt(const char* nazwa) {\n',
              'static void punkt(const char* nazwa, uint32_t tryb_nastepnej = DIAG6S5AR4_TRYB_PELNY) {\n', zamien=True)
    t = wstaw(t, '    start(); s("PUNKT "); s(nazwa); s(" OKNO ms="); d(OKNO_MS); wypisz_serial();\n',
              '    diag6s5ar4_zamknij_epoke(punkty_okna, nazwa);   // 6-S.5a-KVM3-P: epoka konczy sie w tym punkcie\n',
              przed=True)
    t = wstaw(t, '    ++punkty_okna;\n',
              '    diag6s5ar4_otworz_epoke(punkty_okna - 1, tryb_nastepnej);   // po oknie: nastepna epoka\n')
    t = wstaw(t, '    for (uint32_t k = 0; k < 3; ++k) aktywacja_regionu(k);\n',
              '    punkt("T1-po-klonach-odniesienia");\n'
              '    static const char* const PUNKTY_T[3] = {"T2-po-aktywacji-k0", "T3-po-aktywacji-k1", "T4-po-aktywacji-k2"};\n'
              '    for (uint32_t k = 0; k < 3; ++k) { aktywacja_regionu(k); punkt(PUNKTY_T[k]); }\n', zamien=True)
    t = wstaw(t, '    scenariusz_ab();\n    scenariusz_f("F1", 2, false);\n',
              '    scenariusz_ab();\n    punkt("K2b-po-zakonczeniu-B");\n    scenariusz_f("F1", 2, false);\n', zamien=True)
    t = wstaw(t, '    punkt("K5-po-aktywacjach-regionow");\n',
              '    punkt("K5-po-aktywacjach-regionow", DIAG6S5AR4_TRYB_TYLKO_STAN);   // dalej: celowo bez rejestracji per operacja\n',
              zamien=True)
    t = wstaw(t, '    punkt("K6-koniec");\n', '    punkt("K6-koniec", DIAG6S5AR4_TRYB_TYLKO_STAN);\n', zamien=True)
    p.write_text(t)
    print('latka 6-S.5a-KVM3-V4 (diag v4) zastosowana:', k, 'punkty:', ','.join(PUNKTY_V3))


if __name__ == '__main__':
    main()
