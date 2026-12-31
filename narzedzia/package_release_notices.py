#!/usr/bin/env python3
"""Retain original attribution and third-party terms in release media."""
import pathlib,shutil,sys
root=pathlib.Path(__file__).resolve().parents[1]
dest=pathlib.Path(sys.argv[1])/'licenses';dest.mkdir(parents=True,exist_ok=True)
bursztyn_license='LICENSE.md' if (root/'LICENSE.md').exists() else 'License.md'
for src,name in [('narzedzia/unicode/LICENSE.txt','Unicode.txt'),(bursztyn_license,'BursztynOS.md'),('biblioteki/mbedtls/LICENSE','mbedtls.txt'),('bsf/vendor/LICENSE','stb-truetype.txt'),('czcionki/ttf/LICENSE-DejaVu.txt','DejaVu.txt'),('programy/grajek/zewnetrzne/LICENSE','dr_mp3.txt')]:
 shutil.copy2(root/src,dest/name)
text=(root/'obrazy/vendor/stb_image.h').read_text()
start=text.rfind('ALTERNATIVE A - MIT License')
if start<0:raise SystemExit('stb_image license not found')
(dest/'stb-image.txt').write_text(text[start:])
(dest/'README.txt').write_text('Bursztyn OS attribution and component notices. Third-party terms apply to their respective components. The boot program is BPR (Bursztynowy Program Rozruchowy), an original component of Bursztyn OS covered by BursztynOS.md. Mbed TLS is used under Apache-2.0.\n')
