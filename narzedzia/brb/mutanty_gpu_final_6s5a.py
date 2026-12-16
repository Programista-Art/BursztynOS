#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-NATIVE-FINAL: skupiona kampania mutacyjna polityki v3 (zakonczenie controlq, rzeczywisty status
resetu, wersja rekordu) i ponowny przebieg M11 z dynamiczna wyrocznia (host, sekwencyjnie, bez QEMU).

Infrastruktura bez zmian: lustro, wyrocznia i skrot z mutanty_gpu_adapter_6s5a (kopia narzedzia/brb,
narzedzia/fixtures/diag6s5a_g, testy, sterowniki/virtio/virtio_gpu.h; repozytorium nietkniete; po kazdym mutancie
plik lustra przywracany i porownywany skrotem). Wyrocznie: A (adapter), P (PREP) oraz F =
testy/test_6s5a_gpu_native_final.py (w tym TestM11: drugie 'info registers' obserwacji zwraca zmieniona poprawna
wartosc). Kryteria WYKRYTY / PRZEZYL / NIEWAZNY jak w kampanii ADAPTER. Historyczny wynik kampanii ADAPTER (10/11, M11
PRZEZYL w atrapie nieruchomej) NIE jest nadpisywany - M11 tej kampanii raportowany osobno.
Uzycie: mutanty_gpu_final_6s5a.py KATALOG_WYJSCIA
"""
import json
import pathlib
import shutil
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import mutanty_gpu_adapter_6s5a as MA  # noqa: E402

KORZEN, GP, SG = MA.KORZEN, MA.GP, MA.SG
MA.WYROCZNIE = {'A': 'testy/test_6s5a_gpu_native_adapter.py', 'P': 'testy/test_6s5a_gpu_native_prep.py',
                'F': 'testy/test_6s5a_gpu_native_final.py'}
M11 = [m for m in MA.MUTANTY if m[0].startswith('M11')]
assert len(M11) == 1

MUTANTY = [
    ('M11-adapter-rejestry-po-z-kopii', SG, M11[0][2],
     'stan nieruchomy liczony z drugiego, niezaleznego odczytu rejestrow (FINAL: wyrocznia dynamiczna TestM11)'),
    ('M11P-polityka-porownuje-jeden-odczyt', GP,
     [("isinstance(s1, str) and bool(s1) and s1 == s2 and all(", "isinstance(s1, str) and bool(s1) and s1 == s1 and all(")],
     'polityka porownuje oba zachowane odczyty rejestrow tej samej obserwacji'),
    ('N1-obciecie-ignorowane', GP,
     [("    if u < HDR:\n        w.append(f'obcieta odpowiedz", "    if False:\n        w.append(f'obcieta odpowiedz")],
     'pola naglowka interpretowane wylacznie przy used_len >= 24 (obcieta odpowiedz = ODRZUCONE)'),
    ('N2-autorytatywna-dlugosc-ignorowana', GP,
     [("        if u != DL_ODPOWIEDZI[q['typ']]:", "        if False:")],
     'used_len == autorytatywna dlugosc typu odpowiedzi (kontrakt zakresu produkcji nie wystarcza)'),
    ('N3-deskryptor-ignorowany', GP,
     [("    if u > q['deskryptor']:\n", "    if False:\n")],
     'used_len <= dlugosc deskryptora odpowiedzi'),
    ('N4-tozsamosc-ignorowana', GP,
     [("    if (q['zlecony_typ'], q['zlecony_zasob']) != (z['polecenie'], z['a']):", "    if False:")],
     'zlecone polecenie i zasob z bufora DMA == zdarzenie'),
    ('N5-brak-used-len-jako-sukces', GP,
     [("    if not q['obserwowane']:\n        return None\n", "    if not q['obserwowane']:\n        return przed\n"),
      ("    k.w(None if brak else True, ", "    k.w(True, ")],
     'brak zakonczenia przy twierdzeniu jadra = NIEKOMPLETNE (used_len nie jest wytwarzany z oczekiwanej dlugosci)'),
    ('N6-kopia-zamiast-surowego-naglowka', GP,
     [("    flagi, typ = q['flagi'], q['typ']\n    if z['c'] != (flagi | typ << 32) or z['d'] != q['fence_id']:\n"
       "        return 9                # kopia odpowiedzi != surowy naglowek DMA\n",
       "    flagi, typ = z['c'] & 0xFFFFFFFF, z['c'] >> 32\n"),
      ("            if (z['b'] == 1) != ok or z['e'] != (1 if ok else 2):", "            if False:")],
     'wynik wyliczony z surowego naglowka DMA, nie z kopii jadra'),
    ('N7-status-resetu-niezerowy-akceptowany', GP,
     [("and z['e'] == 1 and z['a'] == 0 and z['c'] >= 1", "and z['e'] == 1 and z['c'] >= 1"),
      ("            k.w(z['a'] == 0, f'{P}: rzeczywisty status", "            k.w(True, f'{P}: rzeczywisty status")],
     'zwolnienie autoryzuje wylacznie rzeczywisty status 0'),
    ('N8-brak-statusu-resetu-akceptowany', GP,
     [("and z['e'] == 1 and z['a'] == 0 and z['c'] >= 1", "and z['a'] == 0"),
      ("        if k.w(True if z['e'] == 1 else (None if z['e'] == 0 else False),", "        if k.w(True,")],
     'brak rzeczywistego statusu (stala haka) nie autoryzuje zwolnienia'),
    ('N9-sprzeczne-potwierdzenie-akceptowane', GP,
     [("            k.w(z['c'] >= 1 and z['c'] == p5[G['RESET_ODCZYTY']]", "            k.w(True or z['c'] == p5[G['RESET_ODCZYTY']]")],
     'potwierdzenie = ostatni odczyt petli, zadanie zapisalo status 0'),
    ('N10-wersja-rekordu-ignorowana', GP,
     [("    if mw != (MAGIA, WERSJA):\n", "    if mw[0] != MAGIA:\n"),
      ("wersja_rekordu(b) not in (None, (MAGIA, WERSJA)):", "False:")],
     'rekord innej wersji (w tym historyczny GPU1) odrzucany, nie reinterpretowany'),
]


def main():
    if len(sys.argv) != 2 or sys.argv[1].startswith('-'):
        print(__doc__)
        return 64
    wy = pathlib.Path(sys.argv[1]).resolve()
    wy.mkdir(parents=True, exist_ok=False)
    L = MA.lustro(wy)
    if any(MA.sha(L / p) != MA.sha(KORZEN / p) for p in (GP, SG)):
        raise SystemExit('lustro != drzewo w chwili kopii')
    wynik = {'format': 'bursztyn-mutanty-gpu-final-6s5a',
             'zrodla': {p: MA.sha(KORZEN / p) for p in (GP, SG, *MA.WYROCZNIE.values(), 'testy/fikstura_gpu_6s5a.py',
                                                         'narzedzia/brb/mutanty_gpu_adapter_6s5a.py')},
             'historyczny_wynik_adapter': 'kampania-3 GPU-NATIVE-ADAPTER: 10/11 (M11 PRZEZYL) - bez zmian',
             'baza': {}, 'mutanty': []}
    for w in MA.WYROCZNIE:
        wynik['baza'][w] = MA.wyrocznia(L, w, wy / f'baza-{w}.log')
    if any(v[0] != 'PRZESZLA' for v in wynik['baza'].values()):
        wynik['werdykt'] = 'NIEWAZNY: przebieg bazowy nie przechodzi'
        (wy / 'wynik.json').write_text(json.dumps(wynik, indent=1, ensure_ascii=False))
        print(wynik['werdykt'])
        return 2
    for mid, plik, zm, wl in MUTANTY:
        p = L / plik
        oryg = p.read_text()
        t = oryg
        brak = [a for a, _ in zm if t.count(a) != 1]
        rek = {'id': mid, 'plik': plik, 'wlasnosc': wl}
        if brak:
            rek['wynik'] = 'NIEWAZNY'
            rek['powod'] = f'kotwica nie wystepuje dokladnie raz: {[x[:60] for x in brak]}'
            wynik['mutanty'].append(rek)
            print(mid, 'NIEWAZNY', flush=True)
            continue
        for a, b in zm:
            t = t.replace(a, b)
        p.write_text(t)
        try:
            rek['wyrocznie'] = {}
            for w in MA.WYROCZNIE:
                rek['wyrocznie'][w] = MA.wyrocznia(L, w, wy / f'{mid}-{w}.log')
        finally:
            p.write_text(oryg)
        if MA.sha(p) != wynik['zrodla'][plik]:
            raise SystemExit(f'{plik}: lustro nie przywrocone')
        st = [v[0] for v in rek['wyrocznie'].values()]
        if any(isinstance(s, tuple) for s in st):
            rek['wynik'] = 'WYKRYTY'
            rek['wykryly'] = {w: v[0][1] for w, v in rek['wyrocznie'].items() if isinstance(v[0], tuple)}
        elif all(s == 'PRZESZLA' for s in st):
            rek['wynik'] = 'PRZEZYL'
        else:
            rek['wynik'] = 'NIEWAZNY'
        wynik['mutanty'].append(rek)
        print(mid, rek['wynik'], flush=True)
    wynik['podsumowanie'] = {k: sum(1 for m in wynik['mutanty'] if m['wynik'] == k) for k in ('WYKRYTY', 'PRZEZYL', 'NIEWAZNY')}
    (wy / 'wynik.json').write_text(json.dumps(wynik, indent=1, ensure_ascii=False))
    shutil.rmtree(L)
    print(json.dumps(wynik['podsumowanie']))
    return 0


if __name__ == '__main__':
    sys.exit(main())
