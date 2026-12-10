#!/usr/bin/env python3
"""Faza 6-S.5a-AUD(-R): atrybucja ramek przydzielonych miedzy dwiema migawkami (przed / po) - gotowosc do KVM-3.

Cel: zbadac model "4 + k" i pochodzenie 2 dodatkowych ramek przy tworzeniu przestrzeni procesu (dzis: UNKNOWN).

6-S.5a-AUD-R (defekt R2: migawka bez map PMM dawala WYJASNIONE przy 0 ramkach):
  - OBOWIAZKOWY zestaw dowodow obu migawek (migawka_6s5a.WYMAGANE_ATRYBUCJA) jest zdefiniowany w narzedziu; brak
    zrodla albo zrodlo niekompletne => NIEKOMPLETNE. BRAK DOWODU NIE JEST ZEREM PRZYDZIALOW;
  - zgodnosc migawek: ten sam uklad (tozsamosc), ten sam ELF, ta sama sesja, rozne punkty w porzadku (numer przed <
    numer po), mapy PMM tej samej dlugosci = rozmiar z ukladu, IDENTYCZNA domena dostepnosci, wolne ⊆ dostepne;
    w trybie natywnym obie migawki zgodne z niezaleznym kontraktem tozsamosci (punkty z kontraktu);
  - przejscie: KAZDY korzen (baza, rejestr VMM, przestrzenie procesow) przechodzony w calosci (512 wpisow) -
    zachowana przynaleznosc tablic gornej polowy do kazdego korzenia;
  - liscie: alias bezposredni AUTORYZOWANY (HHDM: U=0, PA = VA - HHDM, gorna polowa, w modelu HHDM; tozsamosc: U=0,
    VA = PA < 4 GiB, dolna polowa) nie wyjasnia ramki; ten sam ksztalt liczbowy POZA autoryzacja = alias
    nieautoryzowany (osobna kategoria => NIEWYJASNIONE); pozostale liscie wyjasniaja ramke jako 'lisc';
  - zdarzenia diagnostyczne (artefakt diagnostyczny): bufor liniowy bez zawijania; zdarzenia okna = numery
    [zapisane_przed, zapisane_po) z migawki PO; przepelnienie albo bufor nieuzbrojony => NIEKOMPLETNE.

Kategorie przydzielonych ramek: tablica / lisc / pochodzenie-ze-zdarzenia (ramka nie jest tablica ani lisciem, ale
zdarzenie przydzialu w oknie podaje miejsce wywolania) / alias-nieautoryzowany / niewyjasniona.
WYJASNIONE = brak ramek niewyjasnionych i aliasow nieautoryzowanych przy kompletnych dowodach. OGRANICZENIE: dwie
migawki pokazuja stan netto - przydzialy zwolnione w oknie i kolejnosc operacji sa niewidoczne bez kompletnego bufora
zdarzen; kategoria tablica/lisc mowi CZYM ramka jest w migawce PO, nie KTO ja przydzielil. WYJASNIONE nie jest
dowodem pelnego pochodzenia przydzialow.

Uzycie:
  atrybucja_tablic_6s5a.py PRZED PO --tryb syntetyczny --wyjscie WYNIK.json
  atrybucja_tablic_6s5a.py PRZED PO --tryb natywny --kontrakt K.json --punkt-przed ID --punkt-po ID --wyjscie WYNIK.json
Kody: 0 = WYJASNIONE, 1 = NIEWYJASNIONE, 2 = NIEKOMPLETNE (w tym migawka odrzucona), 3 = blad wewnetrzny, 64 = argumenty.
"""
import argparse
import json
import pathlib
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import audyt_tablic as A  # noqa: E402
import migawka_6s5a as M  # noqa: E402

KODY = {'WYJASNIONE': 0, 'NIEWYJASNIONE': 1, 'NIEKOMPLETNE': 2}
GRANICA_4G = 1 << 32
OGRANICZENIA = ('stan netto dwoch migawek: przydzialy zwolnione w oknie i kolejnosc operacji niewidoczne bez kompletnego '
                'bufora zdarzen; kategoria tablica/lisc mowi CZYM ramka jest w migawce PO, nie KTO ja przydzielil')
RODZAJE_ZDARZEN = {1: 'pmm-przydzial', 2: 'pmm-zwolnienie', 3: 'vmm-tablica-przydzial', 4: 'vmm-tablica-zwolnienie',
                   5: 'pmm-przydzial-ciagly', 6: 'pmm-zwolnienie-ciagle'}   # 5/6: poziom = liczba ramek
