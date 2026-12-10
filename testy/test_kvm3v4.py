#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V4: testy relokacji magazynu zdarzen (format 4), bramki granicy obrazu i kodu wyjscia adaptera.

Deterministyczne, bez QEMU/KVM/TCG (atrapy QMP, Popen i blokady QEMU).
  G*  bramka granicy obrazu (granica_obrazu_kvm3v4): limit wyprowadzony z pamiec.h, syntetyczne ELF (koniec dokladnie
      na limicie, +1 bajt, +1 strona, wzrost BSS, mylacy rozmiar pliku, brak / konflikt symboli, znieksztalcony PT_LOAD,
      przepelnienie), kody CLI;
  D*  deskryptor + magazyn poza obrazem: walidacja przed odczytem (migawka.magazyn_v4), zbieranie migawki, niezalezne
      przejscie tablic (obecnosc, supervisor, RW, NX, PA), wlasnosc PMM, para migawek, przebieg koncowy;
  U*  uklad: wykrywanie formatu 4, pola deskryptora zgodne z naglowkiem (static_assert offsetof);
  K*  adapter: kod procesu == kod_wyjscia JSON na kazdej sciezce (odmowa, bramka zasobow, KVM nieaktywne, rozruch
      nieudany, limit rozruchu, brak punktow, QEMU kod 0, wyjatek, przerwanie, blad finalizacji, wyjatek globalny).
