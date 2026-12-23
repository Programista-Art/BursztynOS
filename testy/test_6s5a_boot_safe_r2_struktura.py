#!/usr/bin/env python3
"""Faza 6-S.5a-BOOT-SAFE-R2: niezmienniki strukturalne domkniecia wlasnosci ramek zatrzymanych.

Integracja produkcyjna, ktorej test hosta nie wykonuje (vmm.cpp, scheduler.cpp, sterowniki, flagi budowy):
  K1  wlasnosc_ramek.h: zadnego przywracania mapowania w zwalnianiu stron jadra; tozsamosc w rekordzie terminalnym;
      cztery klasy skutku; zwolnij_strone_zmapowana (R) nie istnieje w kodzie jadra,
  K2  bufory grafiki: rekord terminalny sprawdzany przed przetwarzaniem; slot terminalny nie wraca do puli;
      brak jakiegokolwiek mapowania w zwalnianiu,
  K3  stos Ring 0: przydzial odmawia slotu terminalnego PRZED alokacja; zwolnienie bez mapowania; rekord terminalny,
  K4  scheduler: zakoncz() propaguje wynik stos_jadra_zwolnij_sprawdzone; maszyna stanow -> BladTerminalny (Gotowe),
  K5  kazdy konsument skutku zachowujacy tozsamosc obejmuje NIEROZSTRZYGNIETA (nie tylko ZACHOWANA),
  K6  ramki kodu: odmowa PMM (ZACHOWANA/NIEROZSTRZYGNIETA) -> istniejaca kwarantanna strefy kodu; polityka mapowan
      i straznik PMM bez zmian (KWARANTANNA: zadnych mapowan, nigdy do PMM),
  K7  hak hosta BURSZTYN_STOS_HOST_TEST nie jest definiowany przez budowe jadra.
Kody wyjscia: 0 PASS, 1 FAIL.
"""
import re
import sys
from pathlib import Path

KORZEN = Path(__file__).resolve().parent.parent
wyniki = []


def sprawdz(warunek, opis):
    wyniki.append(bool(warunek))
    print(('PASS ' if warunek else 'FAIL ') + opis)


def czytaj(p):
    return (KORZEN / p).read_text(encoding='utf-8')


def cialo(tekst, naglowek):
    i = tekst.find(naglowek)
    if i < 0:
        return ''
    j = tekst.find('{', i)
    g = 0
    for k in range(j, len(tekst)):
        if tekst[k] == '{':
            g += 1
        elif tekst[k] == '}':
            g -= 1
            if g == 0:
                return tekst[j:k + 1]
    return ''


def bez_komentarzy(t):
    t = re.sub(r'/\*.*?\*/', lambda m: '\n' * m.group(0).count('\n'), t, flags=re.S)
    return re.sub(r'//[^\n]*', '', t)


wr = bez_komentarzy(czytaj('jadro/mm/wlasnosc_ramek.h'))
graf = bez_komentarzy(czytaj('jadro/gui/bufory_grafiki.cpp'))
stos = bez_komentarzy(czytaj('jadro/mm/stos_jadra.cpp'))
sched = bez_komentarzy(czytaj('jadro/bws/scheduler.cpp'))
sp = bez_komentarzy(czytaj('jadro/bws/sprzatanie_procesu.h'))
vmm = bez_komentarzy(czytaj('jadro/mm/vmm.cpp'))
rk = bez_komentarzy(czytaj('jadro/mm/ramki_kodu.h'))
shm = bez_komentarzy(czytaj('jadro/bws/shm_obiekty.inc'))
dma = bez_komentarzy(czytaj('sterowniki/dma.cpp'))

# --------------------------------------------------------------------------------------------- K1
zs = cialo(wr, 'bool zwolnij_strony_zmapowane(')
sprawdz(zs and 'przywroc' not in zs and 'mapuj' not in zs.replace('odmapuj', ''),
        'K1 zwolnij_strony_zmapowane: zadnego przywracania ani mapowania (tozsamosc nie zalezy od powodzenia mapowania)')
sprawdz(re.search(r'if \(tozsamosc_zachowana\(s\)\) \{\s*r\.wlasnosc = ZatrzymanaStrona\{v, pa, w, s\};\s*'
                  r'r\.pozostawione = liczba - k - 1;\s*r\.terminalny = true;\s*return false;', zs) is not None,
        'K1 odmowa: dokladna tozsamosc (VA, PA, wynik) w rekordzie terminalnym i STOP (strony za nia nietkniete)')
