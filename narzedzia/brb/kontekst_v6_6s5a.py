#!/usr/bin/env python3
"""Faza 6-S.5a-V6-OBS-R: weryfikacja kontekstu obserwacji V6 (sciezka A / B), fail-closed. Bez QEMU.

Zastepuje heurystyke sesja_kvm3_6s5a.rip_w_oknie (kvm3-3): RIP w funkcji z listy FUNKCJE_ZEGARA i DOWOLNE z 64 slow
stosu w zakresie okna = 'powrot do okna'. Heurystyka przyjmowala kazdy adres okna lezacy gdziekolwiek na stosie
(nieaktualna ramka, dane), wywolanie funkcji zegara spoza okna i nie zachowywala bajtow stosu (12/12 punktow kvm-3-v6).

Ponowne uzycie (BEZ zmian) implementacji FAIL-AUD-R z awaryjne_6s5a (POLITYKA_AWARYJNA_6S5A_v2, 6fb20c43):
  Elf (ELF64, .symtab, bajty PT_LOAD), cfi_wiersz (.debug_frame), cele_wywolania, rejestry_ogolne, ocen_stos /
  sciezka_powrotu (rozwiniecie CFI ze stosu tej obserwacji, wiazanie punkt/numer/sesja/rejestry, granice stosu jadra).
Translacja: istniejacy walker audyt_tablic.tlumacz na migawka_6s5a.CzytnikMigawki (bez drugiego frameworka tablic).

Uzupelnienia V6 nad AW (kazde fail-closed: brak / niejednoznacznosc = None, sprzecznosc = False):
  K1 semantyka adresu powrotu: AW szuka funkcji i wiersza CFI ramki wywolujacej pod ra; tu dla kazdej krawedzi funkcja i
     wiersz CFI pod ra-1 (wnetrze instrukcji wywolania) musza byc IDENTYCZNE z ra - inaczej stan nieobslugiwany;
  K2 granica instrukcji: liniowa deasemblacja (objdump) funkcji wywolujacej OD JEJ POCZATKU, ciagla, bez '(bad)';
     instrukcja konczaca sie DOKLADNIE na ra jest 'call', a jej forma (rel32 / call *%reg) jest jednym z dekodowan AW
     (wzorzec bajtow wewnatrz innej instrukcji = odrzucenie); call *mem = nieobslugiwane;
  K3 RIP obserwacji jest poczatkiem instrukcji w liniowej deasemblacji jego funkcji (sciezka A i B);
  K4 wiazanie z obserwacja: surowe rejestry punktu == rejestry_tekst migawki TEJ obserwacji; artefakty migawki
     (sesja, punkt, numer) == punkt; stos zwiazany przez AW (punkt, numer, sesja, SHA-256 surowych rejestrow);
  K5 niezalezna translacja kazdej strony stosu z tablic migawki tej obserwacji (CR3 obserwacji): kazdy poziom obecny,
     lisc zapisywalny i nadzorcy (U = 0), PA == walker audyt_tablic.tlumacz == PA zapisane przez adapter.
Pola adaptera ('spojnosc', 'kontekst', 'rip_opis') NIE sa dowodem - wynik liczony wylacznie z surowych dowodow.
"""
import functools
import re
import struct
import subprocess
import sys
import pathlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import awaryjne_6s5a as AW  # noqa: E402
import audyt_tablic as A  # noqa: E402
import migawka_6s5a as M  # noqa: E402

WERSJA = 'v6-obs-r-1'
FUNKCJA_OKNA = 'diag6s5a_okno_audytu'
STOS_BAJTY = 512
REJ_X86 = ('rax', 'rcx', 'rdx', 'rbx', 'rsp', 'rbp', 'rsi', 'rdi', 'r8', 'r9', 'r10', 'r11', 'r12', 'r13', 'r14', 'r15')
RE_INS = re.compile(r'\s+([0-9a-f]+):\t((?:[0-9a-f]{2} )+)\s*\t?(.*)$')


def okno_elf(elf):
    """(start, koniec) funkcji okna audytu z .symtab ELF: symbol jednoznaczny, poczatek funkcji. None inaczej."""
    a = elf.obiekt(FUNKCJA_OKNA)
    f = elf.funkcja(a) if a is not None else None
    return f if f is not None and f[0] == a else None


