#!/usr/bin/env python3
"""Faza 6-S.5a-H: lekkie testy trybu ogolnego strażnika zasobow i uruchamiacza obciazen.

BEZ wyczerpywania pamieci hosta, bez wywolywania OOM, bez programow alokujacych pamiec: presja jest SYNTETYCZNA
(pomiary podawane logice OcenaOgolna albo atrapy /proc i cgroup w katalogu tymczasowym), a prawdziwe scope zawieraja
wylacznie male procesy (sleep / print). Scenariusze:
  S1-S9  logika progow na pomiarach syntetycznych (normalny przebieg, niski MemAvailable, PSI hosta, PSI rodzica,
         presja agenta bez i z obciazeniem, presja obciazenia, brak pomiaru, brak postepu, limit czasu, krotkie skoki)
  C1-C4  proces strażnika na atrapach: brak cgroup przy starcie -> BLOCKED; zakonczenie obciazenia w trakcie
         monitoringu -> OK; utrata pomiaru w trakcie -> BLOCKED + odmowa sygnalu dla PID spoza scope;
         strażnik w scope agenta -> BLOCKED (brak niezaleznosci)
  V1     weryfikacja celu (nazwa, slice, agent, strażnik, przodek/potomek, dowiazanie)
  D1     eskalacja SIGTERM -> SIGKILL na PRAWDZIWEJ malej scope brb-obc-* (proces ignorujacy SIGTERM); proces
         kontrolny poza scope przezywa
  E1-E3  uruchamiacz: normalne obciazenie (strażnik w osobnej jednostce - rzeczywista cgroup), awaria strażnika
         (SIGKILL jednostki) -> obciazenie zakonczone, BLOCKED; interwencja strażnika (brak postepu) -> BLOCKED
  L1-L4b nadzor zycia uruchamiacza (6-S.5a-SHM)
  M1-M18 bramka wejscia obciazenia (6-S.5a akceptacja): autoryzacja, nonce, swiezosc, scope, zycie nadzorcow,
         potwierdzenie strażnika, scope utworzona po karencji (prawdziwe scope), normalny przebieg
Uzycie: test_straznik_ogolny.py KATALOG_WYJSCIA [grupy: S C V D E L M]
"""
import json
import os
import shutil
import signal
import subprocess
import sys
import time

TU = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, TU)
import straznik_zasobow_6r as S  # noqa: E402

MIB, GIB = S.MIB, S.GIB
ok = fail = 0
WYNIKI = []


def sprawdz(warunek, opis):
    global ok, fail
    if warunek:
        ok += 1
    else:
        fail += 1
        print(f'FAIL {opis}', flush=True)
    WYNIKI.append((bool(warunek), opis))


def spokojny(**zm):
    m = {'avail': 4 * GIB, 'swapfree': 4 * GIB, 'pswp': 0, 'pgscan': 0, 'psi_some10': 0.0, 'psi_full10': 0.0,
         'r_some10': 0.0, 'r_full10': 0.0, 'a_cur': 900 * MIB, 'a_high': 2560 * MIB, 'a_max': 3 * GIB, 'a_swap': 0,
         'a_swapmax': 512 * MIB, 'a_ev': {'high': 0, 'max': 0, 'oom': 0, 'oom_kill': 0, 'oom_group_kill': 0},
         'a_some10': 0.0, 'a_full10': 0.0, 'a_procs': 5, 'o_istnieje': True, 'o_cur': 50 * MIB, 'o_high': 768 * MIB,
         'o_max': GIB, 'o_swap': 0, 'o_swapmax': 0, 'o_ev': {'high': 0, 'max': 0, 'oom': 0, 'oom_kill': 0,
                                                             'oom_group_kill': 0},
         'o_some10': 0.0, 'o_full10': 0.0, 'o_procs': 2}
    m.update(zm)
    return m


def przebieg(probki, dt=1.0, **kw):
    """probki: lista dict albo funkcja(i)->dict; zwraca liste (t, akcja, powody)."""
    oc = S.OcenaOgolna(t0=0.0, **kw)
    wynik = []
    for i, m in enumerate(probki):
        t = i * dt
        akcja, powody = oc.probka(m, t)
        wynik.append((t, akcja, powody))
    return wynik


def pierwsza(w, akcja):
    for t, a, p in w:
        if a == akcja:
            return t, p
    return None, None


