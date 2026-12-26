#!/usr/bin/env python3
"""BRB Faza 4B - kontrole negatywne (mutanty) testu hosta test-brb-4b.

Kazdy mutant: kopia rozruch/brb + jadro/mm + jadro/arch + plikow testu do katalogu tymczasowego (drzewo robocze
NIE jest modyfikowane), jedna podmiana tekstu (dokladnie jedno wystapienie), kompilacja z flagami Makefile
(ASan + UBSan; -Werror zastapione -w, bo mutant moze legalnie wygenerowac ostrzezenie), uruchomienie z limitem czasu.

Klasy wyniku (rozlaczne):
  WYKRYTY_ASERCJA   - test zakonczony kodem != 0 i co najmniej jedna linia "FAIL" (oczekiwana asercja semantyczna)
  WYKRYTY_SANITIZER - raport ASan/UBSan (blad pamieci/UB wywolany mutacja) - wykrycie, ale nie asercja semantyczna
  PRZEZYL           - test przeszedl (kod 0) - luka w testach albo mutant rownowazny
  TIMEOUT           - przekroczony limit czasu; cala grupa procesow zabita (SIGKILL)
  KOMPILACJA        - mutant sie nie skompilowal (NIE liczy sie jako wykrycie)
  INFRASTRUKTURA    - wzorzec nieznaleziony/niejednoznaczny, brak wejsc, awaria bez FAIL i bez sanitizera itp.
                      (NIE liczy sie jako wykrycie)

Kontrola (mutant pusty) musi dac PRZEZYL - inaczej kampania jest przerywana jako INFRASTRUKTURA.
Wejscie jadra (moze byc twardym dowiazaniem artefaktu produkcyjnego) jest tylko czytane; SHA-256 jadra i plikow
zrodlowych drzewa roboczego jest porownywane przed i po kampanii. Raport zapisywany do NOWEGO pliku (bez nadpisania).

Uzycie: python3 narzedzia/brb/mutanty_4b.py [--tylko M3,M4] [--limit 600] [--raport sciezka]
"""
import argparse
import datetime
import hashlib
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
JADRO = os.path.join(R, ".brb-build/r1b/produkcyjne/system_operacyjny.stripped")
JADRO_ELF = os.path.join(R, ".brb-build/r1b/produkcyjne/system_operacyjny.bin")
SYMBOLE = ["__kernel_start", "__boot_end", "__text_start", "__text_end", "__rodata_start", "__rodata_end",
           "__data_start", "__kernel_dynamic_end", "__kernel_end"]

