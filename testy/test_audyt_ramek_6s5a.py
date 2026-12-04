#!/usr/bin/env python3
"""Faza 6-S.5a: fikstury hosta niezaleznego audytora ramek (narzedzia/brb/audyt_tablic.py::audytuj_ramki).

Kazda fikstura buduje SYNTETYCZNE tablice stron (pamiec = slownik {PA: 512 wpisow}) i oczekuje DOKLADNEGO zbioru
rodzajow naruszen (albo PASS / NIEKOMPLETNE). Fikstury uszkodzone sa celowo niespojne - roznia sie od legalnego stanu
dokladnym rodzajem naruszenia, nie tylko werdyktem. Audytor nie czyta zadnego licznika mapowan.
Uzycie: test_audyt_ramek_6s5a.py [SCIEZKA_MODULU_AUDYTORA]   (domyslnie narzedzia/brb/audyt_tablic.py; mutacje)
"""
import copy
import importlib.util
import pathlib
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
sciezka = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else KORZEN / 'narzedzia/brb/audyt_tablic.py'
spec = importlib.util.spec_from_file_location('audyt_tablic', sciezka)
A = importlib.util.module_from_spec(spec)
spec.loader.exec_module(A)

P, W, U, PS, G, SH = 1, 2, 4, 0x80, 0x100, 0x200
NX = 1 << 63
HHDM = A.HHDM
RAM_RAMEK = 512            # fikstura: RAM 0..2 MiB (ramki 0..511), wszystkie dostepne
ok = fail = 0


def sprawdz(warunek, opis):
    global ok, fail
    if warunek:
        ok += 1
    else:
        fail += 1
        print(f'FAIL {opis}')


class Swiat:
    def __init__(self):
        self.t = {}
        self.nastepna = 0x4000000          # tablice ponad RAM fikstury (nie w PMM), chyba ze fikstura chce inaczej
        self.baza = self.nowa()
        self.klony = []
        self.wolne = bytearray(1 << 17)
        self.dostepne = bytearray(1 << 17)
        for f in range(RAM_RAMEK):
            A_ust(self.dostepne, f)
        self.procesy = []
        self.shm = []
        self.segmenty = []
        self.cr3_cpu = self.baza

    def nowa(self, pa=None):
        if pa is None:
            pa, self.nastepna = self.nastepna, self.nastepna + 0x1000
        self.t[pa] = [0] * 512
        return pa

    def mapuj(self, korzen, va, pa, flagi, rozmiar=0x1000, posrednie=P | W | U):
        poziom_liscia = {0x1000: 1, 1 << 21: 2, 1 << 30: 3}[rozmiar]
        tab = korzen
        for poziom in (4, 3, 2, 1):
            i = (va >> (12 + 9 * (poziom - 1))) & 511
            if poziom == poziom_liscia:
                self.t[tab][i] = pa | flagi | (PS if poziom > 1 else 0)
                return (tab, i)
            e = self.t[tab][i]
            if not e & 1:
                n = self.nowa()
                self.t[tab][i] = n | posrednie
            else:                          # jak W2 (pobierz_lub_utworz_*): istniejacy posredni dostaje U/W
                self.t[tab][i] |= posrednie & (W | U)
            e = self.t[tab][i]
            tab = e & A.MASKA_ADRESU

    def lisc(self, korzen, va):
        tab = korzen
        for poziom in (4, 3, 2, 1):
            i = (va >> (12 + 9 * (poziom - 1))) & 511
            if poziom == 1:
                return tab, i
            tab = self.t[tab][i] & A.MASKA_ADRESU

    def klon(self, pid, stan='GOTOWY'):
        k = self.nowa()
        for i in range(256, 512):
            self.t[k][i] = self.t[self.baza][i]
        e0 = self.t[self.baza][0]
        if e0 & 1:                           # gleboka kopia dolnej polowy bazy (tozsamosc)
            self.t[k][0] = self._kopia(e0 & A.MASKA_ADRESU, 3) | (e0 & ~A.MASKA_ADRESU)
        self.klony.append(k)
        self.procesy.append((pid, stan, k))
        return k

    def _kopia(self, pa, poziom):
        n = self.nowa()
        for i, e in enumerate(self.t[pa]):
            if e & 1 and poziom > 1 and not e & PS:
                e = self._kopia(e & A.MASKA_ADRESU, poziom - 1) | (e & ~A.MASKA_ADRESU)
            self.t[n][i] = e
        return n

    def wejscie(self, **zm):
        w = dict(baza=self.baza, korzenie=list(self.klony), liczba_rejestru=len(self.klony), cr3_cpu=self.cr3_cpu,
                 procesy=list(self.procesy), nxe=True, pmm={'wolne': bytes(self.wolne), 'dostepne': bytes(self.dostepne)},
                 segmenty=self.segmenty, shm=list(self.shm), stany_zywe={'GOTOWY', 'ZABLOKOWANY'})
        w.update(zm)
        return w

    def audyt(self, **zm):
        return A.audytuj_ramki(A.CzytnikSlownikowy(self.t), self.wejscie(**zm))


