#!/usr/bin/env python3
"""Faza 8-R0-H: kontrolowany pomiar pamieci przy pelnym SHA-256 jednego pliku w scope systemd o limitach sesji 8-R0.

Tylko odczyt pliku. Limity scope IDENTYCZNE jak sesje 8-R0/6-R-P (MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M,
CPUQuota 300%) - nie zwiekszane. Warunki wstepne (inaczej BLOCKED, kod 4): MemAvailable >= 4096 MiB, brak procesow
qemu-system-*. Obok dziala straznik_zasobow_6r.py dla tej scope (przerwanie = wynik BLOCKED, kod 5).

Zewnetrznie (scope agenta) co 0,25 s: memory.current, memory.stat (file/anon/active_file/inactive_file), memory.events,
memory.pressure scope, MemAvailable i PSI hosta. Wewnatrz scope (epilog procesu): memory.peak, memory.stat,
memory.events wlasnej cgroup oraz strony pliku w page cache (mincore) przed i po.

Uzycie: pomiar_skrotu_scope.py --unit NAZWA --metoda helper|zwykly --plik P --oczekiwany SHA256 --katalog WYJ
Metoda 'zwykly' = dotychczasowa funkcja sha() harnessu 8-R0 (odczyt buforowany 8 MiB) - tylko do porownania.
"""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path

TU = Path(__file__).resolve().parent
sys.path.insert(0, str(TU))
import skrot_zasobooszczedny as S  # noqa: E402

LIMITY = ['-p', 'MemoryAccounting=yes', '-p', 'MemoryHigh=2816M', '-p', 'MemoryMax=3G', '-p', 'MemorySwapMax=256M',
          '-p', 'CPUQuota=300%']
APP = '/sys/fs/cgroup/user.slice/user-1000.slice/user@1000.service'
MIB = 1 << 20
POLA_STAT = ('anon', 'file', 'active_file', 'inactive_file', 'shmem', 'file_dirty', 'workingset_refault_file',
             'pgscan', 'pgsteal')


def czytaj(p):
    try:
        return Path(p).read_text()
    except OSError:
        return None


def kv(p):
    t = czytaj(p)
    return None if t is None else {k: int(v) for k, v in (l.split() for l in t.splitlines())}


def psi(p):
    t = czytaj(p)
    if t is None:
        return None
    return {l.split()[0]: float(l.split()[1].split('=')[1]) for l in t.splitlines()}   # avg10


def mem_available_mib():
    return int(re.search(r'MemAvailable:\s+(\d+)', czytaj('/proc/meminfo'))[1]) // 1024


def stary_sha(p):
    """Kopia dotychczasowej rozruch_8r0.sha() (przed 8-R0-H) - wylacznie do pomiaru porownawczego."""
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(8 << 20), b''):
            h.update(b)
    return h.hexdigest()


def wewnatrz(o):
    cg = '/sys/fs/cgroup' + czytaj('/proc/self/cgroup').strip().split('::', 1)[1]
    w = {'cgroup': cg, 'metoda': o.metoda, 'plik': o.plik, 'cache_przed': S.strony_w_cache(o.plik)}
    t0 = time.monotonic()
    if o.metoda == 'helper':
        w['sha256'], w['statystyki'] = S.sha256_pliku(o.plik)
    else:
        w['sha256'] = stary_sha(o.plik)
    w['czas_s'] = round(time.monotonic() - t0, 2)
    w['cache_po'] = S.strony_w_cache(o.plik)
    w['zgodny'] = w['sha256'] == o.oczekiwany
    st = kv(cg + '/memory.stat')
    w['cgroup_koniec'] = {'memory.peak_mib': int(czytaj(cg + '/memory.peak')) // MIB,
                          'memory.current_mib': int(czytaj(cg + '/memory.current')) // MIB,
                          'memory.stat': {k: st.get(k) for k in POLA_STAT},
                          'memory.events': kv(cg + '/memory.events')}
    Path(o.wyjscie).write_text(json.dumps(w, indent=1, ensure_ascii=False) + '\n')
    return 0 if w['zgodny'] else 2


