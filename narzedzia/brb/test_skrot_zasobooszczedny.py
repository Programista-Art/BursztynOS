#!/usr/bin/env python3
"""Faza 8-R0-H: testy helpera skrot_zasobooszczedny na malych fiksturach syntetycznych (katalog tymczasowy).

Uzycie: SKROT_TEST_KATALOG=KATALOG python3 -I narzedzia/brb/test_skrot_zasobooszczedny.py [-v]
Najwiekszy plik: rzadki 64 MiB (0 zaalokowanych blokow poza kilkoma KiB danych). KATALOG (domyslnie katalog
tymczasowy systemu) powinien lezec na tym samym rodzaju systemu plikow co obrazy dyskow: na tmpfs posix_fadvise
DONTNEED nie zwalnia stron (pamiec wspoldzielona), wiec test pomiarowy jest tam pomijany z jawnym powodem.
"""
import errno
import hashlib
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skrot_zasobooszczedny as S  # noqa: E402

SKRYPT = Path(__file__).resolve().parent / 'skrot_zasobooszczedny.py'


def sha256sum(p):
    return subprocess.run(['sha256sum', '--', str(p)], check=True, capture_output=True, text=True).stdout.split()[0]


def deskryptory():
    return sorted(os.listdir('/proc/self/fd'))


class Fikstury(unittest.TestCase):
    def setUp(self):
        self._t = tempfile.TemporaryDirectory(prefix='skrot-8r0h-', dir=os.environ.get('SKROT_TEST_KATALOG'))
        self.d = Path(self._t.name)
        self.fd0 = deskryptory()

    def tearDown(self):
        self.assertEqual(deskryptory(), self.fd0, 'wyciek deskryptora')
        self._t.cleanup()

    def plik(self, nazwa, dane=b''):
        p = self.d / nazwa
        p.write_bytes(dane)
        return p

    def rzadki(self, nazwa, rozmiar, wstawki=()):
        p = self.d / nazwa
        with open(p, 'wb') as f:
            f.truncate(rozmiar)
            for off, dane in wstawki:
                f.seek(off)
                f.write(dane)
        return p


