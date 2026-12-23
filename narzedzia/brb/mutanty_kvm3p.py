#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-P (wzorce zaktualizowane w KVM3-V4 do biezacych zrodel): definicje ukierunkowanych kampanii mutacji (nowe wlasnosci: epoki, plan sledzenia, kod sesji,
tozsamosc narzedzi). Kazdy mutant usuwa / oslabia JEDNA wlasnosc wymagana przez dyrektywe KVM3-P.

Runner: mutanty_audytora_6s5a.py --definicje definicje-<k>.json --modul narzedzia/brb/<modul>
        --fikstury testy/mutant_modulu_kvm3p.py
Kampanie:
  epoki      - atrybucja_tablic_6s5a.py   (historia epok, przejscie TYLKO_STAN, werdykt / kod stanowy)
  sesja-p    - sesja_kvm3_6s5a.py         (kod wyjscia, rozliczenie okien, odmowa kontraktu v1 / zlych narzedzi)
  narzedzia  - manifest_narzedzi_kvm3p.py (skroty, domkniecie zaleznosci, zaladowane moduly)
  kontrakt-v2 - migawka_6s5a.py           (walidacja kontraktu v2, tozsamosc narzedzi w audycie)
  generator  - kontrakt_kvm3_6s5a.py      (artefakt v3 wymaga kontraktu v2)
