#!/usr/bin/env python3
"""Faza 6-S.5a (kvm-2, analiza przerwan): klasyfikacja wywolan posrednich w zbiorze osiagalnym z IRQ.

Wejscie: ELF jadra i wynik graf_wywolan_irq_6s5a.py (zbior osiagalny). Dla kazdego `call/jmp *...` w funkcji osiagalnej:
  - ROZWIAZANE: rejestr celu ustawiony wczesniej w tej funkcji przez `movabs $f,%reg` (f = poczatek funkcji) - model
    -mcmodel=large; to zwykle wywolanie bezposrednie (krawedz juz obecna w grafie);
  - TABLICA-SKOKOW: `jmp *` przez tablice w danych tylko do odczytu, wszystkie wpisy wewnatrz tej samej funkcji (switch);
  - WSKAZNIK: cel ladowany z pamieci (zmienna / pole struktury) - prawdziwe wywolanie posrednie; raportowany symbol
    danych (jesli baza ustalona przez movabs) do oceny miejsc rejestracji;
  - NIEZNANE: inne.
Analiza wsteczna jest liniowa w obrebie funkcji (heurystyka: nie sledzi scalen galezi) - wynik ROZWIAZANE/TABLICA jest
weryfikowany warunkiem jednoznacznym (ostatnia definicja rejestru); w razie watpliwosci klasyfikacja NIEZNANE.
Dodatkowo (nadmierna aproksymacja zbioru celow): funkcje o POBRANYM adresie = slowa 8 B w sekcjach danych rowne poczatkowi
funkcji ORAZ `movabs $f,%r`, po ktorym najblizsze wywolanie posrednie nie uzywa %r (adres ucieka). Dla kazdej takiej funkcji:
czy osiaga ujscia zakazane dla transakcji SHM (bez przejscia przez wierzcholki odciete).
Uzycie: posrednie_irq_6s5a.py ELF GRAF.json WYJSCIE.json
"""
import json
import re
import subprocess
import sys
from collections import deque

sys.path.insert(0, __import__('os').path.dirname(__file__))
import graf_wywolan_irq_6s5a as G  # noqa: E402

# Ujscia istotne dla bezpieczenstwa transakcji SHM (zapisy dolnej polowy / metadane SHM / zwolnienie PMM / niszczenie
# przestrzeni / przelaczenie kontekstu i stanu procesu).
ZAKAZANE = [r'^shm_', r'bws_nowoczesne_posprzataj_proces', r'bws_nowoczesne_odmapuj_shm', r'VmmOdmapowanieShm::',
            r'^VmmZniszcz', r'zniszcz_hierarchie_procesu', r'^UstawPrzestrzenAdresowa', r'^PrzelaczKontekst',
            r'posprzataj_zakonczone_procesy', r'zakoncz_aktualny_proces', r'^scheduler_zazadaj_zakonczenia',
            r'^ZwolnijRamke', r'^ZwolnijCiagleRamki', r'^VmmMapujStroneWspoldzielona', r'^VmmOdmapujStroneWspoldzielona',
            r'^kfree', r'VmmSynchronizacja::', r'RamkiKodu::', r'sklonuj_hierarchie']
REJ = r'%(r[a-z0-9]+|e[a-z]+)'


def sekcje_danych(elf):
    out = []
    for l in subprocess.run(['x86_64-linux-gnu-readelf', '-SW', elf], capture_output=True, text=True, check=True).stdout.splitlines():
        m = re.match(r'\s*\[\s*\d+\]\s+(\S+)\s+PROGBITS\s+([0-9a-f]+)\s+([0-9a-f]+)\s+([0-9a-f]+)\s+\S+\s+(\S*)', l)
        if m and 'X' not in m[5] and 'A' in m[5]:
            out.append((m[1], int(m[2], 16), int(m[3], 16), int(m[4], 16)))
    return out