PRZYDZIALY = (1, 3, 5)
MAKS_RAMEK_CIAGLYCH = 1 << 16
MAGIA_DIAG = 0x5A44524146444941   # Diag6s5aRBufor.magia (narzedzia/fixtures/diag6s5a_r/diag6s5ar_zdarzenia.h)


def struktura(m, autoryzowane):
    """{pa: {'poziom', 'korzenie': set, 'gorna'}}, przedzialy lisci wyjasniajacych, przedzialy aliasow nieautoryzowanych."""
    cz, wej, braki = M.wej_z_migawki(m, M.WYMAGANE_ATRYBUCJA)
    tab, liscie, aliasy = {}, [], []
    korzenie = [wej['baza']] + sorted((set(wej.get('korzenie') or []) |
                                       {pa for _, _, pa in (wej.get('procesy') or []) if pa}) - {wej['baza']})
    wizyty, liscie_gotowe = set(), set()

    def dodaj(lista, a, b):
        # scalanie przyleglych przedzialow (pamiec: liscie w kolejnosci VA maja zwykle ciagle PA)
        if lista and lista[-1][1] == a:
            lista[-1] = (lista[-1][0], b)
        else:
            lista.append((a, b))

    def rek(k, pa, poziom, gorna, baza_va, u):
        info = tab.setdefault(pa, {'poziom': poziom, 'korzenie': set(), 'gorna': gorna})
        if info['poziom'] != poziom:
            braki.append(f'tablica {pa:#x} na poziomach {info["poziom"]} i {poziom}')
            return
        info['korzenie'].add(k)
        if (k, pa, baza_va) in wizyty:
            return
        wizyty.add((k, pa, baza_va))
        # liscie poddrzewa zaleza tylko od (tablica, VA, U sciezki, polowa): przetwarzane raz; przynaleznosc - zawsze
        klucz = (pa, baza_va, u, gorna)
        tylko_przynaleznosc = klucz in liscie_gotowe
        liscie_gotowe.add(klucz)
        t = cz.tablica(pa)
        rozm = 1 << (12 + 9 * (poziom - 1))
        for i in range(512):
            e = t[i]
            if not e & 1:
                continue
            va = A.kanoniczny(baza_va + i * rozm)
            uu = u and bool(e & 4)
            g = gorna or (poziom == 4 and i >= 256)
            if poziom == 1 or (poziom < 4 and e & A.BIT_PS):
                if tylko_przynaleznosc:
                    continue
                p = e & A.MASKA_ADRESU & ~(rozm - 1)
                hhdm_ksztalt = A.HHDM <= va < A.HHDM_KONIEC and va - A.HHDM == p
                tozs_ksztalt = va == p
                if hhdm_ksztalt and not uu and g and autoryzowane is not None and autoryzowane.zawiera(p, p + rozm):
                    continue                                   # alias bezposredni HHDM - autoryzowany
                if tozs_ksztalt and not uu and not g and p + rozm <= GRANICA_4G:
                    continue                                   # tozsamosc nadzorcy < 4 GiB - autoryzowana
                dodaj(aliasy if hhdm_ksztalt or tozs_ksztalt else liscie, p, p + rozm)
            else:
                rek(k, e & A.MASKA_ADRESU, poziom - 1, g, baza_va + i * rozm, uu)
    for k in korzenie:
        try:
            rek(k, k, 4, False, 0, True)
        except A.BrakDanych as e:
            braki.append(str(e))
    return tab, A.Przedzialy(liscie), A.Przedzialy(aliasy), wej, braki


def model_autoryzowany(wej):
    if wej.get('rozruch') is None or wej.get('hhdm') is None:
        return None, ['brak modelu HHDM (rozruch / zakresy jadra)']
    aut, _, _, braki, nar = A.model_hhdm(wej['rozruch'], wej['hhdm'])
    return aut, list(braki) + [f'model HHDM: {r}' for r, _ in nar]


