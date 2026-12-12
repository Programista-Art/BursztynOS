#!/usr/bin/env python3
"""6-S.5a-FAIL-PREP: nakladka diagnostyczna sciezek awaryjnych na IZOLOWANA kopie zrodel (git archive 48f0f8d).

    zastosuj_latke_f.py KATALOG --scenariusz FH1|FH4|FDMA

Jeden scenariusz na kopie (jedno wstrzykniecie, jedna przyczyna). Kazda kotwica musi wystapic DOKLADNIE raz, inaczej
blad i brak zmian w kolejnych plikach (zmiany sa liczone w pamieci, zapis dopiero po pomyslnym dopasowaniu wszystkich).
Do kopii trafiaja: pliki nakladki (narzedzia/fixtures/diag6s5a_f/*.h, *.inc) oraz wygenerowany diag6s5af_scenariusz.h.
Wynik: KATALOG/.diag6s5af.json (scenariusz, lista zmienionych plikow, sumy SHA-256 przed/po).
Nie dotyka repozytorium roboczego. Odmawia, gdy KATALOG jest repozytorium git albo juz nalozony.
"""
import argparse
import hashlib
import json
import pathlib
import shutil
import sys

TU = pathlib.Path(__file__).resolve().parent
NAKLADKA = 'narzedzia/fixtures/diag6s5a_f'
PLIKI_NAKLADKI = ('diag6s5af_wspolne.h', 'diag6s5af_vmm.inc', 'diag6s5af_pmm.inc', 'diag6s5af_virtio.inc',
                  'diag6s5af_kernel.inc')
SCENARIUSZE = {'FH1': 1, 'FH4': 4, 'FDMA': 7}
INC = '#include "' + NAKLADKA + '/'
WSPOLNE = INC + 'diag6s5af_wspolne.h"\n'

# ------------------------------------------------------------------------------------------------ kernel.cpp
K_DEF = ('/*\n * Faza R1B: dwa wejscia, jeden potok inicjalizacji.\n',
         WSPOLNE + INC + 'diag6s5af_kernel.inc"\n/*\n * Faza R1B: dwa wejscia, jeden potok inicjalizacji.\n')
K_START = ('    wypisz_log("System operacyjny gotowy!");\n#if BURSZTYN_DIAG_SHM_6S4\n',
           '    wypisz_log("System operacyjny gotowy!");\n'
           '    Diag6s5aF::g_oczekuje = true;   // 6-S.5a-FAIL-PREP, wylacznie wariant diagnostyczny\n'
           '#if BURSZTYN_DIAG_SHM_6S4\n')
# deklaracja przed pierwszym uzyciem (K_START lezy przed miejscem wlaczenia nakladki K_DEF)
K_DEKL = ('extern "C" bool system_potwierdz_gotowosc_pulpitu(int pid) {\n',
          'namespace Diag6s5aF { extern volatile bool g_oczekuje; }   // 6-S.5a-FAIL-PREP, definicja: diag6s5af_kernel.inc\n'
          'extern "C" bool system_potwierdz_gotowosc_pulpitu(int pid) {\n')
K_PETLA = ('            wypisz_log("[6S4-KVM] TESTY ZAKONCZONE");\n        }\n#endif\n',
           '            wypisz_log("[6S4-KVM] TESTY ZAKONCZONE");\n        }\n#endif\n'
           '        if (Diag6s5aF::g_oczekuje) {   // 6-S.5a-FAIL-PREP: scenariusz raz, bez ponowien\n'
           '            Diag6s5aF::g_oczekuje = false;\n'
           '            Diag6s5aF::czekaj_ms(5000);\n'
           '            Diag6s5aF::przebieg();\n'
           '            wypisz_log("[6S5A-F] SCENARIUSZ ZAKONCZONY");\n'
           '        }\n')

# ------------------------------------------------------------------------------------------------ vmm.cpp (FH1)
V_INC = ('struct OpsInicjalizacjiVmm {\n',
         WSPOLNE + INC + 'diag6s5af_vmm.inc"\nstruct OpsInicjalizacjiVmm {\n')
V_CR3 = ('    uint64_t czytaj_cr3() const { return odczytaj_cr3(); }\n'
         '    void zapisz_cr3(uint64_t pa) { zapisz_cr3_fizyczny(pa); }\n',
         '    uint64_t czytaj_cr3() const {\n'
         '        const uint64_t v = odczytaj_cr3();\n'
         '        diag6s5af_fh1_cr3(FH1_CR3_ODCZYTY, FH1_CR3_ODCZYT0, v);\n'
         '        return v;\n'
         '    }\n'
         '    void zapisz_cr3(uint64_t pa) { diag6s5af_fh1_cr3(FH1_CR3_ZAPISY, FH1_CR3_ZAPIS0, pa); zapisz_cr3_fizyczny(pa); }\n')
