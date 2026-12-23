#!/usr/bin/env python3
"""Faza 6-S.5a-AUD: definicje kampanii mutacji (runner: mutanty_audytora_6s5a.py --definicje PLIK.json).

Kampanie:
  audytor  - narzedzia/brb/audyt_tablic.py, fikstury testy/test_audyt_ramek_6s5a.py:
             A1-A47 (historyczne): 38 wzorcow bez zmian; 9 zastapionych SEMANTYCZNIE (ta sama wlasnosc, nowy tekst
             po przebudowie kolumnowej) - lista ZAMIENNIKI_A z uzasadnieniem; B1-B24: nowe (6-S.5a-AUD).
  migawka  - narzedzia/brb/migawka_6s5a.py i audyt_offline_6s5a.py, opakowanie testy/mutant_modulu_aud_6s5a.py.
  ist      - narzedzia/brb/inspekcja_ist_6s5a.py, opakowanie testy/mutant_modulu_aud_6s5a.py.
Uzycie: mutanty_aud_6s5a.py KATALOG   (zapisuje definicje-audytor.json, definicje-migawka.json,
        definicje-offline.json, definicje-ist.json; sprawdza jednoznacznosc wzorcow wzgledem biezacych zrodel)
"""
import json
import pathlib
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(KORZEN / 'narzedzia/brb'))
from mutanty_audytora_6s5a import MUTANTY as HISTORYCZNE  # noqa: E402

# A-mutanty, ktorych tekst nie istnieje po przebudowie 6-S.5a-AUD: zamiennik o tej samej semantyce.
ZAMIENNIKI_A = {
    'A4-HHDM-autoryzowany-liczbowo': (
        "            forma = not u and not x and pa == va - HHDM and gorna and korzen == baza",
        "            forma = pa == va - HHDM",
        'autoryzacja HHDM tylko z rownosci liczbowej VA = HHDM + PA (bez U/X/poddrzewa/korzenia)'),
    'A5-tozsamosc-tylko-VA-rowne-PA': (
        "            ok = (not x and not gorna and\n                  tozs_bazy.zawiera(va, va + rozm))",
        "            ok = True", 'tozsamosc autoryzowana sama rownoscia VA == PA'),
    'A8-brak-porownania-ramki-SHM': ("        elif l != pa_ocz:", "        elif False:", 'brak porownania ramki SHM'),
    'A9-logiczne-rowne-fizycznym': (
        "        widoczny = 1 if dodatkowy else ((1 + zgodne_klony) if gorna else 1)", "        widoczny = 1",
        'widocznosc logiczna = 1 (rowna fizycznej)'),
    'A12-duzy-lisc-jedna-ramka': ("            P.dodaj(pa >> 12, (pa + rozm) >> 12,", "            P.dodaj(pa >> 12, (pa >> 12) + 1,",
                                  'duzy lisc rozliczany jako jedna ramka'),
    'A21-brak-aliasu-kodu': ("        if fl & K_EX and fl & K_ZA:", "        if False:", 'brak kontroli aliasu zapisywalnego kodu'),
    'A22-brak-kontroli-kodu-nadzorcy-U': ("        if fl & K_SE and fl & K_UA:", "        if False:",
                                          'brak kontroli kodu nadzorcy dostepnego dla U'),
    'A28-tablica-na-dwoch-poziomach-tolerowana': ("        if t is not None and T_poziom[t] != poziom:", "        if False:",
                                                  'tablica na dwoch poziomach tolerowana'),
    'A44-bez-budzetu-pamieci': ("        if s > budzet_b:", "        if False:", 'budzet pamieci ignorowany'),
}