def main():
    elf, graf, wyj = sys.argv[1], sys.argv[2], sys.argv[3]
    g = json.load(open(graf))
    osiag = set(g['osiagalne'])
    d = subprocess.run(['x86_64-linux-gnu-objdump', '-d', '-C', '--no-show-raw-insn', elf], capture_output=True, text=True,
                       check=True).stdout
    funkcje, instr, biezaca, po_adresie = {}, {}, None, {}
    for l in d.splitlines():
        m = re.match(r'^([0-9a-f]+) <(.+)>:$', l)
        if m:
            biezaca = m[2]
            funkcje[biezaca] = int(m[1], 16)
            po_adresie[int(m[1], 16)] = biezaca
            instr.setdefault(biezaca, [])   # ta sama nazwa w kilku jednostkach: scalenie (nadmierna aproksymacja)
            continue
        m = re.match(r'^\s+([0-9a-f]+):\t(.*)$', l)
        if m and biezaca:
            instr[biezaca].append((int(m[1], 16), m[2].strip()))
    kolejne = sorted(po_adresie)
    koniec = {a: (kolejne[i + 1] if i + 1 < len(kolejne) else a + 1) for i, a in enumerate(kolejne)}
    syms = {}
    for l in subprocess.run(['x86_64-linux-gnu-nm', '-C', '-S', elf], capture_output=True, text=True, check=True).stdout.splitlines():
        p = l.split(None, 3)
        if len(p) == 4 and p[2] in 'bBdDrRvV':
            syms[int(p[0], 16)] = (int(p[1], 16), p[3])
    sym_lista = sorted(syms)

    def symbol_danych(a):
        import bisect
        i = bisect.bisect_right(sym_lista, a) - 1
        if i >= 0:
            b = sym_lista[i]
            if a < b + max(syms[b][0], 1):
                return f'{syms[b][1]}+{a - b:#x}'
        return hex(a)

    raw = open(elf, 'rb').read()
    sek = sekcje_danych(elf)

    def slowo(va):
        for _n, a, off, rozm in sek:
            if a <= va < a + rozm - 7:
                return int.from_bytes(raw[off + va - a:off + va - a + 8], 'little')
        return None

    def ostatnia_def(lista, i, reg):
        """Indeks ostatniej instrukcji przed i, ktorej celem jest reg (AT&T: ostatni operand)."""
        for j in range(i - 1, -1, -1):
            t = lista[j][1]
            if t.split()[0] == 'ret' or ((t.split()[0] == 'call' or t.startswith('notrack call'))
                                          and reg not in ('rbx', 'rbp', 'r12', 'r13', 'r14', 'r15')):
                return None   # granica: rejestr ulotny po wywolaniu niepewny -> brak jednoznacznej definicji
            ops = t.split(None, 1)
            if len(ops) == 2 and re.search(r',%' + reg + r'$', ops[1]):
                return j
        return None

    def baza_z_movabs(lista, i, reg):
        j = ostatnia_def(lista, i, reg)
        if j is not None and (m := re.match(r'movabs\s+\$0x([0-9a-f]+),%' + reg + r'$', lista[j][1])):
            return int(m[1], 16)
        return None

    miejsca = []
    for f in sorted(osiag):
        L = instr.get(f, [])
        for i, (adr, t) in enumerate(L):
            m = re.match(r'(?:notrack\s+)?(call|jmp)\s+\*(.+)$', t)
            if not m:
                continue
            rodzaj, op = m[1], m[2]
            w = {'funkcja': f, 'adres': hex(adr), 'instr': t}
            if mr := re.fullmatch(r'%(\w+)', op):
                reg = mr[1]
                j = ostatnia_def(L, i, reg)
                dt = L[j][1] if j is not None else None
                w['definicja'] = dt
                if dt and (mm := re.match(r'movabs\s+\$0x([0-9a-f]+),%' + reg + r'$', dt)) and int(mm[1], 16) in po_adresie:
                    w['klasa'], w['cel'] = 'ROZWIAZANE', po_adresie[int(mm[1], 16)]
                elif dt and (mm := re.match(r'mov\s+(\S*)\((%\w+)?(?:,(%\w+),(\d))?\),%' + reg + r'$', dt)):
                    disp = int(mm[1], 16) if mm[1] and mm[1].startswith('0x') else (int(mm[1]) if mm[1] else 0)
                    bz = baza_z_movabs(L, j, mm[2][1:]) if mm[2] else None
                    if rodzaj == 'jmp' and mm[3] and bz is not None:
                        wpisy = [slowo(bz + disp + 8 * k) for k in range(64)]
                        import bisect
                        p0 = kolejne[bisect.bisect_right(kolejne, adr) - 1]   # poczatek funkcji zawierajacej miejsce
                        wew = [x for x in wpisy if x is not None and p0 <= x < koniec[p0]]
                        if wew and wpisy[0] is not None and p0 <= wpisy[0] < koniec[p0]:
                            w['klasa'], w['tablica'] = 'TABLICA-SKOKOW', symbol_danych(bz + disp)
                        else:
                            w['klasa'], w['zrodlo'] = 'WSKAZNIK', symbol_danych(bz + disp)
                    else:
                        w['klasa'] = 'WSKAZNIK'
                        w['zrodlo'] = symbol_danych(bz + disp) if bz is not None else f'pamiec {mm[0]} (baza nieustalona)'
                else:
                    w['klasa'] = 'NIEZNANE'
            else:
                w['klasa'] = 'WSKAZNIK'
                mm = re.match(r'(\S*)\((%\w+)\)$', op)
                bz = baza_z_movabs(L, i, mm[2][1:]) if mm else None
                disp = (int(mm[1], 16) if mm and mm[1].startswith('0x') else 0)
                w['zrodlo'] = symbol_danych(bz + disp) if bz is not None else f'pamiec {op} (baza nieustalona)'
            miejsca.append(w)

    # Funkcje o pobranym adresie (nadmierna aproksymacja)
    pobrane = {}
    for _n, a, off, rozm in sek:
        for k in range(0, rozm - 7, 8):
            v = int.from_bytes(raw[off + k:off + k + 8], 'little')
            if v in po_adresie:
                pobrane.setdefault(po_adresie[v], set()).add(f'dane {symbol_danych(a + k)}')
    for f, L in instr.items():
        for i, (_adr, t) in enumerate(L):
            m = re.match(r'movabs\s+\$0x([0-9a-f]+),%(\w+)$', t)
            if not m or int(m[1], 16) not in po_adresie:
                continue
            reg, uzyte = m[2], False
            for _a2, t2 in L[i + 1:i + 40]:
                if re.match(r'(?:notrack\s+)?(call|jmp)\s+\*', t2) or re.match(r'call\s', t2):
                    uzyte = bool(re.match(r'(?:notrack\s+)?(call|jmp)\s+\*%' + reg + r'$', t2))
                    break
            if not uzyte:
                pobrane.setdefault(po_adresie[int(m[1], 16)], set()).add(f'kod {f}')
    # krawedzie jak w grafie glownym (bezposrednie + movabs)
    krawedzie = {f: set() for f in instr}
    for f, L in instr.items():
        for _a, t in L:
            if m := re.match(r'(call|jmp)\s+[0-9a-f]+ <([^>+]+)>$', t):
                if m[2] != f:
                    krawedzie[f].add(m[2])
            elif m := re.match(r'movabs\s+\$0x([0-9a-f]+),', t):
                if int(m[1], 16) in po_adresie and po_adresie[int(m[1], 16)] != f:
                    krawedzie[f].add(po_adresie[int(m[1], 16)])
    odciete = set(G.ODCIETE)

    def zakazane_z(start):
        rodzic, kol = {start: None}, deque([start])
        while kol:
            x = kol.popleft()
            if x in odciete and x != start:
                continue
            for y in krawedzie.get(x, ()):
                if y not in rodzic:
                    rodzic[y] = x
                    kol.append(y)
        traf = {}
        for y in rodzic:
            if any(re.search(z, y) for z in ZAKAZANE):
                s, c = [], y
                while c is not None:
                    s.append(c)
                    c = rodzic[c]
                traf[y] = list(reversed(s))
        return traf

    ryzykowne = {}
    for f in sorted(pobrane):
        t = zakazane_z(f)
        if t:
            ryzykowne[f] = {'pobrany_w': sorted(pobrane[f])[:6], 'zakazane': {k: v for k, v in sorted(t.items())[:8]},
                            'liczba_zakazanych': len(t)}
    podsum = {}
    for w in miejsca:
        podsum[w['klasa']] = podsum.get(w['klasa'], 0) + 1
    zrodla = {}
    for w in miejsca:
        if w['klasa'] in ('WSKAZNIK', 'NIEZNANE'):
            zrodla.setdefault(w.get('zrodlo', '?'), []).append(f"{w['funkcja']} @{w['adres']}")
    wynik = {'elf': elf, 'miejsc': len(miejsca), 'funkcji_z_miejscami': len({w['funkcja'] for w in miejsca}),
             'klasy': podsum, 'zrodla_wskaznikow': zrodla, 'funkcje_o_pobranym_adresie': len(pobrane),
             'pobrane_osiagajace_zakazane': ryzykowne, 'miejsca': miejsca}
    json.dump(wynik, open(wyj, 'w'), indent=1, ensure_ascii=False)
    print(json.dumps({k: wynik[k] for k in ('miejsc', 'funkcji_z_miejscami', 'klasy', 'funkcje_o_pobranym_adresie')}))
    print('ZRODLA WSKAZNIKOW / NIEZNANE:')
    for z, l in sorted(zrodla.items(), key=lambda x: -len(x[1])):
        print(f'  {len(l):3d}  {z[:90]}   np. {l[0][:80]}')
    print('FUNKCJE O POBRANYM ADRESIE OSIAGAJACE UJSCIA ZAKAZANE:', len(ryzykowne))
    return 0


if __name__ == '__main__':
    sys.exit(main())
