#!/usr/bin/env python3
"""BPR w launcherach (rununix_virtio_latest.sh, runwindows.ps1): próby offline na atrapach.

Prawdziwy QEMU nie jest uruchamiany. macOS jest symulowany (podstawione uname, sysctl i brew, brak timeout), a launcher
Windows działa w PowerShellu na tym hoście, jeśli jest dostępny (zmienna PWSH albo pwsh w PATH). Wynik nie dowodzi
działania na prawdziwym macOS ani Windows."""
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'narzedzia/brb'))
import dev_workflow as W

UNIX, WIN = ROOT / 'rununix_virtio_latest.sh', ROOT / 'runwindows.ps1'
ISO_BPR = 'BursztynOS-BRB-Live-DEV.iso'
PWSH = shutil.which(os.environ.get('PWSH', 'pwsh'))
PULPIT = '\n'.join(W.PULPIT) + '\n[DHCP] IPv4: 10.0.2.15'
RNG = ['-object', 'rng-builtin,id=rng0', '-device', 'virtio-rng-pci,rng=rng0,disable-legacy=on']
URZADZENIA = 'VGA virtio-rng-pci virtio-keyboard-pci virtio-mouse-pci virtio-tablet-pci virtio-net-pci intel-hda hda-output'

QEMU = r'''#!/bin/bash
case "$*" in
    "-accel help") printf 'Accelerators supported in QEMU binary:\n'; printf '%s\n' ${MOCK_ACCEL-tcg kvm hvf whpx}; exit 0 ;;
    "-audiodev help") printf 'Available audio drivers:\n'; printf '%s\n' ${MOCK_AUDIO-none pa pipewire coreaudio dsound sdl wav}; exit 0 ;;
    "-display help") printf 'Available display backend types:\n'; printf '%s\n' ${MOCK_DISPLAY-none gtk sdl cocoa}; exit 0 ;;
    "-device help") for d in $MOCK_DEVICES; do echo "name \"$d\", bus PCI"; done; exit 0 ;;
    "--version") echo "QEMU emulator version 9.9.9 (atrapa)"; exit 0 ;;
esac
printf '%s\n' "$@" > "$MOCK_LOG"
for a in "$@"; do
    case "$a" in if=pflash,format=raw,file=*) f="${a#*file=}"; f="${f//,,/,}"; f="${f#.\\}"; f="${f//\\//}"
        printf zmiana >> "$f" && printf 'VARS-ZAPIS\n' >> "$MOCK_LOG" ;; esac
done
printf '%s\n' "$MOCK_SERIAL"
exit "${MOCK_EXIT:-0}"
'''


def wykonywalny(p, tekst):
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(tekst)
    p.chmod(p.stat().st_mode | stat.S_IXUSR)


def obraz(p, etykieta='BURSZTYN_BRB_DEV', bloki=20, obetnij=0):
    d = bytearray(bloki * 2048)
    d[32768:32774] = b'\x01CD001'
    d[32808:32840] = etykieta.encode().ljust(32)
    struct.pack_into('<I', d, 32848, bloki)
    p.write_bytes(d[:len(d) - obetnij])
    return hashlib.sha256(p.read_bytes()).hexdigest()


def pary(a):
    return [a[i + 1] for i, x in enumerate(a[:-1]) if x == '-device']


class Srodowisko(unittest.TestCase):
    """Sam launcher i ISO w katalogu ze spacją, przecinkiem i polskimi znakami: bez źródeł, Make i Pythona."""

    def setUp(self):
        t = tempfile.TemporaryDirectory(prefix='bpr-')
        self.addCleanup(t.cleanup)
        self.t = Path(t.name)
        self.kat = self.t / 'Moje pliki, żółć'
        self.kat.mkdir()
        self.iso = self.kat / ISO_BPR
        self.sha = obraz(self.iso)
        self.fw = self.t / 'firmware'
        self.fw.mkdir()
        for n, r in (('OVMF_CODE_4M.fd', 3653632), ('OVMF_VARS_4M.fd', 540672)):
            (self.fw / n).write_bytes(b'\0' * r)
            (self.fw / n).chmod(0o444)          # Homebrew instaluje firmware tylko do odczytu
        self.log = self.t / 'argv.txt'
        self.bin = self.t / 'bin'
        self.bin.mkdir()
        self.kvm = self.t / 'kvm'
        self.kvm.write_bytes(b'')
        self.pamiec(16000)

    def pamiec(self, mib):
        (self.t / 'meminfo').write_text(f'MemTotal: 99 kB\nMemAvailable:   {mib * 1024} kB\n')

    def srodowisko(self, **e):
        czyste = {k: v for k, v in os.environ.items() if k in ('HOME', 'LANG', 'LC_ALL', 'USER', 'PSModulePath')}
        czyste.update(TMPDIR=str(self.t), MOCK_LOG=str(self.log), MOCK_SERIAL=PULPIT, MOCK_DEVICES=URZADZENIA,
                      POWERSHELL_TELEMETRY_OPTOUT='1', NO_COLOR='1')
        czyste.update({k: str(v) for k, v in e.items()})
        return czyste

    def wykonane(self):
        return self.log.read_text().splitlines() if self.log.exists() else None


