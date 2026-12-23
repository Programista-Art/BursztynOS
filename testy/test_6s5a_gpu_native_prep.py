#!/usr/bin/env python3
"""6-S.5a-GPU-NATIVE-PREP: celowane testy hosta (bez QEMU).

1. Zgodnosc naglowka nakladki (diag6s5ag_wspolne.h, diag6s5ag_kernel.inc) z polityka gpu_natywne_6s5a.py.
2. Latka zastosuj_latke_g.py na kopii plikow HEAD: kazda kotwica raz, usuniete linie produkcji wylacznie w
   udokumentowanych miejscach zastapien, odmowa ponownego nalozenia i repozytorium git; haki bez zapisow do sterownika.
3. Polityka na SYNTETYCZNYCH dossier (model idealnego przebiegu GPU1 + mutacje): sukces, odrzucenie przez urzadzenie,
   nierozstrzygniecie, brak dowodu, dowod sprzeczny, zly resource_id, przedwczesne zwolnienie, zle potwierdzenie
   resetu, ponowne uzycie przy retencji, dowody innej sesji, fallback VGA, twierdzenie PMM != bitmapa, kontrakt PROJEKT.
   Wartosci logiczne adaptera (np. 'rip_powrot_do_okna') nie sa przyjmowane bez dowodu.

6-S.5a-GPU-NATIVE-ADAPTER (polityka v2, minimalna adaptacja, ta sama liczba testow): dossier w wersji 2 z SUROWYMI
odpowiedziami QMP w kazdej obserwacji (fikstura_gpu_6s5a.surowe_qmp) zamiast splaszczonego 'qemu'; predykat GPU
oceniany przez GN.decyduj_predykat (wynik PREDYKAT-SPELNIONY - nigdy AKCEPTACJA-NATYWNA z dossier syntetycznego);
testy kontraktu - GN.decyduj w trybie natywnym; testy pol logicznych adaptera - GN.decyduj w trybie syntetycznym
(dossier bez surowych rejestrow / stosu / migawki = NIEKOMPLETNE). Integracja z adapterem:
test_6s5a_gpu_native_adapter.py.

6-S.5a-GPU-NATIVE-FINAL (polityka v3, rekord wersja 2, minimalna adaptacja, ta sama liczba testow): Model zapisuje
zakonczenie controlq kazdego polecenia (used_len, deskryptor, kontrakt dlugosci, zlecona tozsamosc, surowy naglowek
DMA) i rzeczywisty status resetu; koder rekordu w ukladzie wersji 2 (zdarzenie 96 B); lista udokumentowanych
zastapien linii produkcji obejmuje kotwice petli potwierdzenia resetu (jedyny odczyt statusu w zmiennej).
Nowe przypadki: test_6s5a_gpu_native_final.py.
"""
import copy
import hashlib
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
sys.path.insert(0, str(KORZEN / 'narzedzia' / 'brb'))
sys.path.insert(0, str(KORZEN / 'narzedzia' / 'fixtures' / 'diag6s5a_g'))
sys.path.insert(0, str(KORZEN / 'testy'))
import fikstura_gpu_6s5a as FG  # noqa: E402
import gpu_natywne_6s5a as GN  # noqa: E402
import awaryjne_6s5a as AW  # noqa: E402
import zastosuj_latke_g as LG  # noqa: E402

NAK = KORZEN / 'narzedzia' / 'fixtures' / 'diag6s5a_g'


# ================================================================================================ 1. naglowek
class TestNaglowek(unittest.TestCase):
    def test_stale_i_enumy(self):
        h = (NAK / 'diag6s5ag_wspolne.h').read_text()
        stala = lambda n: int(re.search(rf'#define {n} (0x[0-9A-Fa-f]+|\d+)', h).group(1), 0)  # noqa: E731
        self.assertEqual(stala('DIAG6S5AG_MAGIA'), GN.MAGIA)
        self.assertEqual(stala('DIAG6S5AG_WERSJA'), GN.WERSJA)
        self.assertEqual(stala('DIAG6S5AG_SLOW'), GN.SLOW)
        self.assertEqual(stala('DIAG6S5AG_ZDARZEN'), GN.ZDARZEN)
        self.assertEqual(stala('DIAG6S5AG_ZAKRESOW'), GN.ZAKRESOW)
        self.assertEqual(stala('DIAG6S5AG_PUNKTOW'), len(GN.PUNKTY))
        self.assertEqual(stala('DIAG6S5AG_W_PRAWDA'), GN.W_PRAWDA)
        zd = {m[0]: int(m[1]) for m in re.findall(r'\bZD_([A-Z_]+) = (\d+)', h)}
        self.assertEqual(zd, GN.ZD)
        g = {m[0]: int(m[1]) for m in re.findall(r'\bG_([A-Z0-9_]+) = (\d+)', h)}
        self.assertEqual(g, GN.G)
        self.assertEqual(len(GN.MAGIA.to_bytes(8, 'little')), 8)
        self.assertEqual(GN.MAGIA.to_bytes(8, 'little'), b'GPUPREP1')

    def test_punkty_jadra(self):
        k = (NAK / 'diag6s5ag_kernel.inc').read_text()
        m = re.search(r'PUNKTY\[DIAG6S5AG_PUNKTOW\] = \{(.*?)\};', k, re.S)
        self.assertEqual(re.findall(r'"([^"]+)"', m.group(1)), GN.PUNKTY)

    def test_haki_tylko_zapisuja_rekord(self):
        t = (NAK / 'diag6s5ag_virtio_gpu.inc').read_text()
        kod = re.sub(r'/\*.*?\*/', '', t, flags=re.S)
        kod = re.sub(r'//[^\n]*', '', kod)
        self.assertIsNone(re.search(r'drv\s*->', kod), 'hak nie moze dotykac sterownika')
        for zak in ('virtio_pci_', 'virtqueue_', 'Pmm', 'bufor_grafiki', 'gpu_fb_', 'kfree', 'kmalloc', 'set_status'):
            self.assertNotIn(zak, kod, f'hak nie moze wywolywac {zak}')
        # jedyny cel zapisu: g_diag6s5ag_dowod (D.), zdarzenie (z->/z.), zakres (o.) i lokalny wskaznik kursora
        for l in kod.splitlines():
            m = re.match(r'\s*([A-Za-z_][\w\.\->\[\] +]*?)\s*=(?!=)', l)
            if m and not re.match(r'\s*(const |volatile |uint|size_t|auto |return )', l):
                self.assertRegex(m.group(1).strip(), r'^(D\.|z->|z\.|o\.|g_diag6s5ag_kursor_z|\*prostokat)',
                                 f'nieoczekiwany zapis: {l.strip()}')

    def test_sterownik_tylko_produkcyjne_funkcje(self):
        k = (NAK / 'diag6s5ag_kernel.inc').read_text()
        k = re.sub(r'//[^\n]*', '', re.sub(r'/\*.*?\*/', '', k, flags=re.S))
        wyw = set(re.findall(r'\b(virtio_gpu_\w+)\s*\(', k))
        self.assertEqual(wyw, {'virtio_gpu_render_test_pattern', 'virtio_gpu_cursor_set_shape', 'virtio_gpu_cursor_move',
                               'virtio_gpu_setup_framebuffer', 'virtio_gpu_free_stale_resource',
                               'virtio_gpu_rollback_modeset', 'virtio_gpu_reset', 'virtio_gpu_init'})
        h = (KORZEN / 'sterowniki' / 'virtio' / 'virtio_gpu.h').read_text()
        for f in wyw:
            self.assertRegex(h, rf'\b{f}\s*\(', f'{f} musi byc publicznym API produkcji')