def zgodnosc(ma, mb, tryb, kontrakt, punkty):
    """Bledy zgodnosci pary migawek (pusta lista = porownywalne)."""
    b = []
    for n, m in (('przed', ma), ('po', mb)):
        brak = [z for z in M.WYMAGANE_ATRYBUCJA if not m['zrodla'].get(z, {}).get('kompletne')]
        if brak:
            b.append(f'migawka {n}: brak/niekompletne obowiazkowe zrodla {brak}')
    ua, ub = ma['meta'].get('uklad'), mb['meta'].get('uklad')
    if ua != ub:
        b.append('rozne uklady struktur jadra (niezgodne artefakty)')
    aa, ab = ma['meta'].get('artefakty') or {}, mb['meta'].get('artefakty') or {}
    for k in ('sesja', 'elf_sha256', 'commit'):
        if aa.get(k) != ab.get(k):
            b.append(f'{k}: przed {aa.get(k)!r} != po {ab.get(k)!r}')
    if aa.get('sesja') is None:
        b.append('brak identyfikatora sesji w migawkach')
    na, nb = aa.get('numer_punktu'), ab.get('numer_punktu')
    if not (isinstance(na, int) and isinstance(nb, int) and na < nb) or aa.get('punkt') == ab.get('punkt'):
        b.append(f'porzadek punktow: przed {aa.get("punkt")!r}#{na!r}, po {ab.get("punkt")!r}#{nb!r} (wymagane przed < po)')
    oa, ob = ma['obszary'], mb['obszary']
    if all(x in oa and x in ob for x in ('pmm-wolne', 'pmm-dostepne')):
        rozm = (ua or {}).get('mapa_rozmiar')
        if not (len(oa['pmm-wolne']) == len(ob['pmm-wolne']) == len(oa['pmm-dostepne']) == len(ob['pmm-dostepne']) == rozm):
            b.append('mapy PMM: dlugosci rozne albo != rozmiar z ukladu')
        elif bytes(oa['pmm-dostepne']) != bytes(ob['pmm-dostepne']):
            b.append('domena dostepnosci PMM rozna miedzy migawkami (niezgodny uklad pamieci fizycznej)')
        for n, o in (('przed', oa), ('po', ob)):
            b += [f'migawka {n}: {k}' for k in M.kontrola_domeny_pmm({'wolne': o['pmm-wolne'], 'dostepne': o['pmm-dostepne']})]
    if tryb == 'natywny':
        if kontrakt is None:
            b.append('brak kontraktu tozsamosci')
        else:
            for n, m, p in (('przed', ma, punkty[0]), ('po', mb, punkty[1])):
                b += [f'tozsamosc {n}: {x}' for x in M.sprawdz_tozsamosc(m, kontrakt, p)]
    return b


def zdarzenia_okna(ma, mb):
    """Zdarzenia diagnostyczne okna (bufor liniowy). Zwraca (zdarzenia|None, braki)."""
    u = (mb['meta']['uklad'] or {}).get('diag')
    if not u:
        return None, []
    if 'diag-zdarzenia' not in ma['obszary'] or 'diag-zdarzenia' not in mb['obszary']:
        return None, ['artefakt diagnostyczny bez bufora zdarzen w migawce']

    def naglowek(b):
        return {k: struct.unpack_from(f, b, u[o])[0] for k, f, o in (
            ('magia', '<Q', 'db_magia'), ('wersja', '<I', 'db_wersja'), ('pojemnosc', '<I', 'db_pojemnosc'),
            ('zapisane', '<Q', 'db_zapisane'), ('przepelnienie', '<Q', 'db_przepelnienie'), ('uzbrojony', '<I', 'db_uzbrojony'))}
    ha, hb = naglowek(ma['obszary']['diag-zdarzenia']), naglowek(mb['obszary']['diag-zdarzenia'])
    braki = []
    for n, h in (('przed', ha), ('po', hb)):
        if h['magia'] != MAGIA_DIAG or h['wersja'] != 1:
            braki.append(f'bufor zdarzen {n}: magia/wersja')
        if not h['uzbrojony']:
            braki.append(f'bufor zdarzen {n}: nieuzbrojony (zdarzenia okna niezarejestrowane)')
    if hb['przepelnienie'] or hb['zapisane'] > hb['pojemnosc']:
        braki.append(f'bufor zdarzen: PRZEPELNIENIE ({hb["przepelnienie"]} utraconych) - zdarzenia okna niekompletne')
    if not ha['zapisane'] <= hb['zapisane']:
        braki.append('bufor zdarzen: licznik malejacy miedzy migawkami (inna sesja / restart)')
    if braki:
        return None, braki
    b = mb['obszary']['diag-zdarzenia']
    r = u['dz_rozmiar']
    zd = []
    for i in range(ha['zapisane'], hb['zapisane']):
        o = u['db_zdarzenia'] + i * r
        z = {'numer': struct.unpack_from('<Q', b, o + u['dz_numer'])[0], 'pa': struct.unpack_from('<Q', b, o + u['dz_pa'])[0],
             'zrodlo': struct.unpack_from('<Q', b, o + u['dz_zrodlo'])[0], 'cr3': struct.unpack_from('<Q', b, o + u['dz_cr3'])[0],
             'rodzaj': struct.unpack_from('<I', b, o + u['dz_rodzaj'])[0], 'poziom': struct.unpack_from('<I', b, o + u['dz_poziom'])[0]}
        if z['numer'] != i + 1 or z['rodzaj'] not in RODZAJE_ZDARZEN or (z['rodzaj'] in (5, 6) and not 0 < z['poziom'] <= MAKS_RAMEK_CIAGLYCH):
            return None, [f'bufor zdarzen: rekord {i} niespojny (numer {z["numer"]}, rodzaj {z["rodzaj"]})']
        zd.append(z)
    return zd, []


