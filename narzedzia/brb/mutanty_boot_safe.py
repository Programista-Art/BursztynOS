#!/usr/bin/env python3
"""Faza 6-S.5a-BOOT-SAFE: kampania mutacyjna kodu polityki H1-H4 (host, sekwencyjnie, jeden kompilator naraz).

Kazdy mutant oslabia JEDNA wlasnosc w kodzie PRODUKCYJNYM (hhdm_kontrakt.h, vmm_inicjalizacja.h, pmm.cpp, vmm.cpp,
kernel.cpp, linker.ld, generator granicy, Makefile). Mutant jest stosowany w lustrzanej kopii zrodel (repo nietkniete).
Wyrocznie (wszystkie, ktore dotycza pliku):
  H  test_6s5a_boot_safe_host.cpp (g++-13, ASan/UBSan, --szybko)      - naglowki kontraktu
  P  test_r1a_pamiec_host.cpp + pmm.cpp (g++-13, ASan/UBSan)           - produkcyjny PMM (sekcja J)
  G  test_6s5a_boot_safe_granica.py (GNU ld + linker.ld + Makefile)    - H2
  S  test_6s5a_boot_safe_struktura.py                                  - integracja vmm.cpp / kernel.cpp
  K  skladnia jadra (x86_64-linux-gnu-g++-13 -fsyntax-only)            - tylko klasyfikacja NIEWAZNY (nie wykrycie)
Klasyfikacja (wylacznie wyrocznia z kodem asercji liczy sie jako wykrycie):
  ZABITY            - co najmniej jedna wyrocznia zakonczona kodem 1 (asercja testu),
  ZABITY-SANITYZER  - wykrycie przez ASan/UBSan (kod 86/87) - wykrycie przez wyrocznie, raportowane osobno,
  PRZEZYL           - wszystkie wyrocznie PASS,
  NIEWAZNY          - mutant sie nie kompiluje (blad kompilacji NIE jest wykryciem), wzorzec niejednoznaczny,
  TIMEOUT / BLAD-INFRA - nie liczone jako wykrycie.
Uzycie: mutanty_boot_safe.py KATALOG_WYJSCIA [--tylko ID,...]
"""
import json
import os
import pathlib
import shutil
import subprocess
import sys
import time

KORZEN = pathlib.Path(__file__).resolve().parents[2]
HI = ('-I. -Isterowniki/pci -Isterowniki/virtio -Isterowniki/magazyn -Isterowniki/siec -Isterowniki/wejscie '
      '-Isterowniki/czas -Isterowniki/platforma -Isterowniki/grafika -Isterowniki -Ijadro/arch -Ijadro/mm -Ijadro/fs '
      '-Ijadro/bws -Ijadro/gui -Ijadro/siec -Ijadro/aktualizacja -Ijadro/diag -Ijadro/rdzen').split()
BF = ('-std=c++17 -O1 -g -Wall -Wextra -Wpedantic -Werror -Wshadow -fsanitize=address,undefined '
      '-fno-sanitize-recover=all -fno-omit-frame-pointer').split()
SAN_ENV = {'ASAN_OPTIONS': 'detect_leaks=1:exitcode=86', 'UBSAN_OPTIONS': 'halt_on_error=1:exitcode=87'}
LIMIT_S = 300

HK = 'jadro/mm/hhdm_kontrakt.h'
VI = 'jadro/mm/vmm_inicjalizacja.h'
PM = 'jadro/mm/pmm.cpp'
VM = 'jadro/mm/vmm.cpp'
KR = 'jadro/rdzen/kernel.cpp'
LD = 'jadro/arch/linker.ld'
GL = 'narzedzia/granica_obrazu_ld.py'
MK = 'Makefile'