# ================================================================================================ 2. latka
class TestLatka(unittest.TestCase):
    def setUp(self):
        self.t = pathlib.Path(tempfile.mkdtemp())
        for rel in ('jadro/rdzen/kernel.cpp', 'sterowniki/virtio/virtio_gpu.cpp'):
            (self.t / rel).parent.mkdir(parents=True, exist_ok=True)
            (self.t / rel).write_bytes(subprocess.run(['git', 'show', f'HEAD:{rel}'], cwd=KORZEN, capture_output=True,
                                                      check=True).stdout)

    def tearDown(self):
        shutil.rmtree(self.t)

    def test_nalozenie_i_odmowy(self):
        przed = {rel: (self.t / rel).read_text() for rel in ('jadro/rdzen/kernel.cpp', 'sterowniki/virtio/virtio_gpu.cpp')}
        w = LG.zastosuj(self.t, 'GPU1')
        self.assertEqual(sorted(w['zmienione']), sorted(przed))
        self.assertTrue((self.t / '.diag6s5ag.json').exists())
        with self.assertRaisesRegex(ValueError, 'juz obecna'):
            LG.zastosuj(self.t, 'GPU1')
        # usuniete linie produkcji: wylacznie udokumentowane zastapienia
        dozwolone = {
            'sterowniki/virtio/virtio_gpu.cpp': {
                '    (void)frames;', '    (void)page_count;', '    return !vaddr || bufor_grafiki_zwolnij_sprawdzone(vaddr);',
                '    if (!virtio_gpu_controlq_ready_locked(drv)) return false;',
                '    return virtio_gpu_execute_locked(drv, req_len, resp_len, false, resp, expected_resp_type);',
                '    return virtio_gpu_backing_wynik_fence(w, resp, req.hdr.fence_id);',
                '        if (reap()) return true;',
                '            if (virtio_pci_get_status(drv->dev) == VIRTIO_STATUS_RESET) {'},
            'jadro/rdzen/kernel.cpp': set()}
        for rel, s in przed.items():
            po = (self.t / rel).read_text().splitlines()
            usuniete = {l for l in s.splitlines() if l not in set(po)}
            self.assertLessEqual(usuniete, dozwolone[rel], f'{rel}: usuniete {usuniete - dozwolone[rel]}')
        k = (self.t / 'jadro/rdzen/kernel.cpp').read_text()
        self.assertLess(k.index('diag6s5ag_wspolne.h'), k.index('diag6s5ag_kernel.inc'), 'naglowek przed nakladka')
        self.assertIn('Diag6s5aG::przebieg(gpu_drv, tryb_testowy);', k)

    def test_kotwica_niejednoznaczna_bez_zmian(self):
        p = self.t / 'sterowniki/virtio/virtio_gpu.cpp'
        p.write_text(p.read_text() + '\n#define gpu_klog klog_serial\n')
        przed = (self.t / 'jadro/rdzen/kernel.cpp').read_bytes()
        with self.assertRaisesRegex(ValueError, 'wystepuje 2 razy'):
            LG.zastosuj(self.t, 'GPU1')
        self.assertEqual((self.t / 'jadro/rdzen/kernel.cpp').read_bytes(), przed, 'brak zapisu przy bledzie kotwicy')

    def test_odmowa_repozytorium(self):
        (self.t / '.git').mkdir()
        with self.assertRaisesRegex(ValueError, 'repozytorium git'):
            LG.zastosuj(self.t, 'GPU1')


# ================================================================================================ 3. polityka
POLA = {}
for i, n in enumerate(GN.POLA_GPU):
    POLA[f'gpu_{n}'], POLA[f'gpu_{n}_n'] = 8 * i, 8