MUTANTY = [
    ("kontrola", "rozruch/brb/wspolne/acpi_rsdp.cpp", "namespace brb {", "namespace brb {"),
    ("M1-runtime-jako-RAM", "rozruch/brb/wspolne/mapa_normalizowana.cpp",
     "if ((atrybuty & MN_ATRYBUT_RUNTIME) && ram(k))", "if (false && (atrybuty & MN_ATRYBUT_RUNTIME) && ram(k))"),
    ("M2-fb-kolejnosc-kanalow", "rozruch/brb/wspolne/grafika_tryb.cpp",
     "w->poz_r = 16; w->rozm_r = 8;", "w->poz_r = 0; w->rozm_r = 8;"),
    ("M3-weryfikator-bez-firmware", "rozruch/brb/wspolne/weryfikacja_informacji.cpp",
     "if (ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);",
     "if (false && ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);"),
    ("M4-tlumacz-bez-wlasnosci-tablic", "rozruch/brb/wspolne/kontrakt_natywny.cpp",
     "if (!opisana) return nullptr;", "(void)opisana;"),
    ("M5-straznik-IST-mapowany", "rozruch/brb/uefi/faza_4b.cpp",
     "dodaj_t(r->ist_pa + (2 * i + 1) * STRONA, STRONA, PlanPrzejscia::KLASA_STOS, ZASOB_STOS);",
     "dodaj_t(r->ist_pa + (2 * i) * STRONA, 2 * STRONA, PlanPrzejscia::KLASA_STOS, ZASOB_STOS);"),
    ("M6-finalizacja-bez-uniewaznienia", "rozruch/brb/wspolne/finalizacja_mapy.cpp",
     "    f->stan = StanMapy::Brak;\n    f->blad_mapy", "    f->blad_mapy"),
    ("M7-acpi-bez-sumy-rozszerzonej", "rozruch/brb/wspolne/acpi_rsdp.cpp",
     "if (suma_bajtow(pelny, dl) != 0) return BladAcpi::ZlaSumaRozszerzona;", ""),
    ("M8-xbgr-akceptowany", "rozruch/brb/wspolne/grafika_tryb.cpp",
     "case GOP_FORMAT_RGBX: return BladGrafiki::FormatXbgr;", "case GOP_FORMAT_RGBX: return BladGrafiki::Brak;"),
    ("M9-limit-PMM-128", "rozruch/brb/wspolne/mapa_normalizowana.h",
     "constexpr uint32_t MN_MAKS_RAM_JADRA = MN_SLOTY_HHDM_JADRA - MN_SLOTY_ZAJETE_PRZEZ_OBRAZ;",
     "constexpr uint32_t MN_MAKS_RAM_JADRA = MN_SLOTY_HHDM_JADRA;"),
    ("M10-finalizacja-zapis-przed-walidacja", "rozruch/brb/wspolne/finalizacja_mapy.cpp",
     "    f->blad_kontraktu = KP::waliduj(&k, sizeof(k), nullptr, nullptr);\n"
     "    if (f->blad_kontraktu != KP::Blad::OK) return BladFinalizacji::Kontrakt;\n    UkladInformacji zapisany",
     "    UkladInformacji zapisany"),
    ("M11-tag12-bez-kontroli-runtime", "rozruch/brb/uefi/faza_4b.cpp",
     "klasa_zakresu(p.mapa, st_pa, sizeof(EFI_SYSTEM_TABLE), &k) && k == KlasaNormalizowana::UslugiRuntime", "true"),
    # Nowe po audycie terminacji / wlasnosci tablic (2026-11-30).
    ("M12-zasob-wlasny-bez-kontroli-przepelnienia", "rozruch/brb/wspolne/weryfikacja_informacji.cpp",
     "if (z.dlugosc == 0 || z.pa > ~0ULL - z.dlugosc) return blad(B::ZasobPozaRam, 0, z.pa);", ""),
    ("M13-PS-w-PML4E-akceptowany", "rozruch/brb/wspolne/kontrakt_natywny.cpp",
     "if (poziom == 4 && (e & (1ULL << 7))) return false;", ""),
    # M14 jest ROWNOWAZNY na obserwowalnym zachowaniu (luka zawsze konczy sie wczesniej bledem typu) - pozostawiony
    # jako dowod warstwowosci; M15/M16 sprawdzaja kazda warstwe terminacji osobno (oczekiwane: wykrycie, NIE timeout).
    ("M14-typ_pod-bez-postepu-w-luce", "rozruch/brb/wspolne/weryfikacja_informacji.cpp",
     "    *koniec = nastepny;\n    return 0;", "    return 0;"),
    ("M15-M3+M14-tylko-jawna-kontrola-postepu", [
        ("rozruch/brb/wspolne/weryfikacja_informacji.cpp", "if (ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);",
         "if (false && ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);"),
        ("rozruch/brb/wspolne/weryfikacja_informacji.cpp", "    *koniec = nastepny;\n    return 0;", "    return 0;")]),
    ("M16-M3-bez-jawnych-kontroli-tylko-typ_pod", [
        ("rozruch/brb/wspolne/weryfikacja_informacji.cpp", "if (ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);",
         "if (false && ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);"),
        ("rozruch/brb/wspolne/weryfikacja_informacji.cpp",
         "            if (kon <= a) return blad(B::MapaNiepoprawna, 0, a);   // brak postepu: nie powinno wystapic\n", ""),
        ("rozruch/brb/wspolne/weryfikacja_informacji.cpp", "            if (kon <= a) return blad(B::MapaNiepoprawna, 0, a);\n", "")]),
    # ---- Faza 4C (2026-11-30) ----
    ("M17-straznik-bez-kontroli-puli", "rozruch/brb/uefi/faza_4b.cpp",
     "        if (t < pula_pa || t - pula_pa >= pula_bajty) return true;\n", ""),
    ("M18-EBS-z-nieaktualnym-kluczem", "rozruch/brb/wspolne/wyjscie_uslug.cpp",
     "const uint64_t se = u.zakoncz_uslugi(u.kontekst, klucz);",
     "static uint64_t pierwszy = 0; if (i == 0) pierwszy = klucz; const uint64_t se = u.zakoncz_uslugi(u.kontekst, pierwszy);"),
    ("M19-brak-przebudowy-przy-ponowieniu", "rozruch/brb/wspolne/wyjscie_uslug.cpp",
     "if (!u.przebuduj(u.kontekst, rozmiar, krok, wersja, klucz, &w.szczegol))",
     "if (i == 0 && !u.przebuduj(u.kontekst, rozmiar, krok, wersja, klucz, &w.szczegol))"),
    ("M20-FreePages-po-pierwszej-probie", "rozruch/brb/uefi/faza_4b.cpp",
     "                log.linia(\"[BRB] 4C: BLAD TERMINALNY",
     "                s.bs->FreePages(r->kontrakt_pa, 1);\n                log.linia(\"[BRB] 4C: BLAD TERMINALNY"),
    ("M21-usluga-po-udanym-EBS", "rozruch/brb/uefi/faza_4b.cpp",
     "                c4.mapa_ostateczna = oznacz_mape_po_ebs(&f, c4.ebs.klucz);",
     "                c4.mapa_ostateczna = oznacz_mape_po_ebs(&f, c4.ebs.klucz);\n                s.bs->FreePages(r->bufor_mapy_pa, 1);"),
    ("M22-brak-rezerwacji-kodu-przejscia", "rozruch/brb/uefi/faza_4b.cpp",
     "        zasob(rr.kod_pa, R2_STRONY_KODU * STRONA, KP::RODZAJ_ODZYSKIWALNY_ROZRUCHU, KP::ZYCIE_DO_PRZELACZENIA_CR3, 0);\n", ""),
    ("M23-zly-adres-wejscia", "rozruch/brb/uefi/faza_4b.cpp",
     "        c4.wejscie_va = r2.meta->wejscie64;", "        c4.wejscie_va = r2.meta->wejscie64 + 0x10;"),
    ("M24-zly-wskaznik-kontraktu", "rozruch/brb/uefi/faza_4b.cpp",
     "            p.kontrakt = r->kontrakt_pa;", "            p.kontrakt = r->kontrakt_pa + 8;"),
    ("M25-CR3-firmware-zamiast-przejscia", "rozruch/brb/uefi/faza_4b.cpp",
     "            p.cr3 = r->cr3;", "            p.cr3 = c4.stan_przed.cr3;"),
    ("M26-IDT-zapisywalna-w-przejsciu", "rozruch/brb/uefi/faza_4b.cpp",
     "        dodaj_t(r->idt_pa, STRONA, PlanPrzejscia::KLASA_TYLKO_ODCZYT, ZASOB_TYLKO_ODCZYT);",
     "        dodaj_t(r->idt_pa, STRONA, PlanPrzejscia::KLASA_DANE, ZASOB_DANE);"),
    ("M27-zwolnienie-IST-przed-oknem", "rozruch/brb/uefi/faza_4b.cpp",
     "        c4.ebs = zakoncz_uslugi_rozruchowe(u);",
     "        s.bs->FreePages(r->ist_pa, F4B_STRONY_IST);\n        c4.ebs = zakoncz_uslugi_rozruchowe(u);"),
    ("M28-licznik-finalizacji-bez-zerowania", "rozruch/brb/uefi/faza_4b.cpp",
     "        f.proby = 0;\n", ""),
    ("M29-bramka-IDT-DPL3", "rozruch/brb/wspolne/srodowisko_przejscia.cpp",
     "constexpr uint8_t ATRYBUT_BRAMKI = 0x8E;", "constexpr uint8_t ATRYBUT_BRAMKI = 0xEE;"),
    ("M30-IST-DF-zly-indeks", "rozruch/brb/wspolne/srodowisko_przejscia.cpp",
     "    if (wektor == 8) return IST_DF;", "    if (wektor == 8) return IST_INNE;"),
]

