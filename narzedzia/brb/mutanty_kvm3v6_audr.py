#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V6-AUD-R: ukierunkowane mutacje poprawek D1 / D2 / D3 (kazdy mutant usuwa / oslabia JEDNA wlasnosc).

Definicje JSON dla runnera mutanty_audytora_6s5a.py z opakowaniem testy/mutant_modulu_kvm3v6_audr.py
(testy/test_akceptacja_kvm3v6.py). Kompilacja / limit czasu / wyjatek NIE sa zabiciem (runner); dodatkowo analiza
wynikow: mutant, ktorego JEDYNE linie FAIL to 'FAIL wyjatek' (hak wyjatkow testu), NIE jest liczony jako zabity.
Uzycie: mutanty_kvm3v6_audr.py definicje KATALOG | mutanty_kvm3v6_audr.py analiza KATALOG_KAMPANII...
"""
import json
import pathlib
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[2]
M_STAN = [
    # D1 rozlacznosc
    ('D1-1-brak-kontroli-przedzialow', "    if not rozlaczne(po, pm):\n", "    if False:\n"),
    ('D1-2-rozlaczne-zawsze', "    return a[1] <= b[0] or b[1] <= a[0]", "    return True"),
    ('D1-3-brak-kontroli-liczby-ramek', "    if rozne != RAMKI_DIAGNOSTYCZNE_V6:", "    if False:"),
    ("D1-4-zla-laczna-liczba-207", "RAMKI_DIAGNOSTYCZNE_V6 = STRONY_OBRAZU + STRONY_MAGAZYNU_V6 ",
     "RAMKI_DIAGNOSTYCZNE_V6 = STRONY_OBRAZU + STRONY_MAGAZYNU_V6 - 1 "),
    ('D1-5-brak-deskryptora-pusty-przedzial', "    if d is None:\n        return ['rozlacznosc: brak deskryptora",
     "    if d is None:\n        return [], [], {'status': 'ZWERYFIKOWANA'}\n        return ['rozlacznosc: brak deskryptora"),
    ('D1-6-obraz-niezweryfikowany-pusty', "    if obraz is None or obraz.get('_ramki') is None:\n        return [",
     "    if obraz is None or obraz.get('_ramki') is None:\n        return [], [], {'status': 'ZWERYFIKOWANA'}\n        return ["),
    ('D1-7-deskryptor-odrzucony-pusty', "    except (M.BladMigawki, KeyError, TypeError) as e:\n        return [f'rozlacznosc: deskryptor",
     "    except (M.BladMigawki, KeyError, TypeError) as e:\n        return [], [], {'status': 'ZWERYFIKOWANA'}\n        return [f'rozlacznosc: deskryptor"),
    ('D1-8-liczba-stron-magazynu', "    if u.get('strony_magazynu') != STRONY_MAGAZYNU_V6 or n_m != STRONY_MAGAZYNU_V6 * M.STRONA:", "    if False:"),
    ('D1-9-liczba-stron-obrazu', "    if st_o != STRONY_OBRAZU or len(ramki_o) != STRONY_OBRAZU or len(ramki_m) != STRONY_MAGAZYNU_V6:", "    if False:"),
    ('D1-10-translacja-magazynu-pominieta', "    pr, ramki_m = ramki_bufora(m, pa_m, STRONY_MAGAZYNU_V6, 'magazyn zdarzen')",
     "    pr, ramki_m = [], list(range(pa_m >> 12, (pa_m >> 12) + STRONY_MAGAZYNU_V6))"),
    ('D1-11-przepelnienie-konca', "    if koniec > M.DOMENA_64:", "    if False:"),
    ('D1-12-pa-zero-dozwolony', "    if not 0 < pa < M.DOMENA_64 or pa % M.STRONA:", "    if pa % M.STRONA:"),
    ('D1-13-zero-stron-dozwolone', "    if strony <= 0:", "    if strony < 0:"),
    ('D1-14-bool-jako-int', "        if not isinstance(x, int) or isinstance(x, bool):", "        if not isinstance(x, int):"),
    ('D1-15-pmm-ramki-bufora', "        if A.bit_mapy(pmm[0], r) or not A.bit_mapy(pmm[1], r):", "        if False:"),
    # D2 walidacja semantyczna
    ('D2-1-ignoruj-gotowosc-pmm', "FLAGI_PUNKTU_POZYTYWNEGO = ('pmm_zainicjalizowany', 'direct_map_aktywny')",
     "FLAGI_PUNKTU_POZYTYWNEGO = ('direct_map_aktywny',)"),
    ('D2-2-ignoruj-publikacje-hhdm', "FLAGI_PUNKTU_POZYTYWNEGO = ('pmm_zainicjalizowany', 'direct_map_aktywny')",
     "FLAGI_PUNKTU_POZYTYWNEGO = ('pmm_zainicjalizowany',)"),
    ('D2-3-flaga-zero-akceptowana', "        elif v is not True:", "        elif False:"),
    ('D2-4-naruszenie-jako-brak', "        elif v is not True:\n            nar.append", "        elif v is not True:\n            braki.append"),
    ('D2-5-brak-flagi-jako-zero', "        if v is None:\n            braki.append(f'punkt pozytywny: brak",
     "        if v is None:\n            pass\n        if False:\n            braki.append(f'punkt pozytywny: brak"),
    ('D2-6-rozlacznosc-nieobowiazkowa', "    if rozl.get('status') == 'NIEZWERYFIKOWANA':\n        braki.append",
     "    if False:\n        braki.append"),
    ('D2-7-tozsamosc-ignorowana', "    braki, nar = [f'tozsamosc: {x}' for x in tozsamosc], []", "    braki, nar = [], []"),
    ('D2-8-naruszenie-ignorowane', "    if nar:\n        status = 'NARUSZENIE'", "    if False:\n        status = 'NARUSZENIE'"),
    ('D2-9-kod-naruszenia-0', "KODY = {'ZDEKODOWANE': 0, 'ZWALIDOWANE': 0, 'NARUSZENIE': 1,",
     "KODY = {'ZDEKODOWANE': 0, 'ZWALIDOWANE': 0, 'NARUSZENIE': 0,"),
    ('D2-10-wyjscie-nadpisywane', "    if o.wyjscie and pathlib.Path(o.wyjscie).exists():", "    if False:"),
    ('D2-11-nieznany-profil-pass', "    if profil != PROFIL_POZYTYWNY:\n        return [f'nieznany profil", "    if False:\n        return [f'nieznany profil"),
]
M_AKC = [
    ('D3-1-stan-pominiety-w-inwentarzu', "        out.append({'id': f'stan-{i:02d}', 'rodzaj': 'stan',",
     "        0 and out.append({'id': f'stan-{i:02d}', 'rodzaj': 'stan',"),
    ('D3-2-stan-niewymagany-w-licznikach', "'stan_zwalidowany': n,", "'stan_zwalidowany': licz['stan_zwalidowany'],"),
    ('D3-3-punkt-pominiety', "    for i, p in enumerate(polityka.punkty):\n        mg = ", "    for i, p in enumerate(polityka.punkty[:-1]):\n        mg = "),
    ('D3-4-kontrakt-punkty', "    if list(kontrakt.get('punkty') or []) != list(polityka.punkty):", "    if False:"),
    ('D3-5-kontrakt-plan', "    if list(kontrakt.get('sledzenie') or []) != list(polityka.sledzenie):", "    if False:"),
    ('D3-6-tozsamosc-migawki', "    if x.get('manifest_sha256') != mig[0]:", "    if False:"),
    ('D3-7-duplikat-dozwolony', "            if isinstance(x, dict) and x.get('id') in wpisy:", "            if False:"),
    ('D3-8-inwentarz-dowolny', "        if ids != [x['id'] for x in oczek]:", "        if False:"),
    ('D3-9-brak-ist-akceptowany', "    if ist == 'PASS':\n        licz['ist_pass'] += 1", "    if ist in ('PASS', None):\n        licz['ist_pass'] += 1"),
    ('D3-10-ist-fail-akceptowany', "    elif ist == 'FAIL':\n        oc.naruszenie(f'{tag}: inspekcja IST FAIL')",
     "    elif ist == 'FAIL':\n        licz['ist_pass'] += 1"),
    ('D3-11-ist-niewymagany-w-licznikach', "'ist_pass': n,", "'ist_pass': licz['ist_pass'],"),
    ('D3-12-stanowy-poza-ostatnim', "            oc.brak(f'{tag}: przedzial sledzony z wynikiem {v} (nieoczekiwany przedzial stanowy)')",
     "            licz['przedzialy_sledzone'] += 1"),
    ('D3-13-polityka-stanowy-w-srodku', "'TYLKO_STAN' in self.sledzenie[:-1]:", "False:"),
    ('D3-14-brak-dowodu-stanu-ostatniego', "        elif not stan_ok:\n            oc.brak(f'{tag}: przedzial stanowy bez",
     "        elif False:\n            oc.brak(f'{tag}: przedzial stanowy bez"),
    ('D3-15-przechwycenie-jako-akceptacja', "    elif oc.braki:\n        d['werdykt'] = 'NIEKOMPLETNE'",
     "    elif d['przechwycenie'] != 'KOMPLETNE':\n        d['werdykt'] = 'NIEKOMPLETNE'"),
    ('D3-16-kod-procesu-ignorowany', "    if kod not in mapa[werdykt]:", "    if False:"),
    ('D3-17-sha-wyniku-ignorowany', "        if hs != x.get('wyjscie_sha256'):", "        if False:"),
    ('D3-18-rejestr-innej-sesji', "        if rej.get('sesja') != sesja or (rej.get('kontrakt') or {}).get('sha256') != ksha or rej.get('polityka') != polityka.nazwa:",
     "        if False:"),
    ('D3-19-kopia-wyniku', "        if hs in sha_widziane:", "        if False:"),
    ('D3-20-artefakty-ignorowane', "    pow += [f'artefakty: {x}' for x in art['bledy']]", "    pass"),
    ('D3-21-narzedzia-ignorowane', " + [f'narzedzia: {x}' for x in M.sprawdz_narzedzia(kontrakt)]", ""),
    ('D3-22-profil-niewymagany', "    if o.get('profil') != 'pozytywny-v6':", "    if False:"),
    ('D3-23-historia-sledzona', "        elif h.get('status') != 'KOMPLETNA' or h.get('tryb') != 'PELNY' or not isinstance(o.get('zdarzenia'), dict) or not stan_ok:",
     "        elif False:"),
    ('D3-24-kontrakt-wyniku-stanu', "    if (o.get('kontrakt') or {}).get('sha256') != ksha or o.get('punkt_oczekiwany') != polityka.punkty[i]:",
     "    if False:"),
    ('D3-25-niekompletne-przechwycenia', "    for x in sorted(kat.glob('NIEKOMPLETNA-*')) + sorted(kat.glob('NIEUDANA-*')):",
     "    for x in []:"),
    ('D3-26-rejestr-wymagany', "    if rej is None:\n        oc.brak(", "    if rej is None:\n        0 and oc.brak("),
    ('D3-27-zamiana-polecenia', "        if x.get('argv') != p['argv'] or x.get('wyjscie') != p['wyjscie']:", "        if False:"),
    ('D3-28-etykieta-natywna', "'AKCEPTACJA-NATYWNA' if polityka is POLITYKA_NATYWNA_V6 else 'AKCEPTACJA-TESTOWA'", "'AKCEPTACJA-NATYWNA'"),
]
M_SES = [('D3-S1-odroczone-bez-lancucha', "        if diag.get('format') == 5 and self.ktx.uklad.get('stan_v6'):", "        if False:")]
M_ATR = [('D3-A1-brak-tozsamosci-wyniku', "    w['tozsamosc_wyniku'] = ident", "    pass"),
         ('D3-A2-manifest-w-tozsamosci', "            ident[k].update(manifest_sha256=m['manifest_sha256'],", "            ident[k].update(manifest_sha256=None,")]
M_MAN = [('D3-M1-akceptacja-poza-wejsciami', "           'akceptacja_kvm3v6.py')", "           )")]
ZESTAWY = {'stan-audr': (M_STAN, 'stan_v6_6s5a.py'), 'akceptacja-audr': (M_AKC, 'akceptacja_kvm3v6.py'),
           'sesja-audr': (M_SES, 'sesja_kvm3_6s5a.py'), 'atrybucja-audr': (M_ATR, 'atrybucja_tablic_6s5a.py'),
           'manifest-audr': (M_MAN, 'manifest_narzedzi_kvm3p.py')}


def definicje(kat):
    kat.mkdir(parents=True, exist_ok=False)
    zle = []
    for n, (d, mod) in ZESTAWY.items():
        zr = (KORZEN / 'narzedzia/brb' / mod).read_text(encoding='utf-8')
        zle += [(n, x[0], zr.count(x[1])) for x in d if zr.count(x[1]) != 1]
        if len({x[0] for x in d}) != len(d):
            zle.append((n, 'zduplikowane nazwy', 0))
        (kat / f'definicje-{n}.json').write_text(json.dumps([list(x) for x in d], ensure_ascii=False, indent=1) + '\n')
    print(json.dumps({'liczby': {n: len(d) for n, (d, _) in ZESTAWY.items()}, 'wzorce_niejednoznaczne_albo_brak': zle}, ensure_ascii=False))
    return 1 if zle else 0


def analiza(kampanie):
    """Zabity = stan WYKRYTY runnera ORAZ co najmniej jedna linia FAIL testu, ktora nie jest 'FAIL wyjatek'."""
    wynik = {}
    for k in kampanie:
        k = pathlib.Path(k)
        for d in sorted(p for p in k.iterdir() if p.is_dir()):
            log = d / 'wyjscie.log'
            if d.name == 'ORYGINAL' or not log.exists():
                continue
            linie = [x for x in log.read_text(errors='replace').splitlines() if x.startswith('FAIL')]
            beh = [x for x in linie if not x.startswith('FAIL wyjatek')]
            wynik[d.name] = {'fail_behawioralne': len(beh), 'fail_wyjatek': len(linie) - len(beh), 'pierwsza': (beh or linie or [''])[0][:160]}
    print(json.dumps(wynik, indent=1, ensure_ascii=False))
    return 0


if __name__ == '__main__':
    if sys.argv[1] == 'definicje':
        sys.exit(definicje(pathlib.Path(sys.argv[2])))
    sys.exit(analiza(sys.argv[2:]))