Uzycie: mutanty_kvm3p.py KATALOG  (zapisuje definicje-*.json; sprawdza jednoznacznosc wzorcow wzgledem zrodel)
"""
import json
import pathlib
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[2]

M_EPOKI = [
    ('AE1-brak-epok-posrednich', "    if nb != na + 1:", "    if False:"),
    ('AE2-epoka-nie-kolejna', "    if hb['epoka'] != ha['epoka'] + 1:", "    if False:"),
    ('AE3-ciaglosc-sekwencji', "    if hb['baza_sekwencji'] != ha['sekwencja']:", "    if False:"),
    ('AE4a-historia-odrzuconych', "    if hb['odrzucone_lacznie'] != ha['odrzucone_lacznie'] + hb['odrzucone'] or \\", "    if False or \\"),
    ('AE4b-historia-epok-przepelnionych', "hb['epoki_przepelnione'] != ha['epoki_przepelnione'] + (1 if hb['odrzucone'] else 0) or", "False or"),
    ('AE4c-historia-maski', "hb['maska_przepelnionych'] != ha['maska_przepelnionych'] | (bit_epoki(hb['epoka']) if hb['odrzucone'] else 0):",
     "False:"),
    ('AE5-przepelnienie-ignorowane', "    if hb['odrzucone']:\n        pr.append(f'PRZEPELNIENIE", "    if False:\n        pr.append(f'PRZEPELNIENIE"),
    ('AE6-powrot-do-PELNY', "    if ha['tryb'] == TRYB_TYLKO_STAN and hb['tryb'] == TRYB_PELNY:", "    if False:"),
    ('AE7-plan-ignorowany', "    if plan is not None and plan != hist['tryb']:", "    if False:"),
    ('AE8-kontrakt-v1-przyjety', "    if kontrakt is not None and kontrakt.get('wersja_kontraktu', 1) != 2:", "    if False:"),
    ('AE9-epoka-otwarta', "        if h['stan'] != STAN_ZAMKNIETA:", "        if False:"),
    ('AE10-smieci-w-nazwie', "        if not h['nazwa_poprawna'] or h['punkt_nazwa'] != art.get('punkt'):",
     "        if h['punkt_nazwa'] != art.get('punkt'):"),
    ('AE11-epoka-niezwiazana-z-punktem', "h['punkt_konca'] != art['numer_punktu'] or h['epoka'] != h['punkt_konca']:",
     "h['punkt_konca'] != art['numer_punktu']:"),
    ('AE12-punkt-poczatku', "        if h['punkt_poczatku'] != oczek_pocz:", "        if False:"),
    ('AE13-liczniki-niespojne', "        elif h['tryb'] == TRYB_PELNY and h['sekwencja'] - h['baza_sekwencji'] != h['zapisane'] + h['odrzucone']:",
     "        elif False:"),
    ('AE14-zapisane-ponad-pojemnosc', "        if h['zapisane'] > h['pojemnosc'] or h['sekwencja'] < h['baza_sekwencji']:",
     "        if h['sekwencja'] < h['baza_sekwencji']:"),
    ('AE15-TYLKO_STAN-z-rekordami',
     "        if h['tryb'] == TRYB_TYLKO_STAN and (h['zapisane'] or h['odrzucone'] or h['sekwencja'] != h['baza_sekwencji']):",
     "        if False:"),
    ('AE16-PELNY-z-nieobserwowanymi', "        if h['tryb'] == TRYB_PELNY and h['nieobserwowane']:", "        if False:"),
    ('AE17-maska-odrzucen', "        if h['odrzucone'] and not h['maska_przepelnionych'] & bit_epoki(h['epoka']):", "        if False:"),
    ('AE18-odrzucone-lacznie', "        if h['odrzucone_lacznie'] < h['odrzucone']:", "        if False:"),
    ('AE19-zakres-licznikow', "        if any(h[k] >= MAKS_LICZNIKA for k in", "        if False and any(h[k] >= MAKS_LICZNIKA for k in"),
    ('AE20-numer-rekordu', "        zly = (z['numer'] != hb['baza_sekwencji'] + i + 1 or rz not in RODZAJE_V3 or",
     "        zly = (rz not in RODZAJE_V3 or"),
    ('AE21-wynik-zwolnienia-poza-0-1', "(rz == 8 and pz not in (0, 1))", "False"),
    ('AE22-zadanie-bez-wyniku',
     "            if nast is None or nast['rodzaj'] != ocz or nast['pa'] != z['pa'] or (ocz == 9 and nast['poziom'] > z['poziom']):",
     "            if False:"),
    ('AE23-wynik-bez-zadania', "            if pop is None or pop['rodzaj'] != ocz or pop['pa'] != z['pa']:", "            if False:"),
    ('AE24-celowo-jako-kompletna', "        hist['status'] = 'CELOWO_NIEZBIERANA'\n        return None, [], hist",
     "        hist['status'] = 'KOMPLETNA'\n        return [], [], hist"),
    ('AE25-werdykt-stanowy-jako-pelny', "        werdykt = 'WYJASNIONE-STANOWO'", "        werdykt = 'WYJASNIONE'"),
    ('AE26-kod-stanowy-0', "'WYJASNIONE-STANOWO': 4}", "'WYJASNIONE-STANOWO': 0}"),
    ('AE27-dlugosc-bufora', "        elif len(o) != u['db_rozmiar']:", "        elif False:"),
    ('AE28-format-3-nierozpoznany', "    if fmt in (3, 4):\n        zd, bz, historia = historia_epok", "    if fmt in (33, 4):\n        zd, bz, historia = historia_epok"),
    ('AE29-rozne-uklady-bufora', "    if (ma['meta']['uklad'] or {}).get('diag') != u:", "    if False:"),
    ('AE30-pojemnosc-niesprawdzana', "        if h['pojemnosc'] != u.get('pojemnosc') or not h['pojemnosc']:", "        if False:"),
    ('AE31-nieuzbrojony', "        if h['uzbrojony'] != 1:", "        if False:"),
    ('AE32-magia', "        if h['magia'] != magia_ocz or h['wersja'] != wersja_ocz:", "        if h['wersja'] != wersja_ocz:"),
    ('AE33-nieznany-tryb', "        if h['tryb'] not in (TRYB_PELNY, TRYB_TYLKO_STAN):", "        if False:"),
]

M_SESJA = [
    ('SP1-budzet-przekroczony', "    if w.get('budzet_przekroczony'):", "    if False:"),
    ('SP2-test-niesukces', "    if w.get('test') != 'SUKCES':", "    if False:"),
    ('SP3-przechwycenie-niekompletne', "    if (w.get('rozliczenie') or {}).get('werdykt_przechwycenia') != 'KOMPLETNE':", "    if False:"),
    ('SP4-ISO-zmienione', "    if w.get('iso_po') != 'NIEZMIENIONE':", "    if False:"),
    ('SP5-rozruch', "    if w.get('rozruch') != 'SUKCES':", "    if False:"),
    ('SP6-kod-zawsze-0', "    return KOD_NIEKOMPLETNA if pow else 0", "    return 0"),
    ('SP7-main-return-0', "    return w['kod_wyjscia']", "    return 0"),
    ('SP8-kontrakt-v1-przyjety', "    if kontrakt.get('wersja_kontraktu', 1) != 2:\n        return odmowa('sesja KVM-3",
     "    if False:\n        return odmowa('sesja KVM-3"),
    ('SP9-okno-bez-migawki', "            if st.get(a) != 'PRZECHWYCONY' or st.get(b) != 'PRZECHWYCONY':", "            if False:"),
    ('SP10-okno-TYLKO_STAN-niejawne', "            elif i < len(sl) and sl[i] == 'TYLKO_STAN':", "            elif False:"),
    ('SP11-artefakty-bez-manifestu', "narzedzia_manifest_sha256=M.sha256_json(self.kontrakt.get('narzedzia'))",
     "narzedzia_manifest_sha256=None"),
    ('SP12-narzedzia-niesprawdzane', "    bn = M.sprawdz_narzedzia(kontrakt)\n    if bn:\n        return odmowa(f'tozsamosc narzedzi hosta: {bn}')",
     "    bn = []\n    if bn:\n        return odmowa(f'tozsamosc narzedzi hosta: {bn}')"),
]

M_NARZEDZIA = [
    ('NM1-skrot-pliku', "        elif sha256_pliku(f) != h:", "        elif False:"),
    ('NM2-skrypty-podprocesow', "                if RE_PY.match(cz) and (kat / cz).is_file():", "                if False:"),
    ('NM3-zaleznosc-spoza-manifestu', "    b += [f'zaleznosc spoza manifestu: {p}' for p in brak]", "    b += []"),
    ('NM4-zaladowany-skrot', "        elif sha256_pliku(f) != pliki[f.name]:", "        elif False:"),
    ('NM5-zaladowany-spoza', "        if f.name not in pliki:\n            b.append(f'zaladowany modul {f.name} spoza manifestu')",
     "        if f.name not in pliki:\n            continue"),
    ('NM6-import-pomijany', "            nazwy |= {a.name.split('.')[0] for a in w.names}", "            nazwy |= set()"),
]

M_KONTRAKT = [
    ('MK1-commit-narzedzi', "    if not isinstance(k.get('narzedzia_commit'), str) or not re.fullmatch(r'[0-9a-f]{40}', k['narzedzia_commit']):",
     "    if False:"),
    ('MK2-format-manifestu', "n.get('format') != 'bursztyn-manifest-narzedzi-kvm3p' or not isinstance(n.get('pliki'), dict)",
     "False or not isinstance(n.get('pliki'), dict)"),
    ('MK3-dlugosc-planu', "or len(sl) != len(pk) or", "or"),
    ('MK4-plan-bez-postaci', "    elif not sl or sl[0] != 'PELNY' or any(a == 'TYLKO_STAN' and c == 'PELNY' for a, c in zip(sl, sl[1:])):",
     "    elif False:"),
    ('MK5-powrot-do-PELNY', "or any(a == 'TYLKO_STAN' and c == 'PELNY' for a, c in zip(sl, sl[1:])):", ":"),
    ('MK6-wersja-kontraktu', "    elif 'wersja_kontraktu' in k:\n        b.append('kontrakt: nieobslugiwana wersja_kontraktu')",
     "    elif False:\n        b.append('kontrakt: nieobslugiwana wersja_kontraktu')"),
    ('MK7-manifest-w-migawce', "        if art.get('narzedzia_manifest_sha256') != sha256_json(kontrakt.get('narzedzia')):", "        if False:"),
    ('MK8-commit-narzedzi-w-migawce', "        if art.get('narzedzia_commit') != kontrakt.get('narzedzia_commit'):", "        if False:"),
    ('MK9-narzedzia-audytu', "        b += [f'narzedzia audytu: {x}' for x in sprawdz_narzedzia(kontrakt)]", "        b += []"),
    ('MK10-sprawdz-narzedzia-pusty', "    if kontrakt.get('wersja_kontraktu', 1) != 2:\n        return []\n    import manifest_narzedzi_kvm3p as MN",
     "    if True:\n        return []\n    import manifest_narzedzi_kvm3p as MN"),
    ('MK11-pusty-manifest', "        or not n['pliki'] or not all(", "        or not all("),
]

M_GENERATOR = [
    ('KG1-v3-bez-kontraktu-v2', "    if (uklad.get('diag') or {}).get('format') in (3, 4) and k.get('wersja_kontraktu') != 2:", "    if False:"),
]


def main():
    kat = pathlib.Path(sys.argv[1])
    kat.mkdir(parents=True, exist_ok=False)
    zestawy = {'epoki': (M_EPOKI, 'atrybucja_tablic_6s5a.py'), 'sesja-p': (M_SESJA, 'sesja_kvm3_6s5a.py'),
               'narzedzia': (M_NARZEDZIA, 'manifest_narzedzi_kvm3p.py'), 'kontrakt-v2': (M_KONTRAKT, 'migawka_6s5a.py'),
               'generator': (M_GENERATOR, 'kontrakt_kvm3_6s5a.py')}
    zle = []
    for n, (d, mod) in zestawy.items():
        zr = (KORZEN / 'narzedzia/brb' / mod).read_text(encoding='utf-8')
        for nazwa, stare, _ in d:
            if zr.count(stare) != 1:
                zle.append((n, nazwa, zr.count(stare)))
        (kat / f'definicje-{n}.json').write_text(json.dumps([list(x) for x in d], ensure_ascii=False, indent=1) + '\n',
                                                 encoding='utf-8')
    print(json.dumps({'liczby': {n: len(d) for n, (d, _) in zestawy.items()}, 'wzorce_niejednoznaczne_albo_brak': zle},
                     ensure_ascii=False))
    return 1 if zle else 0


if __name__ == '__main__':
    sys.exit(main())
