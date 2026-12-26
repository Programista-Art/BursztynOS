#!/usr/bin/env python3
"""Ścisła polityka metadanych wyłącznie dla lokalnego ISO Live BRB."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from waliduj_iso_brb import Blad, deskryptory

ROOT = Path(__file__).resolve().parents[2]
DEV = ROOT / '.brb-build/local-brb-dev/workflow'
EFI = 'budowa/.brb-build/uefi/brb-x64.efi'
ISO_NAME = 'BursztynOS-BRB-Live-DEV.iso'
PUBLIKACJA = ROOT / ISO_NAME
LABEL = 'BURSZTYN_BRB_DEV'
MARKER = 'TYLKO-ROZWOJ.txt'
MARKER_TEXT = 'Lokalny obraz deweloperski BRB. Wydanie publiczne: niezatwierdzone.\n'
# Instalacja natywna: ladunkiem jest BPR z tej samej budowy, zadnych wyjatkow metadanych. Ladunek GRUB (starsze ISO):
# dwa udokumentowane znaleziska ponizej.
INSTALLER_BPR = 'BOOT/INSTALLER/BPRX64.EFI'
INSTALLER = 'BOOT/INSTALLER/BOOTX64.EFI'
INSTALLER_SHA256 = '3adf8203fb81d1fe9b793a0738db896d85197ead1076d4990e8755f38a3c1b19'
PACKAGE = 'grub-efi-amd64-bin'
PACKAGE_VERSION = '2.14-2ubuntu1'
PACKAGE_SOURCE = 'grub2-unsigned'
MODULE_DIR = Path('/usr/lib/grub/x86_64-efi')
# Pełne tożsamości sprawdzone na plikach z pakietu i wewnątrz ładunku EFI.
# Aktualizacja pakietu lub ładunku wymaga ponownego udokumentowania wyjątków.
MODULES = (
    dict(nazwa='gcry_hwfeatures.mod',
         sha256='11a91f8a15e54b65257dc872acbc944f71f9e6295cbb5e9b3b190256c4474299',
         offset_efi=1838552, offset_modulu=600, dlugosc_wzorca=17,
         sha256_wzorca='6be2ff4c458a3a3b660deb601c06b4171d64525c22fd9b3e50006acda5e6d4e9'),
    dict(nazwa='pubkey.mod',
         sha256='3d2ef613b6efc2216ebebf3e02a64da75e989ecf61d14eae2d5a2f1868f79362',
         offset_efi=3455448, offset_modulu=33045, dlugosc_wzorca=11,
         sha256_wzorca='d3dbb089a254c28e9f9395fada290b381971998b2b31733f6220b1bbe1d108e8'),
)
EXPECTED = [dict(path=INSTALLER, kind='source-path',
                 offset=m['offset_efi'] + m['offset_modulu'], fingerprint=m['sha256_wzorca'][:16])
            for m in MODULES]


def digest(data):
    return hashlib.sha256(data).hexdigest()


def file_digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def local_paths(iso):
    pack = DEV / 'budowa/lokalne'
    # Dopuszczamy jedynie rzeczywisty plik kandydata lub opublikowane lokalne ISO.
    if iso.absolute() not in (pack / ISO_NAME, PUBLIKACJA) or iso.resolve() != iso.absolute():
        raise RuntimeError('Polityka deweloperska jest ograniczona do lokalnego ISO BRB')
    if not iso.is_file() or pack.resolve() != pack:
        raise RuntimeError('Brak lokalnego ISO lub niepoprawny katalog dowodów')
    return pack


def verify_report(report_path, rc, iso_sha):
    """Weryfikacja świeżego, rygorystycznego raportu, bez modyfikacji jego treści."""
    report = json.loads(report_path.read_text())
    natywny = isinstance(report, dict) and any(isinstance(e, dict) and e.get('path') == INSTALLER_BPR
                                               for e in report.get('inventory') or [])
    expected = [] if natywny else EXPECTED
    if (rc != (0 if natywny else 1) or not isinstance(report, dict) or report.get('artifact_sha256') != iso_sha
            or not all(isinstance(report.get(k), list) for k in ('inventory', 'findings', 'string_baseline'))):
        raise RuntimeError('Niepoprawny raport lub kod rygorystycznego audytu wydania')
    findings = report['findings']
    if len(findings) != len(expected) or any(findings.count(f) != 1 for f in expected):
        raise RuntimeError('Zestaw znalezisk wykracza poza dwa zweryfikowane wyjątki GRUB' if expected else
                           'Audyt metadanych zgłosił znaleziska w ISO z instalacją natywną')
    entries = report['inventory']
    if not entries or any(not isinstance(e, dict) or not isinstance(e.get('path'), str)
                          or not e['path'] or type(e.get('size')) is not int or e['size'] < 0
                          or not isinstance(e.get('sha256'), str) or len(e['sha256']) != 64
                          or any(c not in '0123456789abcdef' for c in e['sha256'])
                          or not isinstance(e.get('type'), str) or not isinstance(e.get('magic'), str)
                          or type(e.get('executable')) is not bool or 'compression' not in e
                          or e['compression'] is not None and not isinstance(e['compression'], str)
                          for e in entries):
        raise RuntimeError('Niepoprawny inwentarz rygorystycznego audytu')
    paths = {e['path'] for e in entries}
    baseline = report['string_baseline']
    counters = ('strings', 'source_extensions', 'paths', 'likely_identifiers', 'debug_test_assert', 'private_repo')
    if (len(paths) != len(entries) or any(not isinstance(e, dict) or not isinstance(e.get('path'), str)
                                         or any(type(e.get(k)) is not int or e[k] < 0 for k in counters)
                                         or any(k not in e or (e[k] is not None and not isinstance(e[k], dict))
                                                for k in ('elf', 'pe')) for e in baseline)
            or {e['path'] for e in baseline} != paths or len(baseline) != len(entries)
            or sum(e['paths'] for e in baseline) != len(expected)
            or MARKER not in paths):
        raise RuntimeError('Niepełny lub niejednoznaczny inwentarz rygorystycznego audytu')
    installer = [e for e in entries if e['path'] in (INSTALLER, INSTALLER_BPR)]
    if len(installer) != 1 or installer[0]['sha256'] != (file_digest(DEV / EFI) if natywny else INSTALLER_SHA256):
        raise RuntimeError('Niezgodna tożsamość ładunku instalatora w raporcie')
    return installer[0]


def verify_provenance(data):
    if digest(data) != INSTALLER_SHA256:
        raise RuntimeError('Zmieniona tożsamość ładunku instalatora GRUB')
    pkg = subprocess.check_output(['dpkg-query', '-W',
        '-f=${Status}\t${Version}\t${source:Package}\t${source:Version}\t${Architecture}',
        PACKAGE], text=True).strip()
    if pkg != f'install ok installed\t{PACKAGE_VERSION}\t{PACKAGE_SOURCE}\t{PACKAGE_VERSION}\tamd64':
        raise RuntimeError('Niezweryfikowana wersja lub pochodzenie pakietu GRUB')
    verified = []
    for module in MODULES:
        path = MODULE_DIR / module['nazwa']
        owner = subprocess.check_output(['dpkg-query', '-S', str(path)], text=True).strip()
        raw = path.read_bytes()
        start = module['offset_efi']
        offset = module['offset_modulu']
        pattern = raw[offset:offset + module['dlugosc_wzorca']]
        if (owner != f'{PACKAGE}: {path}' or digest(raw) != module['sha256']
                or data[start:start + len(raw)] != raw
                or digest(pattern) != module['sha256_wzorca']):
            raise RuntimeError(f'Niezweryfikowane pochodzenie modułu GRUB: {path.name}')
        verified.append(dict(module, sciezka=str(path), pakiet=PACKAGE, wersja=PACKAGE_VERSION,
                             pakiet_zrodlowy=PACKAGE_SOURCE, rozmiar=len(raw)))
    return verified


def audit_dev(iso, env):
    pack = local_paths(iso)
    raw_report = pack / 'release-inventory-dev-r.json'
    decision_path = pack / 'walidacja-metadanych-dev.json'
    scanner = ROOT / 'narzedzia/verifyreleasemetadata.py'
    iso_sha = file_digest(iso)
    decision = {'polityka': 'BRB-DEV-METADANE-R1', 'status': 'ODRZUCONE',
                'zatwierdzone_wydanie': False, 'sha256_iso': iso_sha,
                'sha256_skanera': file_digest(scanner), 'kod_skanera_wydania': None}
    try:
        with tempfile.TemporaryDirectory(prefix='audyt-dev-', dir=pack) as td:
            tmp = Path(td)
            fresh = tmp / 'raport.json'
            result = subprocess.run([sys.executable, str(scanner), str(iso), '--brb-dev-iso9660', '--output', str(fresh)],
                                    cwd=ROOT, env=env, check=False)
            decision['kod_skanera_wydania'] = result.returncode
            if not fresh.is_file():
                raise RuntimeError('Rygorystyczny audyt wydania nie wytworzył raportu')
            # Zachowujemy oryginalne bajty raportu i rzeczywisty kod wyjścia skanera.
            fresh.replace(raw_report)
            decision['sha256_raportu_wydania'] = file_digest(raw_report)
            entry = verify_report(raw_report, result.returncode, iso_sha)
            pvds = [d for t, _, d in deskryptory(iso.read_bytes()) if t == 1]
            if len(pvds) != 1 or pvds[0][40:72].decode('ascii').rstrip() != LABEL:
                raise RuntimeError('Brak etykiety lokalnego obrazu deweloperskiego')
            extracted = tmp / 'instalator.efi'
            marker = tmp / MARKER
            for name, dest in ((entry['path'], extracted), (MARKER, marker)):
                subprocess.run(['xorriso', '-osirrox', 'on', '-indev', str(iso), '-extract',
                                '/' + name, str(dest)], check=True, capture_output=True, env=env)
            if marker.read_text() != MARKER_TEXT:
                raise RuntimeError('Brak zgodnego oznaczenia lokalnego obrazu deweloperskiego')
            data = extracted.read_bytes()
            if len(data) != entry['size']:
                raise RuntimeError('Rozmiar ładunku instalatora niezgodny z raportem')
            natywny = entry['path'] == INSTALLER_BPR
            if natywny and digest(data) != entry['sha256']:
                raise RuntimeError('BPR instalatora niezgodny z raportem')
            decision['moduly_grub'] = [] if natywny else verify_provenance(data)
            if file_digest(iso) != iso_sha:
                raise RuntimeError('ISO zmieniło się w trakcie audytu')
        decision['status'] = 'DOPUSZCZONE-LOKALNIE'
        print('[BRB-DEV] Metadane: bez znalezisk, ładunek instalatora to BPR z tej budowy.' if natywny else
              '[BRB-DEV] Metadane: dopuszczono dwa zweryfikowane znaleziska GRUB; audyt wydania odrzucony.', flush=True)
    except (Blad, OSError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
        decision['powod'] = str(exc)
        raise RuntimeError(f'Odmowa lokalnego audytu metadanych: {exc}') from exc
    finally:
        temp_decision = decision_path.with_suffix('.tmp')
        temp_decision.write_text(json.dumps(decision, indent=2, ensure_ascii=False) + '\n')
        temp_decision.replace(decision_path)
