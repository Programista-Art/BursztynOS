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
Kody: 0 = WYJASNIONE, 1 = NIEWYJASNIONE, 2 = NIEKOMPLETNE (w tym migawka odrzucona), 3 = blad wewnetrzny, 64 = argumenty,
4 = WYJASNIONE-STANOWO (6-S.5a-KVM3-P: stan wyjasniony, historia zdarzen okna CELOWO niezbierana - brak twierdzen o
pochodzeniu przydzialow; nie jest rownowazne WYJASNIONE).

6-S.5a-KVM3-P (diag v3, uklad diag.format = 3): bufor z epokami - historia okna (przed, po] = epoka zamknieta w punkcie
po; statusy historii KOMPLETNA / NIEKOMPLETNA (awaria: brak migawki/epoki, duplikat, reset, nieciaglosc, przepelnienie,
uszkodzony naglowek, niezgodnosc z planem) / CELOWO_NIEZBIERANA (tryb TYLKO_STAN zgodny z planem kontraktu v2).
Atrybucja stanowa (tablica/lisc) jest oddzielona od pochodzenia ze zdarzen. Format 1 (diag v2) czytany jak dotad.
6-S.5a-KVM3-V6 (format 5): ta sama mechanika epok i magazynu co format 4; rekordy zwolnien niosa KOD wyniku PMM
(10/11, poziom = WynikZwolnieniaRamki). Zadanie (2/6) nie jest zwolnieniem; potwierdzone fizyczne zwolnienie = wylacznie
kod 0. Klasy skutku jak WlasnoscRamek::skutek: 6 = ZACHOWANA, 1/3/4 = ANOMALIA, 2/5 = NIEROZSTRZYGNIETA. Formaty 1/3/4
czytane bez zmian (oryginalna semantyka 8/9).
"""
import argparse
import hashlib
import json
import pathlib
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import audyt_tablic as A  # noqa: E402
import migawka_6s5a as M  # noqa: E402

KODY = {'WYJASNIONE': 0, 'NIEWYJASNIONE': 1, 'NIEKOMPLETNE': 2, 'WYJASNIONE-STANOWO': 4}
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


# ---------------------------------------------------------------- 6-S.5a-KVM3-P: bufor z epokami (diag v3, format 3)
MAGIA_DIAG3 = 0x5A445233504F4B45   # Diag6s5aR3Bufor.magia (narzedzia/fixtures/diag6s5a_r3/diag6s5ar3_epoki.h)
RODZAJE_V3 = {1: 'pmm-przydzial', 2: 'pmm-zadanie-zwolnienia', 3: 'vmm-tablica-przydzial', 4: 'vmm-tablica-zadanie-zwolnienia',
              5: 'pmm-przydzial-ciagly', 6: 'pmm-zadanie-zwolnienia-ciaglego', 7: 'pmm-przydzial-nieudany',
              8: 'pmm-wynik-zwolnienia', 9: 'pmm-wynik-zwolnienia-ciaglego'}
BRAK_PUNKTU = (1 << 64) - 1
MAKS_LICZNIKA = 1 << 62            # licznik wiekszy = uszkodzenie / przepelnienie licznika (nieosiagalne w sesji 300 s)
POLA_U64_V3 = ('magia', 'epoka', 'punkt_poczatku', 'punkt_konca', 'sekwencja', 'baza_sekwencji', 'zapisane', 'odrzucone',
               'odrzucone_lacznie', 'epoki_przepelnione', 'maska_przepelnionych', 'nieobserwowane')
POLA_U32_V3 = ('wersja', 'pojemnosc', 'stan', 'tryb', 'uzbrojony')
STAN_ZAMKNIETA, TRYB_PELNY, TRYB_TYLKO_STAN = 2, 1, 2
STATUSY_HISTORII = ('KOMPLETNA', 'NIEKOMPLETNA', 'CELOWO_NIEZBIERANA')


def naglowek_v3(b, u):
    h = {k: struct.unpack_from('<Q', b, u['db_' + k])[0] for k in POLA_U64_V3}
    h.update({k: struct.unpack_from('<I', b, u['db_' + k])[0] for k in POLA_U32_V3})
    raw = bytes(b[u['db_punkt_nazwa']:u['db_punkt_nazwa'] + 64])
    nul = raw.find(0)
    h['punkt_nazwa'] = raw[:nul].decode('ascii', 'replace') if nul >= 0 else None
    h['nazwa_poprawna'] = nul > 0 and not any(raw[nul:])
    return h


# ---------------------------------------------------------------- 6-S.5a-KVM3-V4: deskryptor + magazyn poza obrazem (format 4)
MAGIA_DIAG4 = 0x5A445234504F4B45   # Diag6s5aR4Deskryptor.magia (narzedzia/fixtures/diag6s5a_r4/diag6s5ar4_epoki.h)
# ---------------------------------------------------------------- 6-S.5a-KVM3-V6: format 5 (kod wyniku PMM)
MAGIA_DIAG5 = 0x5A445235504F4B45   # Diag6s5aR6Deskryptor.magia (narzedzia/fixtures/diag6s5a_r6/diag6s5ar6_epoki.h)
RODZAJE_V5 = {1: 'pmm-przydzial', 2: 'pmm-zadanie-zwolnienia', 3: 'vmm-tablica-przydzial', 4: 'vmm-tablica-zadanie-zwolnienia',
              5: 'pmm-przydzial-ciagly', 6: 'pmm-zadanie-zwolnienia-ciaglego', 7: 'pmm-przydzial-nieudany',
              10: 'pmm-wynik-zwolnienia-kod', 11: 'pmm-wynik-zwolnienia-ciaglego-kod'}
KODY_WYNIKU = {0: 'ZWOLNIONA', 1: 'ADRES_NIEPOPRAWNY', 2: 'PMM_NIEGOTOWY', 3: 'NIE_ZARZADZANA', 4: 'JUZ_WOLNA',
               5: 'ODMOWA_STRAZNIKA', 6: 'ZATRZYMANA_BEZ_SANITYZACJI'}
SKUTEK_KODU = {0: 'zwolnione', 6: 'zachowane', 1: 'anomalie', 3: 'anomalie', 4: 'anomalie', 2: 'nierozstrzygniete',
               5: 'nierozstrzygniete'}   # jadro/mm/wlasnosc_ramek.h WlasnoscRamek::skutek
FORMATY_EPOK = (3, 4, 5)
FORMATY_MAGAZYNU = (4, 5)


def rodzaje_formatu(fmt):
    return RODZAJE_V5 if fmt == 5 else RODZAJE_V3 if fmt in (3, 4) else RODZAJE_ZDARZEN


def rekord_v5_zly(z, pop):
    """Format 5: spojnosc pojedynczego rekordu (pop = poprzedni rekord albo None). Zadania (2/6) moga miec dowolny adres
    (rejestrowane jest KAZDE wywolanie PMM, takze niepoprawne); PMM nigdy nie potwierdza zwolnienia adresu zerowego,
    niewyrownanego ani zakresu pustego - taki rekord jest niespojny."""
    rz, pz, pa = z['rodzaj'], z['poziom'], z['pa']
    if rz not in RODZAJE_V5:
        return True
    if rz in (1, 3, 4, 2) and pz != 0:
        return True
    if rz in (1, 3, 4, 5) and (pa & 0xFFF or pa == 0):
        return True
    if rz == 5 and not 0 < pz <= MAKS_RAMEK_CIAGLYCH:
        return True
    if rz == 7 and pz == 0:
        return True
    if rz in (10, 11):
        if pz not in KODY_WYNIKU:
            return True
        if pz == 0 and (pa == 0 or pa & 0xFFF or (rz == 11 and pop is not None and pop['rodzaj'] == 6 and pop['poziom'] == 0)):
            return True
    return False
EFER_NXE = 1 << 11


def efektywne_mapowanie(cz, cr3, va):
    """Niezalezne przejscie tablic migawki: (pa, user, zapis, nx) uprawnien EFEKTYWNYCH (AND U/W, OR NX) albo None."""
    tab, user, zapis, nx = cr3 & A.MASKA_ADRESU, True, True, False
    for poziom in (4, 3, 2, 1):
        e = cz.tablica(tab)[(va >> (12 + 9 * (poziom - 1))) & 511]
        if not e & 1:
            return None
        user, zapis, nx = user and bool(e & 4), zapis and bool(e & 2), nx or bool(e >> 63)
        if poziom == 1 or (poziom in (2, 3) and e & A.BIT_PS):
            rozm = 1 << (12 + 9 * (poziom - 1))
            return (e & A.MASKA_ADRESU & ~(rozm - 1)) | (va & (rozm - 1)), user, zapis, nx
        tab = e & A.MASKA_ADRESU
    return None


def kontrola_magazynu_v4(m, u, n):
    """Magazyn rekordow v4 w migawce m: deskryptor zgodny z ukladem (M.magazyn_v4), surowy magazyn o dlugosci z ukladu,
    KAZDA strona: tlumaczenie przez rzeczywiste tablice migawki (CR3 z rejestrow) na pa + i*4096, obecna, supervisor,
    zapisywalna, NX (EFER.NXE wymagane - V5 fail-closed); KAZDA ramka: przydzielona w PMM (dostepna i niewolna). Bez wyjatkow dla ramek
    diagnostycznych - te same reguly co dla kazdej ramki. Zwraca (problemy, pa)."""
    pr = []
    try:
        pa, rozm = M.magazyn_v4(m['obszary']['diag-zdarzenia'], u, (m['meta'].get('uklad') or {}).get('mapa_rozmiar'))
    except (M.BladMigawki, KeyError) as e:
        return [f'magazyn zdarzen {n}: {e}'], None
    o = m['obszary'].get('diag-magazyn')
    if o is None:
        return [f'magazyn zdarzen {n}: brak surowego magazynu w migawce (brak dowodu nie jest zerem)'], pa
    if len(o) != rozm:
        return [f'magazyn zdarzen {n}: dlugosc {len(o)} != {rozm}'], pa
    rej = (m['meta'].get('rejestry') or {})
    cr3, efer = rej.get('CR3'), rej.get('EFER')
    if cr3 is None or efer is None:
        return [f'magazyn zdarzen {n}: brak CR3/EFER w migawce - mapowania nie da sie zweryfikowac'], pa
    if not efer & EFER_NXE:   # V5: ochrona NX wymagana - jej brak w CPU = brak akceptacji (fail-closed)
        return [f'magazyn zdarzen {n}: EFER.NXE = 0 - wymagana ochrona NX niedostepna (fail-closed)'], pa
    cz = M.CzytnikMigawki(m.get('ramki') or {})
    pmm = (m['obszary'].get('pmm-wolne'), m['obszary'].get('pmm-dostepne'))
    if None in pmm:
        return [f'magazyn zdarzen {n}: brak map PMM - wlasnosci ramek nie da sie zweryfikowac'], pa
    for i in range(u['strony_magazynu']):
        va = A.HHDM + pa + i * M.STRONA
        try:
            e = efektywne_mapowanie(cz, cr3, va)
        except A.BrakDanych as x:
            pr.append(f'magazyn zdarzen {n}: strona {i}: {x}')
            break
        if e is None or e[0] != pa + i * M.STRONA:
            pr.append(f'magazyn zdarzen {n}: strona {i} (VA {va:#x}) nie tlumaczy sie na pa {pa + i * M.STRONA:#x}')
            break
        if e[1] or not e[2] or not e[3]:
            pr.append(f'magazyn zdarzen {n}: strona {i} uprawnienia niezgodne (user={e[1]} zapis={e[2]} nx={e[3]})')
            break
        r = (pa >> 12) + i
        if A.bit_mapy(pmm[0], r) or not A.bit_mapy(pmm[1], r):
            pr.append(f'magazyn zdarzen {n}: ramka {(r << 12):#x} nie jest przydzielona w PMM (wolna albo poza domena)')
            break
    return pr, pa


def bit_epoki(e):
    return 1 << (e if e < 63 else 63)


def historia_epok(ma, mb, kontrakt=None):
    """Historia zdarzen okna (przed, po] dla bufora z epokami. Zwraca (zdarzenia|None, braki, historia).
    KOMPLETNA tylko gdy: obie migawki maja zamkniete epoki zgodne z punktem (numer, nazwa), punkty sa KOLEJNE, epoka po =
    epoka przed + 1, baza sekwencji po == sekwencja przed (ciaglosc globalna), brak odrzucen, historia przepelnien spojna,
    tryb PELNY zgodny z planem kontraktu, rekordy ciagle i poprawnie sparowane (zadanie zwolnienia -> wynik).
    CELOWO_NIEZBIERANA: epoka w trybie TYLKO_STAN (zgodnie z planem) - brak rekordow, brak twierdzen o pochodzeniu."""
    u = mb['meta']['uklad']['diag']
    fmt = u.get('format', 3)
    magia_ocz, wersja_ocz = {5: (MAGIA_DIAG5, 5), 4: (MAGIA_DIAG4, 4)}.get(fmt, (MAGIA_DIAG3, 3))
    pr = []
    hist = {'format': fmt, 'status': 'NIEKOMPLETNA'}
    if (ma['meta']['uklad'] or {}).get('diag') != u:
        pr.append('bufor zdarzen: rozne uklady bufora w migawkach')
    obszary = []
    for n, m in (('przed', ma), ('po', mb)):
        o = m['obszary'].get('diag-zdarzenia')
        if o is None:
            pr.append(f'bufor zdarzen {n}: brak surowego bufora w migawce')
        elif len(o) != u['db_rozmiar']:
            pr.append(f'bufor zdarzen {n}: dlugosc {len(o)} != {u["db_rozmiar"]}')
            o = None
        obszary.append(o)
    if pr:
        hist['problemy'] = pr
        return None, pr, hist
    ha, hb = naglowek_v3(obszary[0], u), naglowek_v3(obszary[1], u)
    aa, ab = ma['meta'].get('artefakty') or {}, mb['meta'].get('artefakty') or {}
    na, nb = aa.get('numer_punktu'), ab.get('numer_punktu')
    for n, h, art in (('przed', ha, aa), ('po', hb, ab)):
        if h['magia'] != magia_ocz or h['wersja'] != wersja_ocz:
            pr.append(f'bufor zdarzen {n}: magia/wersja (format {fmt})')
            continue
        if h['pojemnosc'] != u.get('pojemnosc') or not h['pojemnosc']:
            pr.append(f'bufor zdarzen {n}: pojemnosc {h["pojemnosc"]} != uklad {u.get("pojemnosc")}')
        if h['uzbrojony'] != 1:
            pr.append(f'bufor zdarzen {n}: nieuzbrojony')
        if any(h[k] >= MAKS_LICZNIKA for k in ('sekwencja', 'baza_sekwencji', 'zapisane', 'odrzucone', 'odrzucone_lacznie',
                                                 'epoki_przepelnione', 'nieobserwowane', 'epoka')):
            pr.append(f'bufor zdarzen {n}: licznik poza zakresem (przepelnienie licznika / uszkodzenie naglowka)')
        if h['stan'] != STAN_ZAMKNIETA:
            pr.append(f'bufor zdarzen {n}: epoka niezamknieta w migawce (stan {h["stan"]}) - przechwycenie poza punktem')
        if h['tryb'] not in (TRYB_PELNY, TRYB_TYLKO_STAN):
            pr.append(f'bufor zdarzen {n}: nieznany tryb sledzenia {h["tryb"]}')
        if not h['nazwa_poprawna'] or h['punkt_nazwa'] != art.get('punkt'):
            pr.append(f'bufor zdarzen {n}: nazwa punktu w epoce {h["punkt_nazwa"]!r} != punkt migawki {art.get("punkt")!r}')
        if not isinstance(art.get('numer_punktu'), int) or h['punkt_konca'] != art['numer_punktu'] or h['epoka'] != h['punkt_konca']:
            pr.append(f'bufor zdarzen {n}: epoka {h["epoka"]} / punkt_konca {h["punkt_konca"]} != numer punktu {art.get("numer_punktu")!r}')
        oczek_pocz = BRAK_PUNKTU if h['epoka'] == 0 else h['epoka'] - 1
        if h['punkt_poczatku'] != oczek_pocz:
            pr.append(f'bufor zdarzen {n}: punkt_poczatku {h["punkt_poczatku"]} != {oczek_pocz} (nieoczekiwany reset epok)')
        if h['zapisane'] > h['pojemnosc'] or h['sekwencja'] < h['baza_sekwencji']:
            pr.append(f'bufor zdarzen {n}: zapisane > pojemnosc albo sekwencja < baza')
        elif h['tryb'] == TRYB_PELNY and h['sekwencja'] - h['baza_sekwencji'] != h['zapisane'] + h['odrzucone']:
            pr.append(f'bufor zdarzen {n}: sekwencja - baza != zapisane + odrzucone (liczniki niespojne)')
        if h['tryb'] == TRYB_TYLKO_STAN and (h['zapisane'] or h['odrzucone'] or h['sekwencja'] != h['baza_sekwencji']):
            pr.append(f'bufor zdarzen {n}: epoka TYLKO_STAN z rekordami / ruchem sekwencji')
        if h['tryb'] == TRYB_PELNY and h['nieobserwowane']:
            pr.append(f'bufor zdarzen {n}: epoka PELNY z operacjami nieobserwowanymi')
        if h['odrzucone'] and not h['maska_przepelnionych'] & bit_epoki(h['epoka']):
            pr.append(f'bufor zdarzen {n}: odrzucenia bez sladu w masce przepelnien')
        if h['odrzucone_lacznie'] < h['odrzucone']:
            pr.append(f'bufor zdarzen {n}: odrzucone_lacznie < odrzucone epoki')
    magazyny = []
    if fmt in FORMATY_MAGAZYNU and not pr:
        for n, m in (('przed', ma), ('po', mb)):
            pm, pa = kontrola_magazynu_v4(m, u, n)
            pr += pm
            magazyny.append(pa)
        if not pr and magazyny[0] != magazyny[1]:
            pr.append(f'magazyn zdarzen: pa przed {magazyny[0]:#x} != po {magazyny[1]:#x} (magazyn zwolniony / przydzielony ponownie)')
    if pr:
        hist['problemy'] = pr
        return None, pr, hist
    if fmt in FORMATY_MAGAZYNU:
        hist['magazyn'] = {'pa': hex(magazyny[1]), 'strony': u['strony_magazynu'], 'rozmiar': u['rozmiar_magazynu'],
                           'weryfikacja': 'tlumaczenie tablic migawki + uprawnienia + wlasnosc PMM (obie migawki)'}
    hist.update(epoka=hb['epoka'], tryb='PELNY' if hb['tryb'] == TRYB_PELNY else 'TYLKO_STAN', pierwszy_numer=hb['baza_sekwencji'] + 1,
                ostatni_numer=hb['sekwencja'], zapisane=hb['zapisane'], odrzucone=hb['odrzucone'],
                odrzucone_lacznie=hb['odrzucone_lacznie'], nieobserwowane=hb['nieobserwowane'], pojemnosc=hb['pojemnosc'],
                wykorzystanie=round(hb['zapisane'] / hb['pojemnosc'], 4))
    if nb != na + 1:
        pr.append(f'brak epok posrednich: migawki nie sa kolejnymi punktami (#{na} -> #{nb}) - historia okna NIEKOMPLETNA')
    if hb['epoka'] != ha['epoka'] + 1:
        pr.append(f'epoka po {hb["epoka"]} != epoka przed {ha["epoka"]} + 1 (brak / duplikat / reset epoki)')
    if hb['baza_sekwencji'] != ha['sekwencja']:
        pr.append(f'nieciaglosc sekwencji globalnej: baza po {hb["baza_sekwencji"]} != sekwencja przed {ha["sekwencja"]} '
                  '(zdarzenia po zamknieciu epoki albo reset)')
    if hb['odrzucone_lacznie'] != ha['odrzucone_lacznie'] + hb['odrzucone'] or \
            hb['epoki_przepelnione'] != ha['epoki_przepelnione'] + (1 if hb['odrzucone'] else 0) or \
            hb['maska_przepelnionych'] != ha['maska_przepelnionych'] | (bit_epoki(hb['epoka']) if hb['odrzucone'] else 0):
        pr.append('historia przepelnien niespojna miedzy epokami (utracona albo wyzerowana informacja o przepelnieniu)')
    if hb['odrzucone']:
        pr.append(f'PRZEPELNIENIE epoki {hb["epoka"]}: {hb["odrzucone"]} rekordow odrzuconych - historia okna NIEKOMPLETNA')
    if ha['tryb'] == TRYB_TYLKO_STAN and hb['tryb'] == TRYB_PELNY:
        pr.append('nieoczekiwany powrot z TYLKO_STAN do PELNY')
    plan = None
    if kontrakt is not None and kontrakt.get('wersja_kontraktu', 1) != 2:
        pr.append('kontrakt v1 bez planu sledzenia - bufor z epokami wymaga kontraktu v2')
    elif kontrakt is not None:
        pk, sl = kontrakt.get('punkty') or [], kontrakt.get('sledzenie') or []
        if isinstance(nb, int) and 0 <= nb < len(sl) and pk[nb] == ab.get('punkt'):
            plan = sl[nb]
        else:
            pr.append('plan sledzenia kontraktu nie obejmuje punktu po')
    if plan is not None and plan != hist['tryb']:
        pr.append(f'tryb sledzenia epoki {hist["tryb"]} != plan kontraktu {plan} (nieoczekiwane przejscie trybu)')
    if plan is None and not pr:
        hist['plan'] = 'NIEZWERYFIKOWANY (brak kontraktu v2)'
    if pr:
        hist['problemy'] = pr
        return None, pr, hist
    if hb['tryb'] == TRYB_TYLKO_STAN:
        hist['status'] = 'CELOWO_NIEZBIERANA'
        return None, [], hist
    b, baza = (mb['obszary']['diag-magazyn'], 0) if fmt in FORMATY_MAGAZYNU else (obszary[1], u['db_zdarzenia'])
    r = u['dz_rozmiar']
    zd = []
    for i in range(hb['zapisane']):
        o = baza + i * r
        z = {'numer': struct.unpack_from('<Q', b, o + u['dz_numer'])[0], 'pa': struct.unpack_from('<Q', b, o + u['dz_pa'])[0],
             'zrodlo': struct.unpack_from('<Q', b, o + u['dz_zrodlo'])[0], 'cr3': struct.unpack_from('<Q', b, o + u['dz_cr3'])[0],
             'rodzaj': struct.unpack_from('<I', b, o + u['dz_rodzaj'])[0], 'poziom': struct.unpack_from('<I', b, o + u['dz_poziom'])[0]}
        rz, pz = z['rodzaj'], z['poziom']
        if fmt == 5:
            zly = z['numer'] != hb['baza_sekwencji'] + i + 1 or rekord_v5_zly(z, zd[-1] if zd else None)
        else:
            zly = (z['numer'] != hb['baza_sekwencji'] + i + 1 or rz not in RODZAJE_V3 or
                   (rz in (1, 2, 3, 4) and pz != 0) or (rz in (5, 6) and not 0 < pz <= MAKS_RAMEK_CIAGLYCH) or
                   (rz == 7 and pz == 0) or (rz == 8 and pz not in (0, 1)) or (rz == 9 and pz > MAKS_RAMEK_CIAGLYCH) or
                   (rz != 7 and z['pa'] & 0xFFF))
        if zly:
            pr.append(f'bufor zdarzen: rekord {i} niespojny (numer {z["numer"]}, rodzaj {rz}, poziom {pz})')
            break
        zd.append(z)
    for i, z in enumerate(zd if not pr else []):
        nast = zd[i + 1] if i + 1 < len(zd) else None
        pop = zd[i - 1] if i else None
        wynik_poj, wynik_ciag = (10, 11) if fmt == 5 else (8, 9)
        if z['rodzaj'] in (2, 6):
            ocz = wynik_poj if z['rodzaj'] == 2 else wynik_ciag
            if nast is None or nast['rodzaj'] != ocz or nast['pa'] != z['pa'] or \
                    (fmt != 5 and ocz == 9 and nast['poziom'] > z['poziom']):
                pr.append(f'bufor zdarzen: zadanie zwolnienia #{z["numer"]} bez bezposredniego wyniku (rodzaj {ocz})')
                break
        if z['rodzaj'] in (wynik_poj, wynik_ciag):
            ocz = 2 if z['rodzaj'] == wynik_poj else 6
            if pop is None or pop['rodzaj'] != ocz or pop['pa'] != z['pa']:
                pr.append(f'bufor zdarzen: wynik zwolnienia #{z["numer"]} bez poprzedzajacego zadania (rodzaj {ocz})')
                break
    if pr:
        hist['problemy'] = pr
        return None, pr, hist
    hist['status'] = 'KOMPLETNA'
    return zd, [], hist


def zwolnienia_v5(zd):
    """Format 5: zadania vs potwierdzone fizyczne zwolnienia (kod 0) vs zatrzymane / anomalie / nierozstrzygniete -
    z RZECZYWISTYCH kodow PMM (pary 2+10 i 6+11 zweryfikowane wczesniej). Ciagle: PMM calosc albo nic - kod 0 = wszystkie
    zadane ramki, kazdy inny kod = zero ramek zwolnionych. Rekord 4 (zadanie tablicy VMM) jest liczony osobno i NIE
    dubluje pary PMM, ktora po nim nastepuje."""
    w = {'zadania_pojedyncze': 0, 'potwierdzone_pojedyncze': 0, 'zadania_ciagle': 0, 'zadania_ciagle_ramek': 0,
         'potwierdzone_ciagle': 0, 'potwierdzone_ciagle_ramek': 0,
         'skutki_pojedyncze': {k: 0 for k in ('zwolnione', 'zachowane', 'anomalie', 'nierozstrzygniete')},
         'skutki_ciagle': {k: 0 for k in ('zwolnione', 'zachowane', 'anomalie', 'nierozstrzygniete')},
         'kody_pojedyncze': {}, 'kody_ciagle': {},
         'tablice_zadania_zwolnienia_vmm': sum(1 for z in zd if z['rodzaj'] == 4),
         'tablice_vmm_bez_pary_pmm': 0,
         'nieudane_przydzialy': sum(1 for z in zd if z['rodzaj'] == 7)}
    for i, z in enumerate(zd):
        if z['rodzaj'] == 4:
            n = zd[i + 1] if i + 1 < len(zd) else None
            if n is None or n['rodzaj'] != 2 or n['pa'] != z['pa']:
                w['tablice_vmm_bez_pary_pmm'] += 1
        if z['rodzaj'] == 2:
            w['zadania_pojedyncze'] += 1
        if z['rodzaj'] == 6:
            w['zadania_ciagle'] += 1
            w['zadania_ciagle_ramek'] += z['poziom']
        if z['rodzaj'] == 10:
            k = KODY_WYNIKU[z['poziom']]
            w['kody_pojedyncze'][k] = w['kody_pojedyncze'].get(k, 0) + 1
            w['skutki_pojedyncze'][SKUTEK_KODU[z['poziom']]] += 1
            w['potwierdzone_pojedyncze'] += 1 if z['poziom'] == 0 else 0
        if z['rodzaj'] == 11:
            k = KODY_WYNIKU[z['poziom']]
            w['kody_ciagle'][k] = w['kody_ciagle'].get(k, 0) + 1
            w['skutki_ciagle'][SKUTEK_KODU[z['poziom']]] += 1
            if z['poziom'] == 0:
                w['potwierdzone_ciagle'] += 1
                w['potwierdzone_ciagle_ramek'] += zd[i - 1]['poziom']
    return w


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
    fmt = ((m_po['meta']['uklad'] or {}).get('diag') or {}).get('format', 1)
    if fmt in FORMATY_EPOK:
        zd, bz, historia = historia_epok(m_przed, m_po, kontrakt)
    elif fmt == 1:
        zd, bz = zdarzenia_okna(m_przed, m_po)
        historia = None if not (m_po['meta']['uklad'] or {}).get('diag') else \
            {'format': 1, 'status': 'NIEKOMPLETNA' if bz else 'KOMPLETNA', 'problemy': bz}
    else:
        zd, bz, historia = None, [f'nieznany format bufora zdarzen {fmt!r}'], {'format': fmt, 'status': 'NIEKOMPLETNA'}
    rodzaje = rodzaje_formatu(fmt)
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
        zdarzenia = {'liczba': len(zd), 'wg_rodzaju': {n: sum(1 for z in zd if z['rodzaj'] == r) for r, n in rodzaje.items()},
                     'uwaga_cr3': 'cr3 = aktywny CR3 sprzetu w chwili zdarzenia, nie korzen modyfikowanej przestrzeni',
                     'przydzielone_ramki_z_pochodzeniem': {
                         hex(f << 12): [{'rodzaj': rodzaje[z['rodzaj']], 'numer': z['numer'], 'zrodlo': hex(z['zrodlo']),
                                         'cr3': hex(z['cr3']), 'poziom': z['poziom']} for z in przydz_zd[f]]
                         for f in przydz if f in przydz_zd},
                     'przejsciowe': sorted({hex(z['pa']) for z in zd if z['rodzaj'] in PRZYDZIALY and (z['pa'] >> 12) not in sp})}
        if fmt == 5:
            zdarzenia['zwolnienia'] = zwolnienia_v5(zd)
        elif fmt in (3, 4):   # zadanie zwolnienia nie jest zwolnieniem: wynik (8/9) obserwowany osobno
            zdarzenia['zwolnienia'] = {
                'zadania_pojedyncze': sum(1 for z in zd if z['rodzaj'] == 2),
                'potwierdzone_pojedyncze': sum(1 for z in zd if z['rodzaj'] == 8 and z['poziom'] == 1),
                'bez_zwolnienia_pojedyncze': sum(1 for z in zd if z['rodzaj'] == 8 and z['poziom'] == 0),
                'zadania_ciagle_ramek': sum(z['poziom'] for z in zd if z['rodzaj'] == 6),
                'potwierdzone_ciagle_ramek': sum(z['poziom'] for z in zd if z['rodzaj'] == 9),
                'tablice_zadania_zwolnienia_vmm': sum(1 for z in zd if z['rodzaj'] == 4),
                'nieudane_przydzialy': sum(1 for z in zd if z['rodzaj'] == 7)}
    if braki:
        werdykt = 'NIEKOMPLETNE'
    elif atr['niewyjasniona'] or atr['alias-nieautoryzowany']:
        werdykt = 'NIEWYJASNIONE'
    elif historia is not None and historia.get('status') == 'CELOWO_NIEZBIERANA':
        werdykt = 'WYJASNIONE-STANOWO'   # stan wyjasniony; historia zdarzen celowo niezbierana - bez pochodzenia przydzialow
    else:
        werdykt = 'WYJASNIONE'
    wynik.update(historia_zdarzen=historia, braki=braki, tablice_przed=len(ta), tablice_po=len(tb), nowe_tablice=[opis(tb, p) for p in nowe],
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
    # KVM3-V6-AUD-R (D3): tozsamosc wyniku - migawki (manifest), punkty, kontrakt, modul; wiazanie przez decyzje koncowa
    ident = {'modul_sha256': hashlib.sha256(pathlib.Path(__file__).read_bytes()).hexdigest(),
             'przed': {'sciezka': str(o.przed), 'punkt_oczekiwany': o.punkt_przed},
             'po': {'sciezka': str(o.po), 'punkt_oczekiwany': o.punkt_po},
             'kontrakt': {'sciezka': o.kontrakt, 'sha256': hashlib.sha256(pathlib.Path(o.kontrakt).read_bytes()).hexdigest()
                          if o.kontrakt and pathlib.Path(o.kontrakt).is_file() else None}}
    try:
        kontrakt = None
        if o.tryb == 'natywny':
            kontrakt, bk = M.wczytaj_kontrakt_tozsamosci(o.kontrakt)
            if bk:
                raise M.BladMigawki('kontrakt tozsamosci odrzucony: ' + '; '.join(bk))
        mp, mq = M.wczytaj_migawke(o.przed), M.wczytaj_migawke(o.po)
        for k, m in (('przed', mp), ('po', mq)):
            art = m['meta'].get('artefakty') or {}
            ident[k].update(manifest_sha256=m['manifest_sha256'], punkt=art.get('punkt'), numer_punktu=art.get('numer_punktu'),
                            sesja=art.get('sesja'))
        w = porownaj(mp, mq, o.tryb, kontrakt, (o.punkt_przed, o.punkt_po))
        kod = KODY[w['werdykt_atrybucji']]
    except M.BladMigawki as e:
        w = {'werdykt_atrybucji': 'NIEKOMPLETNE', 'odrzucona': str(e), 'tryb': o.tryb}
    except Exception as e:  # noqa: BLE001
        w = {'werdykt_atrybucji': 'NIEKOMPLETNE', 'blad': f'{type(e).__name__}: {e}', 'tryb': o.tryb}
        kod = 3
    w['tozsamosc_wyniku'] = ident
    with open(o.wyjscie, 'x', encoding='utf-8') as f:
        json.dump(w, f, indent=1, ensure_ascii=False)
    print(json.dumps({k: w.get(k) for k in ('tablice_przed', 'tablice_po', 'nowe_wg_poziomu', 'ramki_przydzielone',
                                            'werdykt_atrybucji', 'odrzucona')}, ensure_ascii=False))
    return kod


if __name__ == '__main__':
    sys.exit(main())
