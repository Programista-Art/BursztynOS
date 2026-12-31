#!/usr/bin/env python3
"""Pełny przebieg instalatora na hoście: produkcyjny instalator.cpp, blokowy.cpp, tapety.cpp i psf.cpp na jednorazowym pliku.

Użycie: test_instalator_przebieg.py MANIFEST.tsv ISODIR BRB-X64.EFI [CZĘŚĆ...]
Część 9 (tylko na żądanie, dla proba_ab.py przecwicz) zostawia zainstalowany dysk w pliku z PRZEBIEG_ZACHOWAJ.
Nie uruchamia QEMU i nie dotyka istniejących dysków; obrazy testowe są usuwane zaraz po otwarciu.
"""
import hashlib
import mmap
import os
from pathlib import Path
import struct
import subprocess
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'testy'))
from test_dzwieku_repair import function  # noqa: E402
from test_instalator_pojemnosc import fragmenty, uruchom_po_kolei  # noqa: E402
sys.path.insert(0, str(ROOT / 'narzedzia/brb'))
import proba_instalatora as P  # noqa: E402
import proba_natywna as N  # noqa: E402

OUT = ROOT / '.installertest/przebieg'
CZESCI = {0: 'błędne źródła', 1: 'zmiana dysku', 2: 'manifest produkcyjny i galeria', 3: 'galeria bez miejsca',
          4: 'galeria bez węzłów i 640 plików', 5: 'galeria: 256 zdjęć i uszkodzenia', 6: 'obraz dla narzędzia próby',
          7: 'nośnik z innym ładunkiem rozruchowym', 8: 'usterki zapisu i odczytu ESP', 9: 'instalacja dla próby A/B'}


def bzp3(pliki):
    """Kontener BZP3 zgodny z jadro/fs/galeria_pak.h."""
    dl = sum(1 + len(n) + 12 for n, _ in pliki)
    off, tab = 48 + dl, b''
    for n, d in pliki:
        tab += bytes([len(n)]) + n + struct.pack('<III', len(d), off, zlib.crc32(d))
        off += len(d)
    return b'BZP3' + struct.pack('<III', 1, len(pliki), dl) + hashlib.sha256(tab).digest() + tab + b''.join(d for _, d in pliki)


def narzedzie_proby(obraz):
    """proba_instalatora.py: odczyt PLAN_TEST z zainstalowanego obrazu (bez zmiany obrazu) i izolacja poleceń QEMU."""
    def skrot():
        with obraz.open('rb') as f:
            return hashlib.file_digest(f, 'sha256').hexdigest()
    przed = skrot()
    assert P.pliki_z_dysku(OUT, 12) == (12, 12)
    assert P.pliki_z_dysku(OUT, 13) == (12, 12)                         # brakujący plik jest zauważony
    assert skrot() == przed, 'odczyt zmienił obraz'
    wzor = P.tresc(4).encode()[:4096]
    with obraz.open('r+b') as f, mmap.mmap(f.fileno(), 0) as m:
        i = m.find(wzor)
        assert i > 0
        m[i + 7] ^= 1
    assert P.pliki_z_dysku(OUT, 12)[1] < 12, 'zmieniona treść niezauważona'

    p = Path('/x/proba')
    iso = ['-drive', f'media=cdrom,format=raw,readonly=on,file={p}/BursztynOS-TEST-INSTALATORA.iso']
    wspolne = ['qemu', '-drive', f'if=pflash,format=raw,readonly=on,file={P.CODE}']
    cel = ['-drive', f'if=none,id=cel,format=raw,file={p}/cel-testowy.img']

    def nvram(e):
        return ['-drive', f'if=pflash,format=raw,file={p}/VARS-{e}.fd']
    dobre = {'live': wspolne + nvram('live') + iso, 'instalacja': wspolne + nvram('instalacja') + iso + cel,
             'dysk': wspolne + nvram('dysk') + cel}
    for e, q in dobre.items():
        P.sprawdz_izolacje(q, p, e)
    zle = [('live', dobre['live'] + cel), ('dysk', dobre['dysk'] + iso), ('instalacja', dobre['instalacja'] + ['-hdb', '/dev/sda']),
           ('instalacja', dobre['instalacja'] + ['-drive', 'format=raw,file=/dev/sda']),
           ('instalacja', dobre['instalacja'] + ['-device', 'vfio-pci,host=01:00.0']),
           ('instalacja', wspolne + ['-drive', 'if=pflash,format=raw,file=/usr/share/OVMF/OVMF_VARS_4M.fd'] + iso + cel),
           ('dysk', wspolne + nvram('dysk') + ['-drive', 'format=raw,file=/x/inny.img'])]
    for e, q in zle:
        try:
            P.sprawdz_izolacje(q, p, e)
        except SystemExit:
            continue
        raise AssertionError(f'przepuszczone polecenie {e}: {q}')
    print(f'--- narzędzie próby: odczyt obrazu i izolacja: PASS ({len(dobre)} dobre, {len(zle)} odrzuconych poleceń)', flush=True)