B_AUDYTOR = [
    ('B1-HHDM-tylko-mapa-dostepnosci', "                pokryty = autoryzowane_hhdm.zawiera(pa, pa + rozm)",
     "                pokryty = pmm is None or _okno_bitow(pmm['dostepne'], pa >> 12, (pa + rozm) >> 12) == (1 << (rozm >> 12)) - 1"),
    ('B2-HHDM-kazdy-lisc-okna', "            ok = forma and pokryty", "            ok = True"),
    ('B3-wylaczenia-ignorowane', "    autoryzowane = pokrycie_n.przeciecie(pokrycie_j).roznica(wyl_n.suma(wyl_j))",
     "    autoryzowane = pokrycie_n.przeciecie(pokrycie_j)"),
    ('B3b-wylaczenia-jadra-ignorowane', "    autoryzowane = pokrycie_n.przeciecie(pokrycie_j).roznica(wyl_n.suma(wyl_j))",
     "    autoryzowane = pokrycie_n.przeciecie(pokrycie_j).roznica(wyl_n)"),
    ('B3c-wylaczenia-niezalezne-ignorowane', "    autoryzowane = pokrycie_n.przeciecie(pokrycie_j).roznica(wyl_n.suma(wyl_j))",
     "    autoryzowane = pokrycie_n.przeciecie(pokrycie_j).roznica(wyl_j)"),
    ('B4-zaufanie-pokryciu-jadra', "    autoryzowane = pokrycie_n.przeciecie(pokrycie_j).roznica(wyl_n.suma(wyl_j))",
     "    autoryzowane = pokrycie_j.roznica(wyl_n.suma(wyl_j))"),
    ('B4b-nadmiar-pokrycia-jadra-tolerowany', "    if nadmiar:", "    if False:"),
    ('B4c-brak-wylaczenia-jadra-tolerowany', "    if brak_wyl:", "    if False:"),
    ('B5-podklad-obrazu-poza-pokryciem', "    pokrycie_n = Przedzialy(ram).suma(Przedzialy(obraz))", "    pokrycie_n = Przedzialy(ram)"),
    ('B6-HHDM-tylko-pierwsza-ramka', "                pokryty = autoryzowane_hhdm.zawiera(pa, pa + rozm)",
     "                pokryty = autoryzowane_hhdm.zawiera(pa, pa + 0x1000)"),
    ('B7-podprzedzial-zakazany-ignorowany', "        return i >= 0 and b <= self.do[i]", "        return i >= 0 and a < self.do[i]"),
    ('B8-konteksty-dodatkowe-pomijane', "    for j in range(len(C_va)):", "    for j in range(0):"),
    ('B9-zla-deduplikacja', "        if not bezposredni and not policzony[n]:", "        if not bezposredni:"),
    ('B10-liczenie-per-korzen', "            c = policzony[n] = 1", "            c = policzony[n] = 1 + (zgodne_klony if gorna else 0)"),
    ('B11-pomijanie-korzenia-pod-presja', "        rek(kid(k), k, 4, 0, True, True, False, False, range(256))",
     "        if szacunek_pamieci(len(L_va) + len(C_va), len(T_pa)) > budzet_b // 2:\n            continue\n"
     "        rek(kid(k), k, 4, 0, True, True, False, False, range(256))"),
    ('B12-limit-zasobow-jako-PASS', "    return {'werdykt': 'NIEKOMPLETNE', 'braki': [f'limit zasobow audytora: {e}'],",
     "    return {'werdykt': 'PASS', 'braki': [f'limit zasobow audytora: {e}'],"),
    ('B13-braki-modelu-HHDM-ignorowane', "    braki.extend(braki_hhdm)", "    pass"),
    ('B14-brak-tablicy-ignorowany', "            braki.append(f'tablica {pa_tab:#x}: {e}')\n            return", "            return"),
    ('B15-limit-kontekstow-ignorowany', "                    if len(C_va) >= MAKS_KONTEKSTOW:", "                    if False:"),
    ('B16-przepelnienie-zakresow-ignorowane', "    if hhdm_jadra['przepelnione']:", "    if False:"),
    ('B17-obraz-poza-podkladem-tolerowany', "                narusz('obraz-poza-podkladem', va=s['va_od'], pa=s['pa_od'])",
     "                pass"),
    ('B18-MMIO-niezalezne-ignorowane', "        wyl.append(_do_zewnatrz(*w))", "        pass"),
    ('B19-RAM-wyrownany-na-zewnatrz', "            a, b = _do_wewnatrz(p, min(p + d, GRANICA_4G))",
     "            a, b = _do_zewnatrz(p, min(p + d, GRANICA_4G))"),
    ('B20-brak-modelu-bez-NIEKOMPLETNE',
     "        return None, None, info, ['brak niezaleznego kontraktu HHDM (mapa pamieci, kontrakt rozruchu, MMIO)'], nar",
     "        return None, None, info, [], nar"),
    ('B21-wolna-ramka-tlumiona', "                    narusz('wolna-ramka-zmapowana', ramka=(f_od + (x & -x).bit_length() - 1) << 12, ramek=x.bit_count(), mapowan=c)",
     "                    pass"),
    ('B22-kontekst-bez-klasyfikacji-korzenia', "    def ocen(n, va, fl, k, dodatkowy):\n        pa, rozm",
     "    def ocen(n, va, fl, k, dodatkowy):\n        k = L_k[n]\n        pa, rozm"),
    ('B23-tablica-z-aliasem-tlumiona', "            narusz('tablica-z-aliasem-niebezposrednim', tablica=t, mapowan=liczone.get(t >> 12))",
     "            pass"),
    ('B24-wspoldzielona-prywatna-tolerowana', "                narusz('wspoldzielona-struktura-prywatna', korzen=korzen, tablica=pa_tab)",
     "                pass"),
]

