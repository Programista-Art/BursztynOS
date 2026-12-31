#!/usr/bin/env python3
"""Kontrola nagłówka Multiboot2 jądra bez narzędzi zewnętrznych: sprawdz_multiboot2.py JĄDRO.

Nagłówek i struktura informacji Multiboot2 są częścią protokołu przekazania sterowania używanego przez BPR.
"""
import struct
import sys

MAGIA, ARCHITEKTURA_I386, OBSZAR = 0xE85250D6, 0, 32768


def naglowek(dane):
    """(przesunięcie, długość) jedynego poprawnego nagłówka albo ValueError."""
    dobre = []
    for o in range(0, min(len(dane), OBSZAR) - 15, 8):
        magia, arch, dl, suma = struct.unpack_from('<4I', dane, o)
        if magia != MAGIA or (magia + arch + dl + suma) & 0xFFFFFFFF:
            continue
        if arch != ARCHITEKTURA_I386 or dl < 24 or o + dl > min(len(dane), OBSZAR):
            raise ValueError(f'niepoprawny nagłówek Multiboot2 pod 0x{o:x}')
        p, koniec = o + 16, o + dl
        while True:
            if p + 8 > koniec:
                raise ValueError('brak znacznika końcowego w nagłówku Multiboot2')
            typ, _, rozmiar = struct.unpack_from('<HHI', dane, p)
            if rozmiar < 8 or p + rozmiar > koniec:
                raise ValueError(f'niepoprawny rozmiar znacznika {typ} w nagłówku Multiboot2')
            if typ == 0:
                break
            p += (rozmiar + 7) & ~7
        dobre.append((o, dl))
    if len(dobre) != 1:
        raise ValueError(f'nagłówków Multiboot2 w pierwszych 32 KiB: {len(dobre)}, oczekiwano 1')
    return dobre[0]


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    try:
        with open(sys.argv[1], 'rb') as f:
            o, dl = naglowek(f.read(OBSZAR))
    except (OSError, ValueError) as e:
        sys.exit(f'[BLAD] {sys.argv[1]}: {e}')
    print(f'[OK] {sys.argv[1]}: naglowek Multiboot2 pod 0x{o:x}, {dl} B.')
