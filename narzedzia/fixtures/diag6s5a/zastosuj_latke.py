#!/usr/bin/env python3
"""Faza 6-S.5a (akceptacja natywna): latka WARIANTU DIAGNOSTYCZNEGO na izolowanej kopii zrodel (nigdy na repozytorium).

Uzycie: zastosuj_latke.py KATALOG_KOPII
Kazda wstawka jest dopasowywana do dokladnie jednego miejsca (inaczej blad - brak cichego dryfu wzgledem HEAD).
Zmiany (wylacznie dolaczenia plikow z narzedzia/fixtures/diag6s5a i wywolania pod BURSZTYN_DIAG_6S5A):
  jadro/bws/bws_nowoczesne.cpp - naglowek wspolny; wstrzykniecie bledow SHM (przekierowanie preprocesorem wokol
                                 shm_obiekty.inc); zapis migawki w shm_zakoncz_po_nierozstrzygnietym_wycofaniu; API.
  jadro/rdzen/kernel.cpp       - sterownik Diag6s5a po Diag6s4; wywolanie w petli PID 0 po Diag6s4::przebieg().
  programy/test/test.cpp       - fikstura Ring 3 (shm_6s5a_program.cpp).
"""
import pathlib
import shutil
import sys

F = 'narzedzia/fixtures/diag6s5a/'


def wstaw(tekst, kotwica, nowy, przed=False):
    if tekst.count(kotwica) != 1:
        raise SystemExit(f'kotwica nie jest jednoznaczna ({tekst.count(kotwica)}): {kotwica[:70]!r}')
    return tekst.replace(kotwica, nowy + kotwica if przed else kotwica + nowy)


def main():
    k = pathlib.Path(sys.argv[1])
    b = k / 'jadro/bws/bws_nowoczesne.cpp'
    t = b.read_text()
    t = f'#include "{F}diag6s5a_wspolne.h"   // 6-S.5a akceptacja natywna (wariant diagnostyczny)\n' + t
    t = wstaw(t, '/* Faza 6-S.5a akceptacja: fail-stop po nierozstrzygnietym wycofaniu shm_map',
              f'#include "{F}diag6s5a_shm.inc"\n', przed=True)
    t = wstaw(t, '[[noreturn]] void shm_zakoncz_po_nierozstrzygnietym_wycofaniu() {\n', '    DIAG6S5A_PRZED_FAILSTOP();\n')
    t = wstaw(t, '#include "shm_obiekty.inc"\n', f'#include "{F}diag6s5a_shm_po.inc"\n')
    t = t.rstrip('\n') + f'\n#include "{F}diag6s5a_bws_api.inc"\n'
    b.write_text(t)
    j = k / 'jadro/rdzen/kernel.cpp'
    t = j.read_text()
    t = wstaw(t, '}  // namespace Diag6s4\n', f'#include "{F}diag6s5a_sterownik.inc"\n')
    t = wstaw(t, '            Diag6s4::przebieg();\n',
              '#if BURSZTYN_DIAG_6S5A\n            Diag6s5a::przebieg();\n            wypisz_log("[6S5A-KVM] TESTY ZAKONCZONE");\n#endif\n')
    j.write_text(t)
    shutil.copyfile(k / F / 'shm_6s5a_program.cpp', k / 'programy/test/test.cpp')
    print('latka 6-S.5a zastosowana:', k)


if __name__ == '__main__':
    main()