class Unix(Srodowisko):
    host, arch = 'Linux', 'x86_64'

    def setUp(self):
        super().setUp()
        self.skrypt = self.kat / UNIX.name
        shutil.copy2(UNIX, self.skrypt)
        # Zamknięty PATH: tylko narzędzia, które launcher może zakładać. Pythona, make i kompilatora tu nie ma.
        for n in ('bash', 'env', 'dirname', 'basename', 'date', 'grep', 'sed', 'tr', 'cut', 'dd', 'od', 'wc', 'cat', 'tee', 'head',
                  'tail', 'mktemp', 'mkdir', 'rm', 'rmdir', 'perl', 'seq', 'sleep'):
            (self.bin / n).symlink_to(shutil.which(n))
        wykonywalny(self.bin / 'uname', f'#!/bin/bash\n[[ "$1" == -m ]] && echo {self.arch} || echo {self.host}\n')
        wykonywalny(self.bin / 'qemu-system-x86_64', QEMU)
        self.host_specyficzne()

    def host_specyficzne(self):
        for n in ('timeout', 'sha256sum'):
            (self.bin / n).symlink_to(shutil.which(n))

    def uruchom(self, *arg, skrypt=None, wejscie='', **e):
        self.log.unlink(missing_ok=True)
        e = {'PATH': self.bin, 'OVMF_DIR': self.fw, 'BURSZTYN_KVM_DEV': self.kvm, 'BURSZTYN_MEMINFO': self.t / 'meminfo', **e}
        return subprocess.run(['/bin/bash', str(skrypt or self.skrypt), *arg], cwd=self.t, input=wejscie, text=True,
                              capture_output=True, env=self.srodowisko(**e), timeout=60)

    def argv(self, *arg, **e):
        r = self.uruchom('--bpr', '--dry-run', *arg, **e)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIsNone(self.wykonane())
        a = shlex.split(r.stdout.splitlines()[-1])
        return a[1:] if a[0].startswith('IBUS') else a, r.stderr

    def wartosc(self, a, opcja):
        self.assertEqual(a.count(opcja), 1, a)
        return a[a.index(opcja) + 1]


