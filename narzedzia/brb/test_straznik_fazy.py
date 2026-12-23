#!/usr/bin/env python3
"""Faza 8-R0-H: test cyklu zycia straznika zasobow (fazy przed-qemu / qemu / po-qemu) z SYMULOWANYM QEMU.

Bez QEMU: proces symulujacy ma nazwe 'qemu-system-sim' (prctl PR_SET_NAME), co straznik rozpoznaje jak QEMU, i tylko
spi. Presja pamieci jest wywolywana celowo w MALEJ scope testowej (MemoryHigh 64M, MemoryMax 96M, bez swapu) przez
wielokrotny zwykly odczyt rzadkiego pliku 256 MiB (dziury trafiaja do page cache), w wybranej fazie. Progi straznika
sa niezmienione (dlawienie memory.high w >= 5 kolejnych sekundach). Scope fikstury jest MNIEJSZA od scope sesji
(bardziej restrykcyjna), limity sesji ani hosta nie sa zmieniane.

Scenariusze:
  A brak presji (helper)            -> brak przerwania; fazy przed-qemu, qemu, po-qemu zarejestrowane
  B presja w fazie qemu (zwykly)    -> przerwanie w fazie 'qemu', symulowany QEMU zatrzymany SIGTERM
  C presja po qemu (zwykly)         -> przerwanie w fazie 'po-qemu', znacznik BLOCKED (nie PASS)
  D ta sama weryfikacja po qemu helperem -> brak przerwania (helper w tej samej malej scope)
Uzycie: test_straznik_fazy.py KATALOG_WYJSCIA KATALOG_EXT4 [A B C D]
"""
import ctypes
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

MALE_LIMITY = ['-p', 'MemoryAccounting=yes', '-p', 'MemoryHigh=64M', '-p', 'MemoryMax=96M', '-p', 'MemorySwapMax=0',
               '-p', 'CPUQuota=100%']
SCENARIUSZE = {'A': ('brak', 'helper'), 'B': ('qemu', 'zwykly'), 'C': ('po-qemu', 'zwykly'), 'D': ('po-qemu', 'helper')}


def symulowany_qemu(sekundy):
    ctypes.CDLL(None).prctl(15, b'qemu-system-sim', 0, 0, 0)   # PR_SET_NAME -> /proc/PID/comm
    time.sleep(sekundy)


def presja(plik, metoda, sekundy, warunek=lambda: True):
    koniec, n = time.monotonic() + sekundy, 0
    while time.monotonic() < koniec and warunek():
        if metoda == 'helper':
            S.sha256_pliku(plik)
        else:
            with open(plik, 'rb') as f:
                while f.read(8 << 20):
                    pass
        n += 1
    return n


def kierowca(gdzie, metoda, plik, wyj):
    """Proces w scope fikstury: przygotowanie -> symulowany QEMU -> weryfikacja po."""
    w = {'gdzie': gdzie, 'metoda': metoda}
    time.sleep(3)                                               # faza przed-qemu (cisza)
    sim = subprocess.Popen([sys.executable, '-I', __file__, '--symulowany-qemu', '15'])
    time.sleep(1.5)
    if gdzie == 'qemu':
        w['przebiegi_qemu'] = presja(plik, metoda, 14, lambda: sim.poll() is None)
    w['sim_rc'] = sim.wait()
    time.sleep(2.5)                                             # straznik widzi QEMU zakonczony -> po-qemu
    if gdzie == 'po-qemu':
        w['przebiegi_po'] = presja(plik, metoda, 10)
    elif gdzie == 'brak':
        w['skrot_po'] = S.sha256_pliku(plik)[0]
    time.sleep(2)
    Path(wyj).write_text(json.dumps(w) + '\n')
    return 0


