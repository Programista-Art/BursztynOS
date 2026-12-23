#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-PROFILE-AUD-R: ukierunkowana kampania mutacyjna wczesnej tozsamosci QMP (polityka v5,
gpu-adapter-3). Host, sekwencyjnie, bez QEMU.

Infrastruktura bez zmian: lustro, wyrocznia i skrot z mutanty_gpu_adapter_6s5a (repozytorium nietkniete; po kazdym
mutancie plik lustra przywracany i porownywany skrotem). Jedna wyrocznia: A = testy/test_6s5a_gpu_profile_aud_r.py.
Kryteria WYKRYTY / PRZEZYL / NIEWAZNY jak w kampanii ADAPTER. Kampanie ADAPTER, FINAL i PROFILE-R NIE sa powtarzane
ani modyfikowane.
Uzycie: mutanty_gpu_profile_aud_r_6s5a.py KATALOG_WYJSCIA
"""
import json
import pathlib
import shutil
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import mutanty_gpu_adapter_6s5a as MA  # noqa: E402

KORZEN, GP, SG = MA.KORZEN, MA.GP, MA.SG
MA.WYROCZNIE = {'A': 'testy/test_6s5a_gpu_profile_aud_r.py'}

MUTANTY = [
    ('A1-wczesny-bdf-ignorowany', GP,
     [("        k.w(wczesna[:5] == sd, ", "        k.w(True, "),
      ("        k.w(gj == [wczesna] if gj is not None else None,", "        k.w(True if gj is not None else None,")],
     'v5: wczesny BDF (znormalizowana tozsamosc) == sterownik goscia == 7 obserwacji'),
    ('A2-wczesna-tozsamosc-virtio-ignorowana', GP,
     [("                k.w(all(s == pr['sciezka_virtio'] for s in sc), ", "                k.w(True, ")],
     'v5: wczesny backend virtio-gpu jest urzadzeniem qdev gpu0'),
    ('A3-brak-virtio-akceptowany', GP,
     [("                k.w(None, f'{P}: x-query-virtio: brak wymaganego backendu virtio-gpu')",
       "                pass"),
      ("        k.w(None, f'{P}: {nazwa}: blad QMP {str(odp.get(\"error\"))[:120]}')\n        return None",
       "        return None")],
     'v5: brak / blad wczesnego x-query-virtio = NIEKOMPLETNE'),
    ('A4-sprzeczny-backend-akceptowany', GP,
     [("        k.w(sj == [pr['sciezka_virtio']] if sj is not None else None,", "        k.w(True if sj is not None else None,"),
      ("                k.w(all(s == pr['sciezka_virtio'] for s in sc), ", "                k.w(sc[0] == pr['sciezka_virtio'], ")],
     'v5: backend innego urzadzenia (wczesny lub w obserwacji) = ODRZUCONE'),
    ('A5-duplikaty-gpu-akceptowane', GP,
     [("                k.w(len(sc) == 1, ", "                k.w(True, "),
      ("            k.w(len(g) == 1 if g else False, ", "            k.w(True, "),
      ("            if len(g) == 1:\n                wczesna = g[0]", "            if g:\n                wczesna = g[0]")],
     'v5: dokladnie jedno virtio-gpu (PCI i backend VirtIO); duplikat / niejednoznacznosc = ODRZUCONE'),
    ('A6-wczesny-driver-ok-wymagany', GP,
     [("            k.w(st.get('device-id') == VIRTIO_ID_GPU and st.get('broken') is False,",
       "            k.w(st.get('device-id') == VIRTIO_ID_GPU and st.get('broken') is False and "
       "'VIRTIO_CONFIG_S_DRIVER_OK' in str(st.get('statuses')),")],
     'v5: wczesny status VirtIO NIE wymaga DRIVER_OK'),
    ('A7-strukturalnie-niepoprawne-jako-brak', GP,
     [("            k.w(False, f'{P}: query-pci: odpowiedz niezgodna ze schematem PciInfo (fail closed)')",
       "            k.w(None, f'{P}: query-pci: odpowiedz niezgodna ze schematem PciInfo (fail closed)')"),
      ("            k.w(False, f'{P}: x-query-virtio: odpowiedz niezgodna ze schematem VirtioInfo (fail closed)')",
       "            k.w(None, f'{P}: x-query-virtio: odpowiedz niezgodna ze schematem VirtioInfo (fail closed)')"),
      ("        k.w(False, f'{P}: {nazwa}: zapis wczesnego zbioru strukturalnie", "        k.w(None, f'{P}: {nazwa}: zapis wczesnego zbioru strukturalnie")],
     'v5: strukturalnie niepoprawne wczesne dowody = fail closed (ODRZUCONE)'),
    ('A8-v5-oceniana-jak-v4', GP,
     [("        if v5:\n            ocen_profil_v5(k, dw, d, zd)", "        if v5:\n            ocen_profil_v4(k, dw, d)")],
     'v5 nie jest oceniana semantyka v4 (wczesne query-pci bez BDF, bez x-query-virtio)'),
    ('A9-kontekst-com1-opcjonalny', GP,
     [("        k.w(None, f'{P}: diagnostyczny kontekst COM1 wczesnego zbioru (schemat gpu-adapter-3)')", "        pass")],
     'v5: diagnostyczny kontekst COM1 (schemat gpu-adapter-3) wymagany jako dowod, bez wplywu na tozsamosc'),
    ('A10-znacznik-jadra-uniewaznia', GP,
     [("    if isinstance(kx, dict) and isinstance(kx.get('przed'), dict) and isinstance(kx.get('po'), dict):",
       "    if isinstance(kx, dict) and isinstance(kx.get('przed'), dict) and kx['przed'].get('znacznik_jadra'):\n"
       "        k.w(False, f'{P}: znacznik jadra obecny przed wczesnym zbiorem')\n"
       "    if isinstance(kx, dict) and isinstance(kx.get('przed'), dict) and isinstance(kx.get('po'), dict):")],
     'v5: obecny znacznik jadra NIE uniewaznia poprawnej tozsamosci'),
    ('A11-v4-zatwierdzona-dozwolona', GP,
     [("    if kg.get('polityka') == POLITYKA_V4 and kg.get('status') == 'ZATWIERDZONY':", "    if False:")],
     'kontrakt wykonawczy wymaga v5 (v4 zastapiona przed wykonaniem)'),
    ('A12-adapter-bez-kontekstu', SG,
     [("        przed = stan_com1(czytaj(), zegar) if wersja == GN.ADAPTER_V5 else None", "        przed = None")],
     'adapter gpu-adapter-3: zapis diagnostycznego kontekstu COM1 wokol wczesnego zbioru'),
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
    wynik = {'format': 'bursztyn-mutanty-gpu-profile-aud-r-6s5a',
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