class Linux(Unix):
    def test_zgodny_z_trybem_deweloperskim(self):
        """Różnice wobec make runuefi-brb: dodatkowe VirtIO-RNG na końcu, nazwa okna i ścieżki."""
        import argparse
        a, _ = self.argv('--dzwiek', '0')
        dev = W.qemu_args(argparse.Namespace(qemu='qemu-system-x86_64', ram='2048', siec='1', audiodev=None, karta_dzwieku='hda',
                                             code=self.fw / 'OVMF_CODE_4M.fd', vars='x'), 'VARS')
        def bez_sciezek(x):
            return [re.sub(r'file=.*', 'file=', w) for w in x]
        self.assertEqual(bez_sciezek(a), bez_sciezek(dev) + RNG + ['-name', 'Bursztyn OS - BPR'])

    def test_kvm_siec_ram(self):
        a, err = self.argv('--ram', '4096', '--siec=0', '--dzwiek', '0')
        self.assertEqual([self.wartosc(a, o) for o in ('-accel', '-cpu', '-m', '-nic')], ['kvm', 'max', '4096', 'none'])
        self.assertNotIn('-netdev', a)
        self.assertNotIn('virtio-net', ' '.join(a))
        self.assertNotIn('TCG', err)
        a, _ = self.argv(RAM='1024', SIEC='0', DZWIEK='0')          # te same nazwy co w make
        self.assertEqual(self.wartosc(a, '-m'), '1024')
        self.assertIn('none', a)
        a, _ = self.argv('--dzwiek', '0')
        self.assertEqual(self.wartosc(a, '-netdev'), 'user,id=n1')
        for zle in ('hostfwd', 'tap', 'bridge'):
            self.assertNotIn(zle, ' '.join(a))

    def test_entropia_w_kazdej_konfiguracji(self):
        for arg in ((), ('--akceleracja', 'tcg'), ('--siec', '0', '--dzwiek', '0'), ('--ram', '1024')):
            a, _ = self.argv(*arg)
            self.assertEqual(self.wartosc(a, '-cpu'), 'max')
            self.assertEqual(self.wartosc(a, '-object'), 'rng-builtin,id=rng0')
            self.assertEqual(pary(a)[-1], 'virtio-rng-pci,rng=rng0,disable-legacy=on')
        self.assertNotIn('nokaslr', UNIX.read_text() + WIN.read_text(encoding='utf-8-sig'))

    def test_bledne_wartosci(self):
        for arg in (('--ram', '3000'), ('--ram', '2G'), ('--ram', '02048'), ('--ram='), ('--ram',), ('--siec', 'tak'), ('--dzwiek', '2'),
                    ('--akceleracja', 'xen'), ('--bpr', '--bpr-dev'), ('--mode', '2', '--ram', '1024'), ('--mode', '2', '--bpr'),
                    ('--interfejs', 'tekst'), ('--muzyka-w-iso', '1')):
            arg = (arg,) if isinstance(arg, str) else arg
            with self.subTest(arg):
                r = self.uruchom(*arg)
                self.assertEqual(r.returncode, 2, r.stderr)
                self.assertIn('BLAD', r.stderr)
                self.assertIsNone(self.wykonane())
        self.assertIn('Gotowego ISO nie zmieniają', self.uruchom('--bpr', '--interfejs', 'tekst').stderr)

    def test_akceleracja(self):
        for e, powod in (({'BURSZTYN_KVM_DEV': '/nie/ma'}, 'brak /nie/ma'), ({'MOCK_ACCEL': 'tcg'}, 'nie obsługuje kvm')):
            a, err = self.argv(**e)
            self.assertEqual(self.wartosc(a, '-accel'), 'tcg,thread=single,tb-size=256')
            self.assertIn('Emulacja programowa (TCG)', err)
            self.assertIn(powod, err)
            r = self.uruchom('--bpr', '--akceleracja', 'kvm', **e)      # jawny wybór: odmowa, nie cicha zamiana
            self.assertEqual(r.returncode, 1)
            self.assertIn('jest niedostępna', r.stderr)
            self.assertIsNone(self.wykonane())
        r = self.uruchom('--bpr', '--akceleracja', 'hvf')
        self.assertEqual(r.returncode, 1)
        self.assertIn('tylko na macOS', r.stderr)

    def test_iso(self):
        obraz(self.kat / 'BursztynOS.iso', 'BURSZTYN_OS')
        brak = self.kat / 'inne.iso'
        for zepsuj, powod in ((lambda: self.iso.unlink(), 'Nie znaleziono obrazu BPR'),
                              (lambda: obraz(self.iso, 'BURSZTYN_OS'), 'To nie jest obraz BPR'),
                              (lambda: self.iso.write_bytes(b'x' * 50000), 'nie jest obrazem ISO'),
                              (lambda: self.iso.write_bytes(b''), 'nie jest obrazem ISO'),
                              (lambda: obraz(self.iso, obetnij=2048), 'Obraz jest niepełny')):
            zepsuj()
            r = self.uruchom('--bpr')
            self.assertEqual(r.returncode, 1, powod)
            self.assertIn(powod, r.stderr)
            self.assertIsNone(self.wykonane(), 'bez cichego przejścia na GRUB')
        self.assertIn(str(brak), self.uruchom('--iso', str(brak)).stderr)
        self.assertEqual(self.uruchom('--iso', str(self.kat / 'BursztynOS.iso')).returncode, 1)

    def test_iso_wzgledne_i_suma(self):
        inne = self.t / 'inny obraz.iso'
        sha = obraz(inne, 'BURSZTYN_BRB')
        a, err = self.argv('--iso', 'inny obraz.iso', '--sha256', sha.upper())
        self.assertIn(f'media=cdrom,format=raw,readonly=on,file={inne}', a)
        self.assertIn('zgodne (--sha256)', err)
        r = self.uruchom('--bpr', '--sha256', '0' * 64)
        self.assertEqual(r.returncode, 1)
        self.assertIn('się nie zgadza', r.stderr)
        self.assertEqual(self.uruchom('--bpr', '--sha256', 'abc').returncode, 2)
        plik = Path(f'{self.iso}.sha256')
        plik.write_text(f'{self.sha}  {ISO_BPR}\n')
        self.assertIn(f'zgodne ({ISO_BPR}.sha256)', self.argv()[1])
        plik.write_text(f'{"1" * 64}  {ISO_BPR}\n')
        self.assertEqual(self.uruchom('--bpr').returncode, 1)
        self.assertIsNone(self.wykonane())

    def test_uruchomienie_bez_narzedzi_deweloperskich(self):
        wzorzec = self.fw / 'OVMF_VARS_4M.fd'
        przed = wzorzec.read_bytes()
        r = self.uruchom('--bpr', '--dzwiek', '0')
        self.assertEqual(r.returncode, 0, r.stderr)
        a = self.wykonane()
        self.assertEqual(a[-1], 'VARS-ZAPIS')                         # kopia zapisywalna mimo wzorca 0444
        self.assertEqual(wzorzec.read_bytes(), przed)
        self.assertEqual(list(self.t.glob('bpr-*')), [])               # prywatna kopia usunięta
        self.assertIn('media=cdrom,format=raw,readonly=on,file=' + str(self.iso).replace(',', ',,'), a)   # przecinek w ścieżce
        self.assertIn('start do pulpitu potwierdzony', r.stdout)
        self.assertIn('10.0.2.15', r.stdout)
        self.assertEqual({p.name for p in self.kat.iterdir()}, {UNIX.name, ISO_BPR, 'logi_qemu'})   # bez dysku i zmian ISO
        self.assertEqual(hashlib.sha256(self.iso.read_bytes()).hexdigest(), self.sha)

    def test_kody_wyjscia(self):
        r = self.uruchom('--bpr', '--dzwiek', '0', MOCK_SERIAL='[KERNEL-PANIC] Brak bezpiecznego zrodla entropii')
        self.assertEqual(r.returncode, 6)
        self.assertIn('Brak bezpiecznego zrodla entropii', r.stderr)
        r = self.uruchom('--bpr', '--dzwiek', '0', MOCK_EXIT='7')
        self.assertEqual(r.returncode, 7)
        self.assertEqual(list(self.t.glob('bpr-*')), [])
        r = self.uruchom('--bpr', '--dzwiek', '0', MOCK_SERIAL='menu')
        self.assertEqual(r.returncode, 0)
        self.assertIn('nie potwierdziła pulpitu', r.stdout)

    def test_brak_qemu_firmware_urzadzen_pamieci(self):
        r = self.uruchom('--bpr', QEMU='/nie/ma/qemu')
        self.assertEqual((r.returncode, 'Brak programu: /nie/ma/qemu' in r.stderr), (1, True))
        pusty = self.t / 'pusty'
        pusty.mkdir()
        r = self.uruchom('--bpr', '--dzwiek', '0', OVMF_DIR=pusty)
        self.assertEqual((r.returncode, 'Nie znaleziono firmware UEFI' in r.stderr), (1, True))
        (pusty / 'OVMF_CODE_4M.fd').write_bytes(b'\0' * 3653632)       # CODE 4M z VARS 2M to nie para
        (pusty / 'OVMF_VARS_4M.fd').write_bytes(b'\0' * 131072)
        self.assertEqual(self.uruchom('--bpr', '--dzwiek', '0', OVMF_DIR=pusty).returncode, 1)
        self.assertEqual(self.uruchom('--bpr', '--dzwiek', '0', OVMF_CODE='/nie/ma', OVMF_VARS='/nie/ma').returncode, 1)
        r = self.uruchom('--bpr', '--dzwiek', '0', MOCK_DEVICES='VGA virtio-net-pci')
        self.assertEqual((r.returncode, 'virtio-rng-pci' in r.stderr), (1, True))
        self.pamiec(3839)
        r = self.uruchom('--bpr', '--dzwiek', '0')
        self.assertEqual((r.returncode, 'Za mało pamięci' in r.stderr), (1, True))
        self.assertIsNone(self.wykonane())
        self.assertEqual(self.uruchom('--bpr', '--dzwiek', '0', '--ram', '1024').returncode, 0)

    def test_dzwiek(self):
        a, err = self.argv()                                            # host testu bez serwera dźwięku
        self.assertNotIn('-audiodev', a)
        self.assertIn('Maszyna bez dźwięku', err)
        for arg in (('--dzwiek', '1'), ('--audio', 'pa')):
            r = self.uruchom('--bpr', *arg)
            self.assertEqual(r.returncode, 3, r.stderr)
            self.assertIsNone(self.wykonane())
        a, _ = self.argv('--audio', 'none')
        self.assertEqual(self.wartosc(a, '-audiodev'), 'none,id=snd')
        self.assertEqual(self.uruchom('--bpr', '--audio', 'none', '--dzwiek', '1').returncode, 3)
        a, _ = self.argv('--audio', 'none', '--guest-audio', 'ac97')
        self.assertIn('AC97,audiodev=snd', pary(a))

    def test_okno(self):
        self.assertEqual(self.wartosc(self.argv()[0], '-display'), 'sdl')
        self.assertEqual(self.wartosc(self.argv(MOCK_DISPLAY='none gtk')[0], '-display'), 'gtk,zoom-to-fit=on')
        self.assertEqual(self.wartosc(self.argv(QEMU_DISPLAY_ARGS='-display none')[0], '-display'), 'none')

    def test_menu(self):
        r = self.uruchom(wejscie='\n0\n', DZWIEK='0')                   # Enter = BPR
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn('Bursztyn OS - BPR', self.wykonane())
        self.assertIn('TRYBY Z DYSKIEM', r.stdout)
        self.assertNotRegex(r.stdout, 'GRUB|BIOS|BursztynOS[.]iso')
        self.iso.unlink()
        r = self.uruchom(wejscie='B\n0\n', DZWIEK='0')                  # błąd wraca do menu
        self.assertEqual((r.returncode, r.stdout.count('Bursztyn OS - QEMU')), (0, 2))

    def test_tryb_z_dyskiem(self):
        r = self.uruchom('--dry-run', '--mode', '2', OVMF_MONO=self.fw / 'OVMF_CODE_4M.fd')
        self.assertEqual(r.returncode, 0, r.stderr)
        a = shlex.split(r.stdout.splitlines()[-1])
        self.assertEqual(self.wartosc(a, '-cdrom'), str(self.iso))
        self.assertIn('tcg,thread=single', a)
        self.assertIn('virtio-vga,disable-legacy=on,xres=1280,yres=720', pary(a))
        self.assertEqual(self.wartosc(a, '-bios'), str(self.fw / 'OVMF_CODE_4M.fd'))
        # Bez trybu dry-run obraz jest sprawdzany, zanim powstanie dysk: dawny obraz GRUB, brak pliku, zła suma.
        obraz(self.iso, 'BURSZTYN_OS')
        r = self.uruchom('--mode', '2')
        self.assertEqual((r.returncode, 'To nie jest obraz BPR' in r.stderr), (1, True), r.stderr)
        obraz(self.iso, 'BURSZTYN_BRB_DEV')
        (self.kat / f'{ISO_BPR}.sha256').write_text('0' * 64 + f'  {ISO_BPR}\n')
        r = self.uruchom('--mode', '15')
        self.assertEqual((r.returncode, 'się nie zgadza' in r.stderr), (1, True), r.stderr)
        self.iso.unlink()
        r = self.uruchom('--mode', '17')
        self.assertEqual((r.returncode, 'Nie znaleziono obrazu BPR' in r.stderr), (1, True), r.stderr)
        self.assertFalse((self.kat / 'wirtualny_dysk.img').exists())
        self.assertIsNone(self.wykonane())

    def test_tryby_bios_odrzucone(self):
        for tryb, uefi in (('1', '2'), ('3', '4'), ('5', '6'), ('7', '8'), ('9', '10'), ('11', '12'), ('16', '17')):
            for dry in ((), ('--dry-run',)):
                r = self.uruchom(*dry, '--mode', tryb)
                self.assertEqual(r.returncode, 2, r.stderr)
                self.assertIn('wymaga UEFI', r.stderr)
                self.assertIn(f'--mode {uefi}.', r.stderr)
        self.assertFalse((self.kat / 'wirtualny_dysk.img').exists())
        self.assertIsNone(self.wykonane())


