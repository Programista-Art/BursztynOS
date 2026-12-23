#!/usr/bin/env python3
"""
Faza 6-S.5a-IST: kampania mutacyjna produkcyjnego jadro/mm/stosy_awaryjne.h przeciw testy/test_6s5a_ist_host.cpp.

Kazdy mutant to JEDNA zamiana tekstowa (stary fragment musi wystapic dokladnie raz). Mutant jest kompilowany do
katalogu nakladki (wczesniej na sciezce -I niz jadro/mm) i uruchamiany z ASan/UBSan. Klasyfikacja:
  WYKRYTY      - test zakonczony kodem 1 z co najmniej jedna linia "FAIL" (wyrocznia testu),
  SANITIZER    - przerwanie przez ASan/UBSan (nie liczone jako wykrycie wyroczni, raportowane osobno),
  PRZEZYL      - test przeszedl (kod 0),
  NIEKOMPILUJE - blad kompilacji (mutant niewazny - nie liczony),
  ROWNOWAZNY?  - przezyl i ma w tabeli uzasadnienie rownowaznosci (oceniane indywidualnie w raporcie).
Oryginal musi przejsc jako pierwszy, inaczej kampania jest przerwana. Wszystkie logi zostaja w katalogu wyjscia.

Uzycie: python3 -I narzedzia/brb/mutanty_6s5a_ist.py KATALOG_WYJSCIA
"""
import json
import os
import shutil
import subprocess
import sys

