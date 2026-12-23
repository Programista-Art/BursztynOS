#!/usr/bin/env python3
"""Odtwarzalna, ograniczona zasobowo procedura `make test-virtio-pci` w krokach (6-S.5a-KVM3-V6, zastepuje skrypty
krok_r.sh / buduj.sh / wykonaj_osobno.sh z nieskomitowanych katalogow dowodow VIRTIO-R i GPU-SAFE).

Flagi NIE sa wpisane recznie: sa wyprowadzane z receptury Makefile (`make -n -s test-virtio-pci`), z zamiana kompilatora
na g++-13 (dyrektywa). Sanityzery ASan + UBSan pozostaja dokladnie jak w Makefile (brak = blad). Zachowanie sterownikow
nie jest zmieniane - procedura tylko kompiluje i uruchamia istniejacy test hosta.

Podkomendy:
  uruchom --katalog KAT [--limit S]   pelna procedura; KAZDY krok jako osobne obciazenie chronionego uruchamiacza
                                      (MemoryHigh 768M, MemoryMax 1G, MemorySwapMax 0), sekwencyjnie:
                                      kompilacja kazdej jednostki -> linkowanie -> skan instrukcji uprzywilejowanych ->
                                      wykonanie (kazdy RUN_TEST w osobnym procesie, kolejnosc z main, ASAN detect_leaks=1).
                                      KAT nie moze istniec (dowody nie sa nadpisywane). Wynik: KAT/podsumowanie.json.
  kompiluj --flagi F.json --obj D --zrodlo S     (wewnetrzne: jeden krok w uruchamiaczu)
  linkuj --flagi F.json --obj D --wyjscie B
  wykonaj --bin B --wyjscie T.tsv
Liczby raportowane osobno: przypadki w main, WYKONANE (>= 1 [RUN]), PASS, FAIL, rc != 0 oraz WARUNKOWE NIEWYKONANE
(rc 0, zero [RUN] - przypadek zalezny od flagi kompilacji). Kod 0 wylacznie gdy wszystkie kroki rc 0, skan 0, FAIL 0.
"""
import argparse
import json
import os
import pathlib
import re
import shlex
import subprocess
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[2]
URUCHAMIACZ = KORZEN / 'narzedzia/brb/uruchom_obciazenie.py'
SKAN = KORZEN / 'narzedzia/skan_instrukcji_uprzywilejowanych.py'
TEST = KORZEN / 'testy/test_virtio_pci.cpp'
KOMPILATOR = 'g++-13'
WYMAGANE_FLAGI = ('-fsanitize=address,undefined', '-DBURSZTYN_VIRTIO_HOST_TEST', '-DBURSZTYN_PMM_HOST_TEST',
                  '-DBURSZTYN_DMA_HOST_TEST')


def receptura():
    """Polecenie kompilacji z Makefile -> (flagi, zrodla). Blad, gdy brak dokladnie jednej linii lub sanityzerow."""
    out = subprocess.run(['make', '-n', '-s', 'test-virtio-pci'], cwd=KORZEN, capture_output=True, text=True, timeout=120)
    linie = [x for x in out.stdout.splitlines() if 'testy/test_virtio_pci.cpp' in x and ' -o ' in x]
    if out.returncode or len(linie) != 1:
        raise SystemExit(f'receptura Makefile: kod {out.returncode}, linii kompilacji {len(linie)}')
    t = shlex.split(linie[0])
    if not t or not t[0].endswith('g++'):
        raise SystemExit(f'receptura: nieoczekiwany kompilator {t[:1]}')
    i = t.index('-o')
    reszta = t[1:i] + t[i + 2:]
    zrodla = [x for x in reszta if x.endswith('.cpp')]
    flagi = [x for x in reszta if not x.endswith('.cpp')]
    braki = [f for f in WYMAGANE_FLAGI if f not in flagi]
    if braki or not zrodla or zrodla[-1] != 'testy/test_virtio_pci.cpp':
        raise SystemExit(f'receptura: brak flag {braki} albo zrodel {zrodla[-1:]}')
    return {'polecenie_make': linie[0], 'kompilator': KOMPILATOR, 'flagi': flagi, 'zrodla': zrodla}