def A_ust(mapa, f):
    mapa[f >> 3] |= 1 << (f & 7)


KOD = 0x40000          # ramka kodu aplikacji (zapieczetowana): U+X w klonie 1, aliasy bezposrednie RO
SHMF = 0x41000         # ramka SHM
DANE1, DANE2 = 0x42000, 0x43000
WOLNA = 0x50000
VA_U = 0x10000000
VA_SHM = 0x4000000000
VA_STOS = 0xFFFF940000000000


def legalny():
    s = Swiat()
    for f in range(RAM_RAMEK):                       # HHDM i tozsamosc RAM fikstury (nadzorca, NX)
        pa = f << 12
        fl = P | NX | (0 if pa in (KOD, 0x45000) else W)   # aliasy bezposrednie ramek kodu tylko do odczytu
        s.mapuj(s.baza, HHDM + pa, pa, fl, posrednie=P | W)
        s.mapuj(s.baza, pa, pa, fl, posrednie=P | W)
    s.mapuj(s.baza, VA_STOS, 0x44000, P | W | NX | G, posrednie=P | W)   # wspolne mapowanie jadra (stos)
    s.segmenty = [{'va_od': 0x800000, 'va_do': 0x801000, 'pa_od': 0x45000, 'w': False, 'x': True}]
    s.mapuj(s.baza, 0x800000, 0x45000, P, posrednie=P | W)               # okno obrazu (RX)
    k1 = s.klon(1)
    k2 = s.klon(2)
    s.mapuj(k1, VA_U, KOD, P | U)                                          # kod uzytkownika U+X RO
    s.mapuj(k1, VA_U + 0x1000, DANE1, P | W | U | NX)
    s.mapuj(k2, VA_U, DANE2, P | W | U | NX)                               # ta sama VA, inna ramka (F8)
    s.mapuj(k1, VA_SHM, SHMF, P | W | U | NX | SH)
    s.mapuj(k2, VA_SHM, SHMF, P | U | NX | SH)
    s.shm = [(k1, VA_SHM, SHMF), (k2, VA_SHM, SHMF)]
    for f in range(RAM_RAMEK):
        if (f << 12) not in (KOD, SHMF, DANE1, DANE2, 0x44000, 0x45000):
            A_ust(s.wolne, f)
    return s, k1, k2


def rodzaje(w):
    return set(w['rodzaje'])


def oczekuj(nazwa, w, werdykt, zbior=frozenset()):
    sprawdz(w['werdykt'] == werdykt, f'{nazwa}: werdykt {w["werdykt"]} != {werdykt} {w["rodzaje"]} {w["braki"][:2]}')
    sprawdz(rodzaje(w) == set(zbior), f'{nazwa}: rodzaje {sorted(rodzaje(w))} != {sorted(zbior)}')


