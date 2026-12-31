#!/usr/bin/env python3
"""Faza 6: deterministyczny generator BRB.CFG w PELNYM formacie ([globalne] + [wpis]) z inwentarza modulow.

Inwentarz: plik boot/moduly.cfg ze stagingu wytworzonego przez PRODUKCYJNE skrypty pakujace (package_bsf.py,
package_desktop_images.py, package_galeria.py, package_muzyka.py) na szablonie dwoch wpisow (Live, Instalator) -
czyli dokladnie ta sama lista module2 co w produkcyjnym ISO (bez zgadywania nazw). Generator:
  - zamienia sciezki ISO na nazwy przestrzeni podstawowej ISO 9660 (d-znaki: wielkie litery, '-' -> '_'),
  - zachowuje etykiety oczekiwane przez jadro (np. bsf/NotoColorEmoji-COLRv1.ttf),
  - oznacza jako opcjonalne WYLACZNIE zdjecia.pak / muzyka.pak / test8k.bmp (polityka BRB),
  - generuje parametry z listy dozwolonych (refresh/video; instalator: bursztyn.install=1),
  - zapisuje tez mape sciezek (zrodlo stagingu -> sciezka ISO) dla buildera ISO.
Uzycie: generuj_brb_cfg6.py --inwentarz STAGE/boot/moduly.cfg --wyjscie BRB.CFG --mapa MAPA.tsv [--wideo ... --odswiezanie ...]
"""
import argparse
import re
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))   # takze przy imporcie jako brb.* (verify_bsf_iso.py)
from waliduj_iso_brb import Blad, sprawdz_rozmiar_cfg  # noqa: E402

OPCJONALNE = {'zdjecia.pak', 'muzyka.pak', 'test8k.bmp'}
RE_DZNAK = re.compile(r'^[A-Z0-9_]+$')
WIDEO = {'800x600', '1024x768', '1280x720', '1280x800', '1366x768', '1600x900', '1920x1080', '2560x1440', '3440x1440',
         '3840x2160'}
ODSW = {60, 120, 144, 165, 240}


def blad(t):
    raise SystemExit(f'generuj_brb_cfg6: BLAD: {t}')


def sciezka_iso(sc):
    """'/czcionki/ttf/NotoColorEmoji-COLRv1.ttf' -> '/CZCIONKI/TTF/NOTOCOLOREMOJI_COLRV1.TTF' (sprawdzana)."""
    if not sc.startswith('/'):
        blad(f'sciezka spoza ISO: {sc}')
    skl = sc[1:].split('/')
    wynik = []
    for i, s in enumerate(skl):
        s = s.upper().replace('-', '_')
        if i < len(skl) - 1:
            if not RE_DZNAK.match(s):
                blad(f'katalog spoza d-znakow: {s}')
        else:
            czesci = s.split('.')
            if len(czesci) > 2 or not all(RE_DZNAK.match(c) for c in czesci if c) or s.startswith('.') or s.endswith('.'):
                blad(f'plik spoza d-znakow: {s}')
        if not 0 < len(s) <= 31:
            blad(f'skladnik za dlugi: {s}')
        wynik.append(s)
    if len(wynik) > 8:
        blad(f'za gleboka sciezka: {sc}')
    w = '/' + '/'.join(wynik)
    if len(w) > 128:
        blad(f'sciezka > 128 B: {w}')
    return w


