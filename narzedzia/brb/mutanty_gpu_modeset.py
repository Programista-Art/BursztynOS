#!/usr/bin/env python3
"""6-S.5a-GPU-MODESET-R: ukierunkowana kampania mutacyjna poprawki tozsamosci zasobu w transakcji modesetu VirtIO-GPU.

Mutowany jest wylacznie sterowniki/virtio/virtio_gpu.cpp - w KOPII w katalogu wyniku (repozytorium nie jest
modyfikowane). Pozostale jednostki test-virtio-pci (komenda celu Makefile test-virtio-pci, g++-13, ASan/UBSan) sa
kompilowane raz. Wyrocznia: przypadki test_gpu_modeset_r_* i test_gpu_safe_* (procedura dzielona: kazdy RUN_TEST
w osobnym procesie, BURSZTYN_HOST_TEST_DOKLADNIE). Mutant WYKRYTY = co najmniej jeden przypadek z rc != 0.
Przebieg bazowy (kopia bez mutacji) musi przejsc w calosci, inaczej kampania jest przerywana.

Uzycie (z korzenia repozytorium):
  mutanty_gpu_modeset.py kampania <katalog_wyniku>
"""
import hashlib, json, os, pathlib, re, subprocess, sys, time

GPU = 'sterowniki/virtio/virtio_gpu.cpp'
HI = ('-I. -Isterowniki/pci -Isterowniki/virtio -Isterowniki/magazyn -Isterowniki/siec -Isterowniki/wejscie '
      '-Isterowniki/czas -Isterowniki/platforma -Isterowniki/grafika -Isterowniki -Ijadro/arch -Ijadro/mm -Ijadro/fs '
      '-Ijadro/bws -Ijadro/gui -Ijadro/siec -Ijadro/aktualizacja -Ijadro/diag -Ijadro/rdzen').split()
FL = ['-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Wpedantic', '-iquote', 'sterowniki/virtio', *HI,
      '-DBURSZTYN_VIRTIO_HOST_TEST', '-DBURSZTYN_PMM_HOST_TEST', '-DBURSZTYN_DMA_HOST_TEST',
      '-fsanitize=address,undefined', '-pthread']
WSPOLNE = ['sterowniki/pci/pci.cpp', 'jadro/mm/pmm.cpp', 'sterowniki/dma.cpp', 'sterowniki/virtio/virtio_pci.cpp',
           'sterowniki/virtio/virtqueue.cpp', 'sterowniki/virtio/virtio_rng.cpp', 'sterowniki/virtio/virtio_blk.cpp',
           'sterowniki/siec/network_device.cpp', 'sterowniki/virtio/virtio_net.cpp', 'sterowniki/wejscie/input_device.cpp',
           'sterowniki/virtio/virtio_input.cpp', 'sterowniki/usb/usb_hid.cpp', 'sterowniki/wejscie/klawiatura.cpp',
           'testy/test_virtio_pci.cpp']
WZORZEC = r'^test_gpu_(modeset_r|safe)_'

REWAL = ('        if(drv->resource_id==przywracany&&drv->resource_created&&drv->backing_attached&&drv->fb_vaddr&&\n'
         '           drv->scanout_set&&!drv->initial_scanout_pending&&drv->fb_width==width&&drv->fb_height==height){\n'
         '            gpu_klog("[VIRTIO-GPU] Modeset: zadanie spelnia przywrocony zasob po wycofaniu (bez nowego zasobu).");\n'
         '            return true;\n'
         '        }\n')
MUTANTY = [
    ('MR1-nieaktualny-identyfikator-po-wycofaniu', 'identyfikator nowego zasobu wyznaczony przed wycofaniem (z tozsamosci B)',
     [('    const uint32_t przywracany=drv->old_resource_id;',
       '    const uint32_t przywracany=drv->old_resource_id; const uint32_t id_przed=(drv->resource_id == 1) ? 2 : 1;'),
      ('    uint32_t new_res_id = (drv->resource_id == 1) ? 2 : 1;\n', '    uint32_t new_res_id = id_przed;\n')]),
    ('MR2-pominiety-wymagany-CREATE', 'CREATE nowego zasobu pominiety (wynik create_2d nieuzywany do decyzji)',
     [('    if (!virtio_gpu_cmd_resource_create_2d(drv, new_res_id, FORMAT, width, height)) {',
       '    if (false && !virtio_gpu_cmd_resource_create_2d(drv, new_res_id, FORMAT, width, height)) {')]),
    ('MR3-rowne-wymiary-jako-tozsamosc', 'create_2d pomija CREATE dla dowolnego id, gdy wymiary rowne aktywnemu (stan bazowy)',
     [('    if(drv->resource_id==resource_id&&drv->resource_created&&drv->fb_vaddr&&drv->fb_width==width&&drv->fb_height==height)',
       '    if(drv->resource_id&&drv->fb_vaddr&&drv->fb_width==width&&drv->fb_height==height)')]),
    ('MR3b-rewalidacja-bez-tozsamosci', 'ponowna ocena po wycofaniu bez porownania tozsamosci przywroconego zasobu',
     [('        if(drv->resource_id==przywracany&&drv->resource_created&&', '        if(drv->resource_created&&')]),
    ('MR4-ATTACH-po-nieudanym-CREATE', 'po nieudanym CREATE transakcja kontynuowana (alokacja i ATTACH)',
     [('        gpu_klog("[VIRTIO-GPU] BLAD: resource_create_2d failed!");\n        gpu_heap_free(entries);\n'
       '        gpu_heap_free(frames);\n        return false;\n',
       '        gpu_klog("[VIRTIO-GPU] BLAD: resource_create_2d failed!");\n')]),
    ('MR5-kontynuacja-po-nierozstrzygnietym-wycofaniu', 'wynik wycofania w kroku 0 ignorowany',
     [('        if(!virtio_gpu_rollback_modeset(drv))return false;\n', '        (void)virtio_gpu_rollback_modeset(drv);\n')]),
    ('MR6-brak-ponownej-oceny-po-wycofaniu', 'usuniecie ponownej oceny stanu po wycofaniu (zbedny CREATE/ATTACH)',
     [(REWAL, '')]),
]