def porownaj(m_przed, m_po, tryb='syntetyczny', kontrakt=None, punkty=(None, None)):
    zg = zgodnosc(m_przed, m_po, tryb, kontrakt, punkty)
    wynik = {'tryb': tryb, 'ograniczenia': OGRANICZENIA, 'zgodnosc_migawek': zg}
    if zg:
        wynik.update(braki=zg, werdykt_atrybucji='NIEKOMPLETNE', ramki_przydzielone=None, tablice_przed=None, tablice_po=None)
        return wynik
    _, wa0, _ = M.wej_z_migawki(m_przed, M.WYMAGANE_ATRYBUCJA)
    _, wb0, _ = M.wej_z_migawki(m_po, M.WYMAGANE_ATRYBUCJA)
    auta, bma = model_autoryzowany(wa0)
    autb, bmb = model_autoryzowany(wb0)
    ta, la, _, wa, ba = struktura(m_przed, auta)
    tb, lb, alb, wb, bb = struktura(m_po, autb)
    zd, bz = zdarzenia_okna(m_przed, m_po)
    braki = ba + bb + bma + bmb + bz
    nowe = sorted(set(tb) - set(ta))
    usuniete = sorted(set(ta) - set(tb))
    zmiana = sorted(p for p in set(ta) & set(tb) if ta[p]['poziom'] != tb[p]['poziom'] or ta[p]['gorna'] != tb[p]['gorna'])

    def opis(t, p):
        return {'pa': hex(p), 'poziom': t[p]['poziom'], 'gorna': t[p]['gorna'], 'korzenie': sorted(hex(k) for k in t[p]['korzenie'])}
    db = wb['pmm']['dostepne']
    fa, fb = wa['pmm']['wolne'], wb['pmm']['wolne']
    przydz, zwoln = [], []
    for i in range(len(fa)):
        if fa[i] != fb[i]:
            for bit in range(8):
                f = i * 8 + bit
                if not db[i] >> bit & 1:
                    continue
                if fa[i] >> bit & 1 and not fb[i] >> bit & 1:
                    przydz.append(f)
                elif not fa[i] >> bit & 1 and fb[i] >> bit & 1:
                    zwoln.append(f)
    przydz_zd = {}
    for z in zd or []:
        if z['rodzaj'] in PRZYDZIALY:
            n = z['poziom'] if z['rodzaj'] == 5 else 1
            for f in range(z['pa'] >> 12, (z['pa'] >> 12) + min(n, MAKS_RAMEK_CIAGLYCH)):
                przydz_zd.setdefault(f, []).append(z)
    tab_b = {p >> 12 for p in tb}
    atr = {'tablica': [], 'lisc': [], 'pochodzenie-ze-zdarzenia': [], 'alias-nieautoryzowany': [], 'niewyjasniona': []}
    for f in przydz:
        pa = f << 12
        if f in tab_b:
            k = 'tablica'
        elif alb.zawiera(pa, pa + 4096):
            k = 'alias-nieautoryzowany'
        elif lb.zawiera(pa, pa + 4096):
            k = 'lisc'
        elif f in przydz_zd:
            k = 'pochodzenie-ze-zdarzenia'
        else:
            k = 'niewyjasniona'
        atr[k].append(hex(pa))
    tab_a = {p >> 12 for p in ta}
    atr_z = {'tablica': [], 'lisc': [], 'inna': []}
    for f in zwoln:
        atr_z['tablica' if f in tab_a else 'lisc' if la.zawiera(f << 12, (f + 1) << 12) else 'inna'].append(hex(f << 12))
    per_poziom = {f'poziom{p}': sum(1 for x in nowe if tb[x]['poziom'] == p) for p in (1, 2, 3, 4)}
    zdarzenia = None
    if zd is not None:
        sp = set(przydz)
        zdarzenia = {'liczba': len(zd), 'wg_rodzaju': {n: sum(1 for z in zd if z['rodzaj'] == r) for r, n in RODZAJE_ZDARZEN.items()},
                     'przydzielone_ramki_z_pochodzeniem': {
                         hex(f << 12): [{'rodzaj': RODZAJE_ZDARZEN[z['rodzaj']], 'numer': z['numer'], 'zrodlo': hex(z['zrodlo']),
                                         'cr3': hex(z['cr3']), 'poziom': z['poziom']} for z in przydz_zd[f]]
                         for f in przydz if f in przydz_zd},
                     'przejsciowe': sorted({hex(z['pa']) for z in zd if z['rodzaj'] in PRZYDZIALY and (z['pa'] >> 12) not in sp})}
    if braki:
        werdykt = 'NIEKOMPLETNE'
    elif atr['niewyjasniona'] or atr['alias-nieautoryzowany']:
        werdykt = 'NIEWYJASNIONE'
    else:
        werdykt = 'WYJASNIONE'
    wynik.update(braki=braki, tablice_przed=len(ta), tablice_po=len(tb), nowe_tablice=[opis(tb, p) for p in nowe],
                 nowe_wg_poziomu=per_poziom, usuniete_tablice=[opis(ta, p) for p in usuniete],
                 zmienione_role=[{'przed': opis(ta, p), 'po': opis(tb, p)} for p in zmiana],
                 ramki_przydzielone=len(przydz), atrybucja_przydzielonych=atr, ramki_zwolnione=len(zwoln),
                 atrybucja_zwolnionych=atr_z, zdarzenia=zdarzenia, werdykt_atrybucji=werdykt)
    return wynik


