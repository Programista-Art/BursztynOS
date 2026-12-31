#!/usr/bin/env python3
"""Próby offline ścieżki roboczej BRB: budowa, publikacja ISO, RAM, sieć, dźwięk, strażnik i ocena startu.
Maszyna QEMU nie jest uruchamiana."""
import argparse
import contextlib
import io
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'narzedzia/brb'))
import dev_workflow as W

MIB = W.zasoby.MIB


class Atrapa(unittest.TestCase):
    """Prawdziwe build/validate/launch/main na drzewie tymczasowym; polecenia zewnętrzne zastąpione."""

    def setUp(self):
        t = tempfile.TemporaryDirectory(prefix='brb-dev-przeplyw-')
        self.addCleanup(t.cleanup)
        self.root = Path(t.name)
        dev = self.root / '.brb-build/local-brb-dev/workflow'
        work = dev / 'budowa'
        pack = work / 'lokalne'
        work.mkdir(parents=True)
        for f in ('CODE.fd', 'VARS.fd'):
            (self.root / f).write_bytes(b'ovmf')
        self.sources = {'jadro/a.cpp': '1'}
        self.wolne = 5000
        self.psuj = None
        self.log = '\n'.join(W.PULPIT)
        self.wywolania = []
        self.w_iso, self.pomijane = {}, ()
        self.iso = self.root / W.ISO.name
        for n, v in dict(DEV=dev, WORK=work, PACK=pack, ISO=self.iso, KERNEL=work / 'system_operacyjny.bin',
                         EFI=work / '.brb-build/uefi/brb-x64.efi', PUBLIC=pack / 'system_operacyjny.bin',
                         MANIFEST=pack / 'iso-brb6-manifest.json', run=self.run_atrapa, loads=lambda b: b,
                         sync=self.sync_atrapa, muzyka_z_iso=lambda i: dict(self.w_iso), compiler=lambda n: sys.executable,
                         audit_dev=lambda i, e: self.krok('audyt')).items():
            p = patch.object(W, n, v)
            p.start()
            self.addCleanup(p.stop)
        self.launcher = self.root / 'launcher.sh'
        self.dzwiek_hosta('echo "PipeWire odpowiada" >&2; echo pipewire,id=snd')
        p = patch.object(W, 'LAUNCHER', self.launcher)
        p.start()
        self.addCleanup(p.stop)
        p = patch.object(W.zasoby, 'meminfo', lambda: {'MemAvailable': self.wolne * MIB})
        p.start()
        self.addCleanup(p.stop)
        p = patch.object(W.blokada_qemu, 'WylacznoscQemu', lambda s: contextlib.nullcontext())
        p.start()
        self.addCleanup(p.stop)

    def argumenty(self, ram='2048', siec='1', audiodev='pipewire,id=snd', karta='hda'):
        return argparse.Namespace(qemu='/nie/ma/qemu', code=str(self.root / 'CODE.fd'),
                                  vars=str(self.root / 'VARS.fd'), ram=ram, sha_iso=None,
                                  siec=siec, audiodev=audiodev, karta_dzwieku=karta)

    def dzwiek_hosta(self, tresc):
        """Atrapa launchera; zapisuje swoje argumenty i zmienną QEMU."""
        self.launcher.write_text(f'#!/bin/sh\necho "$QEMU $*" > "{self.root}/.brb-build/launcher.arg"\n{tresc}\n')
        self.launcher.chmod(0o755)

    def sync_atrapa(self, muzyka):
        return {n: h for n, h in self.sources.items() if muzyka or not n.startswith(W.MUZYKA)}

    def krok(self, nazwa):
        self.wywolania.append(nazwa)
        if self.psuj == nazwa:
            raise subprocess.CalledProcessError(1, nazwa)

    def run_atrapa(self, cmd, cwd=None, env=None):
        c = [str(x) for x in cmd]
        if c[0] == 'make':
            self.krok('make')
            self.make = c
            tresc = json.dumps(self.sync_atrapa(False)).encode()
            for f in (W.KERNEL, W.EFI, W.WORK / 'tapety.pak', W.WORK / 'ustawienia.bin'):
                f.parent.mkdir(parents=True, exist_ok=True)
                f.write_bytes(f.name.encode() + tresc)
        elif 'package_release_kernel.py' in c[1]:
            W.PUBLIC.write_bytes(W.KERNEL.read_bytes())
        elif 'zbuduj_iso_brb6.py' in c[1]:
            self.krok('pakowanie')
            self.pakowanie = c
            iso = Path(c[c.index('--iso') + 1])
            self.assertNotEqual(iso, self.iso)          # kandydat nigdy nie powstaje w miejscu publikacji
            self.w_iso = {n[len(W.MUZYKA):]: h for n, h in self.sync_atrapa(env['MUZYKA_W_ISO'] == '1').items()
                          if n.startswith(W.MUZYKA) and n not in self.pomijane}
            iso.write_bytes(b'ISO' + W.KERNEL.read_bytes() + json.dumps(self.w_iso).encode())
            h = W.sha
            W.MANIFEST.write_text(json.dumps({
                'iso': str(iso), 'sha256_iso': h(iso),
                'pliki_iso_modulow': {'/BOOT/SYSTEM_OPERACYJNY.BIN': {'sha256': h(W.PUBLIC)},
                                      '/BOOT/TAPETY.PAK': {'sha256': h(W.WORK / 'tapety.pak')},
                                      '/BOOT/INSTALLER/BPRX64.EFI': {'sha256': h(W.EFI)}},
                'efi_img': {'pliki': {'/EFI/BOOT/BOOTX64.EFI': {'sha256': h(W.EFI)}}}}))
        elif 'waliduj_iso_brb.py' in c[1]:
            self.krok('walidacja')
        elif 'verify_bsf_iso.py' in c[1]:
            self.krok('bsf')
        elif 'sprawdz_zaufanie_tozsamosci.py' in c[1]:
            self.krok('zaufanie')
        elif 'uruchom_obciazenie.py' in c[1]:
            self.start = c
            self.krok('start')
            d = Path(c[c.index('--katalog') + 1])
            d.mkdir(exist_ok=True)
            (d / (c[c.index('--id') + 1] + '.obciazenie.log')).write_text(self.log)
        else:
            self.fail(f'nieoczekiwane polecenie: {c}')

    def main(self, *arg):
        """(kod, tekst): kod 0 albo komunikat odmowy."""
        self.wywolania.clear()
        out = io.StringIO()
        with patch.object(sys, 'argv', ['dev_workflow.py', *arg, '--qemu', '/nie/ma/qemu', '--code',
                                        str(self.root / 'CODE.fd'), '--vars', str(self.root / 'VARS.fd')]), \
                contextlib.redirect_stdout(out):
            try:
                W.main()
            except (RuntimeError, OSError, subprocess.CalledProcessError) as e:
                return str(e), out.getvalue()
        return 0, out.getvalue()