def czytaj_inwentarz(p):
    wpisy = []
    for linia in open(p, encoding='utf-8'):
        linia = linia.strip()
        m = re.match(r'menuentry "([^"]+)"', linia)
        if m:
            wpisy.append({'nazwa': m.group(1), 'jadro': None, 'moduly': []})
            continue
        if linia.startswith('multiboot2 '):
            wpisy[-1]['jadro'] = linia.split()[1]
        elif linia.startswith('module2 '):
            cz = linia.split()
            if len(cz) != 3:
                blad(f'nieoczekiwany wiersz module2: {linia}')
            wpisy[-1]['moduly'].append((cz[1], cz[2]))
    if len(wpisy) != 2 or 'Instalator' not in wpisy[1]['nazwa']:
        blad('inwentarz: oczekiwano wpisow Live i Instalator')
    return wpisy


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--inwentarz', required=True)
    a.add_argument('--wyjscie', required=True)
    a.add_argument('--mapa', required=True)
    a.add_argument('--wideo', default='1280x720')
    a.add_argument('--odswiezanie', type=int, default=60)
    a.add_argument('--limit-czasu', type=int, default=3)
    a.add_argument('--domyslny', type=int, default=1)
    a.add_argument('--interfejs', choices=('tekst', 'grafika', 'auto'), default='tekst')
    a.add_argument('--rozmiar', type=int, help='testy limitu: dopelnij plik komentarzami do dokladnie tylu bajtow')
    o = a.parse_args()
    if o.wideo not in WIDEO or o.odswiezanie not in ODSW or not 0 <= o.limit_czasu <= 30:
        blad('parametry spoza listy dozwolonych')
    live, inst = czytaj_inwentarz(o.inwentarz)
    mapa = {}

    def iso(sc):
        w = sciezka_iso(sc)
        if w in mapa and mapa[w] != sc:
            blad(f'kolizja nazw ISO: {sc} i {mapa[w]} -> {w}')
        mapa[w] = sc
        return w

    param = f'bursztyn.refresh={o.odswiezanie} bursztyn.video={o.wideo}'
    w = ['# Bursztynowy Program Rozruchowy - konfiguracja nosnika Live (Faza 6)',
         '# Wygenerowana: narzedzia/brb/generuj_brb_cfg6.py z inwentarza produkcyjnych skryptow pakujacych.',
         '# Format: docs/brb/faza-6-pelne-srodowisko-live.md. Nie edytowac recznie.',
         '[globalne]', 'wersja_formatu = 1', f'domyslny = {o.domyslny}', f'limit_czasu = {o.limit_czasu}',
         f'grafika = {o.wideo}', 'port_szeregowy = tak']
    if o.interfejs != 'tekst':   # domyslny BRB.CFG pozostaje bajt w bajt taki jak dotad
        w.append(f'interfejs = {o.interfejs}')
    for nazwa, e, rodzaj, p in (('Uruchom Bursztyn OS', live, 'system', param),
                                ('Instalator Bursztyn OS', inst, 'instalator', 'bursztyn.install=1 ' + param)):
        etykiety = [e2 for _, e2 in e['moduly']]
        if len(set(etykiety)) != len(etykiety):
            blad(f'powtorzona etykieta w {nazwa}')
        if len(etykiety) > 32:
            blad(f'za duzo modulow w {nazwa}: {len(etykiety)}')
        w += ['', '[wpis]', f'nazwa = "{nazwa}"', f'rodzaj = {rodzaj}', f'jadro = {iso(e["jadro"])}', f'parametry = "{p}"']
        for sc, et in e['moduly']:
            w.append(f'modul = {iso(sc)} {et}' + (' opcjonalny' if et in OPCJONALNE else ''))
    w += ['', '[wpis]', 'nazwa = "Uruchom ponownie"', 'rodzaj = uruchom_ponownie']
    for x in w:
        if len(x.encode()) > 256:
            blad(f'wiersz > 256 B: {x}')
    tekst = '\n'.join(w) + '\n'
    if o.rozmiar:
        brak = o.rozmiar - len(tekst.encode())
        if brak < 0:
            blad(f'konfiguracja ma juz {len(tekst.encode())} B, wiecej niz --rozmiar {o.rozmiar}')
        tekst += ('#' * 63 + '\n') * (brak // 64) + ('#' * (brak % 64 - 1) + '\n' if brak % 64 else '')
    try:
        sprawdz_rozmiar_cfg(len(tekst.encode()))
    except Blad as e:
        blad(str(e))
    with open(o.wyjscie, 'w', encoding='utf-8', newline='\n') as f:
        f.write(tekst)
    with open(o.mapa, 'w', encoding='utf-8', newline='\n') as f:
        for k in sorted(mapa):
            f.write(f'{k}\t{mapa[k]}\n')
    print(f'[BRB-CFG6] {o.wyjscie}: Live {len(live["moduly"])} modulow, Instalator {len(inst["moduly"])} modulow, '
          f'{len(mapa)} plikow ISO')
    return 0


if __name__ == '__main__':
    sys.exit(main())