sprawdz(zs[1:].strip().startswith('if (r.terminalny) return false;'),
        'K1 zasob terminalny: brak ponowienia (kontrola na poczatku)')
sprawdz('NIEROZSTRZYGNIETA = 3' in wr and 'Skutek::NIEROZSTRZYGNIETA;' in cialo(wr, 'constexpr Skutek skutek('),
        'K1 cztery klasy skutku; wartosc domyslna (nieznana) = NIEROZSTRZYGNIETA')
zr = re.compile(r'\bzwolnij_strone_zmapowana\b')
pliki = [p for p in list((KORZEN / 'jadro').rglob('*')) + list((KORZEN / 'sterowniki').rglob('*'))
         if p.suffix in ('.cpp', '.h', '.inc') and p.is_file()]
sprawdz(not any(zr.search(bez_komentarzy(p.read_text(encoding='utf-8', errors='replace'))) for p in pliki),
        'K1 zwolnij_strone_zmapowana (przywracanie mapowania z R) usunieta z jadra i sterownikow')
sprawdz('utracone_mapowania' not in wr, 'K1 licznik utracone_mapowania usuniety (LICZNIKI NIE SA METADANYMI WLASNOSCI)')

# --------------------------------------------------------------------------------------------- K2
zg = cialo(graf, 'bool bufor_grafiki_zwolnij_sprawdzone(')
sprawdz(zg.find('if(r.terminalny) return false;') >= 0 and
        zg.find('if(r.terminalny) return false;') < zg.find('WlasnoscRamek::zwolnij_strony_zmapowane('),
        'K2 grafika: slot terminalny sprawdzany przed przetwarzaniem (brak ponowienia)')
sprawdz('VmmMapujNowaStroneJadra' not in zg, 'K2 grafika: zwalnianie nie mapuje niczego ponownie')
sprawdz(zg.find('if(!ok)') < zg.find('rozmiary[i]=0') and 'WlasnoscRamek::RekordZasobu& r=rekordy[i];' in zg,
        'K2 grafika: rozmiary[i] zerowane tylko po calkowitym zwolnieniu (slot terminalny nie wraca do puli)')
za = cialo(graf, 'void* bufor_grafiki_alokuj(size_t n)')
zas = cialo(graf, 'void* bufor_grafiki_alokuj_strony(')
sprawdz('rozmiary[i];++i' in za.replace(' ', '') and 'rozmiary[i];++i' in zas.replace(' ', ''),
        'K2 grafika: alokacja pomija sloty z rozmiary[i] != 0 (w tym terminalne)')

# --------------------------------------------------------------------------------------------- K3
zp = cialo(stos, 'bool stos_jadra_przydziel(')
i_t = zp.find('if (g_stosy_zatrzymane[pid].terminalny)')
sprawdz(0 <= i_t < zp.find('ZaalokujRamke()') and i_t < zp.find('VmmMapujNowaStroneJadra('),
        'K3 stos: przydzial odmawia slotu terminalnego przed alokacja i mapowaniem')
zz = cialo(stos, 'bool stos_jadra_zwolnij_sprawdzone(')
sprawdz('if (r.terminalny) return false;' in zz and 'VmmMapujNowaStroneJadra' not in zz and
        'WlasnoscRamek::zwolnij_strony_zmapowane(' in zz,
        'K3 stos: zwolnienie bez ponownego mapowania, slot terminalny bez ponowien')
sprawdz('WlasnoscRamek::RekordZasobu g_stosy_zatrzymane[PZB_MAKS_PROCESOW]' in stos,
        'K3 stos: rekord terminalny lokalny dla slotow PID (bez globalnej kwarantanny)')

# --------------------------------------------------------------------------------------------- K4
zk = cialo(sched, 'bool zakoncz()')
sprawdz('if (!stos_jadra_zwolnij_sprawdzone(pid)) return false;' in zk and
        zk.find('return false;') < zk.find('z.baza_stosu_jadra = nullptr;') and 'stos_jadra_zwolnij(pid)' not in zk,
        'K4 scheduler: zakoncz() propaguje wynik stosu; baza stosu zachowana przy porazce')