class Publikacja(Atrapa):
    def test_iso_w_katalogu_glownym_po_wszystkich_kontrolach(self):
        kod, tekst = self.main('buduj')
        self.assertEqual(kod, 0)
        self.assertEqual(self.wywolania, ['make', 'pakowanie', 'walidacja', 'bsf', 'zaufanie', 'audyt'])
        self.assertIn(f'SHA-256: {W.sha(self.iso)}', tekst)
        self.assertEqual(json.loads(W.MANIFEST.read_text())['sha256_iso'], W.sha(self.iso))
        self.assertEqual(sorted(p.name for p in self.root.iterdir()),
                         ['.brb-build', 'BursztynOS-BRB-Live-DEV.iso', 'CODE.fd', 'VARS.fd', 'launcher.sh'])

    def test_przyrostowo_bez_zmian_tylko_walidacja(self):
        self.main('buduj')
        przed = self.iso.stat()
        self.assertEqual(self.main('buduj')[0], 0)
        self.assertEqual(self.wywolania, ['walidacja', 'bsf', 'zaufanie', 'audyt'])
        self.assertEqual((przed.st_ino, przed.st_mtime_ns), (self.iso.stat().st_ino, self.iso.stat().st_mtime_ns))

    def test_zmiana_zrodla_bez_wymuszania_zmiana_makefile_z_wymuszeniem(self):
        self.main('buduj')
        self.sources['jadro/a.cpp'] = '2'
        self.assertEqual(self.main('buduj')[0], 0)
        self.assertNotIn('-B', self.make)
        self.sources['Makefile'] = 'x'
        self.assertEqual(self.main('buduj')[0], 0)
        self.assertIn('-B', self.make)

    def test_brak_iso_publikuje_ponownie(self):
        self.main('buduj')
        self.iso.unlink()
        self.assertEqual(self.main('buduj')[0], 0)
        self.assertEqual(self.wywolania, ['pakowanie', 'walidacja', 'bsf', 'zaufanie', 'audyt'])
        self.assertTrue(self.iso.is_file())

    def test_porazka_nie_publikuje_i_nie_uruchamia_starego_iso(self):
        self.main('buduj')
        stare = self.iso.read_bytes()
        for i, etap in enumerate(('make', 'pakowanie', 'walidacja', 'bsf', 'zaufanie', 'audyt')):
            with self.subTest(etap):
                self.sources['jadro/a.cpp'] = f'zmiana {i}'
                self.psuj = etap
                kod, _ = self.main('uruchom')
                self.assertIn('QEMU nie uruchomiono', kod)
                self.assertIn('pochodzi z wcześniejszej budowy', kod)
                self.assertNotIn('start', self.wywolania)
                self.assertEqual(self.iso.read_bytes(), stare)

    def test_po_nieudanej_walidacji_powrot_do_starych_zrodel(self):
        self.main('buduj')
        stare = W.sha(self.iso)
        self.sources['jadro/a.cpp'] = '2'
        self.psuj = 'walidacja'
        self.main('buduj')
        self.sources['jadro/a.cpp'] = '1'
        self.psuj = None
        self.assertEqual(self.main('buduj')[0], 0)
        self.assertEqual(W.sha(self.iso), stare)

    def test_uszkodzone_iso_odrzucone(self):
        self.main('buduj')
        self.iso.write_bytes(self.iso.read_bytes()[:-1] + b'?')
        kod, _ = self.main('uruchom')
        self.assertIn('SHA-256 ISO niezgodny', kod)
        self.assertNotIn('start', self.wywolania)

    def test_polityka_metadanych_tylko_kandydat_i_katalog_glowny(self):
        import dev_metadata as M
        self.assertEqual(M.PUBLIKACJA, ROOT / 'BursztynOS-BRB-Live-DEV.iso')
        with tempfile.TemporaryDirectory() as t:
            t = Path(t).resolve()
            dev = t / 'workflow'
            (dev / 'budowa/lokalne').mkdir(parents=True)
            with patch.object(M, 'DEV', dev), patch.object(M, 'PUBLIKACJA', t / M.ISO_NAME):
                for p, ok in ((t / M.ISO_NAME, True), (dev / 'budowa/lokalne' / M.ISO_NAME, True),
                              (dev / M.ISO_NAME, False), (t / 'BursztynOS.iso', False)):
                    p.write_bytes(b'x')
                    if ok:
                        M.local_paths(p)
                    else:
                        self.assertRaises(RuntimeError, M.local_paths, p)
                (t / M.ISO_NAME).unlink()
                (t / M.ISO_NAME).symlink_to(t / 'BursztynOS.iso')
                self.assertRaises(RuntimeError, M.local_paths, t / M.ISO_NAME)

    def test_git_ignoruje_iso(self):
        r = subprocess.run(['git', 'check-ignore', '-q', W.ISO.name], cwd=ROOT)
        self.assertEqual(r.returncode, 0)


