#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V6: latka wariantu diagnostycznego v6 na IZOLOWANEJ kopii zrodel (nigdy na repozytorium).
Baza: produkcja GPU-SAFE (48f0f8d). Nakladki v2..v5 bez zmian (artefakty historyczne odtwarzalne).

Uzycie: zastosuj_latke_r6.py KATALOG_KOPII
Krok 1: latka 6-S.5a (narzedzia/fixtures/diag6s5a/zastosuj_latke.py, bez zmian) - punkty, okno, scenariusze, fikstura R3.
Krok 2 (wylacznie pod BURSZTYN_DIAG_6S5A_R6):
  jadro/mm/pmm.cpp - deskryptory (bss: magazyn 256 B, obraz 80 B); opakowania przydzialow (1/5/7, jak v5);
                     opakowania RZECZYWISTYCH PmmZwolnijRamke / PmmZwolnijCiagleRamki: zadanie (2/6) + KOD wyniku PMM
                     (10/11) w jednej sekcji IF = 0; opakowania zgodnosci ZwolnijRamke/ZwolnijCiagleRamki NIE sa
                     instrumentowane (wolaja PmmZwolnij* - brak podwojnego liczenia); srodowisko jadra BEZ operacji
                     zwolnienia; zatrzymanie diagnostyczne; inicjalizacja magazynu (80 stron) i obrazu (128 stron);
  jadro/mm/vmm.cpp - opakowania alokuj_tabele_stron (3) i zwolnij_ramke_tablicy (4, sygnatura z wynikiem; wynik
                     PMM rejestruje para 2 + 10 wewnatrz); akcesor odczytu diag6s5ar6_vmm_gotowy();
  jadro/rdzen/kernel.cpp - Diag6s4::obraz: wskaznik na 128 ramek PMM (publikowany po weryfikacji) zamiast
                     static char[512 KiB] w .bss; obcy wskaznik odmow VMM = OSOBNY obiekt obrazu (.bss, 64 B) - ta sama
                     galaz odmowy co dawny adres .bss; inicjalizacja obrazu (fail-stop) PRZED Diag6s4::przebieg;
                     magazyn zdarzen (fail-stop) przed Diag6s5a::przebieg (jak v5);
  narzedzia/fixtures/diag6s5a/diag6s5a_sterownik.inc (KOPIA): epoki i 12 punktow jak v5 (K2b, T1..T4, K5 -> TYLKO_STAN).
