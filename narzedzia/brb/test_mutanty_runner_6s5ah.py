#!/usr/bin/env python3
"""Faza 6-S.5a-H: lekkie testy trwalosci i wznawiania runnera mutacji (mutanty_audytora_6s5a.py) na SYNTETYCZNYM
module i fiksturach (bez audytora, bez kampanii A1-A31). Obciazenia: print / sleep / bytearray(2 GiB) pod RLIMIT_AS
128 MiB (MemoryError przy rezerwacji - bez faktycznej alokacji pamieci).
  R1 pelny przebieg: WYKRYTY / PRZEZYL / LIMIT_ZASOBOW (czas, pamiec) / BLAD_INFRASTRUKTURY (wyjatek, brak wzorca);
     dziennik URUCHOMIONY + koncowy dla kazdego; grupa procesow sprzatnieta; pelne wyjscie w pliku
  R2 wznowienie z tymi samymi wejsciami: wszystko ponownie uzyte, brak nowych uruchomien
  R3 przerwanie (SIGKILL runnera w trakcie mutanta): dziecko ginie (PDEATHSIG); wznowienie dopisuje PRZERWANY (nie
     WYKRYTY) i wykonuje mutanta od nowa
  R4 zmiana fikstur: wyniki nieaktualne pominiete jawnie, wszystko wykonane od nowa
  R5 inna tozsamosc kampanii w tym samym katalogu: odmowa
  R6 urwany ostatni zapis dziennika: wznowienie bez awarii
Uzycie: test_mutanty_runner_6s5ah.py KATALOG_WYJSCIA
"""
import json
import os
import pathlib
import shutil
import signal
import subprocess
import sys
import time

TU = pathlib.Path(__file__).resolve().parent
RUNNER = TU / 'mutanty_audytora_6s5a.py'
ok = fail = 0


def sprawdz(w, opis):
    global ok, fail
    if w:
        ok += 1
    else:
        fail += 1
        print(f'FAIL {opis}', flush=True)


FIKSTURA = '''import importlib.util, sys, time
spec = importlib.util.spec_from_file_location('m', sys.argv[1]); M = importlib.util.module_from_spec(spec)
spec.loader.exec_module(M)
print('start', M.TRYB, flush=True)
if M.TRYB == 'wykryty':
    print('FAIL asercja syntetyczna'); sys.exit(1)
if M.TRYB == 'wisi':
    time.sleep(60)
if M.TRYB == 'pamiec':
    b = bytearray(2 << 30)
if M.TRYB == 'wyjatek':
    raise RuntimeError('syntetyczny wyjatek')
print('koniec ok'); sys.exit(0)
'''
DEF = [['T1-wykryty', "TRYB = 'ok'", "TRYB = 'wykryty'"], ['T2-przezyl', "TRYB = 'ok'", "TRYB = 'ok' "],
       ['T3-wisi', "TRYB = 'ok'", "TRYB = 'wisi'"], ['T4-pamiec', "TRYB = 'ok'", "TRYB = 'pamiec'"],
       ['T5-wyjatek', "TRYB = 'ok'", "TRYB = 'wyjatek'"], ['T6-brak-wzorca', 'NIE_MA_TAKIEGO', 'x']]


def runner(kat, kampania, wej, *dod, tlo=False):
    cmd = [sys.executable, '-I', str(RUNNER), str(kat), '--kampania', kampania, '--modul', str(wej / 'modul.py'),
           '--fikstury', str(wej / 'fikstura.py'), '--definicje', str(wej / 'def.json'), '--pamiec-mib', '128', *dod]
    if tlo:
        return subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return subprocess.run(cmd, capture_output=True, text=True, timeout=120)


def dziennik(kat):
    return [json.loads(l) for l in open(kat / 'dziennik.jsonl') if l.strip().startswith('{') and l.strip().endswith('}')]


