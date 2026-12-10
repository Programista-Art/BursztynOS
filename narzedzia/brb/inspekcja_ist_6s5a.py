#!/usr/bin/env python3
"""Faza 6-S.5a-AUD: inspekcja chronionych stosow awaryjnych (IST) z migawki offline - gotowosc do KVM-3.

Sprawdza (z danych migawki, bez QMP): TR i deskryptor TSS w GDT (typ 64-bit TSS, obecnosc, baza, limit), baze TSS ==
symbol globalny_tss, IST1..IST3 w TSS == szczyty slotow regionu, IST4..IST7 == 0, bramki IDT 8 (#DF) -> IST1,
2 (NMI) -> IST2, 18 (#MC) -> IST3 (obecne, typ bramki przerwania), inne bramki bez IST; region 3 x 64 KiB we WSZYSTKICH
korzeniach: 24 strony stosu (obecne 4 KiB, zapis, NX, nadzorca, ta sama ramka w kazdym korzeniu), 6 stron straznika
i 18 stron wypelnienia nieobecnych; ramki stosow: 24 rozne, zgodne z twierdzeniem jadra (g_stosy_awaryjne.ramki),
przydzielone w PMM (dostepne, nie wolne), nie sa tablicami stron, bez innych mapowan niebezposrednich (licznik audytora
ramek == 1 - brak aliasow uzytkownika); aliasy bezposrednie (HHDM) dozwolone tylko jako nadzorca + NX.
Inspekcja NIE dowodzi rzeczywistego przelaczenia stosu (brak celowego #DF/#MC). Znane okno wczesnego rozruchu: od
inicjalizuj_tss do publikacji regionu IST wskazuje statyczne stosy .bss (stos_ist_*) - poza zakresem tej inspekcji.

Parser `nm` (parsuj_nm): nazwy z odstepami ("(anonymous namespace)::x", sygnatury C++, "[clone .isra.0]") -
regresja bledu sesji KVM-2 (split()[2]); fikstury z rzeczywistego ELF: testy/nm_6s5a_ist_wycinek*.txt.
"""
import pathlib
import re
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import audyt_tablic as A  # noqa: E402

STRONA = 0x1000
LICZBA = 3
ROZMIAR_STOSU = 0x8000
ROZMIAR_SLOTU = 0x10000
WEKTORY = {8: 1, 2: 2, 18: 3}           # #DF -> IST1, NMI -> IST2, #MC -> IST3 (jadro/mm/stosy_awaryjne.h indeks_ist)
RE_NM_S = re.compile(r'^([0-9a-fA-F]{8,16}) ([0-9a-fA-F]{8,16}) ([A-Za-z]) (.+)$')
RE_NM = re.compile(r'^([0-9a-fA-F]{8,16}) ([A-Za-z]) (.+)$')


def parsuj_nm(tekst):
    """Wyjscie `nm -C` albo `nm -S -C` -> lista (adres, rozmiar|None, typ, nazwa). Nazwa = reszta linii (ze spacjami)."""
    w = []
    for l in tekst.splitlines():
        l = l.rstrip('\n')
        m = RE_NM_S.match(l)
        if m:
            w.append((int(m[1], 16), int(m[2], 16), m[3], m[4]))
            continue
        m = RE_NM.match(l)
        if m:
            w.append((int(m[1], 16), None, m[2], m[3]))
    return w


def symbol(symbole, wzorzec):
    """Dokladnie jeden symbol pasujacy do wzorca (koniec nazwy po '::' albo cala nazwa); inaczej ValueError."""
    traf = [s for s in symbole if s[3] == wzorzec or s[3].endswith('::' + wzorzec)]
    if len(traf) != 1:
        raise ValueError(f'symbol {wzorzec}: {len(traf)} dopasowan')
    return traf[0]


def szczyt(region, i):
    return region + i * ROZMIAR_SLOTU + STRONA + ROZMIAR_STOSU


