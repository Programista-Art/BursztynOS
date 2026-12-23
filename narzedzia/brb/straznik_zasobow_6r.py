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
Faza 6-S.5a-H: tryb ogolny (dowolne obciazenie, uruchamiany poza scope agenta) - zob. main_ogolny i
uruchom_obciazenie.py: straznik_zasobow_6r.py --scope-obciazenia brb-obc-ID.scope --scope-agenta CGROUP ...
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
    if '--scope-obciazenia' in sys.argv[1:]:      # Faza 6-S.5a-H: tryb ogolny (ponizej); tryb QEMU bez zmian
        return main_ogolny()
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


# ================================================================================================ Faza 6-S.5a-H
"""Tryb OGOLNY (Faza 6-S.5a-H): ochrona calego przeplywu pracy (budowa, testy hosta, kampanie mutacji, QEMU), nie tylko
procesu qemu-system-*. Uruchamiany POZA scope agenta (osobna jednostka uzytkownika: systemd-run --user, zob.
uruchom_obciazenie.py); sam sprawdza swoja przynaleznosc do cgroup i odmawia gotowosci (BLOCKED), gdy jest w scope
agenta albo gdy wymagane pomiary sa niedostepne.

Probkowanie co --interwal s (domyslnie 1 s); czasy trwania warunkow liczone zegarem monotonicznym. Pomiary:
  host: MemAvailable, SwapFree, PSI pamieci some/full, tempo swapu, bezposredni odzysk;
  rodzic (user@1000.service - cgroup ocenianej przez systemd-oomd): PSI pamieci some/full;
  scope agenta i scope obciazenia: memory.current/high/max, memory.events, memory.swap.current/max, PSI, procesy;
  obciazenie: czas zycia (pojawienie / znikniecie scope), postep (mtime/rozmiar pliku --plik-postepu).
Akcja: WYLACZNIE zakonczenie jawnie wskazanej scope obciazenia (nazwa brb-obc-*.scope w app.slice uzytkownika,
rozna od scope agenta i strażnika): SIGTERM -> po --czas-term s SIGKILL -> po --czas-kill s cgroup.kill tej jednej
cgroup; kazdy PID weryfikowany przez /proc/PID/cgroup i pidfd przed sygnalem. Presja agenta bez aktywnego obciazenia:
tylko alarm (plik ALARM) z prosba o kontrolowane zatrzymanie - straznik nie sygnalizuje agenta ani innych procesow.
Siostrzana jednostka strażnika NIE jest odporna na zdarzenia ogolnosystemowe (oomd moze ja wybrac, OOM jadra tez).
"""
import re as _re

PROGI_PRZYJETE = {   # Faza 6-R / 8-R0-H - bez zmian (sekundy, monotonicznie)
    'P1': ('MemAvailable hosta < 1,25 GiB', 5.0),
    'P2': ('PSI pamieci hosta some avg10 >= 20', 10.0),
    'P3': ('PSI pamieci hosta full avg10 >= 10', 5.0),
    'P4': ('swap hosta >= 2560 stron/s (10 MiB/s)', 5.0),
    'P5': ('bezposredni odzysk >= 50 000 stron/s', 5.0),
    'P6': ('scope obciazenia: dlawienie memory.high (przyrost high) nieprzerwanie', 5.0),
    'P7': ('scope obciazenia: PSI some avg10 >= 20', 10.0),
    'P8': ('scope agenta: dlawienie memory.high (przyrost high) nieprzerwanie', 10.0),
    'P9': ('zdarzenie max/oom/oom_kill/oom_group_kill (agent albo obciazenie)', 0.0),
    'P10': ('puls: opoznienie petli > 3 s dwukrotnie', 0.0),
}
PROGI_WCZESNE = {    # Faza 6-S.5a-H - NOWE, wczesniejsze niz systemd-oomd (50% przez 20 s na user@1000.service)
    'W1': ('rodzic user@1000.service: PSI full avg10 >= 20 albo some avg10 >= 30', 3.0),
    'W2': ('MemAvailable hosta < 2048 MiB', 3.0),
    'W3': ('PSI pamieci hosta some avg10 >= 10', 5.0),
    'W4': ('scope agenta: memory.current >= 85% memory.high', 3.0),
    'W5': ('scope agenta: memory.swap.current >= 50% memory.swap.max', 3.0),
    'W6': ('scope obciazenia: memory.current >= 90% memory.max albo przyrost high', 3.0),
    'W7': ('scope obciazenia: memory.swap.current >= 50% memory.swap.max (gdy swap.max > 0)', 3.0),
    'W8': ('obciazenie: brak postepu (plik postepu niezmieniony)', None),   # --brak-postepu S
    'W9': ('obciazenie: przekroczony czas (--limit)', 0.0),
    'B1': ('wymagany pomiar niedostepny (monitoring niepelny)', 3.0),
}
WYMAGANE_HOST = ('avail', 'psi_some10', 'psi_full10', 'pswp', 'pgscan')
WYMAGANE_RODZIC = ('r_some10', 'r_full10')
WYMAGANE_AGENT = ('a_cur', 'a_ev', 'a_swap')
WYMAGANE_OBC = ('o_cur', 'o_ev', 'o_swap')
NAZWA_OBCIAZENIA = _re.compile(r'^brb-obc-[A-Za-z0-9_.-]{1,80}\.scope$')
LIMIT_LOGU = 4 * MIB