class Uruchomienie(Atrapa):
    def test_polecenie_dla_kazdego_ram(self):
        for ram in ('1024', '2048', '4096'):
            a = W.qemu_args(self.argumenty(ram), 'VARS')
            self.assertEqual(a[a.index('-m') + 1], ram)
            self.assertEqual(a.count('-m'), 1)
            self.assertEqual(a[a.index('-cpu') + 1], 'max')         # RDRAND; bez niego jądro zatrzymuje start
            self.assertEqual(a[a.index('-machine') + 1], 'pc,hpet=on')
            self.assertEqual([a[i + 1] for i, x in enumerate(a) if x == '-accel'], ['kvm'])
            self.assertIn(f'media=cdrom,format=raw,readonly=on,file={self.iso}', a)
        with contextlib.redirect_stdout(io.StringIO()) as out, \
                contextlib.redirect_stderr(io.StringIO()), \
                patch.object(sys, 'argv', ['x', 'polecenie', '--ram', '1024']):
            W.main()
        self.assertIn(' -m 1024 ', out.getvalue())
        self.assertIn(f'file={self.iso}', out.getvalue())

    def test_niedozwolony_ram(self):
        for ram in ('', '0', '-1', '512', '1023', '2047', '3072', '8192', '2G', '2048M', ' 2048', '2048 ', '02048',
                    '٢٠٤٨', '1e3', '2048;true'):
            for tryb in ('uruchom', 'polecenie', 'wewnatrz'):
                with self.subTest(ram=ram, tryb=tryb):
                    kod, _ = self.main(tryb, f'--ram={ram}')
                    self.assertIn('Nieobsługiwana wartość RAM', str(kod))
                    self.assertEqual(self.wywolania, [])

    def test_limity(self):
        self.assertEqual(W.profil_ram('2048'), {'ram': 2048, 'high': 2816, 'max': 3072, 'host': 3840})
        for ram in W.RAM_DOZWOLONY:
            p = W.profil_ram(str(ram))
            # Strażnik kończy sesję przy 90% memory.max albo przyroście memory.high (W6).
            self.assertGreaterEqual(min(p['high'], 0.9 * p['max']), ram + W.NARZUT_QEMU_MIB)
            self.assertGreaterEqual(p['host'] - ram - W.NARZUT_QEMU_MIB, 1280)

    def test_start_przez_straznika(self):
        self.wolne = 6000
        for ram, high, maks, host in (('1024', '1792M', '2048M', '2816'), ('2048', '2816M', '3072M', '3840'),
                                      ('4096', '4864M', '5120M', '5888')):
            kod, tekst = self.main('uruchom', '--ram', ram)
            self.assertEqual(kod, 0)
            s = self.start
            for opcja, w in (('--memory-high', high), ('--memory-max', maks), ('--min-avail-mib', host),
                             ('--swap-max', '256M'), ('--cpu-quota', '300%'), ('--ram', ram),
                             ('--sha-iso', W.sha(self.iso))):
                self.assertEqual(s[s.index(opcja) + 1], w)
            self.assertEqual('UWAGA: RAM=' in tekst, ram != '2048')

    def test_za_malo_pamieci_hosta(self):
        for ram, host in (('1024', 2816), ('2048', 3840), ('4096', 5888)):
            self.wolne = host - 1
            kod, _ = self.main('uruchom', '--ram', ram)
            self.assertIn(f'wymagane {host} MiB', kod)
            self.assertEqual(self.wywolania, [])
            self.wolne = host
            self.assertEqual(self.main('uruchom', '--ram', ram)[0], 0)

    def test_pamiec_spada_w_trakcie_budowy(self):
        p = patch.object(W, 'build', lambda o: setattr(self, 'wolne', 1000) or 'x')
        with p:
            self.assertIn('odmowa', self.main('uruchom')[0])
        self.assertNotIn('start', self.wywolania)

    def test_uruchamiacz_odmawia_przy_malej_pamieci(self):
        with tempfile.TemporaryDirectory() as t:
            r = subprocess.run([sys.executable, ROOT / 'narzedzia/brb/uruchom_obciazenie.py', '--id', 'odmowa', '--katalog',
                                t, '--min-avail-mib', '99999999', '--', 'touch', t + '/ruszylo'],
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 5)
            self.assertIn('BLOCKED', r.stdout)
            self.assertFalse(Path(t, 'ruszylo').exists())

    def test_wewnatrz_sprawdza_iso_i_pamiec(self):
        self.main('buduj')
        o = self.argumenty()
        start = []
        with patch.object(W, 'run', start.append):
            for sha in (None, '', '0' * 64):
                o.sha_iso = sha
                self.assertRaisesRegex(RuntimeError, 'nie jest obrazem', W.launch, o)
            o.sha_iso = W.sha(self.iso)
            self.wolne = 3839
            self.assertRaisesRegex(RuntimeError, 'odmowa', W.launch, o)
            self.assertEqual(start, [])
            self.wolne = 3840
            W.launch(o)
        self.assertEqual(len(start), 1)
        self.assertEqual((self.root / 'VARS.fd').read_bytes(), b'ovmf')
        self.assertNotIn(f"if=pflash,format=raw,file={self.root / 'VARS.fd'}", start[0])   # tylko prywatna kopia

    def test_wewnatrz_poza_scope_odmawia(self):
        self.assertIn('Brak chronionej scope', self.main('wewnatrz', '--sha-iso', 'x')[0])

    def test_kod_zero_qemu_bez_pulpitu_to_blad(self):
        panika = '[KERNEL-PANIC] Brak bezpiecznego zrodla entropii (RDRAND albo VirtIO-RNG).'
        for log, opis in ((panika, 'zrodla entropii'), ('', 'brak w konsoli'), (W.PULPIT[0], 'brak w konsoli'),
                          ('\n'.join(W.PULPIT) + '\n' + panika, 'zrodla entropii')):
            self.log = log
            kod, tekst = self.main('uruchom')
            self.assertIn('System nie potwierdził pulpitu', str(kod))
            self.assertIn(opis, kod)
            self.assertNotIn('potwierdzony', tekst)


