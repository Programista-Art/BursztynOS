#!/usr/bin/env python3
"""Procedura kvm-gpu-f1-r2. Finalizacja offline i jednorazowa zgoda właściciela są wymagane.

6-S.5a-GPU-G4-SESSION-R2-PREP: jedyną wykonywalną sesją jest kvm-gpu-f1-r2 (nowa próba tego samego scenariusza G4).
Punkt wejścia wymaga jawnego podania sesji: SESJA sprawdz|uruchom|akceptuj. Sesja historyczna kvm-gpu-f1 jest zużyta
i zawsze odrzucana, każda inna nazwa również. Przestrzeń, kontrakt, inwentarz, decyzje, zużycie, obserwacje i akceptacja
są związane z SID. Po starcie QEMU procedura czeka (ograniczenie LIMIT_EXEC_S) na zakończenie exec w jądrze, gdy
/proc/PID/cmdline jest jeszcze pusty. Potem działa niezmieniona, ścisła ocena wszystkich pięciu warunków.

6-S.5a-GPU-G4-PROCESS-R: tożsamość rzeczywistego procesu QEMU jest oceniana funkcją tozsamosc_procesu. Każdy warunek
(plik wykonywalny, wiersz poleceń, grupa zasobów, rodzic, czas startu) dostaje osobny stan: ZGODNY, NIEZGODNY,
BRAK-DOWODU albo BLAD-ODCZYTU. Stan procesu: ZYWY, ZAKONCZONY albo NIESPOJNY. Runner zapisuje surową diagnozę
(sesja/proces-diagnoza.json) przed decyzją. Rekord sesja/proces.json powstaje wyłącznie po spełnieniu wszystkich warunków.
Każdy inny wynik blokuje sesję (fail closed) z komunikatem wskazującym warunki i stan.
"""
import contextlib
import datetime
import errno
import hashlib
import json
import os
import pathlib
import re
import secrets
import shutil
import signal
import subprocess
import stat
import sys
import time
import threading

TU = pathlib.Path(__file__).resolve().parent
ROOT = TU.parents[1]
sys.path.insert(0, str(TU))
import akceptacja_gpu_g4_6s5a as AK
import awaryjne_6s5a as AW
import blokada_qemu as BQ
import gpu_g4_6s5a as F
import gpu_g4_dma_6s5a as DMA
import gpu_g4_transport_6s5a as QT
import gpu_natywne_6s5a as G
import manifest_narzedzi_kvm3p as MN
import procedura_gpu_g4_6s5a as PR
import sesja_gpu_g4_native_6s5a as S
import sesja_gpu_6s5a as GPU
import sesja_kvm3_6s5a as K
import uruchom_obciazenie as U
import uruchom_ovmf as O

SID = 'kvm-gpu-f1-r2'
SESJE_ZUZYTE = ('kvm-gpu-f1',)   # Historyczne: nigdy wykonywalne, dowody i znacznik zużycia pozostają nienaruszone.
POLITYKA = 'POLITYKA_GPU_G4_6S5A_NATYWNA_v1'
FORMAT = 'bursztyn-kontrakt-gpu-g4-native-1'
BAZA = '1251e0265f817bfabef106a01ce77b89034ee9a9'
PROJEKT_BAZOWY = '.brb-build/6s5a-gpu-g4-adapter/projekt/kontrakt-kvm-gpu-f1.ADAPTER-R2.PROJEKT.json'
SHA_PROJEKT_BAZOWY = 'a17c1e19777fee56c4f169b51d5e14ea54bc19a58b9f2a5f3a1f1585e72cd741'
PROJEKT = '.brb-build/6s5a-gpu-g4-session-r2-prep/projekt/kontrakt-kvm-gpu-f1-r2.PROJEKT.json'
SHA_PROJEKT = '96be3580ed019cdfe223700adfea3e33056c162cfa1b38a72a0c57fb414b01d0'
SHA_POLITYKI = '3f6946bd866be5a3aaac69ec417144b15a8196c1a9469fd2875b4017a6e0b7bd'
INW_ADAPTER = '.brb-build/6s5a-gpu-g4-adapter/inwentarz-adapter.sha256'
SHA_INW_ADAPTER = '27e8baee800728c160b3b2ee5276727d858176d08cc9db5fbcc8e75234d02ec7'
HOST_R4 = '.brb-build/6s5a-gpu-profile-r/finalizacja-r4/programy-hosta.json'
SHA_HOST_R4 = '57dfefa23efbd82ef1ee6a931eee7eb1fe213791931cf3b728f9e6612f54bab5'
WEJSCIA = ('procedura_gpu_g4_native_6s5a.py', 'gpu_g4_transport_6s5a.py', 'uruchom_obciazenie.py')
PY = ['/usr/bin/python3', '-I', '-B']
PATH = '/usr/bin:/usr/sbin:/bin:/sbin'
QEMU = '/usr/bin/qemu-system-x86_64'
KODY = {'AKCEPTACJA-NATYWNA': 0, 'AKCEPTACJA-TESTOWA': 0, 'ODRZUCONE': 1, 'NIEKOMPLETNE': 2}


class Blokada(ValueError):
    pass


WARUNKI_PROCESU = ('exe', 'cmdline', 'cgroup', 'rodzic', 'start')
FORMAT_DIAGNOZY = 'bursztyn-diagnoza-procesu-g4-2'
LIMIT_EXEC_S = 5.0


def _odczyt(f):
    """Jeden odczyt /proc: {'stan': 'ODCZYT', 'wartosc': ...} albo {'stan': 'BLAD-ODCZYTU', 'errno', 'blad'}."""
    try:
        return {'stan': 'ODCZYT', 'wartosc': f()}
    except OSError as ex:
        return {'stan': 'BLAD-ODCZYTU', 'errno': ex.errno, 'kod': errno.errorcode.get(ex.errno), 'blad': str(ex)}


def _stat(pid):
    """(stan jednoznakowy, starttime) z /proc/PID/stat."""
    t = pathlib.Path(f'/proc/{pid}/stat').read_text()
    pola = t.rsplit(')', 1)[1].split()
    return {'stan': pola[0], 'start': int(pola[19])}


def _cgroup(pid):
    linie = [l[3:].strip() for l in pathlib.Path(f'/proc/{pid}/cgroup').read_text().splitlines() if l.startswith('0::')]
    return '/sys/fs/cgroup' + linie[0] if len(linie) == 1 and linie[0] else None


def _rodzic(pid):
    linie = [l.split(':', 1)[1].strip() for l in pathlib.Path(f'/proc/{pid}/status').read_text().splitlines()
             if l.startswith('PPid:')]
    return int(linie[0]) if len(linie) == 1 else None


