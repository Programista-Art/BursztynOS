#!/usr/bin/env python3
"""Faza 6-R: kontrolowana instalacja z DOKLADNEGO ISO Fazy 6 + rozruch zainstalowanego jednorazowego dysku.

Rozszerza (bez zmiany) instalacja_brb6.py i narzedzia/instalator/qemu_install.py:
  - naped optyczny: virtio-scsi (konfiguracja referencyjna, domyslnie) albo ide (kontrola diagnostyczna) - podmiana
    WYLACZNIE argumentu urzadzenia CD w linii polecen QEMU budowanej przez qemu_install.Guest;
  - dysk docelowy i kontrolny bez zmian: virtio-blk-pci (disable-legacy=on), nowy rzadki target 4 GiB, sentinel 64 MiB;
  - rownolegly monitor hosta (monitor_hosta6r.py: puls na kazdym vCPU, PSI, opoznienia dysku) + znaczniki czasu hosta
    dla kazdej linii COM1 (korelacja bledow goscia z przerwami hosta);
  - migawki query-blockstats przy kazdej kontroli "brak zapisow" (przed potwierdzeniem) - zapisywane do JSON;
  - rozruch zainstalowanego dysku (bez ISO): (a) S3 wlaczone (domyslne OVMF/pc) - oczekiwana jawna odmowa jadra
    OBRAZ_NA_ACPI_NVS (historyczny konflikt GRUB UEFI, osobny bloker), (b) bezpieczna konfiguracja T-R1A-UEFI
    (PIIX4_PM.disable_s3=1: obraz na pamieci typu 1, weryfikowany przez PMM) - konfiguracja testowa, nie obejscie,
    (c) drugi rozruch (b).
  - opcjonalny backend KVM (--akcel kvm, osobna konfiguracja akceptacyjna; domyslnie TCG = konfiguracja
    referencyjna bez zmian): podmiana WYLACZNIE '-accel tcg,thread=multi' na '-accel kvm' (-cpu max, maszyna, RAM
    i urzadzenia bez zmian); po starcie jawna kontrola query-kvm (enabled+present) - brak cichego powrotu do TCG;
    zapis udostepnionych cech CPU (query-cpu-model-expansion) i stanu CR0/CR4/EFER goscia;
  - opcjonalny tryb bez kompilacji (--jadro-elf + --instalator-elf): zamiast 'make bsf-installer-observer'
    istniejacy .bsf-test/installer-observer.json, a symbole z podanych ELF (jadro weryfikowane: strip == SHA jadra
    z manifestu ISO Fazy 6) przez prywatny katalog dowiazan <przebieg>/korzen-symboli.
Uzycie: instalacja_brb6r.py ISO --przebieg NAZWA [--cd virtio-scsi|ide] [--bez-rozruchu-dysku] [--akcel tcg|kvm]
        [--jadro-elf ELF --instalator-elf ELF]
"""
import argparse
import hashlib
import json
import re
import subprocess
import sys
import threading
import time
from pathlib import Path

R = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(R / 'narzedzia' / 'instalator'))
sys.path.insert(0, str(R / 'narzedzia' / 'brb'))
from blokada_qemu import WylacznoscQemu  # noqa: E402
import qemu_install as Q  # noqa: E402
from instalacja_brb6 import czekaj_na, delta_r2, przelicz_symbole  # noqa: E402

IDE_CD = ['-device', 'ide-cd,drive=media,bus=ide.0,bootindex=1']
SCSI_CD = ['-device', 'virtio-scsi-pci,id=scsi0,disable-legacy=on', '-device', 'scsi-cd,drive=media,bus=scsi0.0,bootindex=1']
AKCEL_TCG = ['-accel', 'tcg,thread=multi']
AKCEL_KVM = ['-accel', 'kvm']


