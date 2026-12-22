#!/usr/bin/env python3
"""Próby całej nowej procedury przez odrębne procesy i gniazdo UNIX. Wszystkie dane są testowe."""
import contextlib
import json
import importlib.util
import os
import pathlib
import socket
import subprocess
import sys
import time
import unittest
from unittest.mock import patch

TU = pathlib.Path(__file__).resolve()
sys.path.insert(0, str(TU.parent))
import test_6s5a_gpu_g4_adapter as FIK
import procedura_gpu_g4_native_6s5a as N

ROOT = TU.parents[1]
# Mutacje są wybieralne wyłącznie w uprzęży offline; prawdziwy punkt wejścia nie zna tej zmiennej.
if os.environ.get('G4_NATIVE_MUTANT'):
    spec = importlib.util.spec_from_file_location('mutant_g4_native', os.environ['G4_NATIVE_MUTANT'])
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.TU, mod.ROOT = N.TU, N.ROOT
    mod.Host.root, mod.Host.ns, mod.Host.projekt = N.Host.root, N.Host.ns, N.Host.projekt
    N = mod

if 'G4_NATIVE_TESTY' in os.environ:
    BAZA = pathlib.Path(os.environ['G4_NATIVE_TESTY']).absolute()
else:
    katalog = ROOT / '.brb-build/6s5a-gpu-g4-native-prep'
    for i in range(1, 100):
        BAZA = katalog / f't{i}'
        try:
            BAZA.mkdir(parents=True)
            break
        except FileExistsError:
            continue
    else:
        raise RuntimeError('Brak wolnej przestrzeni testowej; wskaż G4_NATIVE_TESTY')
    os.environ['G4_NATIVE_TESTY'] = str(BAZA)
PY = [sys.executable, '-B', str(TU)]
LIMIT = {'memory.high': str(2816 * 2**20), 'memory.max': str(3 * 2**30),
         'memory.swap.max': str(256 * 2**20), 'cpu.max': '300000 100000'}
SCOPE = '/fikstura/brb-obc-kvm-gpu-f1.scope'


def edytuj(p, f):
    d = N.czytaj(p)
    f(d)
    p.write_text(json.dumps(d, ensure_ascii=False))


