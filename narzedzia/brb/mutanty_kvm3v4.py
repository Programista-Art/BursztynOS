#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V4: definicje ukierunkowanych kampanii mutacji nowych wlasnosci (magazyn poza obrazem, bramka granicy
obrazu, kod wyjscia adaptera, uklad formatu 4). Kazdy mutant usuwa / oslabia JEDNA wlasnosc.

Runner: mutanty_audytora_6s5a.py --definicje definicje-<k>.json --modul narzedzia/brb/<modul>
        --fikstury testy/mutant_modulu_kvm3v4.py
Kampanie:
  magazyn-mig  - migawka_6s5a.py           (walidacja deskryptora przed odczytem, zrodlo wymagane, schemat dlugosci)
  magazyn-atr  - atrybucja_tablic_6s5a.py  (przejscie tablic, uprawnienia efektywne, wlasnosc PMM, para, rekordy z magazynu)
  granica      - granica_obrazu_kvm3v4.py  (limit ze zrodla, p_memsz, zaokraglenie, symbole, PT_LOAD, przepelnienia)
  sesja-v4     - sesja_kvm3_6s5a.py        (jeden autorytatywny kod: KVM, rozruch, wyjatki, przerwanie, finalizacja)
  uklad-v4     - uklad_jadra_kvm3.py       (wykrywanie formatu 4, rozmiar deskryptora, magazyn wielokrotnoscia rekordu)