def tozsamosc_procesu(pid, exe, argv, cgroup, rodzic, nie_wczesniej_niz):
    """Diagnoza tożsamości procesu PID względem oczekiwań. Każdy warunek oceniany i zapisywany osobno.
    Wynik: ZGODNY wyłącznie, gdy wszystkie warunki są ZGODNY, a proces jest ZYWY i spójny (ten sam czas startu
    przed odczytami i po nich, start nie wcześniej niż nie_wczesniej_niz). Inaczej, w kolejności pierwszeństwa:
    ZAKONCZONY, NIESPOJNY, NIEZGODNY, BLAD-ODCZYTU, BRAK-DOWODU."""
    d = {'format': FORMAT_DIAGNOZY, 'pid': pid, 'czas_monotoniczny_s': time.monotonic(),
         'oczekiwane': {'exe': exe, 'cmdline': list(argv), 'cgroup': cgroup, 'rodzic': rodzic,
                        'start_nie_wczesniej_niz': nie_wczesniej_niz}}
    przed = _odczyt(lambda: _stat(pid))
    od = {'exe': _odczyt(lambda: os.readlink(f'/proc/{pid}/exe')),
          'cmdline': _odczyt(lambda: pathlib.Path(f'/proc/{pid}/cmdline').read_bytes()),
          'cgroup': _odczyt(lambda: _cgroup(pid)),
          'rodzic': _odczyt(lambda: _rodzic(pid))}
    po = _odczyt(lambda: _stat(pid))
    surowy = od['cmdline'].get('wartosc')
    if surowy is not None:
        od['cmdline']['wartosc'] = surowy.rstrip(b'\0').decode('utf-8', 'surrogateescape').split('\0') if surowy else []
        od['cmdline']['bajty'] = len(surowy)
    if od['exe']['stan'] == 'ODCZYT':
        try:
            a, b = os.stat(f'/proc/{pid}/exe'), os.stat(exe)
            od['exe']['ten_sam_plik_co_oczekiwany'] = (a.st_dev, a.st_ino) == (b.st_dev, b.st_ino)
        except OSError as ex:
            od['exe']['ten_sam_plik_co_oczekiwany'] = f'BLAD-ODCZYTU: {ex}'
    d.update(stat_przed=przed, stat_po=po, odczyty=od)

    def ocena(o, oczekiwane):
        if o['stan'] == 'BLAD-ODCZYTU':
            return 'BLAD-ODCZYTU'
        if o['wartosc'] in (None, [], ''):
            return 'BRAK-DOWODU'
        return 'ZGODNY' if o['wartosc'] == oczekiwane else 'NIEZGODNY'
    w = {'exe': ocena(od['exe'], exe), 'cmdline': ocena(od['cmdline'], list(argv)),
         'cgroup': 'BRAK-DOWODU' if cgroup is None else ocena(od['cgroup'], cgroup),
         'rodzic': ocena(od['rodzic'], rodzic)}
    if przed['stan'] != 'ODCZYT' or po['stan'] != 'ODCZYT':
        w['start'] = 'BLAD-ODCZYTU'
    elif przed['wartosc']['start'] != po['wartosc']['start']:
        w['start'] = 'NIEZGODNY'
    elif nie_wczesniej_niz is None:
        w['start'] = 'BRAK-DOWODU'
    else:
        w['start'] = 'ZGODNY' if przed['wartosc']['start'] >= nie_wczesniej_niz else 'NIEZGODNY'
    martwy = {errno.ENOENT, errno.ESRCH}
    if po['stan'] != 'ODCZYT' and po.get('errno') in martwy or any(
            x['stan'] == 'ODCZYT' and x['wartosc']['stan'] in 'ZXx' for x in (przed, po)):
        proces = 'ZAKONCZONY'
    elif w['start'] == 'NIEZGODNY' or w['rodzic'] == 'NIEZGODNY':
        proces = 'NIESPOJNY'
    else:
        proces = 'ZYWY'
    d.update(warunki=w, proces=proces)
    if proces != 'ZYWY':
        d['wynik'] = proces
    else:
        d['wynik'] = next((s for s in ('NIEZGODNY', 'BLAD-ODCZYTU', 'BRAK-DOWODU') if s in w.values()), 'ZGODNY')
    d['niespelnione'] = {n: s for n, s in w.items() if s != 'ZGODNY'}
    return d


def czekaj_na_exec(pid, limit=LIMIT_EXEC_S, krok=0.001):
    """Czeka, aż jądro ustawi wiersz poleceń nowego obrazu. subprocess.Popen wraca, gdy exec zamknie potok błędu, czyli
    przed ustawieniem mm->env_end; do tego czasu /proc/PID/cmdline zwraca 0 bajtów przy poprawnym już exe.
    Nie ocenia tożsamości i niczego nie zatwierdza: zwraca wyłącznie zapis oczekiwania. Po nim zawsze następuje
    pełna ocena, więc LIMIT, ZAKONCZONY i BLAD-ODCZYTU kończą się odmową."""
    t0, proby = time.monotonic(), 0
    while True:
        proby += 1
        cmd = _odczyt(lambda: pathlib.Path(f'/proc/{pid}/cmdline').read_bytes())
        st = _odczyt(lambda: _stat(pid))
        if 'BLAD-ODCZYTU' in (cmd['stan'], st['stan']):
            stan = 'BLAD-ODCZYTU'
        elif st['wartosc']['stan'] in 'ZXx':
            stan = 'ZAKONCZONY'
        elif cmd['wartosc']:
            stan = 'GOTOWY'
        elif time.monotonic() - t0 >= limit:
            stan = 'LIMIT'
        else:
            time.sleep(krok)
            continue
        return {'stan': stan, 'proby': proby, 'czas_s': time.monotonic() - t0, 'limit_s': limit}


def diagnoza_po_exec(pid, exe, argv, cgroup, rodzic, nie_wczesniej_niz):
    """Zapis oczekiwania na exec i jedna pełna, ścisła diagnoza wszystkich warunków."""
    czekanie = czekaj_na_exec(pid)
    return dict(tozsamosc_procesu(pid, exe, argv, cgroup, rodzic, nie_wczesniej_niz), oczekiwanie_exec=czekanie)


@contextlib.contextmanager
def sesja_predykatow():
    """Zatwierdzone predykaty G4 (pliki bajtowo niezmienione) porównują obserwacje, stos i migawki ze stałą F.SESJA.
    Na czas oceny stała wskazuje sesję tej procedury, więc dowody każdej innej sesji są odrzucane."""
    poprzednia, F.SESJA = F.SESJA, SID
    try:
        yield
    finally:
        F.SESJA = poprzednia


def opis_diagnozy(d):
    return (f"Tożsamość procesu QEMU: wynik {d['wynik']}, proces {d['proces']}; " +
            ', '.join(f'{n}={s}' for n, s in d['warunki'].items()))


def wymagaj(warunek, opis):
    if not warunek:
        raise Blokada(opis)


def sha(p):
    with pathlib.Path(p).open('rb') as f:
        h = hashlib.file_digest(f, 'sha256').hexdigest()
        os.posix_fadvise(f.fileno(), 0, 0, os.POSIX_FADV_DONTNEED)
    return h


def zwykly(p):
    p = pathlib.Path(p)
    wymagaj(p.is_file() and not any(x.is_symlink() for x in (p, *p.parents)), f'Brak zwykłego pliku {p}')
    return p


def czytaj(p):
    return json.loads(zwykly(p).read_text())


def bajty_json(d):
    return (json.dumps(d, ensure_ascii=False, indent=2) + '\n').encode('utf-8')


def zapisz(p, d):
    with pathlib.Path(p).open('xb') as f:
        f.write(bajty_json(d))
        f.flush()
        os.fsync(f.fileno())


def polecenie(*args):
    return subprocess.check_output(args, cwd=ROOT, text=True, stderr=subprocess.PIPE).strip()


