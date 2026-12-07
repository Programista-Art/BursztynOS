#!/usr/bin/env python3
"""BRB Faza 4C-S - niezalezny audytor EFEKTYWNYCH uprawnien stron i aliasow fizycznych (QEMU, tylko odczyt).

Przechodzi tablice stron goscia od CR3 przez polecenie monitora QEMU `xp /512gx` (odczyt pamieci fizycznej, maszyna
zatrzymana). Uprawnienia efektywne (Intel SDM t. 3A 4.6): zapis = iloczyn bitow R/W wszystkich poziomow (przy
CR0.WP = 1 dotyczy tez nadzorcy), uzytkownik = iloczyn U/S, wykonanie = brak NX na kazdym poziomie (NX dziala tylko
przy EFER.NXE = 1). Strony 1 GiB / 2 MiB / 4 KiB; wynik scalany w zakresy (bez logow per strona).

Raport (zakresy i bajty, nie liczba stron):
  - W+X efektywne (nadzorca / uzytkownik),
  - ramki fizyczne wykonywalne nadzorcy vs zapisywalne (dowolne VA, dowolny poziom uprzywilejowania) -> przeciecie =
    zapisywalny alias kodu jadra; osobno ramki wykonywalne uzytkownika z zapisywalnym aliasem nadzorcy,
  - uprawnienia segmentow obrazu (okno VA), HHDM nad podkladem obrazu, aliasy tozsamosciowe podkladu,
  - rozmiary stron, strona 0 (NULL), CR0.WP, EFER.NXE, CR4.SMEP/SMAP.

Faza 4C-S2 (audytuj_globalnie): agregacja ramek fizycznych PRZEZ WSZYSTKIE podane przestrzenie (baza + zywe klony):
ramka wykonywalna w jednej przestrzeni i zapisywalna w innej jest konfliktem, nawet gdy kazda przestrzen z osobna
wyglada poprawnie. Osobno: W+X nadzorcy/uzytkownika, zapisywalne aliasy ramek kodu jadra, kodu uzytkownika i danych
tylko do odczytu jadra, liczba unikalnych ramek 4 KiB w konfliktach, rodzaj VA aliasu (HHDM, tozsamosc < 4 GiB,
uzytkownik, inne mapowanie nadzorcy = okna tymczasowe / dynamiczne) i przestrzen, ktora go dostarcza.
"""
import re

HHDM = 0xFFFF800000000000
MASKA_ADRESU = 0x000FFFFFFFFFF000


def kanoniczny(va):
    return va | 0xFFFF000000000000 if va & (1 << 47) else va


class Czytnik:
    def __init__(self, qmp):
        self.qmp = qmp
        self.pamiec = {}
        self.odczyty = 0

    def tablica(self, pa):
        if pa in self.pamiec:
            return self.pamiec[pa]
        odp = self.qmp.polecenie('human-monitor-command', **{'command-line': f'xp /512gx {pa:#x}'})
        tekst = odp.get('return', '')
        wartosci = []
        for linia in tekst.splitlines():
            if ':' not in linia:
                continue
            wartosci += [int(x, 16) for x in linia.split(':', 1)[1].split()]
        self.odczyty += 1
        if len(wartosci) != 512:
            raise RuntimeError(f'xp {pa:#x}: {len(wartosci)} wpisow')
        self.pamiec[pa] = wartosci
        return wartosci


def rejestry(qmp):
    t = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
    def r(n):
        m = re.search(rf'\b{n}=([0-9a-fA-F]+)', t)
        return int(m.group(1), 16) if m else 0
    return {'cr0': r('CR0'), 'cr3': r('CR3'), 'cr4': r('CR4'), 'efer': r('EFER')}


def przejdz(czytnik, cr3, nxe):
    """Zwraca liste lisci (va, rozmiar, pa, w, x, u)."""
    liscie = []

    def rek(pa_tab, poziom, baza_va, w, u, nx):
        tab = czytnik.tablica(pa_tab)
        rozmiar = 1 << (12 + 9 * (poziom - 1))
        for i, e in enumerate(tab):
            if not e & 1:
                continue
            va = baza_va + i * rozmiar
            w2 = w and bool(e & 2)
            u2 = u and bool(e & 4)
            nx2 = nx or (nxe and bool(e >> 63))
            if poziom == 1 or (poziom in (2, 3) and e & 0x80):
                maska = MASKA_ADRESU & ~(rozmiar - 1)
                liscie.append((kanoniczny(va), rozmiar, e & maska, w2, not nx2, u2))
            else:
                rek(e & MASKA_ADRESU, poziom - 1, va, w2, u2, nx2)

    rek(cr3 & MASKA_ADRESU, 4, 0, True, True, False)
    return liscie


def scal(przedzialy):
    p = sorted(przedzialy)
    wynik = []
    for a, b in p:
        if wynik and a <= wynik[-1][1]:
            wynik[-1][1] = max(wynik[-1][1], b)
        else:
            wynik.append([a, b])
    return wynik


def przeciecie(x, y):
    i = j = 0
    wynik = []
    while i < len(x) and j < len(y):
        a, b = max(x[i][0], y[j][0]), min(x[i][1], y[j][1])
        if a < b:
            wynik.append([a, b])
        if x[i][1] < y[j][1]:
            i += 1
        else:
            j += 1
    return wynik


def bajty(p):
    return sum(b - a for a, b in p)


