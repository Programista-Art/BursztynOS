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
  - 6-S.5a-AUD: ten sam fizyczny lisc osiagniety innym KONTEKSTEM przejscia (inny korzen, inne VA albo inne uprawnienia
    efektywne sciezki) jest oceniany osobno w kazdym kontekscie (klasa, uprawnienia, aliasy), a liczony raz.
  - Uprawnienia efektywne: iloczyn W i U oraz suma NX po wszystkich poziomach (NX tylko przy EFER.NXE), G z liscia.
  - Autoryzowane mapowania bezposrednie (nieliczone): HHDM (nadzorca, NX, VA = HHDM + PA, poddrzewo bazy gornej
    polowy, CALY przedzial liscia w POKRYCIU HHDM wyznaczonym NIEZALEZNIE - 6-S.5a-AUD, patrz model_hhdm) i tozsamosc
    (nadzorca, NX, VA == PA < 4 GiB, poza oknem obrazu, kopia tozsamosci bazy).
    Okno obrazu: PA musi wynikac z ukladu segmentow, uprawnienia z flag segmentu. Rownosc liczbowa VA/PA SAMA nie
    autoryzuje: lisc U, wykonywalny, poza oknem albo w niewlasciwym poddrzewie jest liczony i oceniany.
  - Brak danych (nieczytelna tablica, brak PMM, brak listy SHM, brak wyliczenia korzeni, brak niezaleznego kontraktu
    HHDM albo twierdzen jadra o HHDM) => NIEKOMPLETNE, nigdy PASS.

6-S.5a-AUD (korekta): mapa dostepnosci PMM NIE jest autorytetem HHDM. Jadro (pmm.cpp CzyZakresWMapowaniuFizycznym,
vmm.cpp budowa HHDM) mapuje w HHDM zakresy_hhdm (RAM AVAILABLE z mapy MB2 + podklad obrazu) minus wylaczenia_hhdm
(framebuffer / zakresy BEZ_DIRECT_MAP, LAPIC, IOAPIC). Stale rezerwacje (niski 1 MiB, obraz, MBI, struktury BRB) zeruja
bit dostepnosci, ale POZOSTAJA w HHDM. Audytor wyznacza pokrycie z niezaleznych zrodel (mapa pamieci programu
rozruchowego, kontrakt rozruchu, stale architektoniczne MMIO), porownuje je z twierdzeniem jadra i autoryzuje wylacznie
przeciecie pokryc minus suma wylaczen.

