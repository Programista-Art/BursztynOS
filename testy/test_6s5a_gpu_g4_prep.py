#!/usr/bin/env python3
"""Syntetyczne surowe rekordy G4, nigdy akceptacja natywna."""
import json
import tempfile
import subprocess
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'narzedzia/brb'))
import gpu_g4_6s5a as F
import gpu_natywne_6s5a as G
import test_6s5a_gpu_native_prep as P
import fikstura_gpu_6s5a as Q


def model():
    m = P.Model()
    m.init()
    m.p[G.G['DRV']] = P.GPU_VA
    m.p[G.G['DEV']] = P.DEV
    m.p[G.G['BDF']] = 3 << 8
    m.kom('TRANSFER', 1)
    m.kom('SET_SCANOUT', 1, d=1280 << 32 | 720)
    m.kom('FLUSH', 1)
    m.d.update(scanout_set=1, initial_scanout_pending=0)
    m.p[F.PREZENTACJA_GOTOWA] = 1
    m.punkt(0)
    m.kom('CREATE_2D', 2)
    vb, zb = m.alokuj(768)
    m.backing('ATTACH', 2)
    m.p[F.WSTRZYKNIECIA] = 1
    m.p[F.NOWY_VA], m.p[F.NOWE_STRONY], m.p[F.NOWE_ID] = vb, 768, 2
    m.p[F.SZEROKOSC_ORIG:F.WYSOKOSC_DMA + 1] = [1024, 1025, 2, 0, 0, 768]
    odp = 0x1205  # ERR_INVALID_PARAMETER w modelu testowym
    m.zd('KOMENDA', G.C['SET_SCANOUT'], 2, 0, odp, 1024 << 32 | 768, 2,
         **m.zakonczenie('SET_SCANOUT', 2, 0, odp, 0))
    m.punkt(1)
    m.backing('DETACH', 2)
    m.kom('UNREF', 2)
    m.zwolnij(2, vb, zb, 768)
    m.p[F.WYNIK_SETUP] = 2
    m.punkt(2)
    return m


def obserwacje():
    m = model()
    cls, qdev, path = Q.profil_qmp(G.PROFIL_V4)
    o = []
    for i, mg in enumerate(m.migawki):
        q = Q.surowe_qmp(i)
        q['query-pci']['odpowiedz'] = Q.odp_pci(gpu_klasa=cls, gpu_qdev=qdev)
        q['x-query-virtio']['odpowiedz'] = Q.odp_virtio(path)
        q['x-query-virtio-status']['argumenty']['path'] = path
        o.append(dict(punkt=F.PUNKTY[i], rek=G.rekord(P.bajty_rekordu(mg, scen=F.SCENARIUSZ)),
                      drv=G.sterownik(P.bajty_sterownika(mg['d'], mg['rek']), P.POLA),
                      dev=G.urzadzenie(P.bajty_urzadzen(), P.POLA, P.DEV, P.VD_BAZA), drv_va=P.GPU_VA,
                      mapa=mg['mapa'], dost=mg['dost'], odmowy=mg['odmowy'], zatrzymane_ramki=0, qmp=q))
    return o


def zmien_zdarzenie(o, cmd, fun):
    for rek in (x['rek'] for x in o[1:]):
        for z in rek['zdarzenia']:
            if z['polecenie'] == G.C[cmd] and z['a'] == 2 and z['rodzaj'] in (G.ZD['KOMENDA'], G.ZD['BACKING']):
                fun(z)


