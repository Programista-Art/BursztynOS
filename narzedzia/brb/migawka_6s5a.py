#!/usr/bin/env python3
"""Faza 6-S.5a-AUD: migawka offline stanu goscia (zbierana przy ZATRZYMANEJ maszynie) i ponowny audyt bez QMP.

Format katalogu migawki (wersja 1; deterministyczny; tylko JSON i surowe bajty - bez pickle, bez wykonywania kodu):
  manifest.json      {'format': FORMAT, 'wersja': 1, 'pliki': {nazwa: {'sha256', 'dlugosc'}}, 'zrodla': {...}}
                     zrodla: per zrodlo danych {'kompletne': bool, 'blad': str|None, 'adres': int|None, 'dlugosc': int}
  metadane.json      rejestry CPU (RIP, RFLAGS/IF, CS, CR0, CR3, CR4, EFER, GDTR, IDTR, TR), metadane CPU audytora,
                     uklad struktur jadra (z ELF), segmenty obrazu (z ELF), rekordy SHM (twierdzenia) + kompletnosc,
                     tozsamosci artefaktow (ELF, ISO, uklad, narzedzia), znacznik punktu kontrolnego
  ramki-indeks.json  posortowana lista PA ramek tablic stron (kazda dokladnie raz)
  ramki.bin          ramki 4 KiB w kolejnosci indeksu
  obszar-<nazwa>.bin surowe bajty zmiennych jadra / pamieci fizycznej (mapy PMM, rejestr VMM, tablica procesow,
                     zakresy i wylaczenia HHDM, kontrakt rozruchu, mapa pamieci MB2, TSS, GDT, IDT, stosy awaryjne)
Kazdy plik ma SHA-256 i dlugosc w manifeście; wczytanie sprawdza schemat, sumy, dlugosci, wyrownanie i unikalnosc PA,
spojnosc indeksu z ramkami i limity rozmiaru. Odrzucenie migawki = NIEKOMPLETNE (nigdy PASS). Brak ramki potrzebnej
audytorowi = BrakDanych => NIEKOMPLETNE. Zrodlo oznaczone jako niekompletne => NIEKOMPLETNE.

Ten sam kod (wej_z_migawki) buduje wejscie audytora dla sciezki "zywej" (migawka w pamieci, czytnik zrodla) i offline
(migawka z dysku) - rownowaznosc werdyktow jest sprawdzana w testy/test_migawka_6s5a.py.

6-S.5a-AUD-R (format v2; v1 czytany wylacznie w trybie syntetycznym):
  - TRYBY: 'syntetyczny' (fikstury hosta; PASS nigdy nie jest akceptacja natywna) i 'natywny' (wymaga niezaleznie
    dostarczonego kontraktu tozsamosci - kontrakt_tozsamosci_kvm3; tozsamosci zapisane w migawce NIE sa wzorcem);
  - ZESTAW OBOWIAZKOWYCH ZRODEL zalezy od trybu i jest zdefiniowany TUTAJ (nie w manifescie): usuniecie wpisu zrodla
    z manifestu = brak zrodla => NIEKOMPLETNE (BRAK DOWODU NIE JEST ZEREM);
  - schematy i DLUGOSCI obszarow wyliczane z ukladu (DWARF) - niezgodnosc = odrzucenie;
  - limity: rozmiar manifestu sprawdzany PRZED odczytem, liczba plikow i SUMA zadeklarowanych dlugosci (budzet
    wejscia zbiorczego) sprawdzane przed odczytem danych; ramki jako widoki (bez kopii);
  - surowe rekordy (natywnie): obiekty SHM, wskazniki i tablice mapowan SHM (w tym rekordy wycofywane), tablice ramek
    obiektow SHM, generacje SHM i procesow, metadane strefy kodu (stan + licznik odwolan), MBI + RSDP/XSDT/MADT (MMIO
    z tablic firmware, nie ze stalych architektonicznych), bufor zdarzen diagnostycznych (artefakt diagnostyczny);
    rekordy SHM dla audytora sa REKONSTRUOWANE z surowych struktur; twierdzenia (dodatki['shm']) sa tylko porownywane;
  - sprzecznosci miedzy surowymi rekordami (licznik mapowan obiektu, generacje, stan ramek kodu vs liscie U+X,
    wolne poza domena dostepnosci) => NIEKOMPLETNE (konflikt), lisc U+X na ramce niezapieczetowanej => FAIL.
GRANICA ZAUFANIA: SHA-256 w manifescie potwierdza spojnosc plikow z manifestem; kontrakt tozsamosci potwierdza zgodnosc
z ZNANYM wzorcem dostarczonym poza migawka. Zadne z nich nie dowodzi autentycznosci wobec strony zdolnej podmienic
jednoczesnie dane i wzorzec (brak podpisu, brak zaufanego zrodla czasu) - to wymaga kontroli dostepu do katalogow dowodow.
"""
import hashlib
import json
import os
import pathlib
import re
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import audyt_tablic as A  # noqa: E402

FORMAT = 'bursztyn-migawka-6s5a'
WERSJA = 2
WERSJE_OBSLUGIWANE = (1, 2)
STRONA = 4096
MAKS_RAMEK = 2 * A.MAKS_TABLIC + 2 * (A.MAKS_KORZENI + 1)     # tablice osiagalne + korzenie spoza rejestru
MAKS_PLIK = 64 << 20
MAKS_JSON = 32 << 20
MAKS_MANIFEST = 1 << 20                 # sprawdzane przez stat() PRZED odczytem
MAKS_PLIKOW = 160
MAKS_WEJSCIA = 96 << 20                 # suma zadeklarowanych dlugosci (34 MiB ramek + obszary + metadane z zapasem)
TRYBY = ('syntetyczny', 'natywny')
WYMAGANE_AUDYTOR = ('rejestry', 'tablice', 'pmm-wolne', 'pmm-dostepne', 'rejestr-vmm', 'procesy', 'hhdm-zakresy',
                    'hhdm-wylaczenia', 'hhdm-liczby', 'kontrakt', 'mapa-mb2', 'shm', 'segmenty-obrazu', 'mmio')
WYMAGANE_NATYWNE = WYMAGANE_AUDYTOR + ('cpu', 'proc-generacje', 'tss', 'gdt', 'idt', 'stosy-awaryjne', 'shm-obiekty',
                                       'shm-wskazniki', 'shm-generacje', 'shm-zajete', 'shm-mapowania', 'shm-fizyczne',
                                       'ramki-kodu', 'mbi', 'acpi-sdt', 'acpi-madt')
WYMAGANE_DIAG = ('diag-zdarzenia',)
WYMAGANE_DIAG4 = ('diag-zdarzenia', 'diag-magazyn')   # 6-S.5a-KVM3-V4: deskryptor + magazyn poza obrazem
# 6-S.5a-KVM3-V6 (format 5): + deskryptor bufora fikstury (128 ramek PMM) i SUROWE dowody stanu produkcyjnego
# ('stan-v6' = konkatenacja symboli ukladu stan_v6 w porzadku kluczy; dlugosc z ELF). Brak = NIEKOMPLETNE.
WYMAGANE_DIAG5 = ('diag-zdarzenia', 'diag-magazyn', 'diag-obraz', 'stan-v6')
FORMATY_MAGAZYNU = (4, 5)
# 6-S.5a-KVM3-V4: przesuniecia deskryptora odczytywane z UKLADU (DWARF), nie z deklaracji goscia; stale semantyczne:
ALOKACJA_GOTOWY_V4 = 1
WYMAGANE_ATRYBUCJA = ('rejestry', 'tablice', 'pmm-wolne', 'pmm-dostepne', 'rejestr-vmm', 'procesy', 'hhdm-zakresy',
                      'hhdm-wylaczenia', 'hhdm-liczby', 'kontrakt', 'mapa-mb2', 'mmio')
RE_OBSZAR_DYN = re.compile(r'^(shm-mapowania-p|shm-fizyczne-o)(\d{1,3})$')
RODZAJ_INFORMACJE_ROZRUCHU = 3
STAN_RAMKI_KODU = ['ZWYKLA', 'INICJALIZACJA', 'PIECZETOWANIE', 'ZAPIECZETOWANA', 'ODPIECZETOWYWANIE', 'KWARANTANNA']
STANY = ['PUSTY', 'GOTOWY', 'ZABLOKOWANY', 'ZABLOKOWANY_MYSZ', 'ZABLOKOWANY_ZDARZENIE', 'ZABLOKOWANY_KLAWIATURA', 'KONCZACY']
STANY_ZYWE = ['GOTOWY', 'ZABLOKOWANY', 'ZABLOKOWANY_MYSZ', 'ZABLOKOWANY_ZDARZENIE', 'ZABLOKOWANY_KLAWIATURA']
# KontraktV1 (jadro/mm/kontrakt_pamieci.h, static_assert offsetof): naglowek
K_OFF_MAPA_ADRES, K_OFF_MAPA_ROZMIAR, K_OFF_MAPA_FORMAT = 56, 64, 72
MAPA_MB2_TAG6 = 1
OBSZARY = ('pmm-wolne', 'pmm-dostepne', 'rejestr-vmm', 'procesy', 'hhdm-zakresy', 'hhdm-wylaczenia', 'hhdm-liczby',
           'kontrakt', 'mapa-mb2', 'tss', 'gdt', 'idt', 'stosy-awaryjne', 'proc-generacje', 'shm-obiekty', 'shm-wskazniki',
           'shm-generacje', 'shm-zajete', 'ramki-kodu', 'mbi', 'acpi-sdt', 'acpi-madt', 'diag-zdarzenia', 'diag-magazyn',
           'diag-obraz', 'stan-v6')
NAZWA_OBSZARU = re.compile(r'^[a-z0-9-]{1,40}$')


class BladMigawki(Exception):
    """Migawka odrzucona (schemat, sumy, spojnosc, limity) - wynik audytu NIEKOMPLETNE."""


def sha256(b):
    return hashlib.sha256(b).hexdigest()


def json_det(o):
    return (json.dumps(o, sort_keys=True, ensure_ascii=True, indent=1) + '\n').encode()


# ------------------------------------------------------------------ parsery surowych struktur (wspolne: zywe i offline)
def parsuj_rejestry_qemu(tekst):
    """`info registers` QEMU -> slownik (None = brak pola)."""
    def pole(n):
        m = re.search(r'\b' + n + r'=([0-9a-fA-F]+)', tekst)
        return int(m[1], 16) if m else None
    w = {k: pole(k) for k in ('RIP', 'RFL', 'CR0', 'CR2', 'CR3', 'CR4', 'EFER')}
    m = re.search(r'\bCS\s*=([0-9a-fA-F]+)', tekst)
    w['CS'] = int(m[1], 16) if m else None
    for n in ('TR', 'GDT', 'IDT'):
        m = re.search(r'\b' + n + r'\s*=\s*(?:([0-9a-fA-F]{4})\s+)?([0-9a-fA-F]{8,16})\s+([0-9a-fA-F]{8})', tekst)
        w[n] = {'selektor': int(m[1], 16) if m and m[1] else None, 'baza': int(m[2], 16), 'limit': int(m[3], 16)} if m else None
    return w


def parsuj_rejestr_vmm(b, n):
    if len(b) != 8 * n + 8:
        raise BladMigawki(f'rejestr VMM: {len(b)} B, oczekiwane {8 * n + 8}')
    return [v for v in struct.unpack_from(f'<{n}Q', b) if v], struct.unpack_from('<Q', b, 8 * n)[0]