class Konfiguracja:
    """Podmiana argumentow QEMU tylko na czas tworzenia jednego Guest (Popen globalny przywracany)."""

    def __init__(self, katalog, cd='virtio-scsi', s3=True, akcel='tcg'):
        self.katalog, self.cd, self.s3, self.akcel = katalog, cd, s3, akcel

    def __enter__(self):
        self.orig = subprocess.Popen
        k = self

        def popen(args, *a, **kw):
            if isinstance(args, list) and args and args[0] == 'qemu-system-x86_64':
                args = list(args)
                if k.cd == 'virtio-scsi':
                    for i in range(len(args) - 1):
                        if args[i:i + 2] == IDE_CD:
                            args[i:i + 2] = SCSI_CD
                            break
                if not k.s3:
                    args += ['-global', 'PIIX4_PM.disable_s3=1']
                if k.akcel == 'kvm':
                    for i in range(len(args) - 1):
                        if args[i:i + 2] == AKCEL_TCG:
                            args[i:i + 2] = AKCEL_KVM
                            break
                    else:
                        raise RuntimeError('instalacja_brb6r: brak "-accel tcg,thread=multi" w linii QEMU - odmowa')
                (k.katalog / 'qemu-args.json').write_text(json.dumps(args, indent=1) + '\n')
            return k.orig(args, *a, **kw)
        subprocess.Popen = popen
        return self

    def __exit__(self, *e):
        subprocess.Popen = self.orig


class ZnacznikiCzasu(threading.Thread):
    """Dopisuje do serial-czas.log kazda nowa linie COM1 z czasem monotonicznym hosta (tylko odczyt logu)."""

    def __init__(self, log, wyj):
        super().__init__(daemon=True)
        self.log, self.wyj, self.stop = log, wyj, threading.Event()

    def run(self):
        poz = 0
        reszta = b''
        with open(self.wyj, 'a', buffering=1) as w:
            while not self.stop.wait(0.1):
                try:
                    with open(self.log, 'rb') as f:
                        f.seek(poz)
                        dane = f.read()
                except FileNotFoundError:
                    continue
                if not dane:
                    continue
                poz += len(dane)
                linie = (reszta + dane).split(b'\n')
                reszta = linie.pop()
                t = time.monotonic()
                for l in linie:
                    w.write(f'{t:.3f} {l.decode(errors="replace").rstrip(chr(13))}\n')


def weryfikuj_kvm(g, katalog):
    """KVM musi byc faktycznie aktywne (bez cichego powrotu do TCG). Zapis cech CPU udostepnionych gosciowi."""
    kvm = g.q.call('query-kvm')
    cpu = g.q.call('query-cpu-model-expansion', {'type': 'full', 'model': {'name': 'max'}})
    wlasciwosci = cpu.get('model', {}).get('props', {})
    (katalog / 'kvm-cpu.json').write_text(json.dumps({'query-kvm': kvm, 'cpu_max_full': cpu}, indent=1) + '\n')
    if not (kvm.get('enabled') and kvm.get('present')):
        raise RuntimeError(f'instalacja_brb6r: KVM nieaktywne ({kvm}) - odmowa, bez powrotu do TCG')
    return {'query-kvm': kvm, 'cechy': {c: wlasciwosci.get(c) for c in CECHY_CPU}}


CECHY_CPU = ('lm', 'nx', 'pae', 'pge', 'pat', 'rdrand', 'rdseed', 'smep', 'smap', 'umip', 'pcid', 'invpcid',
             'fsgsbase', 'xsave', 'osxsave', 'sse4.2', 'avx', 'avx2', 'x2apic', 'tsc-deadline', 'invtsc', 'pdpe1gb',
             'la57', 'pku', 'hypervisor', 'kvmclock')


def stan_cpu(g):
    """CR0/CR4/EFER z 'info registers' (CPU 0): rzeczywiscie wlaczone mechanizmy ochrony pamieci goscia."""
    try:
        r = g.q.hmp('info registers')
    except Exception as e:  # noqa: BLE001
        return {'blad': str(e)}
    pole = lambda n: int(m[1], 16) if (m := re.search(n + r'=([0-9a-fA-F]+)', r)) else None  # noqa: E731
    cr0, cr4, efer = pole('CR0'), pole('CR4'), pole('EFER')
    if cr0 is None or cr4 is None or efer is None:
        return {'surowe': r[-600:]}
    return {'CR0': hex(cr0), 'CR4': hex(cr4), 'EFER': hex(efer), 'WP': bool(cr0 >> 16 & 1),
            'PCIDE': bool(cr4 >> 17 & 1), 'SMEP': bool(cr4 >> 20 & 1), 'SMAP': bool(cr4 >> 21 & 1),
            'UMIP': bool(cr4 >> 11 & 1), 'NXE': bool(efer >> 11 & 1)}


