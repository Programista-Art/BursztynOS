#!/usr/bin/env python3
"""Faza 6-R: izolowany obraz diagnostyczny do natywnej weryfikacji BUR v1 na sciezce BRB (ISO 9660, virtio-scsi).

Jadro diagnostyczne = TE SAME obiekty co zaakceptowane jadro 4C-S2 (okrojone 75668e08, sprawdzane przed linkowaniem),
z podmienionymi WYLACZNIE dwoma blobami aplikacji: menedzer_okien -> launcher v1, test -> dziecko v1
(narzedzia/fixtures/bur_v1_natywny_6r.cpp). Zrodla jadra nie sa kompilowane ani zmieniane. ISO budowane builderem
Fazy 6 w .brb-build/6r/burv1/ (ISO Fazy 6 nie jest dotykane). Uzycie: burv1_6r.py
"""
import hashlib
import subprocess
import sys
from pathlib import Path

R = Path(__file__).resolve().parents[2]
OUT = R / '.brb-build' / '6r' / 'burv1'
sys.path.insert(0, str(R / 'testy'))
from test_bws_abuse_qemu import get_make_objs, run_cmd  # noqa: E402

AKCEPTOWANE = '75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9'


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    # 1. Obiekty bazowe musza odpowiadac zaakceptowanemu jadru (linkowanie produkcyjne odtworzone bez kompilacji).
    obiekty = get_make_objs()
    brak = [o for o in obiekty if not (R / o).is_file()]
    if brak:
        raise SystemExit(f'burv1_6r: brak obiektow {brak[:5]}')
    run_cmd(['x86_64-linux-gnu-g++', '-T', 'jadro/arch/linker.ld', '-nostdlib', '-no-pie', '-static', '-Wl,-z,noexecstack',
             '-Wl,-z,max-page-size=0x1000', '-Wl,--build-id=none', '-o', str(OUT / 'bazowe.elf'), *obiekty, '-lgcc'])
    run_cmd(['objcopy', '--strip-all', str(OUT / 'bazowe.elf'), str(OUT / 'bazowe.stripped')])
    if sha(OUT / 'bazowe.stripped') != AKCEPTOWANE:
        raise SystemExit('burv1_6r: obiekty NIE odtwarzaja zaakceptowanego jadra 75668e08 - przerwano')
    # 2. Bloby v1 (format bez zmian: naglowek z bur_v1_launcher_prefix.inc, linker menedzera okien).
    flagi = ['x86_64-linux-gnu-g++', '-I.', '-Ijadro/bws', '-Ijadro/gui', '-Ijadro/mm', '-Ijadro/rdzen', '-Ijadro/fs',
             '-Ijadro/arch', '-std=c++17', '-O2', '-g', '-ffreestanding', '-mno-red-zone', '-fno-exceptions', '-fno-rtti',
             '-fno-asynchronous-unwind-tables', '-fno-unwind-tables', '-fstack-protector-strong',
             '-mstack-protector-guard=global', '-mcmodel=large', '-fno-pie', '-mgeneral-regs-only']
    for rola, nazwa in ((1, 'menedzer_okien'), (2, 'test')):
        run_cmd([*flagi, f'-DBV1_ROLA={rola}', '-c', 'narzedzia/fixtures/bur_v1_natywny_6r.cpp', '-o', str(OUT / f'{nazwa}.o')])
        run_cmd(['x86_64-linux-gnu-ld', '--gc-sections', '-T', 'programy/menedzer_okien/menedzer_okien_linker.ld',
                 '-nostdlib', '-no-pie', '--undefined=__stack_chk_guard', '--undefined=__stack_chk_fail',
                 str(OUT / f'{nazwa}.o'), 'bursztyn_gui.o', '-o', str(OUT / f'{nazwa}.elf')])
        run_cmd(['objcopy', '-O', 'binary', str(OUT / f'{nazwa}.elf'), str(OUT / f'{nazwa}.bin')])
        b = (OUT / f'{nazwa}.bin').read_bytes()
        if b[:4] != b'BUR\0':
            raise SystemExit(f'burv1_6r: {nazwa}.bin bez magii BUR v1')
        run_cmd(['python3', str(R / 'narzedzia/kompresuj_blob.py'), str(OUT / f'{nazwa}.bin'), str(OUT / f'{nazwa}.bin.bz')])
        run_cmd(['ld', '-r', '-b', 'binary', f'{nazwa}.bin.bz', '-o', f'{nazwa}_blob.o'], cwd=OUT)
    zam = {'menedzer_okien_blob.o': str(OUT / 'menedzer_okien_blob.o'), 'test_blob.o': str(OUT / 'test_blob.o')}
    run_cmd(['x86_64-linux-gnu-g++', '-T', 'jadro/arch/linker.ld', '-nostdlib', '-no-pie', '-static', '-Wl,-z,noexecstack',
             '-Wl,-z,max-page-size=0x1000', '-Wl,--build-id=none', '-o', str(OUT / 'jadro-burv1.elf'),
             *[zam.get(o, o) for o in obiekty], '-lgcc'])
    run_cmd(['objcopy', '--strip-all', str(OUT / 'jadro-burv1.elf'), str(OUT / 'jadro-burv1.stripped')])
    (OUT / 'bazowe.elf').unlink()
    print(f'jadro diagnostyczne BUR v1: {sha(OUT / "jadro-burv1.stripped")} (bazowe odtworzone = {AKCEPTOWANE[:8]})')
    for n in ('menedzer_okien', 'test'):
        print(f'{n}.bin (v1) {len((OUT / (n + ".bin")).read_bytes())} B sha {sha(OUT / (n + ".bin"))}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