class HostTestowy(N.Host):
    """Przekierowanie wyłącznie granic hosta i procesów w uprzęży testowej."""
    tryb = 'testowy'
    root = ROOT

    def __init__(self, baza, mut):
        self.ns, self.mut = baza, mut
        self.projekt = baza / 'projekt-testowy.json'
        self.kod_ovmf = baza / 'kod-fikstury.fd'
        self.vars_ovmf = baza / 'vars-fikstury.fd'
        self.budzet = 3 if mut in ('timeout', 'brak-qmp') else 40

    def projekt_zatwierdzony(self):
        p = N.czytaj(self.projekt)
        N.wymagaj(p['elf_sha256'] != N.PR.ELF and p['status'] == 'PROJEKT', 'Fikstura musi być odrębna')
        return p

    def repo(self, k):
        N.wymagaj(k['narzedzia_commit'] == 'FIKSTURA', 'Obcy commit testowy')
        return {str(TU): N.sha(TU)}

    def host(self, h):
        N.wymagaj(h['tryb'] == 'testowy', 'Obcy host testowy')
        return {str(p): N.sha(p) for p in (self.kod_ovmf, self.vars_ovmf)}

    def pamiec(self):
        return 4095 if self.mut == 'pamiec' else 5000

    def zasoby(self):
        N.wymagaj(self.pamiec() >= 4096, 'Za mało pamięci w fiksturze')

    def wykonaj(self, argv):
        if argv[0] == '/usr/bin/timeout':
            if self.mut == 'timeout-launchera':
                return 124
            return subprocess.call([*PY, 'launcher', str(self.ns), self.mut, argv[-1]])
        N.wymagaj(argv[-1] == '_decyduj', 'Nieoczekiwane polecenie potomne')
        rc = subprocess.call([*PY, 'decyduj', str(self.ns), self.mut])
        if self.mut == 'falszywie-dodatnia':
            dec = self.ns / 'wyniki/decyzja-surowa.json'
            edytuj(dec, lambda d: d.update(decyzja='AKCEPTACJA-TESTOWA', kod=0, braki=[], odrzucenia=[]))
            rc = 0
        rc = 1 if self.mut == 'kod-decyzji' else rc
        p = N.Procedura(self)
        N.zapisz(p.wyniki / f'{N.SID}-akceptacja.koniec-uruchamiacza.json', {'stan': 'ZAKONCZONE', 'kod': rc})
        N.zapisz(p.wyniki / f'{N.SID}-akceptacja.podsumowanie.json', {'wynik': 'OK', 'alarmy_agenta': 0})
        return rc

    def ochrona(self, p):
        a = N.czytaj(p.launch('autoryzacja'))
        pot = N.czytaj(p.launch('potwierdzenie'))
        N.wymagaj(a['nonce'] == pot['nonce'] and a['pid_uruchamiacza'] == os.getppid(),
                   'Brak żywego testowego uruchamiacza')
        return {'scope': SCOPE, 'limity': LIMIT, 'nonce_nadzoru': a['nonce']}

    def nadzor_zywy(self, p, ochrona):
        N.wymagaj(self.ochrona(p) == ochrona, 'Zanik testowego nadzoru')

    def blokada(self):
        return contextlib.nullcontext()

    def start_qemu(self, argv, log):
        # Jedyny uruchamiany proces urządzenia: interpreter kontrolowanego serwera UNIX.
        N.wymagaj(argv[0] == N.QEMU, 'Obcy plan polecenia')
        N.zapisz(self.ns / 'sesja' / 'granica-testowa.json', {'plan': argv, 'proces': 'serwer-fikstury'})
        return subprocess.Popen([*PY, 'qmp', str(self.ns), self.mut], stdout=log, stderr=subprocess.STDOUT)

    def diagnoza_procesu(self, proc, argv):
        # Rzeczywista funkcja tożsamości na rzeczywistym potomku (interpreter serwera fikstury), bez QEMU.
        exe = N.QEMU if self.mut == 'proces-obcy' else os.path.realpath(sys.executable)
        return N.tozsamosc_procesu(proc.pid, exe, [*PY, 'qmp', str(self.ns), self.mut],
                                   N.U.cgroup_abs('self'), os.getpid(), N.U.S.czas_startu(os.getpid()))

    def proces(self, proc, argv, diag):
        N.wymagaj(diag['wynik'] == 'ZGODNY' and not diag['niespelnione'], N.opis_diagnozy(diag))
        return {'pid': proc.pid, 'exe': diag['odczyty']['exe']['wartosc'], 'argv': diag['odczyty']['cmdline']['wartosc'],
                'scope': SCOPE, 'start': diag['stat_przed']['wartosc']['start'],
                'tryb': 'testowy'}

    def proces_zgodny(self, proc, argv):
        return proc['tryb'] == 'testowy' and proc['exe'] == os.path.realpath(sys.executable) and (
            proc['argv'] == [*PY, 'qmp', str(self.ns), self.mut])