M_MIGAWKA = [
    ('M1-suma-SHA-ignorowana', "        if sha256(b) != opis.get('sha256'):", "        if False:"),
    ('M2-dlugosc-ignorowana', "opis['dlugosc'] > MAKS_PLIK or p.stat().st_size != opis['dlugosc']:", "opis['dlugosc'] > MAKS_PLIK:"),
    ('M3-duplikaty-PA-przyjete', "    if indeks != sorted(set(indeks)):", "    if False:"),
    ('M4-sprzeczne-rekordy-przyjete', "            if not zrodla.get(n, {}).get('kompletne'):", "            if False:"),
    ('M5-braki-migawki-bez-NIEKOMPLETNE', "    if braki:\n        w['braki'] = braki + w['braki']\n        w['werdykt'] = 'NIEKOMPLETNE'",
     "    if False:\n        w['braki'] = braki + w['braki']\n        w['werdykt'] = 'NIEKOMPLETNE'"),
    ('M6-brak-ramki-jako-zera', "            raise A.BrakDanych(f'tablica {pa:#x} poza migawka')", "            return (0,) * 512"),
    ('M7-wersja-nieweryfikowana', "man.get('format') != FORMAT or man.get('wersja') != WERSJA", "man.get('format') != FORMAT"),
    ('M8-pliki-nadmiarowe-ignorowane', "    if m.get('nadmiarowe_pliki'):", "    if False:"),
    ('M9-PA-niewyrownany-przyjety', "    if any(x & (STRONA - 1) or not 0 <= x < A.MAKS_PHYS for x in indeks):", "    if False:"),
    ('M10-dowiazanie-przyjete', "if not p.is_file() or p.is_symlink():", "if not p.is_file():"),
    ('M11-zrodlo-kompletne-bez-obszaru', "        if n in OBSZARY and z['kompletne'] and n not in obszary:", "        if False:"),
    ('M12-liczba-ramek-nieweryfikowana', "    if len(indeks) != man['ramek'] or len(indeks) > MAKS_RAMEK:", "    if False:"),
    ('M13-niekompletne-zrodlo-jako-kompletne', "    braki = [f'zrodlo {n} niekompletne: {z.get(\"blad\")}' for n, z in sorted(zr.items()) if not z['kompletne']]",
     "    braki = []"),
]
M_OFFLINE = [
    ('O1-przerwanie-jako-PASS', "        baza.update(werdykt='NIEKOMPLETNE', wynik=None, przerwano=True)",
     "        baza.update(werdykt='PASS', wynik=None, przerwano=True)"),
    ('O2-odrzucona-jako-PASS', "        baza.update(werdykt='NIEKOMPLETNE', wynik=None, odrzucona=str(e))",
     "        baza.update(werdykt='PASS', wynik=None, odrzucona=str(e))"),
    ('O3-nadpisanie-wyniku', "    with open(sciezka, 'x', encoding='utf-8') as f:", "    with open(sciezka, 'w', encoding='utf-8') as f:"),
]
M_IST = [
    ('I1-straznik-zmapowany-tolerowany', "                    if e is not None:\n                        zle.append",
     "                    if False:\n                        zle.append"),
    ('I2-zly-IST-w-TSS-tolerowany', "ist[:3] == [szczyt(region, i) for i in range(LICZBA)]", "True"),
    ('I3-ramka-IST-uzytkownika-tolerowana', "or not e['w'] or e['u'] or not e['nx']", "or not e['w'] or not e['nx']"),
    ('I4-pole-IST-bramki-nieweryfikowane', "b['obecna'] and b['ist'] == nr and b['typ'] == 0xE", "b['obecna'] and b['typ'] == 0xE"),
    ('I5-ramka-wolna-w-PMM-tolerowana', "    kontrola('ramki-przydzielone-w-PMM', not niep", "    kontrola('ramki-przydzielone-w-PMM', True"),
    ('I6-twierdzenie-ramek-niesprawdzane', "                    if e['pa'] != ramki_tw[i][j - 1]:", "                    if False:"),
    ('I7-alias-ramki-IST-tolerowany', "        aliasy = [hex(p) for p in ramki if liczone.get(p >> 12) != 1]", "        aliasy = []"),
    ('I8-nm-nazwa-do-spacji', "RE_NM_S = re.compile(r'^([0-9a-fA-F]{8,16}) ([0-9a-fA-F]{8,16}) ([A-Za-z]) (.+)$')",
     "RE_NM_S = re.compile(r'^([0-9a-fA-F]{8,16}) ([0-9a-fA-F]{8,16}) ([A-Za-z]) (\\S+)$')"),
    ('I9-inne-wektory-z-IST-tolerowane', "    kontrola('IDT-inne-wektory-bez-IST', not inne", "    kontrola('IDT-inne-wektory-bez-IST', True"),
    ('I10-baza-TSS-bez-symbolu', "d['baza'] == tss_va == tr['baza']", "d['baza'] == tr['baza']"),
    ('I11-typ-deskryptora-TSS-niesprawdzany', "d['typ'] in (0x9, 0xB) and d['limit'] >= 0x67", "d['limit'] >= 0x67"),
    ('I12-stan-nieopublikowany-tolerowany', "    kontrola('stan-IST-opublikowany', przygotowane and opublikowane",
     "    kontrola('stan-IST-opublikowany', True"),
    ('I13-brak-obszaru-bez-NIEKOMPLETNE', "            braki.append(f'brak obszaru {n}')", "            pass"),
]


