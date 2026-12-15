#!/usr/bin/env python3
"""Faza 6-S.5a-AUD-R: fikstura "natywna" KVM-3 - swiat syntetyczny zakodowany do SUROWEJ pamieci fizycznej goscia.

Koder jest NIEZALEZNY od parserow migawki (pisze bajty wg przesuniec DWARF ukladu kvm3 artefaktu IST dff9e44f):
tablica procesow, rejestr VMM (VA HHDM), mapy PMM, zakresy HHDM, kontrakt BMPK, MBI (tag 15 RSDP 2.0 + tag 6 mapy),
XSDT + MADT (LAPIC + IOAPIC), obiekty / wskazniki / tablice mapowan / tablice ramek SHM, generacje SHM i procesow,
metadane strefy kodu (kazda ramka lisci U+X zapieczetowana, licznik = liczba lisci), opcjonalnie bufor zdarzen diag.
Zmienne jadra leza pod PA == VA symbolu (tozsamosc bazy swiata obejmuje niskie adresy). Wszystko w pamieci hosta.

Uzycie (testy): from fikstura_kvm3 import Natywna; n = Natywna(korzenie=2, liscie=20000); n.zrodlo(); n.qmp(); n.kontrakt()
"""
import hashlib
import importlib.util
import json
import pathlib
import re
import struct
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
if str(KORZEN / 'narzedzia/brb') not in sys.path:
    sys.path.insert(0, str(KORZEN / 'narzedzia/brb'))
import audyt_tablic as A  # noqa: E402
import uklad_jadra_kvm3 as UK  # noqa: E402

spec = importlib.util.spec_from_file_location('pomiar_kvm3', KORZEN / 'narzedzia/brb/pomiar_audytora_aud_6s5a.py')
G = importlib.util.module_from_spec(spec)
spec.loader.exec_module(G)

STANY = ['PUSTY', 'GOTOWY', 'ZABLOKOWANY', 'ZABLOKOWANY_MYSZ', 'ZABLOKOWANY_ZDARZENIE', 'ZABLOKOWANY_KLAWIATURA', 'KONCZACY']
# Symbole i rozmiary z `nm -C -S` ELF IST dff9e44f (uklad-prod-ist-dff9e44f-v2.json) + symbole diagnostyczne fikstury
SYMBOLE = {'g_generacja_procesu': 0xcb4fa0, 'g_nastepna_generacja': 0x710288, 'g_ramki_kodu': 0xb2e020,
           'g_rejestr_przestrzeni': 0xb36a80, 'g_stosy_awaryjne': 0xc858a0, 'globalny_tss': 0xa48000, 'kopia_natywna': 0xaeb920,
           'liczba_wylaczen_hhdm': 0xaecd80, 'liczba_zakresow_hhdm': 0xaecd88, 'mapa_bitowa': 0xb0d6c0,
           'mapa_dostepnosci': 0xaed6c0, 'shm': 0xc78480, 'shm_generacje': 0xc783c0, 'shm_mapowania': 0xc78400,
           'shm_zajete': 0xc783a0, 'tablica_idt': 0xa63000, 'tablica_procesow': 0xca0260, 'wylaczenia_hhdm': 0xaecda0,
           'zakresy_hhdm': 0xaecea0, 'zakresy_hhdm_przepelnione': 0xaecd78}
SYMBOLE_DIAG = {'g_diag6s5ar_bufor': 0xcc0000, 'diag6s5a_okno_audytu': 0x12d400}
GDT_VA, GDT_LIMIT = 0xa47010, 0x6f
HEAP = 0xD00000                       # tablice kmalloc (mapowania / ramki SHM) - VA == PA w tozsamosci bazy
ACPI_XSDT, ACPI_MADT = 0x7FFE1000, 0x7FFE2000
LAPIC, IOAPIC = 0xFEE00000, 0xFEC00000
DIAG_POJEMNOSC = 64
# 6-S.5a-KVM3-P: bufor z epokami (format 3) - pojemnosc jak w jadrze diag v3 (8192), inny adres (327 872 B nie miesci
# sie przed HEAP); przesuniecia wg naglowka narzedzia/fixtures/diag6s5a_r3/diag6s5ar3_epoki.h (sprawdzane z DWARF v3)
DIAG3_POJEMNOSC = 8192
SYMBOLE_DIAG3 = {'g_diag6s5ar_bufor': 0xE40000, 'diag6s5a_okno_audytu': 0x12d400}
MAGIA_DIAG3 = 0x5A445233504F4B45
BRAK_PUNKTU = (1 << 64) - 1
UKLAD_DIAG3 = {'dz_rozmiar': 40, 'db_rozmiar': 192 + 40 * DIAG3_POJEMNOSC, 'dz_numer': 0, 'dz_pa': 8, 'dz_zrodlo': 16,
               'dz_cr3': 24, 'dz_rodzaj': 32, 'dz_poziom': 36, 'db_magia': 0, 'db_wersja': 8, 'db_pojemnosc': 12,
               'db_epoka': 16, 'db_punkt_poczatku': 24, 'db_punkt_konca': 32, 'db_sekwencja': 40, 'db_baza_sekwencji': 48,
               'db_zapisane': 56, 'db_odrzucone': 64, 'db_odrzucone_lacznie': 72, 'db_epoki_przepelnione': 80,
               'db_maska_przepelnionych': 88, 'db_nieobserwowane': 96, 'db_stan': 104, 'db_tryb': 108, 'db_uzbrojony': 112,
               'db_punkt_nazwa': 128, 'db_zdarzenia': 192, 'format': 3, 'pojemnosc': DIAG3_POJEMNOSC}