class TestSkrot(Fikstury):
    def test_zwykly_plik(self):
        p = self.plik('zwykly.bin', os.urandom(3 * 1024 * 1024 + 12345))
        s, st = S.sha256_pliku(p)
        self.assertEqual(s, sha256sum(p))
        self.assertEqual(st['rozmiar'], p.stat().st_size)
        self.assertEqual(st['bledy_fadvise'], [])

    def test_pusty_plik(self):
        p = self.plik('pusty.bin')
        s, st = S.sha256_pliku(p)
        self.assertEqual(s, hashlib.sha256(b'').hexdigest())
        self.assertEqual(s, sha256sum(p))
        self.assertEqual(st['rozmiar'], 0)
        self.assertEqual(S.strony_w_cache(p), (0, 0))

    def test_plik_rzadki_kazdy_bajt_logiczny(self):
        mib = 1 << 20
        wstawki = [(0, b'START'), (5 * mib + 7, os.urandom(4096)), (40 * mib - 3, b'\xff' * 9), (64 * mib - 1, b'K')]
        p = self.rzadki('rzadki.img', 64 * mib, wstawki)
        self.assertLess(p.stat().st_blocks * 512, 1 * mib, 'fikstura nie jest rzadka')
        s, st = S.sha256_pliku(p)
        self.assertEqual(st['rozmiar'], 64 * mib)
        self.assertEqual(s, sha256sum(p))
        # niezalezny model: pelna tresc logiczna z zerami w dziurach
        model = bytearray(64 * mib)
        for off, dane in wstawki:
            model[off:off + len(dane)] = dane
        self.assertEqual(s, hashlib.sha256(model).hexdigest())
        # zmiana jednego bajtu W DZIURZE (poza zaalokowanymi danymi) zmienia skrot
        with open(p, 'r+b') as f:
            f.seek(33 * mib)
            f.write(b'\x01')
        self.assertNotEqual(S.sha256_pliku(p)[0], s)

    def test_granice_bufora_i_okna(self):
        b = 4096
        for rozmiar in (1, b - 1, b, b + 1, 2 * b - 1, 2 * b, 3 * b + 7, 16 * b, 16 * b + 1):
            dane = os.urandom(rozmiar)
            p = self.plik(f'g{rozmiar}.bin', dane)
            for okno in (b, 3 * b, 1 << 20):
                with self.subTest(rozmiar=rozmiar, okno=okno):
                    s, st = S.sha256_pliku(p, bufor=b, okno=okno)
                    self.assertEqual(s, hashlib.sha256(dane).hexdigest())
                    self.assertEqual(st['rozmiar'], rozmiar)
                    # SEQUENTIAL + DONTNEED dla kazdego ukonczonego okna + koncowy DONTNEED (model niezalezny)
                    oczek, przes, zw = 1, 0, 0
                    while przes < rozmiar:
                        przes += min(b, rozmiar - przes)
                        if przes - zw >= okno:
                            oczek, zw = oczek + 1, przes
                    self.assertEqual(st['wywolania_fadvise'], oczek + 1)

    def test_bez_zwalniania_ten_sam_skrot(self):
        p = self.plik('a.bin', os.urandom(777777))
        s1, st1 = S.sha256_pliku(p)
        s2, st2 = S.sha256_pliku(p, zwalniaj=False)
        self.assertEqual(s1, s2)
        self.assertEqual(st2['wywolania_fadvise'], 0)

    def test_plik_zmieniony_inny_skrot(self):
        p = self.plik('m.bin', os.urandom(100000))
        s0 = S.sha256_pliku(p)[0]
        with open(p, 'r+b') as f:
            f.seek(54321)
            b = f.read(1)
            f.seek(54321)
            f.write(bytes([b[0] ^ 0x80]))
        self.assertNotEqual(S.sha256_pliku(p)[0], s0)
        self.assertEqual(S.sha256_pliku(p)[0], sha256sum(p))

    def test_zmiana_w_trakcie_odczytu_wykryta(self):
        p = self.plik('w.bin', os.urandom(5 * 4096))
        oryg = S._czytaj
        stan = {'n': 0}

        def czytaj(fd, buf, off):
            stan['n'] += 1
            if stan['n'] == 2:
                with open(p, 'ab') as f:
                    f.write(b'dopisane')
            return oryg(fd, buf, off)
        S._czytaj = czytaj
        try:
            with self.assertRaises(S.PlikZmienionyPodczasSkrotu):
                S.sha256_pliku(p, bufor=4096)
        finally:
            S._czytaj = oryg

    def test_zmiana_tresci_bez_zmiany_rozmiaru_w_trakcie(self):
        p = self.plik('t.bin', os.urandom(4 * 4096))
        oryg = S._czytaj
        stan = {'n': 0}

        def czytaj(fd, buf, off):
            stan['n'] += 1
            if stan['n'] == 2:
                st = os.stat(p)
                with open(p, 'r+b') as f:
                    f.write(b'X')
                os.utime(p, ns=(st.st_atime_ns, st.st_mtime_ns + 1_000_000))   # mtime zmieniony jak przy zapisie
            return oryg(fd, buf, off)
        S._czytaj = czytaj
        try:
            with self.assertRaises(S.PlikZmienionyPodczasSkrotu):
                S.sha256_pliku(p, bufor=4096)
        finally:
            S._czytaj = oryg

    def test_brak_pliku(self):
        with self.assertRaises(FileNotFoundError):
            S.sha256_pliku(self.d / 'nie-ma')

    @unittest.skipIf(os.geteuid() == 0, 'root czyta mimo praw 000')
    def test_plik_nieczytelny(self):
        p = self.plik('zakazany.bin', b'tajne')
        os.chmod(p, 0)
        try:
            with self.assertRaises(PermissionError):
                S.sha256_pliku(p)
        finally:
            os.chmod(p, 0o600)

    def test_katalog_i_fifo_odrzucone_bez_blokady(self):
        with self.assertRaises(IsADirectoryError):
            S.sha256_pliku(self.d)
        f = self.d / 'fifo'
        os.mkfifo(f)
        with self.assertRaises(ValueError):
            S.sha256_pliku(f)          # O_NONBLOCK: bez czekania na pisarza

    def test_blad_odczytu_w_trakcie_zamyka_deskryptor(self):
        p = self.plik('e.bin', os.urandom(3 * 4096))
        oryg = S._czytaj

        def czytaj(fd, buf, off):
            if off >= 4096:
                raise OSError(errno.EIO, 'symulowany blad wejscia-wyjscia')
            return oryg(fd, buf, off)
        S._czytaj = czytaj
        try:
            with self.assertRaises(OSError) as k:
                S.sha256_pliku(p, bufor=4096)
            self.assertEqual(k.exception.errno, errno.EIO)
        finally:
            S._czytaj = oryg
        # tearDown sprawdza brak wycieku deskryptora


