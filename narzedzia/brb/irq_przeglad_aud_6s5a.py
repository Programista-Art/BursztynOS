#!/usr/bin/env python3
"""Faza 6-S.5a-AUD: ograniczony przeglad 158 nierozwiazanych miejsc wywolan posrednich osiagalnych z IRQ.

Wejscie: klasyfikacja per miejsce (posrednie_irq_6s5a.py -> posrednie-prod.json) i ELF, z ktorego powstala.
Metoda (ograniczona, jawne zalozenia):
  1. Dla miejsca `call/jmp *%REG` - WSZYSTKIE instrukcje funkcji zapisujace REG (analiza niezalezna od przeplywu,
     nadzbior definicji w obrebie funkcji). Klasy definicji: movabs $stala (cel = symbol), lea/mov z pamieci, mov z
     innego rejestru (rekurencja do glebokosci 3), pop (odtworzenie), xor zerujacy, arytmetyka. Jesli kazda definicja
     jest stala albo wartoscia niebedaca adresem kodu, zbior celow = stale -> NADZBIOR-ROZWIAZANY.
     Zalozenie A1: wywolanie posrednie przez REG nie uzywa wartosci odziedziczonej od wywolujacego (kompilator nie
     generuje wywolan przez niezainicjowany rejestr nieulotny). Zalozenie A2: zapisy przez `xchg`/`cmov`/instrukcje
     wielorejestrowe sa wykrywane wzorcem ",%REG" (konserwatywnie: nieznana instrukcja zapisujaca = NIEZNANE).
  2. Skan danych statycznych (.data, .rodata, .data.rel.ro, .init_array, .bss pomijana) ELF: 8-bajtowe wartosci rowne
     adresom 7 funkcji groznych dla SHM. Brak = adres funkcji nie jest przechowywany statycznie (wskazniki w pamieci
     moga pochodzic tylko z zapisow w czasie dzialania - te sa w kodzie materializujacym adres, poza IRQ).
Wynik: per miejsce nowa klasa, zbior celow, czy cel nalezy do funkcji groznych. Pozostale NIEZNANE = UNKNOWN.
Uzycie: irq_przeglad_aud_6s5a.py POSREDNIE.json ELF WYJSCIE.json
"""
import json
import re
import struct
import subprocess
import sys

GROZNE = ['wejscie_jadra64', 'brama_wywolan_systemowych', 'mapuj_segment_z_pliku', 'ZniszczPrzestrzenAdresowaProcesu',
          'zniszcz_hierarchie_procesu', 'VmmOdmapujStroneWspoldzielonaWPrzestrzeni', 'scheduler_zazadaj_zakonczenia_z_timera']
REJ64 = {'rax', 'rbx', 'rcx', 'rdx', 'rsi', 'rdi', 'rbp', 'rsp', 'r8', 'r9', 'r10', 'r11', 'r12', 'r13', 'r14', 'r15'}
NIEULOTNE = {'rbx', 'rbp', 'r12', 'r13', 'r14', 'r15'}
RE_INS = re.compile(r'^\s*([0-9a-f]+):\s+(\S+)\s*(.*)$')
# Pola ramy przerwania bedace LICZBAMI (nie adresami kodu) - jawna lista, uzasadnienie zrodlowe:
#   WspolnaObslugaPrzerwan(RejestryStanowe* stan): pierwsza instrukcja po `test %rdi,%rdi` (rdi = argument, bez zapisu
#   wczesniej) laduje stan->wektor_przerwania (offset 0x78 = 15 rejestrow x 8, jadro/bws/scheduler.h); wartosc wpisuje
#   stub `pushq $\nr` (jadro/arch/przerwania.S:184/208) - stala 0..255, dalej sprawdzana `cmp $0xff`. Nie jest adresem
#   kodu jadra (.text od 0x100000), wiec nie wnosi celu wywolania (wywolanie przez nia = sciezka niewykonalna).
#   WspolnaObslugaPrzerwan @0x12d053 `mov %eax,%ebp` po `call hda_pcm_pilny_w_toku; xor $0x1,%eax`: wartosc logiczna
#   `!hda_pcm_pilny_w_toku()` (jadro/arch/idt.cpp:1000; funkcja zwraca bool przez `setne %al`) - flaga, nie adres kodu.
#   Jedyne wystapienie tego zapisu w funkcji (sprawdzone na ELF 20fdd5e7).
POLA_LICZBOWE = {('WspolnaObslugaPrzerwan', 'mov', '0x78(%rdi),%rbp'), ('WspolnaObslugaPrzerwan', 'mov', '%eax,%ebp')}