# 6-S.5a-KVM3-V4: deskryptor (256 B, w obrazie) + magazyn rekordow (80 stron, poza obrazem, HHDM) - przesuniecia wg
# narzedzia/fixtures/diag6s5a_r4/diag6s5ar4_epoki.h (static_assert offsetof; sprawdzane z DWARF v4)
MAGIA_DIAG4 = 0x5A445234504F4B45
SYMBOLE_DIAG4 = {'g_diag6s5ar4_deskryptor': 0xE40000, 'diag6s5a_okno_audytu': 0x12d400}
UKLAD_DIAG4 = dict({k: v for k, v in UKLAD_DIAG3.items() if k != 'db_zdarzenia'},
                   db_rozmiar=256, db_stan_alokacji=116, db_kod_bledu=120, db_rozmiar_rekordu=124, db_pa_magazynu=192,
                   db_magazyn=200, db_rozmiar_magazynu=208, db_strony_magazynu=216, mg_rozmiar=40 * DIAG3_POJEMNOSC,
                   rozmiar_magazynu=40 * DIAG3_POJEMNOSC, strony_magazynu=80, format=4)


class EpokiGoscia:
    """Model semantyki jadra diag v3 (diag6s5ar3_epoki.h + zastosuj_latke_r3.py) - generator surowego bufora do testow.
    Niezalezny od parsera atrybucji: pisze bajty wg UKLAD_DIAG3."""
    def __init__(self, pojemnosc=DIAG3_POJEMNOSC, cr3=0x1000):
        self.poj, self.cr3 = pojemnosc, cr3
        self.uzbrojony = 0
        self.h = {}
        self.rek = []

    def uzbroj(self):
        self.h = dict(epoka=0, punkt_poczatku=BRAK_PUNKTU, punkt_konca=BRAK_PUNKTU, sekwencja=0, baza_sekwencji=0, zapisane=0,
                      odrzucone=0, odrzucone_lacznie=0, epoki_przepelnione=0, maska_przepelnionych=0, nieobserwowane=0,
                      stan=1, tryb=1, punkt_nazwa='')
        self.rek = []
        self.uzbrojony = 1

    def zapisz(self, rodzaj, pa, zrodlo=0xffffffff80123456, poziom=0):
        h = self.h
        if not self.uzbrojony:
            return
        if h['tryb'] != 1:
            h['nieobserwowane'] += 1
            return
        h['sekwencja'] += 1
        if h['zapisane'] < self.poj:
            self.rek.append((h['sekwencja'], pa, zrodlo, self.cr3, rodzaj, poziom))
            h['zapisane'] += 1
        else:
            if h['odrzucone'] == 0:
                h['epoki_przepelnione'] += 1
                h['maska_przepelnionych'] |= 1 << min(h['epoka'], 63)
            h['odrzucone'] += 1
            h['odrzucone_lacznie'] += 1

    def zwolnij(self, pa, wynik=1, zrodlo=0xffffffff80123456):
        self.zapisz(2, pa, zrodlo, 0)
        self.zapisz(8, pa, zrodlo, wynik)

    def tablica(self, pa, zrodlo=0xffffffff80154a80):
        self.zapisz(1, pa, zrodlo, 0)
        self.zapisz(3, pa, zrodlo, 0)

    def zamknij(self, numer, nazwa):
        self.h.update(punkt_nazwa=nazwa[:63], punkt_konca=numer, stan=2)

    def otworz(self, numer, tryb=1):
        if not self.uzbrojony:
            return
        self.h.update(epoka=self.h['epoka'] + 1, punkt_poczatku=numer, punkt_konca=BRAK_PUNKTU, punkt_nazwa='',
                      baza_sekwencji=self.h['sekwencja'], zapisane=0, odrzucone=0, nieobserwowane=0, tryb=tryb, stan=1)
        self.rek = []

    def obraz4(self, pa, **nadpisz):
        """Format 4: (deskryptor 256 B, magazyn 327 680 B). Pola alokacji nadpisywalne (testy uszkodzen)."""
        d, h = UKLAD_DIAG4, dict(self.h, **nadpisz)
        b = bytearray(d['db_rozmiar'])
        struct.pack_into('<QII', b, 0, h.get('magia', MAGIA_DIAG4), h.get('wersja', 4), h.get('pojemnosc', self.poj))
        for k in ('epoka', 'punkt_poczatku', 'punkt_konca', 'sekwencja', 'baza_sekwencji', 'zapisane', 'odrzucone',
                  'odrzucone_lacznie', 'epoki_przepelnione', 'maska_przepelnionych', 'nieobserwowane'):
            struct.pack_into('<Q', b, d['db_' + k], h[k])
        for k in ('stan', 'tryb'):
            struct.pack_into('<I', b, d['db_' + k], h[k])
        struct.pack_into('<I', b, d['db_uzbrojony'], h.get('uzbrojony', self.uzbrojony))
        struct.pack_into('<III', b, 116, h.get('stan_alokacji', 1), h.get('kod_bledu', 0), h.get('rozmiar_rekordu', 40))
        nazwa = h['punkt_nazwa'].encode('ascii') if isinstance(h['punkt_nazwa'], str) else h['punkt_nazwa']
        b[d['db_punkt_nazwa']:d['db_punkt_nazwa'] + len(nazwa)] = nazwa
        pa_m = h.get('pa_magazynu', pa)
        struct.pack_into('<QQQQ', b, 192, pa_m, h.get('va_magazynu', (A.HHDM + pa_m) % (1 << 64)), h.get('rozmiar_magazynu', d['rozmiar_magazynu']),
                         h.get('strony_magazynu', d['strony_magazynu']))
        m = bytearray(d['rozmiar_magazynu'])
        for i, r in enumerate(nadpisz.get('rekordy', self.rek)[:self.poj]):
            struct.pack_into('<QQQQII', m, 40 * i, *r)
        return bytes(b), bytes(m)

    def obraz(self, **nadpisz):
        d, h = UKLAD_DIAG3, dict(self.h, **nadpisz)
        b = bytearray(d['db_rozmiar'])
        struct.pack_into('<QII', b, 0, h.get('magia', MAGIA_DIAG3), h.get('wersja', 3), h.get('pojemnosc', self.poj))
        for k in ('epoka', 'punkt_poczatku', 'punkt_konca', 'sekwencja', 'baza_sekwencji', 'zapisane', 'odrzucone',
                  'odrzucone_lacznie', 'epoki_przepelnione', 'maska_przepelnionych', 'nieobserwowane'):
            struct.pack_into('<Q', b, d['db_' + k], h[k])
        for k in ('stan', 'tryb'):
            struct.pack_into('<I', b, d['db_' + k], h[k])
        struct.pack_into('<I', b, d['db_uzbrojony'], h.get('uzbrojony', self.uzbrojony))
        nazwa = h['punkt_nazwa'].encode('ascii') if isinstance(h['punkt_nazwa'], str) else h['punkt_nazwa']
        b[d['db_punkt_nazwa']:d['db_punkt_nazwa'] + len(nazwa)] = nazwa
        for i, r in enumerate(nadpisz.get('rekordy', self.rek)[:self.poj]):
            struct.pack_into('<QQQQII', b, d['db_zdarzenia'] + 40 * i, *r)
        return bytes(b)


