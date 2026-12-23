#!/usr/bin/env python3
"""Próby offline ścieżki roboczej BRB: budowa, publikacja ISO, RAM, strażnik i ocena startu. QEMU nie jest uruchamiane."""
import argparse
import contextlib
import io
import json
from pathlib import Path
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
        self.iso = self.root / W.ISO.name
        for n, v in dict(DEV=dev, WORK=work, PACK=pack, ISO=self.iso, KERNEL=work / 'system_operacyjny.bin',
                         EFI=work / '.brb-build/uefi/brb-x64.efi', PUBLIC=pack / 'system_operacyjny.bin',
                         MANIFEST=pack / 'iso-brb6-manifest.json', run=self.run_atrapa, loads=lambda b: b,
                         sync=lambda: dict(self.sources), compiler=lambda n: sys.executable,
                         audit_dev=lambda i, e: self.krok('audyt')).items():
            p = patch.object(W, n, v)
            p.start()
            self.addCleanup(p.stop)
        p = patch.object(W.zasoby, 'meminfo', lambda: {'MemAvailable': self.wolne * MIB})
        p.start()
        self.addCleanup(p.stop)
        p = patch.object(W.blokada_qemu, 'WylacznoscQemu', lambda s: contextlib.nullcontext())
        p.start()
        self.addCleanup(p.stop)

    def krok(self, nazwa):
        self.wywolania.append(nazwa)
        if self.psuj == nazwa:
            raise subprocess.CalledProcessError(1, nazwa)

    def run_atrapa(self, cmd, cwd=None, env=None):
        c = [str(x) for x in cmd]
        if c[0] == 'make':
            self.krok('make')
            self.make = c
            tresc = json.dumps(self.sources).encode()
            for f in (W.KERNEL, W.EFI, W.WORK / 'tapety.pak', W.WORK / 'ustawienia.bin',
                      W.WORK / '.installer-build/BOOTX64.EFI'):
                f.parent.mkdir(parents=True, exist_ok=True)
                f.write_bytes(f.name.encode() + tresc)
        elif 'package_release_kernel.py' in c[1]:
            W.PUBLIC.write_bytes(W.KERNEL.read_bytes())
        elif 'zbuduj_iso_brb6.py' in c[1]:
            self.krok('pakowanie')
            iso = Path(c[c.index('--iso') + 1])
            self.assertNotEqual(iso, self.iso)          # kandydat nigdy nie powstaje w miejscu publikacji
            iso.write_bytes(b'ISO' + W.KERNEL.read_bytes())
            h = W.sha
            W.MANIFEST.write_text(json.dumps({
                'iso': str(iso), 'sha256_iso': h(iso),
                'pliki_iso_modulow': {'/BOOT/SYSTEM_OPERACYJNY.BIN': {'sha256': h(W.PUBLIC)},
                                      '/BOOT/TAPETY.PAK': {'sha256': h(W.WORK / 'tapety.pak')},
                                      '/BOOT/INSTALLER/BOOTX64.EFI': {
                                          'sha256': h(W.WORK / '.installer-build/BOOTX64.EFI')}},
                'efi_img': {'pliki': {'/EFI/BOOT/BOOTX64.EFI': {'sha256': h(W.EFI)}}}}))
        elif 'waliduj_iso_brb.py' in c[1]:
            self.krok('walidacja')
        elif 'verify_bsf_iso.py' in c[1]:
            self.krok('bsf')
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
        self.assertEqual(self.wywolania, ['make', 'pakowanie', 'walidacja', 'bsf', 'audyt'])
        self.assertIn(f'SHA-256: {W.sha(self.iso)}', tekst)
        self.assertEqual(json.loads(W.MANIFEST.read_text())['sha256_iso'], W.sha(self.iso))
        self.assertEqual(sorted(p.name for p in self.root.iterdir()),
                         ['.brb-build', 'BursztynOS-BRB-Live-DEV.iso', 'CODE.fd', 'VARS.fd'])

    def test_przyrostowo_bez_zmian_tylko_walidacja(self):
        self.main('buduj')
        przed = self.iso.stat()
        self.assertEqual(self.main('buduj')[0], 0)
        self.assertEqual(self.wywolania, ['walidacja', 'bsf', 'audyt'])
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
        self.assertEqual(self.wywolania, ['pakowanie', 'walidacja', 'bsf', 'audyt'])
        self.assertTrue(self.iso.is_file())

    def test_porazka_nie_publikuje_i_nie_uruchamia_starego_iso(self):
        self.main('buduj')
        stare = self.iso.read_bytes()
        for i, etap in enumerate(('make', 'pakowanie', 'walidacja', 'bsf', 'audyt')):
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
    def argumenty(self, ram='2048'):
        return argparse.Namespace(qemu='/nie/ma/qemu', code=str(self.root / 'CODE.fd'),
                                  vars=str(self.root / 'VARS.fd'), ram=ram, sha_iso=None)

    def test_polecenie_dla_kazdego_ram(self):
        for ram in ('1024', '2048', '4096'):
            a = W.qemu_args(self.argumenty(ram), 'VARS')
            self.assertEqual(a[a.index('-m') + 1], ram)
            self.assertEqual(a.count('-m'), 1)
            self.assertEqual(a[a.index('-cpu') + 1], 'max')         # RDRAND; bez niego jądro zatrzymuje start
            self.assertEqual(a[a.index('-machine') + 1], 'pc,hpet=on')
            self.assertEqual([a[i + 1] for i, x in enumerate(a) if x == '-accel'], ['kvm'])
            self.assertIn(f'media=cdrom,format=raw,readonly=on,file={self.iso}', a)
            self.assertEqual(a[a.index('-nic') + 1], 'none')
        with contextlib.redirect_stdout(io.StringIO()) as out, \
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
            self.assertEqual('UWAGA' in tekst, ram != '2048')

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


if __name__ == '__main__':
    unittest.main()