POLA['gpu_backing_zatrzymane'] = 8 * len(GN.POLA_GPU)
POLA['gpu_backing_maks'], POLA['gb_rozmiar'] = 4, 32
POLA['gpu_rozmiar'] = POLA['gpu_backing_zatrzymane'] + 4 * 32
for n, (o, s) in {'stan': (0, 1), 'resource_id': (4, 4), 'vaddr': (8, 8), 'pages': (16, 8)}.items():
    POLA[f'gb_{n}'], POLA[f'gb_{n}_n'] = o, s
for n, (o, s) in {'bus': (0, 1), 'slot': (1, 1), 'func': (2, 1), 'pci_vendor_id': (4, 2), 'pci_device_id': (6, 2)}.items():
    POLA[f'vd_{n}'], POLA[f'vd_{n}_n'] = o, s
POLA['vd_rozmiar'] = 16
VD_BAZA, GPU_VA, OKNO = 0xFFFF800000200000, 0xFFFFFFFF80400000, (0xFFFFFFFF80100000, 0xFFFFFFFF80100100)
DEV = VD_BAZA + 16
ROZM = {'g_diag6s5ag_dowod': GN.ROZMIAR_REKORDU, 'g_gpu_drivers': POLA['gpu_rozmiar'], 'g_virtio_devices': 64,
        'mapa_bitowa': AW.MAPA_BAJTY, 'mapa_dostepnosci': AW.MAPA_BAJTY, 'g_odmowy_sanityzacji': 8, 'g_zatrzymane_ramki': 8}
UKLAD = {'elf_sha256': 'e' * 64, 'uklad_sha256': 'u' * 64, 'braki': [],
         'gpu': {'kod': 1, 'pola': POLA, 'rozmiary': ROZM, 'funkcje': {'diag6s5a_okno_audytu': [hex(OKNO[0]), hex(OKNO[1])]},
                 'symbole': {'g_virtio_devices': hex(VD_BAZA), 'g_gpu_drivers': hex(GPU_VA)}}}
SESJA = 'kvm-gpu-1'
KONTRAKT = {'format': GN.FORMAT_KONTRAKTU, 'wersja': 1, 'polityka': GN.POLITYKA, 'status': 'ZATWIERDZONY',
            'scenariusz': 'GPU1', 'kod_scenariusza': 1, 'sesja': SESJA, 'punkty': GN.PUNKTY, 'tozsamosc_sha256': 't' * 64,
            'uklad_sha256': 'u' * 64, 'elf_sha256': 'e' * 64, 'polityka_sha256': AW.sha256_json(GN.polityka()),
            'narzedzia_commit': 'c' * 40, 'artefakt': GN.ARTEFAKT, 'wersja_rekordu': GN.WERSJA,   # v3: GPU1-R, rekord v2
            'rozmiar_rekordu': GN.ROZMIAR_REKORDU}
KONTRAKT['tozsamosc_sha256'] = '1' * 64
KONTRAKT['uklad_sha256'] = UKLAD['uklad_sha256'] = '2' * 64
KONTRAKT['elf_sha256'] = UKLAD['elf_sha256'] = '3' * 64


