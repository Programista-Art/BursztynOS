#!/usr/bin/env python3
"""Faza 6-S.5a-BOOT-SAFE-R: skupiona kampania mutacyjna R-A1 / R-B1 (host, sekwencyjnie, jeden kompilator naraz).

Kazdy mutant oslabia JEDNA wlasnosc w kodzie PRODUKCYJNYM zmienionym w BOOT-SAFE-R (wlasnosc_ramek.h, shm_obiekty.inc,
bufory_grafiki.cpp, dma.cpp, stos_jadra.cpp, vmm.cpp, pmm.cpp, sprzatanie_procesu.h, sterowniki). Silnik (lustro,
klasyfikacja, linia bazowa) z mutanty_boot_safe.py; repozytorium nietkniete.
Wyrocznie:
  R  testy/test_6s5a_boot_safe_r_host.cpp (g++-13, ASan/UBSan)     - wlasnosc_ramek.h, bufory_grafiki.cpp, dma.cpp
  C  testy/test_6s4_cykl_shm_host.cpp (g++-13, ASan/UBSan)         - SHM (F1/F2 + R-A1), zniszczenie, scheduler
  P  testy/test_r1a_pamiec_host.cpp + pmm.cpp (g++-13, ASan/UBSan) - produkcyjny PMM, R-B1
  T  testy/test_6s5a_boot_safe_r_struktura.py                      - integracja vmm.cpp / sterowniki / stos
  S  testy/test_6s5a_boot_safe_struktura.py                        - integracja BOOT-SAFE (S6b)
  K  skladnia jadra (x86_64-linux-gnu-g++-13 -fsyntax-only)        - tylko klasyfikacja NIEWAZNY
Klasyfikacja jak w mutanty_boot_safe.py: blad kompilacji, TIMEOUT i blad infrastruktury NIE sa wykryciem.
Uzycie: mutanty_boot_safe_r.py KATALOG_WYJSCIA [--tylko ID,...]
"""
import json
import pathlib
import shutil
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import mutanty_boot_safe as MB  # noqa: E402

WR = 'jadro/mm/wlasnosc_ramek.h'
SH = 'jadro/bws/shm_obiekty.inc'
GR = 'jadro/gui/bufory_grafiki.cpp'
DM = 'sterowniki/dma.cpp'
ST = 'jadro/mm/stos_jadra.cpp'
VM = 'jadro/mm/vmm.cpp'
PM = 'jadro/mm/pmm.cpp'
SP = 'jadro/bws/sprzatanie_procesu.h'
E1 = 'sterowniki/siec/e1000.cpp'
AH = 'sterowniki/magazyn/ahci.cpp'
HD = 'sterowniki/dzwiek/hda.cpp'
K_PLIKI = [VM, PM, GR, DM, ST, E1, AH, HD, 'jadro/bws/bws_nowoczesne.cpp']

