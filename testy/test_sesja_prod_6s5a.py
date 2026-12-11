#!/usr/bin/env python3
"""6-S.5a-BOOT-SAFE-NATIVE: testy hosta adaptera sesji produkcyjnej (wylacznie atrapy - bez QEMU)."""
import json
import pathlib
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / 'narzedzia' / 'brb'))
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import sesja_prod_6s5a as P  # noqa: E402

RIP_HLT, RIP_INNY = 0x11A001, 0x11B000


def rejestry_tekst(rip=RIP_HLT, rfl=0x202, cs=0x08, cr3=0x7DB3B000):
    return (f'RAX=0000000000000000 RBX=0000000000000000\nRSP=0000000000200000\nRIP={rip:016x} RFL={rfl:08x} [------] CPL={cs & 3}\n'
            f'CS ={cs:04x} 0000000000000000 ffffffff 00af9b00\n'
            f'CR0=80010033 CR2=0000000000000000 CR3={cr3:016x} CR4=00300668\nEFER=0000000000000d01\n')


class AtrapaQmp:
    def __init__(self, seria_rejestrow, wstrzymana=True):
        self.seria = list(seria_rejestrow)       # kolejne odpowiedzi 'info registers'
        self.wstrzymana = wstrzymana
        self.log = []
        self.biegnie = True

    def polecenie(self, cmd, **kw):
        self.log.append(cmd)
        if cmd == 'stop':
            self.biegnie = not self.wstrzymana
            return {'return': {}}
        if cmd == 'cont':
            self.biegnie = True
            return {'return': {}}
        if cmd == 'query-status':
            return {'return': {'running': self.biegnie, 'status': 'running' if self.biegnie else 'paused'}}
        if cmd == 'human-monitor-command':
            t = self.seria.pop(0) if len(self.seria) > 1 else self.seria[0]
            return {'return': t}
        raise AssertionError(cmd)


class AtrapaZrodla:
    """Stan blokad per proba (lista slownikow), bajt pod RIP-1 wg mapy."""
    def __init__(self, blokady, bajty, liczniki=None):
        self.blokady, self.bajty, self.liczniki = blokady, bajty, liczniki or {}
        self._tekst = self.baza = None

    def zmienna(self, n, rozm):
        if n in P.BLOKADY:
            return struct.pack('<I', self.blokady.get(n, 0))
        return struct.pack('<Q' if rozm == 8 else '<I', self.liczniki.get(n, 0))

    def wirt(self, va, n):
        if va not in self.bajty:
            raise RuntimeError('nieczytelne')
        return bytes([self.bajty[va]])


ROZM = {**{n: 4 for n in P.BLOKADY}, **{n: 8 for n in P.LICZNIKI_PMM}}
ROZM['g_ostatnia_decyzja'] = 4


def ktx():
    k = {'commit': 'a' * 40, 'rodzaj_artefaktu': 'produkcyjny', 'instrumentacja_sha256': None, 'sesja': 's', 'punkty': [P.PUNKT_PROD]}
    return P.Kontekst(k, {'symbole': {'mapa_bitowa': 1}}, {n: 0x1000 + i for i, n in enumerate(ROZM)}, ROZM,
                      {'zweryfikowane': True}, [{'nr': 0}], 'f' * 64, 0x7DB3B000)


def migawka(niekompletne=()):
    z = {n: {'kompletne': n not in niekompletne, 'blad': 'x' if n in niekompletne else None} for n in ('tablice', 'pmm-wolne')}
    return {'meta': {}, 'obszary': {}, 'ramki': {0x1000: b'\0' * 4096}, 'zrodla': z}


class Fabryka:
    def __init__(self, sekwencja):
        self.sekwencja, self.n = sekwencja, 0

    def __call__(self, qmp, symbole, plik):
        z = self.sekwencja[min(self.n, len(self.sekwencja) - 1)]
        self.n += 1
        return z