def nm(elf):
    w = subprocess.run(['x86_64-linux-gnu-nm', '-S', '-C', elf], capture_output=True, text=True, check=True).stdout
    sym = []
    for l in w.splitlines():
        p = l.split(None, 3)
        if len(p) == 4 and p[2] in 'tTwW':
            sym.append((int(p[0], 16), int(p[1], 16), p[3]))
    return sym


def deasembluj(elf, od, do):
    out = subprocess.run(['x86_64-linux-gnu-objdump', '-d', '--no-show-raw-insn', f'--start-address={od:#x}',
                          f'--stop-address={do:#x}', elf], capture_output=True, text=True, check=True).stdout
    w = []
    for l in out.splitlines():
        m = RE_INS.match(l)
        if m and not l.strip().endswith('>:'):
            w.append((int(m[1], 16), m[2], m[3].split('#')[0].strip()))
    return w


def zapisy(ins, reg):
    """Instrukcje zapisujace reg (64-bit albo 32-bit podrejestr zerujacy gorna polowe)."""
    r32 = {'rax': 'eax', 'rbx': 'ebx', 'rcx': 'ecx', 'rdx': 'edx', 'rsi': 'esi', 'rdi': 'edi', 'rbp': 'ebp'}.get(reg, reg + 'd')
    w = []
    for a, op, arg in ins:
        if op in ('test', 'cmp', 'push', 'call', 'jmp') or op.startswith('j') or op.startswith('cmp'):
            continue
        if arg.endswith(f',%{reg}') or arg.endswith(f',%{r32}') or (op == 'pop' and arg in (f'%{reg}',)) or \
                (op.startswith('xchg') and f'%{reg}' in arg):
            w.append((a, op, arg))
    return w


def cele(ins, reg, symbole_adr, glebokosc=0, funkcja=''):
    """Zbior celow (adresy) albo None (nieznane). Wartosci niebedace adresem kodu pomijane jako niewykonalne cele."""
    defs = zapisy(ins, reg)
    if not defs:
        return None, ['brak definicji w funkcji']
    w, opis = set(), []
    for a, op, arg in defs:
        if op == 'movabs' and arg.startswith('$0x'):
            v = int(arg[1:].split(',')[0], 16)
            if v in symbole_adr:
                w.add(v)
            else:
                opis.append(f'{a:#x} {op} {arg} (stala niebedaca funkcja)')
        elif op == 'pop':
            opis.append(f'{a:#x} pop (odtworzenie wartosci wywolujacego - epilog)')
        elif op.startswith('xor') and arg == f'%{reg},%{reg}' or op.startswith('xor') and arg.split(',')[0] == arg.split(',')[1]:
            opis.append(f'{a:#x} zerowanie')
        elif (funkcja, op, arg) in POLA_LICZBOWE:
            opis.append(f'{a:#x} {op} {arg} (wartosc liczbowa/logiczna - POLA_LICZBOWE)')
        elif op.startswith('mov') and re.match(r'^%(\w+),%\w+$', arg) and glebokosc < 3:
            zr = re.match(r'^%(\w+),', arg)[1]
            zr64 = {'eax': 'rax', 'ebx': 'rbx', 'ecx': 'rcx', 'edx': 'rdx', 'esi': 'rsi', 'edi': 'rdi', 'ebp': 'rbp'}.get(zr, zr.rstrip('d'))
            if zr64 not in REJ64:
                return None, [f'{a:#x} {op} {arg}']
            c, o = cele(ins, zr64, symbole_adr, glebokosc + 1, funkcja)
            if c is None:
                return None, [f'{a:#x} {op} {arg} <- ' + '; '.join(o[:2])]
            w |= c
        elif (funkcja, op, arg) in POLA_LICZBOWE:
            opis.append(f'{a:#x} {op} {arg} (pole liczbowe ramy przerwania - POLA_LICZBOWE)')
        elif op.startswith(('mov', 'lea')) and '(' in arg.split(',')[0]:
            if op.startswith('lea') and '%rsp' in arg or op.startswith('lea') and '%rip' in arg:
                opis.append(f'{a:#x} {op} {arg} (adres danych)')
            elif op.startswith('movz') or op.startswith('movs') or re.search(r',%[a-z0-9]+[dwb]$|,%e', arg):
                opis.append(f'{a:#x} {op} {arg} (wartosc < 64 bitow - nie adres kodu)')
            else:
                return None, [f'{a:#x} {op} {arg} (z pamieci)']
        elif op.startswith(('add', 'sub', 'shl', 'shr', 'and', 'or', 'imul', 'sar', 'inc', 'dec', 'neg', 'not', 'set')):
            opis.append(f'{a:#x} {op} {arg} (arytmetyka - nie adres kodu)')
        else:
            return None, [f'{a:#x} {op} {arg} (nieobslugiwana)']
    return w, opis


