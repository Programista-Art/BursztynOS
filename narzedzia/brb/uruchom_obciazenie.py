#!/usr/bin/env python3
"""Faza 6-S.5a-H: uruchomienie JEDNEGO obciazenia (budowa, test hosta, mutant, kampania) pod zewnetrznym strażnikiem.

Kolejnosc (kazdy krok sprawdzony; porazka = BLOCKED, kod 5, obciazenie NIE startuje):
  1. kontrola wstepna: MemAvailable >= --min-avail-mib (domyslnie 2048; --qemu wymusza >= 4096, wymog Fazy 6-R),
     PSI pamieci rodzica user@1000.service full avg10 < 5 i some avg10 < 10, brak innej aktywnej scope brb-obc-*
     i blokada wylacznosci (flock) - jedno ciezkie obciazenie naraz;
  2. strażnik (straznik_zasobow_6r.py, tryb ogolny) jako OSOBNA jednostka uzytkownika
     `systemd-run --user --unit=brb-straznik-ID` (MemoryMax 128M, bez swapu) - poza scope agenta;
  3. oczekiwanie na plik gotowosci strażnika; weryfikacja RZECZYWISTEJ cgroup jego PID (/proc/PID/cgroup): musi byc
     app.slice/brb-straznik-ID.service, nie scope agenta ani jej potomek;
  4. obciazenie w `systemd-run --user --scope --unit=brb-obc-ID` z MemoryHigh/MemoryMax/MemorySwapMax (domyslnie 0)
     - weryfikacja, ze proces faktycznie trafil do tej scope; w srodku opakowanie (--wewnatrz) mierzy memory.peak scope
     i maxrss dzieci i zapisuje je trwale;
  4a. nadzor zycia uruchamiacza (6-S.5a-SHM): strażnik trzyma pidfd uruchamiacza (tozsamosc PID + czas startu);
     smierc uruchamiacza bez pliku konca = obciazenie konczone przez strażnika, wynik BLOCKED;
  5. nadzor zycia strażnika: jesli strażnik zniknie przed koncem obciazenia (awaria) - obciazenie jest konczone
     (ta sama zweryfikowana eskalacja), wynik BLOCKED.
  6. bramka wejscia obciazenia (6-S.5a akceptacja, fail-closed): opakowanie --wewnatrz NIE uruchamia polecenia, dopoki
     nie sprawdzi: autoryzacji startu tego uruchomienia (ID.autoryzacja.json: nonce, swiezosc, oczekiwana scope),
     wlasnej cgroup == autoryzowana scope, zycia uruchamiacza i strażnika (pidfd + czas startu) oraz potwierdzenia
     strażnika, ze przejal nadzor nad ta scope (ID.potwierdzenie.json, ten sam nonce i tozsamosc strażnika).
     Brak/niezgodnosc/nieaktualnosc = odmowa (kod 97, stan ODMOWA-BRAMKI), polecenie nie startuje. Zamyka wyscig
     scope powstalej po karencji strażnika (strażnik po smierci uruchamiacza nigdy nie zapisuje potwierdzenia).
Wyjscie: kod obciazenia albo 5 (BLOCKED). Podsumowanie: KATALOG/ID.uruchomienie.json.
Uzycie:
  uruchom_obciazenie.py --id ID --katalog KATALOG [--memory-high 768M --memory-max 1G --swap-max 0]
                        [--limit S] [--brak-postepu S --plik-postepu PLIK] [--qemu] -- POLECENIE ...
Nie zmienia limitow scope agenta, swapu, oomd ani konfiguracji hosta; nie uzywa sudo.
"""
import argparse
import fcntl
import hmac
import json
import os
import re
import resource
import secrets
import select
import subprocess
import sys
import time

TU = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, TU)
import straznik_zasobow_6r as S  # noqa: E402

ID_OK = re.compile(r'^[A-Za-z0-9_.-]{1,60}$')


def cgroup_abs(pid):
    w = S.cgroup_procesu(pid)
    return None if w is None else '/sys/fs/cgroup' + w


