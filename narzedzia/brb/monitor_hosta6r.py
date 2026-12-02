#!/usr/bin/env python3
"""Faza 6-R: monitor stabilnosci srodowiska (tylko odczyt). Odroznia opoznienie jednego procesu od zamrozenia
calej maszyny wirtualnej Linux: po jednym watku pulsu przypietym do kazdego vCPU (os.sched_setaffinity), co 0.1 s.
Przerwa > prog zapisywana jest z numerem vCPU, czasem monotonicznym i BOOTTIME. Przerwy zgrupowane (wszystkie vCPU
w oknie 0.5 s) = zamrozenie calej VM; przerwa pojedyncza = opoznienie procesu/wezla.
Co 1 s probkuje: /proc/stat (steal, iowait), PSI cpu/memory/io, /proc/diskstats (sredni czas obslugi), loadavg.
Uzycie: monitor_hosta6r.py WYJSCIE.log [czas_s=600] [prog_s=1.0]
Nie zmienia zadnej konfiguracji hosta."""
import os, sys, time, threading

wyj_sciezka = sys.argv[1]
czas = float(sys.argv[2]) if len(sys.argv) > 2 else 600.0
prog = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0
wyj = open(wyj_sciezka, 'a', buffering=1)
blokada = threading.Lock()
koniec = time.monotonic() + czas
przerwy = []   # (cpu, dt, t_mono_koniec)


def _zakoncz(_sig, _ramka):   # SIGTERM/SIGINT: zakoncz pomiar i wypisz podsumowanie
    global koniec
    koniec = 0.0


import signal  # noqa: E402
signal.signal(signal.SIGTERM, _zakoncz)
signal.signal(signal.SIGINT, _zakoncz)


def pisz(s):
    with blokada:
        wyj.write(s + '\n')


def puls(cpu):
    try:
        os.sched_setaffinity(0, {cpu})
    except OSError:
        pass
    prev = time.monotonic()
    while prev < koniec:
        time.sleep(0.1)
        now = time.monotonic()
        dt = now - prev
        if dt > prog:
            with blokada:
                przerwy.append((cpu, dt, now))
            pisz(f'PRZERWA cpu={cpu} dt={dt:.3f}s mono={now:.3f} boot={time.clock_gettime(time.CLOCK_BOOTTIME):.3f} '
                 f'real={time.time():.3f}')
        prev = now


def stat_cpu():
    p = open('/proc/stat').readline().split()[1:]
    return [int(x) for x in p]


def psi(nazwa):
    try:
        linie = open(f'/proc/pressure/{nazwa}').read().split('\n')
        return linie[0].split()[1].split('=')[1] + '/' + (linie[1].split()[1].split('=')[1] if linie[1] else '-')
    except OSError:
        return '?'


def dyski():
    w = {}
    for l in open('/proc/diskstats'):
        f = l.split()
        if f[2] in ('sda', 'sdb', 'nvme0n1', 'vda'):
            # odczyty, ms odczytu, zapisy, ms zapisu, w toku
            w[f[2]] = (int(f[3]), int(f[6]), int(f[7]), int(f[10]), int(f[11]))
    return w


def probki():
    s0 = stat_cpu(); d0 = dyski(); t0 = time.monotonic()
    maks_r = maks_w = 0.0
    while time.monotonic() < koniec:
        time.sleep(1.0)
        s1 = stat_cpu(); d1 = dyski(); t1 = time.monotonic()
        roz = [b - a for a, b in zip(s0, s1)]
        suma = sum(roz[:8]) or 1
        steal = 100.0 * roz[7] / suma if len(roz) > 7 else 0.0
        iow = 100.0 * roz[4] / suma
        busy = 100.0 * (suma - roz[3] - roz[4]) / suma
        lat = []
        for k, (r1, rms1, w1, wms1, wt) in d1.items():
            r0, rms0, w0, wms0, _ = d0.get(k, (r1, rms1, w1, wms1, 0))
            lr = (rms1 - rms0) / (r1 - r0) if r1 > r0 else 0.0
            lw = (wms1 - wms0) / (w1 - w0) if w1 > w0 else 0.0
            maks_r = max(maks_r, lr); maks_w = max(maks_w, lw)
            lat.append(f'{k}:r{r1 - r0}/{lr:.1f}ms w{w1 - w0}/{lw:.1f}ms q{wt}')
        if t1 - t0 > 1.0 + prog or busy > 90 or steal > 1 or iow > 20 or (lat and (maks_r > 100 or maks_w > 100)):
            pisz(f'PROBKA mono={t1:.3f} okno={t1 - t0:.2f}s busy={busy:.0f}% iowait={iow:.0f}% steal={steal:.1f}% '
                 f'psi_cpu={psi("cpu")} psi_mem={psi("memory")} psi_io={psi("io")} {" ".join(lat)} '
                 f'load={open("/proc/loadavg").read().split()[0]}')
        s0, d0, t0 = s1, d1, t1
    pisz(f'# dysk maks sredni czas: odczyt={maks_r:.1f}ms zapis={maks_w:.1f}ms')


n = os.cpu_count() or 1
pisz(f'# start mono={time.monotonic():.3f} real={time.time():.3f} vcpu={n} prog={prog}s czas={czas}s')
watki = [threading.Thread(target=puls, args=(c,), daemon=True) for c in range(n)]
watki.append(threading.Thread(target=probki, daemon=True))
for w in watki: w.start()
for w in watki:
    while w.is_alive():
        w.join(0.5)

# Grupowanie: zdarzenie = przerwy zakonczone w oknie 0.5 s.
przerwy.sort(key=lambda p: p[2])
zdarzenia = []
for p in przerwy:
    if zdarzenia and p[2] - zdarzenia[-1][-1][2] < 0.5:
        zdarzenia[-1].append(p)
    else:
        zdarzenia.append([p])
cala_vm = 0
for z in zdarzenia:
    cpus = sorted({p[0] for p in z}); dt = max(p[1] for p in z)
    rodzaj = 'CALA-VM' if len(cpus) == n else ('CZESC-VCPU' if len(cpus) > 1 else 'POJEDYNCZY')
    cala_vm += rodzaj == 'CALA-VM'
    pisz(f'ZDARZENIE {rodzaj} dt_maks={dt:.3f}s vcpu={cpus} mono={z[0][2]:.3f}')
maks = max((p[1] for p in przerwy), default=0.0)
pisz(f'# koniec zdarzen={len(zdarzenia)} cala_vm={cala_vm} maks={maks:.3f}s')
