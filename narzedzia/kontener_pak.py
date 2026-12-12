#!/usr/bin/env python3
"""Pakuje i rozpakowuje bundle kontenerow aplikacji (`.uak`) w formacie kontenera BZP3.

Bundla to Jednoplikowa postac kontenera UAK (docs/kontenery-uak.md). Zawartosc katalogu
/kontenery/<id>.uak/ trafia do archiwum BZP3 dokladnie w ukladzie jadro/fs/galeria_pak.h:

    0    "BZP3"
    4    u32 wersja (1)
    8    u32 liczba wpisow (1..256)
    12   u32 rozmiar tabeli
    16   u8[32] SHA-256 tabeli
    48   tabela: u8 dl_nazwy, nazwa, u32 rozmiar, u32 przesuniecie, u32 CRC-32  (dla kazdego wpisu)
    ...  dane wpisow: ciagle, w kolejnosci tabeli, bez luk i "ogona"

Separator katalogow w nazwie wpisu to '~', bo GaleriaPak::nazwa_poprawna odrzuca '/' i '\\'
(jadro/fs/galeria_pak.h:73): 'jd/edytor.bur' => wpis 'jd~edytor.bur'. Nazwa wpisu musi miec <= 63
znaki, a lacza sciezka startowa '/kontenery/<id>.uak/<sciezka>' <= 63 znaki (jadro/fs/loader.cpp:163).

Ten skrypt NIE powtarza logiki kontener.cfg - strukture pliku weryfikuje narzedzie
kontener-walidator (testy/kontener_walidator_host.cpp), ktore uzywa TEJ SAMEJ glowy co jadro
(jadro/kontener/kontener_manifest.h). Dzieki temu pakiet, ktory przeszedl tutaj, nie moze byc
odrzucony przez parser w jadrze z innego powodu niz nieczytelny plik.

Uzycie:
    kontener_pak.py spakuj  <katalog> <plik.uak>     # katalog -> archiwum
    kontener_pak.py rozpakuj <plik.uak> <katalog>    # archiwum -> drzewo plikow
    kontener_pak.py obieg    <katalog>               # spakuj + rozpakuj + porownaj bajt w bajt
    kontener_pak.py sprawdz  <katalog>|<plik.uak>    # tylko walidacja, bez zapisu
    kontener_pak.py --walidator <sciezka>            # jawna wskazanie kontener-walidator (opcja)
"""
import argparse
import hashlib
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROZMIAR_NAGLOWKA = 48
WERSJA = 1
MAKS_WPISOW = 256
MAKS_NAZWA = 63
MAKS_PLIK = 64 * 1024 * 1024
MAKS_KONTENER = 200 * 1024 * 1024
SEPARATOR = '~'
WYMAGANE = ('kontener.cfg', 'opis.aplikacji')

# Mirrors KontenerManifest::rozszerzenie_dozwolone (jadro/kontener/kontener_manifest.h).
DOZWOLONE_ROZSZERZENIA = {'bur', 'cfg', 'aplikacji', 'png', 'btp', 'bmp', 'md', 'txt', 'ttf', 'otf', 'pak'}
# Mirrors KontenerManifest::znak_segmentu.
DOZWOLONE_ZNAKI = set('abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.')


class BladPakowania(Exception):
    pass


def segment_poprawny(nazwa: bytes) -> bool:
    if not nazwa or nazwa in (b'.', b'..'):
        return False
    return all(chr(c) in DOZWOLONE_ZNAKI for c in nazwa)


def nazwa_wpisu_poprawna(nazwa: str) -> bool:
    b = nazwa.encode('utf-8')
    if not 1 <= len(b) <= MAKS_NAZWA:
        return False
    if any(c < 0x20 or c == 0x7F for c in b):
        return False
    return all(segment_poprawny(s) for s in b.split(SEPARATOR.encode()))


def rozszerzenie_dozwolone(nazwa: str) -> bool:
    if '.' not in nazwa or nazwa.startswith('.'):
        return False
    return nazwa.rsplit('.', 1)[1].lower() in DOZWOLONE_ROZSZERZENIA