def launcher(baza, mut, nonce):
    host = HostTestowy(baza.parent, mut)
    host.ns = baza
    p = N.Procedura(host)
    a = {'id': N.SID, 'nonce': '1' * 32, 'pid_uruchamiacza': os.getpid(),
         'start_uruchamiacza': N.U.S.czas_startu(os.getpid()), 'pid_straznika': os.getpid(),
         'start_straznika': N.U.S.czas_startu(os.getpid()), 'scope': SCOPE}
    cg_s = '/fikstura/brb-straznik-kvm-gpu-f1.service'
    N.zapisz(p.launch('gotowosc'), {'stan': 'GOTOWY', 'pid': a['pid_straznika'], 'cgroup_strażnika': cg_s,
                                    'agent': '/fikstura/agent', 'obciazenie': SCOPE})
    N.zapisz(p.launch('autoryzacja'), a)
    N.zapisz(p.launch('potwierdzenie'), dict(a, stan='NADZOR'))
    rc = subprocess.call([*PY, 'runner', str(baza), mut, nonce])
    if mut in ('launcher', 'falszywie-dodatnia'):
        rc = 7
    w = {'stan': 'WYKONANE', 'rc': rc, 'bramka': {'autoryzacja': a}, 'cgroup': SCOPE, 'memory_events_scope': {'oom': 0, 'oom_kill': 0}}
    pd = {'wynik': 'ALARM' if mut == 'straznik' else 'OK', 'alarmy_agenta': 0, 'events_agenta_koniec': {'oom': 0, 'oom_kill': 0}}
    N.zapisz(p.launch('wewnatrz'), w)
    N.zapisz(p.launch('podsumowanie'), pd)
    N.zapisz(p.launch('koniec-uruchamiacza'), {'stan': 'ZAKONCZONE', 'kod': rc, 'pid': os.getpid()})
    N.zapisz(p.launch('uruchomienie'), {'id': N.SID, 'stan': 'ZAKONCZONE', 'kod': rc, 'rc': rc,
             'polecenie': p.argv_runner(nonce), 'limity': {n: N.PR.LIMITY[n] for n in ('MemoryHigh', 'MemoryMax', 'MemorySwapMax')},
             'kontrola_wstepna': {'avail_mib': 5000, 'wymagane_mib': 4096},
             'agent': '/fikstura/agent',
             'strażnik': {'cgroup_rzeczywista': cg_s, 'cgroup_oczekiwana': cg_s, 'cgroup_zgloszona': cg_s},
             'obciazenie': {'cgroup_rzeczywista': SCOPE, 'cgroup_oczekiwana': SCOPE}, 'plik_wewnatrz': w, 'plik_podsumowanie': pd})
    return rc


def serwer(baza, mut):
    kat = baza / 'sesja'
    if mut == 'brak-qmp':
        time.sleep(20)
        return
    q, log, *_ = FIK.przygotuj(baza.parent / 'model-serwera', {'dma': 'used-len', 'brak-okna': 'brak-punktu'}.get(mut))
    sc = kat / 'qmp.sock'
    serial = kat / 'serial.raw'
    if mut == 'odmowa-rozruchu':
        log[:] = ['[BRB] blad fazy 4C: BRB-E123\nJadro nie zostalo uruchomione\n']
    if mut == 'timeout':
        log[:] = ['Oczekiwanie modelu\n']
    serial.write_text(''.join(log))
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as srv:
        srv.bind(str(sc))
        srv.listen(1)
        try:
            conn, _ = srv.accept()
            with conn, conn.makefile('rwb') as f:
                def wyslij(d):
                    f.write(json.dumps(d).encode() + b'\n')
                    f.flush()
                wyslij({'QMP': {'version': {'qemu': {'major': 10, 'minor': 2, 'micro': 1}}, 'capabilities': []},
                        'fikstura': True})
                for l in f:
                    req = json.loads(l)
                    n = req['execute']
                    if n in ('qmp_capabilities', 'quit'):
                        odp = {'return': {}}
                    elif n == 'query-kvm':
                        odp = {'return': {'enabled': True, 'present': True}}
                    elif n == 'query-version':
                        odp = {'return': {'qemu': {'major': 10, 'minor': 2, 'micro': 1}, 'package': 'FIKSTURA'}}
                    else:
                        odp = q.polecenie(n, **req['arguments'])
                    serial.write_text(''.join(log))
                    wyslij(dict(odp, id=req['id']))
                    if n == 'quit':
                        break
        finally:
            sc.unlink(missing_ok=True)