def inwentarz(kat, bez=None):
    wynik = {}
    for p in sorted(kat.rglob('*')):
        wymagaj(not p.is_symlink(), f'Dowiązanie w dossier: {p}')
        if p == bez:
            continue
        if p.is_file():
            wynik[str(p.relative_to(kat))] = sha(p)
        else:
            wymagaj(p.is_dir(), f'Obcy typ pliku: {p}')
    return wynik


class Host:
    """Jedyna implementacja dostępna z rzeczywistego punktu wejścia."""
    tryb = 'natywny'
    root = ROOT
    ns = ROOT / '.brb-build' / SID
    projekt = ROOT / PROJEKT
    kod_ovmf = O.KOD
    vars_ovmf = O.ZMIENNE
    budzet = 300

    def projekt_zatwierdzony(self):
        wymagaj(sha(zwykly(self.projekt)) == SHA_PROJEKT and sha(AK.__file__) == SHA_POLITYKI,
                'Zmiana zatwierdzonego projektu lub polityki G4')
        wymagaj(sha(DMA.MODUL_QEMU) == DMA.SHA_MODULU, 'Zmiana modułu QEMU względem analizy odmowy')
        wymagaj(sha(QEMU) == '0d87c85c1048193d224f8ae51b108fda7451ee7d702f3167e421eb357d8061ed',
                'Zmiana programu QEMU względem R4')
        wymagaj(sha(ROOT / INW_ADAPTER) == SHA_INW_ADAPTER, 'Zmiana inwentarza ADAPTER')
        p = czytaj(self.projekt)
        b = ROOT / PROJEKT_BAZOWY
        wymagaj(sha(zwykly(b)) == SHA_PROJEKT_BAZOWY, 'Zmiana bazowego projektu G4')
        wymagaj(p == dict(czytaj(b), sesja=SID, baza_commit=BAZA, projekt_bazowy={
            'plik': PROJEKT_BAZOWY, 'sha256': SHA_PROJEKT_BAZOWY, 'sesja': SESJE_ZUZYTE[0]}),
                'Projekt sesji różni się od bazowego projektu G4 poza tożsamością sesji')
        for n, h in p['narzedzia'].items():
            wymagaj(sha(zwykly(ROOT / n)) == h, f'Zmiana zatwierdzonego narzędzia {n}')
        return p

    def repo(self, k):
        head = polecenie('git', 'rev-parse', 'HEAD')
        wymagaj(head == k['narzedzia_commit'] == polecenie('git', 'rev-parse', 'origin/feature/bootloader')
                and head != BAZA and polecenie('git', 'branch', '--show-current') == 'feature/bootloader'
                and not polecenie('git', 'status', '--porcelain'), 'Wymagany czysty zatwierdzony commit narzędzi')
        wymagaj(subprocess.run(['git', 'merge-base', '--is-ancestor', BAZA, head], cwd=ROOT).returncode == 0,
                'Brak zatwierdzonej bazy PROCESS-R w historii')
        man = MN.zbuduj(WEJSCIA)
        wymagaj(k['narzedzia'] == man and not MN.sprawdz_zaladowane(man), 'Niezgodne domknięcie narzędzi')
        for n, h in man['pliki'].items():
            b = subprocess.check_output(['git', 'show', f'{head}:narzedzia/brb/{n}'], cwd=ROOT)
            wymagaj(hashlib.sha256(b).hexdigest() == h, f'Niezgodny blob {n}')
        return {str(TU / n): h for n, h in man['pliki'].items()}

    def host(self, h):
        # R4 określa minimalny zakres zależności hosta. Finalizacja wiąże aktualne tożsamości.
        wymagaj(sha(zwykly(ROOT / HOST_R4)) == SHA_HOST_R4, 'Zmiana referencji hosta R4')
        wz = czytaj(ROOT / HOST_R4)
        wymagaj(set(wz['pliki']) <= set(h['pliki']) and set(wz['programy']) == set(h['programy'])
                and set(wz['mapowania']) <= set(h['mapowania']) and set(wz['pakiety']) <= set(h['pakiety']),
                'Niepełny inwentarz hosta R4')
        wymagaj(h['path'] == PATH == os.environ.get('PATH') and
                str(pathlib.Path(sys.executable).resolve()) == h['python']['realpath'] and
                sys.version.split()[0] == h['python']['wersja'], 'Niezgodny interpreter lub PATH')
        for n, p in h['programy'].items():
            wymagaj(os.path.realpath(shutil.which(n, path=PATH) or '') == p and p in h['pliki'],
                    f'Program hosta {n}')
        for n, p in h['mapowania'].items():
            wymagaj(os.path.realpath(n) == p and p in h['pliki'], f'Mapowanie hosta {n}')
        for n, v in h['pakiety'].items():
            wymagaj(polecenie('dpkg-query', '-W', '-f=${Version}', n) == v, f'Pakiet hosta {n}')
        wymagaj(h['python']['sys_path'] == [x for x in sys.path if x != str(TU)], 'Zmiana ścieżek Pythona')
        import site
        pth = sorted(str(p) for d in site.getsitepackages() for p in pathlib.Path(d).glob('*.pth'))
        wymagaj(pth == sorted(h['python']['pth']) and set(pth) <= set(h['pliki']), 'Zmiana plików .pth')
        wymagaj(all(str(p.resolve()) in h['pliki'] for p in (self.kod_ovmf, self.vars_ovmf, pathlib.Path(QEMU),
                pathlib.Path(DMA.MODUL_QEMU))), 'Brak wykonawczych plików hosta')
        return h['pliki'] | {str(ROOT / HOST_R4): SHA_HOST_R4, str(ROOT / INW_ADAPTER): SHA_INW_ADAPTER}

    def pamiec(self):
        return K.mem_available_mib()

    def zasoby(self):
        wymagaj(self.pamiec() >= 4096, 'MemAvailable poniżej 4096 MiB')
        wymagaj(os.access('/dev/kvm', os.R_OK | os.W_OK) and not BQ.obce_qemu(), 'KVM niedostępne lub aktywny QEMU')
        wymagaj(shutil.disk_usage(self.ns).free >= 4096 * 2**20, 'Brak miejsca na dossier')

    def srodowisko(self):
        env = {n: os.environ[n] for n in ('HOME', 'USER', 'LOGNAME', 'XDG_RUNTIME_DIR', 'DBUS_SESSION_BUS_ADDRESS')
               if n in os.environ}
        return dict(env, PATH=PATH, LC_ALL='C.UTF-8', PYTHONDONTWRITEBYTECODE='1')

    def wykonaj(self, argv):
        return subprocess.run(argv, cwd=self.root, stdin=subprocess.DEVNULL, env=self.srodowisko()).returncode

    def ochrona(self, p):
        aut = p.launch('autoryzacja')
        pot = p.launch('potwierdzenie')
        a = czytaj(aut)
        ok, powod, _ = U.bramka_wejscia(aut, a['nonce'], pot)
        wymagaj(ok and a['id'] == SID, f'Brak żywego nadzoru uruchamiacza: {powod}')
        rodzic = os.getppid()
        cmd = pathlib.Path(f'/proc/{rodzic}/cmdline').read_bytes().rstrip(b'\0').decode().split('\0')
        nonce = czytaj(p.ns / 'ZUZYTA.json')['nonce']
        wz = [sys.executable, '-I', str(TU / 'uruchom_obciazenie.py'), '--wewnatrz', str(p.launch('wewnatrz')),
              '--autoryzacja', str(aut), '--nonce', a['nonce'], '--potwierdzenie', str(pot), '--',
              *p.argv_runner(nonce)]
        wymagaj(cmd == wz and os.readlink(f'/proc/{rodzic}/exe') == str(pathlib.Path(sys.executable).resolve()),
                'Runner nie jest dzieckiem chronionej bramki uruchamiacza')
        cg = pathlib.Path(U.cgroup_abs('self'))
        lim = {'memory.high': str(2816 * 2**20), 'memory.max': str(3 * 2**30),
               'memory.swap.max': str(256 * 2**20), 'cpu.max': '300000 100000'}
        wymagaj(all((cg / n).read_text().strip() == v for n, v in lim.items()), 'Limity aktywnej scope niezgodne')
        return {'scope': str(cg), 'limity': lim, 'nonce_nadzoru': a['nonce'],
                'pid_bramki': rodzic, 'argv_bramki': cmd}

    def nadzor_zywy(self, p, ochrona):
        a = czytaj(p.launch('autoryzacja'))
        pot = czytaj(p.launch('potwierdzenie'))
        wymagaj(a['nonce'] == pot['nonce'] == ochrona['nonce_nadzoru'] and a['scope'] == U.cgroup_abs('self') and
                all(a[n] == pot[n] for n in ('scope', 'pid_uruchamiacza', 'start_uruchamiacza',
                                              'pid_straznika', 'start_straznika')) and
                all(U.tozsamosc_zywa(a['pid_' + n], a['start_' + n])[0] for n in ('uruchamiacza', 'straznika')),
                'Nadzór zniknął lub zmienił tożsamość przed uruchomieniem')
        wymagaj(all((pathlib.Path(a['scope']) / n).read_text().strip() == v
                    for n, v in ochrona['limity'].items()), 'Zmiana limitów bezpośrednio przed startem')

    def blokada(self):
        return BQ.WylacznoscQemu(0)

    def start_qemu(self, argv, log):
        return subprocess.Popen(argv, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, env=self.srodowisko())

    def proces_zgodny(self, proc, argv):
        return proc['exe'] == QEMU and proc['argv'] == argv

    def diagnoza_procesu(self, proc, argv):
        """Surowe, osobno ocenione odczyty tożsamości potomka QEMU (bez decyzji)."""
        return diagnoza_po_exec(proc.pid, QEMU, argv, U.cgroup_abs('self'), os.getpid(), U.S.czas_startu(os.getpid()))

    def proces(self, proc, argv, diag):
        """Rekord procesu wyłącznie po spełnieniu każdego warunku; inaczej Blokada (fail closed)."""
        wymagaj(diag['pid'] == proc.pid and diag['oczekiwane']['exe'] == QEMU and diag['oczekiwane']['cmdline'] == argv,
                'Diagnoza nie dotyczy tego procesu i polecenia QEMU')
        wymagaj(diag['wynik'] == 'ZGODNY' and diag['proces'] == 'ZYWY' and not diag['niespelnione'] and
                all(diag['warunki'][n] == 'ZGODNY' for n in WARUNKI_PROCESU), opis_diagnozy(diag))
        od = diag['odczyty']
        return {'pid': proc.pid, 'exe': od['exe']['wartosc'], 'argv': od['cmdline']['wartosc'],
                'scope': od['cgroup']['wartosc'], 'start': diag['stat_przed']['wartosc']['start']}