def uklad(diagnostyczny=False, format_diag=1):
    u = {'proces_rozmiar': 144, 'off_stan': 136, 'off_przestrzen': 24, 'off_cr3': 56, 'maks_procesow': 16,
         'wersja_ukladu': 'kvm3-1', 'diagnostyczny': diagnostyczny, 'elf_sha256': ('d' if diagnostyczny else 'e') * 64,
         'symbole': dict(SYMBOLE, **({3: SYMBOLE_DIAG3, 4: SYMBOLE_DIAG4}.get(format_diag, SYMBOLE_DIAG) if diagnostyczny else {})),
         'rozmiary_symboli': {},
         'mapa_rozmiar': 131072, 'vmm_maks': 256, 'hhdm_maks_zakresow': 128, 'hhdm_maks_wylaczen': 16,
         'stosy_awaryjne_rozmiar': 0xE0, 'generacje_rozmiar': 128,
         'kontrakt': {'rozmiar': 2408, 'off_cr3_rozruchu': 48, 'off_liczba': 100, 'off_zakresy': 360, 'maks': 64,
                      'zakres_rozmiar': 32, 'z_off_poczatek': 0, 'z_off_dlugosc': 8, 'z_off_rodzaj': 16, 'z_off_zycie': 20},
         'shm': {'obiekt_rozmiar': 64, 'mapowanie_rozmiar': 48, 'obiektow_max': 16, 'mapowan_na_proces': 8, 'procesow': 16,
                 'so_aktywny': 0, 'so_generacja': 4, 'so_wlasciciel': 8, 'so_flagi': 12, 'so_stron': 16, 'so_rozmiar': 24,
                 'so_fizyczne': 32, 'so_dostep': 40, 'so_mapowania': 56, 'so_wiadomosci': 60, 'sm_aktywne': 0,
                 'sm_handle': 8, 'sm_adres': 16, 'sm_rozmiar': 24, 'sm_obiekt': 32, 'sm_wycofywane': 36, 'sm_stron': 40},
         'ramki_kodu': {'rozmiar': 35400, 'maks_regionow': 64, 'regionow_pa': 2048, 'ramek_w_regionie': 512,
                        'rk_off_indeks': 0, 'rk_off_pa_regionu': 2048, 'rk_off_ramki': 2560, 'rk_off_liczba': 35328},
         'braki': []}
    u['diag'] = {'dz_rozmiar': 40, 'db_rozmiar': 64 + 40 * DIAG_POJEMNOSC, 'dz_numer': 0, 'dz_pa': 8, 'dz_zrodlo': 16,
                 'dz_cr3': 24, 'dz_rodzaj': 32, 'dz_poziom': 36, 'db_magia': 0, 'db_wersja': 8, 'db_pojemnosc': 12,
                 'db_zapisane': 16, 'db_przepelnienie': 24, 'db_uzbrojony': 32, 'db_zdarzenia': 64} if diagnostyczny else None
    if diagnostyczny and format_diag == 3:
        u['diag'] = dict(UKLAD_DIAG3)
    if diagnostyczny and format_diag == 4:
        u['diag'] = dict(UKLAD_DIAG4)
    u['uklad_sha256'] = UK.kanoniczny(u)
    return u


