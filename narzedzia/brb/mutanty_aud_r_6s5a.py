#!/usr/bin/env python3
"""Faza 6-S.5a-AUD-R: definicje kampanii mutacji korekt R1 / R2 / kompletnosci / adaptera KVM-3.

Runner: mutanty_audytora_6s5a.py --definicje definicje-<k>.json --modul narzedzia/brb/<modul>
        --fikstury testy/mutant_modulu_aud_r_6s5a.py
Kampanie (kazdy mutant = jedna wlasnosc wymagana przez dyrektywe AUD-R):
  migawka-r   - migawka_6s5a.py      (tozsamosc, tryby, zrodla obowiazkowe, limity, schemat, kontrole surowych struktur)
  offline-r   - audyt_offline_6s5a.py (kody wyjscia, rozdzielenie trybow)
  atrybucja-r - atrybucja_tablic_6s5a.py (kompletnosc, zgodnosc migawek, aliasy, przynaleznosc, bufor zdarzen, kody)
  sesja-r     - sesja_kvm3_6s5a.py   (wstrzymanie, okno, nowy czytnik, publikacja, rozliczenie punktow, tozsamosc)
Uzycie: mutanty_aud_r_6s5a.py KATALOG  (zapisuje definicje-*.json; sprawdza jednoznacznosc wzorcow wzgledem zrodel)
"""
import json
import pathlib
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[2]