KOD_ODMOWY_BRAMKI = 97
WAZNOSC_AUTORYZACJI_S = 30.0
CZEKAJ_POTWIERDZENIE_S = 15.0
POLA_AUTORYZACJI = ('id', 'nonce', 'pid_uruchamiacza', 'start_uruchamiacza', 'pid_straznika', 'start_straznika',
                    'scope', 'utworzona_boottime', 'wazna_s')


def boottime():
    return time.clock_gettime(time.CLOCK_BOOTTIME)


def tozsamosc_zywa(pid, start, proc='/proc'):
    """(True, '') gdy proces o tym PID i czasie startu istnieje i nie zakonczyl sie. pidfd otwierany PRZED porownaniem
    czasu startu: po zgodnosci pidfd wskazuje dokladnie ten proces (brak pomylki z ponownie uzytym PID)."""
    if not isinstance(pid, int) or not isinstance(start, int) or pid <= 0:
        return False, f'niepoprawna tozsamosc {pid!r}/{start!r}'
    try:
        fd = os.pidfd_open(pid)
    except OSError as e:
        return False, f'PID {pid} nie istnieje ({e.strerror})'
    try:
        rzecz = S.czas_startu(pid, proc)
        if rzecz != start:
            return False, f'PID {pid}: czas startu {rzecz} != {start} (tozsamosc nieaktualna)'
        p = select.poll()
        p.register(fd, select.POLLIN)
        if p.poll(0):
            return False, f'PID {pid} zakonczony (zombie)'
        return True, ''
    finally:
        os.close(fd)


def bramka_wejscia(plik_aut, nonce, plik_potw, czekaj=CZEKAJ_POTWIERDZENIE_S, cg_wlasna=None, proc='/proc',
                   teraz=boottime, krok=0.1):
    """Fail-closed bramka przed uruchomieniem obciazenia. Zwraca (True, '', szczegoly) albo (False, powod, szczegoly).
    Kolejnosc: autoryzacja (komplet pol, nonce, swiezosc), scope (wlasna cgroup == autoryzowana, nazwa brb-obc-ID),
    zycie uruchamiacza i strażnika, potwierdzenie nadzoru strażnika (czekanie ograniczone `czekaj`, w kazdym kroku
    ponowna kontrola zycia obu nadzorcow), na koniec ponowna kontrola zycia."""
    sz = {}
    try:
        aut = json.load(open(plik_aut))
    except (OSError, ValueError) as e:
        return False, f'brak albo uszkodzona autoryzacja startu: {e}', sz
    if not isinstance(aut, dict) or any(k not in aut for k in POLA_AUTORYZACJI):
        return False, 'autoryzacja niepelna', sz
    sz['autoryzacja'] = {k: aut[k] for k in POLA_AUTORYZACJI if k != 'nonce'}
    if not isinstance(nonce, str) or not isinstance(aut['nonce'], str) or not nonce or \
            not hmac.compare_digest(aut['nonce'], nonce):
        return False, 'nonce autoryzacji niezgodny (autoryzacja innego uruchomienia albo nieaktualna)', sz
    wiek = teraz() - float(aut['utworzona_boottime'])
    sz['wiek_autoryzacji_s'] = round(wiek, 3)
    if not (0 <= wiek <= float(aut['wazna_s'])):
        return False, f'autoryzacja nieswieza: wiek {wiek:.1f} s, waznosc {aut["wazna_s"]} s', sz
    scope = aut['scope']
    if not isinstance(scope, str) or os.path.basename(scope) != f'brb-obc-{aut["id"]}.scope':
        return False, f'autoryzowana scope niezgodna z ID: {scope!r}', sz
    cg = cg_wlasna if cg_wlasna is not None else cgroup_abs('self')
    sz['cgroup_wlasna'] = cg
    if cg != scope:
        return False, f'obciazenie poza autoryzowana scope: {cg} != {scope}', sz

    def nadzorcy():
        for rola in ('uruchamiacza', 'straznika'):
            ok, pw = tozsamosc_zywa(aut['pid_' + rola], aut['start_' + rola], proc)
            if not ok:
                return False, f'{rola}: {pw}'
        return True, ''
    ok, pw = nadzorcy()
    if not ok:
        return False, 'nadzorca niedostepny przed startem - ' + pw, sz
    koniec = time.monotonic() + czekaj
    potw = None
    while True:
        try:
            potw = json.load(open(plik_potw))
        except (OSError, ValueError):
            potw = None
        if potw is not None:
            break
        if time.monotonic() >= koniec:
            return False, f'brak potwierdzenia nadzoru strażnika po {czekaj} s', sz
        ok, pw = nadzorcy()
        if not ok:
            return False, 'nadzorca zniknal w oczekiwaniu na potwierdzenie - ' + pw, sz
        time.sleep(krok)
    if not isinstance(potw, dict) or not isinstance(potw.get('nonce'), str) or \
            not hmac.compare_digest(potw['nonce'], nonce):
        return False, 'potwierdzenie nadzoru dotyczy innego uruchomienia (nonce)', sz
    for k_p, k_a in (('scope', 'scope'), ('pid_straznika', 'pid_straznika'), ('start_straznika', 'start_straznika'),
                     ('pid_uruchamiacza', 'pid_uruchamiacza'), ('start_uruchamiacza', 'start_uruchamiacza')):
        if potw.get(k_p) != aut[k_a]:
            return False, f'potwierdzenie niezgodne z autoryzacja: {k_p} {potw.get(k_p)!r} != {aut[k_a]!r}', sz
    ok, pw = nadzorcy()
    if not ok:
        return False, 'nadzorca zniknal po potwierdzeniu - ' + pw, sz
    sz['potwierdzenie_czas'] = potw.get('czas')
    return True, '', sz


