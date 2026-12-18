#!/usr/bin/env python3
"""Projekt odrębnej polityki G4. Ocenia surowe obserwacje, bez uprawnienia do sesji natywnej."""
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import gpu_natywne_6s5a as G
import awaryjne_6s5a as AW
import kontekst_v6_6s5a as KX
import uklad_jadra_kvm3 as UK

POLITYKA = 'POLITYKA_GPU_G4_6S5A_PROJEKT_v1'
SESJA = 'kvm-gpu-f1'
SCENARIUSZ = 2
PUNKTY = ('G4-przed', 'G4-odmowa', 'G4-po')
# Rozszerzenie niewykorzystywanych słów rekordu v2 wyłącznie w scenariuszu 2.
UZBROJENIE, WSTRZYKNIECIA, NOWY_VA, NOWE_STRONY, NOWE_ID = range(34, 39)
WYNIK_SETUP = 39
SZEROKOSC_ORIG, SZEROKOSC_DMA, ID_ODMOWY, SCANOUT_DMA, XY_DMA, WYSOKOSC_DMA = range(40, 46)
PREZENTACJA_GOTOWA = 46


def jeden(k, zd, opis, **pola):
    znalezione = [z for z in zd if all(z[n] == w for n, w in pola.items())]
    return znalezione[0] if k.w(len(znalezione) == 1 if znalezione else None, opis) else None


def zakresy(k, slad, z, strony, opis):
    zak = slad.zakresy(z) if z else None
    if zak is None:
        k.w(None, f'{opis}: brak zakresów fizycznych')
        return None
    # GPU-SAFE: fizyczna tożsamość bez nakładających się zakresów, w domenie PMM.
    if not k.w(0 < strony <= 16384 and all(0 < s <= strony and pa % 4096 == 0 and
             0x1000 <= pa and pa + s * 4096 <= 0x40000000 for pa, s in zak) and
             G.suma_stron(zak) == strony == z['b'] and len(set(G.ramki(zak))) == strony,
             f'{opis}: kompletna, rozłączna tożsamość fizyczna'):
        return None
    return zak


def stan(k, o, zak, oczek, opis):
    k.w(G.stan_zakresow(o['mapa'], o['dost'], zak, oczek), opis)


def odpowiedz(k, z, typ, opis):
    if z is None:
        return
    q = G.zakonczenie(z)
    if not k.w(True if q['obserwowane'] else None, f'{opis}: surowe zakończenie'):
        return
    k.w(not G.wady_zakonczenia(z, G.BUFOR_ODPOWIEDZI) and q['typ'] == typ, f'{opis}: identyczność, typ i długość')


def ocen_qmp(k, o, dev):
    p = o['punkt']
    q = o.get('qmp') or {}
    pci_raw = (q.get('query-pci') or {}).get('odpowiedz')
    pci = G.urzadzenia_pci(pci_raw)
    if pci is None:
        k.w(False if isinstance(pci_raw, dict) and 'return' in pci_raw else None, f'{p}: surowe PCI')
    else:
        G.tozsamosc_vga(k, p, pci, dev, 'query-pci')
    raw = (q.get('x-query-virtio') or {}).get('odpowiedz')
    lst = raw.get('return') if isinstance(raw, dict) else None
    path = '/machine/peripheral/gpu0/virtio-backend'
    if lst is None:
        k.w(None, f'{p}: brak x-query-virtio')
    elif not isinstance(lst, list) or not all(isinstance(x, dict) and isinstance(x.get('name'), str) and
                                               isinstance(x.get('path'), str) for x in lst):
        k.w(False, f'{p}: schemat x-query-virtio')
    else:
        gpu = [x['path'] for x in lst if x['name'] == 'virtio-gpu']
        k.w(gpu == [path] if gpu else None, f'{p}: backend virtio-gpu właściwego urządzenia')
    sq = q.get('x-query-virtio-status') or {}
    raw = sq.get('odpowiedz')
    st = raw.get('return') if isinstance(raw, dict) else None
    if not isinstance(st, dict):
        k.w(False if st is not None else None, f'{p}: surowy status VirtIO'); return
    k.w((sq.get('argumenty') or {}).get('path') == path and st.get('name') == 'virtio-gpu' and
        st.get('device-id') == G.VIRTIO_ID_GPU and st.get('broken') is False, f'{p}: status tego samego GPU bez broken')
    cechy = (st.get('host-features') or {}).get('dev-features')
    k.w(not any(str(x).split(':', 1)[0].strip() in G.CECHY_ZAKAZANE for x in cechy) if isinstance(cechy, list) else None,
        f'{p}: profil 2D')
    ns = G.nazwy_statusow(st.get('status'))
    k.w('VIRTIO_CONFIG_S_DRIVER_OK' in ns[0] and not any(x in G.STATUS_ZLY for x in ns[0]) and not ns[1] if ns else None,
        f'{p}: aktywny sterownik DRIVER_OK bez FAILED i NEEDS_RESET')