def _czytaj_cg(sciezka, plik):
    return czytaj(os.path.join(sciezka, plik)) if sciezka else None


def _liczba_lub_max(t):
    if t is None:
        return None
    t = t.strip()
    return float('inf') if t == 'max' else int(t)


def pomiar_cgroup(sciezka, prefiks):
    """Pomiary jednej cgroup; brak pliku = None (nie zero)."""
    m = {}
    m[prefiks + 'cur'] = _liczba_lub_max(_czytaj_cg(sciezka, 'memory.current'))
    m[prefiks + 'high'] = _liczba_lub_max(_czytaj_cg(sciezka, 'memory.high'))
    m[prefiks + 'max'] = _liczba_lub_max(_czytaj_cg(sciezka, 'memory.max'))
    m[prefiks + 'swap'] = _liczba_lub_max(_czytaj_cg(sciezka, 'memory.swap.current'))
    m[prefiks + 'swapmax'] = _liczba_lub_max(_czytaj_cg(sciezka, 'memory.swap.max'))
    ev = _czytaj_cg(sciezka, 'memory.events')
    m[prefiks + 'ev'] = None if ev is None else {k: int(v) for k, v in (l.split() for l in ev.splitlines())}
    p = psi(os.path.join(sciezka, 'memory.pressure')) if sciezka else None
    m[prefiks + 'some10'] = p['some']['avg10'] if p else None
    m[prefiks + 'full10'] = p['full']['avg10'] if p and 'full' in p else None
    procs = _czytaj_cg(sciezka, 'cgroup.procs')
    m[prefiks + 'procs'] = None if procs is None else len(procs.split())
    return m


def pomiar(proc, rodzic, agent, obciazenie, plik_postepu=None):
    """Jedna probka (dict). proc: korzen procfs (testy: atrapa); sciezki cgroup absolutne."""
    m = {}
    mi_t = czytaj(os.path.join(proc, 'meminfo'))
    try:
        mi = {l.split(':')[0]: int(l.split()[1]) * 1024 for l in mi_t.splitlines()} if mi_t else {}
    except (ValueError, IndexError):
        mi = {}
    m['avail'] = mi.get('MemAvailable')
    m['swapfree'] = mi.get('SwapFree')
    vm_t = czytaj(os.path.join(proc, 'vmstat'))
    try:
        vm = {k: int(v) for k, v in (l.split() for l in vm_t.splitlines())} if vm_t else {}
    except ValueError:
        vm = {}
    m['pswp'] = (vm['pswpin'] + vm['pswpout']) if 'pswpin' in vm and 'pswpout' in vm else None
    m['pgscan'] = vm.get('pgscan_direct')
    ph = psi(os.path.join(proc, 'pressure/memory'))
    m['psi_some10'] = ph['some']['avg10'] if ph else None
    m['psi_full10'] = ph['full']['avg10'] if ph and 'full' in ph else None
    pr = psi(os.path.join(rodzic, 'memory.pressure')) if rodzic else None
    m['r_some10'] = pr['some']['avg10'] if pr else None
    m['r_full10'] = pr['full']['avg10'] if pr and 'full' in pr else None
    m.update(pomiar_cgroup(agent, 'a_'))
    m['o_istnieje'] = bool(obciazenie) and os.path.isdir(obciazenie)
    m.update(pomiar_cgroup(obciazenie if m['o_istnieje'] else None, 'o_'))
    if plik_postepu:
        try:
            st = os.stat(plik_postepu)
            m['postep'] = (st.st_mtime_ns, st.st_size)
        except OSError:
            m['postep'] = None
    return m