# ---- Faza 4C-S: polityka uprawnien stron jadra (jadro/mm/obraz_jadra.h). Zestaw testow: 4C-S, R1A, R1B (host). ----
OJ = "jadro/mm/obraz_jadra.h"
MUTANTY_4CS = [
    ("kontrola", OJ, "namespace ObrazJadra {", "namespace ObrazJadra {"),
    ("S1-dane-jadra-bez-NX", OJ, "((up & WYKONANIE) ? 0ULL : flaga_nx)", "0ULL"),
    ("S2-kod-jadra-zapisywalny", OJ, "((up & ZAPIS) ? PTE_W : 0ULL) | ((up & WYKONANIE)", "PTE_W | ((up & WYKONANIE)"),
    ("S3-HHDM-zapisywalny-nad-kodem", OJ,
     "return PTE_P | (ramka_dopuszcza_zapis(u, pa) ? PTE_W : 0ULL) | flaga_nx;\n}", "return PTE_P | PTE_W | flaga_nx;\n}"),
    ("S4-zapisywalny-alias-rodata", OJ,
     "return s ? (s->uprawnienia & MASKA_UPRAWNIEN) : ODCZYT;", "return s ? ((s->uprawnienia | (s->uprawnienia & WYKONANIE ? 0 : ZAPIS)) & MASKA_UPRAWNIEN) : ODCZYT;"),
    ("S5-brak-strony-straznika-NULL", OJ,
     "    if (va < ROZMIAR_STRONY_4K) return {RodzajStrony::BRAK_NULL, 0};\n", ""),
    ("S6-wspolny-lisc-2M-nad-oknem", OJ,
     "    if (va_2m != 0 && region_przecina(va_2m, u.va_poczatek, u.va_koniec)) return {RodzajRegionu::TABLICA_4K, 0};\n", ""),
    ("S7-zla-translacja-fizyczna", OJ,
     "return {RodzajStrony::OKNO_OBRAZU, u.pa_poczatek + (va - u.va_poczatek)};",
     "return {RodzajStrony::OKNO_OBRAZU, u.pa_poczatek + (va - u.va_poczatek) + ROZMIAR_STRONY_4K};"),
    ("S8-mapowanie-dynamiczne-nadzorcy-wykonywalne", OJ, "    if (!user) *flagi |= flaga_nx;\n", ""),
    ("S9-brak-kontroli-ramek-przy-mapowaniu", OJ,
     "        if (!u || !ramka_dopuszcza_zapis(*u, pa)) return false;\n", ""),
    ("S10-tozsamosc-wykonywalna", OJ,
     "return PTE_P | (ramka_dopuszcza_zapis(u, p.pa) ? PTE_W : 0ULL) | flaga_nx | flagi_mmio_apic(p.pa);",
     "return PTE_P | (ramka_dopuszcza_zapis(u, p.pa) ? PTE_W : 0ULL) | flagi_mmio_apic(p.pa);"),
    ("S11-lisc-2M-bez-NX", OJ, "PTE_P | PTE_W | PDE_PS | flaga_nx | flagi_mmio_apic(plan.pa_2m);", "PTE_P | PTE_W | PDE_PS | flagi_mmio_apic(plan.pa_2m);"),
    ("S12-brak-planu-PGE-w-przejsciu", "rozruch/brb/wspolne/srodowisko_przejscia.cpp",
     "    p.przelacz_pge = (s.cr4 & CR4_PGE) != 0;", "    p.przelacz_pge = false;"),
]
CELE_4CS = ["test-4cs-wx-host", "test-r1a-pamiec-host", "test-r1b-wejscie-host"]