Pamiec (6-S.5a-AUD): liscie w kolumnach array (bez slownika na lisc), identyfikacja liscia przez (id tablicy, indeks) w
tablicy indeksow per tablica-lisci, zdarzenia zamiatania jako liczby calkowite, segmenty w kolumnach array.
"""
import array
import bisect
import struct

HHDM_KONIEC = HHDM + (1 << 32)
BIT_A, BIT_D, BIT_PS, BIT_G, BIT_SHARED = 1 << 5, 1 << 6, 1 << 7, 1 << 8, 1 << 9
MAKS_PHYS = 1 << 52
LIMIT_ALOKOWALNY = 1 << 30
MASKA64 = (1 << 64) - 1
GRANICA_4G = 1 << 32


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
#   - tablice: obserwowane 433-443 tablice w dzialajacym systemie (Faza 6-R, KVM-2); limit 4096;
#   - odwiedziny wpisow: legalnie <= 512 * liczba tablic; limit 512 * MAKS_TABLIC;
#   - liscie fizyczne: limit 2^19 (KVM-2 K0: 188 785);
#   - konteksty dodatkowe (ten sam lisc z innego kontekstu przejscia): legalnie 0; limit 2^19 (6-S.5a-AUD);
#   - operacje na mapach PMM: domena PMM = 2^20 ramek (4 GiB); limit 2^24;
#   - zapis diagnostyczny: <= 4096 naruszen ze szczegolami; liczniki 'rodzaje' zawsze pelne, nadwyzka liczona.
MAKS_KORZENI = 256
MAKS_TABLIC = 4096
MAKS_ODWIEDZIN_WPISOW = 512 * MAKS_TABLIC
MAKS_LISCI = 1 << 19
MAKS_KONTEKSTOW = 1 << 19
MAKS_SEGMENTOW_OBRAZU = 64
MAKS_OPERACJI_RAMEK = 1 << 24
MAKS_NARUSZEN_ZAPISANYCH = 4096
DOMENA_PMM = 1 << 20
ROZMIARY_LISCI = (1 << 12, 1 << 21, 1 << 30)   # PT 4 KiB, PD 2 MiB, PDPT 1 GiB; PML4 nie ma lisci (4 poziomy, bez LA57)
# ---- budzet PAMIECI. 6-S.5a-AUD: reprezentacja kolumnowa; wspolczynniki z pomiaru
# (narzedzia/brb/pomiar_audytora_aud_6s5a.py, tracemalloc, fikstury 2/3/4 korzeni; .brb-build/6s5a-aud/pomiar/):
# szczyt sterty na fizyczny lisc (lacznie z kontekstami, zdarzeniami sortowania, segmentami, indeksami) i na tablice
# (wejscie czytnika = lista 512 int + indeks lisci) z zapasem 1,25. Przekroczenie = LimitZasobow (NIEKOMPLETNE) ZANIM
# pamiec zostanie zuzyta; MemoryError = takze NIEKOMPLETNE. Mapowania nie sa pomijane.
BUDZET_PAMIECI_MIB = 640           # ponizej MemoryHigh 768 MiB scope obciazenia (zapas 128 MiB)
B_LISC = 210                       # pomiar 6-S.5a-AUD: szczyt <= 160,8 B/lisc (2/3/4 korzenie), 153,4 B (konteksty); x1,25
B_TABLICA = 26000                  # wejscie czytnika QMP (lista 512 int, ~20,6 KB) + indeks lisci 2 KB; x1,25
B_STALY = 64 << 20


def szacunek_pamieci(lisci, tablic):
    return lisci * B_LISC + tablic * B_TABLICA + B_STALY


class LimitZasobow(Exception):
    """Analiza przekroczylaby kontrakt zasobowy audytora - wynik NIEKOMPLETNE, nie dowod bezpieczenstwa."""


# ---- Faza 6-S.5a akceptacja: metadane CPU goscia (stronicowanie IA-32e, 4 poziomy, bez LA57)
# (Intel SDM t. 3A rozdz. 4.5, AMD APM t. 2 rozdz. 5.3): bity [51:MAXPHYADDR] zarezerwowane; bit 63 zarezerwowany przy
# EFER.NXE = 0; PS w PML4E zarezerwowany; PS w PDPTE tylko przy Page1GB; PS w PDE zawsze dozwolony w IA-32e; duzy lisc:
# bit 12 = PAT, bity 20:13 / 29:13 zarezerwowane; lisc 4 KiB: bit 7 = PAT. Metadane musza byc ZWERYFIKOWANE.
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


# ---- 6-S.5a-AUD: zbiory przedzialow (polotwarte [od, do), znormalizowane: posortowane, rozlaczne, nieprzylegle)
class Przedzialy:
    __slots__ = ('od', 'do')

    def __init__(self, pary=()):
        p = sorted((a, b) for a, b in pary if b > a)
        od, do = [], []
        for a, b in p:
            if do and a <= do[-1]:
                if b > do[-1]:
                    do[-1] = b
            else:
                od.append(a)
                do.append(b)
        self.od, self.do = od, do

    def pary(self):
        return list(zip(self.od, self.do))

    def zawiera(self, a, b):
        """Czy CALY [a, b) lezy w zbiorze (zbior znormalizowany: wystarczy jeden przedzial)."""
        i = bisect.bisect_right(self.od, a) - 1
        return i >= 0 and b <= self.do[i]

    def przecina(self, a, b):
        i = bisect.bisect_right(self.od, a) - 1
        if i >= 0 and self.do[i] > a:
            return True
        return i + 1 < len(self.od) and self.od[i + 1] < b

    def suma(self, inny):
        return Przedzialy(self.pary() + inny.pary())

    def przeciecie(self, inny):
        w, i, j = [], 0, 0
        while i < len(self.od) and j < len(inny.od):
            a, b = max(self.od[i], inny.od[j]), min(self.do[i], inny.do[j])
            if a < b:
                w.append((a, b))
            if self.do[i] < inny.do[j]:
                i += 1
            else:
                j += 1
        return Przedzialy(w)

    def roznica(self, inny):
        w = []
        for a, b in self.pary():
            for c, d in inny.pary():
                if d <= a or c >= b:
                    continue
                if c > a:
                    w.append((a, c))
                a = max(a, d)
                if a >= b:
                    break
            if a < b:
                w.append((a, b))
        return Przedzialy(w)

    def bajty(self):
        return sum(b - a for a, b in self.pary())

    def __eq__(self, inny):
        return isinstance(inny, Przedzialy) and self.od == inny.od and self.do == inny.do

    def __bool__(self):
        return bool(self.od)

    def hex(self, n=16):
        return [[hex(a), hex(b)] for a, b in self.pary()[:n]]


STRONA = 0x1000
LAPIC_MMIO_ARCH = 0xFEE00000      # IA32_APIC_BASE po resecie (Intel SDM t. 3A 11.4.4)
IOAPIC_MMIO_ARCH = 0xFEC00000     # domyslny adres IOAPIC (specyfikacja MP / ACPI MADT na platformie QEMU)
TYP_MB2_DOSTEPNY = 1
RODZAJ_OBRAZ, RODZAJ_FRAMEBUFFER = 1, 5
FLAGA_BEZ_DIRECT_MAP = 1
MAKS_WPISOW_MAPY = 512
MAKS_ZAKRESOW_KONTRAKTU = 64
MAKS_ZAKRESOW_HHDM_JADRA = 128     # pmm.cpp MAKS_ZAKRESOW_HHDM
MAKS_WYLACZEN_HHDM_JADRA = 16      # pmm.cpp MAKS_WYLACZEN_HHDM


def _do_wewnatrz(a, b):
    return (a + STRONA - 1) & ~(STRONA - 1), b & ~(STRONA - 1)


def _do_zewnatrz(a, b):
    return a & ~(STRONA - 1), (b + STRONA - 1) & ~(STRONA - 1)


def _liczba(x):
    return isinstance(x, int) and not isinstance(x, bool) and 0 <= x <= MASKA64


def model_hhdm(rozruch, hhdm_jadra):
    """Niezalezny model pokrycia HHDM. rozruch = {'mapa_pamieci': [(poczatek, dlugosc, typ)] (mapa programu
    rozruchowego / firmware), 'kontrakt': [{'poczatek','dlugosc','rodzaj','flagi'}] (kontrakt BRB), 'mmio': [(od, do)]
    (MMIO z niezaleznego zrodla, np. IA32_APIC_BASE / MADT albo stale architektoniczne - zrodlo opisane),
    'zrodla': {nazwa: opis}}. hhdm_jadra = {'zakresy': [(od, do)], 'wylaczenia': [(od, do)], 'przepelnione': bool}
    (TWIERDZENIE jadra odczytane z pmm.cpp). Zwraca (autoryzowane | None, wylaczenia | None, info, braki, naruszenia[(rodzaj, kw)])."""
    braki, nar, info = [], [], {}
    if not isinstance(rozruch, dict) or not isinstance(rozruch.get('mapa_pamieci'), list) or \
            not isinstance(rozruch.get('kontrakt'), list) or not isinstance(rozruch.get('mmio'), list):
        return None, None, info, ['brak niezaleznego kontraktu HHDM (mapa pamieci, kontrakt rozruchu, MMIO)'], nar
    if not isinstance(hhdm_jadra, dict) or not isinstance(hhdm_jadra.get('zakresy'), list) or \
            not isinstance(hhdm_jadra.get('wylaczenia'), list) or not isinstance(hhdm_jadra.get('przepelnione'), bool):
        return None, None, info, ['brak twierdzenia jadra o HHDM (zakresy_hhdm, wylaczenia_hhdm, przepelnienie)'], nar
    mapa, kontrakt, mmio = rozruch['mapa_pamieci'], rozruch['kontrakt'], rozruch['mmio']
    if len(mapa) > MAKS_WPISOW_MAPY or len(kontrakt) > MAKS_ZAKRESOW_KONTRAKTU or len(mmio) > MAKS_WPISOW_MAPY or \
            len(hhdm_jadra['zakresy']) > MAKS_ZAKRESOW_HHDM_JADRA or len(hhdm_jadra['wylaczenia']) > MAKS_WYLACZEN_HHDM_JADRA:
        return None, None, info, ['kontrakt HHDM: liczba wpisow ponad limit formatu'], nar
    if hhdm_jadra['przepelnione']:
        braki.append('jadro zglasza przepelnienie zakresow HHDM (zakresy_hhdm_przepelnione) - pokrycie nieznane')
    ram, obraz, wyl = [], [], []
    for w in mapa:
        if not (isinstance(w, (list, tuple)) and len(w) == 3 and all(_liczba(x) for x in w)):
            return None, None, info, [f'mapa pamieci: znieksztalcony wpis {w!r}'], nar
        p, d, typ = w
        if typ == TYP_MB2_DOSTEPNY and d:
            a, b = _do_wewnatrz(p, min(p + d, GRANICA_4G))      # pmm.cpp dodaj_dostepny_zakres: pelne strony, < 4 GiB
            if b > a:
                ram.append((a, b))
    for z in kontrakt:
        if not isinstance(z, dict) or not all(_liczba(z.get(k)) for k in ('poczatek', 'dlugosc', 'rodzaj', 'flagi')):
            return None, None, info, [f'kontrakt rozruchu: znieksztalcony zakres {z!r}'], nar
        a, b = _do_zewnatrz(z['poczatek'], z['poczatek'] + z['dlugosc'])
        if z['rodzaj'] == RODZAJ_OBRAZ:
            obraz.append((a, b))
        if z['rodzaj'] == RODZAJ_FRAMEBUFFER or z['flagi'] & FLAGA_BEZ_DIRECT_MAP:
            wyl.append((a, b))
    for w in mmio:
        if not (isinstance(w, (list, tuple)) and len(w) == 2 and all(_liczba(x) for x in w)):
            return None, None, info, [f'MMIO: znieksztalcony wpis {w!r}'], nar
        wyl.append(_do_zewnatrz(*w))
    if len(obraz) != 1:
        braki.append(f'kontrakt rozruchu: {len(obraz)} zakresow podkladu obrazu (oczekiwany dokladnie 1)')
    pokrycie_n = Przedzialy(ram).suma(Przedzialy(obraz))
    wyl_n = Przedzialy(wyl)
    zj, wj = [], []
    for nazwa, zrodlo, cel in (('zakresy', hhdm_jadra['zakresy'], zj), ('wylaczenia', hhdm_jadra['wylaczenia'], wj)):
        for w in zrodlo:
            if not (isinstance(w, (list, tuple)) and len(w) == 2 and all(_liczba(x) for x in w)):
                return None, None, info, [f'HHDM jadra ({nazwa}): znieksztalcony wpis {w!r}'], nar
            a, b = w
            if a >= b or a & (STRONA - 1) or b & (STRONA - 1):
                nar.append(('hhdm-zakres-znieksztalcony', dict(lista=nazwa, od=a, do=b)))
                a, b = _do_wewnatrz(a, b) if nazwa == 'zakresy' else _do_zewnatrz(a, b)
            cel.append((a, b))
    pokrycie_j, wyl_j = Przedzialy(zj), Przedzialy(wj)
    nadmiar = pokrycie_j.roznica(pokrycie_n)
    niedobor = pokrycie_n.roznica(pokrycie_j)
    if nadmiar:
        nar.append(('hhdm-pokrycie-bez-podstawy', dict(zakresy=nadmiar.hex(), bajty=nadmiar.bajty())))
    brak_wyl = wyl_n.przeciecie(pokrycie_j).roznica(wyl_j)
    if brak_wyl:
        nar.append(('hhdm-brak-wylaczenia', dict(zakresy=brak_wyl.hex(), bajty=brak_wyl.bajty())))
    autoryzowane = pokrycie_n.przeciecie(pokrycie_j).roznica(wyl_n.suma(wyl_j))
    info.update(pokrycie_niezalezne=pokrycie_n.hex(64), pokrycie_jadra=pokrycie_j.hex(64), wylaczenia_niezalezne=wyl_n.hex(),
                wylaczenia_jadra=wyl_j.hex(), niedobor_jadra=niedobor.hex(), autoryzowane_bajty=autoryzowane.bajty(),
                zrodla=dict(rozruch.get('zrodla') or {}))
    return autoryzowane, wyl_n.suma(wyl_j), info, braki, nar


def _popcount(mapa, od, do):
    """Liczba ustawionych bitow ramek [od, do) mapy (poza dlugoscia mapy = 0)."""
    do = min(do, len(mapa) * 8)
    if do <= od:
        return 0
    return ((int.from_bytes(mapa[od >> 3:(do + 7) >> 3], 'little') >> (od & 7)) & ((1 << (do - od)) - 1)).bit_count()


def kategorie_pamieci(rozruch, pmm, autoryzowane):
    """Kategorie pamieci w ramkach 4 KiB (6-S.5a-AUD, rozroznienie wymagane przez dyrektywe). Zrodla: mapa programu
    rozruchowego (RAM, firmware), kontrakt (obraz, struktury BRB, moduly, framebuffer), mapy PMM (twierdzenie jadra:
    dostepne = pod alokatorem, wolne). Tylko statystyka - werdykt wynika z naruszen."""
    k = {}
    if not isinstance(rozruch, dict) or not isinstance(rozruch.get('mapa_pamieci'), list):
        return k
    ram = Przedzialy([_do_wewnatrz(p, min(p + d, GRANICA_4G)) for p, d, t in rozruch['mapa_pamieci'] if t == 1])
    inne = Przedzialy([_do_zewnatrz(p, p + d) for p, d, t in rozruch['mapa_pamieci'] if t != 1]).roznica(ram)
    k['ram'] = ram.bajty() >> 12
    k['firmware_i_zarezerwowane_mapy'] = inne.bajty() >> 12
    k['niska_pamiec_ram'] = ram.przeciecie(Przedzialy([(0, 0x100000)])).bajty() >> 12
    nazwy = {1: 'obraz_podklad', 2: 'tablice_rozruchu', 3: 'informacje_rozruchu', 4: 'moduly', 5: 'framebuffer',
             6: 'struktury_brb_odzyskiwalne'}
    for r, n in nazwy.items():
        k[n] = Przedzialy([_do_zewnatrz(z['poczatek'], z['poczatek'] + z['dlugosc']) for z in rozruch.get('kontrakt', [])
                           if z.get('rodzaj') == r]).bajty() >> 12
    k['mmio'] = Przedzialy([_do_zewnatrz(*w) for w in rozruch.get('mmio', [])]).bajty() >> 12
    if pmm is not None:
        dost = sum(_popcount(pmm['dostepne'], a >> 12, b >> 12) for a, b in [(0, GRANICA_4G)])
        wolne = 0
        for i in range(0, min(len(pmm['dostepne']), len(pmm['wolne'])), 4096):
            a = int.from_bytes(pmm['dostepne'][i:i + 4096], 'little')
            b = int.from_bytes(pmm['wolne'][i:i + 4096], 'little')
            wolne += (a & b).bit_count()
        k['pod_alokatorem'] = dost
        k['wolne'] = wolne
        k['przydzielone'] = dost - wolne
        k['ram_stale_zarezerwowany'] = k['ram'] - sum(_popcount(pmm['dostepne'], a >> 12, b >> 12) for a, b in ram.pary())
        k['dostepne_poza_ram_mapy'] = dost - (k['ram'] - k['ram_stale_zarezerwowany'])
    if autoryzowane is not None:
        k['hhdm_autoryzowane'] = autoryzowane.bajty() >> 12
    return k


# ---- 6-S.5a-AUD: kolumnowa reprezentacja lisci, kontekstow i przedzialow
F_W, F_X, F_U, F_G, F_SH, F_GORNA = 1, 2, 4, 8, 16, 32
K_EX, K_ZA, K_UA, K_SE = 1, 2, 4, 8                 # bity flag przedzialu/segmentu


class Przedzialy_Rozliczenia:
    """Przedzialy ramek (jeden na kontekst liscia): od, do (ramki), liczone (0/1), logiczne, flagi K_*."""
    def __init__(self):
        self.od, self.do = array.array('Q'), array.array('Q')
        self.c, self.lw, self.fl = array.array('B'), array.array('I'), array.array('B')

    def dodaj(self, od, do, c, lw, fl):
        self.od.append(od)
        self.do.append(do)
        self.c.append(c)
        self.lw.append(lw)
        self.fl.append(fl)

    def __len__(self):
        return len(self.od)


class Segmenty:
    """Rozlaczne segmenty o stalym pokryciu (kolumny): od, do, c (liczone), lw (logiczne), fl (K_* gdy licznik > 0)."""
    def __init__(self):
        self.od, self.do = array.array('Q'), array.array('Q')
        self.c, self.lw, self.fl = array.array('I'), array.array('I'), array.array('B')

    def __len__(self):
        return len(self.od)

    def __iter__(self):
        return zip(self.od, self.do, self.c, self.lw, self.fl)


def rozlicz_przedzialy(P):
    """Zamiatanie granic: rozlaczne segmenty o niezerowym pokryciu. Zdarzenie = liczba calkowita
    ramka << 22 | koniec << 21 | indeks przedzialu (indeks < 2^21). Pamiec O(n), czas O(n log n) - niezaleznie od
    liczby ramek w przedziale."""
    n = len(P)
    if n >= 1 << 21:
        raise LimitZasobow(f'przedzialy rozliczenia {n} >= 2^21')
    zd = sorted([(P.od[i] << 22) | i for i in range(n)] + [(P.do[i] << 22) | (1 << 21) | i for i in range(n)])
    S = Segmenty()
    c = lw = ex = za = ua = se = 0
    poprzednia, j, m = None, 0, len(zd)
    while j < m:
        f = zd[j] >> 22
        if poprzednia is not None and f > poprzednia and (c or lw or ex or za or ua or se):
            S.od.append(poprzednia)
            S.do.append(f)
            S.c.append(c)
            S.lw.append(lw)
            S.fl.append((K_EX if ex else 0) | (K_ZA if za else 0) | (K_UA if ua else 0) | (K_SE if se else 0))
        while j < m and zd[j] >> 22 == f:
            z = zd[j]
            i = z & ((1 << 21) - 1)
            s = -1 if z >> 21 & 1 else 1
            fl = P.fl[i]
            c += s * P.c[i]
            lw += s * P.lw[i]
            ex += s * bool(fl & K_EX)
            za += s * bool(fl & K_ZA)
            ua += s * bool(fl & K_UA)
            se += s * bool(fl & K_SE)
            j += 1
        poprzednia = f
    return S


class Liczone:
    """Liczba fizycznych wpisow niebezposrednich per ramka 4 KiB - zapytanie po segmentach (bisect), bez rozwijania."""
    def __init__(self, S=None):
        self.od, self.do, self.c = array.array('Q'), array.array('Q'), array.array('I')
        for od, do, c, _, _ in (S or ()):
            if c:
                self.od.append(od)
                self.do.append(do)
                self.c.append(c)

    def get(self, ramka, domyslna=None):
        i = bisect.bisect_right(self.od, ramka) - 1
        if i >= 0 and ramka < self.do[i]:
            return self.c[i]
        return domyslna


def _okno_bitow(mapa, od, do):
    """Bity mapy dla ramek [od, do) jako liczba (bit 0 = ramka od); poza dlugoscia mapy = 0. Koszt O((do-od)/8)."""
    if do <= od:
        return 0
    return (int.from_bytes(mapa[od >> 3:(do + 7) >> 3], 'little') >> (od & 7)) & ((1 << (do - od)) - 1)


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
    shm (lista (cr3_pa, va, pa_oczekiwana[, True]) albo None), stany_zywe (zbior stanow procesu uznanych za zywe),
    rozruch / hhdm (6-S.5a-AUD: niezalezny kontrakt HHDM i twierdzenie jadra - patrz model_hhdm).
    Zwraca slownik wynikow (werdykt PASS / FAIL / NIEKOMPLETNE). Przekroczenie kontraktu zasobowego = NIEKOMPLETNE."""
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
            'konteksty_dodatkowe': 0, 'klasy': {}, 'ramki_liczone': 0, 'wpisy_liczone': 0, 'wpisy_liczone_logicznie': 0,
            'max_licznik_ramki': 0, 'liczone_ponizej_1g': 0, 'segmenty_rozliczenia': 0, 'skrot': 0,
            'rozbiezne_wpisy_jadra': 0, 'zasoby': {}, 'model_hhdm': {}, 'kategorie_pamieci': {}, '_liczone': Liczone()}


