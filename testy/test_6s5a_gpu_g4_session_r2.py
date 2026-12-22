#!/usr/bin/env python3
"""6-S.5a-GPU-G4-SESSION-R2-PREP: projekt kvm-gpu-f1-r2, tożsamość sesji i oczekiwanie na exec. Bez QEMU.

Tryb domyślny: unittest (rzeczywiste funkcje i nieszkodliwe procesy pomocnicze).
Tryb `nadzor NOWY_KATALOG`: rzeczywisty uruchamiacz z limitami sesji, a w jego scope rzeczywiste Host.ochrona,
Host.nadzor_zywy, Host.start_qemu i Host.diagnoza_procesu. Startowany jest wyłącznie pomocnik (kopia interpretera Pythona).
"""
import collections
import importlib.util
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import threading
import types
import unittest
from unittest.mock import patch

TU = pathlib.Path(__file__).resolve()
sys.path.insert(0, str(TU.parents[1] / 'narzedzia/brb'))
import procedura_gpu_g4_native_6s5a as N  # noqa: E402

if os.environ.get('G4_NATIVE_MUTANT'):
    spec = importlib.util.spec_from_file_location('mutant_g4_native', os.environ['G4_NATIVE_MUTANT'])
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.TU, mod.ROOT = N.TU, N.ROOT
    mod.Host.root, mod.Host.ns, mod.Host.projekt = N.Host.root, N.Host.ns, N.Host.projekt
    N = mod

OCZEKIWANY_ARG = ['-I', '-S', '-c', 'import time; time.sleep(30)']
STARTY = 40