def main():
    a = argparse.ArgumentParser()
    a.add_argument('przed')
    a.add_argument('po')
    a.add_argument('--wyjscie', required=True)
    a.add_argument('--tryb', choices=M.TRYBY)
    a.add_argument('--kontrakt')
    a.add_argument('--punkt-przed')
    a.add_argument('--punkt-po')
    o = a.parse_args()
    nat = (o.kontrakt, o.punkt_przed, o.punkt_po)
    if o.tryb is None or (o.tryb == 'natywny' and not all(nat)) or (o.tryb == 'syntetyczny' and any(nat)):
        print('odmowa: wymagany --tryb; natywny wymaga --kontrakt, --punkt-przed, --punkt-po', file=sys.stderr)
        return 64
    if pathlib.Path(o.wyjscie).exists():
        print(f'odmowa: {o.wyjscie} istnieje', file=sys.stderr)
        return 2
    kod = 2
    try:
        kontrakt = None
        if o.tryb == 'natywny':
            kontrakt, bk = M.wczytaj_kontrakt_tozsamosci(o.kontrakt)
            if bk:
                raise M.BladMigawki('kontrakt tozsamosci odrzucony: ' + '; '.join(bk))
        w = porownaj(M.wczytaj_migawke(o.przed), M.wczytaj_migawke(o.po), o.tryb, kontrakt, (o.punkt_przed, o.punkt_po))
        kod = KODY[w['werdykt_atrybucji']]
    except M.BladMigawki as e:
        w = {'werdykt_atrybucji': 'NIEKOMPLETNE', 'odrzucona': str(e), 'tryb': o.tryb}
    except Exception as e:  # noqa: BLE001
        w = {'werdykt_atrybucji': 'NIEKOMPLETNE', 'blad': f'{type(e).__name__}: {e}', 'tryb': o.tryb}
        kod = 3
    with open(o.wyjscie, 'x', encoding='utf-8') as f:
        json.dump(w, f, indent=1, ensure_ascii=False)
    print(json.dumps({k: w.get(k) for k in ('tablice_przed', 'tablice_po', 'nowe_wg_poziomu', 'ramki_przydzielone',
                                            'werdykt_atrybucji', 'odrzucona')}, ensure_ascii=False))
    return kod


if __name__ == '__main__':
    sys.exit(main())