def deskryptor_tss(gdt, selektor):
    i = selektor & ~7
    if i + 16 > len(gdt):
        return None
    lo, hi = struct.unpack_from('<QQ', gdt, i)
    baza = ((lo >> 16) & 0xFFFFFF) | (((lo >> 56) & 0xFF) << 24) | ((hi & 0xFFFFFFFF) << 32)
    limit = (lo & 0xFFFF) | (((lo >> 48) & 0xF) << 16)
    return {'typ': (lo >> 40) & 0xF, 'obecny': bool((lo >> 47) & 1), 'dpl': (lo >> 45) & 3, 'baza': baza, 'limit': limit}


def bramka(idt, wektor):
    lo, hi = struct.unpack_from('<QQ', idt, 16 * wektor)
    return {'ist': (lo >> 32) & 7, 'typ': (lo >> 40) & 0xF, 'obecna': bool((lo >> 47) & 1), 'selektor': (lo >> 16) & 0xFFFF,
            'offset': (lo & 0xFFFF) | (((lo >> 48) & 0xFFFF) << 16) | ((hi & 0xFFFFFFFF) << 32)}


def efektywne(cz, korzen, va):
    tab, w, u, nx = korzen, True, True, False
    for poziom in (4, 3, 2, 1):
        e = cz.tablica(tab)[(va >> (12 + 9 * (poziom - 1))) & 511]
        if not e & 1:
            return None
        w, u, nx = w and bool(e & 2), u and bool(e & 4), nx or bool(e >> 63)
        if poziom == 1 or (poziom < 4 and e & A.BIT_PS):
            rozm = 1 << (12 + 9 * (poziom - 1))
            return {'pa': (e & A.MASKA_ADRESU & ~(rozm - 1)) | (va & (rozm - 1)), 'rozmiar': rozm, 'w': w, 'u': u, 'nx': nx}
        tab = e & A.MASKA_ADRESU
    return None


