#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V4: bramka granicy obrazu jadra (host, PRZED ISO / VM).

ROZMIAR PLIKU NIE JEST ROZMIAREM ZALADOWANEGO OBRAZU: granica liczona z naglowkow programu (PT_LOAD, p_vaddr + p_memsz,
z BSS), zaokraglona w gore do strony, oraz z symboli __kernel_start / __kernel_end z tablicy symboli ELF (parser wlasny,
bez nm). Limit NIE jest stala narzedzia: wyprowadzany ze zrodla kontraktu (jadro/mm/pamiec.h):
    KERNEL_MAX_END_ALLOWED = RING3_BASE - KERNEL_RING3_GUARD_MIN
i krzyzowo sprawdzany z static_assert(KERNEL_MAX_END_ALLOWED == ...) w tym samym pliku (rozbieznosc = blad wejscia).

Warunki PASS (wszystkie):
  - ELF64 LE x86-64, naglowki programu i sekcji w granicach pliku, PT_LOAD: p_filesz <= p_memsz, brak przepelnienia
    p_vaddr + p_memsz i p_offset + p_filesz, zakres pliku w granicach, segmenty rozlaczne, co najmniej jeden PT_LOAD;
  - dokladnie jedna definicja __kernel_start i __kernel_end (brak / konflikt = FAIL);
  - __kernel_start == najnizszy p_vaddr PT_LOAD; __kernel_end wyrownany do strony;
  - __kernel_end >= koniec zaladowanego obrazu zaokraglony do strony (symbol obejmuje caly obraz);
  - koniec obrazu (max z __kernel_end i zaokraglonego konca PT_LOAD) <= KERNEL_MAX_END_ALLOWED.
