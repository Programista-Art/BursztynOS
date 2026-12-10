#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V5: testy utwardzonego przygotowania (narzedzia/brb/przygotowanie_kvm3v5.py).
P*  przeglad PT: kazda porazka podprocesu / brak / znieksztalcenie wyniku / plan nieudany / przekroczona pula = PORAZKA.
C*  kontrakt: swiezy katalog, fail-closed na kazdym kroku, proba na sucho dokladnie 10, brak zatwierdzone/ po porazce,
    proba na sucho na zweryfikowanym kontrakcie; weryfikuj: zmiana dowolnego zatwierdzonego pliku = PORAZKA.
Uzycie: test_przygotowanie_kvm3v5.py KATALOG_ROBOCZY [KATALOG_MODULOW]   (QEMU nie jest uruchamiane; podprocesy podmienione)
"""
import contextlib
import io
import json
import os
import pathlib
import subprocess
import sys
import types

KORZEN = pathlib.Path(__file__).resolve().parents[1]
MODULY = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else KORZEN / 'narzedzia/brb')
sys.path.insert(0, str(MODULY))
import przygotowanie_kvm3v5 as P  # noqa: E402
import migawka_6s5a as M  # noqa: E402
import manifest_narzedzi_kvm3p as MN  # noqa: E402
import uklad_jadra_kvm3 as UK  # noqa: E402

ROB = pathlib.Path(sys.argv[1])
ROB.mkdir(parents=True, exist_ok=False)
ok = fail = 0


def _wyjatek(typ, e, tb):
    import traceback
    m = traceback.extract_tb(tb)[-1] if tb else None
    print(f'FAIL wyjatek {typ.__name__}: {e} @ {m.lineno if m else "?"}')
    print(f'[6S5A-KVM3V5-PRZYG] ok={ok} fail={fail + 1}')
    sys.stdout.flush()
    os._exit(1)


sys.excepthook = _wyjatek


def sprawdz(w, opis):
    global ok, fail
    if w:
        ok += 1
    else:
        fail += 1
        print(f'FAIL {opis}')


def porazka(fn):
    try:
        fn()
    except P.Porazka as e:
        return str(e)
    return None


def wynik(rc=0, out='', err=''):
    return types.SimpleNamespace(returncode=rc, stdout=out, stderr=err)


# ================================================================ P: przeglad PT
SYMB = {'__kernel_start': 0x100000, '__boot_end': 0x101000, '__text_start': 0x200000, '__text_end': 0x600000,
        '__rodata_start': 0x600000, '__rodata_end': 0x800000, '__data_start': 0x800000, '__kernel_dynamic_end': 0xD00000,
        '__kernel_end': 0xDFB000}
NM = '\n'.join(f'{v:016x} T {k}' for k, v in SYMB.items()) + '\n0000000000000000 U zewn\n'
LICZBA_BAZ = len(P.bazy_dla(SYMB['__kernel_end'] - SYMB['__kernel_start']))


def atrapa_pt(nm_rc=0, nm_out=NM, plan=None):
    wywolania = []

    def u(cmd, **kw):
        wywolania.append(cmd)
        if cmd[0].endswith('nm'):
            return wynik(nm_rc, nm_out)
        b = int(cmd[2], 16)
        if plan:
            r = plan(b, len(wywolania))
            if r is not None:
                return r
        return wynik(0, json.dumps({'uklad': 'OK', 'potrzebne_pt': 7, 'zbuduj_dolne_4gib': True, 'regiony_pt': [b]}))
    return u, wywolania


def z_atrapa(u, fn):
    stare = P.uruchom
    P.uruchom = u
    try:
        return fn()
    finally:
        P.uruchom = stare


u, w = atrapa_pt()
r = z_atrapa(u, lambda: P.przeglad_pt('plan', 8, [('v5', 'e.elf')]))
sprawdz(r['v5']['liczba_baz'] == LICZBA_BAZ and r['v5']['histogram'] == {'7': LICZBA_BAZ} and r['v5']['maks_pt'] == 7 and
        len(w) == LICZBA_BAZ + 1, 'P1 wszystkie bazy OK -> wynik z histogramem i kompletem baz')
sprawdz(LICZBA_BAZ > 10000 and r['v5']['kernel_end'] == '0xdfb000', 'P1b zbior baz V4-NAT (>10 000) i __kernel_end w wyniku')
ost = None
for opis, fn in (
        ('kod planu != 0', lambda b, n: wynik(1, '{}')),
        ('kod planu != 0 przy poprawnym JSON', lambda b, n: wynik(1, json.dumps({'uklad': 'OK', 'potrzebne_pt': 7, 'zbuduj_dolne_4gib': True}))),
        ('pusty wynik', lambda b, n: wynik(0, '')),
        ('znieksztalcony JSON', lambda b, n: wynik(0, '{"uklad": "OK", ')),
        ('JSON nie-obiekt', lambda b, n: wynik(0, '[1, 2]')),
        ('uklad != OK', lambda b, n: wynik(0, json.dumps({'uklad': 'ZA_DUZY', 'potrzebne_pt': 7, 'zbuduj_dolne_4gib': True}))),
        ('zbuduj false', lambda b, n: wynik(0, json.dumps({'uklad': 'OK', 'potrzebne_pt': 7, 'zbuduj_dolne_4gib': False}))),
        ('zbuduj brak', lambda b, n: wynik(0, json.dumps({'uklad': 'OK', 'potrzebne_pt': 7}))),
        ('zbuduj "true" (napis)', lambda b, n: wynik(0, json.dumps({'uklad': 'OK', 'potrzebne_pt': 7, 'zbuduj_dolne_4gib': 'true'}))),
        ('potrzebne_pt > pula', lambda b, n: wynik(0, json.dumps({'uklad': 'OK', 'potrzebne_pt': 9, 'zbuduj_dolne_4gib': True}))),
        ('potrzebne_pt brak', lambda b, n: wynik(0, json.dumps({'uklad': 'OK', 'zbuduj_dolne_4gib': True}))),
        ('potrzebne_pt napis', lambda b, n: wynik(0, json.dumps({'uklad': 'OK', 'potrzebne_pt': '7', 'zbuduj_dolne_4gib': True}))),
        ('potrzebne_pt bool', lambda b, n: wynik(0, json.dumps({'uklad': 'OK', 'potrzebne_pt': True, 'zbuduj_dolne_4gib': True}))),
        ('potrzebne_pt 0', lambda b, n: wynik(0, json.dumps({'uklad': 'OK', 'potrzebne_pt': 0, 'zbuduj_dolne_4gib': True})))):
    for gdzie, warunek in (('pierwsza baza', lambda b, n: n == 2), ('ostatnia baza', lambda b, n: n == LICZBA_BAZ + 1)):
        u, w = atrapa_pt(plan=lambda b, n, fn=fn, warunek=warunek: fn(b, n) if warunek(b, n) else None)
        e = z_atrapa(u, lambda: porazka(lambda: P.przeglad_pt('plan', 8, [('v5', 'e.elf')])))
        sprawdz(e is not None, f'P2 {opis} ({gdzie}) -> PORAZKA ({e})')
u, w = atrapa_pt(plan=lambda b, n: wynik(0, json.dumps({'uklad': 'OK', 'potrzebne_pt': 8, 'zbuduj_dolne_4gib': True})))
sprawdz(z_atrapa(u, lambda: P.przeglad_pt('plan', 8, [('v5', 'e.elf')]))['v5']['maks_pt'] == 8, 'P3 potrzebne_pt == pula -> dopuszczalne')
u, _ = atrapa_pt(nm_rc=1)
sprawdz(z_atrapa(u, lambda: porazka(lambda: P.przeglad_pt('plan', 8, [('v5', 'e.elf')]))) is not None, 'P4 nm kod != 0 -> PORAZKA')
u, _ = atrapa_pt(nm_out=NM.replace('__kernel_end', '__inny'))
sprawdz(z_atrapa(u, lambda: porazka(lambda: P.przeglad_pt('plan', 8, [('v5', 'e.elf')]))) is not None, 'P5 brak symbolu -> PORAZKA')
u, _ = atrapa_pt(nm_out=NM.replace(f'{SYMB["__kernel_end"]:016x}', f'{0x100000:016x}'))
sprawdz(z_atrapa(u, lambda: porazka(lambda: P.przeglad_pt('plan', 8, [('v5', 'e.elf')]))) is not None, 'P5b __kernel_end <= start -> PORAZKA')
sprawdz(porazka(lambda: P.przeglad_pt('plan', 8, [])) is not None and porazka(lambda: P.przeglad_pt('plan', 0, [('a', 'b')])) is not None,
        'P6 brak ELF / pula 0 -> PORAZKA')
u, _ = atrapa_pt(plan=lambda b, n: wynik(1, '') if n > 3 else None)
r2 = z_atrapa(u, lambda: porazka(lambda: P.przeglad_pt('plan', 8, [('a', 'a.elf'), ('b', 'b.elf')])))
sprawdz(r2 is not None, 'P7 porazka w trakcie pierwszego ELF -> brak sukcesu calosci')
# main: kod 1 i brak pliku wyniku przy porazce; kod 0 i plik przy sukcesie
for nazwa, plan_, rc in (('porazka', lambda b, n: wynik(3, ''), 1), ('sukces', None, 0)):
    wy = ROB / f'pt-{nazwa}.json'
    u, _ = atrapa_pt(plan=plan_)
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        k = z_atrapa(u, lambda: P.main(['przeglad-pt', '--plan', 'p', '--pula', '8', '--wyjscie', str(wy), 'v5=e.elf']))
    j = json.loads(out.getvalue())
    sprawdz(k == rc and j['sukces'] == (rc == 0) and wy.exists() == (rc == 0), f'P8 main {nazwa}: kod {k}, plik {wy.exists()}')
out = io.StringIO()
with contextlib.redirect_stdout(out):
    k = z_atrapa(atrapa_pt()[0], lambda: P.main(['przeglad-pt', '--plan', 'p', '--pula', '8', '--wyjscie', str(ROB / 'pt-sukces.json'), 'v5=e.elf']))
sprawdz(k == 1 and not json.loads(out.getvalue())['sukces'], 'P9 istniejacy plik wyniku -> kod 1 (bez nadpisania)')
with contextlib.redirect_stdout(io.StringIO()):
    k = P.main(['przeglad-pt', '--plan', 'p', '--pula', '8', '--wyjscie', str(ROB / 'pt-x.json'), 'bez-etykiety'])
sprawdz(k == 1, 'P10 ELF bez ETYKIETA= -> kod 1')

# ================================================================ C: kontrakt
ART = ROB / 'art'
ART.mkdir()
for n in ('elf', 'stripped', 'iso', 'efi', 'instr'):
    (ART / n).write_bytes(n.encode() * 100)
UKL = {'wersja_ukladu': 'kvm3-1', 'diagnostyczny': True, 'elf_sha256': P.sha256_pliku(ART / 'elf'), 'braki': [],
       'diag': {'format': 4}}
(ART / 'uklad.json').write_text(json.dumps(UKL))
C1 = '63c3f30549e1c7fc147a288201c1f537ae2bdfaa'
C2 = '2de2fa0a60979fde6ba0bfe7a5b2cb46a0c569ea'
PK = 'K0,K1,K6'
PS = 'PELNY,PELNY,TYLKO_STAN'


def argumenty(wyj, **nad):
    a = {'--wyjscie': str(wyj), '--elf': str(ART / 'elf'), '--stripped': str(ART / 'stripped'), '--iso': str(ART / 'iso'),
         '--efi': str(ART / 'efi'), '--uklad': str(ART / 'uklad.json'), '--instrumentacja': str(ART / 'instr'),
         '--commit': C1, '--narzedzia-commit': C2, '--sesja': 'kvm-3-v5', '--sesja-proba': 'proba-v5',
         '--punkty': PK, '--sledzenie': PS}
    a.update(nad)
    return ['kontrakt'] + [x for kv in a.items() for x in kv]


def poprawny_kontrakt(s):
    return {'format': M.FORMAT_KONTRAKTU, 'wersja': 1, 'commit': C1, 'rodzaj_artefaktu': 'diagnostyczny',
            'elf_sha256': P.sha256_pliku(ART / 'elf'), 'stripped_sha256': P.sha256_pliku(ART / 'stripped'),
            'iso_sha256': P.sha256_pliku(ART / 'iso'), 'efi_sha256': P.sha256_pliku(ART / 'efi'),
            'uklad_sha256': UK.kanoniczny(UKL), 'adapter_sha256': P.sha256_pliku(MODULY / 'sesja_kvm3_6s5a.py'),
            'instrumentacja_sha256': P.sha256_pliku(ART / 'instr'), 'sesja': s, 'punkty': PK.split(','),
            'wersja_kontraktu': 2, 'narzedzia_commit': C2, 'narzedzia': MN.zbuduj(), 'sledzenie': PS.split(',')}


def atrapa_kontraktu(manifest_rc=0, kontrakt_rc=None, zepsuj=None, proba=None, manifest_zmien=None):
    zapis = []

    def u(cmd, **kw):
        zapis.append(cmd)
        skrypt = pathlib.Path(cmd[2]).name
        if skrypt == 'manifest_narzedzi_kvm3p.py':
            m = MN.zbuduj()
            if manifest_zmien:
                manifest_zmien(m)
            pathlib.Path(cmd[cmd.index('--wyjscie') + 1]).write_text(json.dumps(m))
            return wynik(manifest_rc)
        if skrypt == 'kontrakt_kvm3_6s5a.py':
            s = cmd[cmd.index('--sesja') + 1]
            k = poprawny_kontrakt(s)
            k['narzedzia'] = json.loads((pathlib.Path(cmd[cmd.index('--wyjscie') + 1]).parent / 'manifest-narzedzi.json').read_text())
            if zepsuj:
                zepsuj(s, k)
            pathlib.Path(cmd[cmd.index('--wyjscie') + 1]).write_text(json.dumps(k, indent=1, sort_keys=True) + '\n')
            return wynik((kontrakt_rc or {}).get(s, 0))
        if skrypt == 'sesja_kvm3_6s5a.py':
            if proba:
                return proba(cmd)
            return wynik(10, json.dumps({'kod_wyjscia': 10, 'na_sucho': True}))
        return wynik(99)
    return u, zapis


def przebieg(nazwa, u, **nad):
    wyj = ROB / f'k-{nazwa}'
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        k = z_atrapa(u, lambda: P.main(argumenty(wyj, **nad)))
    try:
        j = json.loads(out.getvalue())
    except ValueError:
        j = None
    return k, wyj, j


def porazka_kontraktu(nazwa, u, opis, **nad):
    k, wyj, j = przebieg(nazwa, u, **nad)
    sprawdz(k == 1 and j and j['sukces'] is False and not (wyj / 'zatwierdzone').exists() and
            not (wyj / 'procedura.json').exists(), f'{opis}: kod 1, brak zatwierdzone/ i procedura.json ({j and j.get("blad")})')
    return wyj


u, zapis = atrapa_kontraktu()
k, wyj, j = przebieg('ok', u)
proc = json.loads((wyj / 'procedura.json').read_text()) if (wyj / 'procedura.json').exists() else {}
sprawdz(k == 0 and j['sukces'] and (wyj / 'zatwierdzone').is_dir() and not (wyj / 'robocze').exists() and
        proc.get('kroki') == ['manifest', 'kontrakty', 'proba-na-sucho'], 'C1 sukces: zatwierdzone/, procedura.json, wszystkie kroki')
proba_cmd = [c for c in zapis if pathlib.Path(c[2]).name == 'sesja_kvm3_6s5a.py']
sprawdz(len(proba_cmd) == 1 and proba_cmd[0][proba_cmd[0].index('--kontrakt') + 1] == str(wyj / 'robocze' / 'kontrakt-proba-v5.json'),
        'C1b proba na sucho uruchomiona na kontrakcie zweryfikowanym w tym przebiegu')
sprawdz(proc.get('pliki', {}).get('kontrakt_sesji', {}).get('sha256') == P.sha256_pliku(wyj / 'zatwierdzone/kontrakt-kvm-3-v5.json')
        and proc['commit_zrodla'] == C1 and proc['narzedzia_commit'] == C2, 'C1c procedura: skroty zatwierdzonych plikow, tozsamosci rozdzielone')
sprawdz(json.loads((wyj / 'zatwierdzone/kontrakt-kvm-3-v5.json').read_text())['sesja'] == 'kvm-3-v5', 'C1d kontrakt sesji natywnej')
with contextlib.redirect_stdout(io.StringIO()):
    sprawdz(P.main(['weryfikuj', '--procedura', str(wyj / 'procedura.json')]) == 0, 'C2 weryfikuj: zgodne -> kod 0')
# istniejacy katalog
pre = ROB / 'k-istnieje'
pre.mkdir()
(pre / 'stary.json').write_text('{"stary": 1}')
k, _, j = przebieg('istnieje', atrapa_kontraktu()[0])
sprawdz(k == 1 and (pre / 'stary.json').read_text() == '{"stary": 1}' and sorted(os.listdir(pre)) == ['stary.json'],
        'C3 katalog istnieje -> kod 1, poprzednie pliki nietkniete')
porazka_kontraktu('manifest-rc', atrapa_kontraktu(manifest_rc=1)[0], 'C4 manifest kod 1')
porazka_kontraktu('manifest-niezgodny', atrapa_kontraktu(manifest_zmien=lambda m: m['pliki'].update({'audyt_tablic.py': '0' * 64}))[0],
                  'C4b manifest niezgodny z dyskiem')
porazka_kontraktu('kontrakt-rc', atrapa_kontraktu(kontrakt_rc={'proba-v5': 1})[0], 'C5 kontrakt proby kod 1')
porazka_kontraktu('kontrakt-rc2', atrapa_kontraktu(kontrakt_rc={'kvm-3-v5': 2})[0], 'C5b kontrakt sesji kod 2')
for pole, wart in (('elf_sha256', 'a' * 64), ('iso_sha256', 'b' * 64), ('stripped_sha256', 'c' * 64), ('efi_sha256', 'd' * 64),
                   ('instrumentacja_sha256', 'e' * 64), ('uklad_sha256', 'f' * 64), ('adapter_sha256', '1' * 64),
                   ('commit', '0' * 40), ('narzedzia_commit', '1' * 40), ('sledzenie', ['PELNY', 'PELNY', 'PELNY']),
                   ('punkty', ['K0', 'K1', 'K7']), ('sesja', 'kvm-3-v4')):
    porazka_kontraktu(f'pole-{pole}', atrapa_kontraktu(zepsuj=lambda s, kk, p=pole, v=wart: kk.update({p: v}) if s == 'kvm-3-v5' else None)[0],
                      f'C6 kontrakt sesji: {pole} niezgodne')
porazka_kontraktu('pole-narzedzia', atrapa_kontraktu(zepsuj=lambda s, kk: kk['narzedzia']['pliki'].popitem() if s == 'proba-v5' else None)[0],
                  'C6b kontrakt proby: manifest narzedzi inny niz zweryfikowany')
porazka_kontraktu('format', atrapa_kontraktu(zepsuj=lambda s, kk: kk.update({'format': 'x'}))[0], 'C6c kontrakt: format odrzucony')
porazka_kontraktu('wersja1', atrapa_kontraktu(zepsuj=lambda s, kk: kk.pop('wersja_kontraktu'))[0], 'C6d kontrakt v1 zamiast v2')
for rc, out, opis in ((0, json.dumps({'kod_wyjscia': 0}), 'kod 0'), (1, '', 'kod 1'), (2, json.dumps({'kod_wyjscia': 2}), 'kod 2'),
                      (4, json.dumps({'kod_wyjscia': 4}), 'kod 4 (odmowa)'), (10, 'nie json', 'kod 10, znieksztalcony JSON'),
                      (10, json.dumps({'kod_wyjscia': 0}), 'kod 10, JSON kod 0'), (10, '[10]', 'kod 10, JSON nie-obiekt'),
                      (-15, '', 'sygnal'), (0, json.dumps({'kod_wyjscia': 10}), 'kod 0, JSON kod 10'),
                      (2, json.dumps({'kod_wyjscia': 10}), 'kod 2, JSON kod 10')):
    porazka_kontraktu(f'proba-{rc}-{len(out)}', atrapa_kontraktu(proba=lambda c, rc=rc, out=out: wynik(rc, out))[0], f'C7 proba na sucho: {opis}')


def proba_zmienia(cmd):
    p = pathlib.Path(cmd[cmd.index('--kontrakt') + 1])
    p.write_text(p.read_text() + ' ')
    return wynik(10, json.dumps({'kod_wyjscia': 10}))


porazka_kontraktu('proba-zmienia', atrapa_kontraktu(proba=proba_zmienia)[0], 'C8 kontrakt proby zmieniony w trakcie proby')
for nazwa, nad, opis in (('commit', {'--commit': 'abc'}, 'commit nie 40 hex'), ('ncommit', {'--narzedzia-commit': 'Z' * 40}, 'narzedzia-commit'),
                         ('te-same', {'--sesja-proba': 'kvm-3-v5'}, 'ta sama sesja i proba')):
    k, wyj2, j = przebieg(f'arg-{nazwa}', atrapa_kontraktu()[0], **nad)
    sprawdz(k == 1 and not wyj2.exists(), f'C9 {opis} -> kod 1 przed utworzeniem katalogu')
wb = ROB / 'k-proba-1-0'
sprawdz((wb / 'BLAD.json').is_file() and json.loads((wb / 'BLAD.json').read_text())['kroki_udane'] == ['manifest', 'kontrakty'],
        'C10 BLAD.json z krokiem porazki (dowod zachowany)')
# weryfikuj: zmiany po zatwierdzeniu
import shutil  # noqa: E402
for nazwa, akcja in (('kontrakt', lambda d: (d / 'zatwierdzone/kontrakt-kvm-3-v5.json').write_text('{}')),
                     ('manifest', lambda d: (d / 'zatwierdzone/manifest-narzedzi.json').write_text('{}')),
                     ('brak-pliku', lambda d: (d / 'zatwierdzone/kontrakt-proba-v5.json').unlink()),
                     ('kroki', lambda d: (d / 'procedura.json').write_text(
                         json.dumps(dict(json.loads((d / 'procedura.json').read_text()), kroki=['manifest'])))),
                     ('pliki', lambda d: (d / 'procedura.json').write_text(json.dumps(dict(
                         json.loads((d / 'procedura.json').read_text()),
                         pliki={k: v for k, v in json.loads((d / 'procedura.json').read_text())['pliki'].items() if k != 'iso'})))),
                     ('wersja', lambda d: (d / 'procedura.json').write_text(
                         json.dumps(dict(json.loads((d / 'procedura.json').read_text()), wersja='x'))))):
    d = ROB / f'w-{nazwa}'
    shutil.copytree(wyj, d)
    pr = json.loads((d / 'procedura.json').read_text())
    for kk in ('kontrakt_sesji', 'kontrakt_proby', 'manifest'):
        pr['pliki'][kk]['sciezka'] = pr['pliki'][kk]['sciezka'].replace(str(wyj), str(d))
    (d / 'procedura.json').write_text(json.dumps(pr))
    with contextlib.redirect_stdout(io.StringIO()):
        przed = P.main(['weryfikuj', '--procedura', str(d / 'procedura.json')])
    akcja(d)
    with contextlib.redirect_stdout(io.StringIO()):
        po = P.main(['weryfikuj', '--procedura', str(d / 'procedura.json')])
    sprawdz(przed == 0 and po == 1, f'C11 weryfikuj: zmiana ({nazwa}) po zatwierdzeniu -> kod 1')
stary = (ART / 'elf').read_bytes()
(ART / 'elf').write_bytes(stary + b'x')
with contextlib.redirect_stdout(io.StringIO()):
    sprawdz(P.main(['weryfikuj', '--procedura', str(wyj / 'procedura.json')]) == 1, 'C12 weryfikuj: zmieniony ELF -> kod 1')
(ART / 'elf').write_bytes(stary)
with contextlib.redirect_stdout(io.StringIO()):
    sprawdz(P.main(['weryfikuj', '--procedura', str(ROB / 'brak.json')]) == 1, 'C13 weryfikuj: brak procedury -> kod 1')
sprawdz(P.KOD_NA_SUCHO == 10 and 'przygotowanie_kvm3v5.py' in MN.WEJSCIA, 'C14 KOD_NA_SUCHO == 10; modul przygotowania w manifescie narzedzi')
_kw = {}
_stare_run = P.subprocess.run
P.subprocess.run = lambda cmd, **kw: _kw.update(kw) or wynik(0)
try:
    P.uruchom(['x'])
finally:
    P.subprocess.run = _stare_run
sprawdz(_kw.get('timeout') == P.LIMIT_PODPROCESU_S == 600 and _kw.get('capture_output') is True,
        'C15 kazdy podproces z limitem czasu 600 s i przechwyconym wyjsciem')
_stare_spr = MN.sprawdz
MN.sprawdz = lambda m, *a, **k: ['audyt_tablic.py: skrot != manifest']
try:
    with contextlib.redirect_stdout(io.StringIO()):
        _k16 = P.main(['weryfikuj', '--procedura', str(wyj / 'procedura.json')])
finally:
    MN.sprawdz = _stare_spr
sprawdz(_k16 == 1, 'C16 weryfikuj: narzedzia na dysku zmienione po zatwierdzeniu -> kod 1')

print(f'[6S5A-KVM3V5-PRZYG] ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