# ---- Faza 4C-S2: ramki kodu aplikacji (jadro/mm/ramki_kodu.h, vmm_zakres.h) + integracja loadera (jadro/fs/loader.cpp).
RK = "jadro/mm/ramki_kodu.h"
LD = "jadro/fs/loader.cpp"
MUTANTY_4CS2 = [
    ("kontrola", RK, "namespace RamkiKodu {", "namespace RamkiKodu {"),
    ("K1-brak-ochrony-HHDM", RK, "        *h &= ~PTE_W;\n    }\n    for", "    }\n    for"),
    ("K2-brak-ochrony-tozsamosci", RK, "        if (t && alias_tozsamosci(*t, pa)) *t &= ~PTE_W;\n", ""),
    ("K3-brak-ochrony-mapowan-dynamicznych", RK,
     "    case Stan::ZAPIECZETOWANA: return user && wykonanie && !zapis;", "    case Stan::ZAPIECZETOWANA: return true;"),
    ("K4-wczesna-publikacja-X-polityka", RK,
     "    case Stan::ZWYKLA: return !(user && wykonanie);", "    case Stan::ZWYKLA: return true;"),
    ("K5-wczesne-przywrocenie-zapisu", RK, "    if (odwolania_z_bajtu(*b) != 0) return Wynik::ODWOLANIA;\n", ""),
    ("K6-brak-uniewaznienia-TLB", RK,
     "    o.uniewaznij(o.va_hhdm(pa));\n    o.uniewaznij(pa);\n    // Weryfikacja", "    // Weryfikacja"),
    ("K7-zle-liczenie-odwolan-wspoldzielonych", RK,
     "    *b = bajt(Stan::ZAPIECZETOWANA, static_cast<uint8_t>(n - 1));", "    *b = bajt(Stan::ZAPIECZETOWANA, 0);"),
    ("K8-sprzatanie-bez-przywrocenia-tozsamosci", RK,
     "        if (t && !duza && alias_tozsamosci(*t, pa)) *t |= PTE_W;\n    }\n    uint64_t* h = o.lisc_hhdm(pa);\n    const bool ok",
     "    }\n    uint64_t* h = o.lisc_hhdm(pa);\n    const bool ok"),
    ("K9-nieaktualny-stan-po-ponownym-uzyciu", RK,
     "    *b = bajt(Stan::ZWYKLA, 0);\n    ++m.st.odpieczetowania;", "    *b = bajt(Stan::ZWYKLA, 1);\n    ++m.st.odpieczetowania;"),
    # K10: wzorzec dostosowany do warunku po K15 (2026-12-03) - ta sama mutacja (wycofanie aliasow pominiete).
    ("K10-niepelne-wycofanie", RK,
     "        if ((!przywroc_aliasy_rw(o, pa) && wynik != Wynik::HHDM) || wynik == Wynik::ALIAS_OBCY) {",
     "        if ((!true && wynik != Wynik::HHDM) || wynik == Wynik::ALIAS_OBCY) {"),
    ("K11-rozbicie-bez-PAT", "jadro/mm/vmm_zakres.h", "    if (stary & PAT_LISCIA_2M) flagi |= PAT_LISCIA_4K;\n", ""),
    ("K12-rozbicie-bez-NX", "jadro/mm/vmm_zakres.h",
     "    uint64_t flagi = stary & maska_zachowanych & ~PTE_DUZY;",
     "    uint64_t flagi = stary & maska_zachowanych & ~PTE_DUZY & ~(1ULL << 63);"),
    ("K13-aktywacja-bez-rozbicia-tozsamosci", RK,
     "    for (size_t i = 0; i < n; ++i)\n        if (!o.rozbij_tozsamosc(i, baza)) return Wynik::ALOKACJA;\n", ""),
    ("K14-bez-weryfikacji", RK,
     "    if (wynik == Wynik::OK) {\n        h = o.lisc_hhdm(pa);", "    if (false) {\n        h = o.lisc_hhdm(pa);"),
    ("K15-pieczec-nadpisuje-uzytkownika", RK,
     "    return (e & PTE_P) && !(e & PTE_U) && (e & MASKA_ADRESU) == pa;", "    return (e & PTE_P) && (e & MASKA_ADRESU) == pa;"),
    # Faza 4C-S2-K15 (2026-12-03): odmowa i kwarantanna przy obcym lisciu U tej ramki pod VA == PA. Historyczny K15
    # (wyzej, bez zmian) nadal jest uruchamiany; ponizsze mutanty celuja w nowe niezmienniki.
    ("K15a-bez-kontroli-wlasnosci-przed-zmiana", RK,
     "    // K15: kontrola wlasnosci PRZED jakakolwiek zmiana uprawnien - obcy lisc ramki = odmowa i kwarantanna.\n"
     "    if (jest_obcy_lisc(o, pa)) {", "    if (false) {"),
    ("K15b-obcy-alias-bez-kwarantanny", RK,
     "        *b = bajt(Stan::KWARANTANNA, 0);\n        ++m.st.kwarantanna;\n        ++m.st.porazki_pieczetowania;\n"
     "        return Wynik::ALIAS_OBCY;",
     "        *b = bajt(Stan::INICJALIZACJA, 0);\n        ++m.st.kwarantanna;\n        ++m.st.porazki_pieczetowania;\n"
     "        return Wynik::ALIAS_OBCY;"),
    ("K15c-weryfikacja-bez-obcego-aliasu", RK,
     "            else if (t && obcy_lisc_ramki(*t, pa)) wynik = Wynik::ALIAS_OBCY;   // K15: pojawil sie w trakcie\n", ""),
    ("K15d-wycofanie-obcego-do-inicjalizacji", RK, " || wynik == Wynik::ALIAS_OBCY) {", ") {"),
    ("K15e-odpieczetowanie-bez-kontroli-wlasnosci", RK,
     "    if (jest_obcy_lisc(o, pa)) {\n        *b = bajt(Stan::KWARANTANNA, 0);\n        ++m.st.kwarantanna;\n"
     "        if (m.st.zapieczetowane_teraz)",
     "    if (false) {\n        *b = bajt(Stan::KWARANTANNA, 0);\n        ++m.st.kwarantanna;\n"
     "        if (m.st.zapieczetowane_teraz)"),
    ("K15f-obcy-lisc-bez-porownania-adresu", RK,
     "    return (e & PTE_P) && (e & PTE_U) && (e & MASKA_ADRESU) == pa;", "    return (e & PTE_P) && (e & PTE_U);"),
    ("K15g-obcy-tylko-gdy-zapisywalny", RK,
     "    return (e & PTE_P) && (e & PTE_U) && (e & MASKA_ADRESU) == pa;",
     "    return (e & PTE_P) && (e & PTE_U) && (e & PTE_W) && (e & MASKA_ADRESU) == pa;"),
    # Integracja loadera: test hosta loadera (prawdziwy loader.cpp, atrapa strefy z produkcyjna polityka).
    ("L0-kontrola-loadera", LD, "static bool mapuj_segment_v2(", "static bool mapuj_segment_v2("),
    ("L1-loader-mapowanie-przed-pieczecia", LD,
     "        if (kod && !VmmZapieczetujRamkeKodu(frame)) { zwolnij(frame); return false; }\n"
     "        if (!VmmMapujStroneBurV2WPrzestrzeni(pml4, reinterpret_cast<void*>(va+off), frame, flags)) {\n"
     "            zwolnij(frame); return false;\n        }",
     "        if (!VmmMapujStroneBurV2WPrzestrzeni(pml4, reinterpret_cast<void*>(va+off), frame, flags)) {\n"
     "            zwolnij(frame); return false;\n        }\n"
     "        if (kod && !VmmZapieczetujRamkeKodu(frame)) { zwolnij(frame); return false; }"),
    ("L2-loader-kod-ze-zwyklej-ramki", LD,
     "        void* frame = kod ? VmmZaalokujRamkeKodu() : ZaalokujRamke();", "        void* frame = ZaalokujRamke();"),
    ("L3-loader-blad-zwalnia-ramke-kodu-do-PMM", LD,
     "        if (kod) (void)VmmZwolnijRamkeKodu(r);\n        else ZwolnijRamke(r);\n    };\n    uint32_t next",
     "        ZwolnijRamke(r);\n    };\n    uint32_t next"),
    ("L4-loader-v1-bez-pieczeci", LD,
     "        if (wykonuj && !VmmZapieczetujRamkeKodu(ramka)) {\n            zwolnij(ramka);\n            return false;\n        }\n", ""),
]
CELE_4CS2 = ["test-4cs2-ramki-kodu-host", "test-4cs-wx-host"]