def zbierz_wpisy(katalog: Path):
    """Drzewo -> [(nazwa_wpisu, bajty)], deterministycznie (koleno po nazwie, bez rozrozniania liter)."""
    if not katalog.is_dir():
        raise BladPakowania(f'brak katalogu: {katalog}')
    wpisy = []
    for sciezka in sorted(katalog.rglob('*'), key=lambda p: (str(p.relative_to(katalog)).lower(), p.name.lower())):
        if sciezka.is_symlink():
            raise BladPakowania(f'dowiazanie symboliczne niedozwolone: {sciezka.name}')
        if not sciezka.is_file():
            continue
        wzgledna = sciezka.relative_to(katalog).as_posix()
        nazwa = wzgledna.replace('/', SEPARATOR)
        if not nazwa_wpisu_poprawna(nazwa):
            raise BladPakowania(f'nazwa wpisu poza dozwolona ({len(nazwa)} znakow): {wzgledna}')
        if not rozszerzenie_dozwolone(nazwa):
            raise BladPakowania(f'rozszerzenie niedozwolone: {wzgledna}')
        dane = sciezka.read_bytes()
        if not dane:
            # Jadro odrzuca wpis o rozmiarze 0 (galeria_pak.h:148) - pakiet musilby byc nieczytelny.
            raise BladPakowania(f'plik pusty, a kontener BZP3 nie niesie zerowych wpism: {wzgledna}')
        if len(dane) > MAKS_PLIK:
            raise BladPakowania(f'plik poza limitem {MAKS_PLIK} B: {wzgledna}')
        wpisy.append((nazwa, dane))
    if not wpisy:
        raise BladPakowania(f'katalog nie zawiera plikow: {katalog}')
    if len(wpisy) > MAKS_WPISOW:
        raise BladPakowania(f'za wiele plikow ({len(wpisy)} > {MAKS_WPISOW})')
    if sum(len(d) for _, d in wpisy) > MAKS_KONTENER - ROZMIAR_NAGLOWKA:
        raise BladPakowania(f'za duza zawartosc (limit kontenera {MAKS_KONTENER} B)')
    return wpisy


def zbuduj(wpisy):
    tabela_dl = sum(1 + len(n.encode('utf-8')) + 12 for n, _ in wpisy)
    poz = ROZMIAR_NAGLOWKA + tabela_dl
    tabela = bytearray()
    for nazwa, dane in wpisy:
        b = nazwa.encode('utf-8')
        tabela += bytes([len(b)]) + b + struct.pack('<III', len(dane), poz, zlib.crc32(dane) & 0xFFFFFFFF)
        poz += len(dane)
    naglowek = b'BZP3' + struct.pack('<III', WERSJA, len(wpisy), len(tabela)) + hashlib.sha256(bytes(tabela)).digest()
    return naglowek + bytes(tabela) + b''.join(d for _, d in wpisy)