def parsuj_procesy(b, u):
    r, n = u['proces_rozmiar'], u['maks_procesow']
    if len(b) != r * n:
        raise BladMigawki(f'tablica procesow: {len(b)} B, oczekiwane {r * n}')
    w = []
    for pid in range(n):
        stan = struct.unpack_from('<i', b, pid * r + u['off_stan'])[0]
        prz = struct.unpack_from('<Q', b, pid * r + u['off_przestrzen'])[0]
        cr3 = struct.unpack_from('<Q', b, pid * r + u['off_cr3'])[0]
        w.append({'pid': pid, 'stan': STANY[stan] if 0 <= stan < len(STANY) else f'?{stan}', 'przestrzen_va': prz,
                  'pole_cr3': cr3})
    return w


def parsuj_przedzialy(b, liczba, maks):
    if len(b) != 16 * maks or not 0 <= liczba <= maks:
        raise BladMigawki(f'zakresy HHDM: {len(b)} B / liczba {liczba} / maks {maks}')
    return [tuple(struct.unpack_from('<QQ', b, 16 * i)) for i in range(liczba)]


def parsuj_kontrakt(b, u):
    k = u['kontrakt']
    if len(b) != k['rozmiar']:
        raise BladMigawki(f'kontrakt: {len(b)} B, oczekiwane {k["rozmiar"]}')
    if struct.unpack_from('<I', b, 0)[0] != 0x4B504D42:
        raise BladMigawki('kontrakt: sygnatura != BMPK')
    n = struct.unpack_from('<I', b, k['off_liczba'])[0]
    if n > k['maks']:
        raise BladMigawki(f'kontrakt: liczba zakresow {n} > {k["maks"]}')
    off_flagi = k['z_off_zycie'] + 4
    zakresy = []
    for i in range(n):
        o = k['off_zakresy'] + i * k['zakres_rozmiar']
        zakresy.append({'poczatek': struct.unpack_from('<Q', b, o + k['z_off_poczatek'])[0],
                        'dlugosc': struct.unpack_from('<Q', b, o + k['z_off_dlugosc'])[0],
                        'rodzaj': struct.unpack_from('<I', b, o + k['z_off_rodzaj'])[0],
                        'zycie': struct.unpack_from('<I', b, o + k['z_off_zycie'])[0],
                        'flagi': struct.unpack_from('<I', b, o + off_flagi)[0]})
    return {'zakresy': zakresy, 'mapa_adres': struct.unpack_from('<Q', b, K_OFF_MAPA_ADRES)[0],
            'mapa_rozmiar': struct.unpack_from('<Q', b, K_OFF_MAPA_ROZMIAR)[0],
            'mapa_format': struct.unpack_from('<I', b, K_OFF_MAPA_FORMAT)[0]}