class Procedura:
    def __init__(self, host):
        wymagaj((type(host) is Host and host.tryb == 'natywny' and host.ns == ROOT / '.brb-build' / SID
                  and host.root == ROOT and host.projekt == ROOT / PROJEKT) or
                 (type(host) is not Host and host.tryb == 'testowy'),
                 'Niedozwolone pochodzenie procedury')
        self.h = host
        self.natywny = type(host) is Host
        self.ns = host.ns
        self.pr = self.ns / 'procedura'
        self.kat = self.ns / 'sesja'
        self.obc = self.ns / 'obciazenia'
        self.wyniki = self.ns / 'wyniki'

    def launch(self, nazwa):
        return self.obc / f'{SID}.{nazwa}.json'

    def przestrzen(self, tryb):
        wymagaj(self.ns.is_dir(), f'Brak przestrzeni finalizacji sesji {SID}')
        wymagaj(not any(p.is_symlink() for p in (self.ns, *self.ns.parents, *self.ns.rglob('*'))),
                'Dowiązanie w przestrzeni sesji')
        ocz = {'procedura'} if tryb in ('sprawdz', 'uruchom') else {'procedura', 'ZUZYTA.json', 'sesja', 'obciazenia'}
        if tryb == 'runner':
            ocz = {'procedura', 'ZUZYTA.json', 'obciazenia'}
        if tryb == 'decyduj':
            ocz.add('wyniki')
        wymagaj(set(p.name for p in self.ns.iterdir()) == ocz, 'Istniejące wyniki, zużyta zgoda lub obca przestrzeń')
        wymagaj(set(p.name for p in self.pr.iterdir()) - {'ZGODA-WLASCICIELA.json'} ==
                {'kontrakt.json', 'host.json', 'inwentarz.json', 'ZATWIERDZENIE-KONTRAKTU.json'}, 'Nieoczekiwane pliki procedury')

    def sprawdz(self, tryb):
        self.przestrzen(tryb)
        self.k = k = czytaj(self.pr / 'kontrakt.json')
        self.p = p = self.h.projekt_zatwierdzony()
        wymagaj(k['format'] == FORMAT and k['status'] == 'ZATWIERDZONY' and k['sesja'] == SID
                and k['tryb'] == self.h.tryb and k['polityka'] == POLITYKA and k['adapter'] == S.ADAPTER
                and k['projekt_sha256'] == sha(self.h.projekt) and k['limity'] == PR.LIMITY
                and k['argv_szablon'] == p['argv_szablon'] == PR.SZABLON_ARGV
                and p['sesja'] == SID and p['punkty'] == list(F.PUNKTY) and k['artefakty'] == p['artefakty'],
                'Niezgodny kontrakt końcowy, profil lub sesja')
        self.art = {n: zwykly((self.h.root / v['plik']).absolute()) for n, v in p['artefakty'].items()}
        h = czytaj(self.pr / 'host.json')
        wymagaj(k['host_sha256'] == sha(self.pr / 'host.json'), 'Obcy manifest hosta')
        pliki = self.h.repo(k) | self.h.host(h)
        pliki.update({str(self.art[n]): v['sha256'] for n, v in p['artefakty'].items()})
        for f in (self.pr / 'kontrakt.json', self.pr / 'host.json', self.h.projekt):
            pliki[str(f)] = sha(f)
        self.hi = sha(zwykly(self.pr / 'inwentarz.json'))
        self.hk = AW.sha256_json(k)
        iw = czytaj(self.pr / 'inwentarz.json')
        wymagaj(iw == {'sesja': SID, 'kontrakt_sha256': self.hk, 'pliki': pliki}, 'Inwentarz wykonania nie jest dokładny')
        for n, skrot in pliki.items():
            f = pathlib.Path(n)
            # Pliki hosta mogą mieć przypięte mapowanie dowiązania R4.
            wymagaj(f.is_absolute() and '..' not in f.parts and sha(f) == skrot, f'Niezgodny wpis inwentarza {n}')
        zat = czytaj(self.pr / 'ZATWIERDZENIE-KONTRAKTU.json')
        wymagaj(zat == {'decyzja': 'ZATWIERDZAM KONTRAKT I INWENTARZ', 'tryb': self.h.tryb, 'sesja': SID,
                        'kontrakt_sha256': self.hk, 'inwentarz_sha256': self.hi},
                'Brak zatwierdzenia końcowego kontraktu i inwentarza')
        self.uklad = czytaj(self.art['uklad'])
        self.dma = czytaj(self.art['uklad_dma'])
        wymagaj(self.uklad['elf_sha256'] == self.dma['elf_sha256'] == p['elf_sha256'] and
                AW.sha256_json(self.dma) == p['dma_sha256'], 'Obcy układ artefaktu')
        if tryb != 'sprawdz':
            self.zgoda = czytaj(self.pr / 'ZGODA-WLASCICIELA.json')
            wymagaj(self.zgoda == {'decyzja': 'AUTORYZUJE JEDNA SESJE', 'tryb': self.h.tryb, 'sesja': SID,
                    'kontrakt_sha256': self.hk, 'inwentarz_sha256': self.hi}, 'Brak odrębnej zgody na kontrakt i inwentarz')
        self.argv_qemu()
        return self

    def tozsamosc(self, nonce):
        return {'tryb': self.h.tryb, 'sesja': SID, 'nonce': nonce, 'kontrakt_sha256': self.hk,
                'inwentarz_sha256': self.hi, 'zatwierdzenie_sha256': sha(self.pr / 'ZATWIERDZENIE-KONTRAKTU.json'), 'zgoda_sha256': sha(self.pr / 'ZGODA-WLASCICIELA.json')}

    def zuzycie(self, nonce=None):
        z = czytaj(self.ns / 'ZUZYTA.json')
        wymagaj(re.fullmatch(r'[0-9a-f]{32}', z['nonce']) and (nonce is None or nonce == z['nonce']) and
                z == dict(self.tozsamosc(z['nonce']), start=z['start'], mem_available_mib=z['mem_available_mib'], ponowienia=0)
                and z['mem_available_mib'] >= 4096, 'Obce lub niepełne zużycie zgody')
        return z

    def argv_qemu(self):
        argv = GPU.polecenie(self.h.kod_ovmf, self.kat / 'vars.fd', self.art['iso'], self.kat / 'serial.raw',
                             self.kat / 'qmp.sock', G.PROFIL_V4)
        podstaw = {'@OVMF_CODE@': self.h.kod_ovmf, '@PRYWATNE_VARS@': self.kat / 'vars.fd',
                   '@ISO_G4@': self.art['iso'], '@COM1@': self.kat / 'serial.raw', '@QMP@': self.kat / 'qmp.sock'}
        wz = [re.sub(r'@[A-Z0-9_]+@', lambda m: str(podstaw[m[0]]), a) for a in PR.SZABLON_ARGV]
        wymagaj(argv == wz and not GPU.sprawdz_polecenie(argv, self.h.vars_ovmf, G.PROFIL_V4),
                'Niezgodne dokładne polecenie QEMU')
        wymagaj(all(',' not in str(p) and len(os.fsencode(self.kat / 'qmp.sock')) < 108
                    for p in podstaw.values()), 'Niedozwolona ścieżka w profilu QEMU')
        return [QEMU, *argv[1:]]

    def argv_runner(self, nonce):
        return [*PY, str(TU / WEJSCIA[0]), SID, '_runner', nonce]

    def argv_launcher(self, nonce):
        return ['/usr/bin/timeout', '420', *PY, str(TU / 'uruchom_obciazenie.py'), '--id', SID,
                '--katalog', str(self.obc), '--qemu', '--memory-high', '2816M', '--memory-max', '3G',
                '--swap-max', '256M', '--cpu-quota', '300%', '--limit', '400', '--', *self.argv_runner(nonce)]

    def uruchom(self):
        self.sprawdz('uruchom')
        self.h.zasoby()
        nonce = secrets.token_hex(16)
        z = dict(self.tozsamosc(nonce), start=datetime.datetime.now().astimezone().isoformat(),
                 mem_available_mib=self.h.pamiec(), ponowienia=0)
        wymagaj(z['mem_available_mib'] >= 4096, 'Za mało pamięci przed zużyciem zgody')
        zapisz(self.ns / 'ZUZYTA.json', z)
        self.obc.mkdir()
        argv = self.argv_launcher(nonce)
        zapisz(self.obc / 'polecenie.json', argv)
        rc = self.h.wykonaj(argv)
        zapisz(self.obc / 'kod-procedury.json', dict(self.tozsamosc(nonce), kod=rc))
        if self.kat.is_dir():
            zapisz(self.obc / 'inwentarz-dossier.json', inwentarz(self.kat))
        zapisz(self.obc / 'inwentarz-obciazenia.json', inwentarz(self.obc))
        return rc

    def runner(self, nonce):
        # Wejście do scope sprawdza żywego strażnika przed długą kontrolą plików.
        ochrona = self.h.ochrona(self)
        self.sprawdz('runner')
        z = self.zuzycie(nonce)
        wymagaj(czytaj(self.obc / 'polecenie.json') == self.argv_launcher(nonce), 'Obce polecenie uruchamiacza')
        self.kat.mkdir(mode=0o700)
        argv = self.argv_qemu()
        wymagaj(len(os.fsencode(self.kat / 'qmp.sock')) < 108, 'Ścieżka QMP przekracza limit AF_UNIX')
        shutil.copyfile(self.h.vars_ovmf, self.kat / 'vars.fd')
        zapisz(self.kat / 'polecenie.json', argv)

        obs, koniec = [], {}
        serial = self.kat / 'serial.raw'
        def czytaj_com():
            return serial.read_bytes().decode('latin-1') if serial.exists() else ''
        with self.h.blokada(), (self.kat / 'qemu.log').open('x') as log, (self.kat / 'qmp.jsonl').open('x') as prot:
            mem = self.h.pamiec()
            wymagaj(mem >= 4096, 'Za mało pamięci bezpośrednio przed startem')
            self.h.nadzor_zywy(self, ochrona)
            zapisz(self.kat / 'start.json', dict(self.tozsamosc(nonce), ochrona=ochrona, mem_available_mib=mem,
                    vars_sha256=sha(self.kat / 'vars.fd'), iso_sha256=self.p['artefakty']['iso']['sha256']))
            proc = self.h.start_qemu(argv, log)
            t0 = time.monotonic()
            termin = t0 + self.h.budzet
            timer = threading.Timer(self.h.budzet, proc.kill)
            timer.daemon = True
            timer.start()
            qmp = None
            poprzedni = signal.signal(signal.SIGTERM, lambda *_: (_ for _ in ()).throw(InterruptedError('SIGTERM')))
            try:
                diag = self.h.diagnoza_procesu(proc, argv)
                zapisz(self.kat / 'proces-diagnoza.json', diag)
                zapisz(self.kat / 'proces.json', self.h.proces(proc, argv, diag))
                qmp = QT.Qmp(self.kat / 'qmp.sock', proc.pid, termin, prot, gotowosc=min(30, self.h.budzet))
                wersja = qmp.polecenie('query-version')
                kvm = qmp.polecenie('query-kvm')
                zapisz(self.kat / 'qmp-start.json', {'query-version': wersja, 'query-kvm': kvm, 'peer': qmp.peer})
                wymagaj(kvm.get('return', {}).get('enabled') is True and kvm['return'].get('present') is True,
                        'KVM nieaktywne')
                obs, koniec = S.petla(qmp, self.kat, self.uklad, self.dma, czytaj_com,
                                      lambda: proc.poll() is None, termin - min(20, self.h.budzet / 4),
                                      'natywny' if self.h.tryb == 'natywny' else 'syntetyczny', sesja=SID)
            except Exception as ex:
                koniec = {'powod': 'BLAD-TRANSPORTU-LUB-BUDZETU', 'blad': str(ex)}
            finally:
                if qmp is not None:
                    try:
                        qmp.polecenie('quit')
                    except Exception:
                        pass
                    qmp.close()
                try:
                    proc.wait(timeout=max(0.1, min(15, termin - time.monotonic())))
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
                timer.cancel()
                signal.signal(signal.SIGTERM, poprzedni)
            sock = self.kat / 'qmp.sock'
            if sock.exists():
                wymagaj(stat.S_ISSOCK(sock.lstat().st_mode), 'Obcy plik gniazda QMP')
                koniec['gniazdo_po_zakonczeniu'] = 'Pozostałe gniazdo usunięto po zakończeniu procesu'
                sock.unlink()
            koniec.update(qemu_kod=proc.returncode, czas_s=time.monotonic() - t0,
                          iso_po=sha(self.art['iso']))
        # Pochodzenie wiąże nagłówek wykonania oraz tryb każdej migawki.
        com = GPU.SA.zapisz_plik(self.kat, 'com1.log', czytaj_com().encode('utf-8'))
        d = {'format': G.FORMAT_DOWODOW, 'wersja': G.WERSJA_DOWODOW, 'adapter': S.ADAPTER,
             'sesja': SID, 'scenariusz': 'GPU-G4', 'kod_scenariusza': 2, 'tryb': self.h.tryb,
             'wykonanie': self.tozsamosc(z['nonce']), 'artefakty': {
                 'elf_sha256': self.p['elf_sha256'], 'uklad_sha256': self.p['uklad_sha256'],
                 'dma_sha256': self.p['dma_sha256'], 'kontrakt_sha256': self.hk},
             'obserwacje': obs, 'koniec': koniec, 'com1': com}
        zapisz(self.kat / 'dowody.json', d)
        return 0 if koniec['powod'] == 'ZAKONCZONO-PO-OBSERWACJACH' and proc.returncode == 0 else (
            5 if koniec['powod'] == G.ODMOWA_ROZRUCHU else 2)

    def ocen(self):
        self.sprawdz('decyduj')
        z = self.zuzycie()
        oc = AW.Ocena()
        k = G.Kontekst(oc)
        try:
            self.ocen_pochodzenie(k, z)
            dw = F.Dowody(self.kat)
            if dw.d is None:
                k.w(None, 'Brak dossier G4')
            else:
                d = dw.d
                k.w(d.get('tryb') == self.h.tryb and d.get('wykonanie') == self.tozsamosc(z['nonce'])
                    and d.get('artefakty', {}).get('kontrakt_sha256') == self.hk, 'Pochodzenie dossier')
                k.w(d.get('koniec', {}).get('qemu_kod') == 0 and
                    d.get('koniec', {}).get('iso_po') == sha(self.art['iso']) and
                    0 <= d['koniec']['czas_s'] <= 300, 'Zakończenie procesu i integralność ISO')
                k.w((self.kat / 'serial.raw').read_bytes().decode('latin-1').encode('utf-8') ==
                    (self.kat / 'com1.log').read_bytes(), 'COM1 zgodne z surowym portem szeregowym')
                for o in d.get('obserwacje', []):
                    m = G.migawka_obserwacji(k, dw, o, o['punkt'])
                    if m is not None:
                        ocz = 'natywny' if self.h.tryb == 'natywny' else 'syntetyczny'
                        k.w(m['meta']['tryb'] == ocz and 'fikstura' not in m['meta']['artefakty'],
                            'Pochodzenie migawki tej obserwacji')
                self.ocen_qmp(k, d, dw)
                # AK.ocen zawiera wspólne predykaty i historyczny warunek nagłówka syntetycznego.
                # Wyłącznie lokalny widok danych po sprawdzeniu rzeczywistego nagłówka.
                # Nie zapisuje się dossier syntetycznego ani nie używa jego decyzji.
                dw.d = dict(d, tryb='syntetyczny', wykonanie=None,
                            artefakty=dict(d['artefakty'], kontrakt_sha256=AW.sha256_json(self.p)))
                with sesja_predykatow():
                    AK.ocen(k, dw, self.p, self.uklad, self.dma, self.art['elf'])
            oc.braki.extend(dw.braki)
            oc.odrzucenia.extend(dw.odrzucenia)
        except (OSError, ValueError, KeyError, TypeError, IndexError, AttributeError, *G.BLEDY_STRUKTURY) as ex:
            oc.braki.append(f'Niepełne dane wykonania: {ex}')
        dec = 'ODRZUCONE' if oc.odrzucenia else 'NIEKOMPLETNE' if oc.braki or not oc.spelnione else (
            'AKCEPTACJA-NATYWNA' if self.natywny else 'AKCEPTACJA-TESTOWA')
        return dict(self.tozsamosc(z['nonce']), polityka=POLITYKA, decyzja=dec, kod=KODY[dec],
                    natywna=dec == 'AKCEPTACJA-NATYWNA', odrzucenia=oc.odrzucenia, braki=oc.braki, spelnione=oc.spelnione)

    def ocen_qmp(self, k, d, dw):
        """Niezależna kontrola rozmowy z gniazdem i powiązania odpowiedzi z dossier."""
        log = [json.loads(l) for l in zwykly(self.kat / 'qmp.jsonl').read_text().splitlines()]
        if not log:
            k.w(None, 'Brak protokołu QMP')
            return
        k.w(log[0]['kierunek'] == 'odbior' and 'QMP' in log[0]['dane'] and
            (self.h.tryb != 'natywny' or 'fikstura' not in log[0]['dane']), 'Powitanie QMP')
        pary, req, numer = [], None, 0
        for w in log[1:]:
            msg = w['dane']
            if w['kierunek'] == 'wyslanie':
                numer += 1
                k.w(req is None and msg.get('id') == numer, 'Kolejność żądania QMP')
                req = msg
            elif 'event' not in msg:
                if not k.w(req is not None and msg.get('id') == req['id'], 'Tożsamość odpowiedzi QMP'):
                    return
                pary.append((req, msg))
                req = None
        nazwy = [a['execute'] for a, _ in pary]
        k.w(nazwy[:3] == ['qmp_capabilities', 'query-version', 'query-kvm'] if len(nazwy) >= 3 else None,
            'Negocjacja i wczesne zapytania QMP')
        if len(pary) >= 3:
            start = czytaj(self.kat / 'qmp-start.json')
            k.w(all(start[a['execute']] == b for a, b in pary[1:3]), 'Wersja i KVM zgodne z dziennikiem')
        dozwolone = {'qmp_capabilities', 'query-version', 'query-kvm', 'query-pci', 'x-query-virtio',
                     'x-query-virtio-status', 'stop', 'cont', 'quit', 'query-status',
                     'human-monitor-command', 'pmemsave'}
        k.w(all(n in dozwolone for n in nazwy), 'Wyłącznie zatwierdzone polecenia QMP')
        for a, _ in pary:
            if a['execute'] == 'human-monitor-command':
                cmd = a['arguments']['command-line']
                k.w(cmd == 'info registers' or re.fullmatch(r'xp /512gx 0x[0-9a-f]+', cmd) is not None,
                    'HMP wyłącznie do odczytu')
            if a['execute'] == 'pmemsave':
                cel = pathlib.Path(a['arguments']['filename'])
                k.w(cel.parent == self.kat and re.fullmatch(r'(dma-)?tmp-\d{2}-G4-(przed|odmowa|po)\.bin', cel.name),
                    'Odczyt pamięci do izolowanego pliku')
        grupy = [[]]
        for a, b in pary:
            if a['execute'] == 'stop':
                grupy.append([])
            grupy[-1].append((a, b))
        obs = d.get('obserwacje', [])
        k.w(len(grupy) == len(obs) + 1, 'Oddzielna rozmowa QMP dla każdego zatrzymania')
        zestawy = [(d.get('koniec', {}).get('wczesne_qmp', {}), grupy[0])]
        zestawy += [(o.get('qmp', {}), gr) for o, gr in zip(obs, grupy[1:])]
        for pliki, gr in zestawy:
            for n in GPU.POLECENIA_QMP:
                if n not in pliki:
                    k.w(None, f'Brak surowej odpowiedzi {n}')
                    continue
                b = dw.plik(pliki[n], f'QMP {n}')
                if b is None:
                    continue
                raw = json.loads(b)
                k.w(any(a['execute'] == n and a['arguments'] == raw['argumenty'] and b == raw['odpowiedz']
                        for a, b in gr), f'Surowa odpowiedź {n} zgodna z rozmową QMP')
        for o, gr in zip(obs, grupy[1:]):
            rejestry = [b.get('return') for a, b in gr if a['execute'] == 'human-monitor-command'
                        and a['arguments']['command-line'] == 'info registers']
            statusy = [b.get('return') for a, b in gr if a['execute'] == 'query-status']
            k.w(rejestry == [o.get(n) for n in ('rejestry_surowe', 'rejestry_surowe_po', 'rejestry_po_dma')]
                if len(rejestry) == 3 else None, 'Rejestry obserwacji zgodne z dziennikiem')
            k.w(statusy == [o.get(n) for n in ('status_po_stop', 'status_po', 'status_po_dma')]
                if len(statusy) == 3 else None, 'Statusy obserwacji zgodne z dziennikiem')
            k.w(sum(a['execute'] == 'cont' and 'return' in b for a, b in gr) == 1
                if o.get('status') == 'PRZECHWYCONY' else None, 'Jedno wznowienie obserwacji')
        if d.get('koniec', {}).get('powod') == 'ZAKONCZONO-PO-OBSERWACJACH':
            k.w(len(obs) == 3 and nazwy.count('stop') == nazwy.count('cont') == 3 and
                ((nazwy[-1:] == ['quit'] and req is None) or (req and req['execute'] == 'quit')),
                'Komplet obserwacji i zakończenie QMP')

    def ocen_pochodzenie(self, k, z):
        t = self.tozsamosc(z['nonce'])
        kod = czytaj(self.obc / 'kod-procedury.json')
        kn = czytaj(self.launch('koniec-uruchamiacza'))
        u = czytaj(self.launch('uruchomienie'))
        w = czytaj(self.launch('wewnatrz'))
        pd = czytaj(self.launch('podsumowanie'))
        a = czytaj(self.launch('autoryzacja'))
        got = czytaj(self.launch('gotowosc'))
        pot = czytaj(self.launch('potwierdzenie'))
        st = czytaj(self.kat / 'start.json')
        diag = czytaj(self.kat / 'proces-diagnoza.json')
        proc = czytaj(self.kat / 'proces.json')
        k.w(kod == dict(t, kod=kod['kod']) and kn['stan'] == u['stan'] == 'ZAKONCZONE' and
            kn['kod'] == u['kod'] == u['rc'] == w['rc'] == kod['kod'] and w['stan'] == 'WYKONANE',
            'Zgodność kodów procedury, uruchamiacza i procesu adaptera')
        koniec = czytaj(self.kat / 'dowody.json')['koniec']['powod']
        k.w(True if kod['kod'] == 0 else None if (kod['kod'], koniec) in
            ((5, G.ODMOWA_ROZRUCHU), (2, 'BUDZET-LUB-NIEKOMPLETNE'), (2, 'BLAD-TRANSPORTU-LUB-BUDZETU'),
             (2, 'POMINIETE-OKNO'), (2, 'BLAD-ZATRZYMANIA'), (2, 'BLAD-STABILIZACJI')) else False,
            'Sukces całego procesu wykonania')
        k.w(czytaj(self.obc / 'polecenie.json') == self.argv_launcher(z['nonce']) and
            u['polecenie'] == self.argv_runner(z['nonce']) and u['id'] == a['id'] == SID and
            u['limity'] == {n: PR.LIMITY[n] for n in ('MemoryHigh', 'MemoryMax', 'MemorySwapMax')} and
            u['kontrola_wstepna']['avail_mib'] >= 4096 and u['kontrola_wstepna']['wymagane_mib'] == 4096, 'Dokładne polecenie chronionego wykonania')
        k.w(pd['wynik'] == 'OK' and pd['alarmy_agenta'] == 0 and
            all(pd['events_agenta_koniec'].get(n) == 0 for n in ('oom', 'oom_kill')) and
            all(w['memory_events_scope'].get(n) == 0 for n in ('oom', 'oom_kill')) and
            not any(self.launch(n).exists() for n in ('znacznik', 'alarm')), 'Strażnik bez interwencji i OOM')
        pola = ('scope', 'pid_straznika', 'start_straznika', 'pid_uruchamiacza', 'start_uruchamiacza')
        k.w(pot['stan'] == 'NADZOR' and pot['nonce'] == a['nonce'] == st['ochrona']['nonce_nadzoru'] and
            all(pot[n] == a[n] == w['bramka']['autoryzacja'][n] for n in pola) and
            kn['pid'] == a['pid_uruchamiacza'] and a['scope'].endswith(f'/brb-obc-{SID}.scope') and
            a['scope'] == w['cgroup'] == st['ochrona']['scope'] == proc['scope'] and
            u['plik_wewnatrz'] == w and u['plik_podsumowanie'] == pd, 'Powiązanie żywego nadzoru z procesem')
        k.w(got['stan'] == 'GOTOWY' and got['pid'] == a['pid_straznika'] and
            got['cgroup_strażnika'] == u['strażnik']['cgroup_rzeczywista'] == u['strażnik']['cgroup_oczekiwana'] ==
            u['strażnik']['cgroup_zgloszona'] and got['cgroup_strażnika'].endswith(f'/brb-straznik-{SID}.service') and
            got['agent'] == u['agent'] and got['agent'] != got['cgroup_strażnika'] and
            got['obciazenie'] == a['scope'] == u['obciazenie']['cgroup_rzeczywista'] ==
            u['obciazenie']['cgroup_oczekiwana'], 'Odrębne scope agenta, strażnika i obciążenia')
        k.w(all(st[n] == v for n, v in t.items()) and st['mem_available_mib'] >= 4096 and st['vars_sha256'] == sha(self.h.vars_ovmf) and
            st['iso_sha256'] == sha(self.art['iso']) and st['ochrona']['limity'] == {
                'memory.high': str(2816 * 2**20), 'memory.max': str(3 * 2**30),
                'memory.swap.max': str(256 * 2**20), 'cpu.max': '300000 100000'},
            'Tożsamość i rzeczywiste limity startu')
        k.w(diag.get('format') == FORMAT_DIAGNOZY and diag['wynik'] == 'ZGODNY' and diag['proces'] == 'ZYWY' and
            diag['oczekiwanie_exec']['stan'] == 'GOTOWY' and
            all(diag['warunki'].get(n) == 'ZGODNY' for n in WARUNKI_PROCESU) and diag['pid'] == proc['pid'] and
            diag['odczyty']['exe']['wartosc'] == proc['exe'] and diag['odczyty']['cmdline']['wartosc'] == proc['argv'] and
            diag['odczyty']['cgroup']['wartosc'] == diag['oczekiwane']['cgroup'] and
            diag['stat_przed']['wartosc']['start'] == proc['start'], 'Diagnoza tożsamości procesu zgodna z rekordem procesu')
        k.w(czytaj(self.kat / 'polecenie.json') == self.argv_qemu() and
            self.h.proces_zgodny(proc, self.argv_qemu()) and proc['pid'] > 0 and proc['start'] > 0, 'Rzeczywisty proces i profil QEMU')
        q = czytaj(self.kat / 'qmp-start.json')
        k.w(q['peer']['pid'] == proc['pid'] and q['peer']['uid'] == os.getuid(), 'Gniazdo QMP związane z PID procesu')
        if self.natywny:
            wz = [sys.executable, '-I', str(TU / 'uruchom_obciazenie.py'), '--wewnatrz', str(self.launch('wewnatrz')),
                  '--autoryzacja', str(self.launch('autoryzacja')), '--nonce', a['nonce'],
                  '--potwierdzenie', str(self.launch('potwierdzenie')), '--', *self.argv_runner(z['nonce'])]
            k.w(st['ochrona']['pid_bramki'] > 0 and st['ochrona']['argv_bramki'] == wz,
                'Rzeczywista bramka procesu nadrzędnego')
        k.w(q['query-kvm']['return'] == {'enabled': True, 'present': True} and
            q['query-version']['return']['qemu'] == {'major': 10, 'minor': 2, 'micro': 1} and
            q['query-version']['return']['package'] == ('Debian 1:10.2.1+ds-1ubuntu3.4' if self.natywny else 'FIKSTURA'),
            'Surowe potwierdzenie KVM i wersji QMP')
        seal = self.obc / 'inwentarz-obciazenia.json'
        k.w(czytaj(seal) == inwentarz(self.obc, bez=seal), 'Kompletny inwentarz uruchamiacza i strażnika')
        k.w(czytaj(self.wyniki / 'inwentarz-dowodow.json') == czytaj(self.obc / 'inwentarz-dossier.json') == inwentarz(self.kat), 'Kompletny inwentarz dossier')

    def akceptuj(self):
        self.sprawdz('akceptuj')
        self.zuzycie()
        self.wyniki.mkdir()
        zapisz(self.wyniki / 'inwentarz-dowodow.json', inwentarz(self.kat))
        cmd = [*PY, str(TU / 'uruchom_obciazenie.py'), '--id', SID + '-akceptacja',
               '--katalog', str(self.wyniki), '--memory-high', '768M', '--memory-max', '1G',
               '--swap-max', '0', '--limit', '900', '--', *PY, str(TU / WEJSCIA[0]), SID, '_decyduj']
        rc = self.h.wykonaj(cmd)
        d = czytaj(self.wyniki / 'decyzja-surowa.json')
        ocena_proc = czytaj(self.wyniki / f'{SID}-akceptacja.koniec-uruchamiacza.json')
        ocena_straz = czytaj(self.wyniki / f'{SID}-akceptacja.podsumowanie.json')
        wymagaj(ocena_proc['stan'] == 'ZAKONCZONE' and ocena_proc['kod'] == rc and
                ocena_straz['wynik'] == 'OK' and ocena_straz['alarmy_agenta'] == 0,
                'Nieudane chronione wykonanie oceny offline')
        wymagaj(d['kod'] == rc == KODY.get(d['decyzja']) and d['polityka'] == POLITYKA and
                all(d[n] == v for n, v in self.tozsamosc(self.zuzycie()['nonce']).items()) and
                d['natywna'] == (d['decyzja'] == 'AKCEPTACJA-NATYWNA') and
                (rc != 0 or d['decyzja'] == ('AKCEPTACJA-NATYWNA' if self.natywny else 'AKCEPTACJA-TESTOWA')),
                'Niespójna decyzja i kod procesu')
        # Niezależne ponowne sprawdzenie granicy procesu przed publikacją decyzji.
        if rc == 0:
            oc = AW.Ocena()
            self.ocen_pochodzenie(G.Kontekst(oc), self.zuzycie())
            wymagaj(not oc.braki and not oc.odrzucenia and not d['braki'] and not d['odrzucenia'],
                    'Nieudane wykonanie mimo dodatniej decyzji')
        # Publikacja decyzji jest ostatnim zapisem. Nie może wyprzedzić kompletu końcowych dowodów.
        decyzja = self.wyniki / 'decyzja.json'
        koncowy = inwentarz(self.ns)
        koncowy[str(decyzja.relative_to(self.ns))] = AW.sha256_bajtow(bajty_json(d))
        zapisz(self.wyniki / 'inwentarz-koncowy.json', koncowy)
        zapisz(decyzja, d)
        return rc

    def main(self, args):
        try:
            wymagaj(not args or args[0] not in SESJE_ZUZYTE, f'Sesja {args[0] if args else None} jest historyczna i zużyta')
            wymagaj(args and args[0] == SID, f'Wymagana jawna sesja {SID}: SESJA sprawdz|uruchom|akceptuj')
            args = args[1:]
            if args == ['sprawdz']:
                self.sprawdz('sprawdz')
                self.h.zasoby()
                print('Kontrakt i inwentarz zgodne. Wymagana odrębna zgoda właściciela.')
                return 0
            if args == ['uruchom']:
                return self.uruchom()
            if args == ['akceptuj']:
                return self.akceptuj()
            if len(args) == 2 and args[0] == '_runner':
                return self.runner(args[1])
            if args == ['_decyduj']:
                d = self.ocen()
                zapisz(self.wyniki / 'decyzja-surowa.json', d)
                print(d['decyzja'])
                return d['kod']
            raise Blokada('Dozwolone tryby: sprawdz, uruchom, akceptuj')
        except (OSError, ValueError, KeyError, TypeError, AttributeError, subprocess.SubprocessError) as ex:
            print(f'ZABLOKOWANE: {ex}', file=sys.stderr)
            return 3


if __name__ == '__main__':
    if not sys.flags.isolated or not sys.flags.dont_write_bytecode or any(
            n.startswith(('LD_', 'QEMU_')) for n in os.environ):
        print('ZABLOKOWANE: wymagany izolowany Python -I -B i standardowe środowisko wykonania', file=sys.stderr)
        sys.exit(3)
    os.environ['PATH'] = PATH
    sys.exit(Procedura(Host()).main(sys.argv[1:]))
