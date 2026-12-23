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
# 6-S.5a akceptacja: zweryfikowane metadane CPU goscia wymagane przez audyt scisly (fikstury: jawnie podane)
CPU_OK = {'maxphyaddr': 46, 'page1gb': True, 'zweryfikowane': True, 'zrodlo': 'fikstura-hosta'}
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
        # 6-S.5a-AUD: niezalezny kontrakt HHDM (mapa programu rozruchowego, kontrakt BRB, MMIO) i twierdzenie jadra
        self.ram_konca = RAM_RAMEK << 12
        self.kontrakt = [{'poczatek': 0x45000, 'dlugosc': 0x1000, 'rodzaj': 1, 'flagi': 0}]
        self.mmio = [(A.LAPIC_MMIO_ARCH, A.LAPIC_MMIO_ARCH + 0x1000), (A.IOAPIC_MMIO_ARCH, A.IOAPIC_MMIO_ARCH + 0x1000)]
        self.mapa_pamieci = None             # None = jeden zakres RAM [0, ram_konca)
        self.hhdm_zakresy = None             # None = zgodne z modelem niezaleznym
        self.hhdm_wylaczenia = None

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
                 procesy=list(self.procesy), nxe=True, cpu=dict(CPU_OK),
                 pmm={'wolne': bytes(self.wolne), 'dostepne': bytes(self.dostepne)},
                 segmenty=self.segmenty, shm=list(self.shm), stany_zywe={'GOTOWY', 'ZABLOKOWANY'},
                 rozruch={'mapa_pamieci': self.mapa_pamieci or [(0, self.ram_konca, 1)], 'kontrakt': list(self.kontrakt),
                          'mmio': list(self.mmio), 'zrodla': {'fikstura': 'host'}},
                 hhdm={'zakresy': self.hhdm_zakresy if self.hhdm_zakresy is not None else
                       [(0, self.ram_konca)] + [(z['poczatek'], z['poczatek'] + z['dlugosc']) for z in self.kontrakt
                                                if z['rodzaj'] == 1],
                       'wylaczenia': self.hhdm_wylaczenia if self.hhdm_wylaczenia is not None else list(self.mmio),
                       'przepelnione': False})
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
# F12d (6-S.5a akceptacja): brak wyliczenia korzeni BEZ pola licznika - jedynym zrodlem NIEKOMPLETNE jest brak listy
# (w F12c rozbieznosc licznika maskowala usuniecie tego braku: mutant A26 przezyl w kampanii 6s5a-akc-audytor-1)
s, k1, k2 = legalny()
w = s.audyt(korzenie=None, liczba_rejestru=None)
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('wyliczenia korzeni' in b for b in w['braki']),
        f'F12d brak wyliczenia korzeni bez licznika -> NIEKOMPLETNE: {w["werdykt"]} {w["braki"]}')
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
s.ram_konca = 1 << 30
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
sprawdz(A.kontrakt_przedzialu((1 << 39) - 0x1000, 0x1000, 1 << 39) is None and
        A.kontrakt_przedzialu(1 << 39, 0x1000, 1 << 39) is not None, 'F13f: granica kontraktu z MAXPHYADDR (nie 52 bity)')
# F26: kontrakt zasobowy - przekroczenie => NIEKOMPLETNE z opisem limitu (nigdy PASS, nigdy FAIL jako dowod)
# 6-S.5a-AUD: MAKS_OPERACJI_RAMEK 100 -> 1 (autoryzacja HHDM nie czyta juz mapy dostepnosci per lisc; stan legalny
# wykonuje tylko kontrole wolnych ramek dla kilku liczonych segmentow, ponizej 100)
for nazwa, wart in (('MAKS_TABLIC', 10), ('MAKS_LISCI', 100), ('MAKS_ODWIEDZIN_WPISOW', 4096),
                    ('MAKS_OPERACJI_RAMEK', 1), ('MAKS_KORZENI', 1), ('MAKS_SEGMENTOW_OBRAZU', 0)):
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
# 6-S.5a-AUD: kazda ponowna wizyta liscia jest kontekstem dodatkowym - limit kontekstow moze zadzialac przed limitem
# odwiedzin; oba sa granicami strukturalnymi (NIEKOMPLETNE)
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and ('odwiedziny wpisow' in w['braki'][0] or 'konteksty dodatkowe' in w['braki'][0]),
        f'F27 limit strukturalny: {w["braki"][:1]}')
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
# ---- Faza 6-S.5a akceptacja: metadane CPU goscia, MAXPHYADDR, Page1GB, PAT, uprawnienia z kazdego poziomu,
# kontrakt wyliczenia korzeni i rekordy nierozstrzygnietego wycofania SHM
# F29 brak / niepelne / niezweryfikowane metadane => NIEKOMPLETNE (nigdy bezwarunkowy PASS)
s, k1, k2 = legalny()
for nazwa, zm in (('F29a-brak-metadanych-CPU', {'cpu': None}),
                  ('F29b-metadane-niezweryfikowane', {'cpu': dict(CPU_OK, zweryfikowane=False)}),
                  ('F29c-MAXPHYADDR-poza-zakresem', {'cpu': dict(CPU_OK, maxphyaddr=60)}),
                  ('F29d-MAXPHYADDR-nie-liczba', {'cpu': dict(CPU_OK, maxphyaddr=True)}),
                  ('F29e-Page1GB-nieznane', {'cpu': {k: v for k, v in CPU_OK.items() if k != 'page1gb'}}),
                  ('F29f-brak-EFER-NXE', {'nxe': None}),
                  ('F29g-brak-CR3-CPU', {'cr3_cpu': None})):
    w = s.audyt(**zm)
    oczekuj(nazwa, w, 'NIEKOMPLETNE')
    sprawdz(len(w['braki']) == 1, f'{nazwa}: dokladnie jeden brak {w["braki"]}')
