#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-P: testy epok zdarzen diagnostycznych, planu sledzenia, kodu wyjscia sesji i tozsamosci narzedzi.

Deterministyczne, bez QEMU. Model jadra = fikstura_kvm3.EpokiGoscia (lustro diag6s5ar3_epoki.h / zastosuj_latke_r3.py).
  E*  historia epok (atrybucja_tablic_6s5a.historia_epok): epoki kolejne, > 8192 rekordow lacznie, granice pojemnosci,
      przepelnienie i jego historia, brak / duplikat epoki, zla baza sekwencji, reset, licznik, zdarzenia po zamknieciu,
      przejscie TYLKO_STAN i plan kontraktu, semantyka PMM/VMM, zadanie zwolnienia != zwolnienie, uszkodzone naglowki;
  P*  przebiegi koncowe przez pelna fiksture natywna (migawka v3 -> zapis -> odczyt -> porownaj / CLI);
  S*  adapter: rozliczenie okien zdarzen przy brakach migawek, jednoznaczny kod wyjscia (budzet), kontrakt v1 odrzucony;
  N*  tozsamosc narzedzi: manifest (pliki, zaleznosci, zaladowane moduly), kontrakt v2, migawka vs manifest.
Uzycie: test_epoki_kvm3p.py KATALOG_ROBOCZY [KATALOG_MODULOW]
"""
import contextlib
import copy
import io
import json
import os
import pathlib
import sys
import types

KORZEN = pathlib.Path(__file__).resolve().parents[1]
MODULY = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else KORZEN / 'narzedzia/brb')
sys.path.insert(0, str(MODULY))
sys.path.insert(1, str(KORZEN / 'testy'))
import migawka_6s5a as M  # noqa: E402
import atrybucja_tablic_6s5a as T  # noqa: E402
import sesja_kvm3_6s5a as S  # noqa: E402
import manifest_narzedzi_kvm3p as MN  # noqa: E402
import kontrakt_kvm3_6s5a as KG  # noqa: E402
import uklad_jadra_kvm3 as UK  # noqa: E402
import fikstura_kvm3 as F  # noqa: E402

# fikstura wstawia repozytoryjne narzedzia/brb na poczatek sys.path: badane moduly MUSZA pochodzic z KATALOG_MODULOW
# (inaczej mutant bylby cicho zastapiony oryginalem - falszywy przezywajacy)
sys.path.insert(0, str(MODULY))
_obce = [n for n, m in (('M', M), ('T', T), ('S', S), ('MN', MN), ('KG', KG), ('UK', UK))
         if pathlib.Path(m.__file__).resolve().parent != MODULY.resolve()]
for _n in ('migawka_6s5a', 'atrybucja_tablic_6s5a', 'sesja_kvm3_6s5a', 'manifest_narzedzi_kvm3p', 'kontrakt_kvm3_6s5a',
           'uklad_jadra_kvm3', 'audyt_tablic'):
    if _n in sys.modules and pathlib.Path(sys.modules[_n].__file__).resolve().parent != MODULY.resolve():
        _obce.append(_n)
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
    print(f'[6S5A-KVM3P] ok={ok} fail={fail + 1}')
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


def cli(modul, *argv):
    stare = sys.argv
    sys.argv = ['x', *map(str, argv)]
    try:
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            return modul.main()
    except SystemExit as e:
        return e.code
    finally:
        sys.argv = stare


U3 = F.UKLAD_DIAG3
PUNKTY = ['K0-baza', 'K1-A-B-zywe', 'K2-po-zakonczeniu-A', 'K2b-po-zakonczeniu-B', 'K3-po-F1']


def bezpiecznie(fn):
    try:
        return fn()
    except Exception as e:  # noqa: BLE001
        return f'wyjatek {type(e).__name__}: {e}'


def mig(obraz, numer, punkt=None, u=None):
    return {'meta': {'uklad': {'diag': u or U3}, 'artefakty': {'punkt': punkt or PUNKTY[numer], 'numer_punktu': numer}},
            'obszary': {} if obraz is None else {'diag-zdarzenia': obraz}}


def hist(a, b, kontrakt=None):
    return T.historia_epok(a, b, kontrakt)


def problem(h, fragment):
    return h[2].get('status') == 'NIEKOMPLETNA' and any(fragment in x for x in h[1]) and h[0] is None


def sesja(okna):
    """okna: lista (liczba zdarzen w epoce, tryb nastepnej) -> lista migawek (obraz po zamknieciu punktu i)."""
    g = F.EpokiGoscia()
    g.uzbroj()
    obrazy, stany = [], []
    pa = 0x10000000
    for i, (n, tryb) in enumerate(okna):
        for _ in range(n):
            g.zapisz(1, pa)
            pa += 0x1000
        g.zamknij(i, nazwa(i))
        obrazy.append(mig(g.obraz(), i, nazwa(i)))
        stany.append(copy.deepcopy(g))
        g.otworz(i, tryb)
    SESJA_STANY[:] = stany
    return g, obrazy


SESJA_STANY = []


def nazwa(i):
    return PUNKTY[i] if i < len(PUNKTY) else f'P{i}'


# ======================================================================== E1-E3: epoki kolejne, > 8192 lacznie, granice
g, ob = sesja([(5, 1), (7, 1), (3, 1)])
h = hist(ob[0], ob[1])
sprawdz(h[2]['status'] == 'KOMPLETNA' and len(h[0]) == 7 and [z['numer'] for z in h[0]] == list(range(6, 13)) and not h[1],
        f'E1 epoki kolejne: KOMPLETNA, numery globalne 6..12 {h[2]}')
h = hist(ob[1], ob[2])
sprawdz(h[2]['status'] == 'KOMPLETNA' and [z['numer'] for z in h[0]] == [13, 14, 15] and h[2]['pierwszy_numer'] == 13,
        'E1b sekwencja globalna ciagla miedzy epokami, indeks lokalny od 0')
g, ob = sesja([(6000, 1), (6000, 1), (6000, 1), (1, 1)])
hs = [hist(ob[i], ob[i + 1]) for i in range(3)]
sprawdz(all(x[2]['status'] == 'KOMPLETNA' for x in hs) and hs[1][0][-1]['numer'] == 18000 and hs[2][0][0]['numer'] == 18001 and
        sum(len(x[0]) for x in hs) == 12001, 'E2 > 8192 rekordow lacznie w wielu epokach, kazda KOMPLETNA, sekwencja ciagla')
for n, st, opis in ((8191, 'KOMPLETNA', 'pojemnosc-1'), (8192, 'KOMPLETNA', 'dokladnie pelny'), (8193, 'NIEKOMPLETNA', 'przepelnienie o 1')):
    g, ob = sesja([(1, 1), (n, 1)])
    h = hist(ob[0], ob[1])
    dod = (len(h[0]) == n and h[2]['wykorzystanie'] == round(n / 8192, 4)) if st == 'KOMPLETNA' else problem(h, 'PRZEPELNIENIE')
    sprawdz(h[2]['status'] == st and dod, f'E3 granica {opis} ({n}): {h[2]["status"]} {h[1][:1]}')

# ======================================================================== E4: historia przepelnien
g, ob = sesja([(1, 1), (8200, 1), (10, 1)])
h1, h2 = hist(ob[0], ob[1]), hist(ob[1], ob[2])
sprawdz(problem(h1, 'PRZEPELNIENIE') and h2[2]['status'] == 'KOMPLETNA' and h2[2]['odrzucone_lacznie'] == 8,
        'E4 epoka przepelniona pozostaje NIEKOMPLETNA mimo poprawnej epoki pozniejszej (historia zachowana)')
S2 = SESJA_STANY[2]                      # stan goscia w chwili zamkniecia punktu 2 (epoka 2 poprawna)
sprawdz(hist(ob[1], mig(S2.obraz(), 2))[2]['status'] == 'KOMPLETNA', 'E4b kontrola: obraz epoki 2 bez zmian -> KOMPLETNA')
for nad, opis in (({'odrzucone_lacznie': 0}, 'wyzerowane odrzucone_lacznie'), ({'maska_przepelnionych': 0}, 'wyzerowana maska'),
                  ({'epoki_przepelnione': 0}, 'wyzerowany licznik epok')):
    hx = hist(ob[1], mig(S2.obraz(**nad), 2))
    sprawdz(problem(hx, 'historia przepelnien'), f'E4c {opis} (wymazana historia epoki 1) -> NIEKOMPLETNA {hx[1][:1]}')

g, ob = sesja([(1, 1), (8195, 1), (1, 1)])
A1s, A2s = SESJA_STANY[1], SESJA_STANY[2]
for nad, opis in (({'maska_przepelnionych': 0}, 'odrzucenia epoki bez bitu maski'),
                  ({'odrzucone_lacznie': 0}, 'odrzucone_lacznie < odrzucone epoki')):
    a_ = mig(A1s.obraz(**nad), 1)
    b_ = mig(A2s.obraz(**nad), 2)
    sprawdz(hist(a_, b_)[2]['status'] == 'NIEKOMPLETNA', f'E4d naglowek przed niespojny ({opis}), para spojna -> NIEKOMPLETNA')
sprawdz(hist(mig(A1s.obraz(), 1), mig(A2s.obraz(), 2))[2]['status'] == 'KOMPLETNA', 'E4d kontrola: para po epoce przepelnionej -> KOMPLETNA')

# ======================================================================== E5-E12: braki, duplikaty, reset, liczniki
g, ob = sesja([(2, 1), (2, 1), (2, 1)])
sprawdz(problem(hist(ob[0], ob[2]), 'brak epok posrednich'), 'E5 brak migawki posredniej (K0 -> K2) -> NIEKOMPLETNA')
# E7 brak epoki: jadro nie otworzylo epoki po K1 (epoka 1 zamknieta ponownie w K2)
g = F.EpokiGoscia(); g.uzbroj(); g.zapisz(1, 0x1000); g.zamknij(0, PUNKTY[0]); A0 = mig(g.obraz(), 0); g.otworz(0)
g.zapisz(1, 0x2000); g.zamknij(1, PUNKTY[1]); A1 = mig(g.obraz(), 1)
g.zapisz(1, 0x3000); g.zamknij(2, PUNKTY[2]); A2 = mig(g.obraz(), 2)
sprawdz(hist(A0, A1)[2]['status'] == 'KOMPLETNA' and problem(hist(A1, A2), 'epoka'), 'E7 brakujaca epoka (brak otwarcia) -> NIEKOMPLETNA')
# E8 duplikat epoki: migawka po == ta sama epoka co przed
sprawdz(problem(hist(A1, mig(A1['obszary']['diag-zdarzenia'], 2)), 'epoka'), 'E8 duplikat epoki -> NIEKOMPLETNA')
# E9 zla baza sekwencji
g, ob = sesja([(4, 1), (4, 1)])
obr = ob[1]['obszary']['diag-zdarzenia']
zle = bytearray(obr)
import struct  # noqa: E402
struct.pack_into('<Q', zle, U3['db_baza_sekwencji'], 3)
struct.pack_into('<Q', zle, U3['db_sekwencja'], 7)
for i in range(4):
    struct.pack_into('<Q', zle, U3['db_zdarzenia'] + 40 * i, 4 + i)
sprawdz(problem(hist(ob[0], mig(bytes(zle), 1)), 'nieciaglosc'), 'E9 baza sekwencji != sekwencja epoki poprzedniej -> NIEKOMPLETNA')
# E10 nieoczekiwany reset (ponowne uzbrojenie miedzy punktami)
g = F.EpokiGoscia(); g.uzbroj(); g.zapisz(1, 0x1000); g.zamknij(0, PUNKTY[0]); B0 = mig(g.obraz(), 0); g.otworz(0)
g.uzbroj(); g.zapisz(1, 0x2000); g.zamknij(1, PUNKTY[1]); B1 = mig(g.obraz(), 1)
sprawdz(hist(B0, B1)[2]['status'] == 'NIEKOMPLETNA', 'E10 reset bufora miedzy punktami -> NIEKOMPLETNA')
# E11 licznik poza zakresem / zapisane > pojemnosc
g, ob = sesja([(1, 1), (2, 1)])
S1 = SESJA_STANY[1]
for nad, opis in (({'sekwencja': 1 << 63, 'baza_sekwencji': (1 << 63) - 2}, 'sekwencja 2^63'),
                  ({'zapisane': 8193}, 'zapisane > pojemnosc'), ({'odrzucone_lacznie': 1 << 62}, 'odrzucone_lacznie 2^62')):
    sprawdz(hist(ob[0], mig(S1.obraz(**nad), 1))[2]['status'] == 'NIEKOMPLETNA', f'E11 {opis} -> NIEKOMPLETNA')
# E11b liczniki poza zakresem, ale spojne w parze (tylko kontrola zakresu moze wykryc)
H = 1 << 62
ga = F.EpokiGoscia(); ga.uzbroj(); ga.h.update(epoka=0, baza_sekwencji=H, sekwencja=H + 1, zapisane=1, stan=2, punkt_konca=0,
                                                punkt_nazwa=PUNKTY[0])
xa = mig(ga.obraz(rekordy=[(H + 1, 0x1000, 0, 0x1000, 1, 0)]), 0)
ga.h.update(epoka=1, punkt_poczatku=0, baza_sekwencji=H + 1, sekwencja=H + 2, zapisane=1, punkt_konca=1, punkt_nazwa=PUNKTY[1])
xb = mig(ga.obraz(rekordy=[(H + 2, 0x2000, 0, 0x1000, 1, 0)]), 1)
sprawdz(problem(hist(xa, xb), 'licznik'), 'E11b licznik >= 2^62 przy spojnej parze -> NIEKOMPLETNA')
gb = F.EpokiGoscia(); gb.uzbroj(); gb.h.update(stan=2, punkt_konca=0, punkt_nazwa=PUNKTY[0]); xa2 = mig(gb.obraz(), 0)
gb.h.update(epoka=1, punkt_poczatku=0, baza_sekwencji=0, sekwencja=8193, zapisane=8193, punkt_konca=1, punkt_nazwa=PUNKTY[1])
sprawdz(problem(hist(xa2, mig(gb.obraz(rekordy=[]), 1)), 'zapisane > pojemnosc'),
        'E11c zapisane > pojemnosc przy spojnych licznikach -> NIEKOMPLETNA (bez czytania poza buforem)')
# E12 zdarzenie po zamknieciu epoki (po przechwyceniu migawki) -> nieciaglosc w nastepnej epoce
g = F.EpokiGoscia(); g.uzbroj(); g.zapisz(1, 0x1000); g.zamknij(0, PUNKTY[0]); C0 = mig(g.obraz(), 0)
g.zapisz(1, 0x9000)                      # po przechwyceniu, przed otwarciem
g.otworz(0); g.zapisz(1, 0x2000); g.zamknij(1, PUNKTY[1]); C1 = mig(g.obraz(), 1)
sprawdz(problem(hist(C0, C1), 'nieciaglosc'), 'E12 zdarzenie po zamknieciu epoki (utracone) -> NIEKOMPLETNA')

# ======================================================================== E13-E14: TYLKO_STAN i plan kontraktu
NK = F.Natywna(2, 2000)
PLAN_P = ['PELNY'] * 5
PLAN_T = ['PELNY'] * 4 + ['TYLKO_STAN']
K_T = NK.kontrakt(punkty=PUNKTY, sledzenie=PLAN_T)
K_P = NK.kontrakt(punkty=PUNKTY, sledzenie=PLAN_P)
g, ob = sesja([(1, 1), (1, 1), (1, 1), (1, 2)])   # po K2b (punkt 3) epoka 4 w trybie TYLKO_STAN
for _ in range(500):
    g.zapisz(1, 0x5000)                  # operacje w TYLKO_STAN: tylko licznik, bez rekordow
g.zamknij(4, PUNKTY[4])
ob4 = mig(g.obraz(), 4)
G4 = copy.deepcopy(g)
h = hist(ob[3], ob4, K_T)
sprawdz(h[2]['status'] == 'CELOWO_NIEZBIERANA' and h[0] is None and not h[1] and h[2]['nieobserwowane'] == 500,
        f'E13 przejscie do TYLKO_STAN zgodne z planem -> CELOWO_NIEZBIERANA {h[2]}')
sprawdz(problem(hist(ob[3], ob4, K_P), 'plan'), 'E13b TYLKO_STAN wbrew planowi PELNY -> NIEKOMPLETNA')
sprawdz(problem(hist(ob[2], ob[3], dict(K_T, sledzenie=['PELNY'] * 3 + ['TYLKO_STAN'] * 2)), 'plan'),
        'E13c PELNY wbrew planowi TYLKO_STAN -> NIEKOMPLETNA')
h = hist(ob[3], ob4)
sprawdz(h[2]['status'] == 'CELOWO_NIEZBIERANA' and 'NIEZWERYFIKOWANY' in h[2].get('plan', ''), 'E13d bez kontraktu: plan niezweryfikowany jawnie')
g5 = copy.deepcopy(G4); g5.otworz(4, 1); g5.zapisz(1, 0x6000); g5.zamknij(5, 'P5')
sprawdz(problem(hist(ob4, mig(g5.obraz(), 5, 'P5')), 'powrot'), 'E13e powrot TYLKO_STAN -> PELNY -> NIEKOMPLETNA')
sq = G4.h['sekwencja']
sfal = mig(G4.obraz(zapisane=1, sekwencja=sq + 1, rekordy=[(sq + 1, 0x5000, 0, 0x1000, 1, 0)]), 4)
sprawdz(hist(ob[3], sfal, K_T)[2]['status'] == 'NIEKOMPLETNA', 'E13f epoka TYLKO_STAN z rekordami -> NIEKOMPLETNA')
sprawdz(problem(hist(ob[3], ob4, NK.kontrakt(punkty=PUNKTY)), 'kontrakt v1'), 'E13g kontrakt v1 dla bufora epok -> NIEKOMPLETNA')

# ======================================================================== E15-E16: semantyka PMM/VMM, zwolnienia
g = F.EpokiGoscia(); g.uzbroj(); g.zamknij(0, PUNKTY[0]); D0 = mig(g.obraz(), 0); g.otworz(0)
g.tablica(0x7000)
g.zwolnij(0x8000, wynik=0)               # zadanie odrzucone (straznik / podwojne)
g.zwolnij(0x9000, wynik=1)
g.zapisz(4, 0x9000); g.zwolnij(0x9000, wynik=1)
g.zapisz(6, 0xA000, poziom=4); g.zapisz(9, 0xA000, poziom=3)
g.zapisz(7, 0, poziom=1)
g.zamknij(1, PUNKTY[1]); D1 = mig(g.obraz(), 1)
h = hist(D0, D1)
rz = [z['rodzaj'] for z in h[0]] if h[0] else []
sprawdz(h[2]['status'] == 'KOMPLETNA' and rz[:2] == [1, 3], f'E15 przydzial tablicy: osobne rekordy PMM (1) i VMM (3) {rz[:3]}')
sprawdz(rz.count(2) == 3 and rz.count(8) == 3 and rz.count(4) == 1 and rz.count(7) == 1, 'E15b zadania, wyniki, VMM i nieudany przydzial zachowane')
# E16 bledna interpretacja zwolnien
for rek, opis in (([(2, 2, 0x8000, 0, 0x1000, 2, 0)], 'zadanie bez wyniku'),
                  ([(2, 2, 0x8000, 0, 0x1000, 8, 1)], 'wynik bez zadania'),
                  ([(2, 2, 0x8000, 0, 0x1000, 2, 0), (3, 3, 0x9000, 0, 0x1000, 8, 1)], 'wynik dla innego adresu'),
                  ([(2, 2, 0xA000, 0, 0x1000, 6, 2), (3, 3, 0xA000, 0, 0x1000, 9, 3)], 'wynik ciagly > zadanie'),
                  ([(2, 2, 0x8000, 0, 0x1000, 2, 0), (3, 3, 0x8000, 0, 0x1000, 8, 2)], 'wynik poza 0/1 (po zadaniu)')):
    rr = [r[1:] for r in rek]
    g = F.EpokiGoscia(); g.uzbroj(); g.zapisz(1, 0x1000); g.zamknij(0, PUNKTY[0]); X0 = mig(g.obraz(), 0); g.otworz(0)
    g.h.update(sekwencja=1 + len(rr), zapisane=len(rr), stan=2, punkt_konca=1, punkt_nazwa=PUNKTY[1])
    sprawdz(hist(X0, mig(g.obraz(rekordy=rr), 1))[2]['status'] == 'NIEKOMPLETNA', f'E16 {opis} -> NIEKOMPLETNA')

# ======================================================================== E17-E19: naglowki, rekordy, brak surowego bufora
g, ob = sesja([(2, 1), (3, 1)])
gz = SESJA_STANY[1]
sprawdz(hist(ob[0], mig(gz.obraz(), 1))[2]['status'] == 'KOMPLETNA', 'E17 kontrola: obraz bez zmian -> KOMPLETNA')
zly = [({'magia': 1}, 'magia'), ({'wersja': 1}, 'wersja'), ({'pojemnosc': 64}, 'pojemnosc != uklad'), ({'stan': 1}, 'epoka otwarta'),
       ({'uzbrojony': 0}, 'nieuzbrojony'), ({'tryb': 3}, 'nieznany tryb'), ({'punkt_nazwa': 'K9-inny'}, 'nazwa punktu'),
       ({'punkt_nazwa': b'K1-A-B-zywe\x00XX'}, 'smieci po NUL'), ({'punkt_konca': 5}, 'punkt_konca'), ({'epoka': 3}, 'epoka != punkt'),
       ({'punkt_poczatku': 7}, 'punkt_poczatku'), ({'nieobserwowane': 1}, 'PELNY z nieobserwowanymi'),
       ({'odrzucone': 1, 'sekwencja': gz.h['sekwencja'] + 1}, 'odrzucenia bez maski')]
for nad, opis in zly:
    sprawdz(hist(ob[0], mig(gz.obraz(**nad), 1))[2]['status'] == 'NIEKOMPLETNA', f'E17 naglowek: {opis} -> NIEKOMPLETNA')
# E17b epoki przesuniete wzgledem punktow (spojne w parze) - tylko powiazanie epoka == punkt wykrywa
ga0 = SESJA_STANY[0]
sprawdz(hist(mig(ga0.obraz(epoka=5, punkt_poczatku=4), 0), mig(gz.obraz(epoka=6, punkt_poczatku=5), 1))[2]['status'] == 'NIEKOMPLETNA',
        'E17b epoki przesuniete wzgledem numerow punktow -> NIEKOMPLETNA')
sprawdz(problem(hist(ob[0], mig(gz.obraz(sekwencja=gz.h['sekwencja'] + 5), 1)), 'liczniki niespojne'),
        'E17c sekwencja - baza != zapisane + odrzucone -> NIEKOMPLETNA')
rr = list(gz.rek)
for zmiana, opis in ((lambda r: (r[0] + 1,) + r[1:], 'luka numeracji'), (lambda r: r[:4] + (10, 0), 'nieznany rodzaj'),
                     (lambda r: r[:1] + (r[1] + 1,) + r[2:], 'pa niewyrownany'), (lambda r: r[:5] + (3,), 'poziom dla rodzaju 1')):
    x = list(rr); x[1] = zmiana(x[1])
    sprawdz(hist(ob[0], mig(gz.obraz(rekordy=x), 1))[2]['status'] == 'NIEKOMPLETNA', f'E18 rekord: {opis} -> NIEKOMPLETNA')
sprawdz(problem(hist(ob[0], mig(None, 1)), 'brak surowego bufora'), 'E19 brak surowego bufora w migawce -> NIEKOMPLETNA')
sprawdz(problem(hist(ob[0], mig(gz.obraz()[:-40], 1)), 'dlugosc'), 'E19b bufor obciety -> NIEKOMPLETNA')
sprawdz(problem(hist(mig(ob[0]['obszary']['diag-zdarzenia'], 0, u=dict(U3, db_rozmiar=1)), ob[1]), 'rozne uklady'),
        'E19c rozne uklady bufora w parze -> NIEKOMPLETNA')

# ======================================================================== P*: przebiegi koncowe przez pelna fiksture
N0 = F.Natywna(2, 2000, diagnostyczny=True, format_diag=3)
sprawdz(N0.u['diag']['format'] == 3 and N0.u['symbole']['g_diag6s5ar_bufor'] == 0xE40000, 'P0 uklad diag v3 fikstury')


def para3(bufor_a, bufor_b, swiat_b, nazwa, pa=None, pb=None, swiat_a=None):
    na = F.Natywna(swiat=swiat_a or (N0.s, N0.wej), diagnostyczny=True, format_diag=3, bufor3=bufor_a)
    nb = F.Natywna(swiat=swiat_b, diagnostyczny=True, format_diag=3, bufor3=bufor_b)
    a, b = ROB / f'{nazwa}-przed', ROB / f'{nazwa}-po'
    M.zapisz_migawke(M.zbierz_migawke(na.zrodlo(), na.u, na.dodatki(punkt=pa or PUNKTY[0], numer=PUNKTY.index(pa or PUNKTY[0]))), a)
    M.zapisz_migawke(M.zbierz_migawke(nb.zrodlo(), nb.u, nb.dodatki(punkt=pb or PUNKTY[1], numer=PUNKTY.index(pb or PUNKTY[1]))), b)
    return a, b


def swiat_z_tablica(baza=None, POZA=0x7B005000):
    s0, wej0 = baza or (N0.s, N0.wej)
    sB = F.G.Swiat.__new__(F.G.Swiat)
    sB.t = copy.deepcopy(s0.t)
    sB.nast_tab = max(sB.t) + 0x1000
    sB.baza = s0.baza
    wejB = copy.deepcopy(wej0)
    k = sB.nowa()
    for i in range(256, 512):
        sB.t[k][i] = sB.t[s0.baza][i]
    # POZA: ramka nie-tablica, nie-lisc - wyjasnic ja moze tylko pochodzenie ze zdarzenia
    wolne = bytearray(wejB['pmm']['wolne'])
    for pa in (k, POZA):
        wolne[(pa >> 12) >> 3] &= ~(1 << ((pa >> 12) & 7))
    wejB['pmm']['wolne'] = bytes(wolne)
    wejB['korzenie'].append(k)
    wejB['liczba_rejestru'] += 1
    return (sB, wejB), k, POZA


SWB, KB, POZA = swiat_z_tablica()
g = F.EpokiGoscia(cr3=N0.wej['baza']); g.uzbroj(); g.zamknij(0, PUNKTY[0]); BA = g.obraz(); g.otworz(0)
g.tablica(KB); g.zapisz(1, POZA); g.zamknij(1, PUNKTY[1]); BB = g.obraz()
a, b = para3(BA, BB, SWB, 'p1')
kod = cli(T, a, b, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'p1.json')
w = json.loads((ROB / 'p1.json').read_text())
sprawdz(kod == 0 and w['werdykt_atrybucji'] == 'WYJASNIONE' and w['historia_zdarzen']['status'] == 'KOMPLETNA' and
        w['atrybucja_przydzielonych']['pochodzenie-ze-zdarzenia'] == [hex(POZA)] and
        w['zdarzenia']['wg_rodzaju']['pmm-przydzial'] == 2 and w['zdarzenia']['wg_rodzaju']['vmm-tablica-przydzial'] == 1,
        f'P1 historia KOMPLETNA (v3): WYJASNIONE kod 0, pochodzenie ze zdarzenia {kod} {w.get("braki")}')
g2 = copy.deepcopy(g); g2.otworz(1, 2)
for _ in range(10):
    g2.zapisz(1, 0x5000)
g2.zamknij(2, PUNKTY[2]); BC = g2.obraz()
a2, c2 = para3(BB, BC, SWB, 'p2', PUNKTY[1], PUNKTY[2], swiat_a=SWB)
kod = cli(T, a2, c2, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'p2.json')
w = json.loads((ROB / 'p2.json').read_text())
sprawdz(kod == 4 and w['werdykt_atrybucji'] == 'WYJASNIONE-STANOWO' and w['zdarzenia'] is None and
        w['historia_zdarzen']['status'] == 'CELOWO_NIEZBIERANA', f'P2 przedzial celowo nieobserwowany: WYJASNIONE-STANOWO kod 4, bez zdarzen {kod}')
# P2b: ten sam przedzial z ramka wymagajaca pochodzenia ze zdarzenia -> NIEWYJASNIONE (stan nie zastapi historii)
SWC, KC, POZA_C = swiat_z_tablica(SWB, 0x7B006000)
a3, c3 = para3(BB, BC, SWC, 'p2b', PUNKTY[1], PUNKTY[2], swiat_a=SWB)
w = T.porownaj(M.wczytaj_migawke(a3), M.wczytaj_migawke(c3))
sprawdz(w['werdykt_atrybucji'] == 'NIEWYJASNIONE' and hex(POZA_C) in w['atrybucja_przydzielonych']['niewyjasniona'],
        f'P2b TYLKO_STAN: ramka bez tablicy/lisci nie jest wyjasniona bez historii {w["werdykt_atrybucji"]}')
g3 = copy.deepcopy(g); g3.otworz(1, 1)
for i in range(8193):
    g3.zapisz(1, 0x20000000 + i * 0x1000)
g3.zamknij(2, PUNKTY[2]); BD = g3.obraz()
a4, d4 = para3(BB, BD, SWB, 'p3', PUNKTY[1], PUNKTY[2], swiat_a=SWB)
kod = cli(T, a4, d4, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'p3.json')
w = json.loads((ROB / 'p3.json').read_text())
sprawdz(kod == 2 and any('PRZEPELNIENIE' in x for x in w['braki']), f'P3 przepelnienie epoki w pelnym przebiegu -> NIEKOMPLETNE kod 2: {kod}')
m = M.wczytaj_migawke(b)
sprawdz(len(m['obszary']['diag-zdarzenia']) == U3['db_rozmiar'] and m['zrodla']['diag-zdarzenia']['kompletne'],
        'P4 migawka v3: surowy bufor epok zapisany i zweryfikowany schematem dlugosci')

# ======================================================================== S*: adapter
class KtxA:
    def __init__(self, k):
        self.kontrakt = k


P = S.Przechwytywanie(None, ROB, KtxA({'punkty': PUNKTY, 'sledzenie': PLAN_T}), lambda: '')
P.rekordy = [{'punkt': PUNKTY[0], 'status': 'PRZECHWYCONY'}, {'punkt': PUNKTY[1], 'status': 'NIEUDANY'},
             {'punkt': PUNKTY[2], 'status': 'PRZECHWYCONY'}, {'punkt': PUNKTY[3], 'status': 'PRZECHWYCONY'},
             {'punkt': PUNKTY[4], 'status': 'PRZECHWYCONY'}]
r = P.rozliczenie()
ok_ = [o['historia_zdarzen'][:4] for o in r['okna_zdarzen']]
sprawdz(r['werdykt_przechwycenia'] == 'NIEKOMPLETNE' and ok_[0] == 'NIEK' and ok_[1] == 'NIEK' and ok_[2] == 'DO-A' and ok_[3] == 'CELO',
        f'S1 nieudana publikacja migawki: oba sasiednie okna NIEKOMPLETNE, przedzial TYLKO_STAN jawny {ok_}')
P.rekordy = [x for x in P.rekordy if x['punkt'] != PUNKTY[1]]
r = P.rozliczenie()
sprawdz(r['nieobsluzone'] == [PUNKTY[1]] and r['okna_zdarzen'][0]['historia_zdarzen'].startswith('NIEKOMPLETNE'),
        'S1b pominiety punkt: brak migawki -> okno NIEKOMPLETNE')
baza = {'rozruch': 'SUKCES', 'test': 'SUKCES', 'rozliczenie': {'werdykt_przechwycenia': 'KOMPLETNE'}, 'iso_po': 'NIEZMIENIONE'}
w = dict(baza)
sprawdz(S.kod_wyjscia(w) == 0 and w['status_sesji']['status'] == 'PRZECHWYCENIE-KOMPLETNE' and 'nie jest akceptacja' in w['status_sesji']['uwaga'],
        'S2 komplet: kod 0 = przechwycenie kompletne (nie akceptacja)')
for zm, opis in (({'test': 'BUDZET-WYCZERPANY'}, 'BUDZET-WYCZERPANY'), ({'budzet_przekroczony': True}, 'budzet przekroczony'),
                 ({'test': 'QEMU-ZAKONCZONY:-9'}, 'QEMU zabite'), ({'rozliczenie': {'werdykt_przechwycenia': 'NIEKOMPLETNE'}}, 'punkty'),
                 ({'iso_po': 'ZMIENIONE'}, 'ISO zmienione'), ({'rozruch': None}, 'brak rozruchu'), ({'test': None}, 'brak testu')):
    w = dict(baza, **zm)
    sprawdz(S.kod_wyjscia(w) == 2 and w['status_sesji']['status'] == 'NIEKOMPLETNA' and w['status_sesji']['powody'],
            f'S3 {opis} -> kod 2 NIEKOMPLETNA')
zr = (MODULY / 'sesja_kvm3_6s5a.py').read_text()
main_src = zr[zr.index('def main('):]
sprawdz("return w['kod_wyjscia']" in main_src and '\n            return 0\n' not in main_src and 'KOD_NA_SUCHO' in main_src,
        'S4 main: kod wyjscia z kod_wyjscia(), brak bezwarunkowego return 0, kontrola na sucho kod 10')
KV1 = ROB / 'kontrakt-v1.json'
F.kontrakt_do_pliku(NK.kontrakt(punkty=PUNKTY), KV1)
ARG = ('--iso', 'x', '--elf', 'x', '--stripped', 'x', '--efi', 'x', '--uklad', 'x', '--katalog', ROB / 'sesje')
kod = bezpiecznie(lambda: cli(S, '--kontrakt', KV1, *ARG))
sprawdz(kod == 4 and not (ROB / 'sesje').exists(), f'S5 adapter odrzuca kontrakt v1 przed czymkolwiek (kod 4): {kod}')
kt = NK.kontrakt(punkty=PUNKTY, sledzenie=PLAN_T)
kt['narzedzia']['pliki']['migawka_6s5a.py'] = '0' * 64
KT = ROB / 'kontrakt-v2-zly-manifest.json'
F.kontrakt_do_pliku(kt, KT)
kod = bezpiecznie(lambda: cli(S, '--kontrakt', KT, *ARG))
sprawdz(kod == 4 and not (ROB / 'sesje').exists(), f'S7 adapter odrzuca kontrakt v2 z niezgodnym manifestem narzedzi (kod 4): {kod}')
kv2 = NK.kontrakt(punkty=PUNKTY, sledzenie=PLAN_T)
art = S.Kontekst(kv2, NK.u, {}, None, None).artefakty(PUNKTY[0], 0)
sprawdz(art.get('narzedzia_manifest_sha256') == M.sha256_json(kv2['narzedzia']) and art.get('narzedzia_commit') == 'b' * 40,
        'S6 artefakty migawki (kontrakt v2): skrot manifestu narzedzi i commit narzedzi')

# ======================================================================== N*: tozsamosc narzedzi
man = MN.zbuduj(kat=MODULY)
sprawdz(not MN.sprawdz(man, MODULY) and {'sesja_kvm3_6s5a.py', 'migawka_6s5a.py', 'straznik_zasobow_6r.py', 'uruchom_ovmf.py',
                                          'blokada_qemu.py', 'manifest_narzedzi_kvm3p.py'} <= set(man['pliki']),
        f'N1 manifest: zaleznosci przechodnie (import + skrypty podprocesow) {len(man["pliki"])}')
zs = ROB / 'zalezny.py'
zs.write_text("import json\nimport migawka_6s5a\nSKRYPT = 'uruchom_ovmf.py'\nINNY = 'nie_istnieje_xyz.py'\n", encoding='utf-8')
sprawdz(MN.zaleznosci(zs, MODULY) == ['migawka_6s5a', 'uruchom_ovmf'],
        f'N1b zaleznosci: import lokalny + literal skryptu podprocesu; stdlib i nieistniejace pominiete {MN.zaleznosci(zs, MODULY)}')
m2 = copy.deepcopy(man); m2['pliki']['migawka_6s5a.py'] = '0' * 64
sprawdz(any('migawka_6s5a.py' in x for x in MN.sprawdz(m2, MODULY)), 'N2 skrot pliku != manifest -> blad')
m3 = copy.deepcopy(man); m3['pliki'].pop('blokada_qemu.py')
sprawdz(any('spoza manifestu' in x and 'blokada_qemu' in x for x in MN.sprawdz(m3, MODULY)), 'N3 zaleznosc przechodnia spoza manifestu -> blad')
falsz = types.SimpleNamespace(__file__=str(MODULY / 'migawka_6s5a.py'))
obcy = types.SimpleNamespace(__file__=str(MODULY / 'pomiar_audytora_aud_6s5a.py'))
r1 = bezpiecznie(lambda: MN.sprawdz_zaladowane(m2, MODULY, {'migawka_6s5a': falsz}))
r2 = bezpiecznie(lambda: MN.sprawdz_zaladowane(man, MODULY, {'pomiar': obcy}))
r3 = bezpiecznie(lambda: MN.sprawdz_zaladowane(man, MODULY, {'migawka_6s5a': falsz}))
sprawdz(isinstance(r1, list) and any('skrot' in x for x in r1) and isinstance(r2, list) and any('spoza manifestu' in x for x in r2) and
        r3 == [],
        'N4 zaladowany modul: inny skrot / spoza manifestu -> blad; zgodny -> brak bledu')
k2 = NK.kontrakt(punkty=PUNKTY, sledzenie=PLAN_T)
for zm, opis in (({'sledzenie': ['PELNY'] * 4}, 'dlugosc planu'), ({'sledzenie': ['TYLKO_STAN'] + ['PELNY'] * 4}, 'zaczyna od TYLKO_STAN'),
                 ({'sledzenie': ['PELNY', 'TYLKO_STAN', 'PELNY', 'PELNY', 'PELNY']}, 'powrot do PELNY'),
                 ({'narzedzia_commit': 'x'}, 'commit narzedzi'), ({'narzedzia': {'format': 'zly', 'pliki': {'a.py': '0' * 64}}}, 'format manifestu'),
                 ({'narzedzia': {'format': 'bursztyn-manifest-narzedzi-kvm3p', 'pliki': {}}}, 'pusty manifest'),
                 ({'wersja_kontraktu': 3}, 'wersja kontraktu')):
    p = ROB / f'k2-{abs(hash(opis)) % 10**6}.json'
    F.kontrakt_do_pliku(dict(k2, **zm), p)
    sprawdz(M.wczytaj_kontrakt_tozsamosci(p)[0] is None, f'N5 kontrakt v2: {opis} -> odrzucony')
p = ROB / 'k2-ok.json'
F.kontrakt_do_pliku(k2, p)
sprawdz(M.wczytaj_kontrakt_tozsamosci(p)[0] is not None, 'N5b poprawny kontrakt v2 przyjety')
mm = {'meta': {'tryb': 'natywny', 'artefakty': dict(NK.artefakty(punkt=PUNKTY[0], numer=0), narzedzia_commit='b' * 40,
                                                    narzedzia_manifest_sha256='0' * 64), 'uklad': NK.u}, 'wersja': 2}
sprawdz(any('narzedzia_manifest_sha256' in x for x in M.sprawdz_tozsamosc(mm, k2, PUNKTY[0])),
        'N6 migawka z innym manifestem narzedzi niz kontrakt -> blad tozsamosci')

mm2 = copy.deepcopy(mm)
mm2['meta']['artefakty'].update(narzedzia_manifest_sha256=M.sha256_json(k2['narzedzia']), narzedzia_commit='a' * 40)
sprawdz(any('narzedzia_commit' in x for x in M.sprawdz_tozsamosc(mm2, k2, PUNKTY[0])), 'N6b inny commit narzedzi w migawce -> blad')
k3 = copy.deepcopy(k2)
k3['narzedzia']['pliki']['audyt_tablic.py'] = '0' * 64
mm3 = copy.deepcopy(mm)
mm3['meta']['artefakty'].update(narzedzia_manifest_sha256=M.sha256_json(k3['narzedzia']), narzedzia_commit='b' * 40)
b3 = M.sprawdz_tozsamosc(mm3, k3, PUNKTY[0])
sprawdz(any('narzedzia audytu' in x and 'audyt_tablic' in x for x in b3) and not any('narzedzia_manifest' in x for x in b3),
        'N7 audyt z narzedziami niezgodnymi z manifestem kontraktu -> blad tozsamosci (wykonanie, nie deklaracja)')
# N8 generator kontraktu: artefakt z buforem epok (uklad diag.format = 3) wymaga kontraktu v2
pl = {}
for n in ('elf', 'stripped', 'iso', 'efi'):
    pl[n] = ROB / f'atrapa.{n}'
    pl[n].write_bytes(n.encode() * 64)
u3 = dict(F.uklad(True, 3), elf_sha256=S.sha256_pliku(pl['elf']))
(ROB / 'uklad3.json').write_text(json.dumps(u3))
wsp = ['--commit', 'c' * 40, '--rodzaj', 'diagnostyczny', '--elf', pl['elf'], '--stripped', pl['stripped'], '--iso', pl['iso'],
       '--efi', pl['efi'], '--uklad', ROB / 'uklad3.json', '--adapter', MODULY / 'sesja_kvm3_6s5a.py', '--instrumentacja', pl['efi'],
       '--sesja', 'kvm-3', '--punkty', ','.join(PUNKTY)]
k_v1 = bezpiecznie(lambda: cli(KG, *wsp, '--wyjscie', ROB / 'gen-v1.json'))
k_v2 = bezpiecznie(lambda: cli(KG, *wsp, '--narzedzia-commit', 'b' * 40, '--sledzenie', ','.join(PLAN_T), '--wyjscie', ROB / 'gen-v2.json'))
kk = M.wczytaj_kontrakt_tozsamosci(ROB / 'gen-v2.json')[0] if (ROB / 'gen-v2.json').exists() else None
sprawdz(k_v1 == 1 and k_v2 == 0 and kk is not None and kk['wersja_kontraktu'] == 2 and kk['sledzenie'] == PLAN_T and
        'sesja_kvm3_6s5a.py' in kk['narzedzia']['pliki'], f'N8 generator: v3 bez planu -> blad (1), kontrakt v2 poprawny (0): {k_v1} {k_v2}')

print(f'[6S5A-KVM3P] ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