V_HHDM = ('        uint64_t* p = hhdm_walidacji_rozruchu(pa);\n        if (!p) return false;\n'
          '        const volatile uint64_t* v = p;\n        if (v[0] != st_pml4[0] ||\n',
          '        diag6s5af_fh1_licz(FH1_HHDM_PROBY);\n'
          '        uint64_t* p = hhdm_walidacji_rozruchu(pa);\n        if (!p) return false;\n'
          '        const volatile uint64_t* v = p;\n'
          '        if (v[0] != diag6s5af_fh1_oczekiwanie(st_pml4[0], v[0], st_pml4[VmmInicjalizacja::INDEKS_PML4_HHDM],\n'
          '                                               v[VmmInicjalizacja::INDEKS_PML4_HHDM], pa) ||\n')
V_OK = ('        pml4_hhdm = p;\n        return true;\n',
        '        pml4_hhdm = p;\n        g_diag6s5af_dowod.p[FH1_HHDM_WYNIK] = 1;\n        return true;\n')
V_WP = ('    void publikuj_wp() { wlacz_cr0_wp(); }\n',
        '    void publikuj_wp() { diag6s5af_fh1_licz(FH1_PUB_WP); wlacz_cr0_wp(); }\n')
V_STR = ('    void publikuj_straznika() { pmm_ustaw_straznika_zwalniania(straznik_zwalniania_ramek); }\n',
         '    void publikuj_straznika() { diag6s5af_fh1_licz(FH1_PUB_STRAZNIK); '
         'pmm_ustaw_straznika_zwalniania(straznik_zwalniania_ramek); }\n')
V_GOT = ('    void publikuj_gotowosc(uint64_t) {\n',
         '    void publikuj_gotowosc(uint64_t) {\n        diag6s5af_fh1_licz(FH1_PUB_GOTOWOSC);\n')
V_PMM = ('    void publikuj_hhdm_pmm() { PmmUstawDirectMapAktywny(); }\n',
         '    void publikuj_hhdm_pmm() { diag6s5af_fh1_licz(FH1_PUB_HHDM_PMM); PmmUstawDirectMapAktywny(); }\n')
V_ZGL = ('    void zglos_gotowosc(uint64_t pa) {\n',
         '    void zglos_gotowosc(uint64_t pa) {\n        diag6s5af_fh1_licz(FH1_ZGLOS_GOTOWOSC);\n')

# ------------------------------------------------------------------------------------------------ pmm.cpp (FH4, FDMA)
P_TOP = ('#include <stddef.h>\n', '#include <stddef.h>\n' + WSPOLNE)
P_ZER = ('\nnamespace {\n\nvoid zeruj_przez_hhdm(uint64_t adres, uint64_t bajty) {\n',
         '\nnamespace {\n\n' + INC + 'diag6s5af_pmm.inc"\n'
         'void zeruj_przez_hhdm(uint64_t adres, uint64_t bajty) {\n    diag6s5af_sanityzacja(adres, bajty);\n')
P_PRED = ('        [u](uint64_t pa) { return u != nullptr && ObrazJadra::ramka_dopuszcza_zapis(*u, pa); }, &bledna);\n',
          '        [u](uint64_t pa) {\n'
          '            return diag6s5af_fh4_zapis(pa, u != nullptr && ObrazJadra::ramka_dopuszcza_zapis(*u, pa));\n'
          '        }, &bledna);\n')
P_Z1 = ('WynikZwolnieniaRamki PmmZwolnijRamke(uint64_t adres) {\n',
        'WynikZwolnieniaRamki PmmZwolnijRamke(uint64_t adres) {\n    diag6s5af_wejscie_zwolnienia(adres, 1);\n')
P_ZN = ('WynikZwolnieniaRamki PmmZwolnijCiagleRamki(uint64_t adres, uint64_t liczba_ramek) {\n',
        'WynikZwolnieniaRamki PmmZwolnijCiagleRamki(uint64_t adres, uint64_t liczba_ramek) {\n'
        '    diag6s5af_wejscie_zwolnienia(adres, liczba_ramek);\n')

# ------------------------------------------------------------------------------------------------ virtio_pci.cpp (FDMA)
# virtio_pci.cpp: diag6s5af_virtio.inc sam dolacza naglowek wspolny (include jadra jest w galezi #else hosta).
G_GET = ('uint8_t virtio_pci_get_status(const VirtioPciDevice* dev) {\n'
         '    if (!dev || !dev->common_cfg) return 0;\n'
         '    const uint8_t s = virtio_read8(&dev->common_cfg->device_status);\n',
         INC + 'diag6s5af_virtio.inc"\n'
         'uint8_t virtio_pci_get_status(const VirtioPciDevice* dev) {\n'
         '    if (!dev || !dev->common_cfg) return 0;\n'
         '    const uint8_t s = virtio_read8(&dev->common_cfg->device_status);\n'
         '    {\n        uint8_t zastepczy = 0;\n'
         '        if (diag6s5af_status_maskowany(dev, s, &zastepczy)) return zastepczy;   // brak kasowania flagi DMA\n'
         '    }\n')