class TestZarzadzaniePamiecia(Fikstury):
    def zepsuty_fadvise(self, ktora):
        oryg = S._fadvise
        stan = {'n': 0}

        def fad(fd, off, dl, rada):
            stan['n'] += 1
            if stan['n'] == ktora:
                raise OSError(errno.EINVAL, 'symulowany blad fadvise')
            return oryg(fd, off, dl, rada)
        return oryg, fad

    def test_blad_fadvise_tryb_scisly_przerywa(self):
        p = self.plik('f.bin', os.urandom(10 * 4096))
        for ktora in (1, 2, 4):
            oryg, fad = self.zepsuty_fadvise(ktora)
            S._fadvise = fad
            try:
                with self.subTest(ktora=ktora), self.assertRaises(S.BladZarzadzaniaPamiecia):
                    S.sha256_pliku(p, bufor=4096, okno=4096)
            finally:
                S._fadvise = oryg

    def test_blad_fadvise_tryb_tolerancyjny_raportuje(self):
        p = self.plik('f.bin', os.urandom(10 * 4096))
        oryg, fad = self.zepsuty_fadvise(2)
        S._fadvise = fad
        try:
            s, st = S.sha256_pliku(p, bufor=4096, okno=4096, toleruj_bledy_fadvise=True)
        finally:
            S._fadvise = oryg
        self.assertEqual(s, sha256sum(p))
        self.assertEqual(len(st['bledy_fadvise']), 1)
        self.assertEqual(st['bledy_fadvise'][0]['errno'], errno.EINVAL)

    def test_zwolnij_cache_blad_nie_ignorowany(self):
        p = self.plik('z.bin', b'x' * 8192)
        oryg, fad = self.zepsuty_fadvise(1)
        S._fadvise = fad
        try:
            with self.assertRaises(S.BladZarzadzaniaPamiecia):
                S.zwolnij_cache(p)
        finally:
            S._fadvise = oryg

    def system_plikow(self):
        return subprocess.run(['stat', '-f', '-c', '%T', str(self.d)], capture_output=True, text=True).stdout.strip()

    def test_pomiar_cache_po_skrocie(self):
        """Pomiar faktycznego skutku (mincore), bez zakladania, ze DONTNEED dziala."""
        fs = self.system_plikow()
        p = self.plik('c.bin', os.urandom(8 << 20))
        brudne, stron = S.strony_w_cache(p)
        S.sha256_pliku(p)
        brudne_po_helperze, _ = S.strony_w_cache(p)
        fd = os.open(p, os.O_RDONLY)
        try:
            os.fsync(fd)                     # strony czyste: dopiero wtedy DONTNEED moze je zwolnic
        finally:
            os.close(fd)
        S.sha256_pliku(p, zwalniaj=False)
        po_zwyklym, _ = S.strony_w_cache(p)
        S.sha256_pliku(p)
        po_helperze, _ = S.strony_w_cache(p)
        r = self.rzadki('r.img', 64 << 20)
        S.sha256_pliku(r, zwalniaj=False)
        rz_zwykly, rz_stron = S.strony_w_cache(r)
        S.sha256_pliku(r)
        rz_helper, _ = S.strony_w_cache(r)
        print(f'\n  [pomiar fs={fs}] 8 MiB: brudne po zapisie={brudne}/{stron}, helper na brudnych={brudne_po_helperze}, '
              f'czyste po zwyklym odczycie={po_zwyklym}, po helperze={po_helperze}; rzadki 64 MiB: zwykly='
              f'{rz_zwykly}/{rz_stron}, helper={rz_helper}', file=sys.stderr)
        self.assertEqual(stron, 2048)
        if fs == 'tmpfs':
            self.skipTest('tmpfs: DONTNEED nie zwalnia stron pamieci wspoldzielonej - pomiar niemiarodajny')
        self.assertEqual(po_zwyklym, stron, 'odczyt bez zwalniania powinien zostawic plik w cache')
        self.assertEqual(rz_zwykly, rz_stron, 'dziury pliku rzadkiego trafiaja do cache przy zwyklym odczycie')
        self.assertEqual(po_helperze, 0, 'helper: czyste strony powinny zostac zwolnione')
        self.assertEqual(rz_helper, 0)


class TestCli(Fikstury):
    def cli(self, *a):
        return subprocess.run([sys.executable, '-I', str(SKRYPT), *map(str, a)], capture_output=True, text=True)

    def test_wyjscie_jak_sha256sum(self):
        p1, p2 = self.plik('a.bin', os.urandom(5000)), self.plik('b.bin')
        r = self.cli(p1, p2)
        self.assertEqual(r.returncode, 0, r.stderr)
        oczek = subprocess.run(['sha256sum', str(p1), str(p2)], capture_output=True, text=True).stdout
        self.assertEqual(r.stdout, oczek)

    def test_brak_pliku_kod_1_i_dalsze_pliki(self):
        p = self.plik('a.bin', b'abc')
        r = self.cli(self.d / 'brak', p)
        self.assertEqual(r.returncode, 1)
        self.assertIn('FileNotFoundError', r.stderr)
        self.assertIn(sha256sum(p), r.stdout)

    def test_tylko_cache_i_zwolnij(self):
        p = self.plik('a.bin', os.urandom(1 << 20))
        r = self.cli('--tylko-zwolnij', p)
        self.assertEqual(r.returncode, 0, r.stderr)
        r = self.cli('--tylko-cache', p)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stdout.split()[1], '256')


if __name__ == '__main__':
    unittest.main()