# Faza 5: parser BRB.CFG (rozruch/brb/wspolne/konfiguracja.cpp); wyrocznia: test-brb-konfiguracja (ASan/UBSan).
KF = "rozruch/brb/wspolne/konfiguracja.cpp"
MUTANTY_5 = [
    ("kontrola", KF, "namespace brb {", "namespace brb {"),
    ("P1-brak-kontroli-kropkakropka", KF, "        if (dl == 2 && s[i] == '.' && s[i + 1] == '.') return false;\n", ""),
    ("P2-brak-prefiksu-boot", KF, "if (n == 0 || n > CFG_MAKS_SCIEZKA || !zaczyna(s, n, PREFIKS_SCIEZKI)) return false;",
     "if (n == 0 || n > CFG_MAKS_SCIEZKA) return false;"),
    # Faza 6: parser przepisany (podzbior Fazy 5 + pelna gramatyka) - wzorce P3/P4/P8/P11 dla obu sciezek.
    ("P3-limit-modulow-off-by-one", KF, "if (e.liczba_modulow >= LICZBA_MODULOW_FAZY5)", "if (e.liczba_modulow > LICZBA_MODULOW_FAZY5)"),
    ("P3b-limit-modulow-pelny-off-by-one", KF, "if (e.liczba_modulow >= MODULY_MAKS)", "if (e.liczba_modulow > MODULY_MAKS)"),
    ("P4-samotny-CR-dozwolony", KF, "if (c == '\\n' || (c >= 0x20 && c <= 0x7E)) continue;\n        if (c == '\\r' && i + 1 < n && t[i + 1] == '\\n') continue;",
     "if (c == '\\n' || (c >= 0x20 && c <= 0x7E)) continue;\n        if (c == '\\r') continue;"),
    ("P4b-samotny-CR-pelny", KF, "c >= 0x80) continue;\n        if (c == '\\r' && i + 1 < n && t[i + 1] == '\\n') continue;",
     "c >= 0x80) continue;\n        if (c == '\\r') continue;"),
    ("P5-powtorzony-klucz-jadro", KF, "            if (jest_jadro) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, wiersz);\n", ""),
    ("P6-stan-czesciowy-po-bledzie", KF, "    konfiguracja_wbudowana(wy);\n    return WynikKonfiguracji{b, wiersz};",
     "    return WynikKonfiguracji{b, wiersz};"),
    ("P7-parametr-bez-prefiksu", KF, "        if (!zaczyna(t, dl, PREFIKS_PARAMETRU)) return BladKonfiguracji::ParametrNiedozwolony;\n", ""),
    ("P8-limit-rozmiaru-pliku", KF, "if (n > CFG_FAZA5_MAKS_ROZMIAR) return", "if (n > CFG_FAZA5_MAKS_ROZMIAR * 2) return"),
    ("P8b-limit-rozmiaru-pelny", KF, "if (rozmiar > CFG_MAKS_ROZMIAR_PLIKU) return", "if (rozmiar > CFG_MAKS_ROZMIAR_PLIKU * 2) return"),
    # Faza 6-R: usuniecie kontroli pelnego rozmiaru (uint64_t) przed zawezeniem do uint32_t - rozmiar 2^32 + k parsowalby k B.
    ("P8c-bez-limitu-przed-zawezeniem", KF, "if (rozmiar > CFG_MAKS_ROZMIAR_PLIKU) return", "if (false) return"),
    ("P9-wersja-nie-pierwsza", KF,
     "        if (!jest_wersja && !rowne(klucz, nk, \"wersja\")) return porazka(wy, BladKonfiguracji::WersjaNiePierwsza, wiersz);\n", ""),
    ("P10-powtorzona-etykieta", KF, "                    return porazka(wy, BladKonfiguracji::EtykietaPowtorzona, wiersz);",
     "                    {}"),
    ("P11-brak-limitu-wiersza", KF, "if (k - *i > maks) { *za_dlugi = true; return true; }", "if (false) { *za_dlugi = true; return true; }"),
    ("P12-powtorzony-parametr", KF, "            if (same) return BladKonfiguracji::ParametrPowtorzony;\n", ""),
]
CELE_5 = ["test-brb-konfiguracja"]

# Faza 6: czytnik ISO 9660 (I), tozsamosc nosnika / Block I/O (B), pelny parser BRB.CFG i polityka (C).
IS = "rozruch/brb/wspolne/iso9660.cpp"
BI = "rozruch/brb/uefi/blok_iso.cpp"
MUTANTY_6 = [
    ("kontrola", IS, "namespace brb {", "namespace brb {"),
    ("I1-bez-pol-dwukierunkowych", IS, "bool dw32(const uint8_t* p, uint32_t* w) { *w = le32(p); return be32(p + 4) == *w; }",
     "bool dw32(const uint8_t* p, uint32_t* w) { *w = le32(p); return true; }"),
    ("I2-multi-extent-przyjety", IS, "    if (fl & 0x80) return BladIso::MultiExtent;\n", ""),
    ("I3-rekord-przez-granice-sektora", IS, "    if (n > dostepne) return BladIso::RekordPrzekraczaSektor;\n", ""),
    ("I4-extent-poza-woluminem", IS, "    if (koniec > woluminu) { *b = BladIso::ZakresPozaWoluminem; return false; }\n", ""),
    ("I5-niejednoznacznosc-przyjeta", IS, "                if (++trafienia > 1) return BladIso::NazwaNiejednoznaczna;", "                ++trafienia;"),
    ("I6-przeplot-przyjety", IS, "    if (r[26] != 0 || r[27] != 0) return BladIso::Przeplot;\n", ""),
    ("I7-dowolny-rozmiar-bloku", IS, "        if (blok != ISO_SEKTOR) return BladIso::RozmiarBloku;\n", ""),
    ("I8-wolumin-wiekszy-od-nosnika", IS, " || rozmiar_wol > u.sektory_nosnika) return BladIso::RozmiarWoluminu;", ") return BladIso::RozmiarWoluminu;"),
    ("I9-bez-limitu-glebokosci-przejscia", IS, "        if (++glebokosc > ISO_MAKS_GLEBOKOSC) return BladIso::ZbytGleboko;\n", ""),
    ("I10-kropka-wskazuje-inny-katalog", IS, "                if (numer == 0 && (r.lba != kat_lba || r.rozmiar != kat_rozmiar)) return BladIso::BrakKropek;\n", ""),
    ("I11-ogon-sektora-niezerowany", IS, "    for (uint64_t k = p.rozmiar; k < sektory * ISO_SEKTOR; ++k) bufor[k] = 0;\n", ""),
    ("I12-porownanie-z-wielkoscia-liter", IS, "        if (wielka(a[i]) != wielka(b[i])) return false;", "        if (a[i] != b[i]) return false;"),
    ("B1-rodzic-po-prefiksie", BI, "    if (reinterpret_cast<UINT8*>(reszta) != g_sciezka_rodzica + poprzedni || !koniec(reszta))", "    if (false)"),
    ("B2-bez-kontroli-el-torito", BI, "    if (!el_torito_zgodny(*n, log))", "    if (false)"),
    ("B3-bez-kontroli-media-id", BI, "    if (!m->MediaPresent || m->MediaId != n->media_id) {", "    if (!m->MediaPresent) {"),
    ("B4-odczyt-poza-last-block", BI, "    if (blok + bloki < blok || blok + bloki - 1 > n->ostatni_blok) return BladIso::ZakresPozaWoluminem;\n", ""),
    ("B5-partycja-logiczna-jako-rodzic", BI, "    if (m->LogicalPartition) return porazka(n, BladNosnika::PartycjaLogiczna, log, \"rodzic jest partycja, nie nosnikiem\");\n", ""),
    ("B6-bez-wymogu-wezla-cdrom", BI, "    if (cd->Type != EFI_DP_TYP_MEDIA || cd->SubType != EFI_DP_PODTYP_CDROM || dlugosc_wezla(cd) != sizeof(EFI_CDROM_DEVICE_PATH))", "    if (false)"),
    ("C1-bez-listy-dozwolonych", KF, "        if (!parametr_dozwolony(t, r, dl, maska)) return BladKonfiguracji::ParametrNiedozwolony;\n", ""),
    ("C2-instalator-bez-install", KF, "            if ((e.rodzaj == RodzajWpisu::Instalator) != instalacja)", "            if (false)"),
    ("C3-dowolny-modul-opcjonalny", KF, "        if (!m.wymagany && !opcjonalny_dozwolony(m.etykieta)) return BladKonfiguracji::ModulPolityka;\n", ""),
    ("C4-bez-wymaganych-zasobow-live", KF, "    if (!ustawienia || !czcionka) return BladKonfiguracji::ModulPolityka;\n", ""),
    ("C5-surogaty-utf8", KF, " || (cp >= 0xD800 && cp <= 0xDFFF)) return -1;", ") return -1;"),
    ("C6-domyslny-akcja", KF, "    if (!wpis_uruchamia_jadro(wy->wpisy[dom].rodzaj)) return porazka(wy, BladKonfiguracji::DomyslnyNiepoprawny, wiersz_domyslny);\n", ""),
    ("C7-diagnostyczny-w-zwyklym-brb", KF, "                return porazka(wy, BladKonfiguracji::RodzajNieobslugiwany, nr);   // wylacznie wariant diagnostyczny", "                e.rodzaj = RodzajWpisu::Diagnostyczny;"),
    ("C8-limit-wpisow-off-by-one", KF, "if (wy->liczba_wpisow >= CFG_MAKS_WPISOW)", "if (wy->liczba_wpisow > CFG_MAKS_WPISOW)"),
    ("C9-hash-w-wartosci", KF, "if (wart[q] == '\"' || wart[q] == '#') return porazka(wy, BladKonfiguracji::CudzyslowNiepoprawny, nr);", "if (wart[q] == '\"') return porazka(wy, BladKonfiguracji::CudzyslowNiepoprawny, nr);"),
    ("C10-pola-w-akcjach", KF, "        if (!uruchamia && (w_jadro || w_param || e.liczba_modulow))", "        if (false)"),
]
CELE_6 = ["test-brb-iso9660", "test-brb-blok-iso", "test-brb-konfiguracja"]
ZMIENNE_6 = ["BRB_FUZZ_ISO=20000", "BRB_FUZZ_CFG=20000"]
CELE_4CS_BRB = ["test-brb-4b"]   # S12 (plan TLB w przejsciu BRB) testuje test-brb-4b