# (id, plik, wzorzec, zamiana, wyrocznie, wlasnosc)
MUTANTY = [
    # ---------------- H4: rejestr HHDM i decyzja sanityzacji (hhdm_kontrakt.h)
    ('HK1-przepelnienie-strona', HK, 'if (r.przepelniony || (pa & (STRONA - 1ULL)) != 0 || pa >= ROZMIAR_HHDM) return false;',
     'if ((pa & (STRONA - 1ULL)) != 0 || pa >= ROZMIAR_HHDM) return false;', 'HP', 'rejestr przepelniony = brak dowodu mapowania'),
    ('HK2-zakres-czesciowy', HK, 'if (pa >= r.zakresy[i].poczatek && k <= r.zakresy[i].koniec)',
     'if (pa >= r.zakresy[i].poczatek && pa < r.zakresy[i].koniec + STRONA)', 'HP', 'cala strona w zakresie'),
    ('HK3-wylaczenia-pominiete', HK, 'if (pa < r.wylaczenia[i].koniec && k > r.wylaczenia[i].poczatek) return false;',
     'if (false) return false;', 'HP', 'wylaczenia (framebuffer, bez direct map)'),
    ('HK4-granica-4gib', HK, 'if (r.przepelniony || (pa & (STRONA - 1ULL)) != 0 || pa >= ROZMIAR_HHDM) return false;',
     'if (r.przepelniony || (pa & (STRONA - 1ULL)) != 0) return false;', 'HP', 'HHDM tylko dolne 4 GiB'),
    ('HK5-przeciecie-szybkie', HK, 'if (!przeciecie) return false;', 'if (przeciecie) return true;', 'HP',
     'przeciecie = strona w rejestrze (nie sam zakres)'),
    ('HK6-publikacja-pominieta', HK, 'if (!hhdm_opublikowany) return Decyzja::HHDM_NIEOPUBLIKOWANY;',
     'if (!hhdm_opublikowany && false) return Decyzja::HHDM_NIEOPUBLIKOWANY;', 'HP',
     'brak zerowania przed publikacja HHDM'),
    ('HK7-tylko-pierwsza-strona', HK, 'for (uint64_t i = 0; i < liczba_ramek; ++i) {', 'for (uint64_t i = 0; i < 1; ++i) {',
     'HP', 'kazda strona zakresu (srodkowa/ostatnia)'),
    ('HK8-bez-ostatniej-strony', HK, 'for (uint64_t i = 0; i < liczba_ramek; ++i) {',
     'for (uint64_t i = 0; i + 1 < liczba_ramek; ++i) {', 'HP', 'ostatnia strona zakresu'),
    ('HK9-zapis-pominiety', HK, 'if (!zapis_dozwolony(s)) { if (bledna) *bledna = s; return Decyzja::ALIAS_TYLKO_DO_ODCZYTU; }',
     'if (!zapis_dozwolony(s) && false) { if (bledna) *bledna = s; return Decyzja::ALIAS_TYLKO_DO_ODCZYTU; }', 'HP', 'alias tylko do odczytu nie jest zerowany'),
    ('HK10-przepelnienie-zakresu', HK, 'liczba_ramek > (ROZMIAR_HHDM - pa) / STRONA', 'false', 'HP',
     'zakres poza oknem HHDM / przepelnienie'),
    ('HK11-rejestr-przepelniony', HK, 'if (r.przepelniony) return Decyzja::REJESTR_PRZEPELNIONY;', '', 'HP',
     'decyzja przy przepelnionym rejestrze'),
    ('HK12-bledna-pa', HK, 'if (!strona_w_rejestrze(r, s)) { if (bledna) *bledna = s;', 'if (!strona_w_rejestrze(r, s)) {',
     'HP', 'raport strony, ktora zawiodla'),
    ('HK13-wyrownanie', HK, 'if (liczba_ramek == 0 || (pa & (STRONA - 1ULL)) != 0 || pa >= ROZMIAR_HHDM ||',
     'if (liczba_ramek == 0 || pa >= ROZMIAR_HHDM ||', 'HP', 'niewyrownany adres'),
    # ---------------- H3: pojemnosc puli i plan obrazu (vmm_inicjalizacja.h)
    ('VI1-maks-pt-bez-odjecia', VI, '/ REGION_2M - 1ULL + PT_BRZEGI_PODKLADU', '/ REGION_2M + PT_BRZEGI_PODKLADU', 'H',
     'pojemnosc z granicy (static_assert w vmm.cpp)'),
    ('VI2-granica-luzna', VI, 'if (u->va_koniec > granica || u->va_poczatek', 'if (u->va_koniec > granica + 0x100000 || u->va_poczatek',
     'H', 'granica obrazu przed budowa'),
    ('VI3-pojemnosc-luzna', VI, 'if (potrzebne > pojemnosc_puli) return', 'if (potrzebne > pojemnosc_puli + 1) return', 'H',
     'wyczerpanie puli przed budowa'),
    ('VI4-uklad-niepoprawny', VI, 'if (!u || !u->poprawny) return {Etap::PMM_NIEGOTOWY, 0, 0};',
     'if (!u) return {Etap::PMM_NIEGOTOWY, 0, 0};', 'H', 'uklad obrazu opublikowany'),
    # ---------------- H1: walidacja HHDM (vmm_inicjalizacja.h)
    ('VI5-pdp-powyzej-4gib', VI, 'for (uint64_t g = 4; g < 512; ++g) {', 'for (uint64_t g = 512; g < 512; ++g) {', 'H',
     'brak HHDM >= 4 GiB'),
    ('VI6-brak-pdp-gib', VI, 'if (HhdmKontrakt::przecina_rejestr(r, baza_g, 0x40000000ULL)) return {BladTablic::BRAK_MAPOWANIA, baza_g};',
     '', 'H', 'brakujacy GiB z RAM'),
    ('VI7-lisc2m-rejestr', VI, 'if (!HhdmKontrakt::strona_w_rejestrze(r, s)) return {BladTablic::NADMIAROWE_MAPOWANIE, s};', '',
     'H', 'lisc 2 MiB nad dziura'),
    ('VI8-lisc2m-zapis', VI, '                    if (!zapis_dozwolony(s)) return {BladTablic::UPRAWNIENIA, s};', '', 'H',
     'lisc 2 MiB nad ramkami R/O'),
    ('VI9-lisc2m-tlumaczenie', VI, 'if ((e2 & MASKA_2M) != reg) return {BladTablic::TLUMACZENIE, BAZA_HHDM + reg};', '', 'H',
     'tlumaczenie liscia 2 MiB'),
    ('VI10-lisc2m-ro', VI, 'if (!(e2 & W) || (e2 & U) ||', 'if ((e2 & U) ||', 'H', 'lisc 2 MiB zapisywalny'),
    ('VI11-4k-tlumaczenie', VI, 'if ((e1 & MASKA_4K) != s) return {BladTablic::TLUMACZENIE, s};', '', 'H',
     'tlumaczenie liscia 4 KiB'),
    ('VI12-4k-zapis-jednostronny', VI, 'if (w != zapis_dozwolony(s) ||', 'if ((!w && zapis_dozwolony(s)) ||', 'H',
     'alias zapisywalny ramki R/O (W^X)'),
    ('VI13-4k-ro', VI, 'if (w != zapis_dozwolony(s) ||', 'if ((w && !zapis_dozwolony(s)) ||', 'H',
     'lisc R/O dla ramki zapisywalnej (#PF przy zerowaniu)'),
    ('VI14-4k-nx', VI, ' || (flaga_nx && !(e1 & NX)) || (!flaga_nx && (e1 & NX)))', ')', 'H', 'NX liscia HHDM'),
    ('VI15-4k-u', VI, 'if (w != zapis_dozwolony(s) || (e1 & U) ||', 'if (w != zapis_dozwolony(s) ||', 'H', 'brak U w HHDM'),
    ('VI16-4k-brak', VI, 'if (w_rej) return {BladTablic::BRAK_MAPOWANIA, s};', '', 'H', 'brakujace mapowanie strony rejestru'),
    ('VI17-4k-nadmiar', VI, 'if (!w_rej) return {BladTablic::NADMIAROWE_MAPOWANIE, s};', '', 'H', 'mapowanie spoza rejestru'),
    ('VI18-posredni-u', VI, 'return (e & P) && (e & W) && !(e & U) && !(e & PS);', 'return (e & P) && (e & W) && !(e & PS);',
     'H', 'wpis posredni bez U'),
    ('VI19-posredni-w', VI, 'return (e & P) && (e & W) && !(e & U) && !(e & PS);', 'return (e & P) && !(e & U) && !(e & PS);',
     'H', 'wpis posredni z W'),
    ('VI20-pml4-hhdm', VI, 'if (!(e4 & P)) return {BladTablic::WPIS_POSREDNI_BRAK, BAZA_HHDM};', '', 'H', 'PML4[256] obecny'),
    ('VI21-nieobecny-resztki', VI, '                    if (e1 != 0) return {BladTablic::UPRAWNIENIA, s};', '', 'H',
     'wpis nieobecny wyzerowany'),
    # ---------------- H1: walidacja okna obrazu
    ('VI22-okno-flagi', VI, 'if ((e & ~MASKA_4K) != ObrazJadra::flagi_strony_bazowej(u, p, va, flaga_nx)) return {BladTablic::UPRAWNIENIA, va};',
     'if ((e & ~MASKA_4K) != ObrazJadra::flagi_strony_bazowej(u, p, va, flaga_nx) && false) return {BladTablic::UPRAWNIENIA, va};', 'H', 'W^X okna obrazu'),
    ('VI23-okno-null', VI, 'if (e & P) return {BladTablic::NADMIAROWE_MAPOWANIE, 0};', '', 'H', 'strona NULL nieobecna'),
    ('VI24-okno-tlumaczenie', VI, 'if ((e & MASKA_4K) != (p.pa & MASKA_4K)) return {BladTablic::TLUMACZENIE, va};', '', 'H',
     'tlumaczenie okna obrazu'),
    ('VI25-okno-brak', VI, 'if (!(e & P)) return {BladTablic::BRAK_MAPOWANIA, va};', '', 'H', 'strona okna obecna'),
    ('VI26-okno-2m', VI, 'if (!wpis_posredni_poprawny(e2)) return BladTablic::WPIS_POSREDNI_FLAGI;   // okno zawsze w tablicach 4 KiB',
     '', 'H', 'okno tylko w tablicach 4 KiB'),
    # ---------------- H1: sekwencja inicjalizacji
    ('VI27-pmm-niegotowy', VI, 'if (!o.pmm_gotowy()) return {Etap::PMM_NIEGOTOWY, 0, 0};', '', 'H', 'gotowosc PMM'),
    ('VI28-plan-pominiety', VI, 'const Wynik w = sprawdz_plan_obrazu(o.uklad(), granica, pojemnosc_puli);\n        if (w.etap != Etap::OK) return w;',
     'const Wynik w = sprawdz_plan_obrazu(o.uklad(), granica, pojemnosc_puli);\n        (void)w;', 'H', 'plan przed budowa'),
    ('VI29-przygotowanie-ignorowane', VI, 'const Wynik w = o.przygotuj();\n        if (w.etap != Etap::OK) return w;',
     'const Wynik w = o.przygotuj();\n        (void)w;', 'H', 'porazka budowy tablic'),
    ('VI30-pa-wyrownanie', VI, 'if (pa == 0 || (pa & ~MASKA_CR3) != 0) return', 'if (pa == 0) return', 'H', 'PA PML4 wyrownane'),
    ('VI31-walidacja-hhdm', VI, 'if (wh.blad != BladTablic::OK) return', 'if (false) return', 'H', 'walidacja HHDM przed CR3'),
    ('VI32-walidacja-okna', VI, 'if (wo.blad != BladTablic::OK) return', 'if (false) return', 'H', 'walidacja okna przed CR3'),
    ('VI33-cr3-bez-przywrocenia', VI, '        o.zapisz_cr3(cr3_poprzedni);\n        return {Etap::AKTYWACJA_CR3, 0, cr3_po};',
     '        return {Etap::AKTYWACJA_CR3, 0, cr3_po};', 'H', 'przywrocenie CR3 po porazce'),
    ('VI34-cr3-niesprawdzony', VI, 'if ((cr3_po & MASKA_CR3) != pa) {', 'if (false) {', 'H', 'CR3 po zapisie'),
    ('VI35-hhdm-niesprawdzony', VI, 'if (!o.hhdm_czytelny(pa)) {', 'if (false) {', 'H', 'HHDM czytelny w nowym CR3'),
    ('VI36-hhdm-pmm-przed-gotowoscia', VI, '    o.publikuj_gotowosc(pa);\n    o.publikuj_hhdm_pmm();',
     '    o.publikuj_hhdm_pmm();\n    o.publikuj_gotowosc(pa);', 'H', 'HHDM dla PMM ostatni'),
    ('VI37-publikacja-przed-walidacja', VI, '    const uint64_t cr3_poprzedni = o.czytaj_cr3();',
     '    o.publikuj_gotowosc(pa);\n    const uint64_t cr3_poprzedni = o.czytaj_cr3();', 'H', 'brak publikacji przed CR3'),
    ('VI38-hhdm-przywrocenie', VI, '        o.zapisz_cr3(cr3_poprzedni);\n        return {Etap::HHDM_NIEDOSTEPNY, 0, pa};',
     '        return {Etap::HHDM_NIEDOSTEPNY, 0, pa};', 'H', 'przywrocenie CR3 po braku HHDM'),
    # ---------------- H4: produkcyjny PMM (pmm.cpp)
    ('PM1-decyzja-pominieta', PM, 'if (decyzja_sanityzacji(adres, 1) != HhdmKontrakt::Decyzja::ZWOLNIJ) {', 'if (false) {', 'P',
     'zerowanie tylko po decyzji (pojedyncza)'),
    ('PM2-decyzja-ciagla-pominieta', PM, 'if (decyzja_sanityzacji(adres, n) != HhdmKontrakt::Decyzja::ZWOLNIJ) {', 'if (false) {',
     'P', 'zerowanie tylko po decyzji (ciagla)'),
    ('PM3-decyzja-ciagla-1-strona', PM, 'if (decyzja_sanityzacji(adres, n) != HhdmKontrakt::Decyzja::ZWOLNIJ) {',
     'if (decyzja_sanityzacji(adres, 1) != HhdmKontrakt::Decyzja::ZWOLNIJ) {', 'P', 'decyzja dla calego zakresu'),
    ('PM4-zerowanie-po-zwolnieniu', PM, '    zeruj_przez_hhdm(adres, ROZMIAR_STRONY);\n    ustaw_ramke_wolna(numer_ramki);',
     '    ustaw_ramke_wolna(numer_ramki);\n    zeruj_przez_hhdm(adres, ROZMIAR_STRONY);', 'P', 'zerowanie przed oznaczeniem wolnej'),
    ('PM5-zerowanie-1-strona', PM, 'zeruj_przez_hhdm(adres, n * ROZMIAR_STRONY);', 'zeruj_przez_hhdm(adres, ROZMIAR_STRONY);',
     'P', 'sanityzacja calego zakresu'),
    ('PM6-walidacja-bez-ostatniej', PM, 'for (uint64_t i = 0; i < n; ++i) {\n        if (!ramka_dostepna(start + i))',
     'for (uint64_t i = 0; i + 1 < n; ++i) {\n        if (!ramka_dostepna(start + i))', 'P', 'wlasnosc ostatniej ramki'),
    ('PM7-straznik-ciagly', PM, 'if (straznik_odmawia((start + i) * ROZMIAR_STRONY)) return WynikZwolnieniaRamki::ODMOWA_STRAZNIKA;',
     '', 'P', 'ramki kodu (straznik) w zakresie'),
    ('PM8-podwojne-zwolnienie', PM, 'if (ramka_wolna(numer_ramki)) return WynikZwolnieniaRamki::JUZ_WOLNA;', '', 'P',
     'powtorne zwolnienie'),
    ('PM9-publikacja-zawsze', PM, '        direct_map_aktywny, rejestr_hhdm(), adres, liczba_ramek,',
     '        true, rejestr_hhdm(), adres, liczba_ramek,', 'P', 'brak zerowania przed publikacja'),
    ('PM10-licznik', PM, '        g_zatrzymane_ramki += liczba_ramek;', '', 'P', 'zatrzymanie jawne w statystykach'),
    ('PM11-reset-publikacji', PM, '    direct_map_aktywny = false;\n', '\n', 'P', 'reinicjalizacja PMM = brak publikacji'),
    ('PM12-gotowy-bez-ukladu', PM, '           liczba_zakresow_hhdm > 0 && uklad_obrazu.poprawny;', '           liczba_zakresow_hhdm > 0;',
     'P', 'gotowosc PMM wymaga ukladu'),
    ('PM13-gotowy-bez-rejestru', PM, 'status_rozruchu.kod == 0 && !zakresy_hhdm_przepelnione &&\n           liczba_zakresow_hhdm > 0',
     'status_rozruchu.kod == 0 && !zakresy_hhdm_przepelnione', 'P', 'gotowosc PMM wymaga rejestru'),
    ('PM14-zapis-zawsze', PM, 'return u != nullptr && ObrazJadra::ramka_dopuszcza_zapis(*u, pa);', 'return u != nullptr || pa != 0 || true;', 'P',
     'zapis tylko przez alias W (obrona w glab)'),
    ('PM15-niezarzadzana', PM, 'if (!ramka_dostepna(numer_ramki)) return WynikZwolnieniaRamki::NIE_ZARZADZANA;', '', 'P',
     'wlasnosc pojedynczej ramki'),
    ('PM16-straznik-pojedynczy', PM, 'if (straznik_odmawia(adres)) return WynikZwolnieniaRamki::ODMOWA_STRAZNIKA;', '', 'P',
     'straznik pojedynczej ramki'),
    ('PM17-niegotowy', PM, 'BlokadaPMM blokada;\n    if (!pmm_zainicjalizowany) return WynikZwolnieniaRamki::PMM_NIEGOTOWY;\n\n    uint64_t numer_ramki',
     'BlokadaPMM blokada;\n\n    uint64_t numer_ramki', 'P', 'zwalnianie przy niezainicjalizowanym PMM'),
    # ---------------- H1 integracja (vmm.cpp / kernel.cpp) - wyrocznia strukturalna
    ('VM1-pula-powiekszona', VM, 'uint64_t st_pt_okna_obrazu[MAKS_PT_OKNA_OBRAZU][512];',
     'uint64_t st_pt_okna_obrazu[MAKS_PT_OKNA_OBRAZU + 1][512];', 'SK', 'pula PT okna bez cichego powiekszenia'),
    ('VM2-granica-pominieta', VM, 'return VmmInicjalizacja::inicjalizuj(o, KERNEL_MAX_END_ALLOWED, MAKS_PT_OKNA_OBRAZU);',
     'return VmmInicjalizacja::inicjalizuj(o, RING3_BASE, MAKS_PT_OKNA_OBRAZU);', 'SK', 'granica = KERNEL_MAX_END_ALLOWED'),
    ('VM3-hhdm-pmm-podwojnie', VM, '    void publikuj_wp() { wlacz_cr0_wp(); }',
     '    void publikuj_wp() { wlacz_cr0_wp(); PmmUstawDirectMapAktywny(); }', 'SK', 'jedna publikacja HHDM'),
    ('VM4-licznik-tablic', VM, 'PmmZwolnijRamke(fiz) == WynikZwolnieniaRamki::ZWOLNIONA', 'PmmZwolnijRamke(fiz) != WynikZwolnieniaRamki::PMM_NIEGOTOWY',
     'SK', 'sukces tylko dla ZWOLNIONA (tablice)'),
    ('VM5-hhdm-mapuj', VM, 'if (va_w_oknie_obrazu(adres_wirtualny) || va_w_oknie_hhdm(adres_wirtualny)) {',
     'if (va_w_oknie_obrazu(adres_wirtualny)) {', 'SK', 'HHDM chronione przed nadpisaniem'),
    ('VM6-hhdm-odmapuj', VM, 'va_w_oknie_obrazu(va) || va_w_oknie_hhdm(va)) return nullptr;',
     'va_w_oknie_obrazu(va)) return nullptr;', 'SK', 'HHDM chronione przed odmapowaniem'),
    ('KR1-wynik-ignorowany', KR, 'if (wynik_vmm.etap != VmmInicjalizacja::Etap::OK) {\n            zatrzymaj_start_pamieci(wynik_vmm);',
     'if (false) {\n            zatrzymaj_start_pamieci(wynik_vmm);', 'SK', 'porazka VMM zatrzymuje start'),
    ('KR2-zatrzymanie-grafika', KR, '    serial_wypisz(VmmInicjalizacja::opis_etapu(w.etap));\n',
     '    serial_wypisz(VmmInicjalizacja::opis_etapu(w.etap));\n    (void)kmalloc(64);\n', 'SK',
     'zatrzymanie bez diag/grafiki'),
    ('KR3-bez-cli', KR, 'static void zatrzymaj_start_pamieci(const VmmInicjalizacja::Wynik& w) {\n    asm volatile("cli" ::: "memory");',
     'static void zatrzymaj_start_pamieci(const VmmInicjalizacja::Wynik& w) {', 'SK', 'przerwania wylaczone przy zatrzymaniu'),
    # ---------------- H2: granica obrazu
    ('LD1-asercja-luzna', LD, '__kernel_end <= __bursztyn_granica_kernel_max_end,',
     '__kernel_end <= __bursztyn_granica_kernel_max_end + 0x100000,', 'G', 'asercja kanoniczna linkera'),
    ('LD2-spojnosc', LD, '__bursztyn_granica_kernel_max_end == __bursztyn_granica_ring3_base - __bursztyn_granica_straz_min,',
     '1,', 'G', 'spojnosc pliku granicy'),
    ('LD3-minimum-marginesu', LD, '__bursztyn_granica_straz_min >= 0x00200000,', '__bursztyn_granica_straz_min >= 0x00100000,', 'G',
     'margines Ring 3 >= 2 MiB'),
    ('GL1-granica-stala', GL, "'__bursztyn_granica_kernel_max_end = __bursztyn_granica_ring3_base - __bursztyn_granica_straz_min;\\n'",
     "'__bursztyn_granica_kernel_max_end = 0xF00000;\\n'", 'G', 'granica jako wyrazenie z kontraktu'),
    ('GL2-blad-nadpisuje', GL, "        return 2\n    t = tresc(k, zrodlo)", "        k = {'zrodlo_sha256': '?', 'RING3_BASE': 0x1000000, "
     "'KERNEL_RING3_GUARD_MIN': 0x100000, 'limit': 0xF00000}\n    t = tresc(k, zrodlo)", 'G', 'blad kontraktu przerywa budowe'),
    ('MK1-bramka-bez-exit', MK, 'rm -f $@.tmp; exit 1; }', 'rm -f $@.tmp; true; }', 'G', 'FAIL bramki przerywa budowe'),
    ('MK2-link-bez-tmp', MK, '\t$(CXX) $(KERNEL_LDFLAGS) -o $@.tmp $(OBJS) -lgcc\n',
     '\t$(CXX) $(KERNEL_LDFLAGS) -o $@ $(OBJS) -lgcc\n\tcp -f $@ $@.tmp\n', 'G', 'obraz nie powstaje przed bramka'),
]