def scenariusz(nazwa, kat, plik):
    gdzie, metoda = SCENARIUSZE[nazwa]
    k = kat / nazwa
    k.mkdir(parents=True)
    unit = f'brb-8r0h-straznik-{nazwa.lower()}-{os.getpid()}'
    S.zwolnij_cache(plik)
    g = subprocess.Popen([sys.executable, '-I', str(TU / 'straznik_zasobow_6r.py'), '--scope-testowa', unit + '.scope',
                          '--wyjscie', str(k / 'straznik.log'), '--znacznik', str(k / 'PRZERWANO.json'),
                          '--limit', '120', '--czekaj-na-scope', '30'])
    time.sleep(0.5)
    rc = subprocess.run(['systemd-run', '--user', '--scope', '--quiet', f'--unit={unit}', *MALE_LIMITY, '--',
                         sys.executable, '-I', __file__, '--kierowca', gdzie, metoda, str(plik), str(k / 'kierowca.json')]
                        ).returncode
    g.wait(timeout=60)
    log = (k / 'straznik.log').read_text()
    koniec = json.loads([l for l in log.splitlines() if '# koniec ' in l][-1].split('# koniec ', 1)[1])
    kier = json.loads((k / 'kierowca.json').read_text()) if (k / 'kierowca.json').exists() else {}
    znacznik = json.loads((k / 'PRZERWANO.json').read_text()) if (k / 'PRZERWANO.json').exists() else None
    fazy_w_logu = sorted(set(re.findall(r' faza=([a-z-]+)$', log, re.M)))
    w = {'scenariusz': nazwa, 'gdzie': gdzie, 'metoda': metoda, 'rc_scope': rc, 'kierowca': kier,
         'przerwano': koniec['przerwano'], 'faza_przerwania': koniec['faza_przerwania'], 'fazy': koniec['fazy'],
         'fazy_w_logu': fazy_w_logu, 'znacznik': znacznik and {x: znacznik[x] for x in ('stan', 'faza', 'powody')},
         'events_test': koniec['events_test']}
    bledy = []
    if nazwa == 'A':
        if koniec['przerwano']:
            bledy.append('nieoczekiwane przerwanie')
        if fazy_w_logu != ['po-qemu', 'przed-qemu', 'qemu']:
            bledy.append(f'fazy {fazy_w_logu}')
    elif nazwa == 'B':
        if koniec['faza_przerwania'] != 'qemu' or not znacznik or znacznik['stan'] != 'BLOCKED (zasoby)':
            bledy.append('brak przerwania w fazie qemu')
        if kier.get('sim_rc') != -15:
            bledy.append(f'symulowany QEMU nie zatrzymany SIGTERM (rc={kier.get("sim_rc")})')
    elif nazwa == 'C':
        if koniec['faza_przerwania'] != 'po-qemu' or not znacznik or znacznik['stan'] != 'BLOCKED (zasoby)':
            bledy.append('presja po QEMU nie zostala zgloszona jako BLOCKED w fazie po-qemu')
        if kier.get('sim_rc') != 0:
            bledy.append(f'symulowany QEMU powinien zakonczyc sie sam (rc={kier.get("sim_rc")})')
    elif nazwa == 'D':
        if koniec['przerwano']:
            bledy.append(f'helper wywolal przerwanie: {koniec["przerwano"]}')
    w['wynik'] = 'PASS' if not bledy else 'FAIL: ' + '; '.join(bledy)
    (k / 'wynik.json').write_text(json.dumps(w, indent=1, ensure_ascii=False) + '\n')
    print(json.dumps({x: w[x] for x in ('scenariusz', 'wynik', 'przerwano', 'faza_przerwania', 'fazy_w_logu')},
                     ensure_ascii=False), flush=True)
    print('   fazy:', json.dumps({f: {x: v[x] for x in ('probki', 'sekundy_z_high', 'high', 'q_cur_max_mib')}
                                  for f, v in koniec['fazy'].items()}), '| kierowca:', json.dumps(kier), flush=True)
    return not bledy


def main():
    if sys.argv[1:2] == ['--symulowany-qemu']:
        return symulowany_qemu(float(sys.argv[2]))
    if sys.argv[1:2] == ['--kierowca']:
        return kierowca(*sys.argv[2:6])
    kat, ext4 = Path(sys.argv[1]), Path(sys.argv[2])
    wybrane = sys.argv[3:] or list(SCENARIUSZE)
    mem = int(re.search(r'MemAvailable:\s+(\d+)', Path('/proc/meminfo').read_text())[1]) // 1024
    qemu = subprocess.run(['pgrep', '-a', 'qemu-system'], capture_output=True, text=True).stdout
    if mem < 4096 or qemu.strip():
        print(f'BLOCKED: MemAvailable={mem} MiB, QEMU={qemu.strip() or "brak"}')
        return 4
    kat.mkdir(parents=True, exist_ok=False)
    plik = ext4 / 'presja-rzadki-256m.img'
    with open(plik, 'xb') as f:
        f.truncate(256 << 20)
    try:
        ok = [scenariusz(n, kat, plik) for n in wybrane]
    finally:
        plik.unlink()
    print('WYNIK:', 'PASS' if all(ok) else 'FAIL', f'({sum(ok)}/{len(ok)})')
    return 0 if all(ok) else 1


if __name__ == '__main__':
    sys.exit(main())