M_MIGAWKA = [
    ('MR1-tozsamosci-artefaktow-ignorowane', "        if art.get(n) != kontrakt.get(n):", "        if False:"),
    ('MR2-fikstura-jako-natywna', "    if m.get('wersja', WERSJA) < 2 or meta.get('tryb') != 'natywny' or 'fikstura' in art:",
     "    if m.get('wersja', WERSJA) < 2:"),
    ('MR3-uklad-z-deklaracji', "    if uk != kontrakt.get('uklad_sha256') or u.get('uklad_sha256') != kontrakt.get('uklad_sha256'):",
     "    if u.get('uklad_sha256') != kontrakt.get('uklad_sha256'):"),
    ('MR4-punkt-niesprawdzany', "    if art.get('punkt') != punkt:", "    if False:"),
    ('MR5-kontrakt-w-migawce', "        if km == kk.parent or km in kk.parents:", "        if False:"),
    ('MR6-syntetyczny-jako-akceptacja', "        w['werdykt_akceptacji'] = 'NIE-DOTYCZY (fikstura syntetyczna)'",
     "        w['werdykt_akceptacji'] = w['werdykt']"),
    ('MR7-brak-zrodla-nie-brakiem', "    braki = [f'brak wymaganego zrodla {n} (brak dowodu nie jest zerem)' for n in wymagane if n not in zr]",
     "    braki = []"),
    ('MR8-manifest-bez-limitu-przed-odczytem', "    if pm.stat().st_size > MAKS_MANIFEST:", "    if False:"),
    ('MR9-bez-budzetu-wejscia', "    if suma > MAKS_WEJSCIA:", "    if False:"),
    ('MR10-nieznany-obszar-przyjety',
     "            if n is None or not NAZWA_OBSZARU.match(n) or (n not in OBSZARY and not RE_OBSZAR_DYN.match(n)):",
     "            if n is None or not NAZWA_OBSZARU.match(n):"),
    ('MR11-bez-schematu-dlugosci', "        if not isinstance(o, int) or o != len(b):", "        if False:"),
    ('MR12-wolne-poza-domena', "        poza += (a & ~b).bit_count()", "        poza += 0"),
    ('MR13-licznik-mapowan-SHM', "        if o['aktywny'] and o['mapowania'] != licz[o['indeks']]:", "        if False:"),
    ('MR14-generacja-SHM', "        if o['aktywny'] and o['generacja'] != gen[o['indeks']]:", "        if False:"),
    ('MR15-twierdzenia-SHM-bez-porownania',
     "        if shm is not None and twierdzenia is not None and sorted(shm) != sorted(twierdzenia):", "        if False:"),
    ('MR16-UX-na-niezapieczetowanej', "                        if ramki.get(f, (0, 0))[0] != 3:", "                        if False:"),
    ('MR17-licznik-odwolan-kodu', "        if stan == 3 and odw != licz.get(f, 0):", "        if False:"),
    ('MR18-MMIO-bez-MADT', "    if [list(x) for x in mmio] != meta.get('mmio'):", "    if False:"),
    ('MR19-MADT-spoza-XSDT', "        if zr['acpi-madt'].get('adres') not in wpisy_sdt(ob['acpi-sdt'], rodzaj):", "        if False:"),
    ('MR20-CPU-bez-dowodu', "    if oczek is None or cpu.get('maxphyaddr') != oczek:", "    if False:"),
    ('MR21-generacje-procesow',
     "    k = [f'proces {pid} ({stan}) bez generacji' for pid, stan, _ in procesy if 0 < pid < n and stan != 'PUSTY' and not gen[pid]]",
     "    k = []"),
    ('MR22-kontrole-natywne-wylaczone', "    if tryb == 'natywny':\n        braki += [f'konflikt CPU",
     "    if False:\n        braki += [f'konflikt CPU"),
    ('MR23-kontrakt-bez-pol-SHA', "        if not isinstance(k.get(n), str) or not RE_SHA.match(k[n]):", "        if False:"),
    ('MR24-tozsamosc-nie-blokuje', "    if bt:\n        w['werdykt_akceptacji'] = 'NIEKOMPLETNE'",
     "    if False:\n        w['werdykt_akceptacji'] = 'NIEKOMPLETNE'"),
    ('MR25-zrodlo-niekompletne-ignorowane',
     "    braki += [f'zrodlo {n} niekompletne: {z.get(\"blad\")}' for n, z in sorted(zr.items()) if not z['kompletne']]",
     "    braki += []"),
]
M_OFFLINE = [
    ('OR1-syntetyczny-kod-0', "KOD = {'PASS': 0, 'PASS-SYNTETYCZNY': 10, 'FAIL': 1}", "KOD = {'PASS': 0, 'PASS-SYNTETYCZNY': 0, 'FAIL': 1}"),
    ('OR2-syntetyczny-jako-PASS', "            werdykt = 'PASS-SYNTETYCZNY' if w['werdykt'] == 'PASS' else w['werdykt']",
     "            werdykt = w['werdykt']"),
    ('OR3-natywny-werdykt-audytu', "            werdykt = w['werdykt_akceptacji']", "            werdykt = w['werdykt']"),
    ('OR4-natywny-bez-kontraktu', "(o.tryb == 'natywny' and (not o.kontrakt or not o.punkt)) or \\",
     "False or \\"),
    ('OR5-kontrakt-odrzucony-ignorowany', "            if bk:\n                raise M.BladMigawki('kontrakt tozsamosci odrzucony: '",
     "            if False:\n                raise M.BladMigawki('kontrakt tozsamosci odrzucony: '"),
    ('OR6-bez-trybu', "    if o.tryb is None or (o.tryb == 'natywny'", "    if (o.tryb == 'natywny'"),
]
M_ATRYBUCJA = [
    ('AR1-zrodla-obowiazkowe', "        brak = [z for z in M.WYMAGANE_ATRYBUCJA if not m['zrodla'].get(z, {}).get('kompletne')]",
     "        brak = []"),
    ('AR2-porzadek-punktow',
     "    if not (isinstance(na, int) and isinstance(nb, int) and na < nb) or aa.get('punkt') == ab.get('punkt'):", "    if False:"),
    ('AR3-sesja-niesprawdzana', "    for k in ('sesja', 'elf_sha256', 'commit'):", "    for k in ('elf_sha256', 'commit'):"),
    ('AR4-domena-dostepnosci', "        elif bytes(oa['pmm-dostepne']) != bytes(ob['pmm-dostepne']):", "        elif False:"),
    ('AR5-uklad-niesprawdzany', "    if ua != ub:", "    if False:"),
    ('AR6-alias-jako-lisc', "                dodaj(aliasy if hhdm_ksztalt or tozs_ksztalt else liscie, p, p + rozm)",
     "                dodaj(liscie, p, p + rozm)"),
    ('AR7-dolna-polowa-korzeni', "        for i in range(512):\n            e = t[i]\n            if not e & 1:\n                continue\n            va = A.kanoniczny",
     "        for i in range(256 if poziom == 4 and k != korzenie[0] else 512):\n            e = t[i]\n            if not e & 1:\n                continue\n            va = A.kanoniczny"),
    ('AR8-przepelnienie', "    if hb['przepelnienie'] or hb['zapisane'] > hb['pojemnosc']:", "    if False:"),
    ('AR9-nieuzbrojony', "        if not h['uzbrojony']:", "        if False:"),
    ('AR10-kody-wyjscia', "KODY = {'WYJASNIONE': 0, 'NIEWYJASNIONE': 1, 'NIEKOMPLETNE': 2}",
     "KODY = {'WYJASNIONE': 0, 'NIEWYJASNIONE': 0, 'NIEKOMPLETNE': 0}"),
    ('AR11-niewyjasnione-pominiete', "    elif atr['niewyjasniona'] or atr['alias-nieautoryzowany']:", "    elif atr['alias-nieautoryzowany']:"),
    ('AR12-natywny-bez-tozsamosci', "    if tryb == 'natywny':\n        if kontrakt is None:", "    if False:\n        if kontrakt is None:"),
    ('AR13-luka-numeracji', "        if z['numer'] != i + 1 or z['rodzaj'] not in RODZAJE_ZDARZEN", "        if z['rodzaj'] not in RODZAJE_ZDARZEN"),
    ('AR14-diag-bez-bufora', "        return None, ['artefakt diagnostyczny bez bufora zdarzen w migawce']", "        return None, []"),
    ('AR15-domena-wolnych', "        for n, o in (('przed', oa), ('po', ob)):\n            b += [f'migawka {n}: {k}'",
     "        for n, o in ():\n            b += [f'migawka {n}: {k}'"),
    ('AR16-ciagly-jedna-ramka', "            n = z['poziom'] if z['rodzaj'] == 5 else 1", "            n = 1"),
]
M_SESJA = [
    ('SR1-bez-kontroli-wstrzymania', "        if not ok:\n            raise BladPunktu(f'VM nie jest wstrzymana po stop",
     "        if False:\n            raise BladPunktu(f'VM nie jest wstrzymana po stop"),
    ('SR2-KONIEC-OKNA-ignorowany', "        if f'PUNKT {nazwa} KONIEC-OKNA' in log:", "        if False:"),
    ('SR3-RIP-niesprawdzany', "'RIP w oknie': w_oknie,", "'RIP w oknie': True,"),
    ('SR4-IF-niesprawdzany', "spoj = {'IF=0': not rej['RFL'] >> 9 & 1,", "spoj = {'IF=0': True,"),
    ('SR5-niekompletna-jako-kompletna', "        kompletna = not nk and nieruchoma", "        kompletna = True"),
    ('SR6-czytnik-wspoldzielony',
     "        zrodlo = M.ZrodloQMP(qmp, dict(ktx.uklad['symbole']), (kat / f'tmp-{nn}.bin').resolve())   # NOWY czytnik",
     "        zrodlo = ktx.__dict__.setdefault('_z', M.ZrodloQMP(qmp, dict(ktx.uklad['symbole']), (kat / f'tmp-{nn}.bin').resolve()))"),
    ('SR7-cont-przed-przechwyceniem', "        qmp.polecenie('stop')\n        ok, st = wstrzymana(qmp)",
     "        qmp.polecenie('stop')\n        qmp.polecenie('cont')\n        ok, st = wstrzymana(qmp)"),
    ('SR8-dwa-okna-naraz', "            elif i < len(nowe) - 1:", "            elif False:"),
    ('SR9-kolejnosc-punktow', "            elif n != oczek:", "            elif False:"),
    ('SR10-bez-weryfikacji-zapisu', "            M.wczytaj_migawke(staging)                     # weryfikacja zapisu (manifest, skroty, schemat)",
     "            pass"),
    ('SR11-nadpisanie-dowodu', "            os.rename(staging, cel)", "            shutil.rmtree(cel, ignore_errors=True)\n            os.rename(staging, cel)"),
    ('SR12-rejestry-nieScisle', "        if len(tr) != 1:", "        if not tr:"),
    ('SR13-zegar-bez-stosu', "            if any(a <= v < b for v in struct.unpack(f'<{SLOWA_STOSU}Q', st)):", "            if True:"),
    ('SR14-rozliczenie-zawsze-kompletne', "        kompletna = not brak and all(", "        kompletna = True or not brak and all("),
    ('SR15-adapter-bez-tozsamosci', "    if h != kontrakt.get('adapter_sha256'):", "    if False:"),
    ('SR16-CPU-bez-dowodu', "    cpu['zweryfikowane'] = len(g) == 1 and not M.kontrola_cpu(cpu)", "    cpu['zweryfikowane'] = True"),
    ('SR17-CR3-niesprawdzany', "'CR3=baza (twierdzenie)': tw['baza_pa'] is not None and tw['baza_pa'] == rej['CR3'] & A.MASKA_ADRESU}",
     "'CR3=baza (twierdzenie)': True}"),
    ('SR18-niepelna-linia-okna', "RE_OKNO = re.compile(r'PUNKT (\\S+) OKNO ms=(\\d+)\\r?\\n')", "RE_OKNO = re.compile(r'PUNKT (\\S+) OKNO ms=(\\d+)')"),
]


def main():
    kat = pathlib.Path(sys.argv[1])
    kat.mkdir(parents=True, exist_ok=False)
    zestawy = {'migawka-r': (M_MIGAWKA, 'migawka_6s5a.py'), 'offline-r': (M_OFFLINE, 'audyt_offline_6s5a.py'),
               'atrybucja-r': (M_ATRYBUCJA, 'atrybucja_tablic_6s5a.py'), 'sesja-r': (M_SESJA, 'sesja_kvm3_6s5a.py')}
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