def sumuj(b):
    b = bytearray(b)
    return (256 - sum(b) % 256) % 256


def sdt(syg, tresc):
    h = bytearray(36)
    h[0:4] = syg
    struct.pack_into('<I', h, 4, 36 + len(tresc))
    h[8] = 1
    b = bytearray(h + tresc)
    b[9] = sumuj(b)
    return bytes(b)


class Natywna:
    def __init__(self, korzenie=2, liscie=20000, wariant='legalny', diagnostyczny=False, swiat=None, format_diag=1, bufor3=None,
                 magazyn4=None):
        if swiat is None:
            swiat = G.zbuduj(korzenie, liscie, wariant)
        self.s, self.wej = swiat
        self.format_diag = format_diag
        self.bufor3 = bufor3               # surowy bufor v3 (EpokiGoscia.obraz) albo None = zamknieta pusta epoka 0
        self.u = uklad(diagnostyczny, format_diag)
        self.diag = diagnostyczny
        self.pam = {}                      # pa -> bytes (bloki rozlaczne)
        self.zdarzenia = []
        self.uzbrojony = 1
        self.magazyn4 = magazyn4           # funkcja pa -> (deskryptor, magazyn) (EpokiGoscia.obraz4) albo None = epoka 0
        self.pa_magazynu = None
        if diagnostyczny and format_diag == 4:
            self.przydziel_magazyn4()
        self.zbuduj()

    def przydziel_magazyn4(self, strony=80):
        """Jak diag6s5ar4_uzbroj: pierwsza ciagla seria `strony` ramek WOLNYCH w PMM (powyzej 16 MiB) -> przydzielona
        (bit wolne = 0, dostepne bez zmian). Mapowanie HHDM swiata (P|W|NX) juz obejmuje RAM."""
        w = bytearray(self.wej['pmm']['wolne'])
        d = self.wej['pmm']['dostepne']
        f, run = 0x1000, 0
        while run < strony:
            if A.bit_mapy(w, f) and A.bit_mapy(d, f):
                run += 1
            else:
                run = 0
            f += 1
        p0 = f - strony
        for r in range(p0, f):
            w[r >> 3] &= ~(1 << (r & 7)) & 0xFF
        self.wej = dict(self.wej, pmm=dict(self.wej['pmm'], wolne=bytes(w)))   # kopia: swiat wspoldzielony bez zmian
        self.pa_magazynu = p0 << 12

    # ---------------------------------------------------------------- koder
    def blok(self, pa, b):
        self.pam[pa] = bytes(b)

    def zmienna(self, nazwa, b):
        self.blok(self.u['symbole'][nazwa], b)

    def zbuduj(self):
        wej, u = self.wej, self.u
        self.zmienna('mapa_bitowa', bytes(wej['pmm']['wolne']))
        self.zmienna('mapa_dostepnosci', bytes(wej['pmm']['dostepne']))
        rej = bytearray(8 * 256 + 8)
        for i, k in enumerate(wej['korzenie']):
            struct.pack_into('<Q', rej, 8 * i, A.HHDM + k)
        struct.pack_into('<Q', rej, 8 * 256, wej['liczba_rejestru'])
        self.zmienna('g_rejestr_przestrzeni', rej)
        tp = bytearray(144 * 16)
        gen = bytearray(128)
        for n, (pid, stan, k) in enumerate(wej['procesy']):
            struct.pack_into('<i', tp, pid * 144 + 136, STANY.index(stan))
            struct.pack_into('<Q', tp, pid * 144 + 24, A.HHDM + k if k else 0)
            struct.pack_into('<Q', tp, pid * 144 + 56, k)
            struct.pack_into('<Q', gen, 8 * pid, 100 + n)
        self.zmienna('tablica_procesow', tp)
        self.zmienna('g_generacja_procesu', gen)
        h = wej['hhdm']
        zb, wb = bytearray(16 * 128), bytearray(16 * 16)
        for i, (a, b) in enumerate(h['zakresy']):
            struct.pack_into('<QQ', zb, 16 * i, a, b)
        for i, (a, b) in enumerate(h['wylaczenia']):
            struct.pack_into('<QQ', wb, 16 * i, a, b)
        self.zmienna('zakresy_hhdm', zb)
        self.zmienna('wylaczenia_hhdm', wb)
        self.zmienna('liczba_zakresow_hhdm', struct.pack('<Q', len(h['zakresy'])))
        self.zmienna('liczba_wylaczen_hhdm', struct.pack('<Q', len(h['wylaczenia'])))
        self.zmienna('zakresy_hhdm_przepelnione', bytes([1 if h['przepelnione'] else 0]))
        # MBI w zakresie kontraktu rodzaj 3: tag 15 (RSDP 2.0 -> XSDT), wypelniacz, tag 6 (mapa) @ +0x100, koniec
        z3 = [r for r in wej['rozruch']['kontrakt'] if r['rodzaj'] == 3]
        mbi_pa = z3[0]['poczatek']
        rsdp = bytearray(36)
        rsdp[0:8] = b'RSD PTR '
        rsdp[9:15] = b'BRSZTN'
        rsdp[15] = 2
        struct.pack_into('<IIQ', rsdp, 16, 0, 36, ACPI_XSDT)
        rsdp[8] = sumuj(rsdp[:20])
        rsdp[32] = sumuj(rsdp)
        t15 = struct.pack('<II', 15, 8 + 36) + bytes(rsdp)
        t15 += bytes((8 - len(t15) % 8) % 8)
        mapa = wej['rozruch']['mapa_pamieci']
        t6 = struct.pack('<IIII', 6, 16 + 24 * len(mapa), 24, 0) + b''.join(struct.pack('<QQII', p, d, t, 0) for p, d, t in mapa)
        wyp = 0x100 - 8 - len(t15)
        mbi = bytearray(struct.pack('<II', 0, 0) + t15 + struct.pack('<II', 0x7FFF, wyp) + bytes(wyp - 8) + t6)
        mbi += bytes((8 - len(mbi) % 8) % 8) + struct.pack('<II', 0, 8)
        struct.pack_into('<I', mbi, 0, len(mbi))
        assert len(mbi) <= z3[0]['dlugosc'], len(mbi)
        self.mbi_pa, self.mapa_pa, self.mapa_dl = mbi_pa, mbi_pa + 0x100, len(t6)
        self.blok(mbi_pa, mbi)
        self.blok(ACPI_XSDT, sdt(b'XSDT', struct.pack('<Q', ACPI_MADT)))
        self.blok(ACPI_MADT, sdt(b'APIC', struct.pack('<II', LAPIC, 1) + struct.pack('<BBBBII', 1, 12, 0, 0, IOAPIC, 0) +
                                 struct.pack('<BBBBI', 0, 8, 0, 0, 1)))
        k = bytearray(2408)
        struct.pack_into('<IHH', k, 0, 0x4B504D42, 1, 0)
        struct.pack_into('<QQI', k, 56, self.mapa_pa, self.mapa_dl, 1)
        struct.pack_into('<I', k, 100, len(wej['rozruch']['kontrakt']))
        for i, r in enumerate(wej['rozruch']['kontrakt']):
            struct.pack_into('<QQIII', k, 360 + 32 * i, r['poczatek'], r['dlugosc'], r['rodzaj'], 1, r['flagi'])
        self.zmienna('kopia_natywna', k)
        self.zmienna('globalny_tss', bytes(0x68))
        self.zmienna('tablica_idt', bytes(0x1000))
        self.zmienna('g_stosy_awaryjne', bytes(0xE0))
        self.blok(GDT_VA, bytes(GDT_LIMIT + 1))
        self.zakoduj_shm()
        self.zakoduj_ramki_kodu()
        if self.diag:
            self.zakoduj_diag()

    def zakoduj_shm(self, licznik_delta=0, generacja_delta=0):
        """Rekordy SHM swiata -> serie (korzen, ciagle VA, ta sama flaga wycofania): jedna seria = jeden obiekt (stron =
        dlugosc serii) i jedno mapowanie w tablicy mapowan procesu wlasciciela korzenia (<= 8 na proces, <= 16 obiektow).
        licznik_delta / generacja_delta psuja PIERWSZY obiekt (testy konfliktow)."""
        us = self.u['shm']
        pid_korzenia = {k: pid for pid, _, k in self.wej['procesy'] if k}
        serie = []
        for r in sorted(self.wej['shm'], key=lambda r: (r[0], r[1])):
            wyc = len(r) > 3 and r[3] is True
            s0 = serie[-1] if serie else None
            if s0 and s0['k'] == r[0] and s0['wyc'] == wyc and s0['va'] + 0x1000 * len(s0['pa']) == r[1]:
                s0['pa'].append(r[2])
            else:
                serie.append({'k': r[0], 'va': r[1], 'wyc': wyc, 'pa': [r[2]]})
        assert len(serie) <= us['obiektow_max'], len(serie)
        ob, wsk, gen = bytearray(64 * 16), bytearray(8 * 16), bytearray(4 * 16)
        tab_map = {}
        heap = HEAP
        for i, sr in enumerate(serie):
            fiz = heap
            heap += 0x1000
            self.blok(fiz, b''.join(struct.pack('<Q', p) for p in sr['pa']))
            o = 64 * i
            ob[o] = 1
            pid = pid_korzenia[sr['k']]
            struct.pack_into('<IiII', ob, o + 4, 7 + i + (generacja_delta if i == 0 else 0), pid, 0, len(sr['pa']))
            struct.pack_into('<QQ', ob, o + 24, 0x1000 * len(sr['pa']), fiz)
            struct.pack_into('<I', ob, o + 56, 1 + (licznik_delta if i == 0 else 0))
            struct.pack_into('<I', gen, 4 * i, 7 + i)
            mp = tab_map.setdefault(pid, bytearray(48 * 8))
            slot = sum(1 for x in range(8) if mp[48 * x])
            assert slot < 8
            m0 = 48 * slot
            mp[m0] = 1
            struct.pack_into('<QQQI', mp, m0 + 8, 0x1234 + i, sr['va'], 0x1000 * len(sr['pa']), i)
            mp[m0 + 36] = 1 if sr['wyc'] else 0
            struct.pack_into('<I', mp, m0 + 40, len(sr['pa']))
        for pid, mp in sorted(tab_map.items()):
            self.blok(heap, mp)
            struct.pack_into('<Q', wsk, 8 * pid, heap)
            heap += 0x1000
        self.zmienna('shm', ob)
        self.zmienna('shm_mapowania', wsk)
        self.zmienna('shm_generacje', gen)
        self.zmienna('shm_zajete', struct.pack('<Q', len(serie)))

    def liscie_ux(self):
        licz = {}

        def rek(pa, poz, u, nx):
            for i, e in enumerate(self.s.t[pa][:256] if poz == 4 else self.s.t[pa]):
                if not e & 1:
                    continue
                uu, xx = u and bool(e & 4), nx or bool(e >> 63 & 1)
                if poz == 1 or (poz < 4 and e & A.BIT_PS):
                    if uu and not xx:
                        rozm = 1 << (12 + 9 * (poz - 1))
                        p = e & A.MASKA_ADRESU & ~(rozm - 1)
                        for f in range(p, p + rozm, 0x1000):
                            licz[f] = licz.get(f, 0) + 1
                else:
                    rek(e & A.MASKA_ADRESU, poz - 1, uu, xx)
        for k in sorted(set(self.wej['korzenie']) | {k for _, _, k in self.wej['procesy'] if k}):
            rek(k, 4, True, False)
        return licz

    def zakoduj_ramki_kodu(self, pomin=(), licznik_delta=0):
        licz = self.liscie_ux()
        m = bytearray(35400)
        regiony = sorted({f >> 21 for f in licz})
        for k, r in enumerate(regiony):
            m[r] = k + 1
            struct.pack_into('<Q', m, 2048 + 8 * k, r << 21)
        for f, n in licz.items():
            if f in pomin:
                continue
            k = regiony.index(f >> 21)
            m[2560 + k * 512 + ((f >> 12) & 511)] = 3 | ((n + licznik_delta) << 3)
        struct.pack_into('<I', m, 35328, len(regiony))
        self.zmienna('g_ramki_kodu', m)

    def zakoduj_diag(self):
        d = self.u['diag']
        if self.format_diag == 4:
            if self.magazyn4 is None:
                g = EpokiGoscia(cr3=self.wej['baza'])
                g.uzbroj()
                g.zamknij(0, 'K0-baza')
                self.magazyn4 = g.obraz4
            desk, mag = self.magazyn4(self.pa_magazynu)
            self.zmienna('g_diag6s5ar4_deskryptor', desk)
            self.blok(self.pa_magazynu, mag)
            return
        if self.format_diag == 3:
            if self.bufor3 is None:
                g = EpokiGoscia(cr3=self.wej['baza'])
                g.uzbroj()
                g.zamknij(0, 'K0-baza')
                self.bufor3 = g.obraz()
            self.zmienna('g_diag6s5ar_bufor', self.bufor3)
            return
        b = bytearray(d['db_rozmiar'])
        zapisane = len(self.zdarzenia)
        struct.pack_into('<QIIQQI', b, 0, 0x5A44524146444941, 1, DIAG_POJEMNOSC, zapisane,
                         max(0, zapisane - DIAG_POJEMNOSC), self.uzbrojony)
        for i, (rodzaj, pa, zrodlo, poziom) in enumerate(self.zdarzenia[:DIAG_POJEMNOSC]):
            struct.pack_into('<QQQQII', b, 64 + 40 * i, i + 1, pa, zrodlo, self.wej['baza'], rodzaj, poziom)
        self.zmienna('g_diag6s5ar_bufor', b)

    # ---------------------------------------------------------------- odczyt (protokol zrodla migawki)
    def czytaj(self, pa, n):
        for p, b in self.pam.items():
            if p <= pa and pa + n <= p + len(b):
                return b[pa - p:pa - p + n]
        raise A.BrakDanych(f'pamiec fikstury: {pa:#x}+{n} poza blokami')

    def rejestry_tekst(self, rip=0x12d4aa, rfl=0x46, rsp=0xD80000, cs=0x10, ogolne=None):
        # V6-OBS-R: pelny zestaw rejestrow ogolnych (jak 'info registers' QEMU) - wymagany przez weryfikacje kontekstu
        g = dict({k: 0 for k in ('RAX', 'RBX', 'RCX', 'RDX', 'RSI', 'RDI', 'RBP', 'R8', 'R9', 'R10', 'R11', 'R12', 'R13', 'R14',
                                 'R15')}, **(ogolne or {}))
        return (f'RAX={g["RAX"]:016x} RBX={g["RBX"]:016x} RCX={g["RCX"]:016x} RDX={g["RDX"]:016x}\n'
                f'RSI={g["RSI"]:016x} RDI={g["RDI"]:016x} RBP={g["RBP"]:016x} RSP={rsp:016x}\n'
                f'R8 ={g["R8"]:016x} R9 ={g["R9"]:016x} R10={g["R10"]:016x} R11={g["R11"]:016x}\n'
                f'R12={g["R12"]:016x} R13={g["R13"]:016x} R14={g["R14"]:016x} R15={g["R15"]:016x}\n'
                f'RIP={rip:016x} RFL={rfl:08x} [---Z-P-] CPL={cs & 3} II=0\n'
                f'CS ={cs:04x} 0000000000000000 ffffffff 00af9b00 DPL=0 CS64 [-RA]\n'
                f'TR =0028 0000000000a48000 00000067 00008b00 DPL=0 TSS64-busy\n'
                f'GDT=     {GDT_VA:016x} {GDT_LIMIT:08x}\nIDT=     0000000000a63000 00000fff\n'
                f'CR0=80010033 CR2=0000000000000000 CR3={self.wej["baza"]:016x} CR4=000006b0\n'
                f'EFER=0000000000000d01\n')

    def tablica(self, pa):
        if pa not in self.s.t and pa < G.RAM_KONIEC:
            return [0] * 512
        return A.CzytnikSlownikowy(self.s.t).tablica(pa)

    def cpu(self):
        return {'maxphyaddr': self.wej['cpu']['maxphyaddr'], 'page1gb': self.wej['cpu']['page1gb'], 'zweryfikowane': True,
                'zrodlo': 'QOM (fikstura)', 'dowod': {'qom': {'phys-bits': self.wej['cpu']['maxphyaddr'],
                                                              'pdpe1gb': self.wej['cpu']['page1gb'], 'host-phys-bits': False},
                                                      'host': {'phys_bits': 39, 'pdpe1gb': True}}}

    def artefakty(self, punkt='K0-baza', numer=0, sesja='kvm-3', **zmiany):
        a = {'commit': 'c' * 40, 'rodzaj_artefaktu': 'diagnostyczny' if self.diag else 'produkcyjny',
             'elf_sha256': self.u['elf_sha256'], 'stripped_sha256': '1' * 64, 'iso_sha256': '2' * 64, 'efi_sha256': '3' * 64,
             'uklad_sha256': self.u['uklad_sha256'], 'instrumentacja_sha256': '4' * 64 if self.diag else None,
             'adapter_sha256': '5' * 64, 'sesja': sesja, 'punkt': punkt, 'numer_punktu': numer}
        a.update(zmiany)
        return a

    def kontrakt(self, punkty=('K0-baza', 'K1-A-B-zywe', 'K2-po-zakonczeniu-A'), sledzenie=None, **zmiany):
        k = {'format': 'bursztyn-kontrakt-tozsamosci-kvm3', 'wersja': 1, 'punkty': list(punkty)}
        if sledzenie is not None:          # 6-S.5a-KVM3-P: kontrakt v2 (manifest narzedzi z katalogu modulow testu)
            import manifest_narzedzi_kvm3p as MN
            k.update(wersja_kontraktu=2, narzedzia_commit='b' * 40, narzedzia=MN.zbuduj(), sledzenie=list(sledzenie))
        k.update({x: v for x, v in self.artefakty().items() if x not in ('punkt', 'numer_punktu')})
        k.update(zmiany)
        return k

    def dodatki(self, **kw):
        d = {'cpu': self.cpu(), 'segmenty': self.wej['segmenty'], 'shm': self.wej['shm'], 'shm_kompletne': True,
             'artefakty': self.artefakty(**kw), 'punkt': kw.get('punkt', 'K0-baza'), 'tryb': 'natywny'}
        return d

    def zrodlo(self):
        return ZrodloNatywne(self)

    def qmp(self, **kw):
        return QmpNatywny(self, **kw)


