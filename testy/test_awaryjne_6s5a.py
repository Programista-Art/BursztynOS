#!/usr/bin/env python3
"""6-S.5a-FAIL-PREP: deterministyczne fikstury polityki akceptacji sciezek awaryjnych, adaptera obserwacji i nakladki.

Bez QEMU. Fikstury = syntetyczne dossier sesji (dowody.json + pliki ze skrotami), spojne z ukladem syntetycznym.
Kazdy przypadek wadliwy zmienia JEDNA ceche dowodu i oczekuje okreslonej decyzji (nigdy AKCEPTACJA).
6-S.5a-FAIL-AUD-R: mapy PMM fikstur w semantyce PRODUKCYJNEJ (1 = wolna; mapa_dostepnosci), potwierdzonej niezalezna
wyrocznia (testy/wyrocznia_pmm_6s5a_host.cpp na produkcyjnym pmm.cpp) - nie wspolnym zalozeniem z narzedziem (W-2);
sciezka powrotu do okna (W-3) na zatwierdzonych ELF F-DMA / F-H4 (fikstury specyficzne dla artefaktu).
AW_MODUL_KAT (opcjonalnie): katalog z (zmutowanym) awaryjne_6s5a.py - kampania mutacyjna.
"""
import copy
import hashlib
import json
import os
import pathlib
import re
import struct
import subprocess
import sys
import tempfile
import unittest

KORZEN = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, os.environ.get('AW_MODUL_KAT') or str(KORZEN / 'narzedzia/brb'))
if os.environ.get('AW_MODUL_KAT'):
    sys.path.insert(1, str(KORZEN / 'narzedzia/brb'))
sys.dont_write_bytecode = True
import awaryjne_6s5a as AW  # noqa: E402
import sesja_awaryjna_6s5a as SA  # noqa: E402

NAKLADKA = KORZEN / 'narzedzia/fixtures/diag6s5a_f'
BAZA = '48f0f8d114ad8d83c3ef358d864937f36e7d2111'
H = lambda c: c * 64   # noqa: E731


def zl(a, b):
    return {**a, **b}


def rekord(kod, slowa):
    w = [0] * 64
    for i, v in slowa.items():
        w[i] = v
    return struct.pack('<4Q', AW.MAGIA, 1, kod, 64) + struct.pack('<64Q', *w)


def wzor_ramki(ziarno, pa):
    return b''.join(struct.pack('<Q', AW.wzor(ziarno, pa, i)) for i in range(512))


WOLNE = 400000          # licznik PMM rekordow fikstur (WOLNE_PRZED / WOLNE_PO)
POCZATEK_RAM = 0x100000


def ustaw_bit(m, n, v):
    if v:
        m[n >> 3] |= 1 << (n & 7)
    else:
        m[n >> 3] &= ~(1 << (n & 7)) & 0xFF


def mapy_z(*zajete, wolne=WOLNE, niedostepne=()):
    """(mapa_bitowa, mapa_dostepnosci) w semantyce pmm.cpp: pula = ciag ramek od 1 MiB (wolne + zajete), 1 = wolna;
    zajete: ramki przydzielone (dostepne, bit 0); niedostepne: ramki poza pula (oba bity 0). Pelne 4 GiB."""
    m, d = bytearray(AW.MAPA_BAJTY), bytearray(AW.MAPA_BAJTY)
    zaj = {pa >> 12 for pa in zajete}
    nied = {pa >> 12 for pa in niedostepne}
    n, wolnych = POCZATEK_RAM >> 12, 0
    while wolnych < wolne:
        if n not in nied:
            ustaw_bit(d, n, 1)
            if n not in zaj:
                ustaw_bit(m, n, 1)
                wolnych += 1
        n += 1
    for z in zaj:
        ustaw_bit(d, z, 1)
    for z in nied:
        ustaw_bit(m, z, 0)
        ustaw_bit(d, z, 0)
    return bytes(m), bytes(d)


POLA_FD = {'vd_rozmiar': 512, 'dma_rozmiar': 48, 'rng_rozmiar': 128, 'vq_rozmiar': 128, 'rng_dev': 0, 'rng_vq': 8,
           'rng_dma': 32, 'rng_initialized': 96, 'rng_has_error': 97, 'vq_dma': 40, 'vd_bus': 0, 'vd_slot': 1, 'vd_func': 2,
           'vd_dma_moze_byc_aktywne': 8, 'vd_dma_terminalny': 9, 'vd_dma_zatrzymanych': 10, 'vd_dma_zatrzymane': 16,
           'vd_dma_zatrzymane_maks': 8, 'dma_physical_address': 8, 'dma_page_count': 24, 'dma_stan': 32, 'dma_wynik': 36,
           'dma_wlasciciel': 40}
SYM_ADR = 0x300000