def audytuj(qmp, baza_obrazu=None, segmenty=None, cr3=None):
    """segmenty: lista (nazwa, va_od, va_do). Zwraca (tekst_raportu, slownik_podsumowania)."""
    reg = rejestry(qmp)
    if cr3 is None:
        cr3 = reg['cr3']
    nxe = bool(reg['efer'] & (1 << 11))
    cz = Czytnik(qmp)
    liscie = przejdz(cz, cr3, nxe)
    L = []
    L.append(f'CR3={cr3:#x} CR0={reg["cr0"]:#x} (WP={int(bool(reg["cr0"] >> 16 & 1))}) CR4={reg["cr4"]:#x} '
             f'(SMEP={int(bool(reg["cr4"] >> 20 & 1))} SMAP={int(bool(reg["cr4"] >> 21 & 1))}) EFER={reg["efer"]:#x} '
             f'(NXE={int(nxe)}) tablic={cz.odczyty} lisci={len(liscie)}')
    rozm = {}
    for l in liscie:
        rozm[l[1]] = rozm.get(l[1], 0) + 1
    L.append('liscie wg rozmiaru: ' + ', '.join(f'{k // 1024} KiB={v}' for k, v in sorted(rozm.items())))
    wx_s = [(l[0], l[0] + l[1]) for l in liscie if l[3] and l[4] and not l[5]]
    wx_u = [(l[0], l[0] + l[1]) for l in liscie if l[3] and l[4] and l[5]]
    L.append(f'W+X efektywne: nadzorca {bajty(scal(wx_s))} B w {len(scal(wx_s))} zakresach VA, uzytkownik {bajty(scal(wx_u))} B')
    for a, b in scal(wx_s)[:8]:
        L.append(f'  W+X nadzorca VA {a:#x}-{b:#x}')
    exe_s = scal([(l[2], l[2] + l[1]) for l in liscie if l[4] and not l[5]])
    exe_u = scal([(l[2], l[2] + l[1]) for l in liscie if l[4] and l[5]])
    zap = scal([(l[2], l[2] + l[1]) for l in liscie if l[3]])
    alias_s = przeciecie(exe_s, zap)
    alias_u = przeciecie(exe_u, zap)
    L.append(f'ramki wykonywalne nadzorcy: {bajty(exe_s)} B; zapisywalne (dowolne VA): {bajty(zap)} B; '
             f'PRZECIECIE (zapisywalny alias kodu jadra): {bajty(alias_s)} B w {len(alias_s)} zakresach')
    for a, b in alias_s[:8]:
        L.append(f'  alias W kodu nadzorcy PA {a:#x}-{b:#x}')
    L.append(f'ramki wykonywalne uzytkownika: {bajty(exe_u)} B; z zapisywalnym aliasem: {bajty(alias_u)} B (raport osobny)')
    if alias_u:   # Faza 4C-D: przez ktore VA istnieje zapisywalny alias ramek kodu uzytkownika
        kat = {}
        for l in liscie:
            if not l[3]:
                continue
            nak = przeciecie(alias_u, [(l[2], l[2] + l[1])])
            if not nak:
                continue
            k = ('uzytkownik' if l[5] else 'HHDM' if l[0] >= HHDM else
                 'tozsamosc<4GiB' if l[0] + l[1] <= (1 << 32) and l[0] == l[2] else 'inne-nadzorca')
            kat[k] = kat.get(k, 0) + bajty(nak)
        L.append('  alias W kodu uzytkownika wg VA: ' + ', '.join(f'{k}={v} B' for k, v in sorted(kat.items())))
    uzyt = [(l[0], l[0] + l[1]) for l in liscie if l[5]]
    L.append(f'strony uzytkownika: {bajty(scal(uzyt))} B; strona 0 (NULL) zmapowana: '
             f'{any(l[0] <= 0 < l[0] + l[1] for l in liscie)}')
    hhdm_w_obrazie = None
    if segmenty and baza_obrazu is not None:
        va0 = min(s[1] for s in segmenty)
        for nazwa, od, do in segmenty:
            st = {}
            for l in liscie:
                a, b = max(l[0], od), min(l[0] + l[1], do)
                if a < b:
                    k = ('W' if l[3] else 'R') + ('X' if l[4] else '-') + ('U' if l[5] else 'S')
                    st[k] = st.get(k, 0) + (b - a)
            pod = sum(st.values())
            L.append(f'segment {nazwa} VA {od:#x}-{do:#x}: ' + ', '.join(f'{k}={v} B' for k, v in sorted(st.items())) +
                     f' (zmapowane {pod} z {do - od} B)')
        pa_od, pa_do = baza_obrazu, baza_obrazu + (max(s[2] for s in segmenty) - va0)
        hh = {}
        tozs = 0
        for l in liscie:
            a, b = max(l[2], pa_od), min(l[2] + l[1], pa_do)
            if a >= b or (l[0] >= va0 and l[0] < va0 + (pa_do - pa_od)):
                continue
            if l[0] >= HHDM:
                k = ('W' if l[3] else 'R') + ('X' if l[4] else '-')
                hh[k] = hh.get(k, 0) + (b - a)
            else:
                tozs += b - a
        hhdm_w_obrazie = hh
        L.append('HHDM nad podkladem obrazu (PA {:#x}-{:#x}): '.format(pa_od, pa_do) +
                 (', '.join(f'{k}={v} B' for k, v in sorted(hh.items())) or 'brak') +
                 f'; inne aliasy podkladu (poza oknem i HHDM): {tozs} B')
    podsum = {'cr3': cr3, 'wx_nadzorca': bajty(scal(wx_s)), 'wx_uzytkownik': bajty(scal(wx_u)),
              'alias_kodu_jadra': bajty(alias_s), 'alias_kodu_uzytkownika': bajty(alias_u),
              'wp': bool(reg['cr0'] >> 16 & 1), 'nxe': nxe, 'smep': bool(reg['cr4'] >> 20 & 1),
              'smap': bool(reg['cr4'] >> 21 & 1), 'hhdm_obraz': hhdm_w_obrazie}
    return '\n'.join(L), podsum


def rodzaj_va(l):
    """Rodzaj VA liscia (va, rozmiar, pa, w, x, u)."""
    if l[5]:
        return 'uzytkownik'
    if l[0] >= HHDM:
        return 'HHDM'
    if l[0] + l[1] <= (1 << 32) and l[0] == l[2]:
        return 'tozsamosc<4GiB'
    return 'inne-nadzorca'