def grupa_S():
    # S1 normalny przebieg: 60 spokojnych probek -> brak akcji
    w = przebieg([spokojny() for _ in range(60)])
    sprawdz(all(a == 'brak' for _, a, _ in w), 'S1 spokojny przebieg bez akcji')
    # S2 niski MemAvailable: 1,8 GiB -> W2 po >= 3 s (nie wczesniej); 1,0 GiB -> takze W2 przed P1 (5 s)
    w = przebieg([spokojny(avail=1800 * MIB) for _ in range(10)])
    t, p = pierwsza(w, 'zakoncz')
    sprawdz(t == 3.0 and any(x.startswith('W2') for x in p), f'S2a W2 po 3 s: {t} {p}')
    w = przebieg([spokojny(avail=1000 * MIB) for _ in range(10)])
    t, p = pierwsza(w, 'zakoncz')
    sprawdz(t == 3.0 and any(x.startswith('W2') for x in p), f'S2b MemAvailable 1 GiB: W2 przed P1 {t} {p}')
    oc = S.OcenaOgolna(t0=0.0)
    oc.probka(spokojny(avail=1000 * MIB), 0.0)
    for t in (1.0, 2.0, 3.0, 4.0, 5.0):
        akcja, p = oc.probka(spokojny(avail=1000 * MIB), t)
    sprawdz(any(x.startswith('P1') for x in p), f'S2c P1 (przyjety) nadal aktywny po 5 s: {p}')
    # S3 PSI hosta: some 12 -> W3 po 5 s; some 25 -> W3 (5 s) i P2 (10 s) nie oslabione
    w = przebieg([spokojny(psi_some10=12.0) for _ in range(8)])
    t, p = pierwsza(w, 'zakoncz')
    sprawdz(t == 5.0 and any(x.startswith('W3') for x in p), f'S3a PSI hosta some 12 -> W3 po 5 s: {t} {p}')
    w = przebieg([spokojny(psi_full10=11.0) for _ in range(8)])
    t, p = pierwsza(w, 'zakoncz')
    sprawdz(t == 5.0 and any(x.startswith('P3') for x in p), f'S3b PSI hosta full 11 -> P3 po 5 s: {t} {p}')
    # S4 PSI rodzica (user@1000.service): full 25 -> W1 po 3 s; some 35 -> W1; full 19,9 / some 29,9 -> brak
    for nazwa, zm, oczek in (('S4a full 25', {'r_full10': 25.0}, 3.0), ('S4b some 35', {'r_some10': 35.0}, 3.0),
                             ('S4c ponizej progow', {'r_full10': 19.9, 'r_some10': 29.9}, None)):
        w = przebieg([spokojny(**zm) for _ in range(30)])
        t, p = pierwsza(w, 'zakoncz')
        sprawdz(t == oczek and (oczek is None or any(x.startswith('W1') for x in p)), f'{nazwa}: {t} {p}')
    # oomd: 50% przez 20 s. Profil rosnacy 10/s: W1 (full >= 20) przed osiagnieciem 50 i przed uplywem 20 s
    w = przebieg([spokojny(r_full10=min(10.0 * i, 90.0)) for i in range(30)])
    t, p = pierwsza(w, 'zakoncz')
    sprawdz(t is not None and t <= 5.0, f'S4d W1 przed warunkiem oomd (50% / 20 s): t={t}')
    # S5 presja agenta: bez obciazenia -> tylko alarm; z obciazeniem -> zakonczenie obciazenia
    w = przebieg([spokojny(o_istnieje=False, a_cur=2300 * MIB) for _ in range(6)])
    t, p = pierwsza(w, 'alarm-agenta')
    sprawdz(t == 3.0 and pierwsza(w, 'zakoncz')[0] is None, f'S5a agent bez obciazenia -> alarm {t} {p}')
    w = przebieg([spokojny(a_cur=2300 * MIB) for _ in range(6)])
    t, p = pierwsza(w, 'zakoncz')
    sprawdz(t == 3.0 and any(x.startswith('W4') for x in p), f'S5b agent z obciazeniem -> zakoncz {t} {p}')
    w = przebieg([spokojny(o_istnieje=False, a_swap=300 * MIB) for _ in range(6)])
    sprawdz(pierwsza(w, 'alarm-agenta')[0] == 3.0, 'S5c swap agenta >= 50% -> alarm po 3 s')
    w = przebieg([spokojny(o_istnieje=False, a_ev={'high': i, 'max': 0, 'oom': 0, 'oom_kill': 0,
                                                    'oom_group_kill': 0}) for i in range(13)])
    t, p = pierwsza(w, 'alarm-agenta')
    sprawdz(t == 11.0 and any(x.startswith('P8') for x in p), f'S5d dlawienie agenta 10 s (przyrost od probki 1) -> P8 {t}')
    # S6 presja obciazenia: memory.current >= 90% max -> W6 po 3 s; przyrost high -> W6; oom_kill -> P9 natychmiast
    w = przebieg([spokojny(o_cur=950 * MIB) for _ in range(6)])
    t, p = pierwsza(w, 'zakoncz')
    sprawdz(t == 3.0 and any(x.startswith('W6') for x in p), f'S6a obciazenie >= 90% max: {t} {p}')
    w = przebieg([spokojny(o_ev={'high': i, 'max': 0, 'oom': 0, 'oom_kill': 0, 'oom_group_kill': 0}) for i in range(8)])
    t, p = pierwsza(w, 'zakoncz')
    sprawdz(t == 4.0 and any(x.startswith('W6') for x in p), f'S6b dlawienie obciazenia (przyrost od probki 1): {t} {p}')
    ev = [{'high': 0, 'max': 0, 'oom': 0, 'oom_kill': 0, 'oom_group_kill': 0}] * 3 + \
         [{'high': 0, 'max': 1, 'oom': 1, 'oom_kill': 1, 'oom_group_kill': 0}]
    w = przebieg([spokojny(o_ev=e) for e in ev])
    t, p = pierwsza(w, 'zakoncz')
    sprawdz(t == 3.0 and any('oom_kill' in x for x in p), f'S6c oom_kill obciazenia -> natychmiast {t} {p}')
    w = przebieg([spokojny(o_swapmax=256 * MIB, o_swap=200 * MIB) for _ in range(5)])
    sprawdz(pierwsza(w, 'zakoncz')[0] == 3.0, 'S6d swap obciazenia >= 50% swap.max -> W7')
    # S7 brak pomiaru: rodzic PSI None -> blocked po 3 s; brak pomiaru obciazenia tylko gdy aktywne
    w = przebieg([spokojny(r_some10=None) for _ in range(6)])
    t, p = pierwsza(w, 'blocked')
    sprawdz(t == 3.0 and 'r_some10' in p[0], f'S7a brak PSI rodzica -> BLOCKED po 3 s {t} {p}')
    w = przebieg([spokojny(o_istnieje=False, o_cur=None, o_ev=None, o_swap=None) for _ in range(6)])
    sprawdz(all(a == 'brak' for _, a, _ in w), 'S7b brak pomiarow obciazenia przed jego startem - nie blokuje')
    w = przebieg([spokojny(a_ev=None) for _ in range(6)])
    sprawdz(pierwsza(w, 'blocked')[0] == 3.0, 'S7c brak memory.events agenta -> BLOCKED')
    # S8 brak postepu i limit czasu
    w = przebieg([dict(spokojny(), postep=(1, 1)) for _ in range(10)], brak_postepu=5.0)
    t, p = pierwsza(w, 'zakoncz')
    sprawdz(t == 5.0 and any(x.startswith('W8') for x in p), f'S8a brak postepu 5 s: {t} {p}')
    w = przebieg([dict(spokojny(), postep=(i, i)) for i in range(10)], brak_postepu=5.0)
    sprawdz(pierwsza(w, 'zakoncz')[0] is None, 'S8b postep rosnacy - bez akcji')
    w = przebieg([spokojny() for _ in range(10)], limit=6.0)
    t, p = pierwsza(w, 'zakoncz')
    sprawdz(t == 6.0 and any(x.startswith('W9') for x in p), f'S8c limit czasu: {t}')
    # S9 krotkie skoki (2 s) ponizej czasu trwania - bez akcji (warunek zerowany monotonicznie)
    seria = [spokojny(r_full10=40.0 if i % 4 in (1, 2) else 0.0) for i in range(30)]
    w = przebieg(seria)
    sprawdz(pierwsza(w, 'zakoncz')[0] is None, 'S9 skoki 2 s nie wyzwalaja W1 (3 s)')


def atrapa(kat, z_obciazeniem=True, procs=''):
    """Drzewo atrap: proc/{meminfo,vmstat,pressure/memory}, cg/<app>/{memory.pressure, app.slice/<agent>, ...}."""
    shutil.rmtree(kat, ignore_errors=True)
    proc = os.path.join(kat, 'proc')
    os.makedirs(os.path.join(proc, 'pressure'))
    open(os.path.join(proc, 'meminfo'), 'w').write('MemTotal: 8000000 kB\nMemAvailable: 4000000 kB\n'
                                                   'SwapFree: 4000000 kB\n')
    open(os.path.join(proc, 'vmstat'), 'w').write('pswpin 0\npswpout 0\npgscan_direct 0\n')
    psi0 = 'some avg10=0.00 avg60=0.00 avg300=0.00 total=0\nfull avg10=0.00 avg60=0.00 avg300=0.00 total=0\n'
    open(os.path.join(proc, 'pressure', 'memory'), 'w').write(psi0)
    korzen = os.path.join(kat, 'cg')
    app = os.path.join(korzen, 'user.slice', 'u.service')
    os.makedirs(os.path.join(app, 'app.slice'))
    open(os.path.join(app, 'memory.pressure'), 'w').write(psi0)

    def cg(nazwa):
        d = os.path.join(app, 'app.slice', nazwa)
        os.makedirs(d)
        for f, v in (('memory.current', '1000000'), ('memory.high', 'max'), ('memory.max', 'max'),
                     ('memory.swap.current', '0'), ('memory.swap.max', 'max'), ('memory.pressure', psi0),
                     ('memory.events', 'low 0\nhigh 0\nmax 0\noom 0\noom_kill 0\noom_group_kill 0\n'),
                     ('cgroup.procs', '')):
            open(os.path.join(d, f), 'w').write(v)
        return d
    agent = cg('agent.scope')
    obc = cg('brb-obc-atrapa.scope') if z_obciazeniem else os.path.join(app, 'app.slice', 'brb-obc-atrapa.scope')
    if z_obciazeniem:
        open(os.path.join(obc, 'cgroup.procs'), 'w').write(procs)
    return proc, korzen, app, agent, obc


