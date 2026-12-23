#!/usr/bin/env python3
"""Faza 6-S.5a-AUD-R: testy korekt niezaleznego przegladu (deterministyczne, bez QEMU).

  I*  defekt R1 - tozsamosc artefaktow: tryb syntetyczny / natywny, kontrakt niezalezny od migawki, brak / niezgodne
      tozsamosci, podmiana artefaktu, zly punkt, zla sesja, podmiana fikstury na natywna, kontrakt w katalogu migawki;
  A*  defekt R2 - atrybucja: brak PMM (dokladne odtworzenie), ta sama migawka, rozne sesje / domeny, wolne poza
      domena, przydzialy wyjasnione / niewyjasnione, alias liczbowy nieautoryzowany, przynaleznosc gornej polowy,
      zdarzenia diagnostyczne (pochodzenie, przepelnienie, nieuzbrojony), kody wyjscia;
  C*  kompletnosc i zasoby migawki: zrodla usuniete z manifestu, nieznane obszary, manifest ponad limit (przed
      odczytem), budzet wejscia zbiorczego, schemat dlugosci, konflikty surowych rekordow SHM / generacji / strefy kodu /
      ACPI-MMIO / CPU.
Uzycie: test_aud_r_6s5a.py KATALOG_ROBOCZY [KATALOG_MODULOW]
"""
import contextlib
import copy
import io
import json
import os
import pathlib
import shutil
import struct
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, sys.argv[2] if len(sys.argv) > 2 else str(KORZEN / 'narzedzia/brb'))
sys.path.insert(1, str(KORZEN / 'testy'))
import audyt_tablic as A  # noqa: E402
import migawka_6s5a as M  # noqa: E402
import audyt_offline_6s5a as O  # noqa: E402
import atrybucja_tablic_6s5a as T  # noqa: E402
import fikstura_kvm3 as F  # noqa: E402

ROB = pathlib.Path(sys.argv[1])
ROB.mkdir(parents=True, exist_ok=False)
KON = ROB / 'kontrakty'
KON.mkdir()
ok = fail = 0


def _wyjatek(typ, e, tb):
    # wyjatek w testowanym kodzie = niespelniona wlasnosc (FAIL), nie blad infrastruktury
    import traceback
    miejsce = traceback.extract_tb(tb)[-1] if tb else None
    print(f'FAIL wyjatek {typ.__name__}: {e} @ {miejsce.filename.rsplit("/", 1)[-1] if miejsce else "?"}:{miejsce.lineno if miejsce else "?"}')
    print(f'[6S5A-AUD-R] ok={ok} fail={fail + 1}')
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


def bezpiecznie(fn):
    try:
        return fn()
    except Exception as e:  # noqa: BLE001
        return f'wyjatek {type(e).__name__}: {e}'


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


def przelicz(kat):
    man = json.loads((kat / 'manifest.json').read_text())
    for n in list(man['pliki']):
        b = (kat / n).read_bytes()
        man['pliki'][n] = {'sha256': M.sha256(b), 'dlugosc': len(b)}
    (kat / 'manifest.json').write_bytes(M.json_det(man))


def kopia(z, nazwa):
    d = ROB / nazwa
    shutil.copytree(z, d)
    return d


def zmien_meta(kat, fn):
    meta = json.loads((kat / 'metadane.json').read_text())
    fn(meta)
    (kat / 'metadane.json').write_bytes(M.json_det(meta))
    przelicz(kat)


def usun_zrodla(kat, nazwy):
    man = json.loads((kat / 'manifest.json').read_text())
    for n in nazwy:
        man['zrodla'].pop(n, None)
        if man['pliki'].pop(f'obszar-{n}.bin', None) is not None:
            (kat / f'obszar-{n}.bin').unlink()
    (kat / 'manifest.json').write_bytes(M.json_det(man))


def kontrakt_plik(k, nazwa):
    p = KON / nazwa
    F.kontrakt_do_pliku(k, p)
    return p


def wynik(p):
    return json.loads(pathlib.Path(p).read_text())


IST_PASS = lambda m, cz, wej, w: {'werdykt': 'PASS', 'braki': [], 'kontrole': [], 'atrapa': True}  # noqa: E731

# ======================================================================== swiat bazowy (maly: 2 korzenie, 20 tys. lisci)
N = F.Natywna(2, 20000)
SW = (N.s, N.wej)
m0 = M.zbierz_migawke(N.zrodlo(), N.u, N.dodatki())
sprawdz(all(z['kompletne'] for z in m0['zrodla'].values()), f'baza: zrodla kompletne {[n for n, z in m0["zrodla"].items() if not z["kompletne"]]}')
NAT = ROB / 'nat-K0'
M.zapisz_migawke(m0, NAT)
K_OK = kontrakt_plik(N.kontrakt(), 'ok.json')

