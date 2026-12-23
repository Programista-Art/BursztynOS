#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-PROFILE-R: profil virtio-vga (polityka v4, gpu-adapter-2) - testy offline (bez QEMU).

Zakres: dokladny profil polecenia QEMU (jeden kontroler, '-vga none -device virtio-vga,disable-legacy=on,id=gpu0'),
wersjonowana polityka v4 obok niezmienionej v3 (historyczny kontrakt kvm-gpu-1 nie jest reinterpretowany), tozsamosc
urzadzenia wyswietlania (1af4:1050, klasa 0x0300, qdev gpu0, BDF sterownika, sciezka VirtIO tego samego urzadzenia),
wczesne surowe QMP przed jadrem oraz odmowa rozruchu BRB (brak dowodow GPU, nie porazka GPU). Zgodnosc VGA firmware
nie jest dowodem GPU: bufor ramki firmware bez aktywacji sterownika VirtIO-GPU nigdy nie daje akceptacji.
"""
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

TMP = pathlib.Path(tempfile.mkdtemp(prefix='gpuprof-'))
SW = None
V4 = GN.PROFIL_V4
URZ_V4 = 'virtio-vga,disable-legacy=on,id=gpu0'
SKROT_V3 = 'b829f597730caaec791e5730af151d961068358c41e6430a82e1e34fc6e20538'   # polityka v3 (kontrakt kvm-gpu-1)
KONTRAKT_KVM_GPU_1 = KORZEN / '.brb-build/6s5a-gpu-native-final/finalizacja/kontrakt-kvm-gpu-1/kontrakt-kvm-gpu-1.json'
ZMIENNE = '/usr/share/OVMF/OVMF_VARS_4M.fd'
ODMOWA_BRB = ('[BRB] 4B GOP: brak zgodnego trybu\n[BRB] blad fazy 4B: BRB-E805 status=0x8000000000000003\n'
              '[BRB] Jadro nie zostalo uruchomione.\n')


def setUpModule():
    global SW
    SW = FG.Swiat(TMP / 'elf')


def tearDownModule():
    shutil.rmtree(TMP, ignore_errors=True)


def polecenie_v4(profil=V4):
    import uruchom_ovmf as U
    return SG.polecenie(U.KOD, pathlib.Path('/b/kvm-gpu-2/OVMF_VARS_4M.prywatna.fd'), pathlib.Path('/b/gpu1r.iso'),
                        pathlib.Path('/b/kvm-gpu-2/com1.log'), pathlib.Path('/b/kvm-gpu-2/qmp.sock'), profil)


def podmien_urzadzenie(argv, nowe):
    a = list(argv)
    i = a.index(URZ_V4)
    a[i] = nowe
    return a


def dodaj(argv, *arg):
    a = list(argv)
    i = a.index(URZ_V4) + 1
    return a[:i] + list(arg) + a[i:]


# ================================================================================================ polecenie QEMU
class TestPolecenie(unittest.TestCase):
    def test_poprawny_profil_virtio_vga(self):
        a = polecenie_v4()
        self.assertEqual(SG.sprawdz_polecenie(a, ZMIENNE, V4), [])
        i = a.index('-vga')
        self.assertEqual(a[i:i + 4], ['-vga', 'none', '-device', URZ_V4])
        self.assertEqual(a.count('-vga'), 1)
        self.assertEqual(SG.wartosci(a, '-device').count(URZ_V4), 1)
        self.assertEqual([u for u in SG.wartosci(a, '-device') if SG.GRAFIKA_ZAKAZANA.search(u.split(',')[0])],
                         [URZ_V4], 'dokladnie jeden kontroler grafiki')
        for z in ('virgl', 'blob', 'gl=on', 'tcg', '-enable-kvm', 'std'):
            self.assertNotIn(z, ' '.join(a))
        self.assertEqual(a[a.index('-accel') + 1], 'kvm')

    def test_profil_v3_niezmieniony(self):
        a = polecenie_v4(GN.PROFIL_V3)
        i = a.index('-vga')
        self.assertEqual(a[i:i + 4], ['-vga', 'none', '-device', 'virtio-gpu-pci'])
        self.assertEqual(SG.sprawdz_polecenie(a, ZMIENNE), [])
        self.assertNotEqual(SG.sprawdz_polecenie(polecenie_v4(), ZMIENNE), [], 'v3 nie przyjmuje virtio-vga')

    def odrzucone(self, a, wzorzec):
        b = SG.sprawdz_polecenie(a, ZMIENNE, V4)
        self.assertTrue(any(re.search(wzorzec, x) for x in b), b)

    def test_bez_disable_legacy(self):
        self.odrzucone(podmien_urzadzenie(polecenie_v4(), 'virtio-vga,id=gpu0'), r'-device virtio-vga')

    def test_bez_id(self):
        self.odrzucone(podmien_urzadzenie(polecenie_v4(), 'virtio-vga,disable-legacy=on'), r'-device virtio-vga')

    def test_dodatkowe_wlasciwosci(self):
        for w in ('blob=true', 'virgl=on', 'max_outputs=2', 'xres=1920'):
            self.odrzucone(podmien_urzadzenie(polecenie_v4(), f'{URZ_V4},{w}'), r'-device virtio-vga|niedozwol')

    def test_virtio_vga_gl(self):
        self.odrzucone(podmien_urzadzenie(polecenie_v4(), 'virtio-vga-gl,disable-legacy=on,id=gpu0'), r'niedozwol')

    def test_virtio_gpu_pci_w_profilu_v4(self):
        self.odrzucone(podmien_urzadzenie(polecenie_v4(), 'virtio-gpu-pci'), r'niedozwol')

    def test_dodatkowy_std_vga(self):
        self.odrzucone(dodaj(polecenie_v4(), '-device', 'VGA'), r'niedozwolony adapter grafiki')

    def test_dodatkowy_kontroler(self):
        for u in ('qxl-vga', 'secondary-vga', 'bochs-display', 'ramfb', 'virtio-gpu-pci'):
            self.odrzucone(dodaj(polecenie_v4(), '-device', u), r'niedozwolony adapter grafiki')

    def test_drugi_virtio_vga(self):
        self.odrzucone(dodaj(polecenie_v4(), '-device', URZ_V4), r'-device virtio-vga')

    def test_vga_std(self):
        a = polecenie_v4()
        a[a.index('-vga') + 1] = 'std'
        self.odrzucone(a, r'-vga')

    def test_global_vga(self):
        self.odrzucone(dodaj(polecenie_v4(), '-global', 'VGA.vgamem_mb=64'), r'global|VGA')

    def test_nieznany_profil(self):
        self.assertTrue(SG.sprawdz_polecenie(polecenie_v4(), ZMIENNE, 'virtio-vga-gl'))
        with self.assertRaises(ValueError):
            SG.urzadzenie_profilu('std')


# ================================================================================================ polityka / kontrakt
class TestPolityka(unittest.TestCase):
    def test_v3_skrot_niezmieniony(self):
        self.assertEqual(AW.sha256_json(GN.polityka()), SKROT_V3)
        self.assertEqual(GN.polityka()['polityka'], GN.POLITYKA)
        self.assertNotIn('profil_grafiki', GN.polityka())

    def test_historyczny_kontrakt_kvm_gpu_1(self):
        if not KONTRAKT_KVM_GPU_1.exists():
            self.skipTest('brak historycznego kontraktu (srodowisko bez .brb-build)')
        kg = json.loads(KONTRAKT_KVM_GPU_1.read_text())
        self.assertEqual(kg['polityka_sha256'], SKROT_V3)
        self.assertEqual(GN.bledy_kontraktu(kg), [])
        self.assertEqual(GN.profil_kontraktu(kg), GN.PROFIL_V3)

    def test_v4_rozszerza_v3_wylacznie_tozsamoscia(self):
        v3, v4 = GN.polityka(), GN.polityka(GN.POLITYKA_V4)
        self.assertEqual(v4['polityka'], GN.POLITYKA_V4)
        self.assertEqual(v4['rozszerza'], GN.POLITYKA)
        self.assertEqual(v4['punkty'], v3['punkty'])
        self.assertEqual(v4['obowiazkowe'], v3['obowiazkowe'])
        self.assertIn('G3', v4['obowiazkowe'])
        self.assertIn('G5', v4['obowiazkowe'])
        self.assertEqual(v4['cele'], v3['cele'])
        self.assertEqual(v4['kody'], v3['kody'])
        self.assertEqual([w['id'] for w in v4['warunki']], [w['id'] for w in v3['warunki']])
        for a, b in zip(v3['warunki'][1:], v4['warunki'][1:]):
            self.assertEqual(dict(a, scenariusz=None), dict(b, scenariusz=None), a['id'])
        self.assertIn('0x0300', v4['warunki'][0]['dowody'])
        self.assertIn('nigdy nie spelnia', v4['warunki'][0]['odrzucenie'])
        self.assertEqual(v4['profil_grafiki']['urzadzenie'], URZ_V4)
        self.assertNotEqual(AW.sha256_json(v4), SKROT_V3)

    def test_kontrakt_v4(self):
        kg = FG.kontrakt(SW, profil=V4)
        self.assertEqual(GN.bledy_kontraktu(kg), [])
        self.assertEqual((kg['polityka'], kg['profil_grafiki'], kg['adapter_wersja']), (GN.POLITYKA_V4, V4, 'gpu-adapter-2'))
        self.assertEqual(kg['punkty'], GN.PUNKTY)

    def test_kontrakt_profil_niezgodny_z_polityka(self):
        for zm in ({'profil_grafiki': GN.PROFIL_V3}, {'profil_grafiki': None}, {'adapter_wersja': 'gpu-adapter-1'}, {'adapter_wersja': None}):
            kg = FG.kontrakt(SW, profil=V4)
            kg.update(zm)
            self.assertTrue(GN.bledy_kontraktu(kg), zm)
        kg = FG.kontrakt(SW)
        kg['profil_grafiki'] = V4          # v3 nie jest reinterpretowana jako virtio-vga
        self.assertTrue(GN.bledy_kontraktu(kg))
        kg = FG.kontrakt(SW, profil=V4)
        kg['polityka_sha256'] = SKROT_V3
        self.assertTrue(GN.bledy_kontraktu(kg))


# ================================================================================================ sesje syntetyczne v4
class Baza(unittest.TestCase):
    def setUp(self):
        self.t = pathlib.Path(tempfile.mkdtemp(dir=TMP))

    def sesja(self, **kw):
        kg = kw.pop('kg', None) or FG.kontrakt(SW, profil=V4)
        kat, kg, q = FG.sesja(pathlib.Path(tempfile.mkdtemp(dir=self.t)), SW, kg=kg, **kw)
        self.kat, self.kg, self.q = kat, kg, q
        return FG.decyzja(kat, kg, SW)

    def oczekuj(self, w, dec, wzorzec=None):
        powody = w['odrzucenia'] + w['braki'] + w['blokady']
        self.assertEqual(w['decyzja'], dec, json.dumps(powody, indent=1, ensure_ascii=False)[:4000])
        self.assertFalse(w['natywna'])
        if wzorzec:
            self.assertTrue(any(re.search(wzorzec, x) for x in powody), f'brak powodu {wzorzec!r}: {powody[:12]}')
        return w

    def odmowa(self, log=ODMOWA_BRB, wczesne=True):
        kg = FG.kontrakt(SW, profil=V4)
        kat = SG.katalog_sesji(self.t, kg['sesja'])
        kat.mkdir(parents=True)
        q = FG.QmpSesji([SW.natywna(SW.model().migawki[0])], [], profil=V4)
        q.log[:] = [log]
        czytaj = lambda: ''.join(q.log)  # noqa: E731
        zegar = iter(range(10 ** 6)).__next__
        obs, koniec = SG.petla_obserwacji(q, kat, list(kg['punkty']), SW.u, czytaj, kg['sesja'], 'syntetyczny',
                                          lambda: True, 10 ** 6, zegar=lambda: float(zegar()), spij=lambda s: None,
                                          wczesne=wczesne)
        (kat / 'com1.log').write_bytes(czytaj().encode())
        SG.zapisz_dossier(kat, kg, obs, koniec, 'syntetyczny', None,
                          {'elf_sha256': SW.elf_sha, 'uklad_sha256': SW.u['uklad_sha256'], 'adapter_sha256': '5' * 64})
        self.obs, self.koniec, self.kat = obs, koniec, kat
        return FG.decyzja(kat, kg, SW)


def pci(*dodatkowe, klasa=GN.KLASA_VGA, qdev='gpu0', device=GN.DEVICE_GPU, bez_gpu=False):
    return FG.odp_pci(gpu_id=device, gpu_klasa=klasa, dodatkowe=dodatkowe, bez_gpu=bez_gpu, gpu_qdev=qdev)


def mod_pci(odp_f, tylko=None):
    def m(i, nazwa, arg, odp):
        return odp_f() if nazwa == 'query-pci' and (tylko is None or i in tylko) else odp
    return m


class TestPozytywny(Baza):
    def test_pelna_sesja_virtio_vga(self):
        w = self.oczekuj(self.sesja(), 'AKCEPTACJA-TESTOWA')
        self.assertEqual(w['polityka'], GN.POLITYKA_V4)
        self.assertTrue(all(w['obowiazkowe'][x] is True for x in ('G3', 'G5')))
        d = json.loads((self.kat / 'dowody.json').read_text())
        self.assertEqual(d['adapter'], 'gpu-adapter-2')
        self.assertEqual(sorted(d['koniec']['wczesne_qmp']), sorted(SG.POLECENIA_QMP))
        self.assertTrue(any('WCZESNE' in x and '0x0300' in x for x in w['spelnione']))
        # wczesne QMP zebrane PRZED pierwszym 'stop' (przed oknami jadra)
        n = [x[1] for x in self.q.dziennik]
        self.assertLess(n.index('query-pci'), n.index('stop'))

    def test_natywny_tryb_projekt_zablokowany(self):
        self.sesja()
        w = FG.decyzja(self.kat, self.kg, SW, tryb='natywny')
        self.assertEqual(w['decyzja'], 'ZABLOKOWANE')
        self.assertFalse(w['natywna'])


class TestTozsamosc(Baza):
    def test_poprawna_tozsamosc_vga(self):
        w = self.oczekuj(self.sesja(), 'AKCEPTACJA-TESTOWA')
        self.assertTrue(any('klasa PCI 0x0300' in x for x in w['spelnione']))
        self.assertTrue(any("qdev_id 'gpu0'" in x for x in w['spelnione']))

    def test_dodatkowy_std_vga(self):
        std = FG.urzadzenie_pci(5, 0x1234, 0x1111, 0x0300, 'VGA controller')
        self.oczekuj(self.sesja(mod=mod_pci(lambda: pci(std))), 'ODRZUCONE', r'brak dodatkowego kontrolera wyswietlania')

    def test_dodatkowy_kontroler_qxl(self):
        qxl = FG.urzadzenie_pci(6, 0x1b36, 0x0100, 0x0300, 'VGA controller')
        self.oczekuj(self.sesja(mod=mod_pci(lambda: pci(qxl), tylko={5})), 'ODRZUCONE', r'G5-reset: QEMU query-pci: brak')

    def test_drugie_virtio_gpu(self):
        drugi = FG.urzadzenie_pci(7, GN.VENDOR_VIRTIO, GN.DEVICE_GPU, 0x0380, 'Display controller')
        self.oczekuj(self.sesja(mod=mod_pci(lambda: pci(drugi))), 'ODRZUCONE', r'dokladnie jedno urzadzenie 1af4:1050')

    def test_zly_vendor_device(self):
        self.oczekuj(self.sesja(mod=mod_pci(lambda: pci(device=0x1041))), 'ODRZUCONE', r'1af4:1050')

    def test_std_vga_zamiast_virtio(self):
        std = FG.urzadzenie_pci(3, 0x1234, 0x1111, 0x0300, 'VGA controller', 'gpu0')
        self.oczekuj(self.sesja(mod=mod_pci(lambda: pci(std, bez_gpu=True))), 'ODRZUCONE', r'brak dodatkowego|1af4:1050')

    def test_zla_klasa_0380(self):
        self.oczekuj(self.sesja(mod=mod_pci(lambda: pci(klasa=0x0380))), 'ODRZUCONE', r'klasa PCI 0x0380 == 0x0300')

    def test_zla_klasa_wczesna(self):
        self.oczekuj(self.sesja(mod=mod_pci(lambda: pci(klasa=0x0380), tylko={0})), 'ODRZUCONE',
                     r'WCZESNE: QEMU query-pci przed jadrem: klasa')

    def test_niezgodny_qdev(self):
        self.oczekuj(self.sesja(mod=mod_pci(lambda: pci(qdev='inny'))), 'ODRZUCONE', r'qdev_id')

    def test_inny_bdf_niz_sterownik(self):
        def p():
            o = pci()
            o['return'][0]['devices'][3]['slot'] = 9
            return o
        self.oczekuj(self.sesja(mod=mod_pci(p, tylko=set(range(1, 7)))), 'ODRZUCONE', r'BDF == urzadzenie sterownika')

    def test_niezgodna_sciezka_virtio(self):
        def m(i, nazwa, arg, odp):
            return FG.odp_virtio(FG.SCIEZKA_VIRTIO) if nazwa == 'x-query-virtio' and i == 2 else odp
        w = self.sesja(mod=m)
        self.assertNotIn(w['decyzja'], ('AKCEPTACJA-TESTOWA', 'AKCEPTACJA-NATYWNA'))
        self.assertTrue(any('qdev gpu0' in x for x in w['odrzucenia'] + w['braki']), w['odrzucenia'][:6])

    def test_brak_dowodu_virtio(self):
        def m(i, nazwa, arg, odp):
            return {'return': []} if nazwa == 'x-query-virtio' and i == 3 else odp
        w = self.sesja(mod=m)
        self.assertNotIn(w['decyzja'], ('AKCEPTACJA-TESTOWA', 'AKCEPTACJA-NATYWNA'))
        self.assertTrue(any('x-query-virtio' in x for x in w['odrzucenia'] + w['braki']))

    def test_brak_wczesnego_qmp(self):
        w = self.oczekuj(self.sesja(wczesne=False), 'NIEKOMPLETNE', r'wczesne surowe QMP')
        self.assertIsNone(json.loads((self.kat / 'dowody.json').read_text())['koniec'].get('wczesne_qmp'))
        self.assertNotIn(w['decyzja'], ('AKCEPTACJA-TESTOWA',))

    def test_adapter_v1_dla_kontraktu_v4(self):
        kat, kg, _ = FG.sesja(self.t, SW, kg=FG.kontrakt(SW, profil=V4))
        FG.przepisz(kat, lambda d: d.update(adapter='gpu-adapter-1'))
        self.oczekuj(FG.decyzja(kat, kg, SW), 'ODRZUCONE', r"adapter 'gpu-adapter-1'")


class TestFirmwareBezSterownika(Baza):
    def test_bufor_ramki_firmware_bez_aktywacji_sterownika(self):
        """Urzadzenie virtio-vga poprawne w PCI (firmware FB dziala), ale gosc nie aktywowal VirtIO-GPU: brak znacznika
        gotowosci / SONDA i status VirtIO bez DRIVER_OK -> nigdy akceptacja."""
        def m(i, nazwa, arg, odp):
            return FG.odp_status(i, statusy=[]) if nazwa == 'x-query-virtio-status' else odp
        w = self.sesja(mod=m, poczatek='[6S5A-G] SCENARIUSZ START GPU1\n')
        self.assertNotIn(w['decyzja'], ('AKCEPTACJA-TESTOWA', 'AKCEPTACJA-NATYWNA'))
        self.assertTrue(any('DRIVER_OK' in x or 'SONDA' in x for x in w['odrzucenia'] + w['braki']))

    def test_tozsamosc_vga_nie_zastepuje_dowodow(self):
        """Tylko poprawna tozsamosc PCI (wczesne QMP) przy odmowie rozruchu: brak akceptacji, brak 'spelnione' G0..G5."""
        w = self.odmowa()
        self.assertFalse(any(re.match(r'G[0-5]', x) for x in w['spelnione']), w['spelnione'][:5])

class TestOdmowaRozruchu(Baza):
    def test_odmowa_brb_rozpoznana(self):
        w = self.odmowa()
        self.assertEqual(self.obs, [])
        self.assertEqual(self.koniec['powod'], GN.ODMOWA_ROZRUCHU)
        self.assertEqual(self.koniec['brb'], ['BRB-E805'])
        self.assertEqual(w['decyzja'], 'NIEKOMPLETNE', w['odrzucenia'][:5])
        self.assertTrue(any('NIE jest porazka sterownika VirtIO-GPU' in x for x in w['braki']))
        self.assertFalse(any('GPU' in x and 'porazk' in x for x in w['odrzucenia']))

    def test_timeout_to_nie_odmowa(self):
        """Brak okien bez komunikatu BRB = ogolny przekroczony budzet (nie odmowa rozruchu)."""
        kg = FG.kontrakt(SW, profil=V4)
        q = FG.QmpSesji([SW.natywna(SW.model().migawki[0])], [], profil=V4)
        q.log[:] = ['[BRB] 4B GOP: tryb 10 1280x720\n']
        t = iter(range(100)).__next__
        obs, koniec = SG.petla_obserwacji(q, self.t, list(kg['punkty']), SW.u, lambda: ''.join(q.log), kg['sesja'],
                                          'syntetyczny', lambda: True, 50, zegar=lambda: float(t()), spij=lambda s: None,
                                          wczesne=True)
        self.assertEqual(koniec['powod'], 'BUDZET-LUB-NIEKOMPLETNE')

    def test_odmowa_bez_kodu(self):
        self.odmowa('[BRB] Jadro nie zostalo uruchomione.\n')
        self.assertEqual((self.koniec['powod'], self.koniec['brb']), (GN.ODMOWA_ROZRUCHU, []))

    def test_odmowa_z_wczesna_tozsamoscia(self):
        self.odmowa()
        self.assertEqual(sorted(self.koniec['wczesne_qmp']), sorted(SG.POLECENIA_QMP))

    def test_kod_wyjscia_odmowy(self):
        self.assertNotIn(SG.KOD_ODMOWA_ROZRUCHU, (0, SG.S.KOD_NIEKOMPLETNA, SG.S.KOD_NA_SUCHO, SG.S.KOD_ODMOWY))

    def test_v3_bez_wczesnego_qmp(self):
        """Profil v3 (historyczny): adapter nie zbiera wczesnego QMP (zachowanie gpu-adapter-1 dla v3)."""
        kat, kg, q = FG.sesja(self.t, SW)
        self.assertNotIn('wczesne_qmp', json.loads((kat / 'dowody.json').read_text())['koniec'])


if __name__ == '__main__':
    unittest.main(verbosity=2)