def ocen_punkty(k, obs):
    """Predykat G4 na zdekodowanych surowych rekordach. Nie wydaje decyzji natywnej."""
    if not k.w(tuple(o['punkt'] for o in obs) == PUNKTY if len(obs) == 3 else None, 'Trzy punkty G4 w kolejności'):
        return
    for i, o in enumerate(obs):
        r = o['rek']
        if r is None or o['drv'] is None or o['dev'] is None:
            k.w(None, f'{PUNKTY[i]}: rekord, sterownik i urządzenie'); return
        k.w(r['scenariusz'] == SCENARIUSZ and r['p'][G.G['ETAP']] == i + 1, f'{PUNKTY[i]}: scenariusz i etap')
        k.w(not r['przepelnienie_zdarzen'] and not r['przepelnienie_zakresow'] and
            r['liczba_zdarzen'] == len(r['zdarzenia']) and r['liczba_zakresow'] == len(r['zakresy']), f'{PUNKTY[i]}: kompletny ślad')
        z = r['zdarzenia']
        if not k.w(bool(z) and [x['seq'] for x in z] == list(range(1, len(z) + 1)) and
                   (z[-1]['rodzaj'], z[-1]['polecenie']) == (G.ZD['PUNKT'], i), f'{PUNKTY[i]}: granica śladu'):
            return
        pmm = G.liczniki_pmm(o['mapa'], o['dost'])
        k.w(AW.mapy_spojne(o['mapa'], o['dost']) if pmm else None, f'{PUNKTY[i]}: spójne mapy PMM')
        k.w(pmm['wolne_surowe'] == z[-1]['a'] == r['p'][G.G['WOLNE0'] + i] if pmm else None,
            f'{PUNKTY[i]}: licznik wolnych ramek')
        d = o['drv']
        dev = o['dev']
        k.w(d['initialized'] == 1 and d['has_error'] == 0 and d['scanout_set'] == 1 and d['initial_scanout_pending'] == 0 and
            d['old_resource_id'] == 0 and not d['rekordy'] and d['backing_zatrzymanych'] == 0,
            f'{PUNKTY[i]}: aktywny poprzedni scanout bez retencji w przypadku jawnej odmowy')
        k.w((dev['pci_vendor_id'], dev['pci_device_id']) == (G.VENDOR_VIRTIO, G.DEVICE_GPU) and
            r['p'][G.G['DRV']] == o['drv_va'] and r['p'][G.G['DEV']] == d['dev'] and r['p'][G.G['BDF']] == (dev['bus'] << 16 | dev['slot'] << 8 | dev['func']),
            f'{PUNKTY[i]}: tożsamość urządzenia w surowym stanie')
        ocen_qmp(k, o, dev)
    r0, r1, r2 = (o['rek'] for o in obs)
    s = G.Slad(r2)
    n0, n1, n2 = (r['liczba_zdarzen'] for r in (r0, r1, r2))
    k.w(n0 < n1 < n2 and r2['zdarzenia'][:n0] == r0['zdarzenia'] and r2['zdarzenia'][:n1] == r1['zdarzenia'] and
        r2['zakresy'][:r0['liczba_zakresow']] == r0['zakresy'] and r2['zakresy'][:r1['liczba_zakresow']] == r1['zakresy'], 'Ślad dopisywany między punktami')
    G.ocen_odpowiedzi(k, s, r2['p'])
    G.ocen_slad_globalny(k, s)
    k.w(all(r['p'][PREZENTACJA_GOTOWA] == 1 for r in (r0, r1, r2)),
        'Zakończona inicjalizacja prezentacji: bezpośrednia ścieżka SET_SCANOUT')
    a, b = obs[0]['drv']['resource_id'], r1['p'][NOWE_ID]
    va, vb, strony = obs[0]['drv']['fb_vaddr'], r1['p'][NOWY_VA], r1['p'][NOWE_STRONY]
    k.w(a in (1, 2) and b == 3 - a and va != vb and vb != 0 and strony == 768, 'Rozłączne tożsamości A i B, właściwy przebieg 1024×768')
    k.w([r['p'][WSTRZYKNIECIA] for r in (r0, r1, r2)] == [0, 1, 1] and r2['p'][UZBROJENIE] == 0,
        'Jedno wstrzyknięcie, rozbrojenie')
    k.w(r1['p'][SZEROKOSC_ORIG:WYSOKOSC_DMA + 1] == [1024, 1025, b, obs[0]['drv']['scanout_id'], 0, 768] and
        r2['p'][SZEROKOSC_ORIG:WYSOKOSC_DMA + 1] == r1['p'][SZEROKOSC_ORIG:WYSOKOSC_DMA + 1],
        'Wstrzyknięcie zmienia wyłącznie szerokość prostokąta, surowe pola DMA i tożsamość odmowy')
    k.w(r2['p'][WYNIK_SETUP] == 2, 'Produkcja zwróciła false dla zmiany trybu')
    k.w(r2['p'][NOWY_VA:NOWE_ID + 1] == r1['p'][NOWY_VA:NOWE_ID + 1], 'Tożsamość B stała w śladzie')
    d0 = obs[0]['drv']
    for i, o in enumerate(obs):
        d = o['drv']
        k.w(all(d[n] == d0[n] for n in ('dev', 'resource_id', 'fb_vaddr', 'fb_pages', 'fb_width', 'fb_height',
            'cursor_resource_id', 'cursor_vaddr', 'cursor_pages', 'scanout_id')), f'{PUNKTY[i]}: A i kursor zachowane')
        k.w(o['odmowy'] == obs[0]['odmowy'] and o['zatrzymane_ramki'] == obs[0]['zatrzymane_ramki'] if
            None not in (o['odmowy'], o['zatrzymane_ramki'], obs[0]['odmowy'], obs[0]['zatrzymane_ramki']) else None,
            f'{PUNKTY[i]}: brak nowych odmów PMM')
    pre, mid, post = s.przedzial(0, n0), s.przedzial(n0, n1), s.przedzial(n1, n2)
    initial = jeden(k, pre, 'Początkowy SET_SCANOUT A', rodzaj=G.ZD['KOMENDA'], polecenie=G.C['SET_SCANOUT'], a=a)
    odpowiedz(k, initial, G.RESP_OK_NODATA, 'Początkowy SET_SCANOUT A')
    odmowa = jeden(k, mid, 'Odmowa SET_SCANOUT B', rodzaj=G.ZD['KOMENDA'], polecenie=G.C['SET_SCANOUT'], a=b)
    if odmowa:
        q = G.zakonczenie(odmowa)
        k.w(q['typ'] == 0x1205 if q['obserwowane'] else None, 'SET_SCANOUT B: surowa odpowiedź błędu')
        k.w(odmowa['b'] == 0 and odmowa['e'] == 2 and odmowa['d'] == (1024 << 32 | 768),
            'SET_SCANOUT B: wynik ODRZUCONA i oryginalny prostokąt 1024×768')
        k.w(not q['flagi'] & G.FLAG_FENCE and q['fence_id'] == 0 if q['obserwowane'] else None,
            'SET_SCANOUT bez fence zgodnie z kontraktem produkcyjnym')
    create = jeden(k, mid, 'CREATE B', rodzaj=G.ZD['KOMENDA'], polecenie=G.C['CREATE_2D'], a=b)
    attach = jeden(k, mid, 'ATTACH B', rodzaj=G.ZD['BACKING'], polecenie=G.C['ATTACH'], a=b)
    detach = jeden(k, post, 'DETACH B', rodzaj=G.ZD['BACKING'], polecenie=G.C['DETACH'], a=b)
    unref = jeden(k, post, 'UNREF B', rodzaj=G.ZD['KOMENDA'], polecenie=G.C['UNREF'], a=b)
    odpowiedz(k, create, G.RESP_OK_NODATA, 'CREATE B')
    odpowiedz(k, unref, G.RESP_OK_NODATA, 'UNREF B')
    for z, opis in ((attach, 'ATTACH B'), (detach, 'DETACH B')):
        if z:
            wynik = G.wynik_wyliczony(z)
            k.w(wynik == 1 if wynik is not None else None, f'{opis}: potwierdzenie z poprawnym fence')
    alok = jeden(k, mid, 'Alokacja B', rodzaj=G.ZD['ALOKACJA'], a=vb)
    roz = jeden(k, post, 'Rozstrzygnięcie B', rodzaj=G.ZD['ROZSTRZYGNIECIE'], a=b, b=vb)
    zw = jeden(k, post, 'Zwolnienie B', rodzaj=G.ZD['ZWOLNIENIE'], a=vb)
    if attach and detach:
        k.w(0 < attach['b'] < detach['b'], 'Rosnące identyfikatory fence B')
    if all((create, alok, attach, odmowa, detach, unref, roz, zw)):
        seq = [z['seq'] for z in (create, alok, attach, odmowa, detach, unref, roz, zw)]
        # B jest alokowany po CREATE, zgodnie z produkcyjnym setup_framebuffer.
        k.w(seq == sorted(seq), 'Kolejność CREATE → alokacja → ATTACH → odmowa → DETACH → UNREF → rozstrzygnięcie → zwolnienie')
        k.w(roz['c'] == 1 and roz['d'] == strony and zw['e'] == 1, 'Rozstrzygnięcie i pojedynczy wynik zwolnienia B')
    oczekiwane = [(G.C[x], b) for x in ('CREATE_2D', 'ATTACH', 'SET_SCANOUT', 'DETACH', 'UNREF')]
    polecenia = [(z['polecenie'], z['a']) for z in mid + post if z['rodzaj'] in (G.ZD['KOMENDA'], G.ZD['BACKING'])]
    k.w(polecenia == oczekiwane if len(polecenia) >= len(oczekiwane) else None, 'Dokładna sekwencja próby i wycofania, brak ponowień')
    for przedzial, nazwy in ((mid, ('KOMENDA', 'ALOKACJA', 'BACKING', 'KOMENDA', 'PUNKT')),
                             (post, ('BACKING', 'KOMENDA', 'ROZSTRZYGNIECIE', 'ZWOLNIENIE', 'PUNKT'))):
        rzeczywiste = [z['rodzaj'] for z in przedzial]
        wymagane = [G.ZD[n] for n in nazwy]
        k.w(rzeczywiste == wymagane if len(rzeczywiste) >= len(wymagane) else None,
            'Pełny ślad przedziału G4, bez dodatkowej alokacji, zwolnienia, resetu i ponowienia')
    k.w([z for z in mid + post if z['rodzaj'] == G.ZD['ZWOLNIENIE']] == [zw] if zw else None,
        'Brak przedwczesnego lub dodatkowego zwolnienia')
    zak_b = zakresy(k, s, alok, strony, 'B')
    zak_zw = zakresy(k, s, zw, strony, 'Zwolnienie B')
    k.w(zak_b == zak_zw if zak_b is not None and zak_zw is not None else None, 'Zwolnienie dokładnie ramek B')
    zywe = set()
    for ident, vaddr, rozmiar in ((a, va, d0['fb_pages']), (d0['cursor_resource_id'], d0['cursor_vaddr'], d0['cursor_pages'])):
        z = G.alokacja_dla(s, vaddr, n0)
        at = jeden(k, pre, f'Początkowy ATTACH zasobu {ident}', rodzaj=G.ZD['BACKING'], polecenie=G.C['ATTACH'], a=ident)
        if at:
            wynik = G.wynik_wyliczony(at)
            k.w(wynik == 1 if wynik is not None else None, f'Początkowy ATTACH {ident}: potwierdzenie fence')
        if at and z:
            k.w(z['seq'] < at['seq'], f'Zasób {ident}: alokacja przed ATTACH')
        zak = zakresy(k, s, z, rozmiar, f'Żywy zasób {ident}')
        if zak is not None:
            ramki = set(G.ramki(zak))
            k.w(not ramki & zywe, f'Zasób {ident}: brak aliasu z pozostałym żywym backingiem')
            zywe.update(ramki)
            if zak_b is not None:
                k.w(not ramki & set(G.ramki(zak_b)), f'Zasób {ident}: brak aliasu fizycznego z B')
        for o in obs:
            stan(k, o, zak, 'ZAJETA', f'{o["punkt"]}: zasób {ident} zajęty')
    stan(k, obs[0], zak_b, 'WOLNA', 'B wolny przed alokacją')
    stan(k, obs[1], zak_b, 'ZAJETA', 'B zajęty po odmowie, przed DETACH')
    stan(k, obs[2], zak_b, 'WOLNA', 'B wolny po potwierdzonym DETACH')


