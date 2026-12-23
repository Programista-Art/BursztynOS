#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-NATIVE-FINAL: skupione testy hosta (bez QEMU) instrumentacji GPU1-R i polityki v3.

Kazdy przypadek przechodzi przez RZECZYWISTY adapter (sesja_gpu_6s5a.petla_obserwacji / obserwuj / zapisz_dossier),
atrape QMP (fikstura_kvm3 + fikstura_gpu_6s5a), rzeczywisty parser rejestrow, zrzut stosu, migawke, dekoder rekordu
wersji 2 i decyzje koncowa gpu_natywne_6s5a.decyduj. Zaden wynik pozytywny nie jest wstawiany recznie.
SYNTHETIC PASS IS NOT NATIVE PASS: sukces syntetyczny = AKCEPTACJA-TESTOWA (kod 10).

  TestNakladka   - naglowek wersji 2 zgodny z polityka; kotwice GPU1-R: jedyny odczyt statusu w petli resetu (liczba
                   wywolan virtio_pci_get_status bez zmian), zapis zakonczenia na wejsciu finish_completion PRZED
                   walidacja dlugosci, kasowanie na poczatku execute;
  TestRekord     - rekord innej wersji (ten sam rozmiar) i historyczny rekord GPU1 (wersja 1, uklad 56 B) = ODRZUCONE;
  TestZakonczenie- brak used_len, obcieta odpowiedz, niezgodna dlugosc, used_len > deskryptor, zly typ z pasujacym
                   fence, pola poza zwrocona dlugoscia, zla tozsamosc odpowiedzi;
  TestReset      - brak rzeczywistego statusu, status niezerowy, potwierdzenie sprzeczne, zwolnienie przed potwierdzeniem;
  TestSciezkaB   - pelna sesja 7 punktow sciezka B (AKCEPTACJA-TESTOWA) + 4 przypadki negatywne (obcy wolajacy, adres
                   powrotu wewnatrz instrukcji, zla translacja stosu, stos innej obserwacji);
  TestM11        - dynamiczny drugi odczyt rejestrow w jednej obserwacji: adapter zachowuje OBA rozne odczyty, polityka
                   odrzuca; kolejnosc wywolan adaptera (stop, rejestry, ..., rejestry, query-status, cont).