class Fikstura:
    """Spojne dossier sesji dla scenariusza; modyfikatory zmieniaja jedna ceche przed zapisem."""
    def __init__(self, scen):
        self.scen = scen
        self.toz = {'commit': 'c' * 40, 'rodzaj_artefaktu': 'diagnostyczny', 'instrumentacja_sha256': H('d'),
                    'elf_sha256': H('b'), 'stripped_sha256': H('e'), 'iso_sha256': H('f'), 'efi_sha256': H('1'),
                    'uklad_sha256': H('a'), 'adapter_sha256': H('2'), 'sesja': f'fp-{scen}-proba',
                    'punkty': AW.SCENARIUSZE[scen]['punkty']}
        self.ka = {'format': AW.FORMAT_KONTRAKTU, 'wersja': 1, 'polityka': AW.POLITYKA, 'scenariusz': scen,
                   'kod_scenariusza': AW.KOD[scen], 'oczekiwany_punkt_awarii': AW.SCENARIUSZE[scen]['punkt_awarii'],
                   'punkty': AW.SCENARIUSZE[scen]['punkty'], 'sesja': self.toz['sesja'], 'tozsamosc_sha256': H('3'),
                   'narzedzia_commit': '5' * 40,
                   'narzedzia': {'format': 'bursztyn-manifest-narzedzi-kvm3p', 'pliki': {'awaryjne_6s5a.py': H('4')}}}
        sym = sorted(AW.SCENARIUSZE[scen]['symbole'])
        self.uklad = {'uklad_sha256': H('a'), 'elf_sha256': H('b'), 'awaryjny': {
            'scenariusz': scen, 'kod': AW.KOD[scen], 'symbole': {n: hex(SYM_ADR + 0x10000 * i) for i, n in enumerate(sym)},
            'rozmiary': {}, 'funkcje': {'diag6s5a_okno_audytu': ['0x200000', '0x200100'],
                                        'zatrzymaj_start_pamieci': ['0x201000', '0x201100']},
            'pola': dict(POLA_FD) if scen == 'FDMA' else {}}}
        if scen == 'FH1':
            self.uklad['awaryjny']['rip_fail_stop'] = hex(0x201010)
        self.elf_bajty = b'ELF-syntetyczny-' + scen.encode()
        self.elf_sha = AW.sha256_bajtow(self.elf_bajty)
        self.toz['elf_sha256'] = self.uklad['elf_sha256'] = self.elf_sha
        self.com1 = []
        self.obs = []          # [(punkt, rejestry, {nazwa: bajty}, dodatki)]
        self.koniec = {'powod': 'ZAKONCZONO-PO-OBSERWACJACH', 'qemu_kod': 0}
        getattr(self, 'buduj_' + scen.lower())()

    # -------------------------------------------------------------------------------------------------- F-H1
    def buduj_fh1(self):
        self.cr3_p, self.cr3_n, st0, st256 = 0x7F801000, 0x7D0C3000, 0x7D0C4003, 0x7D0C5003
        F = AW.FH1
        self.rek = {F['CR3_ODCZYTY']: 2, F['CR3_ODCZYT0']: self.cr3_p, F['CR3_ODCZYT0'] + 1: self.cr3_n,
                    F['CR3_ZAPISY']: 2, F['CR3_ZAPIS0']: self.cr3_n, F['CR3_ZAPIS0'] + 1: self.cr3_p, F['HHDM_PROBY']: 1,
                    F['WSTRZYKNIECIA']: 1, F['HHDM_V0']: st0, F['ST_PML4_0']: st0, F['OCZEKIWANY_WSTRZ']: st0 ^ 0x200,
                    F['HHDM_V256']: st256, F['ST_PML4_256']: st256, F['PA_PML4']: self.cr3_n,
                    F['WOLNE_PRZY_WSTRZ']: 400000, F['ODMOWY_PRZY_WSTRZ']: 3, F['ZATRZYMANE_PRZY_WSTRZ']: 5}
        self.com1 = ['BRB: start', '[PMM] gotowy',
                     f'[6S5A-F] FH1 WSTRZYKNIECIE etap=7 cr3_poprzedni=0x{self.cr3_p:016X} cr3_nowy=0x{self.cr3_n:016X} '
                     f'oczekiwany_pml4_0=0x{st0 ^ 0x200:016X}', '',
                     f'[VMM] KRYTYCZNY BLAD INICJALIZACJI PAMIECI: etap=0x000000000000000B kod=0x0000000000000000 '
                     f'szczegol=0x{self.cr3_n:016X}', '[VMM] HHDM nieczytelny w aktywnym CR3',
                     '[KERNEL-PANIC] Start zatrzymany: VMM nie opublikowal gotowosci, podsystemy zalezne nie startuja.', '']
        for i, p in enumerate(self.ka['punkty']):
            self.obs.append([p, {'RIP': 0x201010, 'RFL': 0x2, 'CS': 0x8, 'CR3': self.cr3_p}, self.pamiec_fh1(),
                             {'czas_s': 10.0 + 6.0 * i, 'instrukcje_rip': b'\xfa\xf4\xeb\xfc'}])

    def pamiec_fh1(self):
        return {'g_diag6s5af_dowod': rekord(1, self.rek), 'vmm_zainicjalizowany': b'\0', 'direct_map_aktywny': b'\0',
                'bazowe_pml4_jadra': bytes(8), 'globalne_pml4': bytes(8), 'g_odmowy_sanityzacji': struct.pack('<Q', 3),
                'g_zatrzymane_ramki': struct.pack('<Q', 5), 'pmm_zainicjalizowany': b'\1'}

    # -------------------------------------------------------------------------------------------------- F-H4
    def buduj_fh4(self):
        self.pa, self.ziarno = 0x5A3F000, 0x46344832DEADBEEF
        F = AW.FH4
        baza = {F['PA']: self.pa, F['ZIARNO']: self.ziarno, F['WOLNE_PRZED']: 400000, F['ODMOWY_PRZED']: 0,
                F['ZATRZYMANE_PRZED']: 0}
        k0 = zl(baza, {F['ETAP']: 2})
        k1 = zl(baza, {F['ETAP']: 3, F['WYNIK']: 6, F['SKUTEK']: 1, F['PROBY_WLASCICIELA']: 1, F['TRAFIENIA']: 1,
                           F['WEJSCIA_PA']: 1, F['WOLNE_PO']: 400000, F['ODMOWY_PO']: 1, F['ZATRZYMANE_PO']: 1,
                           F['DECYZJA_PO']: 5, F['BLEDNA_PO']: self.pa, F['WZORZEC_OK']: 1, F['BILANS_ZACHOWANE']: 1,
                           F['TERMINALNY']: 1})
        k2 = zl(k1, {F['ETAP']: 5, F['KONTROLNE']: 64, F['KONTROLNE_ZWOLNIONE']: 64, F['WOLNE_PO_KONTROLI']: 400000})
        self.reki = [k0, k1, k2]
        self.liczniki = [(0, 0), (1, 1), (1, 1)]
        pa = f'0x{self.pa:016x}'
        self.com1 = ['System operacyjny gotowy!', f'[6S5A-F] FH4 RAMKA pa={pa} ziarno=0x{self.ziarno:016x}',
                     '[6S5A-F] PUNKT FH4-K0-przed STAN scenariusz=4 etap=2 cr3=0x0000000001000000',
                     '[6S5A-F] PUNKT FH4-K0-przed OKNO ms=4000', '[6S5A-F] PUNKT FH4-K0-przed KONIEC-OKNA pauza_ms=4100',
                     f'[6S5A-F] FH4 ZWOLNIENIE pa={pa} wynik=6 skutek=1 terminalny=1',
                     '[6S5A-F] PUNKT FH4-K1-po-odmowie OKNO ms=4000',
                     '[6S5A-F] FH4 KONTROLA przydzialy=64 kolizje=0 zwolnione=64',
                     '[6S5A-F] PUNKT FH4-K2-koniec OKNO ms=4000', '[KERNEL] [6S5A-F] SCENARIUSZ ZAKONCZONY', '']
        self.ramki = [wzor_ramki(self.ziarno, self.pa)] * 3
        self.mapy = [mapy_z(self.pa)] * 3
        self.odbuduj_fh4()

    def odbuduj_fh4(self):
        self.obs = []
        for i, p in enumerate(self.ka['punkty']):
            self.obs.append([p, {'RIP': 0x200010, 'RFL': 0x46, 'CS': 0x8, 'CR3': 0x1000000},
                             {'g_diag6s5af_dowod': rekord(4, self.reki[i]), 'g_diag6s5af_pa': struct.pack('<Q', self.pa if i else 0),
                              'g_odmowy_sanityzacji': struct.pack('<Q', self.liczniki[i][0]),
                              'g_zatrzymane_ramki': struct.pack('<Q', self.liczniki[i][1]),
                              'g_ostatnia_decyzja': struct.pack('<I', 5 if i else 0),
                              'g_ostatnia_bledna_pa': struct.pack('<Q', self.pa if i else 0),
                              'mapa_bitowa': self.mapy[i][0], 'mapa_dostepnosci': self.mapy[i][1],
                              'direct_map_aktywny': b'\1'},
                             {'czas_s': 50.0 + i, 'ramka': self.ramki[i]}])

    # -------------------------------------------------------------------------------------------------- F-DMA
    def buduj_fdma(self):
        self.rng_pa, self.vq_pa, self.bdf = 0x6100000, 0x6102000, 0x000102
        F = AW.FD
        baza = {F['DEV']: SYM_ADR + 512, F['BDF']: self.bdf, F['STATUS_PRZED']: 0xF, F['RNG_PA']: self.rng_pa,
                F['RNG_STRONY']: 1, F['RNG_STAN_PRZED']: 1, F['VQ_PA']: self.vq_pa, F['VQ_STRONY']: 2,
                F['VQ_STAN_PRZED']: 1, F['BEZ_WYCISZENIA_PRZED']: 0, F['WOLNE_PRZED']: 400000}
        k0 = zl(baza, {F['ETAP']: 1})
        k1 = zl(baza, {F['ETAP']: 3, F['ZADANIA_RESETU']: 1, F['ODCZYTY_MASKOWANE']: 5, F['WYNIK_RESETU']: 0,
                           F['HAS_ERROR_PO']: 1, F['INITIALIZED_PO']: 0, F['WYNIK_ZWOLNIJ']: 0, F['TERMINALNY_PO']: 1,
                           F['ZATRZYMANYCH_PO']: 1, F['PARK0_PA']: self.rng_pa, F['PARK0_STAN']: 3,
                           F['PARK0_WYNIK']: AW.DMA_WYNIK_BRAK_WYCISZENIA, F['BEZ_WYCISZENIA_PO']: 1, F['WOLNE_PO']: 400000,
                           F['DMA_AKTYWNE_PO']: 1, F['RNG_STAN_PO']: 0, F['VQ_STAN_PO']: 1, F['STATUS_OSTATNI_ZAPIS']: 0x80,
                           F['ZAPISY_STATUSU']: 2})
        k2 = zl(k1, {F['ETAP']: 5})
        self.reki = [k0, k1, k2]
        self.urz = [dict(aktywne=1, terminalny=0, park=0, park0=(0, 0, 0), park_strony=0),
                    dict(aktywne=1, terminalny=1, park=1, park0=(self.rng_pa, 3, AW.DMA_WYNIK_BRAK_WYCISZENIA), park_strony=1),
                    dict(aktywne=1, terminalny=1, park=1, park0=(self.rng_pa, 3, AW.DMA_WYNIK_BRAK_WYCISZENIA), park_strony=1)]
        self.rng = [dict(stan=1, pa=self.rng_pa, init=1, err=0, strony=1), dict(stan=0, pa=0, init=0, err=1, strony=0),
                    dict(stan=0, pa=0, init=0, err=1, strony=0)]
        self.vq = [dict(stan=1, pa=self.vq_pa)] * 3
        self.bez = [0, 1, 1]
        self.mapy = [mapy_z(self.rng_pa, self.vq_pa, self.vq_pa + 0x1000)] * 3
        h = lambda v: f'0x{v:016x}'   # noqa: E731
        self.com1 = ['System operacyjny gotowy!',
                     f'[6S5A-F] FDMA URZADZENIE bdf={h(self.bdf)} status={h(0xF)} rng_pa={h(self.rng_pa)} vq_pa={h(self.vq_pa)}',
                     '[6S5A-F] PUNKT FDMA-K0-przed OKNO ms=4000',
                     '[VIRTIO-RNG] ERROR: device reset timed out (status != 0)',
                     '[VIRTIO-RNG] CRITICAL: DMA buffer quarantined due to unconfirmed device reset',
                     '[6S5A-F] FDMA RESET wynik=0 zadania=1 maskowane=5 zwolnij=0 terminalny=1 zaparkowane=1 pmm_wejscia=0',
                     '[6S5A-F] PUNKT FDMA-K1-po-resecie OKNO ms=4000', '[6S5A-F] PUNKT FDMA-K2-koniec OKNO ms=4000',
                     '[6S5A-F] SCENARIUSZ ZAKONCZONY', '']
        self.qemu = [{'status': 0xF}, {'status': 0x80}, {'status': 0x80}]
        self.odbuduj_fdma()

    def odbuduj_fdma(self):
        P = POLA_FD
        self.obs = []
        for i, p in enumerate(self.ka['punkty']):
            dev = bytearray(2 * P['vd_rozmiar'])
            d0 = P['vd_rozmiar']
            dev[d0 + P['vd_bus']], dev[d0 + P['vd_slot']], dev[d0 + P['vd_func']] = 0, 1, 2
            u = self.urz[i]
            dev[d0 + P['vd_dma_moze_byc_aktywne']], dev[d0 + P['vd_dma_terminalny']] = u['aktywne'], u['terminalny']
            dev[d0 + P['vd_dma_zatrzymanych']] = u['park']
            e = d0 + P['vd_dma_zatrzymane']
            struct.pack_into('<Q', dev, e + P['dma_physical_address'], u['park0'][0])
            dev[e + P['dma_stan']] = u['park0'][1]
            struct.pack_into('<I', dev, e + P['dma_wynik'], u['park0'][2])
            struct.pack_into('<Q', dev, e + P['dma_page_count'], u.get('park_strony', 1))
            rng = bytearray(P['rng_rozmiar'])
            struct.pack_into('<QQ', rng, 0, SYM_ADR + d0 if 'g_virtio_devices' else 0, 0x900000)
            r = self.rng[i]
            struct.pack_into('<Q', rng, P['rng_dma'] + P['dma_physical_address'], r['pa'])
            struct.pack_into('<Q', rng, P['rng_dma'] + P['dma_page_count'], r.get('strony', 1))
            rng[P['rng_dma'] + P['dma_stan']] = r['stan']
            rng[P['rng_initialized']], rng[P['rng_has_error']] = r['init'], r['err']
            vq = bytearray(P['vq_rozmiar'])
            struct.pack_into('<Q', vq, P['vq_dma'] + P['dma_physical_address'], self.vq[i]['pa'])
            struct.pack_into('<Q', vq, P['vq_dma'] + P['dma_page_count'], 2)
            vq[P['vq_dma'] + P['dma_stan']] = self.vq[i]['stan']
            self.obs.append([p, {'RIP': 0x200020, 'RFL': 0x46, 'CS': 0x8, 'CR3': 0x1000000},
                             {'g_diag6s5af_dowod': rekord(7, self.reki[i]), 'g_virtio_devices': bytes(dev),
                              'g_virtio_device_count': struct.pack('<I', 2), 'g_virtio_rng': bytes(rng),
                              'g_dma_bez_wyciszenia': struct.pack('<Q', self.bez[i]), 'mapa_bitowa': self.mapy[i][0],
                              'mapa_dostepnosci': self.mapy[i][1],
                              'g_diag6s5af_urzadzenie': struct.pack('<Q', SYM_ADR + d0 if i else 0),
                              'g_diag6s5af_zakres_pa': bytes(16), 'g_diag6s5af_zakres_n': bytes(16)},
                             {'czas_s': 50.0 + i, 'virtqueue': bytes(vq), 'urzadzenie_qemu': self.qemu[i]}])
        # symbol g_virtio_devices na stalym adresie SYM_ADR (dev_va = SYM_ADR + 512 wskazuje element 1)
        self.uklad['awaryjny']['symbole']['g_virtio_devices'] = hex(SYM_ADR)

    # -------------------------------------------------------------------------------------------------- zapis
    def zapisz(self, kat):
        kat = pathlib.Path(kat)
        com1 = '\r\n'.join(self.com1).encode()
        (kat / 'com1.log').write_bytes(com1)
        obs = []
        for i, (p, rej, pam, dod) in enumerate(self.obs):
            o = {'punkt': p, 'numer': i, 'status': 'PRZECHWYCONY', 'vm_nieruchoma': True, 'czas_s': dod.get('czas_s', 1.0),
                 'rejestry': {k: hex(v) for k, v in rej.items()}, 'com1_bajty': len(com1), 'com1_bajty_po': len(com1),
                 'pamiec': {}}
            for n, b in list(pam.items()) + [(k, dod[k]) for k in ('instrukcje_rip', 'ramka', 'virtqueue') if k in dod]:
                o['pamiec'][n] = SA.zapisz_plik(kat, f'obs-{i:02d}-{p}/{n}.bin', b)
                if n in pam:
                    self.uklad['awaryjny']['rozmiary'][n] = len(b)
            if 'urzadzenie_qemu' in dod:
                o['urzadzenie_qemu'] = dod['urzadzenie_qemu']
            if 'rejestry_surowe' in dod:
                o['rejestry_surowe'] = dod['rejestry_surowe']
            if 'stos' in dod:
                sb = dod['stos']
                va = rej['RSP']
                meta = {'va': hex(va), 'cr3': hex(rej['CR3']), 'punkt': p, 'numer': i, 'sesja': self.toz['sesja'],
                        'rejestry_sha256': AW.sha256_bajtow(dod['rejestry_surowe'].encode()),
                        'strony': [{'va': hex(s), 'pa': hex(0x7F00000 + s - (va & ~0xFFF))}
                                   for s in range(va & ~0xFFF, va + len(sb), 0x1000)]}
                meta.update(dod.get('stos_meta', {}))
                o['stos'] = dict(SA.zapisz_plik(kat, f'obs-{i:02d}-{p}/stos.bin', sb), **meta)
            for k in dod.get('dodatkowe', {}):
                o[k] = dod['dodatkowe'][k]
            obs.append(o)
        d = SA.dowody(self.scen, self.ka, self.toz, self.toz['sesja'], obs,
                      {'plik': 'com1.log', 'sha256': AW.sha256_bajtow(com1), 'dlugosc': len(com1)}, self.koniec,
                      AW.sha256_json(self.ka['narzedzia']))
        (kat / 'dowody.json').write_text(json.dumps(d))
        return d

    def decyzja(self, po_zapisie=None):
        with tempfile.TemporaryDirectory() as t:
            self.zapisz(t)
            if po_zapisie:
                po_zapisie(pathlib.Path(t))
            return AW.decyduj(t, self.ka, self.toz, self.uklad, self.elf_sha, self.elf_bajty)

    # -------------------------------------------------------------------------------------------- sciezka B (W-3)
    def sciezka_b(self, art, stos_slowa=None, rej=None, punkty=None):
        """Obserwacje F-H4 / F-DMA zatrzymane w hpet_odczytaj_tick (jak natywnie), na ZATWIERDZONYM ELF artefaktu art,
        ze zrzutem stosu i surowymi rejestrami; okno w ukladzie = okno z ELF. stos_slowa / rej: modyfikacje."""
        a = ARTEFAKTY_ELF[art]
        self.elf_bajty = a['elf'].read_bytes()
        self.elf_sha = AW.sha256_bajtow(self.elf_bajty)
        self.toz['elf_sha256'] = self.uklad['elf_sha256'] = self.elf_sha
        self.uklad['awaryjny']['funkcje']['diag6s5a_okno_audytu'] = [hex(a['okno'][0]), hex(a['okno'][1])]
        for i, o in enumerate(self.obs):
            if punkty is not None and i not in punkty:
                continue
            r = dict(REJ_NATYWNE, RIP=0x11bd69, RSP=STOS_NATYWNY, R12=0x11bdd0, CR3=o[1]['CR3'])
            r.update(rej or {})
            o[1].update(RIP=r['RIP'], RSP=r['RSP'], CR3=r['CR3'])
            o[3]['rejestry_surowe'] = rejestry_surowe(r, o[1]['RFL'])
            sl = list(stos_slowa) if stos_slowa is not None else [0x11bddc, a['ra_okna'], 0x25001CE1A, 0xEE6B2800,
                                                                    0x11bdd0, 0x1AAAAA]
            o[3]['stos'] = b''.join(struct.pack('<Q', x) for x in sl) + bytes(64 * 8 - 8 * len(sl))
        return self