@functools.lru_cache(maxsize=64)
def _deasm(elf_sciezka, a, b):
    out = subprocess.run(['objdump', '-d', '-w', f'--start-address={a:#x}', f'--stop-address={b:#x}', str(elf_sciezka)],
                         capture_output=True, text=True, check=True, timeout=120).stdout
    ins = []
    for l in out.splitlines():
        m = RE_INS.match(l)
        if m:
            ins.append((int(m[1], 16), len(m[2].split()), m[3].strip()))
    return tuple(ins)


def instrukcje_funkcji(elf, elf_sciezka, va):
    """Liniowa deasemblacja JEDNOZNACZNEJ funkcji zawierajacej va, od jej poczatku. (funkcja, instrukcje) albo
    (None, opis): brak funkcji, nieciaglosc, '(bad)', niepokryty koniec."""
    f = elf.funkcja(va)
    if f is None:
        return None, f'{va:#x}: brak jednoznacznej funkcji ELF'
    try:
        ins = _deasm(str(elf_sciezka), f[0], f[1])
    except (OSError, subprocess.SubprocessError) as e:
        return None, f'objdump: {type(e).__name__}'
    if not ins or ins[0][0] != f[0] or any(ins[i][0] + ins[i][1] != ins[i + 1][0] for i in range(len(ins) - 1)) or \
            ins[-1][0] + ins[-1][1] != f[1] or any('(bad)' in t for _, _, t in ins):
        return None, f'{f[0]:#x}: deasemblacja liniowa od poczatku funkcji nieciagla / niepelna'
    return f, ins


def poczatek_instrukcji(elf, elf_sciezka, va):
    """K3: va jest poczatkiem instrukcji w liniowej deasemblacji funkcji. True / None."""
    f, ins = instrukcje_funkcji(elf, elf_sciezka, va)
    if f is None:
        return None, ins
    return (True, 'granica instrukcji') if any(a == va for a, _, _ in ins) else (None, f'{va:#x}: nie jest poczatkiem instrukcji')


def granica_wywolania(elf, elf_sciezka, ra, rodzaje_aw):
    """K2: instrukcja konczaca sie DOKLADNIE na ra (w funkcji zawierajacej ra-1) jest wywolaniem, ktorego forma jest
    jednym z dekodowan AW (rodzaje_aw: 'rel32' / 'call *rN'). -> (True | None, opis, instrukcja)."""
    f, ins = instrukcje_funkcji(elf, elf_sciezka, ra - 1)
    if f is None:
        return None, ins, None
    k = [x for x in ins if x[0] + x[1] == ra]
    if len(k) != 1:
        return None, f'{ra:#x}: zadna instrukcja nie konczy sie na ra (wzorzec bajtow wewnatrz innej instrukcji)', None
    a, n, t = k[0]
    opis_ins = {'adres': hex(a), 'dlugosc': n, 'tekst': t, 'funkcja': [hex(f[0]), hex(f[1])]}
    m = re.match(r'call\s+([0-9a-f]+)\b', t)
    if m:
        forma = 'rel32'
    else:
        m = re.match(r'call\s+\*%(\w+)$', t)
        if not m or m[1] not in REJ_X86:
            return None, f'{ra:#x}: instrukcja przed ra nie jest obslugiwanym wywolaniem ({t})', opis_ins
        forma = f'call *r{REJ_X86.index(m[1])}'
    if forma not in rodzaje_aw:
        return None, f'{ra:#x}: forma {forma} z deasemblacji nie jest dekodowaniem AW {rodzaje_aw}', opis_ins
    return True, 'wywolanie na granicy instrukcji', opis_ins


def _cfi(df, pc):
    try:
        c = AW.cfi_wiersz(df, pc)
        return (c[0], c[1], tuple(sorted(c[2].items())))
    except AW.BrakCfi:
        return None


