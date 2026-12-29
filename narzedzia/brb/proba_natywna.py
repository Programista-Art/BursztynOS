#!/usr/bin/env python3
"""Ręczna próba natywnej instalacji BPR. NIE uruchamia QEMU: przygotowuje pliki, wypisuje polecenia i sprawdza dowody.

  proba_natywna.py przygotuj          kopia głównego ISO Live, nowy pusty dysk i prywatne zmienne UEFI
  proba_natywna.py polecenia PRÓBA    polecenia następnego kroku: najpierw `live` i `instalacja`, po ukończonej
                                      instalacji `dysk` (bez ISO), a po udanym starcie z dysku `dysk-s3`
  proba_natywna.py sprawdz PRÓBA      pliki na ESP dysku testowego i logi konsoli szeregowej

`dysk-s3` to osobny start na KOPII dysku, z domyślną konfiguracją S3 w OVMF (`dysk` ma S3 wyłączone, jak wcześniejsze
próby). Wszystko leży w .brb-build/bpr-natywny/proba-*/; dyski i urządzenia hosta nie są używane.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

import dev_workflow as W
import proba_instalatora as P

KAT = W.ROOT / '.brb-build/bpr-natywny'
ISO, DYSK, DYSK_S3 = 'BursztynOS-PROBA-NATYWNA.iso', 'cel-natywny.img', 'cel-natywny-s3.img'
DYSK_MIB = 4096
ETAPY = (('live', 'Start systemu Live z ISO przez BPR, bez żadnego dysku'),
         ('instalacja', 'Instalacja: w menu BPR wybierz "Instalator Bursztyn OS", zainstaluj na dysku testowym i wyłącz maszynę'),
         ('dysk', 'Start z zainstalowanego dysku, bez ISO'),
         ('dysk-s3', 'Osobny start kopii dysku z domyślną konfiguracją S3 w OVMF, bez ISO'))
PLIKI_ESP = {'/EFI/BOOT/BOOTX64.EFI', '/EFI/BURSZTYN/BRB.CFG', '/BOOT/JADRO_A.BIN'}


def sprawdz_dysk(obraz, kat, bpr, jadro, jadro_b=None):
    """Zainstalowany dysk bez QEMU (`jadro_b`: oczekiwane jądro slotu B po aktualizacji A/B): ESP czytana przez fsck.fat i mtools (kod niezależny od instalatora), a potem produkcyjny kod
    BPR na modelu firmware. Obraz jest otwierany tylko do odczytu. Zwraca opisy wyników albo zgłasza RuntimeError."""
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C')
    oczekiwane = PLIKI_ESP | ({'/BOOT/JADRO_B.BIN'} if jadro_b else set())

    def wymagaj(warunek, opis):
        if not warunek:
            raise RuntimeError(opis)
    with tempfile.TemporaryDirectory(dir=kat) as t:
        t = Path(t)
        esp = t / 'esp.img'
        subprocess.run(['dd', f'if={obraz}', f'of={esp}', 'bs=1M', 'skip=1', 'count=512', 'conv=sparse', 'status=none'], check=True)
        f = subprocess.run(['fsck.fat', '-n', esp], capture_output=True, text=True, env=env)
        wymagaj(f.returncode == 0 and 'there is no' not in f.stdout, f'fsck.fat: {f.stdout}{f.stderr}')
        lista = subprocess.run(['mdir', '-/', '-b', '-i', esp, '::/'], capture_output=True, text=True, check=True, env=env).stdout
        pliki = {x[2:].upper() for x in lista.split() if not x.endswith('/')}
        wymagaj(pliki == oczekiwane, f'pliki na ESP: {sorted(pliki)}')
        for sc in oczekiwane:
            subprocess.run(['mcopy', '-n', '-i', esp, f'::{sc}', t / Path(sc).name], check=True, env=env, capture_output=True)
        program, cfg = (t / 'BOOTX64.EFI').read_bytes(), (t / 'BRB.CFG').read_bytes()
        wymagaj(program == Path(bpr).read_bytes(), 'BPR na dysku różni się od BPR z ISO')
        wymagaj((t / 'JADRO_A.BIN').read_bytes() == Path(jadro).read_bytes(), 'jądro na dysku różni się od jądra z ISO')
        wymagaj(not jadro_b or (t / 'JADRO_B.BIN').read_bytes() == Path(jadro_b).read_bytes(), 'jądro slotu B inne niż w pakiecie aktualizacji')
        wymagaj(b'GRUB' not in program and b'grub' not in cfg.lower(), 'ślad GRUB w plikach rozruchowych')
        prog = t / 'sprawdz'
        subprocess.run([os.environ.get('HOST_CXX', 'g++-13'), '-std=c++17', '-O1', '-Wall', '-Wextra', '-DBRB_TEST_HOSTA', '-I.',
                        'narzedzia/brb/sprawdz_dysk_bpr.cpp', 'rozruch/brb/uefi/cel_zainstalowany.cpp',
                        *(f'rozruch/brb/wspolne/{m}.cpp' for m in ('konfiguracja', 'zainstalowany', 'sha256', 'iso9660', 'elf64',
                          'moduly_rozruchu', 'pamiec_podstawowa', 'log_szeregowy')), '-o', prog], cwd=W.ROOT, check=True)
        w = subprocess.run([prog, obraz, t / 'BRB.CFG', t / 'JADRO_A.BIN', *([t / 'JADRO_B.BIN'] if jadro_b else [])], capture_output=True, text=True)
        wymagaj(w.returncode == 0, w.stdout.strip() or w.stderr.strip())
    return ['OK ESP: fsck.fat bez uwag, dokładnie ' + ('4 pliki (BPR, BRB.CFG, jądra A i B), zgodne z ISO i pakietem'
            if jadro_b else '3 pliki (BPR, BRB.CFG, jądro), zgodne z ISO') + ', bez GRUB', *w.stdout.strip().splitlines()]


def sumy_iso(iso):
    """(BPR, jądro) wyjęte z ISO do porównania z dyskiem."""
    for sc, cel in (('/BOOT/INSTALLER/BPRX64.EFI', 'bpr.efi'), ('/BOOT/SYSTEM_OPERACYJNY.BIN', 'jadro.bin')):
        p = iso.parent / cel
        if not p.is_file():
            subprocess.run(['xorriso', '-osirrox', 'on', '-indev', iso, '-extract', sc, p], check=True, capture_output=True)
    return iso.parent / 'bpr.efi', iso.parent / 'jadro.bin'


def przygotuj(_):
    if not W.ISO.is_file() or W.sha(W.ISO) != json.loads(W.MANIFEST.read_text())['sha256_iso']:
        raise SystemExit('Brak aktualnego ISO. Najpierw: make -j1 iso-brb-live MUZYKA_W_ISO=0')
    p = KAT / time.strftime('proba-%Y%m%d-%H%M%S')
    p.mkdir(parents=True)                              # nowa próba nigdy nie nadpisuje poprzedniej
    shutil.copyfile(W.ISO, p / ISO)
    opis = P.wymagaj_rozruchu(p / ISO, p)
    bpr, jadro = sumy_iso(p / ISO)
    wykaz = {'iso': W.sha(p / ISO), 'bpr': W.sha(bpr), 'jadro': W.sha(jadro)}
    if wykaz['bpr'] != W.sha(W.EFI) or wykaz['jadro'] != W.sha(W.PUBLIC):
        raise SystemExit('ISO nie zawiera bieżącego BPR albo jądra')
    with open(p / DYSK, 'xb') as f:
        f.truncate(DYSK_MIB << 20)                     # plik rzadki: miejsce zajmuje dopiero zapis
    for e, _ in ETAPY:
        shutil.copyfile('/usr/share/OVMF/OVMF_VARS_4M.fd', p / f'VARS-{e}.fd')
        (p / f'VARS-{e}.fd').chmod(0o600)
    W.zapis(p / 'wykaz.json', wykaz)
    print(f'{opis}\nPróba: {p}\n' + '\n'.join(f'SHA-256 {n}: {h}' for n, h in wykaz.items())
          + f'\nDalej: python3 narzedzia/brb/proba_natywna.py polecenia {p.name}')


def katalog(nazwa):
    p = KAT / nazwa
    if not re.fullmatch(r'proba-\d{8}-\d{6}', nazwa) or p.is_symlink() or not (p / 'wykaz.json').is_file():
        raise SystemExit(f'Nie ma próby {nazwa} w {KAT}')
    pliki = [(p / DYSK, DYSK_MIB << 20), (p / ISO, None), *((p / f'VARS-{e}.fd', None) for e, _ in ETAPY)]
    for f, n in pliki:
        if not os.path.lexists(f) or not P.prywatny(f, n):
            raise SystemExit(f'{f}: brak pliku albo nie jest to prywatny plik tej próby. Przygotuj nową próbę')
    wykaz = json.loads((p / 'wykaz.json').read_text())
    if W.sha(p / ISO) != wykaz['iso']:
        raise SystemExit(f'{p / ISO}: suma inna niż przy przygotowaniu próby. Przygotuj nową próbę')
    return p


def log(p, etap):
    f = p / f'{p.name}-{etap}.obciazenie.log'
    return f.read_text(errors='replace') if f.is_file() else ''


def stan_dysku(p):
    """(opisy, None) dla poprawnej instalacji, inaczej ([], przyczyna)."""
    if not (p / DYSK).stat().st_blocks:
        return [], 'dysk testowy jest pusty'
    try:
        return sprawdz_dysk(p / DYSK, p, *sumy_iso(p / ISO)), None
    except (RuntimeError, subprocess.CalledProcessError) as e:
        return [], str(e)


def argumenty(p, etap):
    """Polecenie QEMU etapu; odmowa, gdy używałoby czegokolwiek poza plikami tej próby."""
    opcje = argparse.Namespace(qemu='qemu-system-x86_64', ram='2048', siec='0', audiodev=None, code=P.CODE)
    W.ISO, glowne = p / ISO, W.ISO
    q = W.qemu_args(opcje, p / f'VARS-{etap}.fd')
    W.ISO = glowne
    zapis, odczyt = {str(p / f'VARS-{etap}.fd')}, {P.CODE}
    if etap.startswith('dysk'):
        i = next(i for i, x in enumerate(q) if 'media=cdrom' in x)
        q = q[:i - 1] + ([] if etap == 'dysk-s3' else ['-global', 'PIIX4_PM.disable_s3=1'])
    else:
        odczyt.add(str(p / ISO))
    if etap != 'live':
        dysk = str(p / (DYSK_S3 if etap == 'dysk-s3' else DYSK))
        zapis.add(dysk)
        q += ['-drive', f'if=none,id=cel,format=raw,file={dysk}', '-device', 'virtio-blk-pci,drive=cel,disable-legacy=on']
    if P.napedy(q) != (zapis, odczyt):
        raise SystemExit(f'Polecenie etapu {etap} używa innych plików niż pliki próby')
    return q


def polecenia(o):
    p = katalog(o.proba)
    etapy = ('live', 'instalacja')
    if (p / DYSK).stat().st_blocks:                    # instalacja tylko na pusty dysk, start tylko z ukończonej instalacji
        opisy, powod = stan_dysku(p)
        if powod:
            raise SystemExit(f'Dysk testowy nie zawiera ukończonej instalacji: {powod}\nPrzygotuj nową próbę')
        etapy = ('dysk',)
        if all(z in log(p, 'dysk') for z in W.PULPIT):
            etapy = ('dysk-s3',)
            if not (p / DYSK_S3).exists():
                subprocess.run(['cp', '--sparse=always', '--reflink=auto', p / DYSK, p / DYSK_S3], check=True)
    ram = W.profil_ram('2048')
    for etap, opis in ETAPY:
        if etap in etapy:
            print(f'# {opis}\n{P.uruchomienie(argumenty(p, etap), f"{o.proba}-{etap}", p, ram)}\n')
    if etapy[-1] != 'dysk-s3':
        print('# Po zakończeniu uruchom to samo narzędzie ponownie; wypisze następne polecenie.')


def z_dysku(t, bsp):
    """Dowody startu zainstalowanego systemu w jednym logu konsoli szeregowej."""
    return {
        'BPR uruchomiony z dysku, wpis systemu zainstalowanego': '[BRB] etap 1' in t and 'rodzaj=zainstalowany' in t,
        'BPR jednoznacznie rozpoznał dysk startowy, ESP i BSP2': '[BRB] zainstalowany: cel zidentyfikowany jednoznacznie' in t,
        'jądro z ESP zgodne z przypiętym skrótem': '[BRB] zainstalowany: skrot jadra zgodny' in t,
        'jądro zamontowało BSP2 wskazaną przez BPR': bool(bsp) and f'bursztyn.bsp={bsp}' in t and '[BSP] Wybrano wolumin wskazany przez BPR' in t,
        'pulpit zainstalowanego systemu gotowy': all(z in t for z in W.PULPIT),
        'GRUB nie był uruchomiony': bool(t) and 'GRUB' not in t,
        'brak awarii jądra i błędu krytycznego': bool(t) and not any(z in t for z in W.AWARIE),
    }


def sprawdz(o):
    p = katalog(o.proba)
    inst, live = log(p, 'instalacja'), log(p, 'live')
    opisy, powod = stan_dysku(p)
    for x in opisy or [f'Dysk: {powod}']:
        print(x)
    bsp = next((x.split('bsp=')[1] for x in opisy if 'bsp=' in x), '')
    wyniki = {
        'Live: BPR i start do pulpitu bez dysku': '[BRB] etap 1' in live and all(z in live for z in W.PULPIT),
        'instalacja: źródła, BPR i jądro sprawdzone przed pierwszym zapisem':
            '[INSTALL] BOOT PAYLOAD: BPR' in inst and '[INSTALL] SOURCES OK, TARGET OK' in inst,
        'instalacja: BPR, BRB.CFG i jądro zweryfikowane odczytem z dysku': '[INSTALL] VERIFY ESP OK' in inst,
        'instalacja: ukończona': '[INSTALL] COMPLETE verified' in inst and '[INSTALL] Instalacja nie powiodla sie' not in inst,
        'dysk: pliki rozruchowe kompletne i zgodne z ISO': bool(opisy),
        **{f'start z dysku: {n}': w for n, w in z_dysku(log(p, 'dysk'), bsp).items()},
        **{f'start z dysku, S3 włączone: {n}': w for n, w in z_dysku(log(p, 'dysk-s3'), bsp).items()},
    }
    for n, ok in wyniki.items():
        print(('TAK  ' if ok else 'NIE  ') + n)
    for e, _ in ETAPY:
        if not log(p, e):
            print(f'Etap {e}: brak logu, polecenie nie było uruchomione')
    nvs = [x.strip() for x in log(p, 'dysk-s3').splitlines() if 'ACPI NVS' in x or 'OBRAZ_NA_ACPI' in x]
    if nvs:
        print('S3, wiersze o ACPI NVS:\n  ' + '\n  '.join(nvs[:8]))
    return 0 if all(wyniki.values()) else 1


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    s = a.add_subparsers(dest='co', required=True)
    s.add_parser('przygotuj')
    for n in ('polecenia', 'sprawdz'):
        s.add_parser(n).add_argument('proba')
    o = a.parse_args()
    return {'przygotuj': przygotuj, 'polecenia': polecenia, 'sprawdz': sprawdz}[o.co](o)


if __name__ == '__main__':
    sys.exit(main())
