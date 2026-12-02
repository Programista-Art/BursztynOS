#!/usr/bin/env python3
"""Faza 5: budowa eksperymentalnego ISO UEFI Bursztyn OS z oryginalnym BRB (bez GRUB w lancuchu rozruchu).

Uklad (docs/brb/faza-5-eksperymentalne-iso.md):
  ISO9660 (Rock Ridge) z jednym plikiem /efi.img; katalog El Torito z jednym wpisem platformy UEFI (0xEF),
  bez emulacji, wskazujacym efi.img. efi.img to FAT16 z plikami:
    \\EFI\\BOOT\\BOOTX64.EFI          - BRB
    \\EFI\\BURSZTYN\\BRB.CFG          - konfiguracja (generuj_brb_cfg.py)
    \\boot\\system_operacyjny.bin     - zaakceptowane jadro (stripped)
    \\boot\\tapety.pak                - modul tapet
  Firmware UEFI udostepnia obraz El Torito jako wolumin FAT (Simple File System), z ktorego BRB czyta pliki -
  w Fazie 5 BRB nie potrzebuje czytnika ISO9660 (Faza 6).

Determinizm: SOURCE_DATE_EPOCH (mtools: daty wpisow FAT), mkfs.fat --invariant i stale ID woluminu, xorriso ze stala
data modyfikacji, uid/gid 0 i datami plikow = epoka. Wynik: ten sam ISO z tych samych wejsc.
Wylacznie .brb-build/5/ - nie dotyka BursztynOS.iso ani obrazow produkcyjnych.
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys
import time

MIB = 1024 * 1024
LIMIT_EL_TORITO = 65535 * 512        # R-07: 16-bitowe pole Sector Count (sektory 512 B)


def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(MIB), b''):
            h.update(b)
    return h.hexdigest()


def run(cmd, env):
    r = subprocess.run(cmd, env=env, capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit(f'zbuduj_iso_brb: BLAD {" ".join(cmd)}\n{r.stdout}{r.stderr}')
    return r.stdout + r.stderr


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--brb', required=True)
    a.add_argument('--jadro', required=True)
    a.add_argument('--tapety', required=True)
    a.add_argument('--cfg', required=True)
    a.add_argument('--katalog', required=True)
    a.add_argument('--iso', required=True)
    a.add_argument('--epoka', type=int, required=True)
    a.add_argument('--etykieta', default='BURSZTYN_BRB')
    o = a.parse_args()

    if os.path.basename(o.iso) == 'BursztynOS.iso' or not os.path.abspath(o.iso).startswith(os.path.abspath(o.katalog)):
        raise SystemExit('zbuduj_iso_brb: BLAD: ISO musi lezec w katalogu wyjsciowym i nie moze byc BursztynOS.iso')
    pliki = [('EFI/BOOT/BOOTX64.EFI', o.brb), ('EFI/BURSZTYN/BRB.CFG', o.cfg),
             ('boot/system_operacyjny.bin', o.jadro), ('boot/tapety.pak', o.tapety)]
    for _, p in pliki:
        if not os.path.isfile(p):
            raise SystemExit(f'zbuduj_iso_brb: BLAD: brak pliku wejsciowego {p}')

    env = dict(os.environ, SOURCE_DATE_EPOCH=str(o.epoka), MTOOLS_SKIP_CHECK='1', LC_ALL='C')
    korzen = os.path.join(o.katalog, 'iso-root')
    os.makedirs(korzen, exist_ok=True)
    img = os.path.join(korzen, 'efi.img')
    if os.path.exists(o.iso) and not os.access(o.iso, os.W_OK):
        raise SystemExit(f'zbuduj_iso_brb: BLAD: {o.iso} jest tylko do odczytu (zaakceptowany artefakt) - odmowa nadpisania')
    for p in (img, o.iso):
        if os.path.exists(p):
            os.unlink(p)            # wlasne, odtwarzalne wyjscie poprzedniej budowy

    dane = sum(os.path.getsize(p) for _, p in pliki)
    rozmiar = ((dane + 2 * MIB + MIB - 1) // MIB) * MIB      # zapas na FAT, katalogi i zaokraglenie klastrow
    if rozmiar > LIMIT_EL_TORITO:
        raise SystemExit(f'zbuduj_iso_brb: BLAD: efi.img {rozmiar} B > {LIMIT_EL_TORITO} B (R-07, Sector Count)')
    run(['mkfs.fat', '-C', '-F', '16', '-n', 'BURSZTYN', '-i', '42524235', '--invariant', img,
         str(rozmiar // 1024)], env)
    for d in ('::/EFI', '::/EFI/BOOT', '::/EFI/BURSZTYN', '::/boot'):
        run(['mmd', '-i', img, d], env)
    for cel, zr in pliki:
        run(['mcopy', '-i', img, zr, '::/' + cel], env)
    fsck = run(['fsck.fat', '-n', '-v', img], env)
    katalog = run(['mdir', '-i', img, '-/', '-a', '::/'], env)

    t = o.epoka
    os.utime(img, (t, t))
    os.utime(korzen, (t, t))
    data = time.strftime('%Y%m%d%H%M%S00', time.gmtime(t))
    run(['xorriso', '-as', 'mkisofs', '-o', o.iso, '-V', o.etykieta, '-R', '--modification-date=' + data,
         '-uid', '0', '-gid', '0', '-e', 'efi.img', '-no-emul-boot', korzen], env)

    manifest = {
        'iso': o.iso, 'rozmiar_iso': os.path.getsize(o.iso), 'sha256_iso': sha(o.iso),
        'efi_img': {'rozmiar': rozmiar, 'sektory_512': rozmiar // 512, 'sha256': sha(img),
                    'limit_el_torito': LIMIT_EL_TORITO, 'dane_plikow': dane},
        'epoka': o.epoka,
        'pliki': {cel: {'zrodlo': zr, 'rozmiar': os.path.getsize(zr), 'sha256': sha(zr)} for cel, zr in pliki},
        'fsck_fat': fsck.strip().splitlines()[-1] if fsck.strip() else '',
    }
    # Polityka artefaktow Fazy 5: efi.img jest w calosci zawarty w ISO (El Torito) - kopia posrednia usuwana,
    # aby nie przechowywac duplikatu (SHA-256 obrazu zapisany w manifescie; walidator czyta go z ISO).
    os.unlink(img)
    manifest['efi_img']['kopia_posrednia_usunieta'] = True
    with open(os.path.join(o.katalog, 'iso-brb-manifest.json'), 'w') as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
        f.write('\n')
    with open(os.path.join(o.katalog, 'efi-img-katalog.txt'), 'w') as f:
        f.write(katalog)
    print(f"[ISO-BRB] {o.iso} {manifest['rozmiar_iso']} B sha256={manifest['sha256_iso']}")
    print(f"[ISO-BRB] efi.img {rozmiar} B ({rozmiar // 512} sektorow 512 B, limit El Torito {LIMIT_EL_TORITO} B)")
    return 0


if __name__ == '__main__':
    sys.exit(main())