def straznik_atrapa(kat, proc, korzen, app, agent, dodatkowe=(), pozwol=True):
    cmd = [sys.executable, '-I', os.path.join(TU, 'straznik_zasobow_6r.py'), '--scope-obciazenia', 'brb-obc-atrapa.scope',
           '--scope-agenta', agent, '--rodzic', app, '--proc', proc, '--korzen-cg', korzen, '--wyjscie',
           os.path.join(kat, 'straznik.log'), '--znacznik', os.path.join(kat, 'znacznik.json'), '--gotowosc',
           os.path.join(kat, 'gotowosc.json'), '--podsumowanie', os.path.join(kat, 'podsumowanie.json'),
           '--interwal', '0.1', '--czekaj-na-scope', '5', '--czas-term', '1', '--czas-kill', '1', *dodatkowe]
    if pozwol:
        cmd.append('--pozwol-w-agencie')
    return subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=open(os.path.join(kat, 'stderr.log'), 'w'))


def czytaj_json(p):
    try:
        return json.load(open(p))
    except (OSError, ValueError):
        return None


def grupa_C(wyj):
    # C1 brak memory.events agenta przy starcie -> BLOCKED, bez gotowosci
    kat = os.path.join(wyj, 'C1')
    proc, korzen, app, agent, obc = atrapa(kat)
    os.remove(os.path.join(agent, 'memory.events'))
    rc = straznik_atrapa(kat, proc, korzen, app, agent).wait(timeout=20)
    z = czytaj_json(os.path.join(kat, 'znacznik.json'))
    sprawdz(rc == 5 and z and z['stan'] == 'BLOCKED' and 'a_ev' in z['powod'] and
            not os.path.exists(os.path.join(kat, 'gotowosc.json')), f'C1 brak cgroup przy starcie -> BLOCKED: {rc} {z}')
    # C2 obciazenie konczy sie w trakcie monitoringu -> OK
    kat = os.path.join(wyj, 'C2')
    proc, korzen, app, agent, obc = atrapa(kat)
    p = straznik_atrapa(kat, proc, korzen, app, agent)
    time.sleep(1.0)
    shutil.rmtree(obc)
    rc = p.wait(timeout=20)
    pod = czytaj_json(os.path.join(kat, 'podsumowanie.json'))
    sprawdz(rc == 0 and pod and pod['wynik'] == 'OK' and pod['zycie']['znikniecie_s'] is not None and
            not os.path.exists(os.path.join(kat, 'znacznik.json')), f'C2 zakonczenie obciazenia -> OK: {rc} {pod}')
    # C3 utrata pomiaru rodzica w trakcie -> BLOCKED; PID spoza scope (proces kontrolny) NIE dostaje sygnalu
    kat = os.path.join(wyj, 'C3')
    kontrolny = subprocess.Popen(['sleep', '60'])
    proc, korzen, app, agent, obc = atrapa(kat, procs=f'{kontrolny.pid}\n')
    p = straznik_atrapa(kat, proc, korzen, app, agent)
    time.sleep(1.0)
    os.remove(os.path.join(app, 'memory.pressure'))
    rc = p.wait(timeout=30)
    z = czytaj_json(os.path.join(kat, 'znacznik.json'))
    zak = (z or {}).get('zakonczenie') or {}
    zyje = kontrolny.poll() is None
    sprawdz(rc == 5 and z and 'B1' in z['powod'] and 'r_some10' in z['powod'], f'C3a utrata PSI rodzica -> BLOCKED: {rc} {z and z["powod"]}')
    sprawdz(zyje and kontrolny.pid in zak.get('odrzucone_pid', []) and not zak.get('sigterm') and not zak.get('sigkill'),
            f'C3b PID spoza scope odrzucony, proces kontrolny zyje: {zak}')
    kontrolny.kill()
    kontrolny.wait()
    # C4 strażnik uruchomiony w scope agenta (bez --pozwol-w-agencie) -> BLOCKED, brak niezaleznosci
    kat = os.path.join(wyj, 'C4')
    os.makedirs(kat, exist_ok=True)
    agent_real = '/sys/fs/cgroup' + S.cgroup_procesu('self')
    cmd = [sys.executable, '-I', os.path.join(TU, 'straznik_zasobow_6r.py'), '--scope-obciazenia', 'brb-obc-c4.scope',
           '--scope-agenta', agent_real, '--wyjscie', os.path.join(kat, 'straznik.log'), '--znacznik',
           os.path.join(kat, 'znacznik.json'), '--gotowosc', os.path.join(kat, 'gotowosc.json')]
    rc = subprocess.run(cmd, timeout=20).returncode
    z = czytaj_json(os.path.join(kat, 'znacznik.json'))
    sprawdz(rc == 5 and z and 'cgroup agenta' in z['powod'] and not os.path.exists(os.path.join(kat, 'gotowosc.json')),
            f'C4 strażnik w scope agenta -> BLOCKED: {rc} {z}')


def grupa_V():
    app = S.APP
    agent = '/sys/fs/cgroup' + S.cgroup_procesu('self')
    wl = os.path.join(app, 'app.slice', 'brb-straznik-x.service')
    przypadki = [
        (os.path.join(app, 'app.slice', 'brb-obc-ok.scope'), True, 'poprawny cel'),
        (os.path.join(app, 'app.slice', 'snap.firefox.firefox-1.scope'), False, 'firefox'),
        (os.path.join(app, 'app.slice', 'brb-claude.scope'), False, 'nazwa agenta'),
        (agent, False, 'scope agenta'),
        (os.path.join(app, 'session.slice', 'brb-obc-x.scope'), False, 'inny slice'),
        (os.path.join(app, 'app.slice', 'brb-obc-x.scope', 'pod'), False, 'potomek'),
        (os.path.join(app, 'app.slice', '..', 'app.slice', 'brb-obc-x.scope'), False, 'sciezka niekanoniczna'),
        (app, False, 'rodzic (cala sesja uzytkownika)'),
        ('', False, 'pusty'),
    ]
    for cel, oczek, opis in przypadki:
        wynik, powod = S.zweryfikuj_cel(cel, agent, wl)
        sprawdz(wynik == oczek, f'V1 {opis}: {wynik} ({powod})')
    wynik, powod = S.zweryfikuj_cel(os.path.join(app, 'app.slice', 'brb-obc-a.scope'), os.path.join(app, 'app.slice', 'brb-obc-a.scope', 'x'), wl)
    sprawdz(not wynik, f'V1 cel bedacy przodkiem agenta odrzucony: {powod}')