def pary(a):
    """Opcje QEMU jako lista (opcja, wartość)."""
    return list(zip(a[1::2], a[2::2]))


SIEC = [('-netdev', 'user,id=n1'), ('-device', 'virtio-net-pci,netdev=n1,disable-legacy=on')]
HDA = [('-device', 'intel-hda'), ('-device', 'hda-output,audiodev=snd')]


class SiecDzwiek(Atrapa):
    def polecenie(self, *arg):
        with contextlib.redirect_stderr(io.StringIO()) as err:
            kod, out = self.main('polecenie', *arg)
        return kod, (shlex.split(out) if kod == 0 else out), err.getvalue()

    def test_cztery_kombinacje(self):
        kod, bez, _ = self.polecenie('--siec=0', '--dzwiek=0')
        self.assertEqual(kod, 0)
        self.assertIn(('-nic', 'none'), pary(bez))
        self.assertFalse([x for x in bez if 'audio' in x or 'hda' in x or 'net' in x.replace('-netdev', 'net') and x != 'none'])
        dzwiek = [('-audiodev', 'pipewire,id=snd'), *HDA]
        for arg, nowe in (((), SIEC + dzwiek), (('--dzwiek=1',), SIEC + dzwiek), (('--dzwiek=0',), SIEC),
                          (('--siec=0',), [('-nic', 'none')] + dzwiek)):
            with self.subTest(arg):
                kod, a, _ = self.polecenie(*arg)
                self.assertEqual(kod, 0)
                # Poza siecią i dźwiękiem polecenie jest identyczne, z tą samą kolejnością.
                self.assertEqual([p for p in pary(a) if p not in nowe], [p for p in pary(bez) if p != ('-nic', 'none')])
                self.assertEqual([p for p in pary(a) if p in nowe], nowe)

    def test_te_same_urzadzenia_co_profil_virtio(self):
        r = subprocess.run(['make', '-s', 'runuefi-virtio-argv'], cwd=ROOT, capture_output=True, text=True,
                           env={k: v for k, v in os.environ.items() if not k.startswith(('MAKE', 'MFLAGS', 'QEMU'))})
        self.assertEqual(r.returncode, 0, r.stderr)
        virtio = pary(json.loads(r.stdout)['argv'])
        for p in SIEC + HDA:
            self.assertIn(p, virtio)
        self.assertIn(('-audiodev', 'alsa,id=snd'), virtio)
        self.assertEqual(list(W.ARG_SIEC), [x for p in SIEC for x in p])
        self.assertEqual(list(W.ARG_KARTA['hda']), [x for p in HDA for x in p])

    def test_bez_uprzywilejowanej_sieci_i_przekierowan(self):
        for ram in ('1024', '2048', '4096'):
            for siec in '01':
                a = W.qemu_args(self.argumenty(ram, siec), 'VARS')
                tekst = ' '.join(a)
                for zle in ('hostfwd', 'guestfwd', 'tap', 'bridge', 'vhost', 'vfio', 'passt', 'smb=', 'tftp', 'sudo', 'socket'):
                    self.assertNotIn(zle, tekst)
                self.assertEqual(a.count('-netdev'), int(siec))
                self.assertEqual(a[a.index('-m') + 1], ram)

    def test_bledne_wartosci(self):
        for opcja, nazwa, zle in (('--siec', 'SIEC', ('', '2', 'tak', 'auto', '01', '1 ', '1;true', 'user,hostfwd=tcp::1-:1')),
                                  ('--dzwiek', 'DZWIEK', ('', '2', 'AUTO', 'tak', '1 ')),
                                  ('--wyjscie-dzwieku', 'AUDIO_BACKEND', ('', 'none', 'wav', 'oss', 'pipewire,x=1')),
                                  ('--karta-dzwieku', 'QEMU_GUEST_AUDIO', ('', 'sb16', 'HDA'))):
            for w in zle:
                for tryb in ('uruchom', 'polecenie', 'wewnatrz'):
                    with self.subTest(opcja=opcja, w=w, tryb=tryb):
                        self.assertIn(f'Nieobsługiwana wartość {nazwa}', str(self.main(tryb, f'{opcja}={w}')[0]))
                        self.assertEqual(self.wywolania, [])
        for w in ('none,id=snd', 'wav,id=snd,path=/x', 'pipewire', 'pa,id=snd,server=x'):
            self.assertIn('Nieobsługiwane wyjście', str(self.main('wewnatrz', f'--audiodev={w}')[0]))

    def test_brak_wyjscia_dzwieku_hosta(self):
        for tresc in ('echo "BLAD: brak serwera" >&2; exit 3', 'echo none,id=snd', 'echo wav,id=snd,path=/x', 'true'):
            self.dzwiek_hosta(tresc)
            with self.subTest(tresc):
                kod, _ = self.main('uruchom', '--dzwiek=1')
                self.assertIn('DZWIEK=1, ale host nie ma działającego wyjścia dźwięku', kod)
                self.assertEqual(self.wywolania, [])                      # odmowa przed budową
                kod, tekst = self.main('uruchom')
                self.assertEqual(kod, 0)
                self.assertIn('UWAGA: maszyna bez dźwięku', tekst)
                self.assertNotIn('--audiodev', self.start)
                kod, a, err = self.polecenie()
                self.assertIn('UWAGA: maszyna bez dźwięku', err)
                self.assertNotIn('-audiodev', a)
        self.launcher.unlink()
        self.assertIn('nie ma działającego', self.main('uruchom', '--dzwiek=1')[0])

    def test_wybor_wyjscia_i_karty(self):
        self.dzwiek_hosta('echo alsa,id=snd')
        kod, a, _ = self.polecenie('--wyjscie-dzwieku=alsa', '--karta-dzwieku=ac97')
        self.assertIn(('-audiodev', 'alsa,id=snd'), pary(a))
        self.assertIn(('-device', 'AC97,audiodev=snd'), pary(a))
        self.assertNotIn('intel-hda', a)
        self.assertEqual((self.root / '.brb-build/launcher.arg').read_text().strip(),
                         '/nie/ma/qemu --audio-wybor --audio alsa --guest-audio ac97')

    def test_pokazane_polecenie_rowne_wykonanemu(self):
        self.main('buduj')
        for arg in ((), ('--siec=0',), ('--dzwiek=0',), ('--siec=0', '--dzwiek=0'), ('--ram=1024', '--dzwiek=1'),
                    ('--karta-dzwieku=ac97',)):
            with self.subTest(arg):
                kod, pokazane, _ = self.polecenie(*arg)
                self.assertEqual(self.main('uruchom', *arg)[0], 0)
                wewnatrz = self.start[self.start.index('wewnatrz'):]
                wykonane = []
                with patch.object(W, 'run', wykonane.append), patch.object(sys, 'argv', ['x', *wewnatrz]), \
                        patch.object(W.zasoby, 'cgroup_procesu', lambda p: '/x/brb-obc-brb-dev-abc.scope'):
                    W.main()
                bez_vars = lambda a: [x for x in a if not x.startswith('if=pflash,format=raw,file=')]
                self.assertEqual(len(wykonane), 1)
                self.assertEqual(bez_vars(wykonane[0]), bez_vars(pokazane))

    def test_zmiana_maszyny_bez_budowy(self):
        self.main('buduj')
        przed = self.iso.stat()
        for arg in (('--siec=0',), ('--dzwiek=0',), ('--ram=1024',), ('--karta-dzwieku=ac97',), ()):
            self.assertEqual(self.main('uruchom', *arg)[0], 0)
            self.assertEqual(self.wywolania, ['walidacja', 'bsf', 'zaufanie', 'audyt', 'start'])
        self.assertEqual((przed.st_ino, przed.st_mtime_ns), (self.iso.stat().st_ino, self.iso.stat().st_mtime_ns))

    def test_muzyka_niezalezna_od_dzwieku(self):
        self.sources[W.MUZYKA + 'a.wav'] = 'a'
        for muzyka in '01':
            for dzwiek in ('auto', '0'):
                self.assertEqual(self.main('uruchom', '--muzyka', muzyka, '--dzwiek', dzwiek)[0], 0)
                self.assertEqual('--audiodev' in self.start, dzwiek == 'auto')
                self.assertEqual(self.w_iso, {'a.wav': 'a'} if muzyka == '1' else {})

    def test_konsola_rozroznia_karte_od_lacznosci(self):
        pulpit = '\n'.join(W.PULPIT)
        for log, jest in ((pulpit + '\n[DHCP] IPv4: 10.0.2.15\n[AUDIO] Wyjscie PCM: Intel HDA.',
                           ('Sieć: adres 10.0.2.15 z DHCP. Dostępu do Internetu to nie potwierdza.',
                            'Dźwięk: kontroler gotowy. Słyszalności to nie potwierdza.')),
                          (pulpit + '\n[SIEC] Brak zarejestrowanej karty sieciowej.',
                           ('jądro nie wykryło karty', 'nie zgłosiło wyjścia PCM')),
                          (pulpit + '\n[DHCP] Timeout oczekiwania na DHCPOFFER.\npipewire: Failed to connect',
                           ('brak adresu z DHCP', 'dźwięk hosta: pipewire: Failed'))):
            self.log = log
            kod, tekst = self.main('uruchom')
            self.assertEqual(kod, 0)
            for x in jest:
                self.assertIn(x, tekst)
        kod, tekst = self.main('uruchom', '--siec=0', '--dzwiek=0')
        self.assertNotIn('DHCP', tekst)
        self.assertNotIn('PCM', tekst)

    def test_make_przekazuje_opcje(self):
        def make(*arg):
            env = {k: v for k, v in os.environ.items()
                   if not k.startswith(('MAKE', 'MFLAGS')) and k not in ('SIEC', 'DZWIEK', 'AUDIO_BACKEND', 'RAM', 'INTERFEJS')}
            return subprocess.run(['make', '-n', *arg], cwd=ROOT, capture_output=True, text=True, env=env).stdout
        for cel in ('runuefi-brb', 'runuefi-brb-argv'):
            self.assertIn("--ram '2048' --siec '1' --dzwiek 'auto' --wyjscie-dzwieku 'auto' --karta-dzwieku 'hda'", make(cel))
            self.assertIn("--ram '1024' --siec '0' --dzwiek '0'", make(cel, 'RAM=1024', 'SIEC=0', 'DZWIEK=0'))
        self.assertNotIn('--siec', make('iso-brb-live', 'SIEC=0'))
        for cel in ('iso-brb-live', 'runuefi-brb', 'runuefi-brb-argv'):
            self.assertIn("--interfejs 'auto'", make(cel))
            for i in W.INTERFEJSY:
                self.assertIn(f"--interfejs '{i}'", make(cel, f'INTERFEJS={i}'))
        formalne = make('iso-brb6', '-o', '.brb-build/uefi/brb-x64.efi')   # profile formalne bez zmian
        self.assertIn('zbuduj_iso_brb6.py', formalne)
        self.assertNotIn('interfejs', formalne)


