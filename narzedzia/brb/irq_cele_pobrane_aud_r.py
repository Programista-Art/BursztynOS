#!/usr/bin/env python3
"""Faza 6-S.5a-AUD-R: ograniczony przeglad celow PRIORYTETOWYCH nierozwiazanych wywolan posrednich osiagalnych z IRQ.

Pytanie: czy ktorakolwiek funkcja z kategorii SHM / PMM / mapowania dolnej polowy / niszczenia przestrzeni MOZE byc celem
wywolania posredniego (44 WSKAZNIK + 32 NIEZNANE z przegladu AUD)? Warunek konieczny: adres funkcji jest POBIERANY
(materializowany) - w kodzie jako stala natychmiastowa / adres RIP-wzgledny (lea/mov/movabs/push, NIE bezposrednie
call/jmp) albo w danych statycznych (8- lub 4-bajtowa wartosc rowna poczatkowi funkcji w sekcji alokowanej innej niz kod).
Model kodu jadra: -mcmodel=large - wywolanie bezposrednie to `movabs $f,%REG; call *%REG`. ABI SysV: kazde `call`
niszczy rejestry ulotne (rax, rcx, rdx, rsi, rdi, r8-r11) - skan konczy sie na nim; instrukcje nop* nie sa uzyciem. Materializacja w rejestrze
NIE jest pobraniem adresu, jesli w calej funkcji KAZDE inne wystapienie REG (z podrejestrami %eXX/%XX/%Xl, analiza
niezalezna od przeplywu - nadzbior) jest celem `call *%REG` / `jmp *%REG` albo nowa definicja REG (REG jako ostatni
operand mov/movabs/lea/xor/pop). Kazde inne uzycie (zapis do pamieci, argument, push, porownanie) = UCIECZKA adresu.
Funkcja, ktorej adres nie jest pobierany nigdzie, nie moze byc celem zadnego wywolania posredniego - przy zalozeniach:
  Z1  brak arytmetyki tworzacej adres kodu z innego adresu (baza + przesuniecie) poza tablicami skokow switch
      (te sa wewnatrzfunkcyjne i nie wychodza poza funkcje);
  Z2  brak generowania kodu w czasie dzialania i brak adresow kodu pochodzacych spoza obrazu (moduly / Ring 3 nie
      wywoluja kodu jadra posrednio - brama systemowa jest jedynym wejsciem);
  Z3  objdump (binutils x86_64) dekoduje caly .text poprawnie (sprawdzane: liczba funkcji z rozmiarem w nm == liczba
      naglowkow funkcji w objdump).
Wynik NIE rozwiazuje 44 + 32 miejsc (pozostaja WSKAZNIK / NIEZNANE dla celow spoza kategorii); zawęza tylko zbior
mozliwych celow priorytetowych. Cel z pobranym adresem = UNKNOWN (wymaga recznego przegladu miejsc pobrania).
Uzycie: irq_cele_pobrane_aud_r.py ELF PRZEGLAD.json WYJSCIE.json
"""
import json
import re
import struct
import subprocess
import sys
import pathlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import inspekcja_ist_6s5a as I  # noqa: E402

KATEGORIE = {
    'SHM': re.compile(r'(?i)shm'),
    'PMM': re.compile(r'^(ZaalokujRamk|ZwolnijRamk|ZaalokujCiagleRamki|ZwolnijCiagleRamki|OdblokujRamk|OdblokujZakres|'
                      r'ZabezpieczRamk|ZarezerwujRamk|(\(anonymous namespace\)::)?(ustaw_ramke|zarezerwuj_ramke|zwolnij_ramke))'),
    'DOLNA-POLOWA': re.compile(r'(?i)(^|::)(vmm\w*mapuj|mapuj_|odmapuj|\w*_mapuj|mapuj\w*proces|vmmmapuj)'),
    'NISZCZENIE': re.compile(r'(?i)(^|::)(zniszcz|vmm\w*zniszcz)'),
}
RE_FUNKCJA = re.compile(r'^([0-9a-f]+) <(.+)>:$')
RE_INS = re.compile(r'^\s*([0-9a-f]+):\s+(\S+)\s*(.*)$')
RE_HEX = re.compile(r'0x([0-9a-f]+)')
RODZINY = {}
for _r in ('ax', 'bx', 'cx', 'dx', 'si', 'di', 'bp', 'sp'):
    RODZINY['r' + _r] = {'r' + _r, 'e' + _r, _r, _r[0] + 'l' if _r[1] == 'x' else _r + 'l'}