class OcenaOgolna:
    """Decyzje strażnika na podstawie probek (czysta logika - testowana na pomiarach syntetycznych).
    probka(m, t) -> (akcja, powody): akcja 'brak' | 'zakoncz' (scope obciazenia) | 'alarm-agenta' | 'blocked'."""

    def __init__(self, brak_postepu=None, limit=None, t0=0.0):
        self.od = {}                    # kod warunku -> czas monotoniczny poczatku
        self.pop = None                 # poprzednia probka
        self.t_pop = None
        self.brak_postepu = brak_postepu
        self.limit = limit
        self.t0 = t0
        self.puls = 0
        self.postep = (None, t0)        # (wartosc, czas ostatniej zmiany)

    def _trwa(self, kod, warunek, t, czas):
        if not warunek:
            self.od.pop(kod, None)
            return False
        start = self.od.setdefault(kod, t)
        return t - start >= czas

    @staticmethod
    def _przyrost(ev, ev_pop, k):
        if not ev or not ev_pop:
            return 0
        return max(ev.get(k, 0) - ev_pop.get(k, 0), 0)

    def probka(self, m, t, opoznienie=0.0):
        p = self.pop or m
        dt = max((t - self.t_pop) if self.t_pop is not None else 1.0, 1e-3)
        aktywne = bool(m.get('o_istnieje'))
        wymagane = WYMAGANE_HOST + WYMAGANE_RODZIC + WYMAGANE_AGENT + (WYMAGANE_OBC if aktywne else ())
        braki = [k for k in wymagane if m.get(k) is None]
        glob, agent, obc = [], [], []
        if self._trwa('B1', bool(braki), t, PROGI_WCZESNE['B1'][1]):
            self.pop, self.t_pop = m, t
            return 'blocked', [f"B1: {PROGI_WCZESNE['B1'][0]}: {','.join(braki)}"]

        def g(kod, warunek, lista, czas=None):
            opis, cz = (PROGI_PRZYJETE.get(kod) or PROGI_WCZESNE.get(kod))
            if self._trwa(kod, warunek, t, cz if czas is None else czas):
                lista.append(f'{kod}: {opis}')

        def v(k):
            return m.get(k)
        avail, s10, f10 = v('avail'), v('psi_some10'), v('psi_full10')
        swap_s = ((v('pswp') - p['pswp']) / dt) if v('pswp') is not None and p.get('pswp') is not None else 0
        rec_s = ((v('pgscan') - p['pgscan']) / dt) if v('pgscan') is not None and p.get('pgscan') is not None else 0
        # przyjete (6-R)
        g('P1', avail is not None and avail < 1.25 * GIB, glob)
        g('P2', s10 is not None and s10 >= 20, glob)
        g('P3', f10 is not None and f10 >= 10, glob)
        g('P4', swap_s >= 2560, glob)
        g('P5', rec_s >= 50000, glob)
        g('P6', aktywne and self._przyrost(v('o_ev'), p.get('o_ev'), 'high') > 0, obc)
        g('P7', aktywne and (v('o_some10') or 0) >= 20, obc)
        g('P8', self._przyrost(v('a_ev'), p.get('a_ev'), 'high') > 0, agent)
        for k in ('max', 'oom', 'oom_kill', 'oom_group_kill'):
            if self._przyrost(v('a_ev'), p.get('a_ev'), k):
                agent.append(f'P9: scope agenta: zdarzenie {k}')
            if aktywne and self._przyrost(v('o_ev'), p.get('o_ev'), k):
                obc.append(f'P9: scope obciazenia: zdarzenie {k}')
        if opoznienie > 3.0:
            self.puls += 1
        if self.puls >= 2:
            glob.append('P10: ' + PROGI_PRZYJETE['P10'][0])
        # wczesne (6-S.5a-H)
        g('W1', (v('r_full10') or 0) >= 20 or (v('r_some10') or 0) >= 30, glob)
        g('W2', avail is not None and avail < 2048 * MIB, glob)
        g('W3', s10 is not None and s10 >= 10, glob)
        ah = v('a_high')
        g('W4', ah not in (None, float('inf')) and v('a_cur') is not None and v('a_cur') >= 0.85 * ah, agent)
        asm = v('a_swapmax')
        g('W5', asm not in (None, float('inf'), 0) and (v('a_swap') or 0) >= 0.5 * asm, agent)
        if aktywne:
            om = v('o_max')
            g('W6', (om not in (None, float('inf')) and (v('o_cur') or 0) >= 0.9 * om) or
              self._przyrost(v('o_ev'), p.get('o_ev'), 'high') > 0, obc)
            osm = v('o_swapmax')
            g('W7', osm not in (None, float('inf'), 0) and (v('o_swap') or 0) >= 0.5 * osm, obc)
            if self.brak_postepu is not None and 'postep' in m:
                if m['postep'] != self.postep[0]:
                    self.postep = (m['postep'], t)
                if t - self.postep[1] >= self.brak_postepu:
                    obc.append(f'W8: {PROGI_WCZESNE["W8"][0]} przez {self.brak_postepu:.0f} s')
            if self.limit is not None and t - self.t0 >= self.limit:
                obc.append(f'W9: {PROGI_WCZESNE["W9"][0]} ({self.limit:.0f} s)')
        self.pop, self.t_pop = m, t
        if aktywne and (glob or obc or agent):
            return 'zakoncz', glob + obc + agent
        if agent or glob:
            return 'alarm-agenta', glob + agent
        return 'brak', []


