"""SYNTETYCZNE dossier (uprzaz 6-S.5a-FAIL-PROC): fikstura testy/test_awaryjne_6s5a.Fikstura dopasowana do RZECZYWISTYCH
kontraktow i ukladu artefaktu (adresy, rozmiary symboli, RIP petli fail-stop, okno audytu, pola FDMA).
6-S.5a-FAIL-AUD-R: mapy PMM w semantyce produkcyjnej (T.mapy_z: mapa_bitowa + mapa_dostepnosci, pelne 4 GiB).
Wylacznie do uprzezy integracyjnej w izolacji (bwrap). Nigdy dowod natywny. Kazde dossier ma znacznik SYNTETYCZNE.txt.
"""
import json, pathlib, struct, sys

REPO = pathlib.Path('/home/programista-art/Pulpit/Bursztyn/BursztynOS')
sys.dont_write_bytecode = True
sys.path.insert(0, str(REPO / 'narzedzia/brb'))
sys.path.insert(0, str(REPO / 'testy'))
import awaryjne_6s5a as AW  # noqa: E402
import test_awaryjne_6s5a as T  # noqa: E402


def _dopasuj(b, n):
    assert len(b) <= n, (len(b), n)
    return bytes(b) + bytes(n - len(b))


def fikstura(scen, ka, toz, uklad):
    aw = uklad['awaryjny']
    if scen == 'FDMA':
        T.POLA_FD = dict(aw['pola'])
        T.SYM_ADR = int(aw['symbole']['g_virtio_devices'], 16)
    fx = T.Fikstura(scen)
    fx.toz, fx.ka, fx.elf_sha = dict(toz), dict(ka), toz['elf_sha256']
    fx.uklad = json.loads(json.dumps(uklad))
    roz = aw['rozmiary']
    if scen == 'FH4':
        assert roz['mapa_bitowa'] == roz.get('mapa_dostepnosci') == AW.MAPA_BAJTY, roz
        fx.mapy = [T.mapy_z(fx.pa)] * 3
        fx.odbuduj_fh4()
    if scen == 'FDMA':
        d0 = aw['pola']['vd_rozmiar']
        for r in fx.reki:
            r[AW.FD['DEV']] = T.SYM_ADR + d0
        assert roz['mapa_bitowa'] == roz.get('mapa_dostepnosci') == AW.MAPA_BAJTY, roz
        fx.mapy = [T.mapy_z(fx.rng_pa, fx.vq_pa, fx.vq_pa + 0x1000)] * 3
        fx.odbuduj_fdma()
    for o in fx.obs:
        rej, pam = o[1], o[2]
        if scen == 'FH1':
            rej['RIP'] = int(aw['rip_fail_stop'], 16)
        else:
            rej['RIP'] = int(aw['funkcje']['diag6s5a_okno_audytu'][0], 16) + 0x10
        for n in list(pam):
            if n in roz:
                pam[n] = _dopasuj(pam[n], roz[n])
    return fx


def zapisz(scen, kat, ka, toz, uklad, mutacja=None):
    fx = fikstura(scen, ka, toz, uklad)
    kat = pathlib.Path(kat)
    d = fx.zapisz(kat)
    if mutacja == 'inna-sesja':
        d['sesja'] = f'fail-{scen}-9'
    elif mutacja == 'zly-scenariusz':
        d['scenariusz'] = {'FH1': 'FH4', 'FH4': 'FDMA', 'FDMA': 'FH1'}[scen]
    (kat / 'dowody.json').write_text(json.dumps(d))
    (kat / 'SYNTETYCZNE.txt').write_text('SYNTETYCZNE DOSSIER - uprzaz 6-S.5a-FAIL-PROC; NIE jest dowodem natywnym\n')
    return d
