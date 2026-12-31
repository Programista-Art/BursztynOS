#!/usr/bin/env python3
"""GRUB nie może wrócić do produkcyjnego ISO ani do zależności jego budowy (make test-bez-grub).

Bez maszyny wirtualnej i bez budowy: grafy poleceń make -n, przegląd skryptów, lista pakietów z README oraz audyt
gotowego ISO razem z osadzonym obrazem FAT. Test nie szuka samego słowa GRUB w całym repozytorium: licencje
i historia zostają (docs/brb/bpr-grub-decommission.md). Źródła systemu i pliki na nośniku nie mogą go zawierać.

  test_brak_grub_produkcja.py [--iso PLIK] [--wymagaj-iso]
"""
import ast
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'narzedzia'), str(ROOT / 'narzedzia/brb')]
import waliduj_iso_brb as V  # noqa: E402

ISO = ROOT / 'BursztynOS-BRB-Live-DEV.iso'
WYMAGAJ_ISO = False
# Program GRUB na hoście: grub-mkrescue, grub2-install, update-grub...
PROGRAM = re.compile(r'(?<![\w/-])(?:/\S*/)?(?:grub2?-(?:mk\w+|file|install|editenv|probe|script-check|bios-setup|reboot|set-default)|update-grub2?)\b')
PAKIET = re.compile(r'\bgrub(?:2|-common|2-common|-pc|-pc-bin|-efi\S*|-tools\S*)\b')
CELE = ('all', 'iso', 'iso-dev', 'uefi', 'iso-brb-live', 'runuefi', 'runuefi-dev', 'runuefi-brb', 'runuefi-argv', 'runuefi-virtio',
        'runuefi-legacy', 'brb-uefi', 'brb-uefi-testowy', 'check-kernel', 'check-tools', 'drzewo-testowe', 'iso-testowe', 'help')
# Skrypty dawnych etapów, które wywołują programy GRUB. Nie należą do budowy ani do obecnych testów; nowy plik tu nie trafia
# bez decyzji właściciela, a plik, który przestał używać GRUB, trzeba stąd usunąć.
HISTORYCZNE = set('''
narzedzia/brb/instalacja_brb6.py
narzedzia/brb/manifest_migracji.py
narzedzia/brb/zbuduj_fixture_grub.sh
narzedzia/bsf2_native_qemu.py
narzedzia/build_settings_stage2b_diagnostic.py
narzedzia/graphics_perf_qemu.py
narzedzia/make_iso_1366.py
narzedzia/mouse_pointer_qemu.py
narzedzia/power_icon_artifacts.py
narzedzia/prepare_bsf_resource_iso.py
narzedzia/profile_bsf_qemu.py
narzedzia/reproduce_installer_virtio.py
obrazy/testy/qemu_jpeg_install.py
testy/test_installed_png_verification.py
testy/test_phase20_acceptance.py
testy/test_pzb_dziedziczenie_qemu.py
testy/test_zakonczenie_qemu.py
'''.split())
WEJSCIA = ('Makefile', 'rununix.sh', 'rununix_virtio_latest.sh', 'runwindows.ps1')


def czytaj(p):
    return (ROOT / p).read_text(encoding='utf-8-sig', errors='replace')


def bez_komentarzy(tekst):
    return '\n'.join(w for w in tekst.splitlines() if not w.lstrip().startswith('#'))


def pliki_programow():
    r = subprocess.run(['git', 'ls-files', '-z', '--cached', '--others', '--exclude-standard', '--', 'narzedzia', 'testy', 'obrazy',
                        'rozruch', 'jadro', 'programy', *WEJSCIA], cwd=ROOT, capture_output=True, check=True)
    return sorted({n for n in r.stdout.decode().split('\0') if n and (ROOT / n).is_file()
                   and (n in WEJSCIA or n.endswith(('.py', '.sh', '.ps1', '.mk')))})