def lustro(cel):
    """Pelna kopia drzewa (pliki sledzone + nowe, bez docs/ i .brb-build/) - jak prod-src; make -n i skladnia jadra."""
    if cel.exists():
        shutil.rmtree(cel)
    cel.mkdir(parents=True)
    pliki = subprocess.run(['git', 'ls-files', '-co', '--exclude-standard', '-z'], cwd=KORZEN, capture_output=True,
                           check=True).stdout.decode().split('\0')
    for f in pliki:
        if not f or f.startswith(('docs/', '.brb-build/')):
            continue
        z = KORZEN / f
        if not z.is_file():
            continue
        (cel / f).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(z, cel / f)


def uruchom(pol, cwd, env=None, limit=LIMIT_S):
    try:
        r = subprocess.run(pol, cwd=cwd, capture_output=True, text=True, timeout=limit,
                           env=dict(os.environ, **(env or {})))
        return r.returncode, (r.stdout + r.stderr)[-3000:]
    except subprocess.TimeoutExpired:
        return 'TIMEOUT', ''


def wyrocznia(w, L, rob):
    """Zwraca (wynik, ogon): PASS / ASERCJA / SANITYZER / KOMPILACJA / TIMEOUT / INFRA."""
    if w == 'H':
        b = rob / 't-h'
        kod, o = uruchom(['g++-13', *BF, '-I.', '-Ijadro/mm', 'testy/test_6s5a_boot_safe_host.cpp', '-o', str(b)], L)
        if kod != 0:
            return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        kod, o = uruchom([str(b), '--szybko'], L, SAN_ENV)
    elif w == 'P':
        b = rob / 't-p'
        kod, o = uruchom(['g++-13', *BF, *HI, '-DBURSZTYN_PMM_HOST_TEST', 'testy/test_r1a_pamiec_host.cpp', 'jadro/mm/pmm.cpp',
                          '-o', str(b)], L)
        if kod != 0:
            return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        kod, o = uruchom([str(b)], L, SAN_ENV)
    elif w == 'G':
        kod, o = uruchom([sys.executable, '-I', 'testy/test_6s5a_boot_safe_granica.py', str(rob / 'g')], L)
    elif w == 'S':
        kod, o = uruchom([sys.executable, '-I', 'testy/test_6s5a_boot_safe_struktura.py', str(L)], L)
    elif w == 'K':
        fl = (KORZEN / '.brb-build/6s5a-shm/kernel_cxxflags.txt').read_text().split()
        for f in (VM, KR):
            kod, o = uruchom(['x86_64-linux-gnu-g++-13', *fl, '-Os', '-fsyntax-only', f], L)
            if kod != 0:
                return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        return 'PASS', ''
    else:
        return 'INFRA', w
    if kod == 0:
        return 'PASS', o
    if kod == 1:
        return 'ASERCJA', o
    if kod in (86, 87):
        return 'SANITYZER', o
    if kod == 'TIMEOUT':
        return 'TIMEOUT', o
    if kod == 3:
        return 'KOMPILACJA', o
    return 'INFRA', f'kod {kod}: ' + o