class LinuxRepozytorium(Unix):
    """Launcher w repozytorium: cele make i strażnik (oba zastąpione zapisem argumentów)."""

    def host_specyficzne(self):
        Linux.host_specyficzne(self)
        for p in ('Makefile', 'narzedzia/brb/dev_workflow.py', 'narzedzia/brb/blokada_qemu.py', 'narzedzia/brb/uruchom_obciazenie.py'):
            (self.kat / p).parent.mkdir(parents=True, exist_ok=True)
            (self.kat / p).write_text('')
        for n in ('make', 'python3', 'systemd-run'):
            wykonywalny(self.bin / n, f'#!/bin/bash\nprintf "%s\\n" {n} "$@" >> "$MOCK_LOG"\nexit ${{MOCK_EXIT:-0}}\n')

    def test_cele_make(self):
        for arg, cel, jest in ((('--bpr-dev', '--ram', '1024', '--siec', '0', '--dzwiek', '0', '--interfejs', 'tekst'), 'runuefi-brb',
                                ['RAM=1024', 'SIEC=0', 'DZWIEK=0', 'QEMU_GUEST_AUDIO=hda', 'INTERFEJS=tekst']),
                               (('--bpr-dev', '--audio', 'pipewire'), 'runuefi-brb',
                                ['RAM=2048', 'SIEC=1', 'DZWIEK=auto', 'QEMU_GUEST_AUDIO=hda', 'AUDIO_BACKEND=pipewire']),
                               (('--bpr-dev', '--dry-run'), 'runuefi-brb-argv', ['RAM=2048', 'SIEC=1', 'DZWIEK=auto', 'QEMU_GUEST_AUDIO=hda']),
                               (('--bpr-buduj',), 'iso-brb-live', []),
                               (('--bpr-buduj', '--interfejs', 'grafika', '--muzyka-w-iso', '1'), 'iso-brb-live', ['INTERFEJS=grafika', 'MUZYKA_W_ISO=1'])):
            with self.subTest(arg):
                r = self.uruchom(*arg)
                self.assertEqual(r.returncode, 0, r.stderr)
                self.assertEqual(self.wykonane(), ['make', '-C', str(self.kat), '--no-print-directory', cel, *jest])
        makefile = (ROOT / 'Makefile').read_text()
        for cel in ('runuefi-brb', 'runuefi-brb-argv', 'iso-brb-live'):
            self.assertRegex(makefile, rf'(?m)^{cel}:')
        self.assertEqual(self.uruchom('--bpr-dev', MOCK_EXIT='2').returncode, 2)

    def test_odmowy(self):
        for arg in (('--bpr-dev', '--iso', 'x'), ('--bpr-dev', '--akceleracja', 'tcg'), ('--bpr-dev', '--audio', 'wav'), ('--bpr-buduj', '--interfejs', 'gui')):
            self.assertEqual(self.uruchom(*arg).returncode, 2, arg)
            self.assertIsNone(self.wykonane())
        (self.kat / 'narzedzia/brb/dev_workflow.py').unlink()
        r = self.uruchom('--bpr-dev')
        self.assertEqual((r.returncode, 'Brak środowiska deweloperskiego: narzedzia/brb/dev_workflow.py' in r.stderr), (1, True))

    def test_gotowe_iso_pod_straznikiem_i_bez_budowy(self):
        r = self.uruchom('--bpr', '--dzwiek', '0', '--ram', '1024')
        self.assertEqual(r.returncode, 0, r.stderr)
        a, p = self.wykonane(), W.profil_ram('1024')
        self.assertEqual(a[:2], ['python3', str(self.kat / 'narzedzia/brb/uruchom_obciazenie.py')])
        for o, w in (('--min-avail-mib', p['host']), ('--memory-high', f"{p['high']}M"), ('--memory-max', f"{p['max']}M"), ('--swap-max', '256M')):
            self.assertEqual(a[a.index(o) + 1], str(w))
        i = a.index(str(self.kat / 'narzedzia/brb/blokada_qemu.py'))
        self.assertEqual(a[i + 1:i + 5], ['--czekaj', '0', '--', str(self.bin / 'qemu-system-x86_64')])
        self.assertNotIn('make', a)
        self.assertEqual(self.uruchom('--bpr', '--dzwiek', '0', MOCK_EXIT='5').returncode, 5)