Uzycie: test_kvm3v4.py KATALOG_ROBOCZY [KATALOG_MODULOW]
"""
import contextlib
import copy
import io
import json
import os
import pathlib
import re
import struct
import sys
import types

KORZEN = pathlib.Path(__file__).resolve().parents[1]
MODULY = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else KORZEN / 'narzedzia/brb')
sys.path.insert(0, str(MODULY))
sys.path.insert(1, str(KORZEN / 'testy'))
import migawka_6s5a as M  # noqa: E402
import atrybucja_tablic_6s5a as T  # noqa: E402
import sesja_kvm3_6s5a as S  # noqa: E402
import uklad_jadra_kvm3 as UK  # noqa: E402
import granica_obrazu_kvm3v4 as GR  # noqa: E402
import audyt_tablic as A  # noqa: E402
import uruchom_ovmf as U  # noqa: E402
import sesja_6s4 as S4  # noqa: E402
import fikstura_kvm3 as F  # noqa: E402

sys.path.insert(0, str(MODULY))
_obce = [n for n, m in (('M', M), ('T', T), ('S', S), ('UK', UK), ('GR', GR), ('A', A))
         if pathlib.Path(m.__file__).resolve().parent != MODULY.resolve()]
if _obce:
    print(f'BLAD-INFRASTRUKTURY: moduly spoza KATALOG_MODULOW: {_obce}')
    sys.exit(3)

ROB = pathlib.Path(sys.argv[1])
ROB.mkdir(parents=True, exist_ok=False)
ok = fail = 0


def _wyjatek(typ, e, tb):
    import traceback
    miejsce = traceback.extract_tb(tb)[-1] if tb else None
    print(f'FAIL wyjatek {typ.__name__}: {e} @ {miejsce.filename.rsplit("/", 1)[-1] if miejsce else "?"}:{miejsce.lineno if miejsce else "?"}')
    print(f'[6S5A-KVM3V4] ok={ok} fail={fail + 1}')
    sys.stdout.flush()
    os._exit(1)


sys.excepthook = _wyjatek


def sprawdz(w, opis):
    global ok, fail
    if w:
        ok += 1
    else:
        fail += 1
        print(f'FAIL {opis}')


def cichy(fn, *a, **kw):
    out = io.StringIO()
    try:
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
            r = fn(*a, **kw)
    except SystemExit as e:
        r = e.code
    return r, out.getvalue()


def bezpiecznie(fn):
    try:
        return fn()
    except Exception as e:  # noqa: BLE001
        return f'wyjatek {type(e).__name__}: {e}'


# ======================================================================== G*: bramka granicy obrazu
PAMIEC_H = KORZEN / 'jadro/mm/pamiec.h'
KONTR = GR.limit_ze_zrodla(PAMIEC_H)
LIM = KONTR['limit']
sprawdz(LIM == 0xE00000 and KONTR['RING3_BASE'] == 0x1000000 and KONTR['KERNEL_RING3_GUARD_MIN'] == 0x200000,
        f'G0 limit wyprowadzony ze zrodla kontraktu: {LIM:#x}')
sprawdz(not re.search(r'0x0*E00000', (MODULY / 'granica_obrazu_kvm3v4.py').read_text(), re.I),
        'G0b narzedzie nie zawiera wpisanej stalej limitu (jedynym zrodlem jest pamiec.h)')


def elf(segmenty, symbole, maszyna=62, ogon=b'', phnum=None, phoff=None):
    """Minimalny ELF64: segmenty = [(vaddr, filesz, memsz[, offset])], symbole = [(nazwa, wartosc[, shndx])]."""
    nag = 64
    ph = 64
    dane_off = ph + 56 * len(segmenty)
    maks_f = max([s[1] for s in segmenty] + [0])
    dane = bytes(maks_f)
    strtab = b'\0'
    syms = bytes(24)
    for s in symbole:
        n, v = s[0], s[1]
        shndx = s[2] if len(s) > 2 else 1
        syms += struct.pack('<IBBHQQ', len(strtab), 0x10, 0, shndx, v, 0)
        strtab += n.encode() + b'\0'
    sym_off = dane_off + len(dane)
    str_off = sym_off + len(syms)
    sh_off = str_off + len(strtab)
    sh_off += (8 - sh_off % 8) % 8
    b = bytearray(b'\x7fELF' + bytes([2, 1, 1]) + bytes(9))
    b += struct.pack('<HHIQQQIHHHHHH', 2, maszyna, 1, 0x100000, phoff if phoff is not None else ph, sh_off, 0, nag, 56,
                     len(segmenty) if phnum is None else phnum, 64, 3, 0)
    for s in segmenty:
        vaddr, fs, ms = s[0], s[1], s[2]
        off = s[3] if len(s) > 3 else dane_off
        b += struct.pack('<IIQQQQQQ', 1, 6, off, vaddr, vaddr, fs, ms, 0x1000)
    b += dane + syms + strtab
    b += bytes(sh_off - len(b))
    b += bytes(64)
    b += struct.pack('<IIQQQQIIQQ', 0, 2, 0, 0, sym_off, len(syms), 2, 1, 8, 24)
    b += struct.pack('<IIQQQQIIQQ', 0, 3, 0, 0, str_off, len(strtab), 0, 0, 1, 0)
    return bytes(b) + ogon


def sym(start=0x100000, end=None):
    return [('__kernel_start', start), ('__kernel_end', end)]


def wer(b):
    try:
        return GR.sprawdz(b, KONTR)['werdykt']
    except GR.BladWejscia:
        return 'BLAD-WEJSCIA'


ROZ = LIM - 0x100000
sprawdz(wer(elf([(0x100000, 0x100, ROZ)], sym(end=LIM))) == 'PASS' and
        GR.sprawdz(elf([(0x100000, 0x100, ROZ)], sym(end=LIM)), KONTR)['margines_b'] == 0,
        'G1 obraz konczy sie dokladnie na KERNEL_MAX_END_ALLOWED -> PASS, margines 0')
sprawdz(wer(elf([(0x100000, 0x100, ROZ + 1)], sym(end=LIM + 0x1000))) == 'FAIL', 'G2 +1 bajt (p_memsz) -> FAIL')
sprawdz(wer(elf([(0x100000, 0x100, ROZ + 1)], sym(end=LIM))) == 'FAIL',
        'G2b +1 bajt przy nieaktualnym __kernel_end == limit -> FAIL (symbol nie obejmuje obrazu)')
sprawdz(wer(elf([(0x100000, 0x100, 0x300000)], sym(end=0x200000))) == 'FAIL',
        'G2c __kernel_end ponizej konca PT_LOAD (oba ponizej limitu) -> FAIL (symbol nie obejmuje obrazu)')
sprawdz(wer(elf([(0x100000, 0x100, ROZ + 0x1000)], sym(end=LIM + 0x1000))) == 'FAIL', 'G3 +1 strona -> FAIL')
sprawdz(wer(elf([(0x100000, 0x100, 0x1000), (0x200000, 0x2000, LIM - 0x200000 + 0x5000)], sym(end=LIM + 0x5000))) == 'FAIL',
        'G4 wzrost BSS (p_memsz >> p_filesz drugiego PT_LOAD) -> FAIL')
maly = elf([(0x100000, 0x10, ROZ + 0x50000)], sym(end=LIM + 0x50000))
sprawdz(len(maly) < 4096 and wer(maly) == 'FAIL', f'G5 mylacy rozmiar pliku: {len(maly)} B pliku, obraz poza limitem -> FAIL')
duzy = elf([(0x100000, 0x100, 0x200000)], sym(end=0x300000), ogon=bytes(LIM + 0x100000))
sprawdz(len(duzy) > LIM and wer(duzy) == 'PASS', 'G5b plik wiekszy niz limit, zaladowany obraz maly -> PASS')
sprawdz(wer(elf([(0x100000, 0x100, 0x1000)], [('__kernel_start', 0x100000)])) == 'FAIL', 'G6 brak __kernel_end -> FAIL')
sprawdz(wer(elf([(0x100000, 0x100, 0x1000)], [('__kernel_end', 0x101000)])) == 'FAIL', 'G6b brak __kernel_start -> FAIL')
sprawdz(wer(elf([(0x100000, 0x100, 0x1000)], sym(end=0x101000) + [('__kernel_end', 0x200000)])) == 'FAIL',
        'G6c konfliktowe definicje __kernel_end -> FAIL')
sprawdz(wer(elf([(0x100000, 0x100, 0x1000)], [('__kernel_start', 0x100000), ('__kernel_end', 0x101000, 0)])) == 'FAIL',
        'G6d __kernel_end niezdefiniowany (SHN_UNDEF) = brak -> FAIL')
sprawdz(wer(elf([(0x100000, 0x100, 0x1000)], sym(start=0x101000, end=0x101000))) == 'FAIL',
        'G6e __kernel_start != najnizszy p_vaddr -> FAIL')
sprawdz(wer(elf([(0x100000, 0x100, 0x1000)], sym(end=0x101800))) == 'FAIL', 'G6f __kernel_end niewyrownany -> FAIL')
for opis, b in (('p_filesz > p_memsz', elf([(0x100000, 0x200, 0x100)], sym(end=0x101000))),
                ('zakres pliku poza plikiem', elf([(0x100000, 0x100, 0x1000, 0x10000000)], sym(end=0x101000))),
                ('segmenty nachodza', elf([(0x100000, 0x10, 0x2000), (0x101000, 0x10, 0x1000)], sym(end=0x102000))),
                ('brak PT_LOAD', elf([(0x100000, 0, 0)], sym(end=0x101000))),
                ('naglowki programu poza plikiem', elf([(0x100000, 0x10, 0x1000)], sym(end=0x101000), phoff=1 << 40)),
                ('maszyna != x86-64', elf([(0x100000, 0x10, 0x1000)], sym(end=0x101000), maszyna=3)),
                ('nie ELF', b'MZ' + bytes(200)), ('obciety naglowek', b'\x7fELF\x02\x01')):
    sprawdz(wer(b) == 'BLAD-WEJSCIA', f'G7 znieksztalcony ELF: {opis} -> BLAD-WEJSCIA (nigdy PASS)')
sprawdz(wer(elf([(0xFFFFFFFFFFFFF000, 0x10, 0x2000)], sym(start=0xFFFFFFFFFFFFF000, end=0x101000))) == 'BLAD-WEJSCIA',
        'G8 przepelnienie p_vaddr + p_memsz -> BLAD-WEJSCIA')
sprawdz(wer(elf([(0xFFFFFFFFFFFFF000, 0x10, 0xFFF)], sym(start=0xFFFFFFFFFFFFF000, end=0x101000))) == 'BLAD-WEJSCIA',
        'G8b przepelnienie przy zaokraglaniu do strony -> BLAD-WEJSCIA')
# limit z kontraktu zrodlowego: wartosc pochodna, rozbieznosci = blad wejscia
ph = PAMIEC_H.read_text()
for opis, zm in (('static_assert niezgodny', ph.replace('KERNEL_MAX_END_ALLOWED == 0x00E00000ULL', 'KERNEL_MAX_END_ALLOWED == 0x00F00000ULL')),
                 ('wyrazenie zmienione', ph.replace('= RING3_BASE - KERNEL_RING3_GUARD_MIN;', '= 0x00E00000ULL;')),
                 ('podwojna definicja', ph + '\ninline constexpr uint64_t RING3_BASE = 0x0000000002000000ULL;\n'),
                 ('brak definicji', ph.replace('KERNEL_RING3_GUARD_MIN     =', 'KERNEL_RING3_GUARD_MINX    ='))):
    p = ROB / f'pamiec-{len(opis)}-{opis[:4]}.h'
    p.write_text(zm)
    sprawdz(isinstance(bezpiecznie(lambda: GR.limit_ze_zrodla(p)), str), f'G9 zrodlo kontraktu: {opis} -> BladWejscia')
p = ROB / 'pamiec-straz3.h'
p.write_text(ph.replace('KERNEL_RING3_GUARD_MIN     = 0x0000000000200000ULL', 'KERNEL_RING3_GUARD_MIN     = 0x0000000000300000ULL')
             .replace('KERNEL_MAX_END_ALLOWED == 0x00E00000ULL', 'KERNEL_MAX_END_ALLOWED == 0x00D00000ULL'))
k3 = GR.limit_ze_zrodla(p)
sprawdz(k3['limit'] == 0xD00000 and GR.sprawdz(elf([(0x100000, 0x100, 0xC80000)], sym(end=0xD80000)), k3)['werdykt'] == 'FAIL',
        'G9b limit jest pochodna zrodla (wiekszy margines -> mniejszy limit -> FAIL)')
for opis, b, oczek in (('PASS', elf([(0x100000, 0x100, 0x1000)], sym(end=0x101000)), 0),
                       ('FAIL', elf([(0x100000, 0x100, ROZ + 1)], sym(end=LIM + 0x1000)), 1),
                       ('BLAD', b'nie elf', 2)):
    pe = ROB / f'g10-{opis}.elf'
    pe.write_bytes(b)
    kod, out = cichy(GR.main, [str(pe), '--pamiec-h', str(PAMIEC_H), '--wyjscie', str(ROB / f'g10-{opis}.json')])
    w = json.loads((ROB / f'g10-{opis}.json').read_text())
    sprawdz(kod == oczek and w['kod_wyjscia'] == kod and json.loads(out)['kod_wyjscia'] == kod,
            f'G10 CLI {opis}: kod procesu == kod_wyjscia JSON == {oczek}: {kod}')

# ======================================================================== D*: deskryptor + magazyn (format 4)
U4 = F.UKLAD_DIAG4
MR = 131072   # mapa_rozmiar ukladu fikstury: domena PMM 4 GiB (V5: obowiazkowa granica fizyczna)
N0 = F.Natywna(2, 2000, diagnostyczny=True, format_diag=4)
SWIAT = F.G.zbuduj(2, 2000, 'legalny')
PA4 = F.Natywna(swiat=SWIAT, diagnostyczny=True, format_diag=4).pa_magazynu
sprawdz(N0.u['diag']['format'] == 4 and N0.u['symbole']['g_diag6s5ar4_deskryptor'] == 0xE40000 and PA4 % 4096 == 0,
        f'D0 uklad diag v4 fikstury, magazyn pod {PA4:#x}')
g = F.EpokiGoscia(cr3=SWIAT[1]['baza'])
g.uzbroj()
g.zamknij(0, 'K0-baza')
GA = copy.deepcopy(g)
g.otworz(0)
for i in range(5):
    g.zapisz(1, 0x7B005000 + i * 0x1000)
g.zwolnij(0x7B005000)
g.zamknij(1, 'K1-A-B-zywe')
GB = copy.deepcopy(g)


def migawka4(gosc, numer, punkt, swiat=SWIAT, **nadpisz):
    n = F.Natywna(swiat=swiat, diagnostyczny=True, format_diag=4, magazyn4=lambda pa: gosc.obraz4(pa, **nadpisz))
    return M.zbierz_migawke(n.zrodlo(), n.u, n.dodatki(punkt=punkt, numer=numer)), n


MA, NA = migawka4(GA, 0, 'K0-baza')
MB, NB = migawka4(GB, 1, 'K1-A-B-zywe')
h = T.historia_epok(MA, MB)
sprawdz(h[2]['status'] == 'KOMPLETNA' and len(h[0]) == 7 and [z['numer'] for z in h[0]] == list(range(1, 8)) and
        h[2]['magazyn']['pa'] == hex(PA4) and not h[1], f'D1 para migawek v4: historia KOMPLETNA z magazynu poza obrazem {h[1]}')
sprawdz(MB['zrodla']['diag-magazyn']['kompletne'] and MB['zrodla']['diag-magazyn']['adres'] == PA4 and
        len(MB['obszary']['diag-magazyn']) == U4['rozmiar_magazynu'] and len(MB['obszary']['diag-zdarzenia']) == 256,
        'D2 migawka: deskryptor 256 B + surowy magazyn 327 680 B spod pa z deskryptora')
sprawdz('diag-magazyn' in M.wymagane_zrodla('natywny', MB['meta']), 'D2b magazyn jest zrodlem WYMAGANYM migawki v4')
pz = ROB / 'd3'
M.zapisz_migawke(MB, pz)
mz = M.wczytaj_migawke(pz)
sprawdz(mz['obszary']['diag-magazyn'] == MB['obszary']['diag-magazyn'] and T.historia_epok(MA, mz)[2]['status'] == 'KOMPLETNA',
        'D3 zapis / odczyt migawki v4 (schemat dlugosci magazynu z ukladu) bez utraty')
# walidacja deskryptora PRZED odczytem magazynu (wartosci goscia nie sa zaufane)
for opis, nad in (('stan alokacji BLAD', {'stan_alokacji': 2, 'kod_bledu': 2}), ('stan alokacji BRAK', {'stan_alokacji': 0}),
                  ('kod bledu przy GOTOWY', {'kod_bledu': 4}), ('nieuzbrojony', {'uzbrojony': 0}),
                  ('rozmiar magazynu', {'rozmiar_magazynu': 327680 + 40}), ('strony magazynu', {'strony_magazynu': 81}),
                  ('pojemnosc', {'pojemnosc': 8193}), ('rozmiar rekordu', {'rozmiar_rekordu': 48}),
                  ('pa niewyrownany', {'pa_magazynu': PA4 + 8}), ('pa zero', {'pa_magazynu': 0}),
                  ('pa poza MAKS_PHYS', {'pa_magazynu': A.MAKS_PHYS}), ('koniec poza MAKS_PHYS', {'pa_magazynu': A.MAKS_PHYS - 0x1000}),
                  ('VA != HHDM + pa', {'va_magazynu': A.HHDM + PA4 + 0x1000}), ('VA niekanoniczny', {'va_magazynu': 0x0000900000000000}),
                  ('VA tozsamosciowy', {'va_magazynu': PA4})):
    d, _ = GB.obraz4(PA4, **nad)
    sprawdz(isinstance(bezpiecznie(lambda: M.magazyn_v4(d, U4, MR)), str), f'D4 deskryptor: {opis} -> magazyn NIE jest czytany')
sprawdz(isinstance(bezpiecznie(lambda: M.magazyn_v4(GB.obraz4(PA4)[0][:-8], U4, MR)), str), 'D4b deskryptor obciety -> odrzucony')
sprawdz(M.magazyn_v4(GB.obraz4(PA4)[0], U4, MR) == (PA4, U4['rozmiar_magazynu']), 'D4c poprawny deskryptor -> (pa, rozmiar z ukladu)')
sprawdz(not M.va_kanoniczny(0x0000800000000000) and M.va_kanoniczny(A.HHDM) and M.va_kanoniczny(0x7FFFFFFFF000) and
        not M.va_kanoniczny(1 << 64), 'D4d predykat kanonicznosci (48 bit)')
# ---- V5 (V4N-2): pelny polotwarty przedzial VA/PA, domena PMM z ukladu, okno HHDM, koniec 2^64
N4 = U4['rozmiar_magazynu']
G4 = 1 << 32
for opis, pa, mr, przyjety in (('koniec dokladnie na granicy domeny 4 GiB', G4 - N4, MR, True),
                         ('koniec strone za domena 4 GiB', G4 - N4 + 0x1000, MR, False),
                         ('pa == 4 GiB', G4, MR, False),
                         ('pa ostatnia strona domeny (przedzial przecina koniec)', G4 - 0x1000, MR, False),
                         ('dawny MG10: pa 0x7FFFFFFFF000 (VA konca > 2^64)', 0x7FFFFFFFF000, MR, False),
                         ('pa 2^47 - n (wylaczny koniec VA == 2^64)', (1 << 47) - N4, MR, False),
                         ('pa 2^47 (VA zawija)', 1 << 47, MR, False),
                         ('pa MAKS_PHYS - 4K', A.MAKS_PHYS - 0x1000, MR, False),
                         ('mniejsza domena PMM (1 GiB): koniec na granicy', (1 << 30) - N4, 32768, True),
                         ('mniejsza domena PMM (1 GiB): koniec za granica', (1 << 30) - N4 + 0x1000, 32768, False),
                         ('domena PMM wieksza niz okno HHDM: okno ogranicza', G4 - N4 + 0x1000, 1 << 20, False),
                         ('domena PMM nieznana (None)', PA4, None, False), ('domena PMM zero', PA4, 0, False),
                         ('domena PMM nie-liczba', PA4, '131072', False)):
    d, _ = GB.obraz4(pa)
    w = bezpiecznie(lambda: M.magazyn_v4(d, U4, mr))
    sprawdz((w == (pa, N4)) if przyjety else (isinstance(w, str) and 'BladMigawki' in w), f'D7 przedzial: {opis} -> {"przyjety" if przyjety else "odrzucony przed odczytem"}')
H, KH = A.HHDM, A.HHDM_KONIEC
for opis, pa, va, n, przyjety in (('poprawny', PA4, H + PA4, N4, True),
                            ('n == 0', PA4, H + PA4, 0, False), ('n niewyrownany', PA4, H + PA4, N4 + 8, False),
                            ('va >= 2^64', PA4, 1 << 64, N4, False), ('pa ujemny', -0x1000, H - 0x1000, N4, False),
                            ('n >= 2^64', PA4, H + PA4, 1 << 64, False), ('pa nie-int', float(PA4), H + PA4, N4, False),
                            ('va == HHDM + pa + 2^64 (zawiniecie)', PA4, H + PA4 - (1 << 64), N4, False),
                            ('ostatni bajt w oknie', KH - H - N4, KH - N4, N4, True),
                            ('ostatni bajt za oknem', KH - H - N4 + 0x1000, KH - N4 + 0x1000, N4, False)):
    w = M.przedzial_magazynu(pa, va, n, MR)
    sprawdz((w is None) if przyjety else isinstance(w, str), f'D7b przedzial_magazynu: {opis}')
sprawdz(M.OKNO_HHDM == 1 << 32 and A.HHDM_KONIEC < M.DOMENA_64, 'D7c okno HHDM 4 GiB < 2^64: koniec 2^64 nigdy w oknie')
_n = F.Natywna(swiat=SWIAT, diagnostyczny=True, format_diag=4, magazyn4=lambda pa: GB.obraz4(pa))
_n.u['mapa_rozmiar'] = 512   # domena PMM ukladu 16 MiB: magazyn (od 16 MiB) poza domena
_m = M.zbierz_migawke(_n.zrodlo(), _n.u, _n.dodatki(punkt='K1-A-B-zywe', numer=1))
sprawdz(not _m['zrodla']['diag-magazyn']['kompletne'] and 'diag-magazyn' not in _m['obszary'] and
        'domena' in (_m['zrodla']['diag-magazyn']['blad'] or ''),
        'D7d zbieranie: domena PMM z ukladu artefaktu ogranicza przedzial - magazyn poza domena NIE jest czytany')
_w = bezpiecznie(lambda: M.magazyn_v4(GB.obraz4(PA4, strony_magazynu=81)[0], dict(U4, strony_magazynu=81), MR))
sprawdz(isinstance(_w, str) and 'BladMigawki' in _w, 'D7e uklad niespojny (strony x 4096 != rozmiar) -> odrzucony')
mbl, _ = migawka4(GB, 1, 'K1-A-B-zywe', stan_alokacji=2, kod_bledu=2)
sprawdz(not mbl['zrodla']['diag-magazyn']['kompletne'] and 'diag-magazyn' not in mbl['obszary'] and
        T.historia_epok(MA, mbl)[2]['status'] == 'NIEKOMPLETNA', 'D5 BLAD alokacji w gosciu: brak magazynu -> NIEKOMPLETNA (nie zero)')


def lisc(m, va):
    """(pa tablicy, indeks, poziom) liscia dla va w tablicach migawki m oraz lista (tablica, indeks) sciezki."""
    tab = m['meta']['rejestry']['CR3'] & A.MASKA_ADRESU
    sciezka = []
    for poziom in (4, 3, 2, 1):
        i = (va >> (12 + 9 * (poziom - 1))) & 511
        e = struct.unpack_from('<Q', m['ramki'][tab], 8 * i)[0]
        sciezka.append((tab, i))
        if poziom == 1 or e & A.BIT_PS:
            return sciezka, poziom
        tab = e & A.MASKA_ADRESU
    raise AssertionError


def zmien(m, sciezka_poziomy, fn):
    m = dict(m, ramki=dict(m['ramki']))
    for tab, i in sciezka_poziomy:
        b = bytearray(m['ramki'][tab])
        e = struct.unpack_from('<Q', b, 8 * i)[0]
        struct.pack_into('<Q', b, 8 * i, fn(e))
        m['ramki'][tab] = bytes(b)
    return m


VA7 = A.HHDM + PA4 + 7 * 4096
SC, POZ = lisc(MB, VA7)
ROZM_L = 1 << (12 + 9 * (POZ - 1))


def hist_po(m):
    return T.historia_epok(MA, m)


for opis, mm in (('strona nieobecna', zmien(MB, SC[-1:], lambda e: e & ~1)),
                 ('lisc tylko do odczytu', zmien(MB, SC[-1:], lambda e: e & ~2)),
                 ('RO na poziomie PML4 (AND uprawnien)', zmien(MB, SC[:1], lambda e: e & ~2)),
                 ('dostep uzytkownika na calej sciezce', zmien(MB, SC, lambda e: e | 4)),
                 ('bez NX na calej sciezce (EFER.NXE)', zmien(MB, SC, lambda e: e & ~(1 << 63))),
                 ('tlumaczenie na inna ramke', zmien(MB, SC[-1:], lambda e: e ^ ROZM_L))):
    h = hist_po(mm)
    sprawdz(h[2]['status'] == 'NIEKOMPLETNA' and any('magazyn zdarzen po' in x for x in h[1]),
            f'D6 mapowanie magazynu: {opis} -> NIEKOMPLETNA')
mm = zmien(MB, SC[-1:], lambda e: e | 4)
sprawdz(hist_po(mm)[2]['status'] == 'KOMPLETNA', 'D6b U tylko na lisciu (wyzsze poziomy supervisor) -> efektywnie supervisor')
mm = zmien(zmien(MB, SC[-1:], lambda e: e & ~(1 << 63)), SC[:1], lambda e: e | (1 << 63))
sprawdz(hist_po(mm)[2]['status'] == 'KOMPLETNA', 'D6f NX tylko na PML4, lisc bez NX -> efektywnie NX (OR po sciezce)')
mm = dict(MB, ramki={k: v for k, v in MB['ramki'].items() if k != SC[-1][0]})
sprawdz(hist_po(mm)[2]['status'] == 'NIEKOMPLETNA', 'D6c brak tablicy sciezki w migawce -> NIEKOMPLETNA (brak dowodu)')
mm = copy.deepcopy(MB)
mm['meta']['rejestry']['EFER'] = 0x501
sprawdz(hist_po(zmien(mm, SC, lambda e: e & ~(1 << 63)))[2]['status'] == 'NIEKOMPLETNA',
        'D6d EFER.NXE = 0: wymagana ochrona NX niedostepna -> NIEKOMPLETNA (V5 fail-closed; v4 akceptowal)')
mm = copy.deepcopy(MB)
mm['meta']['rejestry']['EFER'] = 0x501
sprawdz(hist_po(mm)[2]['status'] == 'NIEKOMPLETNA', 'D6g EFER.NXE = 0 przy lisciach z NX -> nadal NIEKOMPLETNA (CPU bez ochrony)')
mm = copy.deepcopy(MB)
del mm['meta']['uklad']['mapa_rozmiar']
sprawdz(hist_po(mm)[2]['status'] == 'NIEKOMPLETNA', 'D6h atrybucja bez domeny PMM w ukladzie -> NIEKOMPLETNA (brak granicy)')
mm = copy.deepcopy(MB)
mm['meta']['rejestry']['CR3'] = None
sprawdz(hist_po(mm)[2]['status'] == 'NIEKOMPLETNA', 'D6e brak CR3 w migawce -> NIEKOMPLETNA')


def pmm(m, nazwa, ramka, bit):
    m = dict(m, obszary=dict(m['obszary']))
    b = bytearray(m['obszary'][nazwa])
    if bit:
        b[ramka >> 3] |= 1 << (ramka & 7)
    else:
        b[ramka >> 3] &= ~(1 << (ramka & 7)) & 0xFF
    m['obszary'][nazwa] = bytes(b)
    return m


R79 = (PA4 >> 12) + 79
sprawdz(hist_po(pmm(MB, 'pmm-wolne', R79, 1))[2]['status'] == 'NIEKOMPLETNA', 'D7 ostatnia ramka magazynu WOLNA w PMM -> NIEKOMPLETNA')
sprawdz(hist_po(pmm(MB, 'pmm-dostepne', PA4 >> 12, 0))[2]['status'] == 'NIEKOMPLETNA',
        'D7b ramka magazynu poza domena PMM -> NIEKOMPLETNA')
mm = dict(MB, obszary={k: v for k, v in MB['obszary'].items() if k != 'pmm-wolne'})
sprawdz(hist_po(mm)[2]['status'] == 'NIEKOMPLETNA', 'D7c brak map PMM -> NIEKOMPLETNA')
mm = dict(MB, obszary=dict(MB['obszary'], **{'diag-magazyn': MB['obszary']['diag-magazyn'][:-40]}))
sprawdz(hist_po(mm)[2]['status'] == 'NIEKOMPLETNA', 'D8 magazyn obciety -> NIEKOMPLETNA')
mm = dict(MB, obszary={k: v for k, v in MB['obszary'].items() if k != 'diag-magazyn'})
sprawdz(hist_po(mm)[2]['status'] == 'NIEKOMPLETNA', 'D8b brak magazynu przy poprawnym deskryptorze -> NIEKOMPLETNA')
# para: magazyn przeniesiony (inna seria ramek, wszystko poza tym poprawne) -> NIEKOMPLETNA
w2 = copy.deepcopy(SWIAT[1])
wol = bytearray(w2['pmm']['wolne'])
for r in range(PA4 >> 12, (PA4 >> 12) + 80):
    wol[r >> 3] &= ~(1 << (r & 7)) & 0xFF
w2['pmm']['wolne'] = bytes(wol)
MB2, NB2 = migawka4(GB, 1, 'K1-A-B-zywe', swiat=(SWIAT[0], w2))
sprawdz(NB2.pa_magazynu != PA4 and T.historia_epok(MB2, MB2)[2]['status'] == 'NIEKOMPLETNA' and
        any('magazyn zdarzen: pa przed' in x for x in T.historia_epok(MA, MB2)[1]),
        f'D9 magazyn pod innym pa w migawce po (zwolniony / przydzielony ponownie) -> NIEKOMPLETNA {NB2.pa_magazynu:#x}')
# rekordy czytane z MAGAZYNU, nie z deskryptora
mm = dict(MB, obszary=dict(MB['obszary']))
b = bytearray(mm['obszary']['diag-magazyn'])
struct.pack_into('<I', b, 32, 10)
mm['obszary']['diag-magazyn'] = bytes(b)
sprawdz(hist_po(mm)[2]['status'] == 'NIEKOMPLETNA', 'D10 uszkodzony rekord w magazynie -> NIEKOMPLETNA (rekordy z magazynu)')
# przebieg koncowy: CLI atrybucji na migawkach v4
pa_, pb_ = ROB / 'd11-przed', ROB / 'd11-po'
M.zapisz_migawke(MA, pa_)
M.zapisz_migawke(MB, pb_)
stare_argv = sys.argv
sys.argv = ['x', str(pa_), str(pb_), '--tryb', 'syntetyczny', '--wyjscie', str(ROB / 'd11.json')]
try:
    kod, _ = cichy(T.main)
finally:
    sys.argv = stare_argv
w = json.loads((ROB / 'd11.json').read_text())
sprawdz(w['historia_zdarzen']['status'] == 'KOMPLETNA' and w['historia_zdarzen']['format'] == 4 and
        w['zdarzenia']['wg_rodzaju'].get('pmm-przydzial') == 5, f'D11 CLI atrybucji: format 4 KOMPLETNA, zdarzenia z magazynu {kod}')
# kompatybilnosc: format 3 nadal czyta bufor z obrazu (bez magazynu)
N3 = F.Natywna(swiat=SWIAT, diagnostyczny=True, format_diag=3)
m3 = M.zbierz_migawke(N3.zrodlo(), N3.u, N3.dodatki(punkt='K0-baza', numer=0))
sprawdz('diag-magazyn' not in m3['obszary'] and 'diag-magazyn' not in M.wymagane_zrodla('natywny', m3['meta']) and
        len(m3['obszary']['diag-zdarzenia']) == F.UKLAD_DIAG3['db_rozmiar'], 'D12 format 3 bez zmian (brak magazynu, bufor w obrazie)')

# ======================================================================== U*: uklad
NAGL = (KORZEN / 'narzedzia/fixtures/diag6s5a_r4/diag6s5ar4_epoki.h').read_text()
off = {m[0]: int(m[1]) for m in re.findall(r'offsetof\(Diag6s5aR4Deskryptor,\s*(\w+)\)\s*==\s*(\d+)', NAGL)}
sprawdz(set(off) == set(UK.POLA_DESKRYPTORA_V4) and all(U4['db_' + k] == v for k, v in off.items()) and
        re.search(r'sizeof\(Diag6s5aR4Deskryptor\)\s*==\s*256', NAGL),
        f'U1 pola deskryptora: naglowek (static_assert) == uklad narzedzia == fikstura {sorted(set(off) ^ set(UK.POLA_DESKRYPTORA_V4))}')
sprawdz(UK.TYPY_DIAG4["'Diag6s5aR4Deskryptor'"] == {p: 'db_' + p for p in UK.POLA_DESKRYPTORA_V4} and
        'zdarzenia' not in UK.POLA_DESKRYPTORA_V4 and UK.WYRAZENIA_DIAG4['mg_rozmiar'] == "sizeof('Diag6s5aR4Magazyn')",
        'U2 deskryptor bez tablicy rekordow; rozmiar magazynu z DWARF')
stary_run = UK.subprocess.run
for opis, nm, oczek in (('v4', 'ffffffff T diag6s5ar4_uzbroj\n', 4), ('v3', '0 T diag6s5ar3_uzbroj\n', 3), ('v2', '0 T main\n', 1),
                        ('v3+v4', '0 T diag6s5ar3_uzbroj\n0 T diag6s5ar4_uzbroj\n', 'wyjatek')):
    UK.subprocess.run = lambda *a, nm=nm, **k: types.SimpleNamespace(stdout=nm, returncode=0)
    try:
        r = bezpiecznie(lambda: UK.format_diag('x'))
    finally:
        UK.subprocess.run = stary_run
    sprawdz(r == oczek or (oczek == 'wyjatek' and isinstance(r, str)), f'U3 wykrywanie formatu {opis} -> {oczek}: {r}')

class W8(dict):
    def get(self, k, d=None):
        return dict.get(self, k, 8)


def zbuduj4(mg=327680, dz=40, db=256, rozm_desk=256):
    st = (UK.format_diag, UK.gdb, UK.symbole)
    pe = ROB / 'u4.elf'
    pe.write_bytes(b'elf')
    UK.format_diag = lambda e: 4
    UK.gdb = lambda e, wyr, typy: (W8(mg_rozmiar=mg, dz_rozmiar=dz, db_rozmiar=db), '')
    UK.symbole = lambda e, s: ({k: 0x1000 for k in s}, {'g_diag6s5ar4_deskryptor': rozm_desk}, [])
    try:
        return UK.zbuduj(pe, True)
    finally:
        UK.format_diag, UK.gdb, UK.symbole = st


u4 = zbuduj4()
sprawdz(u4['diag']['format'] == 4 and u4['diag']['pojemnosc'] == 8192 and u4['diag']['strony_magazynu'] == 80 and
        u4['diag']['rozmiar_magazynu'] == 327680 and not any('Diag6s5aR4' in x or 'deskryptor' in x for x in u4['braki']),
        f'U4 uklad v4: pojemnosc / strony / rozmiar magazynu z DWARF {u4["diag"].get("strony_magazynu")}')
sprawdz(zbuduj4(mg=4096 * 3)['diag']['strony_magazynu'] == 3 and zbuduj4(mg=4096 * 3 + 40)['diag']['strony_magazynu'] == 4,
        'U4b strony = ceil(rozmiar / 4096) (granica strony)')
sprawdz(any('g_diag6s5ar4_deskryptor' in x for x in zbuduj4(rozm_desk=192)['braki']), 'U5 rozmiar symbolu deskryptora != sizeof -> brak')
sprawdz(any('wielokrotnoscia' in x for x in zbuduj4(mg=327681)['braki']) and any('wielokrotnoscia' in x for x in zbuduj4(mg=0)['braki']),
        'U6 magazyn niebedacy dodatnia wielokrotnoscia rekordu -> brak')

# ======================================================================== K*: kod wyjscia adaptera (atrapy, bez QEMU)
baza = {'rozruch': 'SUKCES', 'test': 'SUKCES', 'rozliczenie': {'werdykt_przechwycenia': 'KOMPLETNE'}, 'iso_po': 'NIEZMIENIONE'}
for zm, oczek in (({}, 0), ({'kvm_nieaktywne': True}, 4), ({'wyjatek': 'RuntimeError: x'}, 2), ({'przerwano': 'SIGTERM'}, 2),
                  ({'wyjatek_finalizacji': 'OSError: x'}, 2)):
    w = dict(baza, **zm)
    sprawdz(S.kod_wyjscia(w) == oczek, f'K1 kod_wyjscia {zm} -> {oczek}')


class Proc:
    def __init__(self, com1, tekst, kod=None):
        com1.write_text(tekst)
        self.kod, self.returncode, self.pid = kod, None, 0

    def poll(self):
        if self.kod is not None:
            self.returncode = self.kod
        return self.kod

    def wait(self, timeout=None):
        self.returncode = 0 if self.returncode is None else self.returncode
        return self.returncode

    def kill(self):
        self.returncode = -9


class Qmp:
    def __init__(self, kvm=True, blad=None):
        self.kvm, self.s = kvm, types.SimpleNamespace(settimeout=lambda *_: None)
        if blad:
            raise blad

    def polecenie(self, n, **_):
        return {'return': {'enabled': self.kvm, 'present': True}} if n == 'query-kvm' else {'return': {}}


class Blokada:
    def __init__(self, *_):
        pass

    def __enter__(self):
        return self

    def __exit__(self, *_):
        return False


ZM = ROB / 'OVMF_VARS.fd'
ZM.write_bytes(bytes(64))
ISO = ROB / 'k.iso'
ISO.write_bytes(b'iso')
KONTR_K = {'sesja': 'kvm-t', 'punkty': ['K0-baza', 'K1-A-B-zywe'], 'sledzenie': ['PELNY', 'PELNY'], 'wersja_kontraktu': 2,
           'narzedzia': {'pliki': {'migawka_6s5a.py': 'x'}}, 'iso_sha256': S.sha256_pliku(ISO)}
(ROB / 'uklad.json').write_text('{}')
(ROB / 'kontrakt.json').write_text('{}')


def sesja(nazwa, tekst='', kod_proc=None, kvm=True, qmp_blad=None, czekaj=None, mem=8192, art_blad=None, kontrakt_blad=None,
          sha_blad=False, wyjatek_glowny=None):
    """Przebieg przebieg_glowny z atrapami; zwraca (kod procesu, JSON sesji|None, JSON stdout)."""
    import subprocess
    kat = ROB / f'sesje-{nazwa}'
    zapis = {}
    st = dict(run=subprocess.run, popen=subprocess.Popen, wk=M.wczytaj_kontrakt_tozsamosci, sn=M.sprawdz_narzedzia,
              sa=S.sprawdz_artefakty_startowe, za=S.zakresy_okna, mem=S.mem_available_mib, qmp=U.Qmp, zm=U.ZMIENNE,
              cz=S4.czekaj, sha=S.sha256_pliku, pg=S.przebieg_glowny, bl=sys.modules.get('blokada_qemu'))
    licz = {'sha': 0}

    def sha(p):
        licz['sha'] += 1
        if sha_blad and str(p) == str(ISO):
            raise OSError('atrapa: odczyt ISO po sesji nieudany')
        return st['sha'](p)
    try:
        subprocess.run = lambda *a, **k: types.SimpleNamespace(stdout='', returncode=0)

        def popen(pol, **_):
            com1 = pathlib.Path(pol[pol.index('-serial') + 1][5:])
            zapis['proc'] = Proc(com1, tekst, kod_proc)
            return zapis['proc']
        subprocess.Popen = popen
        M.wczytaj_kontrakt_tozsamosci = lambda p: (None, kontrakt_blad) if kontrakt_blad else (copy.deepcopy(KONTR_K), [])
        M.sprawdz_narzedzia = lambda k: []
        S.sprawdz_artefakty_startowe = lambda *a, **k: [art_blad] if art_blad else []
        S.zakresy_okna = lambda s: {}
        S.mem_available_mib = lambda: mem
        U.Qmp = lambda *a, **k: Qmp(kvm, qmp_blad)
        U.ZMIENNE = ZM
        S.sha256_pliku = sha
        def nieoczekiwane(*a, **k):
            raise AssertionError('atrapa: nieoczekiwane wejscie w sesje (odmowa powinna nastapic wczesniej)')
        S4.czekaj = czekaj if czekaj is not None else nieoczekiwane
        sys.modules['blokada_qemu'] = types.SimpleNamespace(WylacznoscQemu=Blokada)
        if wyjatek_glowny is not None:
            def rzuc():
                raise wyjatek_glowny
            S.przebieg_glowny = rzuc
        stare = sys.argv
        sys.argv = ['x', '--kontrakt', str(ROB / 'kontrakt.json'), '--iso', str(ISO), '--elf', str(ISO), '--stripped', str(ISO),
                    '--efi', str(ISO), '--uklad', str(ROB / 'uklad.json'), '--katalog', str(kat), '--wykonaj-kvm3']
        try:
            kod, out = cichy(S.main)
        finally:
            sys.argv = stare
    finally:
        subprocess.run, subprocess.Popen = st['run'], st['popen']
        M.wczytaj_kontrakt_tozsamosci, M.sprawdz_narzedzia = st['wk'], st['sn']
        S.sprawdz_artefakty_startowe, S.zakresy_okna, S.mem_available_mib = st['sa'], st['za'], st['mem']
        U.Qmp, U.ZMIENNE, S4.czekaj, S.sha256_pliku, S.przebieg_glowny = st['qmp'], st['zm'], st['cz'], st['sha'], st['pg']
        if st['bl'] is None:
            sys.modules.pop('blokada_qemu', None)
        else:
            sys.modules['blokada_qemu'] = st['bl']
    pliki = sorted((kat / KONTR_K['sesja']).glob('sesja-*.json')) if (kat / KONTR_K['sesja']).exists() else []
    js = json.loads(pliki[-1].read_text()) if pliki else None
    bloki = [json.loads(m) for m in re.findall(r'^\{.*?^\}', out, re.M | re.S)] + \
        [json.loads(x) for x in out.splitlines() if x.startswith('{') and x.endswith('}')]
    return kod, js, bloki


def zgodne(kod, js, bloki, oczek, opis, sesja_wymagana=True):
    jk = js['kod_wyjscia'] if js else None
    sk = [b.get('kod_wyjscia') for b in bloki if 'kod_wyjscia' in b]
    w = kod == oczek and (jk == kod if sesja_wymagana else js is None) and sk and all(x == kod for x in sk)
    sprawdz(w, f'{opis}: proces {kod}, JSON sesji {jk}, stdout {sk}, oczekiwano {oczek}')


nieudany = lambda *a: ('PORAZKA:KRYTYCZNY BLAD', '')  # noqa: E731
r = sesja('rozruch', czekaj=nieudany)
zgodne(*r, 2, 'K2 rozruch nieudany (przypadek v3: poprzednio proces 1 / JSON 2)')
sprawdz(r[1] and r[1]['status_sesji']['status'] == 'NIEKOMPLETNA' and r[1]['wynik'].startswith('BLOCKED: rozruch'),
        'K2b rozruch nieudany: status NIEKOMPLETNA, przyczyna zachowana')
r = sesja('kvm', kvm=False)
zgodne(*r, 4, 'K3 KVM nieaktywne (bez TCG)')
sprawdz(r[1] and r[1]['status_sesji']['status'] == 'NIEKOMPLETNA' and any('KVM' in x for x in r[1]['status_sesji']['powody']),
        'K3b KVM nieaktywne: powod w statusie sesji')
zgodne(*sesja('limit', czekaj=lambda *a: ('LIMIT', '')), 2, 'K4 limit oczekiwania na rozruch (timeout QEMU)')
r = sesja('qmp', qmp_blad=ConnectionRefusedError('atrapa QMP'))
zgodne(*r, 2, 'K5 wyjatek wewnetrzny (QMP niedostepny)')
sprawdz(r[1] and 'ConnectionRefusedError' in (r[1].get('wyjatek') or ''), 'K5b wyjatek obsluzony w sesji i zapisany w JSON (nie propagowany)')


def przerwij(*a):
    raise KeyboardInterrupt


r = sesja('przerwanie', czekaj=przerwij)
zgodne(*r, 2, 'K6 przerwanie (KeyboardInterrupt) w trakcie sesji')
sprawdz(r[1] and 'KeyboardInterrupt' in (r[1].get('przerwano') or ''), 'K6b przerwanie obsluzone w sesji i zapisane w JSON')
ok_rozruch = lambda *a: ('SUKCES', '')  # noqa: E731
r = sesja('punkty', tekst=S.KONIEC_TESTU + '\n', czekaj=ok_rozruch)
zgodne(*r, 2, 'K7 test SUKCES bez zadnego punktu kontrolnego (brak przechwycen)')
sprawdz(r[1] and r[1]['test'] == 'SUKCES' and r[1]['rozliczenie']['werdykt_przechwycenia'] == 'NIEKOMPLETNE',
        'K7b brak punktow: rozliczenie NIEKOMPLETNE mimo SUKCES testu')
r = sesja('qemu0', tekst='', kod_proc=0, czekaj=ok_rozruch)
zgodne(*r, 2, 'K8 QEMU zakonczone kodem 0 nie jest przebiegiem udanym')
sprawdz(r[1] and r[1]['test'] == 'QEMU-ZAKONCZONY:0', 'K8b przyczyna: QEMU-ZAKONCZONY:0')
r = sesja('finalizacja', czekaj=nieudany, sha_blad=True)
zgodne(*r, 2, 'K9 blad finalizacji (odczyt ISO po sesji) - wynik nadal zapisany, kod spojny')
sprawdz(r[1] and 'wyjatek_finalizacji' in r[1], 'K9b blad finalizacji zarejestrowany w JSON sesji')
zgodne(*sesja('zasoby', mem=1000), 4, 'K10 bramka zasobow MemAvailable < 4096 (przed sesja)', sesja_wymagana=False)
zgodne(*sesja('tozsamosc', art_blad='elf_sha256 niezgodny'), 4, 'K11 niezgodna tozsamosc artefaktow', sesja_wymagana=False)
zgodne(*sesja('kontrakt', kontrakt_blad=['format']), 4, 'K12 kontrakt odrzucony', sesja_wymagana=False)
zgodne(*sesja('globalny', wyjatek_glowny=RuntimeError('atrapa')), 2, 'K13 nieobsluzony wyjatek poza sesja', sesja_wymagana=False)
zgodne(*sesja('globalny-ki', wyjatek_glowny=KeyboardInterrupt()), 2, 'K13b przerwanie poza sesja', sesja_wymagana=False)
zr = (MODULY / 'sesja_kvm3_6s5a.py').read_text()
gl = zr[zr.index('def przebieg_glowny('):zr.index("if __name__ == '__main__':")]
sprawdz(not re.search(r'^\s+return [0-9]+\s*$', gl, re.M) and gl.count("return w['kod_wyjscia']") == 1,
        'K14 przebieg glowny: brak literalnych kodow powrotu (tylko odmowa(), KOD_NA_SUCHO i kod_wyjscia)')

print(f'[6S5A-KVM3V4] ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
