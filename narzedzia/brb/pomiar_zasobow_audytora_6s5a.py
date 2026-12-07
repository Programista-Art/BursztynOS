#!/usr/bin/env python3
"""Faza 6-S.5a akceptacja: oszacowanie najgorszego przypadku pamieci audytora ramek (audyt_tablic.audytuj_ramki).

NIE alokuje pelnego zestawu najgorszego przypadku. Mierzy MALE, reprezentatywne swiaty syntetyczne (n fizycznych
lisci 4 KiB, n << MAKS_LISCI) w OSOBNYM podprocesie na punkt (tracemalloc: szczyt sterty Pythona, w tym tablice
wejsciowe w postaci uzywanej przez czytnik QEMU - lista 512 int na tablice; ru_maxrss: caly proces), a nastepnie
ekstrapoluje liniowo (dopasowanie najmniejszych kwadratow, wspolczynnik na lisc i na tablice) do granic kontraktu
zasobowego. Warianty:
  prywatne      - liscie w prywatnych tablicach klonow (stan legalny), 1/8 lisci SHARED z rekordami SHM;
  wspoldzielone - kazda tablica PT dolnej polowy osiagalna z 4 korzeni (naruszenie; zbiory 'widoczny_z');
  naruszenia    - kazdy lisc tworzy naruszenie (wolna ramka zmapowana) - szczegoly ograniczone do 4096.
Uzycie: pomiar_zasobow_audytora_6s5a.py KATALOG [--punkty 4096,8192,16384,32768]
        (wewnetrznie: --punkt WARIANT N PLIK_JSON)
"""
import json
import os
import pathlib
import resource
import subprocess
import sys
import time
import tracemalloc

TU = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(TU))

P, W, U, NX, SH = 1, 2, 4, 1 << 63, 0x200
CPU = {'maxphyaddr': 46, 'page1gb': True, 'zweryfikowane': True, 'zrodlo': 'pomiar-syntetyczny'}


