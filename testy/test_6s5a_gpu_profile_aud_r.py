#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-PROFILE-AUD-R: polityka v5 (pelna wczesna tozsamosc B-1, semantyka czasu B-2), adapter gpu-adapter-3.

Kazdy przypadek: RZECZYWISTY adapter (sesja_gpu_6s5a.petla_obserwacji, zapis dossier) na fiksturze syntetycznej, surowe
odpowiedzi QMP ze schematu QEMU 10.2 (fikstura_gpu_6s5a), modyfikacja WYLACZNIE wczesnego zbioru (przed pierwszym
'stop') albo wskazanej obserwacji, i RZECZYWISTA decyzja (gpu_natywne_6s5a.decyduj). Bez QEMU. Akceptacja syntetyczna
= co najwyzej AKCEPTACJA-TESTOWA.
"""
import hashlib
import json
import pathlib
import re
import shutil
import sys
import tempfile
import unittest

KORZEN = pathlib.Path(__file__).resolve().parents[1]
for p in (KORZEN / 'narzedzia/brb', KORZEN / 'testy'):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))
import awaryjne_6s5a as AW  # noqa: E402
import fikstura_gpu_6s5a as FG  # noqa: E402
import gpu_natywne_6s5a as GN  # noqa: E402
import sesja_gpu_6s5a as SG  # noqa: E402

TMP = pathlib.Path(tempfile.mkdtemp(prefix='gpuaud-'))
SW = None
V4, V5 = GN.PROFIL_V4, GN.POLITYKA_V5
SKROT_V3 = 'b829f597730caaec791e5730af151d961068358c41e6430a82e1e34fc6e20538'
SKROT_V4 = 'b15e4380a497fec3d9cb645250449865f9a8154850bc1db1d12b6036dcffada4'
GPU0 = '/machine/peripheral/gpu0/virtio-backend'
KONTRAKT_KVM_GPU_1 = KORZEN / '.brb-build/6s5a-gpu-native-final/finalizacja/kontrakt-kvm-gpu-1/kontrakt-kvm-gpu-1.json'


def setUpModule():
    global SW
    SW = FG.Swiat(TMP / 'elf')


def tearDownModule():
    shutil.rmtree(TMP, ignore_errors=True)


def wczesne(nazwa, f):
    """mod QmpSesji: f(odp) wylacznie dla polecenia nazwa w WCZESNYM zbiorze (przed pierwszym 'stop')."""
    stan = {'stop': False}

    def m(i, n, arg, odp):
        if n == 'stop':
            stan['stop'] = True
        return f(odp) if (n == nazwa and not stan['stop']) else odp
    return m


def obserwacja(j, nazwa, f):
    """mod QmpSesji: f(odp) dla polecenia nazwa w obserwacji j (po wczesnym zbiorze)."""
    stan = {'stop': 0}

    def m(i, n, arg, odp):
        if n == 'stop':
            stan['stop'] += 1
        return f(odp) if (n == nazwa and stan['stop'] and i == j) else odp
    return m


def pci(slot=3, qdev='gpu0', klasa=GN.KLASA_VGA, dodatkowe=()):
    o = FG.odp_pci(gpu_klasa=klasa, gpu_qdev=qdev, dodatkowe=dodatkowe)
    o['return'][0]['devices'][3]['slot'] = slot
    return o


BLAD = {'error': {'class': 'GenericError', 'desc': 'atrapa bledu QMP'}}


class Baza(unittest.TestCase):
    def setUp(self):
        self.t = pathlib.Path(tempfile.mkdtemp(dir=TMP))

    def kg(self, **zm):
        return FG.kontrakt(SW, profil=V4, wersja=V5, **zm)

    def sesja(self, mod=None, poczatek=None, kg=None, **kw):
        kat, kg, q = FG.sesja(pathlib.Path(tempfile.mkdtemp(dir=self.t)), SW, kg=kg or self.kg(), mod=mod,
                              poczatek=poczatek, **kw)
        self.kat, self.kgs, self.q = kat, kg, q
        self.d = json.loads((kat / 'dowody.json').read_text())
        return FG.decyzja(kat, kg, SW)

    def oczekuj(self, w, dec, wzorzec=None, gdzie=('odrzucenia', 'braki')):
        powody = sum((w[g] for g in gdzie), [])
        self.assertEqual(w['decyzja'], dec, json.dumps(w['odrzucenia'] + w['braki'] + w['blokady'], indent=1,
                                                       ensure_ascii=False)[:4000])
        self.assertFalse(w['natywna'])
        if wzorzec:
            self.assertTrue(any(re.search(wzorzec, x) for x in powody), f'brak powodu {wzorzec!r}: {powody[:10]}')
        return w

    def przepisz_wczesny(self, nazwa, bajty):
        """Podmiana pliku wczesnego zbioru z aktualizacja skrotu w dossier (dowod nieczytelny / niepoprawny, nie brak)."""
        p = self.kat / 'wczesne' / f'qmp-{nazwa}.json'
        p.write_bytes(bajty)
        d = json.loads((self.kat / 'dowody.json').read_text())
        d['koniec']['wczesne_qmp'][nazwa].update(sha256=hashlib.sha256(bajty).hexdigest(), dlugosc=len(bajty))
        (self.kat / 'dowody.json').write_text(json.dumps(d))
        return FG.decyzja(self.kat, self.kgs, SW)


# ================================================================================================ S0-S7
class TestSondy(Baza):
    def test_S0_pelna_tozsamosc(self):
        w = self.oczekuj(self.sesja(), 'AKCEPTACJA-TESTOWA')
        self.assertEqual(w['polityka'], V5)
        self.assertEqual(self.d['adapter'], 'gpu-adapter-3')
        sp = '\n'.join(w['spelnione'])
        self.assertIn('WCZESNE: dokladnie jedno urzadzenie 1af4:1050 / qdev gpu0', sp)
        self.assertIn('urzadzenie sterownika goscia', sp)
        self.assertEqual(sum(1 for x in w['spelnione'] if 'znormalizowana tozsamosc wczesna ==' in x), 7)
        self.assertEqual(sum(1 for x in w['spelnione'] if 'backend virtio-gpu wczesny ==' in x), 7)
        self.assertTrue(all(w['obowiazkowe'][x] is True for x in ('G3', 'G5')))

    def test_S1_bez_driver_ok(self):
        w = self.oczekuj(self.sesja(wczesne('x-query-virtio-status', lambda o: FG.odp_status(0, statusy=[]))),
                         'AKCEPTACJA-TESTOWA')
        self.assertTrue(any('DRIVER_OK nie jest wymagany' in x for x in w['spelnione']))

    def test_S2_wczesny_bdf_inny_niz_sterownik(self):
        w = self.oczekuj(self.sesja(wczesne('query-pci', lambda o: pci(slot=9))), 'ODRZUCONE',
                         r'WCZESNE: tozsamosc wczesna .* == urzadzenie sterownika goscia')
        self.assertTrue(any('znormalizowana tozsamosc wczesna == G0-init' in x for x in w['odrzucenia']))

    def test_S3_backend_innego_urzadzenia(self):
        self.oczekuj(self.sesja(wczesne('x-query-virtio', lambda o: FG.odp_virtio(FG.SCIEZKA_VIRTIO))), 'ODRZUCONE',
                     r"WCZESNE: x-query-virtio: backend virtio-gpu .* \(urzadzenie qdev gpu0, nie inne urzadzenie\)")

    def test_S4_brak_virtio_gpu(self):
        self.oczekuj(self.sesja(wczesne('x-query-virtio', lambda o: {'return': []})), 'NIEKOMPLETNE',
                     r'WCZESNE: x-query-virtio: brak wymaganego backendu virtio-gpu')

    def test_S5_blad_x_query_virtio(self):
        self.oczekuj(self.sesja(wczesne('x-query-virtio', lambda o: BLAD)), 'NIEKOMPLETNE',
                     r'WCZESNE: x-query-virtio: blad QMP')

    def test_S6_blad_query_pci(self):
        self.oczekuj(self.sesja(wczesne('query-pci', lambda o: BLAD)), 'NIEKOMPLETNE', r'WCZESNE: query-pci: blad QMP')

    def test_S7_dodatkowy_vga(self):
        std = FG.urzadzenie_pci(5, 0x1234, 0x1111, 0x0300, 'VGA controller')
        self.oczekuj(self.sesja(wczesne('query-pci', lambda o: pci(dodatkowe=(std,)))), 'ODRZUCONE',
                     r'WCZESNE: QEMU query-pci \(wczesny zbior\): brak dodatkowego kontrolera')


# ================================================================================================ dodatkowe
class TestTozsamoscWczesna(Baza):
    def test_duplikat_backendu_ta_sama_sciezka(self):
        self.oczekuj(self.sesja(wczesne('x-query-virtio', lambda o: {'return': [{'path': GPU0, 'name': 'virtio-gpu'}] * 2})),
                     'ODRZUCONE', r'dokladnie jeden backend virtio-gpu')

    def test_dwa_backendy_virtio_gpu(self):
        o = {'return': [{'path': GPU0, 'name': 'virtio-gpu'}, {'path': FG.SCIEZKA_VIRTIO, 'name': 'virtio-gpu'}]}
        self.oczekuj(self.sesja(wczesne('x-query-virtio', lambda _: o)), 'ODRZUCONE', r'dokladnie jeden backend virtio-gpu')

    def test_drugie_urzadzenie_1af4_1050(self):
        drugi = FG.urzadzenie_pci(7, GN.VENDOR_VIRTIO, GN.DEVICE_GPU, 0x0380, 'Display controller')
        self.oczekuj(self.sesja(wczesne('query-pci', lambda o: pci(dodatkowe=(drugi,)))), 'ODRZUCONE',
                     r'WCZESNE: dokladnie jedno urzadzenie 1af4:1050 / qdev gpu0 \(2\)')

    def test_sprzeczny_qdev(self):
        self.oczekuj(self.sesja(wczesne('query-pci', lambda o: pci(qdev='inny'))), 'ODRZUCONE', r"WCZESNE: .*qdev_id 'inny'")

    def test_qdev_gpu0_na_innym_urzadzeniu(self):
        """gpu0 przypisane innemu urzadzeniu niz 1af4:1050: tozsamosc nie jest dopasowywana po samym wendorze."""
        inne = FG.urzadzenie_pci(6, 0x1b36, 0x0100, 0x0300, 'VGA controller', 'gpu0')
        self.oczekuj(self.sesja(wczesne('query-pci', lambda o: pci(qdev='', dodatkowe=(inne,)))), 'ODRZUCONE',
                     r'WCZESNE: dokladnie jedno urzadzenie 1af4:1050 / qdev gpu0 \(2\)')

    def test_poprawne_pci_sprzeczne_virtio(self):
        w = self.oczekuj(self.sesja(wczesne('x-query-virtio', lambda o: FG.odp_virtio('/machine/peripheral/gpu1/virtio-backend'))),
                         'ODRZUCONE', r'WCZESNE: x-query-virtio: backend virtio-gpu')
        self.assertTrue(any('WCZESNE: dokladnie jedno urzadzenie 1af4:1050' in x for x in w['spelnione']))

    def test_poprawna_wczesna_sprzeczna_pozniejsza(self):
        self.oczekuj(self.sesja(obserwacja(3, 'query-pci', lambda o: pci(slot=9))), 'ODRZUCONE',
                     r'WCZESNE: znormalizowana tozsamosc wczesna == G3-potwierdzenie query-pci')

    def test_pozniejszy_backend_inny(self):
        self.oczekuj(self.sesja(obserwacja(5, 'x-query-virtio', lambda o: FG.odp_virtio(FG.SCIEZKA_VIRTIO))), 'ODRZUCONE',
                     r'WCZESNE: backend virtio-gpu wczesny == G5-reset')

    def test_wczesny_status_broken(self):
        def f(o):
            s = FG.odp_status(0, statusy=[])
            s['return']['broken'] = True
            return s
        self.oczekuj(self.sesja(wczesne('x-query-virtio-status', f)), 'ODRZUCONE', r'device-id 16, nie broken')


class TestStruktura(Baza):
    def test_query_pci_return_nie_lista(self):
        self.oczekuj(self.sesja(wczesne('query-pci', lambda o: {'return': 'x'})), 'ODRZUCONE', r'niezgodna ze schematem PciInfo')

    def test_x_query_virtio_wpis_bez_path(self):
        self.oczekuj(self.sesja(wczesne('x-query-virtio', lambda o: {'return': [{'name': 'virtio-gpu'}]})), 'ODRZUCONE',
                     r'niezgodna ze schematem VirtioInfo')

    def test_plik_nieczytelny(self):
        self.sesja()
        self.oczekuj(self.przepisz_wczesny('query-pci', b'{nie json'), 'NIEKOMPLETNE', r'WCZESNE: query-pci: plik')

    def test_zapis_innego_polecenia(self):
        self.sesja()
        b = json.dumps({'polecenie': 'query-kvm', 'argumenty': {}, 'odpowiedz': pci()}).encode()
        self.oczekuj(self.przepisz_wczesny('query-pci', b), 'ODRZUCONE', r'strukturalnie niepoprawny')

    def test_plik_niezgodny_ze_skrotem(self):
        self.sesja()
        (self.kat / 'wczesne' / 'qmp-x-query-virtio.json').write_bytes(b'{}')
        w = FG.decyzja(self.kat, self.kgs, SW)
        self.assertNotIn(w['decyzja'], ('AKCEPTACJA-TESTOWA', 'AKCEPTACJA-NATYWNA'))

    def test_brak_wczesnego_x_query_virtio(self):
        self.sesja()
        d = json.loads((self.kat / 'dowody.json').read_text())
        del d['koniec']['wczesne_qmp']['x-query-virtio']
        (self.kat / 'dowody.json').write_text(json.dumps(d))
        self.oczekuj(FG.decyzja(self.kat, self.kgs, SW), 'NIEKOMPLETNE', r'wymagany surowy x-query-virtio')

    def test_brak_wczesnego_zbioru(self):
        self.oczekuj(self.sesja(wczesne=False), 'NIEKOMPLETNE', r'wymagany surowy query-pci')


# ================================================================================================ B-2: semantyka czasu
class TestSemantykaCzasu(Baza):
    def teksty(self, w):
        return w['spelnione'] + w['odrzucenia'] + w['braki']

    def test_znacznik_jadra_obecny_nie_uniewaznia(self):
        w = self.oczekuj(self.sesja(poczatek='[BRB] 4C skok: wejscie_jadra64\n[WEJSCIE64] stan CPU i kontrakt poprawne\n'
                                    + FG.POCZATEK), 'AKCEPTACJA-TESTOWA')
        kx = self.d['koniec']['wczesne_qmp_kontekst']
        self.assertTrue(kx['przed']['znacznik_jadra'] and kx['przed']['przekazanie_brb'])
        self.assertTrue(any('znacznik jadra True -> True' in x for x in w['spelnione']))

    def test_brak_znacznika_bez_twierdzenia_o_jadrze(self):
        w = self.oczekuj(self.sesja(poczatek='[BRB] etap 4B\n'), 'NIEKOMPLETNE')   # bez SONDA: brak dowodow sterownika
        kx = self.d['koniec']['wczesne_qmp_kontekst']
        self.assertFalse(kx['przed']['znacznik_jadra'])
        self.assertEqual(kx['opis'], GN.OPIS_WCZESNY)
        for x in self.teksty(w):
            self.assertNotRegex(x, r'(?i)przed jadrem|przed uruchomieniem jadra|jadro nie (rozpoczelo|wystartowalo)')
        self.assertTrue(any('Nie stanowi dowodu' in x for x in w['spelnione']))

    def test_kontekst_kolejnosc_i_czas(self):
        self.oczekuj(self.sesja(), 'AKCEPTACJA-TESTOWA')
        kx = self.d['koniec']['wczesne_qmp_kontekst']
        self.assertEqual(kx['kolejnosc'][0], 'stan COM1 przed')
        self.assertEqual(kx['kolejnosc'][-1], 'oczekiwanie na pierwsze okno obserwacji')
        self.assertLessEqual(kx['przed']['czas_monotoniczny_s'], kx['po']['czas_monotoniczny_s'])
        n = [x[1] for x in self.q.dziennik]
        self.assertLess(n.index('x-query-virtio'), n.index('stop'))

    def test_brak_kontekstu_niekompletne(self):
        self.sesja()
        d = json.loads((self.kat / 'dowody.json').read_text())
        del d['koniec']['wczesne_qmp_kontekst']
        (self.kat / 'dowody.json').write_text(json.dumps(d))
        self.oczekuj(FG.decyzja(self.kat, self.kgs, SW), 'NIEKOMPLETNE', r'diagnostyczny kontekst COM1')

    def test_brak_przed_jadrem_w_v5(self):
        w = self.sesja()
        tekst = json.dumps(GN.polityka(V5), ensure_ascii=False) + json.dumps(w, ensure_ascii=False)
        self.assertNotIn('przed jadrem', tekst)
        self.assertIn(GN.OPIS_WCZESNY, json.dumps(GN.polityka(V5), ensure_ascii=False))

    def test_odmowa_brb_v5(self):
        kg = self.kg()
        kat = SG.katalog_sesji(self.t, kg['sesja'])
        kat.mkdir(parents=True)
        q = FG.QmpSesji([SW.natywna(SW.model().migawki[0])], [], profil=V4)
        q.log[:] = ['[BRB] blad fazy 4B: BRB-E805 GOP / bufor ramki\n[BRB] Jadro nie zostalo uruchomione.\n']
        czytaj = lambda: ''.join(q.log)  # noqa: E731
        zegar = iter(range(10 ** 6)).__next__
        obs, koniec = SG.petla_obserwacji(q, kat, list(kg['punkty']), SW.u, czytaj, kg['sesja'], 'syntetyczny',
                                          lambda: True, 10 ** 6, zegar=lambda: float(zegar()), spij=lambda s: None,
                                          wczesne=True, wersja=SG.wersja_adaptera(kg))
        (kat / 'com1.log').write_bytes(czytaj().encode())
        SG.zapisz_dossier(kat, kg, obs, koniec, 'syntetyczny', None,
                          {'elf_sha256': SW.elf_sha, 'uklad_sha256': SW.u['uklad_sha256'], 'adapter_sha256': '5' * 64})
        w = FG.decyzja(kat, kg, SW)
        self.assertEqual(koniec['powod'], GN.ODMOWA_ROZRUCHU)
        self.assertTrue(koniec['wczesne_qmp_kontekst']['przed']['odmowa_brb'])
        self.assertEqual(w['decyzja'], 'NIEKOMPLETNE')
        self.assertFalse(any('porazk' in x for x in w['odrzucenia']))
        self.assertTrue(any('NIE jest porazka sterownika VirtIO-GPU' in x for x in w['braki']))


# ================================================================================================ zgodnosc / G3 / G5 / natywne
class TestZgodnosc(Baza):
    def test_skroty_v3_v4_niezmienione(self):
        self.assertEqual(AW.sha256_json(GN.polityka()), SKROT_V3)
        self.assertEqual(AW.sha256_json(GN.polityka(GN.POLITYKA_V4)), SKROT_V4)
        self.assertNotIn(AW.sha256_json(GN.polityka(V5)), (SKROT_V3, SKROT_V4))

    def test_historyczny_kontrakt_v3(self):
        if not KONTRAKT_KVM_GPU_1.exists():
            self.skipTest('brak .brb-build')
        kg = json.loads(KONTRAKT_KVM_GPU_1.read_text())
        self.assertEqual(GN.bledy_kontraktu(kg), [])
        self.assertEqual(GN.wersja_polityki(kg), GN.POLITYKA)
        self.assertEqual(SG.wersja_adaptera(kg), 'gpu-adapter-2')

    def test_v4_nadal_v4(self):
        kg = FG.kontrakt(SW, profil=V4)
        self.assertEqual((kg['polityka'], kg['adapter_wersja']), (GN.POLITYKA_V4, 'gpu-adapter-2'))
        w = self.oczekuj(self.sesja(kg=kg), 'AKCEPTACJA-TESTOWA')
        self.assertEqual(w['polityka'], GN.POLITYKA_V4)
        self.assertEqual(self.d['adapter'], 'gpu-adapter-2')
        self.assertNotIn('wczesne_qmp_kontekst', self.d['koniec'])

    def test_v4_zatwierdzony_odrzucony(self):
        b = GN.bledy_kontraktu(FG.kontrakt(SW, profil=V4, status='ZATWIERDZONY', narzedzia_commit='c' * 40))
        self.assertTrue(any('wymaga POLITYKA_GPU_NATYWNA_6S5A_v5' in x for x in b), b)
        self.assertEqual(GN.bledy_kontraktu(FG.kontrakt(SW, profil=V4, wersja=V5, status='ZATWIERDZONY',
                                                        narzedzia_commit='c' * 40)), [])

    def test_kontrakt_v5_jawny(self):
        kg = self.kg()
        self.assertEqual((kg['polityka'], kg['profil_grafiki'], kg['adapter_wersja']), (V5, V4, 'gpu-adapter-3'))
        self.assertEqual(GN.bledy_kontraktu(kg), [])
        for zm in ({'adapter_wersja': 'gpu-adapter-2'}, {'profil_grafiki': GN.PROFIL_V3},
                   {'polityka_sha256': SKROT_V4}):
            k = dict(kg, **zm)
            self.assertTrue(GN.bledy_kontraktu(k), zm)
        with self.assertRaises(ValueError):
            GN.kontrakt_projekt({}, '1' * 64, SW.u, GN.PROFIL_V3, V5)

    def test_adapter_v2_dla_kontraktu_v5_odrzucony(self):
        self.sesja()
        FG.przepisz(self.kat, lambda d: d.update(adapter='gpu-adapter-2'))
        self.oczekuj(FG.decyzja(self.kat, self.kgs, SW), 'ODRZUCONE', r"adapter 'gpu-adapter-2' == 'gpu-adapter-3'")

    def test_obowiazkowe_g3_g5_bez_zmian(self):
        v3, v5 = GN.polityka(), GN.polityka(V5)
        self.assertEqual(v5['obowiazkowe'], v3['obowiazkowe'])
        self.assertEqual(v5['punkty'], GN.PUNKTY)
        for a, b in zip(v3['warunki'][1:], v5['warunki'][1:]):
            self.assertEqual(dict(a, scenariusz=None), dict(b, scenariusz=None), a['id'])

    def test_g3_przedwczesne_zwolnienie_v5(self):
        w = self.oczekuj(self.sesja(mut={'g3_przedwczesne': True}), 'ODRZUCONE', r'przedwczesne zwolnienie')
        self.assertIsNot(w['obowiazkowe']['G3'], True)

    def test_g5_brak_rzeczywistego_statusu_v5(self):
        def m(model):
            for mg in model.migawki[5:]:
                for z in mg['z']:
                    if z['rodzaj'] == GN.ZD['RESET_POTWIERDZONY']:
                        z['e'] = 0
        w = self.oczekuj(self.sesja(modyfikuj_model=m), 'NIEKOMPLETNE', r'rzeczywista wartosc odczytu')
        self.assertIsNot(w['obowiazkowe']['G5'], True)

    def test_dowody_syntetyczne_nie_sa_natywne(self):
        kg = self.kg(status='ZATWIERDZONY', narzedzia_commit='c' * 40)
        self.sesja(kg=kg)
        ns = pathlib.Path(tempfile.mkdtemp(dir=self.t))
        (ns / 'procedura').mkdir()
        w = FG.decyzja(self.kat, kg, SW, tryb='natywny', wykonanie={'przestrzen': str(ns)})
        self.assertNotIn(w['decyzja'], ('AKCEPTACJA-NATYWNA', 'AKCEPTACJA-TESTOWA'))
        self.assertFalse(w['natywna'])
        self.assertTrue(any("dossier natywne (adapter: tryb 'syntetyczny')" in x for x in w['odrzucenia'] + w['braki']))

    def test_projekt_natywny_zablokowany(self):
        self.sesja()
        self.assertEqual(FG.decyzja(self.kat, self.kgs, SW, tryb='natywny')['decyzja'], 'ZABLOKOWANE')

    def test_profil_polecenia_bez_zmian(self):
        import uruchom_ovmf as U
        a = SG.polecenie(U.KOD, pathlib.Path('/b/kvm-gpu-2/OVMF_VARS_4M.prywatna.fd'), pathlib.Path('/b/i.iso'),
                         pathlib.Path('/b/c'), pathlib.Path('/b/s'), GN.profil_kontraktu(self.kg()))
        i = a.index('-vga')
        self.assertEqual(a[i:i + 4], ['-vga', 'none', '-device', 'virtio-vga,disable-legacy=on,id=gpu0'])
        self.assertNotIn('-S', a)
        self.assertEqual(SG.sprawdz_polecenie(a, '/usr/share/OVMF/OVMF_VARS_4M.fd', V4), [])


if __name__ == '__main__':
    unittest.main(verbosity=2)
