#!/usr/bin/env python3
"""Faza 6-S.5a-BOOT-SAFE-R2: skupiona kampania mutacyjna domkniecia wlasnosci ramek zatrzymanych (host, sekwencyjnie).

Kazdy mutant przywraca JEDEN z wykrytych defektow (albo oslabia jedna wlasnosc korekty) w kodzie PRODUKCYJNYM:
tozsamosc tylko w liczniku, przywracanie mapowania, ponowne uzycie slotu terminalnego (grafika, stos Ring 0), stos
niezwolniony ignorowany przez scheduler, wynik nieznany traktowany jako anomalia/zwolnienie, kwarantanna kodu.
Silnik (lustro, uruchom, klasyfikacja) z mutanty_boot_safe.py; repozytorium nietkniete. Kampanie historyczne
(mutanty_boot_safe_r.py - wiazana ze zrodlami R) NIE sa powtarzane.
Wyrocznie:
  Q  testy/test_6s5a_boot_safe_r2_host.cpp (g++-13, ASan/UBSan) - wlasnosc_ramek.h, bufory_grafiki.cpp, stos_jadra.cpp,
                                                                  sprzatanie_procesu.h, ramki_kodu.h, dma.cpp
  C  testy/test_6s4_cykl_shm_host.cpp (g++-13, ASan/UBSan)      - SHM, zniszczenie przestrzeni, scheduler (F1/F2)
  T  testy/test_6s5a_boot_safe_r_struktura.py                   - integracja R (sterowniki)
  U  testy/test_6s5a_boot_safe_r2_struktura.py                  - integracja R2 (vmm.cpp, scheduler.cpp, flagi)
  K  skladnia jadra (x86_64-linux-gnu-g++-13 -fsyntax-only)     - tylko klasyfikacja NIEWAZNY
Klasyfikacja jak w mutanty_boot_safe.py: blad kompilacji, TIMEOUT i blad infrastruktury NIE sa wykryciem.
Uzycie: mutanty_boot_safe_r2.py KATALOG_WYJSCIA [--tylko ID,...]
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
RK = 'jadro/mm/ramki_kodu.h'
SP = 'jadro/bws/sprzatanie_procesu.h'
SC = 'jadro/bws/scheduler.cpp'
E1 = 'sterowniki/siec/e1000.cpp'
AH = 'sterowniki/magazyn/ahci.cpp'
K_PLIKI = [VM, ST, GR, SC, DM, E1, AH, 'sterowniki/dzwiek/hda.cpp', 'jadro/bws/bws_nowoczesne.cpp']
HI = ('-I. -Isterowniki/pci -Isterowniki/virtio -Isterowniki/magazyn -Isterowniki/siec -Isterowniki/wejscie '
      '-Isterowniki/czas -Isterowniki/platforma -Isterowniki/grafika -Isterowniki -Ijadro/arch -Ijadro/mm -Ijadro/fs '
      '-Ijadro/bws -Ijadro/gui -Ijadro/siec -Ijadro/aktualizacja -Ijadro/diag -Ijadro/rdzen').split()

REMAP_G = ('if(!ok) { ++statystyki.sloty_zatrzymane; return false; }',
           'if(!ok) { if(r.wlasnosc.obecna()) (void)VmmMapujNowaStroneJadra(reinterpret_cast<void*>(r.wlasnosc.va), '
           'reinterpret_cast<void*>(r.wlasnosc.pa)); ++statystyki.sloty_zatrzymane; return false; }')

# (id, plik, wzorzec, zamiana, wyrocznie, wlasnosc)
MUTANTY = [
    # ---------------- F1: tozsamosc ramki nieprzyjetej (wlasnosc_ramek.h)
    ('M1-tozsamosc-tylko-licznik', WR, '            r.wlasnosc = ZatrzymanaStrona{v, pa, w, s};\n', '', 'QK',
     'LICZNIKI NIE SA METADANYMI WLASNOSCI: dokladne PA w rekordzie terminalnym'),
    ('M2-brak-stopu-po-odmowie', WR, '            r.terminalny = true;\n            return false;\n        }',
     '            r.terminalny = true;\n            continue;\n        }', 'QK',
     'po odmowie strony za nia nietkniete (ich mapowania = metadane)'),
    ('M3-ponowienie-zasobu-terminalnego', WR, '    if (r.terminalny) return false;\n    for (uint64_t k = 0;',
     '    for (uint64_t k = 0;', 'QK', 'brak automatycznego ponowienia zasobu terminalnego'),
    ('M4-anomalia-bez-rekordu', WR, '            if (!r.anomalia.obecna()) r.anomalia = ZatrzymanaStrona{v, pa, w, s};\n', '',
     'QK', 'diagnostyczna tozsamosc anomalii'),
    ('M5-anomalia-nie-terminalna', WR,
     '            if (!r.anomalia.obecna()) r.anomalia = ZatrzymanaStrona{v, pa, w, s};\n            r.terminalny = true;\n',
     '            if (!r.anomalia.obecna()) r.anomalia = ZatrzymanaStrona{v, pa, w, s};\n', 'QK',
     'zasob z anomalia nie wraca do puli'),
    # ---------------- F2: wynik nieznany / odmowa bez dowodu wlasnosci
    ('M6-nieznany-jako-anomalia', WR, '         : Skutek::NIEROZSTRZYGNIETA;   // PMM_NIEGOTOWY',
     '         : Skutek::ANOMALIA;   // PMM_NIEGOTOWY', 'QCK', 'NIEZNANE NIE JEST ZWOLNIONE'),
    ('M7-odmowa-straznika-jako-zachowana', WR, '         : w == WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI ? Skutek::ZACHOWANA',
     '         : (w == WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI || w == WynikZwolnieniaRamki::ODMOWA_STRAZNIKA) ? Skutek::ZACHOWANA',
     'QK', 'ODMOWA NIE JEST DOWODEM WLASNOSCI (klasa nierozstrzygnieta)'),
    ('M8-tozsamosc-tylko-zachowana', WR, 'return s == Skutek::ZACHOWANA || s == Skutek::NIEROZSTRZYGNIETA; }',
     'return s == Skutek::ZACHOWANA; }', 'QCK', 'tozsamosc zachowana takze dla nierozstrzygnietej'),
    ('M9-calkowite-bez-nierozstrzygnietych', WR,
     'return zachowane == 0 && anomalie == 0 && nierozstrzygniete == 0; }', 'return zachowane == 0 && anomalie == 0; }',
     'QCK', 'obiekt z ramka nierozstrzygnieta nie jest konczony'),
    ('M10-lisc-nierozstrzygniety-usuniety', WR, 'if (tozsamosc_zachowana(s)) { tabela[i] = wpis; zatrzymana = true; }',
     'if (s == Skutek::ZACHOWANA) { tabela[i] = wpis; zatrzymana = true; }', 'QCK',
     'lisc procesu = tozsamosc ramki nierozstrzygnietej'),
    ('M11-shm-pa-nierozstrzygniety-zerowany', SH,
     '        if (sk == WlasnoscRamek::Skutek::NIEROZSTRZYGNIETA) { ++shm_ramki_nierozstrzygniete; continue; }\n', '',
     'CUK', 'SHM: PA ramki nierozstrzygnietej zachowany'),
    ('M12-shm-zatrzymany-bez-nierozstrzygnietych', SH, ' || o.ramki_nierozstrzygniete != 0;', ';', 'CK',
     'SHM: obiekt z ramka nierozstrzygnieta terminalny i niewidoczny'),
    ('M13-dma-nierozstrzygniety-zerowany', DM,
     '    if (s == WlasnoscRamek::Skutek::NIEROZSTRZYGNIETA) { ++g_dma_nierozstrzygniete; return w; }\n', '', 'QUK',
     'DMA: deskryptor zachowany dla nierozstrzygnietej'),
    # ---------------- F1: grafika i stos Ring 0
    ('M14-grafika-slot-wraca-do-puli', GR, '    if(!ok) { ++statystyki.sloty_zatrzymane; return false; }\n    rozmiary[i]=0;',
     '    rozmiary[i]=0;\n    if(!ok) { ++statystyki.sloty_zatrzymane; return false; }', 'QUK',
     'slot grafiki terminalny nie wraca do puli'),
    ('M15-grafika-przywracanie-mapowania', GR, REMAP_G[0], REMAP_G[1], 'QUK',
     'ramka nieprzyjeta nie jest mapowana ponownie'),
    ('M16-grafika-rozliczenie-calosci', GR, 'const uint64_t zwolnione=b.zwolnione*4096U;', 'const uint64_t zwolnione=n;', 'QK',
     'zajete zmniejszane tylko o strony zwolnione'),
    ('M17-stos-slot-terminalny-przydzielany', ST, '    if (g_stosy_zatrzymane[pid].terminalny) {', '    if (false) {', 'QUK',
     'slot stosu terminalny nie jest ponownie przydzielany'),
    ('M18-stos-przywracanie-mapowania', ST, '    g_metryki[pid] = {};\n    if (!ok) {',
     '    g_metryki[pid] = {};\n    if (!ok && r.wlasnosc.obecna()) (void)VmmMapujNowaStroneJadra(reinterpret_cast<void*>(r.wlasnosc.va), '
     'reinterpret_cast<void*>(r.wlasnosc.pa));\n    if (!ok) {', 'QUK', 'stos: ramka nieprzyjeta nie jest mapowana ponownie'),
    ('M19-stos-ponowienie', ST, '    WlasnoscRamek::RekordZasobu& r = g_stosy_zatrzymane[pid];\n    if (r.terminalny) return false;',
     '    WlasnoscRamek::RekordZasobu& r = g_stosy_zatrzymane[pid];\n    r = {};', 'QUK',
     'stos terminalny bez ponowienia (rekord nie jest kasowany)'),
    # ---------------- F1: propagacja do schedulera
    ('M20-scheduler-ignoruje-stos', SC, '                if (!stos_jadra_zwolnij_sprawdzone(pid)) return false;',
     '                (void)stos_jadra_zwolnij_sprawdzone(pid);', 'UK', 'porazka stosu propagowana do schedulera'),
    ('M21-maszyna-stanow-ignoruje-stos', SP, '    if (!o.zakoncz()) {', '    if (!o.zakoncz() && false) {', 'QUK',
     'stos niezwolniony -> BladTerminalny (slot nie wraca do puli)'),
    # ---------------- F3: kwarantanna kodu
    ('M22-kod-kwarantanna-tylko-zachowana', VM, '    if (WlasnoscRamek::tozsamosc_zachowana(s)) {\n        (void)RamkiKodu::kwarantanna',
     '    if (s == WlasnoscRamek::Skutek::ZACHOWANA) {\n        (void)RamkiKodu::kwarantanna', 'UK',
     'ramka kodu z odmowa nierozstrzygnieta trafia do kwarantanny'),
    ('M23-kod-kwarantanna-bez-stanu', RK, '        *b = bajt(Stan::KWARANTANNA, 0);\n        ++m.st.kwarantanna;\n    }\n    return stan_z_bajtu(*b) == Stan::KWARANTANNA;',
     '        ++m.st.kwarantanna;\n    }\n    return stan_z_bajtu(*b) == Stan::KWARANTANNA;', 'QK',
     'odmowa PMM -> stan KWARANTANNA (zadnych mapowan, nigdy do PMM)'),
    ('M24-kod-kwarantanna-dowolnego-stanu', RK, '    if (stan_z_bajtu(*b) == Stan::ZWYKLA) {\n        *b = bajt(Stan::KWARANTANNA, 0);\n        ++m.st.kwarantanna;\n    }\n    return stan_z_bajtu(*b) == Stan::KWARANTANNA;',
     '    if (true) {\n        *b = bajt(Stan::KWARANTANNA, 0);\n        ++m.st.kwarantanna;\n    }\n    return stan_z_bajtu(*b) == Stan::KWARANTANNA;', 'QK',
     'kwarantanna nie przejmuje ramki pod inna transakcja strefy'),
    # ---------------- sterowniki
    ('M25-ahci-tylko-zachowane', AH, '    if (b.utrzymane() != 0) {', '    if (b.zachowane != 0) {', 'TK',
     'AHCI: wskazniki nierozstrzygniete zachowane'),
    ('M26-e1000-tylko-zachowane', E1, '    return b.utrzymane() == 0;', '    return b.zachowane == 0;', 'TK',
     'e1000: wskazniki nierozstrzygniete blokuja ponowna alokacje'),
]


def wyrocznia(w, L, rob):
    if w == 'Q':
        b = rob / 't-q'
        fl = [*MB.BF, '-Wno-shadow']   # produkcyjny stos_jadra.cpp: globalny i lokalny stack_top (jadro bez -Wshadow)
        kod, o = MB.uruchom(['g++-13', *fl, *HI, 'testy/test_6s5a_boot_safe_r2_host.cpp', '-o', str(b)], L)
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
    elif w == 'U':
        kod, o = MB.uruchom([sys.executable, '-I', 'testy/test_6s5a_boot_safe_r2_struktura.py'], L)
    elif w == 'K':
        fl = (MB.KORZEN / '.brb-build/6s5a-shm/kernel_cxxflags.txt').read_text().split()
        for f in K_PLIKI:
            kod, o = MB.uruchom(['x86_64-linux-gnu-g++-13', *fl, '-Os', '-fsyntax-only', f], L)
            if kod != 0:
                return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        return 'PASS', ''
    else:
        raise ValueError(w)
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
    for w in 'QCTUK':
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
        print(f'[MUT] {mid:44s} {kl:17s} {wyniki[-1]["wyrocznie"]} {wyniki[-1]["czas_s"]}s', flush=True)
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
