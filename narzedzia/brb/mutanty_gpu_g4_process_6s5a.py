#!/usr/bin/env python3
"""6-S.5a-GPU-G4-PROCESS-R: mutacje weryfikacji tożsamości procesu QEMU w procedurze natywnej G4.

Mutant jest kopią procedury ładowaną wyłącznie przez uprząż offline (zmienna G4_NATIVE_MUTANT). Wyrocznie:
testy/test_6s5a_gpu_g4_process_r.py (całość) i wybrane testy testy/test_6s5a_gpu_g4_native_prep.py. Bez QEMU.
Kampania historyczna mutanty_gpu_g4_native_6s5a.py nie jest zmieniana.
Użycie: mutanty_gpu_g4_process_6s5a.py NOWY_KATALOG
"""
import hashlib
import json
import os
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
ZRODLO = ROOT / 'narzedzia/brb/procedura_gpu_g4_native_6s5a.py'
TEST_P = ROOT / 'testy/test_6s5a_gpu_g4_process_r.py'
TEST_N = ROOT / 'testy/test_6s5a_gpu_g4_native_prep.py'
TESTY_N = ('test_pozytywny', 'test_proces_obcy', 'test_diagnoza_procesu_podmieniona', 'test_brak_diagnozy_procesu')
MUTANTY = (
    ('P1-exe-ignorowany', "    w = {'exe': ocena(od['exe'], exe),", "    w = {'exe': 'ZGODNY',"),
    ('P2-cmdline-ignorowany', "'cmdline': ocena(od['cmdline'], list(argv)),", "'cmdline': 'ZGODNY',"),
    ('P3-cgroup-ignorowany', "'cgroup': 'BRAK-DOWODU' if cgroup is None else ocena(od['cgroup'], cgroup),",
     "'cgroup': 'ZGODNY',"),
    ('P4-rodzic-ignorowany', "         'rodzic': ocena(od['rodzic'], rodzic)}", "         'rodzic': 'ZGODNY'}"),
    ('P5-start-ignorowany', "        w['start'] = 'ZGODNY' if przed['wartosc']['start'] >= nie_wczesniej_niz else 'NIEZGODNY'",
     "        w['start'] = 'ZGODNY'"),
    ('P6-zakonczenie-niewykrywane', "        proces = 'ZAKONCZONY'\n", "        proces = 'ZYWY'\n"),
    ('P7-blad-odczytu-jako-zgodny', "        if o['stan'] == 'BLAD-ODCZYTU':\n            return 'BLAD-ODCZYTU'",
     "        if o['stan'] == 'BLAD-ODCZYTU':\n            return 'ZGODNY'"),
    ('P8-pusty-dowod-akceptowany', "        if o['wartosc'] in (None, [], ''):", "        if False:"),
    ('P9-host-bez-kompletu', "        wymagaj(diag['wynik'] == 'ZGODNY' and diag['proces'] == 'ZYWY' and not diag['niespelnione'] and",
     "        wymagaj(True or diag['wynik'] == 'ZGODNY' and diag['proces'] == 'ZYWY' and not diag['niespelnione'] and"),
    ('P10-host-obca-diagnoza', "        wymagaj(diag['pid'] == proc.pid and diag['oczekiwane']['exe'] == QEMU",
     "        wymagaj(True or diag['pid'] == proc.pid and diag['oczekiwane']['exe'] == QEMU"),
    ('P11-akceptacja-bez-diagnozy', "        k.w(diag.get('format') == FORMAT_DIAGNOZY and diag['wynik'] == 'ZGODNY'",
     "        k.w(True or diag.get('format') == FORMAT_DIAGNOZY and diag['wynik'] == 'ZGODNY'"),
    ('P12-wynik-bez-pierwszenstwa', "        d['wynik'] = next((s for s in ('NIEZGODNY', 'BLAD-ODCZYTU', 'BRAK-DOWODU') if s in w.values()), 'ZGODNY')",
     "        d['wynik'] = 'ZGODNY' if 'NIEZGODNY' not in w.values() else 'NIEZGODNY'"),
)


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def uruchom(test, env, log, wybrane=()):
    r = subprocess.run([sys.executable, '-B', str(test), *wybrane], env=env, capture_output=True, text=True, timeout=600)
    log.write_text(r.stdout + r.stderr)
    return r.returncode


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    kat = pathlib.Path(sys.argv[1]).absolute()
    kat.mkdir(parents=True, exist_ok=False)
    tekst = ZRODLO.read_text()
    zr = {str(p.relative_to(ROOT)): sha(p) for p in (ZRODLO, TEST_P, TEST_N, pathlib.Path(__file__).resolve())}
    wyn = {'format': 'bursztyn-mutanty-gpu-g4-process-r', 'zrodla': zr, 'baza': {}, 'mutanty': []}

    def wyrocznie(nazwa, nr, mutant=None):
        # Krótka ścieżka danych: gniazdo AF_UNIX fikstury ma limit 108 B.
        env = dict(os.environ, G4_NATIVE_TESTY=str(kat / f't{nr:02d}'))
        env.pop('G4_NATIVE_MUTANT', None)
        if mutant:
            env['G4_NATIVE_MUTANT'] = str(mutant)
        return {'P': uruchom(TEST_P, env, kat / f'{nazwa}-P.log'),
                'N': uruchom(TEST_N, env, kat / f'{nazwa}-N.log', [f'TestProcedura.{t}' for t in TESTY_N])}
    wyn['baza'] = wyrocznie('baza', 0)
    if any(wyn['baza'].values()):
        wyn['werdykt'] = 'NIEWAZNY: przebieg bazowy nie przechodzi'
        (kat / 'wynik.json').write_text(json.dumps(wyn, ensure_ascii=False, indent=1))
        print(wyn['werdykt'])
        return 2
    for nr, (n, a, b) in enumerate(MUTANTY, 1):
        rek = {'id': n}
        if tekst.count(a) != 1:
            rek['wynik'] = 'NIEWAZNY'
        else:
            m = kat / f'{n}.py'
            m.write_text(tekst.replace(a, b, 1))
            rek['kody'] = wyrocznie(n, nr, m)
            rek['wynik'] = 'WYKRYTY' if any(rek['kody'].values()) else 'PRZEZYL'
        wyn['mutanty'].append(rek)
        print(n, rek['wynik'], flush=True)
    if sha(ZRODLO) != zr[str(ZRODLO.relative_to(ROOT))]:
        raise SystemExit('Zmiana źródła w trakcie kampanii')
    wyn['podsumowanie'] = {k: sum(1 for m in wyn['mutanty'] if m['wynik'] == k) for k in ('WYKRYTY', 'PRZEZYL', 'NIEWAZNY')}
    (kat / 'wynik.json').write_text(json.dumps(wyn, ensure_ascii=False, indent=1))
    print(json.dumps(wyn['podsumowanie']))
    return 0


if __name__ == '__main__':
    sys.exit(main())