Kody: 0 PASS, 1 FAIL (obraz narusza kontrakt), 2 BLAD WEJSCIA (zrodlo kontraktu / ELF zniekształcony).
Uzycie: granica_obrazu_kvm3v4.py ELF --pamiec-h jadro/mm/pamiec.h [--wyjscie W.json]
"""
import argparse
import hashlib
import json
import pathlib
import re
import struct
import sys

STRONA = 0x1000
U64 = 1 << 64
PT_LOAD = 1
SHT_SYMTAB = 2
SHN_UNDEF = 0
WERSJA = 'granica-kvm3v4-1'


class BladWejscia(Exception):
    """Zrodlo kontraktu albo ELF niepoprawny - bramka nie moze orzec (kod 2, nigdy PASS)."""


def _stala(tekst, nazwa):
    m = re.findall(r'inline\s+constexpr\s+uint64_t\s+' + nazwa + r'\s*=\s*([^;]+);', tekst)
    if len(m) != 1:
        raise BladWejscia(f'pamiec.h: {nazwa} zdefiniowane {len(m)} razy (oczekiwano 1)')
    return m[0].strip()


def _liczba(wyr, nazwa):
    m = re.fullmatch(r'0[xX]([0-9a-fA-F]+)(?:ULL|ull|UL|ul|U|u)?', wyr)
    if not m:
        raise BladWejscia(f'pamiec.h: {nazwa} = {wyr!r} nie jest literalem szesnastkowym')
    return int(m[1], 16)


def limit_ze_zrodla(sciezka):
    """KERNEL_MAX_END_ALLOWED wyprowadzony z definicji i potwierdzony static_assert (jedyne zrodlo prawdy)."""
    t = pathlib.Path(sciezka).read_text(encoding='utf-8')
    baza = _liczba(_stala(t, 'RING3_BASE'), 'RING3_BASE')
    straz = _liczba(_stala(t, 'KERNEL_RING3_GUARD_MIN'), 'KERNEL_RING3_GUARD_MIN')
    wyr = re.sub(r'\s+', ' ', _stala(t, 'KERNEL_MAX_END_ALLOWED'))
    if wyr != 'RING3_BASE - KERNEL_RING3_GUARD_MIN':
        raise BladWejscia(f'pamiec.h: KERNEL_MAX_END_ALLOWED = {wyr!r} (oczekiwano RING3_BASE - KERNEL_RING3_GUARD_MIN)')
    if straz == 0 or straz >= baza:
        raise BladWejscia('pamiec.h: KERNEL_RING3_GUARD_MIN poza zakresem')
    limit = baza - straz
    sa = re.findall(r'static_assert\s*\(\s*KERNEL_MAX_END_ALLOWED\s*==\s*(0[xX][0-9a-fA-F]+)(?:ULL|ull|UL|ul|U|u)?\s*,', t)
    if len(sa) != 1 or int(sa[0], 16) != limit:
        raise BladWejscia(f'pamiec.h: static_assert KERNEL_MAX_END_ALLOWED {sa} niezgodny z wyprowadzonym {limit:#x}')
    return {'limit': limit, 'RING3_BASE': baza, 'KERNEL_RING3_GUARD_MIN': straz,
            'zrodlo_sha256': hashlib.sha256(t.encode('utf-8')).hexdigest()}


def _wytnij(b, off, n, co):
    if off < 0 or n < 0 or off + n > len(b):
        raise BladWejscia(f'ELF: {co} poza plikiem ({off:#x}+{n:#x} > {len(b):#x})')
    return b[off:off + n]


def parsuj_elf(b):
    """Zwraca (lista PT_LOAD, slownik symbol -> lista wartosci zdefiniowanych). Wszystkie odczyty ograniczone."""
    h = _wytnij(b, 0, 64, 'naglowek')
    if h[:4] != b'\x7fELF' or h[4] != 2 or h[5] != 1:
        raise BladWejscia('ELF: wymagany ELF64 little-endian')
    (e_type, e_machine, _, _, e_phoff, e_shoff, _, _, e_phentsize, e_phnum, e_shentsize, e_shnum,
     _) = struct.unpack_from('<HHIQQQIHHHHHH', h, 16)
    if e_machine != 62:
        raise BladWejscia(f'ELF: maszyna {e_machine} != x86-64 (62)')
    if e_phnum == 0 or e_phentsize != 56:
        raise BladWejscia('ELF: brak / zly rozmiar naglowkow programu')
    ph = _wytnij(b, e_phoff, e_phnum * 56, 'naglowki programu')
    ladowane = []
    for i in range(e_phnum):
        p_type, _, p_offset, p_vaddr, _, p_filesz, p_memsz, _ = struct.unpack_from('<IIQQQQQQ', ph, 56 * i)
        if p_type != PT_LOAD:
            continue
        if p_filesz > p_memsz:
            raise BladWejscia(f'ELF: PT_LOAD[{i}] p_filesz {p_filesz:#x} > p_memsz {p_memsz:#x}')
        if p_vaddr + p_memsz >= U64 or p_offset + p_filesz >= U64:
            raise BladWejscia(f'ELF: PT_LOAD[{i}] przepelnienie zakresu')
        if p_offset + p_filesz > len(b):
            raise BladWejscia(f'ELF: PT_LOAD[{i}] zakres pliku poza plikiem')
        if p_memsz:
            ladowane.append({'indeks': i, 'vaddr': p_vaddr, 'memsz': p_memsz, 'filesz': p_filesz, 'koniec': p_vaddr + p_memsz})
    if not ladowane:
        raise BladWejscia('ELF: brak niepustego PT_LOAD')
    s = sorted(ladowane, key=lambda x: x['vaddr'])
    for a, c in zip(s, s[1:]):
        if c['vaddr'] < a['koniec']:
            raise BladWejscia(f'ELF: PT_LOAD[{a["indeks"]}] i PT_LOAD[{c["indeks"]}] nachodza na siebie')
    symbole = {}
    if e_shnum:
        if e_shentsize != 64:
            raise BladWejscia('ELF: zly rozmiar naglowka sekcji')
        sh = _wytnij(b, e_shoff, e_shnum * 64, 'naglowki sekcji')
        sek = [struct.unpack_from('<IIQQQQIIQQ', sh, 64 * i) for i in range(e_shnum)]
        for (_, typ, _, _, off, size, link, _, _, entsize) in sek:
            if typ != SHT_SYMTAB:
                continue
            if entsize != 24 or size % 24 or link >= e_shnum:
                raise BladWejscia('ELF: .symtab zniekształcona')
            tab = _wytnij(b, off, size, '.symtab')
            st = sek[link]
            strt = _wytnij(b, st[4], st[5], '.strtab')
            for j in range(size // 24):
                st_name, _, _, st_shndx, st_value, _ = struct.unpack_from('<IBBHQQ', tab, 24 * j)
                if st_name >= len(strt):
                    raise BladWejscia('ELF: nazwa symbolu poza .strtab')
                koniec = strt.find(b'\0', st_name)
                if koniec < 0:
                    raise BladWejscia('ELF: nazwa symbolu bez terminatora')
                n = strt[st_name:koniec].decode('latin-1')
                if n in ('__kernel_start', '__kernel_end') and st_shndx != SHN_UNDEF:
                    symbole.setdefault(n, []).append(st_value)
    return s, symbole


def sprawdz(elf_bajty, kontrakt):
    """Werdykt bramki dla obrazu (bajty ELF) wobec kontraktu z limit_ze_zrodla. Zwraca slownik (werdykt PASS/FAIL)."""
    limit = kontrakt['limit']
    ladowane, sym = parsuj_elf(elf_bajty)
    pocz = min(x['vaddr'] for x in ladowane)
    koniec_ladowany = max(x['koniec'] for x in ladowane)
    koniec_strony = -(-koniec_ladowany // STRONA) * STRONA
    if koniec_strony >= U64:
        raise BladWejscia('ELF: przepelnienie przy zaokraglaniu konca obrazu')
    pr = []
    ks, ke = sym.get('__kernel_start', []), sym.get('__kernel_end', [])
    for n, v in (('__kernel_start', ks), ('__kernel_end', ke)):
        if len(v) == 0:
            pr.append(f'brak symbolu {n}')
        elif len(set(v)) > 1 or len(v) > 1:
            pr.append(f'konfliktowe definicje {n}: {[hex(x) for x in v]}')
    kstart = ks[0] if len(ks) == 1 else None
    kend = ke[0] if len(ke) == 1 else None
    if kstart is not None and kstart != pocz:
        pr.append(f'__kernel_start {kstart:#x} != najnizszy p_vaddr PT_LOAD {pocz:#x}')
    if kend is not None:
        if kend % STRONA:
            pr.append(f'__kernel_end {kend:#x} niewyrownany do strony')
        if kend < koniec_strony:
            pr.append(f'__kernel_end {kend:#x} < koniec zaladowanego obrazu {koniec_strony:#x} (p_memsz, z BSS)')
    efektywny = max(koniec_strony, kend if kend is not None else 0)
    if efektywny > limit:
        pr.append(f'obraz konczy sie na {efektywny:#x} > KERNEL_MAX_END_ALLOWED {limit:#x} '
                  f'(przekroczenie {efektywny - limit:#x} B)')
    return {'werdykt': 'FAIL' if pr else 'PASS', 'problemy': pr, 'limit': hex(limit),
            '__kernel_start': hex(kstart) if kstart is not None else None,
            '__kernel_end': hex(kend) if kend is not None else None,
            'koniec_pt_load': hex(koniec_ladowany), 'koniec_pt_load_strony': hex(koniec_strony),
            'koniec_efektywny': hex(efektywny), 'margines_b': limit - efektywny,
            'rozmiar_pliku': len(elf_bajty),
            'pt_load': [{k: (hex(v) if k != 'indeks' else v) for k, v in x.items()} for x in ladowane]}


def main(argv=None):
    a = argparse.ArgumentParser()
    a.add_argument('elf')
    a.add_argument('--pamiec-h', required=True)
    a.add_argument('--wyjscie')
    o = a.parse_args(argv)
    w = {'narzedzie': WERSJA, 'elf': o.elf}
    try:
        k = limit_ze_zrodla(o.pamiec_h)
        b = pathlib.Path(o.elf).read_bytes()
        w['elf_sha256'] = hashlib.sha256(b).hexdigest()
        w['kontrakt'] = {'zrodlo': o.pamiec_h, 'zrodlo_sha256': k['zrodlo_sha256'], 'RING3_BASE': hex(k['RING3_BASE']),
                         'KERNEL_RING3_GUARD_MIN': hex(k['KERNEL_RING3_GUARD_MIN'])}
        w.update(sprawdz(b, k))
        kod = 0 if w['werdykt'] == 'PASS' else 1
    except (BladWejscia, OSError, UnicodeDecodeError, struct.error) as e:
        w.update(werdykt='BLAD-WEJSCIA', problemy=[f'{type(e).__name__}: {e}'])
        kod = 2
    w['kod_wyjscia'] = kod
    t = json.dumps(w, indent=1, ensure_ascii=False)
    if o.wyjscie:
        pathlib.Path(o.wyjscie).write_text(t + '\n')
    print(t)
    return kod


if __name__ == '__main__':
    sys.exit(main())