class MacIntel(Unix):
    host, arch, hv, arm = 'Darwin', 'x86_64', '1', '0'

    def host_specyficzne(self):          # bez timeout, sha256sum i /proc
        (self.bin / 'shasum').symlink_to(shutil.which('shasum'))
        wykonywalny(self.bin / 'sysctl', f'#!/bin/bash\ncase "$2" in kern.hv_support) echo {self.hv};; hw.optional.arm64) '
                    f'echo {self.arm};; hw.memsize) echo $((${{MOCK_MEM:-16}} * 1073741824));; *) exit 1;; esac\n')
        share = self.t / 'brew/share/qemu'
        share.mkdir(parents=True)
        (share / 'edk2-x86_64-code.fd').write_bytes(b'\0' * 3653632)
        (share / 'edk2-i386-vars.fd').write_bytes(b'\0' * 540672)
        wykonywalny(self.bin / 'brew', f'#!/bin/bash\necho {self.t}/brew\n')

    def test_konfiguracja(self):
        a, err = self.argv(OVMF_DIR='')
        self.assertEqual([self.wartosc(a, o) for o in ('-accel', '-cpu', '-audiodev')], ['hvf', 'max', 'coreaudio,id=snd'])
        self.assertIn(f'if=pflash,format=raw,readonly=on,file={self.t}/brew/share/qemu/edk2-x86_64-code.fd', a)
        self.assertNotIn('-display', a)
        self.assertEqual(pary(a)[-1], RNG[-1])
        self.assertNotIn('Emulacja', err)

    def test_uruchomienie_i_odmowy(self):
        r = self.uruchom('--bpr')
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn('hvf', self.wykonane())
        r = self.uruchom('--bpr', MOCK_MEM='3')
        self.assertEqual((r.returncode, 'Za mało pamięci' in r.stderr), (1, True))
        for arg in ('--bpr-dev', '--bpr-buduj'):
            r = self.uruchom(arg)
            self.assertEqual((r.returncode, 'wymagają Linuksa' in r.stderr), (1, True))
        self.assertEqual(self.uruchom('--bpr', '--akceleracja', 'kvm').returncode, 1)

    def test_bez_hvf(self):
        a, err = self.argv(MOCK_ACCEL='tcg')
        self.assertTrue(self.wartosc(a, '-accel').startswith('tcg'))
        self.assertIn('nie obsługuje hvf', err)


