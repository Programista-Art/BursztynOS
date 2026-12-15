#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V6-AUD-R: fikstura SYNTETYCZNA artefaktu formatu 5 z RZECZYWISTYM ukladem V6 (bez QEMU).

Uklad: testy/dane/uklad-kvm3v6-diag-stan.json = sekcje diag i stan_v6 ukladu artefaktu diagnostycznego V6
(uklad-kvm3-diag-v6-r2.json, SHA-256 8de00e68...). Adresy symboli stan_v6 i deskryptora obrazu PRZENIESIONE na wolne adresy
fikstury (kolizja z blokami swiata fikstury); rozmiary symboli i przesuniecia pol bez zmian (11904 B / 744 B = 16
urzadzen VirtIO, 4 x 816 B sterownikow GPU).
Swiat: fikstura_kvm3.Natywna (format 4) przeksztalcona w format 5: magazyn 80 stron (deskryptor diag-zdarzenia), obraz
128 stron przydzielonych w PMM, surowy stan V6. Sesja: rzeczywisty adapter (sesja_kvm3_6s5a.Przechwytywanie) z atrapa QMP.
Fikstura NIE modeluje GDT/TSS/IDT: inspekcja IST jest FAIL w kazdej migawce fikstury (natywna polityka akceptacji ja
odrzuca - zob. testy/test_akceptacja_kvm3v6.py). SYNTETYCZNY PASS NIE JEST NATYWNYM PASS.
"""
import copy
import json
import pathlib
import struct

import fikstura_kvm3 as F

import audyt_tablic as A  # noqa: E402
import migawka_6s5a as M  # noqa: E402
S = UK = None
KORZEN = pathlib.Path(__file__).resolve().parents[1]
DANE = json.loads((KORZEN / 'testy/dane/uklad-kvm3v6-diag-stan.json').read_text())
MAGIA5 = 0x5A445235504F4B45
MAGIA_OBRAZU = 0x3652365A4152424F
ADR_OBRAZ, ADR_STAN = 0xE41000, 0xE50000
OKNO = (0x12d400, 0x12d440)
REKORDY_K1 = ((1, 0x7B005000), (2, 0x7B005000), (10, 0x7B005000, 0), (2, 0x7B006000), (10, 0x7B006000, 6),
              (4, 0x7B007000), (2, 0x7B007000), (10, 0x7B007000, 0), (5, 0x7C000000, 16), (6, 0x7C000000, 16),
              (11, 0x7C000000, 0), (6, 0x7D000000, 8), (11, 0x7D000000, 5))


def moduly():
    """Moduly narzedzi z sys.path (katalog modulow testu)."""
    global S, UK
    import sesja_kvm3_6s5a as S_
    import uklad_jadra_kvm3 as UK_
    S, UK = S_, UK_
    return S, UK


def nowy_swiat():
    return F.G.zbuduj(2, 2000, 'legalny')


# ------------------------------------------------------------------ gosc: epoki formatu 5
def gosc_k0(swiat):
    g = F.EpokiGoscia(cr3=swiat[1]['baza'])
    g.uzbroj()
    g.zamknij(0, 'K0-baza')
    return g


def gosc_nast(g0, numer, nazwa, rekordy=(), tryb=1):
    """Kopia goscia z kolejna epoka (numer = punkt konca, tryb 1 PELNY / 2 TYLKO_STAN)."""
    g = copy.deepcopy(g0)
    g.otworz(numer - 1, tryb=tryb)
    for r in rekordy:
        g.zapisz(*r[:2], poziom=r[2] if len(r) > 2 else 0)
    g.zamknij(numer, nazwa)
    return g


# ------------------------------------------------------------------ swiat V6
def stan_bajty(sv, nadpisz=None, virtio=None):
    rozm, ug = sv['rozmiary'], sv['uklad']
    w = {k: bytes(rozm[k]) for k in rozm}
    w.update(pmm_zainicjalizowany=b'\x01', direct_map_aktywny=b'\x01', g_stosy_zainicjalizowane=b'\x01')
    if virtio is not None:
        licz, wpisy = virtio
        b = bytearray(rozm['g_virtio_devices'])
        for i, (term, zap) in wpisy.items():
            o = i * ug['vd_rozmiar']
            b[o + ug['vd_dma_moze_byc_aktywne']] = 1
            b[o + ug['vd_dma_terminalny']] = 1 if term else 0
            b[o + ug['vd_dma_zatrzymanych']] = len(zap)
            for j, (st, pa, strony) in enumerate(zap):
                e = o + ug['vd_dma_zatrzymane'] + j * ug['dma_rozmiar']
                struct.pack_into('<Q', b, e + ug['dma_physical_address'], pa)
                struct.pack_into('<Q', b, e + ug['dma_page_count'], strony)
                b[e + ug['dma_stan']] = st
        w['g_virtio_devices'] = bytes(b)
        w['g_virtio_device_count'] = struct.pack('<I', licz)
    w.update(nadpisz or {})
    return w


def obraz_desk(u, pa, **nad):
    o = dict(magia=MAGIA_OBRAZU, wersja=1, stan_alokacji=1, kod_bledu=0, pa=pa, dane=A.HHDM + pa, rozmiar=524288, strony=128,
             pa_zatrzymane=pa, strony_zatrzymane=128, strona_bledu=(1 << 64) - 1)
    o.update(nad)
    if 'pa' in nad and 'pa_zatrzymane' not in nad:
        o['pa_zatrzymane'] = o['pa']
    if 'pa' in nad and 'dane' not in nad:
        o['dane'] = A.HHDM + o['pa']
    b = bytearray(u['ob_desk_rozmiar'])
    for k, n in (('magia', 8), ('wersja', 4), ('stan_alokacji', 4), ('kod_bledu', 4), ('pa', 8), ('dane', 8), ('rozmiar', 8),
                 ('strony', 8), ('pa_zatrzymane', 8), ('strony_zatrzymane', 8), ('strona_bledu', 8)):
        b[u['ob_' + k]:u['ob_' + k] + n] = (o[k] & ((1 << (8 * n)) - 1)).to_bytes(n, 'little')
    return bytes(b)


def zmien_mapowanie(n, pa, strona=17, user=False, ro=False, nx_off=False, inna=False):
    """Podmiana mapowania HHDM jednej strony bufora na lisc 4 KiB z innymi uprawnieniami / inna ramka (tablice swiata)."""
    va = A.HHDM + pa + strona * 4096
    t = n.s.t
    tab = n.wej['baza']
    sciezka = []
    for poz in (4, 3, 2):
        i = (va >> (12 + 9 * (poz - 1))) & 511
        e = t[tab][i]
        if e & 0x80:                                            # duza strona -> rozbicie do tablicy nizszego poziomu
            baza = e & A.MASKA_ADRESU & ~((1 << (12 + 9 * (poz - 1))) - 1)
            nowa = max(t) + 0x1000
            krok = 1 << (12 + 9 * (poz - 2))
            atr = e & 0x8000000000000FFF & ~0x80
            t[nowa] = [(baza + j * krok) | atr | (0x80 if poz != 2 else 0) for j in range(512)]
            t[tab] = list(t[tab])
            t[tab][i] = nowa | atr
            e = t[tab][i]
        sciezka.append((tab, i))
        tab = e & A.MASKA_ADRESU
    i = (va >> 12) & 511
    sciezka.append((tab, i))

    def zmien(tab, i, f):
        t[tab] = list(t[tab])
        t[tab][i] = f(t[tab][i])
    # uprawnienia EFEKTYWNE: U = iloczyn po poziomach, R/W = iloczyn, NX = suma -> zmiana na CALEJ sciezce translacji
    for tb, ix in sciezka:
        if user:
            zmien(tb, ix, lambda e: e | 4)
        if nx_off:
            zmien(tb, ix, lambda e: e & ~(1 << 63))
    if ro:
        zmien(tab, i, lambda e: e & ~2)
    if inna:
        zmien(tab, i, lambda e: (e & ~A.MASKA_ADRESU) | ((e & A.MASKA_ADRESU) + 0x1000))


class SwiatV6:
    """Jeden punkt kontrolny: swiat fikstury w formacie 5 z rzeczywistym ukladem V6."""
    def __init__(self, swiat, gosc, obraz=None, stan_nad=None, virtio=None, bez=(), obraz_pa=None, wolne_strony=(),
                 sv_uklad=None, mapowanie=None, bledy_odczytu=(), elf_sha256=None, diag_nad=None, przydzielone=(),
                 qmp_kw=None):
        moduly()
        self.g = gosc
        self.qmp_kw = dict(qmp_kw or {})               # V6-OBS-R: rejestry atrapy QMP (rip, ogolne) - sciezka B
        n = F.Natywna(swiat=swiat, diagnostyczny=True, format_diag=4,
                      magazyn4=lambda pa: self.g.obraz4(pa, magia=MAGIA5, wersja=5))
        pa_mag = n.pa_magazynu
        n.przydziel_magazyn4(128)                       # obraz: kolejne 128 ramek przydzielonych w PMM
        self.pa_obrazu = n.pa_magazynu if obraz_pa is None else obraz_pa(pa_mag)
        self.pa_magazynu = n.pa_magazynu = pa_mag
        w = bytearray(n.wej['pmm']['wolne'])
        for pa, ile in przydzielone:                    # dodatkowe ramki przydzielone (np. obraz przed magazynem)
            for r in range(pa >> 12, (pa >> 12) + ile):
                w[r >> 3] &= ~(1 << (r & 7)) & 0xFF
        for pa in wolne_strony:
            r = pa >> 12
            w[r >> 3] |= 1 << (r & 7)
        n.wej = dict(n.wej, pmm=dict(n.wej['pmm'], wolne=bytes(w)))
        n.zmienna('mapa_bitowa', bytes(n.wej['pmm']['wolne']))
        u = n.u
        u['symbole']['g_diag6s5ar6_deskryptor'] = u['symbole'].pop('g_diag6s5ar4_deskryptor')
        u['symbole']['g_diag6s5ar6_obraz'] = ADR_OBRAZ
        u['diag'] = copy.deepcopy(DANE['diag'])
        u['diag'].update(diag_nad or {})
        sv = copy.deepcopy(sv_uklad or DANE['stan_v6'])
        adr = ADR_STAN
        for k in sorted(sv['symbole']):
            sv['symbole'][k] = adr
            adr += (sv['rozmiary'][k] + 63) & ~63
        u['stan_v6'] = sv
        if elf_sha256:
            u['elf_sha256'] = elf_sha256
        u['uklad_sha256'] = UK.kanoniczny(u)
        if 'diag-obraz' not in bez:
            n.blok(ADR_OBRAZ, obraz_desk(u['diag'], self.pa_obrazu, **(obraz or {})))
        if 'stan-v6' not in bez:
            st = stan_bajty(sv, stan_nad, virtio)
            for k in sv['symbole']:
                n.blok(sv['symbole'][k], st[k])
        if mapowanie is not None:
            mapowanie(n, self)
        self.n = n
        self.bledne = []                                # strony PA, dla ktorych pmemsave atrapy zwraca blad
        cz = A.CzytnikSlownikowy(n.s.t)
        for obszar in bledy_odczytu:
            zakresy = {'stan-v6': [(sv['symbole'][k], sv['rozmiary'][k]) for k in sv['symbole']],
                       'diag-obraz': [(ADR_OBRAZ, u['diag']['ob_desk_rozmiar'])]}[obszar]
            for va, dl in zakresy:
                for s in range(va & ~0xFFF, va + dl, 0x1000):
                    pa = A.tlumacz(cz, n.wej['baza'], s)
                    self.bledne.append((pa if isinstance(pa, int) else pa[0]) & ~0xFFF)

    def qmp(self):
        q = self.n.qmp(**self.qmp_kw)
        if not self.bledne:
            return q
        zle, stare = set(self.bledne), q.polecenie

        def polecenie(nazwa, **arg):
            if nazwa == 'pmemsave' and any(s <= arg['val'] + arg['size'] - 1 and arg['val'] <= s + 0xFFF for s in zle):
                return {'error': {'class': 'GenericError', 'desc': 'atrapa: blad odczytu obszaru'}}
            return stare(nazwa, **arg)
        q.polecenie = polecenie
        return q

    def migawka(self, punkt, numer, kontrakt=None):
        """Migawka bez adaptera (zrodlo fikstury) - testy jednostkowe dekodera. kontrakt v2: artefakty jak z adaptera
        (manifest narzedzi, commit narzedzi)."""
        d = self.n.dodatki(punkt=punkt, numer=numer)
        if kontrakt is not None and kontrakt.get('wersja_kontraktu', 1) == 2:
            d['artefakty'].update(narzedzia_manifest_sha256=M.sha256_json(kontrakt['narzedzia']),
                                  narzedzia_commit=kontrakt['narzedzia_commit'])
        return M.zbierz_migawke(self.n.zrodlo(), self.n.u, d)


def linie_punktu(n, nazwa):
    pid_k = {k: p for p, _, k in n.wej['procesy'] if k}
    l = [f'[6S5A-KVM] PUNKT {nazwa} SHM pid={pid_k[r[0]]} va={r[1]:#018x} pa={r[2]:#018x} wyc={1 if len(r) > 3 else 0} '
         f'przestrzen_pa={r[0]:#018x}\n' for r in n.wej['shm']]
    l.append(f'[6S5A-KVM] PUNKT {nazwa} SHM-REKORDOW={len(n.wej["shm"])} przestrzenie=2 baza_pa={n.wej["baza"]:#018x} '
             f'cr3={n.wej["baza"]:#018x}\n')
    l.append(f'[6S5A-KVM] PUNKT {nazwa} OKNO ms=4000\n')
    return ''.join(l)


def sesja(kat, swiaty, punkty, plan, elf=None, elf_sciezka=None, **zmiany_kontraktu):
    """Rzeczywisty adapter: punkt i przechwycony na swiecie swiaty[i] (te same adresy). Kontrakt v2 zapisany w kat
    (poza katalogami migawek). Zwraca (kat, sciezka_kontraktu, rozliczenie, kroki, P)."""
    moduly()
    kat = pathlib.Path(kat)
    kat.mkdir(parents=True, exist_ok=False)
    s0 = swiaty[0]
    kontrakt = s0.n.kontrakt(punkty=punkty, sledzenie=plan, **zmiany_kontraktu)
    kp = kat / 'kontrakt.json'
    F.kontrakt_do_pliku(kontrakt, kp)
    okna = {S.FUNKCJA_OKNA: OKNO, 'czas_monotoniczny_ns()': (0x11ba70, 0x11bb70), 'hpet_odczytaj_tick()': (0x11b9d0, 0x11ba70)}
    ktx = S.Kontekst(kontrakt, s0.n.u, okna, s0.n.cpu(), s0.n.wej['segmenty'], elf, elf_sciezka)   # V6-OBS-R: ELF -> sciezka B
    log = ['']
    P = S.Przechwytywanie(s0.qmp(), kat, ktx, lambda: log[0])
    kroki = []
    for i, (s, p) in enumerate(zip(swiaty, punkty)):
        P.qmp = s.qmp()
        log[0] += linie_punktu(s.n, p)
        kroki.append(P.krok())
    return kat, kp, P.rozliczenie(), tuple(kroki), P