def czytaj_blob(blob: bytes):
    """Blob -> [(nazwa, bajty)] z pelna walidacja struktury (odpornie na dowolne bajty)."""
    if len(blob) < ROZMIAR_NAGLOWKA:
        raise BladPakowania('plik za maly na naglowek BZP3')
    if blob[:4] != b'BZP3':
        raise BladPakowania('zla sygnatura (oczekiwano BZP3)')
    wersja, liczba, tabela_dl = struct.unpack('<III', blob[4:16])
    if wersja != WERSJA:
        raise BladPakowania(f'nieznana wersja kontenera: {wersja}')
    if not 1 <= liczba <= MAKS_WPISOW:
        raise BladPakowania(f'liczba wpisow poza zakresem: {liczba}')
    if ROZMIAR_NAGLOWKA + tabela_dl > len(blob):
        raise BladPakowania('tabela poza plikiem')
    tabela = blob[ROZMIAR_NAGLOWKA:ROZMIAR_NAGLOWKA + tabela_dl]
    if hashlib.sha256(tabela).digest() != blob[16:48]:
        raise BladPakowania('suma SHA-256 tabeli sie nie zgadza')
    wpisy, i, oczekiwane = [], 0, ROZMIAR_NAGLOWKA + tabela_dl
    for numer in range(liczba):
        if i >= len(tabela):
            raise BladPakowania(f'wpis {numer}: tabela skrocona')
        dl = tabela[i]
        i += 1
        if not 1 <= dl <= MAKS_NAZWA or i + dl + 12 > len(tabela):
            raise BladPakowania(f'wpis {numer}: nazwa poza zakresem')
        nazwa = tabela[i:i + dl].decode('utf-8', errors='replace')
        i += dl
        rozmiar, przesuniecie, crc = struct.unpack('<III', tabela[i:i + 12])
        i += 12
        if nazwa.find('/') >= 0 or nazwa.find('\\') >= 0:
            raise BladPakowania(f'wpis {numer}: niedozwolony separator w nazwie')
        if not nazwa_wpisu_poprawna(nazwa):
            raise BladPakowania(f'wpis {numer}: nieprawidlowa nazwa {nazwa!r}')
        if not rozszerzenie_dozwolone(nazwa):
            raise BladPakowania(f'wpis {numer}: niedozwolone rozszerzenie {nazwa!r}')
        if rozmiar == 0 or rozmiar > MAKS_PLIK:
            raise BladPakowania(f'wpis {nazwa}: rozmiar {rozmiar}')
        if przesuniecie != oczekiwane:
            raise BladPakowania(f'wpis {nazwa}: nieciagly uklad danych')
        if oczekiwane + rozmiar > len(blob):
            raise BladPakowania(f'wpis {nazwa}: dane poza plikiem')
        dane = blob[przesuniecie:przesuniecie + rozmiar]
        if zlib.crc32(dane) & 0xFFFFFFFF != crc:
            raise BladPakowania(f'wpis {nazwa}: CRC-32 danych sie nie zgadza')
        oczekiwane += rozmiar
        wpisy.append((nazwa, dane))
    if i != len(tabela):
        raise BladPakowania('tabela nie zuzyta w calosci')
    if oczekiwane != len(blob):
        raise BladPakowania('ogon bajtow po ostatnim wpisie')
    if len({n.lower() for n, _ in wpisy}) != len(wpisy):
        raise BladPakowania('duplikaty nazw (bez rozroznienia wielkosci liter)')
    return wpisy


def rozpisz(wpisy, cel: Path):
    if cel.exists() and any(cel.iterdir()):
        raise BladPakowania(f'katalog docelowy nie jest pusty: {cel}')
    cel.mkdir(parents=True, exist_ok=True)
    for nazwa, dane in wpisy:
        # Te same predykaty co przy pakowaniu: rozpakowanie nie moze zapisac pliku, ktorego
        # parser jadrowy i tak by nie przyjal (escapowanie nazwy, dlugosc > 63, obce rozszerzenie).
        if not nazwa_wpisu_poprawna(nazwa) or not rozszerzenie_dozwolone(nazwa):
            raise BladPakowania(f'wpis poza katalogiem docelowym lub poza dozwolona nazwa: {nazwa}')
        sciezka = cel.joinpath(*nazwa.split(SEPARATOR))
        sciezka.parent.mkdir(parents=True, exist_ok=True)
        sciezka.write_bytes(dane)


def porownaj_drzewa(a: Path, b: Path):
    def zestaw(katalog):
        return {p.relative_to(katalog).as_posix(): p.read_bytes() for p in katalog.rglob('*') if p.is_file()}
    lewe, prawe = zestaw(a), zestaw(b)
    if lewe.keys() != prawe.keys():
        brak = set(lewe) ^ set(prawe)
        raise BladPakowania(f'roznice w liscie plikow: {sorted(brak)}')
    for nazwa in sorted(lewe):
        if lewe[nazwa] != prawe[nazwa]:
            raise BladPakowania(f'roznica bajtowa: {nazwa}')
    return len(lewe)


def znajdz_walidator(jawna):
    if jawna:
        return Path(jawna)
    tu = Path(__file__).resolve().parent.parent
    for kandydat in (tu / '.uak-test' / 'kontener-walidator', tu / '.uak-test' / 'kontener-walidator.exe',
                     tu / '.bsf-test' / 'kontener-walidator'):
        if kandydat.exists():
            return kandydat
    return None