def cgroup_procesu(pid, proc='/proc'):
    t = czytaj(f'{proc}/{pid}/cgroup')
    if not t:
        return None
    for l in t.splitlines():
        if l.startswith('0::'):
            return l[3:].strip()
    return None


def zweryfikuj_cel(obciazenie, agent, wlasny, app=APP, korzen_cg='/sys/fs/cgroup'):
    """Cel sygnalow: TYLKO scope brb-obc-*.scope bezposrednio w app.slice uzytkownika, rozna od agenta i strażnika,
    niebedaca ich przodkiem ani potomkiem. Zwraca (ok, powod)."""
    if not obciazenie:
        return False, 'brak sciezki obciazenia'
    sc = os.path.realpath(obciazenie)
    if not os.path.isabs(obciazenie) or obciazenie != os.path.normpath(obciazenie) or sc != obciazenie:
        return False, 'sciezka obciazenia nie jest absolutna i kanoniczna (.., //, dowiazanie)'
    if os.path.dirname(sc) != os.path.join(app, 'app.slice'):
        return False, f'scope obciazenia poza {app}/app.slice'
    if not NAZWA_OBCIAZENIA.match(os.path.basename(sc)):
        return False, 'nazwa scope obciazenia spoza wzorca brb-obc-*.scope'
    for nazwa, inna in (('agenta', agent), ('strażnika', wlasny)):
        if not inna:
            return False, f'nieznana cgroup {nazwa}'
        inna = os.path.normpath(inna)
        if sc == inna or sc.startswith(inna + '/') or inna.startswith(sc + '/'):
            return False, f'scope obciazenia pokrywa sie z cgroup {nazwa}'
    if not sc.startswith(korzen_cg + '/'):
        return False, 'scope obciazenia poza hierarchia cgroup'
    return True, 'ok'