def polecenia_celu(cel, zmienne=()):
    """Polecenia make -n -B celu: (kompilacje, uruchomienia). Wynik kompilacji i jego uruchomienie - WZGLEDNE
    (kopia mutanta w katalogu tymczasowym, nigdy plik drzewa roboczego); pliki danych .brb-build - bezwzgledne."""
    out = subprocess.run(["make", "-n", "-B", cel, *zmienne], cwd=R, capture_output=True, text=True).stdout.replace("\\\n", " ")
    linie = [l.strip() for l in out.splitlines() if l.strip()]
    wyjscia = []
    for l in linie:
        m = re.search(r"-o (\S+)", l) if l.startswith("g++") else None
        if m:
            wyjscia.append(m.group(1))
    komp, uruch = [], []
    for l in linie:
        if l.startswith(("mkdir", "python3", "@")):
            continue
        for w in wyjscia:   # wynik kompilacji: znacznik sciezki wzglednej (./), wylaczony z zamiany ponizej
            l = l.replace(w, "./" + w)
        l = re.sub(r"(?<![\w/])\.brb-build/", R + "/.brb-build/", l)
        if l.startswith("g++"):
            m = re.search(r"-o (\S+)", l)
            l = l.replace("-Werror", "-w")
            l = re.sub(r" -I(?!\.(\s|$))(\S+)", lambda mm: " -I" + (mm.group(2) if mm.group(2).startswith("/") else os.path.join(R, mm.group(2))), l)
            komp.append((l, m.group(1)))
        else:
            uruch.append(l)
    for l, w in komp:
        assert w.startswith("./") and R not in w, "wynik kompilacji musi byc wzgledny: " + w
    return komp, uruch


def uruchom_mutant_4cs(nazwa, podmiany, cele, limit, praca, zmienne=()):
    d = tempfile.mkdtemp(prefix=nazwa + "-", dir=praca)
    log = []
    try:
        for kat in ("rozruch/brb", "jadro/mm", "jadro/arch"):
            shutil.copytree(os.path.join(R, kat), os.path.join(d, kat))
        os.makedirs(os.path.join(d, "testy"))
        for p in ("test_4cs_wx_host.cpp", "test_r1a_pamiec_host.cpp", "test_r1b_wejscie_host.cpp", "brb_elf_fixture.h",
                  "test_4cs2_ramki_kodu_host.cpp", "test_brb_konfiguracja.cpp", "test_brb_iso9660.cpp",
                  "test_brb_blok_iso.cpp",
                  "test_brb_4b.cpp", "test_brb_4b_e2e.inc", "test_brb_4c.inc", "test_brb_4c_e2e.inc"):
            shutil.copy2(os.path.join(R, "testy", p), os.path.join(d, "testy", p))
        for plik, stary, nowy in podmiany:
            cel = os.path.join(d, plik)
            tekst = open(cel).read()
            if tekst.count(stary) != 1:
                return "INFRASTRUKTURA", "wzorzec w %s wystepuje %d razy" % (plik, tekst.count(stary))
            open(cel, "w").write(tekst.replace(stary, nowy))
        env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1", UBSAN_OPTIONS="halt_on_error=1")
        fail = 0
        san = False
        for c in cele:
            komp, uruch = polecenia_celu(c, zmienne)
            for linia, wyjscie in komp:
                os.makedirs(os.path.join(d, os.path.dirname(wyjscie) or "."), exist_ok=True)
                k = subprocess.run(linia, shell=True, cwd=d, capture_output=True, text=True)
                if k.returncode != 0:
                    return "KOMPILACJA", c + ": " + "; ".join([x for x in k.stderr.splitlines() if "error" in x][:2])
            for linia in uruch:
                p = subprocess.Popen(linia, shell=True, cwd=d, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                     env=env, start_new_session=True)
                try:
                    wyj, _ = p.communicate(timeout=limit)
                except subprocess.TimeoutExpired:
                    os.killpg(p.pid, signal.SIGKILL)
                    p.communicate()
                    return "TIMEOUT", c
                t = wyj.decode(errors="replace")
                log.append(t)
                fail += sum(1 for l in t.splitlines() if l.startswith("FAIL"))
                san |= bool(SAN.search(t))
                if p.returncode != 0 and not fail and not SAN.search(t):
                    return "INFRASTRUKTURA", c + ": kod %d bez FAIL" % p.returncode
        open(os.path.join(praca, nazwa + ".log"), "w").write("\n".join(log))
        if san:
            return "WYKRYTY_SANITIZER", "FAIL %d" % fail
        if fail:
            return "WYKRYTY_ASERCJA", "%d FAIL" % fail
        return "PRZEZYL", ""
    finally:
        shutil.rmtree(d, ignore_errors=True)