def grupa_D(wyj):
    nazwa = f'brb-obc-tst-esk-{os.getpid()}'
    kod = ('import signal,time\nsignal.signal(signal.SIGTERM, signal.SIG_IGN)\nprint("gotowy", flush=True)\n'
           'time.sleep(60)\n')
    p = subprocess.Popen(['systemd-run', '--user', '--scope', '--quiet', '--collect', f'--unit={nazwa}', '-p',
                          'MemoryMax=32M', '-p', 'MemorySwapMax=0', sys.executable, '-I', '-c', kod],
                         stdout=subprocess.PIPE, text=True)
    p.stdout.readline()
    kontrolny = subprocess.Popen(['sleep', '60'])
    sc = os.path.join(S.APP, 'app.slice', nazwa + '.scope')
    agent = '/sys/fs/cgroup' + S.cgroup_procesu('self')
    log = []
    t0 = time.monotonic()
    r = S.zakoncz_scope(sc, agent, agent, log.append, czas_term=1.0, czas_kill=2.0)
    dt = time.monotonic() - t0
    p.wait(timeout=10)
    time.sleep(0.3)
    sprawdz(r['weryfikacja'] == 'ok' and r['sigterm'] and r['sigkill'] and r['pozostale'] == [] and
            not r['odrzucone_pid'], f'D1 eskalacja SIGTERM->SIGKILL: {r}')
    sprawdz(1.0 <= dt <= 6.0, f'D1 eskalacja ograniczona czasowo: {dt:.2f} s')
    sprawdz(kontrolny.poll() is None and not os.path.isdir(sc), 'D1 proces kontrolny poza scope zyje; scope usunieta')
    kontrolny.kill()
    kontrolny.wait()
    open(os.path.join(wyj, 'D1.json'), 'w').write(json.dumps({'raport': r, 'czas_s': round(dt, 2), 'log': log}, indent=1))


def uruchamiacz(id_, kat, *argi, tlo=False):
    cmd = [sys.executable, '-I', os.path.join(TU, 'uruchom_obciazenie.py'), '--id', id_, '--katalog', kat,
           '--memory-high', '48M', '--memory-max', '64M', '--swap-max', '0', '--czekaj-gotowosc', '20', *argi]
    if tlo:
        return subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return subprocess.run(cmd, capture_output=True, text=True, timeout=120)


def grupa_E(wyj):
    agent = '/sys/fs/cgroup' + S.cgroup_procesu('self')
    # E1 normalne obciazenie
    kat = os.path.join(wyj, 'E1')
    id_ = f'tst-e1-{os.getpid()}'
    r = uruchamiacz(id_, kat, '--', sys.executable, '-I', '-c', 'print("obciazenie-ok")')
    u = czytaj_json(os.path.join(kat, f'{id_}.uruchomienie.json')) or {}
    st = u.get('strażnik', {})
    wew = u.get('plik_wewnatrz', {})
    sprawdz(r.returncode == 0 and u.get('stan') == 'ZAKONCZONE', f'E1 obciazenie zakonczone: {r.returncode} {r.stdout[-300:]}')
    sprawdz(st.get('cgroup_rzeczywista') == st.get('cgroup_oczekiwana') and st.get('cgroup_rzeczywista') != agent and
            not (st.get('cgroup_rzeczywista') or '').startswith(agent + '/'),
            f'E1 strażnik w osobnej cgroup (rzeczywista /proc/PID/cgroup): {st}')
    sprawdz((wew.get('cgroup') or '').endswith(f'/app.slice/brb-obc-{id_}.scope') and wew.get('rc') == 0,
            f'E1 obciazenie w swojej scope: {wew}')
    sprawdz((u.get('plik_podsumowanie') or {}).get('wynik') == 'OK', f'E1 podsumowanie strażnika OK: {u.get("plik_podsumowanie")}')
    # E2 awaria strażnika w trakcie obciazenia
    kat = os.path.join(wyj, 'E2')
    id_ = f'tst-e2-{os.getpid()}'
    p = uruchamiacz(id_, kat, '--', 'sleep', '30', tlo=True)
    got = os.path.join(kat, f'{id_}.gotowosc.json')
    for _ in range(100):
        if os.path.exists(got) and os.path.isdir(os.path.join(S.APP, 'app.slice', f'brb-obc-{id_}.scope')):
            break
        time.sleep(0.1)
    t0 = time.monotonic()
    subprocess.run(['systemctl', '--user', 'kill', '--signal=SIGKILL', f'brb-straznik-{id_}.service'], timeout=20)
    out, _ = p.communicate(timeout=60)
    dt = time.monotonic() - t0
    u = czytaj_json(os.path.join(kat, f'{id_}.uruchomienie.json')) or {}
    sprawdz(p.returncode == 5 and u.get('stan') == 'BLOCKED' and 'awaria' in (u.get('powod') or ''),
            f'E2 awaria strażnika -> BLOCKED: {p.returncode} {u.get("powod")} {out[-200:]}')
    sprawdz(dt < 15 and not os.path.isdir(os.path.join(S.APP, 'app.slice', f'brb-obc-{id_}.scope')),
            f'E2 obciazenie zakonczone po awarii strażnika w {dt:.1f} s')
    # E3 interwencja strażnika: brak postepu (bez presji pamieci)
    kat = os.path.join(wyj, 'E3')
    id_ = f'tst-e3-{os.getpid()}'
    os.makedirs(kat, exist_ok=True)
    postep = os.path.join(kat, 'postep')
    open(postep, 'w').write('0')
    t0 = time.monotonic()
    r = uruchamiacz(id_, kat, '--brak-postepu', '3', '--plik-postepu', postep, '--', 'sleep', '30')
    dt = time.monotonic() - t0
    u = czytaj_json(os.path.join(kat, f'{id_}.uruchomienie.json')) or {}
    z = u.get('plik_znacznik') or {}
    sprawdz(r.returncode == 5 and u.get('stan') == 'BLOCKED' and 'W8' in (z.get('powod') or '') and
            (z.get('zakonczenie') or {}).get('sigterm'), f'E3 brak postepu -> strażnik konczy obciazenie: {r.returncode} {z.get("powod")}')
    sprawdz(dt < 25, f'E3 czas reakcji {dt:.1f} s')


