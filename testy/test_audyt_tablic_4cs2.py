#!/usr/bin/env python3
"""Faza 4C-S2 - kontrole negatywne niezaleznego audytora tablic (narzedzia/brb/audyt_tablic.py) na SYNTETYCZNYCH
tablicach stron (atrapa QMP: `xp /512gx` i `info registers`). Oczekiwania liczone recznie, bez wywolania kodu jadra.

Scenariusze: stan czysty (0 B), zapisywalny alias HHDM ramki kodu uzytkownika, alias tozsamosci zapisywalny tylko
w INNEJ przestrzeni niz ta, ktora wykonuje kod (wykrywalny wylacznie globalnie), iloczyn bitu W przez poziomy (PDE
W=0 nad lisciem W=1 = brak aliasu), alias danych RO jadra, W+X nadzorcy oraz zliczanie unikalnych ramek."""
import os
import sys

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(R, 'narzedzia/brb'))
import audyt_tablic as A  # noqa: E402

P, W, U, PS, NX = 1, 2, 4, 0x80, 1 << 63
HHDM = 0xFFFF800000000000
bledy = 0
ok = 0


def check(c, opis):
    global bledy, ok
    if c:
        ok += 1
    else:
        bledy += 1
        print('FAIL', opis)


class Pamiec:
    def __init__(self):
        self.t = {}
        self.nast = 0x100000

    def nowa(self):
        pa = self.nast
        self.nast += 0x1000
        self.t[pa] = [0] * 512
        return pa

    def mapuj(self, pml4, va, pa, flagi, posrednie=P | W | U):
        idx = [(va >> 39) & 511, (va >> 30) & 511, (va >> 21) & 511, (va >> 12) & 511]
        tab = pml4
        for i in range(3):
            e = self.t[tab][idx[i]]
            if not e & P:
                n = self.nowa()
                self.t[tab][idx[i]] = n | posrednie
                tab = n
            else:
                tab = e & A.MASKA_ADRESU
        self.t[tab][idx[3]] = (pa & A.MASKA_ADRESU) | flagi

    def wpis(self, pml4, va, poziom):   # poziom 1 = lisc, 2 = PDE
        idx = [(va >> 39) & 511, (va >> 30) & 511, (va >> 21) & 511, (va >> 12) & 511]
        tab = pml4
        for i in range(4 - poziom):
            tab = self.t[tab][idx[i]] & A.MASKA_ADRESU
        return tab, idx[4 - poziom]


class AtrapaQmp:
    def __init__(self, pam):
        self.pam = pam

    def polecenie(self, cmd, **kw):
        linia = kw.get('command-line', '')
        if linia.startswith('xp'):
            pa = int(linia.split()[-1], 16)
            w = self.pam.t[pa]
            return {'return': '\n'.join(f'{pa + 16 * i:016x}: 0x{w[2 * i]:016x} 0x{w[2 * i + 1]:016x}'
                                        for i in range(256))}
        if linia == 'info registers':
            return {'return': 'CR0=80010033 CR2=0 CR3=0 CR4=00300620\nEFER=0000000000000d01'}
        raise RuntimeError(linia)


def scena():
    pam = Pamiec()
    jadro, proc = pam.nowa(), pam.nowa()
    kod = 0x2000000          # ramka kodu procesu
    rodata = 0x700000        # ramka danych RO jadra (segment [R])
    tekst = 0x600000         # ramka tekstu jadra (segment [RE])
    for c in (jadro, proc):
        pam.mapuj(c, HHDM + kod, kod, P | NX)            # HHDM: R+NX (wspolny w jadrze - tu kopia per CR3)
        pam.mapuj(c, kod, kod, P | NX)                   # tozsamosc: R+NX
        pam.mapuj(c, 0x100000, tekst, P)                 # okno obrazu: tekst RX
        pam.mapuj(c, 0x200000, rodata, P | NX)           # okno obrazu: rodata R
        pam.mapuj(c, rodata, rodata, P | NX)             # tozsamosc rodata R
    pam.mapuj(proc, 0x500000000, kod, P | U)             # U+X w procesie
    seg = [('seg0[RE]', 0x100000, 0x101000), ('seg1[R]', 0x200000, 0x201000)]
    # Obraz nie-tozsamosciowy: baza fizyczna = PA tekstu, rodata lezy pod baza + 0x100000.
    return pam, jadro, proc, kod, seg, tekst


