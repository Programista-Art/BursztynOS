#!/usr/bin/env python3
"""BRB Faza 4C (czesc 19) - analiza efektywnych mapowan jadra po inicjalizacji VMM (tylko odczyt).

Wejscie: wynik polecenia monitora QEMU `info tlb` (plik monitor-N.txt z uruchom_ovmf.py) oraz symbole jadra
(nm). Format linii QEMU x86-64 (target/i386/monitor.c, print_pte):
    <VA>: <PA> <flagi>   flagi = X G P D A C T U W (litera albo '-'): X = NX, U = uzytkownik, W = zapis.
Raport: strony W+X (W i bez NX), zapisywalne aliasy ramek wykonywalnych (ta sama ramka fizyczna: VA wykonywalny
i VA zapisywalny), strony uzytkownika, uprawnienia sekcji obrazu jadra (.text/.rodata/.data/.bss) w oknie VA.
Nie jest to dowod W^X - jedynie pomiar stanu w jednej chwili (pulpit gotowy). Ograniczenie: QEMU wypisuje flagi
LISCIA (nie uprawnienia efektywne po wszystkich poziomach); wpis z flaga P (PSE) traktowany jako strona 2 MiB.

Uzycie: analiza_wx.py <monitor-info-tlb.txt> <system_operacyjny.bin> [--nm x86_64-linux-gnu-nm]
"""
import argparse
import re
import subprocess
import sys
from collections import defaultdict

LINIA = re.compile(r'^\s*([0-9a-fA-F]+):\s+([0-9a-fA-F]+)\s+([A-Za-z-]{9,})\s*$')


def symbole(elf, nm):
    out = subprocess.run([nm, elf], capture_output=True, text=True).stdout
    s = {}
    for l in out.splitlines():
        p = l.split()
        if len(p) == 3:
            s[p[2]] = int(p[0], 16)
    return s


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('tlb')
    ap.add_argument('elf')
    ap.add_argument('--nm', default='x86_64-linux-gnu-nm')
    a = ap.parse_args()
    tekst = open(a.tlb, encoding='latin-1').read().replace('\\r\\n', '\n').replace('\\n', '\n')
    wpisy = []
    for l in tekst.splitlines():
        m = LINIA.match(l)
        if not m:
            continue
        va, pa, fl = int(m.group(1), 16), int(m.group(2), 16), m.group(3)
        # Kolejnosc flag QEMU: X G P(S) D A C T U W - pozycje stale: [0]=X, [-2]=U, [-1]=W.
        nx = fl[0] == 'X'
        u = fl[-2] == 'U'
        w = fl[-1] == 'W'
        if fl[2] == 'P':   # strona 2 MiB -> ramki 4 KiB
            baza_va, baza_pa = va & ~0x1FFFFF, pa & ~0x1FFFFF
            for i in range(512):
                wpisy.append((baza_va + i * 0x1000, baza_pa + i * 0x1000, nx, u, w))
        else:
            wpisy.append((va, pa & ~0xFFF, nx, u, w))
    if not wpisy:
        print('BRAK DANYCH: brak linii info tlb w pliku')
        return 2
    s = symbole(a.elf, a.nm)
    print(f'stron 4 KiB przeanalizowanych (duze strony rozwiniete): {len(wpisy)}')
    wx = [e for e in wpisy if e[4] and not e[2]]
    wx_jadro = [e for e in wx if not e[3]]
    wx_uzytk = [e for e in wx if e[3]]
    print(f'strony W+X: {len(wx)} (nadzorca: {len(wx_jadro)}, uzytkownik: {len(wx_uzytk)})')
    for e in wx_jadro[:10]:
        print(f'  W+X nadzorca VA={e[0]:#x} PA={e[1]:#x}')
    # Aliasy: ramki wykonywalne vs zapisywalne mapowania tej samej ramki.
    wyk = defaultdict(list)
    zap = defaultdict(list)
    for va, pa, nx, u, w in wpisy:
        if not nx:
            wyk[pa].append(va)
        if w:
            zap[pa].append(va)
    aliasy = [(pa, wyk[pa][0], [v for v in zap[pa] if v not in wyk[pa]][:1]) for pa in wyk if any(v not in wyk[pa] for v in zap.get(pa, []))]
    print(f'ramki wykonywalne z zapisywalnym aliasem pod innym VA: {len(aliasy)}')
    for pa, vx, vw in aliasy[:10]:
        print(f'  PA={pa:#x} X@VA={vx:#x} W@VA={vw[0]:#x}')
    print(f'strony uzytkownika: {sum(1 for e in wpisy if e[3])}')
    # Sekcje obrazu jadra w oknie VA.
    sekcje = [('.text', s.get('__text_start'), s.get('__text_end')),
              ('.rodata', s.get('__rodata_start'), s.get('__rodata_end')),
              ('.data+.bss', s.get('__data_start'), s.get('__kernel_end'))]
    po_va = {e[0]: e for e in wpisy}
    for nazwa, p, k in sekcje:
        if p is None or k is None:
            print(f'{nazwa}: brak symboli')
            continue
        st = defaultdict(int)
        for va in range(p & ~0xFFF, k, 0x1000):
            e = po_va.get(va)
            if not e:
                st['niezmapowane'] += 1
                continue
            st[('W' if e[4] else 'R') + ('X' if not e[2] else '-') + ('U' if e[3] else 'S')] += 1
        print(f'{nazwa} VA {p:#x}-{k:#x}: ' + ', '.join(f'{k2}={v}' for k2, v in sorted(st.items())))
    return 0


if __name__ == '__main__':
    sys.exit(main())
