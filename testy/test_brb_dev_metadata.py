#!/usr/bin/env python3
"""Próby offline lokalnej polityki BRB na małych ISO."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'narzedzia'))
sys.path.insert(0, str(ROOT / 'narzedzia/brb'))
import dev_metadata as policy
from test_release_metadata import _bzp3, _jpeg, _png
from generuj_brb_cfg6 import sciezka_iso

SCANNER = ROOT / 'narzedzia/verifyreleasemetadata.py'


class PolitykaLokalna(unittest.TestCase):
    """Ładunkiem instalatora jest BPR z tej budowy, a audyt nie ma żadnych wyjątków."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix='brb-dev-metadane-')
        self.addCleanup(temp.cleanup)
        self.dev = Path(temp.name) / 'workflow'
        self.pack = self.dev / 'budowa/lokalne'
        self.pack.mkdir(parents=True)
        self.iso = self.pack / policy.ISO_NAME
        self.stage = Path(temp.name) / 'staging'
        self.bpr = bytes(range(256)) * 64
        for path, data in ((self.dev / policy.EFI, self.bpr), (self.stage / policy.INSTALLER_BPR, self.bpr),
                           (self.stage / policy.MARKER, policy.MARKER_TEXT.encode())):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        dev_patch = patch.object(policy, 'DEV', self.dev)
        dev_patch.start()
        self.addCleanup(dev_patch.stop)

    def make_iso(self, label=policy.LABEL):
        subprocess.run(['xorriso', '-as', 'mkisofs', '-R', '-iso-level', '3', '-V', label,
                        '-o', str(self.iso), str(self.stage)], check=True, capture_output=True)

    def strict(self, iso=None):
        report = self.dev / 'rygorystyczny.json'
        result = subprocess.run([sys.executable, str(SCANNER), str(iso or self.iso),
                                 '--output', str(report)], check=False, capture_output=True)
        return result.returncode, report

    def decision(self):
        return json.loads((self.pack / 'walidacja-metadanych-dev.json').read_text())

    def reject(self):
        with self.assertRaises(RuntimeError):
            policy.audit_dev(self.iso, os.environ.copy())
        self.assertEqual(self.decision()['status'], 'ODRZUCONE')
        self.assertIs(self.decision()['zatwierdzone_wydanie'], False)

    def findings(self, code=1):
        rc, report = self.strict()
        self.assertEqual(rc, code)
        return json.loads(report.read_text())['findings']

    def test_bez_znalezisk_tylko_lokalnie(self):
        self.make_iso()
        rc, strict_report = self.strict()
        self.assertEqual(rc, 0)
        before = strict_report.read_bytes()
        policy.audit_dev(self.iso, os.environ.copy())
        decision = self.decision()
        self.assertEqual(decision['status'], 'DOPUSZCZONE-LOKALNIE')
        self.assertIs(decision['zatwierdzone_wydanie'], False)
        self.assertEqual(decision['kod_skanera_wydania'], 0)
        self.assertNotIn('moduly_grub', decision)
        self.assertEqual((self.pack / 'release-inventory-dev-r.json').read_bytes(), before)
        self.assertEqual(decision['sha256_raportu_wydania'], policy.digest(before))

    def test_galeria_brb(self):
        (self.stage / 'BOOT/ZDJECIA.PAK').write_bytes(_bzp3([('a.png', _png(idat=b'/home/dev/piksele'))]))
        self.make_iso()
        self.assertEqual([f['path'] for f in self.findings()], ['BOOT/ZDJECIA.PAK'])      # tryb wydania nie zna tej nazwy
        policy.audit_dev(self.iso, os.environ.copy())
        self.assertEqual(self.decision()['status'], 'DOPUSZCZONE-LOKALNIE')
        self.assertEqual(json.loads((self.pack / 'release-inventory-dev-r.json').read_text())['findings'], [])

    def test_bpr_inny_niz_z_budowy(self):
        for dane in (self.bpr[:-1] + b'x', self.bpr + b'\0'):
            (self.stage / policy.INSTALLER_BPR).write_bytes(dane)
            self.make_iso()
            self.assertEqual(self.findings(0), [])
            self.reject()

    def test_brak_bpr(self):
        (self.stage / policy.INSTALLER_BPR).rename(self.stage / 'BOOT/BPRX64.EFI')
        self.make_iso()
        self.reject()

    def test_ladunek_grub_zawsze_odrzucony(self):
        for sciezka, dane in (('BOOT/INSTALLER/BOOTX64.EFI', b'inny program'), ('BOOT/GRUB/GRUB.CFG', b'set timeout=3'),
                              ('BOOT/INNY.BIN', b'\0GNU GRUB  version %s\0')):
            with self.subTest(sciezka=sciezka):
                p = self.stage / sciezka
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_bytes(dane)
                self.make_iso()
                if sciezka != 'BOOT/INSTALLER/BOOTX64.EFI':
                    self.assertIn('grub-artifact', {f['kind'] for f in self.findings()})
                self.reject()
                p.unlink()

    def test_sciezka_zrodlowa_bursztyna(self):
        (self.stage / 'BOOT/SYSTEM_OPERACYJNY.BIN').write_bytes(b'/home/developer/BursztynOS/jadro/rdzen/kernel.cpp\0')
        self.make_iso()
        self.assertIn('BOOT/SYSTEM_OPERACYJNY.BIN', [f['path'] for f in self.findings()])
        self.reject()

    def test_brak_lub_uszkodzony_raport_nie_dziedziczy_zgody(self):
        self.make_iso()
        policy.audit_dev(self.iso, os.environ.copy())
        for malformed in (None, b'{', b'{"findings": []}'):
            with self.subTest(raport=malformed):
                def scanner(cmd, **kwargs):
                    if malformed is not None:
                        Path(cmd[-1]).write_bytes(malformed)
                    return subprocess.CompletedProcess(cmd, 0)
                with patch.object(policy.subprocess, 'run', side_effect=scanner):
                    self.reject()

    def test_niepelny_inwentarz_audytu(self):
        self.make_iso()
        _, report = self.strict()
        original = json.loads(report.read_text())
        original['string_baseline'][0].pop('paths')
        def scanner(cmd, **kwargs):
            Path(cmd[-1]).write_text(json.dumps(original))
            return subprocess.CompletedProcess(cmd, 0)
        with patch.object(policy.subprocess, 'run', side_effect=scanner):
            self.reject()

    def test_nieoczekiwany_kod_skanera(self):
        self.make_iso()
        _, report = self.strict()
        for rc in (1, 2):
            with self.subTest(kod=rc):
                def scanner(cmd, **kwargs):
                    shutil.copyfile(report, cmd[-1])
                    return subprocess.CompletedProcess(cmd, rc)
                with patch.object(policy.subprocess, 'run', side_effect=scanner):
                    self.reject()

    def test_etykieta_i_oznaczenie_deweloperskie_sa_wymagane(self):
        self.make_iso(label='BURSZTYN_BRB')
        self.reject()
        (self.stage / policy.MARKER).write_text('Inne oznaczenie\n')
        self.make_iso()
        self.reject()

    def test_zmiana_nazwy_na_wydanie_nie_daje_zgody(self):
        self.make_iso()
        renamed = self.dev / 'BursztynOS.iso'
        shutil.copyfile(self.iso, renamed)
        with self.assertRaises(RuntimeError):
            policy.audit_dev(renamed, os.environ.copy())
        result = subprocess.run([sys.executable, str(SCANNER), str(renamed), '--brb-dev-iso9660',
                                 '--output', str(self.dev / 'niedozwolony.json')], capture_output=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse((self.dev / 'niedozwolony.json').exists())


class SciezkiGalerii(unittest.TestCase):
    """Regresje rzeczywistego skanera na małych ISO z nazwami Rock Ridge i ISO 9660."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix='brb-galeria-')
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.stage = self.root / 'staging'
        self.stage.mkdir()
        self.iso = self.root / policy.ISO_NAME
        self.pixels = _bzp3([('a.png', _png(idat=b'/home/dev/piksele'))])

    def put(self, path, data):
        dest = self.stage / path
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)

    def build(self):
        subprocess.run(['xorriso', '-as', 'mkisofs', '-R', '-iso-level', '3', '-V', policy.LABEL,
                        '-o', str(self.iso), str(self.stage)], check=True, capture_output=True)

    def scan(self, brb=False):
        report = self.root / 'raport.json'
        report.unlink(missing_ok=True)
        cmd = [sys.executable, str(SCANNER), str(self.iso), '--output', str(report)]
        if brb:
            cmd.append('--brb-dev-iso9660')
        result = subprocess.run(cmd, check=False, capture_output=True)
        return result.returncode, json.loads(report.read_text()) if report.exists() else None

    def kinds(self, report):
        return {f['kind'] for f in report['findings']}

    def test_historyczna_mala_sciezka_zachowuje_semantyke(self):
        self.put('boot/zdjecia.pak', self.pixels)
        self.build()
        rc, report = self.scan()
        self.assertEqual(rc, 0)
        self.assertIn('gallery', report['inventory'][0])
        rc, report = self.scan(brb=True)
        self.assertEqual(rc, 1)
        self.assertEqual(self.kinds(report), {'gallery-path-ambiguous', 'source-path'})

    def test_duza_sciezka_wymaga_jawnego_trybu(self):
        self.put('BOOT/ZDJECIA.PAK', self.pixels)
        self.build()
        rc, report = self.scan()
        self.assertEqual(rc, 1)
        self.assertEqual(self.kinds(report), {'source-path'})
        self.assertNotIn('gallery', report['inventory'][0])
        rc, report = self.scan(brb=True)
        self.assertEqual(rc, 0)
        self.assertIn('gallery', report['inventory'][0])

    def test_mieszana_wielkosc_liter_nie_uzyskuje_wyjatku(self):
        self.put('BoOt/ZdJeCiA.PaK', self.pixels)
        self.build()
        rc, report = self.scan()
        self.assertEqual(rc, 1)
        self.assertEqual(self.kinds(report), {'source-path'})
        rc, report = self.scan(brb=True)
        self.assertEqual(rc, 1)
        self.assertEqual(self.kinds(report), {'gallery-path-ambiguous', 'source-path'})

    def test_duplikat_sciezki_po_ekstrakcji(self):
        self.put('BOOT/ZDJECIA.PAK', self.pixels)
        self.put('boot/zdjecia.pak', self.pixels)
        self.build()
        rc, report = self.scan(brb=True)
        self.assertNotEqual(rc, 0)
        if report is not None:
            self.assertIn('gallery-path-ambiguous', self.kinds(report))
            self.assertIn('source-path', self.kinds(report))
            self.assertTrue(all('gallery' not in e for e in report['inventory']))

    def test_duplikat_w_podstawowej_przestrzeni_iso(self):
        self.put('BOOT/ZDJECIA.PAK', self.pixels)
        self.put('BOOT/ZDJECIB.PAK', b'inny plik')
        self.build()
        data = self.iso.read_bytes()
        self.assertEqual(data.count(b'ZDJECIB.PAK;1'), 1)
        self.iso.write_bytes(data.replace(b'ZDJECIB.PAK;1', b'ZDJECIA.PAK;1'))
        rc, report = self.scan(brb=True)
        self.assertNotEqual(rc, 0)
        self.assertIsNone(report)

    def test_rock_ridge_nie_moze_podmienic_bajtow_galerii(self):
        self.put('BOOT/ZDJECIA.PAK', self.pixels)
        self.put('BOOT/ZDJECIB.PAK', _bzp3([('b.png', _png(idat=b'/home/dev/inne-piksele'))]))
        self.build()
        data = self.iso.read_bytes()
        a, b = b'NM\x10\x01\x00ZDJECIA.PAK', b'NM\x10\x01\x00ZDJECIB.PAK'
        self.assertEqual(data.count(a), 1)
        self.assertEqual(data.count(b), 1)
        token = b'NM\x10\x01\x00ZDJECIX.PAK'
        self.assertNotIn(token, data)
        self.iso.write_bytes(data.replace(a, token).replace(b, a).replace(token, b))
        rc, report = self.scan(brb=True)
        self.assertEqual(rc, 1)
        self.assertIn('gallery-identity-mismatch', self.kinds(report))
        self.assertIn('source-path', self.kinds(report))
        self.assertTrue(all('gallery' not in e for e in report['inventory']))

    def test_nieprawidlowe_kontenery_i_nieoczekiwane_wpisy(self):
        for payload in (self.pixels + b'/home/dev/ogon',
                        _bzp3([('a.png', _png()), ('A.PNG', _png(idat=b'/home/dev/duplikat'))]),
                        _bzp3([('a.exe', b'/home/dev/plik')]),
                        _bzp3([('a.png', b'/home/dev/nie-obraz')]), b'/home/dev/bez-sygnatury'):
            with self.subTest(payload=payload[:4]):
                self.put('BOOT/ZDJECIA.PAK', payload)
                self.build()
                rc, report = self.scan(brb=True)
                self.assertEqual(rc, 1)
                self.assertIn('source-path', self.kinds(report))
                self.assertTrue({'gallery-container-invalid', 'gallery-entry-invalid'} & self.kinds(report))

    def test_nieoczekiwana_galeria_w_obrazie_fat(self):
        image = self.stage / 'efi.img'
        subprocess.run(['mformat', '-C', '-i', str(image), '-f', '1440', '::'], check=True, capture_output=True)
        subprocess.run(['mmd', '-i', str(image), '::/boot'], check=True, capture_output=True)
        source = self.root / 'zdjecia.pak'
        source.write_bytes(self.pixels)
        subprocess.run(['mcopy', '-i', str(image), str(source), '::/boot/zdjecia.pak'], check=True, capture_output=True)
        self.build()
        rc, report = self.scan(brb=True)
        self.assertEqual(rc, 1)
        findings = [f for f in report['findings'] if f['kind'] == 'source-path']
        self.assertTrue(any(f['path'].lower() == 'efi.img!/boot/zdjecia.pak' for f in findings))
        self.assertTrue(all('gallery' not in e for e in report['inventory']))

    def test_metadane_i_inne_pliki_sa_skanowane(self):
        import struct
        import zlib
        body = b'Komentarz\0/home/dev/metadane'
        chunk = struct.pack('>I', len(body)) + b'tEXt' + body + struct.pack('>I', zlib.crc32(b'tEXt' + body))
        self.put('BOOT/ZDJECIA.PAK', _bzp3([('a.png', _png(extra_chunks=chunk)),
                                               ('b.jpg', _jpeg(comment=b'/home/dev/komentarz'))]))
        self.put('BOOT/INNY.PAK', self.pixels)
        self.build()
        rc, report = self.scan(brb=True)
        self.assertEqual(rc, 1)
        findings = [f for f in report['findings'] if f['kind'] == 'source-path']
        self.assertEqual(len(findings), 3)
        self.assertEqual({f['path'] for f in findings}, {'BOOT/ZDJECIA.PAK', 'BOOT/INNY.PAK'})


class TozsamosciBSF(unittest.TestCase):
    """Oba tryby weryfikatora BSF na wszystkich obsługiwanych katalogach i typach zasobów."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix='brb-bsf-')
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        for name in ('verify_bsf_iso.py', 'bsf_release_assets.py', 'brb/generuj_brb_cfg6.py', 'brb/waliduj_iso_brb.py'):
            dest = self.root / 'narzedzia' / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / 'narzedzia' / name, dest)
        self.assets = ['ttf/A-B.ttf', 'ttf/LICENSE.txt', 'ttf/SOURCE.txt', 'otf/B.otf', 'ttc/C.ttc', 'otc/D.otc']
        for name in self.assets:
            path = self.root / 'czcionki' / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(name.encode())
        (self.root / 'czcionki/release-fonts.txt').write_text('\n'.join(self.assets) + '\n')
        (self.root / 'ustawienia.bin').write_bytes(b'Ustawienia')
        self.iso = self.root / 'plik.iso'

    def check_iso(self, brb, mutate=None, missing=None):
        with tempfile.TemporaryDirectory(dir=self.root) as td:
            stage = Path(td)
            pairs = [(self.root / 'czcionki' / name, '/czcionki/' + name) for name in self.assets]
            pairs.append((self.root / 'ustawienia.bin', '/boot/ustawienia.bur'))
            for source, name in pairs:
                if name == missing:
                    continue
                dest = stage / (sciezka_iso(name) if brb else name).lstrip('/')
                dest.parent.mkdir(parents=True, exist_ok=True)
                data = source.read_bytes()
                dest.write_bytes(data + b'zmiana' if name == mutate else data)
            subprocess.run(['xorriso', '-as', 'mkisofs', '-R', '-iso-level', '3', '-o', str(self.iso), str(stage)],
                           check=True, capture_output=True)
            cmd = [sys.executable, str(self.root / 'narzedzia/verify_bsf_iso.py'), str(self.iso)]
            if brb:
                cmd.append('--brb')
            result = subprocess.run(cmd, check=False, capture_output=True)
            return result.returncode

    def test_wszystkie_tozsamosci_i_braki_w_obu_trybach(self):
        for brb in (False, True):
            with self.subTest(brb=brb):
                self.assertEqual(self.check_iso(brb), 0)
                for name in ['/czcionki/' + a for a in self.assets] + ['/boot/ustawienia.bur']:
                    with self.subTest(path=name):
                        self.assertNotEqual(self.check_iso(brb, mutate=name), 0)
                        self.assertNotEqual(self.check_iso(brb, missing=name), 0)

    def test_kolizja_mapowania_brb(self):
        (self.root / 'czcionki/ttf/A_B.ttf').write_bytes((self.root / 'czcionki/ttf/A-B.ttf').read_bytes())
        self.assets.append('ttf/A_B.ttf')
        (self.root / 'czcionki/release-fonts.txt').write_text('\n'.join(self.assets) + '\n')
        self.assertEqual(self.check_iso(False), 0)
        self.assertNotEqual(self.check_iso(True), 0)


if __name__ == '__main__':
    unittest.main()