def obiekt(obj, zrodlo):
    return pathlib.Path(obj) / (zrodlo.replace('/', '_')[:-4] + '.o')


def kompiluj(o):
    f = json.loads(pathlib.Path(o.flagi).read_text())
    pathlib.Path(o.obj).mkdir(parents=True, exist_ok=True)
    return subprocess.run([f['kompilator'], *f['flagi'], '-c', o.zrodlo, '-o', str(obiekt(o.obj, o.zrodlo))], cwd=KORZEN).returncode


def linkuj(o):
    f = json.loads(pathlib.Path(o.flagi).read_text())
    obj = [str(obiekt(o.obj, z)) for z in f['zrodla']]
    san = [x for x in f['flagi'] if x.startswith('-fsanitize') or x == '-pthread']
    return subprocess.run([f['kompilator'], *san, *obj, '-o', o.wyjscie], cwd=KORZEN).returncode


def przypadki():
    s = TEST.read_text()
    return re.findall(r'RUN_TEST\((\w+)\);', s[s.index('int main()'):])


def wykonaj(o):
    lista = przypadki()
    wyn = pathlib.Path(o.wyjscie)
    with open(wyn, 'x') as w:
        w.write('test\trc\tmaxrss_kib\tpass\tfail\turuchomien\n')
        for t in lista:
            env = dict(os.environ, BURSZTYN_HOST_TEST_DOKLADNIE=t, ASAN_OPTIONS='detect_leaks=1', UBSAN_OPTIONS='halt_on_error=1')
            czas = wyn.with_suffix('.czas')
            r = subprocess.run(['/usr/bin/time', '-f', '%M', '-o', str(czas), o.bin], cwd=KORZEN, env=env,
                               capture_output=True, text=True, timeout=600)
            out = r.stdout + r.stderr
            rss = czas.read_text().strip().splitlines()[-1] if czas.exists() else '?'
            uruchomien = len(re.findall(r'^\[RUN\]', out, re.M))
            w.write(f'{t}\t{r.returncode}\t{rss}\t{out.count("[PASS]")}\t{out.count("[FAIL]")}\t{uruchomien}\n')
            if r.returncode:
                with open(wyn.with_suffix('.bledy'), 'a') as b:
                    b.write(f'=== {t} rc={r.returncode}\n' + '\n'.join(
                        x for x in out.splitlines() if re.search(r'FAIL|ERROR|Sanitizer|runtime error', x))[:4000] + '\n')
    return 0


def obciazenie(kat, ident, limit, polecenie):
    r = subprocess.run([sys.executable, '-I', str(URUCHAMIACZ), '--id', ident, '--katalog', str(kat), '--memory-high', '768M',
                        '--memory-max', '1G', '--swap-max', '0', '--limit', str(limit), '--', *polecenie],
                       cwd=KORZEN, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=limit + 300)
    szczyt = None
    try:
        d = json.loads((pathlib.Path(kat) / f'{ident}.podsumowanie.json').read_text())
        szczyt = {'wynik': d.get('wynik'), 'obc_cur_max_mib': d['szczyt'].get('obc_cur_max_mib'),
                  'min_avail_mib': d['szczyt'].get('min_avail_mib'), 'swap_mib': d['szczyt'].get('obc_swap_max_mib')}
    except (OSError, ValueError, KeyError):
        pass
    return {'id': ident, 'rc': r.returncode, 'zasoby': szczyt}


