#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-NATIVE-ADAPTER: integracja SYNTETYCZNA (bez QEMU) adaptera sesja_gpu_6s5a.py z polityka v2.

Rzeczywisty adapter (petla_obserwacji / obserwuj / zapisz_dossier), atrapa QMP (fikstura_kvm3), rzeczywisty parser
rejestrow, zrzut stosu, migawka, dekodowanie rekordu, polityka GPU i decyzja koncowa. Zaden wynik pozytywny nie jest
wstawiany recznie. SYNTHETIC PASS IS NOT NATIVE PASS: sukces syntetyczny = AKCEPTACJA-TESTOWA (kod 10).

6-S.5a-GPU-NATIVE-FINAL (polityka v3, rekord wersja 2): minimalna adaptacja - TestKlasyfikacja.test_tabela buduje
zdarzenie z pelnym zakonczeniem wersji 2 (oczekiwane wyniki bez zmian, plus brak zakonczenia = None), test_kody
sprawdza nazwe polityki v3. Pozostale przypadki bez zmian (model PREP zapisuje zakonczenia wersji 2). Nowe przypadki:
test_6s5a_gpu_native_final.py.
"""
import json
import pathlib
import shutil
import struct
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
import sesja_kvm3_6s5a as S  # noqa: E402

TMP = pathlib.Path(tempfile.mkdtemp(prefix='gpuad-'))
SW = None


def setUpModule():
    global SW
    SW = FG.Swiat(TMP / 'elf')


def tearDownModule():
    shutil.rmtree(TMP, ignore_errors=True)


class Baza(unittest.TestCase):
    def setUp(self):
        self.t = pathlib.Path(tempfile.mkdtemp(dir=TMP))

    def sesja(self, **kw):
        tryb = kw.pop('tryb_decyzji', 'syntetyczny')
        po = kw.pop('przepisz', None)
        wyk = kw.pop('wykonanie', None)
        kat, kg, q = FG.sesja(self.t, SW, **kw)
        if po:
            FG.przepisz(kat, po)
        self.kat, self.kg, self.q = kat, kg, q
        return FG.decyzja(kat, kg, SW, tryb, wyk)

    def oczekuj(self, w, dec, wzorzec=None):
        import re
        powody = w['odrzucenia'] + w['braki'] + w['blokady']
        self.assertEqual(w['decyzja'], dec, json.dumps(powody, indent=1, ensure_ascii=False)[:4000])
        self.assertEqual(w['kod'], GN.KODY_DECYZJI[dec])
        self.assertFalse(w['natywna'] and dec != 'AKCEPTACJA-NATYWNA')
        if wzorzec:
            self.assertTrue(any(re.search(wzorzec, x) for x in powody), f'brak powodu {wzorzec!r}: {powody}')
        return w


def zdarzenia(m, od, f):
    """f(z) na zdarzeniach migawek modelu od punktu od (slad musi pozostac prefiksowo spojny)."""
    for mg in m.migawki[od:]:
        for z in mg['z']:
            f(z)


def detach_g3(z):
    return z['rodzaj'] == GN.ZD['BACKING'] and z['polecenie'] == GN.C['DETACH'] and z['a'] == 1 and z['seq'] < 40


# ================================================================================================ pozytywny
class TestPozytywny(Baza):
    def test_pelna_sesja_syntetyczna(self):
        w = self.oczekuj(self.sesja(), 'AKCEPTACJA-TESTOWA')
        self.assertEqual(w['tryb'], 'syntetyczny')
        self.assertFalse(w['natywna'])
        self.assertEqual(w['obowiazkowe'], {'G3': True, 'G5': True})
        sp = '\n'.join(w['spelnione'])
        for p in GN.PUNKTY:
            self.assertIn(f'{p}: kontekst obserwacji A', sp)
            self.assertIn(f'{p}: VM wstrzymana i nieruchoma', sp)
            self.assertIn(f'{p}: QEMU: dokladnie jedno virtio-gpu-pci', sp)
            self.assertIn(f'{p}: bitmapy PMM pelne, wolne ⊆ zarzadzane', sp)
        self.assertIn('K4/K5', sp)
        d = json.loads((self.kat / 'dowody.json').read_text())
        self.assertEqual([o['status'] for o in d['obserwacje']], ['PRZECHWYCONY'] * 7)
        self.assertEqual(d['tryb'], 'syntetyczny')
        self.assertIsNone(d['wykonanie'])
        for o in d['obserwacje']:                    # zadnych pol logicznych kontekstu w dossier adaptera
            self.assertFalse({'vm_nieruchoma', 'kontekst_ok', 'rip_powrot_do_okna'} & set(o))
            self.assertEqual(sorted(o['qmp']), sorted(SG.POLECENIA_QMP))
        # kolejnosc polecen adaptera: stop przed odczytami, cont po obserwacji
        nazwy = [n for _, n, _ in self.q.dziennik]
        self.assertEqual(nazwy.count('stop'), 7)
        self.assertEqual(nazwy.count('cont'), 7)
        self.assertLess(nazwy.index('stop'), nazwy.index('pmemsave'))

    def test_decyzja_natywna_na_dossier_syntetycznym(self):
        kg = FG.kontrakt(SW, 'ZATWIERDZONY', narzedzia_commit='b' * 40)
        self.oczekuj(self.sesja(kg=kg, tryb_decyzji='natywny'), 'ODRZUCONE', 'dossier natywne')

    def test_dossier_przepisany_na_natywny_bez_wykonania(self):
        kg = FG.kontrakt(SW, 'ZATWIERDZONY', narzedzia_commit='b' * 40)
        w = self.sesja(kg=kg, tryb_decyzji='natywny', przepisz=lambda d: d.update(tryb='natywny'))
        self.oczekuj(w, 'NIEKOMPLETNE', 'wykonanie')
        self.assertFalse(w['natywna'])

    def test_dossier_natywny_z_falszywym_wykonaniem(self):
        kg = FG.kontrakt(SW, 'ZATWIERDZONY', narzedzia_commit='b' * 40)
        ns = self.t / 'ns'
        (ns / 'procedura').mkdir(parents=True)
        (ns / 'ZUZYTA.json').write_text(json.dumps({'sesja': FG.SESJA, 'nonce': 'f' * 32}))
        w = self.sesja(kg=kg, tryb_decyzji='natywny', wykonanie={'przestrzen': str(ns)},
                       przepisz=lambda d: d.update(tryb='natywny', wykonanie={'nonce': '0' * 32, 'sesja': FG.SESJA}))
        self.assertIn(w['decyzja'], ('ODRZUCONE', 'NIEKOMPLETNE'))
        self.assertFalse(w['natywna'])

    def test_projekt_w_trybie_natywnym_zablokowany(self):
        self.oczekuj(self.sesja(tryb_decyzji='natywny'), 'ZABLOKOWANE', 'ZATWIERDZONY')


# ================================================================================================ obserwacje
class TestObserwacje(Baza):
    def test_brak_obserwacji_okno_pominiete(self):
        w = self.oczekuj(self.sesja(pomin={3}), 'NIEKOMPLETNE', 'obserwacje == punkty')
        self.assertFalse(w['obowiazkowe']['G3'] is True)

    def test_brak_obserwacji_usunietej(self):
        self.oczekuj(self.sesja(przepisz=lambda d: d['obserwacje'].pop(3)), 'NIEKOMPLETNE', 'obserwacje == punkty')

    def test_kolejnosc(self):
        def f(d):
            o = d['obserwacje']
            o[2], o[3] = o[3], o[2]
        self.oczekuj(self.sesja(przepisz=f), 'ODRZUCONE', 'poza kolejnoscia')

    def test_inna_sesja(self):
        self.oczekuj(self.sesja(przepisz=lambda d: d.update(sesja='kvm-gpu-2')), 'ODRZUCONE', 'sesja kontraktu')

    def test_obserwacja_innej_sesji(self):
        self.oczekuj(self.sesja(przepisz=lambda d: d['obserwacje'][4].update(sesja='kvm-gpu-9')), 'ODRZUCONE',
                     'z sesji kontraktu')


# ================================================================================================ urzadzenie
def mod_pci(i0, **kw):
    def m(i, nazwa, arg, odp):
        return FG.odp_pci(**kw) if nazwa == 'query-pci' and i >= i0 else odp
    return m


class TestUrzadzenie(Baza):
    def test_zly_pci_id(self):
        self.oczekuj(self.sesja(mod=mod_pci(0, gpu_id=0x1052)), 'ODRZUCONE', 'dokladnie jedno virtio-gpu-pci')

    def test_zla_klasa(self):
        self.oczekuj(self.sesja(mod=mod_pci(0, gpu_klasa=0x0300)), 'ODRZUCONE', 'dokladnie jedno virtio-gpu-pci')

    def test_dodatkowe_vga(self):
        vga = FG.urzadzenie_pci(5, 0x1234, 0x1111, 0x0300, 'VGA controller')
        self.oczekuj(self.sesja(mod=mod_pci(3, dodatkowe=[vga])), 'ODRZUCONE', 'innego kontrolera grafiki')

    def test_inny_kontroler_wyswietlania(self):
        ramfb = FG.urzadzenie_pci(6, 0x1b36, 0x0100, 0x0380, 'Display controller')   # np. drugi wyswietlacz 0x0380
        self.oczekuj(self.sesja(mod=mod_pci(0, dodatkowe=[ramfb])), 'ODRZUCONE', 'innego kontrolera grafiki')

    def test_brak_query_pci(self):
        def m(i, nazwa, arg, odp):
            return {'error': {'class': 'CommandNotFound', 'desc': 'x'}} if nazwa == 'query-pci' and i == 2 else odp
        self.oczekuj(self.sesja(mod=m), 'NIEKOMPLETNE', 'query-pci')

    def test_brak_dowodu_virtio(self):
        def m(i, nazwa, arg, odp):
            return {'error': {'class': 'GenericError', 'desc': 'x'}} if nazwa == 'x-query-virtio' and i == 3 else odp
        w = self.oczekuj(self.sesja(mod=m), 'NIEKOMPLETNE')
        d = json.loads((self.kat / 'dowody.json').read_text())
        self.assertEqual(d['obserwacje'][3]['status'], 'NIEKOMPLETNY')
        self.assertNotIn('x-query-virtio-status', d['obserwacje'][3]['qmp'])     # bez zgadywania sciezki
        self.assertIsNot(w['obowiazkowe']['G3'], True)

    def test_virgl(self):
        def m(i, nazwa, arg, odp):
            return FG.odp_status(i, cechy=FG.CECHY + ['VIRTIO_GPU_F_VIRGL: Virgl 3D mode supported']) \
                if nazwa == 'x-query-virtio-status' else odp
        self.oczekuj(self.sesja(mod=m), 'ODRZUCONE', 'VIRGL')

    def test_status_niezerowy_po_resecie(self):
        def m(i, nazwa, arg, odp):
            return FG.odp_status(i, statusy=FG.STATUSY_OK) if nazwa == 'x-query-virtio-status' else odp
        self.oczekuj(self.sesja(mod=m), 'ODRZUCONE', 'G5-reset: QEMU: status urzadzenia 0')

    def test_status_failed(self):
        def m(i, nazwa, arg, odp):
            return FG.odp_status(i, statusy=FG.STATUSY_OK + ['VIRTIO_CONFIG_S_NEEDS_RESET: Irrecoverable error'])  \
                if nazwa == 'x-query-virtio-status' and i == 2 else odp
        self.oczekuj(self.sesja(mod=m), 'ODRZUCONE', 'FAILED / NEEDS_RESET')


# ================================================================================================ odpowiedzi / fence
class TestOdpowiedzi(Baza):
    def test_zly_fence_id(self):
        def mm(m):
            zdarzenia(m, 3, lambda z: z.update(d=z['b'] + 7) if detach_g3(z) else None)
        self.oczekuj(self.sesja(modyfikuj_model=mm), 'ODRZUCONE', 'sprzeczn')

    def test_blad_z_pasujacym_fence_jadro_potwierdza(self):
        def mm(m):
            zdarzenia(m, 3, lambda z: z.update(c=GN.FLAG_FENCE | 0x1203 << 32) if detach_g3(z) else None)
        self.oczekuj(self.sesja(modyfikuj_model=mm), 'ODRZUCONE', 'sprzeczn')

    def test_blad_z_pasujacym_fence_i_zwolnienie(self):
        self.oczekuj(self.sesja(mut={'g3_odrzucona': True}), 'ODRZUCONE', 'przedwczesne zwolnienie')

    def test_blad_z_pasujacym_fence_retencja(self):
        w = self.oczekuj(self.sesja(mut={'g3_odrzucona': True, 'g3_zatrzymaj': True}), 'ODRZUCONE', 'ODRZUCONA')
        self.assertIsNot(w['obowiazkowe']['G3'], True)

    def test_nierozstrzygnieta_nie_uzasadnia_zwolnienia(self):
        self.oczekuj(self.sesja(mut={'g3_bez_echa': True}), 'ODRZUCONE', 'przedwczesne zwolnienie')


# ================================================================================================ wlasnosc / PMM
class TestWlasnosc(Baza):
    def test_przedwczesne_zwolnienie(self):
        self.oczekuj(self.sesja(mut={'g3_przedwczesne': True}), 'ODRZUCONE', 'przedwczesne zwolnienie')

    def test_zla_atrybucja_zakresow(self):
        def mm(m):
            for mg in m.migawki[3:]:
                z = [x for x in mg['z'] if x['rodzaj'] == GN.ZD['ZWOLNIENIE']][0]
                c = z['c']
                pa, s = mg['zk'][c]
                mg['zk'][c] = (m.f1zak[0][0], s)        # zwolnienie przypisane zakresowi zywego backingu
        w = self.sesja(modyfikuj_model=mm)
        self.assertIn(w['decyzja'], ('ODRZUCONE',), w['odrzucenia'] + w['braki'])

    def test_ramka_niezarzadzana_jako_zajeta(self):
        def mm(m):
            pa = m.f1zak[0][0]
            n = pa >> 12
            for mg in m.migawki[3:5]:
                d = bytearray(mg['dost'])
                d[n >> 3] &= ~(1 << (n & 7)) & 0xFF
                mg['dost'] = bytes(d)
        w = self.sesja(modyfikuj_model=mm)
        self.assertIn(w['decyzja'], ('ODRZUCONE', 'NIEKOMPLETNE'))
        self.assertTrue(any('ZAJETE' in x for x in w['odrzucenia'] + w['braki']), w['odrzucenia'] + w['braki'])

    def test_wolne_poza_zarzadzanymi(self):
        def mm(m):
            mg = m.migawki[2]
            n = next(i for i in range(1, AW.MAPA_BAJTY * 8) if not (mg['dost'][i >> 3] >> (i & 7)) & 1)
            mp = bytearray(mg['mapa'])
            mp[n >> 3] |= 1 << (n & 7)
            mg['mapa'] = bytes(mp)
            mg['p'][GN.G['WOLNE0'] + 2] += 1
        self.oczekuj(self.sesja(modyfikuj_model=mm), 'ODRZUCONE', 'wolne ⊆ zarzadzane')

    def test_licznik_jadra_zarzadzanych_zamiast_wolnych(self):
        def mm(m):
            mg = m.migawki[1]
            mg['p'][GN.G['WOLNE0'] + 1] = int.from_bytes(mg['dost'], 'little').bit_count()
        self.oczekuj(self.sesja(modyfikuj_model=mm), 'ODRZUCONE', 'pmm_pobierz_wolne_ramki')

    def test_reset_niepotwierdzony(self):
        self.oczekuj(self.sesja(mut={'g5_niepotwierdzony': True}), 'ODRZUCONE', 'przedwczesne zwolnienie')

    def test_zwolnienie_przed_potwierdzeniem_resetu(self):
        self.oczekuj(self.sesja(mut={'g5_zwolnij_przed': True}), 'ODRZUCONE', 'przed potwierdzeniem resetu|przedwczesne')


# ================================================================================================ kontekst
class TestKontekst(Baza):
    def test_brak_stosu(self):
        w = self.oczekuj(self.sesja(kw={3: {'rsp': 0x7F0000000000}}), 'NIEKOMPLETNE')
        d = json.loads((self.kat / 'dowody.json').read_text())
        self.assertIn('stos_blad', d['obserwacje'][3])
        self.assertIsNot(w['obowiazkowe']['G3'], True)

    def test_stos_usuniety(self):
        self.oczekuj(self.sesja(przepisz=lambda d: d['obserwacje'][1].pop('stos')), 'NIEKOMPLETNE', 'zrzut stosu')

    def test_zla_translacja_stosu(self):
        def f(d):
            s = d['obserwacje'][3]['stos']['strony'][0]
            s['pa'] = hex(int(s['pa'], 16) + 0x1000)
        self.oczekuj(self.sesja(przepisz=f), 'ODRZUCONE', 'adapter')

    def test_migawka_innej_obserwacji(self):
        def f(d):
            o = d['obserwacje']
            o[2]['migawka'], o[2]['migawka_manifest_sha256'] = o[1]['migawka'], o[1]['migawka_manifest_sha256']
        self.oczekuj(self.sesja(przepisz=f), 'ODRZUCONE', 'innej sesji / punktu|inna obserwacja')

    def test_boolean_adaptera_przy_ruchu_vm(self):
        def f(d):
            o = d['obserwacje'][1]
            o['rejestry_surowe_po'] = o['rejestry_surowe'].replace('RIP=', 'RIP=0', 1)[:-1] + 'X'
            o.update(vm_nieruchoma=True, kontekst_ok=True)
        self.oczekuj(self.sesja(przepisz=f), 'ODRZUCONE', 'nieruchoma')

    def test_boolean_adaptera_poza_oknem(self):
        w = self.sesja(kw={2: {'rip': 0x12d500}},
                       przepisz=lambda d: d['obserwacje'][2].update(vm_nieruchoma=True, rip_powrot_do_okna=True))
        self.assertIn(w['decyzja'], ('ODRZUCONE', 'NIEKOMPLETNE'))
        self.assertTrue(any('G2-modeset: kontekst' in x for x in w['odrzucenia'] + w['braki']))

    def test_przerwania_wlaczone(self):
        self.oczekuj(self.sesja(kw={1: {'rfl': 0x246}}), 'ODRZUCONE', 'IF=0')

    def test_vm_niewstrzymana(self):
        self.oczekuj(self.sesja(kw={4: {'status_po_stop': 'running'}}), 'NIEKOMPLETNE')


# ================================================================================================ wykonanie natywne
class TestWykonanie(unittest.TestCase):
    """Lancuch wiazania wykonania (ocen_wykonanie) BEZ decyzji natywnej: pelny lancuch = zero brakow; kazde ogniwo
    usuniete / podmienione = brak albo sprzecznosc. Model zaufania: lokalna przestrzen nazw procedury."""
    S, N = 'kvm-gpu-1', 'ab' * 16

    def ns(self, t):
        kg = {'sesja': self.S, 'x': 1}
        ns = t / 'ns'
        (ns / 'procedura').mkdir(parents=True)
        (ns / 'obciazenia').mkdir()
        (ns / 'wyniki').mkdir()
        kat = ns / 'sesja' / self.S
        kat.mkdir(parents=True)
        (kat / 'dowody.json').write_text('{}')
        (kat / 'obs').mkdir()
        (kat / 'obs' / 'a.bin').write_bytes(b'abc')
        inw = json.dumps({'sesja': self.S, 'kontrakt_sha256': AW.sha256_json(kg), 'pliki': {}}).encode()
        (ns / 'procedura' / 'inwentarz-wykonania.json').write_bytes(inw)
        hi = AW.sha256_bajtow(inw)
        (ns / 'procedura' / 'ZATWIERDZENIE-WLASCICIELA.txt').write_text(
            f'ZATWIERDZAM INWENTARZ {hi}\nSESJA {self.S}\nAUTORYZUJE JEDNA SESJE NATYWNA KVM\n')
        (ns / 'ZUZYTA.json').write_text(json.dumps({'sesja': self.S, 'nonce': self.N, 'kontrakt_sha256': AW.sha256_json(kg),
                                                    'inwentarz_wykonania_sha256': hi}))
        o = ns / 'obciazenia'
        (o / f'{self.S}.uruchomienie.json').write_text(json.dumps({'id': self.S, 'limity': GN.LIMITY_SESJI}))
        (o / f'{self.S}.koniec-uruchamiacza.json').write_text(json.dumps({'stan': 'ZAKONCZONE', 'kod': 0}))
        (o / f'{self.S}.podsumowanie.json').write_text(json.dumps({'wynik': 'OK', 'events_agenta_koniec': {'oom': 0,
                                                                                                         'oom_kill': 0}}))
        lin = [f'{AW.sha256_bajtow((kat / r).read_bytes())}  {r}' for r in ('dowody.json', 'obs/a.bin')]
        (ns / 'wyniki' / f'dowody-{self.S}.sha256').write_text('\n'.join(lin) + '\n')
        return ns, kg

    def ocena(self, ns, kg, d=None):
        oc = AW.Ocena()
        GN.ocen_wykonanie(GN.Kontekst(oc), kg, d if d is not None else {'wykonanie': {'nonce': self.N, 'sesja': self.S}}, {'przestrzen': str(ns)})
        return oc

    def test_lancuch(self):
        t = pathlib.Path(tempfile.mkdtemp(dir=TMP))
        ns, kg = self.ns(t)
        oc = self.ocena(ns, kg)
        self.assertEqual((oc.odrzucenia, oc.braki), ([], []))
        self.assertEqual(len(oc.spelnione), 9)
        psuj = {
            'nonce': lambda: self.ocena(ns, kg, {'wykonanie': {'nonce': 'cd' * 16, 'sesja': self.S}}),
            'brak wykonania': lambda: self.ocena(ns, kg, {}),
            'inny kontrakt': lambda: self.ocena(ns, dict(kg, x=2)),
            'brak przestrzeni': lambda: self.ocena(t / 'nie-ma', kg),
        }
        for n, f in psuj.items():
            oc = f()
            self.assertTrue(oc.odrzucenia or oc.braki, n)

        def zmiana(rel, tresc=None, usun=False):
            p = ns / rel
            stare = p.read_bytes()
            p.unlink() if usun else p.write_bytes(tresc)
            try:
                oc = self.ocena(ns, kg)
                self.assertTrue(oc.odrzucenia or oc.braki, rel)
            finally:
                p.write_bytes(stare)
        zmiana('ZUZYTA.json', usun=True)
        zmiana('procedura/ZATWIERDZENIE-WLASCICIELA.txt', b'ZATWIERDZAM INWENTARZ x\nSESJA kvm-gpu-1\n')
        zmiana('procedura/inwentarz-wykonania.json', b'{"sesja": "kvm-gpu-1"}')
        zmiana(f'obciazenia/{self.S}.uruchomienie.json', json.dumps({'id': self.S, 'limity': {}}).encode())
        zmiana(f'obciazenia/{self.S}.koniec-uruchamiacza.json', json.dumps({'stan': 'ZAKONCZONE', 'kod': 2}).encode())
        zmiana(f'obciazenia/{self.S}.podsumowanie.json', json.dumps({'wynik': 'INTERWENCJA'}).encode())
        zmiana(f'sesja/{self.S}/obs/a.bin', b'abd')
        zmiana(f'wyniki/dowody-{self.S}.sha256', b'')
        (ns / 'sesja' / self.S / 'nadmiar.bin').write_bytes(b'x')          # plik spoza inwentarza dowodow
        oc = self.ocena(ns, kg)
        self.assertTrue(oc.odrzucenia or oc.braki)
        (ns / 'sesja' / self.S / 'nadmiar.bin').unlink()
        (ns / 'obciazenia' / f'{self.S}.znacznik.json').write_text('{}')     # interwencja straznika
        self.assertTrue(self.ocena(ns, kg).odrzucenia)


# ================================================================================================ jednostkowe
class TestKlasyfikacja(unittest.TestCase):
    def z(self, przed, typ, echo=True, fence=5, odp=5):
        # v3 (GPU-NATIVE-FINAL): zdarzenie DETACH(1) z obserwowanym zakonczeniem wersji 2 (used_len 24 w deskryptorze
        # 24 B, surowy naglowek DMA == kopia); oczekiwane wyniki tabeli bez zmian
        c = (GN.FLAG_FENCE if echo else 0) | typ << 32
        return {'e': przed, 'c': c, 'b': fence, 'd': odp, 'polecenie': GN.C['DETACH'], 'a': 1,
                'f': 24 | 24 << 32, 'g': GN.RESP_OK_NODATA | GN.ZAK_OBSERWOWANE, 'h': GN.C['DETACH'] | 1 << 32,
                'i': c, 'j': odp}

    def test_tabela(self):
        ok, err = GN.RESP_OK_NODATA, 0x1203
        self.assertEqual(GN.wynik_wyliczony(self.z(1, ok)), 1)
        self.assertEqual(GN.wynik_wyliczony(self.z(2, err)), 2)              # blad z pasujacym fence = ODRZUCONA
        self.assertEqual(GN.wynik_wyliczony(self.z(1, err)), 9)              # jadro: sukces, odpowiedz: blad
        self.assertEqual(GN.wynik_wyliczony(self.z(2, ok)), 9)               # jadro: blad, odpowiedz: OK
        self.assertEqual(GN.wynik_wyliczony(self.z(1, ok, echo=False)), 3)
        self.assertEqual(GN.wynik_wyliczony(self.z(1, ok, odp=6)), 3)
        self.assertEqual(GN.wynik_wyliczony(self.z(2, err, odp=6)), 3)
        self.assertEqual(GN.wynik_wyliczony(self.z(1, 0)), 3)                # odpowiedz niezapisana
        self.assertEqual(GN.wynik_wyliczony(self.z(1, 0x1101)), 3)           # OK z danymi: nie BACKING
        self.assertEqual(GN.wynik_wyliczony(self.z(0, 0)), 0)
        self.assertEqual(GN.wynik_wyliczony(self.z(3, ok)), 3)
        self.assertIsNone(GN.wynik_wyliczony(dict(self.z(1, ok), g=0)))     # v3: brak zakonczenia = brak dowodu

    def test_liczniki_pmm(self):
        mapa, dost = bytearray(AW.MAPA_BAJTY), bytearray(AW.MAPA_BAJTY)
        dost[0:4] = b'\xff' * 4
        mapa[0:2] = b'\xff\x0f'
        self.assertEqual(GN.liczniki_pmm(bytes(mapa), bytes(dost)),
                         {'zarzadzane': 32, 'wolne': 12, 'zajete': 20, 'wolne_surowe': 12})
        mapa[10] = 1                                     # wolna poza zarzadzanymi
        lp = GN.liczniki_pmm(bytes(mapa), bytes(dost))
        self.assertNotEqual(lp['wolne_surowe'], lp['wolne'])
        self.assertIsNone(GN.liczniki_pmm(bytes(mapa[:-1]), bytes(dost)))

    def test_pci_z_mostkiem(self):
        odp = FG.odp_pci()
        most = FG.urzadzenie_pci(7, 0x1b36, 0x0001, 0x0604, 'PCI bridge')
        most['pci_bridge'] = {'bus': {'number': 1, 'secondary': 1, 'subordinate': 1, 'io_range': {}, 'memory_range': {},
                                      'prefetchable_range': {}},
                              'devices': [FG.urzadzenie_pci(0, 0x1234, 0x1111, 0x0300, 'VGA')]}
        odp['return'][0]['devices'].append(most)
        u = GN.urzadzenia_pci(odp)
        self.assertIn(0x0300, [x[5] for x in u])         # urzadzenie za mostkiem widoczne
        self.assertIsNone(GN.urzadzenia_pci({'error': {'desc': 'x'}}))
        self.assertIsNone(GN.urzadzenia_pci({'return': [{'devices': [{'bus': 0}]}]}))

    def test_kody(self):
        self.assertEqual(GN.KODY_DECYZJI['AKCEPTACJA-TESTOWA'], 10)
        self.assertEqual(GN.POLITYKA, 'POLITYKA_GPU_NATYWNA_6S5A_v3')     # GPU-NATIVE-FINAL (v2: historyczna)
        self.assertEqual(GN.POLITYKA_ADAPTER, 'POLITYKA_GPU_NATYWNA_6S5A_v2')
        self.assertEqual(GN.WERSJA_DOWODOW, 2)


class TestProfil(unittest.TestCase):
    def pol(self):
        return SG.polecenie(pathlib.Path('/usr/share/OVMF/OVMF_CODE_4M.fd'), pathlib.Path('/s/kvm-gpu-1/zm.fd'),
                            pathlib.Path('/i.iso'), pathlib.Path('/s/com1.log'), pathlib.Path('/s/qmp.sock'))

    def test_profil_zgodny(self):
        p = self.pol()
        self.assertEqual(SG.sprawdz_polecenie(p, '/usr/share/OVMF/OVMF_VARS_4M.fd'), [])
        i = list(S.PROFIL_QEMU).index('-vga')
        self.assertEqual(list(SG.profil_gpu()), list(S.PROFIL_QEMU[:i]) + ['-vga', 'none', '-device', 'virtio-gpu-pci'] +
                         list(S.PROFIL_QEMU[i + 4:]))
        self.assertEqual(p.count('-serial'), 1)
        self.assertIn('-display', p)

    def zmien(self, a, b):
        p = self.pol()
        i = p.index(a)
        return p[:i] + b + p[i + len([a]):]

    def test_odmowy(self):
        p = self.pol()
        przypadki = {
            'vga std': [x if x != 'none' or p[p.index(x) - 1] != '-vga' else 'std' for x in p],
            'VGA': p + ['-device', 'VGA'],
            'virtio-vga': p + ['-device', 'virtio-vga'],
            'gl': [x if x != 'virtio-gpu-pci' else 'virtio-gpu-gl-pci' for x in p],
            'blob': [x if x != 'virtio-gpu-pci' else 'virtio-gpu-pci,blob=true' for x in p],
            'bochs': p + ['-device', 'bochs-display'],
            'ramfb': p + ['-device', 'ramfb'],
            'dwa gpu': p + ['-device', 'virtio-gpu-pci'],
            'tcg': [x if x != 'kvm' else 'tcg' for x in p],
            'dwa porty': p + ['-serial', 'file:/x'],
            'vnc': p + ['-vnc', ':0'],
            'gdb': p + ['-s'],
            'smp': [x if x != '1' or p[p.index(x) - 1] != '-smp' else '2' for x in p],
            'zmienne wspolne': [x.replace('/s/kvm-gpu-1/zm.fd', '/usr/share/OVMF/OVMF_VARS_4M.fd') for x in p],
            'iso rw': [x.replace('media=cdrom,readonly=on', 'media=cdrom') for x in p],
        }
        for n, q in przypadki.items():
            self.assertTrue(SG.sprawdz_polecenie(q, '/usr/share/OVMF/OVMF_VARS_4M.fd'), n)

    def test_katalog_sesji(self):
        t = pathlib.Path(tempfile.mkdtemp(dir=TMP))
        self.assertEqual(SG.katalog_sesji(t, 'kvm-gpu-1'), t / 'kvm-gpu-1')
        for s in ('kvm-3', 'kvm-gpu-f1', '../kvm-gpu-1', 'kvm-gpu-1/x'):
            with self.assertRaises(ValueError):
                SG.katalog_sesji(t, s)
        (t / 'kvm-gpu-2').mkdir()
        with self.assertRaises(ValueError):
            SG.katalog_sesji(t, 'kvm-gpu-2')
        (t / 'lnk').symlink_to(t)
        with self.assertRaises(ValueError):
            SG.katalog_sesji(t / 'lnk', 'kvm-gpu-3')

    def test_nastepny(self):
        log = FG.POCZATEK + FG.linie_punktu(0)
        self.assertEqual(SG.nastepny(log, [], GN.PUNKTY), ('OBSERWUJ', 'G0-init'))
        self.assertEqual(SG.nastepny(log + FG.linie_punktu(2), [{}], GN.PUNKTY), ('POZA-KOLEJNOSCIA', 'G2-modeset'))
        self.assertEqual(SG.nastepny(log + FG.linie_punktu(1) * 2, [{}], GN.PUNKTY)[0], 'POZA-KOLEJNOSCIA')
        self.assertIsNone(SG.nastepny(log, [{}], GN.PUNKTY))

    def test_dowody_tryb(self):
        with self.assertRaises(ValueError):
            SG.dowody({}, 'kvm-gpu-1', [], {}, {}, 'natywny-bez-procedury', None, {})


if __name__ == '__main__':
    unittest.main(verbosity=2)
