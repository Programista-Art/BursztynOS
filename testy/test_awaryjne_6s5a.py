#!/usr/bin/env python3
"""6-S.5a-FAIL-PREP: deterministyczne fikstury polityki akceptacji sciezek awaryjnych, adaptera obserwacji i nakladki.

Bez QEMU. Fikstury = syntetyczne dossier sesji (dowody.json + pliki ze skrotami), spojne z ukladem syntetycznym.
Kazdy przypadek wadliwy zmienia JEDNA ceche dowodu i oczekuje okreslonej decyzji (nigdy AKCEPTACJA).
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


def mapa_z(*pa_lista, rozmiar=0x4000):
    m = bytearray(rozmiar)
    for pa in pa_lista:
        n = pa >> 12
        m[n // 8] |= 1 << (n % 8)
    return bytes(m)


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
        self.elf_sha = H('b')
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
        self.mapy = [mapa_z(self.pa)] * 3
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
                              'mapa_bitowa': self.mapy[i], 'direct_map_aktywny': b'\1'},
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
        self.urz = [dict(aktywne=1, terminalny=0, park=0, park0=(0, 0, 0)),
                    dict(aktywne=1, terminalny=1, park=1, park0=(self.rng_pa, 3, AW.DMA_WYNIK_BRAK_WYCISZENIA)),
                    dict(aktywne=1, terminalny=1, park=1, park0=(self.rng_pa, 3, AW.DMA_WYNIK_BRAK_WYCISZENIA))]
        self.rng = [dict(stan=1, pa=self.rng_pa, init=1, err=0), dict(stan=0, pa=0, init=0, err=1), dict(stan=0, pa=0, init=0, err=1)]
        self.vq = [dict(stan=1, pa=self.vq_pa)] * 3
        self.bez = [0, 1, 1]
        self.mapy = [mapa_z(self.rng_pa, self.vq_pa, self.vq_pa + 0x1000, rozmiar=0x8000)] * 3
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
            rng = bytearray(P['rng_rozmiar'])
            struct.pack_into('<QQ', rng, 0, SYM_ADR + d0 if 'g_virtio_devices' else 0, 0x900000)
            r = self.rng[i]
            struct.pack_into('<Q', rng, P['rng_dma'] + P['dma_physical_address'], r['pa'])
            rng[P['rng_dma'] + P['dma_stan']] = r['stan']
            rng[P['rng_initialized']], rng[P['rng_has_error']] = r['init'], r['err']
            vq = bytearray(P['vq_rozmiar'])
            struct.pack_into('<Q', vq, P['vq_dma'] + P['dma_physical_address'], self.vq[i]['pa'])
            struct.pack_into('<Q', vq, P['vq_dma'] + P['dma_page_count'], 2)
            vq[P['vq_dma'] + P['dma_stan']] = self.vq[i]['stan']
            self.obs.append([p, {'RIP': 0x200020, 'RFL': 0x46, 'CS': 0x8, 'CR3': 0x1000000},
                             {'g_diag6s5af_dowod': rekord(7, self.reki[i]), 'g_virtio_devices': bytes(dev),
                              'g_virtio_device_count': struct.pack('<I', 2), 'g_virtio_rng': bytes(rng),
                              'g_dma_bez_wyciszenia': struct.pack('<Q', self.bez[i]), 'mapa_bitowa': self.mapy[i],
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
            return AW.decyduj(t, self.ka, self.toz, self.uklad, self.elf_sha)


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
        fx.mapy = [fx.mapy[0], mapa_z(), mapa_z()]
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
        fx.mapy = [fx.mapy[0], mapa_z(fx.rng_pa, rozmiar=0x8000), mapa_z(fx.rng_pa, rozmiar=0x8000)]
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
                  'zla-wersja': plik(json.dumps({'format': AW.FORMAT_DOWODOW, 'wersja': 2}).encode()),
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
            e_p.write_bytes(b'ELF')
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


if __name__ == '__main__':
    unittest.main()