def swiat(wariant, n):
    """Tablice {pa: [512 int]} - wartosci tworzone jako nowe obiekty int (jak w czytniku QEMU)."""
    t = {}
    nast = [0x40000000]                                    # tablice od 1 GiB (poza domena alokowalna PMM fikstury)

    def nowa():
        pa = nast[0]
        nast[0] += 0x1000
        t[pa] = [0] * 512
        return pa
    baza = nowa()
    pt_n = max(1, n // 512)
    korzeni = min(256, max(1, pt_n))
    klony = [nowa() for _ in range(korzeni)]
    procesy = [(i + 1, 'GOTOWY', k) for i, k in enumerate(klony)]
    shm, ramka = [], 0x100000
    pts = []
    for j in range(pt_n):                                   # PT j -> klon j % korzeni, wlasne PD/PDPT
        k = klony[j % korzeni]
        pdpt, pd, pt = nowa(), nowa(), nowa()
        idx4 = 1 + (j // korzeni)                           # kolejne sloty PML4 dolnej polowy klonu
        t[k][idx4] = pdpt | P | W | U
        t[pdpt][0] = pd | P | W | U
        t[pd][0] = pt | P | W | U
        pts.append((k, pt, idx4))
        for i in range(512):
            sh = (i % 8 == 0)
            t[pt][i] = int(ramka | P | W | U | NX | (SH if sh else 0))
            if sh:
                shm.append((k, (idx4 << 39) | (i << 12), ramka))
            ramka += 0x1000
    if wariant == 'wspoldzielone':                          # ta sama PT z 3 dodatkowych korzeni (naruszenie)
        pam = {}

        def tab_pod(klucz, rodzic, idx):
            if klucz not in pam:
                pam[klucz] = nowa()
                t[rodzic][idx] = pam[klucz] | P | W | U
            return pam[klucz]
        for j, (k, pt, idx4) in enumerate(pts):
            for d in range(1, 4):
                k2 = klony[(j + d) % korzeni]
                if k2 == k:
                    continue
                pdpt = tab_pod((k2, d), k2, 200 + d)
                pd = tab_pod((k2, d, j // 512), pdpt, j // 512)
                t[pd][j % 512] = pt | P | W | U
    wolne = bytearray(1 << 17)
    dostepne = bytearray(b'\xff' * (1 << 15)) + bytearray((1 << 17) - (1 << 15))   # RAM 1 GiB dostepny
    if wariant == 'naruszenia':
        wolne[:] = dostepne                                 # kazda ramka "wolna" -> kazdy lisc to naruszenie
    wej = dict(baza=baza, korzenie=klony, liczba_rejestru=len(klony), cr3_cpu=baza, procesy=procesy, nxe=True,
               cpu=dict(CPU), pmm={'wolne': bytes(wolne), 'dostepne': bytes(dostepne)}, segmenty=[], shm=shm,
               stany_zywe={'GOTOWY'})
    return t, wej


def punkt(wariant, n, plik):
    import audyt_tablic as A
    tracemalloc.start()
    t0 = time.monotonic()
    t, wej = swiat(wariant, n)
    po_wejsciu = tracemalloc.get_traced_memory()[0]
    w = A.audytuj_ramki(A.CzytnikSlownikowy(t), wej)
    biezaca, szczyt = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    wynik = {'wariant': wariant, 'n_lisci': w['liscie_fizyczne'], 'tablice': w['tablice'], 'korzenie': w['korzenie'],
             'werdykt': w['werdykt'], 'rodzaje': w['rodzaje'], 'braki': w['braki'][:2],
             'naruszenia_zapisane': len(w['naruszenia']), 'segmenty': w['segmenty_rozliczenia'],
             'odwiedziny': w['zasoby'].get('odwiedziny_wpisow'), 'wejscie_b': po_wejsciu, 'szczyt_b': szczyt,
             'audyt_b': szczyt - po_wejsciu, 'czas_s': round(time.monotonic() - t0, 3),
             'maxrss_mib': round(resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024, 1)}
    json.dump(wynik, open(plik, 'w'), indent=1)


def weryfikacja_budzetu(n, budzet_mib, plik):
    """Szacunek budzetu vs rzeczywisty szczyt (tracemalloc) dla swiata n lisci; przy malym budzecie - NIEKOMPLETNE."""
    import audyt_tablic as A
    t, wej = swiat('wspoldzielone', n)
    wej['budzet_pamieci_mib'] = budzet_mib
    tracemalloc.start()
    t0 = time.monotonic()
    w = A.audytuj_ramki(A.CzytnikSlownikowy(t), wej)
    _, szczyt = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    json.dump({'n': n, 'budzet_mib': budzet_mib, 'werdykt': w['werdykt'], 'braki': w['braki'][:1],
               'liscie': w['liscie_fizyczne'], 'tablice': w['tablice'], 'szczyt_audytu_b': szczyt,
               'szacunek_b': A.szacunek_pamieci(w['liscie_fizyczne'], w['tablice']) if w['liscie_fizyczne'] else None,
               'czas_s': round(time.monotonic() - t0, 2)}, open(plik, 'w'), indent=1)


def dopasuj(xs, ys):
    """Najmniejsze kwadraty y = a + b x."""
    n = len(xs)
    mx, my = sum(xs) / n, sum(ys) / n
    b = sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sum((x - mx) ** 2 for x in xs)
    return my - b * mx, b


def main():
    if sys.argv[1:2] == ['--punkt']:
        punkt(sys.argv[2], int(sys.argv[3]), sys.argv[4])
        return 0
    if sys.argv[1:2] == ['--budzet']:
        weryfikacja_budzetu(int(sys.argv[2]), float(sys.argv[3]), sys.argv[4])
        return 0
    kat = pathlib.Path(sys.argv[1]).resolve()
    kat.mkdir(parents=True, exist_ok=True)
    punkty = [4096, 8192, 16384, 32768]
    if '--punkty' in sys.argv:
        punkty = [int(x) for x in sys.argv[sys.argv.index('--punkty') + 1].split(',')]
    import audyt_tablic as A
    granice = {'MAKS_LISCI': A.MAKS_LISCI, 'MAKS_TABLIC': A.MAKS_TABLIC, 'MAKS_KORZENI': A.MAKS_KORZENI,
               'MAKS_ODWIEDZIN_WPISOW': A.MAKS_ODWIEDZIN_WPISOW, 'MAKS_NARUSZEN_ZAPISANYCH': A.MAKS_NARUSZEN_ZAPISANYCH}
    wyniki = {}
    for wariant in ('prywatne', 'wspoldzielone', 'naruszenia'):
        wyniki[wariant] = []
        for n in punkty:
            plik = kat / f'{wariant}-{n}.json'
            subprocess.run([sys.executable, '-I', str(pathlib.Path(__file__).resolve()), '--punkt', wariant, str(n),
                            str(plik)], check=True, timeout=600)
            r = json.load(open(plik))
            wyniki[wariant].append(r)
            print(f"{wariant:13s} n={r['n_lisci']:6d} tablic={r['tablice']:5d} wejscie={r['wejscie_b'] / 2**20:7.1f} MiB "
                  f"szczyt={r['szczyt_b'] / 2**20:7.1f} MiB audyt={r['audyt_b'] / 2**20:7.1f} MiB rss={r['maxrss_mib']:6.1f} "
                  f"t={r['czas_s']:.2f}s {r['werdykt']}", flush=True)
    ekstr = {}
    for wariant, rs in wyniki.items():
        xs = [r['n_lisci'] for r in rs]
        a_s, b_s = dopasuj(xs, [r['szczyt_b'] for r in rs])
        a_a, b_a = dopasuj(xs, [r['audyt_b'] for r in rs])
        a_r, b_r = dopasuj(xs, [r['maxrss_mib'] for r in rs])
        tab_na_lisc = max(r['tablice'] / r['n_lisci'] for r in rs)
        n_max = A.MAKS_LISCI
        ekstr[wariant] = {
            'bajtow_na_lisc_szczyt': round(b_s, 1), 'bajtow_na_lisc_audyt': round(b_a, 1),
            'mib_rss_na_lisc': b_r, 'rss_staly_mib': round(a_r, 1),
            'szczyt_przy_MAKS_LISCI_mib': round((a_s + b_s * n_max) / 2**20, 1),
            'rss_przy_MAKS_LISCI_mib': round(a_r + b_r * n_max, 1),
            'tablice_na_lisc_w_pomiarze': round(tab_na_lisc, 5)}
    # Najgorszy przypadek kontraktu: MAKS_LISCI lisci + MAKS_TABLIC tablic wejscia (lista 512 int na tablice).
    # Koszt tablicy wejsciowej mierzony osobno (lista + 512 nowych int), doliczany dla tablic ponad wariant pomiaru.
    tracemalloc.start()
    tab = [[int(0x100000 + i * 0x1000 + 7) for i in range(512)] for _ in range(64)]
    koszt_tablicy = tracemalloc.get_traced_memory()[0] / 64
    tracemalloc.stop()
    del tab
    najgorszy = max(e['szczyt_przy_MAKS_LISCI_mib'] for e in ekstr.values())
    dodatek_tablic = A.MAKS_TABLIC * koszt_tablicy / 2**20
    raport = {'granice': granice, 'punkty': wyniki, 'ekstrapolacja': ekstr, 'koszt_tablicy_wejscia_b': round(koszt_tablicy),
              'najgorszy_szczyt_lisci_mib': najgorszy,
              'dodatek_MAKS_TABLIC_wejscia_mib': round(dodatek_tablic, 1),
              'oszacowanie_konserwatywne_mib': round(najgorszy + dodatek_tablic + 64, 1),
              'uwagi': 'szczyt sterty Pythona (tracemalloc) liniowo ekstrapolowany; +64 MiB na interpreter i fragmentacje; '
                       'dodatek tablic liczony w pelnej wysokosci (bez odliczenia tablic juz w wariancie) - zachowawczo'}
    json.dump(raport, open(kat / 'raport.json', 'w'), indent=1, ensure_ascii=False)
    print(json.dumps({k: raport[k] for k in ('ekstrapolacja', 'koszt_tablicy_wejscia_b', 'najgorszy_szczyt_lisci_mib',
                                             'dodatek_MAKS_TABLIC_wejscia_mib', 'oszacowanie_konserwatywne_mib')},
                     indent=1, ensure_ascii=False))
    return 0


if __name__ == '__main__':
    sys.exit(main())
