#!/usr/bin/env python3
"""Faza 6-S.5a-AUD: syntetyczne swiaty duzej skali i pomiar pamieci / czasu audytora ramek (audyt_tablic.audytuj_ramki).

Swiat przypomina uklad KVM-2 K0 (188 785 lisci fizycznych, 443 tablice): baza jadra z HHDM (liscie 4 KiB w niskich
4 MiB, nad obrazem i na koncu RAM, reszta 2 MiB), tozsamosc 4 KiB, okno obrazu (3 segmenty), wspolne mapowania
dynamiczne jadra gornej polowy, region IST (3 sloty: guard / 8 stron stosu / guard / wypelnienie); klony z gleboka
kopia tozsamosci (prywatne tablice dolnej polowy, wspolne gornej), danymi uzytkownika, kodem zapieczetowanym (U+X RO,
aliasy bezposrednie RO), SHM (rekordy) i rekordem nierozstrzygnietego wycofania (proces KONCZACY).
Warianty: legalny (oczekiwany PASS), gesty (duza gestosc naruszen: HHDM nad framebufferem/wylaczeniem i mapowania
wolnych ramek), znieksztalcony (wspoldzielona tablica prywatna, PS w PML4, tablica na dwoch poziomach), konteksty
(dolna polowa klonu z dwoma wpisami PML4 na to samo poddrzewo - kazdy lisc ma kontekst dodatkowy).

Pamiec: tablice fikstury jako array('Q') (8 B/wpis). Pomiar: tracemalloc (szczyt alokacji Pythona audytu, osobno
pamiec tablic wejsciowych) i punkty faz audytora (wej['_pomiar']); ru_maxrss procesu; czas.
Uzycie: pomiar_audytora_aud_6s5a.py --korzenie R --cel-lisci N [--wariant legalny|gesty|znieksztalcony|konteksty]
        [--tracemalloc] [--budzet-mib 640] [--wyjscie PLIK.json]
"""
import argparse
import array
import importlib.util
import json
import pathlib
import resource
import sys
import time
import tracemalloc

KORZEN = pathlib.Path(__file__).resolve().parents[2]
# --modul SCIEZKA (przed innymi argumentami): pomiar innej wersji audytora (np. kopii sprzed 6-S.5a-AUD) na tym samym swiecie
_MODUL = sys.argv[sys.argv.index('--modul') + 1] if '--modul' in sys.argv else KORZEN / 'narzedzia/brb/audyt_tablic.py'
spec = importlib.util.spec_from_file_location('audyt_tablic', _MODUL)
A = importlib.util.module_from_spec(spec)
spec.loader.exec_module(A)

P, W, U, PS, G, SH = 1, 2, 4, 0x80, 0x100, 0x200
NX = 1 << 63
M = A.MASKA_ADRESU
RAM_KONIEC = 0x7FFE0000                       # 2 GiB - 128 KiB (jak e820 QEMU dla 2048 MiB)
OBRAZ_PA, OBRAZ_STRON = 0x7D10A000, 6640
FB_PA, FB_DL = 0x80000000, 0x384000
POOL_TABLIC = 0x10000000
POOL_DYN = 0x20000000
POOL_UZ = 0x40000000
VA_DYN = 0xFFFF900000000000
VA_IST = 0xFFFF940000200000
VA_OBRAZ = 0xFFFFFFFF80000000
N_TOZS = 22490
N_DYN = 126500
STANY_ZYWE = {'GOTOWY', 'ZABLOKOWANY'}


class Swiat:
    def __init__(self):
        self.t = {}
        self.nast_tab = POOL_TABLIC
        self.zajete = []                       # (od, do) PA zajete (przydzielone) poza tablicami
        self.baza = self.nowa()

    def nowa(self):
        pa, self.nast_tab = self.nast_tab, self.nast_tab + 0x1000
        self.t[pa] = array.array('Q', bytes(4096))
        return pa

    def mapuj(self, korzen, va, pa, flagi, rozmiar=0x1000, posrednie=P | W):
        poziom_liscia = {0x1000: 1, 1 << 21: 2, 1 << 30: 3}[rozmiar]
        tab = korzen
        for poziom in (4, 3, 2, 1):
            i = (va >> (12 + 9 * (poziom - 1))) & 511
            if poziom == poziom_liscia:
                self.t[tab][i] = pa | flagi | (PS if poziom > 1 else 0)
                return
            e = self.t[tab][i]
            if not e & 1:
                n = self.nowa()
                self.t[tab][i] = n | posrednie
            else:
                self.t[tab][i] = e | (posrednie & (W | U))
            tab = self.t[tab][i] & M

    def kopia(self, pa, poziom):
        n = self.nowa()
        for i, e in enumerate(self.t[pa]):
            if e & 1 and poziom > 1 and not e & PS:
                e = self.kopia(e & M, poziom - 1) | (e & ~M & ((1 << 64) - 1))
            self.t[n][i] = e
        return n