def klasyfikuj(wyniki):
    w = [x[0] for x in wyniki.values()]
    if 'KOMPILACJA' in w:
        return 'NIEWAZNY'
    if 'ASERCJA' in w:
        return 'ZABITY'
    if 'SANITYZER' in w:
        return 'ZABITY-SANITYZER'
    if 'TIMEOUT' in w:
        return 'TIMEOUT'
    if 'INFRA' in w:
        return 'BLAD-INFRA'
    return 'PRZEZYL'


def main(argv):
    wyj = pathlib.Path(argv[0]).resolve()
    tylko = set(argv[2].split(',')) if len(argv) > 2 and argv[1] == '--tylko' else None
    wyj.mkdir(parents=True, exist_ok=True)
    L = wyj / 'lustro'
    rob = wyj / 'rob'
    rob.mkdir(exist_ok=True)
    lustro(L)
    # Jednoznacznosc wzorcow
    for m in MUTANTY:
        n = (L / m[1]).read_text().count(m[2])
        if n != 1:
            print(f'[MUT] wzorzec {m[0]} wystepuje {n}x w {m[1]} - kampania przerwana')
            return 2
    # Linia bazowa: wszystkie wyrocznie PASS na niezmienionych zrodlach
    baza = {}
    for w in 'HPGSK':
        t0 = time.time()
        baza[w] = wyrocznia(w, L, rob)[0]
        print(f'[MUT] baza {w}: {baza[w]} ({time.time() - t0:.1f}s)', flush=True)
    if any(v != 'PASS' for v in baza.values()):
        print('[MUT] linia bazowa nie jest PASS - kampania przerwana')
        return 2
    wyniki = []
    for (mid, plik, wz, zam, wyr, wlasnosc) in MUTANTY:
        if tylko and mid not in tylko:
            continue
        p = L / plik
        org = p.read_text()
        p.write_text(org.replace(wz, zam, 1))
        t0 = time.time()
        r = {}
        try:
            for w in wyr:
                r[w] = wyrocznia(w, L, rob)
        finally:
            p.write_text(org)
        if 'K' in wyr and r.get('K', ('',))[0] == 'PASS':
            r.pop('K')   # skladnia: tylko klasyfikacja NIEWAZNY
        kl = klasyfikuj(r)
        wyniki.append({'id': mid, 'plik': plik, 'wlasnosc': wlasnosc, 'klasyfikacja': kl,
                       'wyrocznie': {k: v[0] for k, v in r.items()}, 'czas_s': round(time.time() - t0, 1),
                       'ogon': {k: v[1][-600:] for k, v in r.items() if v[0] != 'PASS'}})
        print(f'[MUT] {mid:34s} {kl:17s} {wyniki[-1]["wyrocznie"]} {wyniki[-1]["czas_s"]}s', flush=True)
    podsum = {}
    for x in wyniki:
        podsum[x['klasyfikacja']] = podsum.get(x['klasyfikacja'], 0) + 1
    (wyj / 'wyniki.json').write_text(json.dumps({'baza': baza, 'podsumowanie': podsum, 'mutanty': wyniki}, indent=1,
                                                ensure_ascii=False))
    print(f'[MUT] PODSUMOWANIE: {podsum}')
    shutil.rmtree(rob, ignore_errors=True)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