def ocen_kontekst(k, dw, o, i, elf, elf_sciezka):
    """V6-OBS-R na surowych rejestrach, stosie i migawce tej obserwacji."""
    punkt = PUNKTY[i]
    s1, s2 = o.get('rejestry_surowe'), o.get('rejestry_surowe_po')
    statusy = (o.get('status_po_stop'), o.get('status_po'))
    if None in (s1, s2, *statusy):
        k.w(None, f'{punkt}: brak surowych rejestrów/statusów'); return
    k.w(s1 == s2 and all(x.get('running') is False and x.get('status') == 'paused' for x in statusy), f'{punkt}: VM nieruchoma')
    rs = G.rejestry_stanu(s1)
    k.w(not rs['RFL'] & (1 << 9) and rs['CS'] & 3 == 0 if rs else None, f'{punkt}: IF=0 i CPL=0')
    opis = o.get('stos')
    if not isinstance(opis, dict) or elf is None or elf_sciezka is None:
        k.w(None, f'{punkt}: brak stosu lub przypiętego ELF'); return
    pk = dict(punkt=punkt, numer=i, rejestry_surowe=s1, rejestry=o.get('rejestry'), stos=opis)
    w, powod, _ = KX.ocen_punkt(pk, dw.plik(opis, f'{punkt}/stos'), G.migawka_obserwacji(k, dw, o, punkt), elf, elf_sciezka, SESJA)
    k.w(w, f'{punkt}: kontekst V6-OBS-R ({powod})')