def zapisz(m, kat):
    pathlib.Path(kat).mkdir()
    (pathlib.Path(kat) / 'manifest.json').write_text(json.dumps(sorted(m['zrodla'])))


def wczytaj(kat):
    json.loads((pathlib.Path(kat) / 'manifest.json').read_text())


HLT_OK = {RIP_HLT - 1: 0xF4, RIP_INNY - 1: 0x90}


class TestPrzechwycenie(unittest.TestCase):
    def setUp(self):
        self.t = tempfile.TemporaryDirectory()
        self.kat = pathlib.Path(self.t.name)

    def tearDown(self):
        self.t.cleanup()

    def uruchom(self, qmp, zrodla, zb=lambda z, u, d: migawka(), **kw):
        return P.przechwyc(qmp, self.kat, ktx(), Fabryka(zrodla), zbierz=zb, zapisz=zapisz, wczytaj=wczytaj,
                           pauza=lambda s: None, **kw)

    def test_spokoj_od_razu(self):
        q = AtrapaQmp([rejestry_tekst()])
        r = self.uruchom(q, [AtrapaZrodla({}, HLT_OK, {'g_zatrzymane_ramki': 0, 'g_odmowy_sanityzacji': 0})])
        self.assertEqual(r['status'], 'PRZECHWYCONY')
        self.assertEqual(len(r['proby']), 1)
        self.assertTrue((self.kat / r['migawka']).is_dir())
        self.assertEqual(r['liczniki_pmm']['g_zatrzymane_ramki'], 0)
        self.assertEqual(q.log[-1], 'cont')
        self.assertTrue((self.kat / f'punkt-00-{P.PUNKT_PROD}.json').is_file())

    def test_blokada_zajeta_potem_wolna(self):
        q = AtrapaQmp([rejestry_tekst()])
        zaj = AtrapaZrodla({'blokada_vmm': 1}, HLT_OK)
        r = self.uruchom(q, [zaj, zaj, AtrapaZrodla({}, HLT_OK)])
        self.assertEqual(r['status'], 'PRZECHWYCONY')
        self.assertEqual([p.get('wynik') for p in r['proby']], ['BRAK-SPOKOJU', 'BRAK-SPOKOJU', None])
        self.assertEqual(q.log.count('stop'), 3)
        self.assertEqual(q.log.count('cont'), 3)

    def test_nigdy_spokoj(self):
        q = AtrapaQmp([rejestry_tekst()])
        r = self.uruchom(q, [AtrapaZrodla({'blokada_pmm': 1}, HLT_OK)], maks_prob=4)
        self.assertEqual(r['status'], 'NIESPOJNY')
        self.assertNotIn('migawka', r)
        self.assertFalse(any(p.name.startswith('migawka-') for p in self.kat.iterdir()))
        self.assertEqual(q.log.count('cont'), 4)

    def test_if0_nie_jest_spokojem(self):
        q = AtrapaQmp([rejestry_tekst(rfl=0x002)])
        r = self.uruchom(q, [AtrapaZrodla({}, HLT_OK)], maks_prob=2)
        self.assertEqual(r['status'], 'NIESPOJNY')
        self.assertFalse(r['proby'][0]['spokoj']['IF=1'])

    def test_cpl0_bez_hlt_nie_jest_spokojem(self):
        q = AtrapaQmp([rejestry_tekst(rip=RIP_INNY)])
        r = self.uruchom(q, [AtrapaZrodla({}, HLT_OK)], maks_prob=2)
        self.assertEqual(r['status'], 'NIESPOJNY')

    def test_cpl3_nie_jest_spokojem(self):
        q = AtrapaQmp([rejestry_tekst(rip=0x40001000, cs=0x23)])
        r = self.uruchom(q, [AtrapaZrodla({}, {})], maks_prob=2)
        self.assertEqual(r['status'], 'NIESPOJNY')
        self.assertEqual(r['proby'][0]['spokoj_szczegoly']['CPL'], 3)

    def test_cr3_procesu_nie_jest_spokojem(self):
        q = AtrapaQmp([rejestry_tekst(cr3=0x0C9D0000)])
        r = self.uruchom(q, [AtrapaZrodla({}, HLT_OK)], maks_prob=2)
        self.assertEqual(r['status'], 'NIESPOJNY')
        self.assertFalse(r['proby'][0]['spokoj']['CR3=baza (COM1)'])

    def test_baza_z_com1(self):
        l = '[VMM] przestrzen jadra baza-cr3=0x000000007DB3B000\n'
        self.assertEqual(P.baza_z_com1('x\n' + l), 0x7DB3B000)
        self.assertIsNone(P.baza_z_com1(l + l))
        self.assertIsNone(P.baza_z_com1('[VMM] przestrzen jadra baza-cr3=0x000000007DB3B0'))
        self.assertIsNone(P.baza_z_com1(''))

    def test_rejestry_zmienione_w_trakcie(self):
        q = AtrapaQmp([rejestry_tekst(), rejestry_tekst(rip=RIP_HLT + 0x10)])
        r = self.uruchom(q, [AtrapaZrodla({}, {**HLT_OK, RIP_HLT + 0xF: 0xF4})])
        self.assertEqual(r['status'], 'NIEKOMPLETNY')
        self.assertTrue(r['migawka'].startswith('NIEKOMPLETNA-'))
        self.assertFalse(r['vm_nieruchoma_w_trakcie'])

    def test_zrodlo_niekompletne(self):
        q = AtrapaQmp([rejestry_tekst()])
        r = self.uruchom(q, [AtrapaZrodla({}, HLT_OK)], zb=lambda z, u, d: migawka(('tablice',)))
        self.assertEqual(r['status'], 'NIEKOMPLETNY')
        self.assertIn('tablice', r['zrodla_niekompletne'])

    def test_vm_nie_wstrzymana(self):
        q = AtrapaQmp([rejestry_tekst()], wstrzymana=False)
        r = self.uruchom(q, [AtrapaZrodla({}, HLT_OK)])
        self.assertEqual(r['status'], 'BLAD')
        self.assertEqual(q.log[-1], 'cont')
        self.assertEqual(len(r['proby']), 1)

    def test_blokada_zajeta_po_przechwyceniu(self):
        q = AtrapaQmp([rejestry_tekst()])
        z = AtrapaZrodla({}, HLT_OK)

        def zb(zr, u, d):
            z.blokady = {'blokada_sterty': 1}     # zmiana stanu w trakcie odczytu
            return migawka()
        r = self.uruchom(q, [z], zb=zb)
        self.assertEqual(r['status'], 'NIEKOMPLETNY')

    def test_dodatki_produkcyjne(self):
        q = AtrapaQmp([rejestry_tekst()])
        widziane = {}

        def zb(z, u, d):
            widziane.update(d)
            return migawka()
        self.uruchom(q, [AtrapaZrodla({}, HLT_OK)], zb=zb)
        self.assertIsNone(widziane['shm'])           # brak twierdzen COM1 - rekonstrukcja z surowych struktur
        self.assertEqual(widziane['artefakty']['punkt'], P.PUNKT_PROD)
        self.assertEqual(widziane['artefakty']['numer_punktu'], 0)
        self.assertEqual(widziane['tryb'], 'natywny')


