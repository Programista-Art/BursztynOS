#!/usr/bin/env python3
"""Pomiar etapow startu z konsoli szeregowej `make runuefi-brb` (narzedzie hosta; niczego nie uruchamia).

W drugim terminalu, PRZED startem maszyny:
    python3 narzedzia/brb/pomiar_startu.py              mierzy kolejne starty az do zamkniecia maszyny
    python3 narzedzia/brb/pomiar_startu.py --porownaj   mediany zebranych startow: tekst i grafika

Czas liczy zegar hosta w chwili, gdy wiersz pojawia sie w logu. Zero = wybor pozycji w menu, wiec odliczanie
i namysl uzytkownika nie wchodza do wyniku. Rozdzielczosc: okolo 5 ms.
"""
import json
import statistics
import sys
import time
from pathlib import Path

DEV = Path(__file__).resolve().parents[2] / '.brb-build/local-brb-dev/workflow'
WYNIKI = DEV / 'pomiary-startu.jsonl'
WYBOR = '[BRB] wpis wybrany:'
ETAPY = (   # (nazwa, poczatek wiersza logu), w kolejnosci startu
    ('jadro wczytane z ISO', '[BRB] plik: odczytano'),
    ('jadro rozmieszczone', '[BRB] etap 4B:'),
    ('moduly wczytane, tryb obrazu ustawiony', '[BRB] 4B GOP:'),
    ('przed ExitBootServices', '[BRB] etap 4C:'),
    ('skok do jadra', '[BRB] 4C skok:'),
    ('wejscie jadra', '[ROZRUCH] Wejscie natywne'),
    ('zegar jadra', '[HPET] frequency='),
    ('siec', '[SIEC] Inicjalizacja stosu'),
    ('import multimediow', '[MUZYKA] utwory pominiete'),
    ('pulpit gotowy', '[BOOT-TELEMETRY]'),
)


class Pomiar:
    """Sklada starty z wierszy logu; kazdy zakonczony start to jeden slownik."""

    def __init__(self):
        self.uklad, self.start, self.gotowe = '?', None, []

    def podaj(self, wiersz, czas):
        if wiersz.startswith('[BRB] menu: konsola='):
            self.uklad, self.start = ('grafika' if 'uklad=graficzny' in wiersz else 'tekst'), None
        elif wiersz.startswith(WYBOR):
            rodzaj = wiersz.partition(' rodzaj=')[2].split(' ')[0]
            self.start = {'uklad': self.uklad, 'rodzaj': rodzaj, 'zero': czas, 'etapy': {}}
        elif self.start:
            for nazwa, poczatek in ETAPY:
                if wiersz.startswith(poczatek) and nazwa not in self.start['etapy']:
                    self.start['etapy'][nazwa] = round(czas - self.start['zero'], 3)
                    if nazwa == ETAPY[-1][0]:
                        del self.start['zero']
                        self.gotowe.append(self.start)
                        self.start = None
                    break


def porownaj(wpisy, wypisz=print):
    for rodzaj in sorted({w['rodzaj'] for w in wpisy}):
        grupy = {u: [w['etapy'] for w in wpisy if w['uklad'] == u and w['rodzaj'] == rodzaj] for u in ('tekst', 'grafika')}
        wypisz(f"\nWpis: {rodzaj}; starty: tekst {len(grupy['tekst'])}, grafika {len(grupy['grafika'])}; mediana [najmniej-najwiecej] w s")
        for nazwa, _ in ETAPY:
            opis = []
            for u in ('tekst', 'grafika'):
                t = [e[nazwa] for e in grupy[u] if nazwa in e]
                opis.append(f'{statistics.median(t):7.3f} [{min(t):.3f}-{max(t):.3f}]' if t else 'brak danych')
            wypisz(f'  {nazwa:40s} tekst {opis[0]:24s} grafika {opis[1]}')


def main():
    if sys.argv[1:] == ['--porownaj']:
        if not WYNIKI.is_file():
            sys.exit('Brak zapisanych pomiarow.')
        porownaj([json.loads(w) for w in WYNIKI.read_text().splitlines()])
        return
    if sys.argv[1:]:
        sys.exit(__doc__)
    logi = DEV / 'uruchomienia'
    stare = set(logi.glob('*.obciazenie.log'))
    print('Czekam na `make runuefi-brb` (Ctrl+C konczy)...', flush=True)
    while not (nowe := set(logi.glob('*.obciazenie.log')) - stare):
        time.sleep(0.05)
    log = nowe.pop()
    koniec = log.with_name(log.name.replace('.obciazenie.log', '.koniec-uruchamiacza.json'))
    pomiar, reszta, zapisane = Pomiar(), b'', 0
    with open(log, 'rb') as plik:
        while True:
            zamkniete = koniec.exists()
            dane = plik.read()
            czas = time.monotonic()
            *wiersze, reszta = (reszta + dane).split(b'\n')
            for w in wiersze:
                pomiar.podaj(w.decode('utf-8', 'replace').rstrip('\r'), czas)
            for start in pomiar.gotowe[zapisane:]:
                with open(WYNIKI, 'a') as f:
                    f.write(json.dumps(start, ensure_ascii=False) + '\n')
                print(f"\nStart: {start['uklad']}, wpis {start['rodzaj']}")
                for nazwa, t in start['etapy'].items():
                    print(f'  {nazwa:40s} {t:7.3f} s', flush=True)
                zapisane += 1
            if zamkniete and not dane:
                break
            time.sleep(0.005)


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        pass