def predykat(obs):
    """Wynik wyłącznie testowy predykatu (kontekst i pochodzenie ocenia późniejsza procedura)."""
    oc = AW.Ocena()
    try:
        ocen_punkty(G.Kontekst(oc), obs)
    except (KeyError, TypeError, ValueError, IndexError, AttributeError) as ex:
        oc.braki.append(f'Nieczytelna struktura: {ex}')
    return dict(decyzja='ODRZUCONE' if oc.odrzucenia else 'NIEKOMPLETNE' if oc.braki or not oc.spelnione else 'PREDYKAT-SPELNIONY',
                natywna=False, braki=oc.braki, odrzucenia=oc.odrzucenia, spelnione=oc.spelnione)


def dekoduj(k, dw, o, uklad):
    g = uklad['gpu']
    pam = {}
    for n in ('g_diag6s5ag_dowod', 'g_gpu_drivers', 'g_virtio_devices', 'mapa_bitowa', 'mapa_dostepnosci',
              'g_odmowy_sanityzacji', 'g_zatrzymane_ramki'):
        opis = (o.get('pamiec') or {}).get(n)
        b = dw.plik(opis, f'{o.get("punkt")}/{n}') if opis else None
        if b is not None and len(b) != g['rozmiary'][n]:
            k.w(None, f'{o.get("punkt")}/{n}: obcięty zrzut'); b = None
        pam[n] = b
    rekord = G.rekord(pam['g_diag6s5ag_dowod'])
    if isinstance(rekord, str):
        k.w(False if isinstance(rekord, G.RekordNiezgodny) else None, rekord)
        rekord = None
    drv = G.sterownik(pam['g_gpu_drivers'], g['pola'])
    dev = G.urzadzenie(pam['g_virtio_devices'], g['pola'], drv['dev'], int(g['symbole']['g_virtio_devices'], 16)) if \
        drv and pam['g_virtio_devices'] is not None else None
    if drv and pam['g_virtio_devices'] is not None and dev is None:
        k.w(False, 'Wskaźnik dev poza tablicą urządzeń')
    def liczba(n):
        return int.from_bytes(pam[n], 'little') if pam[n] is not None else None
    return dict(punkt=o['punkt'], rek=rekord, drv=drv, dev=dev, drv_va=int(g['symbole']['g_gpu_drivers'], 16), mapa=pam['mapa_bitowa'], dost=pam['mapa_dostepnosci'],
                odmowy=liczba('g_odmowy_sanityzacji'), zatrzymane_ramki=liczba('g_zatrzymane_ramki'), qmp=G.dekoduj_qmp(dw, o))


