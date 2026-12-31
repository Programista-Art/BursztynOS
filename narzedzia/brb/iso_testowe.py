#!/usr/bin/env python3
"""ISO UEFI dla testów QEMU: jeden wpis uruchamiany bez menu przez BPR w wariancie diagnostycznym.

Produkcyjny BPR odrzuca parametry bursztyn.test*, dlatego obraz zawiera osobny
wariant (make brb-uefi-testowy) i nie nadaje się do instalacji ani wydania. Ten moduł niczego nie uruchamia.

  iso_testowe.py --iso WYJŚCIE --jadro PLIK [--modul PLIK=ETYKIETA]... [--parametry "..."]
  zbuduj(iso, jadro, moduly, parametry)
  z_drzewa(iso, drzewo)      katalog z boot/moduly.cfg (make drzewo-testowe): wpis Live albo Instalator
  z_obrazu(iso, zrodlo, parametry)  kopia ISO Live z pierwszym wpisem uruchamianym z dodatkowymi parametrami
  przesuniecie_jadra(log)    ile dodać do adresu symbolu jądra przed odczytem xp
  oprogramowanie_uefi(katalog)  argumenty QEMU z OVMF i prywatną kopią zmiennych
"""
import argparse
import atexit
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'narzedzia'), str(ROOT / 'narzedzia/brb')]
from generuj_brb_cfg6 import OPCJONALNE, sciezka_iso  # noqa: E402
from inwentarz_modulow import INWENTARZ  # noqa: E402
import mbr_usb  # noqa: E402

BPR = ROOT / '.brb-build/uefi-testowy/brb-x64-testowy.efi'
ETYKIETA = 'BURSZTYN_TEST'
ZASTRZEZONE = {'BURSZTYNOS.ISO', 'BURSZTYNOS-BRB-LIVE-DEV.ISO'}
OVMF = (('/usr/share/OVMF/OVMF_CODE_4M.fd', '/usr/share/OVMF/OVMF_VARS_4M.fd'), ('/usr/share/OVMF/OVMF_CODE.fd', '/usr/share/OVMF/OVMF_VARS.fd'),
        ('/usr/share/edk2/x64/OVMF_CODE.fd', '/usr/share/edk2/x64/OVMF_VARS.fd'))


def bpr():
    """Aktualny wariant testowy; make przebudowuje go tylko po zmianie źródeł."""
    subprocess.run(['make', '-s', '-j1', '-C', str(ROOT), 'brb-uefi-testowy'], check=True, stdout=subprocess.DEVNULL)
    return BPR


def konfiguracja(jadro, moduly, parametry, rodzaj='diagnostyczny'):
    w = ['[globalne]', 'wersja_formatu = 1', 'domyslny = 1', 'limit_czasu = 0', 'port_szeregowy = tak', '',
         '[wpis]', 'nazwa = "Test Bursztyn OS"', f'rodzaj = {rodzaj}', f'jadro = {jadro}']
    if parametry:
        w.append(f'parametry = "{parametry}"')
    w += [f'modul = {sc} {et}' + (' opcjonalny' if et in OPCJONALNE else '') for sc, et in moduly]
    return '\n'.join(w) + '\n'