def uruchom_mutant_loadera(nazwa, podmiany, limit, praca):
    """4C-S2: mutant loader.cpp sprawdzany testem hosta loadera (testy/test_dzwieku_loader.cpp: prawdziwy loader, atrapa
    strefy kodu z produkcyjna polityka RamkiKodu). Kopia jadra/sterownikow w katalogu tymczasowym; pliki .inc
    wygenerowane z NIEZMIENIONEGO drzewa (make test-dzwieku-repair) sa kopiowane tylko do odczytu."""
    d = tempfile.mkdtemp(prefix=nazwa + "-", dir=praca)
    try:
        for kat in ("jadro", "sterowniki"):
            shutil.copytree(os.path.join(R, kat), os.path.join(d, kat), ignore=shutil.ignore_patterns("*.o", "*.su"))
        for plik in os.listdir(R):   # naglowki z korzenia repozytorium (np. entropia.h, uklad_procesu.h)
            if plik.endswith(".h") and os.path.isfile(os.path.join(R, plik)):
                shutil.copy2(os.path.join(R, plik), os.path.join(d, plik))
        os.makedirs(os.path.join(d, "testy"))
        shutil.copy2(os.path.join(R, "testy/test_dzwieku_loader.cpp"), os.path.join(d, "testy"))
        shutil.copytree(os.path.join(R, ".hda-test/repair"), os.path.join(d, ".hda-test/repair"),
                        ignore=shutil.ignore_patterns("*.ppm", "loader-*", "gui", "hda-bws", "*.log", "*.bur"))
        for plik, stary, nowy in podmiany:
            cel = os.path.join(d, plik)
            tekst = open(cel).read()
            if tekst.count(stary) != 1:
                return "INFRASTRUKTURA", "wzorzec w %s wystepuje %d razy" % (plik, tekst.count(stary))
            open(cel, "w").write(tekst.replace(stary, nowy))
        inc = ["-I.", "-Ijadro/arch", "-Ijadro/mm", "-Ijadro/fs", "-Ijadro/bws", "-Ijadro/gui", "-Ijadro/siec",
               "-Ijadro/aktualizacja", "-Ijadro/diag", "-Ijadro/rdzen", "-Isterowniki/pci", "-Isterowniki/virtio",
               "-Isterowniki/czas", "-Isterowniki/platforma", "-Isterowniki/magazyn", "-Isterowniki/grafika",
               "-Isterowniki/siec", "-Isterowniki/wejscie", "-Isterowniki"]
        kom = ["g++", "-std=c++17", "-O1", "-g", "-w", "-fno-omit-frame-pointer", "-fno-pie", "-no-pie",
               "-ffunction-sections", "-fdata-sections", "-fsanitize=address,undefined", "-Wl,--gc-sections"] + inc + [
               "-DBURSZTYN_LOADER_RUNTIME_HOST_TEST", "-DBURSZTYN_PSF_HOST_TEST", "-DBURSZTYNDIAGTESTDZWIEKU=0",
               "jadro/fs/loader.cpp", "jadro/fs/storage_format.cpp", "testy/test_dzwieku_loader.cpp", "-o", "./loader-mutant"]
        k = subprocess.run(kom, cwd=d, capture_output=True, text=True)
        if k.returncode != 0:
            return "KOMPILACJA", "; ".join([x for x in k.stderr.splitlines() if "error" in x][:2])
        env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1", UBSAN_OPTIONS="halt_on_error=1")
        p = subprocess.Popen(["./loader-mutant", os.path.join(R, "narzedzia/fixtures/bur_v1_legacy/aktualizacje.bin"),
                              os.path.join(R, "test_dzwieku.bin")], cwd=d, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, env=env, start_new_session=True)
        try:
            wyj, _ = p.communicate(timeout=limit)
        except subprocess.TimeoutExpired:
            os.killpg(p.pid, signal.SIGKILL)
            p.communicate()
            return "TIMEOUT", "loader"
        t = wyj.decode(errors="replace")
        open(os.path.join(praca, nazwa + ".log"), "w").write(t)
        fail = sum(1 for l in t.splitlines() if l.startswith("FAIL") or " FAIL " in l or l.startswith("CHECK"))
        if SAN.search(t):
            return "WYKRYTY_SANITIZER", "FAIL %d" % fail
        if fail:
            return "WYKRYTY_ASERCJA", "%d FAIL" % fail
        if p.returncode != 0:
            return "INFRASTRUKTURA", "kod %d bez FAIL" % p.returncode
        return "PRZEZYL", ""
    finally:
        shutil.rmtree(d, ignore_errors=True)


SAN = re.compile(r"ERROR: AddressSanitizer|runtime error:|ERROR: LeakSanitizer|UndefinedBehaviorSanitizer")


def sha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def drzewo_sha():
    wynik = {}
    for kat in ("rozruch/brb", "jadro/mm", "jadro/arch", "jadro/fs", "testy"):
        for d, _, pliki in os.walk(os.path.join(R, kat)):
            for p in pliki:
                if p.endswith((".cpp", ".h", ".inc", ".S", ".asm")):
                    q = os.path.join(d, p)
                    wynik[os.path.relpath(q, R)] = sha(q)
    return wynik


def polecenie_kompilacji():
    out = subprocess.run(["make", "-n", "-B", ".brb-build/host/test-brb-4b"], cwd=R, capture_output=True, text=True)
    linie = out.stdout.replace("\\\n", " ").splitlines()
    cmd = next((l for l in linie if l.startswith("g++") and "test_brb_4b.cpp" in l), None)
    if not cmd:
        raise RuntimeError("nie znaleziono polecenia kompilacji test-brb-4b w make -n")
    cmd = cmd.replace("-Werror", "-w").replace("-o .brb-build/host/test-brb-4b", "-o test-mutant")
    # Sciezki -I wzgledne -> bezwzgledne do drzewa (poza "-I." = kopia mutanta, przeszukiwana pierwsza).
    cmd = re.sub(r" -I(?!\.(\s|$))(\S+)", lambda m: " -I" + os.path.join(R, m.group(2)), cmd)
    return cmd


def argumenty_testu():
    args = [JADRO]
    for s in SYMBOLE:
        out = subprocess.run(["x86_64-linux-gnu-nm", JADRO_ELF], capture_output=True, text=True).stdout
        v = next((l.split()[0] for l in out.splitlines() if l.split()[-1:] == [s]), None)
        if v is None:
            raise RuntimeError("brak symbolu " + s)
        args.append(v)
    return args