class TestG4(unittest.TestCase):
    def sprawdz(self, o, oczek):
        w = F.predykat(o)
        self.assertEqual(w['decyzja'], oczek, w['braki'] + w['odrzucenia'])
        self.assertFalse(w['natywna'])

    def test_pozytywny_predykat(self):
        self.sprawdz(obserwacje(), 'PREDYKAT-SPELNIONY')

    def test_brak_mapy(self):
        o = obserwacje(); o[1]['dost'] = None
        self.sprawdz(o, 'NIEKOMPLETNE')

    def test_zajeta_ramka_B_po(self):
        o = obserwacje()
        pa = o[1]['rek']['zakresy'][-1][0] >> 12
        m = bytearray(o[2]['mapa']); m[pa >> 3] &= ~(1 << (pa & 7)); o[2]['mapa'] = bytes(m)
        self.sprawdz(o, 'ODRZUCONE')

    def test_odmowa_ok(self):
        o = obserwacje()
        zmien_zdarzenie(o, 'SET_SCANOUT', lambda z: z.update(i=G.RESP_OK_NODATA << 32, c=G.RESP_OK_NODATA, b=1, e=1))
        self.sprawdz(o, 'ODRZUCONE')

    def test_odmowa_bez_danych(self):
        o = obserwacje()
        zmien_zdarzenie(o, 'SET_SCANOUT', lambda z: z.update(f=0, g=0, h=0, i=0, j=0))
        for x in o[1:]: x['rek']['p'][G.G['ZAKONCZEN']] -= 1
        self.sprawdz(o, 'NIEKOMPLETNE')

    def test_obcieta_odpowiedz(self):
        o = obserwacje()
        zmien_zdarzenie(o, 'SET_SCANOUT', lambda z: z.update(f=(24 << 32) | 3))
        self.sprawdz(o, 'ODRZUCONE')

    def test_detach_bez_fence(self):
        o = obserwacje()
        zmien_zdarzenie(o, 'DETACH', lambda z: z.update(i=z['i'] & ~1, c=z['c'] & ~1))
        self.sprawdz(o, 'ODRZUCONE')

    def test_obcy_scanout(self):
        o = obserwacje(); o[2]['drv']['resource_id'] = 2
        self.sprawdz(o, 'ODRZUCONE')

    def test_dwa_wstrzykniecia(self):
        o = obserwacje(); o[2]['rek']['p'][F.WSTRZYKNIECIA] = 2
        self.sprawdz(o, 'ODRZUCONE')

    def test_scenariusz_GPU1(self):
        o = obserwacje(); o[0]['rek']['scenariusz'] = 1
        self.sprawdz(o, 'ODRZUCONE')

    def test_niepelny_zbior(self):
        self.sprawdz(obserwacje()[:2], 'NIEKOMPLETNE')

    def test_zmiana_tozsamosci_qmp(self):
        o = obserwacje(); o[2]['qmp']['query-pci']['odpowiedz'] = Q.odp_pci(gpu_qdev='inne')
        self.sprawdz(o, 'ODRZUCONE')

    def test_zmieniony_prefiks_sladu(self):
        o = obserwacje(); o[2]['rek']['zdarzenia'][0]['e'] ^= 1
        self.sprawdz(o, 'ODRZUCONE')

    def test_dodatkowa_alokacja(self):
        o = obserwacje(); r = o[2]['rek']; z = dict(r['zdarzenia'][-2]); z.update(rodzaj=G.ZD['ALOKACJA'])
        r['zdarzenia'].insert(-1, z); r['zdarzenia'][-2]['seq'] += 1; r['zdarzenia'][-1]['seq'] += 1; r['liczba_zdarzen'] += 1
        self.sprawdz(o, 'ODRZUCONE')

    def test_brak_uruchomienia_natywnego(self):
        self.assertFalse(hasattr(F, 'uruchom'))
        self.sprawdz(obserwacje(), 'PREDYKAT-SPELNIONY')