G_SET = ('void virtio_pci_set_status(VirtioPciDevice* dev, uint8_t status) {\n    if (!dev || !dev->common_cfg) return;\n',
         'void virtio_pci_set_status(VirtioPciDevice* dev, uint8_t status) {\n    if (!dev || !dev->common_cfg) return;\n'
         '    diag6s5af_zapis_statusu(dev, status);\n')

KERNEL = ('jadro/rdzen/kernel.cpp', (K_DEF, K_DEKL, K_START, K_PETLA))
PLAN = {
    'FH1': [('jadro/rdzen/kernel.cpp', (K_DEF,)),
            ('jadro/mm/vmm.cpp', (V_INC, V_CR3, V_HHDM, V_OK, V_WP, V_STR, V_GOT, V_PMM, V_ZGL))],
    'FH4': [KERNEL, ('jadro/mm/pmm.cpp', (P_TOP, P_ZER, P_PRED, P_Z1, P_ZN))],
    'FDMA': [KERNEL, ('jadro/mm/pmm.cpp', (P_TOP, P_ZER, P_Z1, P_ZN)),
             ('sterowniki/virtio/virtio_pci.cpp', (G_GET, G_SET))],
}


def sha(b):
    return hashlib.sha256(b).hexdigest()


def zastosuj_tekst(tekst, zmiany, nazwa):
    for i, (stary, nowy) in enumerate(zmiany):
        n = tekst.count(stary)
        if n != 1:
            raise ValueError(f'{nazwa}: kotwica {i} wystepuje {n} razy (wymagane 1): {stary[:70]!r}')
        tekst = tekst.replace(stary, nowy, 1)
    return tekst


def naglowek_scenariusza(scen):
    return ('#pragma once\n/* WYGENEROWANY przez zastosuj_latke_f.py - wylacznie kopia diagnostyczna 6-S.5a-FAIL-PREP. */\n'
            '#define BURSZTYN_DIAG_6S5A_F 1\n'
            f'#define BURSZTYN_DIAG_6S5A_F_SCENARIUSZ {SCENARIUSZE[scen]}\n')


def zastosuj(katalog, scen):
    kat = pathlib.Path(katalog).resolve()
    if scen not in PLAN:
        raise ValueError(f'nieznany scenariusz {scen}')
    if (kat / '.git').exists():
        raise ValueError('KATALOG jest repozytorium git - nakladka tylko na izolowana kopie')
    if (kat / '.diag6s5af.json').exists() or (kat / NAKLADKA).exists():
        raise ValueError('nakladka juz obecna w KATALOG')
    nowe = {}
    przed = {}
    for rel, zmiany in PLAN[scen]:
        b = (kat / rel).read_bytes()
        przed[rel] = sha(b)
        nowe[rel] = zastosuj_tekst(b.decode('utf-8'), zmiany, rel).encode('utf-8')
    for rel, b in nowe.items():
        (kat / rel).write_bytes(b)
    cel = kat / NAKLADKA
    cel.mkdir(parents=True)
    for p in PLIKI_NAKLADKI:
        shutil.copyfile(TU / p, cel / p)
    (cel / 'diag6s5af_scenariusz.h').write_text(naglowek_scenariusza(scen))
    wynik = {
        'scenariusz': scen, 'kod_scenariusza': SCENARIUSZE[scen],
        'zmienione': {rel: {'przed': przed[rel], 'po': sha(nowe[rel])} for rel in sorted(nowe)},
        'nakladka': {p: sha((cel / p).read_bytes()) for p in PLIKI_NAKLADKI + ('diag6s5af_scenariusz.h',)},
    }
    (kat / '.diag6s5af.json').write_text(json.dumps(wynik, indent=2, sort_keys=True) + '\n')
    return wynik


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    a.add_argument('katalog')
    a.add_argument('--scenariusz', required=True, choices=sorted(SCENARIUSZE))
    o = a.parse_args(argv)
    try:
        w = zastosuj(o.katalog, o.scenariusz)
    except (ValueError, OSError) as e:
        print(f'BLAD: {e}', file=sys.stderr)
        return 2
    print(json.dumps(w, indent=2, sort_keys=True))
    return 0


if __name__ == '__main__':
    sys.exit(main())