NAGLOWEK = 'jadro/mm/stosy_awaryjne.h'
TEST = 'testy/test_6s5a_ist_host.cpp'
FLAGI = ['-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Wshadow', '-Werror', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']

# (id, opis, stary, nowy, uzasadnienie_rownowaznosci_lub_None)
MUTANTY = [
    ('M01-mapuje-straznika', 'mapuje dolnego straznika (alias pierwszej ramki stosu)',
     'if (!o.mapuj(podstawa(region, i) + j * STRONA, s.ramki[i][j])) {',
     'if (!o.mapuj(podstawa(region, i) + j * STRONA, s.ramki[i][j]) || (j == 0 && !o.mapuj(straznik_dolny(region, i), s.ramki[i][j]))) {',
     None),
    ('M02-bez-nx', 'usuwa wymaganie NX strony stosu',
     '    if (o.nx_wymagany() && !e.nx) return false;\n', '', None),
    ('M03-dostep-user', 'akceptuje efektywny dostep Ring 3',
     'if (!e.obecna || e.user || !e.zapis', 'if (!e.obecna || !e.zapis', None),
    ('M04-zly-szczyt', 'szczyt stosu przesuniety o 16 B',
     'constexpr uint64_t szczyt(uint64_t region, uint32_t i) { return podstawa(region, i) + ROZMIAR_STOSU; }',
     'constexpr uint64_t szczyt(uint64_t region, uint32_t i) { return podstawa(region, i) + ROZMIAR_STOSU - 16; }', None),
    ('M04b-publikuje-podstawe', 'publikuje podstawe zamiast szczytu',
     'if (!o.publikuj_ist(ist, szczyt(s.region, i))', 'if (!o.publikuj_ist(ist, podstawa(s.region, i))', None),
    ('M05-zly-indeks-ist', 'zamienia przypisanie IST (#DF <-> #MC)',
     'constexpr uint32_t indeks_ist(uint32_t i) { return i + 1; }',
     'constexpr uint32_t indeks_ist(uint32_t i) { return 3 - i; }', None),
    ('M05b-ist-od-zera', 'indeks IST od 0 (IST0 = brak przelaczenia stosu)',
     'constexpr uint32_t indeks_ist(uint32_t i) { return i + 1; }',
     'constexpr uint32_t indeks_ist(uint32_t i) { return i; }', None),
    ('M06-off-by-one-strona', 'stos zaczyna sie od strony straznika (brak straznika dolnego)',
     'constexpr uint64_t podstawa(uint64_t region, uint32_t i) { return baza_slotu(region, i) + ROZMIAR_STRAZNIKA; }',
     'constexpr uint64_t podstawa(uint64_t region, uint32_t i) { return baza_slotu(region, i); }', None),
    ('M07-ignoruje-blad-mapowania', 'ignoruje wynik mapowania',
     'if (!o.mapuj(podstawa(region, i) + j * STRONA, s.ramki[i][j])) {',
     'if (((void)o.mapuj(podstawa(region, i) + j * STRONA, s.ramki[i][j]), false)) {', None),
    ('M08-publikuje-bez-kanarka', 'publikuje stos z uszkodzonym kanarkiem',
     '    if (!kanarki_poprawne(o, s)) return Wynik::BLAD_KANARKA;\n', '', None),
    ('M08b-publikuje-nieprzygotowany', 'publikacja bez kontroli stanu przygotowania',
     '    if (!s.przygotowane || s.opublikowane) return Wynik::ZLY_STAN;\n    if (!kanarki_poprawne',
     '    if (s.opublikowane) return Wynik::ZLY_STAN;\n    if (!kanarki_poprawne', None),
    ('M09-zwalnia-zmapowana', 'zwalnia ramke mimo nieudanego odmapowania',
     'if (zwrocone != pa) { ++s.ramki_zatrzymane; s.ramki[i][j] = 0; continue; }',
     'if (zwrocone != pa) { ++s.ramki_zatrzymane; }', None),
    ('M10-brak-synchronizacji', 'weryfikacja tylko w korzeniu bazowym',
     '    // 4. Weryfikacja efektywnego stanu w KAZDYM korzeniu: stos P/!U/W/NX/4K -> wlasna ramka, straznicy P=0.\n    for (uint32_t k = 0; k < korzenie; ++k) {',
     '    // 4. Weryfikacja efektywnego stanu w KAZDYM korzeniu: stos P/!U/W/NX/4K -> wlasna ramka, straznicy P=0.\n    for (uint32_t k = 0; k < 1; ++k) {', None),
    ('M10b-zajetosc-tylko-baza', 'kontrola zajetosci tylko w korzeniu bazowym',
     '    for (uint32_t k = 0; k < korzenie; ++k)\n        for (uint64_t va = region;',
     '    for (uint32_t k = 0; k < 1; ++k)\n        for (uint64_t va = region;', None),
    ('M11-nakladanie', 'dopuszcza nakladanie na sloty PID',
     'if (zakazany_koniec > zakazany_start && region < zakazany_koniec && koniec > zakazany_start) return false;',
     'if (zakazany_koniec > zakazany_start && region < zakazany_koniec && koniec > zakazany_start && false) return false;', None),
    ('M12-bez-kontroli-obrazu', 'usuwa kontrole okna obrazu',
     'if (o.w_oknie_obrazu(region, ROZMIAR_REGIONU)) return false;',
     'if (o.w_oknie_obrazu(region, ROZMIAR_REGIONU) && false) return false;', None),
    ('M13-mniejsza-pojemnosc', 'stos o jedna strone mniejszy',
     'inline constexpr uint64_t STRONY_STOSU = ROZMIAR_STOSU / STRONA;',
     'inline constexpr uint64_t STRONY_STOSU = ROZMIAR_STOSU / STRONA - 1;', None),
    ('M14-niewyrownany', 'akceptuje region niewyrownany do strony',
     'if (region == 0 || (region & (STRONA - 1)) != 0) return false;', 'if (region == 0) return false;', None),
    ('M14b-dolna-polowa', 'akceptuje region w dolnej polowie',
     '    if ((region >> 47) == 0) return false;', '    if (false) return false;', None),
    ('M14c-niekanoniczny', 'usuwa kontrole kanonicznosci',
     '    if (!kanoniczny(region) || !kanoniczny(koniec - 1)) return false;\n', '', None),
    ('M14d-przepelnienie', 'usuwa kontrole przepelnienia konca regionu',
     '    if (region > UINT64_MAX - ROZMIAR_REGIONU) return false;\n', '', None),
    ('M14e-poza-dozwolonym', 'usuwa kontrole zakresu dozwolonego',
     '    if (region < dozwolony_start || koniec > dozwolony_koniec) return false;\n', '', None),
    ('M15-bez-kontroli-ramki', 'nie sprawdza, ze strona wskazuje wlasna ramke',
     'e.duza || e.pa != pa) return false;', 'e.duza || (e.pa != pa && false)) return false;', None),
    ('M16-bez-kontroli-zajetosci', 'pomija kontrole istniejacych mapowan w slocie',
     '            if (!strona_nieobecna(o, k, va)) return Wynik::ZAJETY;',
     '            (void)strona_nieobecna(o, k, va);', None),
    ('M17-bez-odczytu-zwrotnego', 'nie weryfikuje odczytem wpisu TSS',
     ' || o.odczytaj_ist(ist) != szczyt(s.region, i))', ')', None),
    ('M18-wyciek-niezmapowanych', 'nie zwraca niezmapowanych ramek przy wycofaniu',
     '            o.zwolnij_ramke(pa);\n            s.ramki[i][j] = 0;', '            s.ramki[i][j] = 0;', None),
    ('M19-brak-wycofania-alokacji', 'brak wycofania przy braku ramki',
     '                wycofaj(o, s, 0);\n                return Wynik::BRAK_RAMKI;', '                return Wynik::BRAK_RAMKI;', None),
    ('M20-bez-straznika-dolnego', 'nie weryfikuje straznika dolnego',
     'if (!strona_nieobecna(o, k, straznik_dolny(region, i)) ||', 'if (false ||', None),
    ('M21-bez-straznika-gornego', 'nie weryfikuje straznika gornego',
     '                !strona_nieobecna(o, k, straznik_gorny(region, i))) {', '                false) {', None),
    ('M22-bez-wyrownania-16', 'usuwa kontrole wyrownania szczytu do 16',
     '        if ((szczyt(region, i) & 0xFULL) != 0) return false;\n', '',
     'szczyt = region + i*64 KiB + 36 KiB; region jest wyrownany do 4 KiB (kontrola wczesniejsza), wiec szczyt jest '
     'zawsze wyrownany do 4 KiB, a zatem do 16. Warunek nie moze byc prawdziwy dla zadnego wejscia przechodzacego '
     'kontrole wyrownania - kontrola obronna (gdyby zmieniono stale).'),
    ('M23-duza-strona', 'akceptuje duza strone', 'e.user || !e.zapis || e.duza ||', 'e.user || !e.zapis ||', None),
    ('M24-tylko-odczyt', 'akceptuje stos bez prawa zapisu', 'e.user || !e.zapis ||', 'e.user ||', None),
    ('M25-ramka-niewyrownana', 'akceptuje niewyrownana ramke PMM',
     'if (pa == 0 || (pa & (STRONA - 1)) != 0) {', 'if (pa == 0) {', None),
    ('M26-brak-kanarka', 'nie zapisuje kanarka',
     '        *reinterpret_cast<volatile uint64_t*>(p) = KANAREK;\n', '', None),
    ('M27-straznik-gorny-klasyfikacja', 'klasyfikacja nie rozpoznaje straznika gornego',
     ' || (va >= g && va < g + ROZMIAR_STRAZNIKA)) return', ' || (va >= g && va < g + ROZMIAR_STRAZNIKA && false)) return', None),
    ('M28-ignoruje-blad-publikacji', 'ignoruje wynik zapisu TSS',
     'if (!o.publikuj_ist(ist, szczyt(s.region, i)) ||', 'if (((void)o.publikuj_ist(ist, szczyt(s.region, i)), false) ||',
     'Odczyt zwrotny (o.odczytaj_ist == szczyt) jest wykonywany zawsze; publikuj_ist zwraca false wylacznie bez zapisu '
     '(tss_publikuj_ist odrzuca argumenty przed zapisem), wiec odczyt rozni sie od szczytu i wynik pozostaje '
     'BLAD_PUBLIKACJI. Rownowaznosc obserwacyjna wynika z redundantnej kontroli odczytu (M17 dowodzi, ze odczyt jest '
     'sprawdzany).'),
    ('M29-brak-wycofania-stanu', 'wycofanie nie zeruje flagi przygotowania',
     '    s.przygotowane = false;\n}', '}',
     'wycofaj() jest wywolywane wylacznie z przygotuj(), zanim s.przygotowane zostanie ustawione na true (ustawienie '
     'jest ostatnia instrukcja po sukcesie), wiec flaga jest juz false. Kontrola obronna.'),
    ('M30-podwojna-inicjalizacja', 'przygotowanie bez kontroli stanu',
     '    if (s.przygotowane || s.opublikowane) return Wynik::ZLY_STAN;\n    for (uint32_t i = 0; i < LICZBA; ++i)\n        for',
     '    for (uint32_t i = 0; i < LICZBA; ++i)\n        for',
     'Kazdy stan z przygotowane albo opublikowane = true ma wszystkie 24 ramki niezerowe (przygotowane ustawiane po '
     'zapisaniu wszystkich ramek; publikacja wymaga przygotowania i nie zeruje ramek), wiec nastepna petla '
     '(ramka != 0 => ZLY_STAN) zwraca ten sam wynik bez skutkow ubocznych. Kontrola obronna/czytelnosciowa.'),
]


def uruchom(cmd, log, env=None):
    with open(log, 'w') as f:
        p = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, env=env)
    return p.returncode


