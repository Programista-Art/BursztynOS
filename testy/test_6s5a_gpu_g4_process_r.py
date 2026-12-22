#!/usr/bin/env python3
"""6-S.5a-GPU-G4-PROCESS-R: rzeczywista weryfikacja tożsamości procesu (procedura_gpu_g4_native_6s5a.tozsamosc_procesu,
Host.diagnoza_procesu, Host.proces) na nieszkodliwych lokalnych procesach pomocniczych. Bez atrap implementacji
weryfikacji, bez QEMU: plik QEMU jest wyłącznie oczekiwaną ścieżką (stat), nigdy nie jest wykonywany."""
import errno
import os
import pathlib
import subprocess
import sys
import time
import unittest

TU = pathlib.Path(__file__).resolve()
sys.path.insert(0, str(TU.parents[1] / 'narzedzia/brb'))
import procedura_gpu_g4_native_6s5a as N  # noqa: E402

# Mutacje wybieralne wyłącznie w uprzęży offline (jak w test_6s5a_gpu_g4_native_prep.py).
if os.environ.get('G4_NATIVE_MUTANT'):
    import importlib.util
    spec = importlib.util.spec_from_file_location('mutant_g4_native', os.environ['G4_NATIVE_MUTANT'])
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.TU, mod.ROOT = N.TU, N.ROOT
    N = mod

PY = os.path.realpath(sys.executable)
WARUNKI = set(N.WARUNKI_PROCESU)


def czekaj_stan(pid, stany, limit=5.0):
    t = time.monotonic() + limit
    while time.monotonic() < t:
        try:
            if N._stat(pid)['stan'] in stany:
                return True
        except OSError:
            return False
        time.sleep(0.01)
    return False


