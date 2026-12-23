#!/usr/bin/env python3
"""6-S.5a-GPU-G4-SESSION-R2-PREP: mutacje rozdzielenia sesji i oczekiwania na exec w procedurze natywnej G4.

Mutant jest kopią procedury ładowaną wyłącznie przez uprząż offline (G4_NATIVE_MUTANT). Każdy ma wskazaną wyrocznię,
która na źródle przechodzi, a na mutancie musi zgłosić niespełnioną asercję lub błąd testu. Bez QEMU.
Użycie: mutanty_gpu_g4_session_r2_6s5a.py NOWY_KATALOG (krótka ścieżka: limit gniazda AF_UNIX 108 B)
"""
import json
import os
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from mutanty_gpu_g4_process_6s5a import ROOT, TEST_N, ZRODLO, sha, uruchom

TEST_R = ROOT / 'testy/test_6s5a_gpu_g4_session_r2.py'
N_, R_ = 'TestProcedura.', 'TestSesja.'
MUTANTY = (
    ('S1-dowolna-sesja', TEST_N, N_ + 'test_r2_jawna_sesja', "wymagaj(args and args[0] == SID,", "wymagaj(args,"),
    ('S2-sesja-domyslna', TEST_N, N_ + 'test_r2_jawna_sesja', "            args = args[1:]\n",
     "            args = args[1:] if args[1:] else ['sprawdz']\n"),
    ('S3-kontrakt-innej-sesji', TEST_N, N_ + 'test_r2_kontrakt_f1', "k['status'] == 'ZATWIERDZONY' and k['sesja'] == SID",
     "k['status'] == 'ZATWIERDZONY'"),
    ('S4-inwentarz-innej-sesji', TEST_N, N_ + 'test_r2_inwentarz_f1', "wymagaj(iw == {'sesja': SID,",
     "wymagaj(iw == {'sesja': iw['sesja'],"),
    ('S5-zatwierdzenie-innej-sesji', TEST_N, N_ + 'test_r2_zgoda_i_zatwierdzenie_f1',
     "'ZATWIERDZAM KONTRAKT I INWENTARZ', 'tryb': self.h.tryb, 'sesja': SID,",
     "'ZATWIERDZAM KONTRAKT I INWENTARZ', 'tryb': self.h.tryb, 'sesja': zat['sesja'],"),
    ('S6-zgoda-innej-sesji', TEST_N, N_ + 'test_r2_zgoda_i_zatwierdzenie_f1',
     "'AUTORYZUJE JEDNA SESJE', 'tryb': self.h.tryb, 'sesja': SID,",
     "'AUTORYZUJE JEDNA SESJE', 'tryb': self.h.tryb, 'sesja': self.zgoda['sesja'],"),
    ('S7-istniejace-katalogi', TEST_N, N_ + 'test_r2_istniejace_katalogi',
     "wymagaj(set(p.name for p in self.ns.iterdir()) == ocz,", "wymagaj(set(p.name for p in self.ns.iterdir()) >= ocz,"),
    ('S8-zuzycie-innej-sesji', TEST_N, N_ + 'test_r2_zuzycie_f1', "z == dict(self.tozsamosc(z['nonce']), start=",
     "z == dict(self.tozsamosc(z['nonce']), sesja=z['sesja'], start="),
    ('S9-predykaty-sesji-historycznej', TEST_N, N_ + 'test_r2_dossier_przechwycone_jako_f1',
     "poprzednia, F.SESJA = F.SESJA, SID", "poprzednia = F.SESJA"),
    ('S10-obserwacje-sesji-historycznej', TEST_N, N_ + 'test_r2_tozsamosc_w_dowodach', "'syntetyczny', sesja=SID)",
     "'syntetyczny', sesja=F.SESJA)"),
    ('S11-akceptacja-bez-zapisu-exec', TEST_N, N_ + 'test_r2_zapis_exec',
     "            diag['oczekiwanie_exec']['stan'] == 'GOTOWY' and\n", ""),
    ('S12-bez-oczekiwania-exec', TEST_R, 'TestExec', "        elif cmd['wartosc']:\n", "        elif True:\n"),
    ('S13-oczekiwanie-bez-limitu-odmowy', TEST_R, 'TestExec', "            stan = 'LIMIT'\n", "            stan = 'GOTOWY'\n"),
    ('S14-projekt-dowolny', TEST_R, R_ + 'test_projekt_zmieniony', "wymagaj(p == dict(czytaj(b), sesja=SID,",
     "wymagaj(True or p == dict(czytaj(b), sesja=SID,"),
    ('S15-przestrzen-dowolna', TEST_R, R_ + 'test_host_na_przestrzeni_historycznej',
     "host.ns == ROOT / '.brb-build' / SID\n", "host.ns\n"),
    ('S16-stala-polityki-nieprzywrocona', TEST_R, R_ + 'test_sesja_predykatow_przywracana',
     "        F.SESJA = poprzednia\n", "        pass\n"),
)


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    kat = pathlib.Path(sys.argv[1]).absolute()
    kat.mkdir(parents=True)
    tekst = ZRODLO.read_text()
    pliki = (ZRODLO, TEST_N, TEST_R, pathlib.Path(__file__).resolve())
    zr = {str(p.relative_to(ROOT)): sha(p) for p in pliki}
    wyn = []
    for nr, (n, test, wyrocznia, a, b) in enumerate(MUTANTY, 1):
        rek = {'id': n, 'wyrocznia': wyrocznia, 'wynik': 'NIEWAZNY'}
        wyn.append(rek)
        if tekst.count(a) == 1:
            m = kat / f'{n}.py'
            m.write_text(tekst.replace(a, b, 1))
            for tryb in ('baza', 'mutant'):
                env = dict(os.environ, G4_NATIVE_TESTY=str(kat / f'{tryb[0]}{nr:02d}'))
                env.pop('G4_NATIVE_MUTANT', None)
                if tryb == 'mutant':
                    env['G4_NATIVE_MUTANT'] = str(m)
                log = kat / f'{n}-{tryb}.log'
                rek[tryb] = uruchom(test, env, log, [wyrocznia])
                rek[tryb + '_przebieg'] = 'Ran ' in log.read_text()
            if rek['baza'] == 0 and rek['baza_przebieg'] and rek['mutant_przebieg']:
                rek['wynik'] = 'WYKRYTY' if rek['mutant'] == 1 else 'PRZEZYL'
        print(n, rek['wynik'], flush=True)
    if {str(p.relative_to(ROOT)): sha(p) for p in pliki} != zr:
        raise SystemExit('Zmiana źródła w trakcie kampanii')
    pods = {k: sum(m['wynik'] == k for m in wyn) for k in ('WYKRYTY', 'PRZEZYL', 'NIEWAZNY')}
    (kat / 'wynik.json').write_text(json.dumps({'zrodla': zr, 'mutanty': wyn, 'podsumowanie': pods}, ensure_ascii=False, indent=1))
    print(json.dumps(pods))
    return 0 if pods['WYKRYTY'] == len(MUTANTY) else 1


if __name__ == '__main__':
    sys.exit(main())
