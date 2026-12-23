#!/usr/bin/env python3
"""Mutacje ścieżki G4 w izolowanych kopiach sterownika. Uruchamiać wewnątrz chronionego uruchamiacza hosta."""
import argparse
import hashlib
import json
import os
import pathlib
import subprocess

KORZEN = pathlib.Path(__file__).resolve().parents[2]
STEROWNIK = 'sterowniki/virtio/virtio_gpu.cpp'
TEST = 'testy/test_virtio_pci.cpp'
DETACH = ('const bool dostep_zakonczony =\n'
          '            virtio_gpu_backing_detach_fence_locked(drv, new_res_id) == GpuWynikKomendy::POTWIERDZONA;')
SCANOUT = 'if (!defer_scanout && !virtio_gpu_cmd_set_scanout(drv, drv->scanout_id, new_res_id, 0, 0, width, height)) {'
MUTANTY = {
    'M1-ignoruj-odmowe': (SCANOUT, SCANOUT.replace('height)) {', 'height) && false) {'), 'test_gpu_g4_odmowa_scanout'),
    'M2-zwolnij-bez-potwierdzenia': (DETACH, 'const bool dostep_zakonczony =\n'
        '            (virtio_gpu_backing_detach_fence_locked(drv, new_res_id), true);', 'test_gpu_g4_scanout_bez_odpowiedzi'),
    'M3-dopuszczaj-retencje': ('if (drv->old_resource_id != 0 || drv->backing_zatrzymanych > 0) {',
        'if (drv->old_resource_id != 0) {', 'test_gpu_g4_retencja_blokuje_id'),
    'M4-pomin-detach': (DETACH, 'const bool dostep_zakonczony = true;', 'test_gpu_g4_odmowa_scanout'),
}


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def kompiluj(f, wejscie, wyjscie, log):
    with log.open('x') as out:
        subprocess.run([f['kompilator'], *f['flagi'], '-c', str(wejscie), '-o', str(wyjscie)],
                       cwd=KORZEN, stdout=out, stderr=subprocess.STDOUT, check=True)


def main():
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('--host', required=True, type=pathlib.Path, help='Katalog dzielonej kompilacji test-virtio-pci')
    a.add_argument('--wyjscie', required=True, type=pathlib.Path)
    o = a.parse_args()
    host, kat = o.host.resolve(), o.wyjscie.resolve()
    kat.mkdir(exist_ok=False)
    f = json.loads((host / 'flagi.json').read_text())
    if f['kompilator'] != 'g++-13' or '-fsanitize=address,undefined' not in f['flagi']:
        raise ValueError('Wymagany kontrakt kompilacji hosta GCC 13 / ASan / UBSan')
    src = (KORZEN / STEROWNIK).read_text()
    if src.encode() != subprocess.check_output(['git', 'show', f'HEAD:{STEROWNIK}'], cwd=KORZEN):
        raise ValueError('Sterownik różni się od zatwierdzonego źródła')
    testobj = kat / 'test.o'
    kompiluj(f, KORZEN / TEST, testobj, kat / 'kompilacja-testu.log')
    dane = {'zrodla': {n: sha(KORZEN / n) for n in (STEROWNIK, TEST, 'testy/test_gpu_g4.inc', 'testy/gpu_wyrocznia_backingu.h')},
            'flagi_sha256': sha(host / 'flagi.json'), 'obiekty_bazowe': {str(p.name): sha(p) for p in (host / 'obj').glob('*.o')},
            'obiekt_testu_sha256': sha(testobj), 'mutanty': []}
    for nazwa, (stary, nowy, przypadek) in MUTANTY.items():
        if src.count(stary) != 1:
            raise ValueError(f'{nazwa}: wymagana jedna kotwica')
        d = kat / nazwa
        d.mkdir()
        cpp, obj, exe = d / 'virtio_gpu.cpp', d / 'virtio_gpu.o', d / 'test'
        cpp.write_text(src.replace(stary, nowy, 1))
        kompiluj(f, cpp, obj, d / 'kompilacja.log')
        obiekty = [str(obj if z == STEROWNIK else testobj if z == TEST else host / 'obj' / (z.replace('/', '_')[:-4] + '.o'))
                   for z in f['zrodla']]
        subprocess.run([f['kompilator'], '-fsanitize=address,undefined', '-pthread', *obiekty, '-o', str(exe)],
                       cwd=KORZEN, check=True)
        env = dict(os.environ, BURSZTYN_HOST_TEST_DOKLADNIE=przypadek, ASAN_OPTIONS='detect_leaks=0', UBSAN_OPTIONS='halt_on_error=1')
        r = subprocess.run([str(exe)], cwd=KORZEN, env=env, capture_output=True, text=True, timeout=60)
        log = r.stdout + r.stderr
        (d / 'wynik.log').write_text(log)
        wykryty = r.returncode != 0 and '[FAIL]' in log
        wpis = dict(mutant=nazwa, test=przypadek, kod=r.returncode, wynik='WYKRYTY' if wykryty else 'NIEWYKRYTY', sha256=sha(cpp))
        dane['mutanty'].append(wpis)
        print(json.dumps(wpis, ensure_ascii=False), flush=True)
    (kat / 'wyniki.json').write_text(json.dumps(dane, indent=2, ensure_ascii=False) + '\n')
    return 0 if all(x['wynik'] == 'WYKRYTY' for x in dane['mutanty']) else 1


if __name__ == '__main__':
    raise SystemExit(main())
