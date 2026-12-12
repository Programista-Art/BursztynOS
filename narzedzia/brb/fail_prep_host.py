#!/usr/bin/env python3
"""6-S.5a-FAIL-PREP: test hosta sciezek awaryjnych na kopii diagnostycznej (git archive BAZA + zastosuj_latke_f.py).

Podkomendy:
  kopia --cel DIR --scenariusz FH1|FH4|FDMA [--baza REV]
        izolowana kopia zrodel produkcyjnych (git archive) + nakladka jednego scenariusza.
  wykonaj --kopia DIR --scenariusz S --obj DIR --wynik W.json [--cache DIR]
        (wewnatrz chronionego uruchamiacza) kompilacja jednostek SEKWENCYJNIE, linkowanie, skan instrukcji
        uprzywilejowanych, wykonanie testu (ASan/UBSan). Flagi i zrodla z receptur Makefile KOPII (make -n), kompilator
        g++-13; zamiana wylacznie pliku testu na testy/test_6s5a_fail_prep_host.cpp (-DFP_SCEN=...).
  uruchom --katalog KAT --scenariusz S --kopia DIR [--limit S] [--cache DIR]
        `wykonaj` jako jedno obciazenie uruchamiacza (MemoryHigh 768M, MemoryMax 1G, MemorySwapMax 0). KAT nie moze
        istniec. Wynik: KAT/wynik.json.
Kody `wykonaj`: 0 PASS; 1 FAIL asercji testu (jedyny wynik, ktory moze zabic mutanta); 3 blad infrastruktury
(kompilacja, linkowanie, skan, sanitizer/awaria procesu, brak linii podsumowania) - NIE jest zabiciem mutanta.
"""
import argparse
import hashlib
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
LATKA = KORZEN / 'narzedzia/fixtures/diag6s5a_f/zastosuj_latke_f.py'
TEST = KORZEN / 'testy/test_6s5a_fail_prep_host.cpp'
BAZA = '48f0f8d114ad8d83c3ef358d864937f36e7d2111'
KOMPILATOR = 'g++-13'
SCEN = {'FH1': (1, 'test-6s5a-boot-safe-host', 'testy/test_6s5a_boot_safe_host.cpp'),
        'FH4': (4, 'test-r1a-pamiec-host', 'testy/test_r1a_pamiec_host.cpp'),
        'FDMA': (7, 'test-virtio-pci', 'testy/test_virtio_pci.cpp')}
RE_PODS = re.compile(r'^\[FP\] scenariusz (\d+): OK=(\d+) FAIL=(\d+)$', re.M)


def receptura(kopia, scen):
    kod, cel, test = SCEN[scen]
    out = subprocess.run(['make', '-n', '-s', cel], cwd=kopia, capture_output=True, text=True, timeout=120)
    linie = [x for x in out.stdout.replace('\\\n', ' ').splitlines() if test in x and ' -o ' in x]
    if out.returncode or len(linie) != 1:
        raise RuntimeError(f'receptura {cel}: kod {out.returncode}, linii {len(linie)}')
    t = shlex.split(linie[0])
    if not t[0].endswith('g++'):
        raise RuntimeError(f'receptura {cel}: kompilator {t[0]}')
    i = t.index('-o')
    reszta = t[1:i] + t[i + 2:]
    zrodla = [x for x in reszta if x.endswith('.cpp')]
    flagi = [x for x in reszta if not x.endswith('.cpp')]
    if test not in zrodla or not any(f.startswith('-fsanitize=') and 'address' in f for f in flagi):
        raise RuntimeError(f'receptura {cel}: brak testu albo ASan')
    zrodla = [z for z in zrodla if z != test]
    if '-fsanitize=address,undefined' in flagi and '-fno-sanitize-recover=all' not in flagi:
        flagi.append('-fno-sanitize-recover=all')
    flagi += [f'-DFP_SCEN={kod}', '-Wno-unused-function']
    return {'make': cel, 'flagi': flagi, 'zrodla': zrodla, 'test': str(TEST)}