class Dowody(G.Dowody):
    """Rozróżnia niedostępne dane od pliku przeczącego przypiętej tożsamości."""
    def __init__(self, kat):
        self.odrzucenia = []
        super().__init__(kat)

    def plik(self, opis, nazwa):
        if not isinstance(opis, dict) or not isinstance(opis.get('plik'), str) or not opis['plik']:
            self.braki.append(f'{nazwa}: brak opisu pliku'); return None
        rel = pathlib.PurePosixPath(opis['plik'])
        if rel.is_absolute() or '..' in rel.parts:
            self.odrzucenia.append(f'{nazwa}: obca ścieżka dowodu'); return None
        p = self.kat / rel
        if p.is_symlink() or any(x.is_symlink() for x in p.parents if x != self.kat and self.kat in x.parents):
            self.odrzucenia.append(f'{nazwa}: dowiązanie dowodu'); return None
        try:
            b = p.read_bytes()
        except OSError as ex:
            self.braki.append(f'{nazwa}: {ex}'); return None
        if opis.get('sha256') is None or opis.get('dlugosc') is None:
            self.braki.append(f'{nazwa}: brak tożsamości pliku'); return None
        if AW.sha256_bajtow(b) != opis['sha256'] or len(b) != opis['dlugosc']:
            self.odrzucenia.append(f'{nazwa}: skrót lub długość pliku przeczą dossier'); return None
        return b


