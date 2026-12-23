#!/usr/bin/env python3
"""Faza 6-S.4 (F6): kampania mutacji testu hosta cyklu zycia SHM i sprzatania odroczonego.

Kazdy mutant to zestaw podmian tekstu (kazda: dokladnie jedno wystapienie) w KOPII zrodel w katalogu roboczym poza
drzewem repozytorium; drzewo robocze nie jest modyfikowane (sumy SHA-256 przed i po). Kompilacja: g++-13 z ASan/UBSan.
Wynik:
  WYKRYTY_ASERCJA   - test zakonczony kodem 1 z liniami FAIL (znaczaca asercja / wyrocznia tablic i PMM),
  WYKRYTY_SANITIZER - ASan/UBSan,
  PRZEZYL           - test przeszedl (mutant niewykryty),
  KOMPILACJA / LIMIT / INFRASTRUKTURA - NIE liczone jako wykrycie.
H0 = implementacja HISTORYCZNA (stan HEAD przed 6-S.4) odtworzona w strukturze po wydzieleniu: fikstura historyczna
musi na niej FAIL. Faza 6-S.5a: H0 przekazuje ramke oczekiwana (wymog sygnatury prymitywu) - nie zmienia to bledu H0
(referencje zwalniane bez usuniecia lisci przy aktywny_cr3 == false). Mutanty M14..M19: tozsamosc ramki.
Uzycie: mutanty_6s4.py KATALOG_ROBOCZY RAPORT.json
"""
import hashlib
import json
import pathlib
import shutil
import subprocess
import sys
import time

