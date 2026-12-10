#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V5: definicje ukierunkowanych kampanii mutacji poprawek V5. Kazdy mutant usuwa / oslabia JEDNA wlasnosc.

Runner: mutanty_audytora_6s5a.py --definicje definicje-<k>.json --modul narzedzia/brb/<modul> --fikstury <opakowanie>
Kampanie:
  magazyn-v5    - migawka_6s5a.py           (V4N-2: pelny polotwarty przedzial PA/VA, domena PMM z ukladu, okno HHDM)
                  opakowanie testy/mutant_modulu_kvm3v4.py (testy/test_kvm3v4.py, w tym D7*)
  atrybucja-v5  - atrybucja_tablic_6s5a.py  (NX fail-closed, uprawnienia efektywne, domena PMM z ukladu migawki)
                  opakowanie testy/mutant_modulu_kvm3v4.py
  przygotowanie - przygotowanie_kvm3v5.py   (przeglad PT fail-closed, kontrakt fail-closed, proba na sucho == 10, weryfikacja)
                  opakowanie testy/mutant_modulu_kvm3v5.py (testy/test_przygotowanie_kvm3v5.py)
Definicje V4 MG8-MG11 / MA7-MA10 dotycza kodu zastapionego w V5 (zastapione przez MV* / AV*); definicje V4 pozostaja
dowodem kampanii V4. Uzycie: mutanty_kvm3v5.py KATALOG
"""
import json
import pathlib
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[2]

M_MAG = [
    ('MV1-domena-nieznana', "    if not isinstance(mapa_rozmiar, int) or mapa_rozmiar <= 0:", "    if False:"),
    ('MV2-domena-bez-PMM', "    domena = min(mapa_rozmiar * 8 * STRONA, OKNO_HHDM)", "    domena = OKNO_HHDM"),
    ('MV3-domena-bez-okna', "    domena = min(mapa_rozmiar * 8 * STRONA, OKNO_HHDM)", "    domena = mapa_rozmiar * 8 * STRONA"),
    ('MV4-domena-64', "        if not isinstance(x, int) or not 0 <= x < DOMENA_64:", "        if False:"),
    ('MV5-n-wyrownanie', "    if n == 0 or n % STRONA:", "    if n == 0:"),
    ('MV6-pa-wyrownanie', "    if pa == 0 or pa % STRONA:", "    if pa == 0:"),
    ('MV7-pa-zero', "    if pa == 0 or pa % STRONA:", "    if pa % STRONA:"),
    ('MV8-koniec-domeny-o-strone', "    if pa + n > domena:", "    if pa + n > domena + STRONA:"),
    ('MV9-koniec-domeny-poczatek', "    if pa + n > domena:", "    if pa >= domena:"),
    ('MV10-va-rowne-hhdm-pa', "    if va != A.HHDM + pa:", "    if False:"),
    ('MV11-va-przepelnienie', "    if va + n > DOMENA_64:", "    if False:"),
    ('MV12-va-kanoniczny', "    if not va_kanoniczny(va) or not va_kanoniczny(va + n - 1) or (va >> 47) != ((va + n - 1) >> 47):", "    if False:"),
    ('MV13-okno-hhdm', "    if not (A.HHDM <= va and va + n <= A.HHDM_KONIEC):", "    if False:"),
    ('MV14-przedzial-pominiety', "    blad = przedzial_magazynu(pa, va, n, mapa_rozmiar)", "    blad = None"),
    ('MV15-zbieranie-bez-domeny', "magazyn_v4(obszary['diag-zdarzenia'], u['diag'], u.get('mapa_rozmiar'))",
     "magazyn_v4(obszary['diag-zdarzenia'], u['diag'], 1 << 40)"),
    ('MV16-strony-razy-strona', "    if strony * STRONA != n:", "    if False:"),
]
M_ATR = [
    ('AV1-nxe-nie-wymagane', "    if not efer & EFER_NXE:   # V5", "    if False:   # V5"),
    ('AV2-nx-strony', "        if e[1] or not e[2] or not e[3]:", "        if e[1] or not e[2]:"),
    ('AV3-user', "        if e[1] or not e[2] or not e[3]:", "        if not e[2] or not e[3]:"),
    ('AV4-zapis', "        if e[1] or not e[2] or not e[3]:", "        if e[1] or not e[3]:"),
    ('AV5-domena-stala', "(m['meta'].get('uklad') or {}).get('mapa_rozmiar')", "131072"),
]
M_PRZ = [
    ('PZ1-plan-kod', "    if r.returncode != 0:\n        raise Porazka(f'plan: kod", "    if False:\n        raise Porazka(f'plan: kod"),
    ('PZ2-plan-json-polkniety', "        raise Porazka(f'plan: znieksztalcony wynik ({e})') from None", "        return 1, None"),
    ('PZ3-plan-obiekt', "    if not isinstance(j, dict):\n        raise Porazka('plan: wynik nie jest obiektem')",
     "    if False:\n        raise Porazka('plan: wynik nie jest obiektem')"),
    ('PZ4-plan-uklad', "    if j.get('uklad') != 'OK':", "    if False:"),
    ('PZ5-plan-typ-pt', "    if type(p) is not int or p <= 0:", "    if p is None:"),
    ('PZ6-plan-zbuduj-prawdziwe', "    if j.get('zbuduj_dolne_4gib') is not True:", "    if not j.get('zbuduj_dolne_4gib'):"),
    ('PZ7-plan-zbuduj', "    if j.get('zbuduj_dolne_4gib') is not True:", "    if False:"),
    ('PZ8-pula', "    if p > pula:", "    if p > pula + 1:"),
    ('PZ9-baza-pominieta', "            except Porazka as e:\n                raise Porazka(f'{et} baza {b:#x}: {e}') from None",
     "            except Porazka as e:\n                continue"),
    ('PZ10-licznik-baz', "        if sum(hist.values()) != len(bazy):", "        if False:"),
    ('PZ11-nm-kod', "    if r.returncode != 0:\n        raise Porazka(f'nm", "    if False:\n        raise Porazka(f'nm"),
    ('PZ12-symbole', "    if braki:", "    if False:"),
    ('PZ13-koniec-start', "    if w['__kernel_end'] <= w['__kernel_start']:", "    if False:"),
    ('PZ14-brak-elf', "    if not elfy:", "    if False:"),
    ('PZ15-pula-zero', "    if type(pula) is not int or pula <= 0:", "    if False:"),
    ('PZ16-katalog-istnieje', "    if wyj.exists() or wyj.is_symlink():", "    if False:"),
    ('PZ17-commit-hex', "        if not isinstance(getattr(o, n), str) or not RE_SHA1.match(getattr(o, n)):", "        if False:"),
    ('PZ18-te-same-sesje', "    if o.sesja == o.sesja_proba:", "    if False:"),
    ('PZ19-manifest-kod', "        if r.returncode != 0 or not mf.is_file():", "        if not mf.is_file():"),
    ('PZ20-manifest-dysk', "        if bm:\n            raise Porazka(f'manifest niezgodny", "        if False:\n            raise Porazka(f'manifest niezgodny"),
    ('PZ21-kontrakt-kod', "            if r.returncode != 0 or not p.is_file():", "            if not p.is_file():"),
    ('PZ22-kontrakt-nieweryfikowany', "            sprawdz_kontrakt(p, s, ocz, manifest)\n", ""),
    ('PZ23-tozsamosci', "        if k.get(n) != v:", "        if False:"),
    ('PZ24-kontrakt-manifest', "    if k.get('narzedzia') != manifest:", "    if False:"),
    ('PZ25-kontrakt-bledy', "    if b or k is None:", "    if k is None:"),
    ('PZ26-kontrakt-sesja', "    if k.get('sesja') != sesja:", "    if False:"),
    ('PZ27-kontrakt-v2', "    if k.get('wersja_kontraktu') != 2:", "    if False:"),
    ('PZ28-proba-kod', "        if r.returncode != KOD_NA_SUCHO:", "        if r.returncode < 0:"),
    ('PZ29-proba-json', "        if not isinstance(jp, dict) or jp.get('kod_wyjscia') != KOD_NA_SUCHO:", "        if not isinstance(jp, dict):"),
    ('PZ30-proba-zmiana-kontraktu', "        if sha256_pliku(kp) != h_proby:", "        if False:"),
    ('PZ31-proba-na-kontrakcie-sesji', "'--kontrakt', str(kp),", "'--kontrakt', str(kontrakty[o.sesja]),"),
    ('PZ32-promocja-przy-porazce', "    except Porazka as e:\n        (wyj / 'BLAD.json')",
     "    except Porazka as e:\n        rob.rename(wyj / 'zatwierdzone')\n        (wyj / 'BLAD.json')"),
    ('PZ33-brak-BLAD', "        (wyj / 'BLAD.json').write_text(", "        (wyj / 'BLAD.txt').write_text("),
    ('PZ34-weryfikuj-skrot', "        if sha256_pliku(p) != v['sha256']:", "        if False:"),
    ('PZ35-weryfikuj-zbior', "    if set(proc['pliki']) != wymagane:", "    if False:"),
    ('PZ36-weryfikuj-kroki', "    if proc.get('kroki') != ['manifest', 'kontrakty', 'proba-na-sucho']:", "    if False:"),
    ('PZ37-weryfikuj-narzedzia', "    if bm:\n        raise Porazka(f'narzedzia na dysku", "    if False:\n        raise Porazka(f'narzedzia na dysku"),
    ('PZ38-weryfikuj-wersja', "    if not isinstance(proc, dict) or proc.get('wersja') != WERSJA or not isinstance(proc.get('pliki'), dict):",
     "    if not isinstance(proc, dict) or not isinstance(proc.get('pliki'), dict):"),
    ('PZ39-main-oserror', "    except (Porazka, OSError, subprocess.SubprocessError) as e:", "    except Porazka as e:"),
    ('PZ40-limit-czasu', "    kw.setdefault('timeout', LIMIT_PODPROCESU_S)\n", ""),
    ('PZ41-wynik-pt-nadpisywany', "            with open(o.wyjscie, 'x', encoding='utf-8') as f:", "            with open(o.wyjscie, 'w', encoding='utf-8') as f:"),
    ('PZ42-etykieta', "                if '=' not in s:", "                if False:"),
]


def main():
    kat = pathlib.Path(sys.argv[1])
    kat.mkdir(parents=True, exist_ok=False)
    zestawy = {'magazyn-v5': (M_MAG, 'migawka_6s5a.py'), 'atrybucja-v5': (M_ATR, 'atrybucja_tablic_6s5a.py'),
               'przygotowanie': (M_PRZ, 'przygotowanie_kvm3v5.py')}
    zle = []
    for n, (d, mod) in zestawy.items():
        zr = (KORZEN / 'narzedzia/brb' / mod).read_text(encoding='utf-8')
        zle += [(n, x[0], zr.count(x[1])) for x in d if zr.count(x[1]) != 1]
        if len({x[0] for x in d}) != len(d):
            zle.append((n, 'zduplikowane nazwy', 0))
        (kat / f'definicje-{n}.json').write_text(json.dumps([list(x) for x in d], ensure_ascii=False, indent=1) + '\n',
                                                encoding='utf-8')
    print(json.dumps({'liczby': {n: len(d) for n, (d, _) in zestawy.items()}, 'wzorce_niejednoznaczne_albo_brak': zle},
                     ensure_ascii=False))
    return 1 if zle else 0


if __name__ == '__main__':
    sys.exit(main())
