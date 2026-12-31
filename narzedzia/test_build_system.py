#!/usr/bin/env python3
"""Tests for GCC 13 default toolchain checks and separated dev/prod ISO audit flow."""
import hashlib
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
CHECK_TOOLCHAIN = ROOT / 'narzedzia' / 'check_toolchain.py'
DEV_AUDIT = ROOT / 'narzedzia' / 'verify_dev_iso_audit.py'
REAL_AUDIT = ROOT / 'narzedzia' / 'verifyreleasemetadata.py'


class ToolchainTests(unittest.TestCase):
    def test_makefile_defaults_to_gcc13_even_with_env_cc(self):
        env = dict(os.environ)
        env['CC'] = 'gcc'
        env['CXX'] = 'g++'
        proc = subprocess.run(
            ['make', '-s', 'check-toolchain'],
            cwd=ROOT,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn('CC=x86_64-linux-gnu-gcc-13', proc.stdout)
        self.assertIn('CXX=x86_64-linux-gnu-g++-13', proc.stdout)
        self.assertIn('HOST_CC=gcc-13', proc.stdout)
        self.assertIn('HOST_CXX=g++-13', proc.stdout)
        self.assertIn('13.4.0', proc.stdout)

    def test_explicit_gcc13_override_succeeds(self):
        gcc13 = shutil.which('x86_64-linux-gnu-gcc-13')
        gxx13 = shutil.which('x86_64-linux-gnu-g++-13')
        self.assertTrue(gcc13 and gxx13)
        proc = subprocess.run(
            ['make', '-s', 'check-toolchain', f'CC={gcc13}', f'CXX={gxx13}'],
            cwd=ROOT,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn(f'CC={gcc13}', proc.stdout)

    def test_unsupported_gcc15_is_rejected_without_fallback(self):
        if not shutil.which('x86_64-linux-gnu-gcc-15'):
            self.skipTest('x86_64-linux-gnu-gcc-15 not installed')
        proc = subprocess.run(
            [
                'make',
                '-s',
                'check-toolchain',
                'CC=x86_64-linux-gnu-gcc-15',
                'CXX=x86_64-linux-gnu-g++-15',
            ],
            cwd=ROOT,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn('Niewspierana wersja kompilatora', proc.stderr)
        self.assertIn('15.', proc.stderr)

    def test_missing_compiler_is_rejected_without_fallback(self):
        proc = subprocess.run(
            [
                sys.executable,
                str(CHECK_TOOLCHAIN),
                '--cc',
                'nonexistent-compiler-99',
                '--cxx',
                'x86_64-linux-gnu-g++-13',
                '--expected-major',
                '13',
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn('Nie znaleziono kompilatora', proc.stderr)

    def test_detects_stale_gcc15_object_and_updates_stamp(self):
        gcc15 = shutil.which('x86_64-linux-gnu-gcc-15')
        if not gcc15:
            self.skipTest('x86_64-linux-gnu-gcc-15 not installed')
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            stamp = root / '.build-config' / 'toolchain'
            # First run establishes stamp.
            p1 = subprocess.run(
                [
                    sys.executable,
                    str(CHECK_TOOLCHAIN),
                    '--cc', 'x86_64-linux-gnu-gcc-13',
                    '--cxx', 'x86_64-linux-gnu-g++-13',
                    '--expected-major', '13',
                    '--stamp', str(stamp),
                    '--check-objects',
                    '--root', str(root),
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(p1.returncode, 0, p1.stderr)
            self.assertTrue(stamp.is_file())
            old_mtime = stamp.stat().st_mtime_ns

            # Compile a sample object with GCC 15.
            obj = root / 'stale_sample.o'
            subprocess.run(
                [gcc15, '-x', 'c', '-c', '-o', str(obj), '-'],
                input=b'int f(void) { return 42; }\n',
                check=True,
            )
            # Re-run check_toolchain: must detect GCC 15 object and bump stamp.
            p2 = subprocess.run(
                [
                    sys.executable,
                    str(CHECK_TOOLCHAIN),
                    '--cc', 'x86_64-linux-gnu-gcc-13',
                    '--cxx', 'x86_64-linux-gnu-g++-13',
                    '--expected-major', '13',
                    '--stamp', str(stamp),
                    '--check-objects',
                    '--root', str(root),
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(p2.returncode, 0, p2.stderr)
            self.assertIn('stale_sample.o(GCC 15)', p2.stderr)
            self.assertGreaterEqual(stamp.stat().st_mtime_ns, old_mtime)


class DevIsoAuditWrapperTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.dir = pathlib.Path(self.tmp.name)
        self.iso = self.dir / 'sample-dev.bin'
        self.iso.write_bytes(b'hello /home/dev/fake/path.c world\n')
        self.sha = hashlib.sha256(self.iso.read_bytes()).hexdigest()
        self.report = self.dir / 'dev-report.json'

    def _write_fake_audit(self, code: str) -> pathlib.Path:
        script = self.dir / 'fake_audit.py'
        script.write_text(code, encoding='utf-8')
        return script

    def test_completed_audit_with_findings_retains_dev_iso_and_warns_in_polish(self):
        proc = subprocess.run(
            [
                sys.executable,
                str(DEV_AUDIT),
                '--iso', str(self.iso),
                '--report', str(self.report),
                '--audit-script', str(REAL_AUDIT),
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertTrue(self.report.is_file())
        data = json.loads(self.report.read_text(encoding='utf-8'))
        self.assertEqual(data['artifact_sha256'], self.sha)
        self.assertEqual(len(data['findings']), 1)
        self.assertEqual(data['findings'][0]['kind'], 'source-path')
        self.assertIn('OSTRZEZENIE - OBRAZ DEWELOPERSKI', proc.stdout)
        self.assertIn('NIE WOLNO publicznie rozpowszechniac', proc.stdout)

    def test_missing_audit_script_is_fatal(self):
        proc = subprocess.run(
            [
                sys.executable,
                str(DEV_AUDIT),
                '--iso', str(self.iso),
                '--report', str(self.report),
                '--audit-script', str(self.dir / 'missing.py'),
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn('Brak narzedzia audytu', proc.stderr)

    def test_corrupted_iso_is_fatal(self):
        bad_iso = self.dir / 'corrupt.iso'
        bad_iso.write_bytes(b'not a real iso9660 image')
        proc = subprocess.run(
            [
                sys.executable,
                str(DEV_AUDIT),
                '--iso', str(bad_iso),
                '--report', str(self.report),
                '--audit-script', str(REAL_AUDIT),
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertNotEqual(proc.returncode, 0)

    def test_audit_crash_cannot_reuse_stale_report(self):
        self.report.write_text(
            json.dumps({
                'inventory': [{'path': 'x', 'sha256': '0' * 64}],
                'findings': [{'path': 'x', 'kind': 'source-path'}],
                'string_baseline': [{'path': 'x'}],
                'artifact_sha256': self.sha,
            }),
            encoding='utf-8',
        )
        crasher = self._write_fake_audit('import sys; raise RuntimeError("boom")\n')
        proc = subprocess.run(
            [
                sys.executable,
                str(DEV_AUDIT),
                '--iso', str(self.iso),
                '--report', str(self.report),
                '--audit-script', str(crasher),
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertNotEqual(proc.returncode, 0)
        self.assertFalse(self.report.exists())

    def test_malformed_json_report_is_fatal(self):
        bad = self._write_fake_audit(
            'import pathlib, sys\n'
            'out = pathlib.Path(sys.argv[sys.argv.index("--output")+1])\n'
            'out.write_text("{broken json")\n'
            'raise SystemExit(1)\n'
        )
        proc = subprocess.run(
            [
                sys.executable,
                str(DEV_AUDIT),
                '--iso', str(self.iso),
                '--report', str(self.report),
                '--audit-script', str(bad),
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn('Uszkodzony raport JSON', proc.stderr)

    def test_mismatched_sha256_report_is_fatal(self):
        wrong = self._write_fake_audit(
            'import json, pathlib, sys\n'
            'out = pathlib.Path(sys.argv[sys.argv.index("--output")+1])\n'
            'out.write_text(json.dumps({"inventory":[{"path":"a","sha256":"0"*64}],'
            '"findings":[{"path":"a","kind":"source-path"}],'
            '"string_baseline":[{"path":"a"}],"artifact_sha256":"f"*64}))\n'
            'raise SystemExit(1)\n'
        )
        proc = subprocess.run(
            [
                sys.executable,
                str(DEV_AUDIT),
                '--iso', str(self.iso),
                '--report', str(self.report),
                '--audit-script', str(wrong),
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn('Niezgodna suma SHA-256', proc.stderr)

    def test_efi_extraction_failure_remains_fatal(self):
        efi_fail = self._write_fake_audit(
            'import hashlib, json, pathlib, sys\n'
            'iso = pathlib.Path(sys.argv[1])\n'
            'out = pathlib.Path(sys.argv[sys.argv.index("--output")+1])\n'
            'sha = hashlib.sha256(iso.read_bytes()).hexdigest()\n'
            'out.write_text(json.dumps({"inventory":[{"path":"a","sha256":"0"*64}],'
            '"findings":[{"path":"boot/grub/efi.img!/","kind":"efi-extraction-failed"}],'
            '"string_baseline":[{"path":"a"}],"artifact_sha256":sha}))\n'
            'raise SystemExit(1)\n'
        )
        proc = subprocess.run(
            [
                sys.executable,
                str(DEV_AUDIT),
                '--iso', str(self.iso),
                '--report', str(self.report),
                '--audit-script', str(efi_fail),
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn('efi-extraction-failed', proc.stderr)


class MakefileSeparationTests(unittest.TestCase):
    def test_every_iso_target_uses_the_single_bpr_pipeline(self):
        for target, akcja in (('iso', 'buduj'), ('iso-dev', 'buduj'), ('uefi', 'buduj'), ('iso-brb-live', 'buduj'),
                              ('runuefi', 'uruchom'), ('runuefi-dev', 'uruchom'), ('runuefi-brb', 'uruchom')):
            out = subprocess.check_output(['make', '-n', target], cwd=ROOT, text=True)
            # Jeden potok: kazda nazwa celu to jedno wywolanie dev_workflow.py.
            self.assertEqual(out.count('narzedzia/brb/dev_workflow.py ' + akcja), 1, out)
            self.assertNotIn('BursztynOS.iso', out, f'{target} unexpectedly referenced BursztynOS.iso')


if __name__ == '__main__':
    unittest.main()