def ocen_dossier(kat, kontrakt, uklad, elf_sciezka, *, tryb='syntetyczny'):
    """Pełny projekt oceny surowych danych i kontekstu. Bramka wykonania celowo nie jest jeszcze dostępna."""
    if tryb != 'syntetyczny' or kontrakt.get('status') != 'PROJEKT':
        return dict(decyzja='ZABLOKOWANE', natywna=False, braki=[], odrzucenia=[], spelnione=[])
    oc = AW.Ocena(); k = G.Kontekst(oc)
    dw = Dowody(kat)
    try:
        k.w(kontrakt.get('sesja') == SESJA and kontrakt.get('polityka') == POLITYKA and
            kontrakt.get('punkty') == list(PUNKTY) and kontrakt.get('scenariusz') == 'GPU-G4' and
            kontrakt.get('polityka_sha256') == AW.sha256_bajtow(pathlib.Path(__file__).read_bytes()), 'Tożsamość projektu G4')
        if dw.d is None:
            k.w(None, 'Brak dossier')
        else:
            d = dw.d
            k.w(d.get('tryb') == 'syntetyczny' and d.get('sesja') == SESJA and d.get('scenariusz') == 'GPU-G4', 'Dossier syntetyczne G4')
            elf_bytes = pathlib.Path(elf_sciezka).read_bytes()
            sha = AW.sha256_bajtow(elf_bytes)
            elf = G._elf(elf_bytes, sha)
            art = d.get('artefakty') or {}
            k.w(sha == kontrakt.get('elf_sha256') == uklad.get('elf_sha256') == art.get('elf_sha256'), 'ELF przypięty do projektu')
            k.w(uklad.get('uklad_sha256') == kontrakt.get('uklad_sha256') == art.get('uklad_sha256') and
                uklad['gpu']['kod'] == SCENARIUSZ and uklad['gpu'].get('scenariusz') == 'GPU-G4' and
                UK.kanoniczny(uklad) == uklad.get('uklad_sha256') and not uklad.get('braki'), 'Układ odrębnego scenariusza')
            k.w(art.get('kontrakt_sha256') == AW.sha256_json(kontrakt), 'Dossier przypięte do kontraktu')
            obs = d.get('obserwacje') or []
            nazwy = [o['punkt'] for o in obs]
            if nazwy != list(PUNKTY):
                k.w(False if len(set(nazwy)) != len(nazwy) or any(x not in PUNKTY for x in nazwy) else None, 'Zbiór punktów G4')
            else:
                zd = []
                for i, o in enumerate(obs):
                    k.w(o.get('sesja') == SESJA and o.get('numer') == i, 'Tożsamość obserwacji')
                    k.w(o.get('status') == 'PRZECHWYCONY' or None, 'Komplet obserwacji')
                    ocen_kontekst(k, dw, o, i, elf, elf_sciezka)
                    zd.append(dekoduj(k, dw, o, uklad))
                ocen_punkty(k, zd)
                ocen_wczesne(k, dw, d, zd)
            koniec = d.get('koniec') or {}
            k.w(koniec.get('powod') == 'ZAKONCZONO-PO-OBSERWACJACH' or None, 'Zakończenie po komplecie obserwacji')
            if dw.com1 is None:
                k.w(None, 'COM1')
            else:
                ls = AW.linie(dw.com1)
                wz = [r'^\[6S5A-G\] SONDA virtio_gpu=1$', r'^\[6S5A-G\] SCENARIUSZ START GPU-G4$']
                for p in PUNKTY:
                    wz.extend([rf'^\[6S5A-G\] PUNKT {p} STAN scenariusz=2 ', rf'^\[6S5A-G\] PUNKT {p} OKNO '])
                AW.sekwencja(oc, ls, wz, 'COM1 G4')
                k.w(not any('[6S5A-G] SCENARIUSZ BLAD' in l or '[KERNEL-PANIC]' in l for l in ls), 'COM1: brak nieoczekiwanej awarii')
    except (OSError, KeyError, TypeError, ValueError, IndexError, AttributeError, *G.BLEDY_STRUKTURY) as ex:
        oc.braki.append(f'Nieczytelne dossier: {ex}')
    oc.braki.extend(dw.braki)
    oc.odrzucenia.extend(dw.odrzucenia)
    return dict(decyzja='ODRZUCONE' if oc.odrzucenia else 'NIEKOMPLETNE' if oc.braki or not oc.spelnione else 'AKCEPTACJA-TESTOWA',
                natywna=False, braki=oc.braki, odrzucenia=oc.odrzucenia, spelnione=oc.spelnione)


