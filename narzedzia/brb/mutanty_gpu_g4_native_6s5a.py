#!/usr/bin/env python3
"""Mutacje bramek nowej procedury wykonywane wyłącznie przez izolowaną uprząż testową."""
import hashlib
import json
import os
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
ZRODLO = ROOT / 'narzedzia/brb/procedura_gpu_g4_native_6s5a.py'
TEST = ROOT / 'testy/test_6s5a_gpu_g4_native_prep.py'
MUTANTY = (
    ('zgoda', 'test_obca_zgoda', "wymagaj(self.zgoda == {", "wymagaj(True or self.zgoda == {"),
    ('inwentarz', 'test_niepelny_inwentarz_zatwierdzony', "wymagaj(iw == {", "wymagaj(True or iw == {"),
    ('profil', 'test_obcy_profil_zatwierdzony', "k['argv_szablon'] == p['argv_szablon'] == PR.SZABLON_ARGV",
     "p['argv_szablon'] == PR.SZABLON_ARGV"),
    ('launcher', 'test_launcher', "k.w(True if kod['kod'] == 0 else None if", "k.w(True if True else None if"),
    ('straznik', 'test_straznik', "k.w(pd['wynik'] == 'OK' and", "k.w("),
    ('kod', 'test_kod_decyzji', "wymagaj(d['kod'] == rc == KODY.get(d['decyzja']) and", "wymagaj("),
    ('pochodzenie', 'test_syntetyczny_naglowek', "k.w(d.get('tryb') == self.h.tryb and", "k.w(True or d.get('tryb') == self.h.tryb and"),
    ('promocja', 'test_pozytywny', "'AKCEPTACJA-NATYWNA' if self.natywny else 'AKCEPTACJA-TESTOWA')\n        return dict",
     "'AKCEPTACJA-NATYWNA')\n        return dict"),
    ('publikacja', 'test_blad_publikacji_inwentarza',
     "zapisz(self.wyniki / 'inwentarz-koncowy.json', koncowy)\n        zapisz(decyzja, d)",
     "zapisz(decyzja, d)\n        zapisz(self.wyniki / 'inwentarz-koncowy.json', koncowy)"),
)


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def main():
    if len(sys.argv) != 2:
        print('Wymagany nowy katalog kampanii mutacji')
        return 2
    kat = pathlib.Path(sys.argv[1]).absolute()
    kat.mkdir(parents=True, exist_ok=False)
    tekst = ZRODLO.read_text()
    wyn = []
    for i, (n, test, a, b) in enumerate(MUTANTY, 1):
        assert tekst.count(a) == 1, n
        mutant = kat / f'{n}.py'
        mutant.write_text(tekst.replace(a, b, 1))
        for tryb, pref in (('bazowy', 'b'), ('mutant', 'm')):
            # Krótkie ścieżki są niezbędne dla gniazda AF_UNIX.
            for nr in range(i, 100):
                dane = kat.parent / f'{pref}{nr:02d}'
                if not dane.exists():
                    break
            else:
                raise RuntimeError('Brak wolnej krótkiej ścieżki kampanii')
            env = dict(os.environ, G4_NATIVE_TESTY=str(dane))
            env.pop('G4_NATIVE_MUTANT', None)
            if tryb == 'mutant':
                env['G4_NATIVE_MUTANT'] = str(mutant)
            r = subprocess.run([sys.executable, '-B', str(TEST), f'TestProcedura.{test}'],
                               env=env, capture_output=True, text=True, timeout=120)
            log = kat / f'{n}-{tryb}.log'
            log.write_text(r.stdout + r.stderr)
            # Wykrycie oznacza niespełnioną asercję testu, a nie błąd importu czy infrastruktury.
            ok = r.returncode == 0 if tryb == 'bazowy' else r.returncode == 1 and 'FAILED (failures=1)' in r.stderr
            wyn.append({'mutacja': n, 'test': test, 'tryb': tryb, 'kod': r.returncode, 'zgodny': ok,
                        'sha256': sha(ZRODLO if tryb == 'bazowy' else mutant), 'dane': str(dane), 'log': str(log)})
            print(f'{n}, {tryb}: {"ZGODNY" if ok else "NIEZGODNY"}', flush=True)
    (kat / 'wyniki.json').write_text(json.dumps(wyn, indent=2, ensure_ascii=False))
    return 0 if all(x['zgodny'] for x in wyn) else 1


if __name__ == '__main__':
    sys.exit(main())
