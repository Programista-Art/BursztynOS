#!/usr/bin/env python3
"""Faza 6-S.5a-BOOT-SAFE (H2): jedyny kontrakt granicy obrazu jadra dla linkera.

Zrodlo prawdy: jadro/mm/pamiec.h (RING3_BASE, KERNEL_RING3_GUARD_MIN, KERNEL_MAX_END_ALLOWED = RING3_BASE -
KERNEL_RING3_GUARD_MIN, potwierdzone static_assert w tym samym pliku). Wartosci odczytuje TEN SAM parser, ktorego uzywa
bramka po linkowaniu (narzedzia/brb/granica_obrazu_kvm3v4.py: limit_ze_zrodla) - linker, kod C++ (static_assert,
etap GRANICA_OBRAZU, pojemnosc puli PT) i bramka nie utrzymuja osobnych stalych.

Wyjscie: fragment skryptu linkera (INCLUDE w jadro/arch/linker.ld) z symbolami absolutnymi o nazwach, ktore nie moga
kolidowac z symbolami C++ (prefiks __bursztyn_granica_). Zapis atomowy; niezmieniona tresc nie jest przepisywana.
Kody: 0 OK, 2 blad wejscia (kontrakt w pamiec.h niejednoznaczny / niespojny - budowa przerwana).
Uzycie: granica_obrazu_ld.py jadro/mm/pamiec.h WYJSCIE.ld
"""
import os
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent / 'brb'))
import granica_obrazu_kvm3v4 as G  # noqa: E402


def tresc(k, zrodlo):
    return ('/* WYGENEROWANE przez narzedzia/granica_obrazu_ld.py - NIE EDYTOWAC.\n'
            f' * Zrodlo kontraktu: {zrodlo} (sha256 {k["zrodlo_sha256"]}). */\n'
            f'__bursztyn_granica_ring3_base = {k["RING3_BASE"]:#x};\n'
            f'__bursztyn_granica_straz_min = {k["KERNEL_RING3_GUARD_MIN"]:#x};\n'
            '__bursztyn_granica_kernel_max_end = __bursztyn_granica_ring3_base - __bursztyn_granica_straz_min;\n'
            f'/* KERNEL_MAX_END_ALLOWED = {k["limit"]:#x} */\n')


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    zrodlo, wyjscie = argv
    try:
        k = G.limit_ze_zrodla(zrodlo)
    except (G.BladWejscia, OSError, UnicodeDecodeError) as e:
        print(f'[GRANICA] BLAD kontraktu granicy obrazu: {type(e).__name__}: {e}', file=sys.stderr)
        return 2
    t = tresc(k, zrodlo)
    w = pathlib.Path(wyjscie)
    if not w.exists() or w.read_text() != t:
        w.parent.mkdir(parents=True, exist_ok=True)
        tmp = w.with_name(w.name + '.tmp')
        tmp.write_text(t)
        os.replace(tmp, w)
    else:
        os.utime(w)
    return 0


if __name__ == '__main__':
    sys.exit(main())
