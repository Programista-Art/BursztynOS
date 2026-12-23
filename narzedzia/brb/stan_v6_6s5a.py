#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V6: SUROWE dowody stanu produkcyjnego z migawki artefaktu diagnostycznego v6 (format 5).

Wejscie: migawka (migawka_6s5a.wczytaj_migawke) z obszarem 'stan-v6' = konkatenacja symboli ukladu stan_v6 w porzadku
kluczy (adresy i rozmiary z ELF, pola z DWARF - uklad_jadra_kvm3, sekcja stan_v6). Zadnych przesuniec wpisanych na stale.

Rozdzielenie DOWODU od INTERPRETACJI:
  - 'surowe': kazdy symbol (adres, dlugosc, SHA-256, hex dla malych) - dowod bez twierdzen;
  - 'dekodowane': wylacznie pola opisane ukladem (liczniki PMM/HHDM/SHM/DMA/VMM/stosow, sterowniki GPU, urzadzenia VirtIO);
  - 'interpretacja': klasy - nigdy uprawnienia.
Klasy backingu VirtIO-GPU (GPU-SAFE):
  ZYWY              - fb / kursor / stary zasob z vaddr != 0 (przylaczony lub w uzyciu; urzadzenie ma dostep);
  DOSTEP_MOZLIWY    - rekord zatrzymania: urzadzenie moze miec dostep; zwolnienie dopiero po potwierdzonym resecie;
  ODMOWA_PMM        - rekord terminalny: reset potwierdzony, PMM odmowil fizycznego zwolnienia; nigdy ponawiany;
  POTWIERDZONE      - backing_licznik_zwolnione: licznik historyczny potwierdzonych zwolnien (BEZ tozsamosci).
ZATRZYMANA TOZSAMOSC FIZYCZNA NIE JEST UPRAWNIENIEM DO ZWOLNIENIA. BRAK DANYCH NIE JEST ZEREM (brak obszaru / niespojna
dlugosc / nieznany stan = NIEKOMPLETNE). Ten modul nie twierdzi, ze scenariusz V6 wykonal zmiane trybu ani reset GPU.

6-S.5a-KVM3-V6-AUD-R (D1/D2):
  - ROZLACZNOSC (D1, zawsze dla formatu 5): oba przydzialy diagnostyczne - obraz fikstury (DOKLADNIE 128 stron, deskryptor
    diag-obraz) i magazyn zdarzen (DOKLADNIE 80 stron, deskryptor diag-zdarzenia walidowany migawka.magazyn_v4) - kazdy
    z PELNA kontrola przedzialu (migawka.przedzial_magazynu: domena PMM, okno HHDM, kanonicznosc, przepelnienie) i KAZDA
    strona przez rzeczywiste tablice migawki (translacja HHDM na pa + i*4096, supervisor, RW, NX, ramka przydzielona w PMM);
    nastepnie przedzialy fizyczne [pa, pa + strony*4096) rozlaczne (arytmetyka bez zawijania) ORAZ zbior ramek z
    translacji = dokladnie 208 roznych ramek. Brak / obciety / niepoprawny deskryptor NIGDY nie jest pustym przedzialem.
    WAZNOSC KAZDEGO BUFORA Z OSOBNA NIE JEST ROZLACZNA WLASNOSCIA.
  - PROFIL 'pozytywny-v6' (D2, tylko na zadanie - punkt pozytywny kontraktu natywnej sesji V6): wymagane
    pmm_zainicjalizowany == 1 i direct_map_aktywny == 1, tozsamosc migawki == kontrakt (migawka.sprawdz_tozsamosc),
    rozlacznosc ZWERYFIKOWANA. Bez profilu warunki punktu nie sa narzucane (formaty historyczne, migawki wczesnego
    rozruchu / sciezek awaryjnych). ZDEKODOWANE NIE JEST ZWALIDOWANE.
  - statusy: ZDEKODOWANE (bez profilu, 0) | ZWALIDOWANE (profil, 0) | NARUSZENIE (wykazane naruszenie niezmiennika, 1) |
    NIEKOMPLETNE (dowod znieksztalcony / niepelny / niezgodna tozsamosc, 2). Oba bledne statusy blokuja akceptacje.