class TestKontraktISymbole(unittest.TestCase):
    def test_kontrakt(self):
        ok = {'rodzaj_artefaktu': 'produkcyjny', 'instrumentacja_sha256': None, 'punkty': [P.PUNKT_PROD]}
        self.assertEqual(P.sprawdz_kontrakt_prod(ok), [])
        self.assertTrue(P.sprawdz_kontrakt_prod(dict(ok, rodzaj_artefaktu='diagnostyczny')))
        self.assertTrue(P.sprawdz_kontrakt_prod(dict(ok, punkty=['K1', P.PUNKT_PROD])))
        self.assertTrue(P.sprawdz_kontrakt_prod(dict(ok, wersja_kontraktu=2)))
        self.assertTrue(P.sprawdz_kontrakt_prod(dict(ok, instrumentacja_sha256='0' * 64)))

    def nm(self, dodatkowe=''):
        l = [f'{0x500000 + 16 * i:016x} {4:016x} b {n}' for i, n in enumerate(P.BLOKADY)]
        l += [f'{0x600000 + 16 * i:016x} {8 if n != "g_ostatnia_decyzja" else 4:016x} B {n}' for i, n in enumerate(P.LICZNIKI_PMM)]
        return '\n'.join(l) + '\n' + dodatkowe

    def test_symbole_ok(self):
        a, r, b = P.symbole_prod(self.nm())
        self.assertEqual(b, [])
        self.assertEqual(r['blokada_pmm'], 4)

    def test_symbol_diagnostyczny_odrzucony(self):
        _, _, b = P.symbole_prod(self.nm('0000000000700000 0000000000000010 T diag6s5ar4_uzbroj()\n'))
        self.assertTrue(any('diagnostyczne' in x for x in b))

    def test_symbol_niejednoznaczny(self):
        _, _, b = P.symbole_prod(self.nm('0000000000800000 0000000000000004 b inny::blokada_pmm\n'))
        self.assertTrue(any('blokada_pmm' in x for x in b))

    def test_brak_symbolu(self):
        _, _, b = P.symbole_prod('\n'.join(self.nm().splitlines()[1:]))
        self.assertTrue(any('blokada_pmm' in x for x in b))

    def test_kod_wyjscia(self):
        w = {'rozruch': 'SUKCES', 'po_przechwyceniu': 'BEZ-PORAZEK', 'przechwycenie': {'status': 'PRZECHWYCONY'},
             'iso_po': 'NIEZMIENIONE'}
        self.assertEqual(P.kod_wyjscia(dict(w)), 0)
        self.assertEqual(P.kod_wyjscia(dict(w, przechwycenie={'status': 'NIESPOJNY'})), 2)
        self.assertEqual(P.kod_wyjscia(dict(w, rozruch='PORAZKA:KRYTYCZNY BLAD')), 2)
        self.assertEqual(P.kod_wyjscia(dict(w, kvm_nieaktywne=True)), 4)