def sprawdz(katalog_inc, wyjscie, nazwa):
    exe = os.path.join(wyjscie, 't-' + nazwa)
    log_k = os.path.join(wyjscie, nazwa + '.kompilacja.log')
    log_u = os.path.join(wyjscie, nazwa + '.uruchomienie.log')
    rc = uruchom(['g++-13'] + FLAGI + ['-I' + katalog_inc, '-Ijadro/mm', '-I.', TEST, '-o', exe], log_k)
    if rc != 0:
        return 'NIEKOMPILUJE', rc, 0
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1', UBSAN_OPTIONS='halt_on_error=1')
    rc = uruchom([exe], log_u, env)
    os.unlink(exe)
    tekst = open(log_u, errors='replace').read()
    faile = sum(1 for l in tekst.splitlines() if l.startswith('FAIL '))
    if rc == 0:
        return 'PRZEZYL', rc, faile
    if faile > 0 and rc == 1:
        return 'WYKRYTY', rc, faile
    if 'Sanitizer' in tekst or 'runtime error' in tekst:
        return 'SANITIZER', rc, faile
    return 'INNY', rc, faile


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    wyjscie = sys.argv[1]
    os.makedirs(wyjscie, exist_ok=False)
    oryginal = open(NAGLOWEK).read()
    nak = os.path.join(wyjscie, 'nakladka')
    os.makedirs(nak)
    shutil.copy(NAGLOWEK, os.path.join(nak, 'stosy_awaryjne.h'))
    w, rc, f = sprawdz(nak, wyjscie, 'M00-oryginal')
    print(f'M00-oryginal: {w} rc={rc} fail={f}', flush=True)
    wyniki = [{'id': 'M00-oryginal', 'wynik': w, 'rc': rc, 'fail': f}]
    if w != 'PRZEZYL':
        print('ORYGINAL NIE PRZECHODZI - kampania przerwana')
        json.dump(wyniki, open(os.path.join(wyjscie, 'wyniki.json'), 'w'), indent=1)
        return 1
    for mid, opis, stary, nowy, uzas in MUTANTY:
        n = oryginal.count(stary)
        if n != 1:
            print(f'{mid}: BLAD DEFINICJI (wystapien {n})', flush=True)
            wyniki.append({'id': mid, 'opis': opis, 'wynik': 'BLAD_DEFINICJI', 'wystapien': n})
            continue
        tekst = oryginal.replace(stary, nowy)
        with open(os.path.join(nak, 'stosy_awaryjne.h'), 'w') as fh:
            fh.write(tekst)
        with open(os.path.join(wyjscie, mid + '.diff'), 'w') as fh:
            fh.write('--- stary\n' + stary + '\n+++ nowy\n' + nowy + '\n')
        w, rc, f = sprawdz(nak, wyjscie, mid)
        if w == 'PRZEZYL' and uzas:
            w = 'ROWNOWAZNY?'
        print(f'{mid}: {w} rc={rc} fail={f} - {opis}', flush=True)
        wyniki.append({'id': mid, 'opis': opis, 'wynik': w, 'rc': rc, 'fail': f, 'uzasadnienie': uzas})
    shutil.copy(NAGLOWEK, os.path.join(nak, 'stosy_awaryjne.h'))
    json.dump(wyniki, open(os.path.join(wyjscie, 'wyniki.json'), 'w'), indent=1, ensure_ascii=False)
    licz = {}
    for r in wyniki[1:]:
        licz[r['wynik']] = licz.get(r['wynik'], 0) + 1
    print('PODSUMOWANIE:', json.dumps(licz, ensure_ascii=False))
    zle = [r['id'] for r in wyniki[1:] if r['wynik'] not in ('WYKRYTY', 'ROWNOWAZNY?')]
    print('NIEWYKRYTE/NIEWAZNE:', zle if zle else 'brak')
    return 0 if not zle else 1


if __name__ == '__main__':
    sys.exit(main())