Uzycie: mutanty_kvm3v4.py KATALOG  (zapisuje definicje-*.json; sprawdza jednoznacznosc wzorcow wzgledem zrodel)
"""
import json
import pathlib
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[2]

M_MIG = [
    ('MG1-stan-alokacji', "    if st != ALOKACJA_GOTOWY_V4 or kod:", "    if False:"),
    ('MG2-kod-bledu-ignorowany', "    if st != ALOKACJA_GOTOWY_V4 or kod:", "    if st != ALOKACJA_GOTOWY_V4:"),
    ('MG3-nieuzbrojony', "    if pole('db_uzbrojony', 4) != 1:", "    if False:"),
    ('MG4-rozmiar-z-goscia', "    if n != ud['rozmiar_magazynu'] or strony", "    if False or strony"),
    ('MG5-strony', "strony != ud['strony_magazynu'] or poj", "False or poj"),
    ('MG6-pojemnosc', "poj != ud['pojemnosc'] or \\", "False or \\"),
    ('MG7-rozmiar-rekordu', "            pole('db_rozmiar_rekordu', 4) != ud['dz_rozmiar']:", "            False:"),
    ('MG8-pa-wyrownanie', "    if pa == 0 or pa & (STRONA - 1) or pa >= A.MAKS_PHYS", "    if pa == 0 or pa >= A.MAKS_PHYS"),
    ('MG9-pa-zero', "    if pa == 0 or pa & (STRONA - 1)", "    if pa & (STRONA - 1)"),
    ('MG10-koniec-poza-MAKS', " or pa + strony * STRONA > A.MAKS_PHYS:", ":"),
    ('MG11-va-hhdm', "    if va != A.HHDM + pa or not va_kanoniczny(va):", "    if not va_kanoniczny(va):"),
    ('MG12-kanonicznosc', "    return 0 <= va < 1 << 64 and (va >> 47) in (0, 0x1FFFF)", "    return True"),
    ('MG13-dlugosc-deskryptora', "    if len(deskryptor) != ud['db_rozmiar']:", "    if False:"),
    ('MG14-magazyn-niewymagany', "WYMAGANE_DIAG4 = ('diag-zdarzenia', 'diag-magazyn')", "WYMAGANE_DIAG4 = ('diag-zdarzenia',)"),
    ('MG15-format4-jak-v1', "    if u.get('diag') and u['diag'].get('format') == 4:", "    if False:"),
]
M_ATR = [
    ('MA1-brak-magazynu', "        return [f'magazyn zdarzen {n}: brak surowego magazynu w migawce (brak dowodu nie jest zerem)'], pa",
     "        return [], pa"),
    ('MA2-dlugosc-magazynu', "    if len(o) != rozm:\n        return [f'magazyn zdarzen {n}: dlugosc", "    if False:\n        return [f'magazyn zdarzen {n}: dlugosc"),
    ('MA3-brak-CR3', "    if cr3 is None or efer is None:\n        return [f'magazyn", "    if False:\n        return [f'magazyn"),
    ('MA4-brak-PMM', "    if None in pmm:\n        return [f'magazyn", "    if False:\n        return [f'magazyn"),
    ('MA5-tlumaczenie', "        if e is None or e[0] != pa + i * M.STRONA:", "        if e is None:"),
    ('MA6-nieobecna', "        if e is None or e[0] != pa + i * M.STRONA:", "        if e is not None and e[0] != pa + i * M.STRONA:"),
    ('MA7-user', "        if e[1] or not e[2] or (efer & EFER_NXE and not e[3]):", "        if not e[2] or (efer & EFER_NXE and not e[3]):"),
    ('MA8-zapis', "        if e[1] or not e[2] or (efer & EFER_NXE and not e[3]):", "        if e[1] or (efer & EFER_NXE and not e[3]):"),
    ('MA9-nx', "        if e[1] or not e[2] or (efer & EFER_NXE and not e[3]):", "        if e[1] or not e[2]:"),
    ('MA10-nx-bez-EFER', "        if e[1] or not e[2] or (efer & EFER_NXE and not e[3]):", "        if e[1] or not e[2] or not e[3]:"),
    ('MA11-AND-zapisu', "user, zapis, nx = user and bool(e & 4), zapis and bool(e & 2), nx or bool(e >> 63)",
     "user, zapis, nx = user and bool(e & 4), bool(e & 2), nx or bool(e >> 63)"),
    ('MA12-AND-user', "user, zapis, nx = user and bool(e & 4), zapis and bool(e & 2), nx or bool(e >> 63)",
     "user, zapis, nx = bool(e & 4), zapis and bool(e & 2), nx or bool(e >> 63)"),
    ('MA13-OR-nx', "user, zapis, nx = user and bool(e & 4), zapis and bool(e & 2), nx or bool(e >> 63)",
     "user, zapis, nx = user and bool(e & 4), zapis and bool(e & 2), bool(e >> 63)"),
    ('MA14-pmm-wolna', "        if A.bit_mapy(pmm[0], r) or not A.bit_mapy(pmm[1], r):", "        if not A.bit_mapy(pmm[1], r):"),
    ('MA15-pmm-domena', "        if A.bit_mapy(pmm[0], r) or not A.bit_mapy(pmm[1], r):", "        if A.bit_mapy(pmm[0], r):"),
    ('MA16-para-pa', "        if not pr and magazyny[0] != magazyny[1]:", "        if False:"),
    ('MA17-magazyn-niesprawdzany', "    if fmt == 4 and not pr:\n        for n, m in", "    if False:\n        for n, m in"),
    ('MA18-rekordy-z-deskryptora', "    b, baza = (mb['obszary']['diag-magazyn'], 0) if fmt == 4 else (obszary[1], u['db_zdarzenia'])",
     "    b, baza = (obszary[1], 0) if fmt == 4 else (obszary[1], u['db_zdarzenia'])"),
    ('MA19-magia-v4', "    magia_ocz, wersja_ocz = (MAGIA_DIAG4, 4) if fmt == 4 else (MAGIA_DIAG3, 3)",
     "    magia_ocz, wersja_ocz = (MAGIA_DIAG3, 3) if fmt == 4 else (MAGIA_DIAG3, 3)"),
    ('MA20-tylko-pierwsza-strona', "    for i in range(u['strony_magazynu']):", "    for i in range(1):"),
    ('MA21-duza-strona-offset', "            return (e & A.MASKA_ADRESU & ~(rozm - 1)) | (va & (rozm - 1)), user, zapis, nx",
     "            return (e & A.MASKA_ADRESU & ~(rozm - 1)), user, zapis, nx"),
]
M_GRANICA = [
    ('GR1-memsz-zamiast-filesz', "            ladowane.append({'indeks': i, 'vaddr': p_vaddr, 'memsz': p_memsz, 'filesz': p_filesz, 'koniec': p_vaddr + p_memsz})",
     "            ladowane.append({'indeks': i, 'vaddr': p_vaddr, 'memsz': p_memsz, 'filesz': p_filesz, 'koniec': p_vaddr + p_filesz})"),
    ('GR2-bez-zaokraglenia', "    koniec_strony = -(-koniec_ladowany // STRONA) * STRONA", "    koniec_strony = koniec_ladowany // STRONA * STRONA"),
    ('GR3-limit-ostry', "    if efektywny > limit:", "    if efektywny > limit + STRONA:"),
    ('GR4-tylko-symbol', "    efektywny = max(koniec_strony, kend if kend is not None else 0)", "    efektywny = kend if kend is not None else 0"),
    ('GR5-symbol-krotszy', "        if kend < koniec_strony:", "        if False:"),
    ('GR6-brak-symbolu', "        if len(v) == 0:\n            pr.append(f'brak symbolu {n}')", "        if False:\n            pr.append(f'brak symbolu {n}')"),
    ('GR7-konflikt', "        elif len(set(v)) > 1 or len(v) > 1:", "        elif False:"),
    ('GR8-start', "    if kstart is not None and kstart != pocz:", "    if False:"),
    ('GR9-wyrownanie', "        if kend % STRONA:", "        if False:"),
    ('GR10-filesz-memsz', "        if p_filesz > p_memsz:", "        if False:"),
    ('GR11-przepelnienie', "        if p_vaddr + p_memsz >= U64 or p_offset + p_filesz >= U64:", "        if p_offset + p_filesz >= U64:"),
    ('GR12-zakres-pliku', "        if p_offset + p_filesz > len(b):", "        if False:"),
    ('GR13-nachodzenie', "        if c['vaddr'] < a['koniec']:", "        if False:"),
    ('GR14-static-assert', "    if len(sa) != 1 or int(sa[0], 16) != limit:", "    if False:"),
    ('GR15-wyrazenie', "    if wyr != 'RING3_BASE - KERNEL_RING3_GUARD_MIN':", "    if False:"),
    ('GR16-undef-jako-definicja', "                if n in ('__kernel_start', '__kernel_end') and st_shndx != SHN_UNDEF:",
     "                if n in ('__kernel_start', '__kernel_end'):"),
    ('GR17-kod-FAIL-0', "        kod = 0 if w['werdykt'] == 'PASS' else 1", "        kod = 0"),
    ('GR18-zaokraglenie-przepelnienie', "    if koniec_strony >= U64:", "    if False:"),
    ('GR19-maszyna', "    if e_machine != 62:", "    if False:"),
    ('GR20-podwojna-definicja', "    if len(m) != 1:\n        raise BladWejscia(f'pamiec.h: {nazwa} zdefiniowane", "    if not m:\n        raise BladWejscia(f'pamiec.h: {nazwa} zdefiniowane"),
]
M_SESJA = [
    ('SV1-kvm-kod-2', "    if w.get('kvm_nieaktywne'):\n        return KOD_ODMOWY", "    if False:\n        return KOD_ODMOWY"),
    ('SV2-kvm-bez-powodu', "    if w.get('kvm_nieaktywne'):\n        pow.append", "    if False:\n        pow.append"),
    ('SV3-wyjatek-cichy', "    if w.get('wyjatek'):\n        pow.append", "    if False:\n        pow.append"),
    ('SV4-przerwanie-ciche', "    if w.get('przerwano'):\n        pow.append", "    if False:\n        pow.append"),
    ('SV5-finalizacja-cicha', "    if w.get('wyjatek_finalizacji'):\n        pow.append", "    if False:\n        pow.append"),
    ('SV6-return-rozruch', "                raise PrzerwanieSesji('rozruch')", "                return 1"),
    ('SV7-return-kvm', "                raise PrzerwanieSesji('kvm')", "                return 4"),
    ('SV8-wyjatek-propagowany', "          except Exception as e:  # noqa: BLE001 - wyjatek wewnetrzny", "          except ArithmeticError as e:  # noqa: BLE001 - wyjatek wewnetrzny"),
    ('SV9-przerwanie-propagowane', "          except (KeyboardInterrupt, Przerwano) as e:", "          except Przerwano as e:"),
    ('SV10-finalizacja-bez-ochrony', "            except BaseException as e:  # noqa: BLE001\n                w['wyjatek_finalizacji']",
     "            except ArithmeticError as e:  # noqa: BLE001\n                w['wyjatek_finalizacji']"),
    ('SV11-globalny-traceback', "    except BaseException as e:  # noqa: BLE001\n        print(json.dumps({'status_sesji': {'status': 'NIEKOMPLETNA'",
     "    except ArithmeticError as e:  # noqa: BLE001\n        print(json.dumps({'status_sesji': {'status': 'NIEKOMPLETNA'"),
    ('SV12-globalny-kod-1', "                          'kod_wyjscia': KOD_NIEKOMPLETNA}, ensure_ascii=False))\n        return KOD_NIEKOMPLETNA",
     "                          'kod_wyjscia': KOD_NIEKOMPLETNA}, ensure_ascii=False))\n        return 1"),
    ('SV13-odmowa-kod-JSON', "    print(json.dumps(dict({'status_sesji': {'status': 'ODMOWA', 'powody': [powod]}, 'kod_wyjscia': KOD_ODMOWY}",
     "    print(json.dumps(dict({'status_sesji': {'status': 'ODMOWA', 'powody': [powod]}, 'kod_wyjscia': 2}"),
    ('SV14-bramka-zasobow', "    if mem < 4096:", "    if mem < 0:"),
    ('SV15-artefakty-ignorowane', "    if b:\n        return odmowa(f'tozsamosc artefaktow: {b}')", "    if False:\n        return odmowa(f'tozsamosc artefaktow: {b}')"),
]
M_UKLAD = [
    ('UV1-v4-nierozpoznany', "    return 4 if v4 else 3 if v3 else 1", "    return 3 if v3 else 1"),
    ('UV2-niejednoznaczny', "    if v4 and v3:\n        raise ValueError", "    if False:\n        raise ValueError"),
    ('UV3-rozmiar-deskryptora', "            if rozm.get('g_diag6s5ar4_deskryptor') != w.get('db_rozmiar'):", "            if False:"),
    ('UV4-wielokrotnosc', "                if mg % dz or mg == 0:", "                if False:"),
    ('UV5-strony-floor', "                u['diag']['strony_magazynu'] = (mg + 4095) // 4096", "                u['diag']['strony_magazynu'] = mg // 4096 + 1"),
]


def main():
    kat = pathlib.Path(sys.argv[1])
    kat.mkdir(parents=True, exist_ok=False)
    zestawy = {'magazyn-mig': (M_MIG, 'migawka_6s5a.py'), 'magazyn-atr': (M_ATR, 'atrybucja_tablic_6s5a.py'),
               'granica': (M_GRANICA, 'granica_obrazu_kvm3v4.py'), 'sesja-v4': (M_SESJA, 'sesja_kvm3_6s5a.py'),
               'uklad-v4': (M_UKLAD, 'uklad_jadra_kvm3.py')}
    zle = []
    for n, (d, mod) in zestawy.items():
        zr = (KORZEN / 'narzedzia/brb' / mod).read_text(encoding='utf-8')
        for nazwa, stare, nowe in d:
            if zr.count(stare) != 1 or stare == nowe:
                zle.append((n, nazwa, zr.count(stare)))
        (kat / f'definicje-{n}.json').write_text(json.dumps([list(x) for x in d], ensure_ascii=False, indent=1) + '\n',
                                                 encoding='utf-8')
    print(json.dumps({'liczby': {n: len(d) for n, (d, _) in zestawy.items()}, 'wzorce_niejednoznaczne_albo_brak': zle},
                     ensure_ascii=False))
    return 1 if zle else 0


if __name__ == '__main__':
    sys.exit(main())