class TestCpu(unittest.TestCase):
    class Q:
        def __init__(self, qom):
            self.qom = qom

        def polecenie(self, c, **kw):
            if c == 'query-cpus-fast':
                return {'return': [{'qom-path': '/machine/unattached/device[0]'}]}
            return {'return': self.qom.get(kw['property'])}

    def test_host_phys_bits(self):
        c = P.metadane_cpu_hiperwizora(self.Q({'phys-bits': 0, 'host-phys-bits': True, 'pdpe1gb': True}),
                                       'flags : x pdpe1gb\naddress sizes : 39 bits physical, 48 bits virtual\n')
        self.assertEqual((c['maxphyaddr'], c['page1gb'], c['zweryfikowane']), (39, True, True))
        self.assertIn('NIEOBSERWOWANY', c['zrodlo'])

    def test_brak_dowodu(self):
        c = P.metadane_cpu_hiperwizora(self.Q({'phys-bits': 0, 'host-phys-bits': False, 'pdpe1gb': None}), '')
        self.assertFalse(c['zweryfikowane'])


class TestEndToEndFikstura(unittest.TestCase):
    """Prawdziwy ZrodloQMP + zbierz_migawke + zapis + wczytanie + audyt natywny (kontrakt produkcyjny) na fiksturze
    natywnej KVM-3 (fikstura_kvm3.Natywna, artefakt produkcyjny bez sekcji diag). IST zastapiona atrapa PASS (jak w
    test_aud_r_6s5a - fikstura nie modeluje IST)."""
    @classmethod
    def setUpClass(cls):
        import fikstura_kvm3 as F
        import migawka_6s5a as M
        cls.F, cls.M = F, M
        cls.N = F.Natywna(2, 20000)

    def przygotuj(self, blokady=None, rip=0x12d4aa, bajt=0xF4, rfl=0x246):
        N = self.N
        adr = {}
        for i, n in enumerate(P.BLOKADY):
            adr[n] = 0xE80000 + 0x10 * i
            N.blok(adr[n], struct.pack('<I', (blokady or {}).get(n, 0)))
        for i, n in enumerate(P.LICZNIKI_PMM):
            adr[n] = 0xE80100 + 0x10 * i
            N.blok(adr[n], struct.pack('<Q', 0) if ROZM[n] == 8 else struct.pack('<I', 0))
        N.blok(rip - 1, bytes([bajt]))
        k = N.kontrakt(punkty=(P.PUNKT_PROD,))
        ktx = P.Kontekst(k, N.u, adr, ROZM, N.cpu(), N.wej['segmenty'], 'f' * 64, N.wej['baza'])
        return ktx, N.qmp(rip=rip, rfl=rfl), k

    def test_e2e_przechwycenie_i_audyt(self):
        M = self.M
        ktx, q, k = self.przygotuj()
        with tempfile.TemporaryDirectory() as t:
            kat = pathlib.Path(t) / 'sesja'
            kat.mkdir()
            r = P.przechwyc(q, kat, ktx, M.ZrodloQMP, pauza=lambda s: None)
            self.assertEqual(r['status'], 'PRZECHWYCONY', r)
            self.assertEqual(r['zrodla_niekompletne'], {})
            m = M.wczytaj_migawke(kat / r['migawka'])
            self.assertEqual(m['meta']['artefakty']['punkt'], P.PUNKT_PROD)
            self.assertIn('spokoj', m['meta'])
            kp = pathlib.Path(t) / 'kontrakt.json'
            kp.write_text(json.dumps(k, sort_keys=True))
            kw, bk = M.wczytaj_kontrakt_tozsamosci(kp)
            self.assertEqual(bk, [])
            self.assertEqual(P.sprawdz_kontrakt_prod(kw), [])
            stara = M.ist_z_migawki
            M.ist_z_migawki = lambda m, cz, wej, w: {'werdykt': 'PASS', 'braki': [], 'kontrole': [], 'atrapa': True}
            try:
                w = M.audytuj_migawke(m, 640, 'natywny', kw, P.PUNKT_PROD, kat / r['migawka'], kp)
                w_zly = M.audytuj_migawke(m, 640, 'natywny', kw, 'K0-baza', kat / r['migawka'], kp)
            finally:
                M.ist_z_migawki = stara
            self.assertEqual(w['tozsamosc']['bledy'], [])
            self.assertEqual(w['werdykt'], 'PASS', w.get('braki'))
            self.assertEqual(w['werdykt_akceptacji'], 'PASS')
            self.assertNotIn('diag-zdarzenia', w['wymagane_zrodla'])
            self.assertEqual(w_zly['werdykt_akceptacji'], 'NIEKOMPLETNE')
            self.assertEqual(q.dziennik[-1][0], 'cont')

    def test_e2e_blokada_zajeta(self):
        M = self.M
        ktx, q, _ = self.przygotuj(blokady={'blokada_vmm': 1})
        with tempfile.TemporaryDirectory() as t:
            r = P.przechwyc(q, pathlib.Path(t), ktx, M.ZrodloQMP, pauza=lambda s: None, maks_prob=3)
            self.assertEqual(r['status'], 'NIESPOJNY')
            self.assertEqual(r['proby'][0]['spokoj_szczegoly']['blokady']['blokada_vmm'], 1)

    def test_e2e_bez_hlt(self):
        M = self.M
        ktx, q, _ = self.przygotuj(bajt=0x90)
        with tempfile.TemporaryDirectory() as t:
            r = P.przechwyc(q, pathlib.Path(t), ktx, M.ZrodloQMP, pauza=lambda s: None, maks_prob=2)
            self.assertEqual(r['status'], 'NIESPOJNY')


if __name__ == '__main__':
    unittest.main()