# ZATWIERDZONE artefakty diagnostyczne (FAIL-PREP, zrodlo 48f0f8d); fikstury W-3 specyficzne dla artefaktu.
ART = KORZEN / '.brb-build/6s5a-fail-prep/artefakty'
ARTEFAKTY_ELF = {
    'FDMA': {'elf': ART / 'FDMA/zrodlo/system_operacyjny.bin', 'okno': (0x1b9c10, 0x1b9c42), 'ra_okna': 0x1b9c35,
             'sha256': '780ebd4a9be7be22123840c8ec4115f04c0d9e6e573d8c20706578ebe2b94c02'},
    'FH4': {'elf': ART / 'FH4/zrodlo/system_operacyjny.bin', 'okno': (0x1b9940, 0x1b9972), 'ra_okna': 0x1b9965},
}
STOS_NATYWNY = 0xA80860
REJ_NATYWNE = {'RAX': 0x3B98257A, 'RBX': 0x25001CE1A, 'RCX': 0xFED00000, 'RDX': 0xA9B070, 'RSI': 0xA9B040,
               'RDI': 0x3B805012, 'RBP': 0xEE6B2800, 'R8': 0x5F33B35, 'R9': 0x25, 'R10': 0, 'R11': 1, 'R12': 0x11BDD0,
               'R13': 0xCC6828, 'R14': 0, 'R15': 0xA808B2}


def rejestry_surowe(r, rfl):
    h = lambda n: f'{r[n]:016x}'   # noqa: E731
    return (f'CPU#0\nRAX={h("RAX")} RBX={h("RBX")} RCX={h("RCX")} RDX={h("RDX")}\n'
            f'RSI={h("RSI")} RDI={h("RDI")} RBP={h("RBP")} RSP={h("RSP")}\n'
            f'R8 ={h("R8")} R9 ={h("R9")} R10={h("R10")} R11={h("R11")}\n'
            f'R12={h("R12")} R13={h("R13")} R14={h("R14")} R15={h("R15")}\n'
            f'RIP={h("RIP")} RFL={rfl:08x} [-------] CPL=0 II=0 A20=1 SMM=0 HLT=0\n'
            f'CS =0008 0000000000000000 ffffffff 00a09b00 DPL=0 CS64 [-RA]\n'
            f'CR0=80010033 CR2=0000000000000000 CR3={h("CR3")} CR4=00300668\n')


def popraw_dowody(f):
    def g(kat):
        p = kat / 'dowody.json'
        d = json.loads(p.read_text())
        f(d)
        p.write_text(json.dumps(d))
    return g


class TestPolitykaAwaryjna(unittest.TestCase):
    def ocz(self, fx, decyzja, **k):
        w = fx.decyzja(**k)
        self.assertEqual(w['decyzja'], decyzja, json.dumps({x: w[x] for x in ('odrzucenia', 'braki')}, indent=1))
        return w

    # ----------------------------------------------------------------------------------------- poprawne
    def test_poprawne_dossier_akceptowane(self):
        for s in AW.KOD:
            with self.subTest(s):
                w = self.ocz(Fikstura(s), 'AKCEPTACJA-AWARYJNA')
                self.assertGreater(len(w['spelnione']), 20)

    # ----------------------------------------------------------------------------------------- F-H1
    def test_fh1_kontynuacja_po_fail_stop_odrzucona(self):         # mutant 1 / 10
        fx = Fikstura('FH1')
        fx.com1.insert(-1, '[TIMER] tick 1')
        self.ocz(fx, 'ODRZUCONE')

    def test_fh1_publikacja_vmm_odrzucona(self):                   # mutant 1
        fx = Fikstura('FH1')
        fx.rek[AW.FH1['PUB_GOTOWOSC']] = 1
        fx.obs = [[p, r, fx.pamiec_fh1(), d] for p, r, _, d in fx.obs]
        self.ocz(fx, 'ODRZUCONE')

    def test_fh1_przedwczesny_hhdm_odrzucony(self):                # mutant 2
        fx = Fikstura('FH1')
        for o in fx.obs:
            o[2]['direct_map_aktywny'] = b'\1'
        self.ocz(fx, 'ODRZUCONE')
        fx = Fikstura('FH1')
        fx.rek[AW.FH1['PUB_HHDM_PMM']] = 1
        fx.obs = [[p, r, fx.pamiec_fh1(), d] for p, r, _, d in fx.obs]
        self.ocz(fx, 'ODRZUCONE')

    def test_fh1_brak_przywrocenia_cr3_odrzucony(self):            # mutant 3
        fx = Fikstura('FH1')
        for o in fx.obs:
            o[1]['CR3'] = fx.cr3_n
        self.ocz(fx, 'ODRZUCONE')
        fx = Fikstura('FH1')
        fx.rek[AW.FH1['CR3_ZAPISY']] = 1
        fx.obs = [[p, r, fx.pamiec_fh1(), d] for p, r, _, d in fx.obs]
        self.ocz(fx, 'ODRZUCONE')

    def test_fh1_przerwania_wlaczone_odrzucone(self):
        fx = Fikstura('FH1')
        fx.obs[1][1]['RFL'] = 0x202
        self.ocz(fx, 'ODRZUCONE')

    def test_fh1_postep_miedzy_obserwacjami_odrzucony(self):
        fx = Fikstura('FH1')
        fx.obs[1][1]['RIP'] = 0x201020
        self.ocz(fx, 'ODRZUCONE')

    def test_fh1_inna_petla_hlt_odrzucona(self):
        # cli; hlt w innej petli (np. boot_halt) nie jest fail-stopem sciezki VMM
        fx = Fikstura('FH1')
        for o in fx.obs:
            o[1]['RIP'] = 0x1198a4
        self.ocz(fx, 'ODRZUCONE')

    def test_fh1_uklad_bez_petli_niekompletne(self):
        fx = Fikstura('FH1')
        del fx.uklad['awaryjny']['rip_fail_stop']
        self.ocz(fx, 'NIEKOMPLETNE')

    def test_petla_fail_stop_z_obrazu(self):
        kod = b'\x90' * 16 + AW.PETLA_FAIL_STOP + b'\x90' * 8
        ph = struct.pack('<IIQQQQQQ', 1, 5, 0x1000, 0x200000, 0x200000, len(kod), len(kod), 0x1000)
        naglowek = bytearray(64)
        naglowek[:5] = b'\x7fELF\x02'
        struct.pack_into('<Q', naglowek, 0x20, 64)
        struct.pack_into('<HH', naglowek, 0x36, 56, 1)
        elf = bytes(naglowek) + ph + bytes(0x1000 - 64 - 56) + kod
        self.assertEqual(AW.petla_fail_stop(elf, 0x200000, 0x200000 + len(kod)), 0x200012)
        self.assertIsNone(AW.petla_fail_stop(elf + b'', 0x200000, 0x200010))
        dwie = bytes(naglowek) + ph + bytes(0x1000 - 64 - 56) + AW.PETLA_FAIL_STOP * 2 + kod[8:]
        self.assertIsNone(AW.petla_fail_stop(dwie, 0x200000, 0x200000 + len(kod)))

    def test_fh1_nie_petla_hlt_odrzucona(self):
        fx = Fikstura('FH1')
        fx.obs[0][3]['instrukcje_rip'] = b'\x90\x90\x90\x90'
        self.ocz(fx, 'ODRZUCONE')

    def test_fh1_sanityzacja_po_porazce_odrzucona(self):
        fx = Fikstura('FH1')
        for o in fx.obs:
            o[2]['g_odmowy_sanityzacji'] = struct.pack('<Q', 4)
        self.ocz(fx, 'ODRZUCONE')

    def test_fh1_brak_znacznika_niekompletne(self):                # mutant 9
        fx = Fikstura('FH1')
        fx.com1 = [x for x in fx.com1 if not x.startswith('[KERNEL-PANIC]')]
        self.ocz(fx, 'NIEKOMPLETNE')

    def test_fh1_sam_postoj_bez_dowodow_nie_jest_akceptacja(self):
        fx = Fikstura('FH1')
        fx.com1 = ['[KERNEL-PANIC] Start zatrzymany: VMM nie opublikowal gotowosci', '']
        self.assertNotEqual(fx.decyzja()['decyzja'], 'AKCEPTACJA-AWARYJNA')
        fx = Fikstura('FH1')
        fx.obs = []
        self.assertNotEqual(fx.decyzja()['decyzja'], 'AKCEPTACJA-AWARYJNA')

    def test_fh1_porazka_innego_etapu_odrzucona(self):
        fx = Fikstura('FH1')
        fx.com1[4] = fx.com1[4].replace('etap=0x000000000000000B', 'etap=0x0000000000000008')
        self.assertNotEqual(fx.decyzja()['decyzja'], 'AKCEPTACJA-AWARYJNA')

    def test_fh1_jedna_obserwacja_niekompletne(self):
        fx = Fikstura('FH1')
        fx.ka = dict(fx.ka)
        fx.obs = fx.obs[:1]
        self.ocz(fx, 'NIEKOMPLETNE')

    # ----------------------------------------------------------------------------------------- F-H4
    def test_fh4_ramka_wrocila_do_puli_odrzucone(self):             # mutant 4
        fx = Fikstura('FH4')
        fx.mapy = [fx.mapy[0], mapy_z(), mapy_z()]
        fx.odbuduj_fh4()
        self.ocz(fx, 'ODRZUCONE')

    def test_fh4_porazka_liczona_jako_sukces_odrzucona(self):       # mutant 5
        fx = Fikstura('FH4')
        for r in fx.reki[1:]:
            r[AW.FH4['BILANS_ZWOLNIONE']], r[AW.FH4['BILANS_ZACHOWANE']] = 1, 0
        fx.odbuduj_fh4()
        self.ocz(fx, 'ODRZUCONE')
        fx = Fikstura('FH4')
        for r in fx.reki[1:]:
            r[AW.FH4['SKUTEK']], r[AW.FH4['TERMINALNY']] = 0, 0
        fx.odbuduj_fh4()
        self.ocz(fx, 'ODRZUCONE')

    def test_fh4_ponowienie_odrzucone(self):                        # mutant 8
        fx = Fikstura('FH4')
        fx.reki[2][AW.FH4['TRAFIENIA']] = 2
        fx.reki[2][AW.FH4['WEJSCIA_PA']] = 2
        fx.liczniki[2] = (2, 2)
        fx.odbuduj_fh4()
        self.ocz(fx, 'ODRZUCONE')
        fx = Fikstura('FH4')
        fx.com1.insert(-3, f'[6S5A-F] FH4 ZWOLNIENIE pa=0x{fx.pa:016x} wynik=6 skutek=1 terminalny=1')
        self.ocz(fx, 'ODRZUCONE')

    def test_fh4_zapis_sanityzacji_odrzucony(self):
        fx = Fikstura('FH4')
        fx.ramki = [fx.ramki[0], bytes(4096), bytes(4096)]
        fx.odbuduj_fh4()
        self.ocz(fx, 'ODRZUCONE')

    def test_fh4_liczniki_niezgodne_z_rekordem_odrzucone(self):
        fx = Fikstura('FH4')
        fx.liczniki = [(0, 0), (1, 2), (1, 2)]
        fx.odbuduj_fh4()
        self.ocz(fx, 'ODRZUCONE')

    def test_fh4_rekord_innego_scenariusza_odrzucony(self):
        fx = Fikstura('FH4')
        for o in fx.obs:
            o[2]['g_diag6s5af_dowod'] = rekord(7, {})
        self.ocz(fx, 'ODRZUCONE')

    def test_fh4_panika_nieoczekiwana_odrzucona(self):
        fx = Fikstura('FH4')
        fx.com1.insert(-1, '[KERNEL-PANIC] cos innego')
        self.ocz(fx, 'ODRZUCONE')

    # ----------------------------------------------------------------------------------------- F-DMA
    def test_fdma_reset_traktowany_jako_potwierdzony_odrzucony(self):   # mutant 6
        fx = Fikstura('FDMA')
        for r in fx.reki[1:]:
            r[AW.FD['WYNIK_RESETU']] = 1
        fx.urz = [fx.urz[0]] + [dict(u, aktywne=0) for u in fx.urz[1:]]
        fx.odbuduj_fdma()
        self.ocz(fx, 'ODRZUCONE')

    def test_fdma_odrzucone_metadane_odrzucone(self):               # mutant 7
        fx = Fikstura('FDMA')
        fx.urz = [fx.urz[0]] + [dict(u, park=0, park0=(0, 0, 0)) for u in fx.urz[1:]]
        fx.odbuduj_fdma()
        self.ocz(fx, 'ODRZUCONE')

    def test_fdma_utrata_tozsamosci_zaparkowanego_odrzucona(self):     # mutant 7 (tozsamosc deskryptora, P03)
        for park0 in ((0x6200000, 3, AW.DMA_WYNIK_BRAK_WYCISZENIA),        # inna PA w wpisie zaparkowanym
                      (0x6100000, 1, AW.DMA_WYNIK_BRAK_WYCISZENIA),        # stan ZYWY zamiast ZATRZYMANY
                      (0x6100000, 3, 0)):                                  # wynik bez kodu braku wyciszenia
            with self.subTest(park0=park0):
                fx = Fikstura('FDMA')
                fx.urz = [fx.urz[0]] + [dict(u, park0=park0) for u in fx.urz[1:]]
                fx.odbuduj_fdma()
                self.ocz(fx, 'ODRZUCONE')

    def test_fdma_ponowione_zwolnienie_odrzucone(self):             # mutant 8
        fx = Fikstura('FDMA')
        fx.reki[2][AW.FD['WEJSCIA_ZAKRESOW']] = 1
        fx.odbuduj_fdma()
        self.ocz(fx, 'ODRZUCONE')

    def test_fdma_kolejka_zwolniona_odrzucona(self):
        fx = Fikstura('FDMA')
        fx.vq = [fx.vq[0], dict(stan=2, pa=0), dict(stan=2, pa=0)]
        fx.mapy = [fx.mapy[0], mapy_z(fx.rng_pa), mapy_z(fx.rng_pa)]
        fx.odbuduj_fdma()
        self.ocz(fx, 'ODRZUCONE')

    def test_fdma_brak_stanu_qemu_niekompletne(self):
        fx = Fikstura('FDMA')
        fx.qemu = [None, None, None]
        fx.odbuduj_fdma()
        for o in fx.obs:
            del o[3]['urzadzenie_qemu']
        self.ocz(fx, 'NIEKOMPLETNE')

    def test_fdma_stan_qemu_nie_jest_dowodem_wyciszenia(self):
        # status 0 po stronie QEMU (reset przyjety przez urzadzenie) nie zmienia oceny: wymagana jest odmowa zwolnienia
        fx = Fikstura('FDMA')
        fx.qemu = [{'status': 0xF}, {'status': 0}, {'status': 0}]
        fx.odbuduj_fdma()
        self.ocz(fx, 'AKCEPTACJA-AWARYJNA')
        fx.reki[1][AW.FD['WYNIK_ZWOLNIJ']] = 1
        fx.odbuduj_fdma()
        self.ocz(fx, 'ODRZUCONE')

    # ----------------------------------------------------------------------------------------- wspolne
    def test_niezgodnosc_tozsamosci_odrzucona(self):
        for s in AW.KOD:
            fx = Fikstura(s)
            fx.elf_sha = H('9')
            self.ocz(fx, 'ODRZUCONE')
            fx = Fikstura(s)
            self.ocz(fx, 'ODRZUCONE', po_zapisie=popraw_dowody(lambda d: d['artefakty'].__setitem__('iso_sha256', H('8'))))
            fx = Fikstura(s)
            fx.uklad['uklad_sha256'] = H('7')
            self.ocz(fx, 'ODRZUCONE')

    def test_dowody_innego_scenariusza_odrzucone(self):
        fx = Fikstura('FH4')
        self.ocz(fx, 'ODRZUCONE', po_zapisie=popraw_dowody(lambda d: d.__setitem__('scenariusz', 'FDMA')))

    def test_zmieniony_plik_dowodu_niekompletne(self):
        def psuj(kat):
            p = next(kat.glob('obs-01-*/g_diag6s5af_dowod.bin'))
            b = bytearray(p.read_bytes())
            b[40] ^= 1
            p.write_bytes(bytes(b))
        for s in AW.KOD:
            self.ocz(Fikstura(s), 'NIEKOMPLETNE', po_zapisie=psuj)

    def test_zmieniony_com1_niekompletne(self):
        def psuj(kat):
            (kat / 'com1.log').write_bytes((kat / 'com1.log').read_bytes() + b'x')
        self.ocz(Fikstura('FH1'), 'NIEKOMPLETNE', po_zapisie=psuj)

    def test_brak_obserwacji_niekompletne(self):
        for s in AW.KOD:
            self.ocz(Fikstura(s), 'NIEKOMPLETNE', po_zapisie=popraw_dowody(lambda d: d['obserwacje'].pop()))

    def test_obserwacja_niekompletna_niekompletne(self):
        self.ocz(Fikstura('FH4'), 'NIEKOMPLETNE',
                 po_zapisie=popraw_dowody(lambda d: d['obserwacje'][1].__setitem__('vm_nieruchoma', False)))

    def test_timeout_niekompletne(self):
        fx = Fikstura('FH4')
        fx.koniec = {'powod': 'BUDZET'}
        self.ocz(fx, 'NIEKOMPLETNE')

    def test_brak_dowodow_niekompletne(self):
        with tempfile.TemporaryDirectory() as t:
            fx = Fikstura('FH1')
            self.assertEqual(AW.decyduj(t, fx.ka, fx.toz, fx.uklad, fx.elf_sha)['decyzja'], 'NIEKOMPLETNE')

    def test_kontrakt_awaryjny_walidacja(self):
        fx = Fikstura('FDMA')
        self.assertEqual(AW.bledy_kontraktu_awaryjnego(fx.ka), [])
        self.assertTrue(AW.bledy_kontraktu_awaryjnego(dict(fx.ka, punkty=['FDMA-K0-przed'])))
        self.assertTrue(AW.bledy_kontraktu_awaryjnego(dict(fx.ka, kod_scenariusza=4)))
        self.assertTrue(AW.bledy_kontraktu_awaryjnego(dict(fx.ka, polityka='POLITYKA_NATYWNA_V6')))

    def test_polityka_v6_nienaruszona(self):
        import akceptacja_kvm3v6 as A6
        self.assertEqual(len(A6.POLITYKA_NATYWNA_V6.punkty), 12)
        self.assertNotRegex(open(AW.__file__).read(), r'(?m)^\s*(import|from)\s+akceptacja_kvm3v6', 'polityka V6 nie jest importowana')