def ocen_sciezke(pk, stos_bajty, elf, elf_sciezka, sesja):
    """Sciezka A / B z surowych dowodow punktu (bez migawki: adapter i krok 1 akceptacji).
    pk: rekord punktu (punkt, numer, rejestry_surowe, stos{va, cr3, punkt, numer, sesja, rejestry_sha256, strony}).
    -> (True | False | None, opis, dowod)."""
    d = {'wersja': WERSJA, 'sciezka': None, 'krawedzie': [], 'kontrole': {}}
    okno = okno_elf(elf)
    if okno is None:
        return None, 'okno audytu: symbol niejednoznaczny w ELF', d
    d['okno'] = [hex(okno[0]), hex(okno[1])]
    surowe = pk.get('rejestry_surowe')
    rg = AW.rejestry_ogolne(surowe)
    if rg is None:
        return None, 'surowe rejestry ogolne nieczytelne / niejednoznaczne (wymagane RAX..R15, RIP, CR3 dokladnie raz)', d
    d['rejestry'] = {k: hex(rg[k]) for k in ('RIP', 'RSP', 'RBP', 'CR3')}
    rp = pk.get('rejestry') if isinstance(pk.get('rejestry'), dict) else {}
    try:
        if any(int(rp[k], 16) != rg[k] for k in ('RIP', 'RSP', 'CR3')):
            return False, 'rejestry rekordu punktu != surowe rejestry', d
    except (KeyError, TypeError, ValueError):
        return None, 'rejestry rekordu punktu nieczytelne', d
    w, o = poczatek_instrukcji(elf, elf_sciezka, rg['RIP'])
    d['kontrole']['K3_rip_granica'] = o
    if w is not True:
        return None, f'RIP: {o}', d
    if okno[0] <= rg['RIP'] < okno[1]:
        d['sciezka'] = 'A'
        return True, 'A: RIP w oknie audytu', d
    d['sciezka'] = 'B'
    s = pk.get('stos')
    if not isinstance(s, dict) or not isinstance(stos_bajty, (bytes, bytearray)):
        return None, 'B: brak dowodu stosu tej obserwacji', d
    o2 = {'punkt': pk.get('punkt'), 'numer': pk.get('numer'), 'rejestry_surowe': surowe, 'stos': dict(s, _bajty=bytes(stos_bajty))}
    w, opis = AW.ocen_stos(o2, rg, elf, okno, sesja)
    kraw = o2.get('_krawedzie', [])
    d['krawedzie'] = kraw
    if w is not True:
        return w, f'B: {opis}', d
    df = elf.sekcja('.debug_frame')
    for e in kraw:
        ra = int(e['adres_powrotu'], 16)
        f0, f1 = elf.funkcja(ra), elf.funkcja(ra - 1)
        c0, c1 = _cfi(df, ra), _cfi(df, ra - 1)
        e['ra_minus_1'] = {'funkcja': [hex(x) for x in f1] if f1 else None,
                           'cfi': [c1[0], c1[1], {str(k): v for k, v in c1[2]}] if c1 else None, 'zgodne_z_ra': f0 == f1 and c0 == c1}
        if f1 is None or c1 is None or f0 != f1 or c0 != c1:
            return None, f'B: {ra:#x}: funkcja / CFI dla ra-1 != ra (stan nieobslugiwany; K1)', d
        g, og, ins = granica_wywolania(elf, elf_sciezka, ra, e.get('wywolanie') or [])
        e['instrukcja_wywolania'] = ins
        if g is not True:
            return None, f'B: {og} (K2)', d
    return True, f'B: {opis}; K1 ra-1 == ra, K2 granice wywolan zweryfikowane', d


def sciezka_tlumaczenia(cz, cr3, va):
    """Wpisy 4 poziomow dla va (tablice z czytnika cz) i uprawnienia efektywne. -> dict albo wyjatek A.BrakDanych."""
    tab, wpisy, w, u, nx = cr3 & A.MASKA_ADRESU, [], True, True, False
    for poz in (4, 3, 2, 1):
        i = (va >> (12 + 9 * (poz - 1))) & 511
        e = cz.tablica(tab)[i]
        wpisy.append({'poziom': poz, 'tablica': hex(tab), 'indeks': i, 'wpis': hex(e)})
        if not e & 1:
            return {'wpisy': wpisy, 'obecna': False}
        w, u, nx = w and bool(e & 2), u and bool(e & 4), nx or bool(e >> 63)
        if poz == 1 or (poz in (2, 3) and e & A.BIT_PS):
            rozm = 1 << (12 + 9 * (poz - 1))
            return {'wpisy': wpisy, 'obecna': True, 'pa': (e & A.MASKA_ADRESU & ~(rozm - 1)) | (va & (rozm - 1)),
                    'rozmiar': rozm, 'zapis': w, 'uzytkownik': u, 'nx': nx}
        tab = e & A.MASKA_ADRESU
    return {'wpisy': wpisy, 'obecna': False}


