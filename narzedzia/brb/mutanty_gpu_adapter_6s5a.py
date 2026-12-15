#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-NATIVE-ADAPTER: skupiona kampania mutacyjna polityki v2 i adaptera GPU (host, sekwencyjnie, bez QEMU).

Kazdy mutant wprowadza JEDEN defekt w narzedzia/brb/gpu_natywne_6s5a.py albo narzedzia/brb/sesja_gpu_6s5a.py.
Lustro (KATALOG_WYJSCIA/lustro): kopia narzedzia/brb, narzedzia/fixtures/diag6s5a_g, testy i (do odczytu)
sterowniki/virtio/virtio_gpu.h z drzewa roboczego;
repozytorium nietkniete. Po kazdym mutancie plik lustra przywracany i porownywany skrotem z oryginalem.
Wyrocznie: A = testy/test_6s5a_gpu_native_adapter.py (integracja syntetyczna), P = testy/test_6s5a_gpu_native_prep.py.
Wykrycie: wyrocznia zakonczona porazka / bledem TESTU (linia 'Ran N tests' + FAILED). Brak 'Ran N tests' (blad
importu / skladni), TIMEOUT = NIEWAZNY (nie wykrycie). Przebieg bazowy (bez mutacji) musi przejsc obie wyrocznie.
Uzycie: mutanty_gpu_adapter_6s5a.py KATALOG_WYJSCIA
"""
import hashlib
import json
import pathlib
import re
import shutil
import subprocess
import sys
import time

KORZEN = pathlib.Path(__file__).resolve().parents[2]
GP = 'narzedzia/brb/gpu_natywne_6s5a.py'
SG = 'narzedzia/brb/sesja_gpu_6s5a.py'
WYROCZNIE = {'A': 'testy/test_6s5a_gpu_native_adapter.py', 'P': 'testy/test_6s5a_gpu_native_prep.py'}
LIMIT_S = 600
PRODUKCJA_DO_ODCZYTU = ('sterowniki/virtio/virtio_gpu.h',)   # test PREP: haki tylko przez publiczne API

# (id, plik, [(wzorzec, zamiana), ...], wlasnosc)
MUTANTY = [
    ('M1-tozsamosc-grafiki-ignorowana', GP,
     [("        inne = [x for x in pci if x[5] >> 8 == 0x03 and x not in gpu]\n", "        inne = []\n")],
     'inny kontroler grafiki (VGA / fallback) w surowym query-pci odrzuca sesje'),
    ('M2-typ-odpowiedzi-ignorowany', GP,
     [("    kl = klasa_odpowiedzi(typ)\n    if kl is None:", "    kl = przed\n    if kl is None:")],
     'klasyfikacja z SUROWEGO typu odpowiedzi; blad urzadzenia przy twierdzeniu sukcesu = sprzecznosc'),
    ('M3-fence-id-ignorowany', GP,
     [("    if not flagi & FLAG_FENCE or z['d'] != z['b']:\n        return 3\n    return kl",
       "    if not flagi & FLAG_FENCE:\n        return 3\n    return kl")],
     'fence_id odpowiedzi musi byc rowny wyslanemu'),
    ('M4-przedwczesne-zwolnienie', GP,
     [("                uzas = (potw_detach.get(rid, -1) > ostatni_attach.get(rid, 0)) or \\\n",
       "                uzas = True or (potw_detach.get(rid, -1) > ostatni_attach.get(rid, 0)) or \\\n")],
     'rozstrzygniecie jako niedostepne tylko po potwierdzonym DETACH z fence albo potwierdzonym resecie'),
    ('M5-obejscie-potwierdzenia-resetu', GP,
     [("        elif r == ZD['RESET_POTWIERDZONY']:\n            reset_potw = s",
       "        elif r in (ZD['RESET_POTWIERDZONY'], ZD['RESET_NIEPOTWIERDZONY'], ZD['RESET_ZADANIE']):\n"
       "            reset_potw = s"),
      ("    k.w(not zn, f'{P}: brak RESET_NIEPOTWIERDZONY", "    k.w(True, f'{P}: brak RESET_NIEPOTWIERDZONY")],
     'zadanie resetu / reset niepotwierdzony nie autoryzuje zwolnienia pamieci DMA'),
    ('M6-bledny-odczyt-bitmapy-pmm', GP,
     [("    zarz, wol = d.bit_count(), (m & d).bit_count()", "    zarz, wol = d.bit_count(), m.bit_count()")],
     'wolne = popcount(alokacja AND dostepnosc); wolne poza zarzadzanymi wykrywane'),
    ('M7-obejscie-kontekstu', GP,
     [("                if kontekst:\n                    ocen_kontekst(", "                if False:\n                    ocen_kontekst(")],
     'kontekst kazdej obserwacji (zatrzymanie, IF/CPL, sciezka A/B, K4/K5) oceniany niezaleznie od adaptera'),
    ('M8-promocja-syntetycznej-do-natywnej', GP,
     [("    sukces = 'AKCEPTACJA-NATYWNA' if tryb == 'natywny' else 'AKCEPTACJA-TESTOWA'",
       "    sukces = 'AKCEPTACJA-NATYWNA'")],
     'SYNTHETIC PASS IS NOT NATIVE PASS: tryb syntetyczny daje co najwyzej AKCEPTACJA-TESTOWA'),
    ('M9-dossier-syntetyczne-jako-natywne', GP,
     [("        k.w(td == 'natywny' if td in TRYBY else None, f'dossier natywne",
       "        k.w(True, f'dossier natywne")],
     'decyzja natywna wymaga dossier natywnego z adaptera'),
    ('M10-adapter-bez-stop', SG,
     [("        qmp.polecenie('stop')\n        ok, o['status_po_stop']", "        ok, o['status_po_stop']")],
     'adapter zatrzymuje VM przed odczytem (surowe query-status paused)'),
    ('M11-adapter-rejestry-po-z-kopii', SG,
     [("        o['rejestry_surowe_po'] = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'})"
       ".get('return', '')", "        o['rejestry_surowe_po'] = surowe")],
     'stan nieruchomy liczony z drugiego, niezaleznego odczytu rejestrow (kontrola: mutant rownowazny w atrapie '
     'nieruchomej - oczekiwane PRZEZYL, dokumentuje granice wyroczni)'),
]


def sha(p):
    return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()


def lustro(wy):
    L = wy / 'lustro'
    if L.exists():
        raise SystemExit(f'{L} istnieje')
    for rel in ('narzedzia/brb', 'narzedzia/fixtures/diag6s5a_g', 'testy'):
        shutil.copytree(KORZEN / rel, L / rel, symlinks=True,
                        ignore=shutil.ignore_patterns('__pycache__', '*.pyc', '*.o', '*.elf'))
    for rel in PRODUKCJA_DO_ODCZYTU:
        (L / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(KORZEN / rel, L / rel)
    return L


def wyrocznia(L, w, log):
    t0 = time.monotonic()
    try:
        r = subprocess.run([sys.executable, '-I', str(L / WYROCZNIE[w])], capture_output=True, text=True, timeout=LIMIT_S,
                           cwd=str(L))
    except subprocess.TimeoutExpired:
        return 'TIMEOUT', round(time.monotonic() - t0, 1)
    out = r.stdout + r.stderr
    log.write_text(out)
    m = re.search(r'^Ran (\d+) tests', out, re.M)
    if not m:
        return 'NIEWAZNY', round(time.monotonic() - t0, 1)
    if r.returncode == 0 and re.search(r'^OK', out, re.M):
        return 'PRZESZLA', round(time.monotonic() - t0, 1)
    if re.search(r'^FAILED \(', out, re.M):
        nazwy = sorted(set(re.findall(r'^(?:FAIL|ERROR): (\S+)', out, re.M)))
        return ('WYKRYTY', nazwy), round(time.monotonic() - t0, 1)
    return 'NIEWAZNY', round(time.monotonic() - t0, 1)


def main():
    if len(sys.argv) != 2 or sys.argv[1].startswith('-'):
        print(__doc__)
        return 64
    wy = pathlib.Path(sys.argv[1]).resolve()
    wy.mkdir(parents=True, exist_ok=False)
    L = lustro(wy)
    if any(sha(L / p) != sha(KORZEN / p) for p in (GP, SG)):
        raise SystemExit('lustro != drzewo w chwili kopii')
    wynik = {'format': 'bursztyn-mutanty-gpu-adapter-6s5a', 'zrodla': {p: sha(KORZEN / p) for p in (GP, SG, *WYROCZNIE.values(),
                                                                                                    'testy/fikstura_gpu_6s5a.py')},
             'baza': {}, 'mutanty': []}
    for w in WYROCZNIE:
        wynik['baza'][w] = wyrocznia(L, w, wy / f'baza-{w}.log')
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
            continue
        for a, b in zm:
            t = t.replace(a, b)
        p.write_text(t)
        try:
            rek['wyrocznie'] = {}
            for w in WYROCZNIE:
                rek['wyrocznie'][w] = wyrocznia(L, w, wy / f'{mid}-{w}.log')
        finally:
            p.write_text(oryg)
        if sha(p) != wynik['zrodla'][plik]:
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