# (id, plik, wzorzec, zamiana, wyrocznie, wlasnosc)
MUTANTY = [
    # ---------------- klasyfikacja i prymitywy (wlasnosc_ramek.h)
    ('WR1-zatrzymana-jako-zwolniona', WR, 'return w == WynikZwolnieniaRamki::ZWOLNIONA ? Skutek::ZWOLNIONA',
     'return (w == WynikZwolnieniaRamki::ZWOLNIONA || w == WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI) ? Skutek::ZWOLNIONA',
     'RCK', 'zachowana wlasnosc nie jest zwolnieniem'),
    ('WR2-niegotowy-jako-anomalia', WR, ' ||\n            w == WynikZwolnieniaRamki::PMM_NIEGOTOWY) ? Skutek::ZACHOWANA',
     ') ? Skutek::ZACHOWANA', 'RCK', 'PMM_NIEGOTOWY zachowuje wlasnosc'),
    ('WR3-odmowa-jako-anomalia', WR, ' || w == WynikZwolnieniaRamki::ODMOWA_STRAZNIKA ||', ' ||', 'RCK',
     'ODMOWA_STRAZNIKA zachowuje wlasnosc'),
    ('WR4-wskaznik-zawsze-zerowany', WR, 'if (s != Skutek::ZACHOWANA) ramka = nullptr;', 'ramka = nullptr;', 'RK',
     'wskaznik ramki zatrzymanej = jedyne metadane'),
    ('WR5-wskaznik-anomalia-zostaje', WR, 'if (s != Skutek::ZACHOWANA) ramka = nullptr;',
     'if (s == Skutek::ZWOLNIONA) ramka = nullptr;', 'RK', 'brak ponownego zwolnienia ramki nie-wlasnej'),
    ('WR6-bez-przywrocenia', WR, 'if (s == Skutek::ZACHOWANA && !o.przywroc(va, pa)) ++b.utracone_mapowania;', '', 'RK',
     'mapowanie ramki zatrzymanej przywrocone'),
    ('WR7-przywrocenie-anomalii', WR, 'if (s == Skutek::ZACHOWANA && !o.przywroc(va, pa))',
     'if (s != Skutek::ZWOLNIONA && !o.przywroc(va, pa))', 'RK', 'ramki anomalnej nie mapujemy ponownie'),
    ('WR8-calkowite-bez-anomalii', WR, 'bool calkowite() const { return zachowane == 0 && anomalie == 0; }',
     'bool calkowite() const { return zachowane == 0; }', 'RCK', 'anomalia blokuje zakonczenie obiektu'),
    ('WR9-lisc-nieprzywrocony', WR, 'if (s == Skutek::ZACHOWANA) { tabela[i] = wpis; zatrzymana = true; }',
     'if (s == Skutek::ZACHOWANA) { zatrzymana = true; }', 'RCK', 'lisc ramki zatrzymanej przywrocony'),
    ('WR10-lisc-nie-blokuje-tablicy', WR, 'if (s == Skutek::ZACHOWANA) { tabela[i] = wpis; zatrzymana = true; }',
     'if (s == Skutek::ZACHOWANA) { tabela[i] = wpis; }', 'RCK', 'tablica z lisciem zatrzymanym nie jest zwalniana'),
    ('WR11-rodzic-odpina-zatrzymane', WR, 'if (zniszcz_hierarchie(o, dziecko, poziom - 1, b)) tabela[i] = 0;\n        else zatrzymana = true;',
     'zniszcz_hierarchie(o, dziecko, poziom - 1, b);\n        tabela[i] = 0;', 'RCK', 'wpis rodzica zatrzymanej tablicy zostaje'),
    ('WR12-tablica-zatrzymana-jako-wolna', WR, 'return s != Skutek::ZACHOWANA;\n}', 'return true;\n}', 'RCK',
     'tablica nieprzyjeta przez PMM zostaje w rodzicu'),
    ('WR13-wpisy-jadra', WR, 'if (poziom == 4 && o.wpis_jadra(i)) continue;', '', 'RCK', 'poddrzewa jadra nietykalne'),
    ('WR14-rodzic-nie-odpina', WR, 'if (zniszcz_hierarchie(o, dziecko, poziom - 1, b)) tabela[i] = 0;',
     'if (zniszcz_hierarchie(o, dziecko, poziom - 1, b)) {}', 'RCK',
     'poddrzewo zwolnione odpiete (brak ponownego zwolnienia przy ponowieniu)'),
    # ---------------- SHM (shm_obiekty.inc)
    ('SH1-rozliczenie-przy-zatrzymaniu', SH, 'if (sk == WlasnoscRamek::Skutek::ZACHOWANA) { ++shm_ramki_zatrzymane; continue; }',
     'if (sk == WlasnoscRamek::Skutek::ZACHOWANA) { ++shm_ramki_zatrzymane; if (rozliczone && shm_zajete >= STRONA) shm_zajete -= STRONA; continue; }',
     'CK', 'shm_zajete nie zmniejszane przy porazce'),
    ('SH2-pa-porzucony', SH, 'if (sk == WlasnoscRamek::Skutek::ZACHOWANA) { ++shm_ramki_zatrzymane; continue; }',
     'if (sk == WlasnoscRamek::Skutek::ZACHOWANA) { ++shm_ramki_zatrzymane; o.fizyczne[p] = 0; continue; }', 'CK',
     'PA ramki zatrzymanej zachowany'),
    ('SH3-obiekt-zakonczony-mimo-zatrzymania', SH, '    if (!b.calkowite()) {\n        /* Logiczne', '    if (false) {\n        /* Logiczne',
     'CK', 'logiczne zniszczenie nie jest fizycznym zwolnieniem'),
    ('SH4-automatyczne-ponowienie', SH, 'if (!o.aktywny || shm_zatrzymany(o) || o.mapowania != 0', 'if (!o.aktywny || o.mapowania != 0',
     'CK', 'brak automatycznego ponowienia'),
    ('SH5-uchwyt-widzi-zatrzymany', SH, ' || shm_zatrzymany(shm[i])) return nullptr;', ') return nullptr;', 'CK',
     'obiekt zatrzymany niewidoczny dla uchwytow'),
    ('SH6-wycofanie-porzuca-metadane', SH, '    if (b.calkowite()) {\n        kfree(nowy.fizyczne);', '    if (true) {\n        kfree(nowy.fizyczne);',
     'CK', 'wycofanie shm_create nie porzuca jedynych metadanych'),
    ('SH7-wycofanie-bez-rozliczenia', SH, '    shm_zajete += b.zachowane * STRONA;\n', '', 'CK',
     'strony zatrzymane w rozliczeniu'),
    ('SH8-anomalia-jako-zwolnienie', SH, 'if (sk == WlasnoscRamek::Skutek::ANOMALIA) { ++shm_ramki_anomalne; continue; }', '', 'CK',
     'anomalia nie jest zwolnieniem'),
    ('SH9-ramka-przed-zapisem', SH, '        nowy.fizyczne[p] = pa;   // R-A1', '        (void)0;   // R-A1', 'CK',
     'swieza ramka rozliczana od przydzialu'),
    # ---------------- bufory grafiki
    ('GR1-zajete-calosc', GR, 'zajete-=zwolnione;', 'zajete-=n;', 'RK', 'zajete tylko o strony zwolnione'),
    ('GR2-slot-zwolniony-mimo-zatrzymania', GR, 'if(!b.calkowite()) { zatrzymane_sloty[i]=true;', 'if(false) { zatrzymane_sloty[i]=true;',
     'RK', 'slot z ramkami zatrzymanymi terminalny'),
    ('GR3-ponowienie-slotu', GR, '    if(zatrzymane_sloty[i]) return false;\n', '', 'RK', 'brak ponowienia slotu zatrzymanego'),
    ('GR4-perf-calosc', GR, 'if(zwolnione)GraphicsPerf::freed(zwolnione);', 'if(n)GraphicsPerf::freed(n);', 'RK',
     'GraphicsPerf tylko o strony zwolnione'),
    # ---------------- DMA
    ('DM1-deskryptor-zerowany', DM, 'if (s == WlasnoscRamek::Skutek::ZACHOWANA) { ++g_dma_zatrzymane; return w; }',
     'if (s == WlasnoscRamek::Skutek::ZACHOWANA) { ++g_dma_zatrzymane; }', 'RK', 'deskryptor DMA zakresu zatrzymanego'),
    ('DM2-anomalia-zachowuje', DM, '    if (s == WlasnoscRamek::Skutek::ANOMALIA) ++g_dma_anomalie;\n    *buffer = {};',
     '    if (s == WlasnoscRamek::Skutek::ANOMALIA) { ++g_dma_anomalie; return w; }\n    *buffer = {};', 'RK',
     'deskryptor zakresu nie-wlasnego zerowany'),
    # ---------------- stos Ring 0
    ('ST1-stos-bez-zachowania', ST, '(void)WlasnoscRamek::zwolnij_strone_zmapowana(o, stack_base + i * ROZMIAR_STRONY_STOSU, b);',
     'void* pa_ = VmmOdmapujStroneJadra(reinterpret_cast<void*>(stack_base + i * ROZMIAR_STRONY_STOSU)); if (pa_) ZwolnijRamke(pa_);',
     'TK', 'stos Ring 0: ramka zatrzymana zostaje w slocie'),
    # ---------------- VMM: zniszczenie przestrzeni, kod, R-B1
    ('VM1-bez-ponownej-rejestracji', VM, '        (void)g_rejestr_przestrzeni.dodaj(do_zniszczenia);\n', '', 'TK',
     'przestrzen zatrzymana zostaje w rejestrze (metadane)'),
    ('VM2-zatrzymana-jako-zniszczona', VM, '        return 4;\n', '        return 0;\n', 'TK', 'wynik 4: brak zniszczenia'),
    ('VM3-kod-bez-kwarantanny', VM, '            *b = RamkiKodu::bajt(RamkiKodu::Stan::KWARANTANNA, 0);\n            ++g_ramki_kodu.st.kwarantanna;\n        }\n        log_ramek_kodu("KWARANTANNA (PMM',
     '        }\n        log_ramek_kodu("KWARANTANNA (PMM', 'SK', 'ramka kodu nieprzyjeta -> kwarantanna'),
    ('VM4-kod-sukces-zawsze', VM, '    if (s == WlasnoscRamek::Skutek::ZWOLNIONA) return true;\n    if (s == WlasnoscRamek::Skutek::ZACHOWANA) {',
     '    if (s != WlasnoscRamek::Skutek::ANOMALIA) return true;\n    if (s == WlasnoscRamek::Skutek::ZACHOWANA) {', 'SK',
     'sukces zwolnienia kodu tylko dla ZWOLNIONA'),
    ('VM5-rozruch-po-publikacji', VM, '    if (vmm_zainicjalizowany || PmmDirectMapAktywny()) return nullptr;\n', '', 'TK',
     'walidacja rozruchowa tylko przed publikacja'),
    ('VM6-rozruch-bez-cr3', VM, '    if ((odczytaj_cr3() & MASKA_ADRESU_4K) != pa_pml4) return nullptr;\n', '', 'TK',
     'walidacja rozruchowa tylko w aktywnym CR3'),
    ('VM7-rozruch-przez-api', VM, '        uint64_t* p = hhdm_walidacji_rozruchu(pa);',
     '        uint64_t* p = static_cast<uint64_t*>(FizycznyZakresDoWirtualnego(pa, ROZMIAR_STRONY_4K));', 'TK',
     'walidacja rozruchowa nie przez API wykonawcze'),
    ('VM8-zniszczenie-bez-szablonu', VM, '    const bool ok = WlasnoscRamek::zniszcz_hierarchie(o, tabela, poziom, b);',
     '    const bool ok = (WlasnoscRamek::zniszcz_hierarchie(o, tabela, poziom, b), true);', 'TK',
     'wynik zniszczenia propagowany'),
    # ---------------- PMM: R-B1
    ('PB1-bramka-publikacji', PM, '    if (!__atomic_load_n(&direct_map_aktywny, __ATOMIC_ACQUIRE)) {\n        return nullptr;\n    }\n', '', 'PTK',
     'brak wskaznika HHDM przed publikacja'),
    ('PB2-publikacja-bez-release', PM, '__atomic_store_n(&direct_map_aktywny, true, __ATOMIC_RELEASE);', 'direct_map_aktywny = true;',
     'TK', 'publikacja HHDM: zapis release'),
    # ---------------- scheduler: wynik 4
    ('SP1-4-jako-zniszczona', SP, '    if (w == 0) { p.wyczysc_przestrzen(); return WynikPrzestrzeni::Zniszczona; }',
     '    if (w == 0 || w == 4) { p.wyczysc_przestrzen(); return WynikPrzestrzeni::Zniszczona; }', 'CT',
     'przestrzen zatrzymana nie jest zniszczona (stan terminalny)'),
    ('SP2-4-jako-aktywna', SP, '    if (w == 1) return WynikPrzestrzeni::Aktywna;', '    if (w == 1 || w == 4) return WynikPrzestrzeni::Aktywna;',
     'C', 'przestrzen zatrzymana: brak automatycznych ponowien'),
    # ---------------- sterowniki
    ('DR1-e1000-nadpisanie', E1, '    if (!zwolnij_zasoby_dma()) return false;   // R-A1', '    (void)zwolnij_zasoby_dma();   // R-A1', 'TK',
     'alokacja nie nadpisuje wskaznikow zatrzymanych'),
    ('DR2-ahci-deskryptor-zerowany', AH, '    if (b.zachowane != 0) {\n        dma.gotowe = false;', '    if (false) {\n        dma.gotowe = false;',
     'TK', 'deskryptor AHCI zachowuje wskazniki zatrzymanych'),
    ('DR3-hda-nadpisanie', HD, '    if (!zwolnij_dma()) return false;   // R-A1', '    (void)zwolnij_dma();   // R-A1', 'TK',
     'alokacja HDA nie nadpisuje wskaznikow zatrzymanych'),
]