def parsuj_mapa_mb2(b):
    """Tag MB2 typu 6: u32 type, u32 size, u32 entry_size, u32 entry_version, wpisy {u64 base, u64 len, u32 type, u32}."""
    if len(b) < 16:
        raise BladMigawki('mapa MB2: za krotka')
    typ, rozm, rw, _ = struct.unpack_from('<IIII', b, 0)
    if typ != 6 or rozm != len(b) or rw < 24 or (rozm - 16) % rw:
        raise BladMigawki(f'mapa MB2: typ {typ} rozmiar {rozm}/{len(b)} wpis {rw}')
    return [struct.unpack_from('<QQI', b, 16 + i * rw) for i in range((rozm - 16) // rw)]


# ------------------------------------------------------------------ 6-S.5a-AUD-R: surowe struktury firmware i jadra
def _suma_ok(b):
    return sum(b) & 0xFF == 0


def parsuj_mbi(b):
    """Multiboot2 information: u32 total_size, u32 reserved, tagi wyrownane do 8 (u32 typ, u32 rozmiar), koniec = typ 0.
    Zwraca {typ: [bajty tagu]}."""
    if len(b) < 16:
        raise BladMigawki('MBI: za krotkie')
    calk = struct.unpack_from('<I', b, 0)[0]
    if calk != len(b) or calk > 1 << 20:
        raise BladMigawki(f'MBI: total_size {calk} != {len(b)}')
    tagi, o = {}, 8
    while True:
        if o + 8 > calk:
            raise BladMigawki('MBI: brak tagu konca')
        typ, rozm = struct.unpack_from('<II', b, o)
        if rozm < 8 or o + rozm > calk:
            raise BladMigawki(f'MBI: tag {typ} rozmiar {rozm} poza MBI')
        if typ == 0:
            if rozm != 8:
                raise BladMigawki('MBI: niepoprawny tag konca')
            return tagi
        tagi.setdefault(typ, []).append(bytes(b[o:o + rozm]))
        o += (rozm + 7) & ~7


def rsdp_z_mbi(tagi):
    """RSDP z tagu 15 (ACPI 2.0+, XSDT) albo 14 (ACPI 1.0, RSDT). Zwraca (rodzaj, adres_sdt)."""
    for typ in (15, 14):
        for t in tagi.get(typ, []):
            r = t[8:]
            if len(r) < 20 or r[:8] != b'RSD PTR ' or not _suma_ok(r[:20]):
                raise BladMigawki(f'RSDP (tag {typ}): sygnatura albo suma kontrolna')
            if typ == 15:
                if len(r) < 36 or r[15] < 2:
                    raise BladMigawki('RSDP 2.0: za krotki albo rewizja < 2')
                dl = struct.unpack_from('<I', r, 20)[0]
                if dl < 36 or dl > len(r) or not _suma_ok(r[:dl]):
                    raise BladMigawki('RSDP 2.0: suma rozszerzona')
                return 'XSDT', struct.unpack_from('<Q', r, 24)[0]
            return 'RSDT', struct.unpack_from('<I', r, 16)[0]
    raise BladMigawki('MBI: brak tagu ACPI RSDP (14/15)')


def parsuj_sdt(b, sygnatura):
    if len(b) < 36 or bytes(b[:4]) != sygnatura or struct.unpack_from('<I', b, 4)[0] != len(b) or not _suma_ok(b):
        raise BladMigawki(f'ACPI {sygnatura!r}: sygnatura/dlugosc/suma')
    return b


def wpisy_sdt(b, rodzaj):
    n = 8 if rodzaj == 'XSDT' else 4
    if (len(b) - 36) % n:
        raise BladMigawki(f'{rodzaj}: dlugosc wpisow')
    return [struct.unpack_from('<Q' if n == 8 else '<I', b, 36 + i * n)[0] for i in range((len(b) - 36) // n)]


def mmio_z_madt(b):
    """MADT ('APIC'): adres LAPIC (+ override typ 5), IOAPIC (typ 1). Zwraca liste (od, do) wyrownana do stron."""
    parsuj_sdt(b, b'APIC')
    lapic = struct.unpack_from('<I', b, 36)[0]
    ioapic, o = [], 44
    while o < len(b):
        if o + 2 > len(b) or b[o + 1] < 2 or o + b[o + 1] > len(b):
            raise BladMigawki('MADT: uszkodzony wpis')
        typ, dl = b[o], b[o + 1]
        if typ == 1:
            if dl < 12:
                raise BladMigawki('MADT: wpis IOAPIC za krotki')
            ioapic.append(struct.unpack_from('<I', b, o + 4)[0])
        elif typ == 5:
            if dl < 12:
                raise BladMigawki('MADT: wpis override LAPIC za krotki')
            lapic = struct.unpack_from('<Q', b, o + 4)[0]
        o += dl
    wyn = [(a & ~0xFFF, (a & ~0xFFF) + 0x1000) for a in [lapic] + ioapic]
    return sorted(set(wyn)), {'lapic': lapic, 'ioapic': ioapic}


def parsuj_shm_obiekty(b, us):
    r, n = us['obiekt_rozmiar'], us['obiektow_max']
    if len(b) != r * n:
        raise BladMigawki(f'obiekty SHM: {len(b)} B, oczekiwane {r * n}')
    w = []
    for i in range(n):
        o = i * r
        akt = b[o + us['so_aktywny']]
        w.append({'indeks': i, 'aktywny': akt, 'generacja': struct.unpack_from('<I', b, o + us['so_generacja'])[0],
                  'wlasciciel': struct.unpack_from('<i', b, o + us['so_wlasciciel'])[0],
                  'stron': struct.unpack_from('<I', b, o + us['so_stron'])[0],
                  'rozmiar': struct.unpack_from('<Q', b, o + us['so_rozmiar'])[0],
                  'fizyczne': struct.unpack_from('<Q', b, o + us['so_fizyczne'])[0],
                  'mapowania': struct.unpack_from('<I', b, o + us['so_mapowania'])[0]})
    return w


def parsuj_shm_mapowania(b, us):
    r, n = us['mapowanie_rozmiar'], us['mapowan_na_proces']
    if len(b) != r * n:
        raise BladMigawki(f'mapowania SHM: {len(b)} B, oczekiwane {r * n}')
    return [{'slot': i, 'aktywne': b[i * r + us['sm_aktywne']], 'handle': struct.unpack_from('<Q', b, i * r + us['sm_handle'])[0],
             'adres': struct.unpack_from('<Q', b, i * r + us['sm_adres'])[0],
             'rozmiar': struct.unpack_from('<Q', b, i * r + us['sm_rozmiar'])[0],
             'obiekt': struct.unpack_from('<I', b, i * r + us['sm_obiekt'])[0], 'wycofywane': b[i * r + us['sm_wycofywane']],
             'stron': struct.unpack_from('<I', b, i * r + us['sm_stron'])[0]} for i in range(n)]


def parsuj_ramki_kodu(b, rk):
    """RamkiKodu::Metadane -> ({pa_ramki: (stan, odwolania)}, bledy schematu)."""
    if len(b) != rk['rozmiar']:
        raise BladMigawki(f'ramki kodu: {len(b)} B, oczekiwane {rk["rozmiar"]}')
    n = struct.unpack_from('<I', b, rk['rk_off_liczba'])[0]
    if n > rk['maks_regionow']:
        raise BladMigawki(f'ramki kodu: liczba regionow {n} > {rk["maks_regionow"]}')
    ind = b[rk['rk_off_indeks']:rk['rk_off_indeks'] + rk['regionow_pa']]
    bledy, ramki = [], {}
    pa_reg = [struct.unpack_from('<Q', b, rk['rk_off_pa_regionu'] + 8 * k)[0] for k in range(n)]
    for k, pa in enumerate(pa_reg):
        if pa % (rk['ramek_w_regionie'] * STRONA) or pa // (rk['ramek_w_regionie'] * STRONA) >= rk['regionow_pa'] or \
                ind[pa // (rk['ramek_w_regionie'] * STRONA)] != k + 1:
            bledy.append(f'region {k} pa {pa:#x}: niespojny z indeksem')
            continue
        for j in range(rk['ramek_w_regionie']):
            bajt = b[rk['rk_off_ramki'] + k * rk['ramek_w_regionie'] + j]
            if bajt & 7 >= len(STAN_RAMKI_KODU):
                bledy.append(f'ramka {pa + j * STRONA:#x}: stan {bajt & 7}')
            ramki[pa + j * STRONA] = (bajt & 7, bajt >> 3)
    if sum(1 for x in ind if x) != n:
        bledy.append('indeks regionow: liczba wpisow != liczba_regionow')
    return ramki, bledy


# ------------------------------------------------------------------ zbieranie (zrodlo = atrapa albo QMP)
def zbierz_tablice(zrodlo, korzenie_pelne):
    """Wszystkie tablice osiagalne z podanych korzeni (kazda raz; wszystkie 512 wpisow kazdego PML4).
    Zwraca (ramki {pa: bytes}, bledy). Nie interpretuje uprawnien - tylko obecnosc i PS (zbiera nadmiarowo)."""
    ramki, bledy, kolejka = {}, [], [(k & A.MASKA_ADRESU, 4) for k in korzenie_pelne]
    widziane = set()
    while kolejka:
        pa, poziom = kolejka.pop()
        if (pa, poziom) in widziane:
            continue
        widziane.add((pa, poziom))
        if len(ramki) >= MAKS_RAMEK and pa not in ramki:
            bledy.append(f'limit ramek migawki {MAKS_RAMEK}')
            break
        try:
            t = list(zrodlo.tablica(pa))
        except Exception as e:  # noqa: BLE001
            bledy.append(f'tablica {pa:#x}: {e}')
            continue
        if len(t) != 512:
            bledy.append(f'tablica {pa:#x}: {len(t)} wpisow')
            continue
        ramki[pa] = struct.pack('<512Q', *t)
        if poziom == 1:
            continue
        for e in t:
            if e & 1 and not (poziom < 4 and e & A.BIT_PS):
                kolejka.append((e & A.MASKA_ADRESU, poziom - 1))
    return ramki, bledy


def zbierz_migawke(zrodlo, uklad, dodatki):
    """zrodlo: rejestry_tekst(), tablica(pa), zmienna(nazwa, n) [VA symbolu -> przez tablice bazy], fiz(pa, n).
    uklad: wynik uklad_jadra_6s5a (rozmiary, przesuniecia, symbole). dodatki: cpu (metadane audytora), segmenty,
    shm (lista rekordow albo None), shm_kompletne, artefakty, punkt, mmio_zrodlo.
    Zwraca slownik migawki w pamieci: {'meta', 'obszary': {nazwa: bytes}, 'ramki': {pa: bytes}, 'zrodla'}."""
    zrodla, obszary = {}, {}

    def obszar(nazwa, fn, adres=None):
        try:
            b = fn()
            obszary[nazwa] = b
            zrodla[nazwa] = {'kompletne': True, 'blad': None, 'adres': adres, 'dlugosc': len(b)}
        except Exception as e:  # noqa: BLE001
            zrodla[nazwa] = {'kompletne': False, 'blad': f'{type(e).__name__}: {e}', 'adres': adres, 'dlugosc': 0}
    tekst = zrodlo.rejestry_tekst()
    rej = parsuj_rejestry_qemu(tekst)
    zrodla['rejestry'] = {'kompletne': all(rej.get(k) is not None for k in ('RIP', 'RFL', 'CR0', 'CR3', 'CR4', 'EFER', 'CS')),
                          'blad': None, 'adres': None, 'dlugosc': len(tekst)}
    u, s = uklad, uklad['symbole']
    obszar('pmm-wolne', lambda: zrodlo.zmienna('mapa_bitowa', u['mapa_rozmiar']), s.get('mapa_bitowa'))
    obszar('pmm-dostepne', lambda: zrodlo.zmienna('mapa_dostepnosci', u['mapa_rozmiar']), s.get('mapa_dostepnosci'))
    obszar('rejestr-vmm', lambda: zrodlo.zmienna('g_rejestr_przestrzeni', 8 * u['vmm_maks'] + 8), s.get('g_rejestr_przestrzeni'))
    obszar('procesy', lambda: zrodlo.zmienna('tablica_procesow', u['proces_rozmiar'] * u['maks_procesow']),
           s.get('tablica_procesow'))
    obszar('hhdm-zakresy', lambda: zrodlo.zmienna('zakresy_hhdm', 16 * u['hhdm_maks_zakresow']), s.get('zakresy_hhdm'))
    obszar('hhdm-wylaczenia', lambda: zrodlo.zmienna('wylaczenia_hhdm', 16 * u['hhdm_maks_wylaczen']), s.get('wylaczenia_hhdm'))
    obszar('hhdm-liczby', lambda: zrodlo.zmienna('liczba_zakresow_hhdm', 8) + zrodlo.zmienna('liczba_wylaczen_hhdm', 8) +
           zrodlo.zmienna('zakresy_hhdm_przepelnione', 1))
    obszar('kontrakt', lambda: zrodlo.zmienna('kopia_natywna', u['kontrakt']['rozmiar']), s.get('kopia_natywna'))
    if 'kontrakt' in obszary:
        try:
            k = parsuj_kontrakt(obszary['kontrakt'], u)
            if k['mapa_format'] != MAPA_MB2_TAG6 or not 16 <= k['mapa_rozmiar'] <= 65536:
                raise BladMigawki(f'format mapy {k["mapa_format"]} rozmiar {k["mapa_rozmiar"]}')
            obszar('mapa-mb2', lambda: zrodlo.fiz(k['mapa_adres'], k['mapa_rozmiar']), k['mapa_adres'])
        except BladMigawki as e:
            zrodla['mapa-mb2'] = {'kompletne': False, 'blad': str(e), 'adres': None, 'dlugosc': 0}
    else:
        zrodla['mapa-mb2'] = {'kompletne': False, 'blad': 'brak kontraktu', 'adres': None, 'dlugosc': 0}
    obszar('tss', lambda: zrodlo.zmienna('globalny_tss', 0x68), s.get('globalny_tss'))
    obszar('idt', lambda: zrodlo.zmienna('tablica_idt', 0x1000), s.get('tablica_idt'))
    obszar('stosy-awaryjne', lambda: zrodlo.zmienna('g_stosy_awaryjne', u['stosy_awaryjne_rozmiar']), s.get('g_stosy_awaryjne'))
    if rej.get('GDT'):
        obszar('gdt', lambda: zrodlo.wirt(rej['GDT']['baza'], rej['GDT']['limit'] + 1), rej['GDT']['baza'])
    else:
        zrodla['gdt'] = {'kompletne': False, 'blad': 'brak GDTR', 'adres': None, 'dlugosc': 0}
    # korzenie do zebrania: baza (CR3), rejestr VMM (VA -> PA przez tablice bazy), pola CR3 procesow (twierdzenia)
    pelne = []
    if rej.get('CR3') is not None:
        pelne.append(rej['CR3'] & A.MASKA_ADRESU)
    bledy_k = []
    if 'rejestr-vmm' in obszary:
        try:
            wpisy, _ = parsuj_rejestr_vmm(obszary['rejestr-vmm'], u['vmm_maks'])
            for v in wpisy:
                pa = zrodlo.tlumacz(v)
                if pa is None:
                    bledy_k.append(f'wpis rejestru {v:#x} nietlumaczalny')
                else:
                    pelne.append(pa)
        except BladMigawki as e:
            bledy_k.append(str(e))
    if 'procesy' in obszary:
        for p in parsuj_procesy(obszary['procesy'], u):
            if p['pole_cr3']:
                pelne.append(p['pole_cr3'] & A.MASKA_ADRESU)
    ramki, bledy = zbierz_tablice(zrodlo, sorted(set(pelne)))
    zrodla['tablice'] = {'kompletne': not bledy and not bledy_k, 'blad': '; '.join((bledy_k + bledy)[:8]) or None,
                         'adres': None, 'dlugosc': len(ramki) * STRONA}
    tryb = dodatki.get('tryb', 'syntetyczny')
    surowe = uklad.get('wersja_ukladu') == 'kvm3-1'
    mmio, mmio_zrodlo = dodatki.get('mmio'), dodatki.get('mmio_zrodlo')
    if surowe:
        zbierz_surowe(zrodlo, uklad, obszar, obszary, zrodla)
        mmio, mmio_zrodlo, blad = None, None, None
        try:
            mmio, info = mmio_z_madt(obszary['acpi-madt']) if 'acpi-madt' in obszary else (None, None)
            mmio = [list(x) for x in mmio] if mmio is not None else None
            mmio_zrodlo = f'ACPI MADT @ {zrodla["acpi-madt"]["adres"]:#x} (RSDP z tagu MBI): {info}' if info else None
        except BladMigawki as e:
            blad = str(e)
        zrodla['mmio'] = {'kompletne': mmio is not None, 'blad': blad or (None if mmio is not None else 'brak MADT'),
                          'adres': None, 'dlugosc': len(mmio or [])}
    else:
        zrodla['mmio'] = {'kompletne': mmio is not None, 'blad': None, 'adres': None, 'dlugosc': len(mmio or [])}
    shm = dodatki.get('shm')
    if surowe:
        # rekordy SHM audytora sa rekonstruowane z surowych struktur (wej_z_migawki); twierdzenia tylko porownywane
        k = all(zrodla.get(n, {}).get('kompletne') for n in ('shm-obiekty', 'shm-wskazniki', 'shm-mapowania', 'shm-fizyczne'))
        zrodla['shm'] = {'kompletne': k, 'blad': None if k else 'surowe rekordy SHM niekompletne', 'adres': None,
                         'dlugosc': len(shm or [])}
    else:
        zrodla['shm'] = {'kompletne': shm is not None and dodatki.get('shm_kompletne') is True,
                         'blad': None if shm is not None else 'brak rekordow SHM', 'adres': None, 'dlugosc': len(shm or [])}
    zrodla['segmenty-obrazu'] = {'kompletne': bool(dodatki.get('segmenty')), 'blad': None, 'adres': None,
                                 'dlugosc': len(dodatki.get('segmenty') or [])}
    cpu = dodatki.get('cpu')
    zrodla['cpu'] = {'kompletne': isinstance(cpu, dict) and cpu.get('zweryfikowane') is True, 'blad': None, 'adres': None,
                     'dlugosc': 0}
    meta = {'rejestry': {k: v for k, v in rej.items()}, 'rejestry_tekst': tekst, 'uklad': uklad,
            'cpu': cpu, 'segmenty': dodatki.get('segmenty') or [],
            'shm': [list(r) for r in shm] if shm is not None else None, 'mmio': mmio,
            'mmio_zrodlo': mmio_zrodlo, 'artefakty': dodatki.get('artefakty') or {},
            'punkt': dodatki.get('punkt'), 'stany_zywe': STANY_ZYWE, 'tryb': tryb}
    return {'meta': meta, 'obszary': obszary, 'ramki': ramki, 'zrodla': zrodla}


MAKS_STRON_SHM = 1 << 16          # tablica ramek obiektu SHM odczytywana w calosci: 512 KiB maks.


def zbierz_surowe(zrodlo, u, obszar, obszary, zrodla):
    """Surowe struktury (uklad kvm3): generacje procesow, SHM (obiekty, wskazniki, tablice mapowan, tablice ramek),
    strefa kodu, MBI + ACPI (RSDP -> XSDT/RSDT -> MADT), bufor zdarzen diagnostycznych. Kazdy odczyt ograniczony
    rozmiarem z ukladu albo z naglowka (z limitem)."""
    us, s = u['shm'], u['symbole']
    obszar('proc-generacje', lambda: zrodlo.zmienna('g_generacja_procesu', u['generacje_rozmiar']), s.get('g_generacja_procesu'))
    obszar('shm-obiekty', lambda: zrodlo.zmienna('shm', us['obiekt_rozmiar'] * us['obiektow_max']), s.get('shm'))
    obszar('shm-wskazniki', lambda: zrodlo.zmienna('shm_mapowania', 8 * us['procesow']), s.get('shm_mapowania'))
    obszar('shm-generacje', lambda: zrodlo.zmienna('shm_generacje', 4 * us['obiektow_max']), s.get('shm_generacje'))
    obszar('shm-zajete', lambda: zrodlo.zmienna('shm_zajete', 8), s.get('shm_zajete'))
    bl_m, bl_f = [], []
    if 'shm-wskazniki' in obszary:
        for pid, wsk in enumerate(struct.unpack(f'<{us["procesow"]}Q', obszary['shm-wskazniki'])):
            if wsk:
                n = f'shm-mapowania-p{pid}'
                obszar(n, lambda w=wsk: zrodlo.wirt(w, us['mapowan_na_proces'] * us['mapowanie_rozmiar']), wsk)
                if not zrodla[n]['kompletne']:
                    bl_m.append(n)
    else:
        bl_m.append('brak wskaznikow')
    if 'shm-obiekty' in obszary:
        try:
            for o in parsuj_shm_obiekty(obszary['shm-obiekty'], us):
                if o['aktywny'] and o['fizyczne']:
                    n = f'shm-fizyczne-o{o["indeks"]}'
                    if not 0 < o['stron'] <= MAKS_STRON_SHM:
                        zrodla[n] = {'kompletne': False, 'blad': f'stron {o["stron"]} poza limitem', 'adres': o['fizyczne'], 'dlugosc': 0}
                    else:
                        obszar(n, lambda o=o: zrodlo.wirt(o['fizyczne'], 8 * o['stron']), o['fizyczne'])
                    if not zrodla[n]['kompletne']:
                        bl_f.append(n)
        except BladMigawki as e:
            bl_f.append(str(e))
    else:
        bl_f.append('brak obiektow')
    zrodla['shm-mapowania'] = {'kompletne': not bl_m, 'blad': '; '.join(bl_m) or None, 'adres': None, 'dlugosc': 0}
    zrodla['shm-fizyczne'] = {'kompletne': not bl_f, 'blad': '; '.join(bl_f) or None, 'adres': None, 'dlugosc': 0}
    obszar('ramki-kodu', lambda: zrodlo.zmienna('g_ramki_kodu', u['ramki_kodu']['rozmiar']), s.get('g_ramki_kodu'))
    if u.get('diag') and u['diag'].get('format') in FORMATY_MAGAZYNU:
        sd = u['diag'].get('symbol_deskryptora', 'g_diag6s5ar4_deskryptor')
        obszar('diag-zdarzenia', lambda: zrodlo.zmienna(sd, u['diag']['db_rozmiar']), s.get(sd))
        if 'diag-zdarzenia' in obszary:
            try:
                pa, n = magazyn_v4(obszary['diag-zdarzenia'], u['diag'], u.get('mapa_rozmiar'))
                obszar('diag-magazyn', lambda: zrodlo.fiz(pa, n), pa)
            except BladMigawki as e:
                zrodla['diag-magazyn'] = {'kompletne': False, 'blad': str(e), 'adres': None, 'dlugosc': 0}
        else:
            zrodla['diag-magazyn'] = {'kompletne': False, 'blad': 'brak deskryptora', 'adres': None, 'dlugosc': 0}
        if u['diag'].get('format') == 5:
            obszar('diag-obraz', lambda: zrodlo.zmienna('g_diag6s5ar6_obraz', u['diag']['ob_desk_rozmiar']), s.get('g_diag6s5ar6_obraz'))
            sv = u.get('stan_v6') or {}

            def stan_v6():
                ss, sr = sv.get('symbole') or {}, sv.get('rozmiary') or {}
                if not ss or set(ss) != set(sr):
                    raise BladMigawki('uklad stan_v6: brak albo niespojne symbole')
                return b''.join(zrodlo.wirt(ss[k], sr[k]) for k in sorted(ss))
            obszar('stan-v6', stan_v6)
    elif u.get('diag'):
        obszar('diag-zdarzenia', lambda: zrodlo.zmienna('g_diag6s5ar_bufor', u['diag']['db_rozmiar']), s.get('g_diag6s5ar_bufor'))
    # MBI: zakres kontraktu "informacje rozruchu"; naglowek -> total_size (limit 1 MiB)
    mbi_pa = None
    try:
        k = parsuj_kontrakt(obszary['kontrakt'], u) if 'kontrakt' in obszary else None
        z = [x for x in (k or {}).get('zakresy', []) if x['rodzaj'] == RODZAJ_INFORMACJE_ROZRUCHU]
        if len(z) == 1:
            mbi_pa = z[0]['poczatek']
    except BladMigawki:
        pass

    def mbi():
        if mbi_pa is None:
            raise BladMigawki('kontrakt: brak dokladnie jednego zakresu informacji rozruchu')
        n = struct.unpack('<I', zrodlo.fiz(mbi_pa, 8)[:4])[0]
        if not 16 <= n <= 1 << 20:
            raise BladMigawki(f'MBI total_size {n}')
        return zrodlo.fiz(mbi_pa, n)
    obszar('mbi', mbi, mbi_pa)
    sdt = None
    try:
        sdt = rsdp_z_mbi(parsuj_mbi(obszary['mbi'])) if 'mbi' in obszary else None
    except BladMigawki as e:
        zrodla['acpi-sdt'] = {'kompletne': False, 'blad': str(e), 'adres': None, 'dlugosc': 0}

    def tabela(pa):
        h = zrodlo.fiz(pa, 36)
        n = struct.unpack_from('<I', h, 4)[0]
        if not 36 <= n <= 1 << 16:
            raise BladMigawki(f'tabela ACPI @ {pa:#x}: dlugosc {n}')
        return zrodlo.fiz(pa, n)
    if sdt:
        obszar('acpi-sdt', lambda: parsuj_sdt(tabela(sdt[1]), sdt[0].encode()), sdt[1])
        zrodla['acpi-sdt']['rodzaj'] = sdt[0]
    if 'acpi-sdt' in obszary:
        try:
            kand = [pa for pa in wpisy_sdt(obszary['acpi-sdt'], sdt[0]) if zrodlo.fiz(pa, 4)[:4] == b'APIC']
            if len(kand) != 1:
                raise BladMigawki(f'MADT: {len(kand)} tabel APIC w {sdt[0]}')
            obszar('acpi-madt', lambda: parsuj_sdt(tabela(kand[0]), b'APIC'), kand[0])
        except (BladMigawki, A.BrakDanych) as e:
            zrodla['acpi-madt'] = {'kompletne': False, 'blad': str(e), 'adres': None, 'dlugosc': 0}
    else:
        zrodla.setdefault('acpi-madt', {'kompletne': False, 'blad': 'brak XSDT/RSDT', 'adres': None, 'dlugosc': 0})


def va_kanoniczny(va):
    """48-bit: bity 63..47 rowne (predykat; A.kanoniczny rozszerza znak, nie sprawdza)."""
    return 0 <= va < 1 << 64 and (va >> 47) in (0, 0x1FFFF)


DOMENA_64 = 1 << 64
OKNO_HHDM = A.HHDM_KONIEC - A.HHDM          # obslugiwane okno HHDM jadra = ROZMIAR_MAPOWANIA_FIZYCZNEGO (4 GiB)


def przedzial_magazynu(pa, va, n, mapa_rozmiar):
    """6-S.5a-KVM3-V5 (V4N-2): pelna walidacja polotwartych przedzialow [pa, pa + n) i [va, va + n) PRZED odczytem.
    Arytmetyka na liczbach calkowitych Pythona (bez zawijania - przepelnienie jest jawnym porownaniem z 2^64).
    Domena 64-bit: kazdy adres 0 <= x < 2^64. Wylaczny koniec rowny dokladnie 2^64 jest arytmetycznie poprawny (ostatni
    bajt 2^64 - 1), lecz NIGDY nie przechodzi kontroli okna HHDM (HHDM_KONIEC = HHDM + 4 GiB < 2^64) - odrzucany.
    Wymagane: n > 0 i wielokrotnosc strony; pa > 0, wyrownany, pa + n <= min(domena PMM z ukladu, okno HHDM);
    va == HHDM + pa (bez zawijania); va i ostatni bajt va + n - 1 kanoniczne w tej samej polowce; HHDM <= va oraz
    va + n <= HHDM_KONIEC. MAKS_PHYS (MAXPHYADDR) NIE jest granica - granica jest rzeczywista domena. Zwraca None albo opis."""
    if not isinstance(mapa_rozmiar, int) or mapa_rozmiar <= 0:
        return f'domena PMM nieznana (mapa_rozmiar {mapa_rozmiar!r}) - brak granicy = brak odczytu'
    domena = min(mapa_rozmiar * 8 * STRONA, OKNO_HHDM)
    for nazwa, x in (('pa', pa), ('va', va), ('n', n)):
        if not isinstance(x, int) or not 0 <= x < DOMENA_64:
            return f'{nazwa} {x!r} poza domena 64-bit'
    if n == 0 or n % STRONA:
        return f'rozmiar {n:#x} nie jest dodatnia wielokrotnoscia strony'
    if pa == 0 or pa % STRONA:
        return f'pa {pa:#x} zerowy albo niewyrownany'
    if pa + n > domena:
        return f'[pa, pa + n) = [{pa:#x}, {pa + n:#x}) poza domena PMM/HHDM {domena:#x}'
    if va != A.HHDM + pa:
        return f'VA {va:#x} != HHDM + pa {A.HHDM + pa:#x}'
    if va + n > DOMENA_64:
        return f'koniec VA {va + n:#x} poza 2^64 (przepelnienie)'
    if not va_kanoniczny(va) or not va_kanoniczny(va + n - 1) or (va >> 47) != ((va + n - 1) >> 47):
        return f'[va, va + n) = [{va:#x}, {va + n:#x}) niekanoniczny albo przecina granice kanoniczna'
    if not (A.HHDM <= va and va + n <= A.HHDM_KONIEC):
        return f'[va, va + n) = [{va:#x}, {va + n:#x}) poza oknem HHDM [{A.HHDM:#x}, {A.HHDM_KONIEC:#x})'
    return None


def magazyn_v4(deskryptor, ud, mapa_rozmiar):
    """6-S.5a-KVM3-V4/V5: (pa, n) magazynu rekordow z deskryptora goscia - ZAWSZE przed odczytem i ograniczone ukladem.
    Wskaznik i rozmiar z goscia nie sa zaufane: rozmiar/strony/pojemnosc/rozmiar rekordu musza byc rowne wartosciom
    z DWARF artefaktu; stan GOTOWY, uzbrojony; przedzialy PA i VA w calosci poprawne (przedzial_magazynu: domena PMM
    z ukladu artefaktu, okno HHDM, kanonicznosc, przepelnienie). Inaczej BladMigawki (magazyn nie jest czytany)."""
    if len(deskryptor) != ud['db_rozmiar']:
        raise BladMigawki(f'deskryptor: dlugosc {len(deskryptor)} != {ud["db_rozmiar"]}')
    def pole(k, n=8):
        return int.from_bytes(deskryptor[ud[k]:ud[k] + n], 'little')
    st, kod = pole('db_stan_alokacji', 4), pole('db_kod_bledu', 4)
    if st != ALOKACJA_GOTOWY_V4 or kod:
        raise BladMigawki(f'magazyn: stan alokacji {st} kod bledu {kod} (brak magazynu = brak dowodu)')
    if pole('db_uzbrojony', 4) != 1:
        raise BladMigawki('magazyn: rejestrator nieuzbrojony')
    n, strony, poj = pole('db_rozmiar_magazynu'), pole('db_strony_magazynu'), pole('db_pojemnosc', 4)
    if n != ud['rozmiar_magazynu'] or strony != ud['strony_magazynu'] or poj != ud['pojemnosc'] or \
            pole('db_rozmiar_rekordu', 4) != ud['dz_rozmiar']:
        raise BladMigawki(f'magazyn: rozmiar {n} strony {strony} pojemnosc {poj} niezgodne z ukladem artefaktu')
    pa, va = pole('db_pa_magazynu'), pole('db_magazyn')
    if strony * STRONA != n:
        raise BladMigawki(f'magazyn: strony {strony} x {STRONA} != rozmiar {n}')
    blad = przedzial_magazynu(pa, va, n, mapa_rozmiar)
    if blad:
        raise BladMigawki(f'magazyn: {blad}')
    return pa, n


class ZrodloQMP:
    """Zrodlo danych z ZATRZYMANEJ maszyny przez QMP (xp / pmemsave / info registers). Zmienne jadra: VA symbolu z ELF
    tlumaczone przez tablice bazy (CR3 z rejestrow), strona po stronie. Nie wznawia maszyny i niczego nie zapisuje."""
    def __init__(self, qmp, symbole, plik_tmp):
        self.qmp, self.symbole, self.plik = qmp, symbole, plik_tmp
        self.cz = A.Czytnik(qmp)
        self._tekst = None
        self.baza = None

    def rejestry_tekst(self):
        if self._tekst is None:
            self._tekst = self.qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
            cr3 = parsuj_rejestry_qemu(self._tekst).get('CR3')
            self.baza = cr3 & A.MASKA_ADRESU if cr3 is not None else None
        return self._tekst

    def tablica(self, pa):
        return self.cz.tablica(pa)

    def tlumacz(self, va):
        self.rejestry_tekst()
        return A.tlumacz(self.cz, self.baza, va)

    def wirt(self, va, n):
        self.rejestry_tekst()
        if self.baza is None:
            raise A.BrakDanych('brak CR3')
        return A.czytaj_zmienna(self.qmp, self.cz, self.baza, va, n, self.plik)

    def zmienna(self, nazwa, n):
        if nazwa not in self.symbole:
            raise A.BrakDanych(f'brak symbolu {nazwa}')
        return self.wirt(self.symbole[nazwa], n)

    def fiz(self, pa, n):
        return A.czytaj_bajty_qmp(self.qmp, pa, n, self.plik)


# ------------------------------------------------------------------ zapis / odczyt
def zapisz_migawke(m, kat):
    """Zapis do NOWEGO katalogu (istniejacy = odmowa; dowodow nie nadpisujemy). Manifest zapisywany jako ostatni."""
    kat = pathlib.Path(kat)
    kat.mkdir(parents=False, exist_ok=False)
    pliki = {}

    def zapisz(nazwa, b):
        (kat / nazwa).write_bytes(b)
        pliki[nazwa] = {'sha256': sha256(b), 'dlugosc': len(b)}
    pa = sorted(m['ramki'])
    zapisz('ramki-indeks.json', json_det(pa))
    zapisz('ramki.bin', b''.join(m['ramki'][p] for p in pa))
    zapisz('metadane.json', json_det(m['meta']))
    for n in sorted(m['obszary']):
        zapisz(f'obszar-{n}.bin', m['obszary'][n])
    man = {'format': FORMAT, 'wersja': WERSJA, 'pliki': pliki, 'zrodla': m['zrodla'], 'ramek': len(pa)}
    b = json_det(man)
    (kat / 'manifest.json').write_bytes(b)
    for p in kat.iterdir():
        fd = os.open(p, os.O_RDONLY)
        os.fsync(fd)
        os.close(fd)
    return sha256(b)


def _json(b, opis):
    if len(b) > MAKS_JSON:
        raise BladMigawki(f'{opis}: {len(b)} B > limit')
    try:
        return json.loads(b.decode('ascii'))
    except (UnicodeDecodeError, ValueError) as e:
        raise BladMigawki(f'{opis}: niepoprawny JSON ({e})') from None


def wczytaj_migawke(kat):
    """Walidacja i odczyt. Wyjatek BladMigawki = migawka odrzucona. Limity sprawdzane PRZED odczytem danych:
    rozmiar manifestu, liczba plikow, dlugosc pojedynczego pliku, suma dlugosci (budzet wejscia zbiorczego)."""
    kat = pathlib.Path(kat)
    pm = kat / 'manifest.json'
    if not pm.is_file() or pm.is_symlink():
        raise BladMigawki('brak manifest.json (albo dowiazanie)')
    if pm.stat().st_size > MAKS_MANIFEST:
        raise BladMigawki(f'manifest: {pm.stat().st_size} B > limit {MAKS_MANIFEST}')
    bman = pm.read_bytes()
    if len(bman) > MAKS_MANIFEST:
        raise BladMigawki('manifest: wzrosl w trakcie odczytu')
    man = _json(bman, 'manifest')
    if not isinstance(man, dict) or man.get('format') != FORMAT or man.get('wersja') not in WERSJE_OBSLUGIWANE:
        raise BladMigawki(f'format/wersja migawki nieobslugiwane: {str(man)[:80] if not isinstance(man, dict) else (man.get("format"), man.get("wersja"))}')
    pliki, zrodla = man.get('pliki'), man.get('zrodla')
    if not isinstance(pliki, dict) or not isinstance(zrodla, dict) or not isinstance(man.get('ramek'), int):
        raise BladMigawki('manifest: brak pol pliki/zrodla/ramek')
    if len(pliki) > MAKS_PLIKOW or len(zrodla) > MAKS_PLIKOW:
        raise BladMigawki(f'manifest: {len(pliki)} plikow / {len(zrodla)} zrodel > limit {MAKS_PLIKOW}')
    for wym in ('ramki-indeks.json', 'ramki.bin', 'metadane.json'):
        if wym not in pliki:
            raise BladMigawki(f'manifest: brak pliku {wym}')
    suma = 0
    for nazwa, opis in pliki.items():
        if not isinstance(nazwa, str) or '/' in nazwa or nazwa.startswith('.') or not isinstance(opis, dict):
            raise BladMigawki(f'manifest: niedozwolona nazwa pliku {nazwa!r}')
        d = opis.get('dlugosc')
        if not isinstance(d, int) or isinstance(d, bool) or not 0 <= d <= MAKS_PLIK:
            raise BladMigawki(f'{nazwa}: dlugosc {d!r} poza limitem')
        suma += d
        if nazwa.startswith('obszar-'):
            n = nazwa[7:-4] if nazwa.endswith('.bin') else None
            if n is None or not NAZWA_OBSZARU.match(n) or (n not in OBSZARY and not RE_OBSZAR_DYN.match(n)):
                raise BladMigawki(f'nieznany obszar {nazwa!r} (nierozpoznany format)')
        elif nazwa not in ('ramki-indeks.json', 'ramki.bin', 'metadane.json'):
            raise BladMigawki(f'nieznany plik {nazwa!r}')
    if suma > MAKS_WEJSCIA:
        raise BladMigawki(f'suma dlugosci plikow {suma} B > budzet wejscia {MAKS_WEJSCIA} B')
    dane = {}
    for nazwa, opis in sorted(pliki.items()):
        p = kat / nazwa
        if not p.is_file() or p.is_symlink():
            raise BladMigawki(f'brak pliku {nazwa} (albo dowiazanie)')
        if p.stat().st_size != opis['dlugosc']:
            raise BladMigawki(f'{nazwa}: dlugosc {p.stat().st_size} != manifest {opis.get("dlugosc")}')
        with open(p, 'rb') as f:
            b = f.read(opis['dlugosc'] + 1)
        if len(b) != opis['dlugosc']:
            raise BladMigawki(f'{nazwa}: dlugosc odczytu {len(b)} != manifest {opis["dlugosc"]}')
        if sha256(b) != opis.get('sha256'):
            raise BladMigawki(f'{nazwa}: SHA-256 niezgodne z manifestem')
        dane[nazwa] = b
    nadmiar = sorted(p.name for p in kat.iterdir() if p.name not in pliki and p.name != 'manifest.json')
    indeks = _json(dane['ramki-indeks.json'], 'indeks ramek')
    if not isinstance(indeks, list) or not all(isinstance(x, int) and not isinstance(x, bool) for x in indeks):
        raise BladMigawki('indeks ramek: nie jest lista liczb')
    if len(indeks) != man['ramek'] or len(indeks) > MAKS_RAMEK:
        raise BladMigawki(f'indeks ramek: {len(indeks)} != manifest {man["ramek"]} (albo > {MAKS_RAMEK})')
    if indeks != sorted(set(indeks)):
        raise BladMigawki('indeks ramek: duplikaty albo brak porzadku')
    if any(x & (STRONA - 1) or not 0 <= x < A.MAKS_PHYS for x in indeks):
        raise BladMigawki('indeks ramek: PA niewyrownany albo poza 52 bitami')
    if len(dane['ramki.bin']) != STRONA * len(indeks):
        raise BladMigawki(f'ramki.bin: {len(dane["ramki.bin"])} B != {len(indeks)} ramek')
    meta = _json(dane['metadane.json'], 'metadane')
    if not isinstance(meta, dict) or not isinstance(meta.get('uklad'), dict) or not isinstance(meta.get('rejestry'), dict):
        raise BladMigawki('metadane: brak ukladu albo rejestrow')
    if man['wersja'] >= 2 and meta.get('tryb') not in TRYBY:
        raise BladMigawki(f'metadane: tryb {meta.get("tryb")!r} nieznany')
    for nazwa, z in zrodla.items():
        if not isinstance(nazwa, str) or not isinstance(z, dict) or not isinstance(z.get('kompletne'), bool):
            raise BladMigawki(f'zrodlo {nazwa}: brak pola kompletne')
    obszary = {}
    for nazwa in pliki:
        if nazwa.startswith('obszar-'):
            n = nazwa[7:-4]
            if not zrodla.get(n, {}).get('kompletne'):
                raise BladMigawki(f'obszar {n} obecny, ale zrodlo nieoznaczone jako kompletne (sprzecznosc)')
            obszary[n] = dane[nazwa]
    for n, z in zrodla.items():
        if (n in OBSZARY or RE_OBSZAR_DYN.match(n)) and z['kompletne'] and n not in obszary:
            raise BladMigawki(f'zrodlo {n} kompletne, ale brak pliku obszaru (sprzecznosc)')
    bledy = sprawdz_dlugosci(meta, obszary, zrodla)
    if bledy:
        raise BladMigawki('schemat obszarow: ' + '; '.join(bledy[:6]))
    rb = memoryview(dane['ramki.bin'])
    ramki = {pa: rb[i * STRONA:(i + 1) * STRONA] for i, pa in enumerate(indeks)}
    return {'meta': meta, 'obszary': obszary, 'ramki': ramki, 'zrodla': zrodla, 'nadmiarowe_pliki': nadmiar,
            'manifest_sha256': sha256(bman), 'wersja': man['wersja'], 'suma_wejscia_b': suma + len(bman)}


def sprawdz_dlugosci(meta, ob, zrodla):
    """Dlugosc kazdego obecnego obszaru wyliczona z ukladu (DWARF) / rejestrow / naglowka. Brak klucza ukladu dla
    obecnego obszaru = blad (nie da sie zweryfikowac schematu)."""
    u, bledy = meta['uklad'], []
    us, rk = u.get('shm') or {}, u.get('ramki_kodu') or {}

    def ocz(n):
        try:
            if n in ('pmm-wolne', 'pmm-dostepne'):
                return u['mapa_rozmiar']
            stale = {'rejestr-vmm': lambda: 8 * u['vmm_maks'] + 8, 'procesy': lambda: u['proces_rozmiar'] * u['maks_procesow'],
                     'hhdm-zakresy': lambda: 16 * u['hhdm_maks_zakresow'], 'hhdm-wylaczenia': lambda: 16 * u['hhdm_maks_wylaczen'],
                     'hhdm-liczby': lambda: 17, 'kontrakt': lambda: u['kontrakt']['rozmiar'], 'tss': lambda: 0x68,
                     'idt': lambda: 0x1000, 'stosy-awaryjne': lambda: u['stosy_awaryjne_rozmiar'],
                     'gdt': lambda: meta['rejestry']['GDT']['limit'] + 1,
                     'mapa-mb2': lambda: parsuj_kontrakt(ob['kontrakt'], u)['mapa_rozmiar'],
                     'proc-generacje': lambda: u['generacje_rozmiar'],
                     'shm-obiekty': lambda: us['obiekt_rozmiar'] * us['obiektow_max'], 'shm-wskazniki': lambda: 8 * us['procesow'],
                     'shm-generacje': lambda: 4 * us['obiektow_max'], 'shm-zajete': lambda: 8, 'ramki-kodu': lambda: rk['rozmiar'],
                     'mbi': lambda: struct.unpack_from('<I', ob['mbi'], 0)[0],
                     'acpi-sdt': lambda: struct.unpack_from('<I', ob['acpi-sdt'], 4)[0],
                     'acpi-madt': lambda: struct.unpack_from('<I', ob['acpi-madt'], 4)[0],
                     'diag-zdarzenia': lambda: u['diag']['db_rozmiar'],
                     'diag-magazyn': lambda: u['diag']['rozmiar_magazynu'],
                     'diag-obraz': lambda: u['diag']['ob_desk_rozmiar'],
                     'stan-v6': lambda: sum(u['stan_v6']['rozmiary'][k] for k in sorted(u['stan_v6']['symbole']))}
            if n in stale:
                return stale[n]()
            m = RE_OBSZAR_DYN.match(n)
            if m and m[1] == 'shm-mapowania-p':
                if int(m[2]) >= us['procesow']:
                    return -1
                return us['mapowan_na_proces'] * us['mapowanie_rozmiar']
            if m:
                if 'shm-obiekty' not in ob:
                    return 'tablica ramek SHM bez obszaru shm-obiekty (osierocona - niespojna migawka)'
                o = parsuj_shm_obiekty(ob['shm-obiekty'], us)[int(m[2])]
                return 8 * o['stron'] if o['aktywny'] and o['fizyczne'] else -1
        except (KeyError, TypeError, IndexError, struct.error, BladMigawki) as e:
            return f'{type(e).__name__}: {e}'
        return f'nieznany obszar {n}'
    for n, b in sorted(ob.items()):
        o = ocz(n)
        if not isinstance(o, int) or o != len(b):
            bledy.append(f'{n}: {len(b)} B, oczekiwane {o}')
    if 'pmm-wolne' in ob and 'pmm-dostepne' in ob and len(ob['pmm-wolne']) != len(ob['pmm-dostepne']):
        bledy.append('mapy PMM o roznych dlugosciach')
    return bledy


class CzytnikMigawki:
    """Czytnik tablic z migawki: brak ramki = BrakDanych (=> NIEKOMPLETNE)."""
    def __init__(self, ramki):
        self.ramki = ramki
        self.odczyty = 0

    def tablica(self, pa):
        b = self.ramki.get(pa)
        if b is None:
            raise A.BrakDanych(f'tablica {pa:#x} poza migawka')
        self.odczyty += 1
        return struct.unpack('<512Q', b)


def wymagane_zrodla(tryb, meta):
    if tryb not in TRYBY:
        raise ValueError(f'tryb {tryb!r}')
    if tryb == 'syntetyczny':
        return WYMAGANE_AUDYTOR
    d = (meta.get('uklad') or {}).get('diag')
    if not d:
        return WYMAGANE_NATYWNE
    return WYMAGANE_NATYWNE + {5: WYMAGANE_DIAG5, 4: WYMAGANE_DIAG4}.get(d.get('format'), WYMAGANE_DIAG)


def wej_z_migawki(m, wymagane=WYMAGANE_AUDYTOR):
    """Wejscie audytora z migawki (wspolne dla sciezki zywej i offline). Zwraca (cz, wej, braki).
    `wymagane`: zestaw obowiazkowych zrodel (zdefiniowany w narzedziu, nie w manifescie) - brak wpisu = NIEKOMPLETNE."""
    meta, ob, zr = m['meta'], m['obszary'], m['zrodla']
    braki = [f'brak wymaganego zrodla {n} (brak dowodu nie jest zerem)' for n in wymagane if n not in zr]
    braki += [f'zrodlo {n} niekompletne: {z.get("blad")}' for n, z in sorted(zr.items()) if not z['kompletne']]
    if m.get('nadmiarowe_pliki'):
        braki.append(f'pliki spoza manifestu: {m["nadmiarowe_pliki"][:5]}')
    u, rej = meta['uklad'], meta['rejestry']
    cz = CzytnikMigawki(m['ramki'])
    baza = rej['CR3'] & A.MASKA_ADRESU if rej.get('CR3') is not None else None
    wej = {'baza': baza, 'cr3_cpu': rej.get('CR3'), 'nxe': bool((rej['EFER'] >> 11) & 1) if rej.get('EFER') is not None else None,
           'cpu': meta.get('cpu'), 'segmenty': meta.get('segmenty'), 'stany_zywe': set(meta.get('stany_zywe') or [])}
    # rejestr VMM: wpisy to VA tablic PML4 -> PA przez tablice bazy (z migawki)
    korzenie, liczba = None, None
    if 'rejestr-vmm' in ob and baza is not None:
        try:
            wpisy, liczba = parsuj_rejestr_vmm(ob['rejestr-vmm'], u['vmm_maks'])
            korzenie = []
            for v in wpisy:
                pa = A.tlumacz(cz, baza, v)
                if pa is None:
                    raise BladMigawki(f'wpis rejestru {v:#x} nietlumaczalny')
                korzenie.append(pa)
        except (BladMigawki, A.BrakDanych) as e:
            braki.append(f'rejestr VMM: {e}')
            korzenie = None
    wej['korzenie'], wej['liczba_rejestru'] = korzenie, liczba
    procesy = None
    if 'procesy' in ob and baza is not None:
        procesy = []
        for p in parsuj_procesy(ob['procesy'], u):
            pa = None
            if p['przestrzen_va']:
                try:
                    pa = A.tlumacz(cz, baza, p['przestrzen_va'])
                except A.BrakDanych as e:
                    braki.append(f'proces {p["pid"]}: {e}')
            if p['pid'] and (p['stan'] != 'PUSTY' or p['przestrzen_va']):
                procesy.append((p['pid'], p['stan'], pa or 0))
    wej['procesy'] = procesy
    wej['pmm'] = {'wolne': ob['pmm-wolne'], 'dostepne': ob['pmm-dostepne']} if \
        'pmm-wolne' in ob and 'pmm-dostepne' in ob else None
    if wej['pmm'] is not None:
        braki += [f'konflikt: {k}' for k in kontrola_domeny_pmm(wej['pmm'])]
    twierdzenia = [tuple(r[:3]) + ((True,) if len(r) > 3 and r[3] is True else ()) for r in meta['shm']] \
        if meta.get('shm') is not None else None
    if 'shm-obiekty' in ob or 'shm-wskazniki' in ob:
        # natywnie: rekordy SHM REKONSTRUOWANE z surowych struktur jadra; twierdzenia tylko porownywane
        shm, konf = shm_z_surowych(m, procesy)
        braki += [f'konflikt SHM: {k}' for k in konf]
        if shm is not None and twierdzenia is not None and sorted(shm) != sorted(twierdzenia):
            braki.append(f'konflikt SHM: twierdzenia ({len(twierdzenia)}) != rekonstrukcja z surowych ({len(shm)})')
        wej['shm'] = shm if zr.get('shm', {}).get('kompletne') and not konf else None
    else:
        wej['shm'] = twierdzenia if zr.get('shm', {}).get('kompletne') else None
    if 'proc-generacje' in ob and procesy is not None:
        braki += [f'konflikt: {k}' for k in kontrola_generacji(ob['proc-generacje'], procesy)]
    # HHDM: twierdzenie jadra; rozruch: kontrakt + mapa MB2 + MMIO
    hhdm = None
    if all(n in ob for n in ('hhdm-zakresy', 'hhdm-wylaczenia', 'hhdm-liczby')):
        try:
            lz, lw = struct.unpack_from('<QQ', ob['hhdm-liczby'], 0)
            hhdm = {'zakresy': parsuj_przedzialy(ob['hhdm-zakresy'], lz, u['hhdm_maks_zakresow']),
                    'wylaczenia': parsuj_przedzialy(ob['hhdm-wylaczenia'], lw, u['hhdm_maks_wylaczen']),
                    'przepelnione': bool(ob['hhdm-liczby'][16])}
        except (BladMigawki, struct.error) as e:
            braki.append(f'HHDM jadra: {e}')
    wej['hhdm'] = hhdm
    rozruch = None
    if 'kontrakt' in ob and 'mapa-mb2' in ob and meta.get('mmio') is not None:
        try:
            k = parsuj_kontrakt(ob['kontrakt'], u)
            mapa = parsuj_mapa_mb2(ob['mapa-mb2'])
            rozruch = {'mapa_pamieci': [tuple(x) for x in mapa],
                       'kontrakt': [{x: z[x] for x in ('poczatek', 'dlugosc', 'rodzaj', 'flagi')} for z in k['zakresy']],
                       'mmio': [tuple(x) for x in meta['mmio']],
                       'zrodla': {'mapa': 'tag MB2 6 z pamieci fizycznej', 'kontrakt': 'kopia kontraktu BRB w jadrze',
                                  'mmio': meta.get('mmio_zrodlo')}}
        except BladMigawki as e:
            braki.append(f'rozruch: {e}')
    wej['rozruch'] = rozruch
    return cz, wej, braki


def kontrola_domeny_pmm(pmm):
    """Niezmiennik pmm.cpp: ustaw_ramke_wolna wymaga bitu dostepnosci; rezerwacja czysci oba => wolne ⊆ dostepne."""
    w, d = pmm['wolne'], pmm['dostepne']
    if len(w) != len(d):
        return ['mapy PMM roznej dlugosci']
    poza = 0
    for i in range(0, len(w), 4096):
        a = int.from_bytes(w[i:i + 4096], 'little')
        b = int.from_bytes(d[i:i + 4096], 'little')
        poza += (a & ~b).bit_count()
    return [f'{poza} ramek wolnych poza domena dostepnosci PMM'] if poza else []


def kontrola_generacji(b, procesy):
    """g_generacja_procesu: zywy proces ma generacje != 0, generacje zywych procesow sa rozne."""
    n = len(b) // 8
    gen = struct.unpack(f'<{n}Q', b)
    zywe = [(pid, gen[pid]) for pid, stan, _ in procesy if 0 < pid < n and stan != 'PUSTY']
    k = [f'proces {pid} ({stan}) bez generacji' for pid, stan, _ in procesy if 0 < pid < n and stan != 'PUSTY' and not gen[pid]]
    g = [x for _, x in zywe if x]
    if len(g) != len(set(g)):
        k.append('powtorzone generacje zywych procesow')
    return k


def shm_z_surowych(m, procesy):
    """Rekordy SHM (korzen, va, pa[, True=wycofywane]) z surowych struktur + kontrole krzyzowe. Zwraca (rekordy|None, konflikty).
    Konflikty: wskaznik bez tablicy mapowan, mapowanie do nieaktywnego/obcego obiektu, stron ponad obiekt, licznik
    mapowan obiektu != liczba rekordow, generacja obiektu != shm_generacje, proces bez przestrzeni, pola bool spoza 0/1."""
    meta, ob = m['meta'], m['obszary']
    us = (meta['uklad'] or {}).get('shm')
    if not us or 'shm-obiekty' not in ob or 'shm-wskazniki' not in ob or 'shm-generacje' not in ob:
        return None, ['brak surowych obiektow/wskaznikow/generacji SHM']
    konf, rek = [], []
    obiekty = parsuj_shm_obiekty(ob['shm-obiekty'], us)
    gen = struct.unpack(f'<{us["obiektow_max"]}I', ob['shm-generacje'])
    wsk = struct.unpack(f'<{us["procesow"]}Q', ob['shm-wskazniki'])
    przestrzen = {pid: pa for pid, _, pa in (procesy or [])}
    licz = [0] * us['obiektow_max']
    for o in obiekty:
        if o['aktywny'] not in (0, 1):
            konf.append(f'obiekt {o["indeks"]}: aktywny={o["aktywny"]}')
        if o['aktywny'] and o['generacja'] != gen[o['indeks']]:
            konf.append(f'obiekt {o["indeks"]}: generacja {o["generacja"]} != shm_generacje {gen[o["indeks"]]}')
        if o['aktywny'] and o['stron'] and not o['fizyczne']:
            konf.append(f'obiekt {o["indeks"]}: brak tablicy ramek')
    fiz = {}
    for o in obiekty:
        n = f'shm-fizyczne-o{o["indeks"]}'
        if o['aktywny'] and o['fizyczne']:
            if n not in ob:
                return None, konf + [f'brak {n}']
            fiz[o['indeks']] = struct.unpack(f'<{o["stron"]}Q', ob[n])
            if any(x & (STRONA - 1) or not x for x in fiz[o['indeks']]):
                konf.append(f'obiekt {o["indeks"]}: ramka niewyrownana albo zero')
    for n in ob:
        mm = RE_OBSZAR_DYN.match(n)
        if mm and ((mm[1] == 'shm-mapowania-p' and not wsk[int(mm[2])]) or
                   (mm[1] == 'shm-fizyczne-o' and int(mm[2]) not in fiz)):
            konf.append(f'{n} bez odpowiadajacego wskaznika (rekord nadmiarowy)')
    for pid, w in enumerate(wsk):
        if not w:
            continue
        n = f'shm-mapowania-p{pid}'
        if n not in ob:
            return None, konf + [f'brak {n}']
        for r in parsuj_shm_mapowania(ob[n], us):
            if r['aktywne'] not in (0, 1) or r['wycofywane'] not in (0, 1):
                konf.append(f'{n} slot {r["slot"]}: pola logiczne spoza 0/1')
            if not r['aktywne']:
                continue
            i = r['obiekt']
            if i >= us['obiektow_max'] or not obiekty[i]['aktywny'] or i not in fiz:
                konf.append(f'{n} slot {r["slot"]}: obiekt {i} nieaktywny/nieznany')
                continue
            licz[i] += 1
            if r['stron'] > obiekty[i]['stron'] or r['adres'] & (STRONA - 1):
                konf.append(f'{n} slot {r["slot"]}: stron {r["stron"]} > {obiekty[i]["stron"]} albo adres niewyrownany')
                continue
            if not przestrzen.get(pid):
                konf.append(f'{n}: proces {pid} bez przestrzeni adresowej')
                continue
            for j in range(r['stron']):
                t = (przestrzen[pid], r['adres'] + j * STRONA, fiz[i][j])
                rek.append(t + (True,) if r['wycofywane'] else t)
    for o in obiekty:
        if o['aktywny'] and o['mapowania'] != licz[o['indeks']]:
            konf.append(f'obiekt {o["indeks"]}: licznik mapowan {o["mapowania"]} != rekordow {licz[o["indeks"]]}')
    return rek, konf


def kontrola_ramek_kodu(cz, wej, b, rk):
    """Strefa kodu (4C-S2): kazdy lisc U+X (efektywnie) w dolnej polowie korzeni procesow/rejestru wskazuje ramke
    ZAPIECZETOWANA, a licznik odwolan == liczba takich lisci. Zwraca (naruszenia, konflikty)."""
    try:
        ramki, konf = parsuj_ramki_kodu(b, rk)
    except BladMigawki as e:
        return [], [str(e)]
    korzenie = sorted({k for k in (wej.get('korzenie') or [])} | {pa for _, _, pa in (wej.get('procesy') or []) if pa})
    nxe = wej.get('nxe')
    licz, nar = {}, []

    def rek(pa_t, poziom, baza_va, u, nx, zakres, k):
        t = cz.tablica(pa_t)
        rozm = 1 << (12 + 9 * (poziom - 1))
        for i in zakres:
            e = t[i]
            if not e & 1:
                continue
            uu, xx = u and bool(e & 4), nx or bool(e >> 63 & 1)
            if poziom == 1 or (poziom < 4 and e & A.BIT_PS):
                if uu and not (xx and nxe):
                    p0 = e & A.MASKA_ADRESU & ~(rozm - 1)
                    for f in range(p0, p0 + rozm, STRONA):
                        licz[f] = licz.get(f, 0) + 1
                        if ramki.get(f, (0, 0))[0] != 3:
                            nar.append({'korzen': hex(k), 'va': hex(baza_va + i * rozm), 'ramka': hex(f),
                                        'stan': STAN_RAMKI_KODU[ramki.get(f, (0, 0))[0]] if ramki.get(f, (0, 0))[0] < 6 else '?'})
            else:
                rek(e & A.MASKA_ADRESU, poziom - 1, baza_va + i * rozm, uu, xx, range(512), k)
    try:
        for k in korzenie:
            rek(k, 4, 0, True, False, range(256), k)
    except A.BrakDanych as e:
        return nar, konf + [f'tablica poza migawka: {e}']
    for f, (stan, odw) in ramki.items():
        if stan in (2, 4):
            konf.append(f'ramka kodu {f:#x} w stanie przejsciowym {STAN_RAMKI_KODU[stan]} w punkcie kontrolnym')
        if stan == 3 and odw != licz.get(f, 0):
            konf.append(f'ramka kodu {f:#x}: licznik odwolan {odw} != lisci U+X {licz.get(f, 0)}')
    return nar[:64], konf


def kontrola_acpi(m):
    """Lancuch MBI -> RSDP -> XSDT/RSDT -> MADT i zgodnosc MMIO w metadanych z MADT. Zwraca (mmio|None, konflikty)."""
    ob, zr, meta = m['obszary'], m['zrodla'], m['meta']
    if not all(n in ob for n in ('mbi', 'acpi-sdt', 'acpi-madt')):
        return None, ['brak MBI / XSDT / MADT']
    try:
        rodzaj, adres = rsdp_z_mbi(parsuj_mbi(ob['mbi']))
        parsuj_sdt(ob['acpi-sdt'], rodzaj.encode())
        if zr['acpi-sdt'].get('adres') != adres:
            return None, [f'adres {rodzaj} {zr["acpi-sdt"].get("adres")} != RSDP {adres:#x}']
        if zr['acpi-madt'].get('adres') not in wpisy_sdt(ob['acpi-sdt'], rodzaj):
            return None, ['adres MADT spoza wpisow XSDT/RSDT']
        mmio, _ = mmio_z_madt(ob['acpi-madt'])
    except BladMigawki as e:
        return None, [str(e)]
    if [list(x) for x in mmio] != meta.get('mmio'):
        return mmio, [f'MMIO w metadanych {meta.get("mmio")} != MADT {mmio}']
    return mmio, []


def kontrola_cpu(cpu):
    """Metadane CPU audytora musza wynikac z dowodu hiperwizora (QOM phys-bits / pdpe1gb; host przy host-phys-bits)."""
    if not isinstance(cpu, dict) or cpu.get('zweryfikowane') is not True or not isinstance(cpu.get('dowod'), dict):
        return ['metadane CPU bez dowodu hiperwizora']
    q, h = cpu['dowod'].get('qom') or {}, cpu['dowod'].get('host') or {}
    k = []
    pb = q.get('phys-bits')
    if isinstance(pb, int) and not isinstance(pb, bool) and pb > 0:
        oczek = pb
    elif q.get('host-phys-bits') is True and isinstance(h.get('phys_bits'), int):
        oczek = h['phys_bits']
    else:
        oczek = None
    if oczek is None or cpu.get('maxphyaddr') != oczek:
        k.append(f'MAXPHYADDR {cpu.get("maxphyaddr")} != dowod {oczek}')
    if not isinstance(q.get('pdpe1gb'), bool) or cpu.get('page1gb') != q['pdpe1gb']:
        k.append(f'Page1GB {cpu.get("page1gb")} != QOM pdpe1gb {q.get("pdpe1gb")}')
    return k


# ---------------------------------------------------------------- kontrakt tozsamosci (akceptacja natywna)
FORMAT_KONTRAKTU = 'bursztyn-kontrakt-tozsamosci-kvm3'
POLA_SHA = ('elf_sha256', 'stripped_sha256', 'iso_sha256', 'efi_sha256', 'uklad_sha256', 'adapter_sha256')
RE_SHA = re.compile(r'^[0-9a-f]{64}$')


def wczytaj_kontrakt_tozsamosci(sciezka):
    """Kontrakt dostarczony NIEZALEZNIE od migawki (plik operatora). Zwraca (kontrakt, bledy)."""
    p = pathlib.Path(sciezka)
    if not p.is_file() or p.is_symlink() or p.stat().st_size > 1 << 16:
        return None, [f'kontrakt tozsamosci {p}: brak / dowiazanie / > 64 KiB']
    try:
        k = json.loads(p.read_bytes().decode('ascii'))
    except (UnicodeDecodeError, ValueError) as e:
        return None, [f'kontrakt tozsamosci: niepoprawny JSON ({e})']
    b = []
    if not isinstance(k, dict) or k.get('format') != FORMAT_KONTRAKTU or k.get('wersja') != 1:
        return None, ['kontrakt tozsamosci: format/wersja']
    if k.get('rodzaj_artefaktu') not in ('produkcyjny', 'diagnostyczny'):
        b.append('kontrakt: rodzaj_artefaktu')
    if not isinstance(k.get('commit'), str) or not re.fullmatch(r'[0-9a-f]{40}', k['commit']):
        b.append('kontrakt: commit (40 hex)')
    for n in POLA_SHA:
        if not isinstance(k.get(n), str) or not RE_SHA.match(k[n]):
            b.append(f'kontrakt: {n} (64 hex)')
    if k.get('rodzaj_artefaktu') == 'diagnostyczny':
        if not isinstance(k.get('instrumentacja_sha256'), str) or not RE_SHA.match(k['instrumentacja_sha256']):
            b.append('kontrakt: instrumentacja_sha256 wymagana dla artefaktu diagnostycznego')
    elif k.get('instrumentacja_sha256') is not None:
        b.append('kontrakt: instrumentacja_sha256 musi byc null dla artefaktu produkcyjnego')
    if not isinstance(k.get('sesja'), str) or not re.fullmatch(r'[A-Za-z0-9_-]{1,64}', k['sesja']):
        b.append('kontrakt: sesja')
    pk = k.get('punkty')
    if not isinstance(pk, list) or not pk or len(pk) != len(set(pk)) or not all(isinstance(x, str) and x for x in pk):
        b.append('kontrakt: punkty (niepusta lista unikalnych identyfikatorow)')
    if k.get('wersja_kontraktu', 1) == 2:
        b += bledy_kontraktu_v2(k)
    elif 'wersja_kontraktu' in k:
        b.append('kontrakt: nieobslugiwana wersja_kontraktu')
    return (k if not b else None), b


# 6-S.5a-KVM3-P: kontrakt v2 (pole wersja_kontraktu = 2): manifest narzedzi hosta (z zaleznosciami przechodnimi),
# commit narzedzi hosta ODDZIELNIE od commitu zrodla artefaktu, plan sledzenia zdarzen per punkt (epoka konczaca sie
# w punkcie: PELNY = pelna historia wymagana, TYLKO_STAN = celowo nieobserwowana; PELNY+ TYLKO_STAN*).
TRYBY_SLEDZENIA = ('PELNY', 'TYLKO_STAN')


def sha256_json(obj):
    return hashlib.sha256((json.dumps(obj, sort_keys=True, ensure_ascii=True) + '\n').encode()).hexdigest()


def bledy_kontraktu_v2(k):
    b = []
    if not isinstance(k.get('narzedzia_commit'), str) or not re.fullmatch(r'[0-9a-f]{40}', k['narzedzia_commit']):
        b.append('kontrakt v2: narzedzia_commit (40 hex)')
    n = k.get('narzedzia')
    if not isinstance(n, dict) or n.get('format') != 'bursztyn-manifest-narzedzi-kvm3p' or not isinstance(n.get('pliki'), dict) \
            or not n['pliki'] or not all(isinstance(h, str) and RE_SHA.match(h) for h in n['pliki'].values()):
        b.append('kontrakt v2: narzedzia (manifest z plikami i skrotami)')
    sl, pk = k.get('sledzenie'), k.get('punkty')
    if not isinstance(sl, list) or not isinstance(pk, list) or len(sl) != len(pk) or not all(x in TRYBY_SLEDZENIA for x in sl):
        b.append('kontrakt v2: sledzenie (lista PELNY/TYLKO_STAN o dlugosci listy punktow)')
    elif not sl or sl[0] != 'PELNY' or any(a == 'TYLKO_STAN' and c == 'PELNY' for a, c in zip(sl, sl[1:])):
        b.append('kontrakt v2: sledzenie musi miec postac PELNY+ TYLKO_STAN* (brak powrotu do PELNY)')
    return b


def sprawdz_narzedzia(kontrakt):
    """Kontrakt v2: pliki narzedzi na dysku i ZALADOWANE moduly == manifest kontraktu (lista bledow)."""
    if kontrakt.get('wersja_kontraktu', 1) != 2:
        return []
    import manifest_narzedzi_kvm3p as MN
    return MN.sprawdz(kontrakt['narzedzia']) + MN.sprawdz_zaladowane(kontrakt['narzedzia'])


def sprawdz_tozsamosc(m, kontrakt, punkt, kat_migawki=None, sciezka_kontraktu=None):
    """Akceptacja natywna: migawka musi byc natywna (nie fikstura), tozsamosci w migawce == kontrakt, uklad w migawce
    (dane, nie deklaracja) ma tozsamosc z kontraktu, punkt oczekiwany przez operatora == punkt migawki i nalezy do
    kontraktu. Kontrakt nie moze lezec wewnatrz katalogu migawki. Zwraca liste bledow (pusta = zgodne)."""
    b = []
    meta = m['meta']
    art = meta.get('artefakty') or {}
    if kat_migawki is not None and sciezka_kontraktu is not None:
        kk, km = pathlib.Path(sciezka_kontraktu).resolve(), pathlib.Path(kat_migawki).resolve()
        if km == kk.parent or km in kk.parents:
            b.append('kontrakt tozsamosci lezy wewnatrz katalogu migawki (nie jest niezalezny)')
    if m.get('wersja', WERSJA) < 2 or meta.get('tryb') != 'natywny' or 'fikstura' in art:
        b.append(f'migawka nie jest natywna (tryb {meta.get("tryb")!r}, wersja {m.get("wersja")}, fikstura {"fikstura" in art})')
    for n in ('commit', 'rodzaj_artefaktu', 'sesja', 'instrumentacja_sha256') + POLA_SHA:
        if art.get(n) != kontrakt.get(n):
            b.append(f'{n}: migawka {art.get(n)!r} != kontrakt {kontrakt.get(n)!r}')
    if kontrakt.get('wersja_kontraktu', 1) == 2:
        if art.get('narzedzia_manifest_sha256') != sha256_json(kontrakt.get('narzedzia')):
            b.append('narzedzia_manifest_sha256: migawka != manifest narzedzi kontraktu')
        if art.get('narzedzia_commit') != kontrakt.get('narzedzia_commit'):
            b.append('narzedzia_commit: migawka != kontrakt')
        b += [f'narzedzia audytu: {x}' for x in sprawdz_narzedzia(kontrakt)]
    u = meta.get('uklad') or {}
    try:
        import uklad_jadra_kvm3 as UK
        uk = UK.kanoniczny(u)
    except Exception as e:  # noqa: BLE001
        uk = f'blad: {e}'
    if uk != kontrakt.get('uklad_sha256') or u.get('uklad_sha256') != kontrakt.get('uklad_sha256'):
        b.append(f'uklad w migawce (tozsamosc liczona {str(uk)[:16]}) != kontrakt {str(kontrakt.get("uklad_sha256"))[:16]}')
    if u.get('elf_sha256') != kontrakt.get('elf_sha256'):
        b.append('uklad pochodzi z innego ELF niz kontrakt')
    if bool(u.get('diagnostyczny')) != (kontrakt.get('rodzaj_artefaktu') == 'diagnostyczny'):
        b.append('rodzaj ukladu (diagnostyczny) != rodzaj artefaktu kontraktu')
    if punkt is None or punkt not in (kontrakt.get('punkty') or []):
        b.append(f'punkt oczekiwany {punkt!r} spoza kontraktu')
    if art.get('punkt') != punkt:
        b.append(f'punkt migawki {art.get("punkt")!r} != oczekiwany {punkt!r}')
    elif punkt in (kontrakt.get('punkty') or []) and art.get('numer_punktu') != kontrakt['punkty'].index(punkt):
        b.append(f'numer punktu {art.get("numer_punktu")!r} != pozycja w kontrakcie')
    return b


def ist_z_migawki(m, cz, wej, w):
    """Inspekcja IST offline (tylko natywnie; symbol globalny_tss z ukladu ELF)."""
    import inspekcja_ist_6s5a as I
    u = m['meta']['uklad']
    sym = [(u['symbole']['globalny_tss'], 0x68, 'B', 'globalny_tss')] if 'globalny_tss' in (u.get('symbole') or {}) else []
    try:
        return I.inspekcja_ist(cz, wej, m['obszary'], m['meta']['rejestry'], sym, w)
    except Exception as e:  # noqa: BLE001
        return {'werdykt': 'NIEKOMPLETNE', 'braki': [f'{type(e).__name__}: {e}'], 'kontrole': []}


def audytuj_migawke(m, budzet_mib=None, tryb='syntetyczny', kontrakt=None, punkt=None, kat_migawki=None,
                    sciezka_kontraktu=None):
    """Audyt migawki. `werdykt` = werdykt audytu ramek + migawki (PASS/FAIL/NIEKOMPLETNE).
    `werdykt_akceptacji`: tryb syntetyczny -> 'NIE-DOTYCZY (fikstura syntetyczna)' (PASS fikstury nigdy nie jest
    akceptacja natywna); tryb natywny -> PASS tylko gdy tozsamosc zgodna z kontraktem, wszystkie obowiazkowe zrodla
    kompletne, brak konfliktow, audyt ramek PASS i inspekcja IST PASS."""
    if tryb not in TRYBY:
        raise ValueError(f'tryb {tryb!r}')
    meta = m['meta']
    wym = wymagane_zrodla(tryb, meta)
    cz, wej, braki = wej_z_migawki(m, wym)
    nar_dod = []
    if tryb == 'natywny':
        braki += [f'konflikt CPU: {k}' for k in kontrola_cpu(meta.get('cpu'))]
        _, ka = kontrola_acpi(m)
        braki += [f'konflikt ACPI/MMIO: {k}' for k in ka]
        if 'ramki-kodu' in m['obszary'] and (meta['uklad'] or {}).get('ramki_kodu'):
            nar_dod, kk = kontrola_ramek_kodu(cz, wej, m['obszary']['ramki-kodu'], meta['uklad']['ramki_kodu'])
            braki += [f'konflikt strefy kodu: {k}' for k in kk]
    if budzet_mib is not None:
        wej['budzet_pamieci_mib'] = budzet_mib
    w = A.audytuj_ramki(cz, wej)
    if braki:
        w['braki'] = braki + w['braki']
        w['werdykt'] = 'NIEKOMPLETNE'
    w['braki_migawki'] = braki
    if nar_dod:
        w['naruszenia_strefy_kodu'] = nar_dod
        w['rodzaje']['kod-U-X-na-ramce-niezapieczetowanej'] = len(nar_dod)
        if w['werdykt'] == 'PASS':
            w['werdykt'] = 'FAIL'
    w['tryb'] = tryb
    w['wymagane_zrodla'] = list(wym)
    if tryb == 'syntetyczny':
        w['werdykt_akceptacji'] = 'NIE-DOTYCZY (fikstura syntetyczna)'
        return w
    bt = sprawdz_tozsamosc(m, kontrakt, punkt, kat_migawki, sciezka_kontraktu) if kontrakt else ['brak kontraktu tozsamosci']
    w['tozsamosc'] = {'zgodna': not bt, 'bledy': bt}
    w['inspekcja_ist'] = ist_z_migawki(m, cz, wej, w)
    if bt:
        w['werdykt_akceptacji'] = 'NIEKOMPLETNE'
    elif w['werdykt'] != 'PASS':
        w['werdykt_akceptacji'] = w['werdykt']
    elif w['inspekcja_ist'].get('werdykt') != 'PASS':
        w['werdykt_akceptacji'] = 'FAIL' if w['inspekcja_ist'].get('werdykt') == 'FAIL' else 'NIEKOMPLETNE'
    else:
        w['werdykt_akceptacji'] = 'PASS'
    return w


def wynik_porownawczy(w):
    """Pola wyniku audytu porownywane miedzy sciezka zywa i offline (bez obiektow pomocniczych)."""
    pola = ('werdykt', 'rodzaje', 'klasy', 'korzenie', 'tablice', 'tablice_gorne', 'tablice_wielu_korzeni',
            'liscie_fizyczne', 'liscie_logiczne', 'konteksty_dodatkowe', 'ramki_liczone', 'wpisy_liczone',
            'wpisy_liczone_logicznie', 'max_licznik_ramki', 'segmenty_rozliczenia', 'skrot', 'rozbiezne_wpisy_jadra',
            'naruszenia', 'braki', 'kategorie_pamieci', 'model_hhdm')
    return json.loads(json.dumps({k: w.get(k) for k in pola}, sort_keys=True,
                                 default=lambda o: sorted(o) if isinstance(o, set) else str(o)))