# F0 / F1 / F5 / F8: stan legalny (zapieczetowana ramka kodu, wspolne mapowanie jadra, ta sama VA - rozne ramki)
s, k1, k2 = legalny()
w = s.audyt()
oczekuj('F0-legalny', w, 'PASS')
sprawdz(w['korzenie'] == 3 and w['klasy'].get('obraz') == 3, f'F0 korzenie/obraz {w["korzenie"]} {w["klasy"]}')
sprawdz(w['tablice_wielu_korzeni'] == 0, 'F0: wspolne poddrzewa odwiedzane raz (struktura fizyczna)')
stos = w['_liczone'].get(0x44000 >> 12)
sprawdz(stos == 1, f'F5 stos: 1 wpis fizyczny, jest {stos}')
sprawdz(w['wpisy_liczone_logicznie'] - w['wpisy_liczone'] == 2, 'F5: wspolny lisc jadra logicznie widoczny w 3 korzeniach')
sprawdz(w['_liczone'].get(SHMF >> 12) == 2 and w['_liczone'].get(KOD >> 12) == 1, 'F0 rozliczenie SHM=2, kod=1')
sprawdz(w['_liczone'].get(0x45000 >> 12) is None, 'okno obrazu poza rozliczeniem (uklad segmentow)')
sprawdz(w['_liczone'].get(WOLNA >> 12) is None, 'wolna ramka tylko z aliasami bezposrednimi nie jest liczona')