class Model:
    """Idealny przebieg GPU1 zgodny z produkcyjnym sterownikiem (kolejnosc polecen jak w virtio_gpu.cpp)."""
    def __init__(self):
        self.z, self.zk, self.p, self.migawki = [], [], [0] * GN.SLOW, []
        self.dost = bytearray(AW.MAPA_BAJTY)
        self.dost[0x200:0x2000] = b'\xff' * (0x2000 - 0x200)    # ramki zarzadzane 16 MiB..256 MiB
        self.mapa = bytearray(self.dost)
        self.nast = 0x1000000
        self.d = {n: 0 for n in GN.POLA_GPU}
        self.rek = []
        self.fence = 0
        self.odmowy = 7

    def zd(self, rodzaj, pol=0, a=0, b=0, c=0, d=0, e=0, **v2):
        self.z.append(dict({'seq': len(self.z) + 1, 'rodzaj': GN.ZD[rodzaj], 'polecenie': pol, 'a': a, 'b': b, 'c': c,
                            'd': d, 'e': e}, **{x: v2.get(x, 0) for x in 'fghij'}))
        return self.z[-1]

    def zakonczenie(self, typ, rid, flagi, typ_odp, fence, used=None):
        """Wersja 2: zakonczenie controlq jak zapisuje hak finish_completion (rzeczywiste wartosci przebiegu)."""
        ocz, dokl = GN.POLECENIA_CONTROLQ[GN.C[typ]]
        desk = GN.DL_ODPOWIEDZI[ocz]
        used = (GN.DL_ODPOWIEDZI.get(typ_odp, GN.HDR) if used is None else used)
        v = {'f': used | desk << 32, 'g': ocz | (GN.ZAK_DOKLADNA if dokl else 0) | GN.ZAK_OBSERWOWANE,
             'h': GN.C[typ] | rid << 32, 'i': flagi | typ_odp << 32, 'j': fence}
        self.p[GN.G['ODP_BUFOR']] = GN.BUFOR_ODPOWIEDZI
        self.p[GN.G['ZAKONCZEN']] += 1
        for n, x in (('ZAK_DLUGOSC', 'f'), ('ZAK_OCZEKIWANE', 'g'), ('ZAK_ZLECONE', 'h'), ('ZAK_ODP', 'i'), ('ZAK_FENCE', 'j')):
            self.p[GN.G[n]] = v[x]
        return v

    def kom(self, typ, rid=0, ok=1, d=0):
        ocz = GN.POLECENIA_CONTROLQ[GN.C[typ]][0]
        self.zd('KOMENDA', GN.C[typ], rid, ok, ocz, d, 1 if ok else 3, **self.zakonczenie(typ, rid, 0, ocz, 0))

    def backing(self, typ, rid, echo=True, przed=1, po=None, typ_odp=GN.RESP_OK_NODATA):
        self.fence += 1
        self.d['backing_fence_id'] = self.fence
        po = (przed if echo else 3) if po is None else po
        fl, fe = (GN.FLAG_FENCE if echo else 0), (self.fence if echo else 0)
        return self.zd('BACKING', GN.C[typ], rid, self.fence, fl | typ_odp << 32, fe, przed | po << 8,
                       **self.zakonczenie(typ, rid, fl, typ_odp, fe))

    def alokuj(self, strony):
        va = 0xFFFF900000000000 + self.nast
        zak = []
        for _ in range(strony):
            pa = self.nast
            n = pa >> 12
            self.mapa[n >> 3] &= ~(1 << (n & 7)) & 0xFF
            if zak and zak[-1][0] + zak[-1][1] * 4096 == pa:
                zak[-1][1] += 1
            else:
                zak.append([pa, 1])
            self.nast += 4096
        self.nast += 0x10000   # przerwa: kolejne backingi rozlaczne
        c = len(self.zk)
        self.zk += [tuple(x) for x in zak]
        self.zd('ALOKACJA', 0, va, strony, c, len(zak), strony)
        return va, [tuple(x) for x in zak]

    def zwolnij(self, rid, va, zak, strony, wynik=1):
        self.zd('ROZSTRZYGNIECIE', 0, rid, va, 1, strony, 1)
        c = len(self.zk)
        self.zk += zak
        z = self.zd('ZWOLNIENIE', 0, va, strony, c, len(zak), wynik)
        if wynik == 1:
            for pa, s in zak:
                for j in range(s):
                    n = (pa >> 12) + j
                    self.mapa[n >> 3] |= 1 << (n & 7)
            self.d['backing_licznik_zwolnione'] += 1
        return z

    def punkt(self, i):
        wolne = int.from_bytes(self.mapa, 'little').bit_count()
        self.p[GN.G['ETAP']] = i + 1
        self.p[GN.G['WOLNE0'] + i] = wolne
        self.zd('PUNKT', i, wolne)
        self.migawki.append({'p': list(self.p), 'z': copy.deepcopy(self.z), 'zk': list(self.zk), 'd': dict(self.d),
                             'rek': copy.deepcopy(self.rek), 'mapa': bytes(self.mapa), 'dost': bytes(self.dost),
                             'odmowy': self.odmowy})

    def init(self):
        d = self.d
        d.update(dev=DEV, initialized=1)
        self.kva, self.kzak = self.alokuj(4)
        self.kom('CREATE_2D', 3)
        self.backing('ATTACH', 3)
        d.update(cursor_resource_id=3, cursor_vaddr=self.kva, cursor_pages=4, cursor_ready=1)
        self.kom('GET_DISPLAY_INFO')
        self.kom('CREATE_2D', 1)
        self.f0, self.f0zak = self.alokuj(900)
        self.backing('ATTACH', 1)
        d.update(resource_id=1, fb_vaddr=self.f0, fb_pages=900, fb_width=1280, fb_height=720, initial_scanout_pending=1)

    def przebieg(self, mut=None):
        mut = mut or {}
        d, p = self.d, self.p
        self.init()
        p[GN.G['DRV']], p[GN.G['DEV']], p[GN.G['BDF']] = GPU_VA, DEV, 0 << 16 | 3 << 8 | 0
        p[GN.G['PREZENTACJA']] = p[GN.G['HPET']] = p[GN.G['W_WZORZEC_G0']] = 1
        self.kom('TRANSFER', 1)
        self.kom('SET_SCANOUT', 1, d=1280 << 32 | 720)
        d.update(scanout_set=1, initial_scanout_pending=0)
        self.kom('FLUSH', 1)
        self.punkt(0)
        p[GN.G['W_KURSOR_KSZTALT']] = p[GN.G['W_KURSOR_RUCH']] = 1
        self.zd('KURSOR', GN.C['UPDATE_CURSOR'], 3, 1)
        self.zd('KURSOR', GN.C['MOVE_CURSOR'], 0, 1)
        d['cursor_visible'] = 1
        self.punkt(1)
        # G2
        self.kom('CREATE_2D', 2)
        self.f1, self.f1zak = self.alokuj(768)
        self.backing('ATTACH', 2)
        self.kom('TRANSFER', 2)
        self.kom('SET_SCANOUT', 2, d=1024 << 32 | 768)
        self.kom('FLUSH', 2)
        d.update(old_resource_id=1, old_fb_vaddr=self.f0, old_fb_pages=900, resource_id=2, fb_vaddr=self.f1, fb_pages=768,
                 fb_width=1024, fb_height=768)
        p[GN.G['W_SETUP_G2']] = p[GN.G['W_WZORZEC_G2']] = 1
        self.punkt(2)
        # G3
        if mut.get('g3_przedwczesne'):
            self.zwolnij(1, self.f0, self.f0zak, 900)
        echo = not mut.get('g3_bez_echa')
        det_rid = 2 if mut.get('g3_zly_id') else 1
        po = mut.get('g3_po')
        przed = 2 if mut.get('g3_odrzucona') else 1
        self.backing('DETACH', det_rid, echo=echo, przed=przed, po=po,
                     typ_odp=0x1200 if mut.get('g3_odrzucona') else GN.RESP_OK_NODATA)
        self.kom('UNREF', 1)
        if mut.get('g3_zatrzymaj'):
            self.zd('ROZSTRZYGNIECIE', 0, 1, self.f0, 0, 900, 1)
            self.rek.append({'stan': 1, 'resource_id': 1, 'vaddr': self.f0, 'pages': 900})
            d['backing_licznik_zatrzymane'] += 1
            d['backing_zatrzymanych'] = 1
        elif not mut.get('g3_przedwczesne'):
            self.zwolnij(1, self.f0, self.f0zak, 900)
        d.update(old_resource_id=0, old_fb_vaddr=0, old_fb_pages=0)
        self.punkt(3)
        # WZ
        self.kom('CREATE_2D', 1)
        wz, wzzak = self.alokuj(469)
        self.backing('ATTACH', 1)
        self.backing('DETACH', 1)
        self.kom('UNREF', 1)
        self.zwolnij(1, wz, wzzak, 469)
        p[GN.G['W_SETUP_WZ']] = p[GN.G['W_WYCOFANIE']] = 1
        self.punkt(4)
        # G5
        self.kom('SET_SCANOUT', 0, d=0)
        self.kom('DETACH', 2)
        self.kom('UNREF', 2)
        if mut.get('g5_zwolnij_przed'):
            self.zwolnij(3, self.kva, self.kzak, 4)
        self.zd('RESET_ZADANIE', 0, DEV, 0)
        if mut.get('g5_zwolnij_po_zadaniu'):     # FINAL: zwolnienie po zadaniu, PRZED odczytem potwierdzajacym
            self.zwolnij(3, self.kva, self.kzak, 4)
        if mut.get('g5_niepotwierdzony'):
            # v2: rzeczywiste odczyty petli (ostatni niezerowy), brak potwierdzenia
            self.p[GN.G['RESET_ODCZYTY']], self.p[GN.G['RESET_OSTATNI']] = 1000, 0x0F
            self.zd('RESET_NIEPOTWIERDZONY', 0, 0x0F, 0, 1000, 0, 1)
        else:
            # v2: dwa odczyty - pierwszy status 0x0F (urzadzenie jeszcze aktywne), drugi 0 (potwierdzajacy)
            self.p[GN.G['RESET_ODCZYTY']], self.p[GN.G['RESET_OSTATNI']] = 2, 0
            self.zd('RESET_POTWIERDZONY', 0, 0, 999, 2, 0, 1)
        if not mut.get('g5_zwolnij_przed') and not mut.get('g5_zwolnij_po_zadaniu'):
            self.zwolnij(3, self.kva, self.kzak, 4)
        self.zwolnij(2, self.f1, self.f1zak, 768)
        d.update({n: 0 for n in ('initialized', 'dev', 'fb_vaddr', 'fb_pages', 'cursor_vaddr', 'cursor_pages',
                                 'resource_id', 'cursor_resource_id', 'cursor_ready', 'cursor_visible', 'scanout_set',
                                 'fb_width', 'fb_height')})
        p[GN.G['W_RESET']] = 1
        self.punkt(5)
        # G5R
        self.d = d = {n: 0 for n in GN.POLA_GPU}
        self.fence = 0
        d.update(dev=DEV, initialized=1)
        k2, _ = self.alokuj(4)
        self.kom('CREATE_2D', 3)
        self.backing('ATTACH', 3)
        self.kom('GET_DISPLAY_INFO')
        self.kom('CREATE_2D', 1)
        f2, _ = self.alokuj(900)
        self.backing('ATTACH', 1)
        d.update(cursor_resource_id=3, cursor_vaddr=k2, cursor_pages=4, cursor_ready=1, resource_id=1, fb_vaddr=f2,
                 fb_pages=900, fb_width=1280, fb_height=720, initial_scanout_pending=1)
        p[GN.G['W_REINIT']] = 1
        self.punkt(6)