def zakoncz_scope(obciazenie, agent, wlasny, pisz, czas_term=10.0, czas_kill=5.0, app=APP, korzen_cg='/sys/fs/cgroup'):
    """Ograniczona eskalacja: SIGTERM -> SIGKILL -> cgroup.kill, wylacznie PID-y nalezace do zweryfikowanej scope."""
    ok, powod = zweryfikuj_cel(obciazenie, agent, wlasny, app, korzen_cg)
    raport = {'cel': obciazenie, 'weryfikacja': powod, 'sigterm': [], 'sigkill': [], 'odrzucone_pid': [],
              'cgroup_kill': False, 'pozostale': None}
    if not ok:
        pisz(f'# ODMOWA zakonczenia: {powod}')
        return raport
    wzgledna = '/' + os.path.relpath(obciazenie, korzen_cg)

    def sygnalizuj(sig, lista):
        for pid in (czytaj(os.path.join(obciazenie, 'cgroup.procs')) or '').split():
            pid = int(pid)
            try:
                fd = os.pidfd_open(pid)
            except OSError:
                continue
            try:
                if cgroup_procesu(pid) != wzgledna:      # po otwarciu pidfd: PID nie moze zostac ponownie uzyty
                    raport['odrzucone_pid'].append(pid)
                    continue
                signal.pidfd_send_signal(fd, sig)
                lista.append(pid)
            except OSError:
                pass
            finally:
                os.close(fd)

    def pusta(limit):
        koniec = time.monotonic() + limit
        while time.monotonic() < koniec:
            if not os.path.isdir(obciazenie) or not (czytaj(os.path.join(obciazenie, 'cgroup.procs')) or '').split():
                return True
            time.sleep(0.1)
        return not os.path.isdir(obciazenie) or not (czytaj(os.path.join(obciazenie, 'cgroup.procs')) or '').split()

    sygnalizuj(signal.SIGTERM, raport['sigterm'])
    pisz(f'# SIGTERM {raport["sigterm"]} odrzucone={raport["odrzucone_pid"]}')
    if not pusta(czas_term):
        sygnalizuj(signal.SIGKILL, raport['sigkill'])
        pisz(f'# SIGKILL {raport["sigkill"]}')
        if not pusta(czas_kill):
            ok2, powod2 = zweryfikuj_cel(obciazenie, agent, wlasny, app, korzen_cg)
            if ok2:
                try:
                    with open(os.path.join(obciazenie, 'cgroup.kill'), 'w') as f:
                        f.write('1')
                    raport['cgroup_kill'] = True
                    pisz('# cgroup.kill')
                except OSError as e:
                    pisz(f'# cgroup.kill nieudane: {e}')
            pusta(czas_kill)
    raport['pozostale'] = (czytaj(os.path.join(obciazenie, 'cgroup.procs')) or '').split() if os.path.isdir(obciazenie) else []
    return raport


def czas_startu(pid, proc='/proc'):
    """Pole 22 /proc/PID/stat (starttime, takty od rozruchu) - z PID tworzy tozsamosc odporna na ponowne uzycie PID."""
    t = czytaj(f'{proc}/{pid}/stat')
    if not t or ')' not in t:
        return None
    try:
        return int(t.rsplit(')', 1)[1].split()[19])
    except (IndexError, ValueError):
        return None


class TozsamoscUruchamiacza:
    """Faza 6-S.5a-SHM (warunek wstepny): stabilna tozsamosc procesu uruchamiacza. pidfd otwierany PO stronie strażnika,
    a nastepnie czas startu porownywany z podanym przez uruchamiacz: niezgodnosc (PID ponownie uzyty przed otwarciem
    pidfd) = tozsamosc nieaktualna. Od tej chwili pidfd wskazuje dokladnie ten proces - koniec procesu = POLLIN."""
    def __init__(self, pid, start, proc='/proc'):
        self.pid, self.start = pid, start
        self.fd = os.pidfd_open(pid)                      # ESRCH -> OSError (proces juz nie istnieje)
        rzecz = czas_startu(pid, proc)
        if rzecz != start:
            os.close(self.fd)
            raise ValueError(f'czas startu PID {pid}: {rzecz} != {start} (PID ponownie uzyty albo bledna tozsamosc)')

    def zyje(self):
        import select
        p = select.poll()
        p.register(self.fd, select.POLLIN)
        return not p.poll(0)


class LogOgraniczony:
    """Log z jednym rotowaniem: <= 2 * limit bajtow na dysku."""
    def __init__(self, sciezka, limit=LIMIT_LOGU):
        self.sciezka, self.limit = sciezka, limit
        self.f = open(sciezka, 'a', buffering=1)

    def __call__(self, s):
        self.f.write(f'{time.monotonic():.1f} {time.strftime("%H:%M:%S")} {s}\n')
        if self.f.tell() > self.limit:
            self.f.close()
            os.replace(self.sciezka, self.sciezka + '.1')
            self.f = open(self.sciezka, 'a', buffering=1)


def _zapisz_json(sciezka, obiekt):
    tmp = sciezka + '.tmp'
    with open(tmp, 'w') as f:
        json.dump(obiekt, f, indent=1, ensure_ascii=False, default=str)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, sciezka)