for _n in range(8, 16):
    RODZINY[f'r{_n}'] = {f'r{_n}', f'r{_n}d', f'r{_n}w', f'r{_n}b'}
DEFINICJE = ('mov', 'movabs', 'lea', 'pop', 'xor', 'movq', 'movl')
ULOTNE = {'rax', 'rcx', 'rdx', 'rsi', 'rdi', 'r8', 'r9', 'r10', 'r11'}   # ABI SysV x86-64: niszczone przez call


def operandy(ops):
    ops = ops.split('#', 1)[0].split('<', 1)[0].strip()
    wyn, gl, b = [], 0, ''
    for c in ops:
        if c == '(':
            gl += 1
        elif c == ')':
            gl -= 1
        if c == ',' and gl == 0:
            wyn.append(b.strip())
            b = ''
        else:
            b += c
    if b.strip():
        wyn.append(b.strip())
    return wyn


def ucieczka(instr, rej, start):
    """instr: [(adres, mnemonik, operandy)] funkcji; rej: rejestr 64-bit z movabs na pozycji start.
    Skan w przod do nowej definicji REG; jesli w tym obszarze jest skok (warunkowy / bezwarunkowy) pod adres < movabs
    (petla), skan CALEJ funkcji bez przeplywu (konserwatywnie). Zwraca opis pierwszego uzycia innego niz cel
    call/jmp albo None."""
    rodz = RODZINY.get(rej, {rej})
    wz = re.compile(r'%(' + '|'.join(sorted(rodz, key=len, reverse=True)) + r')\b')
    a0 = int(instr[start][0], 16)

    def definicja(mn, ops):
        op = operandy(ops)
        return (mn.split('.')[0] in DEFINICJE and len(op) == 2 and re.fullmatch(r'%(' + '|'.join(rodz) + ')', op[1])
                and not wz.search(op[0])) or (mn == 'pop' and len(op) == 1 and wz.search(ops))
    zakres = []
    petla = False
    for i in range(start + 1, len(instr)):
        ad, mn, ops = instr[i]
        if wz.search(ops) and definicja(mn, ops):
            break
        zakres.append(i)
        if mn.startswith('call') and rej in ULOTNE:
            break                                      # call (takze call *%REG) niszczy rejestr ulotny
        mj = re.match(r'([0-9a-f]+)\b', ops.strip())
        if mn.startswith('j') and mj and int(mj[1], 16) < a0:
            petla = True
    if petla:
        zakres = [i for i in range(len(instr)) if i != start]
    for i in zakres:
        ad, mn, ops = instr[i]
        if not wz.search(ops) or mn.startswith('nop'):
            continue
        op = operandy(ops)
        if mn.startswith(('call', 'jmp', 'notrack')) and ops.strip() in (f'*%{rej}',):
            continue
        if mn.split('.')[0] in DEFINICJE and len(op) == 2 and re.fullmatch(r'%(' + '|'.join(rodz) + ')', op[1]) and \
                not wz.search(op[0]):
            continue                                   # nowa definicja (rejestr tylko jako cel)
        if mn == 'pop' and len(op) == 1:
            continue
        return f'{ad} {mn} {ops}'[:120]
    return None


def kategorie(nazwa):
    return [k for k, r in KATEGORIE.items() if r.search(nazwa)]


def sekcje(elf):
    out = subprocess.run(['x86_64-linux-gnu-readelf', '-SW', elf], capture_output=True, text=True, check=True).stdout
    w = []
    for l in out.splitlines():
        m = re.match(r'\s*\[\s*\d+\]\s+(\S+)\s+(\S+)\s+([0-9a-f]+)\s+([0-9a-f]+)\s+([0-9a-f]+)\s+\S+\s+(\S*)', l)
        if m and m[2] == 'PROGBITS' and 'A' in m[6] and 'X' not in m[6]:
            w.append((m[1], int(m[3], 16), int(m[4], 16), int(m[5], 16)))
    return w