def bajty_rekordu(m, scen=1):
    b = bytearray(GN.ROZMIAR_REKORDU)
    struct.pack_into('<4Q', b, 0, GN.MAGIA, GN.WERSJA, scen, GN.SLOW)
    struct.pack_into(f'<{GN.SLOW}Q', b, 32, *m['p'])
    o = 32 + 8 * GN.SLOW
    struct.pack_into('<5Q', b, o, 1, len(m['z']), 0, len(m['zk']), 0)
    o += 40
    for i, z in enumerate(m['z']):
        struct.pack_into('<QII10Q', b, o + GN.ZDARZENIE * i, z['seq'], z['rodzaj'], z['polecenie'],
                         *(z.get(x, 0) for x in 'abcdefghij'))
    o += GN.ZDARZENIE * GN.ZDARZEN
    for i, (pa, s) in enumerate(m['zk']):
        struct.pack_into('<2Q', b, o + 16 * i, pa, s)
    return bytes(b)


def bajty_sterownika(d, rek):
    b = bytearray(POLA['gpu_rozmiar'])
    for n in GN.POLA_GPU:
        b[POLA[f'gpu_{n}']:POLA[f'gpu_{n}'] + 8] = d.get(n, 0).to_bytes(8, 'little')
    for j, r in enumerate(rek):
        o = POLA['gpu_backing_zatrzymane'] + 32 * j
        b[o] = r['stan']
        struct.pack_into('<I', b, o + 4, r['resource_id'])
        struct.pack_into('<QQ', b, o + 8, r['vaddr'], r['pages'])
    return bytes(b)


def bajty_urzadzen():
    b = bytearray(64)
    b[16:19] = bytes([0, 3, 0])
    struct.pack_into('<HH', b, 20, GN.VENDOR_VIRTIO, GN.DEVICE_GPU)
    return bytes(b)


def com1(dodatki=()):
    ls = ['[VIRTIO-GPU] Karta graficzna gotowa do pracy w trybie 2D.', '[6S5A-G] SONDA virtio_gpu=1',
          '[6S5A-G] SCENARIUSZ START GPU1']
    for i, p in enumerate(GN.PUNKTY):
        ls += [f'[6S5A-G] PUNKT {p} STAN scenariusz=1 etap={i + 1} zdarzen=1 cr3=0x0000000000100000',
               f'[6S5A-G] PUNKT {p} OKNO ms=4000', f'[6S5A-G] PUNKT {p} KONIEC-OKNA pauza_ms=7000']
    ls += ['[6S5A-G] SCENARIUSZ ZAKONCZONY'] + list(dodatki)
    return ('\n'.join(ls) + '\n').encode()