class Baza(unittest.TestCase):
    def setUp(self):
        self.procesy = []

    def tearDown(self):
        for p in self.procesy:
            if p.poll() is None:
                p.kill()
            p.wait()

    def pomocnik(self, kod='import time; time.sleep(30)'):
        argv = [sys.executable, '-I', '-B', '-c', kod]
        p = subprocess.Popen(argv, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.procesy.append(p)
        return p, argv

    def oczekiwania(self, **zm):
        o = dict(exe=PY, cgroup=N.U.cgroup_abs('self'), rodzic=os.getpid(),
                 nie_wczesniej_niz=N.U.S.czas_startu(os.getpid()))
        o.update(zm)
        return o

    def diag(self, pid, argv, **zm):
        o = self.oczekiwania(**zm)
        return N.tozsamosc_procesu(pid, o['exe'], argv, o['cgroup'], o['rodzic'], o['nie_wczesniej_niz'])


class TestFunkcja(Baza):
    def test_zgodny(self):
        p, argv = self.pomocnik()
        d = self.diag(p.pid, argv)
        self.assertEqual((d['wynik'], d['proces']), ('ZGODNY', 'ZYWY'), d)
        self.assertEqual(d['warunki'], dict.fromkeys(WARUNKI, 'ZGODNY'))
        self.assertEqual(d['niespelnione'], {})
        self.assertEqual(d['odczyty']['cmdline']['wartosc'], argv)
        self.assertTrue(d['odczyty']['exe']['ten_sam_plik_co_oczekiwany'])

    def test_exe_niezgodny(self):
        p, argv = self.pomocnik()
        d = self.diag(p.pid, argv, exe=N.QEMU)
        self.assertEqual((d['wynik'], d['proces'], d['niespelnione']), ('NIEZGODNY', 'ZYWY', {'exe': 'NIEZGODNY'}))
        self.assertEqual(d['odczyty']['exe']['wartosc'], PY)
        self.assertFalse(d['odczyty']['exe']['ten_sam_plik_co_oczekiwany'])

    def test_cmdline_niezgodny(self):
        p, argv = self.pomocnik()
        d = self.diag(p.pid, [*argv[:-1], 'import time; time.sleep(31)'])
        self.assertEqual(d['niespelnione'], {'cmdline': 'NIEZGODNY'})
        self.assertEqual(d['wynik'], 'NIEZGODNY')

    def test_cmdline_bez_argumentu(self):
        p, argv = self.pomocnik()
        self.assertEqual(self.diag(p.pid, argv[:-1])['niespelnione'], {'cmdline': 'NIEZGODNY'})

    def test_cgroup_niezgodny(self):
        p, argv = self.pomocnik()
        inna = str(pathlib.Path(N.U.cgroup_abs('self')).parent)
        d = self.diag(p.pid, argv, cgroup=inna)
        self.assertEqual((d['wynik'], d['niespelnione']), ('NIEZGODNY', {'cgroup': 'NIEZGODNY'}))
        self.assertEqual(d['odczyty']['cgroup']['wartosc'], N.U.cgroup_abs('self'))

    def test_cgroup_bez_oczekiwania(self):
        p, argv = self.pomocnik()
        d = self.diag(p.pid, argv, cgroup=None)
        self.assertEqual((d['wynik'], d['niespelnione']), ('BRAK-DOWODU', {'cgroup': 'BRAK-DOWODU'}))

    def test_start_bez_oczekiwania(self):
        p, argv = self.pomocnik()
        self.assertEqual(self.diag(p.pid, argv, nie_wczesniej_niz=None)['niespelnione'], {'start': 'BRAK-DOWODU'})

    def test_proces_zakonczony_zombie(self):
        p, argv = self.pomocnik('pass')
        self.assertTrue(czekaj_stan(p.pid, 'Z'))
        d = self.diag(p.pid, argv)
        self.assertEqual((d['wynik'], d['proces']), ('ZAKONCZONY', 'ZAKONCZONY'))
        self.assertEqual(d['odczyty']['exe']['errno'], errno.ENOENT)
        self.assertEqual(d['warunki']['exe'], 'BLAD-ODCZYTU')
        self.assertEqual(d['warunki']['cmdline'], 'BRAK-DOWODU')

    def test_proces_zakonczony_zebrany(self):
        p, argv = self.pomocnik('pass')
        p.wait()
        d = self.diag(p.pid, argv)
        self.assertEqual((d['wynik'], d['proces']), ('ZAKONCZONY', 'ZAKONCZONY'))
        self.assertEqual(d['stat_przed']['stan'], 'BLAD-ODCZYTU')
        self.assertTrue(all(d['warunki'][n] != 'ZGODNY' for n in ('exe', 'cmdline', 'start')))

    def test_niedostepne_informacje(self):
        # PID 1 (menedżer systemu, inny użytkownik): odczyt pliku wykonywalnego odmawiany przez jądro.
        st = N._stat(1)
        cmd = pathlib.Path('/proc/1/cmdline').read_bytes().rstrip(b'\0').decode('utf-8', 'surrogateescape').split('\0')
        d = N.tozsamosc_procesu(1, '/usr/lib/systemd/systemd', cmd, N._cgroup(1), 0, st['start'])
        self.assertEqual(d['odczyty']['exe']['errno'], errno.EACCES)
        self.assertEqual((d['wynik'], d['proces'], d['niespelnione']), ('BLAD-ODCZYTU', 'ZYWY', {'exe': 'BLAD-ODCZYTU'}))

    def test_obca_grupa_zasobow(self):
        st = N._stat(1)
        cmd = pathlib.Path('/proc/1/cmdline').read_bytes().rstrip(b'\0').decode('utf-8', 'surrogateescape').split('\0')
        d = N.tozsamosc_procesu(1, '/usr/lib/systemd/systemd', cmd, N.U.cgroup_abs('self'), 0, st['start'])
        self.assertEqual(d['warunki']['cgroup'], 'NIEZGODNY')
        self.assertEqual(d['odczyty']['cgroup']['wartosc'], '/sys/fs/cgroup/init.scope')
        self.assertNotEqual(d['wynik'], 'ZGODNY')

    def test_niespojna_tozsamosc(self):
        # Proces nadrzędny: nie jest potomkiem i wystartował wcześniej (model ponownego użycia PID).
        pid = os.getppid()
        cmd = pathlib.Path(f'/proc/{pid}/cmdline').read_bytes().rstrip(b'\0').decode('utf-8', 'surrogateescape').split('\0')
        d = self.diag(pid, cmd, exe=os.readlink(f'/proc/{pid}/exe'), cgroup=N._cgroup(pid))
        self.assertEqual((d['wynik'], d['proces']), ('NIESPOJNY', 'NIESPOJNY'))
        self.assertEqual(d['warunki']['rodzic'], 'NIEZGODNY')
        self.assertEqual(d['warunki']['start'], 'NIEZGODNY')

    def test_pierwszenstwo_zakonczenia(self):
        p, argv = self.pomocnik('pass')
        p.wait()
        self.assertEqual(self.diag(p.pid, argv, exe=N.QEMU, cgroup='/inna')['wynik'], 'ZAKONCZONY')

    def test_diagnoza_niezalezna_od_kolejnosci_warunkow(self):
        p, argv = self.pomocnik()
        d = self.diag(p.pid, argv, exe=N.QEMU, cgroup='/inna')
        self.assertEqual(d['niespelnione'], {'exe': 'NIEZGODNY', 'cgroup': 'NIEZGODNY'})
        self.assertIn('exe=NIEZGODNY', N.opis_diagnozy(d))
        self.assertIn('cgroup=NIEZGODNY', N.opis_diagnozy(d))
        self.assertIn('cmdline=ZGODNY', N.opis_diagnozy(d))


class TestHost(Baza):
    """Rzeczywiste metody natywnego Host (bez podmiany) na procesie pomocniczym."""
    def test_host_diagnoza_i_odmowa(self):
        p, argv = self.pomocnik()
        h = N.Host()
        d = h.diagnoza_procesu(p, argv)
        self.assertEqual(d['oczekiwane']['exe'], N.QEMU)
        self.assertEqual(d['oczekiwane']['cgroup'], N.U.cgroup_abs('self'))
        self.assertEqual(d['niespelnione'], {'exe': 'NIEZGODNY'})
        with self.assertRaises(N.Blokada) as ex:
            h.proces(p, argv, d)
        self.assertIn('exe=NIEZGODNY', str(ex.exception))
        self.assertIn('cmdline=ZGODNY', str(ex.exception))

    def test_host_proces_wymaga_kompletu(self):
        p, argv = self.pomocnik()
        h = N.Host()
        d = h.diagnoza_procesu(p, argv)
        # Podrobiona diagnoza "ZGODNY" z niespełnionym warunkiem albo obcym PID jest odrzucana.
        for zm in ({'wynik': 'ZGODNY'}, {'wynik': 'ZGODNY', 'niespelnione': {}},
                   {'wynik': 'ZGODNY', 'niespelnione': {}, 'warunki': dict.fromkeys(WARUNKI, 'ZGODNY'), 'pid': p.pid + 1},
                   {'wynik': 'ZGODNY', 'niespelnione': {}, 'warunki': dict.fromkeys(WARUNKI, 'ZGODNY'), 'proces': 'ZAKONCZONY'}):
            with self.assertRaises(N.Blokada, msg=zm):
                h.proces(p, argv, dict(d, **zm))
        with self.assertRaises(N.Blokada):
            h.proces(p, [*argv, 'x'], dict(d, wynik='ZGODNY', niespelnione={}, warunki=dict.fromkeys(WARUNKI, 'ZGODNY')))

    def test_host_proces_zakonczony(self):
        p, argv = self.pomocnik('pass')
        p.wait()
        h = N.Host()
        d = h.diagnoza_procesu(p, argv)
        self.assertEqual(d['wynik'], 'ZAKONCZONY')
        with self.assertRaises(N.Blokada) as ex:
            h.proces(p, argv, d)
        self.assertIn('ZAKONCZONY', str(ex.exception))

    def test_host_rekord_tylko_z_pelnej_zgodnosci(self):
        # Ta sama ścieżka oceny co w Host.proces, z oczekiwanym plikiem pomocnika zamiast QEMU.
        p, argv = self.pomocnik()
        d = N.tozsamosc_procesu(p.pid, PY, argv, N.U.cgroup_abs('self'), os.getpid(), N.U.S.czas_startu(os.getpid()))
        self.assertEqual(d['wynik'], 'ZGODNY')
        h = N.Host()
        with self.assertRaises(N.Blokada):
            h.proces(p, argv, d)   # oczekiwany plik w diagnozie != QEMU: rekord natywny niemożliwy
        self.assertEqual(N.opis_diagnozy(d).split(';')[0], 'Tożsamość procesu QEMU: wynik ZGODNY, proces ZYWY')


if __name__ == '__main__':
    unittest.main(verbosity=2)