# F30 MAXPHYADDR z metadanych (nie zalozenie 52 bitow); MMIO ponizej granicy zachowane
VA_MMIO = VA_STOS + (6 << 30)
s, k1, k2 = legalny()
s.mapuj(s.baza, VA_MMIO, (1 << 39) - 0x1000, P | W | NX, posrednie=P | W)          # MMIO tuz pod 2^39
oczekuj('F30a-MMIO-pod-MAXPHYADDR-39', s.audyt(cpu=dict(CPU_OK, maxphyaddr=39)), 'PASS')
s, k1, k2 = legalny()
s.mapuj(s.baza, VA_MMIO, 1 << 39, P | W | NX, posrednie=P | W)                     # bit 39 przy MAXPHYADDR 39
oczekuj('F30b-PA-ponad-MAXPHYADDR-39', s.audyt(cpu=dict(CPU_OK, maxphyaddr=39)), 'FAIL', {'zle-sformatowany'})
oczekuj('F30b-ten-sam-PA-przy-MAXPHYADDR-46', s.audyt(), 'PASS')
s, k1, k2 = legalny()
s.mapuj(s.baza, VA_MMIO, 0x46000, P | NX, posrednie=P | W)
pdpt = s.t[s.baza][(VA_MMIO >> 39) & 511] & A.MASKA_ADRESU
s.t[pdpt][(VA_MMIO >> 30) & 511] |= 1 << 40                                     # wpis TABLICY z bitem ponad MAXPHYADDR
oczekuj('F30c-wpis-tablicy-ponad-MAXPHYADDR', s.audyt(cpu=dict(CPU_OK, maxphyaddr=39)), 'FAIL', {'zle-sformatowany'})
s, k1, k2 = legalny()
s.cr3_cpu = s.baza | (1 << 40)
oczekuj('F30d-CR3-ponad-MAXPHYADDR', s.audyt(cpu=dict(CPU_OK, maxphyaddr=39)), 'FAIL',
        {'zle-sformatowany', 'korzen-niezarejestrowany'})
s, k1, k2 = legalny()
s.mapuj(s.baza, VA_MMIO, 0x1000000000, P | W | NX, posrednie=P | W)               # MMIO powyzej 4 GiB (64 GiB)
w = s.audyt()
oczekuj('F30e-MMIO-powyzej-4G-zachowane', w, 'PASS')
sprawdz(w['klasy'].get('jadro-dynamiczne', 0) >= 2, f'F30e MMIO oceniane jako mapowanie jadra {w["klasy"]}')


