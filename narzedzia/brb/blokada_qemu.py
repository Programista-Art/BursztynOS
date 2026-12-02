#!/usr/bin/env python3
"""Wylacznosc QEMU (Faza 6): najwyzej JEDEN proces qemu-system-* naraz na tym hoscie.

Dwa niezalezne mechanizmy (oba musza przepuscic):
  1. flock(LOCK_EX) na .brb-build/qemu/.blokada-qemu - trzymany przez caly czas zycia procesu QEMU; drugi runner
     czeka (z limitem) albo konczy sie bledem - nigdy nie startuje rownolegle;
  2. skan /proc: jakikolwiek inny dzialajacy proces qemu-system-* (takze uruchomiony recznie, poza runnerem) =
     odmowa startu z diagnostyka PID i polecenia.
Uzycie jako biblioteka: `with WylacznoscQemu(limit_s): ...` (uruchom_ovmf.py).
Uzycie jako opakowanie dla polecen diagnostycznych:
  blokada_qemu.py [--czekaj S] -- qemu-system-x86_64 ...
"""
import fcntl
import os
import subprocess
import sys
import time

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PLIK = os.path.join(R, '.brb-build', 'qemu', '.blokada-qemu')


class BladBlokady(RuntimeError):
    pass


def obce_qemu():
    wynik = []
    ja = os.getpid()
    for pid in os.listdir('/proc'):
        if not pid.isdigit() or int(pid) == ja:
            continue
        try:
            with open(f'/proc/{pid}/cmdline', 'rb') as f:
                arg = f.read().split(b'\0')
            exe = os.path.basename(arg[0].decode(errors='replace')) if arg and arg[0] else ''
        except OSError:
            continue
        if exe.startswith('qemu-system-'):
            wynik.append((int(pid), ' '.join(a.decode(errors='replace') for a in arg[:6])))
    return wynik


class WylacznoscQemu:
    def __init__(self, czekaj_s=600):
        self.czekaj_s = czekaj_s
        self.fd = None

    def __enter__(self):
        os.makedirs(os.path.dirname(PLIK), exist_ok=True)
        self.fd = os.open(PLIK, os.O_RDWR | os.O_CREAT, 0o644)
        koniec = time.monotonic() + self.czekaj_s
        while True:
            try:
                fcntl.flock(self.fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                break
            except BlockingIOError:
                if time.monotonic() >= koniec:
                    os.close(self.fd)
                    raise BladBlokady(f'blokada QEMU zajeta dluzej niz {self.czekaj_s} s ({PLIK})')
                time.sleep(1)
        obce = obce_qemu()
        while obce and time.monotonic() < koniec:
            time.sleep(2)
            obce = obce_qemu()
        if obce:
            self.__exit__(None, None, None)
            raise BladBlokady('dziala inny proces QEMU: ' + '; '.join(f'PID {p}: {c}' for p, c in obce))
        os.ftruncate(self.fd, 0)
        os.write(self.fd, f'{os.getpid()}\n'.encode())
        return self

    def __exit__(self, *a):
        if self.fd is not None:
            try:
                fcntl.flock(self.fd, fcntl.LOCK_UN)
            finally:
                os.close(self.fd)
                self.fd = None


def main():
    arg = sys.argv[1:]
    czekaj = 600
    if arg[:1] == ['--czekaj']:
        czekaj = int(arg[1])
        arg = arg[2:]
    if arg[:1] == ['--']:
        arg = arg[1:]
    if not arg or not os.path.basename(arg[0]).startswith('qemu-system-'):
        print('blokada_qemu: uzycie: blokada_qemu.py [--czekaj S] -- qemu-system-x86_64 ...', file=sys.stderr)
        return 2
    try:
        with WylacznoscQemu(czekaj):
            return subprocess.call(arg)
    except BladBlokady as e:
        print(f'blokada_qemu: BLAD: {e}', file=sys.stderr)
        return 4


if __name__ == '__main__':
    sys.exit(main())