def ocen_tlumaczenie(m, pk, sesja):
    """K4 + K5: migawka m (M.wczytaj_migawke) tej samej obserwacji; tlumaczenie stron stosu z jej tablic.
    -> (True | False | None, opis, dowod)."""
    d = {'strony': []}
    meta = m.get('meta') or {}
    art = meta.get('artefakty') or {}
    if art.get('sesja') != sesja or art.get('punkt') != pk.get('punkt') or art.get('numer_punktu') != pk.get('numer'):
        return False, 'migawka innej sesji / punktu niz rekord punktu', d
    if meta.get('rejestry_tekst') != pk.get('rejestry_surowe'):
        return False, 'surowe rejestry punktu != rejestry_tekst migawki (inna obserwacja)', d
    s = pk.get('stos')
    if not isinstance(s, dict):
        return None, 'brak dowodu stosu', d
    try:
        cr3 = int(s['cr3'], 16)
        strony = [(int(x['va'], 16), int(x['pa'], 16)) for x in s['strony']]
    except (KeyError, TypeError, ValueError):
        return None, 'metadane translacji stosu nieczytelne', d
    if cr3 != (meta.get('rejestry') or {}).get('CR3'):
        return False, 'CR3 stosu != CR3 migawki tej obserwacji', d
    if not strony:
        return None, 'brak stron stosu', d
    cz = M.CzytnikMigawki(m['ramki'])
    for va, pa_ad in strony:
        try:
            t = sciezka_tlumaczenia(cz, cr3, va)
            pa_walker = A.tlumacz(cz, cr3, va)
        except A.BrakDanych as e:
            return None, f'strona {va:#x}: tablica poza migawka ({e})', d
        t['va'], t['pa_adaptera'] = hex(va), hex(pa_ad)
        if 'pa' in t:
            t['pa'] = hex(t['pa'])
        d['strony'].append(t)
        if not t['obecna'] or pa_walker is None:
            return False, f'strona {va:#x}: niezmapowana w CR3 {cr3:#x} (tablice migawki)', d
        if int(t['pa'], 16) != pa_walker or pa_walker != pa_ad:
            return False, f'strona {va:#x}: PA {t["pa"]} / walker {pa_walker:#x} != adapter {pa_ad:#x}', d
        if not t['zapis'] or t['uzytkownik']:
            return False, f'strona {va:#x}: uprawnienia stosu jadra niepoprawne (zapis={t["zapis"]}, U={t["uzytkownik"]})', d
    return True, f'{len(strony)} stron stosu przetlumaczonych niezaleznie z tablic migawki', d


def ocen_punkt(pk, stos_bajty, m, elf, elf_sciezka, sesja):
    """Akceptacja offline jednego punktu: sciezka (A / B) + K4 / K5. m: migawka tej obserwacji albo None.
    stos_bajty: bajty pliku stosu zweryfikowane wzgledem rekordu (dlugosc, SHA-256) albo None. Stos zadeklarowany w
    rekordzie, a niedostepny / niezgodny = dowod niekompletny (takze dla sciezki A)."""
    if isinstance(pk.get('stos'), dict) and not isinstance(stos_bajty, (bytes, bytearray)):
        return None, 'stos zadeklarowany w rekordzie punktu, plik brak / niezgodny (dlugosc, SHA-256)', {'sciezka': None}
    w, opis, d = ocen_sciezke(pk, stos_bajty, elf, elf_sciezka, sesja)
    if w is not True:
        return w, opis, d
    if m is None:
        return None, f'{opis}; brak migawki tej obserwacji (K4)', d
    if d['sciezka'] == 'A' and not isinstance(pk.get('stos'), dict):
        meta = m.get('meta') or {}
        art = meta.get('artefakty') or {}
        if meta.get('rejestry_tekst') != pk.get('rejestry_surowe') or art.get('sesja') != sesja or \
                art.get('punkt') != pk.get('punkt') or art.get('numer_punktu') != pk.get('numer'):
            return False, 'A: migawka nie pochodzi z tej obserwacji (K4)', d
        d['tlumaczenie'] = None
        return True, f'{opis}; K4 migawka tej obserwacji (stos nieuzywany przez sciezke A)', d
    wt, ot, dt = ocen_tlumaczenie(m, pk, sesja)
    d['tlumaczenie'] = dt
    if wt is not True:
        return wt, f'{opis}; K5: {ot}', d
    return True, f'{opis}; K4/K5: {ot}', d


def zrzut_stosu(zrodlo, rej, punkt, numer, sesja, surowe):
    """Ograniczony zrzut STOS_BAJTY od RSP zatrzymanej VM: ponowne uzycie sesja_awaryjna_6s5a.zrzut_stosu (FAIL-AUD-R,
    tlumaczenie przez aktywny CR3, bajty spod PA)."""
    import sesja_awaryjna_6s5a as SA
    return SA.zrzut_stosu(zrodlo, rej, punkt, numer, sesja, surowe, n=STOS_BAJTY)