zw = cialo(sp, 'Krok wykonaj(')
sprawdz(re.search(r'if \(!o\.zakoncz\(\)\) \{\s*s\.etap_bledu = Etap::Gotowe;\s*s\.etap = Etap::BladTerminalny;\s*'
                  r'o\.blad_terminalny\(s\.etap_bledu\);\s*return Krok::Blad;', zw) is not None,
        'K4 maszyna stanow: stos niezwolniony -> BladTerminalny (etap Gotowe), slot nie wraca do puli')
sprawdz('etap=stos-ring0' in sched, 'K4 log terminalny rozroznia etap stosu Ring 0')

# --------------------------------------------------------------------------------------------- K5
blad = []
for p in pliki:
    t = bez_komentarzy(p.read_text(encoding='utf-8', errors='replace'))
    if 'Skutek::ZACHOWANA' in t and p.name != 'wlasnosc_ramek.h':
        if 'Skutek::NIEROZSTRZYGNIETA' not in t and 'tozsamosc_zachowana' not in t:
            blad.append(str(p.relative_to(KORZEN)))
sprawdz(not blad, f'K5 konsumenci ZACHOWANA obejmuja NIEROZSTRZYGNIETA ({blad})')
sprawdz('if (sk == WlasnoscRamek::Skutek::NIEROZSTRZYGNIETA) { ++shm_ramki_nierozstrzygniete; continue; }' in shm and
        shm.find('NIEROZSTRZYGNIETA) { ++shm_ramki_nierozstrzygniete; continue; }') < shm.find('o.fizyczne[p] = 0;'),
        'K5 SHM: PA zachowany dla NIEROZSTRZYGNIETA (przed zerowaniem)')
# 6-S.5a-VIRTIO-R: rozliczenie wyniku w rozlicz() (wspolne z wycofaniem dma_allocate); zerowanie tylko w galezi ZWOLNIONA.
zr = cialo(dma, 'void rozlicz(DmaBuffer* b, WynikZwolnieniaRamki w)')
sprawdz('Skutek::NIEROZSTRZYGNIETA) { b->stan = DmaStan::NIEROZSTRZYGNIETY; ++g_dma_nierozstrzygniete; return; }' in zr and
        zr.count('*b = {};') == 1 and zr.find('*b = {};') < zr.find('return;') < zr.find('NIEROZSTRZYGNIETA)'),
        'K5 DMA: deskryptor zachowany dla NIEROZSTRZYGNIETA')
sprawdz('return !tozsamosc_zachowana(s);' in cialo(wr, 'bool zniszcz_hierarchie(') and
        'if (tozsamosc_zachowana(s)) { tabela[i] = wpis; zatrzymana = true; }' in wr,
        'K5 hierarchia: lisc i tablica zachowane dla NIEROZSTRZYGNIETA')

# --------------------------------------------------------------------------------------------- K6
zo = cialo(vmm, 'static bool zwolnij_odpieczetowana_ramke_kodu(')
sprawdz('if (WlasnoscRamek::tozsamosc_zachowana(s)) {' in zo and
        'RamkiKodu::kwarantanna_po_odmowie_pmm(g_ramki_kodu, fiz)' in zo and zo.count('return true') == 1,
        'K6 ramka kodu: odmowa PMM -> istniejaca kwarantanna strefy kodu; sukces tylko ZWOLNIONA')
zm = cialo(rk, 'inline bool mapowanie_dozwolone(')
sprawdz('default: return false;' in zm and
        'return stan(m, pa) == Stan::ZWYKLA;' in cialo(rk, 'inline bool zwolnienie_do_pmm_dozwolone('),
        'K6 polityka mapowan i straznik PMM bez zmian (KWARANTANNA: zadnych mapowan, nigdy do PMM)')

# --------------------------------------------------------------------------------------------- K7
mk = czytaj('Makefile')
sprawdz('BURSZTYN_STOS_HOST_TEST' not in mk, 'K7 Makefile nie definiuje BURSZTYN_STOS_HOST_TEST')
zh = czytaj('jadro/mm/stos_jadra.cpp')
sprawdz(re.search(r'#ifdef BURSZTYN_STOS_HOST_TEST.*?#else\s*static inline void serial_outb.*?asm volatile\(\s*"outb',
                  zh, re.S) is not None,
        'K7 stos_jadra.cpp: galaz produkcyjna (asm outb) bez makra hosta')

print(f'[BSR2-STRUKTURA] WYNIK: PASS={sum(wyniki)} FAIL={len(wyniki) - sum(wyniki)}')
sys.exit(0 if all(wyniki) else 1)