KORZEN = pathlib.Path(__file__).resolve().parents[2]
I = 'jadro/bws/shm_obiekty.inc'
S = 'jadro/bws/sprzatanie_procesu.h'
V = 'jadro/mm/vmm_odmapowanie_shm.h'
ZRODLA = [I, S, V, 'testy/test_6s4_cykl_shm_host.cpp', 'jadro/rdzen/diag6s4_wyrocznia.h']
KOMPILATOR = 'g++-13'
FLAGI = ['-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Wshadow', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all', '-fno-omit-frame-pointer', '-I.']

HIST_POSPRZATAJ_NOWE = '''void shm_posprzataj_przy_zakonczeniu(int pid, bool aktywny_cr3) {
    if (aktywny_cr3) (void)shm_odmapuj_procesu(pid, nullptr);   // niekompletne: rekordy zostaja dla schedulera
    shm_odbierz_dostep_procesu(pid);
}'''
HIST_POSPRZATAJ_STARE = '''void shm_posprzataj_przy_zakonczeniu(int pid, bool aktywny_cr3) {
    ShmMapowanie* mapy = shm_mapowania[pid];
    for (uint32_t i = 0; mapy && i < SHM_MAPOWAN_NA_PROCES; ++i) {
        ShmMapowanie& m = mapy[i];
        if (!m.aktywne) continue;
        ShmObiekt* o = shm_z_handle(m.handle);
        if (aktywny_cr3 && o) for (uint32_t p = 0; p < o->stron; ++p)
            (void)VmmOdmapujStroneWspoldzielona(reinterpret_cast<void*>(
                m.adres + static_cast<uint64_t>(p) * STRONA), o->fizyczne[p]);
        const uint32_t oi = m.obiekt;
        m = {};
        if (o && o->mapowania) --o->mapowania;
        shm_sprobuj_zwolnic(oi);
    }
    if (mapy) {
        kfree(mapy);
        shm_mapowania[pid] = nullptr;
    }
    for (uint32_t i = 0; i < SHM_OBIEKTOW_MAX; ++i) {
        if (!shm[i].aktywny) continue;
        shm[i].dostep[pid] = false;
        shm_sprobuj_zwolnic(i);
    }
}'''

MUTANTY = [
    # Fikstura historyczna: dawne posprzataj (referencje bez usuniecia lisci przy aktywny_cr3 == false), brak etapu Shm,
    # pominiete/odrzucone zniszczenie przestrzeni i tak konczy sprzatanie (oczekuje = false, PID do puli).
    ('H0-implementacja-historyczna', [
        (I, HIST_POSPRZATAJ_NOWE, HIST_POSPRZATAJ_STARE),
        (I, '    const bool komplet = shm_odmapuj_procesu(pid, przestrzen);\n    shm_odbierz_dostep_procesu(pid);\n    return komplet;',
            '    (void)przestrzen;\n    return true;'),
        (S, 'if (!p.cr3_przestrzeni(&cr3) || cr3 == 0 || !p.vmm_dostepny()) return WynikPrzestrzeni::Niepoprawna;\n    if (cr3 == p.biezacy_cr3()) return WynikPrzestrzeni::Aktywna;',
            'if (!p.cr3_przestrzeni(&cr3) || cr3 == 0 || !p.vmm_dostepny() || cr3 == p.biezacy_cr3()) return WynikPrzestrzeni::Zniszczona;'),
        (S, '    if (w == 1) return WynikPrzestrzeni::Aktywna;\n    return WynikPrzestrzeni::Niepoprawna;',
            '    p.wyczysc_przestrzen();\n    return WynikPrzestrzeni::Zniszczona;'),
    ]),
    ('M1-zwolnienie-przed-odmapowaniem', [
        (I, '        bool strony_usuniete = true;\n',
            '        { const uint32_t oi0 = m.obiekt; if (o->mapowania) --o->mapowania; const bool a0 = m.aktywne; m.aktywne = false;\n'
            '          shm_sprobuj_zwolnic(oi0); m.aktywne = a0; ++o->mapowania; }\n        bool strony_usuniete = true;\n'),
    ]),
    ('M2-referencja-bez-usuniecia-liscia', [
        (I, 'o->fizyczne[p]) < 0) { strony_usuniete = false; break; }', 'o->fizyczne[p]) < -1) { strony_usuniete = false; break; }'),
    ]),
    ('M3-przedwczesne-zakonczenie-niepoprawna-przestrzen', [
        (S, '        if (w == WynikPrzestrzeni::Niepoprawna) {', '        if (false) {'),
    ]),
    ('M3b-przedwczesne-zakonczenie-bez-etapu-shm', [
        (S, '        if (!o.odmapuj_shm()) return ponow_ograniczone(o, s);', '        (void)o.odmapuj_shm();'),
    ]),
    ('M4-podwojne-liczenie-przy-ponowieniu', [
        (I, '        if (!strony_usuniete) { komplet = false; continue; }',
            '        if (!strony_usuniete) { komplet = false; if (o->mapowania) --o->mapowania; continue; }'),
    ]),
    ('M5-przedwczesne-ponowne-uzycie-pid', [
        (S, '            o.blad_terminalny(s.etap_bledu);\n            return Krok::Blad;\n        }\n        s.etap = Etap::Gotowe;',
            '            o.blad_terminalny(s.etap_bledu);\n            o.zakoncz();\n            return Krok::Blad;\n        }\n        s.etap = Etap::Gotowe;'),
    ]),
    ('M6-brak-uniewaznienia-tlb', [
        (V, '    if (aktywna) o.uniewaznij(va);\n', ''),
    ]),
    ('M7-zwolnienie-ramki-z-zywym-uczestnikiem', [
        (I, 'if (!o.aktywny || o.mapowania != 0 || o.wiadomosci != 0) return;', 'if (!o.aktywny || o.wiadomosci != 0) return;'),
    ]),
    ('M8-pominiete-zniszczenie-konczy-sprzatanie', [
        (S, 'if (!p.cr3_przestrzeni(&cr3) || cr3 == 0 || !p.vmm_dostepny()) return WynikPrzestrzeni::Niepoprawna;',
            'if (!p.cr3_przestrzeni(&cr3) || cr3 == 0 || !p.vmm_dostepny()) return WynikPrzestrzeni::Zniszczona;'),
    ]),
    ('M9-aktywna-przestrzen-jak-zniszczona', [
        (S, '    if (cr3 == p.biezacy_cr3()) return WynikPrzestrzeni::Aktywna;', '    if (cr3 == p.biezacy_cr3()) return WynikPrzestrzeni::Zniszczona;'),
    ]),
    ('M10-odmapowanie-w-niewlasciwej-przestrzeni', [
        (I, '    if (aktywny_cr3) (void)shm_odmapuj_procesu(pid, nullptr);   // niekompletne', '    (void)shm_odmapuj_procesu(pid, nullptr);   // niekompletne'),
    ]),
    ('M11-bledy-vmm-jako-brak', [
        (V, '        if ((e & U) == 0) return Wynik::Blad;', '        if ((e & U) == 0) return Wynik::Brak;'),
    ]),
    ('M12-obcy-lisc-usuwany', [
        (V, '    if ((lisc & (U | SHARED)) != (U | SHARED)) return Wynik::Blad;', ''),
    ]),
    ('M13-ponowienia-bez-limitu', [
        (S, '    if (++s.proby < MAKS_PROB) return Krok::Ponow;', '    if (++s.proby < 250) return Krok::Ponow;'),
    ]),
    # Faza 6-S.5a - warunek wstepny: tozsamosc ramki fizycznej.
    ('M14-brak-porownania-ramki', [
        (V, '    if ((lisc & ADRES) != oczekiwana_ramka) return Wynik::Blad;', ''),
    ]),
    ('M15-shm-unmap-zla-ramka-oczekiwana', [
        (I, '* STRONA), o->fizyczne[done])) break;', '* STRONA), o->fizyczne[0])) break;'),
    ]),
    ('M16-wycofanie-zla-ramka-oczekiwana', [
        (I, '* STRONA), o->fizyczne[mapped]);', '* STRONA), o->fizyczne[0]);'),
    ]),
    ('M17-sprzatanie-zla-ramka-oczekiwana', [
        (I, '* STRONA), o->fizyczne[p]) < 0)', '* STRONA), o->fizyczne[0]) < 0)'),
    ]),
    ('M18-brak-walidacji-ramki-oczekiwanej', [
        (V, '    if (oczekiwana_ramka == 0 || (oczekiwana_ramka & ~ADRES) != 0) return Wynik::Blad;\n', ''),
    ]),
    ('M19-maska-ramki-32-bity', [
        (V, '    if ((lisc & ADRES) != oczekiwana_ramka) return Wynik::Blad;', '    if ((lisc & 0xFFFFF000ULL) != oczekiwana_ramka) return Wynik::Blad;'),
    ]),
]


def sumy():
    return {z: hashlib.sha256((KORZEN / z).read_bytes()).hexdigest() for z in ZRODLA}


def uruchom(kat, nazwa, zmiany):
    if kat.exists():
        shutil.rmtree(kat)
    for z in ZRODLA:
        (kat / z).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(KORZEN / z, kat / z)
    for plik, stare, nowe in zmiany:
        t = (kat / plik).read_text()
        if t.count(stare) != 1:
            return {'mutant': nazwa, 'wynik': 'INFRASTRUKTURA', 'szczegol': f'wzorzec {plik}: {t.count(stare)} wystapien'}
        (kat / plik).write_text(t.replace(stare, nowe))
    bin_ = kat / 'test'
    k = subprocess.run([KOMPILATOR, *FLAGI, 'testy/test_6s4_cykl_shm_host.cpp', '-o', str(bin_)], cwd=kat,
                       capture_output=True, text=True)
    if k.returncode != 0:
        return {'mutant': nazwa, 'wynik': 'KOMPILACJA', 'szczegol': k.stderr[-400:]}
    try:
        r = subprocess.run([str(bin_)], cwd=kat, capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return {'mutant': nazwa, 'wynik': 'LIMIT'}
    out = r.stdout + r.stderr
    faile = [l for l in out.splitlines() if l.startswith('FAIL')]
    if r.returncode == 0:
        wynik = 'PRZEZYL'
    elif r.returncode == 1 and faile:
        wynik = 'WYKRYTY_ASERCJA'
    elif 'Sanitizer' in out or 'runtime error' in out:
        wynik = 'WYKRYTY_SANITIZER'
    else:
        wynik = 'INFRASTRUKTURA'
    return {'mutant': nazwa, 'wynik': wynik, 'kod': r.returncode, 'liczba_fail': len(faile),
            'pierwsze_fail': faile[:4], 'podsumowanie': [l for l in out.splitlines() if l.startswith('[6S4]')]}


def main():
    kat, raport = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2])
    if KORZEN in kat.parents and '.brb-build' not in kat.parts:
        raise SystemExit('katalog roboczy musi byc poza drzewem zrodel (dozwolone .brb-build/)')
    przed = sumy()
    wyniki = []
    t0 = time.time()
    wyniki.append(uruchom(kat / 'oryginal', 'ORYGINAL', []))
    for nazwa, zmiany in MUTANTY:
        wyniki.append(uruchom(kat / nazwa, nazwa, zmiany))
        print(f"{nazwa}: {wyniki[-1]['wynik']} {wyniki[-1].get('pierwsze_fail', [''])[:1]}", flush=True)
    po = sumy()
    licz = lambda w: sum(1 for x in wyniki[1:] if x['wynik'] == w)  # noqa: E731
    pod = {'kompilator': subprocess.run([KOMPILATOR, '--version'], capture_output=True, text=True).stdout.splitlines()[0],
           'oryginal': wyniki[0]['wynik'], 'mutanty': len(MUTANTY),
           'wykryte': licz('WYKRYTY_ASERCJA') + licz('WYKRYTY_SANITIZER'), 'przezyle': licz('PRZEZYL'),
           'niepoliczone': len(MUTANTY) - licz('WYKRYTY_ASERCJA') - licz('WYKRYTY_SANITIZER') - licz('PRZEZYL'),
           'drzewo_niezmienione': przed == po, 'czas_s': round(time.time() - t0, 1), 'wyniki': wyniki}
    raport.write_text(json.dumps(pod, indent=1, ensure_ascii=False) + '\n')
    print(json.dumps({k: v for k, v in pod.items() if k != 'wyniki'}, ensure_ascii=False))
    return 0 if pod['oryginal'] == 'PRZEZYL' and pod['przezyle'] == 0 and pod['niepoliczone'] == 0 and pod['drzewo_niezmienione'] else 1


if __name__ == '__main__':
    sys.exit(main())