def grupa_L(wyj):
    """Faza 6-S.5a-SHM: nadzor zycia uruchamiacza (pidfd + czas startu)."""
    # L1 smierc uruchamiacza w trakcie obciazenia (prawdziwe scope)
    kat = os.path.join(wyj, 'L1')
    id_ = f'tst-l1-{os.getpid()}'
    p = uruchamiacz(id_, kat, '--', 'sleep', '30', tlo=True)
    sc = os.path.join(S.APP, 'app.slice', f'brb-obc-{id_}.scope')
    # 6-S.5a akceptacja: obciazenie startuje dopiero po bramce wejscia - czekamy na potwierdzenie strażnika i na
    # faktyczny proces obciazenia w scope (>= 2 procesy: opakowanie + sleep); smierc PRZED bramka testuje M19
    for _ in range(300):
        if os.path.exists(os.path.join(kat, f'{id_}.potwierdzenie.json')) and \
                len((S.czytaj(os.path.join(sc, 'cgroup.procs')) or '').split()) >= 2:
            break
        time.sleep(0.1)
    obecna = os.path.isdir(sc)
    t0 = time.monotonic()
    os.kill(p.pid, signal.SIGKILL)
    p.wait()
    while os.path.isdir(sc) and time.monotonic() - t0 < 30:
        time.sleep(0.1)
    dt = time.monotonic() - t0
    for _ in range(50):
        z = czytaj_json(os.path.join(kat, f'{id_}.znacznik.json'))
        if z:
            break
        time.sleep(0.1)
    z = z or {}
    sprawdz(obecna and not os.path.isdir(sc) and dt < 15, f'L1 obciazenie zakonczone po smierci uruchamiacza: {dt:.1f} s')
    sprawdz('nieoczekiwanie' in (z.get('powod') or '') and (z.get('zakonczenie') or {}).get('sigterm') and
            not os.path.exists(os.path.join(kat, f'{id_}.koniec-uruchamiacza.json')),
            f'L1 znacznik BLOCKED smierc-uruchamiacza: {z.get("powod")} {z.get("zakonczenie")}')
    # L2 normalne zakonczenie (prawdziwe): plik konca, brak znacznika, wynik OK
    kat = os.path.join(wyj, 'L2')
    id_ = f'tst-l2-{os.getpid()}'
    r = uruchamiacz(id_, kat, '--', sys.executable, '-I', '-c', 'print(1)')
    pod = czytaj_json(os.path.join(kat, f'{id_}.podsumowanie.json')) or {}
    sprawdz(r.returncode == 0 and pod.get('wynik') == 'OK' and
            os.path.exists(os.path.join(kat, f'{id_}.koniec-uruchamiacza.json')) and
            not os.path.exists(os.path.join(kat, f'{id_}.znacznik.json')), f'L2 normalne zakonczenie: {r.returncode} {pod}')
    # L2b atrapa: uruchamiacz konczy sie NORMALNIE (plik konca) bez obciazenia -> strażnik konczy bez BLOCKED
    kat = os.path.join(wyj, 'L2b')
    proc, korzen, app, agent, obc = atrapa(kat, z_obciazeniem=False)
    koniec = os.path.join(kat, 'koniec.json')
    u = subprocess.Popen([sys.executable, '-I', '-c', f'import time,json;time.sleep(1.0);json.dump({{}},open({koniec!r},"w"))'])
    g = straznik_atrapa(kat, proc, korzen, app, agent, ['--pid-uruchamiacza', str(u.pid), '--start-uruchamiacza',
                        str(S.czas_startu(u.pid)), '--koniec-uruchamiacza', koniec, '--karencja-startu', '1'])
    u.wait()
    rc = g.wait(timeout=30)
    pod = czytaj_json(os.path.join(kat, 'podsumowanie.json')) or {}
    sprawdz(rc == 2 and not os.path.exists(os.path.join(kat, 'znacznik.json')) and
            pod.get('zycie', {}).get('uruchamiacz') == 'normalnie', f'L2b normalny koniec bez obciazenia: {rc} {pod.get("zycie")}')
    # L3 nieaktualna tozsamosc: zywy proces, zly czas startu -> BLOCKED, brak gotowosci
    kat = os.path.join(wyj, 'L3')
    proc, korzen, app, agent, obc = atrapa(kat)
    obcy = subprocess.Popen(['sleep', '30'])
    g = straznik_atrapa(kat, proc, korzen, app, agent, ['--pid-uruchamiacza', str(obcy.pid), '--start-uruchamiacza',
                        str(S.czas_startu(obcy.pid) - 1), '--koniec-uruchamiacza', os.path.join(kat, 'k.json')])
    rc = g.wait(timeout=20)
    z = czytaj_json(os.path.join(kat, 'znacznik.json')) or {}
    sprawdz(rc == 5 and 'nieaktualna' in z.get('powod', '') and obcy.poll() is None and
            not os.path.exists(os.path.join(kat, 'gotowosc.json')), f'L3 nieaktualna tozsamosc: {rc} {z.get("powod")}')
    obcy.kill()
    obcy.wait()
    # L3b proces juz nie istnieje (zakonczony i zebrany) -> BLOCKED
    kat = os.path.join(wyj, 'L3b')
    proc, korzen, app, agent, obc = atrapa(kat)
    martwy = subprocess.Popen(['true'])
    start = S.czas_startu(martwy.pid)
    martwy.wait()
    g = straznik_atrapa(kat, proc, korzen, app, agent, ['--pid-uruchamiacza', str(martwy.pid), '--start-uruchamiacza',
                        str(start or 0), '--koniec-uruchamiacza', os.path.join(kat, 'k.json')])
    rc = g.wait(timeout=20)
    z = czytaj_json(os.path.join(kat, 'znacznik.json')) or {}
    sprawdz(rc == 5 and 'nieaktualna' in z.get('powod', ''), f'L3b nieistniejacy uruchamiacz: {rc} {z.get("powod")}')
    # L4 wyscig startu: uruchamiacz ginie przed obciazeniem, scope pojawia sie w karencji -> zakonczenie
    kat = os.path.join(wyj, 'L4')
    proc, korzen, app, agent, obc = atrapa(kat, z_obciazeniem=False)
    u = subprocess.Popen(['sleep', '1'])
    g = straznik_atrapa(kat, proc, korzen, app, agent, ['--pid-uruchamiacza', str(u.pid), '--start-uruchamiacza',
                        str(S.czas_startu(u.pid)), '--koniec-uruchamiacza', os.path.join(kat, 'k.json'),
                        '--karencja-startu', '3'])
    u.wait()
    time.sleep(0.5)
    os.makedirs(obc)
    for f, v in (('memory.current', '0'), ('memory.events', 'high 0\nmax 0\noom 0\noom_kill 0\noom_group_kill 0\n'),
                 ('memory.swap.current', '0'), ('cgroup.procs', '')):
        open(os.path.join(obc, f), 'w').write(v)
    rc = g.wait(timeout=30)
    z = czytaj_json(os.path.join(kat, 'znacznik.json')) or {}
    sprawdz(rc == 5 and 'obciazenie zakonczone' in z.get('powod', '') and z.get('zakonczenie') is not None,
            f'L4 scope w drodze po smierci uruchamiacza -> zakonczona: {rc} {z.get("powod")}')
    # L4b uruchamiacz ginie przed obciazeniem, scope nie pojawia sie -> BLOCKED bez sygnalow
    kat = os.path.join(wyj, 'L4b')
    proc, korzen, app, agent, obc = atrapa(kat, z_obciazeniem=False)
    u = subprocess.Popen(['sleep', '1'])
    t0 = time.monotonic()
    g = straznik_atrapa(kat, proc, korzen, app, agent, ['--pid-uruchamiacza', str(u.pid), '--start-uruchamiacza',
                        str(S.czas_startu(u.pid)), '--koniec-uruchamiacza', os.path.join(kat, 'k.json'),
                        '--karencja-startu', '1'])
    u.wait()
    rc = g.wait(timeout=30)
    dt = time.monotonic() - t0
    z = czytaj_json(os.path.join(kat, 'znacznik.json')) or {}
    sprawdz(rc == 5 and 'przed startem obciazenia' in z.get('powod', '') and z.get('zakonczenie') is None and dt < 10,
            f'L4b smierc przed startem bez scope: {rc} {z.get("powod")} {dt:.1f} s')