def uruchom_mutant(nazwa, podmiany, cmd, args, limit, praca):
    d = tempfile.mkdtemp(prefix=nazwa + "-", dir=praca)
    try:
        for kat in ("rozruch/brb", "jadro/mm", "jadro/arch"):
            shutil.copytree(os.path.join(R, kat), os.path.join(d, kat))
        os.makedirs(os.path.join(d, "testy"))
        for p in ("test_brb_4b.cpp", "test_brb_4b_e2e.inc", "test_brb_4c.inc", "test_brb_4c_e2e.inc", "brb_elf_fixture.h"):
            shutil.copy2(os.path.join(R, "testy", p), os.path.join(d, "testy", p))
        for plik, stary, nowy in podmiany:
            cel = os.path.join(d, plik)
            tekst = open(cel).read()
            if tekst.count(stary) != 1:
                return "INFRASTRUKTURA", "wzorzec w %s wystepuje %d razy" % (plik, tekst.count(stary))
            open(cel, "w").write(tekst.replace(stary, nowy))
        k = subprocess.run(cmd, shell=True, cwd=d, capture_output=True, text=True)
        if k.returncode != 0:
            bl = [l for l in k.stderr.splitlines() if "error" in l][:2]
            return "KOMPILACJA", "; ".join(bl)
        env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1", UBSAN_OPTIONS="halt_on_error=1")
        p = subprocess.Popen(["./test-mutant"] + args, cwd=d, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             env=env, start_new_session=True)
        try:
            wyj, _ = p.communicate(timeout=limit)
        except subprocess.TimeoutExpired:
            os.killpg(p.pid, signal.SIGKILL)   # cala grupa: brak osieroconych procesow
            wyj, _ = p.communicate()
            t = wyj.decode(errors="replace")
            return "TIMEOUT", "po %d s; FAIL przed: %d; ostatnia: %s" % (
                limit, t.count("\nFAIL"), (t.strip().splitlines() or [""])[-1])
        t = wyj.decode(errors="replace")
        open(os.path.join(praca, nazwa + ".log"), "w").write(t)
        fail = sum(1 for l in t.splitlines() if l.startswith("FAIL"))
        podsum = next((l for l in reversed(t.splitlines()) if l.startswith("BRB 4B:")), "")
        if p.returncode == 0:
            return "PRZEZYL", podsum
        if SAN.search(t):
            return "WYKRYTY_SANITIZER", "kod %d; FAIL %d; %s" % (p.returncode, fail, podsum)
        if fail > 0:
            return "WYKRYTY_ASERCJA", "%d FAIL; %s" % (fail, podsum)
        return "INFRASTRUKTURA", "kod %d bez FAIL i bez raportu sanitizera" % p.returncode
    finally:
        shutil.rmtree(d, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tylko", default="")
    ap.add_argument("--limit", type=int, default=600)
    ap.add_argument("--raport", default="")
    ap.add_argument("--zestaw", choices=("4b", "4cs", "4cs2", "5", "6"), default="4b")
    a = ap.parse_args()
    wybrane = [m for m in MUTANTY if m[0] == "kontrola" or not a.tylko or m[0].split("-")[0] in a.tylko.split(",")]
    znacznik = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    raport = a.raport or os.path.join(R, ".brb-build/4b/mutanty-%s.txt" % znacznik)
    if os.path.exists(raport):
        sys.exit("raport juz istnieje (nie nadpisuje): " + raport)
    praca = os.path.join(R, ".brb-build/4b/mutanty-praca")
    os.makedirs(praca, exist_ok=True)
    sha_jadra = sha(JADRO)
    drzewo = drzewo_sha()
    if a.zestaw == "4cs":
        wybrane = [m for m in MUTANTY_4CS if m[0] == "kontrola" or not a.tylko or m[0].split("-")[0] in a.tylko.split(",")]
        cmd = args = None
    elif a.zestaw == "6":
        wybrane = [m for m in MUTANTY_6 if m[0] == "kontrola" or not a.tylko or m[0].split("-")[0] in a.tylko.split(",")]
        cmd = args = None
    elif a.zestaw == "5":
        wybrane = [m for m in MUTANTY_5 if m[0] == "kontrola" or not a.tylko or m[0].split("-")[0] in a.tylko.split(",")]
        cmd = args = None
    elif a.zestaw == "4cs2":
        wybrane = [m for m in MUTANTY_4CS2 if m[0] == "kontrola" or not a.tylko or m[0].split("-")[0] in a.tylko.split(",")]
        cmd = args = None
    else:
        cmd = polecenie_kompilacji()
        args = argumenty_testu()
    linie = ["# BRB 4B mutanty %s; limit %d s; jadro %s (dowiazania: %d)" % (
        znacznik, a.limit, sha_jadra, os.stat(JADRO).st_nlink)]
    print(linie[0], flush=True)
    for m in wybrane:
        nazwa = m[0]
        podmiany = m[1] if isinstance(m[1], list) else [(m[1], m[2], m[3])]
        if a.zestaw == "4cs":
            cele = CELE_4CS_BRB if podmiany[0][0].startswith("rozruch/") else CELE_4CS
            klasa, opis = uruchom_mutant_4cs(nazwa, podmiany, cele, a.limit, praca)
        elif a.zestaw == "4cs2" and podmiany[0][0] == LD:
            klasa, opis = uruchom_mutant_loadera(nazwa, podmiany, a.limit, praca)
        elif a.zestaw == "4cs2":
            klasa, opis = uruchom_mutant_4cs(nazwa, podmiany, CELE_4CS2, a.limit, praca)
        elif a.zestaw == "5":
            klasa, opis = uruchom_mutant_4cs(nazwa, podmiany, CELE_5, a.limit, praca, ZMIENNE_6)   # fuzz 1M tylko w regresji, nie per mutant
        elif a.zestaw == "6":
            klasa, opis = uruchom_mutant_4cs(nazwa, podmiany, CELE_6, a.limit, praca, ZMIENNE_6)
        else:
            klasa, opis = uruchom_mutant(nazwa, podmiany, cmd, args, a.limit, praca)
        linie.append("%s: %s %s" % (nazwa, klasa, opis))
        print(linie[-1], flush=True)
        if nazwa == "kontrola" and klasa != "PRZEZYL":
            linie.append("PRZERWANO: kontrola nie przeszla - wyniki mutantow bylyby niewiarygodne")
            break
    ok_j = sha(JADRO) == sha_jadra
    ok_d = drzewo_sha() == drzewo
    linie.append("jadro niezmienione: %s; zrodla drzewa roboczego niezmienione: %s" % (ok_j, ok_d))
    print(linie[-1])
    with open(raport, "x") as f:
        f.write("\n".join(linie) + "\n")
    print("raport:", raport, "; logi mutantow:", praca)
    return 0 if ok_j and ok_d else 1


if __name__ == "__main__":
    sys.exit(main())