def wewnatrz(plik_json, polecenie, plik_aut=None, nonce=None, plik_potw=None):
    """Uruchamiane W scope obciazenia: bramka wejscia, dziecko, czekanie, pomiar memory.peak scope i maxrss dzieci."""
    t0 = time.monotonic()
    ok, powod, sz = bramka_wejscia(plik_aut, nonce, plik_potw) if plik_aut else \
        (False, 'brak autoryzacji startu (opakowanie wywolane bez --autoryzacja)', {})
    if not ok:
        S._zapisz_json(plik_json, {'stan': 'ODMOWA-BRAMKI', 'powod': powod, 'rc': KOD_ODMOWY_BRAMKI,
                                   'bramka': sz, 'czas_s': round(time.monotonic() - t0, 3)})
        print(f'BRAMKA WEJSCIA: ODMOWA - {powod}', file=sys.stderr, flush=True)
        return KOD_ODMOWY_BRAMKI
    p = subprocess.Popen(polecenie)
    try:
        rc = p.wait()
    except KeyboardInterrupt:
        p.terminate()
        rc = p.wait()
    cg = cgroup_abs('self')
    ru = resource.getrusage(resource.RUSAGE_CHILDREN)
    wynik = {'stan': 'WYKONANE', 'bramka': sz, 'rc': rc, 'czas_s': round(time.monotonic() - t0, 3), 'cgroup': cg,
             'memory_peak_scope_mib': round(int(S.czytaj(cg + '/memory.peak') or 0) / S.MIB, 1),
             'memory_events_scope': S.kv(cg + '/memory.events'),
             'swap_peak_scope_mib': round(int(S.czytaj(cg + '/memory.swap.peak') or 0) / S.MIB, 1),
             'maxrss_dzieci_mib': round(ru.ru_maxrss / 1024, 1)}
    S._zapisz_json(plik_json, wynik)
    return rc if rc >= 0 else 128 - rc