def wyrocznia(w, L, rob):
    if w == 'R':
        b = rob / 't-r'
        kod, o = MB.uruchom(['g++-13', *MB.BF, '-I.', '-Ijadro/mm', 'testy/test_6s5a_boot_safe_r_host.cpp', '-o', str(b)], L)
        if kod != 0:
            return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        kod, o = MB.uruchom([str(b)], L, MB.SAN_ENV)
    elif w == 'C':
        b = rob / 't-c'
        fl = [f for f in MB.BF if f not in ('-Wpedantic', '-Werror')]
        kod, o = MB.uruchom(['g++-13', *fl, '-I.', 'testy/test_6s4_cykl_shm_host.cpp', '-o', str(b)], L)
        if kod != 0:
            return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        kod, o = MB.uruchom([str(b)], L, MB.SAN_ENV)
    elif w == 'T':
        kod, o = MB.uruchom([sys.executable, '-I', 'testy/test_6s5a_boot_safe_r_struktura.py'], L)
    elif w == 'K':
        fl = (MB.KORZEN / '.brb-build/6s5a-shm/kernel_cxxflags.txt').read_text().split()
        for f in K_PLIKI:
            kod, o = MB.uruchom(['x86_64-linux-gnu-g++-13', *fl, '-Os', '-fsyntax-only', f], L)
            if kod != 0:
                return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        return 'PASS', ''
    else:
        return MB.wyrocznia(w, L, rob)
    if kod == 0:
        return 'PASS', o
    if kod == 1:
        return 'ASERCJA', o
    if kod in (86, 87):
        return 'SANITYZER', o
    if kod == 'TIMEOUT':
        return 'TIMEOUT', o
    return 'INFRA', f'kod {kod}: ' + o