def swiat_duze(z_1g=True, pat_1g=False):
    s = Swiat()
    s.ram_konca = 1 << 30
    s.dostepne = bytearray(b'\xff' * ((1 << 18) // 8)) + bytearray((1 << 17) - (1 << 18) // 8)
    if z_1g:
        s.mapuj(s.baza, HHDM, 0x1000 if pat_1g else 0, P | W | NX, rozmiar=1 << 30, posrednie=P | W)
    for m in range(4):
        s.mapuj(s.baza, m << 21, m << 21, P | W | NX, rozmiar=1 << 21, posrednie=P | W)
    k = s.klon(1)
    s.mapuj(k, VA_U, DANE1, P | W | U | NX)
    return s


# F31 Page1GB: lisc 1 GiB bez obslugi = bit zarezerwowany; 2 MiB zawsze dozwolone w IA-32e (bez reguly CR4.PSE)
oczekuj('F31a-1G-bez-Page1GB', swiat_duze().audyt(shm=[], cpu=dict(CPU_OK, page1gb=False)), 'FAIL', {'zle-sformatowany'})
w = swiat_duze(z_1g=False).audyt(shm=[], cpu=dict(CPU_OK, page1gb=False, pse=False))
oczekuj('F31b-2M-bez-PSE-i-Page1GB-legalne', w, 'PASS')
sprawdz(w['klasy'] == {'tozsamosc': 8, 'uzytkownik': 1}, f'F31b klasy {w["klasy"]}')
# F32 PAT: lisc 4 KiB z bitem 7 (PAT, nie PS) i lisc 1 GiB z bitem 12 (PAT) - adres bez zmian
s, k1, k2 = legalny()
t, i = s.lisc(k1, VA_U + 0x1000); s.t[t][i] |= 0x80
w = s.audyt()
oczekuj('F32a-4K-z-PAT', w, 'PASS')
sprawdz(w['_liczone'].get(DANE1 >> 12) == 1, 'F32a: lisc 4 KiB z PAT rozliczony pod wlasciwa ramka')
w = swiat_duze(pat_1g=True).audyt(shm=[])
oczekuj('F32b-1G-z-PAT', w, 'PASS')
sprawdz(w['klasy'].get('hhdm') == 1, f'F32b HHDM 1 GiB z PAT autoryzowany {w["klasy"]}')
# F33 uprawnienia efektywne dziedziczone z KAZDEGO poziomu (W: PML4, PDPT; NX: PDPT; nadzorca pod NX w PD)
VA_P1 = 0x8000000000                                                    # PML4[1] - nowy slot dolnej polowy klonu 2
for nazwa, poziom in (('F33a-W-tylko-w-PML4', 4), ('F33b-W-tylko-w-PDPT', 3)):
    s, k1, k2 = legalny()
    s.mapuj(k2, VA_P1, KOD, P | W | U | NX, posrednie=P | W | U)
    if poziom == 4:
        s.t[k2][1] &= ~W
    else:
        s.t[s.t[k2][1] & A.MASKA_ADRESU][0] &= ~W
    oczekuj(nazwa, s.audyt(), 'PASS')
s, k1, k2 = legalny()
s.mapuj(k2, VA_P1, KOD, P | W | U | NX, posrednie=P | W | U)
oczekuj('F33ab-kontrola-W-na-wszystkich-poziomach', s.audyt(), 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej'})
s, k1, k2 = legalny()
s.mapuj(k2, VA_P1, DANE2, P | U, posrednie=P | W | U)                  # lisc wykonywalny ramki DANE2 (W w klonie 2)
s.t[s.t[k2][1] & A.MASKA_ADRESU][0] |= NX                               # NX tylko w PDPT
oczekuj('F33c-NX-tylko-w-PDPT', s.audyt(), 'PASS')
s.t[s.t[k2][1] & A.MASKA_ADRESU][0] &= ~NX
oczekuj('F33c-kontrola-bez-NX', s.audyt(), 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej'})
s, k1, k2 = legalny()
VA_K = VA_STOS + (5 << 30)
s.mapuj(s.baza, VA_K, DANE1, P, posrednie=P | W)                        # lisc NADZORCY wykonywalny ramki U RW klonu 1
pdpt = s.t[s.baza][(VA_K >> 39) & 511] & A.MASKA_ADRESU
pd = s.t[pdpt][(VA_K >> 30) & 511] & A.MASKA_ADRESU
s.t[pd][(VA_K >> 21) & 511] |= NX                                       # NX tylko w PD
oczekuj('F33d-nadzorca-pod-NX-w-PD', s.audyt(), 'PASS')
s.t[pd][(VA_K >> 21) & 511] &= ~NX
oczekuj('F33d-kontrola-bez-NX', s.audyt(), 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej', 'sprzeczne-uprawnienia'})
# F34 kontrakt wyliczenia korzeni: proces wykonywalny bez przestrzeni, na korzeniu bazy, dwa procesy na jednym korzeniu
s, k1, k2 = legalny()
s.procesy.append((3, 'GOTOWY', 0))
oczekuj('F34a-proces-zywy-bez-przestrzeni', s.audyt(), 'FAIL', {'proces-zywy-bez-przestrzeni'})
s, k1, k2 = legalny()
s.procesy.append((3, 'GOTOWY', s.baza))
oczekuj('F34b-proces-na-korzeniu-bazy', s.audyt(), 'FAIL', {'proces-na-korzeniu-bazy'})
s, k1, k2 = legalny()
s.procesy.append((3, 'ZABLOKOWANY', k2))
oczekuj('F34c-korzen-wielu-procesow', s.audyt(), 'FAIL', {'korzen-wielu-procesow'})
s, k1, k2 = legalny()
s.procesy.append((3, 'PUSTY', 0))
oczekuj('F34d-pusty-slot-bez-przestrzeni-legalny', s.audyt(), 'PASS')
# F35 rekordy nierozstrzygnietego wycofania SHM (6-S.5a-SHM + fail-stop): lisc moze nie istniec; proces niewykonywalny
VA_W = VA_SHM + 0x200000
F_W0, F_W1 = 0x47000, 0x48000


def swiat_wycofania(stan='KONCZACY', pa0=F_W0, flagi0=P | W | U | NX | SH, flaga=True):
    s, k1, k2 = legalny()
    for f in (F_W0, F_W1):
        s.wolne[f >> 15] &= ~(1 << ((f >> 12) & 7))
    s.mapuj(k2, VA_W, pa0, flagi0)                                      # strona 0: lisc pozostaly (Blad wycofania)
    s.procesy = [(1, 'GOTOWY', k1), (2, stan, k2)]                       # strona 1: lisc usuniety w wycofaniu
    s.shm += [(k2, VA_W, F_W0) + ((True,) if flaga else ()), (k2, VA_W + 0x1000, F_W1) + ((True,) if flaga else ())]
    return s


oczekuj('F35a-wycofanie-proces-konczacy', swiat_wycofania().audyt(), 'PASS')
oczekuj('F35b-wycofanie-proces-wykonywalny', swiat_wycofania('GOTOWY').audyt(), 'FAIL', {'shm-wycofanie-procesu-zywego'})
oczekuj('F35c-wycofanie-inna-ramka', swiat_wycofania(pa0=F_W1).audyt(), 'FAIL', {'shm-inna-ramka'})
oczekuj('F35d-wycofanie-lisc-bez-SHARED', swiat_wycofania(flagi0=P | W | U | NX).audyt(), 'FAIL', {'shm-flagi'})
oczekuj('F35e-kontrola-rekord-pelny-bez-liscia', swiat_wycofania(flaga=False).audyt(), 'FAIL', {'shm-brak-liscia'})
# F36 budzet pamieci (6-S.5a akceptacja): szacunek z licznikow > budzet => NIEKOMPLETNE przed zuzyciem pamieci;
# MemoryError => NIEKOMPLETNE; budzet domyslny nie zmienia wyniku stanu legalnego
s, k1, k2 = legalny()
w = s.audyt()
oczekuj('F36a-budzet-domyslny', w, 'PASS')
sprawdz(A.szacunek_pamieci(w['liscie_fizyczne'], w['tablice']) < A.BUDZET_PAMIECI_MIB << 20, 'F36a szacunek w budzecie')
w = s.audyt(budzet_pamieci_mib=(A.B_STALY >> 20) + 1)
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and 'budzet pamieci' in w['braki'][0] and not w['rodzaje'],
        f'F36b przekroczony budzet -> NIEKOMPLETNE: {w["werdykt"]} {w["braki"][:1]}')
# F36c: WSTRZYKNIETY (deterministyczny, syntetyczny) brak pamieci - podklasa MemoryError o jawnej nazwie, aby wynik
# asercji nie byl mylony z rzeczywistym wyczerpaniem pamieci (runner klasyfikuje tekst 'MemoryError' jako limit zasobow)
class WstrzyknietyBrakPamieci(MemoryError):
    pass


stara = A.rozlicz_przedzialy
A.rozlicz_przedzialy = lambda p: (_ for _ in ()).throw(WstrzyknietyBrakPamieci())
try:
    w = s.audyt()
except BaseException as e:  # noqa: BLE001 - wyjatek poza audytorem = jawna porazka asercji (nie przerwanie fikstur)
    w = {'werdykt': f'wyjatek-poza-audytorem {type(e).__name__}', 'braki': []}
finally:
    A.rozlicz_przedzialy = stara
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and 'brak pamieci' in (w['braki'] or [''])[0],
        f'F36c wstrzykniety brak pamieci -> NIEKOMPLETNE: {w["werdykt"]} braki={len(w["braki"])}')
# 6-S.5a-AUD (odwrocenie F36d po przeprojektowaniu pamieci): granice strukturalne MIESZCZA sie w budzecie, wiec
# budzet nie odrzuca juz stanow w granicach (KVM-2: K1, K2, K4-K6 NIEKOMPLETNE z budzetu); budzet nadal dziala (F36b)
sprawdz(A.szacunek_pamieci(A.MAKS_LISCI + A.MAKS_KONTEKSTOW, A.MAKS_TABLIC) <= A.BUDZET_PAMIECI_MIB << 20,
        'F36d granice strukturalne (liscie + konteksty, tablice) mieszcza sie w budzecie 640 MiB')
# ================================================================ 6-S.5a-AUD: autoryzacja HHDM, przedzialy, konteksty
FB = 0x1F0000                       # framebuffer (MMIO) wewnatrz zakresu RAM fikstury - musi byc wylaczony z HHDM


def A_zer(mapa, f):
    mapa[f >> 3] &= ~(1 << (f & 7))


def z_fb(s, wylaczony_przez_jadro=True):
    s.kontrakt.append({'poczatek': FB, 'dlugosc': 0x1000, 'rodzaj': 5, 'flagi': 1})
    if wylaczony_przez_jadro:
        s.hhdm_wylaczenia = list(s.mmio) + [(FB, FB + 0x1000)]
    A_zer(s.dostepne, FB >> 12)
    A_zer(s.wolne, FB >> 12)


def powody(w):
    return sorted({n.get('powod') for n in w['naruszenia'] if n['rodzaj'] == 'hhdm-nieautoryzowany'})


# G1 (defekt KVM-2): HHDM nad RAM STALE ZAREZERWOWANYM (niski 1 MiB, podklad obrazu, struktury BRB) - bit dostepnosci
# wyzerowany, ale ramki naleza do pokrycia HHDM -> autoryzowane (stary audytor: hhdm-nieautoryzowany)
s, k1, k2 = legalny()
for f in list(range(0, 256)) + [0x45000 >> 12, 0x1E0, 0x1E1]:
    A_zer(s.dostepne, f)
    A_zer(s.wolne, f)
s.kontrakt.append({'poczatek': 0x1E0000, 'dlugosc': 0x2000, 'rodzaj': 6, 'flagi': 0})   # struktury BRB
w = s.audyt()
oczekuj('G1-HHDM-nad-RAM-stale-zarezerwowanym', w, 'PASS')
sprawdz(w['klasy'].get('hhdm') == RAM_RAMEK and w['klasy'].get('nieautoryzowany') is None, f'G1 klasy {w["klasy"]}')
kat = w['kategorie_pamieci']
sprawdz(kat.get('ram') == 512 and kat.get('niska_pamiec_ram') == 256 and kat.get('obraz_podklad') == 1 and
        kat.get('struktury_brb_odzyskiwalne') == 2 and kat.get('ram_stale_zarezerwowany') == 258 and
        kat.get('hhdm_autoryzowane') == 512 and kat.get('mmio') == 2, f'G1 kategorie {kat}')
# G1b: ta sama sytuacja w modelu starego audytora (mapa dostepnosci jako autorytet) bylaby FAIL - kontrola, ze fikstura
# rozroznia: jedyna roznica wzgledem G1 to brak niezaleznego modelu => NIEKOMPLETNE (nie PASS i nie FAIL)
oczekuj('G1b-bez-modelu-HHDM', s.audyt(rozruch=None), 'NIEKOMPLETNE')
# G2: lisc HHDM nad WYLACZENIEM (framebuffer w kontrakcie + wylaczenie jadra) -> nieautoryzowany (powod: wylaczenie)
s, k1, k2 = legalny()
z_fb(s)
w = s.audyt()
oczekuj('G2-HHDM-nad-wylaczeniem', w, 'FAIL', {'hhdm-nieautoryzowany'})
sprawdz(powody(w) == ['wylaczenie'] and w['rodzaje']['hhdm-nieautoryzowany'] == 1, f'G2 powody {powody(w)}')
# G2b: wylaczenie znane TYLKO niezaleznie (jadro go nie deklaruje) -> lisc nieautoryzowany + brak wylaczenia
s, k1, k2 = legalny()
z_fb(s, wylaczony_przez_jadro=False)
oczekuj('G2b-wylaczenie-tylko-niezalezne', s.audyt(), 'FAIL', {'hhdm-nieautoryzowany', 'hhdm-brak-wylaczenia'})
# G2c: wylaczenie znane TYLKO z twierdzenia jadra (kontrakt go nie ma) -> lisc nadal nieautoryzowany (suma wylaczen)
s, k1, k2 = legalny()
s.hhdm_wylaczenia = list(s.mmio) + [(FB, FB + 0x1000)]
A_zer(s.dostepne, FB >> 12); A_zer(s.wolne, FB >> 12)
oczekuj('G2c-wylaczenie-tylko-jadra', s.audyt(), 'FAIL', {'hhdm-nieautoryzowany'})
# G3: dziura w pokryciu (mapa programu rozruchowego: ramka 0x100000 zarezerwowana przez firmware)
s, k1, k2 = legalny()
s.mapa_pamieci = [(0, 0x100000, 1), (0x100000, 0x1000, 2), (0x101000, (RAM_RAMEK << 12) - 0x101000, 1)]
s.hhdm_zakresy = [(0, 0x100000), (0x101000, RAM_RAMEK << 12), (0x45000, 0x46000)]
A_zer(s.dostepne, 0x100); A_zer(s.wolne, 0x100)
w = s.audyt()
oczekuj('G3-HHDM-nad-dziura-pokrycia', w, 'FAIL', {'hhdm-nieautoryzowany'})
sprawdz(powody(w) == ['poza-pokryciem'], f'G3 powody {powody(w)}')
sprawdz(w['kategorie_pamieci'].get('firmware_i_zarezerwowane_mapy') == 1, f'G3 kategorie {w["kategorie_pamieci"]}')
# G3b: jadro twierdzi, ze dziura JEST pokryta (zaufanie do jadra) -> pokrycie bez podstawy + lisc nadal nieautoryzowany
s.hhdm_zakresy = None
oczekuj('G3b-jadro-pokrywa-dziure', s.audyt(), 'FAIL', {'hhdm-nieautoryzowany', 'hhdm-pokrycie-bez-podstawy'})
# G4: pokrycie jadra szersze od niezaleznego (bez lisci w nadmiarze) -> tylko rozbieznosc kontraktu
s, k1, k2 = legalny()
s.hhdm_zakresy = [(0, 2 * (RAM_RAMEK << 12))]
oczekuj('G4-pokrycie-jadra-bez-podstawy', s.audyt(), 'FAIL', {'hhdm-pokrycie-bez-podstawy'})
# G4b: pokrycie jadra WEZSZE (zachowawcze) - nie jest naruszeniem, ale lisc poza nim nie jest autoryzowany
s, k1, k2 = legalny()
s.hhdm_zakresy = [(0, (RAM_RAMEK << 12) - 0x1000)]
A_zer(s.wolne, RAM_RAMEK - 1)
w = s.audyt()
oczekuj('G4b-pokrycie-jadra-wezsze', w, 'FAIL', {'hhdm-nieautoryzowany'})
sprawdz(w['model_hhdm']['niedobor_jadra'] == [[hex((RAM_RAMEK << 12) - 0x1000), hex(RAM_RAMEK << 12)]],
        f'G4b niedobor {w["model_hhdm"].get("niedobor_jadra")}')
# G5: brak danych modelu -> NIEKOMPLETNE (nigdy PASS); przepelnienie zakresow jadra -> NIEKOMPLETNE
s, k1, k2 = legalny()
for nazwa, zm in (('G5a-brak-kontraktu-niezaleznego', {'rozruch': None}), ('G5b-brak-twierdzenia-jadra', {'hhdm': None}),
                  ('G5c-przepelnienie-zakresow', {'hhdm': {'zakresy': [(0, RAM_RAMEK << 12)], 'wylaczenia': [],
                                                           'przepelnione': True}}),
                  ('G5d-znieksztalcona-mapa', {'rozruch': {'mapa_pamieci': [(0, 1)], 'kontrakt': [], 'mmio': []}}),
                  ('G5e-brak-MMIO', {'rozruch': {'mapa_pamieci': [(0, RAM_RAMEK << 12, 1)], 'kontrakt': []}})):
    w = s.audyt(**zm)
    sprawdz(w['werdykt'] == 'NIEKOMPLETNE', f'{nazwa}: {w["werdykt"]} {w["braki"]}')
w = s.audyt(rozruch={'mapa_pamieci': [(0, RAM_RAMEK << 12, 1)], 'kontrakt': [], 'mmio': list(s.mmio)})
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('podkladu obrazu' in b for b in w['braki']), f'G5f brak podkladu obrazu {w["braki"]}')
# G5g: zakres jadra niewyrownany -> naruszenie formatu (zachowawczo zaokraglony do wewnatrz)
s, k1, k2 = legalny()
s.hhdm_zakresy = [(0, (RAM_RAMEK << 12) - 0x800), (0x45000, 0x46000)]
A_zer(s.wolne, RAM_RAMEK - 1)
oczekuj('G5g-zakres-jadra-niewyrownany', s.audyt(), 'FAIL', {'hhdm-zakres-znieksztalcony', 'hhdm-nieautoryzowany'})


# G6: duze liscie HHDM - CALY przedzial, nie pierwsza ramka (RAM 4 MiB, dwa liscie 2 MiB, wolne=0 dla izolacji)
def swiat_2m():
    s = Swiat()
    s.ram_konca = 4 << 20
    s.dostepne = bytearray(b'\xff' * (1024 // 8)) + bytearray((1 << 17) - 1024 // 8)
    s.kontrakt = [{'poczatek': 0x45000, 'dlugosc': 0x1000, 'rodzaj': 1, 'flagi': 0}]
    for m in range(2):
        s.mapuj(s.baza, HHDM + (m << 21), m << 21, P | W | NX, rozmiar=1 << 21, posrednie=P | W)
    return s


s = swiat_2m()
oczekuj('G6a-2M-HHDM-legalne', s.audyt(korzenie=[], liczba_rejestru=0, procesy=[], shm=[]), 'PASS')
s = swiat_2m()
for f in range(0x200, 0x3FF):                        # stale rezerwacje wewnatrz liscia: nadal autoryzowane
    A_zer(s.dostepne, f)
oczekuj('G6b-2M-nad-rezerwacjami', s.audyt(korzenie=[], liczba_rejestru=0, procesy=[], shm=[]), 'PASS')
s = swiat_2m()
s.kontrakt.append({'poczatek': 0x3FF000, 'dlugosc': 0x1000, 'rodzaj': 5, 'flagi': 1})   # OSTATNIA ramka drugiego liscia
s.hhdm_wylaczenia = list(s.mmio) + [(0x3FF000, 0x400000)]
w = s.audyt(korzenie=[], liczba_rejestru=0, procesy=[], shm=[])
oczekuj('G6c-2M-wylaczenie-w-ostatniej-ramce', w, 'FAIL', {'hhdm-nieautoryzowany'})
sprawdz(powody(w) == ['wylaczenie'] and w['_liczone'].get(0x200) == 1 and w['_liczone'].get(0x3FF) == 1,
        f'G6c: caly lisc 2 MiB nieautoryzowany i liczony przedzialem {powody(w)}')
s = swiat_2m()
s.mapa_pamieci = [(0, 0x3FF000, 1)]                  # dziura w ostatniej ramce (RAM konczy sie wczesniej)
s.hhdm_zakresy = [(0, 0x3FF000)]
w = s.audyt(korzenie=[], liczba_rejestru=0, procesy=[], shm=[])
oczekuj('G6d-2M-dziura-w-ostatniej-ramce', w, 'FAIL', {'hhdm-nieautoryzowany'})
sprawdz(powody(w) == ['poza-pokryciem'], f'G6d powody {powody(w)}')
s = swiat_2m()
s.kontrakt.append({'poczatek': 0x200800, 'dlugosc': 0x10, 'rodzaj': 5, 'flagi': 1})     # wylaczenie niewyrownane (MMIO)
s.hhdm_wylaczenia = list(s.mmio) + [(0x200000, 0x201000)]
oczekuj('G6e-wylaczenie-niewyrownane-w-pierwszej-ramce', s.audyt(korzenie=[], liczba_rejestru=0, procesy=[], shm=[]),
        'FAIL', {'hhdm-nieautoryzowany'})
# G6f: lisc 1 GiB HHDM w RAM 1 GiB z wylaczeniem w srodku
s = swiat_duze()
s.kontrakt.append({'poczatek': 0x20000000, 'dlugosc': 0x1000, 'rodzaj': 5, 'flagi': 1})
s.hhdm_wylaczenia = list(s.mmio) + [(0x20000000, 0x20001000)]
# lisc nieautoryzowany jest liczony, wiec tablice stron fikstury (64 MiB, pod lisciem 1 GiB) maja alias niebezposredni
oczekuj('G6f-1G-HHDM-z-wylaczeniem-w-srodku', s.audyt(shm=[]), 'FAIL', {'hhdm-nieautoryzowany',
                                                                         'tablica-z-aliasem-niebezposrednim'})
# G7: autoryzowany lisc HHDM 2 MiB ZAPISYWALNY nad zapieczetowana ramka kodu -> alias (mapowania bezposrednie NIE sa
# zwolnione z kontroli uprawnien)
s, k1, k2 = legalny()
pdpt = s.t[s.baza][256] & A.MASKA_ADRESU
pd = s.t[pdpt][0] & A.MASKA_ADRESU
s.t[pd][0] = 0 | P | W | NX | PS                     # HHDM [0, 2 MiB) jednym lisciem 2 MiB RW (zastepuje PT)
oczekuj('G7-HHDM-2M-RW-nad-kodem', s.audyt(), 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej'})
# G8: tablice stron w RAM pod lisciem HHDM 2 MiB (bezposredni) - legalne; pod lisciem jadra 2 MiB - alias tablicy
s = Swiat()
s.nastepna = 0x60000
s.mapuj(s.baza, HHDM, 0, P | W | NX, rozmiar=1 << 21, posrednie=P | W)
k = s.klon(1)
s.mapuj(k, VA_U, DANE1, P | W | U | NX)
oczekuj('G8a-tablice-pod-HHDM-2M', s.audyt(shm=[]), 'PASS')
s.mapuj(s.baza, VA_STOS + (1 << 30), 0, P | W | NX, rozmiar=1 << 21, posrednie=P | W)
w = s.audyt(shm=[])
sprawdz('tablica-z-aliasem-niebezposrednim' in rodzaje(w) and w['werdykt'] == 'FAIL', f'G8b tablice pod lisciem jadra {w["rodzaje"]}')


# G9: konteksty - ten sam fizyczny lisc przez dwa wpisy PML4 klonu z ROZNYMI uprawnieniami posrednimi
F_K = 0x49000


def swiat_kontekstow(pml4_a, pml4_b):
    s, k1, k2 = legalny()
    A_zer(s.wolne, F_K >> 12)
    pdpt = s.nowa()
    pd = s.nowa()
    pt = s.nowa()
    s.t[pdpt][0] = pd | P | W | U
    s.t[pd][0] = pt | P | W | U
    s.t[pt][0] = F_K | P | W | U                       # lisc: RW, U, bez NX
    s.t[k2][2] = pdpt | pml4_a
    s.t[k2][3] = pdpt | pml4_b
    return s


s = swiat_kontekstow(P | W | U | NX, P | W | U | NX)
w = s.audyt()
oczekuj('G9a-dwa-konteksty-zgodne', w, 'PASS')
sprawdz(w['konteksty_dodatkowe'] == 1 and w['_liczone'].get(F_K >> 12) == 1 and w['liscie_fizyczne'] + 0 > 0,
        f'G9a: lisc liczony RAZ, kontekst dodatkowy 1: konteksty={w["konteksty_dodatkowe"]} liczone={w["_liczone"].get(F_K >> 12)}')
w0 = legalny()[0].audyt()
sprawdz(w['wpisy_liczone_logicznie'] - w0['wpisy_liczone_logicznie'] == 2 and w['wpisy_liczone'] - w0['wpisy_liczone'] == 1,
        f'G9a: logicznie 2 (dwa VA), fizycznie 1')
s = swiat_kontekstow(P | U, P | W | U | NX)          # kontekst A: RO + wykonywalny; kontekst B: RW + NX
oczekuj('G9b-konteksty-X-i-W', s.audyt(), 'FAIL', {'alias-zapisywalny-ramki-wykonywalnej'})
s = swiat_kontekstow(P | W | U | NX, P | W | NX)     # kontekst B: nadzorca (U wyzerowane w PML4) -> klasa jadra w klonie
w = s.audyt()
oczekuj('G9c-kontekst-nadzorcy-w-klonie', w, 'PASS')
sprawdz(w['klasy_kontekstow_dodatkowych'] == {'jadro-dynamiczne': 1}, f'G9c klasy kontekstow {w["klasy_kontekstow_dodatkowych"]}')
s = swiat_kontekstow(P | W | U | NX, P | W | U | NX)
sprawdz(s.audyt(budzet_pamieci_mib=(A.B_STALY >> 20) + 1)['werdykt'] == 'NIEKOMPLETNE', 'G9d budzet z kontekstami')


# G10: model odniesienia (prosta implementacja per ramka) vs audytor - losowe male swiaty HHDM (powtarzalne ziarno)
import random as _random


def autoryzacja_odniesienia(lisc_pa, rozm, ram, obraz, wyl_n, zakr_j, wyl_j):
    """Kazda ramka liscia: (RAM z mapy, pelne strony < 4 GiB, albo podklad obrazu) i w zakresach jadra i poza
    wylaczeniami (niezaleznymi i jadra)."""
    for f in range(lisc_pa >> 12, (lisc_pa + rozm) >> 12):
        b = f << 12
        w_ram = any(-(-a // 4096) * 4096 <= b and b + 4096 <= ((a + d) & ~0xFFF) for a, d in ram) or \
            any(o <= b < k for o, k in obraz)
        w_j = any(o <= b < k for o, k in zakr_j)
        wyl = any(o <= b < k for o, k in wyl_n + wyl_j)
        if not (w_ram and w_j) or wyl:
            return False
    return True


rnd = _random.Random(0x6A5D)
zgodne = 0
for proba in range(60):
    s = Swiat()
    s.ram_konca = 4 << 20
    ram = []
    a = 0
    while a < (4 << 20):
        d = rnd.choice((0x800, 0x1000, 0x3000, 0x10000, 0x80000, 0x200000))
        if rnd.random() < 0.8:
            ram.append((a + rnd.choice((0, 0, 0x400)), d))
        a += d + rnd.choice((0, 0, 0x1000))
    s.mapa_pamieci = [(p, d, 1) for p, d in ram]
    wyl_n = [(x, x + 0x1000) for x in rnd.sample(range(0, 4 << 20, 0x1000), 3)]
    s.kontrakt = [{'poczatek': 0x45000, 'dlugosc': 0x1000, 'rodzaj': 1, 'flagi': 0}] + \
        [{'poczatek': o, 'dlugosc': k - o, 'rodzaj': 5, 'flagi': 1} for o, k in wyl_n]
    zakr_j = [(0, 4 << 20)] if rnd.random() < 0.5 else [(0, rnd.choice((2 << 20, 3 << 20)))]
    wyl_j = list(s.mmio) + (wyl_n if rnd.random() < 0.7 else wyl_n[:1])
    s.hhdm_zakresy, s.hhdm_wylaczenia = zakr_j, wyl_j
    liscie = []
    for m in range(2):
        if rnd.random() < 0.5:
            s.mapuj(s.baza, HHDM + (m << 21), m << 21, P | W | NX, rozmiar=1 << 21, posrednie=P | W)
            liscie.append(((m << 21), 1 << 21))
        else:
            for f in rnd.sample(range(512), 20):
                pa = (m << 21) + (f << 12)
                s.mapuj(s.baza, HHDM + pa, pa, P | W | NX, posrednie=P | W)
                liscie.append((pa, 0x1000))
    s.dostepne = bytearray(1 << 17)
    s.wolne = bytearray(1 << 17)
    w = s.audyt(korzenie=[], liczba_rejestru=0, procesy=[], shm=[])
    ocz = sum(1 for pa, rz in liscie if not autoryzacja_odniesienia(pa, rz, ram, [(0x45000, 0x46000)], wyl_n, zakr_j, wyl_j))
    jest = w['rodzaje'].get('hhdm-nieautoryzowany', 0)
    if ocz == jest and w['klasy'].get('hhdm', 0) == len(liscie) - ocz:
        zgodne += 1
    else:
        print(f'G10 proba {proba}: odniesienie {ocz} audytor {jest} klasy {w["klasy"]}')
sprawdz(zgodne == 60, f'G10 model odniesienia per ramka zgodny w {zgodne}/60 losowych swiatach')
# G11: zbiory przedzialow vs zbiory ramek (odniesienie) - suma, przeciecie, roznica, zawiera
for proba in range(200):
    def losowe():
        return [(o << 12, (o + rnd.randint(1, 6)) << 12) for o in rnd.sample(range(64), rnd.randint(0, 6))]
    x, y = losowe(), losowe()
    X, Y = A.Przedzialy(x), A.Przedzialy(y)
    fx = {f for o, k in x for f in range(o >> 12, k >> 12)}
    fy = {f for o, k in y for f in range(o >> 12, k >> 12)}
    ramy = lambda Z: {f for o, k in Z.pary() for f in range(o >> 12, k >> 12)}
    o, k = sorted(rnd.sample(range(70), 2))
    ok_ = (ramy(X.suma(Y)) == fx | fy and ramy(X.przeciecie(Y)) == fx & fy and ramy(X.roznica(Y)) == fx - fy and
           X.zawiera(o << 12, k << 12) == all(f in fx for f in range(o, k)) and
           X.przecina(o << 12, k << 12) == any(f in fx for f in range(o, k)))
    if not ok_:
        sprawdz(False, f'G11 przedzialy {x} {y} [{o},{k})')
        break
else:
    sprawdz(True, 'G11')
# G9e: limit kontekstow dodatkowych (granica strukturalna) -> NIEKOMPLETNE
stara = A.MAKS_KONTEKSTOW
A.MAKS_KONTEKSTOW = 0
try:
    w = swiat_kontekstow(P | W | U | NX, P | W | U | NX).audyt()
finally:
    A.MAKS_KONTEKSTOW = stara
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and 'konteksty dodatkowe' in w['braki'][0], f'G9e limit kontekstow {w["braki"][:1]}')
# G13: podklad obrazu POZA RAM mapy (wpis zarezerwowany) - pokrycie HHDM z kontraktu obrazu, nie z mapy RAM
s, k1, k2 = legalny()
s.mapa_pamieci = [(0, 0x45000, 1), (0x45000, 0x1000, 2), (0x46000, (RAM_RAMEK << 12) - 0x46000, 1)]
oczekuj('G13-obraz-poza-RAM-mapy', s.audyt(), 'PASS')
# G14: budzet bliski szacunkowi bazy - wynik identyczny z domyslnym (zadnego korzenia nie pomija sie pod presja)
s, k1, k2 = legalny()
w0 = s.audyt()
w = s.audyt(budzet_pamieci_mib=(A.B_STALY >> 20) + 2)
sprawdz(w['werdykt'] == w0['werdykt'] == 'PASS' and w['korzenie'] == 3 and w['liscie_fizyczne'] == w0['liscie_fizyczne'] and
        w['liscie_logiczne'] == w0['liscie_logiczne'], f'G14 budzet bliski: {w["werdykt"]} {w["liscie_fizyczne"]}/{w0["liscie_fizyczne"]}')
# G15: MMIO wewnatrz pokrycia RAM (niezalezne zrodlo MMIO), jadro nie deklaruje wylaczenia, lisc HHDM istnieje
s, k1, k2 = legalny()
s.mmio = list(s.mmio) + [(0x1F8000, 0x1F9000)]
s.hhdm_wylaczenia = [(A.LAPIC_MMIO_ARCH, A.LAPIC_MMIO_ARCH + 0x1000), (A.IOAPIC_MMIO_ARCH, A.IOAPIC_MMIO_ARCH + 0x1000)]
A_zer(s.dostepne, 0x1F8); A_zer(s.wolne, 0x1F8)
oczekuj('G15-MMIO-w-RAM-bez-wylaczenia-jadra', s.audyt(), 'FAIL', {'hhdm-nieautoryzowany', 'hhdm-brak-wylaczenia'})
# G16: kontekst dodatkowy oceniany Z WLASNYM korzeniem - poddrzewo klonu 2 (slot PML4 1: lisc U i lisc SHM z rekordem)
# podpiete takze w bazie (baza przechodzona pierwsza -> pierwsza wizyta z bazy, kontekst dodatkowy z klonu 2)
s, k1, k2 = legalny()
VA_S1 = 0x8000000000
F_S1 = 0x4A000
A_zer(s.wolne, F_S1 >> 12)
s.mapuj(k2, VA_S1, DANE2, P | W | U | NX, posrednie=P | W | U)
s.mapuj(k2, VA_S1 + 0x1000, F_S1, P | W | U | NX | SH, posrednie=P | W | U)
s.shm.append((k2, VA_S1 + 0x1000, F_S1))
s.t[s.baza][1] = s.t[k2][1]
w = s.audyt()
oczekuj('G16-kontekst-z-wlasnym-korzeniem', w, 'FAIL', {'wspoldzielona-struktura-prywatna', 'lisc-U-w-bazie',
                                                         'shm-lisc-bez-rekordu'})
sprawdz(w['konteksty_dodatkowe'] == 2 and w['rodzaje'].get('lisc-U-w-bazie') == 2 and w['rodzaje'].get('shm-lisc-bez-rekordu') == 1,
        f'G16 konteksty={w["konteksty_dodatkowe"]} {w["rodzaje"]}')
# G12: segmenty obrazu poza podkladem z kontraktu
s, k1, k2 = legalny()
s.kontrakt = [{'poczatek': 0x46000, 'dlugosc': 0x1000, 'rodzaj': 1, 'flagi': 0}]
s.hhdm_zakresy = [(0, RAM_RAMEK << 12)]
oczekuj('G12-obraz-poza-podkladem', s.audyt(), 'FAIL', {'obraz-poza-podkladem'})
# Fikstury nie sa modyfikowane przez audytor
s, k1, k2 = legalny()
kop = copy.deepcopy(s.t)
s.audyt()
sprawdz(kop == s.t, 'audytor tylko czyta')

print(f'[6S5A-AUDYTOR] fikstury ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