def zbuduj(korzenie, cel, wariant):
    s = Swiat()
    b = s.baza
    kod_ramki = []                             # ramki kodu zapieczetowanego (aliasy bezposrednie RO)
    # ---- przydzial ramek uzytkownika i kodu z puli; kod w niskich 4 MiB (HHDM 4 KiB, wiec alias RO mozliwy)
    for i in range(64):
        kod_ramki.append(0x300000 + i * 0x1000)
    kod_set = set(kod_ramki)
    # ---- HHDM
    n_hhdm = 0
    pa = 0
    while pa < RAM_KONIEC:
        w_obrazie = pa < OBRAZ_PA + OBRAZ_STRON * 0x1000 + 0x200000 and pa + 0x200000 > OBRAZ_PA - 0x200000
        if pa >= 0x400000 and not w_obrazie and pa + 0x200000 <= RAM_KONIEC and not pa & 0x1FFFFF:
            s.mapuj(b, A.HHDM + pa, pa, P | W | NX, rozmiar=1 << 21)
            pa += 0x200000
        else:
            if 0x9F000 <= pa < 0x100000:       # dziura mapy pamieci (nie RAM) - bez HHDM
                pa += 0x1000
                continue
            tekst = OBRAZ_PA <= pa < OBRAZ_PA + 2000 * 0x1000   # HHDM nad tekstem obrazu tylko do odczytu
            s.mapuj(b, A.HHDM + pa, pa, P | NX | (0 if pa in kod_set or tekst else W))
            pa += 0x1000
        n_hhdm += 1
    if wariant == 'gesty':                     # HHDM nad framebufferem (wylaczenie) - 900 lisci nieautoryzowanych
        for i in range(900):
            s.mapuj(b, A.HHDM + FB_PA + i * 0x1000, FB_PA + i * 0x1000, P | W | NX)
    # ---- tozsamosc bazy (4 KiB, VA == PA), aliasy kodu RO
    for f in range(N_TOZS):
        pa = f << 12
        s.mapuj(b, pa, pa, P | NX | (0 if pa in kod_set else W))
    # ---- okno obrazu: 3 segmenty (RX, R, RW)
    seg = []
    granice = [(0, 2000, False, True), (2000, 3640, False, False), (3640, OBRAZ_STRON, True, False)]
    for od, do, w_, x_ in granice:
        seg.append({'va_od': VA_OBRAZ + od * 0x1000, 'va_do': VA_OBRAZ + do * 0x1000, 'pa_od': OBRAZ_PA + od * 0x1000,
                    'w': w_, 'x': x_})
        for i in range(od, do):
            s.mapuj(b, VA_OBRAZ + i * 0x1000, OBRAZ_PA + i * 0x1000, P | (W if w_ else 0) | (0 if x_ else NX) | G)
    # ---- dynamiczne mapowania jadra (gorna polowa, wspolne)
    for i in range(N_DYN):
        s.mapuj(b, VA_DYN + i * 0x1000, POOL_DYN + i * 0x1000, P | W | NX | G)
    s.zajete.append((POOL_DYN, POOL_DYN + N_DYN * 0x1000))
    # ---- IST: 3 sloty po 64 KiB: guard 4 KiB | stos 32 KiB | guard 4 KiB | wypelnienie (bez mapowan)
    ist_pa = POOL_DYN + N_DYN * 0x1000
    for slot in range(3):
        for j in range(8):
            s.mapuj(b, VA_IST + slot * 0x10000 + 0x1000 + j * 0x1000, ist_pa, P | W | NX | G)
            ist_pa += 0x1000
    s.zajete.append((POOL_DYN + N_DYN * 0x1000, ist_pa))
    # ---- klony
    n_bazy = n_hhdm + N_TOZS + OBRAZ_STRON + N_DYN + 24 + (900 if wariant == 'gesty' else 0)
    n_klonow = korzenie - 1
    na_klon = max(0, -(-(cel - n_bazy) // n_klonow) - N_TOZS) if n_klonow else 0
    klony, procesy, shm = [], [], []
    nast_uz = POOL_UZ
    for c in range(n_klonow):
        k = s.nowa()
        for i in range(256, 512):
            k_e = s.t[b][i]
            s.t[k][i] = k_e
        s.t[k][0] = s.kopia(s.t[b][0] & M, 3) | (s.t[b][0] & ~M & ((1 << 64) - 1))
        klony.append(k)
        stan = 'KONCZACY' if c == n_klonow - 1 and n_klonow > 1 else 'GOTOWY'
        procesy.append((c + 1, stan, k))
        va = 0x10000000
        for j in range(8):                      # kod zapieczetowany: U+X RO
            s.mapuj(k, va, kod_ramki[(c * 8 + j) % 64], P | U, posrednie=P | W | U)
            va += 0x1000
        n_dane = max(0, na_klon - 8 - 4)
        for j in range(n_dane):
            s.mapuj(k, va, nast_uz, P | W | U | NX, posrednie=P | W | U)
            va += 0x1000
            nast_uz += 0x1000
        for j in range(4):                      # SHM: ramki wspolne wszystkich klonow
            s.mapuj(k, 0x4000000000 + j * 0x1000, 0x7C000000 + j * 0x1000, P | W | U | NX | SH, posrednie=P | W | U)
            shm.append((k, 0x4000000000 + j * 0x1000, 0x7C000000 + j * 0x1000))
        if stan == 'KONCZACY':                  # rekord wycofania: lisc usuniety
            shm.append((k, 0x4000200000, 0x7C100000, True))
        if wariant == 'gesty':                  # mapowania wolnych ramek (U) - 2000 naruszen na klon
            for j in range(2000):
                s.mapuj(k, 0x5000000000 + j * 0x1000, 0x7A000000 + j * 0x1000, P | U | NX, posrednie=P | W | U)
        if wariant == 'konteksty':              # drugi wpis PML4 na to samo poddrzewo danych
            s.t[k][3] = s.t[k][0]
    s.zajete.append((POOL_UZ, nast_uz))
    s.zajete.append((0x7C000000, 0x7C004000))
    if wariant == 'znieksztalcony' and len(klony) >= 2:
        s.t[klony[1]][5] = s.t[klony[0]][0]     # prywatna tablica wspoldzielona przez dwa klony
        s.t[klony[0]][7] = 0x9000 | P | PS      # PS w PML4
        pdpt = s.t[klony[0]][0] & M
        s.t[klony[0]][9] = pdpt | P | W | U     # ta sama tablica jako PDPT i ... (poziom 3 z PML4) - legalne
        pd = s.t[pdpt][0] & M
        s.t[pdpt][11] = (s.t[pd][0] & M) | P | W | U   # PT jako PD (tablica na dwoch poziomach)
    # ---- PMM: dostepne = RAM poza stalymi rezerwacjami; wolne = dostepne poza przydzielonymi
    ramki_ram = RAM_KONIEC >> 12
    dostepne = bytearray(b'\xff' * (ramki_ram // 8)) + bytearray((1 << 17) - ramki_ram // 8)
    for f in range((ramki_ram // 8) * 8, ramki_ram):
        dostepne[f >> 3] |= 1 << (f & 7)

    def zeruj(mapa, od, do):
        for f in range(od >> 12, do >> 12):
            mapa[f >> 3] &= ~(1 << (f & 7))
    zeruj(dostepne, 0, 0x100000)
    zeruj(dostepne, OBRAZ_PA, OBRAZ_PA + OBRAZ_STRON * 0x1000)
    zeruj(dostepne, 0x7D0B0000, 0x7D0B7000)
    wolne = bytearray(dostepne)
    for od, do in s.zajete + [(POOL_TABLIC, s.nast_tab), (0x300000, 0x340000)]:
        zeruj(wolne, od, do)
    if wariant == 'gesty':                      # ramki 0x7A000000.. sa wolne (domyslnie)
        pass
    kontrakt = [{'poczatek': OBRAZ_PA, 'dlugosc': OBRAZ_STRON * 0x1000, 'rodzaj': 1, 'flagi': 0},
                {'poczatek': 0x7D0B6000, 'dlugosc': 0x578, 'rodzaj': 3, 'flagi': 2},
                {'poczatek': 0x7D0B0000, 'dlugosc': 0x6000, 'rodzaj': 6, 'flagi': 0},
                {'poczatek': FB_PA, 'dlugosc': FB_DL, 'rodzaj': 5, 'flagi': 1}]
    mmio = [(0xFEE00000, 0xFEE01000), (0xFEC00000, 0xFEC01000)]     # stale architektoniczne LAPIC / IOAPIC
    wej = {'baza': b, 'korzenie': klony, 'liczba_rejestru': len(klony), 'cr3_cpu': b, 'procesy': procesy, 'nxe': True,
           'cpu': {'maxphyaddr': 40, 'page1gb': True, 'zweryfikowane': True, 'zrodlo': 'fikstura-pomiarowa'},
           'pmm': {'wolne': bytes(wolne), 'dostepne': bytes(dostepne)}, 'segmenty': seg, 'shm': shm,
           'stany_zywe': STANY_ZYWE,
           'rozruch': {'mapa_pamieci': [(0, 0x9FC00, 1), (0x9FC00, 0x400, 2), (0xF0000, 0x10000, 2),
                                        (0x100000, RAM_KONIEC - 0x100000, 1), (RAM_KONIEC, 0x20000, 2)],
                       'kontrakt': kontrakt, 'mmio': mmio, 'zrodla': {'fikstura': 'pomiar'}},
           'hhdm': {'zakresy': [(0, 0x9F000), (0x100000, RAM_KONIEC), (OBRAZ_PA, OBRAZ_PA + OBRAZ_STRON * 0x1000)],
                    'wylaczenia': [(FB_PA, FB_PA + FB_DL)] + mmio, 'przepelnione': False}}
    return s, wej


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--korzenie', type=int, required=True)
    a.add_argument('--cel-lisci', type=int, required=True)
    a.add_argument('--wariant', default='legalny', choices=('legalny', 'gesty', 'znieksztalcony', 'konteksty'))
    a.add_argument('--tracemalloc', action='store_true')
    a.add_argument('--budzet-mib', type=int, default=A.BUDZET_PAMIECI_MIB)
    a.add_argument('--wyjscie')
    a.add_argument('--modul')
    o = a.parse_args()
    t0 = time.monotonic()
    if o.tracemalloc:
        tracemalloc.start()
    s, wej = zbuduj(o.korzenie, o.cel_lisci, o.wariant)
    czas_budowy = time.monotonic() - t0
    wej['budzet_pamieci_mib'] = o.budzet_mib
    fazy = []
    if o.tracemalloc:
        wejscie_b, _ = tracemalloc.get_traced_memory()
        tracemalloc.reset_peak()

        def pomiar(nazwa):
            biez, szczyt = tracemalloc.get_traced_memory()
            fazy.append({'faza': nazwa, 'biezaca_mib': round((biez - wejscie_b) / 2**20, 2),
                         'szczyt_od_poprzedniej_mib': round((szczyt - wejscie_b) / 2**20, 2)})
            tracemalloc.reset_peak()
        wej['_pomiar'] = pomiar
    rss_przed = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    t1 = time.monotonic()
    w = A.audytuj_ramki(A.CzytnikSlownikowy(s.t), wej)
    czas = time.monotonic() - t1
    wynik = {'korzenie': w['korzenie'], 'wariant': o.wariant, 'cel_lisci': o.cel_lisci,
             'liscie_fizyczne': w['liscie_fizyczne'], 'liscie_logiczne': w['liscie_logiczne'], 'tablice': w['tablice'],
             'konteksty_dodatkowe': w.get('konteksty_dodatkowe', 0), 'werdykt': w['werdykt'], 'modul': str(_MODUL),
             'naruszen': sum(w['rodzaje'].values()), 'rodzaje': w['rodzaje'], 'braki': w['braki'][:3],
             'naruszenia_zapisane': len(w['naruszenia']), 'klasy': w['klasy'], 'segmenty': w['segmenty_rozliczenia'],
             'czas_audytu_s': round(czas, 2), 'czas_budowy_s': round(czas_budowy, 2),
             'maxrss_przed_audytem_mib': round(rss_przed / 1024, 1),
             'maxrss_mib': round(resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024, 1),
             'szacunek_budzetu_mib': A.szacunek_pamieci(w['liscie_fizyczne'] + w.get('konteksty_dodatkowe', 0), w['tablice']) >> 20,
             'budzet_mib': o.budzet_mib, 'tracemalloc': o.tracemalloc}
    if o.tracemalloc:
        wynik['wejscie_tablice_mib'] = round(wejscie_b / 2**20, 2)
        wynik['fazy'] = fazy
        wynik['szczyt_audytu_mib'] = max((f['szczyt_od_poprzedniej_mib'] for f in fazy), default=None)
        n = w['liscie_fizyczne'] + w.get('konteksty_dodatkowe', 0)
        if n:
            wynik['szczyt_audytu_b_na_lisc'] = round(wynik['szczyt_audytu_mib'] * 2**20 / n, 1)
    tekst = json.dumps(wynik, indent=1, ensure_ascii=False)
    print(tekst)
    if o.wyjscie:
        pathlib.Path(o.wyjscie).write_text(tekst + '\n', encoding='utf-8')
    return 0


if __name__ == '__main__':
    sys.exit(main())
