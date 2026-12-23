#!/usr/bin/env python3
"""Lokalna budowa i uruchamianie Live BRB, z osobnym drzewem roboczym."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import uuid

import blokada_qemu
from dev_metadata import PUBLIKACJA, audit_dev
import straznik_zasobow_6r as zasoby

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from package_release_kernel import loads

ROOT = Path(__file__).resolve().parents[2]
DEV = ROOT / '.brb-build/local-brb-dev/workflow'
WORK = DEV / 'budowa'
ISO = PUBLIKACJA   # jedyna ścieżka publikacji i startu: katalog główny repozytorium
KERNEL = WORK / 'system_operacyjny.bin'
EFI = WORK / '.brb-build/uefi/brb-x64.efi'
PUBLIC = WORK / 'lokalne/system_operacyjny.bin'
PACK = WORK / 'lokalne'
MANIFEST = PACK / 'iso-brb6-manifest.json'
SOURCES = {'jadro', 'programy', 'sterowniki', 'rozruch', 'biblioteki', 'bsf',
           'bursztyn_ui', 'gry', 'obrazy', 'ikonki', 'czcionki', 'dane', 'narzedzia', 'image', 'testy'}
ROOT_FILES = {'Makefile', 'LICENSE.md', 'NOTICE', 'TRADEMARKS.md', 'cytaty.txt', 'dzwiek.wav',
              'aktualizacja_klucz.h', 'bur_v2_linker.ld', 'entropia.cpp', 'entropia.h',
              'shell_font.h', 'uklad_procesu.h'}
GENERATED_HEADERS = {'jadro/gui/logo_maska_dane.h', 'jadro/gui/napisy_powitania_dane.h',
                     'jadro/aktualizacja/aktualizacja_klucz.h'}

# Pamięć gościa [MiB]. 2048 działało w przyjętej sesji KVM int-walid-1; pozostałe czekają na próbę natywną.
RAM_DOZWOLONY = (1024, 2048, 4096)
RAM_ZWERYFIKOWANY = (2048,)
NARZUT_QEMU_MIB = 512     # zmierzony szczyt całej scope (QEMU i używana pamięć gościa 2 GiB): 446 MiB
REZERWA_HOSTA_MIB = 1280  # próg P1 strażnika (1,25 GiB)
PULPIT = ('[SYSTEM] Pulpit gotowy.', 'System operacyjny gotowy!', '[WM] Initial Desktop ready')
AWARIE = ('KERNEL-PANIC', '[PANIC]', 'BSOD', 'KRYTYCZNY BLAD', '#PF Page Fault', '#DF Double Fault')


def profil_ram(tekst):
    """Limity scope i wymagana pamięć hosta dla RAM gościa. Dla 2048 MiB limity scope są takie jak dotąd."""
    if tekst not in map(str, RAM_DOZWOLONY):
        raise RuntimeError(f'Nieobsługiwana wartość RAM={tekst!r}; dozwolone [MiB]: '
                           + ', '.join(map(str, RAM_DOZWOLONY)))
    ram = int(tekst)
    return {'ram': ram, 'high': ram + 768, 'max': ram + 1024,
            'host': ram + NARZUT_QEMU_MIB + REZERWA_HOSTA_MIB}


def run(cmd, cwd=ROOT, env=None):
    subprocess.run([str(x) for x in cmd], cwd=cwd, env=env, check=True)


def sha(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def zapis(path, data):
    tmp = path.with_suffix('.tmp')
    tmp.write_text(json.dumps(data, indent=2, ensure_ascii=False) + '\n')
    tmp.replace(path)


def compiler(name):
    path = shutil.which(name)
    if not path:
        raise RuntimeError(f'Brak kompilatora {name}')
    version = subprocess.check_output([path, '-dumpfullversion'], text=True).strip()
    if version.split('.')[0] != '13':
        raise RuntimeError(f'Wymagany GCC/G++ 13: {name} ({version})')
    return str(Path(path).resolve())


def sync():
    names = subprocess.check_output(['git', 'ls-files', '-z', '--cached', '--others',
                                     '--exclude-standard'], cwd=ROOT).split(b'\0')
    # Opcjonalne zasoby użytkownika mogą być ignorowane przez Git.
    for directory in ('dane/muzyka', 'dane/zdjecia', 'obrazy/tapety', 'czcionki'):
        names.extend(os.fsencode(str(p.relative_to(ROOT))) for p in (ROOT / directory).rglob('*')
                     if p.is_file())
    files = {}
    for name in names:
        if not name:
            continue
        rel = Path(os.fsdecode(name))
        if rel.parts[0] not in SOURCES and str(rel) not in ROOT_FILES:
            if len(rel.parts) != 1 or rel.suffix not in {'.c', '.cpp', '.h', '.S', '.ld'}:
                continue
        src = ROOT / rel
        if not src.is_file():
            continue
        files[str(rel)] = sha(src)
    state = DEV / 'zrodla.json'
    old = json.loads(state.read_text()) if state.exists() else {}
    for name in old.keys() - files.keys():
        (WORK / name).unlink(missing_ok=True)
    for name, digest in files.items():
        dest = WORK / name
        if name in GENERATED_HEADERS and old.get(name) == digest and dest.is_file():
            continue
        if not dest.is_file() or sha(dest) != digest:
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / name, dest)
    zapis(state, files)
    return files


def build(o):
    cc, cxx = compiler(o.cc), compiler(o.cxx)
    sources = sync()
    env = dict(os.environ)
    for key in list(env):
        if key.startswith(('BURSZTYN', 'BRB', 'HUSARZ')) or key in {
            'MAKEFLAGS', 'MFLAGS', 'MAKEOVERRIDES', 'GNUMAKEFLAGS', 'BUR_FORMAT',
            'BSF_PROFILE', 'CROSS', 'TAPETY_DIR', 'NAPISY_POWITANIA_HOSTCXX'
        }:
            env.pop(key)
    # Własne drzewo, stały zestaw flag; przy zmianie wejść kompilacji
    # wymuszamy przebudowę również zależności nieujętych w starych regułach.
    config = {'cc': cc, 'cxx': cxx, 'cc_sha256': sha(Path(cc)), 'cxx_sha256': sha(Path(cxx)),
              'wideo': o.wideo, 'odswiezanie': o.odswiezanie, 'muzyka': o.muzyka}
    state = DEV / 'budowa.json'
    publication = DEV / 'pakowanie.json'
    previous = json.loads(state.read_text()) if state.exists() else None
    packed = json.loads(publication.read_text()) if publication.exists() else None
    built_sources = previous['sources'] if previous else {}
    packaging_only = {'narzedzia/brb/dev_workflow.py', 'narzedzia/brb/dev_metadata.py',
                      'narzedzia/brb/zbuduj_iso_brb6.py'}
    force = previous is None or previous['config'] != config or any(
        name == 'Makefile' or (name.startswith('narzedzia/') and name not in packaging_only)
        or name not in sources
        for name in sources.keys() | built_sources.keys() if sources.get(name) != built_sources.get(name))
    args = ['make', '-j1', f'CC={cc}', f'CXX={cxx}', f'NAPISY_POWITANIA_HOSTCXX={cxx}',
            'CROSS=x86_64-linux-gnu-', 'BRB_BUILD=.brb-build', f'MUZYKA_W_ISO={o.muzyka}']
    env['MUZYKA_W_ISO'] = o.muzyka
    outputs = {'jadro': KERNEL, 'efi': EFI, 'tapety': WORK / 'tapety.pak',
               'ustawienia': WORK / 'ustawienia.bin', 'instalator': WORK / '.installer-build/BOOTX64.EFI'}
    inputs = {'config': config, 'sources': sources}
    if all(path.is_file() for path in outputs.values()):
        inputs.update({key: sha(path) for key, path in outputs.items()})
    if previous != inputs:
        if previous and any(inputs.get(key) != previous.get(key) for key in outputs):
            force = True
        print('[BRB-DEV] Budowa lokalnego jądra, aplikacji, BRB i ładunku instalatora.', flush=True)
        run(args + (['-B'] if force else []) + ['all', 'ustawienia_blob.o', 'brb-uefi',
                                               '.installer-build/BOOTX64.EFI'], WORK, env)
        inputs.update({key: sha(path) for key, path in outputs.items()})
        zapis(state, inputs)
    else:
        print('[BRB-DEV] Wejścia i pliki budowy bez zmian.', flush=True)
    PACK.mkdir(exist_ok=True)
    if packed != inputs or not ISO.is_file() or not MANIFEST.is_file() or not PUBLIC.is_file():
        publication.unlink(missing_ok=True)   # przerwane pakowanie nie może później uchodzić za aktualne
        print('[BRB-DEV] Pakowanie lokalnego ISO Live.', flush=True)
        run([sys.executable, 'narzedzia/package_release_kernel.py', KERNEL, PUBLIC,
             'x86_64-linux-gnu-objcopy'], WORK, env)
        epoch = subprocess.check_output(['git', 'log', '-1', '--format=%ct'], cwd=ROOT, text=True).strip()
        candidate = PACK / ISO.name
        run([sys.executable, 'narzedzia/brb/zbuduj_iso_brb6.py', '--brb', EFI, '--jadro', PUBLIC,
             '--tapety', WORK / 'tapety.pak', '--instalator-efi', WORK / '.installer-build/BOOTX64.EFI',
             '--katalog', PACK, '--iso', candidate, '--epoka', epoch, '--wideo', o.wideo,
             '--odswiezanie', o.odswiezanie, '--lokalne-dev'], WORK, env)
        validate(candidate, env)
        candidate.replace(ISO)
        manifest = json.loads(MANIFEST.read_text())
        manifest['iso'] = os.path.relpath(ISO, WORK)
        zapis(MANIFEST, manifest)
        zapis(publication, inputs)
    else:
        validate(ISO, env)
    digest = json.loads(MANIFEST.read_text())['sha256_iso']
    print(f'[BRB-DEV] Gotowe lokalne ISO: {ISO}\n[BRB-DEV] SHA-256: {digest}', flush=True)
    return digest


def validate(iso, env):
    manifest = json.loads(MANIFEST.read_text())
    if sha(iso) != manifest['sha256_iso']:
        raise RuntimeError(f'SHA-256 ISO niezgodny z manifestem: {iso}. Usuń ten plik i ponów make iso-brb-live')
    modules = manifest['pliki_iso_modulow']
    if (loads(KERNEL.read_bytes()) != loads(PUBLIC.read_bytes())
            or modules['/BOOT/SYSTEM_OPERACYJNY.BIN']['sha256'] != sha(PUBLIC)
            or manifest['efi_img']['pliki']['/EFI/BOOT/BOOTX64.EFI']['sha256'] != sha(EFI)
            or modules['/BOOT/TAPETY.PAK']['sha256'] != sha(WORK / 'tapety.pak')
            or modules['/BOOT/INSTALLER/BOOTX64.EFI']['sha256'] != sha(WORK / '.installer-build/BOOTX64.EFI')):
        raise RuntimeError('Niezgodność ISO z bieżącymi artefaktami budowy')
    run([sys.executable, 'narzedzia/brb/waliduj_iso_brb.py', iso, '--faza6', MANIFEST,
         '--raport', PACK / 'walidacja-iso6.json'], WORK, env)
    run([sys.executable, 'narzedzia/verify_bsf_iso.py', iso, '--brb'], WORK, env)
    audit_dev(iso, env)


def qemu_args(o, vars_path):
    # Maszyna i CPU jak w przyjętej sesji int-walid-1. Domyślny model CPU QEMU nie ma RDRAND, a bez RDRAND
    # i VirtIO-RNG jądro celowo zatrzymuje start przed pulpitem (brak entropii dla ASLR).
    return [o.qemu, '-machine', 'pc,hpet=on', '-cpu', 'max', '-accel', 'kvm',
            '-m', str(profil_ram(o.ram)['ram']), '-smp', '1',
            '-drive', f'if=pflash,format=raw,readonly=on,file={o.code}',
            '-drive', f'if=pflash,format=raw,file={vars_path}',
            '-vga', 'std', '-global', 'VGA.vgamem_mb=64', '-display', 'sdl',
            '-serial', 'stdio', '-monitor', 'none', '-device', 'virtio-keyboard-pci',
            '-device', 'virtio-mouse-pci', '-device', 'virtio-tablet-pci', '-nic', 'none',
            '-drive', f'media=cdrom,format=raw,readonly=on,file={ISO}', '-boot', 'order=d']


def wymagaj_pamieci(p):
    wolne = zasoby.meminfo().get('MemAvailable', 0) // zasoby.MIB
    if wolne < p['host']:
        raise RuntimeError(f"MemAvailable {wolne} MiB, wymagane {p['host']} MiB dla RAM={p['ram']} — odmowa "
                           'uruchomienia QEMU. Zamknij programy albo wybierz mniejszy RAM')


def wynik_startu(log):
    """Kod wyjścia QEMU nie dowodzi startu systemu; rozstrzyga konsola szeregowa."""
    tekst = log.read_text(errors='replace') if log.is_file() else ''
    awaria = next((w.strip() for w in tekst.splitlines() if any(z in w for z in AWARIE)), None)
    if awaria:
        return False, awaria
    brak = [z for z in PULPIT if z not in tekst]
    return not brak, 'brak w konsoli szeregowej: ' + ', '.join(brak) if brak else 'pulpit gotowy'


def launch(o):
    p = profil_ram(o.ram)
    with blokada_qemu.WylacznoscQemu(0):
        wymagaj_pamieci(p)
        if not ISO.is_file() or not Path(o.code).is_file() or not Path(o.vars).is_file():
            raise RuntimeError('Brak ISO lub kompletu OVMF CODE/VARS')
        if not o.sha_iso or sha(ISO) != o.sha_iso:
            raise RuntimeError('ISO nie jest obrazem sprawdzonym w tej budowie — odmowa uruchomienia QEMU')
        with tempfile.TemporaryDirectory(prefix='ovmf-', dir=DEV) as tmp:
            private = Path(tmp) / 'VARS.fd'
            shutil.copyfile(o.vars, private)
            wymagaj_pamieci(p)
            run(qemu_args(o, private))


def main():
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('mode', choices=['buduj', 'uruchom', 'polecenie', 'wewnatrz'])
    a.add_argument('--cc', default='x86_64-linux-gnu-gcc-13')
    a.add_argument('--cxx', default='x86_64-linux-gnu-g++-13')
    a.add_argument('--qemu', default='qemu-system-x86_64')
    a.add_argument('--code', default='/usr/share/OVMF/OVMF_CODE_4M.fd')
    a.add_argument('--vars', default='/usr/share/OVMF/OVMF_VARS_4M.fd')
    a.add_argument('--ram', default='2048', help='pamięć gościa [MiB]: 1024, 2048 albo 4096')
    a.add_argument('--sha-iso', help=argparse.SUPPRESS)
    a.add_argument('--wideo', default='1280x720')
    a.add_argument('--odswiezanie', default='60')
    a.add_argument('--muzyka', default='0')
    o = a.parse_args()
    p = profil_ram(o.ram)
    if o.mode == 'polecenie':
        print(shlex.join(qemu_args(o, DEV / 'ovmf-PRYWATNE/VARS.fd')))
        return
    if o.mode == 'wewnatrz':
        scope = zasoby.cgroup_procesu('self') or ''
        if not Path(scope).name.startswith('brb-obc-brb-dev-'):
            raise RuntimeError('Brak chronionej scope uruchamiacza BRB-DEV')
        launch(o)
        return
    DEV.mkdir(parents=True, exist_ok=True)
    with (DEV / '.blokada').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if o.mode == 'uruchom':
            wymagaj_pamieci(p)   # odmowa przed budową, nie po niej
        try:
            digest = build(o)
        except (RuntimeError, OSError, ValueError, KeyError, subprocess.CalledProcessError) as e:
            stare = f' Plik {ISO.name} pochodzi z wcześniejszej budowy.' if ISO.is_file() else ''
            raise RuntimeError(f'{e}\n[BRB-DEV] Nowego ISO nie opublikowano, QEMU nie uruchomiono.{stare}') from e
        if o.mode == 'uruchom':
            wymagaj_pamieci(p)
            if p['ram'] not in RAM_ZWERYFIKOWANY:
                print(f"[BRB-DEV] UWAGA: RAM={p['ram']} nie ma jeszcze potwierdzonego startu do pulpitu.", flush=True)
            ident = 'brb-dev-' + uuid.uuid4().hex[:12]
            log = DEV / 'uruchomienia' / (ident + '.obciazenie.log')
            print(f'[BRB-DEV] Konsola szeregowa: {log}', flush=True)
            # Bez --qemu: ten przełącznik uruchamiacza ustawia tylko stały próg 4096 MiB sesji formalnych.
            # Strażnik, jego progi, bramka wejścia, wyłączność i osobna scope działają jak dotąd.
            run([sys.executable, ROOT / 'narzedzia/brb/uruchom_obciazenie.py',
                 '--id', ident, '--katalog', DEV / 'uruchomienia',
                 '--min-avail-mib', p['host'], '--memory-high', f"{p['high']}M", '--memory-max', f"{p['max']}M",
                 '--swap-max', '256M',
                 '--cpu-quota', '300%', '--limit', '86400', '--', sys.executable, __file__,
                 'wewnatrz', '--qemu', o.qemu, '--code', o.code, '--vars', o.vars,
                 '--ram', o.ram, '--sha-iso', digest])
            ok, opis = wynik_startu(log)
            if not ok:
                raise RuntimeError(f'System nie potwierdził pulpitu: {opis}')
            print('[BRB-DEV] Start do pulpitu potwierdzony w konsoli szeregowej.', flush=True)


if __name__ == '__main__':
    try:
        main()
    except (RuntimeError, OSError, subprocess.CalledProcessError) as e:
        sys.exit(f'[BRB-DEV] BŁĄD: {e}')