def inspekcja_ist(cz, wej, obszary, rejestry, symbole, wynik_audytu):
    """cz: czytnik tablic (migawka); wej: wejscie audytora (baza, korzenie, pmm); obszary: tss, gdt, idt,
    stosy-awaryjne (bajty); rejestry: parsuj_rejestry_qemu; symbole: parsuj_nm(ELF); wynik_audytu: audytuj_ramki."""
    k, braki = [], []

    def kontrola(nazwa, warunek, **szczegoly):
        k.append({'kontrola': nazwa, 'wynik': 'PASS' if warunek else 'FAIL', **szczegoly})
    for n in ('tss', 'gdt', 'idt', 'stosy-awaryjne'):
        if n not in obszary:
            braki.append(f'brak obszaru {n}')
    if braki or rejestry.get('TR') is None or wej.get('pmm') is None or wej.get('korzenie') is None:
        return {'werdykt': 'NIEKOMPLETNE', 'braki': braki or ['brak TR / PMM / korzeni'], 'kontrole': k}
    try:
        tss_va = symbol(symbole, 'globalny_tss')[0]
    except ValueError as e:
        return {'werdykt': 'NIEKOMPLETNE', 'braki': [str(e)], 'kontrole': k}
    tr = rejestry['TR']
    d = deskryptor_tss(obszary['gdt'], tr['selektor'] or 0)
    kontrola('TR-selektor-niezerowy', bool(tr['selektor']), selektor=tr['selektor'])
    kontrola('GDT-deskryptor-TSS', d is not None and d['obecny'] and d['typ'] in (0x9, 0xB) and d['limit'] >= 0x67,
             deskryptor=d)
    kontrola('TSS-baza==globalny_tss', d is not None and d['baza'] == tss_va == tr['baza'],
             gdt=d and hex(d['baza']), tr=hex(tr['baza']), symbol=hex(tss_va))
    st = obszary['stosy-awaryjne']
    region = struct.unpack_from('<Q', st, 0)[0]
    ramki_tw = [list(struct.unpack_from('<8Q', st, 8 + 64 * i)) for i in range(LICZBA)]
    przygotowane, opublikowane = st[200] == 1, st[201] == 1      # Stan: region, ramki[3][8], bool, bool, ...
    kontrola('stan-IST-opublikowany', przygotowane and opublikowane, przygotowane=przygotowane, opublikowane=opublikowane)
    tss = obszary['tss']
    ist = [struct.unpack_from('<Q', tss, 0x24 + 8 * i)[0] for i in range(7)]
    kontrola('TSS-IST1..3==szczyty-slotow', ist[:3] == [szczyt(region, i) for i in range(LICZBA)],
             ist=[hex(x) for x in ist[:3]], region=hex(region))
    kontrola('TSS-IST4..7==0', ist[3:] == [0, 0, 0, 0], ist=[hex(x) for x in ist[3:]])
    idt = obszary['idt']
    for wekt, nr in WEKTORY.items():
        b = bramka(idt, wekt)
        kontrola(f'IDT-{wekt}->IST{nr}', b['obecna'] and b['ist'] == nr and b['typ'] == 0xE, bramka=b)
    inne = [w for w in range(256) if w not in WEKTORY and bramka(idt, w)['obecna'] and bramka(idt, w)['ist']]
    kontrola('IDT-inne-wektory-bez-IST', not inne, wektory=inne[:16])
    korzenie = [wej['baza']] + list(wej['korzenie'])
    ramki = []
    zle = []
    for i in range(LICZBA):
        baza_slotu = region + i * ROZMIAR_SLOTU
        for j in range(16):
            va = baza_slotu + j * STRONA
            stos = 1 <= j <= 8
            for kor in korzenie:
                try:
                    e = efektywne(cz, kor, va)
                except A.BrakDanych as ex:
                    braki.append(f'region IST {va:#x} w {kor:#x}: {ex}')
                    continue
                if not stos:
                    if e is not None:
                        zle.append({'va': hex(va), 'korzen': hex(kor), 'blad': 'straznik/wypelnienie zmapowane'})
                elif e is None or e['rozmiar'] != STRONA or not e['w'] or e['u'] or not e['nx']:
                    zle.append({'va': hex(va), 'korzen': hex(kor), 'blad': 'strona stosu', 'efektywne': e})
                else:
                    if e['pa'] != ramki_tw[i][j - 1]:
                        zle.append({'va': hex(va), 'korzen': hex(kor), 'blad': 'ramka != twierdzenie jadra',
                                    'pa': hex(e['pa']), 'twierdzenie': hex(ramki_tw[i][j - 1])})
                    if kor == wej['baza']:
                        ramki.append(e['pa'])      # ramki z tablic (niezaleznie od twierdzenia jadra)
    kontrola('region-uklad-uprawnienia-ramki', not zle, bledy=zle[:12], liczba_bledow=len(zle))
    kontrola('ramki-24-rozne', len(ramki) == 24 and len(set(ramki)) == 24, ramek=len(set(ramki)))
    pmm = wej['pmm']
    niep = [hex(p) for p in ramki if not A.bit_mapy(pmm['dostepne'], p >> 12) or A.bit_mapy(pmm['wolne'], p >> 12)]
    kontrola('ramki-przydzielone-w-PMM', not niep, ramki=niep[:8])
    liczone = wynik_audytu.get('_liczone')
    if liczone is None or wynik_audytu.get('werdykt') == 'NIEKOMPLETNE' and not wynik_audytu.get('liscie_fizyczne'):
        braki.append('brak wyniku audytu ramek (liczniki)')
    else:
        aliasy = [hex(p) for p in ramki if liczone.get(p >> 12) != 1]
        kontrola('ramki-bez-innych-mapowan-niebezposrednich', not aliasy, ramki=aliasy[:8])
    werdykt = 'NIEKOMPLETNE' if braki else ('FAIL' if any(x['wynik'] == 'FAIL' for x in k) else 'PASS')
    return {'werdykt': werdykt, 'braki': braki, 'kontrole': k, 'region': hex(region),
            'uwaga': 'inspekcja nie dowodzi przelaczenia stosu; okno wczesnego rozruchu (stosy .bss) poza zakresem'}
