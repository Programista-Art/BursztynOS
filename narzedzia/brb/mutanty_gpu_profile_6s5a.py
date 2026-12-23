#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-PROFILE-R: minimalna, ukierunkowana kampania mutacyjna wymagan tozsamosci profilu virtio-vga
(polityka v4, gpu-adapter-2). Host, sekwencyjnie, bez QEMU.

Infrastruktura bez zmian: lustro, wyrocznia i skrot z mutanty_gpu_adapter_6s5a (repozytorium nietkniete; po kazdym
mutancie plik lustra przywracany i porownywany skrotem). Jedna wyrocznia: R = testy/test_6s5a_gpu_profile_r.py.
Kryteria WYKRYTY / PRZEZYL / NIEWAZNY jak w kampanii ADAPTER. Kampanie ADAPTER i FINAL NIE sa powtarzane.
Uzycie: mutanty_gpu_profile_6s5a.py KATALOG_WYJSCIA
"""
import json
import pathlib
import shutil
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import mutanty_gpu_adapter_6s5a as MA  # noqa: E402

KORZEN, GP, SG = MA.KORZEN, MA.GP, MA.SG
MA.WYROCZNIE = {'R': 'testy/test_6s5a_gpu_profile_r.py'}

MUTANTY = [
    ('R1-klasa-ignorowana', GP, [("    k.w(g[5] == pr['klasa'], ", "    k.w(True, ")],
     'v4: klasa PCI urzadzenia == 0x0300 (virtio-vga), nie 0x0380'),
    ('R2-qdev-ignorowany', GP, [("    k.w(g[6] == pr['qdev'], ", "    k.w(True, ")],
     'v4: qdev_id == gpu0 (urzadzenie zatwierdzonego profilu)'),
    ('R3-dodatkowy-kontroler-dozwolony', GP, [("    k.w(not inne, f'{P}: QEMU {opis}", "    k.w(True, f'{P}: QEMU {opis}")],
     'v4: jedyny kontroler klasy 0x03xx (brak std VGA / QXL / innego)'),
    ('R4-liczba-urzadzen-ignorowana', GP,
     [("    k.w(len(gpu) == 1 if gpu else False, f'{P}: QEMU {opis}: dokladnie jedno", "    k.w(True, f'{P}: QEMU {opis}: dokladnie jedno"),
      ("    if len(gpu) != 1:\n        return None\n    g = gpu[0]", "    if not gpu:\n        return None\n    g = gpu[0]")],
     'v4: dokladnie jedno 1af4:1050 (wendor / urzadzenie)'),
    ('R5-bdf-ignorowany', GP,
     [("        k.w(g[:3] == (dev['bus'], dev['slot'], dev['func']), ", "        k.w(True, ")],
     'v4: BDF urzadzenia QEMU == urzadzenie sterownika goscia'),
    ('R6-sciezka-virtio-ignorowana', GP,
     [("        k.w(sciezki[0] == PROFILE_GRAFIKI[PROFIL_V4]['sciezka_virtio'],", "        k.w(True,")],
     'v4: virtio-gpu z x-query-virtio jest tym samym urzadzeniem (qdev gpu0)'),
    ('R7-wczesne-qmp-opcjonalne', GP,
     [("        k.w(None, 'wczesne surowe QMP (query-pci przed jadrem)')\n        return",
       "        return")],
     'v4: wczesne surowe QMP (przed jadrem) wymagane'),
    ('R8-v4-sprawdzana-jak-v3', GP, [("    elif profil == PROFIL_V4:\n        tozsamosc_vga(", "    elif False:\n        tozsamosc_vga(")],
     'v4 nie jest oceniana tozsamoscia v3 (0x0380) ani odwrotnie'),
    ('R9-adapter-dowolne-wlasciwosci', SG, [("    if gpu != [urz_ocz]:", "    if len(gpu) != 1:")],
     'adapter: dokladny argument -device virtio-vga,disable-legacy=on,id=gpu0'),
    ('R10-adapter-inny-kontroler', SG,
     [("        if u.split(',')[0] != typ and GRAFIKA_ZAKAZANA.search(", "        if False and GRAFIKA_ZAKAZANA.search(")],
     'adapter: zaden inny kontroler grafiki / wyswietlania'),
    ('R11-odmowa-brb-jako-budzet', SG,
     [("            if brb is not None:\n                return obs,", "            if False:\n                return obs,"),
      ("    if not obs and not pelne and odmowa_rozruchu(czytaj()) is not None:", "    if False:")],
     'adapter: odmowa rozruchu BRB rozroznialna od ogolnego przekroczenia budzetu'),
    ('R12-kontrakt-profil-dowolny', GP,
     [("    pr = profil_kontraktu(kg)\n    if pr is None:\n        b.append(", "    pr = profil_kontraktu(kg)\n    if False:\n        b.append(")],
     'kontrakt: profil grafiki zgodny z wersja polityki (v3 nie jest reinterpretowana)'),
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
    wynik = {'format': 'bursztyn-mutanty-gpu-profile-6s5a',
             'zrodla': {p: MA.sha(KORZEN / p) for p in (GP, SG, *MA.WYROCZNIE.values(), 'testy/fikstura_gpu_6s5a.py',
                                                         'narzedzia/brb/mutanty_gpu_adapter_6s5a.py')},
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
        rek = {'id': mid, 'plik': plik, 'wlasnosc': wl}
        brak = [a for a, _ in zm if oryg.count(a) != 1]
        if brak:
            rek.update(wynik='NIEWAZNY', powod=f'kotwica nie wystepuje dokladnie raz: {[x[:60] for x in brak]}')
            wynik['mutanty'].append(rek)
            print(mid, 'NIEWAZNY', flush=True)
            continue
        t = oryg
        for a, b in zm:
            t = t.replace(a, b)
        p.write_text(t)
        try:
            rek['wyrocznie'] = {w: MA.wyrocznia(L, w, wy / f'{mid}-{w}.log') for w in MA.WYROCZNIE}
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
