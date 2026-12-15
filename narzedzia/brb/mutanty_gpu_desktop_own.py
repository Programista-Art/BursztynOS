#!/usr/bin/env python3
"""6-S.5a-GPU-DESKTOP-OWN-R: ukierunkowana kampania mutacyjna poprawki czasu zycia backbuffera pulpitu.

Kazdy mutant to jedna zamiana tekstu w LUSTRZE drzewa zrodel (repozytorium nie jest modyfikowane). Wyrocznia:
testy/test_6s5a_gpu_desktop_own_host.cpp (produkcyjne ekran.cpp, grafika.cpp, skladacz_obrazu.cpp, virtio_gpu.cpp;
ASan/UBSan). Mutant WYKRYTY = co najmniej jeden przypadek FAIL. Po kazdym mutancie plik jest przywracany i
porownywany ze skrotem z chwili utworzenia lustra.

Uzycie:
  mutanty_gpu_desktop_own.py lustro <korzen_repo> <katalog_lustra>          (kopiowanie: osobne obciazenie)
  mutanty_gpu_desktop_own.py kampania <katalog_lustra> <katalog_obj_wzorcowy> <katalog_wyniku>
"""
import hashlib, json, os, pathlib, shutil, subprocess, sys, time

KATALOGI = ['jadro', 'sterowniki', 'testy', 'bursztyn_ui', 'biblioteki', 'czcionki', 'ikonki', 'dane', 'programy', 'obrazy']
TEST = 'testy/test_6s5a_gpu_desktop_own_host.cpp'
G, E = 'sterowniki/grafika/grafika.cpp', 'jadro/gui/ekran.cpp'
OCHRONA = ('        if(drv->old_resource_id&&drv->initial_scanout_pending&&!drv->old_scanout_pending){\n'
           '            PrzeniesNaEkran();\n'
           '            if(drv->initial_scanout_pending){\n'
           '                SerialLog("[GRAFIKA] Zmiana trybu odrzucona: aktywny bufor VirtIO-GPU nieopublikowany.\\n");\n'
           '                return false;\n'
           '            }\n'
           '        }\n')
MUTANTY = [
    ('M1-brak-przejscia-wlasnosci-przed-zwolnieniem', 'usuniecie ochrony: krok 0 sterownika zwalnia pozyczony backing',
     G, OCHRONA, ''),
    ('M2-wynik-publikacji-ignorowany', 'publikacja bez sprawdzenia, czy scanout zostal potwierdzony',
     G, '            if(drv->initial_scanout_pending){\n                SerialLog("[GRAFIKA] Zmiana',
        '            if(false){\n                SerialLog("[GRAFIKA] Zmiana'),
    ('M3-bezposredni-rollback-w-ekranie', 'przywrocenie wywolania virtio_gpu_rollback_modeset w galezi bledu ekran.cpp',
     E, '    if(fizyczna&&!grafika_zmien_sprzet(t)){\n',
        '    if(fizyczna&&!grafika_zmien_sprzet(t)){\n        if(grafika_mozliwosci_ekranu().backend==EKRAN_VIRTIO_GPU){\n'
        '            VirtioGpuDriver* gdrv = virtio_gpu_get_driver(0);\n            if(gdrv) virtio_gpu_rollback_modeset(gdrv);\n        }\n'),
    ('M4-oslabiony-predykat', 'predykat ochrony bez warunku old_scanout_pending (rozbiezny z krokiem 0)',
     G, 'if(drv->old_resource_id&&drv->initial_scanout_pending&&!drv->old_scanout_pending){\n            PrzeniesNaEkran();',
        'if(drv->old_resource_id&&drv->initial_scanout_pending){\n            PrzeniesNaEkran();'),
    ('M5-publikacja-nieaktualnego-pozyczonego-wskaznika', 'grafika_wymien_stan nie odczytuje aktualnego fb_vaddr sterownika',
     G, '    if(backbuffer_pozyczony){auto* drv=virtio_gpu_get_driver(0);backbuffer=drv?static_cast<uint8_t*>(drv->fb_vaddr):nullptr;}\n', ''),
    ('M6-pozyczony-traktowany-jako-wlasny', 'grafika_zwolnij_stan zwalnia pozyczony backing sterownika',
     G, '    if(!s->backbuffer_pozyczony)bufor_grafiki_zwolnij(s->backbuffer);\n', '    bufor_grafiki_zwolnij(s->backbuffer);\n'),
    ('M7-odblokowanie-przed-przywroceniem', 'odblokuj_ekran przed przywroceniem stanu w galezi bledu',
     E, '        const bool restored=grafika_zmien_sprzet(tx.stary.tryb);\n        skladacz_zakoncz_zmiane_ekranu(&tx.warstwy,false);\n        odblokuj_ekran();\n',
        '        odblokuj_ekran();\n        const bool restored=grafika_zmien_sprzet(tx.stary.tryb);\n        skladacz_zakoncz_zmiane_ekranu(&tx.warstwy,false);\n'),
    ('M8-odmowa-bez-proby-publikacji', 'odmowa zmiany trybu bez proby publikacji (regresja udanych zmian)',
     G, '            PrzeniesNaEkran();\n            if(drv->initial_scanout_pending){', '            if(drv->initial_scanout_pending){'),
]

