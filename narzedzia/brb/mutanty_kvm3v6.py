#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V6: ukierunkowane mutacje poprawek V6 (kazdy mutant usuwa / oslabia JEDNA wlasnosc).

Kampanie:
  naglowek   - narzedzia/fixtures/diag6s5a_r6/*.h (fail-stop OBU buforow, rejestracja zwolnien z kodem PMM); fikstury:
               testy/test_magazyn_kvm3v6_host.cpp przez .brb-build/6s5a-kvm3-v6-resume/test_host.sh KATALOG_NAGLOWKOW
               (ASan/UBSan, -Werror). Kopia naglowkow w katalogu tymczasowym; drzewo nie jest modyfikowane (SHA-256).
               WYKRYTY wylacznie kod 1 (FAIL testu); kod 3 = blad kompilacji = NIE wykrycie; inne = BLAD (nie wykrycie).
  atrybucja-v6 / stan-v6 / migawka-v6 / uklad-v6 - definicje JSON dla runnera mutanty_audytora_6s5a.py z opakowaniem
               testy/mutant_modulu_kvm3v6.py (testy/test_kvm3v6.py). Kompilacja / limit czasu nie sa zabiciem (runner).
Statyczna kontrola latki r6 na kopii zrodel diagnostycznych (opcjonalnie): kolejnosc fail-stop przed scenariuszami,
brak operacji zwolnienia w srodowisku inicjalizacji, brak podwojnego liczenia opakowan zgodnosci.
Uzycie: mutanty_kvm3v6.py definicje KATALOG | mutanty_kvm3v6.py naglowek KATALOG [KOPIA_ZRODEL_DIAG]
"""
import hashlib
import json
import pathlib
import shutil
import subprocess
import sys
import tempfile

KORZEN = pathlib.Path(__file__).resolve().parents[2]
H = KORZEN / 'narzedzia/fixtures/diag6s5a_r6'
TEST_HOST = KORZEN / '.brb-build/6s5a-kvm3-v6-resume/test_host.sh'
MAG, EPO = 'diag6s5ar6_magazyn.h', 'diag6s5ar6_epoki.h'
M_NAGL = [
    ('R6H1-brak-metadanych-zatrzymania', MAG, '    *w.pa_zatrzymane = pa;', '   '),
    ('R6H2-zerowanie-przed-weryfikacja', MAG, '    for (uint64_t i = 0; i < strony; ++i) {\n',
     '    s.zeruj(va, n);\n    for (uint64_t i = 0; i < strony; ++i) {\n'),
    ('R6H3-blad-strony-ignorowany', MAG, '        if (kod) {\n            *w.strona_bledu', '        if (false && kod) {\n            *w.strona_bledu'),
    ('R6H4-ostatnia-strona-pominieta', MAG, 'i < strony; ++i', 'i + 1 < strony; ++i'),
    ('R6H5-pierwsza-strona-pominieta', MAG, 'for (uint64_t i = 0; i < strony', 'for (uint64_t i = 1; i < strony'),
    ('R6H6-translacja', MAG, 'else if (tl != pa + i * DIAG6S5AR6_STRONA)', 'else if (false && tl != pa + i * DIAG6S5AR6_STRONA)'),
    ('R6H7-nx-strony', MAG, 'else if (!m.nx) kod = DIAG6S5AR6_STRONA_BEZ_NX;', ''),
    ('R6H8-user', MAG, 'if (m.user) kod = DIAG6S5AR6_STRONA_USER;\n            else ', ''),
    ('R6H9-ro', MAG, 'else if (!m.zapis) kod = DIAG6S5AR6_STRONA_RO;', ''),
    ('R6H10-vmm-niegotowy', MAG, 'if (!s.pmm_gotowy() || !s.vmm_gotowy())', 'if (!s.pmm_gotowy())'),
    ('R6H11-hhdm-rowne-baza-pa', MAG, 'if (!va || va != baza + pa ||', 'if (!va ||'),
    ('R6H12-strona-bledu', MAG, '            *w.strona_bledu = i;\n', ''),
    ('R6H13-obraz-ponowna', MAG, '    if (o.stan_alokacji != DIAG6S5AR6_ALOKACJA_BRAK) {', '    if (false) {'),
    ('R6H14-obraz-ponowna-wskaznik', MAG, '        o.dane = nullptr;\n', ''),
    ('R6H15-obraz-publikacja-przy-bledzie', MAG, '        o.kod_bledu = kod;\n', '        o.kod_bledu = kod; o.dane = reinterpret_cast<char*>(w.va ? w.va : 1);\n'),
    ('R6H16-obraz-wymaga-pa', MAG, 'o.pa == o.pa_zatrzymane && ', ''),
    ('R6H17-obraz-wymaga-dane', MAG, 'o.kod_bledu == 0 && o.dane &&', 'o.kod_bledu == 0 &&'),
    ('R6H18-obraz-wymaga-strony-zatrzymane', MAG, 'o.strony_zatrzymane == DIAG6S5AR6_STRONY_OBRAZU);', 'true);'),
    ('R6H19-obraz-wymaga-stan', MAG, 'o.stan_alokacji == DIAG6S5AR6_ALOKACJA_GOTOWY && o.kod_bledu == 0', 'o.kod_bledu == 0'),
    ('R6H20-magazyn-ponowna', MAG, '    if (b.stan_alokacji != DIAG6S5AR6_ALOKACJA_BRAK) {', '    if (false) {'),
    ('R6H21-magazyn-wymaga-uzbrojony', MAG, 'b.uzbrojony == 1 && b.magazyn &&', 'b.magazyn &&'),
    ('R6H22-magazyn-wymaga-strony-zatrzymane', MAG, '             b.strony_zatrzymane == DIAG6S5AR6_STRONY_MAGAZYNU);', '             true);'),
    ('R6H23-magazyn-uzbrojony-przy-bledzie', MAG, '        b.kod_bledu = kod;\n', '        b.kod_bledu = kod; b.uzbrojony = 1;\n'),
    ('R6H24-linia-etykieta', MAG, 'ktory == DIAG6S5AR6_BUFOR_OBRAZ ? "obraz" : "magazyn"',
     'ktory == DIAG6S5AR6_BUFOR_OBRAZ ? "magazyn" : "magazyn"'),   # v1 (bez uzycia ktory) = blad kompilacji -Werror
    ('R6H25-linia-granica', MAG, 'for (; *t && d + 1 < rozmiar; ++t)', 'for (; *t && d < rozmiar; ++t)'),
    ('R6E1-brak-zadania-zwolnienia', EPO, '    diag6s5ar6_zapisz_w(b, ciagle ? DIAG6S5AR6_PMM_ZADANIE',
     '    if (0) diag6s5ar6_zapisz_w(b, ciagle ? DIAG6S5AR6_PMM_ZADANIE'),
    ('R6E2-kod-wnioskowany-zero', EPO, '                        zrodlo, kod);', '                        zrodlo, 0U);'),
    ('R6E3-brak-wyniku', EPO, '    diag6s5ar6_zapisz_w(b, ciagle ? DIAG6S5AR6_PMM_WYNIK', '    if (0) diag6s5ar6_zapisz_w(b, ciagle ? DIAG6S5AR6_PMM_WYNIK'),
    ('R6E4-kod-zwracany-zero', EPO, '    DIAG6S5AR6_STI(fl);\n    return kod;', '    DIAG6S5AR6_STI(fl);\n    return 0U;'),
    ('R6E5-liczba-ramek-bez-obciecia', EPO, 'ciagle ? diag6s5ar6_obetnij32(liczba) : 0U', 'ciagle ? static_cast<uint32_t>(liczba) : 0U'),
    ('R6E6-rodzaj-ciagly-jako-pojedynczy', EPO, 'ciagle ? DIAG6S5AR6_PMM_WYNIK_ZWOLNIENIA_CIAGLEGO_KOD : DIAG6S5AR6_PMM_WYNIK_ZWOLNIENIA_KOD',
     'DIAG6S5AR6_PMM_WYNIK_ZWOLNIENIA_KOD'),
    ('R6E7-tylko-stan-ignorowany', EPO, 'if (b.tryb != DIAG6S5AR6_TRYB_PELNY) {', 'if (false) {'),
    ('R6E8-przepelnienie-lacznie', EPO, '                ++b.odrzucone_lacznie;\n', ''),
    ('R6E9-przepelnienie-maska', EPO, '                    b.maska_przepelnionych |= 1ULL << (b.epoka < 63 ? b.epoka : 63);\n', ''),
    ('R6E10-sekwencja', EPO, 'const uint64_t numer = ++b.sekwencja;', 'const uint64_t numer = b.sekwencja;'),
]
M_ATR = [
    ('A6-1-wynik-bez-pary', "            if pop is None or pop['rodzaj'] != ocz or pop['pa'] != z['pa']:", "            if pop is None:"),
    ('A6-2-zadanie-bez-wyniku', "            if nast is None or nast['rodzaj'] != ocz or nast['pa'] != z['pa'] or \\",
     "            if nast is None or \\"),
    ('A6-3-wynik-formatu-4', "        wynik_poj, wynik_ciag = (10, 11) if fmt == 5 else (8, 9)", "        wynik_poj, wynik_ciag = (8, 9) if fmt == 5 else (8, 9)"),
    ('A6-4-kod-spoza-kontraktu', "        if pz not in KODY_WYNIKU:\n            return True", "        if pz > 64:\n            return True"),
    ('A6-5-zwolniona-zero', "        if pz == 0 and (pa == 0 or pa & 0xFFF or", "        if pz == 0 and (pa & 0xFFF or"),
    ('A6-6-zwolniona-niewyrownana', "        if pz == 0 and (pa == 0 or pa & 0xFFF or", "        if pz == 0 and (pa == 0 or"),
    ('A6-7-ciagle-zero-ramek', "(rz == 11 and pop is not None and pop['rodzaj'] == 6 and pop['poziom'] == 0)", "False"),
    ('A6-8-zadanie-z-poziomem', "    if rz in (1, 3, 4, 2) and pz != 0:", "    if rz in (1, 3, 4) and pz != 0:"),
    ('A6-9-magia-5', "{5: (MAGIA_DIAG5, 5), 4: (MAGIA_DIAG4, 4)}", "{5: (MAGIA_DIAG4, 4), 4: (MAGIA_DIAG4, 4)}"),
    ('A6-10-potwierdzone-kazdy-kod', "            w['potwierdzone_pojedyncze'] += 1 if z['poziom'] == 0 else 0", "            w['potwierdzone_pojedyncze'] += 1"),
    ('A6-11-ciagle-ramki-zawsze', "            if z['poziom'] == 0:\n                w['potwierdzone_ciagle'] += 1",
     "            if True:\n                w['potwierdzone_ciagle'] += 1"),
    ('A6-12-tablica-dubluje', "            if n is None or n['rodzaj'] != 2 or n['pa'] != z['pa']:", "            if True:"),
    ('A6-13-skutek-6-zwolnione', "SKUTEK_KODU = {0: 'zwolnione', 6: 'zachowane',", "SKUTEK_KODU = {0: 'zwolnione', 6: 'zwolnione',"),
    ('A6-14-skutek-5-anomalia', "4: 'anomalie', 2: 'nierozstrzygniete',\n               5: 'nierozstrzygniete'}",
     "4: 'anomalie', 2: 'nierozstrzygniete',\n               5: 'anomalie'}"),
]
M_STAN = [
    ('S6-1-licznik-rekordow', "        if licznik != len(rek):", "        if False:"),
    ('S6-2-pojemnosc', "        if licznik > maks:", "        if False:"),
    ('S6-3-nieznany-stan', "        if nieznane:", "        if False:"),
    ('S6-4-flaga-bool', "        if len(s[k]) != 1 or s[k][0] > 1:", "        if len(s[k]) != 1:"),
    ('S6-5-licznik-urzadzen', "    if licz > len(b) // r:", "    if False:"),
    ('S6-6-obraz-stan', "    if p('stan_alokacji', 4) != 1 or p('kod_bledu', 4):", "    if False:"),
    ('S6-7-obraz-pa-zatrzymane', "or p('pa_zatrzymane') != pa or", "or"),
    ('S6-8-obraz-strony', "    if n != ROZMIAR_OBRAZU or st != STRONY_OBRAZU or", "    if n != ROZMIAR_OBRAZU or"),
    ('S6-9-obraz-przedzial', "    if blad:\n        return [f'obraz fikstury: {blad}'], None", "    if False:\n        return [f'obraz fikstury: {blad}'], None"),
    ('S6-10-obraz-pmm', "        if A.bit_mapy(pmm[0], r) or not A.bit_mapy(pmm[1], r):", "        if False:"),
    ('S6-11-obraz-magia', "    if p('magia') != MAGIA_OBRAZU or p('wersja', 4) != WERSJA_OBRAZU:", "    if False:"),
    ('S6-12-brak-obszaru', "    if b is None:\n", "    if b is None and False:\n"),
    ('S6-13-uklad-brak', "    if not isinstance(sv, dict) or not sv.get('symbole') or set(sv['symbole']) != set(sv.get('rozmiary') or {}):",
     "    if not isinstance(sv, dict):"),
]
M_MIG = [
    ('MG6-1-stan-niewymagany', "WYMAGANE_DIAG5 = ('diag-zdarzenia', 'diag-magazyn', 'diag-obraz', 'stan-v6')",
     "WYMAGANE_DIAG5 = ('diag-zdarzenia', 'diag-magazyn', 'diag-obraz')"),
    ('MG6-2-obraz-niewymagany', "WYMAGANE_DIAG5 = ('diag-zdarzenia', 'diag-magazyn', 'diag-obraz', 'stan-v6')",
     "WYMAGANE_DIAG5 = ('diag-zdarzenia', 'diag-magazyn', 'stan-v6')"),
    ('MG6-3-format5-jak-4', "{5: WYMAGANE_DIAG5, 4: WYMAGANE_DIAG4}", "{5: WYMAGANE_DIAG4, 4: WYMAGANE_DIAG4}"),
    ('MG6-4-schemat-stanu', "                     'stan-v6': lambda: sum(u['stan_v6']['rozmiary'][k] for k in sorted(u['stan_v6']['symbole']))}",
     "                     }"),
]
M_UKL = [
    ('U6-1-rozmiar-obrazu', "            if rozm.get('g_diag6s5ar6_obraz') != w.get('ob_desk_rozmiar'):", "            if False:"),
    ('U6-2-braki-stanu', "            braki += [f'stan_v6: {b}' for b in sb]", "            pass"),
    ('U6-3-gpu-wielokrotnosc', "                braki.append('stan_v6: rozmiar g_gpu_drivers nie jest wielokrotnoscia sizeof(VirtioGpuDriver)')",
     "                pass"),
    ('U6-4-pojemnosc-backingu', "                braki.append('stan_v6: tablica backing_zatrzymane niezgodna z sizeof(VirtioGpuBacking) * pojemnosc')",
     "                pass"),
]
ZESTAWY = {'atrybucja-v6': (M_ATR, 'atrybucja_tablic_6s5a.py'), 'stan-v6': (M_STAN, 'stan_v6_6s5a.py'),
           'migawka-v6': (M_MIG, 'migawka_6s5a.py'), 'uklad-v6': (M_UKL, 'uklad_jadra_kvm3.py')}


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def definicje(kat):
    kat.mkdir(parents=True, exist_ok=False)
    zle = []
    for n, (d, mod) in ZESTAWY.items():
        zr = (KORZEN / 'narzedzia/brb' / mod).read_text(encoding='utf-8')
        zle += [(n, x[0], zr.count(x[1])) for x in d if zr.count(x[1]) != 1]
        if len({x[0] for x in d}) != len(d):
            zle.append((n, 'zduplikowane nazwy', 0))
        (kat / f'definicje-{n}.json').write_text(json.dumps([list(x) for x in d], ensure_ascii=False, indent=1) + '\n')
    for x in M_NAGL:
        c = (H / x[1]).read_text().count(x[2])
        if c != 1:
            zle.append(('naglowek', x[0], c))
    print(json.dumps({'liczby': dict({n: len(d) for n, (d, _) in ZESTAWY.items()}, naglowek=len(M_NAGL)),
                      'wzorce_niejednoznaczne_albo_brak': zle}, ensure_ascii=False))
    return 1 if zle else 0


def statyczne(src):
    t = (src / 'jadro/mm/pmm.cpp').read_text()
    k = (src / 'jadro/rdzen/kernel.cpp').read_text()
    i = t.index('struct Diag6s5aR6SrodowiskoJadra')
    sr = t[i:t.index('};', i)]
    zat = t[t.index('void diag6s5ar6_zatrzymanie_diagnostyczne('):]
    zat = zat[:zat.index('\n}\n')]
    kz = k[k.index('#if BURSZTYN_DIAG_6S5A_R6'):]
    return {
        'srodowisko_bez_zwolnien': 'Zwolnij' not in sr and 'zwolnij' not in sr,
        'zatrzymanie_bez_sti_petla_hlt': 'sti' not in zat and 'cli; hlt' in zat,
        'obraz_przed_diag6s4': k.index('diag6s5ar6_obraz_inicjuj();') < k.index('Diag6s4::przebieg();') and
        k.index('diag6s5ar6_obraz_wymaga_zatrzymania(') < k.index('Diag6s4::przebieg();'),
        'magazyn_przed_diag6s5a': k.index('diag6s5ar6_wymaga_zatrzymania(') < k.index('Diag6s5a::przebieg'),
        'opakowania_zgodnosci_bez_rejestracji': all(
            ('(void)' + w) in t for w in ('PmmZwolnijRamke(', 'PmmZwolnijCiagleRamki(')),
        'rejestracja_w_PmmZwolnij': t.count('diag6s5ar6_zwolnienie_w(') == 2,
        'brak_rejestratora_v4_v5': 'diag6s5ar4_uzbroj' not in t and 'diag6s5ar5_' not in t,
        'r6_w_kernelu': bool(kz),
    }


def naglowek(kat, src=None):
    kat.mkdir(parents=True, exist_ok=False)
    przed = {p.name: sha(p) for p in H.iterdir() if p.is_file()}
    tekst = {n: (H / n).read_text() for n in (MAG, EPO)}
    wyniki, przezyle = {}, []
    for nazwa, plik, a, b in M_NAGL:
        if tekst[plik].count(a) != 1:
            wyniki[nazwa] = {'stan': 'WZORZEC', 'liczba': tekst[plik].count(a)}
            przezyle.append(nazwa)
            continue
        with tempfile.TemporaryDirectory(dir='/tmp/claude-1000/s/613528955309/scratchpad') as d:
            d = pathlib.Path(d)
            for n in (MAG, EPO):
                (d / n).write_text(tekst[n].replace(a, b) if n == plik else tekst[n])
            try:
                r = subprocess.run(['bash', str(TEST_HOST), str(d)], capture_output=True, text=True, timeout=600)
                kod, out = r.returncode, r.stdout + r.stderr
            except subprocess.TimeoutExpired:
                kod, out = 'LIMIT', ''
        ost = (out.strip().splitlines() or [''])[-1]
        fails = [x for x in out.splitlines() if x.startswith('FAIL')][:3]
        stan = 'WYKRYTY' if kod == 1 and fails else ('KOMPILACJA' if kod == 3 else ('PRZEZYL' if kod == 0 else 'BLAD'))
        wyniki[nazwa] = {'stan': stan, 'kod': kod, 'wynik': ost[:160], 'fail': fails}
        if stan != 'WYKRYTY':
            przezyle.append(nazwa)
        print(nazwa, stan, kod, ost[:100], flush=True)
    stat = statyczne(pathlib.Path(src)) if src else None
    po = {p.name: sha(p) for p in H.iterdir() if p.is_file()}
    raport = {'mutanty': len(M_NAGL), 'wykryte': len(M_NAGL) - len(przezyle), 'niewykryte': przezyle, 'wyniki': wyniki,
              'statyczne': stat, 'drzewo_niezmienione': przed == po}
    (kat / 'raport.json').write_text(json.dumps(raport, indent=1, ensure_ascii=False) + '\n')
    print('PODSUMOWANIE', len(M_NAGL), raport['wykryte'], przezyle, 'statyczne', stat, 'drzewo_niezmienione', przed == po)
    return 0 if not przezyle and (stat is None or all(stat.values())) and przed == po else 1


if __name__ == '__main__':
    if sys.argv[1] == 'definicje':
        sys.exit(definicje(pathlib.Path(sys.argv[2])))
    sys.exit(naglowek(pathlib.Path(sys.argv[2]), sys.argv[3] if len(sys.argv) > 3 else None))