class Interfejs(Atrapa):
    """INTERFEJS: domyślnie auto; tekst nadal do wyboru, bez klucza w BRB.CFG; zmiana ponawia tylko pakowanie."""

    def buduj(self, *arg):
        kod, _ = self.main('buduj', *arg)
        return kod, list(self.wywolania), [x for x in self.pakowanie if 'interfejs' in x]

    def test_zmiana_tylko_pakuje(self):
        pakuj, bez_zmian = ['pakowanie', 'walidacja', 'bsf', 'zaufanie', 'audyt'], ['walidacja', 'bsf', 'zaufanie', 'audyt']
        self.assertEqual(self.buduj()[2], ['--cfg-dodatkowe=--interfejs=auto'])
        self.assertEqual(self.buduj('--interfejs', 'auto')[:2], (0, bez_zmian))
        for i, klucz in (('tekst', []), ('grafika', ['--cfg-dodatkowe=--interfejs=grafika'])):
            self.assertEqual(self.buduj('--interfejs', i), (0, pakuj, klucz))
            self.assertEqual(self.buduj('--interfejs', i)[:2], (0, bez_zmian))
        self.assertEqual(self.buduj(), (0, pakuj, ['--cfg-dodatkowe=--interfejs=auto']))

    def test_bledna_wartosc(self):
        for i in ('', 'gui', 'Grafika', "auto' x"):
            kod, _ = self.main('uruchom', '--interfejs', i)
            self.assertIn('INTERFEJS', kod)
            self.assertEqual(self.wywolania, [])