# ---- I1: natywny, zgodny kontrakt; IST zastapiona atrapa PASS -> akceptacja PASS, kod 0; bez atrapy IST tego swiata FAIL
stara = M.ist_z_migawki
M.ist_z_migawki = IST_PASS
try:
    kod = cli(O, NAT, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i1.json')
finally:
    M.ist_z_migawki = stara
w = wynik(ROB / 'i1.json')
sprawdz(kod == 0 and w['werdykt'] == 'PASS' and w['wynik']['tozsamosc']['zgodna'] and w['tryb'] == 'natywny',
        f'I1 natywny zgodny: kod {kod} {w["werdykt"]} {w.get("wynik", {}).get("braki", [])[:3]}')
kod = cli(O, NAT, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i1b.json')
sprawdz(kod == 1 and wynik(ROB / 'i1b.json')['werdykt'] == 'FAIL', 'I1b IST swiata (zerowy TSS) -> FAIL akceptacji')
# ---- I2: odtworzenie R1 - artefakty = {} (manifest przeliczony) -> natywnie NIEKOMPLETNE
d = kopia(NAT, 'i2-bez-artefaktow')
zmien_meta(d, lambda m: m.__setitem__('artefakty', {}))
kod = cli(O, d, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i2.json')
w = wynik(ROB / 'i2.json')
sprawdz(kod == 2 and w['werdykt'] == 'NIEKOMPLETNE' and not w['wynik']['tozsamosc']['zgodna'], f'I2 artefakty puste: kod {kod}')
kod = cli(O, d, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'i2s.json')
sprawdz(kod == 10 and wynik(ROB / 'i2s.json')['werdykt'] == 'PASS-SYNTETYCZNY', f'I2s ta sama migawka syntetycznie: kod {kod} (nigdy 0)')
# ---- I3: podmiana fikstury syntetycznej na natywna
ms = M.zbierz_migawke(N.zrodlo(), N.u, dict(N.dodatki(), tryb='syntetyczny', artefakty=dict(N.artefakty(), fikstura='pomiar')))
SYN = ROB / 'syn-K0'
M.zapisz_migawke(ms, SYN)
kod = cli(O, SYN, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i3.json')
sprawdz(kod == 2 and any('nie jest natywna' in b for b in wynik(ROB / 'i3.json')['wynik']['tozsamosc']['bledy']),
        f'I3 fikstura -> natywna: kod {kod}')
d = kopia(SYN, 'i3b-tryb-podmieniony')
zmien_meta(d, lambda m: (m.__setitem__('tryb', 'natywny'), m['artefakty'].pop('fikstura')))
M.ist_z_migawki = IST_PASS
try:
    kod = cli(O, d, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i3b.json')
finally:
    M.ist_z_migawki = stara
sprawdz(kod == 0, f'I3b uwaga: migawka z identycznymi danymi i tozsamosciami jest nierozroznialna (granica zaufania) kod {kod}')
# ---- I4: kontrakt - brak, niepelny, bledny format; argumenty
sprawdz(cli(O, NAT, '--tryb', 'natywny', '--wyjscie', ROB / 'i4a.json') == 64 and not (ROB / 'i4a.json').exists(), 'I4a brak --kontrakt')
sprawdz(cli(O, NAT, '--tryb', 'syntetyczny', '--kontrakt', K_OK, '--wyjscie', ROB / 'i4b.json') == 64, 'I4b syntetyczny z kontraktem')
sprawdz(cli(O, NAT, '--wyjscie', ROB / 'i4c.json') == 64 and not (ROB / 'i4c.json').exists(), 'I4c offline bez --tryb: odmowa (64)')
for pole in ('commit', 'elf_sha256', 'stripped_sha256', 'iso_sha256', 'efi_sha256', 'uklad_sha256', 'adapter_sha256', 'sesja', 'punkty'):
    k = N.kontrakt()
    k.pop(pole)
    p = kontrakt_plik(k, f'bez-{pole}.json')
    kod = cli(O, NAT, '--tryb', 'natywny', '--kontrakt', p, '--punkt', 'K0-baza', '--wyjscie', ROB / f'i4-{pole}.json')
    sprawdz(kod == 2 and 'kontrakt tozsamosci odrzucony' in wynik(ROB / f'i4-{pole}.json').get('odrzucona', ''), f'I4 brak pola {pole}: kod {kod}')
p = kontrakt_plik(N.kontrakt(instrumentacja_sha256='4' * 64), 'prod-z-instrumentacja.json')
sprawdz(cli(O, NAT, '--tryb', 'natywny', '--kontrakt', p, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i4i.json') == 2,
        'I4i kontrakt produkcyjny z instrumentacja odrzucony')
# ---- I5: kazda niezgodna tozsamosc -> NIEKOMPLETNE
for pole, wart in (('commit', 'a' * 40), ('elf_sha256', 'a' * 64), ('stripped_sha256', 'a' * 64), ('iso_sha256', 'a' * 64),
                   ('efi_sha256', 'a' * 64), ('adapter_sha256', 'a' * 64), ('sesja', 'inna'), ('uklad_sha256', 'a' * 64)):
    p = kontrakt_plik(N.kontrakt(**{pole: wart}), f'zly-{pole}.json')
    M.ist_z_migawki = IST_PASS
    try:
        kod = cli(O, NAT, '--tryb', 'natywny', '--kontrakt', p, '--punkt', 'K0-baza', '--wyjscie', ROB / f'i5-{pole}.json')
    finally:
        M.ist_z_migawki = stara
    sprawdz(kod == 2 and wynik(ROB / f'i5-{pole}.json')['werdykt'] == 'NIEKOMPLETNE', f'I5 niezgodne {pole}: kod {kod}')
p = kontrakt_plik(N.kontrakt(rodzaj_artefaktu='diagnostyczny', instrumentacja_sha256='4' * 64), 'diag.json')
sprawdz(cli(O, NAT, '--tryb', 'natywny', '--kontrakt', p, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i5d.json') == 2,
        'I5d migawka produkcyjna vs kontrakt diagnostyczny')
# ---- I6: podmiana artefaktu - uklad z innego ELF / uklad zmieniony przy zachowanym polu uklad_sha256
d = kopia(NAT, 'i6a-inny-elf')
zmien_meta(d, lambda m: m['uklad'].__setitem__('elf_sha256', 'f' * 64))
kod = cli(O, d, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i6a.json')
sprawdz(kod == 2 and any('innego ELF' in b or 'uklad w migawce' in b for b in wynik(ROB / 'i6a.json')['wynik']['tozsamosc']['bledy']),
        f'I6a uklad z innego ELF: kod {kod}')
d = kopia(NAT, 'i6b-uklad-zmieniony')
zmien_meta(d, lambda m: m['uklad'].__setitem__('off_cr3', 64))
kod = cli(O, d, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i6b.json')
sprawdz(kod == 2 and any('tozsamosc liczona' in b for b in wynik(ROB / 'i6b.json')['wynik']['tozsamosc']['bledy']),
        f'I6b uklad zmieniony (tozsamosc liczona z danych, nie z pola): kod {kod}')
# ---- I7: zly punkt kontrolny
kod = cli(O, NAT, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K1-A-B-zywe', '--wyjscie', ROB / 'i7a.json')
sprawdz(kod == 2 and any('punkt migawki' in b for b in wynik(ROB / 'i7a.json')['wynik']['tozsamosc']['bledy']), f'I7a inny punkt: kod {kod}')
kod = cli(O, NAT, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K9-spoza', '--wyjscie', ROB / 'i7b.json')
sprawdz(kod == 2, f'I7b punkt spoza kontraktu: kod {kod}')
d = kopia(NAT, 'i7c-numer')
zmien_meta(d, lambda m: m['artefakty'].__setitem__('numer_punktu', 2))
sprawdz(cli(O, d, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i7c.json') == 2,
        'I7c numer punktu niezgodny z pozycja w kontrakcie')
# ---- I8: zla sesja w migawce
d = kopia(NAT, 'i8-sesja')
zmien_meta(d, lambda m: m['artefakty'].__setitem__('sesja', 'kvm-2'))
sprawdz(cli(O, d, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i8.json') == 2, 'I8 inna sesja')
# ---- I9: kontrakt wewnatrz katalogu migawki nie jest niezalezny
d = kopia(NAT, 'i9-kontrakt-wewnatrz')
p = d / 'kontrakt.json'
F.kontrakt_do_pliku(N.kontrakt(), p)
m = M.wczytaj_migawke(d)
w = M.audytuj_migawke(m, tryb='natywny', kontrakt=N.kontrakt(), punkt='K0-baza', kat_migawki=d, sciezka_kontraktu=p)
sprawdz(w['werdykt_akceptacji'] == 'NIEKOMPLETNE' and any('wewnatrz katalogu' in b for b in w['tozsamosc']['bledy']), 'I9 kontrakt w migawce')
# ---- I10: migawka v1 (historyczna fikstura) w trybie natywnym
d = kopia(NAT, 'i10-v1')
man = json.loads((d / 'manifest.json').read_text()); man['wersja'] = 1; (d / 'manifest.json').write_bytes(M.json_det(man))
sprawdz(cli(O, d, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt', 'K0-baza', '--wyjscie', ROB / 'i10.json') == 2, 'I10 v1 natywnie')
# ---- I11: audyt w trybie syntetycznym nigdy nie ustawia akceptacji natywnej
w = M.audytuj_migawke(M.wczytaj_migawke(NAT))
sprawdz(w['werdykt'] == 'PASS' and w['werdykt_akceptacji'].startswith('NIE-DOTYCZY') and 'tozsamosc' not in w, 'I11 syntetyczny')

# ======================================================================== C: kompletnosc i zasoby
for zr in ('mmio', 'shm', 'pmm-wolne', 'tablice', 'segmenty-obrazu'):
    d = kopia(NAT, f'c1-{zr}')
    usun_zrodla(d, [zr])
    w = bezpiecznie(lambda: M.audytuj_migawke(M.wczytaj_migawke(d)))
    sprawdz(isinstance(w, dict) and w['werdykt'] == 'NIEKOMPLETNE' and any(f'wymaganego zrodla {zr}' in b for b in w['braki']),
            f'C1 zrodlo {zr} usuniete z manifestu -> NIEKOMPLETNE')
for zr in ('ramki-kodu', 'acpi-madt', 'shm-obiekty', 'proc-generacje', 'cpu', 'mbi', 'shm-mapowania'):
    d = kopia(NAT, f'c2-{zr}')
    usun_zrodla(d, [zr])
    w = bezpiecznie(lambda: M.audytuj_migawke(M.wczytaj_migawke(d), tryb='natywny', kontrakt=N.kontrakt(), punkt='K0-baza'))
    if zr == 'shm-obiekty':   # osierocone tablice ramek SHM: migawka odrzucona w calosci (CLI: NIEKOMPLETNE, kod 2)
        sprawdz(isinstance(w, str) and 'BladMigawki' in w and 'osierocona' in w, f'C2 bez shm-obiekty -> migawka odrzucona {w}')
        continue
    sprawdz(isinstance(w, dict) and w['werdykt_akceptacji'] == 'NIEKOMPLETNE' and
            any(f'wymaganego zrodla {zr}' in b for b in w['braki']), f'C2 natywnie bez {zr} -> NIEKOMPLETNE {str(w)[:120] if not isinstance(w, dict) else ""}')
d = kopia(NAT, 'c3-nieznany-obszar')
(d / 'obszar-nieznany.bin').write_bytes(b'x')
man = json.loads((d / 'manifest.json').read_text())
man['pliki']['obszar-nieznany.bin'] = {'sha256': M.sha256(b'x'), 'dlugosc': 1}
man['zrodla']['nieznany'] = {'kompletne': True, 'blad': None, 'adres': None, 'dlugosc': 1}
(d / 'manifest.json').write_bytes(M.json_det(man))
w = bezpiecznie(lambda: M.wczytaj_migawke(d))
sprawdz(isinstance(w, str) and 'nieznany obszar' in w and 'nierozpoznany format' in w,
        f'C3 nieznany obszar odrzucony PRZED odczytem danych (manifest) {str(w)[:80]}')
d = kopia(NAT, 'c4-manifest-duzy')
man = json.loads((d / 'manifest.json').read_text())
(d / 'manifest.json').write_bytes(M.json_det(man)[:-2] + b' ' * (M.MAKS_MANIFEST + 10) + b'}\n')
w = bezpiecznie(lambda: M.wczytaj_migawke(d))
sprawdz(isinstance(w, str) and 'manifest' in w and 'limit' in w, f'C4 manifest ponad limit (przed odczytem) {str(w)[:80]}')
d = kopia(NAT, 'c5-budzet')
man = json.loads((d / 'manifest.json').read_text())
man['pliki']['ramki.bin']['dlugosc'] = 60 << 20
man['pliki']['obszar-mbi.bin']['dlugosc'] = 60 << 20
(d / 'manifest.json').write_bytes(M.json_det(man))
w = bezpiecznie(lambda: M.wczytaj_migawke(d))
sprawdz(isinstance(w, str) and 'budzet wejscia' in w, f'C5 suma deklarowanych dlugosci > budzet (bez odczytu danych) {str(w)[:80]}')
d = kopia(NAT, 'c6-za-duzo-plikow')
man = json.loads((d / 'manifest.json').read_text())
for i in range(M.MAKS_PLIKOW + 1):
    man['pliki'][f'obszar-shm-mapowania-p{i % 999}x{i}.bin'] = {'sha256': '0' * 64, 'dlugosc': 0}
(d / 'manifest.json').write_bytes(M.json_det(man))
w = bezpiecznie(lambda: M.wczytaj_migawke(d))
sprawdz(isinstance(w, str) and 'limit' in w, f'C6 liczba plikow ponad limit {str(w)[:80]}')
d = kopia(NAT, 'c7-schemat')
b = (d / 'obszar-shm-obiekty.bin').read_bytes()
(d / 'obszar-shm-obiekty.bin').write_bytes(b[:-64])
przelicz(d)
w = bezpiecznie(lambda: M.wczytaj_migawke(d))
sprawdz(isinstance(w, str) and 'schemat obszarow' in w and 'shm-obiekty' in w, f'C7 dlugosc obszaru niezgodna z ukladem {str(w)[:80]}')
d = kopia(NAT, 'c7b-pmm-dlugosc')
b = (d / 'obszar-pmm-wolne.bin').read_bytes()
(d / 'obszar-pmm-wolne.bin').write_bytes(b[:-4096])
przelicz(d)
sprawdz('schemat obszarow' in str(bezpiecznie(lambda: M.wczytaj_migawke(d))), 'C7b mapa PMM krotsza niz uklad')


def natywny_z(n, **kw):
    return M.audytuj_migawke(M.zbierz_migawke(n.zrodlo(), n.u, n.dodatki(**kw)), tryb='natywny', kontrakt=n.kontrakt(), punkt='K0-baza')


# ---- C8: konflikty SHM
n = F.Natywna(swiat=SW)
n.zakoduj_shm(licznik_delta=1)
w = natywny_z(n)
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('licznik mapowan' in b for b in w['braki']), 'C8a licznik mapowan obiektu != rekordy')
n = F.Natywna(swiat=SW)
n.zakoduj_shm(generacja_delta=1)
w = natywny_z(n)
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('shm_generacje' in b for b in w['braki']), 'C8b generacja obiektu != shm_generacje')
n = F.Natywna(swiat=SW)
dd = n.dodatki()
dd['shm'] = dd['shm'][:-1]
w = M.audytuj_migawke(M.zbierz_migawke(n.zrodlo(), n.u, dd), tryb='natywny', kontrakt=n.kontrakt(), punkt='K0-baza')
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('twierdzenia' in b for b in w['braki']), 'C8c twierdzenia SHM != rekonstrukcja z surowych')
n = F.Natywna(swiat=SW)
ms_ = M.zbierz_migawke(n.zrodlo(), n.u, n.dodatki())
w = M.audytuj_migawke(ms_, tryb='natywny', kontrakt=n.kontrakt(), punkt='K0-baza')
sprawdz(w['werdykt'] == 'PASS' and w['braki'] == [], f'C8d rekonstrukcja SHM zgodna {w["braki"][:3]}')
sprawdz(sorted(M.shm_z_surowych(ms_, M.wej_z_migawki(ms_)[1]['procesy'])[0]) == sorted(tuple(r) for r in N.wej['shm']),
        'C8e rekordy SHM z surowych == rekordy swiata')
# ---- C9: strefa kodu
lux = sorted(F.Natywna(swiat=SW).liscie_ux())
n = F.Natywna(swiat=SW)
n.zakoduj_ramki_kodu(pomin={lux[0]})
w = natywny_z(n)
sprawdz(w['werdykt'] == 'FAIL' and w['rodzaje'].get('kod-U-X-na-ramce-niezapieczetowanej') and
        w['naruszenia_strefy_kodu'][0]['ramka'] == hex(lux[0]), f'C9a lisc U+X na ramce niezapieczetowanej -> FAIL {w["werdykt"]}')
n = F.Natywna(swiat=SW)
n.zakoduj_ramki_kodu(licznik_delta=1)
w = natywny_z(n)
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('licznik odwolan' in b for b in w['braki']), 'C9b licznik odwolan != liscie U+X')
# ---- C10: ACPI / MMIO
n = F.Natywna(swiat=SW)
b = bytearray(n.pam[F.ACPI_MADT]); b[50] ^= 1
n.pam[F.ACPI_MADT] = bytes(b)
m = M.zbierz_migawke(n.zrodlo(), n.u, n.dodatki())
w = M.audytuj_migawke(m, tryb='natywny', kontrakt=n.kontrakt(), punkt='K0-baza')
sprawdz(not m['zrodla']['acpi-madt']['kompletne'] and w['werdykt'] == 'NIEKOMPLETNE', 'C10a suma MADT -> MMIO niekompletne')
d = kopia(NAT, 'c10b-mmio-podmienione')
zmien_meta(d, lambda m: m.__setitem__('mmio', [[0xFEE00000, 0xFEE01000]]))
w = M.audytuj_migawke(M.wczytaj_migawke(d), tryb='natywny', kontrakt=N.kontrakt(), punkt='K0-baza')
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('MADT' in b for b in w['braki']), 'C10b MMIO w metadanych != MADT')
d = kopia(NAT, 'c10c-adres-madt')
man = json.loads((d / 'manifest.json').read_text()); man['zrodla']['acpi-madt']['adres'] = 0x1000
(d / 'manifest.json').write_bytes(M.json_det(man))
w = M.audytuj_migawke(M.wczytaj_migawke(d), tryb='natywny', kontrakt=N.kontrakt(), punkt='K0-baza')
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('spoza wpisow' in b for b in w['braki']), 'C10c MADT spoza XSDT')
# ---- C11: CPU bez dowodu / niezgodny z dowodem
d = kopia(NAT, 'c11-cpu')
zmien_meta(d, lambda m: m['cpu'].__setitem__('maxphyaddr', 52))
w = M.audytuj_migawke(M.wczytaj_migawke(d), tryb='natywny', kontrakt=N.kontrakt(), punkt='K0-baza')
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('MAXPHYADDR' in b for b in w['braki']), 'C11 MAXPHYADDR != QOM')
# ---- C12: generacje procesow
d = kopia(NAT, 'c12-generacje')
(d / 'obszar-proc-generacje.bin').write_bytes(bytes(128)); przelicz(d)
w = M.audytuj_migawke(M.wczytaj_migawke(d), tryb='natywny', kontrakt=N.kontrakt(), punkt='K0-baza')
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('bez generacji' in b for b in w['braki']), 'C12 zywy proces bez generacji')
# ---- C13: wolne poza domena dostepnosci (audyt)
d = kopia(NAT, 'c13-domena')
b = bytearray((d / 'obszar-pmm-dostepne.bin').read_bytes())
i = next(i for i, x in enumerate(bytes((d / 'obszar-pmm-wolne.bin').read_bytes())) if x)
b[i] = 0
(d / 'obszar-pmm-dostepne.bin').write_bytes(bytes(b)); przelicz(d)
w = M.audytuj_migawke(M.wczytaj_migawke(d))
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('poza domena' in b for b in w['braki']), 'C13 wolne poza domena dostepnosci')

# ---- C14: zrodlo oznaczone jako niekompletne (przerwany odczyt, brak obszaru) -> NIEKOMPLETNE z jawnym brakiem
for zr in ('rejestr-vmm', 'tss', 'gdt'):
    d = kopia(NAT, f'c14-{zr}')
    man = json.loads((d / 'manifest.json').read_text())
    man['zrodla'][zr]['kompletne'] = False
    man['zrodla'][zr]['blad'] = 'odczyt przerwany (atrapa)'
    man['pliki'].pop(f'obszar-{zr}.bin')
    (d / f'obszar-{zr}.bin').unlink()
    (d / 'manifest.json').write_bytes(M.json_det(man))
    w = M.audytuj_migawke(M.wczytaj_migawke(d), tryb='natywny', kontrakt=N.kontrakt(), punkt='K0-baza')
    sprawdz(w['werdykt_akceptacji'] == 'NIEKOMPLETNE' and any(f'zrodlo {zr} niekompletne' in b for b in w['braki']),
            f'C14 zrodlo {zr} niekompletne -> jawny brak')
# ---- C14b: obszar obecny, ale zrodlo oznaczone jako niekompletne = sprzecznosc -> migawka odrzucona
d = kopia(NAT, 'c14b-sprzecznosc')
man = json.loads((d / 'manifest.json').read_text())
man['zrodla']['tss']['kompletne'] = False
(d / 'manifest.json').write_bytes(M.json_det(man))
w = bezpiecznie(lambda: M.wczytaj_migawke(d))
sprawdz(isinstance(w, str) and 'nieoznaczone' in w, f'C14b sprzecznosc obszar/zrodlo odrzucona {str(w)[:80]}')

# ======================================================================== A: atrybucja (R2)
d = kopia(NAT, 'a1-bez-pmm')
usun_zrodla(d, ['pmm-dostepne', 'pmm-wolne'])
kod = cli(T, d, d, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a1.json')
w = wynik(ROB / 'a1.json')
sprawdz(kod == 2 and w['werdykt_atrybucji'] == 'NIEKOMPLETNE' and w['ramki_przydzielone'] is None,
        f'A1 odtworzenie R2: brak PMM -> NIEKOMPLETNE kod 2 (bylo WYJASNIONE/0): kod {kod} {w["werdykt_atrybucji"]}')
kod = cli(T, NAT, NAT, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a2.json')
sprawdz(kod == 2 and any('porzadek' in b for b in wynik(ROB / 'a2.json')['braki']), f'A2 ta sama migawka: kod {kod}')
sprawdz(cli(T, NAT, NAT, '--wyjscie', ROB / 'a2b.json') == 64, 'A2b bez --tryb')


def swiat_po(n0, nieobjasniona=True, alias_u=False, gorna_wlasna=False, zdarzenia=False):
    """Swiat PO: nowy proces (PML4 + kopia dolnej czesci + dane), opcjonalnie ramka niewyjasniona / alias U liczbowy /
    wlasna tablica gornej polowy w nowym korzeniu / zdarzenia diagnostyczne."""
    s0, wej0 = n0.s, n0.wej
    sB = F.G.Swiat.__new__(F.G.Swiat)
    sB.t = copy.deepcopy(s0.t)
    sB.nast_tab = max(sB.t) + 0x1000
    sB.baza = s0.baza
    wejB = copy.deepcopy(wej0)
    k = sB.nowa()
    for i in range(256, 512):
        sB.t[k][i] = sB.t[s0.baza][i]
    if gorna_wlasna:
        sB.t[k][300] = sB.nowa() | (F.G.P | F.G.W)
    DANE, NIEWYJ, ALIAS = 0x7B000000, 0x7B001000, 0x7B002000
    sB.mapuj(k, 0x10000000, DANE, F.G.P | F.G.W | F.G.U | F.G.NX, posrednie=F.G.P | F.G.W | F.G.U)
    if alias_u:
        sB.mapuj(k, ALIAS, ALIAS, F.G.P | F.G.W | F.G.U | F.G.NX, posrednie=F.G.P | F.G.W | F.G.U)
    nowe = sorted(set(sB.t) - set(s0.t))
    wolne = bytearray(wejB['pmm']['wolne'])
    zajete = nowe + [DANE] + ([NIEWYJ] if nieobjasniona else []) + ([ALIAS] if alias_u else [])
    for pa in zajete:
        f = pa >> 12
        wolne[f >> 3] &= ~(1 << (f & 7))
    wejB['pmm']['wolne'] = bytes(wolne)
    wejB['korzenie'].append(k)
    wejB['liczba_rejestru'] += 1
    wejB['procesy'].append((max(p for p, _, _ in wejB['procesy']) + 1, 'GOTOWY', k))
    nB = F.Natywna(swiat=(sB, wejB), diagnostyczny=n0.diag)
    if zdarzenia:
        nB.zdarzenia = list(n0.zdarzenia) + [(3, pa, 0x12a000, 1) for pa in nowe] + [(1, DANE, 0x150000, 0)] + \
            ([(1, NIEWYJ, 0x160000, 0)] if nieobjasniona else [])
        nB.zakoduj_diag()
    return nB, nowe, DANE, NIEWYJ, ALIAS


def para(n0, nB, nazwa, **kw):
    a, b = ROB / f'{nazwa}-przed', ROB / f'{nazwa}-po'
    M.zapisz_migawke(M.zbierz_migawke(n0.zrodlo(), n0.u, n0.dodatki(punkt='K0-baza', numer=0, **kw)), a)
    M.zapisz_migawke(M.zbierz_migawke(nB.zrodlo(), nB.u, nB.dodatki(punkt='K1-A-B-zywe', numer=1, **kw)), b)
    return a, b


nB, nowe, DANE, NIEWYJ, ALIAS = swiat_po(N)
a, b = para(N, nB, 'a3')
kod = cli(T, a, b, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a3.json')
w = wynik(ROB / 'a3.json')
sprawdz(kod == 1 and w['werdykt_atrybucji'] == 'NIEWYJASNIONE' and w['atrybucja_przydzielonych']['niewyjasniona'] == [hex(NIEWYJ)] and
        len(w['atrybucja_przydzielonych']['tablica']) == len(nowe) and w['atrybucja_przydzielonych']['lisc'] == [hex(DANE)],
        f'A3 ramka niewyjasniona -> NIEWYJASNIONE kod 1: kod {kod} {w.get("braki")}')
sprawdz(w['nowe_wg_poziomu']['poziom4'] == 1 and 'ograniczenia' in w, 'A3b poziomy + jawne ograniczenia')
nB2, nowe2, _, _, _ = swiat_po(N, nieobjasniona=False)
a, b = para(N, nB2, 'a4')
kod = cli(T, a, b, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a4.json')
sprawdz(kod == 0 and wynik(ROB / 'a4.json')['werdykt_atrybucji'] == 'WYJASNIONE', f'A4 wszystkie przydzialy wyjasnione kod 0: {kod}')
# A1b: poprawna para (porzadek, sesja, uklad zgodne), w migawce PO usuniete tylko mapy PMM -> NIEKOMPLETNE (kod 2)
d = kopia(b, 'a1b-po-bez-pmm')
usun_zrodla(d, ['pmm-wolne', 'pmm-dostepne'])
kod = cli(T, a, d, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a1b.json')
w = wynik(ROB / 'a1b.json')
sprawdz(kod == 2 and w['ramki_przydzielone'] is None and any('pmm-wolne' in x for x in w['braki']) and
        not any('porzadek' in x for x in w['braki']), f'A1b brak PMM w parze uporzadkowanej -> NIEKOMPLETNE: kod {kod} {w.get("braki")}')
# A5: rozne sesje / zamieniona kolejnosc / rozna domena / wolne poza domena / niekompletne zrodlo
kod = cli(T, b, a, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a5a.json')
sprawdz(kod == 2 and any('porzadek' in x for x in wynik(ROB / 'a5a.json')['braki']), 'A5a zamieniona kolejnosc')
d = kopia(b, 'a5b-sesja')
zmien_meta(d, lambda m: m['artefakty'].__setitem__('sesja', 'inna'))
sprawdz(cli(T, a, d, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a5b.json') == 2, 'A5b rozne sesje')
d = kopia(b, 'a5c-domena')
bb = bytearray((d / 'obszar-pmm-dostepne.bin').read_bytes()); bb[-1] ^= 0x80
(d / 'obszar-pmm-dostepne.bin').write_bytes(bytes(bb)); przelicz(d)
kod = cli(T, a, d, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a5c.json')
sprawdz(kod == 2 and any('domena dostepnosci' in x for x in wynik(ROB / 'a5c.json')['braki']), 'A5c rozna domena dostepnosci')
d = kopia(b, 'a5d-wolne-poza')
bb = bytearray((d / 'obszar-pmm-dostepne.bin').read_bytes()); ww = (d / 'obszar-pmm-wolne.bin').read_bytes()
i = next(i for i, x in enumerate(ww) if x); bb[i] = 0
(d / 'obszar-pmm-dostepne.bin').write_bytes(bytes(bb)); przelicz(d)
a2 = kopia(a, 'a5d-przed')
(a2 / 'obszar-pmm-dostepne.bin').write_bytes(bytes(bb)); przelicz(a2)
kod = cli(T, a2, d, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a5d.json')
sprawdz(kod == 2 and any('poza domena' in x for x in wynik(ROB / 'a5d.json')['braki']) and
        wynik(ROB / 'a5d.json')['ramki_przydzielone'] is None and wynik(ROB / 'a5d.json')['zgodnosc_migawek'],
        'A5d wolne poza domena: odmowa porownania przed liczeniem przydzialow')
d = kopia(b, 'a5e-zrodlo-niekompletne')
man = json.loads((d / 'manifest.json').read_text()); man['zrodla']['mmio']['kompletne'] = False
(d / 'manifest.json').write_bytes(M.json_det(man))
sprawdz(cli(T, a, d, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a5e.json') == 2, 'A5e zrodlo obowiazkowe niekompletne')
d = kopia(b, 'a5f-uklad')
zmien_meta(d, lambda m: m['uklad'].__setitem__('vmm_maks', 256 + 0))
zmien_meta(d, lambda m: m['uklad'].__setitem__('rozmiary_symboli', {'x': 1}))
sprawdz(cli(T, a, d, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a5f.json') == 2, 'A5f rozne uklady')
# A6: alias liczbowy U=1 (VA == PA) na nowo przydzielonej ramce -> alias-nieautoryzowany, NIEWYJASNIONE
nB3, _, _, _, ALIAS = swiat_po(N, nieobjasniona=False, alias_u=True)
a, b = para(N, nB3, 'a6')
kod = cli(T, a, b, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a6.json')
w = wynik(ROB / 'a6.json')
sprawdz(kod == 1 and w['atrybucja_przydzielonych']['alias-nieautoryzowany'] == [hex(ALIAS)], f'A6 alias liczbowy U: kod {kod}')
# A7: wlasna tablica gornej polowy nowego korzenia - przynaleznosc zachowana (stare przejscie widzialo tylko 256 wpisow)
nB4, nowe4, _, _, _ = swiat_po(N, nieobjasniona=False, gorna_wlasna=True)
a, b = para(N, nB4, 'a7')
w = T.porownaj(M.wczytaj_migawke(a), M.wczytaj_migawke(b))
gorne = [t for t in w['nowe_tablice'] if t['gorna'] and t['poziom'] == 3]
sprawdz(w['werdykt_atrybucji'] == 'WYJASNIONE' and len(gorne) == 1 and len(w['nowe_tablice']) == len(nowe4),
        f'A7 tablica gornej polowy nowego korzenia wykryta: {len(gorne)} {w["werdykt_atrybucji"]}')
# A8: zdarzenia diagnostyczne
ND = F.Natywna(swiat=SW, diagnostyczny=True)
ND.zakoduj_diag()
nD, _, _, NW, _ = swiat_po(ND, zdarzenia=True)
a, b = para(ND, nD, 'a8')
w = T.porownaj(M.wczytaj_migawke(a), M.wczytaj_migawke(b))
sprawdz(w['werdykt_atrybucji'] == 'WYJASNIONE' and w['atrybucja_przydzielonych']['pochodzenie-ze-zdarzenia'] == [hex(NW)] and
        w['zdarzenia']['przydzielone_ramki_z_pochodzeniem'][hex(NW)][0]['zrodlo'] == hex(0x160000),
        f'A8a ramka z pochodzeniem ze zdarzenia {w["werdykt_atrybucji"]} {w["braki"][:2]}')
nD.zdarzenia += [(1, 0x7C000000 + i * 0x1000, 0x170000, 0) for i in range(F.DIAG_POJEMNOSC)]
nD.zakoduj_diag()
a, b = para(ND, nD, 'a8b')
w = T.porownaj(M.wczytaj_migawke(a), M.wczytaj_migawke(b))
sprawdz(w['werdykt_atrybucji'] == 'NIEKOMPLETNE' and any('PRZEPELNIENIE' in x for x in w['braki']), 'A8b przepelnienie bufora -> NIEKOMPLETNE')
nD2, _, _, _, _ = swiat_po(ND, zdarzenia=True)
nD2.uzbrojony = 0
nD2.zakoduj_diag()
a, b = para(ND, nD2, 'a8c')
w = T.porownaj(M.wczytaj_migawke(a), M.wczytaj_migawke(b))
sprawdz(w['werdykt_atrybucji'] == 'NIEKOMPLETNE' and any('nieuzbrojony' in x for x in w['braki']), 'A8c bufor nieuzbrojony -> NIEKOMPLETNE')
d = kopia(b, 'a8d-bez-bufora')
usun_zrodla(d, ['diag-zdarzenia'])
w = T.porownaj(M.wczytaj_migawke(a), M.wczytaj_migawke(d))
sprawdz(w['werdykt_atrybucji'] == 'NIEKOMPLETNE', 'A8d artefakt diagnostyczny bez bufora zdarzen')
nE, _, _, NW5, _ = swiat_po(ND, zdarzenia=True)
nE.zdarzenia = [z for z in nE.zdarzenia if z[1] != NW5] + [(5, NW5 - 0x1000, 0x180000, 2)]
nE.zakoduj_diag()
a, b = para(ND, nE, 'a8e')
w = T.porownaj(M.wczytaj_migawke(a), M.wczytaj_migawke(b))
sprawdz(w['werdykt_atrybucji'] == 'WYJASNIONE' and w['atrybucja_przydzielonych']['pochodzenie-ze-zdarzenia'] == [hex(NW5)],
        f'A8e przydzial ciagly (rodzaj 5, 2 ramki) wyjasnia ramke {w["werdykt_atrybucji"]}')
nF, _, _, _, _ = swiat_po(ND, zdarzenia=True)
nF.zakoduj_diag()
bb = bytearray(nF.pam[nF.u['symbole']['g_diag6s5ar_bufor']])
struct.pack_into('<Q', bb, 64 + 40 * 1, 7)
nF.pam[nF.u['symbole']['g_diag6s5ar_bufor']] = bytes(bb)
a, b = para(ND, nF, 'a8f')
w = T.porownaj(M.wczytaj_migawke(a), M.wczytaj_migawke(b))
sprawdz(w['werdykt_atrybucji'] == 'NIEKOMPLETNE' and any('niespojny' in x for x in w['braki']), 'A8f luka w numeracji zdarzen')
# A9: tryb natywny - kontrakt i punkty
nB5, _, _, _, _ = swiat_po(N, nieobjasniona=False)
a, b = para(N, nB5, 'a9')
kod = cli(T, a, b, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt-przed', 'K0-baza', '--punkt-po', 'K1-A-B-zywe',
          '--wyjscie', ROB / 'a9a.json')
sprawdz(kod == 0, f'A9a natywnie zgodne: kod {kod} {wynik(ROB / "a9a.json").get("braki", [])[:2]}')
kod = cli(T, a, b, '--tryb', 'natywny', '--kontrakt', K_OK, '--punkt-przed', 'K1-A-B-zywe', '--punkt-po', 'K0-baza',
          '--wyjscie', ROB / 'a9b.json')
sprawdz(kod == 2, 'A9b punkty zamienione wzgledem migawek')
kod = cli(T, a, b, '--tryb', 'natywny', '--kontrakt', kontrakt_plik(N.kontrakt(elf_sha256='0' * 64), 'a9-elf.json'),
          '--punkt-przed', 'K0-baza', '--punkt-po', 'K1-A-B-zywe', '--wyjscie', ROB / 'a9c.json')
sprawdz(kod == 2, 'A9c niezgodny ELF w kontrakcie')
# A10: migawka odrzucona (schemat) przez CLI -> kod 2
d = kopia(b, 'a10-schemat')
bb = (d / 'obszar-pmm-wolne.bin').read_bytes(); (d / 'obszar-pmm-wolne.bin').write_bytes(bb[:-8]); przelicz(d)
kod = cli(T, a, d, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a10.json')
sprawdz(kod == 2 and 'schemat' in wynik(ROB / 'a10.json').get('odrzucona', ''), f'A10 schemat -> kod 2: {kod}')
sprawdz(cli(T, a, d, '--tryb', 'syntetyczny', '--wyjscie', ROB / 'a10.json') == 2, 'A10b odmowa nadpisania wyniku')

print(f'[6S5A-AUD-R] ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