def main():
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)
    manifest, isodir, bpr = (Path(x).resolve() for x in sys.argv[1:4])
    czesci = [int(x) for x in sys.argv[4:]] or [n for n in CZESCI if n != 9]
    kernel = (ROOT / 'jadro/rdzen/kernel.cpp').read_text(encoding='utf-8')
    for d in (OUT, OUT.parent / 'pakiety'):
        d.mkdir(parents=True, exist_ok=True)
    modul = '\n'.join(function(kernel, n) for n in ('tekst_zawiera', 'znajdz_modul_mb2'))
    caly = fragmenty(kernel)
    rowny = function(kernel, 'tekst_rowny')
    (OUT / 'przebieg_jadro.inc').write_text(rowny + '\n' + modul + '\n' + caly.replace(rowny, '', 1), encoding='utf-8')
    for nazwa, pliki in {
            'mala.pak': [(b'z%d.png' % i, bytes([i]) * (5000 * i + 1)) for i in range(5)],
            'liczna.pak': [(b'zdjecie-%03d.jpg' % i, b'%d' % i * 40) for i in range(256)],
            'duza.pak': [(b'duze%d.bmp' % i, bytes([i + 1]) * (60 << 20)) for i in range(2)]}.items():
        (OUT.parent / 'pakiety' / nazwa).write_bytes(bzp3(pliki))
    (OUT / 'plan_test').mkdir(exist_ok=True)
    for i in range(12):
        (OUT / f'plan_test/PLAN_TEST_{i + 1:02}.TXT').write_text(P.tresc(i), encoding='utf-8')
    # SHA-256 instalatora: biblioteka jądra z minimalną konfiguracją.
    (OUT / 'sha-config.h').write_text('#define MBEDTLS_SHA256_C\n')
    inkl = ['-I.', '-I' + str(OUT), '-Itesty', *('-Ijadro/' + d for d in ('arch', 'mm', 'fs', 'bws', 'gui', 'siec', 'aktualizacja', 'diag', 'rdzen')),
            '-Isterowniki/grafika', '-Isterowniki/magazyn', '-Isterowniki/czas', '-Isterowniki/usb', '-Isterowniki/virtio', '-Isterowniki/pci',
            '-Ibiblioteki/mbedtls/include', '-DMBEDTLS_CONFIG_FILE="sha-config.h"']
    flagi = [os.environ.get('HOST_CXX', 'g++-13'), '-std=gnu++17', '-O1', '-g', '-fno-omit-frame-pointer', '-ffunction-sections', '-fdata-sections',
             *inkl, '-DBURSZTYN_PSF_HOST_TEST', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined']
    zrodla = ['testy/test_instalator_przebieg.cpp', 'jadro/gui/instalator.cpp', 'jadro/gui/tapety.cpp', 'sterowniki/magazyn/blokowy.cpp',
              'jadro/fs/storage_format.cpp', 'jadro/fs/psf.cpp', 'narzedzia/tapety-btp/tapetybtp.cpp']
    ob = [OUT / (Path(z).stem + '.o') for z in zrodla]
    for z, o in zip(zrodla, ob):                       # po kolei: równoległa kompilacja przekraczała pamięć hosta
        subprocess.run([*flagi, '-Wall', '-Wextra', '-c', z, '-o', o], cwd=ROOT, check=True)
    for z in ('sha256', 'platform_util'):
        ob.append(OUT / f'mbedtls_{z}.o')
        subprocess.run([os.environ.get('HOST_CC', 'gcc-13'), '-std=c99', '-O2', '-Ibiblioteki/mbedtls/include', '-I' + str(OUT),
                        '-DMBEDTLS_CONFIG_FILE="sha-config.h"', '-c', f'biblioteki/mbedtls/library/{z}.c', '-o', ob[-1]], cwd=ROOT, check=True)
    prog = OUT / 'test'
    subprocess.run([*flagi, *ob, '-Wl,--gc-sections', '-o', prog], cwd=ROOT, check=True)
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
    obraz = OUT / 'cel-testowy.img'
    obraz.unlink(missing_ok=True)
    zle = uruchom_po_kolei([(opis, OUT / f'log-{nr}.txt', [prog, manifest, isodir, ROOT / 'kalkulator.bin.bz', OUT, str(nr), bpr],
                             {'PRZEBIEG_OBRAZ': os.environ['PRZEBIEG_ZACHOWAJ'] if nr == 9 else str(obraz)} if nr in (6, 9) else {}) for nr, opis in CZESCI.items() if nr in czesci], env)
    if not zle and 6 in czesci:
        for w in N.sprawdz_dysk(obraz, OUT, bpr, isodir / 'boot/system_operacyjny.bin'):
            print('--- ' + w, flush=True)
        narzedzie_proby(obraz)
    obraz.unlink(missing_ok=True)
    return 1 if zle else 0


if __name__ == '__main__':
    sys.exit(main())