def sha(p):
    return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()


def lista_testow():
    s = pathlib.Path('testy/test_virtio_pci.cpp').read_text()
    return [t for t in re.findall(r'RUN_TEST\((\w+)\);', s[s.index('int main()'):]) if re.match(WZORZEC, t)]


def kampania(wyj):
    wyj = pathlib.Path(wyj).resolve()
    wyj.mkdir(parents=True, exist_ok=False)
    obj = wyj / 'obj'; obj.mkdir()
    zr = {p: sha(p) for p in [GPU, *WSPOLNE, 'testy/test_gpu_safe.inc', 'testy/gpu_wyrocznia_backingu.h',
                              'sterowniki/virtio/virtio_gpu.h']}
    log = open(wyj / 'kompilacja-wspolna.log', 'w')
    obiekty = []
    for s in WSPOLNE:
        o = obj / (s.replace('/', '_') + '.o'); obiekty.append(str(o))
        r = subprocess.run(['g++-13', *FL, '-c', s, '-o', str(o)], stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        if r.returncode: sys.exit(f'kompilacja wspolna nieudana: {s}')
    log.close()
    testy = lista_testow()
    oryginal = pathlib.Path(GPU).read_text()

    def zbuduj_i_uruchom(nazwa, tekst):
        d = wyj / nazwa; d.mkdir()
        (d / 'virtio_gpu.cpp').write_text(tekst)
        with open(d / 'budowa.log', 'w') as f:
            r = subprocess.run(['g++-13', *FL, str(d / 'virtio_gpu.cpp'), *obiekty, '-o', str(d / 'test-virtio-pci')],
                               stdout=f, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        if r.returncode: return {'budowa': r.returncode, 'przypadki': {}}
        przyp = {}
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1', UBSAN_OPTIONS='halt_on_error=1')
        with open(d / 'testy.log', 'w') as f:
            for t in testy:
                e = dict(env, BURSZTYN_HOST_TEST_DOKLADNIE=t)
                w = subprocess.run([str(d / 'test-virtio-pci')], env=e, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   stdin=subprocess.DEVNULL, timeout=600)
                out = w.stdout.decode(errors='replace')
                przyp[t] = w.returncode
                if w.returncode:
                    f.write(f'=== {t} rc={w.returncode}\n' + '\n'.join(l for l in out.splitlines()
                            if re.search(r'FAIL|SLAD|STAN|Sanitizer|runtime error', l))[:4000] + '\n')
        (d / 'test-virtio-pci').unlink()
        return {'budowa': 0, 'przypadki': przyp}

    t0 = time.time()
    baza = zbuduj_i_uruchom('baza', oryginal)
    wynik = {'zrodla': zr, 'testy': len(testy), 'baza': {'budowa': baza['budowa'],
             'niezdane': sorted(k for k, v in baza['przypadki'].items() if v)}, 'mutanty': []}
    if baza['budowa'] or not baza['przypadki'] or any(baza['przypadki'].values()):
        wynik['blad'] = 'przebieg bazowy nie przeszedl'
        (wyj / 'wynik.json').write_text(json.dumps(wynik, indent=1, ensure_ascii=False)); sys.exit(1)
    for mid, opis, zmiany in MUTANTY:
        tekst, ok = oryginal, True
        for stary, nowy in zmiany:
            if tekst.count(stary) != 1: ok = False; break
            tekst = tekst.replace(stary, nowy, 1)
        if not ok:
            wynik['mutanty'].append({'id': mid, 'opis': opis, 'wynik': 'NIEWAZNY', 'powod': 'kotwica nie wystepuje dokladnie raz'})
            print(mid, 'NIEWAZNY', flush=True); continue
        w = zbuduj_i_uruchom(mid, tekst)
        stan = 'NIEWAZNY' if w['budowa'] else ('WYKRYTY' if any(w['przypadki'].values()) else 'PRZEZYL')
        wynik['mutanty'].append({'id': mid, 'opis': opis, 'wynik': stan,
                                 'wykryly': sorted(k for k, v in w['przypadki'].items() if v),
                                 'sha_mutanta': sha(wyj / mid / 'virtio_gpu.cpp')})
        print(mid, stan, flush=True)
    if sha(GPU) != zr[GPU]: sys.exit('INTEGRALNOSC: virtio_gpu.cpp w repozytorium zmieniony w trakcie kampanii')
    wynik['czas_s'] = round(time.time() - t0)
    wynik['podsumowanie'] = {s: sum(m['wynik'] == s for m in wynik['mutanty']) for s in ('WYKRYTY', 'PRZEZYL', 'NIEWAZNY')}
    (wyj / 'wynik.json').write_text(json.dumps(wynik, indent=1, ensure_ascii=False))
    for o in obiekty: os.unlink(o)
    print('PODSUMOWANIE', wynik['podsumowanie'])


if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == 'kampania': kampania(a[1])
    else: print(__doc__); sys.exit(64)