class MacAppleSilicon(MacIntel):
    arch, arm = 'arm64', '1'

    def test_konfiguracja(self):
        a, err = self.argv(OVMF_DIR='')
        self.assertEqual([self.wartosc(a, o) for o in ('-accel', '-cpu')], ['tcg,thread=single,tb-size=256', 'max'])
        self.assertIn('wielokrotnie wolniej', err)
        self.assertIn('wersji dla procesorów ARM nie ma', err)
        self.assertEqual(pary(a)[-1], RNG[-1])

    def test_uruchomienie_i_odmowy(self):
        self.assertEqual(self.uruchom('--bpr').returncode, 0)
        r = self.uruchom('--bpr', '--akceleracja', 'hvf')
        self.assertEqual((r.returncode, 'Apple Silicon' in r.stderr), (1, True))

    def test_bez_hvf(self):
        pass


class MacAppleSiliconRosetta(MacAppleSilicon):
    arch = 'x86_64'          # uname pod Rosettą


@unittest.skipUnless(PWSH, 'brak PowerShella (ustaw PWSH) - launcher Windows sprawdzony tylko statycznie')
class Windows(Srodowisko):
    def setUp(self):
        super().setUp()
        self.skrypt = self.kat / WIN.name
        # Hosta Windows nie ma: odpowiedzi systemu (hipernadzorca, wolna pamięć) podstawia kopia skryptu.
        t = WIN.read_text(encoding='utf-8-sig')
        t, n = re.subn(r'(?s)(function Test-WindowsHypervisor \{).*?catch \{ return \$false \}\n\}\n', r'\1 return ($env:MOCK_HV -eq "1") }\n', t)
        self.assertEqual(n, 1)
        t = t.replace('function Assert-BprMemory {', 'function Get-CimInstance { [pscustomobject]@{ FreePhysicalMemory = [int]$env:MOCK_FREE * 1024 } }\n'
                      'function Assert-BprMemory {')
        self.skrypt.write_text(t, encoding='utf-8-sig')
        self.qdir = self.t / 'Program Files' / 'qemu ł'
        self.qemu = self.qdir / 'qemu-system-x86_64.exe'
        wykonywalny(self.qemu, QEMU)
        (self.qdir / 'share').mkdir()
        (self.qdir / 'share/edk2-x86_64-code.fd').write_bytes(b'\0' * 3653632)
        self.wzorzec = self.qdir / 'share/edk2-i386-vars.fd'
        self.wzorzec.write_bytes(b'\0' * 540672)

    def uruchom(self, *arg, qemu=None, **e):
        self.log.unlink(missing_ok=True)
        e = {'PATH': '/usr/bin:/bin', 'MOCK_HV': '1', 'MOCK_FREE': '16000', **e}
        return subprocess.run([PWSH, '-NoProfile', '-NonInteractive', '-File', str(self.skrypt), '-QemuPath', str(qemu or self.qemu), *arg],
                              cwd=self.t, text=True, capture_output=True, env=self.srodowisko(**e), timeout=90)

    def raport(self, *arg, **e):
        r = self.uruchom('-Bpr', '-PrintArgv', *arg, **e)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIsNone(self.wykonane())
        return json.loads(r.stdout)

    def test_skladnia(self):
        r = subprocess.run([PWSH, '-NoProfile', '-Command', '$t=$null;$e=$null;$null=[System.Management.Automation.Language.Parser]::ParseFile('
                            f"'{WIN}',[ref]$t,[ref]$e); $e.Count"], text=True, capture_output=True, env=self.srodowisko(PATH='/usr/bin'))
        self.assertEqual(r.stdout.strip(), '0')

    def test_whpx(self):
        d = self.raport()
        a = d['argv']
        self.assertEqual((a[a.index('-accel') + 1], a[a.index('-cpu') + 1]), ('whpx', 'qemu64,+smep,+smap'))
        self.assertIn('-bios', a)
        self.assertNotIn('pflash', ' '.join(a))
        self.assertEqual(pary(a)[-1], RNG[-1])                          # qemu64 nie ma RDRAND
        self.assertEqual(a[a.index('-audiodev') + 1], 'sdl,id=snd')
        a = self.raport('-Akceleracja', 'whpx-irqchip-off')['argv']
        self.assertEqual(a[a.index('-accel') + 1], 'whpx,kernel-irqchip=off')

    def test_tcg_te_same_urzadzenia(self):
        whpx = self.raport()['argv']
        for arg, e, powod in ((('-Akceleracja', 'tcg'), {}, 'jawnie'), ((), {'MOCK_HV': '0'}, 'Platforma funkcji Hypervisor'),
                              ((), {'MOCK_ACCEL': 'tcg'}, 'nie obsługuje WHPX')):
            d = self.raport(*arg, **e)
            a = d['argv']
            self.assertEqual((a[a.index('-accel') + 1], a[a.index('-cpu') + 1]), ('tcg,thread=single,tb-size=256', 'max'))
            self.assertIn(powod, d['accelerator_fallback_reason'])
            self.assertEqual(sum('if=pflash' in x for x in a), 2)
            self.assertEqual(pary(a), pary(whpx))
        r = self.uruchom('-Akceleracja', 'whpx', MOCK_HV='0')
        self.assertEqual((r.returncode, 'jest niedostępna' in r.stdout), (1, True))
        self.assertIsNone(self.wykonane())

    def test_siec_ram_dzwiek(self):
        a = self.raport('-Siec', '0', '-Dzwiek', '0', '-Ram', '1024')['argv']
        self.assertEqual((a[a.index('-nic') + 1], a[a.index('-m') + 1]), ('none', '1024'))
        self.assertNotIn('-netdev', a)
        self.assertNotIn('-audiodev', a)
        a = self.raport('-AudioMode', 'dsound', '-GuestAudio', 'ac97')['argv']
        self.assertEqual(a[a.index('-audiodev') + 1], 'dsound,id=snd')
        self.assertIn('AC97,audiodev=snd', pary(a))
        self.assertNotIn('intel-hda', a)
        self.assertIn('bez dźwięku', self.raport(MOCK_AUDIO='none wav')['audio'])

    def test_bledne_opcje(self):
        for arg in (('-Ram', '3000'), ('-Siec', 'tak'), ('-Dzwiek', '2'), ('-Akceleracja', 'kvm'), ('-Interfejs', 'tekst'), ('-MuzykaWIso', '1'),
                    ('-Mode', '2', '-Ram', '1024')):
            with self.subTest(arg):
                r = self.uruchom(*arg)
                self.assertEqual((r.returncode, 'BLAD' in r.stdout), (2, True), r.stdout + r.stderr)
                self.assertIsNone(self.wykonane())
        self.assertEqual(self.uruchom('-BprDev').returncode, 1)

    def test_uruchomienie(self):
        for arg in ((), ('-Akceleracja', 'tcg')):
            przed = self.wzorzec.read_bytes()
            r = self.uruchom('-Bpr', *arg)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn('media=cdrom,format=raw,readonly=on,file=.\\' + ISO_BPR, self.wykonane())
            self.assertIn('start do pulpitu potwierdzony', r.stdout)
            self.assertEqual(self.wzorzec.read_bytes(), przed)
            self.assertEqual(list((self.kat / '.qemu_firmware').iterdir()), [])
        self.assertIn('emulacja programowa (TCG)', r.stdout)
        self.assertFalse((self.kat / 'wirtualny_dysk.img').exists())

    def test_kody_wyjscia(self):
        self.assertEqual(self.uruchom('-Bpr', MOCK_SERIAL='[KERNEL-PANIC] x').returncode, 6)
        r = self.uruchom('-Bpr', MOCK_EXIT='7')
        self.assertEqual((r.returncode, '-Akceleracja tcg' in r.stdout), (7, True))
        self.assertEqual(list((self.kat / '.qemu_firmware').iterdir()), [])

    def test_iso(self):
        obraz(self.kat / 'BursztynOS.iso', 'BURSZTYN_OS')
        self.assertIn('zgodne', self.uruchom('-Bpr', '-IsoSha256', self.sha.upper()).stdout)
        self.assertEqual(self.uruchom('-Bpr', '-IsoSha256', '0' * 64).returncode, 1)
        plik = Path(f'{self.iso}.sha256')
        plik.write_text(f'{"1" * 64} *{ISO_BPR}\n')
        self.assertEqual(self.uruchom('-Bpr').returncode, 1)
        plik.unlink()
        for zepsuj, powod in ((lambda: obraz(self.iso, obetnij=2048), 'Obraz jest niepełny'), (lambda: self.iso.write_bytes(b'x'), 'nie jest obrazem ISO'),
                              (lambda: obraz(self.iso, 'BURSZTYN_OS'), 'To nie jest obraz BPR'), (lambda: self.iso.unlink(), 'Nie znaleziono obrazu BPR')):
            zepsuj()
            r = self.uruchom('-Bpr')
            self.assertEqual((r.returncode, powod in r.stdout), (1, True), r.stdout)
            self.assertIsNone(self.wykonane(), 'bez cichego przejścia na GRUB')

    def test_braki(self):
        self.assertIn('nie istnieje', self.uruchom('-Bpr', qemu=self.t / 'brak.exe').stdout)
        self.assertIn('Za mało pamięci', self.uruchom('-Bpr', MOCK_FREE='3000').stdout)
        self.assertIn('virtio-rng-pci', self.uruchom('-Bpr', MOCK_DEVICES='VGA virtio-net-pci').stdout)
        self.wzorzec.unlink()
        r = self.uruchom('-Bpr')
        self.assertEqual((r.returncode, 'Nie znaleziono firmware UEFI' in r.stdout), (1, True))
        self.assertIsNone(self.wykonane())

    def test_tryby_bios_odrzucone(self):
        for tryb in ('1', '3', '5', '7', '9', '16'):
            r = self.uruchom('-Mode', tryb)
            self.assertEqual((r.returncode, 'wymaga UEFI' in r.stdout), (2, True), r.stdout)
        self.assertIsNone(self.wykonane())

    def test_tryb_z_dyskiem(self):
        r = self.uruchom('-PrintArgv', '-Mode', '2', '-FirmwarePath', 'C:/QEMU/OVMF.fd')
        a = json.loads(r.stdout)['argv']
        self.assertEqual(a[a.index('-cdrom') + 1], '.\\' + ISO_BPR)
        self.assertEqual((a[a.index('-accel') + 1], a[a.index('-audiodev') + 1]), ('tcg,thread=single', 'dsound,id=snd'))


class WindowsStatycznie(unittest.TestCase):
    """Zgodność z Windows PowerShell 5.1: BOM i brak składni wprowadzonej w PowerShell 7."""

    def test_ps51(self):
        surowe = WIN.read_bytes()
        self.assertTrue(surowe.startswith(b'\xef\xbb\xbf'))
        kod = '\n'.join(w for w in surowe.decode('utf-8-sig').splitlines() if not w.lstrip().startswith('#'))
        self.assertNotRegex(kod, r'\?\?|\?\.\w|&&|\|\||-Parallel|ConvertFrom-Json -AsHashtable|\) \? ')
        self.assertNotIn('RunAs', kod)

    def test_bash_32(self):
        """macOS ma bash 3.2: bez tablic asocjacyjnych, mapfile, zmiany wielkości liter i odwołań -n."""
        kod = UNIX.read_text()
        self.assertNotRegex(kod, r'declare -A|local -[nA]|mapfile|readarray|\$\{\w+(,,|\^\^)\}|\|&|&>>')
        self.assertNotRegex(kod, r'(?m)^\s*(?!elif|if|timeout)[^#\n]*[(| ]timeout \d')


if __name__ == '__main__':
    unittest.main()
