#!/usr/bin/env python3
"""Faza 6-S.5a-IST: statyczne GORNE oszacowanie glebokosci stosu na sciezkach obslugi #DF / NMI / #MC (stosy IST).

Wejscie: ELF jadra z symbolami. Zrodlo prawdy: wylacznie binarium (objdump -d).
  - Ramka funkcji (gorne oszacowanie): 8 * (liczba WSZYSTKICH `push` w funkcji) + max(`sub $imm,%rsp`). Funkcja
    z `sub %reg,%rsp` albo `and $imm,%rsp` (alloca / wyrownanie dynamiczne) jest oznaczana jako NIEOGRANICZONA.
  - Krawedzie: bezposrednie call/jmp do poczatku symbolu funkcji oraz `movabs $imm` rowny poczatkowi funkcji
    (model -mcmodel=large). `jmp` (tail-call) liczony jak call (+8, nadmierna aproksymacja).
  - Wywolanie posrednie bez rozwiazanego `movabs` w funkcji: raportowane (cel nieznany - ocena reczna).
  - Cykl (rekursja): raportowany; glebokosc w cyklu nieograniczona statycznie => wynik NIEOGRANICZONY.
Korzen jest PODANY jawnie wraz z dozwolonymi bezposrednimi nastepnikami (zawezenie wynikajace z analizy zrodla:
dla wektorow 2/8/18 WspolnaObslugaPrzerwan wola wylacznie input_activation_entry i panic_wyjatek - patrz raport).

Uzycie: lancuch_ist_6s5a.py ELF WYJSCIE.json KORZEN NASTEPNIK [NASTEPNIK ...]   ('*' = wszyscy nastepnicy z binarium)
"""
import json
import re
import subprocess
import sys

NAGLOWEK = re.compile(r'^([0-9a-f]+) <(.+)>:$')
INSTR = re.compile(r'^\s*([0-9a-f]+):\s+(.*)$')
CEL = re.compile(r'\b(?:call|jmp)[a-z]*\s+([0-9a-f]+) <([^>+]+)>')
MOVABS = re.compile(r'movabs \$0x([0-9a-f]+),')
SUB_IMM = re.compile(r'\bsub\s+\$0x([0-9a-f]+),%rsp')
SUB_REG = re.compile(r'\bsub\s+%r[a-z0-9]+,%rsp')
AND_RSP = re.compile(r'\band\s+\$[-0-9a-fx]+,%rsp')
POSREDNIE = re.compile(r'\b(?:call|jmp)[a-z]*\s+\*')


def main():
    if len(sys.argv) < 5:
        print(__doc__)
        return 2
    elf, wyj, korzen, nastepniki = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
    d = subprocess.run(['x86_64-linux-gnu-objdump', '-d', '--no-show-raw-insn', elf], capture_output=True, text=True,
                       check=True).stdout
    funkcje = {}   # nazwa -> dict
    adres_nazwa = {}
    biezaca = None
    for linia in d.splitlines():
        m = NAGLOWEK.match(linia)
        if m:
            biezaca = m.group(2)
            adres_nazwa[int(m.group(1), 16)] = biezaca
            funkcje.setdefault(biezaca, {'push': 0, 'sub': 0, 'nieogr': False, 'cele': set(), 'imm': set(),
                                         'posrednie': 0})
            continue
        if biezaca is None:
            continue
        m = INSTR.match(linia)
        if not m:
            continue
        ins = m.group(2)
        f = funkcje[biezaca]
        if re.match(r'push\s', ins) or re.match(r'pushq?\s', ins):
            f['push'] += 1
        s = SUB_IMM.search(ins)
        if s:
            v = int(s.group(1), 16)
            if v < (1 << 31):            # sub z ujemnym natychmiastowym (0xffff...) = zwolnienie stosu, nie ramka
                f['sub'] = max(f['sub'], v)
        if SUB_REG.search(ins) or AND_RSP.search(ins):
            f['nieogr'] = True
        c = CEL.search(ins)
        if c:
            f['cele'].add(int(c.group(1), 16))
        for mm in MOVABS.finditer(ins):
            f['imm'].add(int(mm.group(1), 16))
        if POSREDNIE.search(ins):
            f['posrednie'] += 1
    graf = {}
    nierozwiazane = {}
    for n, f in funkcje.items():
        cele = {adres_nazwa[a] for a in f['cele'] if a in adres_nazwa and adres_nazwa[a] != n}
        imm = {adres_nazwa[a] for a in f['imm'] if a in adres_nazwa}
        graf[n] = sorted(cele | imm)
        if f['posrednie'] > len(imm):
            nierozwiazane[n] = f['posrednie']
    ramka = {n: 8 * f['push'] + f['sub'] for n, f in funkcje.items()}

    if nastepniki == ['*']:
        # Nadzbior konserwatywny: wszyscy rzeczywisci nastepnicy korzenia w binarium (takze sciezki IRQ).
        nastepniki = list(graf.get(korzen, []))
    brak = [x for x in [korzen] + nastepniki if x not in funkcje]
    if brak:
        print('BRAK SYMBOLI:', brak)
        return 1

    memo, cykle, stos = {}, [], []
    w_toku = set()
    nieogr = set()

    def glebokosc(n):
        if n in memo:
            return memo[n]
        if n in w_toku:
            cykle.append(stos[stos.index(n):] + [n])
            return 0, []
        w_toku.add(n)
        stos.append(n)
        if funkcje[n]['nieogr']:
            nieogr.add(n)
        najg, sciezka = 0, []
        for c in graf.get(n, []):
            g, s = glebokosc(c)
            if 8 + g > najg:
                najg, sciezka = 8 + g, s
        stos.pop()
        w_toku.discard(n)
        memo[n] = (ramka[n] + najg, [n] + sciezka)
        return memo[n]

    wyniki = {}
    for nast in nastepniki:
        g, s = glebokosc(nast)
        wyniki[nast] = {'glebokosc_bajty': g, 'sciezka': [(x, ramka[x]) for x in s]}
    osiagalne = set()
    kolejka = list(nastepniki)
    while kolejka:
        x = kolejka.pop()
        if x in osiagalne:
            continue
        osiagalne.add(x)
        kolejka.extend(graf.get(x, []))
    calosc = ramka[korzen] + max(8 + wyniki[n]['glebokosc_bajty'] for n in nastepniki)
    raport = {
        'elf': elf, 'korzen': korzen, 'ramka_korzenia': ramka[korzen], 'nastepniki': wyniki,
        'glebokosc_od_korzenia_bajty': calosc,
        'osiagalne_funkcje': len(osiagalne),
        'nieograniczone_ramki': sorted(nieogr & osiagalne),
        'cykle': [list(c) for c in cykle],
        'wywolania_posrednie_nierozwiazane': {k: v for k, v in sorted(nierozwiazane.items()) if k in osiagalne},
        'rzeczywiste_wywolania_korzenia': graf.get(korzen, []),
    }
    with open(wyj, 'w') as fh:
        json.dump(raport, fh, indent=1)
    print(f'korzen {korzen}: ramka={ramka[korzen]} B; glebokosc (bez ramki sprzetowej i stubu) = {calosc} B')
    for n in nastepniki:
        print(f'  {n}: {wyniki[n]["glebokosc_bajty"]} B, sciezka {len(wyniki[n]["sciezka"])} ramek')
    print(f'  osiagalne={len(osiagalne)} cykle={len(cykle)} nieograniczone={len(raport["nieograniczone_ramki"])} '
          f'posrednie_nierozwiazane={len(raport["wywolania_posrednie_nierozwiazane"])}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