def zewnatrz(o):
    kat = Path(o.katalog)
    kat.mkdir(parents=True, exist_ok=False)
    mem = mem_available_mib()
    qemu = subprocess.run(['pgrep', '-a', 'qemu-system'], capture_output=True, text=True).stdout.strip()
    wynik = {'unit': o.unit, 'metoda': o.metoda, 'plik': o.plik, 'oczekiwany': o.oczekiwany,
             'mem_available_start_mib': mem, 'qemu_przed': qemu or None, 'limity': LIMITY[1::2]}
    if mem < 4096 or qemu:
        wynik['wynik'] = 'BLOCKED: ' + ('MemAvailable < 4096 MiB' if mem < 4096 else 'dziala QEMU')
        (kat / 'wynik.json').write_text(json.dumps(wynik, indent=1, ensure_ascii=False) + '\n')
        print(wynik['wynik'])
        return 4
    straznik = subprocess.Popen([sys.executable, '-I', str(TU / 'straznik_zasobow_6r.py'), '--scope-testowa',
                                 o.unit + '.scope', '--wyjscie', str(kat / 'straznik.log'), '--znacznik',
                                 str(kat / 'PRZERWANO.json'), '--limit', '900', '--czekaj-na-scope', '60'])
    time.sleep(0.5)
    proc = subprocess.Popen(['systemd-run', '--user', '--scope', '--quiet', f'--unit={o.unit}', *LIMITY, '--',
                             sys.executable, '-I', str(Path(__file__).resolve()), '--wewnatrz', '--metoda', o.metoda,
                             '--plik', o.plik, '--oczekiwany', o.oczekiwany, '--wyjscie', str(kat / 'wewnatrz.json')])
    probki, cg, t0 = [], None, time.monotonic()
    while proc.poll() is None:
        if cg is None:
            for p in Path(APP).rglob(o.unit + '.scope'):
                cg = str(p)
        if cg:
            st, ev = kv(cg + '/memory.stat'), kv(cg + '/memory.events')
            cur = czytaj(cg + '/memory.current')
            if st and ev and cur:
                probki.append({'t': round(time.monotonic() - t0, 2), 'cur_mib': int(cur) // MIB,
                               'file_mib': st['file'] // MIB, 'anon_mib': st['anon'] // MIB, 'high': ev['high'],
                               'max': ev['max'], 'oom': ev['oom'], 'q_psi10': (psi(cg + '/memory.pressure') or {}).get('some'),
                               'avail_mib': mem_available_mib(), 'psi10': psi('/proc/pressure/memory')})
        time.sleep(0.25)
    wynik['rc_wewnatrz'] = proc.returncode
    try:
        straznik.wait(timeout=30)
    except subprocess.TimeoutExpired:
        straznik.terminate()
        straznik.wait()
    koniec = [l for l in (czytaj(kat / 'straznik.log') or '').splitlines() if '# koniec ' in l]
    wynik['straznik'] = json.loads(koniec[-1].split('# koniec ', 1)[1]) if koniec else None
    wynik['przerwano'] = (kat / 'PRZERWANO.json').exists()
    wynik['wewnatrz'] = json.loads(czytaj(kat / 'wewnatrz.json') or 'null')
    wynik['probki'] = probki
    wynik['szczyt_probek'] = {k: max((p[k] for p in probki), default=None) for k in ('cur_mib', 'file_mib', 'anon_mib')}
    wynik['min_avail_mib'] = min((p['avail_mib'] for p in probki), default=None)
    wynik['max_psi_host'] = max((p['psi10']['some'] for p in probki if p['psi10']), default=None)
    ok = wynik['rc_wewnatrz'] == 0 and (wynik['wewnatrz'] or {}).get('zgodny') and not wynik['przerwano']
    wynik['wynik'] = 'PASS' if ok else ('BLOCKED (straznik)' if wynik['przerwano'] else 'FAIL')
    (kat / 'wynik.json').write_text(json.dumps(wynik, indent=1, ensure_ascii=False) + '\n')
    print(json.dumps({k: wynik[k] for k in ('wynik', 'metoda', 'szczyt_probek', 'min_avail_mib', 'max_psi_host',
                                            'przerwano')}, ensure_ascii=False))
    print(json.dumps({k: (wynik['wewnatrz'] or {}).get(k) for k in ('sha256', 'zgodny', 'czas_s', 'cache_przed',
                                                                   'cache_po', 'cgroup_koniec')}, ensure_ascii=False))
    return 0 if ok else (5 if wynik['przerwano'] else 1)


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--wewnatrz', action='store_true')
    a.add_argument('--unit')
    a.add_argument('--metoda', choices=['helper', 'zwykly'], required=True)
    a.add_argument('--plik', required=True)
    a.add_argument('--oczekiwany', required=True)
    a.add_argument('--katalog')
    a.add_argument('--wyjscie')
    o = a.parse_args()
    if not re.fullmatch(r'[0-9a-f]{64}', o.oczekiwany):
        raise SystemExit('oczekiwany: pelny SHA-256 (64 znaki hex)')
    if o.wewnatrz:
        return wewnatrz(o)
    if not o.unit or not re.fullmatch(r'[a-z0-9-]+', o.unit) or not o.katalog:
        raise SystemExit('wymagane --unit [a-z0-9-] i --katalog')
    return zewnatrz(o)


if __name__ == '__main__':
    sys.exit(main())