class ZrodloNatywne:
    """Protokol zrodla migawki (jak ZrodloQMP) bez QMP."""
    def __init__(self, n):
        self.n = n

    def rejestry_tekst(self):
        return self.n.rejestry_tekst()

    def tablica(self, pa):
        return self.n.tablica(pa)

    def tlumacz(self, va):
        return A.tlumacz(A.CzytnikSlownikowy(self.n.s.t), self.n.wej['baza'], va)

    def zmienna(self, nazwa, n):
        if nazwa not in self.n.u['symbole']:
            raise A.BrakDanych(f'brak symbolu {nazwa}')
        return self.n.czytaj(self.n.u['symbole'][nazwa], n)

    def wirt(self, va, n):
        return self.n.czytaj(va, n)

    def fiz(self, pa, n):
        return self.n.czytaj(pa, n)


class QmpNatywny:
    """Atrapa QMP: info registers, xp /512gx, pmemsave, stop/cont, query-status, query-kvm, query-cpus-fast, qom-get.
    Parametry usterek: rejestry (tekst albo funkcja), bledy_pmemsave (zbior PA), rip, rfl, zly_xp (zbior PA)."""
    def __init__(self, n, rip=0x12d400, rfl=0x46, rejestry=None, bledy_pmemsave=(), zly_xp=(), status_po_stop='paused',
                 rsp=0xD80000, cs=0x10, ogolne=None):
        self.n, self.rip, self.rfl, self.rej, self.rsp, self.cs = n, rip, rfl, rejestry, rsp, cs
        self.ogolne = ogolne
        self.bledy_pmemsave, self.zly_xp, self.status_po_stop = set(bledy_pmemsave), set(zly_xp), status_po_stop
        self.dziennik, self.dziala = [], True

    def bajty(self, pa, n):
        try:
            return self.n.czytaj(pa, n)
        except A.BrakDanych:
            out = bytearray()
            for a in range(pa, pa + n, 8):
                t = self.n.s.t.get(a >> 12 << 12)
                out += struct.pack('<Q', t[(a & 0xFFF) >> 3]) if t is not None else bytes(8)
            return bytes(out[:n])

    def polecenie(self, nazwa, **arg):
        self.dziennik.append((nazwa, arg))
        if nazwa == 'stop':
            self.dziala = False
            return {'return': {}}
        if nazwa == 'cont':
            self.dziala = True
            return {'return': {}}
        if nazwa == 'query-status':
            return {'return': {'running': self.dziala, 'status': 'running' if self.dziala else self.status_po_stop}}
        if nazwa == 'query-kvm':
            return {'return': {'enabled': True, 'present': True}}
        if nazwa == 'query-cpus-fast':
            return {'return': [{'qom-path': '/machine/unattached/device[0]', 'cpu-index': 0}]}
        if nazwa == 'qom-get':
            v = {'phys-bits': self.n.wej['cpu']['maxphyaddr'], 'host-phys-bits': False, 'pdpe1gb': self.n.wej['cpu']['page1gb'],
                 'host-phys-bits-limit': 0}
            return {'return': v[arg['property']]}
        if nazwa == 'human-monitor-command':
            c = arg['command-line']
            if c == 'info registers':
                if self.rej is not None:
                    return {'return': self.rej() if callable(self.rej) else self.rej}
                return {'return': self.n.rejestry_tekst(self.rip, self.rfl, self.rsp, self.cs, self.ogolne)}
            m = re.match(r'xp /512gx (0x[0-9a-f]+)$', c)
            if m:
                pa = int(m[1], 16)
                if pa in self.zly_xp:
                    return {'return': 'Cannot access memory\n'}
                t = self.n.tablica(pa)
                return {'return': ''.join(f'{pa + 16 * i:016x}: 0x{t[2 * i]:016x} 0x{t[2 * i + 1]:016x}\n' for i in range(256))}
            return {'error': {'desc': f'nieznane {c}'}}
        if nazwa == 'pmemsave':
            if arg['val'] in self.bledy_pmemsave:
                return {'error': {'class': 'GenericError', 'desc': 'atrapa: blad odczytu'}}
            pathlib.Path(arg['filename']).write_bytes(self.bajty(arg['val'], arg['size']))
            return {'return': {}}
        return {'error': {'desc': f'nieznane polecenie {nazwa}'}}


def kontrakt_do_pliku(k, sciezka):
    pathlib.Path(sciezka).write_bytes((json.dumps(k, sort_keys=True, ensure_ascii=True, indent=1) + '\n').encode())
    return hashlib.sha256(pathlib.Path(sciezka).read_bytes()).hexdigest()