class Dossier:
    def __init__(self, kat, m, kontrakt=KONTRAKT):
        self.kat, self.m, self.kontrakt = pathlib.Path(kat), m, kontrakt
        self.d = {'format': GN.FORMAT_DOWODOW, 'wersja': GN.WERSJA_DOWODOW, 'scenariusz': 'GPU1', 'sesja': SESJA,
                  'tryb': 'syntetyczny', 'artefakty': {'elf_sha256': UKLAD['elf_sha256'],
                                                       'uklad_sha256': UKLAD['uklad_sha256'],
                                                       'kontrakt_sha256': AW.sha256_json(kontrakt)},
                  'koniec': {'powod': 'ZAKONCZONO-PO-OBSERWACJACH'}, 'obserwacje': []}
        self.pliki = {}

    def plik(self, rel, b):
        self.pliki[rel] = b
        return {'plik': rel, 'sha256': hashlib.sha256(b).hexdigest(), 'dlugosc': len(b)}

    def zbuduj(self, com=None, scen_rekordu=1):
        self.d['com1'] = self.plik('com1.log', com if com is not None else com1())
        for i, mg in enumerate(self.m.migawki):
            p = GN.PUNKTY[i]
            pam = {'g_diag6s5ag_dowod': bajty_rekordu(mg, scen_rekordu), 'g_gpu_drivers': bajty_sterownika(mg['d'], mg['rek']),
                   'g_virtio_devices': bajty_urzadzen(), 'mapa_bitowa': mg['mapa'], 'mapa_dostepnosci': mg['dost'],
                   'g_odmowy_sanityzacji': mg['odmowy'].to_bytes(8, 'little'), 'g_zatrzymane_ramki': (3).to_bytes(8, 'little')}
            self.d['obserwacje'].append({
                'punkt': p, 'numer': i, 'sesja': SESJA,   # v2: numeracja adaptera (od 0)
                'status': 'PRZECHWYCONY', 'vm_nieruchoma': True,
                'rejestry': {'RIP': f'{OKNO[0] + 0x20:016x}', 'RFL': '0000000000000002', 'CS': '0000000000000008',
                             'CR3': '0000000000100000', 'RSP': 'ffffffff80900f00'},
                'pamiec': {n: self.plik(f'{p}/{n}.bin', b) for n, b in pam.items()},
                'qmp': {n: self.plik(f'{p}/qmp-{n}.json', FG.bajty_json(x)) for n, x in FG.surowe_qmp(i).items()}})
        return self

    def pci(self, i, odp):
        """Surowa odpowiedz query-pci obserwacji i."""
        x = {'polecenie': 'query-pci', 'argumenty': {}, 'odpowiedz': odp}
        self.d['obserwacje'][i]['qmp']['query-pci'] = self.plik(f'{GN.PUNKTY[i]}/qmp-query-pci.json', FG.bajty_json(x))

    def zapisz(self):
        for rel, b in self.pliki.items():
            (self.kat / rel).parent.mkdir(parents=True, exist_ok=True)
            (self.kat / rel).write_bytes(b)
        (self.kat / 'dowody.json').write_text(json.dumps(self.d))
        return self


