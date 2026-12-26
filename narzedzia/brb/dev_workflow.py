#!/usr/bin/env python3
"""Lokalna budowa i uruchamianie Live BRB, z osobnym drzewem roboczym."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import uuid

import blokada_qemu
from dev_metadata import PUBLIKACJA, audit_dev
import straznik_zasobow_6r as zasoby
import waliduj_iso_brb as iso9660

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
# Urządzenia dokładnie jak w `make runuefi` (GRUB). Sieć użytkownika QEMU: bez uprawnień, mostu, TAP i przekierowań portów.
ARG_SIEC = ('-netdev', 'user,id=n1', '-device', 'virtio-net-pci,netdev=n1,disable-legacy=on')
ARG_KARTA = {'hda': ('-device', 'intel-hda', '-device', 'hda-output,audiodev=snd'),
             'ac97': ('-device', 'AC97,audiodev=snd')}
WYJSCIA_DZWIEKU = ('auto', 'pipewire', 'pa', 'alsa', 'sdl')   # tylko słyszalne; wav i none nie są odtwarzaniem
LAUNCHER = ROOT / 'rununix_virtio_latest.sh'                  # jedyne miejsce z wykrywaniem wyjść dźwięku hosta
BLAD_DZWIEKU = re.compile(r'^(qemu[^ :]*: )?(audio|sdl|alsa|pulseaudio|pa|pipewire)[^:\[\]]{0,24}: ')
MUZYKA = 'dane/muzyka/'            # źródło w repozytorium i katalog /dane/muzyka w systemie (Grajek, Eksplorator)
MUZYKA_PAK = '/BOOT/MUZYKA.PAK'
MUZYKA_WARTOSCI = {**dict.fromkeys(('1', 'tak', 'yes', 'true'), '1'), **dict.fromkeys(('', '0', 'nie', 'no', 'false'), '0')}
INTERFEJSY = ('tekst', 'grafika', 'auto')   # klucz interfejs w BRB.CFG; zmiana ponawia tylko pakowanie ISO
AWARIE = ('KERNEL-PANIC', '[PANIC]', 'BSOD', 'KRYTYCZNY BLAD', '#PF Page Fault', '#DF Double Fault')


def profil_ram(tekst):
    """Limity scope i wymagana pamięć hosta dla RAM gościa. Dla 2048 MiB limity scope są takie jak dotąd."""
    if tekst not in map(str, RAM_DOZWOLONY):
        raise RuntimeError(f'Nieobsługiwana wartość RAM={tekst!r}; dozwolone [MiB]: '
                           + ', '.join(map(str, RAM_DOZWOLONY)))
    ram = int(tekst)
    return {'ram': ram, 'high': ram + 768, 'max': ram + 1024,
            'host': ram + NARZUT_QEMU_MIB + REZERWA_HOSTA_MIB}


def sprawdz_opcje(o):
    for nazwa, wartosc, dozwolone in (('SIEC', o.siec, ('0', '1')), ('DZWIEK', o.dzwiek, ('auto', '0', '1')),
                                      ('AUDIO_BACKEND', o.wyjscie_dzwieku, WYJSCIA_DZWIEKU),
                                      ('QEMU_GUEST_AUDIO', o.karta_dzwieku, tuple(ARG_KARTA))):
        if wartosc not in dozwolone:
            raise RuntimeError(f'Nieobsługiwana wartość {nazwa}={wartosc!r}; dozwolone: ' + ', '.join(dozwolone))
    if o.muzyka.strip().lower() not in MUZYKA_WARTOSCI:
        raise RuntimeError(f'Nieobsługiwana wartość MUZYKA_W_ISO={o.muzyka!r}; dozwolone: 0, 1')
    o.muzyka = MUZYKA_WARTOSCI[o.muzyka.strip().lower()]
    if o.interfejs not in INTERFEJSY:
        raise RuntimeError(f'Nieobsługiwana wartość INTERFEJS={o.interfejs!r}; dozwolone: ' + ', '.join(INTERFEJSY))
    if o.audiodev and o.audiodev not in {f'{w},id=snd' for w in WYJSCIA_DZWIEKU[1:]}:
        raise RuntimeError(f'Nieobsługiwane wyjście dźwięku: {o.audiodev!r}')


def wybierz_dzwiek(o):
    """(wartość -audiodev albo None, opis). DZWIEK=1 bez działającego wyjścia hosta to odmowa, nie cicha zamiana."""
    if o.dzwiek == '0':
        return None, 'wyłączony (DZWIEK=0)'
    try:
        r = subprocess.run([str(LAUNCHER), '--audio-wybor', '--audio', o.wyjscie_dzwieku, '--guest-audio', o.karta_dzwieku],
                           env=dict(os.environ, QEMU=o.qemu), stdin=subprocess.DEVNULL, capture_output=True, text=True,
                           timeout=40)
        kod, wynik, opis = r.returncode, r.stdout.strip(), ' '.join(r.stderr.split())
    except (OSError, subprocess.TimeoutExpired) as e:
        kod, wynik, opis = 1, '', str(e)
    if kod == 0 and wynik in {f'{w},id=snd' for w in WYJSCIA_DZWIEKU[1:]}:
        return wynik, opis
    opis = f'host nie ma działającego wyjścia dźwięku: {opis or wynik or kod}'
    if o.dzwiek == '1':
        raise RuntimeError(f'DZWIEK=1, ale {opis}\nUruchom z DZWIEK=0 albo wybierz AUDIO_BACKEND=' + '|'.join(WYJSCIA_DZWIEKU))
    return None, f'UWAGA: maszyna bez dźwięku, {opis}'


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


def sync(muzyka):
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
        if not muzyka and str(rel).startswith(MUZYKA):
            continue   # MUZYKA_W_ISO=0: prywatne nagrania nie są czytane ani kopiowane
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
    sources = sync(o.muzyka == '1')
    # Muzyka trafia tylko do ISO: zmiana utworów albo MUZYKA_W_ISO ponawia pakowanie, nie kompilację.
    utwory = {n[len(MUZYKA):]: sources.pop(n) for n in list(sources) if n.startswith(MUZYKA)}
    utwory = {n: h for n, h in utwory.items() if '/' not in n and Path(n).suffix.lower() in ('.wav', '.mp3')}
    if o.muzyka == '1' and not utwory:
        raise RuntimeError(f'MUZYKA_W_ISO=1, ale {ROOT / MUZYKA} nie zawiera plików .wav ani .mp3. '
                           'Dodaj utwory albo użyj MUZYKA_W_ISO=0')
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
              'wideo': o.wideo, 'odswiezanie': o.odswiezanie}
    state = DEV / 'budowa.json'
    publication = DEV / 'pakowanie.json'
    previous = json.loads(state.read_text()) if state.exists() else None
    packed = json.loads(publication.read_text()) if publication.exists() else None
    built_sources = previous['sources'] if previous else {}
    # narzedzia/brb/: skrypty użyte przy kompilacji są jawnymi zależnościami w Makefile, reszta tylko pakuje i sprawdza.
    def packaging_only(name):
        return name.startswith('narzedzia/brb/') or name == 'narzedzia/package_muzyka.py'
    force = previous is None or previous['config'] != config or any(
        name == 'Makefile' or (name.startswith('narzedzia/') and not packaging_only(name))
        or name not in sources
        for name in sources.keys() | built_sources.keys() if sources.get(name) != built_sources.get(name))
    args = ['make', '-j1', f'CC={cc}', f'CXX={cxx}', f'NAPISY_POWITANIA_HOSTCXX={cxx}',
            'CROSS=x86_64-linux-gnu-', 'BRB_BUILD=.brb-build', 'MUZYKA_W_ISO=0']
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
    do_iso = dict(inputs, muzyka=utwory)
    if o.interfejs != 'tekst':
        do_iso['interfejs'] = o.interfejs
    if packed != do_iso or not ISO.is_file() or not MANIFEST.is_file() or not PUBLIC.is_file():
        publication.unlink(missing_ok=True)   # przerwane pakowanie nie może później uchodzić za aktualne
        print('[BRB-DEV] Pakowanie lokalnego ISO Live.', flush=True)
        run([sys.executable, 'narzedzia/package_release_kernel.py', KERNEL, PUBLIC,
             'x86_64-linux-gnu-objcopy'], WORK, env)
        epoch = subprocess.check_output(['git', 'log', '-1', '--format=%ct'], cwd=ROOT, text=True).strip()
        candidate = PACK / ISO.name
        run([sys.executable, 'narzedzia/brb/zbuduj_iso_brb6.py', '--brb', EFI, '--jadro', PUBLIC,
             '--tapety', WORK / 'tapety.pak', '--instalator-efi', WORK / '.installer-build/BOOTX64.EFI',
             '--katalog', PACK, '--iso', candidate, '--epoka', epoch, '--wideo', o.wideo,
             '--odswiezanie', o.odswiezanie, '--lokalne-dev',
             *([] if o.interfejs == 'tekst' else [f'--cfg-dodatkowe=--interfejs={o.interfejs}'])], WORK, env)
        validate(candidate, env, utwory)
        candidate.replace(ISO)
        manifest = json.loads(MANIFEST.read_text())
        manifest['iso'] = os.path.relpath(ISO, WORK)
        zapis(MANIFEST, manifest)
        zapis(publication, do_iso)
    else:
        validate(ISO, env, utwory)
    digest = json.loads(MANIFEST.read_text())['sha256_iso']
    print(f'[BRB-DEV] Gotowe lokalne ISO: {ISO}\n[BRB-DEV] SHA-256: {digest}', flush=True)
    return digest


def muzyka_z_iso(iso):
    """Nazwy i SHA-256 utworów w muzyka.pak odczytanym z gotowego ISO; {} bez modułu. Kontener: jadro/fs/galeria_pak.h."""
    dane = iso.read_bytes()
    pvd = next(d for t, _, d in iso9660.deskryptory(dane) if t == 1)
    drzewo = dict(iso9660.drzewo_iso(dane, iso9660.u32(pvd, 158), iso9660.u32(pvd, 166)))
    if MUZYKA_PAK not in drzewo:
        return {}
    poczatek = drzewo[MUZYKA_PAK]['lba'] * iso9660.SEKTOR
    pak = memoryview(dane)[poczatek:poczatek + drzewo[MUZYKA_PAK]['rozmiar']]
    magia, wersja, liczba, tabela = struct.unpack_from('<4sIII', pak)
    if magia != b'BZP3' or wersja != 1 or hashlib.sha256(pak[48:48 + tabela]).digest() != pak[16:48]:
        raise RuntimeError('Uszkodzony muzyka.pak w ISO')
    wynik, p = {}, 48
    for _ in range(liczba):
        dl = pak[p]
        nazwa = bytes(pak[p + 1:p + 1 + dl]).decode()
        rozmiar, gdzie, _ = struct.unpack_from('<III', pak, p + 1 + dl)
        wynik[nazwa] = hashlib.sha256(pak[gdzie:gdzie + rozmiar]).hexdigest()
        p += 1 + dl + 12
    if len({n.lower() for n in wynik}) != liczba:
        raise RuntimeError('Nazwy utworów w dane/muzyka różnią się tylko wielkością liter; jądro odrzuciłoby cały moduł')
    return wynik


def sprawdz_muzyke(iso, utwory):
    """Zawartość gotowego ISO zgodna ze źródłem; pominięte utwory są wymienione z nazwy."""
    w_iso = muzyka_z_iso(iso)
    obce = [n for n, h in w_iso.items() if utwory.get(n) != h]
    if obce or bool(w_iso) != bool(utwory):
        raise RuntimeError(f'Muzyka w ISO niezgodna z dane/muzyka: {", ".join(obce) or "brak modułu"}')
    if not utwory:
        print('[BRB-DEV] Muzyka: brak w ISO (MUZYKA_W_ISO=0).', flush=True)
        return
    print(f'[BRB-DEV] Muzyka: w ISO {len(w_iso)} z {len(utwory)} utworów, SHA-256 zgodne: ' + ', '.join(w_iso), flush=True)
    brak = sorted(utwory.keys() - w_iso.keys())
    if brak:
        print('[BRB-DEV] UWAGA: pominięto (limit modułu BRB 64 MiB, limit pliku 64 MiB, nazwa do 55 bajtów albo pusty '
              'plik; pierwszeństwo mają najmniejsze): ' + ', '.join(brak), flush=True)


def validate(iso, env, utwory):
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
    sprawdz_muzyke(iso, utwory)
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
            '-device', 'virtio-mouse-pci', '-device', 'virtio-tablet-pci', *(ARG_SIEC if o.siec == '1' else ('-nic', 'none')),
            *(('-audiodev', o.audiodev, *ARG_KARTA[o.karta_dzwieku]) if o.audiodev else ()),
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


def stan_urzadzen(log, o):
    """Co potwierdza konsola: karta, adres z DHCP, kontroler dźwięku. Łączności z Internetem i słyszalności nie dowodzi."""
    tekst = log.read_text(errors='replace') if log.is_file() else ''
    w = []
    if o.siec == '1':
        ip = re.search(r'\[DHCP\] IPv4:\s*(\d+(?:\.\d+){3})', tekst)
        w.append(f'Sieć: adres {ip[1]} z DHCP. Dostępu do Internetu to nie potwierdza.' if ip else
                 'UWAGA: sieć: jądro nie wykryło karty.' if '[SIEC] Brak zarejestrowanej karty' in tekst else
                 'UWAGA: sieć: brak adresu z DHCP.')
    if o.audiodev:
        w.append('Dźwięk: kontroler gotowy. Słyszalności to nie potwierdza.' if '[AUDIO] Wyjscie PCM: ' in tekst else
                 'UWAGA: dźwięk: jądro nie zgłosiło wyjścia PCM.')
        w += [f'UWAGA: dźwięk hosta: {x.strip()}' for x in tekst.splitlines() if BLAD_DZWIEKU.match(x)][:3]
    return w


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
    a.add_argument('--siec', default='1', help='1 = sieć użytkownika QEMU, 0 = brak')
    a.add_argument('--dzwiek', default='auto', help='auto, 1 = wymagany, 0 = brak')
    a.add_argument('--wyjscie-dzwieku', default='auto', help='wyjście hosta: ' + ', '.join(WYJSCIA_DZWIEKU))
    a.add_argument('--karta-dzwieku', default='hda', help='kontroler gościa: hda albo ac97')
    a.add_argument('--audiodev', help=argparse.SUPPRESS)
    a.add_argument('--sha-iso', help=argparse.SUPPRESS)
    a.add_argument('--wideo', default='1280x720')
    a.add_argument('--odswiezanie', default='60')
    a.add_argument('--muzyka', default='0')
    a.add_argument('--interfejs', default='auto')
    o = a.parse_args()
    p = profil_ram(o.ram)
    sprawdz_opcje(o)
    if o.mode == 'polecenie':
        o.audiodev, opis = wybierz_dzwiek(o)
        print(f'[BRB-DEV] Dźwięk: {opis}', file=sys.stderr)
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
            o.audiodev, opis = wybierz_dzwiek(o)
            print('[BRB-DEV] Sieć: ' + ('włączona; system ma dostęp do Internetu i do usług hosta pod 10.0.2.2 '
                                       '(SIEC=0 wyłącza)' if o.siec == '1' else 'wyłączona (SIEC=0)')
                  + f'\n[BRB-DEV] Dźwięk: {opis}', flush=True)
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
                 '--ram', o.ram, '--siec', o.siec, '--karta-dzwieku', o.karta_dzwieku,
                 *(('--audiodev', o.audiodev) if o.audiodev else ()), '--sha-iso', digest])
            for wiersz in stan_urzadzen(log, o):
                print(f'[BRB-DEV] {wiersz}', flush=True)
            ok, opis = wynik_startu(log)
            if not ok:
                raise RuntimeError(f'System nie potwierdził pulpitu: {opis}')
            print('[BRB-DEV] Start do pulpitu potwierdzony w konsoli szeregowej.', flush=True)


if __name__ == '__main__':
    try:
        main()
    except (RuntimeError, OSError, subprocess.CalledProcessError) as e:
        sys.exit(f'[BRB-DEV] BŁĄD: {e}')