def ocen_wczesne(k, dw, d, obs):
    """Wczesna tożsamość QMP na podstawie surowych plików, analogicznie do v5."""
    w = (d.get('koniec') or {}).get('wczesne_qmp')
    pci_raw = G._wczesny_plik(k, dw, w, 'query-pci')
    if pci_raw is not None:
        pci = G.urzadzenia_pci(pci_raw)
        if pci is None:
            k.w(False, 'Wczesne PCI: niepoprawny schemat')
        else:
            dev = obs[0]['dev']
            G.tozsamosc_vga(k, 'Wczesne PCI', pci, dev, 'query-pci')
            wczesne = G.tozsamosc_pci_gpu0(pci)
            for o in obs:
                odp = ((o.get('qmp') or {}).get('query-pci') or {}).get('odpowiedz')
                pj = G.urzadzenia_pci(odp)
                k.w(G.tozsamosc_pci_gpu0(pj) == wczesne if pj is not None else None,
                    f'{o["punkt"]}: zgodność z wczesnym BDF i PCI')
    v = G._wczesny_plik(k, dw, w, 'x-query-virtio')
    if v is not None:
        lst = v.get('return')
        if not isinstance(lst, list) or not all(isinstance(x, dict) and isinstance(x.get('path'), str) and
                                                isinstance(x.get('name'), str) for x in lst):
            k.w(False, 'Wczesne VirtIO: niepoprawny schemat')
        else:
            gpu = [x['path'] for x in lst if x['name'] == 'virtio-gpu']
            k.w(gpu == ['/machine/peripheral/gpu0/virtio-backend'] if gpu else None, 'Wczesne VirtIO: backend GPU')
    if isinstance(w, dict) and 'x-query-virtio-status' in w:
        raw = G._wczesny_plik(k, dw, w, 'x-query-virtio-status')
        if raw is not None:
            st = raw.get('return')
            if isinstance(st, dict):
                k.w(st.get('device-id') == G.VIRTIO_ID_GPU and st.get('name') == 'virtio-gpu' and st.get('broken') is False,
                    'Wczesne VirtIO: właściwe urządzenie, bez broken')
            else:
                k.w(False, 'Wczesne VirtIO: niepoprawny status')