def main():
    elf, przeglad, wyj = sys.argv[1:4]
    if pathlib.Path(wyj).exists():
        raise SystemExit(f'odmowa: {wyj} istnieje')
    nm = I.parsuj_nm(subprocess.run(['x86_64-linux-gnu-nm', '-C', '-S', elf], capture_output=True, text=True, check=True).stdout)
    funkcje = [(a, r, n) for a, r, t, n in nm if t in 'tTwW' and r]
    cele = {}
    for a, r, n in funkcje:
        k = kategorie(n)
        if k:
            cele.setdefault(a, []).append((n, k))
    adresy = set(cele)
    pobrania = {a: [] for a in adresy}
    naglowki = 0
    biezaca = None
    instr = []
    calkowite = {}

    def zamknij():
        for i, (ad, mn, ops) in enumerate(instr):
            if mn.startswith(('call', 'jmp', 'j')) and not ops.startswith('*'):
                continue                                # bezposrednie wywolanie / skok wzgledny
            for h in RE_HEX.findall(ops.split('#', 1)[0].split('<', 1)[0]) + RE_HEX.findall(ops.split('#', 1)[1] if '#' in ops else ''):
                v = int(h, 16)
                if v not in adresy:
                    continue
                m2 = re.fullmatch(r'\$0x[0-9a-f]+,%(r\w+)', ops.split('#', 1)[0].strip()) if mn == 'movabs' else None
                if m2:
                    u = ucieczka(instr, m2[1], i)
                    if u is None:
                        calkowite[v] = calkowite.get(v, 0) + 1
                        continue
                    pobrania[v].append({'funkcja': biezaca, 'adres': ad, 'instr': f'{mn} {ops}'[:120], 'ucieczka': u})
                else:
                    pobrania[v].append({'funkcja': biezaca, 'adres': ad, 'instr': f'{mn} {ops}'[:120]})
    p = subprocess.Popen(['x86_64-linux-gnu-objdump', '-d', '-C', '--no-show-raw-insn', '-j', '.text', elf],
                         stdout=subprocess.PIPE, text=True, bufsize=1 << 20)
    for l in p.stdout:
        l = l.rstrip('\n')
        m = RE_FUNKCJA.match(l)
        if m:
            zamknij()
            instr = []
            naglowki += 1
            biezaca = m[2]
            continue
        m = RE_INS.match(l)
        if m:
            instr.append((hex(int(m[1], 16)), m[2], m[3]))
    zamknij()
    if p.wait():
        raise SystemExit('objdump: blad')
    dane = {}
    with open(elf, 'rb') as f:
        for nazwa, va, off, rozm in sekcje(elf):
            f.seek(off)
            b = f.read(rozm)
            for i in range(0, len(b) - 3):
                v4 = struct.unpack_from('<I', b, i)[0]
                if v4 in adresy:
                    dane.setdefault(v4, []).append(f'{nazwa}+{i:#x} (4 B)')
                if i + 8 <= len(b):
                    v8 = struct.unpack_from('<Q', b, i)[0]
                    if v8 in adresy:
                        dane.setdefault(v8, []).append(f'{nazwa}+{i:#x} (8 B)')
    for a, l in dane.items():
        pobrania[a] += [{'dane': x} for x in l]
    prz = json.loads(pathlib.Path(przeglad).read_text())
    nier = [m for m in prz['miejsca'] if m.get('klasa_aud') in ('WSKAZNIK', 'NIEZNANE')]
    wyn = {'elf': elf, 'zalozenia': ['Z1', 'Z2', 'Z3'], 'funkcji_nm_z_rozmiarem': len(funkcje),
           'naglowkow_funkcji_objdump': naglowki, 'miejsca_nierozwiazane': {
               'WSKAZNIK': sum(1 for m in nier if m['klasa_aud'] == 'WSKAZNIK'),
               'NIEZNANE': sum(1 for m in nier if m['klasa_aud'] == 'NIEZNANE')}, 'cele': []}
    for a in sorted(cele):
        for n, k in cele[a]:
            wyn['cele'].append({'funkcja': n, 'adres': hex(a), 'kategorie': k, 'adres_pobrany': bool(pobrania[a]),
                                'pobrania': pobrania[a][:20], 'pobran': len(pobrania[a]),
                                'wywolan_bezposrednich_model_large': calkowite.get(a, 0),
                                'status': 'UNKNOWN (adres pobrany - mozliwy cel posredni)' if pobrania[a]
                                else 'WYKLUCZONY warunkowo (Z1-Z3: adres nigdzie nie pobierany)'})
    wyn['podsumowanie'] = {k: {'cele': sum(1 for c in wyn['cele'] if k in c['kategorie']),
                               'adres_pobrany': sorted({c['funkcja'] for c in wyn['cele'] if k in c['kategorie'] and c['adres_pobrany']})}
                           for k in KATEGORIE}
    with open(wyj, 'x', encoding='utf-8') as f:
        json.dump(wyn, f, indent=1, ensure_ascii=False)
    print(json.dumps({'naglowki': naglowki, 'funkcje': len(funkcje), 'miejsca': wyn['miejsca_nierozwiazane'],
                      'podsumowanie': wyn['podsumowanie']}, indent=1, ensure_ascii=False))


if __name__ == '__main__':
    main()