Uzycie: stan_v6_6s5a.py KATALOG_MIGAWKI [--wyjscie J.json] [--profil pozytywny-v6 --kontrakt K.json --punkt NAZWA]
        kody: 0 ZDEKODOWANE/ZWALIDOWANE, 1 NARUSZENIE, 2 NIEKOMPLETNE, 64 bledne argumenty
"""
import argparse
import hashlib
import json
import pathlib
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import migawka_6s5a as M  # noqa: E402
import audyt_tablic as A  # noqa: E402
import atrybucja_tablic_6s5a as T  # noqa: E402

MAGIA_OBRAZU, WERSJA_OBRAZU, STRONY_OBRAZU, ROZMIAR_OBRAZU = 0x3652365A4152424F, 1, 128, 512 * 1024
STRONY_MAGAZYNU_V6 = 80
RAMKI_DIAGNOSTYCZNE_V6 = STRONY_OBRAZU + STRONY_MAGAZYNU_V6          # 208 roznych ramek
PROFIL_POZYTYWNY = 'pozytywny-v6'
FLAGI_PUNKTU_POZYTYWNEGO = ('pmm_zainicjalizowany', 'direct_map_aktywny')
KODY = {'ZDEKODOWANE': 0, 'ZWALIDOWANE': 0, 'NARUSZENIE': 1, 'NIEKOMPLETNE': 2}

STANY_BACKINGU = {0: 'PUSTY', 1: 'DOSTEP_MOZLIWY', 2: 'ODMOWA_PMM'}
STANY_DMA = {0: 'PUSTY', 1: 'ZYWY', 2: 'ZWOLNIONY', 3: 'ZATRZYMANY', 4: 'NIEROZSTRZYGNIETY', 5: 'ANOMALIA'}
LICZNIKI = ('g_zatrzymane_ramki', 'g_zatrzymane_przed_hhdm', 'g_odmowy_sanityzacji', 'g_odmowy_straznika',
            'shm_ramki_zatrzymane', 'shm_ramki_nierozstrzygniete', 'g_przestrzenie_zatrzymane', 'g_ramki_procesu_zatrzymane',
            'g_tablice_przydzielone', 'g_tablice_zwolnione', 'g_dma_zatrzymane', 'g_dma_anomalie', 'g_dma_nierozstrzygniete',
            'g_dma_odmowy_nadpisania', 'g_dma_odmowy_terminalne', 'g_dma_bez_uprawnien', 'g_dma_bez_wyciszenia')
FLAGI = ('pmm_zainicjalizowany', 'direct_map_aktywny', 'g_stosy_zainicjalizowane')
UWAGA = 'zatrzymana tozsamosc fizyczna nie jest uprawnieniem do zwolnienia, mapowania ani dostepu'


class Niekompletne(Exception):
    pass


def rozbij(m):
    sv = (m['meta'].get('uklad') or {}).get('stan_v6')
    if not isinstance(sv, dict) or not sv.get('symbole') or set(sv['symbole']) != set(sv.get('rozmiary') or {}):
        raise Niekompletne('uklad bez sekcji stan_v6 (artefakt nie jest formatem 5 albo uklad niespojny)')
    b = m['obszary'].get('stan-v6')
    if b is None:
        raise Niekompletne('brak obszaru stan-v6 w migawce (brak dowodu nie jest zerem)')
    k = sorted(sv['symbole'])
    if len(b) != sum(sv['rozmiary'][x] for x in k):
        raise Niekompletne(f'obszar stan-v6: dlugosc {len(b)} != suma rozmiarow ukladu')
    w, o = {}, 0
    for x in k:
        n = sv['rozmiary'][x]
        w[x] = bytes(b[o:o + n])
        o += n
    return w, sv


def _u(b, off, n):
    return int.from_bytes(b[off:off + n], 'little')


def gpu(b, ug):
    """Sterowniki VirtIO-GPU: klasy backingu + spojnosc licznika rekordow. Zwraca (lista, problemy)."""
    r, pr = ug['gpu_rozmiar'], []
    if not r or len(b) % r:
        return [], [f'g_gpu_drivers: dlugosc {len(b)} nie jest wielokrotnoscia {r}']
    g_r, maks = ug['gb_rozmiar'], ug['gpu_backing_maks']
    wynik = []
    for i in range(len(b) // r):
        d = b[i * r:(i + 1) * r]
        p = lambda k, n=8: _u(d, ug['gpu_' + k], n)   # noqa: E731
        rek, nieznane = [], []
        for j in range(maks):
            e = d[ug['gpu_backing_zatrzymane'] + j * g_r:ug['gpu_backing_zatrzymane'] + (j + 1) * g_r]
            st = _u(e, ug['gb_stan'], 1)
            if st == 0:
                continue
            if st not in STANY_BACKINGU:
                nieznane.append(j)
            rek.append({'indeks': j, 'stan': STANY_BACKINGU.get(st, f'NIEZNANY({st})'),
                        'resource_id': _u(e, ug['gb_resource_id'], 4), 'vaddr': hex(_u(e, ug['gb_vaddr'], 8)),
                        'frames': hex(_u(e, ug['gb_frames'], 8)), 'pages': _u(e, ug['gb_pages'], 8),
                        'nr_entries': _u(e, ug['gb_nr_entries'], 4)})
        licznik = p('backing_zatrzymanych', 4)
        zywe = []
        for nazwa, va, strony, rid in (('fb', 'fb_vaddr', 'fb_pages', 'resource_id'),
                                       ('kursor', 'cursor_vaddr', 'cursor_pages', 'cursor_resource_id'),
                                       ('stary', 'old_fb_vaddr', 'old_fb_pages', 'old_resource_id')):
            if p(va):
                zywe.append({'rola': nazwa, 'vaddr': hex(p(va)), 'pages': p(strony), 'resource_id': p(rid, 4)})
        aktywny = bool(p('dev') or rek or zywe or licznik)
        if not aktywny:
            continue
        pi = []
        if licznik != len(rek):
            pi.append(f'gpu[{i}]: backing_zatrzymanych {licznik} != liczba niepustych rekordow {len(rek)}')
        if licznik > maks:
            pi.append(f'gpu[{i}]: backing_zatrzymanych {licznik} > pojemnosc {maks}')
        if nieznane:
            pi.append(f'gpu[{i}]: nieznany stan rekordu backingu (indeksy {nieznane})')
        pr += pi
        wynik.append({'indeks': i, 'dev': hex(p('dev')), 'initialized': bool(p('initialized', 1)),
                      'has_error': bool(p('has_error', 1)),
                      'ZYWY': zywe,
                      'DOSTEP_MOZLIWY': [x for x in rek if x['stan'] == 'DOSTEP_MOZLIWY'],
                      'ODMOWA_PMM': [x for x in rek if x['stan'] == 'ODMOWA_PMM'],
                      'POTWIERDZONE_licznik': p('backing_licznik_zwolnione'),
                      'liczniki': {'zatrzymane': p('backing_licznik_zatrzymane'), 'zwolnione': p('backing_licznik_zwolnione'),
                                   'odmowy': p('backing_licznik_odmowy'), 'fence_id': p('backing_fence_id')},
                      'problemy': pi})
    return wynik, pr


def virtio(b, licz, ug):
    r, pr = ug['vd_rozmiar'], []
    if not r or len(b) % r:
        return [], [f'g_virtio_devices: dlugosc {len(b)} nie jest wielokrotnoscia {r}']
    if licz > len(b) // r:
        return [], [f'g_virtio_device_count {licz} > pojemnosc tablicy {len(b) // r}']
    dr, maks, w = ug['dma_rozmiar'], ug['vd_dma_zatrzymane_maks'], []
    for i in range(licz):
        d = b[i * r:(i + 1) * r]
        n = _u(d, ug['vd_dma_zatrzymanych'], 1)
        if n > maks:
            pr.append(f'virtio[{i}]: dma_zatrzymanych {n} > pojemnosc {maks}')
            n = maks
        zap = []
        for j in range(n):
            e = d[ug['vd_dma_zatrzymane'] + j * dr:ug['vd_dma_zatrzymane'] + (j + 1) * dr]
            st = _u(e, ug['dma_stan'], 1)
            zap.append({'stan': STANY_DMA.get(st, f'NIEZNANY({st})'), 'pa': hex(_u(e, ug['dma_physical_address'], 8)),
                        'strony': _u(e, ug['dma_page_count'], 8), 'wynik': _u(e, ug['dma_wynik'], 4), 'uwaga': UWAGA})
        w.append({'indeks': i, 'dma_moze_byc_aktywne': bool(_u(d, ug['vd_dma_moze_byc_aktywne'], 1)),
                  'dma_terminalny': bool(_u(d, ug['vd_dma_terminalny'], 1)), 'zaparkowane': zap})
    return w, pr


def ramki_bufora(m, pa, strony, opis):
    """KAZDA strona [pa, pa + strony*4096) przez rzeczywiste tablice migawki: VA = HHDM + pa + i*4096 tlumaczy sie na
    pa + i*4096, obecna, supervisor, RW, NX (EFER.NXE wymagane); KAZDA ramka przydzielona w PMM (dostepna, niewolna).
    Zwraca (problemy, ramki z translacji). Pierwszy blad przerywa (brak dowodu dla reszty nie jest zgoda)."""
    rej = m['meta'].get('rejestry') or {}
    cr3, efer = rej.get('CR3'), rej.get('EFER')
    if cr3 is None or efer is None or not efer & T.EFER_NXE:
        return [f'{opis}: brak CR3/EFER albo EFER.NXE = 0 (fail-closed)'], []
    pmm = (m['obszary'].get('pmm-wolne'), m['obszary'].get('pmm-dostepne'))
    if None in pmm:
        return [f'{opis}: brak map PMM'], []
    cz = M.CzytnikMigawki(m.get('ramki') or {})
    ramki = []
    for i in range(strony):
        try:
            e = T.efektywne_mapowanie(cz, cr3, A.HHDM + pa + i * M.STRONA)
        except A.BrakDanych as x:
            return [f'{opis}: strona {i}: {x}'], ramki
        if e is None or e[0] != pa + i * M.STRONA or e[1] or not e[2] or not e[3]:
            return [f'{opis}: strona {i}: translacja/uprawnienia niezgodne ({e})'], ramki
        r = e[0] >> 12
        if A.bit_mapy(pmm[0], r) or not A.bit_mapy(pmm[1], r):
            return [f'{opis}: ramka {(r << 12):#x} nie jest przydzielona w PMM'], ramki
        ramki.append(r)
    return [], ramki


def przedzial_stron(pa, strony):
    """Polotwarty przedzial fizyczny [pa, pa + strony*4096) - liczby calkowite bez zawijania (przepelnienie = jawne
    porownanie z 2^64). Wymagane: int (nie bool), pa > 0 i wyrownany, strony > 0, koniec <= 2^64. ValueError inaczej."""
    for nazwa, x in (('pa', pa), ('strony', strony)):
        if not isinstance(x, int) or isinstance(x, bool):
            raise ValueError(f'{nazwa} {x!r} nie jest liczba calkowita')
    if not 0 < pa < M.DOMENA_64 or pa % M.STRONA:
        raise ValueError(f'pa {pa:#x} zerowy, poza domena albo niewyrownany')
    if strony <= 0:
        raise ValueError(f'liczba stron {strony} <= 0')
    koniec = pa + strony * M.STRONA
    if koniec > M.DOMENA_64:
        raise ValueError(f'koniec {koniec:#x} poza 2^64 (przepelnienie)')
    return pa, koniec


def rozlaczne(a, b):
    """a, b = (poczatek, koniec) polotwarte; True gdy brak wspolnej ramki (przylegajace sa rozlaczne)."""
    return a[1] <= b[0] or b[1] <= a[0]


def kontrola_rozlacznosci(m, obraz):
    """D1: rozlaczna wlasnosc fizyczna OBU przydzialow diagnostycznych formatu 5. obraz = wynik kontrola_obrazu
    (None = obraz niezweryfikowany). Zwraca (braki, naruszenia, szczegoly). Magazyn: deskryptor diag-zdarzenia walidowany
    migawka.magazyn_v4 (stan, uzbrojenie, rozmiary z DWARF, przedzial PA/VA), DOKLADNIE 80 stron, surowy magazyn obecny
    i dlugosci z ukladu, kazda strona przez tablice migawki. Nastepnie przedzialy fizyczne rozlaczne i dokladnie 208
    roznych ramek z translacji. Brak dowodu = braki (nigdy pusty przedzial)."""
    u = (m['meta'].get('uklad') or {}).get('diag') or {}
    sz = {'status': 'NIEZWERYFIKOWANA'}
    if u.get('format') != 5:
        return [f'rozlacznosc: format bufora {u.get("format")!r} != 5'], [], sz
    if obraz is None or obraz.get('_ramki') is None:
        return ['rozlacznosc: obraz fikstury niezweryfikowany (brak dowodu nie jest pustym przedzialem)'], [], sz
    d = m['obszary'].get('diag-zdarzenia')
    if d is None:
        return ['rozlacznosc: brak deskryptora magazynu diag-zdarzenia (brak dowodu nie jest pustym przedzialem)'], [], sz
    try:
        pa_m, n_m = M.magazyn_v4(d, u, (m['meta'].get('uklad') or {}).get('mapa_rozmiar'))
    except (M.BladMigawki, KeyError, TypeError) as e:
        return [f'rozlacznosc: deskryptor magazynu odrzucony ({e})'], [], sz
    if u.get('strony_magazynu') != STRONY_MAGAZYNU_V6 or n_m != STRONY_MAGAZYNU_V6 * M.STRONA:
        return [f'rozlacznosc: magazyn {n_m} B / uklad {u.get("strony_magazynu")!r} stron != {STRONY_MAGAZYNU_V6} stron'], [], sz
    o = m['obszary'].get('diag-magazyn')
    if o is None or len(o) != n_m:
        return ['rozlacznosc: brak surowego magazynu albo dlugosc niezgodna z ukladem'], [], sz
    pr, ramki_m = ramki_bufora(m, pa_m, STRONY_MAGAZYNU_V6, 'magazyn zdarzen')
    if pr:
        return [f'rozlacznosc: {x}' for x in pr], [], sz
    pa_o, st_o, ramki_o = int(obraz['pa'], 16), obraz['strony'], obraz['_ramki']
    try:
        po, pm = przedzial_stron(pa_o, st_o), przedzial_stron(pa_m, STRONY_MAGAZYNU_V6)
    except ValueError as e:
        return [f'rozlacznosc: przedzial niepoprawny ({e})'], [], sz
    if st_o != STRONY_OBRAZU or len(ramki_o) != STRONY_OBRAZU or len(ramki_m) != STRONY_MAGAZYNU_V6:
        return [f'rozlacznosc: liczby stron obraz {st_o}/{len(ramki_o)} magazyn {len(ramki_m)} != 128/80'], [], sz
    rozne = len(set(ramki_o) | set(ramki_m))
    sz = {'obraz': [hex(po[0]), hex(po[1]), STRONY_OBRAZU], 'magazyn': [hex(pm[0]), hex(pm[1]), STRONY_MAGAZYNU_V6],
          'rozne_ramki': rozne, 'oczekiwane': RAMKI_DIAGNOSTYCZNE_V6}
    nar = []
    if not rozlaczne(po, pm):
        nar.append(f'rozlacznosc: przedzialy fizyczne obrazu [{po[0]:#x}, {po[1]:#x}) i magazynu [{pm[0]:#x}, {pm[1]:#x}) '
                   'nakladaja sie (podwojna wlasnosc ramek)')
    if rozne != RAMKI_DIAGNOSTYCZNE_V6:
        nar.append(f'rozlacznosc: {rozne} roznych ramek z translacji != {RAMKI_DIAGNOSTYCZNE_V6}')
    sz['status'] = 'NARUSZENIE' if nar else 'ZWERYFIKOWANA'
    return [], nar, sz


def kontrola_obrazu(m):
    """Bufor fikstury Diag6s4::obraz (128 ramek PMM): deskryptor z ukladu (DWARF), stan GOTOWY, metadane zatrzymania ==
    opublikowany przydzial, przedzial PA/VA (migawka.przedzial_magazynu: domena PMM, okno HHDM), KAZDA strona przez
    rzeczywiste tablice migawki: translacja na pa + i*4096, supervisor, RW, NX (EFER.NXE wymagane); KAZDA ramka
    przydzielona w PMM. Te same reguly co dla magazynu zdarzen i kazdej innej ramki (bez wyjatkow audytora)."""
    u = (m['meta'].get('uklad') or {}).get('diag') or {}
    b = m['obszary'].get('diag-obraz')
    if b is None or len(b) != u.get('ob_desk_rozmiar'):
        return ['obraz fikstury: brak deskryptora albo dlugosc niezgodna z ukladem (brak dowodu nie jest zerem)'], None
    p = lambda k, n=8: _u(b, u['ob_' + k], n)   # noqa: E731
    pr = []
    if p('magia') != MAGIA_OBRAZU or p('wersja', 4) != WERSJA_OBRAZU:
        return ['obraz fikstury: magia/wersja'], None
    if p('stan_alokacji', 4) != 1 or p('kod_bledu', 4):
        return [f'obraz fikstury: stan {p("stan_alokacji", 4)} kod {p("kod_bledu", 4)} (zatrzymanie diagnostyczne wymagane)'], None
    pa, va, n, st = p('pa'), p('dane'), p('rozmiar'), p('strony')
    if n != ROZMIAR_OBRAZU or st != STRONY_OBRAZU or p('pa_zatrzymane') != pa or p('strony_zatrzymane') != st:
        return [f'obraz fikstury: przydzial niespojny (rozmiar {n}, strony {st}, zatrzymane {p("pa_zatrzymane"):#x}/'
                f'{p("strony_zatrzymane")}, pa {pa:#x})'], None
    blad = M.przedzial_magazynu(pa, va, n, (m['meta'].get('uklad') or {}).get('mapa_rozmiar'))
    if blad:
        return [f'obraz fikstury: {blad}'], None
    pr, ramki = ramki_bufora(m, pa, st, 'obraz fikstury')
    return pr, {'pa': hex(pa), 'strony': st, 'rozmiar': n, 'uwaga': 'ramki zatrzymane do konca sesji; ' + UWAGA,
                '_ramki': None if pr else ramki}


def walidacja_punktu(dek, rozl, profil, tozsamosc):
    """D2: warunki semantyczne punktu pozytywnego (tylko profil). Zwraca (braki, naruszenia)."""
    if profil is None:
        return [], []
    if profil != PROFIL_POZYTYWNY:
        return [f'nieznany profil walidacji {profil!r}'], []
    braki, nar = [f'tozsamosc: {x}' for x in tozsamosc], []
    for k in FLAGI_PUNKTU_POZYTYWNEGO:
        v = dek['flagi'].get(k)
        if v is None:
            braki.append(f'punkt pozytywny: brak poprawnej wartosci {k} (brak dowodu nie jest zerem)')
        elif v is not True:
            nar.append(f'punkt pozytywny: {k} == 0 (wymagane 1)')
    if rozl.get('status') == 'NIEZWERYFIKOWANA':
        braki.append('punkt pozytywny: rozlacznosc przydzialow diagnostycznych niezweryfikowana')
    return braki, nar


def raport(m, profil=None, tozsamosc=()):
    s, sv = rozbij(m)
    ug, pr = sv['uklad'], []
    for k, v in ug.items():
        if v is None:
            raise Niekompletne(f'uklad stan_v6: brak {k}')
    surowe = {k: {'adres': hex(sv['symbole'][k]), 'dlugosc': len(b), 'sha256': hashlib.sha256(b).hexdigest(),
                  **({'hex': b.hex()} if len(b) <= 64 else {})} for k, b in s.items()}
    dek = {'liczniki': {}, 'flagi': {}}
    for k in LICZNIKI:
        if len(s[k]) != 8:
            pr.append(f'{k}: dlugosc {len(s[k])} != 8')
        else:
            dek['liczniki'][k] = struct.unpack('<Q', s[k])[0]
    for k in FLAGI:
        if len(s[k]) != 1 or s[k][0] > 1:
            pr.append(f'{k}: nie jest wartoscia bool')
        else:
            dek['flagi'][k] = bool(s[k][0])
    dek['gpu'], p = gpu(s['g_gpu_drivers'], ug)
    pr += p
    if len(s['g_virtio_device_count']) != 4:
        pr.append('g_virtio_device_count: dlugosc != 4')
    else:
        dek['virtio'], p = virtio(s['g_virtio_devices'], struct.unpack('<I', s['g_virtio_device_count'])[0], ug)
        pr += p
    po, ob = kontrola_obrazu(m)
    pr += po
    br_r, nar, rozl = kontrola_rozlacznosci(m, ob)
    dek['obraz_fikstury'] = None if ob is None else {k: v for k, v in ob.items() if k != '_ramki'}
    dek['rozlacznosc'] = rozl
    br_p, nar_p = walidacja_punktu(dek, rozl, profil, list(tozsamosc))
    nar += nar_p
    interp = {
        'pmm_hhdm_opublikowany': dek['flagi'].get('direct_map_aktywny'),
        'pmm_ramki_zatrzymane': dek['liczniki'].get('g_zatrzymane_ramki'),
        'gpu_klasy': {k: sum(len(g[k]) for g in dek['gpu']) for k in ('ZYWY', 'DOSTEP_MOZLIWY', 'ODMOWA_PMM')},
        'gpu_potwierdzone_zwolnienia_licznik': sum(g['POTWIERDZONE_licznik'] for g in dek['gpu']),
        'virtio_zaparkowane': sum(len(v['zaparkowane']) for v in dek.get('virtio', [])),
        'virtio_terminalne': sum(1 for v in dek.get('virtio', []) if v['dma_terminalny']),
        'uwaga': UWAGA,
        'ograniczenie': 'stan w punkcie migawki; nie dowodzi wykonania zmiany trybu, kursora ani resetu GPU w scenariuszu',
    }
    braki = br_p + (br_r if profil is not None else [])
    if nar:
        status = 'NARUSZENIE'
    elif pr or braki:
        status = 'NIEKOMPLETNE'
    else:
        status = 'ZWALIDOWANE' if profil is not None else 'ZDEKODOWANE'
    return {'surowe': surowe, 'dekodowane': dek, 'interpretacja': interp, 'problemy': pr + braki, 'naruszenia': nar,
            'dekodowanie': 'NIEKOMPLETNE' if pr else 'ZDEKODOWANE',
            'walidacja': {'profil': profil, 'braki': braki, 'naruszenia': nar,
                          'status': 'NIEWYKONANA (brak profilu - dekodowanie nie jest walidacja)' if profil is None else status},
            'status': status}


def sha256_pliku(p):
    return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    a.add_argument('migawka')
    a.add_argument('--wyjscie')
    a.add_argument('--profil', choices=(PROFIL_POZYTYWNY,))
    a.add_argument('--kontrakt')
    a.add_argument('--punkt')
    try:
        o = a.parse_args(argv)
    except SystemExit:
        return 64
    if (o.profil is None) != (o.kontrakt is None) or (o.profil is None) != (o.punkt is None):
        print('odmowa: --profil wymaga --kontrakt i --punkt (i odwrotnie)', file=sys.stderr)
        return 64
    if o.wyjscie and pathlib.Path(o.wyjscie).exists():
        print(f'odmowa: {o.wyjscie} istnieje (wynikow nie nadpisuje sie)', file=sys.stderr)
        return 2
    ident = {'modul_sha256': sha256_pliku(__file__), 'migawka': {'sciezka': str(o.migawka)}, 'profil': o.profil,
             'punkt_oczekiwany': o.punkt}
    try:
        m = M.wczytaj_migawke(o.migawka)
        art = m['meta'].get('artefakty') or {}
        ident['migawka'].update(manifest_sha256=m['manifest_sha256'], punkt=art.get('punkt'),
                                numer_punktu=art.get('numer_punktu'), sesja=art.get('sesja'))
        tz = []
        if o.profil:
            ident['kontrakt'] = {'sciezka': str(o.kontrakt), 'sha256': sha256_pliku(o.kontrakt)
                                 if pathlib.Path(o.kontrakt).is_file() else None}
            kontrakt, bk = M.wczytaj_kontrakt_tozsamosci(o.kontrakt)
            if bk:
                raise M.BladMigawki('kontrakt tozsamosci odrzucony: ' + '; '.join(bk))
            if kontrakt.get('wersja_kontraktu', 1) != 2:
                raise M.BladMigawki('profil pozytywny-v6 wymaga kontraktu v2')
            tz = M.sprawdz_tozsamosc(m, kontrakt, o.punkt, o.migawka, o.kontrakt)
        w = raport(m, o.profil, tz)
    except (Niekompletne, M.BladMigawki, KeyError, struct.error, OSError, ValueError) as e:
        w = {'status': 'NIEKOMPLETNE', 'problemy': [f'{type(e).__name__}: {e}'], 'naruszenia': []}
    w.update(ident)
    t = json.dumps(w, indent=1, sort_keys=True) + '\n'
    if o.wyjscie:
        with open(o.wyjscie, 'x', encoding='utf-8') as f:
            f.write(t)
    print(json.dumps({'status': w['status'], 'problemy': w['problemy'][:8], 'naruszenia': w['naruszenia'][:8]}, sort_keys=True))
    return KODY.get(w['status'], 2)


if __name__ == '__main__':
    sys.exit(main())