class Konfiguracja(unittest.TestCase):
    """Prawdziwy generator BRB.CFG: domyślny plik bez nowego klucza."""

    def generuj(self, *arg):
        with tempfile.TemporaryDirectory(prefix='brb-cfg-') as t:
            inwentarz = Path(t) / 'moduly.cfg'
            inwentarz.write_text(''.join(f'menuentry "{n}" {{\n multiboot2 /boot/system_operacyjny.bin\n module2 /boot/tapety.pak tapety.pak\n}}\n'
                                         for n in ('Bursztyn OS', 'Instalator')), encoding='utf-8')
            r = subprocess.run([sys.executable, str(Path(W.__file__).parent / 'generuj_brb_cfg6.py'), '--inwentarz', str(inwentarz),
                                '--wyjscie', t + '/BRB.CFG', '--mapa', t + '/mapa.tsv', *arg], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            return (Path(t) / 'BRB.CFG').read_bytes()

    def test_klucz_tylko_gdy_niedomyslny(self):
        zwykly = self.generuj()
        self.assertNotIn(b'interfejs', zwykly)
        self.assertEqual(self.generuj('--interfejs', 'tekst'), zwykly)
        self.assertEqual(self.generuj('--interfejs', 'auto').replace(b'interfejs = auto\n', b''), zwykly)


class Muzyka(Atrapa):
    PAKOWANIE = ['pakowanie', 'walidacja', 'bsf', 'zaufanie', 'audyt']

    def buduj(self, muzyka='1'):
        return self.main('buduj', '--muzyka', muzyka)

    def test_dodanie_zmiana_usuniecie_tylko_pakuja(self):
        self.sources[W.MUZYKA + 'a.wav'] = '1'
        self.assertEqual(self.buduj()[0], 0)
        jadro = W.KERNEL.stat().st_mtime_ns
        for nazwa, tresc in (('b.mp3', '1'), ('a.wav', '2'), ('b.mp3', None)):
            with self.subTest(nazwa=nazwa, tresc=tresc):
                if tresc:
                    self.sources[W.MUZYKA + nazwa] = tresc
                else:
                    del self.sources[W.MUZYKA + nazwa]
                kod, tekst = self.buduj()
                self.assertEqual((kod, self.wywolania), (0, self.PAKOWANIE))
                self.assertEqual(self.w_iso.get(nazwa), tresc)
                self.assertIn('SHA-256 zgodne: ' + ', '.join(self.w_iso), tekst)
                self.assertEqual(self.buduj()[0], 0)
                self.assertEqual(self.wywolania, self.PAKOWANIE[1:])     # bez zmian: tylko walidacja
        self.assertEqual(W.KERNEL.stat().st_mtime_ns, jadro)

    def test_przelaczanie_bez_kompilacji(self):
        self.sources[W.MUZYKA + 'a.wav'] = '1'
        self.assertEqual(self.buduj('0')[0], 0)
        bez = W.sha(self.iso)
        self.assertEqual(self.w_iso, {})
        self.assertEqual(self.buduj()[0], 0)
        self.assertEqual(self.wywolania, self.PAKOWANIE)
        self.assertEqual(self.w_iso, {'a.wav': '1'})
        kod, tekst = self.buduj('0')
        self.assertEqual((kod, self.wywolania, self.w_iso, W.sha(self.iso)), (0, self.PAKOWANIE, {}, bez))
        self.assertIn('brak w ISO (MUZYKA_W_ISO=0)', tekst)
        self.sources[W.MUZYKA + 'b.wav'] = '1'                            # wyłączona muzyka nie unieważnia ISO
        self.assertEqual(self.buduj('0')[0], 0)
        self.assertEqual(self.wywolania, self.PAKOWANIE[1:])

    def test_pusty_katalog_i_bledna_wartosc(self):
        self.sources[W.MUZYKA + 'okladka.jpg'] = '1'
        for arg, opis in (('1', 'nie zawiera plików .wav ani .mp3'), ('2', 'MUZYKA_W_ISO')):
            kod, _ = self.main('uruchom', '--muzyka', arg)
            self.assertIn(opis, kod)
            self.assertEqual(self.wywolania, [])
        self.assertEqual(self.buduj('0')[0], 0)

    def test_pominiete_wymienione_z_nazwy(self):
        self.sources.update({W.MUZYKA + 'a.wav': '1', W.MUZYKA + 'Duży.wav': '2'})
        self.pomijane = (W.MUZYKA + 'Duży.wav',)
        kod, tekst = self.buduj()
        self.assertEqual(kod, 0)
        self.assertIn('w ISO 1 z 2 utworów', tekst)
        self.assertRegex(tekst, 'UWAGA: pominięto .*: Duży.wav')

    def test_niezgodna_muzyka_nie_jest_publikowana(self):
        self.sources[W.MUZYKA + 'a.wav'] = '1'
        for muzyka, w_iso in (('1', {}), ('1', {'a.wav': 'x'}), ('1', {'a.wav': '1', 'obcy.wav': '1'}), ('0', {'a.wav': '1'})):
            with self.subTest(muzyka=muzyka, w_iso=w_iso), patch.object(W, 'muzyka_z_iso', lambda i: w_iso):
                kod, _ = self.main('uruchom', '--muzyka', muzyka)
                self.assertIn('Muzyka w ISO niezgodna', kod)
                self.assertFalse(self.iso.exists())
                self.assertNotIn('start', self.wywolania)


class PakietMuzyki(unittest.TestCase):
    """Prawdziwe package_muzyka, limity z nagłówka BRB, sync i odczyt z ISO zbudowanego przez xorriso."""

    def setUp(self):
        import package_muzyka
        import zbuduj_iso_brb6
        self.P, self.B = package_muzyka, zbuduj_iso_brb6
        t = tempfile.TemporaryDirectory(prefix='brb-muzyka-')
        self.addCleanup(t.cleanup)
        self.t = Path(t.name)
        self.src = self.t / 'src'
        self.src.mkdir()
        (self.t / 'st/boot').mkdir(parents=True)
        self.cfg = self.t / 'st/boot/moduly.cfg'

    def pakuj(self, limit=None):
        self.cfg.write_text(self.B.SZABLON)
        env = {'MUZYKA_W_ISO': '1', **({'MUZYKA_LIMIT_MODULU': str(limit)} if limit else {})}
        zbierz = self.P.zbierz
        with patch.dict(os.environ, env), patch.object(self.P, 'zbierz', lambda: zbierz(self.src)), \
                contextlib.redirect_stdout(io.StringIO()) as out:
            if not limit:
                os.environ.pop('MUZYKA_LIMIT_MODULU', None)
            self.P.package(self.t / 'st')
        return out.getvalue()

    def test_limity_z_naglowka_brb(self):
        self.assertEqual(self.B.limity_modulow(), (64 * MIB, 128 * MIB))
        wpisy = self.B.moduly_wpisow(self.B.SZABLON)
        self.assertEqual([len(w) for w in wpisy], [1, 4])
        for rozmiar, ile, ok in ((64 * MIB, 1, True), (64 * MIB + 1, 1, False), (64 * MIB, 2, True), (43 * MIB, 3, False)):
            for i in range(ile):
                with (self.t / f'm{i}').open('wb') as f:
                    f.truncate(rozmiar)
            cfg = 'menuentry "x" {\n' + ''.join(f'  module2 /m{i} m{i}\n' for i in range(ile)) + '}\n'
            with self.subTest(rozmiar=rozmiar, ile=ile):
                if ok:
                    self.B.sprawdz_limity(self.t, cfg)
                else:
                    self.assertRaises(SystemExit, self.B.sprawdz_limity, self.t, cfg)

    def test_caly_kontener_w_limicie_a_inwentarz_bez_zmian(self):
        for n, r in (('a.wav', 1000), ('b.mp3', 2000), ('c.wav', 3000)):
            (self.src / n).write_bytes(bytes([r % 251]) * r)
        pak = self.t / 'st/boot/muzyka.pak'
        self.pakuj()
        wszystkie = pak.stat().st_size
        self.assertEqual(wszystkie, 48 + 3 * 18 + 6000)
        self.pakuj(wszystkie)                                               # dokładnie na granicy
        self.assertEqual(pak.stat().st_size, wszystkie)
        tekst = self.pakuj(wszystkie - 1)                                   # o bajt za mało: wypada największy
        self.assertIn('c.wav', tekst)
        self.assertEqual(pak.stat().st_size, 48 + 2 * 18 + 3000)
        self.assertRaises(SystemExit, self.pakuj, 500)
        self.assertEqual(self.cfg.read_text().count('module2 /boot/muzyka.pak'), 0)

    def iso(self):
        (self.t / 'iso/BOOT').mkdir(parents=True, exist_ok=True)
        (self.t / 'iso/BOOT/MUZYKA.PAK').write_bytes((self.t / 'st/boot/muzyka.pak').read_bytes())
        p = self.t / 'x.iso'
        p.unlink(missing_ok=True)
        subprocess.run(['xorriso', '-as', 'mkisofs', '-o', p, '-iso-level', '3', '-R', self.t / 'iso'], check=True, capture_output=True)
        return p

    def test_odczyt_z_iso(self):
        (self.src / 'Zażółć (1).WAV').write_bytes(b'RIFF' + os.urandom(5000))
        (self.src / 'b.mp3').write_bytes(os.urandom(3000))
        (self.src / 'opis.txt').write_text('nie muzyka')
        self.pakuj()
        self.assertEqual(W.muzyka_z_iso(self.iso()), {n: W.sha(self.src / n) for n in ('Zażółć (1).WAV', 'b.mp3')})
        (self.src / 'B.MP3').write_bytes(b'x')
        self.pakuj()
        self.assertRaises(RuntimeError, W.muzyka_z_iso, self.iso())
        (self.t / 'iso/BOOT/MUZYKA.PAK').unlink()
        (self.t / 'st/boot/muzyka.pak').write_bytes(b'BZP3' + bytes(60))
        self.assertRaises(RuntimeError, W.muzyka_z_iso, self.iso())

    def test_sync_czyta_muzyke_tylko_na_zadanie(self):
        subprocess.run(['git', 'init', '-q', self.t], check=True)
        (self.t / '.gitignore').write_text('dane/muzyka/\nw/\n')
        (self.t / 'dane/muzyka').mkdir(parents=True)
        utwor = self.t / W.MUZYKA / 'a.wav'
        utwor.write_bytes(b'1')
        kopia = self.t / 'w/budowa' / W.MUZYKA / 'a.wav'
        (self.t / 'w/budowa').mkdir(parents=True)
        with patch.object(W, 'ROOT', self.t), patch.object(W, 'DEV', self.t / 'w'), patch.object(W, 'WORK', self.t / 'w/budowa'):
            self.assertEqual(W.sync(False), {})
            self.assertFalse(kopia.exists())
            self.assertEqual(W.sync(True), {W.MUZYKA + 'a.wav': W.sha(utwor)})
            utwor.write_bytes(b'22')
            W.sync(True)
            self.assertEqual(kopia.read_bytes(), b'22')
            W.sync(False)
            self.assertFalse(kopia.exists())
            self.assertEqual(utwor.read_bytes(), b'22')


class LadunekNatywny(unittest.TestCase):
    """Reguła walidatora ISO dla instalacji natywnej, na małym obrazie w pamięci."""

    def bledy(self, zmien=None, moduly=('brb', 'manifest', 'kernel'), inny=None):
        import hashlib
        import waliduj_iso_brb as V
        h = lambda b: hashlib.sha256(b).hexdigest()  # noqa: E731
        bpr, jadro = b'MZ\0program BPR', b'\x7fELF\0jadro'
        pliki = {'/B.EFI': bpr, '/K.BIN': jadro,
                 '/M.TXT': f'BURSZTYN-ROZRUCH 1\nbpr {len(bpr)} {h(bpr)}\njadro {len(jadro)} {h(jadro)}\n'.encode()}
        pliki.update(inny or {})
        for sciezka in zmien or ():
            pliki[sciezka] = pliki[sciezka][:-2] + b'?' + pliki[sciezka][-1:]
        iso, drzewo = b'', {}
        for sciezka, dane in pliki.items():
            drzewo[sciezka] = {'lba': len(iso) // V.SEKTOR, 'rozmiar': len(dane), 'katalog': False}
            iso += dane.ljust(V.SEKTOR, b'\0')
        nazwy = {'brb': ('/B.EFI', 'installer.brb'), 'manifest': ('/M.TXT', 'installer.manifest'),
                 'kernel': ('/K.BIN', 'installer.kernel'), 'efi': ('/G.EFI', 'installer.efi')}
        wpisy = [{'rodzaj': 'instalator', 'moduly': [nazwy[m] for m in moduly]}]
        wynik = []
        V.sprawdz_ladunek_natywny(iso, drzewo, wpisy, h(bpr), {}, lambda ok, opis: ok or wynik.append(opis))
        return wynik

    def test_poprawny(self):
        self.assertEqual(self.bledy(), [])

    def test_slady_grub(self):
        import waliduj_iso_brb as V
        for sciezka, dane, oczekiwane in (
                ('/G.EFI', b'MZ\0GNU GRUB', True), ('/OPIS.TXT', b'GNU GRUB', True), ('/LICENSES/GRUB.TXT', b'', True),
                ('/BOOT/GRUB/X', b'', True), ('/A.BIN', b'load grubenv', True), ('/A.CFG', b'\0grub_cmd_linux\0', True),
                ('/BOOT/SYSTEM_OPERACYJNY.BIN', b'\0GNU GRUB', True), ('/BOOT/SYSTEM_OPERACYJNY.BIN', b'\0grub_main', True),
                ('/BOOT/SYSTEM_OPERACYJNY.BIN', b'# GRUB Environment Block\n', True),   # jadro bez obslugi grubenv
                ('/BOOT/SYSTEM_OPERACYJNY.BIN', b'\x7fELF BPR (natywny)', False),
                ('/EFI/BOOT/BOOTX64.EFI', b'MZ\0Bursztynowy Program Rozruchowy', False)):
            with self.subTest(sciezka=sciezka, dane=dane):
                self.assertEqual(bool(V.slady_grub(sciezka, dane)), oczekiwane)

    def test_odrzucone(self):
        for opis, kw in (('BPR', {'zmien': ['/B.EFI']}), ('jądro', {'zmien': ['/K.BIN']}), ('manifest', {'zmien': ['/M.TXT']}),
                         ('bez manifestu', {'moduly': ('brb', 'kernel')}), ('mieszany', {'moduly': ('brb', 'manifest', 'kernel', 'efi'), 'inny': {'/G.EFI': b'MZ'}}),
                         ('sam dawny ładunek', {'moduly': ('kernel', 'efi'), 'inny': {'/G.EFI': b'MZ'}})):
            with self.subTest(przypadek=opis):
                self.assertTrue(self.bledy(**kw))


if __name__ == '__main__':
    unittest.main()