def skrot_naglowkow(kopia):
    h = hashlib.sha256()
    for p in sorted(pathlib.Path(kopia).rglob('*')):
        if p.is_file() and p.suffix in ('.h', '.hpp', '.inc') and '.git' not in p.parts:
            h.update(str(p.relative_to(kopia)).encode() + b'\0' + p.read_bytes())
    for p in (TEST,):
        h.update(p.read_bytes())
    return h.hexdigest()


def wykonaj(o):
    kopia = pathlib.Path(o.kopia).resolve()
    obj = pathlib.Path(o.obj).resolve()
    obj.mkdir(parents=True, exist_ok=True)
    wynik = {'scenariusz': o.scenariusz, 'kopia': str(kopia), 'etapy': []}

    def koniec(kod, **k):
        wynik.update(k, kod=kod)
        pathlib.Path(o.wynik).write_text(json.dumps(wynik, indent=1, sort_keys=True) + '\n')
        return kod

    try:
        r = receptura(kopia, o.scenariusz)
    except (RuntimeError, OSError, subprocess.SubprocessError) as e:
        return koniec(3, blad=f'receptura: {e}')
    wynik['receptura'] = r
    nag = skrot_naglowkow(kopia)
    cache = pathlib.Path(o.cache).resolve() if o.cache else None
    obiekty = []
    for z in r['zrodla'] + [r['test']]:
        src = pathlib.Path(z) if os.path.isabs(z) else kopia / z
        klucz = hashlib.sha256(json.dumps([r['flagi'], z, nag]).encode() + src.read_bytes()).hexdigest()
        cel = obj / (klucz[:24] + '.o')
        if cache and (cache / cel.name).exists() and not cel.exists():
            cel.write_bytes((cache / cel.name).read_bytes())
        if not cel.exists():
            p = subprocess.run([KOMPILATOR, *r['flagi'], '-c', str(src), '-o', str(cel)], cwd=kopia,
                               capture_output=True, text=True, timeout=1800)
            wynik['etapy'].append({'kompilacja': z, 'rc': p.returncode})
            if p.returncode:
                return koniec(3, blad=f'kompilacja {z}', stderr=p.stderr[-4000:])
            if cache:
                cache.mkdir(parents=True, exist_ok=True)
                (cache / cel.name).write_bytes(cel.read_bytes())
        else:
            wynik['etapy'].append({'kompilacja': z, 'rc': 0, 'cache': True})
        obiekty.append(str(cel))
    binarka = obj / f'test-fp-{o.scenariusz}'
    san = [x for x in r['flagi'] if x.startswith('-fsanitize') or x in ('-pthread', '-fno-sanitize-recover=all')]
    p = subprocess.run([KOMPILATOR, *san, *obiekty, '-o', str(binarka)], cwd=kopia, capture_output=True, text=True,
                       timeout=600)
    if p.returncode:
        return koniec(3, blad='linkowanie', stderr=p.stderr[-4000:])
    p = subprocess.run([sys.executable, '-I', str(SKAN), str(binarka)], capture_output=True, text=True, timeout=600)
    wynik['skan'] = {'rc': p.returncode, 'wyjscie': (p.stdout + p.stderr)[-2000:]}
    if p.returncode:
        return koniec(3, blad='skan instrukcji uprzywilejowanych')
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0', UBSAN_OPTIONS='halt_on_error=1')
    try:
        p = subprocess.run([str(binarka)], cwd=kopia, capture_output=True, text=True, timeout=900, env=env)
    except subprocess.TimeoutExpired:
        return koniec(3, blad='timeout testu')
    out = p.stdout + p.stderr
    m = RE_PODS.findall(out)
    wynik['test'] = {'rc': p.returncode, 'fail_linie': [x for x in out.splitlines() if x.startswith('FAIL ')][:60],
                     'podsumowanie': m, 'ogon': out[-3000:]}
    if len(m) != 1 or int(m[0][0]) != SCEN[o.scenariusz][0]:
        return koniec(3, blad='brak jednoznacznej linii podsumowania (awaria procesu / sanitizer)')
    ok, fail = int(m[0][1]), int(m[0][2])
    if p.returncode == 0 and fail == 0 and ok > 0:
        return koniec(0, ok=ok, fail=0)
    if p.returncode == 1 and fail > 0:
        return koniec(1, ok=ok, fail=fail)
    return koniec(3, blad=f'niespojny wynik rc={p.returncode} fail={fail}')