def make_n(*arg):
    env = {k: v for k, v in os.environ.items() if not k.startswith(('MAKE', 'MFLAGS', 'BURSZTYN', 'QEMU'))}
    r = subprocess.run(['make', '-n', *arg], cwd=ROOT, env=env, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def zaleznosci(start):
    """Skrypty osiągalne z podanych: wywołania ścieżek .py/.sh i importy modułów z narzedzia/ i testy/."""
    moduly = {}
    for p in pliki_programow():
        if p.endswith('.py'):
            moduly.setdefault(Path(p).stem, set()).add(p)
    widziane, kolejka = set(), list(start)
    while kolejka:
        p = kolejka.pop()
        if p in widziane or not (ROOT / p).is_file():
            continue
        widziane.add(p)
        tekst = czytaj(p)
        kolejka += re.findall(r'(?:narzedzia|testy)/[\w/.-]+\.(?:py|sh)\b', bez_komentarzy(tekst))
        if p.endswith('.py'):
            for w in ast.walk(ast.parse(tekst)):
                nazwy = [a.name for a in w.names] if isinstance(w, ast.Import) else [w.module or ''] if isinstance(w, ast.ImportFrom) else []
                for n in nazwy:
                    kolejka += moduly.get(n.split('.')[-1], ())
    return widziane


class Budowa(unittest.TestCase):
    def test_polecenia_make(self):
        for cel in CELE:
            with self.subTest(cel=cel):
                kod, tekst = make_n(cel)
                self.assertEqual(kod, 0, tekst[-500:])
                self.assertIsNone(PROGRAM.search(tekst), PROGRAM.search(tekst))

    def test_pelna_przebudowa(self):
        # -B: wszystkie receptury, także te, które teraz są aktualne.
        kod, tekst = make_n('-B', 'all', 'check-kernel', 'ustawienia_blob.o', 'brb-uefi', 'brb-uefi-testowy', 'drzewo-testowe')
        self.assertEqual(kod, 0, tekst[-500:])
        self.assertIsNone(PROGRAM.search(tekst), PROGRAM.search(tekst))
        self.assertIn('sprawdz_multiboot2.py', tekst)

    def test_jeden_potok(self):
        for cel, akcja in (('iso', 'buduj'), ('iso-brb-live', 'buduj'), ('runuefi', 'uruchom'), ('runuefi-brb', 'uruchom')):
            _, tekst = make_n(cel)
            self.assertEqual(tekst.count('dev_workflow.py ' + akcja), 1, cel)
        self.assertEqual(make_n('iso')[1], make_n('iso-brb-live')[1])
        self.assertEqual(make_n('runuefi')[1], make_n('runuefi-brb')[1])

    def test_makefile_bez_programow(self):
        self.assertIsNone(PROGRAM.search(bez_komentarzy(czytaj('Makefile'))))
        self.assertIsNone(re.search(r'(?m)^\s*GRUB_\w+\s*[:?+]?=', czytaj('Makefile')))

    def test_skrypty(self):
        uzywa = {p for p in pliki_programow() if PROGRAM.search(bez_komentarzy(czytaj(p)))} - {'testy/' + Path(__file__).name}
        self.assertEqual(sorted(uzywa - HISTORYCZNE), [], 'nowe użycie programów GRUB')
        self.assertEqual(sorted(HISTORYCZNE - uzywa), [], 'pliki do usunięcia z listy historycznej')

    def test_potok_nie_siega_do_historycznych(self):
        potok = zaleznosci(['narzedzia/brb/dev_workflow.py', 'rununix_virtio_latest.sh', 'runwindows.ps1', 'rununix.sh'])
        for p in ('narzedzia/brb/zbuduj_iso_brb6.py', 'narzedzia/brb/waliduj_iso_brb.py', 'narzedzia/brb/dev_metadata.py'):
            self.assertIn(p, potok)
        self.assertEqual(sorted(potok & HISTORYCZNE), [])

    def test_pakiety_w_instrukcjach(self):
        for p in ('README.md', 'docs/12_lokalna_weryfikacja.md', 'docs/brb/bpr-cross-platform-launchers.md'):
            with self.subTest(plik=p):
                self.assertIsNone(PAKIET.search(czytaj(p)), PAKIET.search(czytaj(p)))
                self.assertIsNone(PROGRAM.search(czytaj(p)), PROGRAM.search(czytaj(p)))

    def sprawdz_usb(self, iso):
        w = next(w for w in V.el_torito(iso, V.deskryptory(iso))['wpisy'] if w['rozruchowy'])
        self.assertEqual(V.wady_mbr(iso, w['lba'] * V.SEKTOR, len(pliki_iso(iso, True))), [])

    def test_zrodla_systemu(self):
        """Jądro, sterowniki, programy i BPR: żadnej obsługi GRUB ani grubenv (także pod makrem testowym)."""
        r = subprocess.run(['git', 'ls-files', '-z', '--cached', '--others', '--exclude-standard', '--', 'jadro', 'sterowniki', 'programy',
                            'rozruch', 'biblioteki'], cwd=ROOT, capture_output=True, check=True)
        zle = []
        for n in r.stdout.decode().split('\0'):
            if n.endswith(('.cpp', '.c', '.h', '.hpp', '.S', '.asm', '.ld', '.pas')) and (ROOT / n).is_file():
                zle += [f'{n}: {x[0]}' for x in re.finditer(r'(?i)grub_?env|\bgrub2?\b|UKLAD_GRUB', czytaj(n)) if 'bpr-grub-' not in czytaj(n)[x.start() - 4:x.end() + 16]]
        self.assertEqual(zle, [])

    def test_pakowanie_przy_programach_grub_konczacych_sie_bledem(self):
        """Budowa małego ISO BPR z podstawionymi programami GRUB: żaden nie może zostać wywołany."""
        import iso_testowe
        program = next((p for p in (ROOT / '.brb-build/uefi/brb-x64.efi', iso_testowe.BPR) if p.is_file()), None)
        if program is None:
            self.skipTest('brak programu BPR (make brb-uefi)')
        with tempfile.TemporaryDirectory(prefix='bez-grub-') as t:
            t = Path(t)
            (t / 'bin').mkdir()
            for n in ('grub-mkrescue', 'grub-mkstandalone', 'grub-mkimage', 'grub-file', 'grub-install', 'grub-editenv'):
                (t / 'bin' / n).write_text(f'#!/bin/sh\necho {n} >> "{t}/uzyte"\nexit 97\n')
                (t / 'bin' / n).chmod(0o755)
            (t / 'jadro').write_bytes(b'\x7fELF' + bytes(4096))
            stare = os.environ['PATH']
            os.environ['PATH'] = f'{t}/bin:{stare}'
            try:
                iso_testowe.zbuduj(t / 'proba.iso', t / 'jadro', [(t / 'jadro', 'tapety.pak')], program=program)
            finally:
                os.environ['PATH'] = stare
            self.assertFalse((t / 'uzyte').exists())
            iso = (t / 'proba.iso').read_bytes()
            self.assertEqual(slady(iso), [])
            self.sprawdz_usb(iso)


def pliki_iso(iso, tylko_efi=False):
    """Wszystkie pliki podstawowego drzewa ISO 9660 i osadzonego efi.img (albo sama treść efi.img)."""
    pvd = next(d for t, _, d in V.deskryptory(iso) if t == 1)
    drzewo = V.drzewo_iso(iso, V.u32(pvd, 158), V.u32(pvd, 166))
    wynik = {}
    for sc, w in drzewo:
        if not w['katalog']:
            wynik[sc] = iso[w['lba'] * V.SEKTOR:][:w['rozmiar']]
    img = next(d for s, d in wynik.items() if s.upper().split(';')[0] == '/EFI.IMG')
    if tylko_efi:
        return img
    for sc, d in V.fat_pliki(img)[1]:
        if d is not None:
            wynik['EFI.IMG:' + sc] = d
    return wynik


def slady(iso):
    return [(s, x) for s, d in pliki_iso(iso).items() if (x := V.slady_grub(s, d))]


class ObrazISO(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not ISO.is_file():
            if WYMAGAJ_ISO:
                raise AssertionError(f'brak {ISO}')
            raise unittest.SkipTest(f'brak {ISO.name} (make iso)')
        cls.iso = ISO.read_bytes()
        cls.pliki = pliki_iso(cls.iso)

    def test_bez_sladow_grub(self):
        self.assertEqual(slady(self.iso), [])

    def test_bez_rozruchu_bios(self):
        self.assertFalse(any(self.iso[:440]), 'sektor 0 zawiera kod startowy')
        et = V.el_torito(self.iso, V.deskryptory(self.iso))
        self.assertEqual([(w['platforma'], w['emulacja']) for w in et['wpisy']], [(0xEF, 0)])   # tylko UEFI

    def test_struktura_usb(self):
        """MBR z jedną partycją 0xEF równą obrazowi El Torito; każda zmiana sektora 0 jest wykryta."""
        w = next(w for w in V.el_torito(self.iso, V.deskryptory(self.iso))['wpisy'] if w['rozruchowy'])
        p, n = w['lba'] * V.SEKTOR, len(pliki_iso(self.iso, True))
        self.assertEqual(V.wady_mbr(self.iso, p, n), [])
        # Zapis bajt w bajt na większy nośnik: partycja nadal zawiera ten sam FAT z BPR.
        lba, ile = V.u32(self.iso, 454), V.u32(self.iso, 458)
        self.assertEqual(self.iso[lba * 512:(lba + ile) * 512], self.iso[p:p + n])
        for o in (0, 439, 440, 445, 446, 450, 454, 457, 458, 462, 509, 510, 512, 16 * V.SEKTOR - 1):
            m = bytearray(self.iso[:16 * V.SEKTOR])
            if 440 <= o < 444:
                m[440:444] = bytes(4)
            else:
                m[o] ^= 0x5A
            self.assertNotEqual(V.wady_mbr(bytes(m), p, n), [], o)

    def test_wymagana_zawartosc(self):
        for p in ('EFI.IMG:/EFI/BOOT/BOOTX64.EFI', 'EFI.IMG:/EFI/BURSZTYN/BRB.CFG', '/BOOT/SYSTEM_OPERACYJNY.BIN', '/BOOT/TAPETY.PAK',
                  '/BOOT/INSTALLER/BPRX64.EFI'):
            self.assertIn(p, self.pliki)
        self.assertEqual(self.pliki['EFI.IMG:/EFI/BOOT/BOOTX64.EFI'], self.pliki['/BOOT/INSTALLER/BPRX64.EFI'])
        cfg = self.pliki['EFI.IMG:/EFI/BURSZTYN/BRB.CFG']
        self.assertLessEqual(len(cfg), 16384)
        self.assertNotIn(b'installer.efi', cfg)

    def test_wykrywa_powrot_grub(self):
        """Kontrola samego audytu: wstrzyknięty w pamięci program GRUB jest wykryty w ISO i w efi.img."""
        for sc in ('/BOOT/TAPETY.PAK', '/BOOT/SYSTEM_OPERACYJNY.BIN', 'EFI.IMG:/EFI/BOOT/BOOTX64.EFI'):
            d = self.pliki[sc]
            self.assertTrue(V.slady_grub(sc, d + b'grubenv'))
            self.assertTrue(V.slady_grub(sc, d[:4096] + b'\0GNU GRUB  version %s\0' + d[4120:]))


if __name__ == '__main__':
    a = sys.argv[1:]
    if '--wymagaj-iso' in a:
        a.remove('--wymagaj-iso')
        WYMAGAJ_ISO = True
    if '--iso' in a:
        i = a.index('--iso')
        ISO = Path(a[i + 1]).absolute()
        del a[i:i + 2]
    unittest.main(argv=[sys.argv[0], *a])
