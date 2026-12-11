#!/usr/bin/env python3
"""Faza 6-S.5a-BOOT-SAFE-R: niezmienniki strukturalne R-A1 (rozliczanie zwalniania ramek) i R-B1 (kontrakt HHDM).

Sprawdzane na zrodlach produkcyjnych (bez kompilacji, bez QEMU):
  I1  inwentarz POZOSTALYCH wywolan interfejsu zgodnosci ZwolnijRamke/ZwolnijCiagleRamki = jawna lista z klasyfikacja
      (kazde nowe wywolanie albo zmiana miejsca = FAIL; docs/brb/faza-6-s-5a-boot-safe-r.md, sekcja inwentarza),
  I2  wlasciciele zasobow zmigrowani na PmmZwolnij* / WlasnoscRamek (brak wywolan interfejsu zgodnosci),
  I3  zniszczenie przestrzeni: zatrzymanie -> ponowna rejestracja i wynik 4; scheduler -> stan terminalny,
  I4  R-B1: FizycznyZakresDoWirtualnego wymaga publikacji HHDM przed rejestrem; walidacja rozruchowa jest statyczna,
      jedyna i zawezona; arytmetyka HHDM w vmm.cpp tylko w sklasyfikowanych miejscach,
  I5  kolejnosc blokad VMM -> PMM: pmm.cpp nie bierze BlokadaVMM i nie wola VMM; wlasnosc_ramek.h bez alokacji, logow
      i blokad,
  I6  sterowniki: alokacja nie nadpisuje wskaznikow ramek zatrzymanych; warianty void deleguja do sprawdzonych.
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
    """Cialo funkcji od pierwszego wystapienia `naglowek` (dopasowanie nawiasow klamrowych)."""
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


WZORZEC_STARY = re.compile(r'(?<![A-Za-z_])Zwolnij(Ciagle)?Ramk(e|i)\s*\(')
DEFINICJA = re.compile(r'^[A-Za-z_][^;]*\([^;]*$')


def funkcja_otaczajaca(linie, nr):
    for k in range(nr, -1, -1):
        l = linie[k]
        if l and not l[0].isspace() and DEFINICJA.match(l) and not l.startswith(('#', '}', '//', '/*', ' *')):
            nazwy = [n for n in re.findall(r'([A-Za-z_][A-Za-z_0-9:]*)\s*\(', l) if n != '__attribute__']
            return nazwy[0] if nazwy else l.strip()
    return '?'


def stare_wywolania(sciezka):
    linie = bez_komentarzy(czytaj(sciezka)).split('\n')
    out = []
    for n, l in enumerate(linie):
        for _ in WZORZEC_STARY.finditer(l):
            out.append(funkcja_otaczajaca(linie, n))
    return out


# --------------------------------------------------------------------------------------------- I1 inwentarz
# (plik) -> lista funkcji otaczajacych (z krotnoscia). Kategorie: W = wycofanie swiezej, nieopublikowanej ramki (jedyne
# metadane to zmienna lokalna; wynik w statystykach PMM), T = samotest/sonda diagnostyczna.
OCZEKIWANE = {
    'jadro/bws/syscalls.cpp': ['bws_alokuj_sterte'],                       # W: sterta procesu, brak HHDM
    'jadro/gui/bufory_grafiki.cpp': ['bufory_grafiki_inicjalizuj', 'bufor_grafiki_alokuj',
                                     'bufor_grafiki_alokuj_strony'],                 # W: mapowanie nieudane
    'jadro/mm/vmm.cpp': ['alokuj_tabele_stron', 'alokuj_tabele_stron',             # W: tablica nieopublikowana
                         'VmmZaalokujRamkeKodu', 'VmmZaalokujRamkeKodu',             # W: ramka ZWYKLA przed wydaniem
                         'VmmDiagnostykaWpisu', 'st_ramka_ze_wzorcem', 'VmmSamotestSynchronizacji',
                         'vmm_test_tlb_4cd', 'vmm_test_4cs2_sondy', 'vmm_test_4cs2_sondy',
                         'vmm_test_4cs2_sondy'],                                     # T
    'jadro/mm/stos_jadra.cpp': ['uint_do_dec_str',                                  # W: OpsStosu::zwolnij_ramke (IST)
                                'stos_jadra_inicjalizuj', 'stos_jadra_inicjalizuj',  # W: strona testowa galezi
                                'stos_jadra_przydziel', 'stos_jadra_przydziel',
                                'stos_jadra_przydziel'],                             # W: stos nieopublikowany
    'sterowniki/siec/e1000.cpp': ['zaalokuj_rx', 'zaalokuj_tx'],                     # W: ramka poza zasiegiem DMA
    'jadro/fs/loader.cpp': ['mapuj_segment_z_pliku', 'mapuj_stos_uzytkownika', 'mapuj_stos_uzytkownika',
                            'mapuj_segment_v2'],                                     # W: ramka przed mapowaniem U
    # 6-S.5a-VIRTIO-R: sterowniki/dma.cpp nie uzywa juz interfejsu zgodnosci (wycofanie dma_allocate rozlicza jawny
    # wynik PmmZwolnijCiagleRamki w deskryptorze) - wpis ['dma_allocate', 'dma_allocate'] usuniety, lacznie 30 -> 28.
    'sterowniki/grafika/grafika.cpp': ['mapuj_bufor_tapety'],                        # W: mapowanie nieudane
}
WSZYSTKIE = sorted({str(p.relative_to(KORZEN)) for d in ('jadro', 'sterowniki')
                    for p in (KORZEN / d).rglob('*') if p.suffix in ('.cpp', '.h', '.inc')})
znalezione = {}
for f in WSZYSTKIE:
    if f in ('jadro/mm/pmm.cpp', 'jadro/mm/pamiec.h'):
        continue
    w = stare_wywolania(f)
    if w:
        znalezione[f] = w
sprawdz(set(znalezione) == set(OCZEKIWANE),
        f'I1 pliki z wywolaniami interfejsu zgodnosci = lista ({sorted(set(znalezione) ^ set(OCZEKIWANE))} roznica)')
for f, oczek in OCZEKIWANE.items():
    sprawdz(sorted(znalezione.get(f, [])) == sorted(oczek), f'I1 {f}: {len(oczek)} sklasyfikowanych wywolan '
            f'(znalezione: {sorted(znalezione.get(f, []))})')
sprawdz(sum(len(v) for v in znalezione.values()) == 28, 'I1 lacznie 28 pozostalych wywolan (49 przed BOOT-SAFE-R, 30 przed VIRTIO-R)')

# --------------------------------------------------------------------------------------------- I2 migracja wlascicieli
shm = bez_komentarzy(czytaj('jadro/bws/shm_obiekty.inc'))
graf = bez_komentarzy(czytaj('jadro/gui/bufory_grafiki.cpp'))
stos = bez_komentarzy(czytaj('jadro/mm/stos_jadra.cpp'))
dma = bez_komentarzy(czytaj('sterowniki/dma.cpp'))
vmm = bez_komentarzy(czytaj('jadro/mm/vmm.cpp'))
pmm = bez_komentarzy(czytaj('jadro/mm/pmm.cpp'))
e1000 = bez_komentarzy(czytaj('sterowniki/siec/e1000.cpp'))
ahci = bez_komentarzy(czytaj('sterowniki/magazyn/ahci.cpp'))
hda = bez_komentarzy(czytaj('sterowniki/dzwiek/hda.cpp'))
wr = czytaj('jadro/mm/wlasnosc_ramek.h')

sprawdz(not WZORZEC_STARY.search(shm) and 'PmmZwolnijRamke(pa)' in cialo(shm, 'WlasnoscRamek::Bilans shm_zwolnij_ramki('),
        'I2 SHM: zadnego wywolania interfejsu zgodnosci; zwolnienie per ramka z wynikiem')
zs = cialo(shm, 'void shm_sprobuj_zwolnic(')
sprawdz('shm_zatrzymany(o)' in zs and zs.find('b.calkowite()') < zs.find('kfree(o.fizyczne)') and
        'ramki_zatrzymane' in zs, 'I2 SHM: obiekt konczony (kfree, reset) tylko przy calkowitym zwolnieniu; zatrzymany bez ponowien')
sprawdz('shm_zatrzymany(shm[i])' in cialo(shm, 'ShmObiekt* shm_z_handle('), 'I2 SHM: obiekt zatrzymany niewidoczny dla uchwytow')
zc = cialo(shm, 'uint64_t shm_create(')
sprawdz(zc.count('shm_wycofaj_tworzenie(') == 2 and 'kfree' not in zc, 'I2 SHM: wycofanie shm_create przez shm_wycofaj_tworzenie')
zg = cialo(graf, 'bool bufor_grafiki_zwolnij_sprawdzone(')
# BOOT-SAFE-R2: zwolnij_strone_zmapowana (przywracanie mapowania) zastapione zwolnij_strony_zmapowane + rekord terminalny.
sprawdz('WlasnoscRamek::zwolnij_strony_zmapowane' in zg and not WZORZEC_STARY.search(zg) and
        zg.find('if(!ok)') < zg.find('rozmiary[i]=0') and 'zajete-=zwolnione' in zg,
        'I2 grafika: strona po stronie, rozliczenie tylko zwolnionych, slot zwalniany tylko przy calkowitym zwolnieniu')
zt = cialo(stos, 'bool stos_jadra_zwolnij_sprawdzone(')
sprawdz('WlasnoscRamek::zwolnij_strony_zmapowane' in zt and not WZORZEC_STARY.search(zt), 'I2 stos Ring 0: zwolnienie z zachowaniem')
zd = cialo(dma, 'WynikZwolnieniaRamki dma_release_wynik(')
# 6-S.5a-VIRTIO-R: rozliczenie wyniku przeniesione do rozlicz() (wspolne z wycofaniem dma_allocate); ten sam niezmiennik.
zr = cialo(dma, 'void rozlicz(DmaBuffer* b, WynikZwolnieniaRamki w)')
sprawdz('= PmmZwolnijCiagleRamki(buffer->physical_address' in zd and 'rozlicz(buffer, w);' in zd and zr.count('*b = {};') == 1 and
        0 <= zr.find('if (s == WlasnoscRamek::Skutek::ZWOLNIONA) {') < zr.find('*b = {};') < zr.find('return;') <
        zr.find('Skutek::ZACHOWANA) { b->stan = DmaStan::ZATRZYMANY;'),
        'I2 DMA: zakres ciagly z wynikiem, deskryptor zachowany przy ZACHOWANA')
zk = cialo(vmm, 'static void zwolnij_odwolanie_kodu(')
sprawdz(not WZORZEC_STARY.search(zk) and 'zwolnij_odpieczetowana_ramke_kodu(fiz)' in zk,
        'I2 kod: ostatnie odwolanie -> zwolnienie z wynikiem (kwarantanna przy odmowie PMM)')
zh = cialo(vmm, 'static bool zniszcz_hierarchie_procesu(')
sprawdz(re.search(r'const bool ok = WlasnoscRamek::zniszcz_hierarchie\(o, tabela, poziom, b\);', zh) is not None and
        re.search(r'return ok;\s*\}$', zh) is not None and not WZORZEC_STARY.search(zh),
        'I2 przestrzen procesu: produkcyjny szablon zniszczenia z zachowaniem wlasnosci')
sprawdz(all('WlasnoscRamek::zwolnij_wskaznik' in c for c in (cialo(e1000, 'bool zwolnij_zasoby_dma('),
                                                             cialo(ahci, 'bool zwolnij_zasoby_dma('),
                                                             cialo(hda, 'bool zwolnij_dma('))),
        'I2 sterowniki e1000/AHCI/HDA: wskazniki wlasnosci z wynikiem')

# --------------------------------------------------------------------------------------------- I3 zniszczenie przestrzeni
zz = cialo(vmm, 'extern "C" int VmmZniszczPrzestrzenProcesuSprawdzona(')
i_usun = zz.find('g_rejestr_przestrzeni.usun(do_zniszczenia)')
i_zn = zz.find('!zniszcz_hierarchie_procesu(do_zniszczenia, 4, &bilans)')
i_dod = zz.find('g_rejestr_przestrzeni.dodaj(do_zniszczenia)')
i_ret4 = zz.find('return 4;')
sprawdz(0 <= i_usun < i_zn < i_dod < i_ret4 < zz.find('return 0;'),
        'I3 zatrzymanie: wyrejestrowanie -> zniszczenie -> ponowna rejestracja -> wynik 4 (przed sukcesem 0)')
sp = czytaj('jadro/bws/sprzatanie_procesu.h')
zp = cialo(sp, 'WynikPrzestrzeni zniszcz_przestrzen_procesu(')
sprawdz('if (w == 0) { p.wyczysc_przestrzen(); return WynikPrzestrzeni::Zniszczona; }' in zp and
        zp.strip().endswith('return WynikPrzestrzeni::Niepoprawna;\n}'),
        'I3 scheduler: wynik inny niz 0/1 (w tym 4) -> Niepoprawna -> stan terminalny, wskaznik przestrzeni zachowany')

# --------------------------------------------------------------------------------------------- I4 R-B1
zf = cialo(pmm, 'void* FizycznyZakresDoWirtualnego(')
sprawdz(0 <= zf.find('direct_map_aktywny') < zf.find('CzyZakresWMapowaniuFizycznym('),
        'I4 FizycznyZakresDoWirtualnego: publikacja HHDM sprawdzana przed rejestrem')
sprawdz('__atomic_store_n(&direct_map_aktywny, true, __ATOMIC_RELEASE)' in cialo(pmm, 'void PmmUstawDirectMapAktywny('),
        'I4 publikacja HHDM: zapis release (para z odczytem acquire)')
wyst = [m.start() for m in re.finditer(r'\bhhdm_walidacji_rozruchu\b', vmm)]
zb = cialo(vmm, 'static uint64_t* hhdm_walidacji_rozruchu(')
zcz = cialo(vmm, 'bool hhdm_czytelny(')
sprawdz(len(wyst) == 2 and 'static uint64_t* hhdm_walidacji_rozruchu(' in vmm and 'hhdm_walidacji_rozruchu(pa)' in zcz,
        'I4 walidacja rozruchowa: statyczna, jedno wywolanie (OpsInicjalizacjiVmm::hhdm_czytelny)')
sprawdz('vmm_zainicjalizowany || PmmDirectMapAktywny()' in zb and 'odczytaj_cr3()' in zb and
        'tabela_fizyczna_bezposrednio_dostepna(pa_pml4)' in zb,
        'I4 walidacja rozruchowa: tylko przed publikacja, przy aktywnym CR3 = bazowy PML4, strona z rejestru')
sprawdz('FizycznyZakresDoWirtualnego' not in zcz, 'I4 hhdm_czytelny nie korzysta z API wykonawczego (po R-B1 zwraca nullptr)')
ar = []
linie_vmm = vmm.split('\n')
for n, l in enumerate(linie_vmm):
    if 'BAZA_MAPOWANIA_FIZYCZNEGO +' in l:
        ar.append(funkcja_otaczajaca(linie_vmm, n))
# Klasyfikacja (R-B1): rozbij_do_4k = OpsRamekKodu::va_hhdm (przypadek 1, adres liscia), hhdm_walidacji_rozruchu
# (przypadek 3), diag_policz_liscie (przypadek 1, porownanie VA), vmm_test_sondy_wx x2 (sondy W^X - celowy wyjatek,
# diagnostyka), z4 = hhdm() samotestu (przypadek 1).
sprawdz(sorted(ar) == sorted(['rozbij_do_4k', 'hhdm_walidacji_rozruchu', 'diag_policz_liscie', 'vmm_test_sondy_wx',
                              'vmm_test_sondy_wx', 'z4']),
        f'I4 arytmetyka HHDM w vmm.cpp tylko w sklasyfikowanych miejscach ({ar})')
inl = re.search(r'uint64_t va_hhdm\(uint64_t pa\) const \{ return BAZA_MAPOWANIA_FIZYCZNEGO \+ pa; \}', vmm)
sprawdz(inl is not None, 'I4 OpsRamekKodu::va_hhdm: czysta arytmetyka (adres liscia HHDM, bez dereferencji)')

# --------------------------------------------------------------------------------------------- I5 blokady
sprawdz('BlokadaVMM' not in pmm and re.search(r'\bVmm[A-Z]\w*\s*\(', pmm) is None,
        'I5 pmm.cpp: brak BlokadaVMM i wywolan VMM (kolejnosc VMM -> PMM, bez rekursji)')
sprawdz(re.findall(r'#include\s*[<"]([^>"]+)', wr) == ['stdint.h'] and
        not re.search(r'kmalloc|Serial|serial_|Blokada|asm', bez_komentarzy(wr)),
        'I5 wlasnosc_ramek.h: czysta logika (bez alokacji, logow, blokad, asemblera)')
sprawdz('PmmZwolnijRamke' in zh or 'OpsZniszczeniaHierarchii' in vmm,
        'I5 zniszczenie hierarchii pod BlokadaVMM wola wylacznie PMM (VMM -> PMM)')

# --------------------------------------------------------------------------------------------- I6 sterowniki i warianty void
sprawdz('if (!zwolnij_zasoby_dma()) return false;' in cialo(e1000, 'bool zaalokuj_zasoby_dma(') and
        'if (!zwolnij_dma()) return false;' in cialo(hda, 'bool zaalokuj_dma('),
        'I6 e1000/HDA: alokacja odmawia, gdy wskazniki ramek zatrzymanych nie zostaly zwolnione')
za = cialo(ahci, 'bool zwolnij_zasoby_dma(')
sprawdz(0 <= za.find('if (b.utrzymane() != 0) {') < za.find('return false;') < za.find('dma =\n        {};'),
        'I6 AHCI: deskryptor `dma` zerowany tylko po calkowitym zwolnieniu (wskazniki zatrzymanych zostaja)')
sprawdz(all('return b.utrzymane() == 0;' in c for c in (cialo(e1000, 'bool zwolnij_zasoby_dma('), cialo(hda, 'bool zwolnij_dma('))),
        'I6 e1000/HDA: wynik zwolnienia = brak ramek zatrzymanych')
sprawdz('if (zatrzymaj_silnik(glowny_port) && !zwolnij_zasoby_dma()) break;' in ahci,
        'I6 AHCI: petla portow nie nadpisuje `dma` po zatrzymaniu ramek')
sprawdz('void bufor_grafiki_zwolnij(void* p){(void)bufor_grafiki_zwolnij_sprawdzone(p);}' in graf and
        'void stos_jadra_zwolnij(int pid) { (void)stos_jadra_zwolnij_sprawdzone(pid); }' in stos and
        'void dma_release(DmaBuffer* buffer) { (void)dma_release_wynik(buffer); }' in dma,
        'I6 warianty void deleguja do wariantow sprawdzonych (metadane zachowane niezaleznie od wywolujacego)')

print(f'[BSR-STRUKTURA] WYNIK: PASS={sum(wyniki)} FAIL={len(wyniki) - sum(wyniki)}')
sys.exit(0 if all(wyniki) else 1)
