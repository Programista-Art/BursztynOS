#!/usr/bin/env python3
"""Faza 6-R (KVM): straznik zasobow hosta i dwoch cgroup na czas jednego przebiegu QEMU.

Tylko odczyt (/proc/meminfo, /proc/vmstat, PSI, memory.*, cpu.stat, /proc/PID/status). Jedyna akcja: przy przekroczeniu
progu SIGTERM (po 10 s SIGKILL) procesu qemu-system-* nalezacego do scope testowej i zapis znacznika PRZERWANO
(przerwanie z powodu zasobow = BLOCKED, nie defekt instalatora). Nie zmienia konfiguracji hosta, swap, oomd ani
limitow cgroup.

Progi przerwania:
  - MemAvailable hosta < 1,25 GiB dluzej niz 5 s;
  - PSI pamieci hosta: some avg10 >= 20 przez >= 10 s albo full avg10 >= 10 przez >= 5 s;
  - swap: pswpin+pswpout >= 2560 stron/s (10 MiB/s) przez >= 5 s; bezposredni odzysk >= 50 000 stron/s przez >= 5 s;
  - scope QEMU: przyrost memory.events high w >= 5 kolejnych sekundach, PSI some avg10 >= 20 przez >= 10 s,
    dowolny przyrost max / oom / oom_kill;
  - scope agenta: przyrost oom / oom_kill; przyrost high w >= 10 kolejnych sekundach;
  - puls: opoznienie petli 1 s o > 3 s dwukrotnie (niestabilnosc hosta).
Fazy (Faza 8-R0-H, tylko etykiety - progi i reakcje bez zmian): kazda probka ma faze wyznaczona z procesow scope
testowej: 'przed-qemu' (przygotowanie: brak QEMU, QEMU jeszcze nie widziany), 'qemu' (dziala qemu-system-*),
'po-qemu' (QEMU juz byl i nie dziala: weryfikacja po wykonaniu). Przerwanie w fazie 'po-qemu' nadal tworzy znacznik
PRZERWANO ze stanem BLOCKED (zasoby) - nie jest przeklasyfikowywane na PASS; znacznik i podsumowanie podaja faze oraz
statystyki kazdej fazy (granica faz z dokladnoscia jednej probki, ~1 s).
Uzycie: straznik_zasobow_6r.py --scope-testowa NAZWA.scope --wyjscie LOG --znacznik PLIK [--limit S]
"""
import argparse
import glob
import json
import os
import signal
import sys
import time

MIB = 1024 ** 2
GIB = 1024 ** 3
APP = '/sys/fs/cgroup/user.slice/user-1000.slice/user@1000.service'


def czytaj(p):
    try:
        with open(p) as f:
            return f.read()
    except OSError:
        return None


def meminfo():
    d = {}
    for l in czytaj('/proc/meminfo').splitlines():
        k, v = l.split(':', 1)
        d[k] = int(v.split()[0]) * 1024
    return d


def vmstat():
    d = {}
    for l in czytaj('/proc/vmstat').splitlines():
        k, v = l.split()
        d[k] = int(v)
    return d


def psi(p):
    t = czytaj(p)
    if t is None:
        return None
    w = {}
    for l in t.splitlines():
        rodzaj, *reszta = l.split()
        w[rodzaj] = {k: float(v) for k, v in (x.split('=') for x in reszta)}
    return w


def kv(p):
    t = czytaj(p)
    return None if t is None else {k: int(v) for k, v in (l.split() for l in t.splitlines())}


def liczba(p):
    t = czytaj(p)
    return None if t is None or t.strip() == 'max' else int(t)


def procesy_qemu(cg):
    wynik = []
    for pid in (czytaj(cg + '/cgroup.procs') or '').split():
        kom = (czytaj(f'/proc/{pid}/comm') or '').strip()
        if kom.startswith('qemu-system'):
            wynik.append(int(pid))
    return wynik


