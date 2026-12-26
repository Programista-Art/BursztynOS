#!/usr/bin/env python3
"""Faza 5: deterministyczny generator BRB.CFG (podzbior: jeden wpis, moduly).

Wynik zalezy WYLACZNIE od argumentow: stala kolejnosc kluczy, LF, ASCII, bez znacznikow czasu i sciezek hosta.
Generator sam waliduje dane tymi samymi regulami co parser BRB (rozruch/brb/wspolne/konfiguracja.cpp) i odmawia
zapisu konfiguracji, ktorej BRB by nie przyjal.

Przyklad:
  generuj_brb_cfg.py --wyjscie BRB.CFG --wideo 1280x720 --odswiezanie 60 \
      --modul '\\boot\\tapety.pak:tapety.pak:wymagany'
"""
import argparse
import re
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))   # takze przy imporcie jako brb.* (verify_bsf_iso.py)
from waliduj_iso_brb import stala_brb  # noqa: E402

MAKS_PLIK = stala_brb('wspolne/konfiguracja.h', 'CFG_FAZA5_MAKS_ROZMIAR')
MAKS_WIERSZ = 255
MAKS_SCIEZKA = 96
MAKS_MODULY = 8
MAKS_PARAMETRY = 16
MAKS_TYTUL = 47
MAKS_ETYKIETA = 63
JADRO_DOMYSLNE = '\\boot\\system_operacyjny.bin'

RE_SKLADNIK = re.compile(r'^[A-Za-z0-9._-]+$')
RE_PARAMETR = re.compile(r'^bursztyn\.[a-z0-9](?:[a-z0-9.]*[a-z0-9])?=[A-Za-z0-9._-]{1,32}$')
RE_WIDEO = re.compile(r'^[0-9]{3,4}x[0-9]{3,4}$')


def blad(t):
    raise SystemExit(f'generuj_brb_cfg: BLAD: {t}')


def sciezka_poprawna(s):
    if len(s) > MAKS_SCIEZKA or not s.startswith('\\boot\\'):
        return False
    skl = s[1:].split('\\')
    return all(RE_SKLADNIK.match(x) and x not in ('.', '..') for x in skl)


def etykieta_poprawna(e):
    return 0 < len(e) <= MAKS_ETYKIETA and all(0x21 <= ord(c) <= 0x7E for c in e)


def generuj(tytul, jadro, parametry, moduly):
    if not (0 < len(tytul) <= MAKS_TYTUL) or not all(0x20 <= ord(c) <= 0x7E for c in tytul):
        blad(f'niepoprawny tytul: {tytul!r}')
    if not sciezka_poprawna(jadro):
        blad(f'niepoprawna sciezka jadra: {jadro!r}')
    if len(parametry) > MAKS_PARAMETRY:
        blad('za duzo parametrow')
    nazwy = [p.split('=', 1)[0] for p in parametry]
    for p in parametry:
        if not RE_PARAMETR.match(p) or '..' in p.split('=', 1)[0]:
            blad(f'niedozwolony parametr: {p!r}')
    if len(set(nazwy)) != len(nazwy):
        blad('powtorzony parametr')
    if len(moduly) > MAKS_MODULY:
        blad('za duzo modulow')
    etykiety = [m[1] for m in moduly]
    if len(set(etykiety)) != len(etykiety):
        blad('powtorzona etykieta modulu')
    w = ['# Bursztynowy Program Rozruchowy - konfiguracja (wygenerowana: narzedzia/brb/generuj_brb_cfg.py)',
         '# Format: docs/brb/faza-5-eksperymentalne-iso.md. Nie edytowac recznie.',
         'wersja = 1',
         f'tytul = {tytul}',
         f'jadro = {jadro}']
    if parametry:
        w.append('linia = ' + ' '.join(parametry))
    for sc, et, wym in moduly:
        if not sciezka_poprawna(sc):
            blad(f'niepoprawna sciezka modulu: {sc!r}')
        if not etykieta_poprawna(et):
            blad(f'niepoprawna etykieta: {et!r}')
        w.append(f'modul = {sc} {et} {"wymagany" if wym else "opcjonalny"}')
    for x in w:
        if len(x) > MAKS_WIERSZ:
            blad(f'wiersz za dlugi ({len(x)} B)')
    tekst = '\n'.join(w) + '\n'
    if len(tekst.encode('ascii')) > MAKS_PLIK:
        blad('plik za duzy')
    return tekst


def main():
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--wyjscie', required=True)
    a.add_argument('--tytul', default='Bursztyn OS (BRB eksperymentalny)')
    a.add_argument('--jadro', default=JADRO_DOMYSLNE)
    a.add_argument('--wideo', default='1280x720')
    a.add_argument('--odswiezanie', type=int, default=60)
    a.add_argument('--parametr', action='append', default=[], help='dodatkowy parametr bursztyn.<nazwa>=<wartosc>')
    a.add_argument('--modul', action='append', default=[], help='SCIEZKA:ETYKIETA:wymagany|opcjonalny')
    o = a.parse_args()
    if not RE_WIDEO.match(o.wideo):
        blad(f'niepoprawny tryb wideo: {o.wideo!r}')
    if not 24 <= o.odswiezanie <= 240:
        blad(f'niepoprawne odswiezanie: {o.odswiezanie}')
    parametry = [f'bursztyn.refresh={o.odswiezanie}', f'bursztyn.video={o.wideo}'] + o.parametr
    moduly = []
    for m in o.modul:
        cz = m.rsplit(':', 2)
        if len(cz) != 3 or cz[2] not in ('wymagany', 'opcjonalny'):
            blad(f'niepoprawny --modul: {m!r}')
        moduly.append((cz[0], cz[1], cz[2] == 'wymagany'))
    tekst = generuj(o.tytul, o.jadro, parametry, moduly)
    with open(o.wyjscie, 'w', encoding='ascii', newline='\n') as f:
        f.write(tekst)
    return 0


if __name__ == '__main__':
    sys.exit(main())