"""
import json
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

KORZEN = pathlib.Path(__file__).resolve().parents[1]
for p in (KORZEN / 'narzedzia/brb', KORZEN / 'testy', KORZEN / 'narzedzia/fixtures/diag6s5a_g'):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))
import awaryjne_6s5a as AW  # noqa: E402
import fikstura_gpu_6s5a as FG  # noqa: E402
import gpu_natywne_6s5a as GN  # noqa: E402
import zastosuj_latke_g as LG  # noqa: E402

TMP = pathlib.Path(tempfile.mkdtemp(prefix='gpufin-'))
SW = None
NAK = KORZEN / 'narzedzia/fixtures/diag6s5a_g'


def setUpModule():
    global SW
    SW = FG.Swiat(TMP / 'elf')


def tearDownModule():
    shutil.rmtree(TMP, ignore_errors=True)


class Baza(unittest.TestCase):
    def setUp(self):
        self.t = pathlib.Path(tempfile.mkdtemp(dir=TMP))

    def sesja(self, **kw):
        po = kw.pop('przepisz', None)
        kat, kg, q = FG.sesja(pathlib.Path(tempfile.mkdtemp(dir=self.t)), SW, **kw)   # nowy katalog na sesje
        if po:
            FG.przepisz(kat, po)
        self.kat, self.kg, self.q = kat, kg, q
        return FG.decyzja(kat, kg, SW)

    def oczekuj(self, w, dec, wzorzec=None):
        powody = w['odrzucenia'] + w['braki'] + w['blokady']
        self.assertEqual(w['decyzja'], dec, json.dumps(powody, indent=1, ensure_ascii=False)[:4000])
        self.assertEqual(w['kod'], GN.KODY_DECYZJI[dec])
        self.assertFalse(w['natywna'])
        if wzorzec:
            self.assertTrue(any(re.search(wzorzec, x) for x in powody), f'brak powodu {wzorzec!r}: {powody[:12]}')
        return w


def zdarzenia(m, od, f):
    """f(z) na zdarzeniach migawek modelu od punktu od (slad pozostaje prefiksowo spojny)."""
    for mg in m.migawki[od:]:
        for z in mg['z']:
            f(z)


def slowo(m, od, nazwa, f):
    for mg in m.migawki[od:]:
        mg['p'][GN.G[nazwa]] = f(mg['p'][GN.G[nazwa]])


def detach_g3(z):
    """DETACH(1) z fence punktu G3 (w modelu GPU1 seq 22; DETACH(1) przygotowanego trybu WZ ma seq 30)."""
    return z['rodzaj'] == GN.ZD['BACKING'] and z['polecenie'] == GN.C['DETACH'] and z['a'] == 1 and z['seq'] < 26


def display_info(z):
    return z['rodzaj'] == GN.ZD['KOMENDA'] and z['polecenie'] == GN.C['GET_DISPLAY_INFO'] and z['seq'] < 10


def potwierdzenie_resetu(z):
    return z['rodzaj'] == GN.ZD['RESET_POTWIERDZONY']


# ================================================================================================ nakladka
class TestNakladka(unittest.TestCase):
    def test_naglowek_wersji_2(self):
        h = (NAK / 'diag6s5ag_wspolne.h').read_text()
        self.assertRegex(h, r'#define DIAG6S5AG_WERSJA 2ULL')
        self.assertIn('static_assert(sizeof(Diag6s5aGZdarzenie) == 96', h)
        self.assertIn(f'static_assert(sizeof(Diag6s5aGDowod) == 8 * (4 + DIAG6S5AG_SLOW + 5) + {GN.ZDARZENIE} * '
                      'DIAG6S5AG_ZDARZEN', h)
        self.assertEqual(int(re.search(r'DIAG6S5AG_ZAK_DOKLADNA \(1ULL << (\d+)\)', h)[1]), 32)
        self.assertEqual(1 << int(re.search(r'DIAG6S5AG_ZAK_OBSERWOWANE \(1ULL << (\d+)\)', h)[1]), GN.ZAK_OBSERWOWANE)
        self.assertEqual(re.findall(r'uint64_t ([a-j]);', h), list('fghij'))
        self.assertEqual(GN.ROZMIAR_REKORDU, 19016)

    def latka(self):
        t = pathlib.Path(tempfile.mkdtemp(dir=TMP))
        for rel in ('jadro/rdzen/kernel.cpp', 'sterowniki/virtio/virtio_gpu.cpp'):
            (t / rel).parent.mkdir(parents=True, exist_ok=True)
            (t / rel).write_bytes(subprocess.run(['git', 'show', f'HEAD:{rel}'], cwd=KORZEN, capture_output=True,
                                                 check=True).stdout)
        przed = (t / 'sterowniki/virtio/virtio_gpu.cpp').read_text()
        LG.zastosuj(t, 'GPU1')
        return przed, (t / 'sterowniki/virtio/virtio_gpu.cpp').read_text()

    @staticmethod
    def funkcja(src, naglowek):
        i = src.index(naglowek)
        j = src.index('\n}\n', i)
        return src[i:j]

    def test_jedyny_odczyt_statusu_resetu(self):
        przed, po = self.latka()
        self.assertEqual(po.count('virtio_pci_get_status('), przed.count('virtio_pci_get_status('),
                         'nakladka nie moze dodac odczytu statusu')
        f = self.funkcja(po, 'bool virtio_gpu_reset(')
        petla = f[f.index('while (spin-- > 0) {'):f.index('if (!reset_confirmed) {')]
        self.assertEqual(petla.count('virtio_pci_get_status('), 1)
        self.assertRegex(petla, r'const auto diag_status = virtio_pci_get_status\(drv->dev\);.*\n.*'
                                r'diag6s5ag_reset_odczyt\(diag_status\);\n\s+if \(diag_status == VIRTIO_STATUS_RESET\) \{')
        self.assertIn('diag6s5ag_reset_potwierdzony(diag_status, spin);', petla)

    def test_zapis_zakonczenia_przed_walidacja(self):
        _, po = self.latka()
        f = self.funkcja(po, 'static bool virtio_gpu_finish_completion_locked(')
        self.assertLess(f.index('diag6s5ag_zakonczenie('), f.index('const bool len_ok'))
        self.assertLess(f.index('diag6s5ag_zakonczenie('), f.index('gpu_memcpy(resp_out'))
        e = self.funkcja(po, 'static bool virtio_gpu_execute_locked(')
        self.assertLess(e.index('diag6s5ag_zakonczenie_kasuj();'), e.index('virtqueue_submit('))


# ================================================================================================ rekord
def podmien_rekord(kat, i, f):
    """Bajty rekordu obserwacji i zastapione f(bajty) (plik + skrot + dlugosc w dossier)."""
    import hashlib
    d = json.loads((kat / 'dowody.json').read_text())
    o = d['obserwacje'][i]['pamiec']['g_diag6s5ag_dowod']
    b = f((kat / o['plik']).read_bytes())
    (kat / o['plik']).write_bytes(b)
    o.update(sha256=hashlib.sha256(b).hexdigest(), dlugosc=len(b))
    (kat / 'dowody.json').write_text(json.dumps(d))


class TestRekord(Baza):
    def test_inna_wersja_ten_sam_rozmiar(self):
        kat, kg, _ = FG.sesja(self.t, SW)
        podmien_rekord(kat, 2, lambda b: b[:8] + struct.pack('<Q', GN.WERSJA_GPU1) + b[16:])
        self.oczekuj(FG.decyzja(kat, kg, SW), 'ODRZUCONE', r'G2-modeset: rekord: niezgodna magia / wersja')

    def test_historyczny_rekord_gpu1(self):
        kat, kg, _ = FG.sesja(self.t, SW)
        # uklad wersji 1 (GPU1): naglowek z wersja 1, zdarzenia 56 B - inny rozmiar niz symbol ukladu GPU1-R
        hist = struct.pack('<4Q', GN.MAGIA, GN.WERSJA_GPU1, 1, GN.SLOW) + bytes(13896 - 32)
        podmien_rekord(kat, 0, lambda b: hist)
        w = self.oczekuj(FG.decyzja(kat, kg, SW), 'ODRZUCONE', r'G0-init: rekord: niezgodna.*nie jest reinterpretowany')
        self.assertFalse(any('G0-init: slot' in x for x in w['spelnione']))


# ================================================================================================ zakonczenie controlq
class TestZakonczenie(Baza):
    def mm(self, pred, od=3, slowa=None, **pola):
        def m(model):
            zdarzenia(model, od, lambda z: z.update(pola) if pred(z) else None)
            for n, f in (slowa or {}).items():
                slowo(model, od, n, f)
        return m

    def test_brak_used_len(self):
        w = self.oczekuj(self.sesja(modyfikuj_model=self.mm(detach_g3, f=0, g=0, h=0, i=0, j=0,
                                                            slowa={'ZAKONCZEN': lambda x: x - 1})),
                         'NIEKOMPLETNE', r'used_len')
        self.assertFalse(any('przedwczesne' in x for x in w['odrzucenia']), 'brak dowodu != dowod przeciw')
        self.assertIsNot(w['obowiazkowe']['G3'], True)
        self.assertFalse(any('DETACH(1) z fence POTWIERDZONA' in x for x in w['spelnione'] if 'G3' in x))

    def test_obcieta_odpowiedz(self):
        self.oczekuj(self.sesja(modyfikuj_model=self.mm(detach_g3, f=16 | 24 << 32)), 'ODRZUCONE',
                     r'obcieta odpowiedz: used_len 16')

    def test_niezgodna_dlugosc_w_zakresie_produkcji(self):
        # GET_DISPLAY_INFO: 200 B miesci sie w kontrakcie zakresu produkcji (24..408), ale != autorytatywne 408
        self.oczekuj(self.sesja(modyfikuj_model=self.mm(display_info, od=0, f=200 | 408 << 32)), 'ODRZUCONE',
                     r'used_len 200 != autorytatywna 408')

    def test_used_len_ponad_deskryptor(self):
        self.oczekuj(self.sesja(modyfikuj_model=self.mm(detach_g3, f=32 | 24 << 32)), 'ODRZUCONE',
                     r'used_len 32 > dlugosc deskryptora 24')

    def test_zly_typ_z_pasujacym_fence_jadro_odrzuca(self):
        c = GN.FLAG_FENCE | GN.RESP_OK_DISPLAY_INFO << 32          # echo FLAG_FENCE i ten sam fence_id
        w = self.oczekuj(self.sesja(modyfikuj_model=self.mm(detach_g3, c=c, i=c, e=2 | 2 << 8)), 'ODRZUCONE')
        self.assertIsNot(w['obowiazkowe']['G3'], True)
        self.assertFalse(any('G3-potwierdzenie: DETACH(1) z fence POTWIERDZONA' in x for x in w['spelnione']))

    def test_zly_typ_z_pasujacym_fence_jadro_potwierdza(self):
        c = GN.FLAG_FENCE | 0x1101 << 32
        self.oczekuj(self.sesja(modyfikuj_model=self.mm(detach_g3, c=c, i=c)), 'ODRZUCONE', r'sprzeczn|0x1101')

    def test_pola_poza_zwrocona_dlugoscia(self):
        # naglowek: used_len 8 - typ / flagi / fence_id leza poza zwrocona dlugoscia (nie sa interpretowane)
        self.oczekuj(self.sesja(modyfikuj_model=self.mm(detach_g3, f=8 | 24 << 32)), 'ODRZUCONE',
                     r'poza zwrocona dlugoscia nie sa interpretowane')
        # dane: OK_DISPLAY_INFO z samym naglowkiem - tryby wyswietlania poza zwrocona dlugoscia
        self.oczekuj(self.sesja(modyfikuj_model=self.mm(display_info, od=0, f=24 | 408 << 32)), 'ODRZUCONE',
                     r'dane odpowiedzi poza zwrocona dlugoscia')

    def test_zla_tozsamosc_odpowiedzi(self):
        self.oczekuj(self.sesja(modyfikuj_model=self.mm(detach_g3, h=GN.C['DETACH'] | 2 << 32)), 'ODRZUCONE',
                     r'tozsamosc odpowiedzi: zlecone polecenie 0x107\(2\)')
        self.oczekuj(self.sesja(modyfikuj_model=self.mm(detach_g3, h=GN.C['ATTACH'] | 1 << 32)), 'ODRZUCONE',
                     r'tozsamosc odpowiedzi: zlecone polecenie 0x106\(1\)')


# ================================================================================================ reset
class TestReset(Baza):
    def mm(self, pola, slowa=None):
        def m(model):
            zdarzenia(model, 5, lambda z: z.update(pola) if potwierdzenie_resetu(z) else None)
            for n, f in (slowa or {}).items():
                slowo(model, 5, n, f)
        return m

    def test_brak_rzeczywistego_statusu(self):
        w = self.oczekuj(self.sesja(modyfikuj_model=self.mm({'e': 0})), 'NIEKOMPLETNE', r'rzeczywista wartosc odczytu')
        self.assertIsNot(w['obowiazkowe']['G5'], True)
        self.assertTrue(any('uzasadnienie nieustalone' in x for x in w['braki']))

    def test_status_niezerowy(self):
        w = self.oczekuj(self.sesja(modyfikuj_model=self.mm({'a': 0x0F}, {'RESET_OSTATNI': lambda x: 0x0F})),
                         'ODRZUCONE', r'status potwierdzajacy == 0')
        self.assertTrue(any('przedwczesne zwolnienie' in x for x in w['odrzucenia']), 'niezerowy nie autoryzuje')

    def test_potwierdzenie_sprzeczne(self):
        self.oczekuj(self.sesja(modyfikuj_model=self.mm({'c': 1})), 'ODRZUCONE', r'potwierdzenie = ostatni odczyt')
        self.oczekuj(self.sesja(modyfikuj_model=self.mm({}, {'RESET_OSTATNI': lambda x: 0x0F})), 'ODRZUCONE',
                     r'potwierdzenie = ostatni odczyt')

    def test_zwolnienie_przed_potwierdzeniem(self):
        self.oczekuj(self.sesja(mut={'g5_zwolnij_po_zadaniu': True}), 'ODRZUCONE',
                     r'przed potwierdzeniem resetu|przedwczesne')


# ================================================================================================ sciezka B
class TestSciezkaB(Baza):
    def sesja_b(self, ra=None, slowa=None, przepisz=None):
        kw, st = FG.sciezka_b(SW, ra, slowa)
        return self.sesja(kw=kw, stosy=st, przepisz=przepisz)

    def test_pelna_sesja_sciezka_b(self):
        w = self.oczekuj(self.sesja_b(), 'AKCEPTACJA-TESTOWA')
        self.assertEqual(w['tryb'], 'syntetyczny')
        self.assertEqual(w['obowiazkowe'], {'G3': True, 'G5': True})
        sp = '\n'.join(w['spelnione'])
        for p in GN.PUNKTY:
            self.assertRegex(sp, rf'{re.escape(p)}: kontekst obserwacji B \(B: .*K1 ra-1 == ra, K2 granice wywolan '
                                 r'zweryfikowane; K4/K5: 1 stron stosu przetlumaczonych')
        d = json.loads((self.kat / 'dowody.json').read_text())
        for o in d['obserwacje']:
            self.assertEqual(o['status'], 'PRZECHWYCONY')
            self.assertEqual(int(AW.rejestry_ogolne(o['rejestry_surowe'])['RIP']), SW.sym['hpet_ret'])
            b = (self.kat / o['stos']['plik']).read_bytes()
            self.assertEqual(struct.unpack_from('<Q', b, 0)[0], SW.sym['ns_ra'])          # genuine return addresses
            self.assertIn(struct.unpack_from('<Q', b, 8)[0], (SW.sym['okno_ra1'], SW.sym['okno_ra2']))
            self.assertFalse({'vm_nieruchoma', 'kontekst_ok', 'rip_powrot_do_okna'} & set(o))

    def test_obcy_wolajacy(self):
        s = SW.sym
        w = self.sesja_b(slowa={3: [s['ns_ra'], s['obcy_ra'], 0x1111, 0x2222, s['czas_monotoniczny_ns'], 0,
                                    s['okno_ra2']]})
        self.assertIn(w['decyzja'], ('NIEKOMPLETNE', 'ODRZUCONE'))
        self.assertTrue(any(re.search(r'G3-potwierdzenie: kontekst obserwacji B', x) for x in w['odrzucenia'] + w['braki']))
        self.assertFalse(any(x.startswith('G3-potwierdzenie: kontekst obserwacji') for x in w['spelnione']))
        self.assertIsNot(w['obowiazkowe']['G3'], True)

    def test_adres_powrotu_wewnatrz_instrukcji(self):
        w = self.sesja_b(ra={2: SW.sym['okno_pulapka']})
        self.assertIn(w['decyzja'], ('NIEKOMPLETNE', 'ODRZUCONE'))
        self.assertTrue(any(re.search(r'G2-modeset: kontekst obserwacji B', x) for x in w['odrzucenia'] + w['braki']))
        self.assertFalse(any(x.startswith('G2-modeset: kontekst obserwacji') for x in w['spelnione']))

    def test_zla_translacja_stosu(self):
        def f(d):
            s = d['obserwacje'][4]['stos']['strony'][0]
            s['pa'] = hex(int(s['pa'], 16) + 0x1000)
        self.oczekuj(self.sesja_b(przepisz=f), 'ODRZUCONE', r'WZ-wycofanie: kontekst obserwacji B.*K5')

    def test_stos_innej_obserwacji(self):
        def f(d):
            d['obserwacje'][2]['stos'] = d['obserwacje'][1]['stos']
        self.oczekuj(self.sesja_b(przepisz=f), 'ODRZUCONE', r'G2-modeset: kontekst obserwacji')


# ================================================================================================ M11
class TestM11(Baza):
    @staticmethod
    def kolejnosc(q):
        """Polecenia adaptera w kazdej obserwacji (od stop do cont)."""
        obs, biez = [], None
        for _, n, a in q.dziennik:
            if n == 'stop':
                biez = []
            if biez is not None:
                biez.append(a.get('command-line', n) if n == 'human-monitor-command' else n)
            if n == 'cont':
                obs.append(biez)
                biez = None
        return obs

    def test_drugi_odczyt_zmieniony(self):
        zm = lambda s: s.replace('RAX=0000000000000000', 'RAX=0000000000000001', 1)  # noqa: E731 poprawny format
        w = self.oczekuj(self.sesja(drugie_rejestry={2: zm}), 'ODRZUCONE', r'G2-modeset: VM wstrzymana i nieruchoma')
        d = json.loads((self.kat / 'dowody.json').read_text())
        o = d['obserwacje'][2]
        self.assertIn('RAX=0000000000000000', o['rejestry_surowe'])
        self.assertIn('RAX=0000000000000001', o['rejestry_surowe_po'])        # adapter zachowuje OBA rozne odczyty
        self.assertNotEqual(o['rejestry_surowe'], o['rejestry_surowe_po'])
        for j in (0, 1, 3, 4, 5, 6):
            self.assertEqual(d['obserwacje'][j]['rejestry_surowe'], d['obserwacje'][j]['rejestry_surowe_po'])
        self.assertFalse(any(x.startswith('G2-modeset: VM wstrzymana i nieruchoma') for x in w['spelnione']))
        self.sprawdz_wywolania()

    def test_drugi_odczyt_niezmieniony(self):
        self.oczekuj(self.sesja(), 'AKCEPTACJA-TESTOWA')
        self.sprawdz_wywolania()

    def sprawdz_wywolania(self):
        self.assertEqual(self.q.odczyty_rej, {i: 2 for i in range(len(GN.PUNKTY))})
        for k in self.kolejnosc(self.q):
            self.assertEqual(k[:3], ['stop', 'query-status', 'info registers'])
            self.assertEqual(k[-3:], ['info registers', 'query-status', 'cont'])
            self.assertEqual(k.count('info registers'), 2)
            self.assertLess(k.index('pmemsave'), len(k) - 3, 'drugi odczyt po odczytach pamieci')


if __name__ == '__main__':
    unittest.main(verbosity=2)