def audyt(pam, cr3s, seg, baza):
    return A.audytuj_globalnie(AtrapaQmp(pam), cr3s, baza, seg)[1]


def main():
    # 0. Czysto.
    pam, jadro, proc, kod, seg, baza = scena()
    s = audyt(pam, [jadro, proc], seg, baza)
    check(s['alias_kodu_uzytkownika'] == 0 and s['alias_kodu_jadra'] == 0 and s['alias_ro_jadra'] == 0,
          f'czysto: {s}')
    check(s['ramki_konfliktu'] == 0 and s['wx_nadzorca'] == 0 and s['kod_uzytkownika'] == 4096, f'czysto2: {s}')
    # 1. HHDM W w przestrzeni jadra.
    pam, jadro, proc, kod, seg, baza = scena()
    t, i = pam.wpis(jadro, HHDM + kod, 1)
    pam.t[t][i] |= W
    s = audyt(pam, [jadro, proc], seg, baza)
    check(s['alias_kodu_uzytkownika'] == 4096 and s['wg_rodzaju'] == {'HHDM': 4096}, f'HHDM: {s}')
    check(s['ramki_konfliktu'] == 1 and s['miedzy_przestrzeniami'] == 4096, f'HHDM2: {s}')
    # 2. Tozsamosc W tylko w przestrzeni jadra: audyt per-CR3 procesu NIE widzi aliasu, globalny widzi.
    pam, jadro, proc, kod, seg, baza = scena()
    t, i = pam.wpis(jadro, kod, 1)
    pam.t[t][i] |= W
    q = AtrapaQmp(pam)
    lokalny = A.audytuj(q, cr3=proc)[1]
    check(lokalny['alias_kodu_uzytkownika'] == 0, f'lokalny: {lokalny}')
    s = audyt(pam, [jadro, proc], seg, baza)
    check(s['alias_kodu_uzytkownika'] == 4096 and s['wg_rodzaju'] == {'tozsamosc<4GiB': 4096}, f'tozs: {s}')
    check(s['miedzy_przestrzeniami'] == 4096, f'tozs2: {s}')
    # 3. Iloczyn przez poziomy: lisc W=1, PDE W=0 -> efektywnie tylko do odczytu.
    pam, jadro, proc, kod, seg, baza = scena()
    t, i = pam.wpis(jadro, kod, 1)
    pam.t[t][i] |= W
    t2, i2 = pam.wpis(jadro, kod, 2)
    pam.t[t2][i2] &= ~W
    s = audyt(pam, [jadro, proc], seg, baza)
    check(s['alias_kodu_uzytkownika'] == 0, f'iloczyn: {s}')
    # 4. Alias danych RO jadra (tozsamosc rodata z W) i kodu jadra (HHDM tekstu z W).
    pam, jadro, proc, kod, seg, baza = scena()
    pam.mapuj(proc, 0x700000, 0x700000, P | W | NX)
    pam.mapuj(jadro, HHDM + baza, baza, P | W | NX)
    s = audyt(pam, [jadro, proc], seg, baza)
    check(s['alias_ro_jadra'] == 4096 and s['alias_kodu_jadra'] == 4096 and s['ramki_konfliktu'] == 2, f'RO: {s}')
    check(s['alias_kodu_uzytkownika'] == 0, f'RO2: {s}')
    # 5. W+X nadzorcy (strona RWX w oknie).
    pam, jadro, proc, kod, seg, baza = scena()
    pam.mapuj(jadro, 0x300000, 0x900000, P | W)
    s = audyt(pam, [jadro, proc], seg, baza)
    check(s['wx_nadzorca'] == 4096, f'WX: {s}')
    # 6. Zapisywalny alias uzytkownika w drugim procesie (wspoldzielenie ramki kodu z W).
    pam, jadro, proc, kod, seg, baza = scena()
    proc2 = pam.nowa()
    pam.mapuj(proc2, 0x600000000, kod, P | W | U | NX)
    s = audyt(pam, [jadro, proc, proc2], seg, baza)
    check(s['alias_kodu_uzytkownika'] == 4096 and s['wg_rodzaju'] == {'uzytkownik': 4096}, f'uzyt: {s}')
    print(f'audyt tablic 4C-S2 (atrapa QMP): {ok} PASS, {bledy} FAIL')
    return 1 if bledy else 0


if __name__ == '__main__':
    sys.exit(main())
