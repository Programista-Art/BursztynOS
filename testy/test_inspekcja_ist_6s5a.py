#!/usr/bin/env python3
"""Faza 6-S.5a-AUD: fikstury inspekcji IST z migawki (narzedzia/brb/inspekcja_ist_6s5a.py) i parsera `nm`.

Swiat: pomiar_audytora_aud_6s5a.zbuduj (region IST 3 x 64 KiB: straznik | 8 stron stosu | straznik | wypelnienie).
Koder TSS / GDT / IDT / g_stosy_awaryjne w tym pliku (niezalezny od parsera inspekcji). Symbole: rzeczywiste wyjscie
`nm` ELF produkcyjnego dff9e44f... (testy/nm_6s5a_ist_wycinek*.txt).
"""
import copy
import importlib.util
import pathlib
import struct
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
# argv[1] (opcjonalnie): katalog modulow (kampania mutacji podmienia jeden modul w kopii katalogu)
sys.path.insert(0, sys.argv[1] if len(sys.argv) > 1 else str(KORZEN / 'narzedzia/brb'))
import audyt_tablic as A  # noqa: E402
import inspekcja_ist_6s5a as I  # noqa: E402

spec = importlib.util.spec_from_file_location('pomiar', KORZEN / 'narzedzia/brb/pomiar_audytora_aud_6s5a.py')
G = importlib.util.module_from_spec(spec)
spec.loader.exec_module(G)
ok = fail = 0


def sprawdz(w, opis):
    global ok, fail
    if w:
        ok += 1
    else:
        fail += 1
        print(f'FAIL {opis}')


# ---- parser nm: rzeczywiste wyjscie z nazwami zawierajacymi odstepy
nm_s = (KORZEN / 'testy/nm_6s5a_ist_wycinek_S.txt').read_text()
nm = (KORZEN / 'testy/nm_6s5a_ist_wycinek.txt').read_text()
sym_s, sym = I.parsuj_nm(nm_s), I.parsuj_nm(nm)
sprawdz(len(sym_s) == len(nm_s.splitlines()) and len(sym) == len(nm.splitlines()), 'N1 kazda linia sparsowana')


def bezpiecznie(fn):
    """Wyjatek w badanym kodzie = jawna porazka asercji (linia FAIL), nie przerwanie fikstur."""
    try:
        return fn()
    except Exception as e:  # noqa: BLE001
        return f'wyjatek {type(e).__name__}: {e}'


sprawdz(bezpiecznie(lambda: I.symbol(sym_s, 'g_stosy_awaryjne')[:2]) == (0xC858A0, 0xE0), 'N2 (anonymous namespace)::g_stosy_awaryjne z rozmiarem')
sprawdz(bezpiecznie(lambda: I.symbol(sym, 'g_stosy_awaryjne')[:2]) == (0xC858A0, None), 'N3 bez rozmiaru')
sprawdz(bezpiecznie(lambda: I.symbol(sym_s, 'kopia_natywna')[3]) == 'PrzyjmijKontraktNatywny(unsigned long, unsigned long)::kopia_natywna',
        'N4 zmienna statyczna funkcji (nazwa z odstepami i nawiasami)')
sprawdz(bezpiecznie(lambda: I.symbol(sym_s, 'globalny_tss')[:3]) == (0xA48000, 0x68, 'B'), 'N5 globalny_tss')
if not isinstance(bezpiecznie(lambda: I.symbol(sym_s, 'globalny_tss')), tuple):
    print(f'[6S5A-AUD-IST] ok={ok} fail={fail} (parser nm nie dziala - dalsze fikstury bez symboli)')
    sys.exit(1)
try:
    I.symbol(sym_s, 'diag_simple(unsigned int, char const*, char const*, unsigned int, bool, char const*, unsigned long) [clone .isra.0]')
    sprawdz(False, 'N6 niejednoznaczny symbol przyjety')
except ValueError:
    sprawdz(True, 'N6')
stary = [l.split()[2] for l in nm.splitlines()]          # parser sesji KVM-2 (blad): ucina nazwe na pierwszej spacji
sprawdz('(anonymous' in stary and '(anonymous namespace)::g_stosy_awaryjne' in [s[3] for s in sym],
        'N7 regresja: split()[2] ucina nazwy; parsuj_nm zachowuje pelna nazwe')

# ---- swiat i koder struktur
s, wej = G.zbuduj(2, 189000, 'legalny')
IST_PA0 = G.POOL_DYN + G.N_DYN * 0x1000
REGION = G.VA_IST
TSS_VA = I.symbol(sym_s, 'globalny_tss')[0]