class TestDossier(unittest.TestCase):
    def test_surowy_kontekst_i_dossier(self):
        import sesja_gpu_6s5a as SG
        import awaryjne_6s5a as AW
        with tempfile.TemporaryDirectory() as t:
            kat = pathlib.Path(t)
            sw = Q.Swiat(kat / 'elf')
            sw.u['gpu'].update(kod=F.SCENARIUSZ, scenariusz='GPU-G4')
            sw.u['uklad_sha256'] = F.UK.kanoniczny(sw.u)
            m = model()
            kw, stosy = Q.sciezka_b(sw)
            swiaty = []
            for i, mg in enumerate(m.migawki):
                n = sw.natywna(mg, stosy[i])
                n.blok(sw.pa['g_diag6s5ag_dowod'], P.bajty_rekordu(mg, scen=F.SCENARIUSZ))
                swiaty.append(n)
            def linie(i):
                p = F.PUNKTY[i]
                return f'[6S5A-G] PUNKT {p} STAN scenariusz=2 etap={i+1} zdarzen=1 cr3=0x100000\n[6S5A-G] PUNKT {p} OKNO ms=4000\n'
            class QmpG4(Q.QmpSesji):
                def polecenie(self, nazwa, **arg):
                    if nazwa != 'cont':
                        return super().polecenie(nazwa, **arg)
                    odp = self.q[self.i].polecenie('cont')
                    self.log.append(f'[6S5A-G] PUNKT {F.PUNKTY[self.i]} KONIEC-OKNA pauza_ms=7000\n')
                    self.i += 1
                    self.log.append(linie(self.i) if self.i < len(F.PUNKTY) else '[6S5A-G] SCENARIUSZ ZAKONCZONY\n')
                    return odp
            log = ['[6S5A-G] SONDA virtio_gpu=1\n[6S5A-G] SCENARIUSZ START GPU-G4\n']
            q = QmpG4(swiaty, log, kw, profil=G.PROFIL_V4)
            log[-1] = linie(0)
            dossier = kat / 'fikstura'; dossier.mkdir()
            zegar = iter(range(10000)).__next__
            obs, koniec = SG.petla_obserwacji(q, dossier, F.PUNKTY, sw.u, lambda: ''.join(log), F.SESJA,
                    'syntetyczny', lambda: True, 10000, zegar=lambda: float(zegar()), spij=lambda _: None,
                    wczesne=True, wersja=G.ADAPTER_V5)
            kg = dict(status='PROJEKT', sesja=F.SESJA, polityka=F.POLITYKA, scenariusz='GPU-G4', punkty=list(F.PUNKTY),
                      elf_sha256=sw.elf_sha, uklad_sha256=sw.u['uklad_sha256'],
                      polityka_sha256=AW.sha256_bajtow(pathlib.Path(F.__file__).read_bytes()))
            (dossier / 'com1.log').write_text(''.join(log))
            d = SG.zapisz_dossier(dossier, kg, obs, koniec, 'syntetyczny', None,
                                  dict(elf_sha256=sw.elf_sha, uklad_sha256=sw.u['uklad_sha256']))
            d['scenariusz'] = 'GPU-G4'
            (dossier / 'dowody.json').write_text(json.dumps(d))
            w = F.ocen_dossier(dossier, kg, sw.u, sw.elf)
            self.assertEqual(w['decyzja'], 'AKCEPTACJA-TESTOWA', w['braki']+w['odrzucenia'])
            self.assertFalse(w['natywna'])
            self.assertEqual(F.ocen_dossier(dossier, kg, sw.u, sw.elf, tryb='natywny')['decyzja'], 'ZABLOKOWANE')
            stos = d['obserwacje'][1].pop('stos')
            (dossier / 'dowody.json').write_text(json.dumps(d))
            self.assertEqual(F.ocen_dossier(dossier, kg, sw.u, sw.elf)['decyzja'], 'NIEKOMPLETNE')
            d['obserwacje'][1]['stos'] = stos
            po = d['obserwacje'][1]['rejestry_surowe_po']
            d['obserwacje'][1]['rejestry_surowe_po'] += '\n'
            (dossier / 'dowody.json').write_text(json.dumps(d))
            self.assertEqual(F.ocen_dossier(dossier, kg, sw.u, sw.elf)['decyzja'], 'ODRZUCONE')
            d['obserwacje'][1]['rejestry_surowe_po'] = po
            del d['koniec']['wczesne_qmp']['x-query-virtio']
            (dossier / 'dowody.json').write_text(json.dumps(d))
            self.assertEqual(F.ocen_dossier(dossier, kg, sw.u, sw.elf)['decyzja'], 'NIEKOMPLETNE')


class TestNakladka(unittest.TestCase):
    def test_izolacja_i_jedna_zmiana_parametru(self):
        root = pathlib.Path(__file__).resolve().parents[1]
        sys.path.insert(0, str(root / 'narzedzia/fixtures/diag6s5a_g4'))
        import zastosuj_latke_g4 as L
        with tempfile.TemporaryDirectory() as t:
            kat = pathlib.Path(t)
            for rel in ('jadro/rdzen/kernel.cpp', 'sterowniki/virtio/virtio_gpu.cpp'):
                p = kat / rel; p.parent.mkdir(parents=True, exist_ok=True)
                p.write_bytes(subprocess.check_output(['git', 'show', f'HEAD:{rel}'], cwd=root))
            w = L.zastosuj(kat)
            self.assertEqual(w['kod'], F.SCENARIUSZ)
            t = (kat / 'sterowniki/virtio/virtio_gpu.cpp').read_text()
            self.assertEqual(t.count('diag6s5ag_g4_wstrzyknij(drv->cmd_vaddr, req_len);'), 1)
            self.assertLess(t.index('diag6s5ag_g4_wstrzyknij(drv->cmd_vaddr'), t.index('const int head = virtqueue_submit(drv->controlq'))
            self.assertEqual(t.count('diag6s5ag_g4_odmowa(new_res_id, fb_vaddr, actual_pages);'), 1)
            self.assertIn('if (!defer_scanout && !virtio_gpu_cmd_set_scanout', t)
            k = (kat / 'narzedzia/fixtures/diag6s5a_g/diag6s5ag_kernel.inc').read_text()
            self.assertLess(k.index('PrezentacjaStartu::zakoncz_inicjalizacje();'), k.index('virtio_gpu_setup_framebuffer(drv, 1024, 768, false)'))
            hook = (root / 'narzedzia/fixtures/diag6s5a_g4/g4_wstrzykniecie.inc').read_text()
            self.assertEqual(hook.count('r->r.width = 1025;'), 1)
            self.assertNotIn('resp_dma', hook)
            with self.assertRaises(ValueError):
                L.zastosuj(kat)


if __name__ == '__main__':
    unittest.main()