def main(argv):
    wyj = pathlib.Path(argv[0]).resolve()
    tylko = set(argv[2].split(',')) if len(argv) > 2 and argv[1] == '--tylko' else None
    wyj.mkdir(parents=True, exist_ok=True)
    L = wyj / 'lustro'
    rob = wyj / 'rob'
    rob.mkdir(exist_ok=True)
    MB.lustro(L)
    for m in MUTANTY:
        n = (L / m[1]).read_text().count(m[2])
        if n != 1:
            print(f'[MUT] wzorzec {m[0]} wystepuje {n}x w {m[1]} - kampania przerwana')
            return 2
    baza = {}
    for w in 'RCPTSK':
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
            r.pop('K')
        kl = MB.klasyfikuj(r)
        wyniki.append({'id': mid, 'plik': plik, 'wlasnosc': wlasnosc, 'klasyfikacja': kl,
                       'wyrocznie': {k: v[0] for k, v in r.items()}, 'czas_s': round(time.time() - t0, 1),
                       'ogon': {k: v[1][-600:] for k, v in r.items() if v[0] != 'PASS'}})
        print(f'[MUT] {mid:40s} {kl:17s} {wyniki[-1]["wyrocznie"]} {wyniki[-1]["czas_s"]}s', flush=True)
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
