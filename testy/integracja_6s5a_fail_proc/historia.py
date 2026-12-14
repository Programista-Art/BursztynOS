#!/usr/bin/python3 -IB
"""Uprzaz 6-S.5a-FAIL-AUD-R (SYNTETYCZNA), wnetrze bwrap (.brb-build = tmpfs): stan HISTORYCZNY sesji poprzedniej i
kolizje przestrzeni nazw sesji przed skryptem wykonania v3.3. Nigdy na hoscie (odmowa poza tmpfs uprzezy).
  przygotuj SCEN TRYB PRZED.json - TRYB: historia (sesja fail-SCEN-1 z dossier, decyzja-/procedura-SCEN.json, zapis obciazenia
            fail-SCEN.*) [+ kolizja: sesja-uzyta | dossier-dowiazanie | ses-dowiazanie | wyniki-istnieja | obciazenie-uzyte
]; zapisuje skroty wszystkich plikow historycznych.
  skroty SCEN PRZED.json PO.json   - skroty tych samych sciezek po przebiegu (porownanie w uprzezy)."""
import hashlib, json, os, pathlib, sys
B = pathlib.Path('.brb-build')
F, OB = B / '6s5a-fail-prep', B / '6s5a-fail/obciazenia'
SESJA_NOWA = 'fail-{}-2'          # sesja kontraktu syntetycznego uprzezy (integracja-wejscie-SYNTETYCZNE)


def tmpfs():
    with open('/proc/self/mountinfo') as f:
        return any(l.split()[4] == str(B.resolve()) and ' tmpfs ' in l for l in f)


def skroty(sciezki):
    w = {}
    for s in sciezki:
        p = pathlib.Path(s)
        if p.is_symlink():
            w[s] = 'DOWIAZANIE:' + os.readlink(p)
        elif p.is_file():
            w[s] = hashlib.sha256(p.read_bytes()).hexdigest()
        elif p.is_dir():
            w[s] = 'KATALOG'
        else:
            w[s] = None
    return w


def przygotuj(scen, tryb, wyj):
    if not tmpfs():
        raise SystemExit('ODMOWA: .brb-build nie jest tmpfs uprzezy')
    ses = B / f'6s5a-fail/sesja-{scen}'
    hist = ses / f'fail-{scen}-1'
    nowa = SESJA_NOWA.format(scen)
    pliki = {hist / 'dowody.json': b'{"HISTORYCZNE_SYNTETYCZNE": true}\n',
             hist / 'decyzja-awaryjna.json': b'{"decyzja": "ODRZUCONE", "kod": 1, "HISTORYCZNE_SYNTETYCZNE": true}\n',
             hist / 'obs-00/mapa_bitowa.bin': bytes(range(256)),
             F / f'decyzja-{scen}.json': b'{"decyzja": "ODRZUCONE", "kod": 1}\n',
             F / f'procedura-{scen}.json': b'{"kod_wyjscia": 1, "HISTORYCZNE_SYNTETYCZNE": true}\n',
             OB / f'fail-{scen}.obciazenie.log': b'historyczny dziennik uruchamiacza\n',
             OB / f'fail-{scen}.podsumowanie.json': b'{"wynik": "ZAKONCZONE"}\n'}
    for p, b in pliki.items():
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(b)
    kol = tryb.split('+')[1] if '+' in tryb else None
    dodatkowe = []
    if kol == 'sesja-uzyta':
        (ses / nowa).mkdir()
        dodatkowe.append(ses / nowa)
    elif kol == 'dossier-dowiazanie':
        (ses / nowa).symlink_to(hist.resolve())
        dodatkowe.append(ses / nowa)
    elif kol == 'dossier-wiszace-dowiazanie':
        (ses / nowa).symlink_to('/nieistniejacy-cel')
        dodatkowe.append(ses / nowa)
    elif kol == 'ses-dowiazanie':
        cel = B / '6s5a-fail/sesja-gdzie-indziej'
        ses.rename(cel)
        ses.symlink_to(cel.name)
        pliki = {cel / p.relative_to(ses) if ses in p.parents else p: b for p, b in pliki.items()}
        dodatkowe.append(ses)
    elif kol == 'wyniki-istnieja':
        (F / 'wyniki-sesji' / nowa).mkdir(parents=True)
        dodatkowe.append(F / 'wyniki-sesji' / nowa)
    elif kol == 'obciazenie-uzyte':
        (OB / f'{nowa}.obciazenie.log').write_bytes(b'zapis innej sesji\n')
        dodatkowe.append(OB / f'{nowa}.obciazenie.log')
    elif kol is not None:
        raise SystemExit(f'nieznana kolizja {kol}')
    sciezki = sorted(str(p) for p in list(pliki) + dodatkowe)
    json.dump({'tryb': tryb, 'kolizja': kol, 'skroty': skroty(sciezki),
               'historyczne_katalogi_dossier': [str(hist if kol != 'ses-dowiazanie' else ses / hist.name)]},
              open(wyj, 'x'), indent=1, sort_keys=True)
    print(f'przygotowano {tryb}: {len(sciezki)} sciezek')


def main():
    a = sys.argv[1:]
    if a[0] == 'przygotuj':
        przygotuj(a[1], a[2], a[3])
    elif a[0] == 'skroty':
        p = json.load(open(a[2]))
        json.dump({'skroty': skroty(sorted(p['skroty']))}, open(a[3], 'x'), indent=1, sort_keys=True)
    else:
        raise SystemExit('uzycie')


if __name__ == '__main__':
    main()