def gosc(katalog, target, sentinel, iso=None, cd='virtio-scsi', s3=True, akcel='tcg'):
    katalog.parent.mkdir(parents=True, exist_ok=True)
    with Konfiguracja(katalog.parent, cd, s3, akcel):
        g = Q.Guest(katalog, target, sentinel, str(iso) if iso else None)
    (katalog.parent / 'qemu-args.json').rename(katalog / 'qemu-args.json')
    g.kvm = None
    if akcel == 'kvm':
        try:
            g.kvm = weryfikuj_kvm(g, katalog)
        except Exception:
            g.close()
            raise
    z = ZnacznikiCzasu(g.log, katalog / 'serial-czas.log')
    z.start()
    g._znaczniki = z
    return g


def zamknij(g):
    try:
        g.close()
    finally:
        g._znaczniki.stop.set()
        g._znaczniki.join(2)


def czekaj_wynik(g, sukces, porazki, limit):
    koniec = time.monotonic() + limit
    while time.monotonic() < koniec:
        t = g.log.read_text(errors='replace') if g.log.exists() else ''
        if sukces in t:
            return 'SUKCES', t
        for p in porazki:
            if p in t:
                return 'ODMOWA:' + p, t
        if g.proc.poll() is not None:
            return f'QEMU-ZAKONCZONY:{g.proc.returncode}', t
        time.sleep(0.25)
    return 'TIMEOUT', g.log.read_text(errors='replace') if g.log.exists() else ''


def przygotuj_symbole(d, iso, iso_sha, jadro, instalator):
    """Tryb bez kompilacji: prywatny katalog dowiazan zamiast plikow w korzeniu repozytorium (Q.ROOT)."""
    # Manifest z katalogu ISO (dla zaakceptowanego ISO: .brb-build/6/iso-brb6-manifest.json - bez zmian;
    # Faza 6-R-P: ISO kandydata w podkatalogu .brb-build/6/ ma wlasny manifest obok).
    manifest = json.loads((iso.parent / 'iso-brb6-manifest.json').read_text())
    if iso_sha != manifest['sha256_iso']:
        raise SystemExit(f'instalacja_brb6r: SHA ISO {iso_sha} != manifest {manifest["sha256_iso"]}')
    oczekiwane = manifest['pliki_iso_modulow']['/BOOT/SYSTEM_OPERACYJNY.BIN']['sha256']
    okrojone = d / 'jadro-elf.stripped'
    subprocess.run(['objcopy', '--strip-all', str(jadro), str(okrojone)], check=True)
    zmierzone = Q.sha(okrojone)
    okrojone.unlink()
    if zmierzone != oczekiwane:
        raise SystemExit(f'instalacja_brb6r: --jadro-elf po strip {zmierzone} != jadro ISO {oczekiwane}')
    uklad = R / '.bsf-test' / 'installer-observer.json'
    if not uklad.is_file():
        raise SystemExit('instalacja_brb6r: brak .bsf-test/installer-observer.json (tryb bez kompilacji)')
    k = d / 'korzen-symboli'
    k.mkdir()
    (k / 'narzedzia').symlink_to(R / 'narzedzia')
    (k / '.bsf-test').symlink_to(R / '.bsf-test')
    (k / 'system_operacyjny.bin').symlink_to(jadro.resolve())
    (k / 'instalator.elf').symlink_to(instalator.resolve())
    Q.ROOT = k
    return {'jadro_elf': str(jadro.resolve()), 'jadro_elf_sha256': Q.sha(jadro),
            'jadro_strip_sha256': zmierzone, 'instalator_elf': str(instalator.resolve()),
            'instalator_elf_sha256': Q.sha(instalator), 'uklad_obserwatora_sha256': Q.sha(uklad),
            'uklad_obserwatora': uklad.read_text().strip()}