def _run(*a):
    r = subprocess.run([str(x) for x in a], env=dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C'), capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f'{a[0]}: kod {r.returncode}\n{r.stdout}{r.stderr}')


def zbuduj(iso, jadro, moduly=(), parametry='', program=None, rodzaj='diagnostyczny'):
    """moduly: pary (plik, etykieta). Zwraca treść BRB.CFG."""
    iso = Path(iso).absolute()
    if iso.name.upper() in ZASTRZEZONE:
        raise ValueError(f'{iso.name} to nazwa obrazu do uruchamiania systemu, nie testowego')
    program = Path(program) if program else bpr()
    iso.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='iso-testowe-', dir=iso.parent) as t:
        t = Path(t)
        drzewo = t / 'iso'
        zajete = {}

        def dodaj(plik, nazwa):
            plik, cel = Path(plik), sciezka_iso(nazwa)
            if zajete.setdefault(cel, plik.resolve()) != plik.resolve():
                raise ValueError(f'dwa różne pliki pod nazwą {cel}')
            (drzewo / cel[1:]).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(plik, drzewo / cel[1:])
            return cel
        sc_jadra = dodaj(jadro, '/BOOT/JADRO.BIN')
        lista = [(dodaj(p, f'/BOOT/M{i}.BIN'), et) for i, (p, et) in enumerate(moduly)]
        cfg = t / 'BRB.CFG'
        cfg.write_text(konfiguracja(sc_jadra, lista, parametry, rodzaj), encoding='utf-8')
        img = drzewo / 'efi.img'
        _run('mkfs.fat', '-C', '-n', 'BURSZTYN', img, max(1024, (program.stat().st_size + (1 << 19)) >> 10))
        for d in ('::/EFI', '::/EFI/BOOT', '::/EFI/BURSZTYN'):
            _run('mmd', '-i', img, d)
        _run('mcopy', '-i', img, program, '::/EFI/BOOT/BOOTX64.EFI')
        _run('mcopy', '-i', img, cfg, '::/EFI/BURSZTYN/BRB.CFG')
        gotowe = t / 'gotowe.iso'
        _run('xorriso', '-as', 'mkisofs', '-o', gotowe, '-V', ETYKIETA, '-iso-level', '3', '-R', '-e', 'efi.img', '-no-emul-boot', drzewo)
        mbr_usb.dopisz(gotowe, img.stat().st_size)
        gotowe.replace(iso)
        return cfg.read_text(encoding='utf-8')


def z_drzewa(iso, drzewo, parametry=None, rodzaj='diagnostyczny', jadro=None, pomin=()):
    """Wpis inwentarza drzewo/boot/moduly.cfg: pierwszy (Live) albo, dla rodzaju instalator, wpis Instalator.

    parametry=None zostawia parametry inwentarza; pomin: etykiety modułów, których test nie chce ładować.
    """
    drzewo = Path(drzewo)
    if not (drzewo / INWENTARZ).is_file():
        raise ValueError(f'brak {drzewo / INWENTARZ}: uruchom make -j1 drzewo-testowe')
    wpisy = (drzewo / INWENTARZ).read_text(encoding='utf-8').split('menuentry ')[1:]
    pasuje = [x for x in wpisy if ('Instalator' in x.split('{')[0]) == (rodzaj == 'instalator')]
    if len(pasuje) != 1:
        raise ValueError(f'{INWENTARZ}: oczekiwano jednego wpisu rodzaju {rodzaj}')
    linie = re.findall(r'(?m)^\s*multiboot2 (\S+)[ \t]*(.*?)\s*$', pasuje[0])
    if len(linie) != 1:
        raise ValueError(f'{INWENTARZ}: wpis musi mieć dokładnie jedno jądro')
    moduly = [(drzewo / p.lstrip('/'), e) for p, e in re.findall(r'(?m)^\s*module2 (\S+) (\S+)\s*$', pasuje[0]) if e not in pomin]
    return zbuduj(iso, jadro or drzewo / linie[0][0].lstrip('/'), moduly, linie[0][1] if parametry is None else parametry, rodzaj=rodzaj)