class TestPolityka(unittest.TestCase):
    def setUp(self):
        self.t = pathlib.Path(tempfile.mkdtemp())

    def tearDown(self):
        shutil.rmtree(self.t)

    def decyzja(self, mut=None, modyfikuj=None, kontrakt=KONTRAKT, com=None, scen_rekordu=1, model=None,
                tryb='predykat'):
        m = model or Model()
        if model is None:
            m.przebieg(mut)
        ds = Dossier(self.t, m, kontrakt).zbuduj(com, scen_rekordu)
        if modyfikuj:
            modyfikuj(ds)
        ds.zapisz()
        if tryb == 'predykat':
            return GN.decyduj_predykat(self.t, kontrakt, UKLAD, UKLAD['elf_sha256'])
        return GN.decyduj(self.t, kontrakt, UKLAD, UKLAD['elf_sha256'], tryb=tryb)

    def oczekuj(self, w, dec, wzorzec=None):
        self.assertEqual(w['decyzja'], dec, json.dumps({k: w[k] for k in ('odrzucenia', 'braki', 'blokady')}, indent=1,
                                                       ensure_ascii=False))
        self.assertEqual(w['kod'], GN.KODY_DECYZJI[dec])
        if wzorzec:
            self.assertTrue(any(re.search(wzorzec, x) for x in w['odrzucenia'] + w['braki'] + w['blokady']),
                            f'brak powodu {wzorzec!r}: {w["odrzucenia"] + w["braki"] + w["blokady"]}')

    # --- sukces
    def test_sukces(self):
        w = self.decyzja()
        self.oczekuj(w, 'PREDYKAT-SPELNIONY')          # v2: dossier syntetyczne nigdy nie daje AKCEPTACJA-NATYWNA
        self.assertFalse(w['natywna'])
        self.assertNotIn(False, w['obowiazkowe'].values())
        self.assertGreater(len(w['spelnione']), 100)

    # --- kontrakt
    def test_kontrakt_projekt_zablokowany(self):
        k = dict(KONTRAKT, status='PROJEKT', narzedzia_commit=None)
        self.oczekuj(self.decyzja(kontrakt=k, tryb='natywny'), 'ZABLOKOWANE', 'ZATWIERDZONY')

    def test_kontrakt_bez_commita_narzedzi(self):
        self.oczekuj(self.decyzja(kontrakt=dict(KONTRAKT, narzedzia_commit=None), tryb='natywny'), 'ZABLOKOWANE',
                     'narzedzia')

    def test_kontrakt_zla_polityka(self):
        self.oczekuj(self.decyzja(kontrakt=dict(KONTRAKT, polityka_sha256='0' * 64)), 'ZABLOKOWANE', 'polityka')

    # --- odrzucenie przez urzadzenie / nierozstrzygniecie (backing poprawnie zatrzymany = cel niewykazany)
    def test_detach_odrzucony_zatrzymany(self):
        w = self.decyzja({'g3_odrzucona': True, 'g3_zatrzymaj': True})
        self.oczekuj(w, 'ODRZUCONE', r'DETACH\(1\) z fence ODRZUCONA - porazka nieoczekiwana')
        self.assertFalse(w['obowiazkowe']['G3'])
        self.assertTrue(any('zatrzymany jako DOSTEP_MOZLIWY' in x for x in w['spelnione']), 'retencja poprawna')
        self.assertFalse(any('przedwczesne' in x or 'sprzeczny' in x for x in w['odrzucenia']), w['odrzucenia'])

    def test_detach_nierozstrzygniety_zatrzymany(self):
        w = self.decyzja({'g3_bez_echa': True, 'g3_zatrzymaj': True})
        self.oczekuj(w, 'ODRZUCONE', r'DETACH\(1\) z fence NIEROZSTRZYGNIETA - porazka nieoczekiwana')
        self.assertFalse(w['obowiazkowe']['G3'])
        self.assertTrue(any('zatrzymany jako DOSTEP_MOZLIWY' in x for x in w['spelnione']), 'retencja poprawna')
        self.assertFalse(any('przedwczesne' in x or 'sprzeczny' in x for x in w['odrzucenia']), 'zatrzymanie != zwolnienie')

    def test_detach_nierozstrzygniety_a_zwolniony(self):
        # jadro twierdzi NIEROZSTRZYGNIETA (zgodnie z odpowiedzia), ale backing mimo to zwolniony -> przedwczesne
        self.oczekuj(self.decyzja({'g3_bez_echa': True}), 'ODRZUCONE', 'przedwczesne zwolnienie')

    # --- dowod sprzeczny: jadro twierdzi POTWIERDZONA bez echa fence
    def test_sprzeczny_wynik_fence(self):
        self.oczekuj(self.decyzja({'g3_bez_echa': True, 'g3_po': 1}), 'ODRZUCONE', 'dowod sprzeczny')

    def test_sprzeczne_twierdzenie_pmm(self):
        def mod(ds):
            o = ds.d['obserwacje'][3]
            m = bytearray(ds.pliki['G3-potwierdzenie/mapa_bitowa.bin'])
            m[0x1000] ^= 1   # ramka zarzadzana zmieniona tylko w bitmapie niezaleznej
            o['pamiec']['mapa_bitowa'] = ds.plik('G3-potwierdzenie/mapa_bitowa.bin', bytes(m))
        self.oczekuj(self.decyzja(modyfikuj=mod), 'ODRZUCONE', 'pmm_pobierz_wolne_ramki')

    # --- brak dowodu
    def test_brak_pliku(self):
        def mod(ds):
            ds.d['obserwacje'][5]['pamiec']['g_gpu_drivers']['plik'] = 'nie-ma.bin'
        w = self.decyzja(modyfikuj=mod)
        self.oczekuj(w, 'NIEKOMPLETNE')
        self.assertFalse(w['obowiazkowe']['G5'])

    def test_brak_obserwacji(self):
        self.oczekuj(self.decyzja(modyfikuj=lambda ds: ds.d['obserwacje'].pop(3)), 'NIEKOMPLETNE', 'obserwacje')

    def test_plik_zmieniony(self):
        def mod(ds):
            ds.pliki['G0-init/g_gpu_drivers.bin'] = b'\0' * len(ds.pliki['G0-init/g_gpu_drivers.bin'])
        self.oczekuj(self.decyzja(modyfikuj=mod), 'NIEKOMPLETNE', 'skrot')

    def test_sam_brak_paniki_nie_jest_sukcesem(self):
        def mod(ds):
            ds.d['obserwacje'] = []
        self.oczekuj(self.decyzja(modyfikuj=mod, com=b'[VIRTIO-GPU] Karta graficzna gotowa do pracy w trybie 2D.\n'),
                     'NIEKOMPLETNE')

    def test_boolean_adaptera_bez_dowodu(self):
        def mod(ds):
            o = ds.d['obserwacje'][2]
            o['rejestry']['RIP'] = f'{OKNO[1] + 0x40:016x}'
            o['rip_powrot_do_okna'] = True     # twierdzenie adaptera bez stosu / CFI
        self.oczekuj(self.decyzja(modyfikuj=mod, tryb='syntetyczny'), 'NIEKOMPLETNE', 'sciezka powrotu|stosu')

    def test_vm_nieruchoma_brak(self):
        # v2: pole adaptera nie jest dowodem; bez surowych query-status / rejestrow przed i po = NIEKOMPLETNE
        w = self.decyzja(tryb='syntetyczny')
        self.oczekuj(w, 'NIEKOMPLETNE', 'surowe rejestry i query-status')
        self.oczekuj(self.decyzja(modyfikuj=lambda ds: ds.d['obserwacje'][1].pop('vm_nieruchoma'), tryb='syntetyczny'),
                     'NIEKOMPLETNE', 'surowe rejestry i query-status')

    # --- zly resource_id
    def test_zly_resource_id(self):
        self.oczekuj(self.decyzja({'g3_zly_id': True}), 'ODRZUCONE', 'przedwczesne zwolnienie')

    # --- przedwczesne zwolnienie
    def test_przedwczesne_zwolnienie(self):
        self.oczekuj(self.decyzja({'g3_przedwczesne': True}), 'ODRZUCONE', 'przedwczesne zwolnienie')

    # --- reset
    def test_zwolnienie_przed_potwierdzeniem_resetu(self):
        self.oczekuj(self.decyzja({'g5_zwolnij_przed': True}), 'ODRZUCONE', 'przed potwierdzeniem resetu|przedwczesne')

    def test_reset_niepotwierdzony_a_zwolnienie(self):
        self.oczekuj(self.decyzja({'g5_niepotwierdzony': True}), 'ODRZUCONE', 'przedwczesne zwolnienie')

    # --- retencja / ponowne uzycie
    def test_ponowne_uzycie_id_przy_retencji(self):
        self.oczekuj(self.decyzja({'g3_odrzucona': True, 'g3_zatrzymaj': True}), 'ODRZUCONE', 'ponowne uzycie')

    def test_rekord_terminalny_w_g5(self):
        m = Model()
        m.przebieg()
        m.migawki[5]['rek'] = [{'stan': 2, 'resource_id': 2, 'vaddr': 0x1234000, 'pages': 768}]
        m.migawki[5]['d']['backing_zatrzymanych'] = 1
        self.oczekuj(self.decyzja(model=m), 'ODRZUCONE', 'G5-reset: slot zwolniony')

    def test_ramka_zwolniona_zajeta_przez_zywy_backing(self):
        m = Model()
        m.przebieg()
        pa = m.f0zak[0][0]
        n = pa >> 12
        mp = bytearray(m.migawki[3]['mapa'])
        mp[n >> 3] &= ~(1 << (n & 7)) & 0xFF
        m.migawki[3]['mapa'] = bytes(mp)
        m.migawki[3]['p'][GN.G['WOLNE0'] + 3] -= 1
        w = self.decyzja(model=m)
        self.assertEqual(w['decyzja'], 'NIEKOMPLETNE', w['odrzucenia'])
        self.assertTrue(any('WOLNE w bitmapie' in x for x in w['braki']))

    # --- dowody innej sesji / scenariusza / artefaktu
    def test_inna_sesja(self):
        def mod(ds):
            ds.d['sesja'] = 'kvm-gpu-2'
        self.oczekuj(self.decyzja(modyfikuj=mod), 'ODRZUCONE', 'sesja')

    def test_obserwacja_innej_sesji(self):
        def mod(ds):
            ds.d['obserwacje'][4]['sesja'] = 'kvm-gpu-9'
        self.oczekuj(self.decyzja(modyfikuj=mod), 'ODRZUCONE', 'z sesji kontraktu')

    def test_com1_innego_scenariusza(self):
        self.oczekuj(self.decyzja(com=com1(['[6S5A-F] PUNKT FDMA-K0-przed STAN'])), 'ODRZUCONE', r'6S5A-F')

    def test_rekord_innego_scenariusza(self):
        self.oczekuj(self.decyzja(scen_rekordu=2), 'ODRZUCONE', 'innego scenariusza')

    def test_inny_kontrakt(self):
        def mod(ds):
            ds.d['artefakty']['kontrakt_sha256'] = '0' * 64
        self.oczekuj(self.decyzja(modyfikuj=mod), 'ODRZUCONE', 'kontraktem')

    # --- tozsamosc urzadzenia (falszywy PASS z VGA)
    def test_fallback_vga(self):
        def mod(ds):
            ds.pci(2, FG.odp_pci(dodatkowe=[FG.urzadzenie_pci(5, 0x1234, 0x1111, 0x0300, 'VGA controller')]))
        self.oczekuj(self.decyzja(modyfikuj=mod), 'ODRZUCONE', 'VGA')

    def test_brak_virtio_gpu_w_qemu(self):
        def mod(ds):
            ds.pci(0, FG.odp_pci(bez_gpu=True))
        self.oczekuj(self.decyzja(modyfikuj=mod), 'ODRZUCONE', 'virtio-gpu-pci')

    def test_brak_qemu_pci(self):
        self.oczekuj(self.decyzja(modyfikuj=lambda ds: ds.d['obserwacje'][4]['qmp'].pop('query-pci')), 'NIEKOMPLETNE',
                     'query-pci')

    # --- ciaglosc sladu
    def test_slad_przepisany(self):
        m = Model()
        m.przebieg()
        m.migawki[6]['z'][5] = dict(m.migawki[6]['z'][5], a=99)
        self.oczekuj(self.decyzja(model=m), 'ODRZUCONE', 'prefiksem')

    def test_przepelnienie_sladu(self):
        def mod(ds):
            b = bytearray(ds.pliki['G5R-reinit/g_diag6s5ag_dowod.bin'])
            struct.pack_into('<Q', b, 32 + 8 * GN.SLOW + 16, 3)
            ds.d['obserwacje'][6]['pamiec']['g_diag6s5ag_dowod'] = ds.plik('G5R-reinit/g_diag6s5ag_dowod.bin', bytes(b))
        self.oczekuj(self.decyzja(modyfikuj=mod), 'NIEKOMPLETNE', 'przepelnien')

    # --- polityka (tabela)
    def test_tabela_polityki(self):
        pol = GN.polityka()
        self.assertEqual(pol['obowiazkowe'], ['G3', 'G5'])
        self.assertEqual(pol['status'], 'PROJEKT')
        ids = [w['id'] for w in pol['warunki']]
        self.assertEqual(ids, ['G0', 'G1', 'G2', 'G3', 'G4', 'WZ', 'G5', 'G5R'])
        for w in pol['warunki']:
            for k in ('obserwacja', 'dowody', 'zrodlo', 'akceptacja', 'odrzucenie', 'niekompletne', 'scenariusz',
                      'ograniczenie'):
                self.assertTrue(w[k], f'{w["id"]}.{k}')
        self.assertEqual(sorted({c for w in pol['warunki'] for c in w['cele']} | {'L'}), sorted(GN.CELE))
        self.assertIsNone([w for w in pol['warunki'] if w['id'] == 'G4'][0]['punkt'], 'G4 poza sesja pozytywna')


if __name__ == '__main__':
    unittest.main(verbosity=2)