def rss(pid):
    t = czytaj(f'/proc/{pid}/status') or ''
    d = {}
    for l in t.splitlines():
        if l.startswith(('VmRSS:', 'VmHWM:')):
            d[l.split(':')[0]] = int(l.split()[1]) * 1024
    return d


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--scope-testowa', required=True)
    a.add_argument('--wyjscie', required=True)
    a.add_argument('--znacznik', required=True)
    a.add_argument('--limit', type=float, default=7200)
    a.add_argument('--czekaj-na-scope', type=float, default=180)
    o = a.parse_args()
    agent = '/sys/fs/cgroup' + czytaj('/proc/self/cgroup').strip().split('::', 1)[1]
    log = open(o.wyjscie, 'a', buffering=1)
    pisz = lambda s: log.write(f'{time.monotonic():.1f} {time.strftime("%H:%M:%S")} {s}\n')  # noqa: E731
    pisz(f'# start agent={agent} scope_testowa={o.scope_testowa}')
    koniec_czekania = time.monotonic() + o.czekaj_na_scope
    test = None
    while test is None:
        trafienia = glob.glob(f'{APP}/**/{o.scope_testowa}', recursive=True)
        if trafienia:
            test = trafienia[0]
            break
        if time.monotonic() > koniec_czekania:
            pisz('# scope testowa nie pojawila sie - koniec')
            return 2
        time.sleep(0.2)
    limity = {n: czytaj(f'{test}/{n}').strip() for n in ('memory.max', 'memory.high', 'memory.swap.max', 'cpu.max')}
    limity_agent = {n: czytaj(f'{agent}/{n}').strip() for n in ('memory.max', 'memory.high', 'memory.swap.max')}
    pisz(f'# scope testowa={test} limity={limity} limity_agenta={limity_agent}')
    stop = {'v': False}
    signal.signal(signal.SIGTERM, lambda *_: stop.__setitem__('v', True))
    signal.signal(signal.SIGINT, lambda *_: stop.__setitem__('v', True))
    licz = {k: 0 for k in ('avail', 'psi_some', 'psi_full', 'swap', 'reclaim', 'q_high', 'q_psi', 'a_high', 'puls')}
    vm0, ev_q0, ev_a0 = vmstat(), kv(test + '/memory.events'), kv(agent + '/memory.events')
    szczyt = {'qemu_rss_hwm': 0, 'test_peak': 0, 'agent_peak': 0, 'min_avail': 1 << 62, 'max_psi_some10': 0.0,
              'max_psi_full10': 0.0, 'max_swap_stron_s': 0, 'max_q_psi_some10': 0.0}
    przerwano = None
    faza_przerwania = None
    fazy = {}
    t_pop = time.monotonic()
    t_konca = t_pop + o.limit
    widziany_qemu = False
    while not stop['v'] and time.monotonic() < t_konca:
        time.sleep(1.0)
        t = time.monotonic()
        opoznienie = t - t_pop - 1.0
        t_pop = t
        if not os.path.isdir(test):
            pisz('# scope testowa zniknela - koniec przebiegu')
            break
        mi, vm = meminfo(), vmstat()
        ph, pq = psi('/proc/pressure/memory'), psi(test + '/memory.pressure')
        ev_q, ev_a = kv(test + '/memory.events'), kv(agent + '/memory.events')
        dt = max(t - (t - 1.0 - opoznienie), 1e-3)
        swap_s = int(((vm['pswpin'] - vm0['pswpin']) + (vm['pswpout'] - vm0['pswpout'])) / dt)
        reclaim_s = int((vm.get('pgscan_direct', 0) - vm0.get('pgscan_direct', 0)) / dt)
        dq = {k: ev_q[k] - ev_q0[k] for k in ev_q} if ev_q and ev_q0 else {}
        da = {k: ev_a[k] - ev_a0[k] for k in ev_a} if ev_a and ev_a0 else {}
        qp = procesy_qemu(test)
        faza = 'qemu' if qp else ('po-qemu' if widziany_qemu else 'przed-qemu')
        widziany_qemu |= bool(qp)
        r = rss(qp[0]) if qp else {}
        cur_q, peak_q = liczba(test + '/memory.current'), liczba(test + '/memory.peak')
        cur_a, peak_a = liczba(agent + '/memory.current'), liczba(agent + '/memory.peak')
        cpu = kv(test + '/cpu.stat') or {}
        avail = mi['MemAvailable']
        szczyt['qemu_rss_hwm'] = max(szczyt['qemu_rss_hwm'], r.get('VmHWM', 0))
        szczyt['test_peak'] = max(szczyt['test_peak'], peak_q or 0)
        szczyt['agent_peak'] = max(szczyt['agent_peak'], peak_a or 0)
        szczyt['min_avail'] = min(szczyt['min_avail'], avail)
        szczyt['max_psi_some10'] = max(szczyt['max_psi_some10'], ph['some']['avg10'])
        szczyt['max_psi_full10'] = max(szczyt['max_psi_full10'], ph['full']['avg10'])
        szczyt['max_swap_stron_s'] = max(szczyt['max_swap_stron_s'], swap_s)
        if pq:
            szczyt['max_q_psi_some10'] = max(szczyt['max_q_psi_some10'], pq['some']['avg10'])
        fz = fazy.setdefault(faza, {'probki': 0, 'sekundy_z_high': 0, 'high': 0, 'max': 0, 'oom': 0, 'oom_kill': 0,
                                    'q_cur_max_mib': 0, 'q_psi_some10_max': 0.0, 'min_avail_mib': 1 << 40})
        fz['probki'] += 1
        fz['sekundy_z_high'] += 1 if dq.get('high', 0) > 0 else 0
        for k in ('high', 'max', 'oom', 'oom_kill'):
            fz[k] += max(dq.get(k, 0), 0)
        fz['q_cur_max_mib'] = max(fz['q_cur_max_mib'], (cur_q or 0) // MIB)
        fz['q_psi_some10_max'] = max(fz['q_psi_some10_max'], pq['some']['avg10'] if pq else 0.0)
        fz['min_avail_mib'] = min(fz['min_avail_mib'], avail // MIB)
        pisz(f'avail={avail // MIB}M swapfree={mi["SwapFree"] // MIB}M swap_s={swap_s} reclaim_s={reclaim_s} '
             f'psi10={ph["some"]["avg10"]:.2f}/{ph["full"]["avg10"]:.2f} '
             f'Q:cur={(cur_q or 0) // MIB}M peak={(peak_q or 0) // MIB}M psi10={pq["some"]["avg10"] if pq else -1:.2f} '
             f'ev={ev_q} rss={r.get("VmRSS", 0) // MIB}M hwm={r.get("VmHWM", 0) // MIB}M '
             f'thr={cpu.get("nr_throttled", -1)}/{cpu.get("throttled_usec", -1)}us '
             f'A:cur={(cur_a or 0) // MIB}M peak={(peak_a or 0) // MIB}M ev={ev_a} lag={opoznienie:.2f} faza={faza}')
        licz['avail'] = licz['avail'] + 1 if avail < 1.25 * GIB else 0
        licz['psi_some'] = licz['psi_some'] + 1 if ph['some']['avg10'] >= 20 else 0
        licz['psi_full'] = licz['psi_full'] + 1 if ph['full']['avg10'] >= 10 else 0
        licz['swap'] = licz['swap'] + 1 if swap_s >= 2560 else 0
        licz['reclaim'] = licz['reclaim'] + 1 if reclaim_s >= 50000 else 0
        licz['q_high'] = licz['q_high'] + 1 if dq.get('high', 0) > 0 else 0
        licz['q_psi'] = licz['q_psi'] + 1 if pq and pq['some']['avg10'] >= 20 else 0
        licz['a_high'] = licz['a_high'] + 1 if da.get('high', 0) > 0 else 0
        if opoznienie > 3.0:
            licz['puls'] += 1
        powody = []
        if licz['avail'] > 5: powody.append('MemAvailable < 1,25 GiB > 5 s')
        if licz['psi_some'] >= 10: powody.append('PSI pamieci hosta some avg10 >= 20 przez 10 s')
        if licz['psi_full'] >= 5: powody.append('PSI pamieci hosta full avg10 >= 10 przez 5 s')
        if licz['swap'] >= 5: powody.append('swap >= 10 MiB/s przez 5 s')
        if licz['reclaim'] >= 5: powody.append('bezposredni odzysk >= 50k stron/s przez 5 s')
        if licz['q_high'] >= 5: powody.append('scope QEMU: dlawienie memory.high przez 5 s')
        if licz['q_psi'] >= 10: powody.append('scope QEMU: PSI some avg10 >= 20 przez 10 s')
        if licz['a_high'] >= 10: powody.append('scope agenta: dlawienie memory.high przez 10 s')
        for k in ('max', 'oom', 'oom_kill', 'oom_group_kill'):
            if dq.get(k, 0) > 0: powody.append(f'scope QEMU: zdarzenie {k}')
            if da.get(k, 0) > 0: powody.append(f'scope agenta: zdarzenie {k}')
        if licz['puls'] >= 2: powody.append('puls: opoznienie petli > 3 s dwukrotnie')
        vm0, ev_q0, ev_a0 = vm, ev_q, ev_a
        # liczniki zdarzen sa narastajace: porownanie z poprzednia probka (przyrost w tej sekundzie)
        if powody:
            przerwano, faza_przerwania = powody, faza
            pisz('# PRZERWANIE: ' + '; '.join(powody) + f' qemu={qp} faza={faza}')
            if not qp:
                pisz(f'# PRZERWANIE w fazie {faza}: brak procesu QEMU do zatrzymania; wynik = BLOCKED (zasoby), '
                     'nie PASS')
            for pid in qp:
                try:
                    os.kill(pid, signal.SIGTERM)
                except ProcessLookupError:
                    pass
            for _ in range(100):
                if not any(os.path.exists(f'/proc/{p}') for p in qp):
                    break
                time.sleep(0.1)
            for pid in qp:
                try:
                    os.kill(pid, signal.SIGKILL)
                    pisz(f'# SIGKILL {pid}')
                except ProcessLookupError:
                    pass
            with open(o.znacznik, 'w') as f:
                json.dump({'stan': 'BLOCKED (zasoby)', 'powody': powody, 'czas': time.strftime('%F %T'),
                           'faza': faza, 'qemu': qp, 'szczyt': szczyt, 'fazy': fazy}, f, indent=1,
                          ensure_ascii=False)
            break
    szczyt['min_avail_mib'] = szczyt.pop('min_avail') // MIB
    for k in ('qemu_rss_hwm', 'test_peak', 'agent_peak'):
        szczyt[k + '_mib'] = szczyt.pop(k) // MIB
    pisz('# koniec ' + json.dumps({'przerwano': przerwano, 'faza_przerwania': faza_przerwania,
                                    'widziany_qemu': widziany_qemu, 'szczyt': szczyt, 'fazy': fazy,
                                    'events_test': kv(test + '/memory.events'),
                                    'events_agent': kv(agent + '/memory.events')}, ensure_ascii=False))
    return 1 if przerwano else 0


if __name__ == '__main__':
    sys.exit(main())