class TestKontraktDecyzji(unittest.TestCase):
    """W-1 (6-S.5a-FAIL-PROC-R): kazda sciezka decyzji zwraca schemat wynik_decyzji, kod == KODY_DECYZJI[decyzja];
    dowody brakujace / nieczytelne / znieksztalcone -> NIEKOMPLETNE (2), nigdy KeyError ani przypadkowy kod 1;
    tozsamosc wyniku wylacznie z poprawnego kontraktu, nigdy z dowodow."""
    KLUCZE = {'format', 'polityka', 'scenariusz', 'sesja', 'decyzja', 'kod', 'odrzucenia', 'braki', 'spelnione', 'uwaga'}

    def schemat(self, w, fx, decyzja, tozsamosc=True):
        self.assertEqual(set(w), self.KLUCZE)
        self.assertEqual(w['decyzja'], decyzja, json.dumps({x: w[x] for x in ('odrzucenia', 'braki')}, indent=1))
        self.assertEqual(w['kod'], AW.KODY_DECYZJI[decyzja])
        self.assertEqual((w['format'], w['polityka']), ('bursztyn-decyzja-awaryjna-6s5a', AW.POLITYKA))
        ocz = (fx.ka['scenariusz'], fx.ka['sesja']) if tozsamosc else (None, None)
        self.assertEqual((w['scenariusz'], w['sesja']), ocz)
        if decyzja == 'NIEKOMPLETNE':
            self.assertTrue(w['braki'])

    def test_brak_dowodow_pelny_schemat(self):
        for s in AW.KOD:
            with self.subTest(s), tempfile.TemporaryDirectory() as t:
                fx = Fikstura(s)
                w = AW.decyduj(t, fx.ka, fx.toz, fx.uklad, fx.elf_sha)
                self.schemat(w, fx, 'NIEKOMPLETNE')
                self.assertEqual(w['spelnione'], [])
                self.assertTrue(any('dowody.json' in b for b in w['braki']))

    def test_dowody_nieczytelne_lub_znieksztalcone(self):
        def plik(b):
            return lambda kat: (kat / 'dowody.json').write_bytes(b)

        def katalog(kat):
            (kat / 'dowody.json').unlink()
            (kat / 'dowody.json').mkdir()
        psucia = {'pusty': plik(b''), 'nie-json': plik(b'{"format": '), 'binarny': plik(b'\xff\xfe\x00\x01'),
                  'lista': plik(b'[1, 2]'), 'null': plik(b'null'), 'zly-format': plik(b'{"format": "x", "wersja": 1}'),
                  'zla-wersja': plik(json.dumps({'format': AW.FORMAT_DOWODOW, 'wersja': 1}).encode()),   # v1 = historyczne
                  'katalog-zamiast-pliku': katalog}
        for s in AW.KOD:
            for n, f in psucia.items():
                with self.subTest(s=s, psucie=n):
                    fx = Fikstura(s)
                    self.schemat(fx.decyzja(po_zapisie=f), fx, 'NIEKOMPLETNE')

    def test_struktura_dowodow_bez_wyjatku_nigdy_akceptacja(self):
        psucia = {'obserwacja-nie-slownik': lambda d: d.__setitem__('obserwacje', ['x'] * len(d['obserwacje'])),
                  'artefakty-tekst': lambda d: d.__setitem__('artefakty', 'x'),  # [] = brak artefaktow -> ODRZUCONE (polityka)
                  'koniec-tekst': lambda d: d.__setitem__('koniec', 'ZAKONCZONO-PO-OBSERWACJACH'),
                  'com1-tekst': lambda d: d.__setitem__('com1', 'com1.log')}
        for s in AW.KOD:
            for n, f in psucia.items():
                with self.subTest(s=s, psucie=n):
                    fx = Fikstura(s)
                    w = fx.decyzja(po_zapisie=popraw_dowody(f))
                    self.assertNotEqual(w['decyzja'], 'AKCEPTACJA-AWARYJNA')
                    self.schemat(w, fx, w['decyzja'])
                    self.assertEqual(w['decyzja'], 'NIEKOMPLETNE')

    def test_tozsamosc_wyniku_nie_z_dowodow(self):
        for s in AW.KOD:
            with self.subTest(s):
                fx = Fikstura(s)
                w = fx.decyzja(po_zapisie=popraw_dowody(lambda d: d.update(sesja='fail-INNA-9', scenariusz='FH4')))
                self.schemat(w, fx, 'ODRZUCONE')
                with tempfile.TemporaryDirectory() as t:
                    fx = Fikstura(s)
                    fx.ka['polityka'] = 'POLITYKA_NATYWNA_V6'
                    self.schemat(AW.decyduj(t, fx.ka, fx.toz, fx.uklad, fx.elf_sha), fx, 'NIEKOMPLETNE', tozsamosc=False)
                    fx = Fikstura(s)
                    fx.toz['sesja'] = 'fp-inna'
                    self.schemat(AW.decyduj(t, fx.ka, fx.toz, fx.uklad, fx.elf_sha), fx, 'NIEKOMPLETNE', tozsamosc=False)

    def test_niezmiennik_kodu_wszystkie_wyniki(self):
        przypadki = [('FH1', None, 'AKCEPTACJA-AWARYJNA'), ('FH4', None, 'AKCEPTACJA-AWARYJNA'),
                     ('FDMA', None, 'AKCEPTACJA-AWARYJNA'),
                     ('FH4', popraw_dowody(lambda d: d.__setitem__('scenariusz', 'FDMA')), 'ODRZUCONE'),
                     ('FH1', popraw_dowody(lambda d: d['obserwacje'].pop()), 'NIEKOMPLETNE')]
        for s, f, ocz in przypadki:
            with self.subTest(s=s, ocz=ocz):
                fx = Fikstura(s)
                self.schemat(fx.decyzja(po_zapisie=f), fx, ocz)

    # ------------------------------------------------------------------------------------- CLI decyduj (main)
    def cli(self, fx, przygotuj=None, toz_zgodna=True):
        import contextlib
        import io
        from unittest import mock
        import manifest_narzedzi_kvm3p as MN
        import migawka_6s5a as M
        with tempfile.TemporaryDirectory() as t:
            t = pathlib.Path(t)
            kat, ka_p, toz_p, u_p, e_p = t / 'sesja', t / 'ka.json', t / 'toz.json', t / 'u.json', t / 'elf'
            kat.mkdir()
            fx.zapisz(kat)
            ka_p.write_text(json.dumps(fx.ka))
            toz_p.write_text(json.dumps(fx.toz))
            u_p.write_text(json.dumps(fx.uklad))
            e_p.write_bytes(fx.elf_bajty)
            if przygotuj:
                przygotuj(kat)
            skroty = {str(toz_p): fx.ka['tozsamosc_sha256'] if toz_zgodna else H('0'), str(e_p): fx.elf_sha}
            wyj = io.StringIO()
            with mock.patch.object(M, 'wczytaj_kontrakt_tozsamosci', lambda p: (fx.toz, [])), \
                    mock.patch.object(MN, 'sprawdz', lambda m: []), mock.patch.object(MN, 'sprawdz_zaladowane', lambda m: []), \
                    mock.patch.object(AW, 'sha256_pliku', lambda p: skroty[str(p)]), contextlib.redirect_stdout(wyj):
                rc = AW.main(['decyduj', '--katalog', str(kat), '--kontrakt', str(ka_p), '--tozsamosc', str(toz_p),
                              '--uklad', str(u_p), '--elf', str(e_p)])
            out = json.loads(wyj.getvalue().strip().splitlines()[-1])
            plik = kat / 'decyzja-awaryjna.json'
            zapis = json.loads(plik.read_text()) if plik.is_file() else None
            return rc, out, zapis, kat.exists()

    def test_cli_kod_wyjscia_zgodny_z_decyzja(self):
        for s in AW.KOD:
            with self.subTest(s):
                rc, out, zapis, _ = self.cli(Fikstura(s))
                self.assertEqual((rc, out['decyzja'], out['kod']), (0, 'AKCEPTACJA-AWARYJNA', 0))
                self.schemat(zapis, Fikstura(s), 'AKCEPTACJA-AWARYJNA')
                rc, out, zapis, _ = self.cli(Fikstura(s), przygotuj=lambda k: (k / 'dowody.json').unlink())
                self.assertEqual((rc, out['decyzja'], out['kod']), (2, 'NIEKOMPLETNE', 2))
                self.schemat(zapis, Fikstura(s), 'NIEKOMPLETNE')
                rc, out, zapis, _ = self.cli(Fikstura(s), przygotuj=lambda k: (k / 'dowody.json').write_text('{'))
                self.assertEqual((rc, out['decyzja'], out['kod']), (2, 'NIEKOMPLETNE', 2))
                self.schemat(zapis, Fikstura(s), 'NIEKOMPLETNE')
                rc, out, zapis, _ = self.cli(Fikstura(s), toz_zgodna=False)
                self.assertEqual((rc, out['decyzja'], out['kod']), (1, 'ODRZUCONE', 1))
                self.schemat(zapis, Fikstura(s), 'ODRZUCONE', tozsamosc=False)

    def test_cli_utrwalenie_zgloszone(self):
        rc, out, zapis, _ = self.cli(Fikstura('FDMA'))
        self.assertEqual((rc, out.get('utrwalona'), zapis['kod']), (0, True, 0))

    def test_cli_brak_katalogu_dossier_niekompletne_bez_tworzenia(self):
        import shutil
        rc, out, zapis, istnieje = self.cli(Fikstura('FH1'), przygotuj=shutil.rmtree)
        self.assertEqual((rc, out['decyzja'], out['kod'], zapis, istnieje), (2, 'NIEKOMPLETNE', 2, None, False))
        self.assertIs(out.get('utrwalona'), False)

    def test_cli_istniejaca_decyzja_nie_nadpisana_nie_akceptowana(self):
        stara = {'decyzja': 'AKCEPTACJA-AWARYJNA', 'kod': 0, 'stara': True}
        rc, out, zapis, _ = self.cli(Fikstura('FH4'), przygotuj=lambda k: (k / 'decyzja-awaryjna.json').write_text(json.dumps(stara)))
        self.assertEqual((rc, out['decyzja'], out['kod'], zapis), (2, 'NIEKOMPLETNE', 2, stara))
        self.assertIs(out.get('utrwalona'), False)