def przejdz_lisc(cz, korzen, va):
    """Tlumaczenie VA w przestrzeni korzenia (tylko obecnosc i adres): (tablica_pa, indeks, wpis, rozmiar) albo None."""
    tab = korzen
    for poziom in (4, 3, 2, 1):
        i = (va >> (12 + 9 * (poziom - 1))) & 511
        e = cz.tablica(tab)[i]
        if not e & 1:
            return None
        if poziom == 1 or (poziom < 4 and e & BIT_PS):
            return tab, i, e, 1 << (12 + 9 * (poziom - 1))
        tab = e & MASKA_ADRESU
    return None


def _audytuj_ramki(cz, wej):
    faza = wej.get('_pomiar') or (lambda nazwa: None)   # pomiar faz (narzedzie pomiarowe; bez wplywu na wynik)
    faza('start')
    braki, naruszenia = [], []
    nxe = wej.get('nxe')
    if not isinstance(nxe, bool):
        braki.append('brak EFER.NXE (rejestr goscia) - geometria niepelna')
        nxe = True
    maxphy, page1gb, braki_cpu = metadane_cpu(wej.get('cpu'))
    braki.extend(braki_cpu)
    maks_phys = 1 << maxphy
    rodzaje = {}
    zasoby = {'odwiedziny_wpisow': 0, 'operacje_ramek': 0}
    budzet_b = int(wej.get('budzet_pamieci_mib', BUDZET_PAMIECI_MIB) * (1 << 20))
    # tablice: id -> kolumny; indeks lisci per tablica (array 512 x int32, tylko dla tablic z liscmi)
    tab_id = {}
    T_pa, T_poziom, T_gorna = array.array('Q'), array.array('B'), array.array('B')
    T_korzen, T_wielu = array.array('i'), array.array('B')
    T_lisci = []
    # liscie fizyczne (kontekst pierwszy) - kolumny
    L_tid, L_idx = array.array('I'), array.array('H')
    L_va, L_pa = array.array('Q'), array.array('Q')
    L_rz, L_fl, L_k = array.array('B'), array.array('B'), array.array('H')
    # konteksty dodatkowe: ten sam lisc, inny (korzen, VA, uprawnienia)
    C_lisc, C_va, C_fl, C_k = array.array('I'), array.array('Q'), array.array('B'), array.array('H')
    korzen_pa = []           # id korzenia -> PA
    korzen_id = {}
    logiczne = array.array('Q')
    rozbiezne_korzenie = set()
    skrot = 0
    rozbiezne = 0

    def kid(pa):
        i = korzen_id.get(pa)
        if i is None:
            i = korzen_id[pa] = len(korzen_pa)
            korzen_pa.append(pa)
            logiczne.append(0)
        return i

    def budzet():
        s = szacunek_pamieci(len(L_va) + len(C_va), len(T_pa))
        if s > budzet_b:
            raise LimitZasobow(f'budzet pamieci audytora {budzet_b >> 20} MiB: szacunek {s >> 20} MiB dla '
                               f'{len(L_va) + len(C_va)} lisci/kontekstow i {len(T_pa)} tablic')

    def narusz(rodzaj, **kw):
        rodzaje[rodzaj] = rodzaje.get(rodzaj, 0) + 1
        if len(naruszenia) < MAKS_NARUSZEN_ZAPISANYCH:
            naruszenia.append(dict(rodzaj=rodzaj, **kw))

    def ramki(n):
        zasoby['operacje_ramek'] += n
        if zasoby['operacje_ramek'] > MAKS_OPERACJI_RAMEK:
            raise LimitZasobow(f'operacje na mapach PMM > {MAKS_OPERACJI_RAMEK} ramek')

    def rek(k, pa_tab, poziom, baza_va, w, u, nx, gorna, zakres):
        nonlocal skrot
        korzen = korzen_pa[k]
        if pa_tab >= maks_phys or pa_tab & 0xFFF:
            narusz('zle-sformatowany', korzen=korzen, tablica=pa_tab, opis=f'adres tablicy (MAXPHYADDR {maxphy})')
            return
        t = tab_id.get(pa_tab)
        if t is not None and T_poziom[t] != poziom:
            narusz('zle-sformatowany', korzen=korzen, tablica=pa_tab, opis='tablica na dwoch poziomach')
            return
        pierwszy = t is None
        if pierwszy:
            if len(T_pa) >= MAKS_TABLIC:
                raise LimitZasobow(f'unikalne tablice stron > {MAKS_TABLIC}')
            t = tab_id[pa_tab] = len(T_pa)
            T_pa.append(pa_tab)
            T_poziom.append(poziom)
            T_gorna.append(gorna)
            T_korzen.append(k)
            T_wielu.append(0)
            T_lisci.append(None)
            budzet()
        elif T_korzen[t] != k:
            T_wielu[t] = 1
            if not gorna:
                narusz('wspoldzielona-struktura-prywatna', korzen=korzen, tablica=pa_tab)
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
                fl = ((F_W if w2 else 0) | (F_X if not nx2 else 0) | (F_U if u2 else 0) | (F_G if e & BIT_G else 0) |
                      (F_SH if e & BIT_SHARED else 0) | (F_GORNA if gorna else 0))
                logiczne[k] += 1
                ind = T_lisci[t]
                if ind is None:
                    ind = T_lisci[t] = array.array('i', [-1]) * 512
                n = ind[i]
                if n < 0:
                    if len(L_va) >= MAKS_LISCI:
                        raise LimitZasobow(f'fizyczne wpisy-liscie > {MAKS_LISCI}')
                    ind[i] = len(L_va)
                    L_tid.append(t)
                    L_idx.append(i)
                    L_va.append(va)
                    L_pa.append(pa)
                    L_rz.append(poziom)
                    L_fl.append(fl)
                    L_k.append(k)
                    if not len(L_va) & 1023:
                        budzet()
                else:
                    # ponowna wizyta = inny kontekst (para (korzen, VA) wyznacza sciezke jednoznacznie)
                    if len(C_va) >= MAKS_KONTEKSTOW:
                        raise LimitZasobow(f'konteksty dodatkowe lisci > {MAKS_KONTEKSTOW}')
                    C_lisc.append(n)
                    C_va.append(va)
                    C_fl.append(fl)
                    C_k.append(k)
                    if not len(C_va) & 1023:
                        budzet()
            else:
                rek(k, e & MASKA_ADRESU, poziom - 1, baza_va + i * rozmiar, w2, u2, nx2,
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
    kb = kid(baza) if baza is not None else None
    if baza is not None:
        try:
            pml4_bazy = cz.tablica(baza)
        except Exception as e:  # noqa: BLE001
            braki.append(f'PML4 bazy: {e}')
        if pml4_bazy is not None:
            rek(kb, baza, 4, 0, True, True, False, False, range(512))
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
        rek(kid(k), k, 4, 0, True, True, False, False, range(256))
        for i in range(256, 512):
            if p[i] & 1:
                skrot = (skrot + skrot_wpisu(k, i, p[i])) & MASKA64
    budzet()                 # kontrola koncowa po przejsciu (przed fazami proporcjonalnymi do liczby lisci)
    faza('przejscie')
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
    # ---- 6-S.5a-AUD: model HHDM z niezaleznych zrodel (nie z mapy dostepnosci PMM)
    autoryzowane_hhdm, wyl_hhdm, info_hhdm, braki_hhdm, nar_hhdm = model_hhdm(wej.get('rozruch'), wej.get('hhdm'))
    braki.extend(braki_hhdm)
    for rodzaj, kw in nar_hhdm:
        narusz(rodzaj, **kw)
    # obraz: segmenty musza lezec w podkladzie obrazu z kontraktu (kontrola krzyzowa ELF / kontrakt)
    roz = wej.get('rozruch')
    if isinstance(roz, dict) and isinstance(roz.get('kontrakt'), list):
        podklad = Przedzialy([_do_zewnatrz(z['poczatek'], z['poczatek'] + z['dlugosc']) for z in roz['kontrakt']
                              if isinstance(z, dict) and z.get('rodzaj') == RODZAJ_OBRAZ and _liczba(z.get('poczatek'))
                              and _liczba(z.get('dlugosc'))])
        for s in segmenty:
            if podklad and not podklad.zawiera(s['pa_od'], s['pa_od'] + (s['va_do'] - s['va_od'])):
                narusz('obraz-poza-podkladem', va=s['va_od'], pa=s['pa_od'])
    # ---- klasyfikacja kontekstow lisci
    zgodne_klony = sum(1 for k in korzenie if k not in rozbiezne_korzenie)
    n_lisci = len(L_va)
    for n in range(n_lisci):
        if L_fl[n] & F_GORNA:
            logiczne[kb] += zgodne_klony
    # tozsamosc bazy: zakresy VA == PA nadzorcy NX w dolnej polowie bazy
    tozs_bazy = Przedzialy([(L_va[n], L_va[n] + (1 << (12 + 9 * (L_rz[n] - 1)))) for n in range(n_lisci)
                            if L_k[n] == kb and not L_fl[n] & (F_GORNA | F_U | F_X) and L_va[n] == L_pa[n]])
    pmm = wej.get('pmm')
    if pmm is None:
        braki.append('brak map PMM')
    klasy = {}
    P = Przedzialy_Rozliczenia()
    shared_liscie = {}
    policzony = array.array('B', bytes(n_lisci))     # czy fizyczny lisc wniosl juz 'liczone' (raz na identycznosc)

    def ocen(n, va, fl, k, dodatkowy):
        pa, rozm = L_pa[n], 1 << (12 + 9 * (L_rz[n] - 1))
        u, x, wr, gorna = bool(fl & F_U), bool(fl & F_X), bool(fl & F_W), bool(fl & F_GORNA)
        korzen = korzen_pa[k]
        seg = _okno_obrazu(segmenty, va) if not u else None
        if seg is not None:
            klasa = 'obraz'
            if pa != seg['pa_od'] + (va - seg['va_od']) or rozm != 0x1000:
                klasa = 'nieautoryzowany'
                narusz('obraz-zla-ramka', va=va, pa=pa)
            elif (wr and not seg['w']) or (x and not seg['x']):
                narusz('obraz-uprawnienia', va=va, w=wr, x=x)
        elif HHDM <= va < HHDM_KONIEC:
            forma = not u and not x and pa == va - HHDM and gorna and korzen == baza
            if autoryzowane_hhdm is None:
                pokryty = True        # brak modelu => werdykt NIEKOMPLETNE (braki); klasyfikacja tylko z formy
            else:
                pokryty = autoryzowane_hhdm.zawiera(pa, pa + rozm)
            ok = forma and pokryty
            klasa = 'hhdm' if ok else 'nieautoryzowany'
            if not ok:
                powod = 'forma' if not forma else ('wylaczenie' if wyl_hhdm is not None and wyl_hhdm.przecina(pa, pa + rozm)
                                                   else 'poza-pokryciem')
                narusz('hhdm-nieautoryzowany', va=va, pa=pa, rozmiar=rozm, u=u, x=x, powod=powod)
        elif va < (1 << 32) and va == pa and not u:
            ok = (not x and not gorna and
                  tozs_bazy.zawiera(va, va + rozm))   # kopia tozsamosci bazy, nie sama rownosc
            klasa = 'tozsamosc' if ok else 'nieautoryzowany'
            if not ok:
                narusz('tozsamosc-nieautoryzowana', va=va, x=x)
        elif u:
            klasa = 'uzytkownik'
            if gorna:
                narusz('lisc-U-w-gornej-polowie', va=va)
            if korzen == baza:
                narusz('lisc-U-w-bazie', va=va, pa=pa)
            if rozm != 0x1000:
                narusz('duza-strona-poza-bezposrednim', va=va, rozmiar=rozm)
        else:
            klasa = 'jadro-dynamiczne'
            if rozm != 0x1000:
                narusz('duza-strona-poza-bezposrednim', va=va, rozmiar=rozm)
        klasy[klasa] = klasy.get(klasa, 0) + 1
        if dodatkowy:
            klasy_k[klasa] = klasy_k.get(klasa, 0) + 1
        bezposredni = klasa in ('hhdm', 'tozsamosc', 'obraz')
        c = 0
        if not bezposredni and not policzony[n]:
            c = policzony[n] = 1
        widoczny = 1 if dodatkowy else ((1 + zgodne_klony) if gorna else 1)
        blad = kontrakt_przedzialu(pa, rozm, maks_phys)
        if blad:                 # obrona w glab: geometria wpisu powinna byla to odrzucic wczesniej
            braki.append(f'kontrakt rozliczenia: lisc {T_pa[L_tid[n]]:#x}[{L_idx[n]}] {blad} - pominiety w rozliczeniu ramek')
        else:
            P.dodaj(pa >> 12, (pa + rozm) >> 12, c, 0 if bezposredni else widoczny,
                    (K_EX if x else 0) | (K_ZA if wr else 0) | (K_UA if u else 0) | (K_SE if x and not u else 0))
        if u and fl & F_SH:
            shared_liscie[(korzen, va)] = pa

    klasy_k = {}
    faza('model-i-tozsamosc')
    for n in range(n_lisci):
        ocen(n, L_va[n], L_fl[n], L_k[n], False)
    for j in range(len(C_va)):
        ocen(C_lisc[j], C_va[j], C_fl[j], C_k[j], True)
    faza('klasyfikacja')
    S = rozlicz_przedzialy(P)
    liczone = Liczone(S)
    faza('zamiatanie')
    # ---- naruszenia ramek (jedno naruszenie na segment o stalym pokryciu; 'ramek' = jego dlugosc)
    for f_od, f_do, c, lw, fl in S:
        if fl & K_EX and fl & K_ZA:
            narusz('alias-zapisywalny-ramki-wykonywalnej', ramka=f_od << 12, ramek=f_do - f_od)
    for f_od, f_do, c, lw, fl in S:
        if fl & K_SE and fl & K_UA:
            narusz('sprzeczne-uprawnienia', ramka=f_od << 12, ramek=f_do - f_od, opis='kod nadzorcy dostepny dla U')
    if pmm is not None:
        for f_od, f_do, c, lw, fl in S:
            if c and f_od < DOMENA_PMM:
                x = _wolne_dostepne(pmm, f_od, min(f_do, DOMENA_PMM), ramki)
                if x:
                    narusz('wolna-ramka-zmapowana', ramka=(f_od + (x & -x).bit_length() - 1) << 12, ramek=x.bit_count(), mapowan=c)
        for t in T_pa:
            f = t >> 12
            if f < DOMENA_PMM and bit_mapy(pmm['dostepne'], f) and bit_mapy(pmm['wolne'], f):
                narusz('tablica-wolna-w-PMM', tablica=t)
    for t in T_pa:
        if liczone.get(t >> 12):
            narusz('tablica-z-aliasem-niebezposrednim', tablica=t, mapowan=liczone.get(t >> 12))
    faza('naruszenia-ramek')
    # ---- tozsamosc SHM (rekordy = twierdzenia)
    shm = wej.get('shm')
    if shm is None:
        braki.append('brak listy rekordow SHM')
        shm = []
    pokryte = set()
    for rek_shm in shm:
        # (cr3, va, pa) = strona mapowania pelnego; (cr3, va, pa, True) = strona rekordu nierozstrzygnietego wycofania
        cr3, va, pa_ocz = rek_shm[:3]
        wycofywane = len(rek_shm) > 3 and rek_shm[3] is True
        l = shared_liscie.get((cr3, kanoniczny(va)))
        pokryte.add((cr3, kanoniczny(va)))
        kand = None
        if cr3 in znane:
            try:
                kand = przejdz_lisc(cz, cr3, kanoniczny(va))
            except Exception as e:  # noqa: BLE001
                braki.append(f'SHM: tlumaczenie {va:#x} w {cr3:#x}: {e}')
        if l is None:
            if not wycofywane or kand:
                narusz('shm-brak-liscia' if not kand else 'shm-flagi', korzen=cr3, va=va)
        elif l != pa_ocz:
            narusz('shm-inna-ramka', korzen=cr3, va=va, pa=l, oczekiwana=pa_ocz)
        if wycofywane and any(st in zywe for _, st in wlasciciel.get(cr3, [])):
            narusz('shm-wycofanie-procesu-zywego', korzen=cr3, va=va, procesy=wlasciciel.get(cr3))
    for (k, va) in shared_liscie:
        if (k, va) not in pokryte:
            narusz('shm-lisc-bez-rekordu', korzen=k, va=va)
    faza('shm')
    werdykt = 'NIEKOMPLETNE' if braki else ('FAIL' if rodzaje else 'PASS')
    wspolne = sum(T_wielu)
    zasoby.update(tablice=len(T_pa), liscie=n_lisci, konteksty=len(C_va), przedzialy=len(P), segmenty=len(S))
    return {'werdykt': werdykt, 'braki': braki, 'naruszenia': naruszenia, 'rodzaje': rodzaje,
            'naruszenia_pominiete': sum(rodzaje.values()) - len(naruszenia),
            'korzenie': 1 + len(korzenie), 'tablice': len(T_pa), 'tablice_gorne': sum(T_gorna),
            'tablice_wielu_korzeni': wspolne, 'liscie_fizyczne': n_lisci,
            'liscie_logiczne': sum(logiczne), 'logiczne_per_korzen': {f'{korzen_pa[k]:#x}': v for k, v in
                                                                      enumerate(logiczne) if v},
            'konteksty_dodatkowe': len(C_va), 'klasy_kontekstow_dodatkowych': klasy_k,
            'klasy': klasy, 'ramki_liczone': sum(d - o for o, d, c, _, _ in S if c),
            'wpisy_liczone': sum((d - o) * c for o, d, c, _, _ in S),
            'wpisy_liczone_logicznie': sum((d - o) * lw for o, d, _, lw, _ in S),
            'max_licznik_ramki': max(S.c, default=0),
            'liczone_ponizej_1g': sum(max(0, min(d, LIMIT_ALOKOWALNY >> 12) - o) * c for o, d, c, _, _ in S),
            'segmenty_rozliczenia': len(S), 'skrot': skrot, 'rozbiezne_wpisy_jadra': rozbiezne,
            'zasoby': zasoby, 'model_hhdm': info_hhdm,
            'kategorie_pamieci': (kategorie_pamieci(wej.get('rozruch'), pmm, autoryzowane_hhdm)
                                  if autoryzowane_hhdm is not None else {}), '_liczone': liczone}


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