# F2: zapisywalny alias VA == PA (tozsamosc) ramki kodu
s, k1, k2 = legalny()
t, i = s.lisc(s.baza, KOD); s.t[t][i] |= W
oczekuj('F2-alias-W-tozsamosc', s.audyt(), 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej'})
# F3: zapisywalny alias pod dowolnym VA nadzorcy
s, k1, k2 = legalny()
s.mapuj(s.baza, VA_STOS + 0x1000, KOD, P | W | NX, posrednie=P | W)
oczekuj('F3-alias-W-dowolne-VA', s.audyt(), 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej'})
# F4: alias miedzy procesami (klon 2 zapisuje ramke kodu klonu 1)
s, k1, k2 = legalny()
s.mapuj(k2, VA_U + 0x2000, KOD, P | W | U | NX)
oczekuj('F4-alias-miedzy-procesami', s.audyt(), 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej'})
# F6: rozne uprawnienia efektywne z poziomow nadrzednych
s, k1, k2 = legalny()
s.mapuj(k2, 0x20000000, KOD, P | W | U | NX, posrednie=P | U)      # lisc W, ale posrednie RO -> brak zapisu
oczekuj('F6a-W-maskowane-przez-rodzica', s.audyt(), 'PASS')
s, k1, k2 = legalny()
s.mapuj(k2, 0x20000000, DANE2, P | W | U | NX, posrednie=P | W)     # rodzic bez U -> lisc nadzorcy
w = s.audyt()
oczekuj('F6b-U-maskowane-przez-rodzica', w, 'PASS')
sprawdz(w['klasy'].get('jadro-dynamiczne', 0) >= 2, 'F6b: lisc z rodzicem bez U klasyfikowany jako nadzorca')
s, k1, k2 = legalny()
s.mapuj(k2, 0x20000000, KOD, P | U, posrednie=P | W | U | NX)       # NX rodzica -> brak X (nie jest kodem)
s.mapuj(k2, 0x20001000, KOD, P | W | U | NX, posrednie=P | W | U)   # zapis: KOD jest X tylko w klonie 1 -> alias
oczekuj('F6c-NX-rodzica', s.audyt(), 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej'})
# F7: alias przez duza strone (2 MiB nadzorcy zapisywalna obejmujaca ramke kodu)
s, k1, k2 = legalny()
s.mapuj(s.baza, VA_STOS + (1 << 30), 0, P | W | NX, rozmiar=1 << 21, posrednie=P | W)   # ten sam slot PML4 (wspolny)
oczekuj('F7-alias-duza-strona', s.audyt(), 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej', 'duza-strona-poza-bezposrednim',
                                                      'wolna-ramka-zmapowana'})
# F9: wolna ramka PMM z mapowaniem niebezposrednim
s, k1, k2 = legalny()
s.mapuj(k2, VA_U + 0x3000, WOLNA, P | U | NX)
oczekuj('F9-wolna-ramka-zmapowana', s.audyt(), 'FAIL', {'wolna-ramka-zmapowana'})
# F10: nieaktualne mapowania po zakonczeniu procesu (przestrzen w rejestrze, proces PUSTY; lisc na zwolnionej ramce)
s, k1, k2 = legalny()
s.procesy = [(1, 'GOTOWY', k1), (2, 'PUSTY', k2)]
A_ust(s.wolne, DANE2 >> 12)
oczekuj('F10-przestrzen-zakonczonego', s.audyt(), 'FAIL', {'przestrzen-zakonczonego-procesu', 'wolna-ramka-zmapowana'})
s, k1, k2 = legalny()
s.procesy = [(1, 'GOTOWY', k1), (2, 'KONCZACY', k2)]
oczekuj('F10b-oczekuje-sprzatania', s.audyt(), 'PASS')
s, k1, k2 = legalny()
s.procesy = [(1, 'GOTOWY', k1)]
oczekuj('F10c-przestrzen-bez-procesu', s.audyt(), 'FAIL', {'przestrzen-bez-procesu'})
# F11: tozsamosc SHM
s, k1, k2 = legalny()
t, i = s.lisc(k2, VA_SHM); s.t[t][i] = DANE2 | P | U | NX | SH
oczekuj('F11a-shm-inna-ramka', s.audyt(), 'FAIL', {'shm-inna-ramka'})
s, k1, k2 = legalny()
t, i = s.lisc(k2, VA_SHM); s.t[t][i] = 0
oczekuj('F11b-shm-brak-liscia', s.audyt(), 'FAIL', {'shm-brak-liscia'})
s, k1, k2 = legalny()
t, i = s.lisc(k2, VA_SHM); s.t[t][i] &= ~SH
oczekuj('F11c-shm-flagi', s.audyt(), 'FAIL', {'shm-flagi'})
s, k1, k2 = legalny()
s.shm = s.shm[:1]
oczekuj('F11d-shm-lisc-bez-rekordu', s.audyt(), 'FAIL', {'shm-lisc-bez-rekordu'})
# F12: niekompletne wyliczenie korzeni
s, k1, k2 = legalny()
w = s.audyt(korzenie=[k1], liczba_rejestru=1)
oczekuj('F12a-korzen-poza-rejestrem', w, 'FAIL', {'korzen-niezarejestrowany', 'shm-brak-liscia'})
s, k1, k2 = legalny()
s.cr3_cpu = s.nowa()
oczekuj('F12b-CR3-CPU-poza-rejestrem', s.audyt(), 'FAIL', {'korzen-niezarejestrowany'})
s, k1, k2 = legalny()
oczekuj('F12c-brak-wyliczenia', s.audyt(korzenie=None), 'NIEKOMPLETNE',
        {'shm-brak-liscia', 'korzen-niezarejestrowany', 'wyliczenie-korzeni-niespojne'})
s, k1, k2 = legalny()
w = s.audyt(liczba_rejestru=3)
oczekuj('F12d-licznik-rejestru', w, 'NIEKOMPLETNE', {'wyliczenie-korzeni-niespojne'})
# F13: zle sformatowane / nieczytelne struktury
s, k1, k2 = legalny()
s.t[k2][5] = 0x9000 | P | PS
oczekuj('F13a-PS-w-PML4', s.audyt(), 'FAIL', {'zle-sformatowany'})
s, k1, k2 = legalny()
t, i = s.lisc(k1, VA_U)
del s.t[t]
w = s.audyt()
sprawdz(w['werdykt'] == 'NIEKOMPLETNE', f'F13b-nieczytelna-tablica: {w["werdykt"]}')
s, k1, k2 = legalny()
pt_u, _ = s.lisc(k1, VA_U)
s.t[k2][7] = pt_u | P | W | U           # ta sama tablica jako PDPT klonu 2 (PT klonu 1)
w = s.audyt()
sprawdz(w['werdykt'] != 'PASS' and 'zle-sformatowany' in rodzaje(w), f'F13c-tablica-na-dwoch-poziomach {w["rodzaje"]}')
# F14: brak danych PMM / SHM -> nigdy PASS
s, k1, k2 = legalny()
oczekuj('F14a-brak-PMM', s.audyt(pmm=None), 'NIEKOMPLETNE')
oczekuj('F14b-brak-SHM', s.audyt(shm=None), 'NIEKOMPLETNE', {'shm-lisc-bez-rekordu'})
oczekuj('F14c-brak-procesow', s.audyt(procesy=None), 'NIEKOMPLETNE', {'przestrzen-bez-procesu'})
# F15: aliasy wygladajace na bezposrednie
s, k1, k2 = legalny()
t, i = s.lisc(s.baza, HHDM + 0x46000); s.t[t][i] = DANE1 | P | W | NX            # okno HHDM -> inna (zajeta) ramka
oczekuj('F15a-HHDM-inna-ramka', s.audyt(), 'FAIL', {'hhdm-nieautoryzowany'})
s, k1, k2 = legalny()
t, i = s.lisc(s.baza, 0x46000); s.t[t][i] = 0x46000 | P | W                      # VA == PA, ale wykonywalny
# konsekwencje nierozdzielne: lisc W+X jest aliasem, a ramka 0x46000 jest wolna w PMM
oczekuj('F15b-tozsamosc-wykonywalna', s.audyt(), 'FAIL', {'tozsamosc-nieautoryzowana', 'alias-zapisywalny-ramki-wykonywalnej',
                                                          'wolna-ramka-zmapowana'})
s, k1, k2 = legalny()
s.mapuj(k2, 0x30000000, 0x30000000, P | W | NX, posrednie=P | W)                  # VA == PA poza tozsamoscia bazy
w = s.audyt()
oczekuj('F15c-VA-rowne-PA-poza-baza', w, 'FAIL', {'tozsamosc-nieautoryzowana'})
s, k1, k2 = legalny()
s.mapuj(k2, DANE1, DANE1, P | U | NX)                                              # U pod VA == PA: liczony uzytkownik
w = s.audyt()
oczekuj('F15d-U-pod-VA-rowne-PA', w, 'PASS')
sprawdz(w['_liczone'].get(DANE1 >> 12) == 2, 'F15d: lisc U pod VA == PA jest liczony (+ mapowanie klonu 1)')
# F16: prywatna struktura wspoldzielona przez dwa klony
s, k1, k2 = legalny()
s.t[k2][VA_U >> 39] = s.t[k1][VA_U >> 39]
w = s.audyt()
sprawdz('wspoldzielona-struktura-prywatna' in rodzaje(w) and w['werdykt'] == 'FAIL', f'F16 {w["rodzaje"]}')
# F17: rozbiezny wpis gornej polowy PML4 klonu
s, k1, k2 = legalny()
s.t[k2][300] = s.nowa() | P | W
oczekuj('F17-rozbiezny-wpis-jadra', s.audyt(), 'FAIL', {'rozbiezny-wpis-jadra'})
# F18: tablica stron z aliasem niebezposrednim / zwolniona w PMM
s, k1, k2 = legalny()
pt_u, _ = s.lisc(k1, VA_U)
s.mapuj(k2, VA_U + 0x5000, pt_u, P | W | U | NX)
oczekuj('F18a-tablica-z-aliasem', s.audyt(), 'FAIL', {'tablica-z-aliasem-niebezposrednim'})
s = Swiat()
s.nastepna = 0x60000                       # tablice w RAM fikstury
for f in range(RAM_RAMEK):
    s.mapuj(s.baza, HHDM + (f << 12), f << 12, P | W | NX, posrednie=P | W)
k = s.klon(1)
s.mapuj(k, VA_U, DANE1, P | W | U | NX)
pt, _ = s.lisc(k, VA_U)
w = s.audyt(shm=[])
oczekuj('F18b-legalny-tablice-w-RAM', w, 'PASS')
A_ust(s.wolne, pt >> 12)
oczekuj('F18c-tablica-wolna-w-PMM', s.audyt(shm=[]), 'FAIL', {'tablica-wolna-w-PMM'})
# F19: lisc U w bazie
s, k1, k2 = legalny()
s.mapuj(s.baza, 0x50000000, DANE1, P | U | NX)
oczekuj('F19-lisc-U-w-bazie', s.audyt(), 'FAIL', {'lisc-U-w-bazie'})
# F20: skrot struktur - A/D bez wplywu, zmiana flagi zmienia skrot
s, k1, k2 = legalny()
s0 = s.audyt()['skrot']
t, i = s.lisc(k1, VA_U + 0x1000); s.t[t][i] |= A.BIT_A | A.BIT_D
sprawdz(s.audyt()['skrot'] == s0, 'F20a: A/D nie zmieniaja skrotu')
s.t[t][i] &= ~W
sprawdz(s.audyt()['skrot'] != s0, 'F20b: zmiana W zmienia skrot')
# F21: obraz - zla ramka i uprawnienia
s, k1, k2 = legalny()
t, i = s.lisc(s.baza, 0x800000); s.t[t][i] = 0x45000 | P | W
oczekuj('F21a-obraz-uprawnienia', s.audyt(), 'FAIL', {'obraz-uprawnienia', 'alias-zapisywalny-ramki-wykonywalnej'})
s, k1, k2 = legalny()
t, i = s.lisc(s.baza, 0x800000); s.t[t][i] = 0x46000 | P
oczekuj('F21b-obraz-zla-ramka', s.audyt(), 'FAIL', {'obraz-zla-ramka', 'alias-zapisywalny-ramki-wykonywalnej', 'wolna-ramka-zmapowana'})
# F22: kod nadzorcy dostepny dla U
s, k1, k2 = legalny()
s.mapuj(k2, VA_U + 0x6000, 0x45000, P | U | NX)
oczekuj('F22-kod-nadzorcy-dla-U', s.audyt(), 'FAIL', {'sprzeczne-uprawnienia'})
# ---- Faza 6-S.5a-H: fikstury rozrozniajace A3 / A4, geometria duzych lisci, kontrakt zasobowy
# F6d (A3): NX tylko w tablicy posredniej (PD), lisc bez NX -> ramka NIE jest wykonywalna. Ramka DANE2 jest zapisywalna
# w klonie 2 (VA_U), wiec gdyby lisc uznac za wykonywalny, powstalby alias zapisywalny ramki wykonywalnej.
s, k1, k2 = legalny()
s.mapuj(k2, 0x20000000, DANE2, P | U, posrednie=P | W | U | NX)
oczekuj('F6d-NX-tylko-w-rodzicu-lisc-bez-NX', s.audyt(), 'PASS')
# F6e (A3): NX tylko w PML4 (dwa poziomy nad lisciem); posrednie PDPT/PD/PT bez NX -> dziedziczenie przez wszystkie poziomy
s, k1, k2 = legalny()
s.mapuj(k2, 0x8000000000, DANE1, P | U, posrednie=P | W | U)          # PML4[1]: nowy slot dolnej polowy klonu 2
s.t[k2][1] |= NX
oczekuj('F6e-NX-tylko-w-PML4', s.audyt(), 'PASS')
s.t[k2][1] &= ~NX                                                      # kontrola dodatnia: bez NX to alias kodu? nie -
oczekuj('F6e-kontrola-bez-NX', s.audyt(), 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej'})   # DANE1 W w klonie 1 + X tu
# F15e (A4): lisc HHDM z WLASCIWA ramka (PA == VA - HHDM), ale wykonywalny (bez NX) -> nieautoryzowany, liczony
s, k1, k2 = legalny()
t, i = s.lisc(s.baza, HHDM + 0x46000); s.t[t][i] = 0x46000 | P                     # RO, wykonywalny, ramka wolna w PMM
oczekuj('F15e-HHDM-wykonywalny', s.audyt(), 'FAIL', {'hhdm-nieautoryzowany', 'alias-zapisywalny-ramki-wykonywalnej',
                                                     'wolna-ramka-zmapowana'})
# F15f (A4): lisc HHDM z wlasciwa ramka, NX, tylko do odczytu, ale EFEKTYWNIE U (U na wszystkich poziomach sciezki)
s, k1, k2 = legalny()
for k in [s.baza] + s.klony:                                          # wpis PML4 HHDM identyczny w bazie i klonach
    s.t[k][256] |= U
pdpt = s.t[s.baza][256] & A.MASKA_ADRESU
s.t[pdpt][0] |= U
pd = s.t[pdpt][0] & A.MASKA_ADRESU
s.t[pd][0] |= U
t, i = s.lisc(s.baza, HHDM + 0x46000); s.t[t][i] = 0x46000 | P | U | NX
oczekuj('F15f-HHDM-uzytkownika', s.audyt(), 'FAIL', {'hhdm-nieautoryzowany', 'wolna-ramka-zmapowana'})
# F23: legalne duze liscie - HHDM jedna strona 1 GiB i tozsamosc stronami 2 MiB; przedzialy zamiast ramek
s = Swiat()
s.dostepne = bytearray(b'\xff' * ((1 << 18) // 8))   # 1 GiB RAM dostepnego w PMM (ramki 0..2^18-1)
s.dostepne = s.dostepne + bytearray((1 << 17) - (1 << 18) // 8)
s.mapuj(s.baza, HHDM, 0, P | W | NX, rozmiar=1 << 30, posrednie=P | W)
for m in range(4):
    s.mapuj(s.baza, m << 21, m << 21, P | W | NX, rozmiar=1 << 21, posrednie=P | W)
k = s.klon(1)
s.mapuj(k, VA_U, DANE1, P | W | U | NX)
w = s.audyt(shm=[])
oczekuj('F23-legalne-1G-i-2M', w, 'PASS')
sprawdz(w['klasy'] == {'hhdm': 1, 'tozsamosc': 8, 'uzytkownik': 1}, f'F23 klasy {w["klasy"]}')
sprawdz(w['_liczone'].get(0x100) is None and w['_liczone'].get(DANE1 >> 12) == 1, 'F23: HHDM 1 GiB nieliczony, dane liczone')
sprawdz(w['zasoby']['przedzialy'] == 10 and w['segmenty_rozliczenia'] <= 20, f'F23 przedzialy {w["zasoby"]}')
sprawdz(w['zasoby']['operacje_ramek'] <= (1 << 18) + 2, f'F23 operacje ramek ograniczone domena: {w["zasoby"]}')
# F24: zapisywalny alias przez lisc 1 GiB nadzorcy obejmujacy ramke kodu (oraz tablice stron i wolne ramki)
s, k1, k2 = legalny()
s.mapuj(s.baza, VA_STOS + (2 << 30), 0, P | W | NX, rozmiar=1 << 30, posrednie=P | W)
w = s.audyt()
oczekuj('F24-alias-lisc-1G', w, 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej', 'duza-strona-poza-bezposrednim',
                                         'wolna-ramka-zmapowana', 'tablica-z-aliasem-niebezposrednim'})
sprawdz(w['_liczone'].get(KOD >> 12) == 2 and w['_liczone'].get((1 << 18) - 1) == 1, 'F24: lisc 1 GiB liczony przedzialem')
sprawdz(w['wpisy_liczone'] >= (1 << 18) and w['zasoby']['przedzialy'] < 3000, f'F24 bez rozwijania ramek {w["zasoby"]}')
# F25: geometria duzego liscia - PAT (bit 12) nie jest adresem; bity zarezerwowane 20:13 / 29:13 -> zle-sformatowany
s, k1, k2 = legalny()
s.mapuj(s.baza, 0x200000, 0x200000 | 0x1000, P | NX, rozmiar=1 << 21, posrednie=P | W)   # PAT=1, PA 0x200000
oczekuj('F25a-2M-z-PAT', s.audyt(), 'PASS')
s, k1, k2 = legalny()
s.mapuj(s.baza, 0x200000, 0x200000 | 0x2000, P | NX, rozmiar=1 << 21, posrednie=P | W)   # bit 13 zarezerwowany
oczekuj('F25b-2M-bit-zarezerwowany', s.audyt(), 'FAIL', {'zle-sformatowany'})
s, k1, k2 = legalny()
s.mapuj(s.baza, VA_STOS + (3 << 30), 0x100000, P | NX, rozmiar=1 << 30, posrednie=P | W)  # bit 20 w liscu 1 GiB
w = s.audyt()
sprawdz('zle-sformatowany' in rodzaje(w) and w['werdykt'] == 'FAIL', f'F25c-1G-bit-zarezerwowany {w["rodzaje"]}')
# F13d: bit 63 (NX) przy EFER.NXE=0 jest zarezerwowany
s, k1, k2 = legalny()
w = s.audyt(nxe=False)
sprawdz('zle-sformatowany' in rodzaje(w) and w['werdykt'] == 'FAIL', f'F13d-NX-bez-NXE {sorted(rodzaje(w))}')
# F13e: kontrakt warstwy rozliczenia niezalezny od walkera - lisc 512 GiB / niewyrownany / poza 52 bitami odrzucony
sprawdz(A.kontrakt_przedzialu(0, 1 << 39) is not None, 'F13e: przedzial 512 GiB odrzucony przez kontrakt rozliczenia')
sprawdz(A.kontrakt_przedzialu(0x1000, 1 << 21) is not None, 'F13e: 2 MiB niewyrownany odrzucony')
sprawdz(A.kontrakt_przedzialu((1 << 52) - (1 << 30), 1 << 30) is None and
        A.kontrakt_przedzialu(1 << 52, 1 << 12) is not None, 'F13e: granica 52 bitow')
sprawdz(all(A.kontrakt_przedzialu(r, r) is None for r in (1 << 12, 1 << 21, 1 << 30)), 'F13e: legalne rozmiary')
# F26: kontrakt zasobowy - przekroczenie => NIEKOMPLETNE z opisem limitu (nigdy PASS, nigdy FAIL jako dowod)
for nazwa, wart in (('MAKS_TABLIC', 10), ('MAKS_LISCI', 100), ('MAKS_ODWIEDZIN_WPISOW', 4096),
                    ('MAKS_OPERACJI_RAMEK', 100), ('MAKS_KORZENI', 1), ('MAKS_SEGMENTOW_OBRAZU', 0)):
    stara = getattr(A, nazwa)
    setattr(A, nazwa, wart)
    try:
        s, k1, k2 = legalny()
        w = s.audyt()
    finally:
        setattr(A, nazwa, stara)
    sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and 'limit zasobow' in w['braki'][0], f'F26 {nazwa}={wart}: {w["werdykt"]} {w["braki"][:1]}')
# F27: struktura multiplikatywna (wszystkie wpisy wskazuja te sama tablice nizszego poziomu) - koszt ograniczony
s, k1, k2 = legalny()
t1, t2, t3 = s.nowa(), s.nowa(), s.nowa()
for i in range(512):
    s.t[t1][i] = t2 | P | W | U
    s.t[t2][i] = t3 | P | W | U
    s.t[t3][i] = DANE1 | P | U | NX
for i in range(2, 256):
    s.t[k2][i] = t1 | P | W | U
import time as _time
_t0 = _time.monotonic()
w = s.audyt()
_dt = _time.monotonic() - _t0
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and 'odwiedziny wpisow' in w['braki'][0], f'F27 limit odwiedzin: {w["braki"][:1]}')
sprawdz(_dt < 60, f'F27 czas ograniczony: {_dt:.1f} s')
print(f'[6S5A-AUDYTOR] F27 czas={_dt:.2f}s (limit odwiedzin {A.MAKS_ODWIEDZIN_WPISOW})')
# F28: diagnostyka ograniczona - wiele naruszen: szczegoly <= MAKS_NARUSZEN_ZAPISANYCH, liczniki pelne
s, k1, k2 = legalny()
stara = A.MAKS_NARUSZEN_ZAPISANYCH
A.MAKS_NARUSZEN_ZAPISANYCH = 2
try:
    s.procesy, s.shm = [], []
    w = s.audyt()
finally:
    A.MAKS_NARUSZEN_ZAPISANYCH = stara
sprawdz(len(w['naruszenia']) == 2 and sum(w['rodzaje'].values()) > 2 and w['naruszenia_pominiete'] > 0 and
        w['werdykt'] == 'FAIL', f'F28 obciete szczegoly, pelne liczniki: {w["rodzaje"]} pominiete={w["naruszenia_pominiete"]}')
# Fikstury nie sa modyfikowane przez audytor
s, k1, k2 = legalny()
kop = copy.deepcopy(s.t)
s.audyt()
sprawdz(kop == s.t, 'audytor tylko czyta')

print(f'[6S5A-AUDYTOR] fikstury ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
