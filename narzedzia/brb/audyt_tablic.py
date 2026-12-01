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