def z_obrazu(iso, zrodlo, parametry):
    """Pliki ISO zostają bez zmian; wymieniany jest tylko efi.img: wariant testowy BPR i BRB.CFG bez menu."""
    iso = Path(iso).absolute()
    if iso.name.upper() in ZASTRZEZONE or iso == Path(zrodlo).resolve():
        raise ValueError('kopia testowa nie może zastąpić ISO Live')
    program = bpr()
    with tempfile.TemporaryDirectory(prefix='iso-testowe-', dir=iso.parent) as t:
        t = Path(t)
        img, cfg = t / 'efi.img', t / 'BRB.CFG'
        _run('xorriso', '-osirrox', 'on', '-indev', zrodlo, '-extract', '/efi.img', img)
        img.chmod(0o600)
        _run('mcopy', '-i', img, '::/EFI/BURSZTYN/BRB.CFG', cfg)
        tekst = cfg.read_text(encoding='utf-8')
        glowa, pierwszy, *_ = tekst.split('\n[wpis]\n')
        glowa = re.sub(r'(?m)^limit_czasu = .*$', 'limit_czasu = 0', glowa)
        pierwszy, a = re.subn(r'(?m)^rodzaj = system$', 'rodzaj = diagnostyczny', pierwszy)
        pierwszy, b = re.subn(r'(?m)^parametry = "(.*)"$', lambda m: f'parametry = "{m[1]} {parametry}"', pierwszy)
        if (a, b) != (1, 1):
            raise ValueError('BRB.CFG: pierwszy wpis nie jest wpisem systemu')
        cfg.write_text(f'{glowa}\n[wpis]\n{pierwszy.rstrip()}\n', encoding='utf-8')
        _run('mcopy', '-o', '-i', img, program, '::/EFI/BOOT/BOOTX64.EFI')
        _run('mcopy', '-o', '-i', img, cfg, '::/EFI/BURSZTYN/BRB.CFG')
        _run('xorriso', '-osirrox', 'on', '-indev', zrodlo, '-extract', '/', t / 'pliki')
        _run('chmod', '-R', 'u+w', t / 'pliki')
        shutil.copyfile(img, t / 'pliki/efi.img')
        gotowe = t / 'gotowe.iso'
        _run('xorriso', '-as', 'mkisofs', '-o', gotowe, '-V', ETYKIETA, '-iso-level', '3', '-R', '-e', 'efi.img', '-no-emul-boot',
             t / 'pliki')
        mbr_usb.dopisz(gotowe, img.stat().st_size)
        gotowe.replace(iso)
        return cfg.read_text(encoding='utf-8')


def przesuniecie_jadra(log):
    """Adres fizyczny minus wirtualny obrazu jądra: BPR wybiera wolne miejsce i zapisuje je na porcie szeregowym.

    Dawny rozruch ładował jądro zawsze pod p_paddr, więc testy czytały symbole poleceniem xp bez przeliczenia.
    """
    d = {int(c, 16) - int(p, 16) for p, c in re.findall(
        r'\[BRB\] R2: seg\d+ wirt=0x[0-9A-F]+ p_paddr=0x([0-9A-F]+) offset=0x[0-9A-F]+ cel_fiz=0x([0-9A-F]+)', log)}
    if len(d) != 1:
        raise RuntimeError(f'log BPR nie podaje jednoznacznego przesunięcia jądra: {sorted(d)}')
    return d.pop()


def oprogramowanie_uefi(katalog=None):
    """OVMF do odczytu i świeża kopia zmiennych (pliki hosta nie są zmieniane); bez katalogu kopia znika z końcem procesu."""
    if katalog is None:
        katalog = tempfile.mkdtemp(prefix='ovmf-')
        atexit.register(shutil.rmtree, katalog, ignore_errors=True)
    for code, zmienne in OVMF:
        if Path(code).is_file() and Path(zmienne).is_file():
            kopia = Path(katalog) / 'OVMF_VARS.fd'
            shutil.copyfile(zmienne, kopia)
            return ['-drive', f'if=pflash,format=raw,readonly=on,file={code}', '-drive', f'if=pflash,format=raw,file={kopia}']
    raise RuntimeError('Brak OVMF CODE/VARS (pakiet ovmf); Bursztyn OS wymaga UEFI')


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--iso', required=True)
    a.add_argument('--jadro', required=True)
    a.add_argument('--modul', action='append', default=[], metavar='PLIK=ETYKIETA')
    a.add_argument('--parametry', default='')
    o = a.parse_args()
    zbuduj(o.iso, o.jadro, [m.rsplit('=', 1) for m in o.modul], o.parametry)
    print(f'[ISO-TEST] {o.iso}: {o.parametry or "bez parametrów"}')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as e:
        sys.exit(f'[ISO-TEST] BŁĄD: {e}')