def grupa_M(wyj):
    """Faza 6-S.5a akceptacja: bramka wejscia obciazenia (fail-closed) - logika na malych procesach i prawdziwe scope."""
    import uruchom_obciazenie as U
    kat = os.path.join(wyj, 'M')
    shutil.rmtree(kat, ignore_errors=True)
    os.makedirs(kat)
    ur = subprocess.Popen(['sleep', '120'])
    st = subprocess.Popen(['sleep', '120'])
    scope = os.path.join(S.APP, 'app.slice', 'brb-obc-tst-m.scope')
    aut_p, potw_p = os.path.join(kat, 'aut.json'), os.path.join(kat, 'potw.json')

    def aut(**zm):
        a = {'id': 'tst-m', 'nonce': 'n' * 32, 'pid_uruchamiacza': ur.pid, 'start_uruchamiacza': S.czas_startu(ur.pid),
             'pid_straznika': st.pid, 'start_straznika': S.czas_startu(st.pid), 'scope': scope,
             'utworzona_boottime': U.boottime(), 'wazna_s': 30.0}
        a.update(zm)
        json.dump(a, open(aut_p, 'w'))
        return a

    def potw(a, **zm):
        q = {'stan': 'NADZOR', 'nonce': a['nonce'], 'scope': a['scope'], 'pid_straznika': a['pid_straznika'],
             'start_straznika': a['start_straznika'], 'pid_uruchamiacza': a['pid_uruchamiacza'],
             'start_uruchamiacza': a['start_uruchamiacza']}
        q.update(zm)
        json.dump(q, open(potw_p, 'w'))

    def bramka(nonce='n' * 32, czekaj=0.5, cg=scope):
        t0 = time.monotonic()
        r = U.bramka_wejscia(aut_p, nonce, potw_p, czekaj=czekaj, cg_wlasna=cg, krok=0.05)
        return r[0], r[1], time.monotonic() - t0

    def czysc():
        for f in (aut_p, potw_p):
            if os.path.exists(f):
                os.remove(f)
    # M1 komplet: autoryzacja, scope, nadzorcy, potwierdzenie -> dopuszczenie
    czysc(); potw(aut())
    ok_, pw, _ = bramka()
    sprawdz(ok_ and pw == '', f'M1 poprawna autoryzacja i potwierdzenie -> start: {pw}')
    # M2 brak autoryzacji
    czysc()
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'brak albo uszkodzona autoryzacja' in pw, f'M2 brak autoryzacji -> odmowa: {pw}')
    # M2b autoryzacja uszkodzona / niepelna
    open(aut_p, 'w').write('{"id": "tst-m", "nonce"')
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'uszkodzona' in pw, f'M2b urwana autoryzacja -> odmowa: {pw}')
    a = aut(); del a['scope']; json.dump(a, open(aut_p, 'w'))
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'niepelna' in pw, f'M2c autoryzacja bez pola scope -> odmowa: {pw}')
    # M3 nieaktualna autoryzacja z poprzedniego uruchomienia (inny nonce)
    czysc(); potw(aut())
    ok_, pw, _ = bramka(nonce='m' * 32)
    sprawdz(not ok_ and 'nonce' in pw, f'M3 nonce niezgodny -> odmowa: {pw}')
    ok_, pw, _ = bramka(nonce='')
    sprawdz(not ok_ and 'nonce' in pw, f'M3b pusty nonce -> odmowa: {pw}')
    # M3c autoryzacja z poprzedniego uruchomienia przy potwierdzeniu biezacego (nonce argv == nonce potwierdzenia)
    czysc(); a = aut(); potw(a, nonce='m' * 32)
    ok_, pw, _ = bramka(nonce='m' * 32)
    sprawdz(not ok_ and 'nonce autoryzacji' in pw, f'M3c nieaktualna autoryzacja przy biezacym potwierdzeniu -> odmowa: {pw}')
    # M4 autoryzacja przeterminowana / z przyszlosci
    czysc(); potw(aut(utworzona_boottime=U.boottime() - 31))
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'nieswieza' in pw, f'M4 autoryzacja przeterminowana -> odmowa: {pw}')
    czysc(); potw(aut(utworzona_boottime=U.boottime() + 60))
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'nieswieza' in pw, f'M4b autoryzacja z przyszlosci -> odmowa: {pw}')
    # M5 uruchamiacz nie istnieje (zakonczony i zebrany)
    martwy = subprocess.Popen(['true'])
    sm = S.czas_startu(martwy.pid)
    martwy.wait()
    czysc(); potw(aut(pid_uruchamiacza=martwy.pid, start_uruchamiacza=sm or 1))
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'uruchamiacza' in pw and 'nadzorca niedostepny' in pw, f'M5 martwy uruchamiacz -> odmowa: {pw}')
    # M6 PID uruchamiacza zywy, ale czas startu inny (tozsamosc nieaktualna / PID ponownie uzyty)
    czysc(); potw(aut(start_uruchamiacza=S.czas_startu(ur.pid) - 1))
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'nieaktualna' in pw, f'M6 nieaktualna tozsamosc uruchamiacza -> odmowa: {pw}')
    # M7 strażnik nie istnieje
    czysc(); potw(aut(pid_straznika=martwy.pid, start_straznika=sm or 1))
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'straznika' in pw, f'M7 martwy strażnik -> odmowa: {pw}')
    # M7b zombie (zakonczony, niezebrany) strażnik
    zombie = subprocess.Popen(['true'])
    sz_ = S.czas_startu(zombie.pid)
    time.sleep(0.3)
    czysc(); potw(aut(pid_straznika=zombie.pid, start_straznika=sz_ or 1))
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'straznika' in pw, f'M7b zombie strażnika -> odmowa: {pw}')
    zombie.wait()
    # M8 obciazenie poza autoryzowana scope / scope niezgodna z ID
    czysc(); potw(aut())
    ok_, pw, _ = bramka(cg=os.path.join(S.APP, 'app.slice', 'brb-obc-inna.scope'))
    sprawdz(not ok_ and 'poza autoryzowana scope' in pw, f'M8 zla cgroup -> odmowa: {pw}')
    czysc(); potw(aut(scope=os.path.join(S.APP, 'app.slice', 'brb-obc-inna.scope')))
    ok_, pw, _ = bramka(cg=os.path.join(S.APP, 'app.slice', 'brb-obc-inna.scope'))
    sprawdz(not ok_ and 'niezgodna z ID' in pw, f'M8b scope niezgodna z ID -> odmowa: {pw}')
    # M9 brak potwierdzenia strażnika -> odmowa w ograniczonym czasie
    czysc(); aut()
    ok_, pw, dt = bramka(czekaj=0.6)
    sprawdz(not ok_ and 'brak potwierdzenia' in pw and dt < 2.0, f'M9 brak potwierdzenia -> odmowa po {dt:.2f} s: {pw}')
    # M10 potwierdzenie innego uruchomienia / innego strażnika
    czysc(); a = aut(); potw(a, nonce='x' * 32)
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'innego uruchomienia' in pw, f'M10 potwierdzenie z innym nonce -> odmowa: {pw}')
    czysc(); a = aut(); potw(a, pid_straznika=a['pid_straznika'] + 1)
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'pid_straznika' in pw, f'M10b potwierdzenie innego strażnika -> odmowa: {pw}')
    czysc(); a = aut(); potw(a, scope=os.path.join(S.APP, 'app.slice', 'brb-obc-inna.scope'))
    ok_, pw, _ = bramka()
    sprawdz(not ok_ and 'scope' in pw, f'M10c potwierdzenie dla innej scope -> odmowa: {pw}')
    # M11 wyscig: potwierdzenie pojawia sie w trakcie oczekiwania -> start
    czysc(); a = aut()
    pis = subprocess.Popen([sys.executable, '-I', '-c', f'import time,json;time.sleep(0.4);'
                            f'json.dump({json.dumps({"nonce": a["nonce"], "scope": a["scope"], "pid_straznika": a["pid_straznika"], "start_straznika": a["start_straznika"], "pid_uruchamiacza": a["pid_uruchamiacza"], "start_uruchamiacza": a["start_uruchamiacza"]})},'
                            f'open({potw_p + ".tmp"!r},"w"));import os;os.replace({potw_p + ".tmp"!r},{potw_p!r})'])
    ok_, pw, dt = bramka(czekaj=5)
    pis.wait()
    sprawdz(ok_ and 0.3 < dt < 3, f'M11 potwierdzenie spoznione w granicy czekania -> start po {dt:.2f} s: {pw}')
    # M12 uruchamiacz ginie w trakcie oczekiwania na potwierdzenie -> odmowa wczesniej niz limit czekania
    ur2 = subprocess.Popen(['sleep', '0.5'])
    czysc(); aut(pid_uruchamiacza=ur2.pid, start_uruchamiacza=S.czas_startu(ur2.pid))
    zbieracz = subprocess.Popen([sys.executable, '-I', '-c', 'import time; time.sleep(0.01)'])
    import threading
    threading.Thread(target=ur2.wait, daemon=True).start()
    ok_, pw, dt = bramka(czekaj=8)
    zbieracz.wait()
    sprawdz(not ok_ and 'zniknal w oczekiwaniu' in pw and dt < 4, f'M12 smierc uruchamiacza w oczekiwaniu -> odmowa po {dt:.2f} s: {pw}')
    ur.kill(); st.kill(); ur.wait(); st.wait()
    # M13 strażnik (atrapa cgroup): potwierdzenie zapisywane, gdy scope pojawia sie przy zywym uruchamiaczu
    k = os.path.join(wyj, 'M13')
    proc, korzen, app, agent, obc = atrapa(k, z_obciazeniem=False)
    u = subprocess.Popen(['sleep', '30'])
    g = straznik_atrapa(k, proc, korzen, app, agent, ['--pid-uruchamiacza', str(u.pid), '--start-uruchamiacza',
                        str(S.czas_startu(u.pid)), '--koniec-uruchamiacza', os.path.join(k, 'k.json'),
                        '--nonce', 'a' * 32, '--potwierdzenie', os.path.join(k, 'potw.json')])
    time.sleep(0.5)
    os.makedirs(obc)
    for f, v in (('memory.current', '0'), ('memory.events', 'high 0\nmax 0\noom 0\noom_kill 0\noom_group_kill 0\n'),
                 ('memory.swap.current', '0'), ('cgroup.procs', '')):
        open(os.path.join(obc, f), 'w').write(v)
    q = None
    for _ in range(50):
        q = czytaj_json(os.path.join(k, 'potw.json'))
        if q:
            break
        time.sleep(0.1)
    q = q or {}
    sprawdz(q.get('nonce') == 'a' * 32 and q.get('scope') == obc and q.get('pid_straznika') == g.pid and
            q.get('start_straznika') == S.czas_startu(g.pid) and q.get('pid_uruchamiacza') == u.pid,
            f'M13 strażnik potwierdza nadzor nad scope przy zywym uruchamiaczu: {q}')
    shutil.rmtree(obc)
    g.wait(timeout=20)
    u.kill(); u.wait()
    # M14 strażnik (atrapa): uruchamiacz ginie, scope pojawia sie PO karencji -> brak potwierdzenia na zawsze
    k = os.path.join(wyj, 'M14')
    proc, korzen, app, agent, obc = atrapa(k, z_obciazeniem=False)
    u = subprocess.Popen(['sleep', '0.5'])
    g = straznik_atrapa(k, proc, korzen, app, agent, ['--pid-uruchamiacza', str(u.pid), '--start-uruchamiacza',
                        str(S.czas_startu(u.pid)), '--koniec-uruchamiacza', os.path.join(k, 'k.json'),
                        '--karencja-startu', '1', '--nonce', 'b' * 32, '--potwierdzenie', os.path.join(k, 'potw.json')])
    u.wait()
    rc = g.wait(timeout=20)
    os.makedirs(obc)
    time.sleep(0.5)
    sprawdz(rc == 5 and not os.path.exists(os.path.join(k, 'potw.json')),
            f'M14 smierc uruchamiacza, scope po karencji -> strażnik zakonczony, brak potwierdzenia: rc={rc}')
    # M14b strażnik odmawia --potwierdzenie bez nonce
    r = subprocess.run([sys.executable, '-I', os.path.join(TU, 'straznik_zasobow_6r.py'), '--scope-obciazenia', 'x',
                        '--scope-agenta', agent, '--wyjscie', os.path.join(k, 'l2.log'), '--znacznik',
                        os.path.join(k, 'z2.json'), '--gotowosc', os.path.join(k, 'g2.json'), '--potwierdzenie',
                        os.path.join(k, 'p2.json')], capture_output=True, text=True, timeout=20)
    sprawdz(r.returncode == 2 and not os.path.exists(os.path.join(k, 'g2.json')), f'M14b potwierdzenie bez nonce -> odmowa: {r.returncode}')
    # M15 PRAWDZIWA scope utworzona po karencji: prawdziwy strażnik (osobna jednostka), uruchamiacz-atrapa ginie,
    # strażnik konczy sie; dopiero potem scope z opakowaniem --wewnatrz -> polecenie NIE startuje (kod 97)
    for nazwa, zabij in (('M15', 'uruchamiacz'), ('M16', 'straznik')):
        k = os.path.join(wyj, nazwa)
        shutil.rmtree(k, ignore_errors=True)
        os.makedirs(k)
        id_ = f'tst-{nazwa.lower()}-{os.getpid()}'
        agent_cg = '/sys/fs/cgroup' + S.cgroup_procesu('self')
        nonce = secrets_hex()
        u = subprocess.Popen(['sleep', '120'])
        jed = f'brb-straznik-{id_}'
        pl = lambda n: os.path.join(k, f'{id_}.{n}')  # noqa: E731
        subprocess.run(['systemd-run', '--user', '--quiet', '--collect', f'--unit={jed}', '-p', 'MemoryMax=128M',
                        '-p', 'MemorySwapMax=0', sys.executable, '-I', os.path.join(TU, 'straznik_zasobow_6r.py'),
                        '--scope-obciazenia', f'brb-obc-{id_}.scope', '--scope-agenta', agent_cg, '--wyjscie',
                        pl('straznik.log'), '--znacznik', pl('znacznik.json'), '--gotowosc', pl('gotowosc.json'),
                        '--podsumowanie', pl('podsumowanie.json'), '--limit', '60', '--czekaj-na-scope', '60',
                        '--pid-uruchamiacza', str(u.pid), '--start-uruchamiacza', str(S.czas_startu(u.pid)),
                        '--koniec-uruchamiacza', pl('koniec.json'), '--karencja-startu', '1', '--nonce', nonce,
                        '--potwierdzenie', pl('potwierdzenie.json')], check=True, timeout=30)
        got = None
        for _ in range(100):
            got = czytaj_json(pl('gotowosc.json'))
            if got:
                break
            time.sleep(0.1)
        pid_s = (got or {}).get('pid')
        start_s = S.czas_startu(pid_s) if pid_s else None
        sc = os.path.join(S.APP, 'app.slice', f'brb-obc-{id_}.scope')
        json.dump({'id': id_, 'nonce': nonce, 'pid_uruchamiacza': u.pid, 'start_uruchamiacza': S.czas_startu(u.pid),
                   'pid_straznika': pid_s, 'start_straznika': start_s, 'scope': sc,
                   'utworzona_boottime': U.boottime(), 'wazna_s': 30.0}, open(pl('autoryzacja.json'), 'w'))
        if zabij == 'uruchamiacz':
            u.kill(); u.wait()
        else:
            subprocess.run(['systemctl', '--user', 'kill', '--signal=SIGKILL', jed + '.service'], timeout=20)
        t0 = time.monotonic()
        while pid_s and os.path.exists(f'/proc/{pid_s}') and time.monotonic() - t0 < 20:
            time.sleep(0.1)
        time.sleep(1.5)                          # scope powstaje PO karencji (1 s) i po zakonczeniu strażnika
        znacznik = os.path.join(k, 'WYKONANO')
        t0 = time.monotonic()
        r = subprocess.run(['systemd-run', '--user', '--scope', '--quiet', '--collect', f'--unit=brb-obc-{id_}', '-p',
                            'MemoryMax=64M', '-p', 'MemorySwapMax=0', sys.executable, '-I',
                            os.path.join(TU, 'uruchom_obciazenie.py'), '--wewnatrz', pl('wewnatrz.json'),
                            '--autoryzacja', pl('autoryzacja.json'), '--nonce', nonce, '--potwierdzenie',
                            pl('potwierdzenie.json'), '--', 'touch', znacznik], capture_output=True, text=True, timeout=60)
        dt = time.monotonic() - t0
        w = czytaj_json(pl('wewnatrz.json')) or {}
        sprawdz(got is not None and r.returncode == U.KOD_ODMOWY_BRAMKI and not os.path.exists(znacznik) and
                w.get('stan') == 'ODMOWA-BRAMKI' and (('uruchamiacza' if zabij == 'uruchamiacz' else 'straznika')
                                                     in (w.get('powod') or '')) and dt < 10,
                f'{nazwa} scope po karencji, martwy {zabij} -> polecenie nie wystartowalo: rc={r.returncode} '
                f'{w.get("powod")} {dt:.1f} s')
        sprawdz(not os.path.exists(pl('potwierdzenie.json')), f'{nazwa} brak potwierdzenia strażnika')
        if u.poll() is None:
            u.kill(); u.wait()
        subprocess.run(['systemctl', '--user', 'stop', jed + '.service'], capture_output=True, timeout=20)
    # M17 pelny uruchamiacz: normalne zakonczenie przez bramke (autoryzacja + potwierdzenie), polecenie wykonane
    k = os.path.join(wyj, 'M17')
    id_ = f'tst-m17-{os.getpid()}'
    znacznik = os.path.join(k, 'WYKONANO')
    os.makedirs(k, exist_ok=True)
    r = uruchamiacz(id_, k, '--', 'touch', znacznik)
    u = czytaj_json(os.path.join(k, f'{id_}.uruchomienie.json')) or {}
    w = u.get('plik_wewnatrz') or {}
    q = czytaj_json(os.path.join(k, f'{id_}.potwierdzenie.json')) or {}
    sprawdz(r.returncode == 0 and os.path.exists(znacznik) and w.get('stan') == 'WYKONANE' and
            q.get('scope', '').endswith(f'brb-obc-{id_}.scope') and q.get('pid_straznika') == (u.get('strażnik') or {}).get('pid'),
            f'M17 normalny przebieg przez bramke: rc={r.returncode} {w.get("stan")} {w.get("bramka")}')
    # M18 opakowanie wywolane bez autoryzacji (stary sposob) -> odmowa, polecenie nie startuje
    znacznik2 = os.path.join(k, 'BEZ-AUT')
    r = subprocess.run([sys.executable, '-I', os.path.join(TU, 'uruchom_obciazenie.py'), '--wewnatrz',
                        os.path.join(k, 'w18.json'), 'touch', znacznik2], capture_output=True, text=True, timeout=30)
    sprawdz(r.returncode == U.KOD_ODMOWY_BRAMKI and not os.path.exists(znacznik2), f'M18 brak autoryzacji -> odmowa: {r.returncode}')
    # M19 wyscig startu na pelnym uruchamiaczu: SIGKILL uruchamiacza zaraz po pojawieniu sie scope (przed
    # potwierdzeniem nadzoru) -> polecenie nie startuje; strażnik BLOCKED
    k = os.path.join(wyj, 'M19')
    id_ = f'tst-m19-{os.getpid()}'
    os.makedirs(k, exist_ok=True)
    znacznik = os.path.join(k, 'WYKONANO')
    p = uruchamiacz(id_, k, '--', 'sh', '-c', f'touch {znacznik}; sleep 30', tlo=True)
    sc = os.path.join(S.APP, 'app.slice', f'brb-obc-{id_}.scope')
    for _ in range(300):
        if os.path.isdir(sc):
            break
        time.sleep(0.02)
    przed_potw = os.path.isdir(sc) and not os.path.exists(os.path.join(k, f'{id_}.potwierdzenie.json'))
    os.kill(p.pid, signal.SIGKILL)
    p.wait()
    t0 = time.monotonic()
    z = None
    while time.monotonic() - t0 < 20:
        z = czytaj_json(os.path.join(k, f'{id_}.znacznik.json'))
        if z and not os.path.isdir(sc):
            break
        time.sleep(0.1)
    z = z or {}
    w = czytaj_json(os.path.join(k, f'{id_}.wewnatrz.json')) or {}
    if przed_potw:
        sprawdz(not os.path.exists(znacznik) and w.get('stan') == 'ODMOWA-BRAMKI' and z.get('stan') == 'BLOCKED' and
                not os.path.isdir(sc), f'M19 smierc uruchamiacza przed potwierdzeniem -> polecenie nie wystartowalo: '
                f'{w.get("powod")} / {z.get("powod")}')
    else:
        sprawdz(False, 'M19 nie udalo sie trafic w okno przed potwierdzeniem (wynik niediagnostyczny)')


def secrets_hex():
    import secrets
    return secrets.token_hex(16)


def main():
    wyj = os.path.abspath(sys.argv[1])
    grupy = sys.argv[2:] or ['S', 'C', 'V', 'D', 'E', 'L', 'M']
    os.makedirs(wyj, exist_ok=True)
    t0 = time.monotonic()
    if 'S' in grupy:
        grupa_S()
    if 'V' in grupy:
        grupa_V()
    if 'C' in grupy:
        grupa_C(wyj)
    if 'D' in grupy:
        grupa_D(wyj)
    if 'E' in grupy:
        grupa_E(wyj)
    if 'L' in grupy:
        grupa_L(wyj)
    if 'M' in grupy:
        grupa_M(wyj)
    import resource
    szczyt = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024
    print(f'[6S5A-H-STRAZNIK] ok={ok} fail={fail} czas={time.monotonic() - t0:.1f}s maxrss_testu={szczyt:.1f}MiB')
    json.dump({'ok': ok, 'fail': fail, 'wyniki': WYNIKI}, open(os.path.join(wyj, 'wyniki.json'), 'w'), indent=1,
              ensure_ascii=False)
    return 1 if fail else 0


if __name__ == '__main__':
    sys.exit(main())