def koduj(region=REGION, ist=None, typ_tss=0xB, bramki=None, ramki=None, opubl=True, tss_va=TSS_VA):
    gdt = bytearray(0x70)
    lo = 0x67 | ((tss_va & 0xFFFFFF) << 16) | (typ_tss << 40) | (1 << 47) | (((tss_va >> 24) & 0xFF) << 56)
    struct.pack_into('<QQ', gdt, 0x28, lo, tss_va >> 32)
    tss = bytearray(0x68)
    for i, v in enumerate(ist if ist is not None else [I.szczyt(region, i) for i in range(3)] + [0] * 4):
        struct.pack_into('<Q', tss, 0x24 + 8 * i, v)
    idt = bytearray(0x1000)
    for w in range(32):
        nr = (bramki or {}).get(w, I.WEKTORY.get(w, 0))
        off = 0x12D000 + w * 16
        lo = (off & 0xFFFF) | (0x08 << 16) | (nr << 32) | (0xE << 40) | (1 << 47) | (((off >> 16) & 0xFFFF) << 48)
        struct.pack_into('<QQ', idt, 16 * w, lo, off >> 32)
    st = bytearray(0xE0)
    struct.pack_into('<Q', st, 0, region)
    r = ramki or [[IST_PA0 + (i * 8 + j) * 0x1000 for j in range(8)] for i in range(3)]
    for i in range(3):
        struct.pack_into('<8Q', st, 8 + 64 * i, *r[i])
    st[200] = st[201] = 1 if opubl else 0
    return {'tss': bytes(tss), 'gdt': bytes(gdt), 'idt': bytes(idt), 'stosy-awaryjne': bytes(st)}


REJ = {'TR': {'selektor': 0x28, 'baza': TSS_VA, 'limit': 0x67}}
cz = A.CzytnikSlownikowy(s.t)
w_aud = A.audytuj_ramki(cz, wej)
sprawdz(w_aud['werdykt'] == 'PASS', f'swiat legalny {w_aud["werdykt"]} {w_aud["rodzaje"]}')


def kopia_swiata():
    """Kopia tablic z alokatorem tablic ZA istniejacymi (bez nadpisywania tablic swiata)."""
    s2 = G.Swiat.__new__(G.Swiat)
    s2.t = copy.deepcopy(s.t)
    s2.nast_tab = max(s2.t) + 0x1000
    return s2, s2.t


def insp(obszary=None, wej_=None, rej=None, aud=None, tab=None):
    try:
        return I.inspekcja_ist(A.CzytnikSlownikowy(tab or s.t), wej_ or wej, obszary or koduj(), rej or REJ, sym_s, aud or w_aud)
    except Exception as e:  # noqa: BLE001 - wyjatek inspekcji = wynik niepoprawny (FAIL asercji), nie przerwanie
        return {'werdykt': f'wyjatek {type(e).__name__}', 'braki': [str(e)], 'kontrole': [{'kontrola': 'WYJATEK', 'wynik': 'FAIL'}]}


def zle(w):
    return sorted(x['kontrola'] for x in w['kontrole'] if x['wynik'] == 'FAIL')


w = insp()
sprawdz(w['werdykt'] == 'PASS', f'I0 legalny {w["werdykt"]} {zle(w)} {w["braki"]}')
# I1: straznik dolny slotu 1 zmapowany
s2, t = kopia_swiata()
s2.mapuj(wej['baza'], REGION + 0x10000, IST_PA0, G.P | G.W | G.NX | G.G)
sprawdz(zle(insp(tab=t)) == ['region-uklad-uprawnienia-ramki'], f'I1 straznik zmapowany {zle(insp(tab=t))}')
# I1b: strona wypelnienia zmapowana
s2, t = kopia_swiata()
s2.mapuj(wej['baza'], REGION + 0xF000, IST_PA0, G.P | G.W | G.NX | G.G)
sprawdz(zle(insp(tab=t)) == ['region-uklad-uprawnienia-ramki'], 'I1b wypelnienie zmapowane')
# I2: zly IST2 w TSS
sprawdz(zle(insp(koduj(ist=[I.szczyt(REGION, 0), I.szczyt(REGION, 2), I.szczyt(REGION, 2), 0, 0, 0, 0]))) ==
        ['TSS-IST1..3==szczyty-slotow'], 'I2 zly IST2')
