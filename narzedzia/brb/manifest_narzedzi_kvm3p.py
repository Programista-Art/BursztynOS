#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-P: manifest tozsamosci narzedzi hosta (z zaleznosciami przechodnimi w obrebie projektu).

Zbior modulow = domkniecie przechodnie od punktow wejscia sesji KVM-3 (adapter, przechwycenie migawki, audyt offline,
inspekcja IST, atrybucja, uklad, kontrakt, uruchamiacz QEMU, nadzor zasobow): instrukcje import / from-import
(takze lokalne w funkcjach) do modulow istniejacych w narzedzia/brb/ oraz literaly 'nazwa.py' istniejace w tym katalogu
(skrypty uruchamiane podprocesem, np. straznik zasobow, polecenia audytow odroczonych). Moduly biblioteki standardowej
nie sa czescia manifestu (tozsamosc interpretera zapisywana osobno).

sprawdz(manifest, kat) - pliki na dysku == manifest; sprawdz_zaladowane(manifest, kat) - kazdy ZALADOWANY modul z kat
jest w manifeście z tym samym skrotem (wykonanie uzywa zweryfikowanych wersji, a nie tylko deklaruje je).
Uzycie: manifest_narzedzi_kvm3p.py --wyjscie MANIFEST.json   (punkty wejscia domyslne)
"""
import argparse
import ast
import hashlib
import json
import pathlib
import re
import sys

KAT = pathlib.Path(__file__).resolve().parent
WEJSCIA = ('sesja_kvm3_6s5a.py', 'migawka_6s5a.py', 'audyt_offline_6s5a.py', 'audyt_tablic.py', 'inspekcja_ist_6s5a.py',
           'atrybucja_tablic_6s5a.py', 'uklad_jadra_kvm3.py', 'kontrakt_kvm3_6s5a.py', 'uruchom_obciazenie.py',
           'manifest_narzedzi_kvm3p.py', 'granica_obrazu_kvm3v4.py',   # KVM3-V4: bramka granicy obrazu (preflight)
           'przygotowanie_kvm3v5.py',   # KVM3-V5: utwardzone przygotowanie (przeglad PT, kontrakt, weryfikacja)
           'stan_v6_6s5a.py',   # KVM3-V6: dekodowanie surowego stanu (GPU-SAFE backing, VirtIO DMA, obraz fikstury)
           'akceptacja_kvm3v6.py')   # KVM3-V6-AUD-R: obowiazkowy lancuch i decyzja koncowa akceptacji natywnej V6
RE_PY = re.compile(r'^[A-Za-z_][A-Za-z0-9_]*\.py$')


def sha256_pliku(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def zaleznosci(plik, kat):
    drzewo = ast.parse(pathlib.Path(plik).read_text(encoding='utf-8'), filename=str(plik))
    nazwy = set()
    for w in ast.walk(drzewo):
        if isinstance(w, ast.Import):
            nazwy |= {a.name.split('.')[0] for a in w.names}
        elif isinstance(w, ast.ImportFrom) and w.module and not w.level:
            nazwy.add(w.module.split('.')[0])
        elif isinstance(w, ast.Constant) and isinstance(w.value, str):
            for cz in re.split(r'[\s/\\]+', w.value):
                if RE_PY.match(cz) and (kat / cz).is_file():
                    nazwy.add(cz[:-3])
    return sorted(n for n in nazwy if (kat / f'{n}.py').is_file())


def domkniecie(wejscia=WEJSCIA, kat=KAT):
    zrobione, kolejka = set(), [w[:-3] for w in wejscia]
    while kolejka:
        n = kolejka.pop()
        if n in zrobione:
            continue
        if not (kat / f'{n}.py').is_file():
            raise FileNotFoundError(f'punkt wejscia / zaleznosc {n}.py nie istnieje w {kat}')
        zrobione.add(n)
        kolejka += [z for z in zaleznosci(kat / f'{n}.py', kat) if z not in zrobione]
    return sorted(f'{n}.py' for n in zrobione)


def zbuduj(wejscia=WEJSCIA, kat=KAT):
    return {'format': 'bursztyn-manifest-narzedzi-kvm3p', 'wersja': 1, 'katalog': 'narzedzia/brb',
            'wejscia': list(wejscia), 'pliki': {p: sha256_pliku(kat / p) for p in domkniecie(wejscia, kat)}}


def sprawdz(manifest, kat=KAT):
    b = []
    if not isinstance(manifest, dict) or manifest.get('format') != 'bursztyn-manifest-narzedzi-kvm3p' or \
            not isinstance(manifest.get('pliki'), dict) or not manifest['pliki']:
        return ['manifest narzedzi: format / pusta lista plikow']
    for p, h in sorted(manifest['pliki'].items()):
        if not RE_PY.match(p):
            b.append(f'manifest narzedzi: niepoprawna nazwa {p!r}')
            continue
        f = kat / p
        if not f.is_file():
            b.append(f'narzedzie {p}: brak pliku')
        elif sha256_pliku(f) != h:
            b.append(f'narzedzie {p}: skrot na dysku != manifest')
    try:
        brak = sorted(set(domkniecie(manifest.get('wejscia') or WEJSCIA, kat)) - set(manifest['pliki']))
    except (OSError, SyntaxError, ValueError) as e:
        brak = [f'blad analizy zaleznosci: {e}']
    b += [f'zaleznosc spoza manifestu: {p}' for p in brak]
    return b


def sprawdz_zaladowane(manifest, kat=KAT, moduly=None):
    """Kazdy zaladowany modul pochodzacy z kat musi byc w manifeście z identycznym skrotem."""
    b = []
    pliki = (manifest or {}).get('pliki') or {}
    for nazwa, mod in sorted((moduly if moduly is not None else sys.modules).items()):
        f = getattr(mod, '__file__', None)
        if not f:
            continue
        f = pathlib.Path(f).resolve()
        if f.parent != kat.resolve():
            continue
        if f.name not in pliki:
            b.append(f'zaladowany modul {f.name} spoza manifestu')
        elif sha256_pliku(f) != pliki[f.name]:
            b.append(f'zaladowany modul {f.name}: skrot != manifest')
    return b


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--wyjscie', required=True)
    o = a.parse_args()
    m = zbuduj()
    with open(o.wyjscie, 'x', encoding='utf-8') as f:
        json.dump(m, f, indent=1, sort_keys=True, ensure_ascii=True)
        f.write('\n')
    print(json.dumps({'plikow': len(m['pliki']), 'manifest': o.wyjscie, 'sha256': sha256_pliku(o.wyjscie)}))
    return 0


if __name__ == '__main__':
    sys.exit(main())