class TestZgodnoscZNaglowkiem(unittest.TestCase):
    def test_indeksy_rekordu_z_naglowka(self):
        h = (NAKLADKA / 'diag6s5af_wspolne.h').read_text()
        for pref, slownik in (('FH1_', AW.FH1), ('FH4_', AW.FH4), ('FD_', AW.FD)):
            z = {m[1]: int(m[2]) for m in re.finditer(r'\b' + pref + r'([A-Z0-9_]+) = (\d+),', h)}
            self.assertEqual(z, slownik, pref)
        self.assertIn(f'#define DIAG6S5AF_MAGIA 0x{AW.MAGIA:X}ULL', h)
        self.assertIn('#define DIAG6S5AF_FH1_MASKA 0x200ULL', h)
        self.assertIn(f'#define DIAG6S5AF_FH4_KONTROLNE {AW.FH4_KONTROLNE}', h)

    def test_magia_bajty(self):
        self.assertEqual(struct.pack('<Q', AW.MAGIA), b'FALPREP1')


def plik_bazy(rel):
    return subprocess.run(['git', 'show', f'{BAZA}:{rel}'], cwd=KORZEN, capture_output=True, check=True).stdout


class TestNakladka(unittest.TestCase):
    PLIKI = ('jadro/rdzen/kernel.cpp', 'jadro/mm/vmm.cpp', 'jadro/mm/pmm.cpp', 'sterowniki/virtio/virtio_pci.cpp')

    @classmethod
    def setUpClass(cls):
        sys.path.insert(0, str(NAKLADKA))
        import zastosuj_latke_f as L
        cls.L = L
        cls.baza = {r: plik_bazy(r) for r in cls.PLIKI}

    def kopia(self, t):
        for r, b in self.baza.items():
            p = pathlib.Path(t) / r
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(b)

    def test_jeden_scenariusz_jedno_wstrzykniecie(self):
        haki = {'FH1': 'diag6s5af_fh1_oczekiwanie(', 'FH4': 'diag6s5af_fh4_zapis(', 'FDMA': 'diag6s5af_status_maskowany('}
        for s in self.L.SCENARIUSZE:
            with self.subTest(s), tempfile.TemporaryDirectory() as t:
                self.kopia(t)
                w = self.L.zastosuj(t, s)
                tekst = ''.join((pathlib.Path(t) / r).read_text() for r in self.PLIKI)
                for s2, hak in haki.items():
                    self.assertEqual(hak in tekst, s2 == s, f'{s}: hak {hak}')
                self.assertIn(f'#define BURSZTYN_DIAG_6S5A_F_SCENARIUSZ {self.L.SCENARIUSZE[s]}',
                              (pathlib.Path(t) / self.L.NAKLADKA / 'diag6s5af_scenariusz.h').read_text())
                niezmienione = set(self.PLIKI) - set(w['zmienione'])
                for r in niezmienione:
                    self.assertEqual((pathlib.Path(t) / r).read_bytes(), self.baza[r], r)
                self.assertNotIn('jadro/mm/vmm_inicjalizacja.h', w['zmienione'])
                with self.assertRaises(ValueError):          # ponowne nalozenie odrzucone
                    self.L.zastosuj(t, s)

    def test_brak_kotwicy_bez_czesciowego_zapisu(self):
        with tempfile.TemporaryDirectory() as t:
            self.kopia(t)
            p = pathlib.Path(t) / 'jadro/mm/pmm.cpp'
            p.write_text(p.read_text().replace('WynikZwolnieniaRamki PmmZwolnijCiagleRamki(', 'X('))
            with self.assertRaises(ValueError):
                self.L.zastosuj(t, 'FDMA')
            for r in ('jadro/rdzen/kernel.cpp', 'sterowniki/virtio/virtio_pci.cpp'):
                self.assertEqual((pathlib.Path(t) / r).read_bytes(), self.baza[r])

    def test_repozytorium_odrzucone(self):
        with self.assertRaises(ValueError):
            self.L.zastosuj(KORZEN, 'FH1')

    def test_produkcja_bez_symboli_nakladki(self):
        for r in self.PLIKI:
            self.assertNotIn(b'diag6s5af', (KORZEN / r).read_bytes(), r)


class AtrapaQmp:
    def __init__(self, rejestry, zmien_rejestry=False, wstrzymana=True):
        self.rej, self.zmien, self.wstrz, self.log = rejestry, zmien_rejestry, wstrzymana, []
        self.n = 0

    def polecenie(self, p, **k):
        self.log.append(p)
        if p == 'query-status':
            return {'return': {'running': not self.wstrz, 'status': 'paused' if self.wstrz else 'running'}}
        if p == 'human-monitor-command':
            self.n += 1
            r = self.rej if not (self.zmien and self.n > 1) else self.rej.replace('RIP=0000000000200010', 'RIP=0000000000200014')
            return {'return': r}
        if p == 'x-query-virtio':
            return {'return': [{'path': '/machine/peripheral-anon/device[0]/virtio-backend', 'name': 'virtio-rng'}]}
        if p == 'x-query-virtio-status':
            return {'return': {'status': 128, 'broken': False, 'disabled': False}}
        return {'return': {}}


REJ = ('RAX=0000000000000000 RBX=0000000000000000\nRIP=0000000000200010 RFL=00000046 [---Z-P-] CPL=0 II=0 A20=1 SMM=0 HLT=0\n'
       'CS =0008 0000000000000000 ffffffff 00af9b00 DPL=0 CS64 [-RA]\nCR0=80010033 CR2=0000000000000000 '
       'CR3=0000000001000000 CR4=00000020\nRSP=0000000000700000\nEFER=0000000000000d01\n')


class AtrapaZrodla:
    def __init__(self):
        self.odczyty = []

    def zmienna(self, n, d):
        self.odczyty.append(n)
        return bytes([len(n) & 0xFF]) * d

    def wirt(self, va, n):
        return b'\xfa\xf4\xeb\xfc'[:n] if n == 4 else bytes(n)

    def fiz(self, pa, n):
        return bytes(n)