Kazda kotwica musi wystapic DOKLADNIE raz (inaczej blad - brak cichego dryfu wzgledem zrodla).
"""
import pathlib
import subprocess
import sys

F = 'narzedzia/fixtures/diag6s5a_r6/'
NAGLOWEK = (f'#include "{F}diag6s5ar6_epoki.h"   // 6-S.5a-KVM3-V6 (wariant diagnostyczny v6, format zdarzen 5)\n'
            f'#include "{F}diag6s5ar6_magazyn.h"\n')
PUNKTY = ('K0-baza', 'K1-A-B-zywe', 'K2-po-zakonczeniu-A', 'K2b-po-zakonczeniu-B', 'K3-po-F1', 'K4-F2-stan-terminalny',
          'T1-po-klonach-odniesienia', 'T2-po-aktywacji-k0', 'T3-po-aktywacji-k1', 'T4-po-aktywacji-k2',
          'K5-po-aktywacjach-regionow', 'K6-koniec')


def wstaw(tekst, kotwica, nowy, przed=False, zamien=False):
    if tekst.count(kotwica) != 1:
        raise SystemExit(f'kotwica nie jest jednoznaczna ({tekst.count(kotwica)}): {kotwica[:70]!r}')
    if zamien:
        return tekst.replace(kotwica, nowy)
    return tekst.replace(kotwica, nowy + kotwica if przed else kotwica + nowy)


def opakuj(tekst, kotwica, deklaracja_wewn, opakowanie, naglowek_wewn):
    nowy = f'#if BURSZTYN_DIAG_6S5A_R6\n{deklaracja_wewn}\n{opakowanie}\n{naglowek_wewn}\n#else\n{kotwica}#endif\n'
    return wstaw(tekst, kotwica, nowy, zamien=True)


CLI = '    uint64_t fl; asm volatile("pushfq; pop %0; cli" : "=r"(fl) :: "memory");\n'
STI = '    if (fl & (1ULL << 9)) asm volatile("sti" ::: "memory");\n'

DESKRYPTORY = ('#if BURSZTYN_DIAG_6S5A_R6\n'
               '__attribute__((used, aligned(64))) Diag6s5aR6Deskryptor g_diag6s5ar6_deskryptor;\n'
               '__attribute__((used, aligned(64))) Diag6s5aR6Obraz g_diag6s5ar6_obraz;\n'
               '#endif\n')

BUFOR = ('\n#if BURSZTYN_DIAG_6S5A_R6\n'
         'static void* diag6s5ar6_wewn_ZaalokujCiagleRamki(size_t liczba_ramek);\n'
         'extern "C" bool diag6s5ar6_vmm_gotowy();\n'
         '/* 6-S.5a-KVM3-V6: srodowisko jadra dla diag6s5ar6_magazyn.h. CELOWO brak operacji zwolnienia: po udanej\n'
         ' * alokacji ramki sa zatrzymane w PMM bez wzgledu na wynik weryfikacji; zerowanie wylacznie po pelnej weryfikacji. */\n'
         'struct Diag6s5aR6SrodowiskoJadra {\n'
         '    bool pmm_gotowy() { return pmm_zainicjalizowany; }\n'
         '    bool vmm_gotowy() { return diag6s5ar6_vmm_gotowy(); }\n'
         '    bool nx_gotowy() { return VmmNxGotowy(); }\n'
         '    uint64_t przydziel_ciagle(uint64_t strony) {\n'
         '        return reinterpret_cast<uint64_t>(diag6s5ar6_wewn_ZaalokujCiagleRamki(static_cast<size_t>(strony)));\n'
         '    }\n'
         '    uint64_t baza_hhdm() { return BAZA_MAPOWANIA_FIZYCZNEGO; }\n'
         '    uint64_t hhdm_zakres(uint64_t pa, uint64_t n) {\n'
         '        return reinterpret_cast<uint64_t>(FizycznyZakresDoWirtualnego(pa, static_cast<size_t>(n)));\n'
         '    }\n'
         '    bool mapowanie(uint64_t va, Diag6s5aR6Mapa& w) {\n'
         '        void* korzen = PobierzAktualnePML4();\n'
         '        VmmEfektywneMapowanie m{};\n'
         '        if (!korzen || !VmmDiagEfektywneMapowanie(korzen, va, &m)) return false;\n'
         '        w.obecna = m.obecna; w.user = m.user; w.zapis = m.zapis; w.nx = m.nx; w.duza = m.duza;\n'
         '        w.poziomy = static_cast<uint32_t>(m.poziomy); w.pa = m.pa;\n'
         '        return true;\n'
         '    }\n'
         '    void zeruj(uint64_t va, uint64_t n) {\n'
         '        volatile uint64_t* w = reinterpret_cast<volatile uint64_t*>(va);\n'
         '        for (uint64_t i = 0; i < n / 8; ++i) w[i] = 0;\n'
         '    }\n'
         '};\n'
         '/* Zatrzymanie diagnostyczne (jak v5): IF = 0 bez przywracania, ograniczona linia na COM1 (0x3F8) i 0xE9 przez outb\n'
         ' * (bez alokacji, grafiki, magazynu i HHDM), potem cli; hlt w petli. */\n'
         'extern "C" [[noreturn]] __attribute__((noinline)) void diag6s5ar6_zatrzymanie_diagnostyczne(uint32_t ktory) {\n'
         '    asm volatile("cli" ::: "memory");\n'
         '    char linia[256];\n'
         '    size_t d;\n'
         '    if (ktory == DIAG6S5AR6_BUFOR_OBRAZ) {\n'
         '        const Diag6s5aR6Obraz& o = g_diag6s5ar6_obraz;\n'
         '        d = diag6s5ar6_linia_bledu(linia, sizeof(linia), ktory, o.kod_bledu, o.stan_alokacji, o.strona_bledu,\n'
         '                                   o.pa_zatrzymane, o.strony_zatrzymane);\n'
         '    } else {\n'
         '        const Diag6s5aR6Deskryptor& b = g_diag6s5ar6_deskryptor;\n'
         '        d = diag6s5ar6_linia_bledu(linia, sizeof(linia), ktory, b.kod_bledu, b.stan_alokacji, b.strona_bledu,\n'
         '                                   b.pa_zatrzymane, b.strony_zatrzymane);\n'
         '    }\n'
         '    for (size_t i = 0; i < d; ++i) {\n'
         '        asm volatile("outb %0, %1" :: "a"(static_cast<uint8_t>(linia[i])), "Nd"(static_cast<uint16_t>(0x3F8)) : "memory");\n'
         '        asm volatile("outb %0, %1" :: "a"(static_cast<uint8_t>(linia[i])), "Nd"(static_cast<uint16_t>(0xE9)) : "memory");\n'
         '    }\n'
         '    for (;;) asm volatile("cli; hlt" ::: "memory");\n'
         '}\n'
         'extern "C" __attribute__((noinline)) void diag6s5ar6_uzbroj() {\n' + CLI +
         '    Diag6s5aR6SrodowiskoJadra s;\n'
         '    diag6s5ar6_uzbroj_z(g_diag6s5ar6_deskryptor, s);\n'
         '    if (diag6s5ar6_wymaga_zatrzymania(g_diag6s5ar6_deskryptor)) diag6s5ar6_zatrzymanie_diagnostyczne(DIAG6S5AR6_BUFOR_MAGAZYN);\n'
         + STI +
         '}\n'
         'extern "C" __attribute__((noinline)) void diag6s5ar6_obraz_inicjuj() {\n' + CLI +
         '    Diag6s5aR6SrodowiskoJadra s;\n'
         '    diag6s5ar6_obraz_inicjuj_z(g_diag6s5ar6_obraz, s);\n'
         '    if (diag6s5ar6_obraz_wymaga_zatrzymania(g_diag6s5ar6_obraz)) diag6s5ar6_zatrzymanie_diagnostyczne(DIAG6S5AR6_BUFOR_OBRAZ);\n'
         + STI +
         '}\n'
         'extern "C" __attribute__((noinline)) void diag6s5ar6_zamknij_epoke(uint64_t numer_punktu, const char* nazwa) {\n' + CLI +
         '    Diag6s5aR6Deskryptor& b = g_diag6s5ar6_deskryptor;\n'
         '    int i = 0;\n'
         '    for (; nazwa && nazwa[i] && i < 63; ++i) b.punkt_nazwa[i] = nazwa[i];\n'
         '    for (; i < 64; ++i) b.punkt_nazwa[i] = 0;\n'
         '    b.punkt_konca = numer_punktu;\n'
         '    asm volatile("" ::: "memory"); b.stan = DIAG6S5AR6_STAN_ZAMKNIETA;\n' + STI +
         '}\n'
         'extern "C" __attribute__((noinline)) void diag6s5ar6_otworz_epoke(uint64_t numer_punktu, uint32_t tryb) {\n' + CLI +
         '    Diag6s5aR6Deskryptor& b = g_diag6s5ar6_deskryptor;\n'
         '    if (b.uzbrojony) {\n'
         '        b.epoka = b.epoka + 1; b.punkt_poczatku = numer_punktu; b.punkt_konca = DIAG6S5AR6_BRAK_PUNKTU;\n'
         '        for (int i = 0; i < 64; ++i) b.punkt_nazwa[i] = 0;\n'
         '        b.baza_sekwencji = b.sekwencja; b.zapisane = 0; b.odrzucone = 0; b.nieobserwowane = 0;\n'
         '        b.tryb = tryb; asm volatile("" ::: "memory"); b.stan = DIAG6S5AR6_STAN_OTWARTA;\n'
         '    }\n' + STI +
         '}\n#endif\n')


def latka_pmm(t):
    t = wstaw(t, '#include "kontrakt_pamieci.h"\n', NAGLOWEK + DESKRYPTORY)
    for sygn, wewn, arg, nieudany_pa in (
            ('void* ZaalokujRamke() {\n', 'diag6s5ar6_wewn_ZaalokujRamke()', '', '0'),
            ('void* ZaalokujRamkeWZakresie(uint64_t pa_od, uint64_t pa_do) {\n',
             'diag6s5ar6_wewn_ZaalokujRamkeWZakresie(pa_od, pa_do)', 'uint64_t pa_od, uint64_t pa_do', 'pa_od')):
        nazwa = sygn.split('(')[0].split()[-1]
        t = opakuj(t, sygn, f'static void* diag6s5ar6_wewn_{nazwa}({arg});',
                   f'__attribute__((noinline)) void* {nazwa}({arg}) {{\n'
                   f'    void* r = {wewn};\n'
                   '    if (r) diag6s5ar6_zapisz(DIAG6S5AR6_PMM_PRZYDZIAL, reinterpret_cast<uint64_t>(r), DIAG6S5AR6_POWROT(), 0);\n'
                   f'    else diag6s5ar6_zapisz(DIAG6S5AR6_PMM_PRZYDZIAL_NIEUDANY, {nieudany_pa}, DIAG6S5AR6_POWROT(), 1);\n'
                   '    return r;\n}', f'static void* diag6s5ar6_wewn_{nazwa}({arg}) {{')
    t = opakuj(t, 'void* ZaalokujCiagleRamki(size_t liczba_ramek) {\n',
               'static void* diag6s5ar6_wewn_ZaalokujCiagleRamki(size_t liczba_ramek);',
               '__attribute__((noinline)) void* ZaalokujCiagleRamki(size_t liczba_ramek) {\n'
               '    void* r = diag6s5ar6_wewn_ZaalokujCiagleRamki(liczba_ramek);\n'
               '    const uint32_t n = diag6s5ar6_obetnij32(liczba_ramek);\n'
               '    if (r) diag6s5ar6_zapisz(DIAG6S5AR6_PMM_CIAGLE, reinterpret_cast<uint64_t>(r), DIAG6S5AR6_POWROT(), n);\n'
               '    else diag6s5ar6_zapisz(DIAG6S5AR6_PMM_PRZYDZIAL_NIEUDANY, 0, DIAG6S5AR6_POWROT(), n);\n'
               '    return r;\n}', 'static void* diag6s5ar6_wewn_ZaalokujCiagleRamki(size_t liczba_ramek) {')
    t = opakuj(t, 'WynikZwolnieniaRamki PmmZwolnijRamke(uint64_t adres) {\n',
               'static WynikZwolnieniaRamki diag6s5ar6_wewn_PmmZwolnijRamke(uint64_t adres);',
               '__attribute__((noinline)) WynikZwolnieniaRamki PmmZwolnijRamke(uint64_t adres) {\n'
               '    const uint64_t zr = DIAG6S5AR6_POWROT();\n'
               '    return static_cast<WynikZwolnieniaRamki>(diag6s5ar6_zwolnienie_w(g_diag6s5ar6_deskryptor, false, adres, 1, zr,\n'
               '        [&]() { return static_cast<uint32_t>(diag6s5ar6_wewn_PmmZwolnijRamke(adres)); }));\n}',
               'static WynikZwolnieniaRamki diag6s5ar6_wewn_PmmZwolnijRamke(uint64_t adres) {')
    t = opakuj(t, 'WynikZwolnieniaRamki PmmZwolnijCiagleRamki(uint64_t adres, uint64_t liczba_ramek) {\n',
               'static WynikZwolnieniaRamki diag6s5ar6_wewn_PmmZwolnijCiagleRamki(uint64_t adres, uint64_t liczba_ramek);',
               '__attribute__((noinline)) WynikZwolnieniaRamki PmmZwolnijCiagleRamki(uint64_t adres, uint64_t liczba_ramek) {\n'
               '    const uint64_t zr = DIAG6S5AR6_POWROT();\n'
               '    return static_cast<WynikZwolnieniaRamki>(diag6s5ar6_zwolnienie_w(g_diag6s5ar6_deskryptor, true, adres,\n'
               '        liczba_ramek, zr,\n'
               '        [&]() { return static_cast<uint32_t>(diag6s5ar6_wewn_PmmZwolnijCiagleRamki(adres, liczba_ramek)); }));\n}',
               'static WynikZwolnieniaRamki diag6s5ar6_wewn_PmmZwolnijCiagleRamki(uint64_t adres, uint64_t liczba_ramek) {')
    # opakowania zgodnosci MUSZA wolac instrumentowana sciezke PmmZwolnij* (kotwice = kontrola, bez zmian tresci)
    wstaw(t, '    (void)PmmZwolnijRamke(reinterpret_cast<uint64_t>(adres_fizyczny));\n', '')
    wstaw(t, '    (void)PmmZwolnijCiagleRamki(reinterpret_cast<uint64_t>(adres_fizyczny), static_cast<uint64_t>(liczba_ramek));\n', '')
    return t + BUFOR


def latka_vmm(t):
    t = wstaw(t, '#include "vmm_odmapowanie_shm.h"\n', NAGLOWEK)
    t = opakuj(t, 'static WynikZwolnieniaRamki zwolnij_ramke_tablicy(uint64_t fiz) {\n',
               'static WynikZwolnieniaRamki diag6s5ar6_wewn_zwolnij_ramke_tablicy(uint64_t fiz);',
               '__attribute__((noinline)) static WynikZwolnieniaRamki zwolnij_ramke_tablicy(uint64_t fiz) {\n'
               '    if (fiz) diag6s5ar6_zapisz(DIAG6S5AR6_VMM_TABLICA_ZADANIE_ZWOLNIENIA, fiz, DIAG6S5AR6_POWROT(), 0);\n'
               '    return diag6s5ar6_wewn_zwolnij_ramke_tablicy(fiz);\n}',
               'static WynikZwolnieniaRamki diag6s5ar6_wewn_zwolnij_ramke_tablicy(uint64_t fiz) {')
    t = opakuj(t, 'static uint64_t* alokuj_tabele_stron() {\n',
               'static uint64_t* diag6s5ar6_wewn_alokuj_tabele_stron();',
               '__attribute__((noinline)) static uint64_t* alokuj_tabele_stron() {\n'
               '    uint64_t* t = diag6s5ar6_wewn_alokuj_tabele_stron();\n'
               '    uint64_t pa = 0;\n'
               '    if (t && WirtualnyDoFizycznego(t, &pa)) diag6s5ar6_zapisz(DIAG6S5AR6_VMM_TABLICA, pa, DIAG6S5AR6_POWROT(), 0);\n'
               '    return t;\n}', 'static uint64_t* diag6s5ar6_wewn_alokuj_tabele_stron() {')
    return t + ('\n#if BURSZTYN_DIAG_6S5A_R6\n'
                'extern "C" bool diag6s5ar6_vmm_gotowy() { return vmm_zainicjalizowany; }   // diag v6: odczyt, bez zmiany stanu\n'
                '#endif\n')


def latka_kernel(t):
    # obraz fikstury: wskaznik na ramki PMM + osobny obcy obiekt obrazu (odmowy VMM)
    t = wstaw(t, 'static char obraz[512 * 1024];\n',
              '#if BURSZTYN_DIAG_6S5A_R6\n'
              '/* 6-S.5a-KVM3-V6: dane fikstury w 128 ramkach PMM (HHDM), publikowane wylacznie po pelnej weryfikacji\n'
              ' * (diag6s5ar6_obraz_inicjuj, fail-stop). Pojemnosc i zawartosc jak dawny bufor .bss (512 KiB). */\n'
              'static constexpr uint32_t OBRAZ_POJEMNOSC = 512 * 1024;\n'
              'static char* obraz = nullptr;\n'
              '/* Obcy (niezarejestrowany) wskaznik odmow VMM: OSOBNY obiekt obrazu jadra (.bss) - ta sama klasa adresu co dawny\n'
              ' * bufor (nie HHDM ramki PMM, ktora poszlaby inna galezia translacji). */\n'
              'alignas(64) static char obraz_obcy[64];\n'
              '#else\n'
              'static char obraz[512 * 1024];\n'
              '#endif\n', zamien=True)
    t = wstaw(t, '    if (r && r <= sizeof obraz && czytaj_fragment_pliku("/programy/test.cebula/test.bur", 0, obraz, r, &got) && got == r) rozmiar = r;\n',
              '#if BURSZTYN_DIAG_6S5A_R6\n'
              '    if (r && obraz && r <= OBRAZ_POJEMNOSC && czytaj_fragment_pliku("/programy/test.cebula/test.bur", 0, obraz, r, &got) && got == r) rozmiar = r;\n'
              '#else\n'
              '    if (r && r <= sizeof obraz && czytaj_fragment_pliku("/programy/test.cebula/test.bur", 0, obraz, r, &got) && got == r) rozmiar = r;\n'
              '#endif\n', zamien=True)
    t = wstaw(t, '    const int z_obca = VmmZniszczPrzestrzenProcesuSprawdzona(obraz);\n',
              '#if BURSZTYN_DIAG_6S5A_R6\n'
              '    const int z_obca = VmmZniszczPrzestrzenProcesuSprawdzona(obraz_obcy);\n'
              '#else\n'
              '    const int z_obca = VmmZniszczPrzestrzenProcesuSprawdzona(obraz);\n'
              '#endif\n', zamien=True)
    t = wstaw(t, '    const int o_obca = VmmOdmapujStroneWspoldzielonaWPrzestrzeni(obraz, va_shm, 0x1000);\n',
              '#if BURSZTYN_DIAG_6S5A_R6\n'
              '    const int o_obca = VmmOdmapujStroneWspoldzielonaWPrzestrzeni(obraz_obcy, va_shm, 0x1000);\n'
              '#else\n'
              '    const int o_obca = VmmOdmapujStroneWspoldzielonaWPrzestrzeni(obraz, va_shm, 0x1000);\n'
              '#endif\n', zamien=True)
    t = wstaw(t, '            Diag6s4::przebieg();\n',
              '#if BURSZTYN_DIAG_6S5A_R6\n'
              '            diag6s5ar6_obraz_inicjuj();   // fail-stop: porazka = zatrzymanie diagnostyczne (brak powrotu)\n'
              '            if (diag6s5ar6_obraz_wymaga_zatrzymania(g_diag6s5ar6_obraz)) diag6s5ar6_zatrzymanie_diagnostyczne(DIAG6S5AR6_BUFOR_OBRAZ);\n'
              '            Diag6s4::obraz = g_diag6s5ar6_obraz.dane;   // publikacja dopiero po weryfikacji\n'
              '            serial_wypisz("[6S5A-R6] obraz fikstury: GOTOWY (128 stron, HHDM)\\n");\n'
              '#endif\n', przed=True)
    t = wstaw(t, '#if BURSZTYN_DIAG_6S5A\n            Diag6s5a::przebieg();\n',
              '#if BURSZTYN_DIAG_6S5A_R6\n            diag6s5ar6_uzbroj();\n'
              '            if (diag6s5ar6_wymaga_zatrzymania(g_diag6s5ar6_deskryptor)) diag6s5ar6_zatrzymanie_diagnostyczne(DIAG6S5AR6_BUFOR_MAGAZYN);\n'
              '            serial_wypisz("[6S5A-R4] magazyn zdarzen: GOTOWY (80 stron, HHDM, uzbrojony)\\n");\n'
              '            serial_wypisz("[6S5A-R6] magazyn zdarzen format 5: GOTOWY\\n");\n'
              '#endif\n', przed=True)
    return NAGLOWEK + t


def latka_sterownik(t):
    t = wstaw(t, 'static void punkt(const char* nazwa) {\n',
              'static void punkt(const char* nazwa, uint32_t tryb_nastepnej = DIAG6S5AR6_TRYB_PELNY) {\n', zamien=True)
    t = wstaw(t, '    start(); s("PUNKT "); s(nazwa); s(" OKNO ms="); d(OKNO_MS); wypisz_serial();\n',
              '    diag6s5ar6_zamknij_epoke(punkty_okna, nazwa);   // epoka konczy sie w tym punkcie\n', przed=True)
    t = wstaw(t, '    ++punkty_okna;\n', '    diag6s5ar6_otworz_epoke(punkty_okna - 1, tryb_nastepnej);   // po oknie: nastepna epoka\n')
    t = wstaw(t, '    for (uint32_t k = 0; k < 3; ++k) aktywacja_regionu(k);\n',
              '    punkt("T1-po-klonach-odniesienia");\n'
              '    static const char* const PUNKTY_T[3] = {"T2-po-aktywacji-k0", "T3-po-aktywacji-k1", "T4-po-aktywacji-k2"};\n'
              '    for (uint32_t k = 0; k < 3; ++k) { aktywacja_regionu(k); punkt(PUNKTY_T[k]); }\n', zamien=True)
    t = wstaw(t, '    scenariusz_ab();\n    scenariusz_f("F1", 2, false);\n',
              '    scenariusz_ab();\n    punkt("K2b-po-zakonczeniu-B");\n    scenariusz_f("F1", 2, false);\n', zamien=True)
    t = wstaw(t, '    punkt("K5-po-aktywacjach-regionow");\n',
              '    punkt("K5-po-aktywacjach-regionow", DIAG6S5AR6_TRYB_TYLKO_STAN);   // dalej: celowo bez rejestracji per operacja\n',
              zamien=True)
    t = wstaw(t, '    punkt("K6-koniec");\n', '    punkt("K6-koniec", DIAG6S5AR6_TRYB_TYLKO_STAN);\n', zamien=True)
    return t


def main():
    k = pathlib.Path(sys.argv[1])
    r = subprocess.run([sys.executable, '-I', str(k / 'narzedzia/fixtures/diag6s5a/zastosuj_latke.py'), str(k)])
    if r.returncode:
        raise SystemExit('latka 6-S.5a nie zostala zastosowana')
    for wzgl, fn in (('jadro/mm/pmm.cpp', latka_pmm), ('jadro/mm/vmm.cpp', latka_vmm),
                     ('jadro/rdzen/kernel.cpp', latka_kernel),
                     ('narzedzia/fixtures/diag6s5a/diag6s5a_sterownik.inc', latka_sterownik)):
        p = k / wzgl
        p.write_text(fn(p.read_text()))
    print('latka 6-S.5a-KVM3-V6 (diag v6, format 5) zastosowana:', k, 'punkty:', ','.join(PUNKTY))


if __name__ == '__main__':
    main()