def main():
    if len(sys.argv) > 2 and sys.argv[1] == '--wewnatrz':
        # --wewnatrz PLIK_JSON --autoryzacja PLIK --nonce N --potwierdzenie PLIK -- POLECENIE...
        w = sys.argv[3:]
        opcje = {}
        while w and w[0] in ('--autoryzacja', '--nonce', '--potwierdzenie') and len(w) > 1:
            opcje[w[0]] = w[1]
            w = w[2:]
        if w[:1] == ['--']:
            w = w[1:]
        if not w:
            return 2
        return wewnatrz(sys.argv[2], w, opcje.get('--autoryzacja'), opcje.get('--nonce'), opcje.get('--potwierdzenie'))
    a = argparse.ArgumentParser()
    a.add_argument('--id', required=True)
    a.add_argument('--katalog', required=True)
    a.add_argument('--memory-high', default='768M')
    a.add_argument('--memory-max', default='1G')
    a.add_argument('--swap-max', default='0')
    a.add_argument('--cpu-quota', default=None)
    a.add_argument('--limit', type=float, default=1800)
    a.add_argument('--brak-postepu', type=float)
    a.add_argument('--plik-postepu')
    a.add_argument('--min-avail-mib', type=int, default=2048)
    a.add_argument('--qemu', action='store_true', help='obciazenie z QEMU: MemAvailable >= 4096 MiB (Faza 6-R)')
    a.add_argument('--czekaj-gotowosc', type=float, default=20)
    a.add_argument('polecenie', nargs=argparse.REMAINDER)
    o = a.parse_args()
    cmd = o.polecenie[1:] if o.polecenie[:1] == ['--'] else o.polecenie
    if not cmd or not ID_OK.match(o.id):
        print('uruchom_obciazenie: brak polecenia albo niedozwolone ID', file=sys.stderr)
        return 2
    os.makedirs(o.katalog, exist_ok=True)
    kat = os.path.abspath(o.katalog)
    pl = lambda n: os.path.join(kat, f'{o.id}.{n}')  # noqa: E731
    jednostka_s, scope_o = f'brb-straznik-{o.id}', f'brb-obc-{o.id}.scope'
    agent = cgroup_abs('self')
    podsum = {'id': o.id, 'polecenie': cmd, 'agent': agent, 'jednostka_strażnika': jednostka_s + '.service',
              'scope_obciazenia': scope_o, 'limity': {'MemoryHigh': o.memory_high, 'MemoryMax': o.memory_max,
                                                      'MemorySwapMax': o.swap_max}, 'czas_start': time.strftime('%F %T')}

    def koniec(stan, kod, **kw):
        # Faza 6-S.5a-SHM: plik konca = NORMALNE zakonczenie uruchamiacza (strażnik odroznia je od smierci procesu)
        S._zapisz_json(pl('koniec-uruchamiacza.json'), {'stan': stan, 'kod': kod, 'pid': os.getpid(),
                                                        'czas': time.strftime('%F %T')})
        podsum.update(stan=stan, kod=kod, czas_koniec=time.strftime('%F %T'), **kw)
        for n in ('znacznik', 'podsumowanie', 'alarm', 'wewnatrz'):
            try:
                podsum['plik_' + n] = json.load(open(pl(n + '.json')))
            except (OSError, ValueError):
                pass
        S._zapisz_json(pl('uruchomienie.json'), podsum)
        print(f'OBCIAZENIE {o.id}: {stan} (kod {kod})' + (f' - {kw.get("powod")}' if kw.get('powod') else ''))
        return kod
    # 1. kontrola wstepna
    min_avail = max(o.min_avail_mib, 4096 if o.qemu else 0)
    mi = {l.split(':')[0]: int(l.split()[1]) for l in open('/proc/meminfo')}
    avail = mi['MemAvailable'] // 1024
    pr = S.psi(S.APP + '/memory.pressure')
    podsum['kontrola_wstepna'] = {'avail_mib': avail, 'wymagane_mib': min_avail,
                                  'rodzic_psi10': pr and (pr['some']['avg10'], pr['full']['avg10'])}
    if avail < min_avail:
        return koniec('BLOCKED', 5, powod=f'MemAvailable {avail} MiB < {min_avail} MiB')
    if pr is None:
        return koniec('BLOCKED', 5, powod='PSI rodzica niedostepne')
    if pr['full']['avg10'] >= 5 or pr['some']['avg10'] >= 10:
        return koniec('BLOCKED', 5, powod=f'PSI rodzica juz podwyzszone {pr["some"]["avg10"]}/{pr["full"]["avg10"]}')
    inne = [n for n in os.listdir(S.APP + '/app.slice') if n.startswith('brb-obc-')]
    if inne:
        return koniec('BLOCKED', 5, powod=f'aktywne inne obciazenie: {inne}')
    blokada = open(os.path.join(kat, '.wylacznosc.lock'), 'w')
    try:
        fcntl.flock(blokada, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        return koniec('BLOCKED', 5, powod='blokada wylacznosci zajeta')
    for n in ('znacznik', 'gotowosc', 'podsumowanie', 'alarm', 'wewnatrz', 'koniec-uruchamiacza', 'autoryzacja',
              'potwierdzenie'):
        if os.path.exists(pl(n + '.json')):
            os.replace(pl(n + '.json'), pl(n + '.json.poprzedni'))
    nonce = secrets.token_hex(16)               # autoryzacja startu: jednorazowa, wiazana z tym uruchomieniem
    # 2. strażnik poza scope agenta
    st_cmd = ['systemd-run', '--user', '--quiet', '--collect', f'--unit={jednostka_s}', '-p', 'MemoryMax=128M',
              '-p', 'MemorySwapMax=0', sys.executable, '-I', os.path.join(TU, 'straznik_zasobow_6r.py'),
              '--scope-obciazenia', scope_o, '--scope-agenta', agent, '--wyjscie', pl('straznik.log'),
              '--znacznik', pl('znacznik.json'), '--gotowosc', pl('gotowosc.json'), '--podsumowanie',
              pl('podsumowanie.json'), '--alarm', pl('alarm.json'), '--limit', str(o.limit), '--czekaj-na-scope', '60',
              '--pid-uruchamiacza', str(os.getpid()), '--start-uruchamiacza', str(S.czas_startu(os.getpid())),
              '--koniec-uruchamiacza', pl('koniec-uruchamiacza.json'), '--nonce', nonce,
              '--potwierdzenie', pl('potwierdzenie.json')]
    if o.brak_postepu:
        st_cmd += ['--brak-postepu', str(o.brak_postepu), '--plik-postepu', os.path.abspath(o.plik_postepu)]
    r = subprocess.run(st_cmd, capture_output=True, text=True, timeout=30)
    if r.returncode != 0:
        return koniec('BLOCKED', 5, powod=f'systemd-run strażnika: {r.stderr.strip()[:300]}')
    # 3. gotowosc i rzeczywista separacja cgroup
    koniec_cz = time.monotonic() + o.czekaj_gotowosc
    got = None
    while time.monotonic() < koniec_cz:
        if os.path.exists(pl('znacznik.json')):
            break
        try:
            got = json.load(open(pl('gotowosc.json')))
            break
        except (OSError, ValueError):
            time.sleep(0.2)
    if not got:
        subprocess.run(['systemctl', '--user', 'stop', jednostka_s + '.service'], capture_output=True, timeout=30)
        return koniec('BLOCKED', 5, powod='strażnik nie osiagnal gotowosci')
    pid_s = got['pid']
    cg_s = cgroup_abs(pid_s)
    oczek = os.path.join(S.APP, 'app.slice', jednostka_s + '.service')
    podsum['strażnik'] = {'pid': pid_s, 'cgroup_rzeczywista': cg_s, 'cgroup_oczekiwana': oczek,
                          'cgroup_zgloszona': got.get('cgroup_strażnika')}
    if cg_s != oczek or cg_s == agent or (cg_s or '').startswith(agent + '/'):
        subprocess.run(['systemctl', '--user', 'stop', jednostka_s + '.service'], capture_output=True, timeout=30)
        return koniec('BLOCKED', 5, powod=f'strażnik nie jest odseparowany od agenta: {cg_s}')
    try:
        fd_s = os.pidfd_open(pid_s)
    except OSError:
        return koniec('BLOCKED', 5, powod='strażnik zakonczyl sie przed startem obciazenia')
    start_s = S.czas_startu(pid_s)
    if start_s is None:
        return koniec('BLOCKED', 5, powod='nieznany czas startu strażnika')
    # 3a. autoryzacja startu dla bramki wejscia (pidfd strażnika juz otwarty -> start_s dotyczy tego procesu)
    oczek_o = os.path.join(S.APP, 'app.slice', scope_o)
    S._zapisz_json(pl('autoryzacja.json'), {'id': o.id, 'nonce': nonce, 'pid_uruchamiacza': os.getpid(),
                                            'start_uruchamiacza': S.czas_startu(os.getpid()), 'pid_straznika': pid_s,
                                            'start_straznika': start_s, 'scope': oczek_o,
                                            'utworzona_boottime': boottime(), 'wazna_s': WAZNOSC_AUTORYZACJI_S})
    # 4. obciazenie w osobnej scope
    ob_cmd = ['systemd-run', '--user', '--scope', '--quiet', '--collect', f'--unit={scope_o[:-6]}',
              '-p', 'MemoryAccounting=yes', '-p', f'MemoryHigh={o.memory_high}', '-p', f'MemoryMax={o.memory_max}',
              '-p', f'MemorySwapMax={o.swap_max}']
    if o.cpu_quota:
        ob_cmd += ['-p', f'CPUQuota={o.cpu_quota}']
    ob_cmd += [sys.executable, '-I', os.path.abspath(__file__), '--wewnatrz', pl('wewnatrz.json'),
               '--autoryzacja', pl('autoryzacja.json'), '--nonce', nonce, '--potwierdzenie', pl('potwierdzenie.json'),
               '--', *cmd]
    log = open(pl('obciazenie.log'), 'ab')
    t0 = time.monotonic()
    proc = subprocess.Popen(ob_cmd, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    cg_o = None
    for _ in range(100):
        cg_o = cgroup_abs(proc.pid)
        if cg_o == oczek_o or proc.poll() is not None:
            break
        time.sleep(0.05)
    podsum['obciazenie'] = {'pid': proc.pid, 'cgroup_rzeczywista': cg_o, 'cgroup_oczekiwana': oczek_o}
    if cg_o != oczek_o and proc.poll() is None:
        S.zakoncz_scope(oczek_o, agent, agent, lambda s: None, 2, 2)
        proc.kill()
        return koniec('BLOCKED', 5, powod=f'obciazenie nie trafilo do swojej scope: {cg_o}')
    # 5. nadzor zycia strażnika
    awaria = False
    while proc.poll() is None:
        try:
            S.signal.pidfd_send_signal(fd_s, 0)          # pidfd: brak pomylki z ponownie uzytym PID
        except ProcessLookupError:
            awaria = not os.path.exists(pl('znacznik.json'))
            if awaria:
                S.zakoncz_scope(oczek_o, agent, agent, lambda s: None, 5, 3)
            break
        time.sleep(0.5)
    rc = proc.wait()
    czas = round(time.monotonic() - t0, 2)
    for _ in range(40):                          # strażnik konczy prace po zniknieciu scope
        try:
            S.signal.pidfd_send_signal(fd_s, 0)
        except ProcessLookupError:
            break
        time.sleep(0.25)
    else:
        subprocess.run(['systemctl', '--user', 'stop', jednostka_s + '.service'], capture_output=True, timeout=30)
    os.close(fd_s)
    if awaria:
        return koniec('BLOCKED', 5, powod='awaria strażnika w trakcie obciazenia - obciazenie zakonczone', rc=rc,
                      czas_s=czas)
    if os.path.exists(pl('znacznik.json')):
        return koniec('BLOCKED', 5, powod='interwencja strażnika (zob. plik_znacznik)', rc=rc, czas_s=czas)
    try:
        wew = json.load(open(pl('wewnatrz.json')))
    except (OSError, ValueError):
        wew = {}
    if rc == KOD_ODMOWY_BRAMKI and wew.get('stan') == 'ODMOWA-BRAMKI':
        return koniec('BLOCKED', 5, powod=f'bramka wejscia odmowila startu obciazenia: {wew.get("powod")}', rc=rc,
                      czas_s=czas)
    return koniec('ZAKONCZONE', rc, rc=rc, czas_s=czas)


if __name__ == '__main__':
    sys.exit(main())