def waliduj_bundl(katalog: Path, walidator):
    for n in WYMAGANE:
        if not (katalog / n).is_file():
            raise BladPakowania(f'brak wymaganego pliku: {n}')
    cfg = (katalog / 'kontener.cfg').read_bytes()
    if len(cfg) > 16384:
        raise BladPakowania(f'kontener.cfg poza limitem 16384 B: {len(cfg)} B')
    for plik in katalog.rglob('opis.aplikacji'):
        # Jadro czyta opis.aplikacji do bufora 2048 B i odczytuje 2047 (jadro/fs/loader.cpp:2005).
        if len(plik.read_bytes()) > 2047:
            raise BladPakowania(f'opis.aplikacji poza limitem 2047 B bufora loadera: {plik}')
    if walidator is None:
        print('UWAGA: nie znaleziono kontener-walidator - kontener.cfg nie zostal sprawdzony parserem jadrowym')
        return
    wynik = subprocess.run([str(walidator), str(katalog)], capture_output=True, text=True)
    sys.stdout.write(wynik.stdout)
    if wynik.returncode != 0:
        raise BladPakowania(f'kontener.cfg odrzucony: {wynik.stdout.strip()}')


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('tryb', choices=['spakuj', 'rozpakuj', 'obieg', 'sprawdz'])
    ap.add_argument('wejscie', type=Path)
    ap.add_argument('wyjscie', type=Path, nargs='?')
    ap.add_argument('--walidator', help='sciezka do kontener-walidator (testy/kontener_walidator_host.cpp)')
    args = ap.parse_args()
    walidator = znajdz_walidator(args.walidator)

    if args.tryb == 'spakuj':
        if not args.wyjscie:
            raise SystemExit('spakuj potrzebuje pliku wyjsciowego')
        wpisy = zbierz_wpisy(args.wejscie)
        waliduj_bundl(args.wejscie, walidator)
        blob = zbuduj(wpisy)
        args.wyjscie.parent.mkdir(parents=True, exist_ok=True)
        args.wyjscie.write_bytes(blob)
        print(f'spakowano {len(wpisy)} plikow, {len(blob)} B -> {args.wyjscie}')
        return 0

    if args.tryb == 'rozpakuj':
        if not args.wyjscie:
            raise SystemExit('rozpakuj potrzebuje katalogu wyjsciowego')
        rozpakuj_archiwum(args.wejscie, args.wyjscie)
        print(f'rozpakowano do {args.wyjscie}')
        return 0

    if args.tryb == 'obieg':
        wpisy = zbierz_wpisy(args.wejscie)
        waliduj_bundl(args.wejscie, walidator)
        blob = zbuduj(wpisy)
        with tempfile.TemporaryDirectory() as tmp:
            t = Path(tmp)
            (t / 'bundla.uak').write_bytes(blob)
            rozpakuj_do = t / 'drzewo'
            rozpisz(czytaj_blob((t / 'bundla.uak').read_bytes()), rozpakuj_do)
            plikow = porownaj_drzewa(args.wejscie, rozpakuj_do)
        print(f'OBIEG OK: {plikow} plikow bajt w bajt, archiwum {len(blob)} B, sha256 {hashlib.sha256(blob).hexdigest()[:16]}')
        return 0

    # sprawdz
    if args.wejscie.is_dir():
        wpisy = zbierz_wpisy(args.wejscie)
        waliduj_bundl(args.wejscie, walidator)
        blob = zbuduj(wpisy)
        czytaj_blob(blob)
        print(f'SPRAWDZ OK: {len(wpisy)} plikow, {len(blob)} B')
    else:
        wpisy = czytaj_blob(args.wejscie.read_bytes())
        print(f'SPRAWDZ OK: {len(wpisy)} plikow, {args.wejscie.stat().st_size} B')
    return 0


def rozpakuj_archiwum(archiwum: Path, katalog: Path):
    rozpisz(czytaj_blob(archiwum.read_bytes()), katalog)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except BladPakowania as e:
        print(f'BLAD: {e}', file=sys.stderr)
        sys.exit(2)
