#!/usr/bin/env python3
"""Faza 8-R0-H: pelny SHA-256 zwyklego pliku z ograniczonym obciazeniem pamieci podrecznej plikow (page cache).

Problem: odczyt buforowany obrazu dysku 4 GiB (takze rzadkiego - dziury czytane przez read() trafiaja do page cache
jako strony zerowe) obciaza memory.current cgroup, ktora czyta plik. W scope z MemoryHigh 2816M (sesje 8-R0) albo
w scope agenta (MemoryHigh 2560M) prowadzi to do dlawienia memory.high i do przerwania przez straznik zasobow.

Rozwiazanie (bez zmiany semantyki weryfikacji):
  - KAZDY bajt logiczny pliku jest czytany read()/preadv() i podawany do SHA-256 - takze dziury plikow rzadkich
    (bez SEEK_DATA/SEEK_HOLE, bez probkowania, bez metadanych); wynik jest identyczny z `sha256sum`;
  - staly bufor (domyslnie 1 MiB), odczyt sekwencyjny (POSIX_FADV_SEQUENTIAL);
  - po kazdym ukonczonym oknie (domyslnie 16 MiB) POSIX_FADV_DONTNEED dla tego zakresu, na koncu dla reszty pliku;
    DONTNEED jest PORADA: jadro moze nie zwolnic stron zmapowanych lub brudnych - skutecznosc trzeba MIERZYC
    (strony_w_cache() przez mincore, memory.current/peak cgroup); helper tego nie zaklada;
  - blad posix_fadvise NIE jest ignorowany: domyslnie przerywa (BladZarzadzaniaPamiecia); w trybie
    toleruj_bledy_fadvise=True skrot jest liczony dalej, a bledy sa zwracane w statystykach (wywolujacy musi je
    zglosic - CLI wypisuje je na stderr i konczy kodem 3);
  - tylko zwykle pliki (S_ISREG; otwarcie O_NONBLOCK, zeby FIFO nie zablokowalo); rozmiar/mtime/i-wezel przed i po
    oraz liczba przeczytanych bajtow == st_size - inaczej PlikZmienionyPodczasSkrotu;
  - deskryptor zawsze zamykany (try/finally).
Nie zmienia pliku ani konfiguracji hosta (bez drop_caches, sudo, zmian cgroup).

Uzycie (CLI, wyjscie zgodne z sha256sum):
  skrot_zasobooszczedny.py [--bez-zwalniania] [--toleruj-bledy-fadvise] [--statystyki] PLIK...
  skrot_zasobooszczedny.py --tylko-cache PLIK...      (strony pliku w page cache: mincore, bez odczytu tresci)
  skrot_zasobooszczedny.py --tylko-zwolnij PLIK...    (POSIX_FADV_DONTNEED calego pliku, bez odczytu)
Kody wyjscia: 0 = wszystko OK; 1 = blad pliku/odczytu/zmiana pliku; 3 = blad zarzadzania pamiecia podreczna.
"""
import ctypes
import ctypes.util
import hashlib
import json
import mmap
import os
import stat
import sys
import time

BUFOR = 1 << 20
OKNO = 16 << 20


class BladZarzadzaniaPamiecia(RuntimeError):
    """posix_fadvise nie powiodl sie (tryb scisly)."""


class PlikZmienionyPodczasSkrotu(RuntimeError):
    """Rozmiar, mtime, i-wezel albo liczba przeczytanych bajtow niespojne - skrot nie opisuje jednego stanu pliku."""


def _czytaj(fd, bufor, przesuniecie):
    """Jeden odczyt pozycyjny (punkt podmiany w testach)."""
    return os.preadv(fd, [bufor], przesuniecie)


def _fadvise(fd, przesuniecie, dlugosc, rada):
    """posix_fadvise (punkt podmiany w testach)."""
    os.posix_fadvise(fd, przesuniecie, dlugosc, rada)


def _otworz(sciezka):
    fd = os.open(sciezka, os.O_RDONLY | os.O_CLOEXEC | os.O_NONBLOCK | os.O_NOCTTY)
    try:
        st = os.fstat(fd)
        if not stat.S_ISREG(st.st_mode):
            raise IsADirectoryError(f'{sciezka}: nie jest zwyklym plikiem') if stat.S_ISDIR(st.st_mode) else \
                ValueError(f'{sciezka}: nie jest zwyklym plikiem (tryb {oct(st.st_mode)})')
        os.set_blocking(fd, True)
    except BaseException:
        os.close(fd)
        raise
    return fd, st