class Pomocnik:
    """Prywatna kopia interpretera na dysku; zimny start usuwa jej strony z pamięci podręcznej (jak sha() przed QEMU)."""
    def __init__(self, kat):
        self.exe = pathlib.Path(kat).resolve() / 'pomocnik'
        shutil.copyfile(os.path.realpath(sys.executable), self.exe)
        self.exe.chmod(0o700)
        self.fd = os.open(self.exe, os.O_RDONLY)
        os.fsync(self.fd)
        self.argv = [str(self.exe), *OCZEKIWANY_ARG]

    def start(self, zimny, start=None):
        if zimny:
            os.posix_fadvise(self.fd, 0, 0, os.POSIX_FADV_DONTNEED)
        return start(self.argv, subprocess.DEVNULL) if start else subprocess.Popen(
            self.argv, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def zabij(p):
    p.kill()
    p.wait()


def oczek():
    return N.U.cgroup_abs('self'), os.getpid(), N.U.S.czas_startu(os.getpid())


class TestExec(unittest.TestCase):
    def setUp(self):
        self.t = tempfile.TemporaryDirectory(dir=N.ROOT / '.brb-build')
        self.addCleanup(self.t.cleanup)
        self.pom = Pomocnik(self.t.name)
        self.addCleanup(os.close, self.pom.fd)

    def test_zimny_start_zawsze_zgodny(self):
        czekano = 0
        for zimny in (True, False):
            for _ in range(STARTY):
                p = self.pom.start(zimny)
                try:
                    d = N.diagnoza_po_exec(p.pid, str(self.pom.exe), self.pom.argv, *oczek())
                finally:
                    zabij(p)
                self.assertEqual((d['wynik'], d['proces'], d['niespelnione']), ('ZGODNY', 'ZYWY', {}), d)
                self.assertEqual(d['oczekiwanie_exec']['stan'], 'GOTOWY')
                czekano += zimny and d['oczekiwanie_exec']['proby'] > 1
        self.assertGreater(czekano, 0, 'Okno exec nie wystąpiło: test nie sprawdza oczekiwania')

    def test_oczekiwanie_nie_zatwierdza_niezgodnosci(self):
        p = self.pom.start(True)
        try:
            cg, r, s = oczek()
            for zm, n in (((N.QEMU, self.pom.argv, cg, r, s), 'exe'), ((str(self.pom.exe), [*self.pom.argv, 'x'], cg, r, s), 'cmdline'),
                          ((str(self.pom.exe), self.pom.argv, '/inna', r, s), 'cgroup'),
                          ((str(self.pom.exe), self.pom.argv, cg, r + 1, s), 'rodzic'),
                          ((str(self.pom.exe), self.pom.argv, cg, r, 2**62), 'start')):
                d = N.diagnoza_po_exec(p.pid, *zm)
                self.assertEqual((d['oczekiwanie_exec']['stan'], d['niespelnione']), ('GOTOWY', {n: 'NIEZGODNY'}))
                self.assertNotEqual(d['wynik'], 'ZGODNY')
        finally:
            zabij(p)

    def test_trwale_pusty_wiersz_polecen(self):
        # Wątek jądra (PID 2) nigdy nie ma wiersza poleceń: limit, a potem odmowa.
        self.assertEqual(N.czekaj_na_exec(2, limit=0.05)['stan'], 'LIMIT')
        with patch.object(N, 'czekaj_na_exec', lambda pid, f=N.czekaj_na_exec: f(pid, limit=0.05)):
            d = N.diagnoza_po_exec(2, N.QEMU, ['x'], *oczek())
        self.assertEqual(d['warunki']['cmdline'], 'BRAK-DOWODU')
        self.assertNotEqual(d['wynik'], 'ZGODNY')

    def test_zakonczony(self):
        p = subprocess.Popen([sys.executable, '-c', 'pass'])
        os.waitid(os.P_PID, p.pid, os.WEXITED | os.WNOWAIT)
        d = N.diagnoza_po_exec(p.pid, os.path.realpath(sys.executable), [sys.executable, '-c', 'pass'], *oczek())
        self.assertEqual((d['oczekiwanie_exec']['stan'], d['wynik']), ('ZAKONCZONY', 'ZAKONCZONY'))
        p.wait()
        d = N.diagnoza_po_exec(p.pid, os.path.realpath(sys.executable), [sys.executable, '-c', 'pass'], *oczek())
        self.assertEqual((d['oczekiwanie_exec']['stan'], d['wynik']), ('BLAD-ODCZYTU', 'ZAKONCZONY'))

    def test_host_natywny(self):
        h = N.Host()
        for _ in range(STARTY):
            p = self.pom.start(True)
            try:
                d = h.diagnoza_procesu(p, self.pom.argv)
                self.assertEqual(d['niespelnione'], {'exe': 'NIEZGODNY'})
                with self.assertRaises(N.Blokada):
                    h.proces(p, self.pom.argv, d)
            finally:
                zabij(p)


class TestSesja(unittest.TestCase):
    def test_stale(self):
        self.assertEqual((N.SID, N.SESJE_ZUZYTE, N.F.SESJA), ('kvm-gpu-f1-r2', ('kvm-gpu-f1',), 'kvm-gpu-f1'))
        self.assertEqual(N.Host.ns, N.ROOT / '.brb-build/kvm-gpu-f1-r2')
        p = N.Procedura(N.Host())
        self.assertEqual(p.argv_runner('a')[-3:], [N.SID, '_runner', 'a'])
        self.assertEqual(p.launch('autoryzacja'), N.Host.ns / 'obciazenia/kvm-gpu-f1-r2.autoryzacja.json')

    def test_host_na_przestrzeni_historycznej(self):
        h = N.Host()
        h.ns = N.ROOT / '.brb-build/kvm-gpu-f1'
        with self.assertRaises(N.Blokada):
            N.Procedura(h)

    def test_sesja_predykatow_przywracana(self):
        with self.assertRaises(KeyError), N.sesja_predykatow():
            self.assertEqual(N.F.SESJA, N.SID)
            raise KeyError
        self.assertEqual(N.F.SESJA, 'kvm-gpu-f1')

    def test_petla_wymaga_sesji(self):
        with self.assertRaises(TypeError):
            N.S.petla(None, None, None, None, None, None, 0, 'syntetyczny')

    def test_projekt(self):
        p = N.Host().projekt_zatwierdzony()
        b = N.czytaj(N.ROOT / N.PROJEKT_BAZOWY)
        self.assertEqual({n for n in p if p[n] != b.get(n)}, {'sesja', 'baza_commit', 'projekt_bazowy'})
        self.assertEqual((p['status'], p['wykonanie'], p['autoryzacja'], p['narzedzia_commit']), ('PROJEKT', 'ZABLOKOWANE', None, None))
        self.assertEqual((p['limity'], p['argv_szablon'], p['punkty']), (N.PR.LIMITY, N.PR.SZABLON_ARGV, list(N.F.PUNKTY)))
        self.assertEqual(N.PR.sprawdz(b, N.ROOT)['decyzja'], 'PROJEKT-ZGODNY')
        for v in p['artefakty'].values():
            self.assertEqual(N.sha(N.ROOT / v['plik']), v['sha256'])
        pr = N.Procedura(N.Host())
        pr.art = {n: N.ROOT / v['plik'] for n, v in p['artefakty'].items()}
        self.assertIn(f'unix:{N.Host.ns}/sesja/qmp.sock,server=on,wait=off', pr.argv_qemu())

    def test_projekt_zmieniony(self):
        oryg = N.czytaj(N.Host.projekt)
        for f in (lambda d: d['limity'].update(MemoryMax='4G'), lambda d: d['punkty'].pop(), lambda d: d.update(sesja='kvm-gpu-f1'),
                  lambda d: d['artefakty']['iso'].update(sha256='0' * 64), lambda d: d.update(autoryzacja='X')):
            with tempfile.TemporaryDirectory(dir=N.ROOT / '.brb-build') as t:
                d = json.loads(json.dumps(oryg))
                f(d)
                h = N.Host()
                h.projekt = pathlib.Path(t) / 'p.json'
                N.zapisz(h.projekt, d)
                with self.assertRaises(N.Blokada):
                    h.projekt_zatwierdzony()
                # Również wtedy, gdy przypięty skrót zostałby podmieniony razem z projektem.
                with patch.object(N, 'SHA_PROJEKT', N.sha(h.projekt)), self.assertRaisesRegex(N.Blokada, 'poza tożsamością sesji'):
                    h.projekt_zatwierdzony()


ID_PROBY = 'g4r2-proba-nadzoru'


def zastepstwo(kat):
    """Minimalny odpowiednik Procedura dla Host.ochrona: te same ścieżki launch, inny katalog i polecenie runnera."""
    return types.SimpleNamespace(ns=kat, obc=kat / 'obciazenia', launch=lambda n: kat / f'obciazenia/{ID_PROBY}.{n}.json',
                                 argv_runner=lambda nonce: [*N.PY, str(TU), '_nadzor-runner', str(kat), nonce])


def nadzor(kat):
    kat = pathlib.Path(kat).absolute()
    kat.mkdir(parents=True)
    p = zastepstwo(kat)
    p.obc.mkdir()
    nonce = os.urandom(16).hex()
    N.zapisz(kat / 'ZUZYTA.json', {'proba': ID_PROBY, 'nonce': nonce, 'opis': 'Dane testowe, nie jest to zgoda ani zużycie sesji'})
    # To samo polecenie uruchamiacza co w sesji, z innym id, katalogiem i runnerem próby.
    argv = N.Procedura.argv_launcher(types.SimpleNamespace(obc=p.obc, argv_runner=p.argv_runner), nonce)
    argv[argv.index('--id') + 1] = ID_PROBY
    return subprocess.run(argv, cwd=N.ROOT, stdin=subprocess.DEVNULL, env=N.Host().srodowisko()).returncode


def nadzor_runner(kat, nonce):
    kat = pathlib.Path(kat)
    N.SID = ID_PROBY                  # Tylko w tym procesie próby: id uruchamiacza próby zamiast id sesji.
    h, p = N.Host(), zastepstwo(kat)
    ochrona = h.ochrona(p)
    h.nadzor_zywy(p, ochrona)
    pom = Pomocnik(kat)
    wyn = {'ochrona': ochrona, 'pid_runnera': os.getpid(), 'przebiegi': {}}
    timer = threading.Timer(300, os._exit, (9,))     # Wątek poboczny jak w runnerze sesji.
    timer.daemon = True
    timer.start()
    for zimny in (True, False):
        for nazwa in ('tozsamosc_procesu', 'diagnoza_po_exec', 'Host.diagnoza_procesu'):
            c, maks = collections.Counter(), 0.0
            for _ in range(STARTY):
                proc = pom.start(zimny, h.start_qemu)       # Rzeczywisty Host.start_qemu z argv pomocnika.
                try:
                    d = h.diagnoza_procesu(proc, pom.argv) if nazwa.startswith('Host') else \
                        getattr(N, nazwa)(proc.pid, str(pom.exe), pom.argv, *oczek())
                finally:
                    zabij(proc)
                c[json.dumps([d['wynik'], d['niespelnione']])] += 1
                maks = max(maks, d.get('oczekiwanie_exec', {}).get('czas_s', 0))
            wyn['przebiegi'][f"{'zimny' if zimny else 'goracy'}/{nazwa}"] = {'wyniki': c, 'maks_oczekiwanie_s': maks}
    timer.cancel()
    pelny = {json.dumps(['ZGODNY', {}]): STARTY}
    tylko_exe = {json.dumps(['NIEZGODNY', {'exe': 'NIEZGODNY'}]): STARTY}
    ok = all(wyn['przebiegi'][f'{z}/diagnoza_po_exec']['wyniki'] == pelny and
             wyn['przebiegi'][f'{z}/Host.diagnoza_procesu']['wyniki'] == tylko_exe for z in ('zimny', 'goracy'))
    N.zapisz(kat / 'wynik.json', dict(wyn, zgodny=ok))
    print(json.dumps(wyn['przebiegi'], ensure_ascii=False, indent=1), 'ZGODNY' if ok else 'NIEZGODNY')
    return 0 if ok else 1


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'nadzor':
        sys.exit(nadzor(sys.argv[2]))
    if len(sys.argv) == 4 and sys.argv[1] == '_nadzor-runner':
        sys.exit(nadzor_runner(*sys.argv[2:]))
    unittest.main(verbosity=2)
