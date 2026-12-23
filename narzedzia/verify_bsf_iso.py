#!/usr/bin/env python3
"""Verify trusted fonts, notices and the Ring 3 Settings payload in the ISO."""
import argparse
import hashlib
import pathlib
import subprocess
import tempfile
import os
from bsf_release_assets import assets as release_assets

root = pathlib.Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description="Kontrola czcionek i ustawień w ISO")
parser.add_argument("iso", type=pathlib.Path)
parser.add_argument("--brb", action="store_true", help="Nazwy podstawowe ISO 9660 stosowane przez BRB")
args = parser.parse_args()
iso = args.iso.resolve()
if args.brb:
    from brb.generuj_brb_cfg6 import sciezka_iso
else:
    def sciezka_iso(path):
        return path
settings=pathlib.Path(os.environ.get('BURSZTYN_SETTINGS_BINARY',str(root/'ustawienia.bin')))
assets = release_assets(root)
with tempfile.TemporaryDirectory(prefix='bsf-iso-') as directory:
    target = pathlib.Path(directory)
    # BSF 2.2: fonts are staged per format directory; notices in /czcionki/ttf.
    font_dir = {'.ttf': 'ttf', '.otf': 'otf', '.ttc': 'ttc', '.otc': 'otc'}
    pairs = [(p, '/czcionki/' + font_dir.get(p.suffix.lower(), 'ttf') + '/' + p.name) for p in assets]
    pairs.append((settings, '/boot/ustawienia.bur'))
    pairs = [(original, sciezka_iso(path)) for original, path in pairs]
    if args.brb and len({path for _, path in pairs}) != len(pairs):
        raise SystemExit('BSF ISO: kolizja nazw zasobów BRB')
    for index, (original, path) in enumerate(pairs):
        packaged = target / str(index)
        subprocess.run(['xorriso', '-osirrox', 'on', '-indev', str(iso),
                        '-extract', path, str(packaged)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
        if hashlib.sha256(original.read_bytes()).digest() != hashlib.sha256(packaged.read_bytes()).digest():
            raise SystemExit('BSF ISO: niezgodność ' + original.name)
print('BSF ISO: zgodne,', len(assets), 'plików czcionek/licencji oraz Ustawienia')