def sha(p):
    return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()

def lustro(korzen, cel):
    korzen, cel = pathlib.Path(korzen).resolve(), pathlib.Path(cel).resolve()
    if cel.exists(): sys.exit(f'lustro istnieje: {cel}')
    cel.mkdir(parents=True)
    for k in KATALOGI: shutil.copytree(korzen / k, cel / k, symlinks=True)
    for p in (G, E, TEST, 'sterowniki/virtio/virtio_gpu.cpp', 'jadro/gui/skladacz_obrazu.cpp'):
        if sha(korzen / p) != sha(cel / p): sys.exit(f'lustro rozne od drzewa: {p}')
    (cel.parent / (cel.name + '.sha256')).write_text(''.join(f'{sha(cel / p)}  {p}\n' for p in (G, E, TEST)))
    print('LUSTRO OK', cel)

def kampania(lus, obj_wzor, wyj):
    lus, wyj = pathlib.Path(lus).resolve(), pathlib.Path(wyj).resolve()
    skrypt = pathlib.Path(__file__).resolve().parents[2] / '.brb-build/6s5a-gpu-desktop-own-r/budowa/zbuduj_test.sh'
    wyj.mkdir(parents=True, exist_ok=False)
    bud = wyj / 'budowa'; shutil.copytree(obj_wzor, bud / 'obj')   # obiekty wzorcowe (mtime zachowany)
    wzor = {p: sha(lus / p) for p in (G, E, TEST)}
    def zbuduj_i_uruchom(nazwa):
        log = wyj / f'{nazwa}.log'
        with open(log, 'w') as f:
            b = subprocess.run(['bash', str(skrypt), str(lus), str(bud)], stdout=f, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
            if b.returncode != 0: return {'budowa': b.returncode, 'przypadki': {}, 'log': log.name}
            env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
            r = subprocess.run([str(bud / 'test_6s5a_gpu_desktop_own_host')], cwd=lus, env=env, stdout=f,
                               stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, timeout=900)
        przyp = {}
        for l in log.read_text(errors='replace').splitlines():
            if l.startswith('=== WYNIK '):
                n, _, w = l[len('=== WYNIK '):].partition(': ')
                przyp[n] = w.split(' ')[0]
        return {'budowa': 0, 'kod': r.returncode, 'przypadki': przyp, 'log': log.name}
    t0 = time.time()
    baza = zbuduj_i_uruchom('baza')
    wynik = {'lustro': str(lus), 'zrodla': wzor, 'baza': baza, 'mutanty': []}
    if baza['budowa'] or not baza['przypadki'] or any(v != 'PASS' for v in baza['przypadki'].values()):
        wynik['blad'] = 'przebieg bazowy nie przeszedl'; (wyj / 'wynik.json').write_text(json.dumps(wynik, indent=1)); sys.exit(1)
    for mid, opis, plik, stary, nowy in MUTANTY:
        p = lus / plik; tekst = p.read_text()
        if tekst.count(stary) != 1:
            wynik['mutanty'].append({'id': mid, 'opis': opis, 'wynik': 'NIEWAZNY', 'powod': f'wystapienia={tekst.count(stary)}'}); continue
        p.write_text(tekst.replace(stary, nowy))
        try:
            w = zbuduj_i_uruchom(mid)
        finally:
            p.write_text(tekst)
        if sha(p) != wzor[plik]: sys.exit(f'INTEGRALNOSC: {plik} nie przywrocony')
        if w['budowa']:
            stan = 'NIEWAZNY'
        else:
            stan = 'WYKRYTY' if any(v != 'PASS' for v in w['przypadki'].values()) or w['kod'] != 0 else 'PRZEZYL'
        wynik['mutanty'].append({'id': mid, 'opis': opis, 'plik': plik, 'wynik': stan,
                                 'wykryly': sorted(k for k, v in w['przypadki'].items() if v != 'PASS'), 'log': w['log']})
        print(mid, stan, flush=True)
    for p in wzor: assert sha(lus / p) == wzor[p]
    wynik['czas_s'] = round(time.time() - t0)
    wynik['podsumowanie'] = {s: sum(m['wynik'] == s for m in wynik['mutanty']) for s in ('WYKRYTY', 'PRZEZYL', 'NIEWAZNY')}
    (wyj / 'wynik.json').write_text(json.dumps(wynik, indent=1, ensure_ascii=False))
    print('PODSUMOWANIE', wynik['podsumowanie'])

if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) == 3 and a[0] == 'lustro': lustro(a[1], a[2])
    elif len(a) == 4 and a[0] == 'kampania': kampania(a[1], a[2], a[3])
    else: print(__doc__); sys.exit(64)