def main():
    wyj = pathlib.Path(sys.argv[1]).resolve()
    shutil.rmtree(wyj, ignore_errors=True)
    wej = wyj / 'wejscie'
    wej.mkdir(parents=True)
    (wej / 'modul.py').write_text("TRYB = 'ok'\n")
    (wej / 'fikstura.py').write_text(FIKSTURA)
    (wej / 'def.json').write_text(json.dumps(DEF))
    # R1
    kat = wyj / 'k1'
    t0 = time.monotonic()
    r = runner(kat, 'tst-k1', wej, '--limit-s', '2')
    dt = time.monotonic() - t0
    rap = json.load(open(kat / 'raport.json'))
    st = {n: w['stan'] for n, w in rap['wyniki'].items()}
    oczek = {'ORYGINAL': 'PRZEZYL', 'T1-wykryty': 'WYKRYTY', 'T2-przezyl': 'PRZEZYL', 'T3-wisi': 'LIMIT_ZASOBOW',
             'T4-pamiec': 'LIMIT_ZASOBOW', 'T5-wyjatek': 'BLAD_INFRASTRUKTURY', 'T6-brak-wzorca': 'BLAD_INFRASTRUKTURY'}
    sprawdz(st == oczek, f'R1 stany {st}')
    sprawdz(r.returncode == 1 and rap['wykryte'] == 1 and rap['przezyle'] == 1 and rap['niepoliczone'] == 4,
            f'R1 podsumowanie {r.returncode} {rap["stany"]}')
    d = dziennik(kat)
    sprawdz(sum(1 for x in d if x['stan'] == 'URUCHOMIONY') == 7 and len(d) == 14, f'R1 dziennik: {len(d)} rekordow')
    sprawdz(all(w.get('grupa_sprzatnieta', True) for w in rap['wyniki'].values()), 'R1 grupy procesow sprzatniete')
    sprawdz('MemoryError' in (kat / 'T4-pamiec' / 'wyjscie.log').read_text() and
            'syntetyczny wyjatek' in (kat / 'T5-wyjatek' / 'wyjscie.log').read_text() and
            'FAIL asercja syntetyczna' in (kat / 'T1-wykryty' / 'wyjscie.log').read_text(),
            'R1 pelne wyjscie podprocesow zachowane w plikach (takze wykrytych)')
    sprawdz(dt < 30, f'R1 czas {dt:.1f} s')
    # R2 wznowienie bez zmian
    r = runner(kat, 'tst-k1', wej, '--limit-s', '2')
    rap2 = json.load(open(kat / 'raport.json'))
    d2 = dziennik(kat)
    sprawdz(rap2['ponowne_uzycie'] == 7 and len(d2) == 14 and
            {n: w['stan'] for n, w in rap2['wyniki'].items()} == oczek, f'R2 ponowne uzycie {rap2["ponowne_uzycie"]}')
    # R3 przerwanie runnera w trakcie mutanta
    kat3 = wyj / 'k3'
    (wej / 'def3.json').write_text(json.dumps([DEF[0], DEF[2]]))
    p = subprocess.Popen([sys.executable, '-I', str(RUNNER), str(kat3), '--kampania', 'tst-k3', '--modul',
                          str(wej / 'modul.py'), '--fikstury', str(wej / 'fikstura.py'), '--definicje',
                          str(wej / 'def3.json'), '--pamiec-mib', '128', '--limit-s', '30'],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    dziecko = None
    for _ in range(200):
        if (kat3 / 'dziennik.jsonl').exists() and any(x['mutant'] == 'T3-wisi' and x['stan'] == 'URUCHOMIONY'
                                                       for x in dziennik(kat3)):
            log = kat3 / 'T3-wisi' / 'wyjscie.log'
            if log.exists() and 'start wisi' in log.read_text():
                break
        time.sleep(0.05)
    for pid in os.listdir('/proc'):
        if pid.isdigit():
            try:
                if str(kat3 / 'T3-wisi') in open(f'/proc/{pid}/cmdline').read():
                    dziecko = int(pid)
            except OSError:
                pass
    os.kill(p.pid, signal.SIGKILL)
    p.wait()
    time.sleep(0.5)
    zyje = dziecko is not None and os.path.exists(f'/proc/{dziecko}') and \
        'Z' not in (open(f'/proc/{dziecko}/stat').read().split()[2] if os.path.exists(f'/proc/{dziecko}') else 'Z')
    sprawdz(dziecko is not None and not zyje, f'R3 dziecko zabite wraz z runnerem (PDEATHSIG): pid={dziecko} zyje={zyje}')
    # Wznowienie z limitem 2 s (inna konfiguracja = inny klucz): PRZERWANY dopisywany niezaleznie od klucza, a T3
    # wykonywany od nowa (proba 2) i konczony limitem czasu po 2 s zamiast 30 s.
    d3 = dziennik(kat3)
    sprawdz([x['stan'] for x in d3 if x['mutant'] == 'T3-wisi'] == ['URUCHOMIONY'], f'R3 przed wznowieniem: {d3}')
    r = runner(kat3, 'tst-k3', wej, '--limit-s', '2', '--definicje', str(wej / 'def3.json'))
    d3 = dziennik(kat3)
    t3 = [x['stan'] for x in d3 if x['mutant'] == 'T3-wisi']
    sprawdz(t3[:2] == ['URUCHOMIONY', 'PRZERWANY'] and 'WYKRYTY' not in t3, f'R3 PRZERWANY, nie WYKRYTY: {t3}')
    rap3 = json.load(open(kat3 / 'raport.json'))
    sprawdz(rap3['wyniki']['T3-wisi']['stan'] == 'LIMIT_ZASOBOW' and rap3['wyniki']['T3-wisi']['proba'] == 2,
            f'R3 ponowne wykonanie od nowa: {rap3["wyniki"]["T3-wisi"].get("stan")}')
    # R4 zmiana fikstur -> nieaktualne
    with open(wej / 'fikstura.py', 'a') as f:
        f.write('# zmiana fikstur\n')
    r = runner(kat, 'tst-k1', wej, '--limit-s', '2')
    rap4 = json.load(open(kat / 'raport.json'))
    sprawdz(rap4['ponowne_uzycie'] == 0 and rap4['nieaktualne_pominiete'] >= 7 and
            {n: w['stan'] for n, w in rap4['wyniki'].items()} == oczek, f'R4 nieaktualne pominiete: {rap4["nieaktualne_pominiete"]}')
    # R5 inna tozsamosc
    r = runner(kat, 'inna-kampania', wej)
    sprawdz(r.returncode == 2 and 'ODMOWA' in r.stderr, f'R5 odmowa innej kampanii: {r.returncode}')
    # R6 urwany zapis
    with open(kat / 'dziennik.jsonl', 'a') as f:
        f.write('{"kampania": "tst-k1", "mutant": "T1-wy')
    r = runner(kat, 'tst-k1', wej, '--limit-s', '2')
    sprawdz(r.returncode in (0, 1) and json.load(open(kat / 'raport.json'))['ponowne_uzycie'] == 7,
            f'R6 urwany zapis tolerowany: {r.returncode} {r.stderr[-200:]}')
    print(f'[6S5A-H-RUNNER] ok={ok} fail={fail}')
    return 1 if fail else 0


if __name__ == '__main__':
    sys.exit(main())