def main():
    kat = pathlib.Path(sys.argv[1])
    kat.mkdir(parents=True, exist_ok=False)
    zr = {n: (KORZEN / 'narzedzia/brb' / n).read_text(encoding='utf-8') for n in
          ('audyt_tablic.py', 'migawka_6s5a.py', 'audyt_offline_6s5a.py', 'inspekcja_ist_6s5a.py')}
    audytor, przeglad = [], []
    for nazwa, stare, nowe in HISTORYCZNE:
        if zr['audyt_tablic.py'].count(stare) == 1:
            audytor.append([nazwa, stare, nowe])
            przeglad.append({'mutant': nazwa, 'status': 'tekst bez zmian'})
        else:
            s2, n2, uz = ZAMIENNIKI_A[nazwa]
            audytor.append([nazwa + '-AUD', s2, n2])
            przeglad.append({'mutant': nazwa, 'status': 'zamiennik semantyczny', 'nowa_nazwa': nazwa + '-AUD', 'wlasnosc': uz})
    audytor += [list(x) for x in B_AUDYTOR]
    zestawy = {'audytor': (audytor, 'audyt_tablic.py'), 'migawka': ([list(x) for x in M_MIGAWKA], 'migawka_6s5a.py'),
               'offline': ([list(x) for x in M_OFFLINE], 'audyt_offline_6s5a.py'), 'ist': ([list(x) for x in M_IST], 'inspekcja_ist_6s5a.py')}
    zle = []
    for n, (d, modul) in zestawy.items():
        for nazwa, stare, _ in d:
            c = zr[modul].count(stare)
            if c != 1:
                zle.append((n, nazwa, c))
        (kat / f'definicje-{n}.json').write_text(json.dumps(d, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    (kat / 'przeglad-A1-A47.json').write_text(json.dumps(przeglad, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    print(json.dumps({'liczby': {n: len(d) for n, (d, _) in zestawy.items()}, 'wzorce_niejednoznaczne_albo_brak': zle,
                      'A_bez_zmian': sum(1 for p in przeglad if p['status'] == 'tekst bez zmian'),
                      'A_zamienniki': sum(1 for p in przeglad if p['status'] != 'tekst bez zmian')}, ensure_ascii=False))
    return 1 if zle else 0


if __name__ == '__main__':
    sys.exit(main())
