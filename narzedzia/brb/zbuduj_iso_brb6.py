#!/usr/bin/env python3
"""Faza 6: eksperymentalne ISO Live Bursztyn OS z BRB - maly efi.img + pelny zestaw modulow w ISO 9660.

Uklad (docs/brb/faza-6-pelne-srodowisko-live.md, "Struktura ISO"):
  El Torito: jeden wpis UEFI (0xEF), bez emulacji -> /EFI.IMG (FAT, ~1 MiB): \\EFI\\BOOT\\BOOTX64.EFI = BRB,
             \\EFI\\BURSZTYN\\BRB.CFG (pelny format). Zadnych kopii jadra ani modulow w efi.img.
  MBR: jeden wpis 0xEF na ten sam /EFI.IMG, bez kodu startowego (pendrive zapisany bajt w bajt; mbr_usb.py).
  ISO 9660 poziom 3 + Rock Ridge (nazwy podstawowe = d-znaki, czytane przez BRB; RR dla innych czytnikow):
    /BOOT/SYSTEM_OPERACYJNY.BIN (jadro 4C-S2), /BOOT/TAPETY.PAK, /BOOT/USTAWIENIA.BUR, /BOOT/PULPIT/*.BMP,
    /BOOT/ZDJECIA.PAK, ladunek instalatora (/BOOT/INSTALLER/BPRX64.EFI = ten sam BPR co w efi.img
    i MANIFEST.TXT z rozmiarami i SHA-256; innego programu rozruchowego nie da sie wskazac), /CZCIONKI/{TTF,OTF}/*, oraz pliki informacyjne jak w produkcji (licenses/, ikonki/, dane/sponsorze/).
  Zestaw modulow i plikow pochodzi z PRODUKCYJNYCH skryptow pakujacych uruchomionych na izolowanym stagingu.
Determinizm: SOURCE_DATE_EPOCH, mkfs.fat --invariant, daty plikow = epoka, xorriso z data modyfikacji i uid/gid 0.
Staging jest usuwany po budowie (zawartosc w ISO; SHA kazdego pliku w manifescie). --tylko-staging KATALOG zapisuje samo
drzewo sprzed zmiany nazw, z boot/moduly.cfg: wejscie testow hosta instalatora (make drzewo-testowe).
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(R, 'narzedzia'))
from inwentarz_modulow import INWENTARZ  # noqa: E402
import mbr_usb  # noqa: E402

MIB = 1024 * 1024
SKRYPTY = ['package_release_notices', 'package_bsf', 'package_support', 'package_power_icons', 'package_desktop_images',
           'package_galeria', 'package_muzyka']
SZABLON = '''menuentry "Bursztyn OS" {
    multiboot2 /boot/system_operacyjny.bin bursztyn.refresh=60 bursztyn.video=1280x720
    module2 /boot/tapety.pak tapety.pak
    boot
}
menuentry "Bursztyn OS Instalator" {
    multiboot2 /boot/system_operacyjny.bin bursztyn.install=1 bursztyn.refresh=60 bursztyn.video=1280x720
    module2 /boot/tapety.pak tapety.pak
    module2 /boot/installer/BPRX64.EFI installer.brb
    module2 /boot/installer/MANIFEST.TXT installer.manifest
    module2 /boot/system_operacyjny.bin installer.kernel
    boot
}
'''


def manifest_ladunku(brb, jadro):
    """Modul installer.manifest; dokladna postac czytana przez jadro/gui/rozruch_natywny.h (czytaj_manifest)."""
    return (f'BURSZTYN-ROZRUCH 1\nbpr {os.path.getsize(brb)} {sha(brb)}\n'
            f'jadro {os.path.getsize(jadro)} {sha(jadro)}\n')


def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(MIB), b''):
            h.update(b)
    return h.hexdigest()


def limity_modulow():
    """(limit jednego modulu, limit sumy) w bajtach - wprost z naglowka BRB, bez drugiej kopii wartosci."""
    with open(os.path.join(R, 'rozruch/brb/wspolne/moduly_rozruchu.h'), encoding='utf-8') as f:
        t = f.read()
    w = [re.search(rf'constexpr uint64_t {n} = (\d+)ULL \* 1024 \* 1024;', t)
         for n in ('MODUL_MAKS_ROZMIAR', 'MODULY_MAKS_LACZNIE')]
    if not all(w):
        raise SystemExit('zbuduj_iso_brb6: BLAD: brak limitow modulow w moduly_rozruchu.h')
    return tuple(int(x[1]) * MIB for x in w)


def moduly_wpisow(cfg):
    """Sciezki module2 kazdego wpisu menu inwentarza."""
    return [re.findall(r'(?m)^\s*module2 (\S+)', x) for x in cfg.split('menuentry ')[1:]]


def sprawdz_limity(st, cfg):
    """Przekroczenie limitu (takze przez modul opcjonalny) przerywa rozruch BRB - odmowa juz przy budowie."""
    maks, lacznie = limity_modulow()
    for moduly in moduly_wpisow(cfg):
        rozmiary = {m: os.path.getsize(os.path.join(st, m.lstrip('/'))) for m in moduly}
        for m, r in rozmiary.items():
            if r > maks:
                raise SystemExit(f'zbuduj_iso_brb6: BLAD: modul {m} ma {r} B, limit BRB {maks} B')
        if sum(rozmiary.values()) > lacznie:
            raise SystemExit(f'zbuduj_iso_brb6: BLAD: moduly wpisu maja {sum(rozmiary.values())} B, limit BRB {lacznie} B')


def run(cmd, env, cwd=R):
    r = subprocess.run(cmd, env=env, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit(f'zbuduj_iso_brb6: BLAD {" ".join(cmd)}\n{r.stdout}{r.stderr}')
    return r.stdout + r.stderr


def przygotuj_staging(o, st, env):
    """Drzewo plikow ISO sprzed zmiany nazw, z inwentarzem modulow; zwraca log skryptow pakujacych."""
    if os.path.exists(st):
        shutil.rmtree(st)                      # wlasny, odtwarzalny staging poprzedniej budowy
    os.makedirs(os.path.join(st, 'boot', 'installer'))
    inwentarz = os.path.join(st, INWENTARZ)
    with open(inwentarz, 'w') as f:
        f.write(SZABLON)
    # Kopie (nie dowiazania): daty plikow drzewa ISO sa ustawiane na epoke - zrodla nie moga byc zmieniane.
    shutil.copyfile(o.jadro, os.path.join(st, 'boot', 'system_operacyjny.bin'))
    shutil.copyfile(o.tapety, os.path.join(st, 'boot', 'tapety.pak'))
    shutil.copyfile(o.brb, os.path.join(st, 'boot', 'installer', 'BPRX64.EFI'))
    with open(os.path.join(st, 'boot', 'installer', 'MANIFEST.TXT'), 'w', newline='\n') as f:
        f.write(manifest_ladunku(o.brb, o.jadro))
    log = []
    for s in SKRYPTY:
        if s == 'package_muzyka':   # ostatni: dostaje to, co zostalo z limitow BRB po modulach wymaganych
            maks, lacznie = limity_modulow()
            zajete = max(sum(os.path.getsize(os.path.join(st, m.lstrip('/'))) for m in w)
                         for w in moduly_wpisow(open(inwentarz).read()))
            env['MUZYKA_LIMIT_MODULU'] = str(max(1, min(maks, lacznie - zajete)))
        log.append(run([sys.executable, os.path.join(R, 'narzedzia', s + '.py'), st], env).strip())
    sprawdz_limity(st, open(inwentarz).read())
    return log


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--brb', required=True)
    a.add_argument('--jadro', required=True)
    a.add_argument('--tapety', required=True)
    a.add_argument('--tylko-staging', metavar='KATALOG', help='zapisz samo drzewo plikow (testy hosta), bez ISO')
    a.add_argument('--katalog')
    a.add_argument('--iso')
    a.add_argument('--epoka', type=int)
    a.add_argument('--wideo', default='1280x720')
    a.add_argument('--odswiezanie', type=int, default=60)
    a.add_argument('--lokalne-dev', action='store_true', help='Oznacz wyłącznie lokalny obraz deweloperski BRB')
    a.add_argument('--cfg-dodatkowe', action='append', default=[], help='dodatkowe argumenty generatora (testy)')
    # WYLACZNIE fikstury testowe (katalog .brb-build/6/fikstury-natywne/): modyfikacje drzewa ISO po wygenerowaniu BRB.CFG.
    a.add_argument('--usun', action='append', default=[], help='FIKSTURA: usun plik ISO (sciezka podstawowa)')
    a.add_argument('--obetnij', action='append', default=[], help='FIKSTURA: SCIEZKA=BAJTY - obetnij plik ISO')
    a.add_argument('--zastap', action='append', default=[], help='FIKSTURA: SCIEZKA=PLIK - podmien zawartosc pliku ISO')
    a.add_argument('--latka', action='append', default=[], help='FIKSTURA: SCIEZKA=PRZESUNIECIE:HEX - nadpisz bajty')
    o = a.parse_args()
    for p in (o.brb, o.jadro, o.tapety):
        if not os.path.isfile(p):
            raise SystemExit(f'zbuduj_iso_brb6: BLAD: brak pliku wejsciowego {p}')
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C', PYTHONHASHSEED='0')
    env.setdefault('MUZYKA_W_ISO', '0')
    if o.tylko_staging:
        st = os.path.abspath(o.tylko_staging)
        if os.path.exists(st) and not os.path.isdir(os.path.join(st, 'boot')):
            raise SystemExit(f'zbuduj_iso_brb6: BLAD: {st} nie jest drzewem ISO - odmowa nadpisania')
        przygotuj_staging(o, st, env)
        print(f'[ISO-BRB6] drzewo plikow: {st}')
        return 0
    if not o.katalog or not o.iso or o.epoka is None:
        a.error('wymagane: --katalog, --iso i --epoka (albo --tylko-staging)')
    env['SOURCE_DATE_EPOCH'] = str(o.epoka)
    kat = os.path.abspath(o.katalog)
    iso = os.path.abspath(o.iso)
    label = 'BURSZTYN_BRB'
    if o.lokalne_dev:
        from dev_metadata import LABEL, MARKER, MARKER_TEXT, ISO_NAME
        if (tuple(os.path.normpath(R).split(os.sep)[-4:]) != ('.brb-build', 'local-brb-dev', 'workflow', 'budowa')
                or kat != os.path.join(R, 'lokalne') or iso != os.path.join(kat, ISO_NAME)):
            raise SystemExit('ISO-BRB6: oznaczenie deweloperskie wymaga lokalnego katalogu budowy')
        label = LABEL
    if os.path.basename(iso) == 'BursztynOS.iso' or not iso.startswith(kat + os.sep):
        raise SystemExit('zbuduj_iso_brb6: BLAD: ISO musi lezec w katalogu wyjsciowym i nie moze byc BursztynOS.iso')
    if os.path.exists(iso) and not os.access(iso, os.W_OK):
        raise SystemExit(f'zbuduj_iso_brb6: BLAD: {iso} jest tylko do odczytu - odmowa nadpisania')
    st = os.path.join(kat, 'staging')
    log = przygotuj_staging(o, st, env)
    inwentarz = os.path.join(kat, 'inwentarz-modulow.txt')
    os.replace(os.path.join(st, INWENTARZ), inwentarz)     # dane budowy, nie zawartosc ISO
    cfg = os.path.join(kat, 'BRB.CFG')
    mapa_p = os.path.join(kat, 'mapa-iso.tsv')
    log.append(run([sys.executable, os.path.join(R, 'narzedzia', 'brb', 'generuj_brb_cfg6.py'), '--inwentarz', inwentarz,
                    '--wyjscie', cfg, '--mapa', mapa_p, '--wideo', o.wideo, '--odswiezanie', str(o.odswiezanie),
                    *o.cfg_dodatkowe], env).strip())
    # Drzewo ISO: pliki modulow pod nazwami przestrzeni podstawowej (przeniesienie w obrebie stagingu).
    mapa = [l.rstrip('\n').split('\t') for l in open(mapa_p)]
    pliki = {}
    for iso_sc, zr in mapa:
        z = os.path.join(st, zr.lstrip('/'))
        c = os.path.join(st, iso_sc.lstrip('/'))
        pliki[iso_sc] = {'zrodlo_stagingu': zr, 'rozmiar': os.path.getsize(z), 'sha256': sha(z)}
        if z != c:
            os.makedirs(os.path.dirname(c), exist_ok=True)
            os.rename(z, c)
    for d, ds, fs in os.walk(st, topdown=False):         # usun puste katalogi po przeniesieniu (np. boot/, czcionki/)
        if d != st and not os.listdir(d):
            os.rmdir(d)
    fikstura = []
    if o.usun or o.obetnij or o.zastap or o.latka:
        if 'fikstury-natywne' not in iso:
            raise SystemExit('zbuduj_iso_brb6: BLAD: modyfikacje fikstur tylko w .brb-build/6/fikstury-natywne/')
        for sc in o.usun:
            os.unlink(os.path.join(st, sc.lstrip('/')))
            fikstura.append(f'usun {sc}')
        for x in o.obetnij:
            sc, n = x.rsplit('=', 1)
            os.truncate(os.path.join(st, sc.lstrip('/')), int(n))
            fikstura.append(f'obetnij {sc} do {n} B')
        for x in o.zastap:
            sc, zr = x.split('=', 1)
            shutil.copyfile(zr, os.path.join(st, sc.lstrip('/')))
            fikstura.append(f'zastap {sc} <- {zr} ({sha(zr)[:16]})')
        for x in o.latka:
            sc, reszta = x.split('=', 1)
            off, hx = reszta.split(':', 1)
            with open(os.path.join(st, sc.lstrip('/')), 'r+b') as f:
                f.seek(int(off, 0))
                f.write(bytes.fromhex(hx))
            fikstura.append(f'latka {sc} @{off} = {hx}')
    if o.lokalne_dev:
        with open(os.path.join(st, MARKER), 'w', encoding='utf-8') as f:
            f.write(MARKER_TEXT)
    # Maly efi.img: tylko BRB i BRB.CFG.
    img = os.path.join(st, 'efi.img')
    dane = os.path.getsize(o.brb) + os.path.getsize(cfg)
    rozmiar = max(MIB, ((dane + 512 * 1024 + MIB - 1) // MIB) * MIB)
    run(['mkfs.fat', '-C', '-n', 'BURSZTYN', '-i', '42524236', '--invariant', img, str(rozmiar // 1024)], env)
    for d in ('::/EFI', '::/EFI/BOOT', '::/EFI/BURSZTYN'):
        run(['mmd', '-i', img, d], env)
    run(['mcopy', '-i', img, o.brb, '::/EFI/BOOT/BOOTX64.EFI'], env)
    run(['mcopy', '-i', img, cfg, '::/EFI/BURSZTYN/BRB.CFG'], env)
    fsck = run(['fsck.fat', '-n', img], env)
    sha_img = sha(img)
    t = o.epoka
    for d, ds, fs in os.walk(st):
        for x in fs + ds:
            os.utime(os.path.join(d, x), (t, t), follow_symlinks=False)
    os.utime(st, (t, t))
    if os.path.exists(iso):
        os.unlink(iso)
    data = time.strftime('%Y%m%d%H%M%S00', time.gmtime(t))
    run(['xorriso', '-as', 'mkisofs', '-o', iso, '-V', label, '-iso-level', '3', '-R',
         '--modification-date=' + data, '-uid', '0', '-gid', '0', '-e', 'efi.img', '-no-emul-boot', st], env)
    mbr_usb.dopisz(iso, rozmiar)
    dodatkowe = sorted(os.path.relpath(os.path.join(d, x), st) for d, _, fs in os.walk(st) for x in fs
                       if '/' + os.path.relpath(os.path.join(d, x), st) not in pliki and x != 'efi.img')
    manifest = {
        'iso': os.path.relpath(iso, R), 'rozmiar_iso': os.path.getsize(iso), 'sha256_iso': sha(iso), 'epoka': t,
        'efi_img': {'rozmiar': rozmiar, 'sha256': sha_img, 'pliki': {
            '/EFI/BOOT/BOOTX64.EFI': {'rozmiar': os.path.getsize(o.brb), 'sha256': sha(o.brb)},
            '/EFI/BURSZTYN/BRB.CFG': {'rozmiar': os.path.getsize(cfg), 'sha256': sha(cfg)}}, 'fsck': fsck.strip()[-200:]},
        'pliki_iso_modulow': pliki,
        'pliki_iso_informacyjne': dodatkowe,
        'zrodla': {'brb': o.brb, 'jadro': o.jadro, 'jadro_sha256': sha(o.jadro), 'tapety': o.tapety,
                   'instalator': 'natywny', 'instalator_efi': o.brb, 'instalator_efi_sha256': sha(o.brb)},
        'muzyka_w_iso': env['MUZYKA_W_ISO'],
        'fikstura_testowa': fikstura,
        'log': log,
    }
    with open(os.path.join(kat, 'iso-brb6-manifest.json'), 'w') as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
        f.write('\n')
    shutil.rmtree(st)
    print(f"[ISO-BRB6] {os.path.relpath(iso, R)} {manifest['rozmiar_iso']} B sha256={manifest['sha256_iso']}")
    print(f"[ISO-BRB6] efi.img {rozmiar} B; pliki modulow ISO: {len(pliki)}; informacyjne: {len(dodatkowe)}")
    return 0


if __name__ == '__main__':
    sys.exit(main())