def uruchom(o):
    kat = (KORZEN / o.katalog) if not os.path.isabs(o.katalog) else pathlib.Path(o.katalog)
    kat.mkdir(parents=True, exist_ok=False)
    f = receptura()
    (kat / 'flagi.json').write_text(json.dumps(f, indent=1) + '\n')
    ja = [sys.executable, '-I', str(pathlib.Path(__file__).resolve())]
    kroki, obj, b = [], kat / 'obj', kat / 'test-virtio-pci'
    for z in f['zrodla']:
        k = obciazenie(kat, 'c-' + pathlib.Path(z).stem, o.limit,
                       ja + ['kompiluj', '--flagi', str(kat / 'flagi.json'), '--obj', str(obj), '--zrodlo', z])
        kroki.append(k)
        if k['rc']:
            break
    if all(k['rc'] == 0 for k in kroki) and len(kroki) == len(f['zrodla']):
        kroki.append(obciazenie(kat, 'link', o.limit, ja + ['linkuj', '--flagi', str(kat / 'flagi.json'), '--obj', str(obj),
                                                             '--wyjscie', str(b)]))
    wynik = {'kroki': kroki, 'flagi_z_makefile': f['polecenie_make'], 'kompilator': KOMPILATOR}
    if b.exists() and kroki[-1]['rc'] == 0:
        kroki.append(obciazenie(kat, 'skan', 600, [sys.executable, str(SKAN), str(b)]))
        kroki.append(obciazenie(kat, 'wykonanie', o.limit, ja + ['wykonaj', '--bin', str(b), '--wyjscie', str(kat / 'osobno.tsv')]))
        wiersze = [x.split('\t') for x in (kat / 'osobno.tsv').read_text().splitlines()[1:]] if (kat / 'osobno.tsv').exists() else []
        w = [dict(zip(('test', 'rc', 'rss', 'pass', 'fail', 'run'), x)) for x in wiersze]
        wynik['testy'] = {
            'przypadki_w_main': len(przypadki()), 'wierszy': len(w),
            'wykonane': sum(1 for x in w if int(x['run']) > 0),
            'pass': sum(int(x['pass']) for x in w), 'fail': sum(int(x['fail']) for x in w),
            'rc_niezerowe': [x['test'] for x in w if x['rc'] != '0'],
            'warunkowe_niewykonane': [x['test'] for x in w if x['rc'] == '0' and int(x['run']) == 0],
            'maks_rss_kib': max((int(x['rss']) for x in w if x['rss'].isdigit()), default=None)}
    t = wynik.get('testy') or {}
    wynik['status'] = 'PASS' if (kroki and all(k['rc'] == 0 for k in kroki) and t and not t['rc_niezerowe'] and t['fail'] == 0
                                 and t['wierszy'] == t['przypadki_w_main']) else 'FAIL'
    (kat / 'podsumowanie.json').write_text(json.dumps(wynik, indent=1, sort_keys=True) + '\n')
    print(json.dumps({'status': wynik['status'], 'testy': {k: v for k, v in t.items() if k != 'warunkowe_niewykonane'},
                      'warunkowe_niewykonane': t.get('warunkowe_niewykonane'),
                      'kroki_nieudane': [k['id'] for k in kroki if k['rc']]}, sort_keys=True))
    return 0 if wynik['status'] == 'PASS' else 1


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    s = a.add_subparsers(dest='cmd', required=True)
    p = s.add_parser('uruchom')
    p.add_argument('--katalog', required=True)
    p.add_argument('--limit', type=int, default=1800)
    p = s.add_parser('kompiluj')
    p.add_argument('--flagi', required=True)
    p.add_argument('--obj', required=True)
    p.add_argument('--zrodlo', required=True)
    p = s.add_parser('linkuj')
    p.add_argument('--flagi', required=True)
    p.add_argument('--obj', required=True)
    p.add_argument('--wyjscie', required=True)
    p = s.add_parser('wykonaj')
    p.add_argument('--bin', required=True)
    p.add_argument('--wyjscie', required=True)
    o = a.parse_args(argv)
    return {'uruchom': uruchom, 'kompiluj': kompiluj, 'linkuj': linkuj, 'wykonaj': wykonaj}[o.cmd](o)


if __name__ == '__main__':
    sys.exit(main())