def kopia(o):
    cel = pathlib.Path(o.cel).resolve()
    cel.mkdir(parents=True, exist_ok=False)
    # strumieniowo (bez buforowania archiwum w pamieci procesu)
    g = subprocess.Popen(['git', 'archive', o.baza], cwd=KORZEN, stdout=subprocess.PIPE)
    subprocess.run(['tar', '-x', '-C', str(cel)], stdin=g.stdout, check=True, timeout=600)
    g.stdout.close()
    if g.wait(timeout=60) != 0:
        raise RuntimeError('git archive')
    p = subprocess.run([sys.executable, '-I', str(LATKA), str(cel), '--scenariusz', o.scenariusz],
                       capture_output=True, text=True, timeout=120)
    sys.stdout.write(p.stdout)
    sys.stderr.write(p.stderr)
    return p.returncode


def uruchom(o):
    kat = pathlib.Path(o.katalog).resolve()
    kat.mkdir(parents=True, exist_ok=False)
    pol = [sys.executable, '-I', str(pathlib.Path(__file__).resolve()), 'wykonaj', '--kopia', o.kopia, '--scenariusz',
           o.scenariusz, '--obj', str(kat / 'obj'), '--wynik', str(kat / 'wynik.json')]
    if o.cache:
        pol += ['--cache', o.cache]
    r = subprocess.run([sys.executable, '-I', str(URUCHAMIACZ), '--id', f'fp-{o.scenariusz}', '--katalog', str(kat),
                        '--memory-high', '768M', '--memory-max', '1G', '--swap-max', '0', '--limit', str(o.limit),
                        '--', *pol], cwd=KORZEN, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       timeout=o.limit + 300)
    try:
        w = json.loads((kat / 'wynik.json').read_text())
    except (OSError, ValueError):
        w = {'kod': 3, 'blad': f'brak wyniku (uruchamiacz rc={r.returncode})'}
    w['uruchamiacz_rc'] = r.returncode
    try:
        d = json.loads((kat / f'fp-{o.scenariusz}.podsumowanie.json').read_text())
        w['zasoby'] = {'wynik': d.get('wynik'), 'obc_cur_max_mib': d['szczyt'].get('obc_cur_max_mib'),
                       'min_avail_mib': d['szczyt'].get('min_avail_mib'), 'swap_mib': d['szczyt'].get('obc_swap_max_mib')}
    except (OSError, ValueError, KeyError):
        pass
    (kat / 'wynik.json').write_text(json.dumps(w, indent=1, sort_keys=True) + '\n')
    print(json.dumps({k: w.get(k) for k in ('kod', 'ok', 'fail', 'blad', 'uruchamiacz_rc', 'zasoby')}))
    return w.get('kod', 3)


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    s = a.add_subparsers(dest='cmd', required=True)
    p = s.add_parser('kopia'); p.add_argument('--cel', required=True); p.add_argument('--scenariusz', required=True, choices=SCEN)
    p.add_argument('--baza', default=BAZA)
    p = s.add_parser('wykonaj'); p.add_argument('--kopia', required=True); p.add_argument('--scenariusz', required=True, choices=SCEN)
    p.add_argument('--obj', required=True); p.add_argument('--wynik', required=True); p.add_argument('--cache')
    p = s.add_parser('uruchom'); p.add_argument('--katalog', required=True); p.add_argument('--kopia', required=True)
    p.add_argument('--scenariusz', required=True, choices=SCEN); p.add_argument('--limit', type=int, default=2400)
    p.add_argument('--cache')
    o = a.parse_args(argv)
    return {'kopia': kopia, 'wykonaj': wykonaj, 'uruchom': uruchom}[o.cmd](o)


if __name__ == '__main__':
    sys.exit(main())