def skan_danych(elf, adresy):
    out = subprocess.run(['x86_64-linux-gnu-readelf', '-S', '-W', elf], capture_output=True, text=True, check=True).stdout
    traf = {}
    dane = open(elf, 'rb').read()
    for l in out.splitlines():
        m = re.search(r'\]\s+(\S+)\s+(PROGBITS|INIT_ARRAY|FINI_ARRAY)\s+([0-9a-f]+)\s+([0-9a-f]+)\s+([0-9a-f]+)\s+\S+\s+(\S*)', l)
        if not m or 'A' not in m[6] or 'X' in m[6]:
            continue
        off, rozm = int(m[4], 16), int(m[5], 16)
        sek = dane[off:off + rozm]
        for i in range(0, len(sek) - 7):
            v = struct.unpack_from('<Q', sek, i)[0]
            if v in adresy:
                traf.setdefault(adresy[v], []).append(f'{m[1]}+{i:#x}')
    return traf


def main():
    poz, elf, wyj = sys.argv[1], sys.argv[2], sys.argv[3]
    d = json.load(open(poz))
    sym = nm(elf)
    adr = {a: n for a, _, n in sym}
    po_nazwie = {}
    for a, r, n in sym:
        po_nazwie.setdefault(n, []).append((a, r))
    grozne = {a: n for a, _, n in sym if any(n == g or n.startswith(g + '(') or n.endswith('::' + g) or
                                            re.search(r'(^|::)' + g + r'\(', n) for g in GROZNE)}
    miejsca = [x for x in d['miejsca'] if x['klasa'] != 'ROZWIAZANE']
    funkcje = {}
    wynik = []
    for x in miejsca:
        f = x['funkcja']
        kand = po_nazwie.get(f) or [(a, r) for a, r, n in sym if n.startswith(f)]
        adres = int(x['adres'], 16)
        fa = next(((a, r) for a, r in kand if a <= adres < a + r), None) or \
            next(((a, r) for a, r, _ in sym if a <= adres < a + r), None)
        if fa is None:
            wynik.append(dict(x, klasa_aud='NIEZNANE', powod='funkcja nieodnaleziona'))
            continue
        if fa not in funkcje:
            funkcje[fa] = deasembluj(elf, fa[0], fa[0] + fa[1])
        m = re.match(r'(call|jmp)\s+\*%(\w+)$', x['instr'])
        if not m:
            wynik.append(dict(x, klasa_aud=x['klasa'], powod='operand pamieciowy (wskaznik)'))
            continue
        c, opis = cele(funkcje[fa], m[2], adr, 0, adr.get(fa[0], ''))
        if c is None:
            wynik.append(dict(x, klasa_aud=x['klasa'], powod='; '.join(opis[:3])))
        else:
            wynik.append(dict(x, klasa_aud='NADZBIOR-ROZWIAZANY', cele=sorted(adr[v] for v in c),
                              cele_grozne=sorted(adr[v] for v in c if v in grozne), uwagi=opis[:4]))
    from collections import Counter
    dane = skan_danych(elf, grozne)
    podsum = {'elf': elf, 'miejsc': len(miejsca), 'klasy_przed': dict(Counter(x['klasa'] for x in miejsca)),
              'klasy_po': dict(Counter(x['klasa_aud'] for x in wynik)),
              'nadzbior_z_celem_groznym': [x for x in wynik if x.get('cele_grozne')],
              'funkcje_grozne': sorted(grozne.values()), 'adresy_groznych_w_danych_statycznych': dane,
              'pozostale_wg_funkcji': dict(Counter(x['funkcja'][:60] for x in wynik if x['klasa_aud'] != 'NADZBIOR-ROZWIAZANY')),
              'zalozenia': ['A1 wywolanie przez rejestr nie uzywa wartosci odziedziczonej od wywolujacego',
                            'A2 zapisy rejestru wykrywane wzorcem tekstowym objdump; nieobslugiwany zapis = NIEZNANE',
                            'analiza niezalezna od przeplywu (nadzbior definicji w funkcji)']}
    json.dump({'podsumowanie': podsum, 'miejsca': wynik}, open(wyj, 'x'), indent=1, ensure_ascii=False)
    print(json.dumps({k: v for k, v in podsum.items() if k not in ('nadzbior_z_celem_groznym',)}, indent=1, ensure_ascii=False))
    return 0


if __name__ == '__main__':
    sys.exit(main())