class TestProcedura(unittest.TestCase):
    nr = 0

    def przygotuj(self, mut='pozytywny'):
        TestProcedura.nr += 1
        baza = BAZA / f'{TestProcedura.nr:02d}'
        baza.mkdir(parents=True)
        # Materiał testowy jest poza właściwą przestrzenią sesji. Krótka ścieżka gniazda AF_UNIX.
        _, _, pro, u, ud, elf = FIK.przygotuj(baza / 'material')
        host = HostTestowy(baza, mut)
        for p in (host.kod_ovmf, host.vars_ovmf):
            p.write_bytes(b'FIKSTURA')
        iso = baza / 'iso-fikstury'
        iso.write_bytes(b'ISO FIKSTURY')
        up, dp = baza / 'uklad.json', baza / 'dma.json'
        N.zapisz(up, u)
        N.zapisz(dp, ud)
        art = {n: {'plik': str(p), 'sha256': N.sha(p)} for n, p in
               [('elf', elf), ('iso', iso), ('uklad', up), ('uklad_dma', dp)]}
        pro.update(artefakty=art, argv_szablon=N.PR.SZABLON_ARGV)
        N.zapisz(host.projekt, pro)
        # Procedura ma odrębny katalog, bez plików wejściowych i testowego projektu.
        host.ns = baza / 'x'
        host.ns.mkdir()
        # Dzieci otrzymują katalog bazowy; rekonstruują te same ścieżki.
        p = N.Procedura(host)
        p.pr.mkdir()
        N.zapisz(p.pr / 'host.json', {'tryb': 'testowy'})
        k = {'format': N.FORMAT, 'status': 'ZATWIERDZONY', 'sesja': N.SID, 'tryb': 'testowy',
             'polityka': N.POLITYKA, 'adapter': N.S.ADAPTER, 'projekt_sha256': N.sha(host.projekt),
             'limity': N.PR.LIMITY, 'argv_szablon': N.PR.SZABLON_ARGV, 'artefakty': art,
             'host_sha256': N.sha(p.pr / 'host.json'), 'narzedzia_commit': 'FIKSTURA'}
        N.zapisz(p.pr / 'kontrakt.json', k)
        pliki = host.repo(k) | host.host({'tryb': 'testowy'}) | {v['plik']: v['sha256'] for v in art.values()}
        for f in (p.pr / 'kontrakt.json', p.pr / 'host.json', host.projekt):
            pliki[str(f)] = N.sha(f)
        N.zapisz(p.pr / 'inwentarz.json', {'sesja': N.SID, 'kontrakt_sha256': N.AW.sha256_json(k), 'pliki': pliki})
        wsp = {'tryb': 'testowy', 'sesja': N.SID, 'kontrakt_sha256': N.AW.sha256_json(k),
               'inwentarz_sha256': N.sha(p.pr / 'inwentarz.json')}
        N.zapisz(p.pr / 'ZATWIERDZENIE-KONTRAKTU.json', dict(wsp, decyzja='ZATWIERDZAM KONTRAKT I INWENTARZ'))
        if mut != 'brak-zgody':
            N.zapisz(p.pr / 'ZGODA-WLASCICIELA.json', dict(wsp, decyzja='AUTORYZUJE JEDNA SESJE'))
        return p

    def blokada(self, mut, zmien=lambda p: None):
        p = self.przygotuj(mut)
        zmien(p)
        self.assertEqual(p.main(['uruchom']), 3)
        self.assertFalse(p.kat.exists())
        self.assertFalse((p.ns / 'ZUZYTA.json').exists())

    def przebieg(self, mut, kod, decyzja):
        p = self.przygotuj(mut)
        self.assertEqual(p.main(['sprawdz']), 0)
        self.assertEqual(p.main(['uruchom']), kod)
        rc = p.main(['akceptuj'])
        raw = N.czytaj(p.wyniki / 'decyzja-surowa.json')
        self.assertEqual(raw['decyzja'], decyzja, raw['braki'] + raw['odrzucenia'])
        self.assertFalse(raw['natywna'])
        self.assertEqual(rc, raw['kod'] if mut != 'kod-decyzji' else 3)
        return p

    def test_pozytywny(self):
        p = self.przebieg('pozytywny', 0, 'AKCEPTACJA-TESTOWA')
        koncowy = p.wyniki / 'inwentarz-koncowy.json'
        self.assertEqual(N.czytaj(koncowy), N.inwentarz(p.ns, bez=koncowy))
        self.assertEqual(p.main(['uruchom']), 3)
        self.assertEqual(p.main(['akceptuj']), 3)
        self.assertEqual(p.main(['_runner', N.czytaj(p.ns / 'ZUZYTA.json')['nonce']]), 3)

    def test_brak_zgody(self):
        self.blokada('brak-zgody')

    def zwiaz_testowo(self, p):
        k = N.czytaj(p.pr / 'kontrakt.json')
        inv = p.pr / 'inwentarz.json'
        def zmien(d):
            d['kontrakt_sha256'] = N.AW.sha256_json(k)
            d['pliki'][str(p.pr / 'kontrakt.json')] = N.sha(p.pr / 'kontrakt.json')
        edytuj(inv, zmien)
        for n in ('ZATWIERDZENIE-KONTRAKTU.json', 'ZGODA-WLASCICIELA.json'):
            edytuj(p.pr / n, lambda d: d.update(kontrakt_sha256=N.AW.sha256_json(k), inwentarz_sha256=N.sha(inv)))

    def test_niepelny_inwentarz_zatwierdzony(self):
        def zmien(p):
            edytuj(p.pr / 'inwentarz.json', lambda d: d['pliki'].pop(str(TU)))
            self.zwiaz_testowo(p)
        self.blokada('inwentarz-zatwierdzony', zmien)

    def test_obcy_profil_zatwierdzony(self):
        def zmien(p):
            edytuj(p.pr / 'kontrakt.json', lambda d: d['argv_szablon'].append('-S'))
            self.zwiaz_testowo(p)
        self.blokada('profil-zatwierdzony', zmien)

    def test_inwentarz(self):
        self.blokada('inwentarz', lambda p: edytuj(p.pr / 'inwentarz.json', lambda d: d['pliki'].pop(next(iter(d['pliki'])))))

    def test_obca_sesja(self):
        self.blokada('sesja', lambda p: edytuj(p.pr / 'kontrakt.json', lambda d: d.update(sesja='kvm-gpu-2')))

    def test_obcy_artefakt(self):
        self.blokada('artefakt', lambda p: (p.h.projekt.parent / 'iso-fikstury').write_bytes(b'OBCE ISO'))

    def test_profil(self):
        self.blokada('profil', lambda p: edytuj(p.pr / 'kontrakt.json', lambda d: d['argv_szablon'].append('-S')))

    def test_pamiec(self):
        self.blokada('pamiec')

    def test_launcher(self):
        self.przebieg('launcher', 7, 'ODRZUCONE')

    def test_obca_odpowiedz_qmp(self):
        p = self.przygotuj()
        self.assertEqual(p.main(['uruchom']), 0)
        q = p.kat / 'qmp.jsonl'
        linie = [json.loads(l) for l in q.read_text().splitlines()]
        for l in linie:
            if l['kierunek'] == 'odbior' and isinstance(l['dane'].get('return'), list):
                l['dane']['return'] = []
                break
        q.write_text(''.join(json.dumps(l) + '\n' for l in linie))
        (p.obc / 'inwentarz-dossier.json').write_text(json.dumps(N.inwentarz(p.kat)))
        seal = p.obc / 'inwentarz-obciazenia.json'
        seal.write_text(json.dumps(N.inwentarz(p.obc, bez=seal)))
        self.assertEqual(p.main(['akceptuj']), 1)
        w = N.czytaj(p.wyniki / 'decyzja.json')
        self.assertIn('zgodna z rozmową QMP', ' '.join(w['odrzucenia']))

    def test_proces_obcy(self):
        # Rzeczywista diagnoza potomka: plik wykonywalny inny niż oczekiwany. Diagnoza zapisana, rekord procesu nie.
        p = self.przebieg('proces-obcy', 2, 'NIEKOMPLETNE')
        d = N.czytaj(p.kat / 'proces-diagnoza.json')
        self.assertEqual((d['wynik'], d['proces'], d['warunki']['exe']), ('NIEZGODNY', 'ZYWY', 'NIEZGODNY'))
        self.assertEqual({n: s for n, s in d['warunki'].items() if n != 'exe'}, dict.fromkeys(('cmdline', 'cgroup', 'rodzic', 'start'), 'ZGODNY'))
        self.assertFalse((p.kat / 'proces.json').exists())
        koniec = N.czytaj(p.kat / 'dowody.json')['koniec']
        self.assertIn('exe=NIEZGODNY', koniec['blad'])
        self.assertFalse(N.czytaj(p.wyniki / 'decyzja.json')['natywna'])

    def test_diagnoza_procesu_podmieniona(self):
        p = self.przygotuj()
        self.assertEqual(p.main(['uruchom']), 0)
        edytuj(p.kat / 'proces-diagnoza.json', lambda d: d['warunki'].update(cgroup='NIEZGODNY'))
        (p.obc / 'inwentarz-dossier.json').write_text(json.dumps(N.inwentarz(p.kat)))
        seal = p.obc / 'inwentarz-obciazenia.json'
        seal.write_text(json.dumps(N.inwentarz(p.obc, bez=seal)))
        self.assertEqual(p.main(['akceptuj']), 1)
        w = N.czytaj(p.wyniki / 'decyzja.json')
        self.assertIn('Diagnoza tożsamości procesu', ' '.join(w['odrzucenia']))
        self.assertFalse(w['natywna'])

    def test_brak_diagnozy_procesu(self):
        p = self.przygotuj()
        self.assertEqual(p.main(['uruchom']), 0)
        (p.kat / 'proces-diagnoza.json').unlink()
        (p.obc / 'inwentarz-dossier.json').write_text(json.dumps(N.inwentarz(p.kat)))
        seal = p.obc / 'inwentarz-obciazenia.json'
        seal.write_text(json.dumps(N.inwentarz(p.obc, bez=seal)))
        self.assertEqual(p.main(['akceptuj']), 2)
        w = N.czytaj(p.wyniki / 'decyzja.json')
        self.assertEqual(w['decyzja'], 'NIEKOMPLETNE')
        self.assertFalse(w['natywna'])

    def test_straznik(self):
        self.przebieg('straznik', 0, 'ODRZUCONE')

    def test_brak_qmp(self):
        self.przebieg('brak-qmp', 2, 'NIEKOMPLETNE')

    def test_odmowa_rozruchu(self):
        self.przebieg('odmowa-rozruchu', 5, 'NIEKOMPLETNE')

    def test_brak_okna(self):
        self.przebieg('brak-okna', 2, 'NIEKOMPLETNE')

    def test_timeout_launchera(self):
        p = self.przygotuj('timeout-launchera')
        self.assertEqual(p.main(['uruchom']), 124)
        self.assertEqual(N.czytaj(p.obc / 'kod-procedury.json')['kod'], 124)
        self.assertTrue((p.ns / 'ZUZYTA.json').exists())
        self.assertEqual(p.main(['akceptuj']), 3)
        self.assertEqual(p.main(['uruchom']), 3)
        self.assertFalse(p.kat.exists())

    def test_blad_publikacji_inwentarza(self):
        p = self.przygotuj()
        self.assertEqual(p.main(['uruchom']), 0)
        zapisz = N.zapisz
        def awaria(plik, d):
            if plik.name == 'inwentarz-koncowy.json':
                raise OSError('Kontrolowana awaria zapisu końcowego inwentarza')
            zapisz(plik, d)
        with patch.object(N, 'zapisz', side_effect=awaria):
            self.assertEqual(p.main(['akceptuj']), 3)
        self.assertTrue((p.wyniki / 'decyzja-surowa.json').exists())
        self.assertFalse((p.wyniki / 'decyzja.json').exists())

    def test_timeout(self):
        self.przebieg('timeout', 2, 'NIEKOMPLETNE')

    def test_dma(self):
        self.przebieg('dma', 0, 'ODRZUCONE')

    def test_kod_decyzji(self):
        p = self.przebieg('kod-decyzji', 0, 'AKCEPTACJA-TESTOWA')
        self.assertFalse((p.wyniki / 'decyzja.json').exists())

    def test_istniejace_wyniki(self):
        self.blokada('wyniki', lambda p: p.wyniki.mkdir())

    def test_zuzyta(self):
        p = self.przygotuj()
        N.zapisz(p.ns / 'ZUZYTA.json', {'tryb': 'testowy'})
        self.assertEqual(p.main(['uruchom']), 3)
        self.assertFalse(p.kat.exists())

    def test_brak_zatwierdzenia(self):
        self.blokada('kontrakt', lambda p: (p.pr / 'ZATWIERDZENIE-KONTRAKTU.json').unlink())

    def test_falszywie_dodatnia(self):
        p = self.przygotuj('falszywie-dodatnia')
        self.assertEqual(p.main(['uruchom']), 7)
        self.assertEqual(p.main(['akceptuj']), 3)
        self.assertFalse((p.wyniki / 'decyzja.json').exists())

    def test_obca_zgoda(self):
        self.blokada('obca-zgoda', lambda p: edytuj(p.pr / 'ZGODA-WLASCICIELA.json', lambda d: d.update(sesja='kvm-gpu-2')))

    def test_proba_host_natywny(self):
        p = self.przygotuj()
        p.h.tryb = 'natywny'
        with self.assertRaises(N.Blokada):
            N.Procedura(p.h)

    def test_syntetyczny_naglowek(self):
        p = self.przygotuj()
        self.assertEqual(p.main(['uruchom']), 0)
        edytuj(p.kat / 'dowody.json', lambda d: d.update(tryb='syntetyczny', wykonanie=None))
        # Kontrolowana podmiana wraz z inwentarzem: sama bramka pochodzenia musi pozostać skuteczna.
        (p.obc / 'inwentarz-dossier.json').write_text(json.dumps(N.inwentarz(p.kat)))
        seal = p.obc / 'inwentarz-obciazenia.json'
        seal.write_text(json.dumps(N.inwentarz(p.obc, bez=seal)))
        self.assertEqual(p.main(['akceptuj']), 1)
        w = N.czytaj(p.wyniki / 'decyzja.json')
        self.assertIn('Pochodzenie dossier', ' '.join(w['odrzucenia']))
        self.assertFalse(w['natywna'])

    def test_promocja(self):
        p = self.przygotuj()
        self.assertEqual(p.main(['uruchom']), 0)
        edytuj(p.kat / 'dowody.json', lambda d: d.update(tryb='natywny'))
        self.assertEqual(p.main(['akceptuj']), 1)
        self.assertFalse(N.czytaj(p.wyniki / 'decyzja.json')['natywna'])

    def test_rzeczywisty_punkt_wejscia(self):
        # Przestrzeń kvm-gpu-f1 jest zużyta (sesja 2026-12-21). Każdy tryb musi blokować bez żadnej zmiany przestrzeni.
        def stan():
            if not N.Host.ns.exists():
                return None
            return {str(p.relative_to(N.Host.ns)): (p.is_file() and N.sha(p), p.stat().st_mode, p.stat().st_mtime_ns)
                    for p in sorted(N.Host.ns.rglob('*'))}
        przed = stan()
        for tryb in ('sprawdz', 'uruchom', 'akceptuj'):
            rc = subprocess.call([*N.PY, str(N.TU / N.WEJSCIA[0]), tryb])
            self.assertEqual(rc, 3)
        self.assertEqual(stan(), przed)
        if przed is not None:
            self.assertIn('ZUZYTA.json', przed)


def dziecko(args):
    tryb, ns, mut, *reszta = args
    ns = pathlib.Path(ns)
    host = HostTestowy(ns.parent, mut)
    host.ns = ns
    p = N.Procedura(host)
    if tryb == 'qmp':
        return serwer(ns, mut)
    if tryb == 'launcher':
        return launcher(ns, mut, reszta[0])
    if tryb == 'runner':
        return p.main(['_runner', reszta[0]])
    if tryb == 'decyduj':
        return p.main(['_decyduj'])
    raise ValueError('Obcy proces testowy')


if __name__ == '__main__':
    if len(sys.argv) > 1 and sys.argv[1] in ('launcher', 'runner', 'qmp', 'decyduj'):
        sys.exit(dziecko(sys.argv[1:]))
    unittest.main()
