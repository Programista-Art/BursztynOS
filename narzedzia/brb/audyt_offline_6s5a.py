#!/usr/bin/env python3
"""Faza 6-S.5a-AUD(-R): ponowny audyt ramek z migawki offline (bez QMP, bez maszyny wirtualnej).

Uzycie:
  audyt_offline_6s5a.py MIGAWKA --tryb syntetyczny --wyjscie WYNIK.json [--budzet-mib 640]
  audyt_offline_6s5a.py MIGAWKA --tryb natywny --kontrakt KONTRAKT.json --punkt ID --wyjscie WYNIK.json [--budzet-mib 640]

Tryb jest OBOWIAZKOWY (6-S.5a-AUD-R, defekt R1): tryb syntetyczny dotyczy fikstur hosta - jego PASS jest raportowany
jako 'PASS-SYNTETYCZNY' (kod 10), nigdy jako akceptacja natywna. Tryb natywny wymaga kontraktu tozsamosci dostarczonego
NIEZALEZNIE od migawki (plik operatora poza katalogiem migawki) i identyfikatora oczekiwanego punktu kontrolnego;
tozsamosci zapisane w samej migawce nie sa wzorcem. Brak/niezgodnosc tozsamosci => NIEKOMPLETNE.
Granica zaufania: zgodnosc SHA-256 z kontraktem potwierdza spojnosc ze ZNANYM wzorcem, nie autentycznosc wobec strony,
ktora moze podmienic zarowno dane, jak i wzorzec.

Wynik: JSON (plik nie moze istniec - dowodow nie nadpisujemy). Kody:
  0 = PASS akceptacji natywnej, 10 = PASS-SYNTETYCZNY (fikstura), 1 = FAIL, 2 = NIEKOMPLETNE (w tym migawka odrzucona,
  brak/niezgodnosc tozsamosci), 3 = blad wewnetrzny (wynik NIEKOMPLETNE zapisany), 130 = przerwanie (NIEKOMPLETNE zapisane),
  64 = bledne argumenty. Przerwanie nigdy nie daje PASS.
"""
import argparse
import hashlib
import json
import pathlib
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import audyt_tablic as A  # noqa: E402
import migawka_6s5a as M  # noqa: E402

KOD = {'PASS': 0, 'PASS-SYNTETYCZNY': 10, 'FAIL': 1}


def zapisz(sciezka, wynik):
    tekst = json.dumps(wynik, indent=1, sort_keys=True, ensure_ascii=False,
                       default=lambda o: sorted(o) if isinstance(o, set) else str(o))
    with open(sciezka, 'x', encoding='utf-8') as f:
        f.write(tekst + '\n')


def main():
    a = argparse.ArgumentParser()
    a.add_argument('migawka')
    a.add_argument('--wyjscie', required=True)
    a.add_argument('--tryb', choices=M.TRYBY)
    a.add_argument('--kontrakt')
    a.add_argument('--punkt')
    a.add_argument('--budzet-mib', type=int, default=None)
    o = a.parse_args()
    if o.tryb is None or (o.tryb == 'natywny' and (not o.kontrakt or not o.punkt)) or \
            (o.tryb == 'syntetyczny' and (o.kontrakt or o.punkt)):
        print('odmowa: wymagany --tryb; natywny wymaga --kontrakt i --punkt; syntetyczny ich nie przyjmuje', file=sys.stderr)
        return 64
    if pathlib.Path(o.wyjscie).exists():
        print(f'odmowa: {o.wyjscie} istnieje', file=sys.stderr)
        return 2
    audytor = hashlib.sha256(pathlib.Path(A.__file__).read_bytes()).hexdigest()
    baza = {'migawka': str(o.migawka), 'audytor_sha256': audytor, 'migawka_modul_sha256':
            hashlib.sha256(pathlib.Path(M.__file__).read_bytes()).hexdigest(), 'format': M.FORMAT,
            'wersja_formatu': M.WERSJA, 'tryb': o.tryb, 'czas_start': time.strftime('%F %T')}
    try:
        kontrakt = None
        if o.tryb == 'natywny':
            kontrakt, bk = M.wczytaj_kontrakt_tozsamosci(o.kontrakt)
            baza['kontrakt'] = {'sciezka': str(o.kontrakt), 'bledy': bk, 'punkt_oczekiwany': o.punkt,
                                'sha256': hashlib.sha256(pathlib.Path(o.kontrakt).read_bytes()).hexdigest()
                                if pathlib.Path(o.kontrakt).is_file() else None}
            if bk:
                raise M.BladMigawki('kontrakt tozsamosci odrzucony: ' + '; '.join(bk))
        m = M.wczytaj_migawke(o.migawka)
        t0 = time.monotonic()
        w = M.audytuj_migawke(m, o.budzet_mib, o.tryb, kontrakt, o.punkt, o.migawka, o.kontrakt)
        w.pop('_liczone', None)
        if o.tryb == 'syntetyczny':
            werdykt = 'PASS-SYNTETYCZNY' if w['werdykt'] == 'PASS' else w['werdykt']
        else:
            werdykt = w['werdykt_akceptacji']
        baza.update(manifest_sha256=m['manifest_sha256'], zrodla=m['zrodla'], czas_audytu_s=round(time.monotonic() - t0, 2),
                    wynik=w, werdykt_audytu=w['werdykt'], werdykt=werdykt)
    except M.BladMigawki as e:
        baza.update(werdykt='NIEKOMPLETNE', wynik=None, odrzucona=str(e))
    except KeyboardInterrupt:
        baza.update(werdykt='NIEKOMPLETNE', wynik=None, przerwano=True)
        zapisz(o.wyjscie, baza)
        return 130
    except Exception as e:  # noqa: BLE001
        baza.update(werdykt='NIEKOMPLETNE', wynik=None, blad=f'{type(e).__name__}: {e}')
        zapisz(o.wyjscie, baza)
        return 3
    zapisz(o.wyjscie, baza)
    print(json.dumps({'werdykt': baza['werdykt'], 'tryb': o.tryb, 'odrzucona': baza.get('odrzucona'),
                      'rodzaje': (baza.get('wynik') or {}).get('rodzaje')}, ensure_ascii=False))
    return KOD.get(baza['werdykt'], 2)


if __name__ == '__main__':
    sys.exit(main())