sprawdz(zle(insp(koduj(ist=[I.szczyt(REGION, i) for i in range(3)] + [0x1000, 0, 0, 0]))) == ['TSS-IST4..7==0'], 'I2b IST4')
# I3: ramka IST dostepna dla uzytkownika (U na calej sciezce w bazie)
t = copy.deepcopy(s.t)
tab = wej['baza']
for poziom in (4, 3, 2, 1):
    i = ((REGION + 0x1000) >> (12 + 9 * (poziom - 1))) & 511
    t[tab][i] |= G.U
    tab = t[tab][i] & A.MASKA_ADRESU
sprawdz('region-uklad-uprawnienia-ramki' in zle(insp(tab=t)), 'I3 ramka IST z U')
# I4: bramka 18 bez IST; I5: inny wektor z IST
sprawdz(zle(insp(koduj(bramki={18: 0}))) == ['IDT-18->IST3'], 'I4 #MC bez IST')
sprawdz(zle(insp(koduj(bramki={14: 1}))) == ['IDT-inne-wektory-bez-IST'], 'I5 #PF z IST')
sprawdz(zle(insp(koduj(bramki={8: 2}))) == ['IDT-8->IST1'], 'I5b #DF na IST2')
# I6: ramka stosu wolna w PMM
w2 = dict(wej); w2['pmm'] = {'wolne': bytearray(wej['pmm']['wolne']), 'dostepne': wej['pmm']['dostepne']}
f = (IST_PA0 + 0x5000) >> 12
w2['pmm']['wolne'][f >> 3] |= 1 << (f & 7)
sprawdz(zle(insp(wej_=w2)) == ['ramki-przydzielone-w-PMM'], 'I6 ramka wolna w PMM')
# I7: twierdzenie jadra o ramkach rozne od tablic
r = [[IST_PA0 + (i * 8 + j) * 0x1000 for j in range(8)] for i in range(3)]
r[2][7] += 0x100000
sprawdz(zle(insp(koduj(ramki=r))) == ['region-uklad-uprawnienia-ramki'], 'I7 twierdzenie ramek niezgodne')
# I8: typ deskryptora TSS (0x2 = LDT); baza TR inna niz symbol
sprawdz(zle(insp(koduj(typ_tss=0x2))) == ['GDT-deskryptor-TSS'], 'I8 typ deskryptora')
sprawdz(zle(insp(rej={'TR': {'selektor': 0x28, 'baza': TSS_VA + 0x1000, 'limit': 0x67}})) == ['TSS-baza==globalny_tss'], 'I8b baza TR')
sprawdz(zle(insp(rej={'TR': {'selektor': 0, 'baza': TSS_VA, 'limit': 0x67}})) ==
        ['GDT-deskryptor-TSS', 'TR-selektor-niezerowy', 'TSS-baza==globalny_tss'], 'I8c TR zerowy')
sprawdz(zle(insp(koduj(tss_va=TSS_VA + 0x1000), rej={'TR': {'selektor': 0x28, 'baza': TSS_VA + 0x1000, 'limit': 0x67}})) ==
        ['TSS-baza==globalny_tss'], 'I8d GDT i TR zgodne, ale rozne od symbolu globalny_tss')
# I9: ramka stosu z aliasem uzytkownika w klonie (licznik audytora == 2)
s2, t = kopia_swiata()
s2.mapuj(wej['korzenie'][0], 0x6000000000, IST_PA0 + 0x2000, G.P | G.U | G.NX, posrednie=G.P | G.W | G.U)
w_a2 = A.audytuj_ramki(A.CzytnikSlownikowy(t), wej)
sprawdz(zle(insp(tab=t, aud=w_a2)) == ['ramki-bez-innych-mapowan-niebezposrednich'], f'I9 alias U ramki IST {zle(insp(tab=t, aud=w_a2))}')
# I10: brak obszaru / brak wyniku audytu -> NIEKOMPLETNE
o = koduj(); del o['tss']
sprawdz(insp(o)['werdykt'] == 'NIEKOMPLETNE', 'I10 brak TSS')
sprawdz(insp(aud=A.audytuj_ramki_limit('x'))['werdykt'] == 'NIEKOMPLETNE', 'I10b audyt ramek bez wyniku')
t = copy.deepcopy(s.t)
tab = wej['baza']
for poziom in (4, 3, 2):
    tab = t[tab][((REGION + 0x1000) >> (12 + 9 * (poziom - 1))) & 511] & A.MASKA_ADRESU
del t[tab]
sprawdz(insp(tab=t)['werdykt'] == 'NIEKOMPLETNE', 'I10c tablica regionu poza migawka')
# I11: stan nieopublikowany
sprawdz(zle(insp(koduj(opubl=False))) == ['stan-IST-opublikowany'], 'I11 nieopublikowany')

print(f'[6S5A-AUD-IST] ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
