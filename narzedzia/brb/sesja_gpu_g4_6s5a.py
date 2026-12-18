#!/usr/bin/env python3
"""Izolowany adapter okien GPU-G4. Dostępny wyłącznie z syntetycznym transportem w tym etapie."""
import pathlib
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import awaryjne_6s5a as AW
import gpu_natywne_6s5a as G
import gpu_g4_6s5a as F
import gpu_g4_dma_6s5a as DMA
import sesja_gpu_6s5a as S

ADAPTER = 'gpu-g4-adapter-1'
FORMAT = 'bursztyn-projekt-gpu-g4-adapter-6s5a'


def katalog_sesji(baza):
    p = pathlib.Path(baza).absolute() / F.SESJA
    if any(x.is_symlink() for x in (p, *p.parents)) or p.exists():
        raise ValueError('Katalog G4 istnieje lub jest dowiązaniem')
    p.mkdir(parents=True, exist_ok=False)
    return p


def obserwuj(qmp, kat, nazwa, i, uklad, u_dma, czytaj, zegar):
    """Sprawdzony zrzut GPU i dodatkowe surowe dane DMA przed wznowieniem VM."""
    o = S.obserwuj(qmp, kat, nazwa, i, uklad, czytaj, F.SESJA, 'syntetyczny', zegar, ADAPTER)
    if o.get('status') != 'PRZECHWYCONY':
        return o
    st = o.get('status_po') or {}
    if st.get('running') is not False or st.get('status') != 'paused' or o.get('rejestry_surowe') != o.get('rejestry_surowe_po'):
        o['dma_blad'] = 'Brak stabilnego stanu po zrzucie podstawowym'
        return o
    nn = f'{i:02d}-{nazwa}'
    tmp = (kat / f'dma-tmp-{nn}.bin').resolve()
    try:
        surowe = o['rejestry_surowe']
        rej = S.S.parsuj_rejestry_scisle(surowe)
        z = S.zrodlo_obserwacji(qmp, uklad, tmp, surowe, rej)
        drv = (kat / o['pamiec']['g_gpu_drivers']['plik']).read_bytes()
        o['dma'] = {}
        DMA.przechwyc(z, drv, u_dma, nazwa == F.PUNKTY[1],
                       lambda n, b: S.SA.zapisz_plik(kat, f'obs-{nn}/dma-{n}.bin', b), o['dma'])
    except Exception as ex:  # awaria odczytu musi pozostać widoczna w dossier
        o['dma_blad'] = f'{type(ex).__name__}: {ex}'
    finally:
        if tmp.exists():
            tmp.unlink()
    try:
        o['rejestry_po_dma'] = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return')
        o['status_po_dma'] = qmp.polecenie('query-status').get('return')
    except Exception as ex:
        o['dma_stabilizacja_blad'] = f'{type(ex).__name__}: {ex}'
    return o


def petla(qmp, kat, uklad, u_dma, czytaj, trwa, termin, zegar=time.monotonic, spij=time.sleep):
    przed = S.stan_com1(czytaj(), zegar)
    wczesne = S.zbierz_qmp(qmp, kat, 'wczesne', prefiks='')
    po = S.stan_com1(czytaj(), zegar)
    koniec = {'wczesne_qmp': wczesne, 'wczesne_qmp_kontekst': {'przed': przed, 'po': po, 'opis': G.OPIS_WCZESNY}}
    obs = []
    while zegar() < termin and trwa() and len(obs) < len(F.PUNKTY):
        log = czytaj()
        n = S.nastepny(log, obs, F.PUNKTY)
        if n is None:
            brb = S.odmowa_rozruchu(log) if not obs else None
            if brb is not None:
                return obs, dict(koniec, powod=G.ODMOWA_ROZRUCHU, brb=brb)
            spij(0.2)
            continue
        if n[0] != 'OBSERWUJ':
            powod = 'POMINIETE-OKNO' if n[1] in F.PUNKTY[len(obs):] else 'POZA-KOLEJNOSCIA'
            return obs, dict(koniec, powod=powod, obcy_punkt=n[1])
        o = obserwuj(qmp, kat, n[1], len(obs), uklad, u_dma, czytaj, zegar)
        obs.append(o)
        # Kontynuujemy wyłącznie okno poprawnie zatrzymane; nie ponawiamy żadnej obserwacji.
        if (o.get('status_po_stop') or {}).get('status') != 'paused':
            return obs, dict(koniec, powod='BLAD-ZATRZYMANIA')
        if o.get('status') == 'PRZECHWYCONY' and (o.get('status_po_dma') is None or
                o['status_po_dma'].get('running') is not False or o['status_po_dma'].get('status') != 'paused' or
                o.get('rejestry_po_dma') != o.get('rejestry_surowe')):
            return obs, dict(koniec, powod='BLAD-STABILIZACJI')
        try:
            odp = qmp.polecenie('cont')
            if 'error' in odp:
                return obs, dict(koniec, powod='BLAD-WZNOWIENIA', odpowiedz=odp)
        except Exception as ex:
            return obs, dict(koniec, powod='BLAD-WZNOWIENIA', blad=f'{type(ex).__name__}: {ex}')
    if len(obs) == len(F.PUNKTY):
        t1 = zegar()
        while S.KONIEC not in czytaj() and zegar() < min(termin, t1 + 30) and trwa():
            spij(0.2)
    if S.nastepny(czytaj(), obs, F.PUNKTY) is not None:
        return obs, dict(koniec, powod='POZA-KOLEJNOSCIA')
    pelne = len(obs) == len(F.PUNKTY) and all(o.get('status') == 'PRZECHWYCONY' for o in obs) and S.KONIEC in czytaj()
    return obs, dict(koniec, powod='ZAKONCZONO-PO-OBSERWACJACH' if pelne else 'BUDZET-LUB-NIEKOMPLETNE')


def zapisz_dossier(kat, kg, obs, koniec, czytaj):
    b = czytaj().encode('utf-8')
    com1 = S.SA.zapisz_plik(kat, 'com1.log', b)
    dossier = {'format': G.FORMAT_DOWODOW, 'wersja': G.WERSJA_DOWODOW, 'adapter': ADAPTER,
               'sesja': F.SESJA, 'scenariusz': 'GPU-G4', 'kod_scenariusza': F.SCENARIUSZ, 'tryb': 'syntetyczny',
               'wykonanie': None, 'artefakty': {'elf_sha256': kg['elf_sha256'], 'uklad_sha256': kg['uklad_sha256'],
                    'dma_sha256': kg['dma_sha256'], 'kontrakt_sha256': AW.sha256_json(kg)},
               'obserwacje': obs, 'koniec': koniec, 'com1': com1}
    S.S.zapisz_json_atomowo(kat / 'dowody.json', dossier)
    return dossier


def przebieg(baza, kg, uklad, u_dma, qmp, czytaj, trwa, termin, *, tryb='syntetyczny', zegar=time.monotonic, spij=time.sleep):
    if tryb != 'syntetyczny' or kg.get('format') != FORMAT or kg.get('status') != 'PROJEKT' or kg.get('sesja') != F.SESJA:
        raise ValueError('Projekt adaptera G4 dopuszcza wyłącznie przebieg syntetyczny')
    kat = katalog_sesji(baza)
    try:
        obs, koniec = petla(qmp, kat, uklad, u_dma, czytaj, trwa, termin, zegar, spij)
    except Exception as ex:
        obs, koniec = [], {'powod': 'BLAD-TRANSPORTU', 'blad': f'{type(ex).__name__}: {ex}'}
    zapisz_dossier(kat, kg, obs, koniec, czytaj)
    return kat