def ramki_4k(p):
    return sum((b - a + 0xFFF) // 0x1000 for a, b in p)


def audytuj_globalnie(qmp, cr3s, baza_obrazu=None, segmenty=None):
    """Faza 4C-S2: agregacja aliasow fizycznych przez wszystkie przestrzenie `cr3s` (pierwsza = przestrzen jadra).
    Wspolny czytnik: tablice gornej polowy (wspolne) sa czytane raz. Zwraca (tekst, podsumowanie)."""
    reg = rejestry(qmp)
    nxe = bool(reg['efer'] & (1 << 11))
    cz = Czytnik(qmp)
    per = []
    for c in cr3s:
        per.append((c, przejdz(cz, c, nxe)))
    L = [f'AUDYT GLOBALNY: przestrzeni={len(per)} tablic={cz.odczyty} WP={int(bool(reg["cr0"] >> 16 & 1))} '
         f'NXE={int(nxe)} SMEP={int(bool(reg["cr4"] >> 20 & 1))} SMAP={int(bool(reg["cr4"] >> 21 & 1))}']
    wx_s, wx_u, exe_s, exe_u, zap = [], [], [], [], []
    for c, liscie in per:
        for l in liscie:
            r = (l[2], l[2] + l[1])
            if l[3] and l[4]:
                (wx_u if l[5] else wx_s).append((l[0], l[0] + l[1]))
            if l[4]:
                (exe_u if l[5] else exe_s).append(r)
            if l[3]:
                zap.append(r)
    exe_s, exe_u, zap = scal(exe_s), scal(exe_u), scal(zap)
    alias_s = przeciecie(exe_s, zap)
    alias_u = przeciecie(exe_u, zap)
    ro = []
    if segmenty and baza_obrazu is not None:
        va0 = min(sg[1] for sg in segmenty)
        for nazwa, od, do in segmenty:
            if '[R]' in nazwa:   # segment tylko do odczytu (np. .rodata) wg flag readelf
                ro.append((baza_obrazu + od - va0, baza_obrazu + do - va0))
    ro = scal(ro)
    alias_ro = przeciecie(ro, zap)
    konflikt = scal(alias_s + alias_u + alias_ro)
    L.append(f'W+X efektywne (suma przestrzeni): nadzorca {bajty(scal(wx_s))} B, uzytkownik {bajty(scal(wx_u))} B')
    L.append(f'ramki wykonywalne: nadzorcy {bajty(exe_s)} B, uzytkownika {bajty(exe_u)} B; zapisywalne gdziekolwiek '
             f'{bajty(zap)} B')
    L.append(f'zapisywalne aliasy: kodu jadra {bajty(alias_s)} B, kodu uzytkownika {bajty(alias_u)} B, '
             f'danych RO jadra {bajty(alias_ro)} B; unikalne ramki 4 KiB w konfliktach: {ramki_4k(konflikt)}')
    kat = {}
    zrodla = {}
    if konflikt:
        for c, liscie in per:
            for l in liscie:
                if not l[3]:
                    continue
                nak = przeciecie(konflikt, [(l[2], l[2] + l[1])])
                if nak:
                    k = rodzaj_va(l)
                    kat[k] = kat.get(k, 0) + bajty(nak)
                    zrodla[f'{c:#x}'] = zrodla.get(f'{c:#x}', 0) + bajty(nak)
        L.append('  aliasy wg rodzaju VA: ' + ', '.join(f'{k}={v} B' for k, v in sorted(kat.items())))
        L.append('  aliasy wg przestrzeni (CR3): ' + ', '.join(f'{k}={v} B' for k, v in sorted(zrodla.items())))
        for a, b in konflikt[:8]:
            L.append(f'  konflikt PA {a:#x}-{b:#x}')
    # Przekrojowe: ramka U+X w jednej przestrzeni, zapisywalna WYLACZNIE w innej (wykrywalne tylko globalnie).
    miedzy = 0
    for c, liscie in per:
        ex_c = scal([(l[2], l[2] + l[1]) for l in liscie if l[4] and l[5]])
        zap_c = scal([(l[2], l[2] + l[1]) for l in liscie if l[3]])
        lokalne = przeciecie(ex_c, zap_c)
        miedzy += bajty(przeciecie(ex_c, zap)) - bajty(lokalne)
    L.append(f'konflikty miedzy przestrzeniami (kod uzytkownika w jednej, zapis tylko w innej): {miedzy} B')
    podsum = {'przestrzenie': len(per), 'wx_nadzorca': bajty(scal(wx_s)), 'wx_uzytkownik': bajty(scal(wx_u)),
              'alias_kodu_jadra': bajty(alias_s), 'alias_kodu_uzytkownika': bajty(alias_u),
              'alias_ro_jadra': bajty(alias_ro), 'ramki_konfliktu': ramki_4k(konflikt), 'miedzy_przestrzeniami': miedzy,
              'wg_rodzaju': kat, 'kod_uzytkownika': bajty(exe_u)}
    return '\n'.join(L), podsum


# ================================================================================================ Faza 6-S.5a
"""Faza 6-S.5a: niezalezny audyt RAMEK fizycznych (wyrocznia ZT-12; nie czyta licznika mapowan ani rekordow
wlasnosci jako prawdy - rekordy SHM i listy procesow sa TWIERDZENIAMI weryfikowanymi wzgledem lisci).

Model:
  - Struktury fizyczne: kazda tablica (PA) odwiedzana raz. Baza jadra: pelne 512 wpisow PML4. Klon: dolna polowa
    (0..255) prywatna; gorna polowa MUSI byc kopia wpisow bazy (wspolne poddrzewa jadra) - rozbieznosc = naruszenie.
    Tablica dolnej polowy osiagalna z dwoch korzeni = naruszenie (prywatna struktura wspoldzielona).
  - Rozliczenie: jednostka = FIZYCZNY wpis-lisc (tablica_pa, indeks) - liczony raz, niezaleznie od liczby korzeni,
    przez ktore jest logicznie widoczny. Obok: rozliczenie LOGICZNE (per przestrzen). Duzy lisc = PRZEDZIAL ramek 4 KiB
    (6-S.5a-H: bez rozwijania na pojedyncze ramki; zamiatanie granic, rozlaczne segmenty o stalym pokryciu).
  - Uprawnienia efektywne: iloczyn W i U oraz suma NX po wszystkich poziomach (NX tylko przy EFER.NXE), G z liscia.
  - Autoryzowane mapowania bezposrednie (nieliczone): HHDM (nadzorca, NX, VA = HHDM + PA, poddrzewo bazy gornej
    polowy, ramka RAM wg mapy dostepnosci PMM) i tozsamosc (nadzorca, NX, VA == PA < 4 GiB, poza oknem obrazu).
    Okno obrazu: PA musi wynikac z ukladu segmentow, uprawnienia z flag segmentu. Rownosc liczbowa VA/PA SAMA nie
    autoryzuje: lisc U, wykonywalny, poza oknem albo w niewlasciwym poddrzewie jest liczony i oceniany.
  - Brak danych (nieczytelna tablica, brak PMM, brak listy SHM, brak wyliczenia korzeni) => NIEKOMPLETNE, nigdy PASS.
"""
import bisect
import itertools
import struct

HHDM_KONIEC = HHDM + (1 << 32)
BIT_A, BIT_D, BIT_PS, BIT_G, BIT_SHARED = 1 << 5, 1 << 6, 1 << 7, 1 << 8, 1 << 9
MAKS_PHYS = 1 << 52
LIMIT_ALOKOWALNY = 1 << 30
MASKA64 = (1 << 64) - 1


class BrakDanych(Exception):
    pass


def _splitmix(x):
    x = (x + 0x9E3779B97F4A7C15) & MASKA64
    x = ((x ^ (x >> 30)) * 0xBF58476D1CE4E5B9) & MASKA64
    x = ((x ^ (x >> 27)) * 0x94D049BB133111EB) & MASKA64
    return x ^ (x >> 31)


def skrot_wpisu(tablica_pa, idx, wpis):
    """Wklad wpisu do skrotu struktur (identyczny z diagnostycznym skanerem jadra). A/D pomijane (ustawia sprzet)."""
    return _splitmix((tablica_pa | idx) ^ _splitmix(wpis & ~(BIT_A | BIT_D) & MASKA64))


class CzytnikSlownikowy:
    """Czytnik fikstur hosta: {pa: [512 wpisow]}; brak = BrakDanych."""
    def __init__(self, tablice):
        self.tablice = tablice
        self.odczyty = 0

    def tablica(self, pa):
        if pa not in self.tablice:
            raise BrakDanych(f'tablica {pa:#x} nieczytelna')
        t = self.tablice[pa]
        if len(t) != 512:
            raise BrakDanych(f'tablica {pa:#x}: {len(t)} wpisow')
        self.odczyty += 1
        return t


def bit_mapy(mapa, ramka):
    b = ramka >> 3
    return b < len(mapa) and bool(mapa[b] & (1 << (ramka & 7)))


def _okno_obrazu(segmenty, va):
    for s in segmenty or ():
        if s['va_od'] <= va < s['va_do']:
            return s
    return None


# ---- Faza 6-S.5a-H: kontrakt zasobowy audytora ramek (skonczone granice; przekroczenie = NIEKOMPLETNE, nigdy PASS)
# Uzasadnienie (konfiguracja Bursztyn OS, jadro/mm/vmm.cpp, jadro/bws/scheduler.h, jadro/mm/pmm.cpp):
#   - korzenie: rejestr przestrzeni VMM_MAKS_PRZESTRZENI = 256 (+ baza); procesow MAKS_PROCESOW = 16;
#   - tablice: obserwowane 433 tablice w dzialajacym systemie (Faza 6-R, 16 procesow); liscie 4 KiB dla wszystkich 2^18
#     ramek alokowalnych to 512 tablic PT; limit 4096 (x9,5 obserwacji, 16 MiB tablic);
#   - odwiedziny wpisow: tablica dolnej polowy odwiedzana z jednego korzenia, wspolne poddrzewa gornej polowy tylko z bazy
#     -> legalnie <= 512 * liczba tablic; limit 512 * MAKS_TABLIC chroni przed strukturami wskazujacymi wielokrotnie
#     te same tablice (koszt multiplikatywny po poziomach);
#   - liscie fizyczne: ramek alokowalnych PMM 2^18 (MAKS_ADRES_ALOKOWALNY = 1 GiB) + mapowania bezposrednie (~2*10^4)
#     + kopie tozsamosci w klonach (16 * ~2560); limit 2^19; przy 433 tablicach mozliwych wpisow jest <= 221 696;
#   - przedzialy rozliczenia: 1 na lisc, segmenty po zamiataniu <= 2 * liczba lisci (niezaleznie od rozmiaru stron);
#   - operacje na mapach PMM: domena PMM = 2^20 ramek (4 GiB); segmenty rozliczenia sa rozlaczne, wiec kontrola wolnych
#     ramek <= 2^20; kontrola dostepnosci HHDM <= 2^20 w stanie legalnym (rozlaczne liscie); limit 2^24 obejmuje
#     nakladajace sie liscie znieksztalconego wejscia;
#   - zapis diagnostyczny: <= 4096 naruszen ze szczegolami; liczniki 'rodzaje' zawsze pelne, nadwyzka liczona.
MAKS_KORZENI = 256
MAKS_TABLIC = 4096
MAKS_ODWIEDZIN_WPISOW = 512 * MAKS_TABLIC
MAKS_LISCI = 1 << 19
MAKS_SEGMENTOW_OBRAZU = 64
MAKS_OPERACJI_RAMEK = 1 << 24
MAKS_NARUSZEN_ZAPISANYCH = 4096
DOMENA_PMM = 1 << 20
ROZMIARY_LISCI = (1 << 12, 1 << 21, 1 << 30)   # PT 4 KiB, PD 2 MiB, PDPT 1 GiB; PML4 nie ma lisci (4 poziomy, bez LA57)
# ---- Faza 6-S.5a akceptacja: budzet PAMIECI (granice strukturalne nie ograniczaja pamieci do budzetu obciazenia).
# Pomiar (pomiar_zasobow_audytora_6s5a.py, tracemalloc, 3 warianty x 4 punkty, liniowo): szczyt sterty <= 1800,5 B na
# fizyczny lisc (wariant z tablicami wspoldzielonymi) - lacznie z przedzialami, sortowaniem zdarzen, segmentami,
# indeksami i naruszeniami; tablica wejsciowa czytnika (lista 512 int) 20 600 B. Ekstrapolacja do MAKS_LISCI (2^19):
# ~900 MiB sterty + 80,5 MiB tablic (MAKS_TABLIC) + interpreter > MemoryHigh 768 MiB scope obciazenia. Dlatego budzet:
# szacunek = lisci * B_LISC + tablic * B_TABLICA + B_STALY (zapas 1,25 na wspolczynnikach); przekroczenie budzetu =
# LimitZasobow (NIEKOMPLETNE) ZANIM pamiec zostanie zuzyta; MemoryError = takze NIEKOMPLETNE. Mapowania nie sa pomijane.
BUDZET_PAMIECI_MIB = 640           # ponizej MemoryHigh 768 MiB scope obciazenia (zapas 128 MiB)
B_LISC = 2251                      # 1800,5 B * 1,25
B_TABLICA = 26000                  # (20 600 B wejscia + ~200 B indeksu) * 1,25
B_STALY = 64 << 20                 # interpreter, modul, fragmentacja


def szacunek_pamieci(lisci, tablic):
    return lisci * B_LISC + tablic * B_TABLICA + B_STALY


class LimitZasobow(Exception):
    """Analiza przekroczylaby kontrakt zasobowy audytora - wynik NIEKOMPLETNE, nie dowod bezpieczenstwa."""


# ---- Faza 6-S.5a akceptacja: metadane CPU goscia (stronicowanie IA-32e, 4 poziomy, bez LA57)
# Reguly architektoniczne (Intel SDM t. 3A rozdz. 4.5, AMD APM t. 2 rozdz. 5.3), stosowane do OBECNYCH wpisow:
#   - bity adresu [51:MAXPHYADDR] kazdego wpisu (tablicy i liscia) oraz CR3 sa zarezerwowane (musza byc 0);
#   - bit 63 (XD/NX) zarezerwowany przy EFER.NXE = 0;
#   - PS w PML4E zarezerwowany (bez lisci 512 GiB);
#   - PS w PDPTE (lisc 1 GiB) dozwolony wylacznie przy CPUID.80000001H:EDX.Page1GB[26] = 1, inaczej zarezerwowany;
#   - PS w PDE (lisc 2 MiB) ZAWSZE dozwolony w IA-32e - CR4.PSE nie ma znaczenia (regula trybu legacy NIE dotyczy);
#   - duzy lisc: bit 12 = PAT, bity 20:13 (2 MiB) / 29:13 (1 GiB) zarezerwowane; lisc 4 KiB: bit 7 = PAT (nie PS);
#   - bity 62:52 ignorowane (oprogramowanie / klucze ochrony przy CR4.PKE) - bez oceny.
# Metadane musza byc ZWERYFIKOWANE (np. CPUID goscia odczytany w sesji i zgodny z konfiguracja QEMU). Brak, niepelne,
# niezweryfikowane albo poza zakresem architektonicznym = brak danych => NIEKOMPLETNE (nigdy bezwarunkowy PASS).
MAXPHYADDR_MIN, MAXPHYADDR_MAKS = 36, 52
POLA_CPU = ('maxphyaddr', 'page1gb', 'zweryfikowane', 'zrodlo')


def metadane_cpu(cpu):
    """Zwraca (maxphyaddr, page1gb, braki). Przy braku/niepoprawnosci: zachowawczo 52 i True (walidacja geometrii
    trwa, by zglosic naruszenia), a braki wymuszaja NIEKOMPLETNE."""
    braki = []
    if not isinstance(cpu, dict) or any(k not in cpu for k in POLA_CPU):
        return MAXPHYADDR_MAKS, True, ['brak pelnych metadanych CPU goscia (MAXPHYADDR, Page1GB) - geometria niepelna']
    m, g = cpu['maxphyaddr'], cpu['page1gb']
    if cpu['zweryfikowane'] is not True:
        braki.append(f'metadane CPU goscia niezweryfikowane (zrodlo: {cpu["zrodlo"]!r})')
    if not isinstance(m, int) or isinstance(m, bool) or not MAXPHYADDR_MIN <= m <= MAXPHYADDR_MAKS:
        braki.append(f'MAXPHYADDR {m!r} poza zakresem architektonicznym {MAXPHYADDR_MIN}..{MAXPHYADDR_MAKS}')
        m = MAXPHYADDR_MAKS
    if not isinstance(g, bool):
        braki.append(f'Page1GB {g!r} nie jest wartoscia logiczna')
        g = True
    return m, g, braki


def bity_ponad_maxphyaddr(e, maxphyaddr):
    """Bity adresu [51:maxphyaddr] wpisu (zarezerwowane)."""
    return e & MASKA_ADRESU & ~((1 << maxphyaddr) - 1)


def geometria_liscia(rozmiar, e):
    """Adres fizyczny liscia o rozmiarze wynikajacym z poziomu. Duzy lisc (2 MiB / 1 GiB): bit 12 to PAT (nie adres),
    bity 20:13 / 29:13 sa zarezerwowane i musza byc 0. Zwraca (pa, opis_bledu | None)."""
    pa = e & MASKA_ADRESU & ~(rozmiar - 1)
    if rozmiar > 0x1000 and (e & MASKA_ADRESU) & (rozmiar - 1) & ~0x1000:   # bity zarezerwowane duzego liscia (poza PAT)
        return pa, 'niewyrownany duzy lisc'
    return pa, None


def kontrakt_przedzialu(pa, rozmiar, maks_phys=MAKS_PHYS):
    """Warstwa rozliczenia przyjmuje WYLACZNIE geometrie lisci x86-64 (niezaleznie od walidacji w walkerze):
    rozmiar 4 KiB / 2 MiB / 1 GiB, wyrownany PA, koniec <= 2^MAXPHYADDR (domyslnie 2^52). Opis naruszenia albo None."""
    if rozmiar not in ROZMIARY_LISCI:
        return f'rozmiar {rozmiar:#x} nie jest rozmiarem liscia'
    if pa % rozmiar:
        return f'PA {pa:#x} niewyrownany do {rozmiar:#x}'
    if pa + rozmiar > maks_phys:
        return f'PA {pa:#x} + {rozmiar:#x} poza {maks_phys.bit_length() - 1} bitami'
    return None


def rozlicz_przedzialy(przedzialy):
    """przedzialy: [(ramka_od, ramka_do, wektor)]. Zamiatanie granic: rozlaczne segmenty (od, do, *sumy wektorow) o
    niezerowej sumie. Czas O(n log n), pamiec O(n) w liczbie przedzialow - niezaleznie od liczby ramek w przedziale."""
    zdarzenia = []
    for a, b, v in przedzialy:
        zdarzenia.append((a, v))
        zdarzenia.append((b, tuple(-x for x in v)))
    zdarzenia.sort(key=lambda z: z[0])
    segmenty, suma, poprzednia, i, n = [], [0, 0, 0, 0, 0, 0], None, 0, len(zdarzenia)
    while i < n:
        f = zdarzenia[i][0]
        if poprzednia is not None and f > poprzednia and any(suma):
            segmenty.append((poprzednia, f, *suma))
        while i < n and zdarzenia[i][0] == f:
            for k, x in enumerate(zdarzenia[i][1]):
                suma[k] += x
            i += 1
        poprzednia = f
    return segmenty


class Liczone:
    """Liczba fizycznych wpisow niebezposrednich per ramka 4 KiB - zapytanie po segmentach (bisect), bez rozwijania."""
    def __init__(self, segmenty):
        self.seg = [s for s in segmenty if s[2]]
        self.starty = [s[0] for s in self.seg]

    def get(self, ramka, domyslna=None):
        i = bisect.bisect_right(self.starty, ramka) - 1
        if i >= 0 and ramka < self.seg[i][1]:
            return self.seg[i][2]
        return domyslna


class Pokrycie:
    """Czy [od, do) zawiera sie w JEDNYM z przedzialow (jak any(a <= od and do <= b)), O(log n) na zapytanie."""
    def __init__(self, przedzialy):
        p = sorted(przedzialy)
        self.starty = [a for a, _ in p]
        self.maks_konca = list(itertools.accumulate((b for _, b in p), max))

    def zawiera(self, od, do):
        i = bisect.bisect_right(self.starty, od) - 1
        return i >= 0 and self.maks_konca[i] >= do


def _okno_bitow(mapa, od, do):
    """Bity mapy dla ramek [od, do) jako liczba (bit 0 = ramka od); poza dlugoscia mapy = 0. Koszt O((do-od)/8)."""
    if do <= od:
        return 0
    return (int.from_bytes(mapa[od >> 3:(do + 7) >> 3], 'little') >> (od & 7)) & ((1 << (do - od)) - 1)


def _caly_zakres_ustawiony(mapa, od, do, ramki):
    """Kazda ramka [od, do) w domenie PMM i w zasiegu mapy ma bit ustawiony (ramki spoza domeny/mapy - bez oceny)."""
    do = min(do, DOMENA_PMM, len(mapa) * 8)
    if do <= od:
        return True
    ramki(do - od)
    return _okno_bitow(mapa, od, do) == (1 << (do - od)) - 1


def _wolne_dostepne(pmm, od, do, ramki):
    """Maska ramek [od, do) dostepnych i wolnych w PMM."""
    if do <= od:
        return 0
    ramki(do - od)
    return _okno_bitow(pmm['dostepne'], od, do) & _okno_bitow(pmm['wolne'], od, do)


def audytuj_ramki(cz, wej):
    """wej: baza (PA PML4 bazy), korzenie (lista PA zarejestrowanych klonow; None = brak wyliczenia), liczba_rejestru
    (pole licznika z pamieci), cr3_cpu, procesy (lista (pid, stan, cr3_pa) - twierdzenia), nxe,
    pmm ({'wolne': bytes, 'dostepne': bytes} albo None), segmenty (okno obrazu: va_od, va_do, pa_od, w, x),
    shm (lista (cr3_pa, va, pa_oczekiwana) albo None), stany_zywe (zbior stanow procesu uznanych za zywe).
    Zwraca slownik wynikow (werdykt PASS / FAIL / NIEKOMPLETNE). Przekroczenie kontraktu zasobowego (Faza 6-S.5a-H)
    = NIEKOMPLETNE z opisem limitu - nigdy PASS i nigdy dowod, ze stan pamieci jest bezpieczny."""
    try:
        return _audytuj_ramki(cz, wej)
    except MemoryError:
        e = 'brak pamieci (MemoryError) - analiza przerwana'
        return audytuj_ramki_limit(e)
    except LimitZasobow as e:
        return audytuj_ramki_limit(str(e))


def audytuj_ramki_limit(e):
    """Wynik przy przekroczeniu kontraktu zasobowego albo budzetu pamieci: NIEKOMPLETNE, bez czesciowych wnioskow."""
    return {'werdykt': 'NIEKOMPLETNE', 'braki': [f'limit zasobow audytora: {e}'], 'naruszenia': [], 'rodzaje': {},
            'naruszenia_pominiete': 0, 'limit_zasobow': e, 'korzenie': 0, 'tablice': 0, 'tablice_gorne': 0,
            'tablice_wielu_korzeni': 0, 'liscie_fizyczne': 0, 'liscie_logiczne': 0, 'logiczne_per_korzen': {},
            'klasy': {}, 'ramki_liczone': 0, 'wpisy_liczone': 0, 'wpisy_liczone_logicznie': 0,
            'max_licznik_ramki': 0, 'liczone_ponizej_1g': 0, 'segmenty_rozliczenia': 0, 'skrot': 0,
            'rozbiezne_wpisy_jadra': 0, 'zasoby': {}, '_liczone': Liczone([])}


def _audytuj_ramki(cz, wej):
    braki, naruszenia = [], []
    # 6-S.5a akceptacja: EFER.NXE i metadane CPU sa WYMAGANE (brak = NIEKOMPLETNE, wartosc zachowawcza tylko do walidacji)
    nxe = wej.get('nxe')
    if not isinstance(nxe, bool):
        braki.append('brak EFER.NXE (rejestr goscia) - geometria niepelna')
        nxe = True
    maxphy, page1gb, braki_cpu = metadane_cpu(wej.get('cpu'))
    braki.extend(braki_cpu)
    maks_phys = 1 << maxphy
    rodzaje = {}
    tabele = {}              # pa -> {'poziom', 'korzenie': set, 'gorna': bool}
    liscie_fiz = {}          # (tab_pa, idx) -> lisc
    logiczne = {}            # korzen -> liczba lisci logicznych
    rozbiezne_korzenie = set()
    zasoby = {'odwiedziny_wpisow': 0, 'operacje_ramek': 0}
    budzet_b = int(wej.get('budzet_pamieci_mib', BUDZET_PAMIECI_MIB) * (1 << 20))

    def budzet():
        if szacunek_pamieci(len(liscie_fiz), len(tabele)) > budzet_b:
            raise LimitZasobow(f'budzet pamieci audytora {budzet_b >> 20} MiB: szacunek '
                               f'{szacunek_pamieci(len(liscie_fiz), len(tabele)) >> 20} MiB dla {len(liscie_fiz)} lisci '
                               f'i {len(tabele)} tablic')
    skrot = 0
    rozbiezne = 0

    def narusz(rodzaj, **kw):
        rodzaje[rodzaj] = rodzaje.get(rodzaj, 0) + 1
        if len(naruszenia) < MAKS_NARUSZEN_ZAPISANYCH:
            naruszenia.append(dict(rodzaj=rodzaj, **kw))

    def ramki(n):
        zasoby['operacje_ramek'] += n
        if zasoby['operacje_ramek'] > MAKS_OPERACJI_RAMEK:
            raise LimitZasobow(f'operacje na mapach PMM > {MAKS_OPERACJI_RAMEK} ramek')

    def rek(korzen, pa_tab, poziom, baza_va, w, u, nx, gorna, zakres):
        nonlocal skrot
        if pa_tab >= maks_phys or pa_tab & 0xFFF:
            narusz('zle-sformatowany', korzen=korzen, tablica=pa_tab, opis=f'adres tablicy (MAXPHYADDR {maxphy})')
            return
        info = tabele.get(pa_tab)
        if info is not None and info['poziom'] != poziom:
            narusz('zle-sformatowany', korzen=korzen, tablica=pa_tab, opis='tablica na dwoch poziomach')
            return
        pierwszy = info is None
        if pierwszy:
            if len(tabele) >= MAKS_TABLIC:
                raise LimitZasobow(f'unikalne tablice stron > {MAKS_TABLIC}')
            info = tabele[pa_tab] = {'poziom': poziom, 'korzenie': set(), 'gorna': gorna}
            budzet()
        if not gorna and info['korzenie'] and korzen not in info['korzenie']:
            narusz('wspoldzielona-struktura-prywatna', korzen=korzen, tablica=pa_tab)
        info['korzenie'].add(korzen)
        try:
            tab = cz.tablica(pa_tab)
        except Exception as e:  # noqa: BLE001
            braki.append(f'tablica {pa_tab:#x}: {e}')
            return
        zasoby['odwiedziny_wpisow'] += len(zakres)
        if zasoby['odwiedziny_wpisow'] > MAKS_ODWIEDZIN_WPISOW:
            raise LimitZasobow(f'odwiedziny wpisow > {MAKS_ODWIEDZIN_WPISOW}')
        rozmiar = 1 << (12 + 9 * (poziom - 1))
        for i in zakres:
            e = tab[i]
            if not e & 1:
                continue
            if pierwszy:
                skrot = (skrot + skrot_wpisu(pa_tab, i, e)) & MASKA64
            va = kanoniczny(baza_va + i * rozmiar)
            if not nxe and e >> 63:
                narusz('zle-sformatowany', korzen=korzen, tablica=pa_tab, indeks=i, opis='bit 63 (NX) bez EFER.NXE')
            if bity_ponad_maxphyaddr(e, maxphy):
                narusz('zle-sformatowany', korzen=korzen, tablica=pa_tab, indeks=i,
                       opis=f'bity zarezerwowane powyzej MAXPHYADDR {maxphy}')
                continue
            w2, u2 = w and bool(e & 2), u and bool(e & 4)
            nx2 = nx or (nxe and bool(e >> 63))
            if poziom == 4 and e & BIT_PS:
                narusz('zle-sformatowany', korzen=korzen, tablica=pa_tab, indeks=i, opis='PS w PML4')
                continue
            if poziom == 3 and e & BIT_PS and not page1gb:
                narusz('zle-sformatowany', korzen=korzen, tablica=pa_tab, indeks=i, opis='PS w PDPTE bez Page1GB')
                continue
            if poziom == 1 or e & BIT_PS:
                pa, blad = geometria_liscia(rozmiar, e)
                if blad:
                    narusz('zle-sformatowany', korzen=korzen, tablica=pa_tab, indeks=i, opis=blad)
                l = {'korzen': korzen, 'va': va, 'rozmiar': rozmiar, 'pa': pa, 'w': w2, 'x': not nx2, 'u': u2,
                     'g': bool(e & BIT_G), 'shared': bool(e & BIT_SHARED), 'wpis': e, 'miejsce': (pa_tab, i),
                     'gorna': gorna}
                logiczne[korzen] = logiczne.get(korzen, 0) + 1
                if (pa_tab, i) not in liscie_fiz:
                    if len(liscie_fiz) >= MAKS_LISCI:
                        raise LimitZasobow(f'fizyczne wpisy-liscie > {MAKS_LISCI}')
                    liscie_fiz[(pa_tab, i)] = l
                    if not len(liscie_fiz) & 1023:
                        budzet()
                else:
                    liscie_fiz[(pa_tab, i)].setdefault('widoczny_z', set()).add(korzen)
            else:
                rek(korzen, e & MASKA_ADRESU, poziom - 1, baza_va + i * rozmiar, w2, u2, nx2,
                    gorna or (poziom == 4 and i >= 256), range(512))

    baza = wej.get('baza')
    korzenie = wej.get('korzenie')
    if baza is None:
        braki.append('brak korzenia bazy')
    if korzenie is None:
        braki.append('brak wyliczenia korzeni (rejestr)')
        korzenie = []
    if len(korzenie) > MAKS_KORZENI:
        raise LimitZasobow(f'korzenie klonow {len(korzenie)} > {MAKS_KORZENI}')
    segmenty = wej.get('segmenty') or []
    if len(segmenty) > MAKS_SEGMENTOW_OBRAZU:
        raise LimitZasobow(f'segmenty obrazu {len(segmenty)} > {MAKS_SEGMENTOW_OBRAZU}')
    if wej.get('liczba_rejestru') is not None and wej['liczba_rejestru'] != len(korzenie):
        narusz('wyliczenie-korzeni-niespojne', licznik=wej['liczba_rejestru'], wpisy=len(korzenie))
        braki.append('licznik rejestru != liczba wpisow')
    if len(set(korzenie)) != len(korzenie) or (baza in korzenie):
        narusz('korzen-zduplikowany')
    pml4_bazy = None
    if baza is not None:
        try:
            pml4_bazy = cz.tablica(baza)
        except Exception as e:  # noqa: BLE001
            braki.append(f'PML4 bazy: {e}')
        if pml4_bazy is not None:
            rek(baza, baza, 4, 0, True, True, False, False, range(512))
    for k in korzenie:
        try:
            p = cz.tablica(k)
        except Exception as e:  # noqa: BLE001
            braki.append(f'PML4 korzenia {k:#x}: {e}')
            continue
        if pml4_bazy is not None:
            for i in range(256, 512):
                if p[i] != pml4_bazy[i]:
                    rozbiezne += 1
                    rozbiezne_korzenie.add(k)
                    narusz('rozbiezny-wpis-jadra', korzen=k, indeks=i)
        rek(k, k, 4, 0, True, True, False, False, range(256))
        # wpisy gornej polowy PML4 klonu: wklad do skrotu jako wpisy jego wlasnej tablicy PML4
        for i in range(256, 512):
            if p[i] & 1:
                skrot = (skrot + skrot_wpisu(k, i, p[i])) & MASKA64
    budzet()                 # kontrola koncowa po przejsciu (przed fazami proporcjonalnymi do liczby lisci)
    # ---- korzenie: kompletnosc wyliczenia (twierdzenia: CPU CR3, tablica procesow)
    znane = set(korzenie) | ({baza} if baza is not None else set())
    if wej.get('cr3_cpu') is None:
        braki.append('brak CR3 CPU (zrodlo niezalezne od rejestru VMM)')
    elif bity_ponad_maxphyaddr(wej['cr3_cpu'], maxphy):
        narusz('zle-sformatowany', zrodlo='CR3 CPU', opis=f'bity zarezerwowane powyzej MAXPHYADDR {maxphy}')
    if wej.get('cr3_cpu') is not None and (wej['cr3_cpu'] & MASKA_ADRESU) not in znane:
        narusz('korzen-niezarejestrowany', zrodlo='CR3 CPU', cr3=wej['cr3_cpu'] & MASKA_ADRESU)
    procesy = wej.get('procesy')
    if procesy is None:
        braki.append('brak listy procesow (twierdzenie)')
        procesy = []
    zywe = wej.get('stany_zywe', set())
    wlasciciel = {}
    for pid, stan, cr3 in procesy:
        if cr3:
            if cr3 not in znane:
                narusz('korzen-niezarejestrowany', zrodlo=f'proces {pid}', cr3=cr3, stan=stan)
            wlasciciel.setdefault(cr3, []).append((pid, stan))
        elif pid and stan in zywe:
            # 6-S.5a akceptacja: proces wykonywalny bez przestrzeni - jego korzenia nie da sie wyliczyc ani ocenic
            narusz('proces-zywy-bez-przestrzeni', pid=pid, stan=stan)
        if cr3 and cr3 == baza and pid and stan in zywe:
            narusz('proces-na-korzeniu-bazy', pid=pid, stan=stan)
    for cr3, w_ in wlasciciel.items():
        if len(w_) > 1:
            narusz('korzen-wielu-procesow', cr3=cr3, procesy=w_)
    for k in korzenie:
        w_ = wlasciciel.get(k, [])
        if not w_:
            narusz('przestrzen-bez-procesu', korzen=k)
        elif not any(st in zywe for _, st in w_) and not any(st == 'KONCZACY' for _, st in w_):
            narusz('przestrzen-zakonczonego-procesu', korzen=k, procesy=w_)
    # ---- klasyfikacja lisci fizycznych
    # Widocznosc logiczna gornej polowy: kazdy klon, ktorego gorne wpisy PML4 sa kopia bazy, widzi wspolne liscie.
    zgodne_klony = sum(1 for k in korzenie if k not in rozbiezne_korzenie)
    for l in liscie_fiz.values():
        if l['gorna']:
            logiczne[baza] = logiczne.get(baza, 0) + zgodne_klony
    # Tozsamosc bazy (dla autoryzacji kopii w klonach): zakresy VA == PA nadzorcy NX w dolnej polowie bazy.
    tozs_bazy = Pokrycie([(l['va'], l['va'] + l['rozmiar']) for l in liscie_fiz.values()
                          if l['korzen'] == baza and not l['gorna'] and l['va'] == l['pa'] and not l['u'] and not l['x']])
    pmm = wej.get('pmm')
    if pmm is None:
        braki.append('brak map PMM')
    klasy = {}
    przedzialy = []          # (ramka_od, ramka_do, (liczone, logiczne, exe, zap, u, s_exe)) - jeden na lisc
    shared_liscie = {}
    po_va = {}               # (korzen, va) -> lisc (indeks dla rekordow SHM)
    for (tab, i), l in liscie_fiz.items():
        va, pa, rozm = l['va'], l['pa'], l['rozmiar']
        po_va.setdefault((l['korzen'], va), l)
        seg = _okno_obrazu(segmenty, va) if not l['u'] else None
        if seg is not None:
            klasa = 'obraz'
            if pa != seg['pa_od'] + (va - seg['va_od']) or rozm != 0x1000:
                klasa = 'nieautoryzowany'
                narusz('obraz-zla-ramka', va=va, pa=pa)
            elif (l['w'] and not seg['w']) or (l['x'] and not seg['x']):
                narusz('obraz-uprawnienia', va=va, w=l['w'], x=l['x'])
        elif HHDM <= va < HHDM_KONIEC:
            ok = (not l['u'] and not l['x'] and pa == va - HHDM and l['gorna'] and l['korzen'] == baza and
                  (pmm is None or _caly_zakres_ustawiony(pmm['dostepne'], pa >> 12, (pa + rozm) >> 12, ramki)))
            klasa = 'hhdm' if ok else 'nieautoryzowany'
            if not ok:
                narusz('hhdm-nieautoryzowany', va=va, pa=pa, u=l['u'], x=l['x'])
        elif va < (1 << 32) and va == pa and not l['u']:
            ok = (not l['x'] and not l['gorna'] and
                  tozs_bazy.zawiera(va, va + rozm))   # kopia tozsamosci bazy, nie sama rownosc
            klasa = 'tozsamosc' if ok else 'nieautoryzowany'
            if not ok:
                narusz('tozsamosc-nieautoryzowana', va=va, x=l['x'])
        elif l['u']:
            klasa = 'uzytkownik'
            if l['gorna']:
                narusz('lisc-U-w-gornej-polowie', va=va)
            if l['korzen'] == baza:
                narusz('lisc-U-w-bazie', va=va, pa=pa)
            if rozm != 0x1000:
                narusz('duza-strona-poza-bezposrednim', va=va, rozmiar=rozm)
        else:
            klasa = 'jadro-dynamiczne'
            if rozm != 0x1000:
                narusz('duza-strona-poza-bezposrednim', va=va, rozmiar=rozm)
        l['klasa'] = klasa
        klasy[klasa] = klasy.get(klasa, 0) + 1
        bezposredni = klasa in ('hhdm', 'tozsamosc', 'obraz')
        widoczny = (1 + zgodne_klony) if l['gorna'] else 1 + len(l.get('widoczny_z', ()))
        blad = kontrakt_przedzialu(pa, rozm, maks_phys)
        if blad:                 # obrona w glab: geometria wpisu powinna byla to odrzucic wczesniej
            braki.append(f'kontrakt rozliczenia: lisc {tab:#x}[{i}] {blad} - pominiety w rozliczeniu ramek')
        else:
            f_od = pa >> 12
            f_do = (pa + rozm) >> 12
            przedzialy.append((f_od, f_do, (0 if bezposredni else 1, 0 if bezposredni else widoczny, int(l['x']),
                                            int(l['w']), int(l['u']), int(l['x'] and not l['u']))))
        if l['u'] and l['shared']:
            shared_liscie[(l['korzen'], va)] = l
    segmenty_r = rozlicz_przedzialy(przedzialy)
    liczone = Liczone(segmenty_r)
    # ---- naruszenia ramek (jedno naruszenie na maksymalny segment o stalym pokryciu; 'ramek' = jego dlugosc)
    for f_od, f_do, c, lw, ex, za, ua, se in segmenty_r:
        if ex and za:
            narusz('alias-zapisywalny-ramki-wykonywalnej', ramka=f_od << 12, ramek=f_do - f_od)
    for f_od, f_do, c, lw, ex, za, ua, se in segmenty_r:
        if se and ua:
            narusz('sprzeczne-uprawnienia', ramka=f_od << 12, ramek=f_do - f_od, opis='kod nadzorcy dostepny dla U')
    if pmm is not None:
        for f_od, f_do, c, lw, ex, za, ua, se in segmenty_r:
            if c and f_od < DOMENA_PMM:
                x = _wolne_dostepne(pmm, f_od, min(f_do, DOMENA_PMM), ramki)
                if x:
                    narusz('wolna-ramka-zmapowana', ramka=(f_od + (x & -x).bit_length() - 1) << 12, ramek=x.bit_count(), mapowan=c)
        for t in tabele:
            f = t >> 12
            if f < DOMENA_PMM and bit_mapy(pmm['dostepne'], f) and bit_mapy(pmm['wolne'], f):
                narusz('tablica-wolna-w-PMM', tablica=t)
    for t in tabele:
        if liczone.get(t >> 12):
            narusz('tablica-z-aliasem-niebezposrednim', tablica=t, mapowan=liczone.get(t >> 12))
    # ---- tozsamosc SHM (rekordy = twierdzenia)
    shm = wej.get('shm')
    if shm is None:
        braki.append('brak listy rekordow SHM')
        shm = []
    pokryte = set()
    for rek_shm in shm:
        # (cr3, va, pa) = strona mapowania pelnego; (cr3, va, pa, True) = strona rekordu nierozstrzygnietego wycofania
        # (6-S.5a-SHM): lisc MOZE nie istniec (usuniety w wycofaniu), a jesli istnieje - ta sama tozsamosc ramki.
        cr3, va, pa_ocz = rek_shm[:3]
        wycofywane = len(rek_shm) > 3 and rek_shm[3] is True
        l = shared_liscie.get((cr3, kanoniczny(va)))
        pokryte.add((cr3, kanoniczny(va)))
        kand = po_va.get((cr3, kanoniczny(va)))
        if l is None:
            if not wycofywane or kand:
                narusz('shm-brak-liscia' if not kand else 'shm-flagi', korzen=cr3, va=va)
        elif l['pa'] != pa_ocz:
            narusz('shm-inna-ramka', korzen=cr3, va=va, pa=l['pa'], oczekiwana=pa_ocz)
        if wycofywane and any(st in zywe for _, st in wlasciciel.get(cr3, [])):
            # fail-stop (6-S.5a akceptacja): proces z rekordem wycofania nie moze byc wykonywalny
            narusz('shm-wycofanie-procesu-zywego', korzen=cr3, va=va, procesy=wlasciciel.get(cr3))
    for (k, va) in shared_liscie:
        if (k, va) not in pokryte:
            narusz('shm-lisc-bez-rekordu', korzen=k, va=va)
    werdykt = 'NIEKOMPLETNE' if braki else ('FAIL' if rodzaje else 'PASS')
    wspolne = sum(1 for t in tabele.values() if len(t['korzenie']) > 1)
    zasoby.update(tablice=len(tabele), liscie=len(liscie_fiz), przedzialy=len(przedzialy), segmenty=len(segmenty_r))
    return {'werdykt': werdykt, 'braki': braki, 'naruszenia': naruszenia, 'rodzaje': rodzaje,
            'naruszenia_pominiete': sum(rodzaje.values()) - len(naruszenia),
            'korzenie': 1 + len(korzenie), 'tablice': len(tabele), 'tablice_gorne': sum(1 for t in tabele.values() if t['gorna']),
            'tablice_wielu_korzeni': wspolne, 'liscie_fizyczne': len(liscie_fiz),
            'liscie_logiczne': sum(logiczne.values()), 'logiczne_per_korzen': {f'{k:#x}': v for k, v in logiczne.items()},
            'klasy': klasy, 'ramki_liczone': sum(s[1] - s[0] for s in segmenty_r if s[2]),
            'wpisy_liczone': sum((s[1] - s[0]) * s[2] for s in segmenty_r),
            'wpisy_liczone_logicznie': sum((s[1] - s[0]) * s[3] for s in segmenty_r),
            'max_licznik_ramki': max((s[2] for s in segmenty_r), default=0),
            'liczone_ponizej_1g': sum(max(0, min(s[1], LIMIT_ALOKOWALNY >> 12) - s[0]) * s[2] for s in segmenty_r),
            'segmenty_rozliczenia': len(segmenty_r), 'skrot': skrot, 'rozbiezne_wpisy_jadra': rozbiezne,
            'zasoby': zasoby, '_liczone': liczone}


# ---- adaptery QEMU (odczyt pamieci goscia; maszyna zatrzymana)
def tlumacz(cz, cr3, va):
    """VA -> PA przez rzeczywiste tablice (bez zalozen o HHDM); None gdy brak mapowania."""
    tab = cr3 & MASKA_ADRESU
    for poziom in (4, 3, 2, 1):
        e = cz.tablica(tab)[(va >> (12 + 9 * (poziom - 1))) & 511]
        if not e & 1:
            return None
        if poziom == 1 or (poziom in (2, 3) and e & BIT_PS):
            rozm = 1 << (12 + 9 * (poziom - 1))
            return (e & MASKA_ADRESU & ~(rozm - 1)) | (va & (rozm - 1))
        tab = e & MASKA_ADRESU
    return None


def czytaj_bajty_qmp(qmp, pa, n, plik):
    """pmemsave do pliku hosta (zakres fizyczny ciagly) i odczyt."""
    odp = qmp.polecenie('pmemsave', val=pa, size=n, filename=str(plik))
    if 'error' in odp:
        raise BrakDanych(f'pmemsave {pa:#x}: {odp["error"]}')
    import pathlib
    d = pathlib.Path(plik).read_bytes()
    if len(d) != n:
        raise BrakDanych(f'pmemsave {pa:#x}: {len(d)} z {n} B')
    return d


def czytaj_zmienna(qmp, cz, baza_cr3, va, n, plik):
    """Odczyt zmiennej jadra spod VA (symbol ELF) - przez tlumaczenie tablicami bazy, strona po stronie."""
    wynik = b''
    while n:
        pa = tlumacz(cz, baza_cr3, va)
        if pa is None:
            raise BrakDanych(f'VA {va:#x} niezmapowane')
        k = min(n, 0x1000 - (va & 0xFFF))
        wynik += czytaj_bajty_qmp(qmp, pa, k, plik)
        va, n = va + k, n - k
    return wynik


def rejestr_z_pamieci(qmp, cz, baza_cr3, va_rejestru, n_wpisow, plik):
    """VmmSynchronizacja::Rejestr<N>: uint64_t* wpisy[N]; size_t liczba. Wpisy = VA tablic PML4 -> PA przez tablice."""
    d = czytaj_zmienna(qmp, cz, baza_cr3, va_rejestru, 8 * n_wpisow + 8, plik)
    wpisy = struct.unpack(f'<{n_wpisow}Q', d[:8 * n_wpisow])
    liczba = struct.unpack('<Q', d[8 * n_wpisow:])[0]
    korzenie = []
    for v in wpisy:
        if v:
            pa = tlumacz(cz, baza_cr3, v)
            if pa is None:
                raise BrakDanych(f'wpis rejestru {v:#x} nietlumaczalny')
            korzenie.append(pa)
    return korzenie, liczba