def main():
    a = argparse.ArgumentParser()
    a.add_argument('iso')
    a.add_argument('--przebieg', required=True)
    a.add_argument('--cd', choices=['virtio-scsi', 'ide'], default='virtio-scsi')
    a.add_argument('--bez-rozruchu-dysku', action='store_true')
    a.add_argument('--akcel', choices=['tcg', 'kvm'], default='tcg')
    a.add_argument('--jadro-elf')
    a.add_argument('--instalator-elf')
    o = a.parse_args()
    if bool(o.jadro_elf) != bool(o.instalator_elf):
        raise SystemExit('instalacja_brb6r: --jadro-elf i --instalator-elf podaje sie razem')
    iso = Path(o.iso).resolve()
    if (R / '.brb-build' / '6').resolve() not in iso.parents or iso.name == 'BursztynOS.iso':
        raise SystemExit('instalacja_brb6r: ISO musi lezec w .brb-build/6/')
    d = R / '.brb-build' / '6r' / 'instalacja' / o.przebieg
    if d.exists():
        raise SystemExit(f'instalacja_brb6r: {d} istnieje - nowy przebieg wymaga nowej nazwy (dysk zawsze nowy)')
    d.mkdir(parents=True)
    target, sentinel = d / 'target.img', d / 'sentinel.img'
    Q.sparse(target, 4 * 1024 ** 3)
    Q.sparse(sentinel, 64 * 1024 ** 2)
    with sentinel.open('r+b') as f:
        for off in [0, 512, 10 * 512, 40000 * 512, 64 * 1024 ** 2 - 512]:
            f.seek(off)
            f.write(hashlib.sha256(str(off).encode()).digest() * 16)
    sentinel_hash, target_hash = Q.sha(sentinel), Q.target_fingerprint(target)
    wynik = {'iso': str(iso.relative_to(R)), 'iso_sha256': Q.sha(iso), 'sentinel_sha256': sentinel_hash,
             'cd': o.cd, 'dysk_docelowy': 'virtio-blk-pci disable-legacy=on (rzadki 4 GiB, nowy)', 'etapy': {},
             'akcel': o.akcel}
    if o.jadro_elf:
        wynik['symbole'] = przygotuj_symbole(d, iso, wynik['iso_sha256'], Path(o.jadro_elf), Path(o.instalator_elf))
    else:
        subprocess.run(['make', 'bsf-installer-observer'], cwd=R, stdout=subprocess.DEVNULL, check=True)
    migawki = []
    pierwotne_no_writes = Q.no_writes

    def no_writes(g):
        migawki.append({'t': time.monotonic(), 'blockstats': [
            {'device': x.get('device'), 'wr_operations': x['stats']['wr_operations'],
             'wr_bytes': x['stats']['wr_bytes'], 'rd_operations': x['stats']['rd_operations']}
            for x in g.q.call('query-blockstats') if x.get('device') in ('target', 'sentinel', 'media')]})
        pierwotne_no_writes(g)
    Q.no_writes = no_writes

    monitor = subprocess.Popen([sys.executable, str(R / 'narzedzia/brb/monitor_hosta6r.py'), str(d / 'monitor.log'),
                                '7200', '1.0'])
    zapisz = lambda: (d / 'wynik.json').write_text(json.dumps(wynik, indent=2, ensure_ascii=False) + '\n')
    try:
        with WylacznoscQemu(900):
            g = gosc(d / 'instalator', target, sentinel, iso, o.cd, akcel=o.akcel)
            wynik['kvm'] = g.kvm
            try:
                czekaj_na(g, '[BRB] menu:', 180)
                g.q.hmp('sendkey 2')
                t = czekaj_na(g, '[BRB] wpis wybrany:', 30)
                wynik['wybor_wpisu'] = [l for l in t.splitlines() if '[BRB] wpis wybrany:' in l][-1].strip()
                t = czekaj_na(g, '[BRB] 4C skok: wejscie_jadra64', 300)
                delta = delta_r2(t)
                przelicz_symbole(g.q, delta)
                wynik['przesuniecie_r2_jadra'] = hex(delta)
                try:
                    Q.install(g, target, sentinel, target_hash, sentinel_hash)
                    wynik['etapy']['instalacja'] = 'PASS'
                except Exception as e:  # noqa: BLE001 - zapis dowodu, potem ponowne zgloszenie
                    wynik['etapy']['instalacja'] = f'FAIL: {type(e).__name__}: {str(e)[-600:]}'
                    raise
                finally:
                    log = g.log.read_text(errors='replace')
                    wynik['migawki_przed_potwierdzeniem'] = migawki
                    wynik['complete'] = '[INSTALL] progress=100 stage=COMPLETE' in log
                    wynik['complete_verified'] = '[INSTALL] COMPLETE verified' in log
                    wynik['linie_complete'] = [l.strip() for l in log.splitlines()
                                               if 'stage=COMPLETE' in l or 'COMPLETE verified' in l]
                    wynik['timeouty_virtio'] = [l.strip() for l in log.splitlines() if '[VIRTIO-BLK] TIMEOUT' in l]
                    wynik['stan_cpu_instalator'] = stan_cpu(g)
                    wynik['etapy_instalacji'] = sorted({l.split('stage=')[1].split()[0] for l in log.splitlines()
                                                        if '[INSTALL] progress=' in l and 'stage=' in l})
                    try:
                        wynik['blockstats_koncowe'] = [
                            {'device': x.get('device'), 'wr_operations': x['stats']['wr_operations'],
                             'wr_bytes': x['stats']['wr_bytes']}
                            for x in g.q.call('query-blockstats') if x.get('device') in ('target', 'sentinel')]
                    except Exception as e:  # noqa: BLE001
                        wynik['blockstats_koncowe'] = f'niedostepne: {e}'
                    zapisz()
            finally:
                zamknij(g)
            assert Q.sha(sentinel) == sentinel_hash, 'Dysk kontrolny zmieniony'
            wynik['sentinel_po_instalacji'] = 'NIEZMIENIONY'
            zapisz()
            if o.bez_rozruchu_dysku:
                return 0
            # (a) S3 wlaczone: oczekiwana jawna odmowa (konflikt GRUB UEFI z ACPI NVS) albo sukces - zapis faktu.
            g = gosc(d / 'dysk-s3', target, sentinel, None, akcel=o.akcel)
            try:
                stan, log = czekaj_wynik(g, 'System operacyjny gotowy!',
                                         ['OBRAZ_NA_ACPI_NVS', 'KRYTYCZNY BLAD', '[KERNEL-PANIC]'], 420)
                wynik['etapy']['rozruch_dysku_s3'] = stan
                wynik['rozruch_dysku_s3_linie'] = [l.strip() for l in log.splitlines()
                                                   if 'PAMIEC' in l or 'NVS' in l or 'KERNEL-PANIC' in l][:12]
                wynik['stan_cpu_dysk_s3'] = stan_cpu(g)
                g.q.screenshot(g.dir / 'koniec.png')
            finally:
                zamknij(g)
            assert Q.sha(sentinel) == sentinel_hash
            zapisz()
            # (b) i (c): bezpieczna konfiguracja T-R1A-UEFI, dwa kolejne rozruchy.
            for nazwa in ('dysk-bezpieczny-1', 'dysk-bezpieczny-2'):
                g = gosc(d / nazwa, target, sentinel, None, s3=False, akcel=o.akcel)
                try:
                    stan, log = czekaj_wynik(g, 'System operacyjny gotowy!',
                                             ['OBRAZ_NA_ACPI_NVS', 'KRYTYCZNY BLAD', '[KERNEL-PANIC]', '[PF]'], 900)
                    if stan == 'SUKCES':
                        stan2, log = czekaj_wynik(g, '[SYSTEM] Pulpit gotowy', ['[KERNEL-PANIC]', '[PF]'], 300)
                        stan = 'SUKCES' if stan2 == 'SUKCES' else 'SYSTEM-GOTOWY-BEZ-PULPITU:' + stan2
                    time.sleep(3)
                    g.q.screenshot(g.dir / 'pulpit.png')
                    wynik['etapy'][nazwa] = stan
                    wynik[nazwa] = {
                        'bsp_gpt': '[BSP] Wybrano kompletny wolumin GPT' in log,
                        'bez_trybu_instalatora': '[INSTALL] Installer mode ready' not in log,
                        'tapeta': '[TAPETA] Tapeta gotowa.' in log,
                        'brb_w_lancuchu': '[BRB]' in log,
                        'user_fault': '[USER FAULT]' in log,
                        'timeouty_virtio': [l.strip() for l in log.splitlines() if '[VIRTIO-BLK] TIMEOUT' in l],
                        'stan_cpu': stan_cpu(g),
                    }
                finally:
                    zamknij(g)
                assert Q.sha(sentinel) == sentinel_hash
                zapisz()
            wynik['sentinel_koncowy'] = 'NIEZMIENIONY'
    finally:
        Q.no_writes = pierwotne_no_writes
        monitor.terminate()
        try:
            monitor.wait(30)
        except subprocess.TimeoutExpired:
            monitor.kill()
        zapisz()
    print(json.dumps(wynik, indent=2, ensure_ascii=False))
    return 0


if __name__ == '__main__':
    sys.exit(main())
