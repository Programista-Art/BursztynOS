#!/usr/bin/env python3
"""Faza 6-S.5a-V6-OBS-R: ukierunkowane mutacje weryfikacji kontekstu obserwacji (kazdy mutant oslabia JEDNA wlasnosc).

Definicje JSON dla runnera mutanty_audytora_6s5a.py (bez zmian) z opakowaniem testy/mutant_modulu_v6_obs_r.py. Analiza:
mutanty_kvm3v6_audr.analiza (ponowne uzycie: zabity = WYKRYTY runnera i >= 1 linia FAIL inna niz 'FAIL wyjatek').
Uzycie: mutanty_v6_obs_r.py definicje KATALOG | mutanty_v6_obs_r.py analiza KATALOG_KAMPANII...
"""
import json
import pathlib
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
M_KX = [
    ('X1-sciezka-A-bez-granicy-instrukcji', "    if w is not True:\n        return None, f'RIP: {o}', d", "    if False:\n        return None, f'RIP: {o}', d"),
    ('X2-sciezka-B-bez-stosu-przyjeta', "        return None, 'B: brak dowodu stosu tej obserwacji', d",
     "        return True, 'B: brak dowodu stosu tej obserwacji', d"),
    ('X3-rejestry-rekordu-niesprawdzane', "        if any(int(rp[k], 16) != rg[k] for k in ('RIP', 'RSP', 'CR3')):", "        if False:"),
    ('X4-bez-K1-ra-minus-1', "        if f1 is None or c1 is None or f0 != f1 or c0 != c1:", "        if False:"),
    ('X5-bez-K2-granicy-wywolania', "        if g is not True:\n            return None, f'B: {og} (K2)', d",
     "        if False:\n            return None, f'B: {og} (K2)', d"),
    ('X6-K2-forma-niesprawdzana', "    if forma not in rodzaje_aw:", "    if False:"),
    ('X7-K4-migawka-innej-sesji', "    if art.get('sesja') != sesja or art.get('punkt') != pk.get('punkt') or art.get('numer_punktu') != pk.get('numer'):\n        return False, 'migawka innej",
     "    if False:\n        return False, 'migawka innej"),
    ('X8-K4-rejestry-migawki', "    if meta.get('rejestry_tekst') != pk.get('rejestry_surowe'):\n        return False, 'surowe rejestry punktu != rejestry_tekst",
     "    if False:\n        return False, 'surowe rejestry punktu != rejestry_tekst"),
    ('X9-K5-CR3-migawki', "    if cr3 != (meta.get('rejestry') or {}).get('CR3'):", "    if False:"),
    ('X10-K5-PA-niesprawdzane', "        if int(t['pa'], 16) != pa_walker or pa_walker != pa_ad:", "        if False:"),
    ('X11-K5-uprawnienia-niesprawdzane', "        if not t['zapis'] or t['uzytkownik']:", "        if False:"),
    ('X12-K5-U-tylko-z-liscia', "w, u, nx = w and bool(e & 2), u and bool(e & 4), nx or bool(e >> 63)",
     "w, u, nx = w and bool(e & 2), bool(e & 4), nx or bool(e >> 63)"),
    ('X13-K5-nieobecna-strona', "        if not t['obecna'] or pa_walker is None:", "        if False:"),
    ('X15-stos-zadeklarowany-niesprawdzany', "    if isinstance(pk.get('stos'), dict) and not isinstance(stos_bajty, (bytes, bytearray)):\n        return None, 'stos zadeklarowany",
     "    if False:\n        return None, 'stos zadeklarowany"),
    ('X14-A-bez-stosu-bez-K4', "        if meta.get('rejestry_tekst') != pk.get('rejestry_surowe') or art.get('sesja') != sesja or \\\n",
     "        if False and \\\n"),
]
M_SES = [
    ('S1-B-bez-ELF-przyjeta', "        dowod['sciezka'] = 'B'\n        return None, 'B: brak ELF", "        dowod['sciezka'] = 'B'\n        return True, 'B: brak ELF"),
    ('S2-wynik-kontekstu-ignorowany', "        spoj['kontekst obserwacji (A/B)'] = w_oknie is True", "        spoj['kontekst obserwacji (A/B)'] = True"),
    ('S3-stos-niezachowany', "        pk['stos'], pk['kontekst'] = rs, dict(", "        pk['stos'], pk['kontekst'] = None, dict("),
]
M_AKC = [
    ('K1-kontekst-pominiety', "    d['kontekst'] = ocen_konteksty(oc, kat, kontrakt, rej, pkty, sesja, polityka, licz)", "    d['kontekst'] = {}"),
    ('K2-sprzecznosc-jako-przyjecie', "        elif w is False:\n            oc.naruszenie(f'{tag}: {opis}')",
     "        elif w is False:\n            licz['kontekst_obserwacji'] += 1"),
    ('K3-ELF-bez-tozsamosci', "    if sha256_pliku(sc) != kontrakt.get('elf_sha256') or e.get('sha256') != kontrakt.get('elf_sha256'):", "    if False:"),
    ('K4-stos-bez-SHA', "    return b if len(b) == s.get('dlugosc') and hashlib.sha256(b).hexdigest() == s.get('sha256') else None", "    return b"),
]
ZESTAWY = {'kontekst': (M_KX, 'kontekst_v6_6s5a.py'), 'sesja': (M_SES, 'sesja_kvm3_6s5a.py'), 'akceptacja': (M_AKC, 'akceptacja_kvm3v6.py')}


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


if __name__ == '__main__':
    if sys.argv[1] == 'definicje':
        sys.exit(definicje(pathlib.Path(sys.argv[2])))
    import mutanty_kvm3v6_audr as MA
    sys.exit(MA.analiza(sys.argv[2:]))