def main_ogolny(argv=None):
    a = argparse.ArgumentParser(description='straznik zasobow - tryb ogolny (6-S.5a-H)')
    a.add_argument('--scope-obciazenia', required=True, help='nazwa brb-obc-*.scope w app.slice')
    a.add_argument('--scope-agenta', required=True, help='sciezka cgroup agenta (absolutna /sys/fs/cgroup/...)')
    a.add_argument('--rodzic', default=APP)
    a.add_argument('--proc', default='/proc')
    a.add_argument('--korzen-cg', default='/sys/fs/cgroup')
    a.add_argument('--wyjscie', required=True)
    a.add_argument('--znacznik', required=True, help='JSON: BLOCKED/przerwanie (tylko przy interwencji)')
    a.add_argument('--gotowosc', required=True, help='JSON zapisywany po pozytywnej kontroli wstepnej')
    a.add_argument('--podsumowanie', help='JSON podsumowania na koncu')
    a.add_argument('--alarm', help='JSON alarmu agenta (prosba o kontrolowane zatrzymanie)')
    a.add_argument('--interwal', type=float, default=1.0)
    a.add_argument('--limit', type=float, default=7200)
    a.add_argument('--czekaj-na-scope', type=float, default=120)
    a.add_argument('--brak-postepu', type=float)
    a.add_argument('--plik-postepu')
    a.add_argument('--czas-term', type=float, default=10.0)
    a.add_argument('--czas-kill', type=float, default=5.0)
    a.add_argument('--pozwol-w-agencie', action='store_true', help='TYLKO testy na atrapach: bez wymogu separacji')
    a.add_argument('--pid-uruchamiacza', type=int, help='PID uruchamiacza (nadzor zycia przez pidfd)')
    a.add_argument('--start-uruchamiacza', type=int, help='czas startu uruchamiacza (pole 22 /proc/PID/stat)')
    a.add_argument('--koniec-uruchamiacza', help='plik zapisywany przez uruchamiacz przy NORMALNYM zakonczeniu')
    a.add_argument('--karencja-startu', type=float, default=5.0,
                   help='po smierci uruchamiacza przed startem obciazenia: czekanie na scope bedaca juz w drodze')
    a.add_argument('--nonce', help='6-S.5a akceptacja: identyfikator autoryzacji startu tego uruchomienia')
    a.add_argument('--potwierdzenie', help='JSON potwierdzenia przejecia nadzoru nad scope (bramka wejscia obciazenia)')
    o = a.parse_args(argv)
    if o.potwierdzenie and (not o.nonce or o.pid_uruchamiacza is None):
        print('straznik: --potwierdzenie wymaga --nonce i tozsamosci uruchamiacza', file=sys.stderr)
        return 2
    pisz = LogOgraniczony(o.wyjscie)
    app = o.rodzic
    obciazenie = os.path.join(app, 'app.slice', o.scope_obciazenia)
    wlasny_wzgl = cgroup_procesu('self') or cgroup_procesu(os.getpid())
    wlasny = os.path.join(o.korzen_cg, (wlasny_wzgl or '').lstrip('/')) if wlasny_wzgl else None
    agent = os.path.normpath(o.scope_agenta)
    pisz(f'# start tryb=ogolny pid={os.getpid()} wlasna_cgroup={wlasny} agent={agent} obciazenie={obciazenie} '
         f'rodzic={app} progi_przyjete={list(PROGI_PRZYJETE)} progi_wczesne={list(PROGI_WCZESNE)}')

    def blocked(powod, dodatki=None):
        pisz(f'# BLOCKED: {powod}')
        _zapisz_json(o.znacznik, {'stan': 'BLOCKED', 'powod': powod, 'czas': time.strftime('%F %T'), **(dodatki or {})})
        return 5
    # ---- kontrola wstepna: separacja od agenta i dostepnosc pomiarow
    if not o.pozwol_w_agencie:
        if not wlasny:
            return blocked('nieznana wlasna cgroup strażnika')
        w, ag = os.path.normpath(wlasny), agent
        if w == ag or w.startswith(ag + '/') or ag.startswith(w + '/'):
            return blocked(f'straznik dziala w cgroup agenta ({w}) - brak niezaleznosci')
    if not os.path.isdir(agent):
        return blocked(f'brak cgroup agenta {agent}')
    ok, powod = zweryfikuj_cel(obciazenie, agent, wlasny or '/nieznana', app, o.korzen_cg)
    if not ok:
        return blocked(f'niedozwolony cel: {powod}')
    uruch = None
    if o.pid_uruchamiacza is not None:
        if o.start_uruchamiacza is None or not o.koniec_uruchamiacza:
            return blocked('tozsamosc uruchamiacza niepelna (wymagane PID, czas startu i plik konca)')
        try:
            uruch = TozsamoscUruchamiacza(o.pid_uruchamiacza, o.start_uruchamiacza)
        except (OSError, ValueError) as e:
            return blocked(f'tozsamosc uruchamiacza nieaktualna albo proces nie istnieje: {e}')
    m0 = pomiar(o.proc, app, agent, obciazenie, o.plik_postepu)
    braki = [k for k in WYMAGANE_HOST + WYMAGANE_RODZIC + WYMAGANE_AGENT if m0.get(k) is None]
    if braki:
        return blocked('wymagane pomiary niedostepne przy starcie: ' + ','.join(braki))
    _zapisz_json(o.gotowosc, {'stan': 'GOTOWY', 'pid': os.getpid(), 'cgroup_strażnika': wlasny, 'agent': agent,
                              'obciazenie': obciazenie, 'rodzic': app, 'czas': time.strftime('%F %T'),
                              'progi_przyjete': PROGI_PRZYJETE, 'progi_wczesne': PROGI_WCZESNE})
    pisz(f'# GOTOWY pomiar0={json.dumps(m0, default=str)}')
    stop = {'v': False}
    signal.signal(signal.SIGTERM, lambda *_: stop.__setitem__('v', True))
    signal.signal(signal.SIGINT, lambda *_: stop.__setitem__('v', True))
    t_start = time.monotonic()
    oc = OcenaOgolna(o.brak_postepu, None, t_start)
    szczyt = {'min_avail_mib': 1 << 40, 'max_psi_some10': 0.0, 'max_rodzic_full10': 0.0, 'max_rodzic_some10': 0.0,
              'agent_cur_max_mib': 0, 'agent_swap_max_mib': 0, 'obc_cur_max_mib': 0, 'obc_swap_max_mib': 0,
              'obc_procs_max': 0}
    zycie = {'pojawienie_s': None, 'znikniecie_s': None}
    wynik, alarmy, t_pop = 0, 0, time.monotonic()
    while not stop['v']:
        time.sleep(o.interwal)
        t = time.monotonic()
        opoznienie = t - t_pop - o.interwal
        t_pop = t
        if uruch is not None and not uruch.zyje():
            normalnie = os.path.exists(o.koniec_uruchamiacza)
            zycie['koniec_uruchamiacza_s'] = round(t - t_start, 1)
            zycie['uruchamiacz'] = 'normalnie' if normalnie else 'nieoczekiwanie'
            os.close(uruch.fd)
            uruch = None
            if normalnie:
                pisz('# uruchamiacz zakonczyl sie normalnie (plik konca obecny)')
                if not os.path.isdir(obciazenie):
                    wynik = 0 if zycie['pojawienie_s'] is not None else 2
                    break
            else:
                pisz('# uruchamiacz zakonczyl sie NIEOCZEKIWANIE (brak pliku konca)')
                karencja = time.monotonic() + (0 if os.path.isdir(obciazenie) else o.karencja_startu)
                while not os.path.isdir(obciazenie) and time.monotonic() < karencja:
                    time.sleep(min(o.interwal, 0.2))
                if os.path.isdir(obciazenie):
                    raport = zakoncz_scope(obciazenie, agent, wlasny or '/nieznana', pisz, o.czas_term, o.czas_kill,
                                           app, o.korzen_cg)
                    blocked('uruchamiacz zakonczyl sie nieoczekiwanie - obciazenie zakonczone przez strażnika',
                            {'akcja': 'smierc-uruchamiacza', 'zakonczenie': raport, 'szczyt': szczyt, 'zycie': zycie})
                else:
                    blocked('uruchamiacz zakonczyl sie nieoczekiwanie przed startem obciazenia - brak obciazenia',
                            {'akcja': 'smierc-uruchamiacza', 'zakonczenie': None, 'zycie': zycie})
                wynik = 5
                break
        m = pomiar(o.proc, app, agent, obciazenie, o.plik_postepu)
        if m['o_istnieje'] and zycie['pojawienie_s'] is None:
            zycie['pojawienie_s'] = round(t - t_start, 1)
            oc.limit, oc.t0, oc.postep = o.limit, t, (None, t)
            pisz(f'# obciazenie pojawilo sie po {zycie["pojawienie_s"]} s')
            # Bramka wejscia (6-S.5a akceptacja): potwierdzenie przejecia nadzoru TYLKO gdy uruchamiacz nadal zyje
            # (tozsamosc pidfd sprawdzona na poczatku tej iteracji). Po nieoczekiwanej smierci uruchamiacza petla
            # konczy sie wyzej i potwierdzenie nigdy nie powstaje - spozniona scope nie przejdzie bramki.
            if o.potwierdzenie and uruch is not None and uruch.zyje():
                _zapisz_json(o.potwierdzenie, {'stan': 'NADZOR', 'nonce': o.nonce, 'scope': obciazenie,
                                               'pid_straznika': os.getpid(),
                                               'start_straznika': czas_startu(os.getpid()),
                                               'pid_uruchamiacza': o.pid_uruchamiacza,
                                               'start_uruchamiacza': o.start_uruchamiacza,
                                               'czas': time.strftime('%F %T')})
                zycie['potwierdzenie_s'] = round(t - t_start, 1)
                pisz('# potwierdzenie nadzoru zapisane')
        if zycie['pojawienie_s'] is not None and not m['o_istnieje']:
            zycie['znikniecie_s'] = round(t - t_start, 1)
            pisz(f'# obciazenie zakonczone (scope zniknela) po {zycie["znikniecie_s"]} s')
            break
        if zycie['pojawienie_s'] is None and t - t_start > o.czekaj_na_scope:
            pisz('# scope obciazenia nie pojawila sie - koniec')
            wynik = 2
            break
        mib = lambda x: int(x // MIB) if isinstance(x, (int, float)) and x != float('inf') else -1  # noqa: E731
        if m['avail'] is not None:
            szczyt['min_avail_mib'] = min(szczyt['min_avail_mib'], mib(m['avail']))
        for kk, src in (('max_psi_some10', 'psi_some10'), ('max_rodzic_full10', 'r_full10'), ('max_rodzic_some10', 'r_some10')):
            szczyt[kk] = max(szczyt[kk], m.get(src) or 0.0)
        for kk, src in (('agent_cur_max_mib', 'a_cur'), ('agent_swap_max_mib', 'a_swap'), ('obc_cur_max_mib', 'o_cur'),
                        ('obc_swap_max_mib', 'o_swap')):
            szczyt[kk] = max(szczyt[kk], mib(m.get(src) or 0))
        szczyt['obc_procs_max'] = max(szczyt['obc_procs_max'], m.get('o_procs') or 0)
        pisz(f"avail={mib(m['avail'])}M psi10={m['psi_some10']}/{m['psi_full10']} R:psi10={m['r_some10']}/{m['r_full10']} "
             f"A:cur={mib(m['a_cur'])}M swap={mib(m['a_swap'])}M ev={m['a_ev']} "
             f"O:{'tak' if m['o_istnieje'] else 'nie'} cur={mib(m['o_cur'])}M swap={mib(m['o_swap'])}M ev={m['o_ev']} "
             f"procs={m['o_procs']} lag={opoznienie:.2f}")
        akcja, powody = oc.probka(m, t, opoznienie)
        if akcja == 'brak':
            continue
        if akcja == 'alarm-agenta':
            alarmy += 1
            pisz('# ALARM AGENTA (bez aktywnego obciazenia): ' + '; '.join(powody))
            if o.alarm:
                _zapisz_json(o.alarm, {'stan': 'ALARM-AGENTA', 'powody': powody, 'czas': time.strftime('%F %T'),
                                       'prosba': 'kontrolowane zatrzymanie pracy agenta; straznik niczego nie zabija'})
            continue
        # 'zakoncz' albo 'blocked' (utrata monitoringu): zatrzymanie obciazenia, jesli aktywne
        pisz(f'# PRZERWANIE ({akcja}): ' + '; '.join(powody))
        raport = zakoncz_scope(obciazenie, agent, wlasny or '/nieznana', pisz, o.czas_term, o.czas_kill, app,
                               o.korzen_cg) if m['o_istnieje'] else None
        blocked('; '.join(powody), {'akcja': akcja, 'zakonczenie': raport, 'szczyt': szczyt, 'zycie': zycie})
        wynik = 5
        break
    podsum = {'wynik': {0: 'OK', 2: 'BRAK-OBCIAZENIA', 5: 'BLOCKED'}.get(wynik, wynik), 'szczyt': szczyt,
              'zycie': zycie, 'alarmy_agenta': alarmy, 'events_agenta_koniec': kv(os.path.join(agent, 'memory.events'))}
    pisz('# koniec ' + json.dumps(podsum, ensure_ascii=False, default=str))
    if o.podsumowanie:
        _zapisz_json(o.podsumowanie, podsum)
    return wynik


if __name__ == '__main__':
    sys.exit(main())