def sha256_pliku(sciezka, *, bufor=BUFOR, okno=OKNO, zwalniaj=True, toleruj_bledy_fadvise=False):
    """Zwraca (skrot_hex, statystyki). Pelny SHA-256 wszystkich bajtow logicznych pliku."""
    if bufor <= 0 or okno <= 0:
        raise ValueError('bufor i okno musza byc dodatnie')
    t0 = time.monotonic()
    stat_ = {'sciezka': os.fspath(sciezka), 'bufor': bufor, 'okno': okno if zwalniaj else None,
             'wywolania_fadvise': 0, 'bledy_fadvise': []}

    fd, st0 = _otworz(sciezka)
    try:
        def rada(przes, dl, r, nazwa):
            stat_['wywolania_fadvise'] += 1
            try:
                _fadvise(fd, przes, dl, r)
            except OSError as e:
                opis = {'rada': nazwa, 'przesuniecie': przes, 'dlugosc': dl, 'errno': e.errno, 'blad': str(e)}
                if not toleruj_bledy_fadvise:
                    raise BladZarzadzaniaPamiecia(f'{sciezka}: posix_fadvise {nazwa} [{przes}+{dl}]: {e}') from e
                stat_['bledy_fadvise'].append(opis)

        if zwalniaj:
            rada(0, 0, os.POSIX_FADV_SEQUENTIAL, 'SEQUENTIAL')
        h = hashlib.sha256()
        buf = bytearray(bufor)
        mv = memoryview(buf)
        przes = zwolniono_do = 0
        while True:
            n = _czytaj(fd, buf, przes)
            if n == 0:
                break
            h.update(mv[:n])
            przes += n
            if zwalniaj and przes - zwolniono_do >= okno:
                rada(zwolniono_do, przes - zwolniono_do, os.POSIX_FADV_DONTNEED, 'DONTNEED')
                zwolniono_do = przes
        if zwalniaj:
            # dlugosc 0 = do konca pliku (obejmuje takze niepelna ostatnia strone)
            rada(zwolniono_do, 0, os.POSIX_FADV_DONTNEED, 'DONTNEED')
        st1 = os.fstat(fd)
        mv.release()
    finally:
        os.close(fd)
    if (przes != st0.st_size or st1.st_size != st0.st_size or st1.st_mtime_ns != st0.st_mtime_ns
            or st1.st_ino != st0.st_ino):
        raise PlikZmienionyPodczasSkrotu(
            f'{sciezka}: przeczytano {przes} B, rozmiar {st0.st_size} -> {st1.st_size}, '
            f'mtime {st0.st_mtime_ns} -> {st1.st_mtime_ns}')
    stat_.update({'rozmiar': przes, 'czas_s': round(time.monotonic() - t0, 3)})
    return h.hexdigest(), stat_


def zwolnij_cache(sciezka):
    """POSIX_FADV_DONTNEED calego pliku (bez odczytu tresci). Blad -> wyjatek (nie jest ignorowany)."""
    fd, _ = _otworz(sciezka)
    try:
        try:
            _fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)
        except OSError as e:
            raise BladZarzadzaniaPamiecia(f'{sciezka}: posix_fadvise DONTNEED: {e}') from e
    finally:
        os.close(fd)


_libc = None


def _libc_mincore():
    global _libc
    if _libc is None:
        l = ctypes.CDLL(ctypes.util.find_library('c'), use_errno=True)
        l.mmap.restype = ctypes.c_void_p
        l.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_long]
        l.munmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        l.mincore.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_ubyte)]
        _libc = l
    return _libc


def strony_w_cache(sciezka):
    """(strony_w_page_cache, strony_pliku) przez mmap+mincore - pomiar, NIE odczytuje tresci (brak bledow stron)."""
    fd, st = _otworz(sciezka)
    try:
        strona = mmap.PAGESIZE
        stron = (st.st_size + strona - 1) // strona
        if stron == 0:
            return 0, 0
        l = _libc_mincore()
        adr = l.mmap(None, st.st_size, mmap.PROT_READ, mmap.MAP_SHARED, fd, 0)
        if adr in (None, ctypes.c_void_p(-1).value):
            e = ctypes.get_errno()
            raise OSError(e, f'mmap {sciezka}: {os.strerror(e)}')
        try:
            wektor = (ctypes.c_ubyte * stron)()
            if l.mincore(adr, st.st_size, wektor) != 0:
                e = ctypes.get_errno()
                raise OSError(e, f'mincore {sciezka}: {os.strerror(e)}')
            return sum(b & 1 for b in wektor), stron
        finally:
            l.munmap(adr, st.st_size)
    finally:
        os.close(fd)


def main(argv=None):
    import argparse
    a = argparse.ArgumentParser(description='Pelny SHA-256 z ograniczonym obciazeniem page cache (Faza 8-R0-H)')
    a.add_argument('pliki', nargs='+')
    a.add_argument('--bez-zwalniania', action='store_true', help='bez posix_fadvise (porownanie pomiarowe)')
    a.add_argument('--toleruj-bledy-fadvise', action='store_true')
    a.add_argument('--statystyki', action='store_true', help='JSON statystyk na stderr')
    a.add_argument('--okno-mib', type=int, default=OKNO >> 20)
    g = a.add_mutually_exclusive_group()
    g.add_argument('--tylko-cache', action='store_true')
    g.add_argument('--tylko-zwolnij', action='store_true')
    o = a.parse_args(argv)
    kod = 0
    for p in o.pliki:
        try:
            if o.tylko_cache:
                w, n = strony_w_cache(p)
                print(f'{w} {n} {p}')
                continue
            if o.tylko_zwolnij:
                zwolnij_cache(p)
                print(f'ZWOLNIONO {p}')
                continue
            skrot, s = sha256_pliku(p, okno=o.okno_mib << 20, zwalniaj=not o.bez_zwalniania,
                                    toleruj_bledy_fadvise=o.toleruj_bledy_fadvise)
            print(f'{skrot}  {p}', flush=True)
            if o.statystyki:
                print(json.dumps(s, ensure_ascii=False), file=sys.stderr)
            if s['bledy_fadvise']:
                print(f'skrot_zasobooszczedny: {p}: BLEDY posix_fadvise ({len(s["bledy_fadvise"])}): '
                      f'{s["bledy_fadvise"][0]}', file=sys.stderr)
                kod = max(kod, 3)
        except BladZarzadzaniaPamiecia as e:
            print(f'skrot_zasobooszczedny: {e}', file=sys.stderr)
            kod = max(kod, 3)
        except (OSError, ValueError, PlikZmienionyPodczasSkrotu) as e:
            print(f'skrot_zasobooszczedny: {p}: {type(e).__name__}: {e}', file=sys.stderr)
            kod = max(kod, 1)
    return kod


if __name__ == '__main__':
    sys.exit(main())