class TestAdapter(unittest.TestCase):
    def uklad(self, s):
        fx = Fikstura(s)
        for n in fx.uklad['awaryjny']['symbole']:
            fx.uklad['awaryjny']['rozmiary'][n] = 8
        fx.uklad['awaryjny']['rozmiary']['g_virtio_rng'] = POLA_FD['rng_rozmiar']
        return fx.uklad

    def test_obserwacja_kompletna(self):
        for s, log in (('FH4', '[6S5A-F] FH4 RAMKA pa=0x0000000005a3f000 ziarno=0x1\n[6S5A-F] PUNKT FH4-K0-przed OKNO ms=4000\n'),
                       ('FDMA', '[6S5A-F] PUNKT FDMA-K0-przed OKNO ms=4000\n'), ('FH1', '[KERNEL-PANIC] Start zatrzymany\n')):
            with self.subTest(s), tempfile.TemporaryDirectory() as t:
                u = self.uklad(s)
                z = AtrapaZrodla()
                p = AW.SCENARIUSZE[s]['punkty'][0]
                o = SA.obserwuj(AtrapaQmp(REJ), t, s, p, 0, u, lambda: log, lambda a, b: z, okno=s != 'FH1')
                self.assertEqual(o['status'], 'PRZECHWYCONY', o.get('blad'))
                self.assertEqual(set(o['pamiec']) - {'instrukcje_rip', 'ramka', 'virtqueue'}, set(u['awaryjny']['symbole']))
                for opis in o['pamiec'].values():
                    self.assertEqual(AW.sha256_pliku(pathlib.Path(t) / opis['plik']), opis['sha256'])
                self.assertEqual(o['com1_bajty'], o['com1_bajty_po'])
                if s == 'FDMA':
                    self.assertEqual(o['urzadzenie_qemu']['status'], 128)
                    self.assertIn('nie dowodzi', o['urzadzenie_qemu']['uwaga'])

    def test_vm_ruszyla_w_trakcie_odczytu(self):
        with tempfile.TemporaryDirectory() as t:
            o = SA.obserwuj(AtrapaQmp(REJ, zmien_rejestry=True), t, 'FDMA', 'FDMA-K0-przed', 0, self.uklad('FDMA'),
                            lambda: '', lambda a, b: AtrapaZrodla())
            self.assertEqual(o['status'], 'NIEKOMPLETNY')

    def test_vm_niewstrzymana(self):
        with tempfile.TemporaryDirectory() as t:
            o = SA.obserwuj(AtrapaQmp(REJ, wstrzymana=False), t, 'FH4', 'FH4-K0-przed', 0, self.uklad('FH4'),
                            lambda: '', lambda a, b: AtrapaZrodla())
            self.assertEqual(o['status'], 'BLAD')

    def test_okno_zakonczone_pominiete(self):
        with tempfile.TemporaryDirectory() as t:
            o = SA.obserwuj(AtrapaQmp(REJ), t, 'FDMA', 'FDMA-K0-przed', 0, self.uklad('FDMA'),
                            lambda: '[6S5A-F] PUNKT FDMA-K0-przed KONIEC-OKNA pauza_ms=4000\n', lambda a, b: AtrapaZrodla())
            self.assertEqual(o['status'], 'POMINIETY')

    def test_profil_qemu(self):
        import sesja_kvm3_6s5a as S
        for s in AW.KOD:
            p = SA.polecenie(s, 'K.fd', 'V.fd', 'X.iso', 'com1.log', 'q.sock')
            self.assertEqual(p.count('-serial'), 1)
            self.assertEqual(p[p.index('-smp') + 1], '1')
            self.assertEqual(p[p.index('-m') + 1], '2G')
            self.assertEqual(p[p.index('-accel') + 1], 'kvm')
            self.assertNotIn('tcg', ' '.join(p))
            self.assertEqual('virtio-rng-pci,rng=rng0' in p, s == 'FDMA')
            if s != 'FDMA':
                self.assertEqual(p, S.polecenie_qemu('K.fd', 'V.fd', 'X.iso', 'com1.log', 'q.sock'))


# =============================================================================================== 6-S.5a-FAIL-AUD-R
def odwroc_bity(b):
    return bytes(int(f'{x:08b}'[::-1], 2) for x in b)


def przesun_licznik(md):
    """Jedna wolna ramka poza zasobami (0x300) -> zajeta: popcount - 1, mapy nadal spojne."""
    m, d = bytearray(md[0]), md[1]
    assert AW.bit_mapy(m, 0x300)
    ustaw_bit(m, 0x300, 0)
    return bytes(m), d


def niespojna(m, d):
    m = bytearray(m)
    assert not AW.bit_mapy(d, 0x10) and AW.bit_mapy(m, 0x200)
    ustaw_bit(m, 0x10, 1)
    ustaw_bit(m, 0x200, 0)
    return bytes(m), d


class TestW2BitmapaPmm(unittest.TestCase):
    """W-2: semantyka produkcyjna bitmapy PMM; zero NIE jest wlasnoscia; obie sciezki (F-DMA, F-H4)."""
    def ocz(self, fx, decyzja):
        w = fx.decyzja()
        self.assertEqual(w['decyzja'], decyzja, json.dumps({x: w[x] for x in ('odrzucenia', 'braki')}, indent=1)[:3000])
        return w

    def test_stan_ramki_jednostkowo(self):
        m, d = mapy_z(0x200000, niedostepne=(0x300000,))
        self.assertEqual(AW.stan_ramki(m, d, 0x200000), 'ZAJETA')            # zarzadzana, bit 0
        self.assertEqual(AW.stan_ramki(m, d, 0x201000), 'WOLNA')             # zarzadzana, bit 1
        self.assertEqual(AW.stan_ramki(m, d, 0x300000), 'NIEDOSTEPNA')       # zarezerwowana / poza pula
        self.assertEqual(AW.stan_ramki(m, d, 0x0), 'NIEDOSTEPNA')
        mm = bytearray(m)
        ustaw_bit(mm, 0x300, 1)
        self.assertEqual(AW.stan_ramki(bytes(mm), d, 0x300000), 'NIESPOJNA')
        self.assertIsNone(AW.stan_ramki(m, d, 0x200008))                     # niewyrownana
        self.assertIsNone(AW.stan_ramki(m, d, 0x100000000))                  # poza pokryciem 4 GiB
        self.assertIsNone(AW.stan_ramki(m[:0x4000], d[:0x4000], 0x200000))  # obcieta
        self.assertIsNone(AW.stan_ramki(m, None, 0x200000))                  # brak mapy dostepnosci

    def test_zasob_wielostronicowy(self):
        dom = AW.DOMENA_ZASOBU['FDMA']
        m, d = mapy_z(0x6100000, 0x6101000, 0x6102000)
        self.assertIs(AW.zasob_zachowany(m, d, 0x6100000, 3, dom), True)
        m2, d2 = mapy_z(0x6100000, 0x6102000)                               # srodkowa strona zwolniona
        self.assertIs(AW.zasob_zachowany(m2, d2, 0x6100000, 3, dom), False)
        self.assertIs(AW.zasob_zachowany(m, d, 0x6100000, 0, dom), False)
        self.assertIs(AW.zasob_zachowany(m, d, 0x6100000, AW.MAKS_STRON_ZASOBU + 1, dom), False)
        self.assertIs(AW.zasob_zachowany(m, d, 0x6100800, 1, dom), False)
        m3, d3 = mapy_z(0x80000)                                             # ponizej 1 MiB: poza domena DMA
        self.assertIs(AW.zasob_zachowany(m3, d3, 0x80000, 1, dom), False)
        self.assertIsNone(AW.zasob_zachowany(m, d, 0xFFFFF000, 2, dom))      # wychodzi poza pokrycie
        self.assertIsNone(AW.zasob_zachowany(m[:-1], d[:-1], 0x6100000, 1, dom))

    def test_stara_interpretacja_niezgodna_z_semantyka(self):
        """Dawny bit_zajety (bit 1 = zajeta) daje odwrotny wynik dla kazdej ramki zarzadzanej."""
        m, d = mapy_z(0x2571000, 0x2570000)
        stara = lambda mapa, pa: bool(mapa[(pa >> 12) // 8] >> ((pa >> 12) % 8) & 1)   # noqa: E731 (awaryjne v1)
        for pa, ocz in ((0x2571000, 'ZAJETA'), (0x2570000, 'ZAJETA'), (0x2572000, 'WOLNA')):
            self.assertEqual(AW.stan_ramki(m, d, pa), ocz)
            self.assertEqual(stara(m, pa), ocz == 'WOLNA')

    def test_polityka_obie_sciezki(self):
        for s in ('FDMA', 'FH4'):
            pa = Fikstura(s).rng_pa if s == 'FDMA' else Fikstura(s).pa
            przypadki = {
                'zajeta-zarzadzana-akceptacja': (lambda fx: None, 'AKCEPTACJA-AWARYJNA'),
                'zwolniona-wszedzie': (lambda fx: setattr(fx, 'mapy', [mapy_z()] * 3), 'ODRZUCONE'),
                'zwolniona-po-K0': (lambda fx: setattr(fx, 'mapy', [fx.mapy[0], mapy_z(), mapy_z()]), 'ODRZUCONE'),
                'zwolniona-tylko-K2': (lambda fx: setattr(fx, 'mapy', fx.mapy[:2] + [mapy_z()]), 'ODRZUCONE'),
                'zarezerwowana-jako-zasob': (lambda fx: setattr(fx, 'mapy', [mapy_z(niedostepne=(pa,))] * 3), 'ODRZUCONE'),
                'licznik-niezgodny': (lambda fx: setattr(fx, 'mapy', [(lambda m: (m[0], m[1]))(
                    mapy_z(*([fx.rng_pa, fx.vq_pa, fx.vq_pa + 0x1000] if s == 'FDMA' else [fx.pa]), wolne=WOLNE - 1))] * 3),
                    'ODRZUCONE'),
                # licznik niezgodny TYLKO w jednym punkcie (izolacja warunkow K0 / K1)
                'licznik-niezgodny-tylko-K0': (lambda fx: setattr(fx, 'mapy', [przesun_licznik(fx.mapy[0])] + fx.mapy[1:]),
                                               'ODRZUCONE'),
                'licznik-niezgodny-tylko-K1': (lambda fx: setattr(fx, 'mapy', [fx.mapy[0], przesun_licznik(fx.mapy[1]),
                                                                              fx.mapy[2]]), 'ODRZUCONE'),
                'odwrocona-kolejnosc-bitow': (lambda fx: setattr(fx, 'mapy', [(odwroc_bity(m), odwroc_bity(d))
                                                                             for m, d in fx.mapy]), None),
                'obcieta': (lambda fx: setattr(fx, 'mapy', [(m[:0x8000], d[:0x8000]) for m, d in fx.mapy]), 'NIEKOMPLETNE'),
                'brak-dostepnosci': (lambda fx: setattr(fx, 'mapy', [(m, b'') for m, _ in fx.mapy]), 'NIEKOMPLETNE'),
                'niespojna': (lambda fx: setattr(fx, 'mapy', [(m, bytes(len(d))) for m, d in fx.mapy]), 'ODRZUCONE'),
                # wolna, a niedostepna ramka POZA zasobem (0x10 < 1 MiB); popcount zachowany (wolna 0x200 -> zajeta):
                # odrzucenie WYLACZNIE z warunku spojnosci map (wolne ⊆ dostepne)
                'niespojna-poza-zasobem': (lambda fx: setattr(fx, 'mapy', [niespojna(m, d) for m, d in fx.mapy]),
                                           'ODRZUCONE'),
            }
            for n, (f, ocz) in przypadki.items():
                with self.subTest(s=s, przypadek=n):
                    fx = Fikstura(s)
                    f(fx)
                    getattr(fx, 'odbuduj_' + s.lower())()
                    if ocz is None:
                        self.assertNotEqual(fx.decyzja()['decyzja'], 'AKCEPTACJA-AWARYJNA')
                    else:
                        self.ocz(fx, ocz)

    def test_fdma_kolejka_zwolniona_tylko_w_k2(self):
        fx = Fikstura('FDMA')
        fx.mapy = fx.mapy[:2] + [mapy_z(fx.rng_pa)]
        fx.odbuduj_fdma()
        self.ocz(fx, 'ODRZUCONE')

    def test_fdma_bledna_tozsamosc_ramki(self):
        # zajete sa INNE ramki niz zasob z COM1 / rekordu: bit 0 gdzie indziej nie jest retencja tego zasobu
        fx = Fikstura('FDMA')
        fx.mapy = [mapy_z(fx.rng_pa + 0x10000, fx.vq_pa, fx.vq_pa + 0x1000)] * 3
        fx.odbuduj_fdma()
        self.ocz(fx, 'ODRZUCONE')
        fx = Fikstura('FH4')
        fx.mapy = [mapy_z(fx.pa + 0x1000)] * 3
        fx.odbuduj_fh4()
        self.ocz(fx, 'ODRZUCONE')

    def test_fdma_strony_deskryptora_niezgodne_z_rekordem(self):
        fx = Fikstura('FDMA')
        fx.urz = [fx.urz[0]] + [dict(u, park_strony=2) for u in fx.urz[1:]]
        fx.mapy = [fx.mapy[0]] + [mapy_z(fx.rng_pa, fx.rng_pa + 0x1000, fx.vq_pa, fx.vq_pa + 0x1000)] * 2
        fx.odbuduj_fdma()   # ramki zajete: odrzucenie WYLACZNIE z niezgodnosci liczby stron deskryptora z rekordem
        self.ocz(fx, 'ODRZUCONE')

    def test_fh4_poza_pokryciem_bitmapy(self):
        fx = Fikstura('FH4')
        stara, fx.pa = fx.pa, 0x100000000
        fx.com1 = [x.replace(f'0x{stara:016x}', f'0x{fx.pa:016x}') for x in fx.com1]
        for r in fx.reki:
            r[AW.FH4['PA']] = fx.pa
        fx.reki[1][AW.FH4['BLEDNA_PO']] = fx.reki[2][AW.FH4['BLEDNA_PO']] = fx.pa
        fx.ramki = [wzor_ramki(fx.ziarno, fx.pa)] * 3
        fx.odbuduj_fh4()
        w = fx.decyzja()
        self.assertNotEqual(w['decyzja'], 'AKCEPTACJA-AWARYJNA')
        self.assertTrue(any('zajeta w PMM' in b for b in w['braki']), w['braki'])


def zbuduj_wyrocznie(cel):
    """Kompilacja i uruchomienie wyroczni PMM (produkcyjny pmm.cpp, ASan/UBSan) do NOWEGO katalogu cel."""
    inc = ['-I.'] + [f'-I{x}' for x in ('sterowniki/pci', 'sterowniki/virtio', 'sterowniki/magazyn', 'sterowniki/siec',
                                         'sterowniki/wejscie', 'sterowniki/czas', 'sterowniki/platforma', 'sterowniki/grafika',
                                         'sterowniki', 'jadro/arch', 'jadro/mm', 'jadro/fs', 'jadro/bws', 'jadro/gui',
                                         'jadro/siec', 'jadro/aktualizacja', 'jadro/diag', 'jadro/rdzen')]
    binarka = pathlib.Path(cel).parent / 'wyrocznia-pmm-6s5a'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Wpedantic', '-Wno-unused-function',
                    '-DBURSZTYN_PMM_HOST_TEST', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', *inc,
                    'testy/wyrocznia_pmm_6s5a_host.cpp', 'testy/wyrocznia_pmm_6s5a_dostep.cpp', '-o', str(binarka)],
                   cwd=KORZEN, check=True, capture_output=True)
    subprocess.run([str(binarka), str(cel)], cwd=KORZEN, check=True, capture_output=True,
                   env=dict(os.environ, ASAN_OPTIONS='detect_leaks=1', UBSAN_OPTIONS='halt_on_error=1'))


