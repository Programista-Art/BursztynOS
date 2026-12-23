#!/usr/bin/env python3
"""Faza 6: deterministyczne fikstury ISO 9660 (xorriso) dla testow hosta czytnika BRB (T-ISO).

Tworzy w KATALOG:
  poprawny-rr.iso      ISO poziom 3 + Rock Ridge (nazwy RR malymi literami, podstawowe - d-znaki)
  poprawny-joliet.iso  ISO poziom 3 + Joliet (SVD - czytnik BRB musi je pominac)
  poprawny-goly.iso    ISO poziom 3 bez rozszerzen
  manifest.txt         wiersze: <sciezka_podstawowa> <rozmiar> <ziarno>  (zawartosc: bajt k = (k*31 + ziarno) & 0xFF)
Drzewo: /BOOT/SYSTEM_OPERACYJNY.BIN (3 sektory + 17 B), /BOOT/TAPETY.PAK (1 MiB + 1 B), /PUSTY.TXT (0 B),
/GLEBOKI/A/B/C/D/E/F/PLIK.BIN (glebokosc 8), /DUZY/ (300 plikow - katalog wielosektorowy), /CZCIONKI/TTF/*.TTF.
Uzycie: fikstury_iso_brb.py KATALOG
"""
import os
import shutil
import subprocess
import sys

EPOKA = 1764547200


def tresc(rozmiar, ziarno):
    return bytes(((k * 31 + ziarno) & 0xFF) for k in range(rozmiar))


def main():
    kat = os.path.abspath(sys.argv[1])
    drzewo = os.path.join(kat, 'drzewo')
    if os.path.exists(drzewo):
        shutil.rmtree(drzewo)          # wlasny, odtwarzalny katalog roboczy fikstur
    pliki = [('/BOOT/SYSTEM_OPERACYJNY.BIN', 3 * 2048 + 17, 1), ('/BOOT/TAPETY.PAK', 1024 * 1024 + 1, 2),
             ('/PUSTY.TXT', 0, 3), ('/GLEBOKI/A/B/C/D/E/F/PLIK.BIN', 4096, 4),
             ('/CZCIONKI/TTF/DEJAVUSANS.TTF', 5000, 5), ('/CZCIONKI/TTF/NOTOCOLOREMOJI_COLRV1.TTF', 7001, 6),
             ('/KROPKA_BRAK', 10, 7)]
    pliki += [(f'/DUZY/PLIK_{i:03d}.DAT', 100 + i, 10 + (i % 200)) for i in range(300)]
    for sc, rozmiar, ziarno in pliki:
        p = os.path.join(drzewo, sc.lstrip('/'))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f:
            f.write(tresc(rozmiar, ziarno))
    for d, _, fs in os.walk(drzewo):
        for x in fs + ['.']:
            os.utime(os.path.join(d, x), (EPOKA, EPOKA))
    env = dict(os.environ, SOURCE_DATE_EPOCH=str(EPOKA), LC_ALL='C')
    for nazwa, opcje in (('poprawny-rr.iso', ['-R']), ('poprawny-joliet.iso', ['-J']), ('poprawny-goly.iso', ['--norock'])):
        cel = os.path.join(kat, nazwa)
        if os.path.exists(cel):
            os.unlink(cel)
        subprocess.run(['xorriso', '-as', 'mkisofs', '-o', cel, '-V', 'BRB_FIKSTURA', '-iso-level', '3', *opcje,
                        '--modification-date=2025120100000000', '-uid', '0', '-gid', '0', drzewo],
                       env=env, check=True, capture_output=True)
    # Obraz z katalogiem El Torito (jeden wpis UEFI 0xEF, bez emulacji) - testy adaptera Block I/O / tozsamosci.
    img = os.path.join(drzewo, 'efi.img')
    subprocess.run(['mkfs.fat', '-C', '-i', '42524237', '--invariant', img, '1024'], env=env, check=True, capture_output=True)
    os.utime(img, (EPOKA, EPOKA))
    os.utime(drzewo, (EPOKA, EPOKA))
    cel = os.path.join(kat, 'el-torito.iso')
    if os.path.exists(cel):
        os.unlink(cel)
    subprocess.run(['xorriso', '-as', 'mkisofs', '-o', cel, '-V', 'BRB_FIKSTURA', '-iso-level', '3', '-R',
                    '--modification-date=2025120100000000', '-uid', '0', '-gid', '0', '-e', 'efi.img', '-no-emul-boot',
                    drzewo], env=env, check=True, capture_output=True)
    with open(os.path.join(kat, 'manifest.txt'), 'w') as f:
        for sc, rozmiar, ziarno in pliki:
            f.write(f'{sc} {rozmiar} {ziarno}\n')
    shutil.rmtree(drzewo)
    print(f'[FIKSTURY-ISO] {kat}: 4 obrazy (w tym El Torito), {len(pliki)} plikow')
    return 0


if __name__ == '__main__':
    sys.exit(main())