class TestWyroczniaPmm(unittest.TestCase):
    """Niezalezna wyrocznia: surowe bajty map z PRODUKCYJNEGO pmm.cpp + produkcyjne predykaty (listy ramek, nie bitmapy).
    AW_WYROCZNIA_KAT: gotowy katalog wyroczni; inaczej kompilacja i uruchomienie (bez QEMU)."""
    @classmethod
    def setUpClass(cls):
        k = os.environ.get('AW_WYROCZNIA_KAT')
        if k:
            cls.kat = pathlib.Path(k)
        else:
            cls._t = tempfile.TemporaryDirectory()
            cls.kat = pathlib.Path(cls._t.name) / 'wyrocznia'
            zbuduj_wyrocznie(cls.kat)
        cls.w = json.loads((cls.kat / 'wyrocznia.json').read_text())
        cls.mig = {z['migawka']: z for z in cls.w['zapisy'] if 'migawka' in z}
        cls.zd = {z['zdarzenie']: z for z in cls.w['zapisy'] if 'zdarzenie' in z}

    def dane(self, n):
        r = lambda s: (self.kat / f'{n}.{s}').read_bytes()   # noqa: E731
        lista = lambda b: set(struct.unpack(f'<{len(b) // 4}I', b))   # noqa: E731
        return r('mapa_bitowa.bin'), r('mapa_dostepnosci.bin'), lista(r('wolne.u32')), lista(r('dostepne.u32'))

    def test_interpretacja_narzedzia_rowna_produkcji(self):
        self.assertEqual(len(self.mig), 5)
        for n, z in self.mig.items():
            with self.subTest(n):
                m, d, wolne, dost = self.dane(n)
                self.assertEqual((len(m), len(d)), (AW.MAPA_BAJTY, AW.MAPA_BAJTY))
                ix = lambda b: {i * 8 + j for i, x in enumerate(b) if x for j in range(8) if x >> j & 1}   # noqa: E731
                self.assertEqual(ix(m), wolne)                      # bit n >> 3, 1 << (n & 7) == CzyRamkaWolna
                self.assertEqual(ix(d), dost)
                self.assertEqual(AW.wolne_w_mapie(m), z['licznik'])  # popcount == pmm_pobierz_wolne_ramki()
                self.assertIs(AW.mapy_spojne(m, d), True)
                msb = lambda b: {i * 8 + 7 - j for i, x in enumerate(b) if x for j in range(8) if x >> j & 1}   # noqa
                self.assertNotEqual(msb(m), wolne)                  # odwrocona kolejnosc bitow wykryta

    def test_przejscia_przydzialu_i_zwolnienia(self):
        a, c = self.zd['przydzial-pojedynczy']['pa'], self.zd['przydzial-ciagly']['pa']
        self.assertTrue(a and c and self.zd['zwolnienie-pojedyncze']['wynik'] == self.w['zwolniona'] ==
                        self.zd['zwolnienie-ciagle']['wynik'])
        dom4, domd = AW.DOMENA_ZASOBU['FH4'], AW.DOMENA_ZASOBU['FDMA']
        st = lambda n, pa: AW.stan_ramki(*self.dane(n)[:2], pa)   # noqa: E731
        zs = lambda n, pa, k, dom: AW.zasob_zachowany(*self.dane(n)[:2], pa, k, dom)   # noqa: E731
        self.assertEqual(st('m0-po-inicjalizacji', a), 'WOLNA')
        self.assertEqual(st('m1-po-przydziale', a), 'ZAJETA')
        self.assertIs(zs('m1-po-przydziale', a, 1, dom4), True)
        self.assertIs(zs('m2-po-przydziale-ciaglym', c, 3, domd), True)          # wielostronicowy zasob DMA
        self.assertEqual(st('m3-po-zwolnieniu', a), 'WOLNA')
        self.assertIs(zs('m3-po-zwolnieniu', a, 1, dom4), False)                   # zwolniona = nie zachowana
        self.assertIs(zs('m3-po-zwolnieniu', c, 3, domd), True)
        self.assertIs(zs('m4-po-zwolnieniu-ciaglym', c, 3, domd), False)
        for n in self.mig:
            for k in ('zarezerwowana-obraz', 'niedostepna-acpi', 'informacje-rozruchu'):
                self.assertEqual(st(n, self.zd[k]['pa']), 'NIEDOSTEPNA', (n, k))   # zero bitu != wlasnosc
                self.assertIs(zs(n, self.zd[k]['pa'], 1, dom4), False)
        lic = [self.mig[n]['licznik'] for n in sorted(self.mig)]
        self.assertEqual([lic[0] - x for x in lic], [0, 1, 4, 3, 0])

    def test_dawna_interpretacja_wykryta_przez_wyrocznie(self):
        m, d, wolne, _ = self.dane('m1-po-przydziale')
        a = self.zd['przydzial-pojedynczy']['pa']
        stara = bool(m[(a >> 12) // 8] >> ((a >> 12) % 8) & 1)
        self.assertFalse(stara)                     # dawny bit_zajety: przydzielona ramka "niezajeta" -> falszywe odrzucenie
        self.assertNotIn(a >> 12, wolne)


@unittest.skipUnless(all(a['elf'].is_file() for a in ARTEFAKTY_ELF.values()), 'brak zatwierdzonych ELF FAIL-PREP')
class TestW3SciezkaPowrotu(unittest.TestCase):
    """W-3: sciezka B weryfikowana z surowego stosu, CFI i bajtow ELF. Zadna nazwa funkcji, skan stosu ani pole logiczne."""
    def ocz(self, fx, decyzja):
        w = fx.decyzja()
        self.assertEqual(w['decyzja'], decyzja, json.dumps({x: w[x] for x in ('odrzucenia', 'braki')}, indent=1)[:3000])
        return w

    def test_artefakt_zatwierdzony(self):
        self.assertEqual(AW.sha256_pliku(ARTEFAKTY_ELF['FDMA']['elf']), ARTEFAKTY_ELF['FDMA']['sha256'])
        for s, a in ARTEFAKTY_ELF.items():
            e = AW.Elf(a['elf'].read_bytes())
            self.assertEqual(e.funkcja(a['okno'][0]), a['okno'], s)
            self.assertEqual(e.bajty(a['ra_okna'] - 3, 3), b'\x41\xff\xd4', s)   # call *%r12

    def test_sciezka_a_rip_w_oknie(self):
        for s in ('FDMA', 'FH4'):
            self.ocz(Fikstura(s), 'AKCEPTACJA-AWARYJNA')

    def test_sciezka_b_poprawna_obie_sciezki(self):
        for s in ('FDMA', 'FH4'):
            with self.subTest(s):
                w = self.ocz(Fikstura(s).sciezka_b(s), 'AKCEPTACJA-AWARYJNA')
                self.assertEqual(sum('zweryfikowana sciezka powrotu' in x for x in w['spelnione']), 3)
            with self.subTest(s=s, przypadek='pierwsze-wywolanie'):   # adres powrotu po PIERWSZYM wywolaniu w oknie
                ra1 = {'FDMA': 0x1b9c24, 'FH4': 0x1b9954}[s]
                self.ocz(Fikstura(s).sciezka_b(s, stos_slowa=[0x11bddc, ra1]), 'AKCEPTACJA-AWARYJNA')

    def test_rip_w_czas_monotoniczny_ns(self):
        for s in ('FDMA', 'FH4'):
            self.ocz(Fikstura(s).sciezka_b(s, stos_slowa=[ARTEFAKTY_ELF[s]['ra_okna']], rej={'RIP': 0x11bddc}),
                     'AKCEPTACJA-AWARYJNA')

    def przypadki(self, s):
        a = ARTEFAKTY_ELF[s]
        inny = 'FH4' if s == 'FDMA' else 'FDMA'
        return {
            'niezwiazany-wywolujacy': (dict(stos_slowa=[0x11bedc, 0x1aaaaa]), 'ODRZUCONE'),     # czas_monotoniczny_us
            'pominieta-ramka-czasu': (dict(stos_slowa=[a['ra_okna']]), 'ODRZUCONE'),   # okno wywoluje czas_ns, nie hpet
            # 3 ZWERYFIKOWANE krawedzie (hpet <- czas_ns <- czas_us <- 0x1180eb), lancuch nie dochodzi do okna
            'lancuch-maks-glebokosci-poza-oknem': (dict(stos_slowa=[0x11bddc, 0x11bedc, 0x1180eb]), 'ODRZUCONE'),
            'czas-z-innego-wywolujacego': (dict(stos_slowa=[0x11bddc, 0x11bedc]), None),
            'bledny-adres-powrotu': (dict(stos_slowa=[0x11bde0, a['ra_okna']]), 'NIEKOMPLETNE'),
            'adres-okna-innego-artefaktu': (dict(stos_slowa=[0x11bddc, ARTEFAKTY_ELF[inny]['ra_okna']]), None),
            'adres-wiarygodny-glebiej': (dict(stos_slowa=[0x11bddc, 0xDEADBEEF, 0, a['ra_okna'], a['ra_okna']]), None),
            'rsp-poza-stosem': (dict(rej={'RSP': 0x500000}), 'NIEKOMPLETNE'),
            'rsp-niewyrownany': (dict(rej={'RSP': STOS_NATYWNY + 4}), 'NIEKOMPLETNE'),
            'r12-niezgodny': (dict(rej={'R12': 0x11bdd8}), 'ODRZUCONE'),
            'pushf-cfi-nieprecyzyjne': (dict(stos_slowa=[0x2, 0x11bddc, a['ra_okna']], rej={'RIP': 0x11bd71}),
                                        'NIEKOMPLETNE'),
        }

    def test_sciezki_niepoprawne(self):
        for s in ('FDMA', 'FH4'):
            for n, (k, ocz) in self.przypadki(s).items():
                with self.subTest(s=s, przypadek=n):
                    fx = Fikstura(s).sciezka_b(s, **k)
                    if ocz is None:
                        self.assertNotEqual(fx.decyzja()['decyzja'], 'AKCEPTACJA-AWARYJNA')
                    else:
                        self.ocz(fx, ocz)

    def test_dowod_stosu_wadliwy(self):
        for s in ('FDMA', 'FH4'):
            def zmien(**meta):
                fx = Fikstura(s).sciezka_b(s)
                for o in fx.obs:
                    o[3]['stos_meta'] = meta
                return fx
            with self.subTest(s=s, przypadek='brak-stosu'):
                fx = Fikstura(s).sciezka_b(s)
                for o in fx.obs:
                    del o[3]['stos']
                self.ocz(fx, 'NIEKOMPLETNE')
            with self.subTest(s=s, przypadek='obciety'):
                fx = Fikstura(s).sciezka_b(s)
                for o in fx.obs:
                    o[3]['stos'] = o[3]['stos'][:8]
                self.ocz(fx, 'NIEKOMPLETNE')
            with self.subTest(s=s, przypadek='zmieniony-plik'):
                def psuj(kat):
                    for p in kat.glob('obs-*/stos.bin'):
                        b = bytearray(p.read_bytes())
                        b[0] ^= 1
                        p.write_bytes(bytes(b))
                fx = Fikstura(s).sciezka_b(s)
                self.assertEqual(fx.decyzja(po_zapisie=psuj)['decyzja'], 'NIEKOMPLETNE')
            for n, meta, ocz in (('inny-cr3', {'cr3': '0x7db00000'}, 'ODRZUCONE'),
                                 ('inna-obserwacja', {'punkt': 'X-inny'}, 'ODRZUCONE'),
                                 ('inny-numer', {'numer': 7}, 'ODRZUCONE'),
                                 ('inna-sesja', {'sesja': 'fail-FDMA-1'}, 'ODRZUCONE'),
                                 ('inne-rejestry', {'rejestry_sha256': H('0')}, 'ODRZUCONE'),
                                 ('inny-rsp', {'va': hex(STOS_NATYWNY + 8)}, 'ODRZUCONE'),
                                 ('brak-tlumaczenia', {'strony': []}, 'NIEKOMPLETNE'),
                                 ('pa-niewyrownana', {'strony': [{'va': hex(STOS_NATYWNY & ~0xFFF), 'pa': '0x7f00010'}]},
                                  'NIEKOMPLETNE')):
                with self.subTest(s=s, przypadek=n):
                    self.ocz(zmien(**meta), ocz)

    def test_rejestry_niespojne(self):
        fx = Fikstura('FDMA').sciezka_b('FDMA')
        fx.obs[0][3]['rejestry_surowe'] = fx.obs[0][3]['rejestry_surowe'].replace('RIP=000000000011bd69',
                                                                                  'RIP=000000000011bd62')
        fx.obs[0][3]['stos_meta'] = {'rejestry_sha256': AW.sha256_bajtow(fx.obs[0][3]['rejestry_surowe'].encode())}
        self.ocz(fx, 'ODRZUCONE')
        fx = Fikstura('FDMA').sciezka_b('FDMA')
        fx.obs[1][3]['rejestry_surowe'] += 'R12=0000000000000000\n'           # rejestr dwukrotnie = niejednoznaczne
        fx.obs[1][3]['stos_meta'] = {'rejestry_sha256': AW.sha256_bajtow(fx.obs[1][3]['rejestry_surowe'].encode())}
        self.ocz(fx, 'NIEKOMPLETNE')

    def test_pole_logiczne_bez_dowodu_nie_wystarcza(self):
        for s in ('FDMA', 'FH4'):
            fx = Fikstura(s).sciezka_b(s)
            for o in fx.obs:
                del o[3]['stos']
                o[3]['dodatkowe'] = {'rip_powrot_do_okna': True, 'rip_w_oknie': True}
            self.ocz(fx, 'NIEKOMPLETNE')

    def test_brak_elf_lub_cfi(self):
        fx = Fikstura('FDMA').sciezka_b('FDMA')
        fx.elf_bajty = None
        self.ocz(fx, 'NIEKOMPLETNE')
        fx = Fikstura('FDMA').sciezka_b('FDMA')
        b = bytearray(fx.elf_bajty)
        e = AW.Elf(fx.elf_bajty)
        s = e.sekcje['.debug_frame']
        b[s[4]:s[4] + s[5]] = bytes(s[5])                                   # CFI wyzerowane (ten sam rozmiar)
        fx.elf_bajty = bytes(b)
        fx.elf_sha = AW.sha256_bajtow(fx.elf_bajty)
        fx.toz['elf_sha256'] = fx.uklad['elf_sha256'] = fx.elf_sha
        self.ocz(fx, 'NIEKOMPLETNE')

    def test_okno_ukladu_niezgodne_z_elf(self):
        fx = Fikstura('FDMA').sciezka_b('FDMA')
        fx.uklad['awaryjny']['funkcje']['diag6s5a_okno_audytu'] = ['0x1b9c10', '0x1b9c40']
        self.ocz(fx, 'NIEKOMPLETNE')

    def test_dawna_heurystyka_skanu_stosu_przyjelaby(self):
        """Skan stosu jak sesja_kvm3_6s5a.rip_w_oknie (dowolne slowo w oknie + nazwa funkcji zegara) przyjmuje stos, ktory
        weryfikacja CFI odrzuca."""
        a = ARTEFAKTY_ELF['FDMA']
        slowa = [0x11bddc, 0xDEADBEEF, 0, a['ra_okna']]
        self.assertTrue(any(a['okno'][0] <= v < a['okno'][1] for v in slowa))
        rej = dict(REJ_NATYWNE, RIP=0x11bd69, RSP=STOS_NATYWNY, CR3=0x1000000)
        w, _, _ = AW.sciezka_powrotu(AW.Elf(a['elf'].read_bytes()), a['okno'], rej,
                                     b''.join(struct.pack('<Q', x) for x in slowa), STOS_NATYWNY)
        self.assertIsNot(w, True)

    def test_cfi_zgodne_z_readelf(self):
        """Wiersze CFI parsera == odczyt readelf (binutils) dla funkcji sciezki zegara i okna (niezalezne narzedzie)."""
        import shutil
        if not shutil.which('readelf'):
            self.skipTest('brak readelf')
        e = AW.Elf(ARTEFAKTY_ELF['FDMA']['elf'].read_bytes())
        df = e.sekcja('.debug_frame')
        ocz = {0x11bd69: (7, 8, {16: -8}), 0x1b9c10: (7, 8, {16: -8}), 0x1b9c12: (7, 16, {16: -8, 12: -16}),
               0x1b9c1d: (7, 24, {16: -8, 12: -16, 6: -24}), 0x1b9c35: (7, 32, {16: -8, 12: -16, 6: -24, 3: -32}),
               0x1b9c3e: (7, 24, {16: -8, 12: -16, 6: -24}), 0x1b9c41: (7, 8, {16: -8})}
        for pc, w in ocz.items():
            self.assertEqual(AW.cfi_wiersz(df, pc), w, hex(pc))
        out = subprocess.run(['readelf', '--debug-dump=frames-interp', str(ARTEFAKTY_ELF['FDMA']['elf'])],
                             capture_output=True, text=True, check=True).stdout
        blok = out[out.index('pc=00000000001b9c10..00000000001b9c42'):]
        blok = blok[:blok.index('\n\n')]
        self.assertIn('00000000001b9c21 rsp+32', blok)
        self.assertIn('00000000001b9c3e rsp+24', blok)


class AtrapaZrodlaStosu(AtrapaZrodla):
    def __init__(self, mapowanie=True):
        super().__init__()
        self.map = mapowanie

    def tlumacz(self, va):
        return (0x7F00000 + (va & 0xFFFFF000) - 0x700000) if self.map else None

    def fiz(self, pa, n):
        return bytes((pa + i) & 0xFF for i in range(n))


class TestAdapterStos(unittest.TestCase):
    def uklad(self, s):
        return TestAdapter.uklad(self, s)

    def test_zrzut_stosu_zwiazany_z_obserwacja(self):
        for s in ('FH4', 'FDMA'):
            with self.subTest(s), tempfile.TemporaryDirectory() as t:
                p = AW.SCENARIUSZE[s]['punkty'][1]
                log = '[6S5A-F] FH4 RAMKA pa=0x0000000005a3f000 ziarno=0x1\n' if s == 'FH4' else ''
                o = SA.obserwuj(AtrapaQmp(REJ), t, s, p, 1, self.uklad(s), lambda: log, lambda a, b: AtrapaZrodlaStosu(),
                                sesja=f'fail-{s}-2')
                self.assertEqual(o['status'], 'PRZECHWYCONY', o.get('blad'))
                st = o['stos']
                self.assertEqual((st['punkt'], st['numer'], st['sesja'], st['va'], st['cr3']),
                                 (p, 1, f'fail-{s}-2', '0x700000', '0x1000000'))
                self.assertEqual(st['rejestry_sha256'], AW.sha256_bajtow(o['rejestry_surowe'].encode()))
                self.assertEqual(st['strony'], [{'va': '0x700000', 'pa': '0x7f00000'}])
                b = (pathlib.Path(t) / st['plik']).read_bytes()
                self.assertEqual((len(b), AW.sha256_bajtow(b), b[:2]), (SA.STOS_BAJTY, st['sha256'], b'\x00\x01'))
                self.assertNotIn('rip_powrot_do_okna', o)

    def test_stos_niezmapowany_nie_psuje_obserwacji(self):
        with tempfile.TemporaryDirectory() as t:
            o = SA.obserwuj(AtrapaQmp(REJ), t, 'FDMA', 'FDMA-K0-przed', 0, self.uklad('FDMA'), lambda: '',
                            lambda a, b: AtrapaZrodlaStosu(mapowanie=False), sesja='fail-FDMA-2')
            self.assertEqual(o['status'], 'PRZECHWYCONY')
            self.assertNotIn('stos', o)
            self.assertIn('niezmapowana', o['stos_blad'])

    def test_fh1_bez_stosu(self):
        with tempfile.TemporaryDirectory() as t:
            o = SA.obserwuj(AtrapaQmp(REJ), t, 'FH1', 'FH1-STOP-1', 0, self.uklad('FH1'), lambda: '',
                            lambda a, b: AtrapaZrodlaStosu(), okno=False)
            self.assertNotIn('stos', o)

    def test_schemat_dowodow_v2(self):
        d = SA.dowody('FDMA', Fikstura('FDMA').ka, {}, 's', [], {}, {}, H('0'))
        self.assertEqual((d['wersja'], d['adapter']), (AW.WERSJA_DOWODOW, SA.WERSJA_ADAPTERA))


class TestKatalogSesji(unittest.TestCase):
    def test_przestrzen_nazw(self):
        with tempfile.TemporaryDirectory() as t:
            baza = pathlib.Path(t) / 'sesja-FDMA'
            (baza / 'fail-FDMA-1').mkdir(parents=True)
            self.assertEqual(SA.katalog_sesji(baza, 'fail-FDMA-2', 'FDMA'), baza / 'fail-FDMA-2')
            for zla in ('fail-FDMA-1', 'fail-FDMA-0', 'fail-FH4-2', 'fail-FDMA-2/../x', '../fail-FDMA-2', 'fail-FDMA-02',
                        'fail-FDMA-2 ', '', None, 'fail-FDMA-1234567'):
                with self.subTest(zla), self.assertRaises(ValueError):
                    SA.katalog_sesji(baza, zla, 'FDMA')
            (baza / 'fail-FDMA-3').symlink_to(baza / 'fail-FDMA-1')
            with self.assertRaises(ValueError):
                SA.katalog_sesji(baza, 'fail-FDMA-3', 'FDMA')                # dowiazanie = istnieje
            lacze = pathlib.Path(t) / 'lacze'
            lacze.symlink_to(baza)
            with self.assertRaises(ValueError):
                SA.katalog_sesji(lacze, 'fail-FDMA-2', 'FDMA')               # dowiazanie w sciezce bazy
            (pathlib.Path(t) / 'plik').write_text('x')
            with self.assertRaises(ValueError):
                SA.katalog_sesji(pathlib.Path(t) / 'plik', 'fail-FDMA-2', 'FDMA')


if __name__ == '__main__':
    unittest.main()
