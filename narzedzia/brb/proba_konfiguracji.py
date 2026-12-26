#!/usr/bin/env python3
"""Ręczna próba limitu BRB.CFG (16384 B). NIE uruchamia QEMU: przygotowuje ISO testowe i wypisuje polecenia.

  proba_konfiguracji.py przygotuj          trzy ISO testowe obok głównego ISO Live
  proba_konfiguracji.py polecenia PRÓBA    cztery polecenia dla właściciela
  proba_konfiguracji.py sprawdz PRÓBA      wynik na podstawie logów konsoli szeregowej

Etapy: `glowne` (zwykłe ISO Live), `grafika` (BRB.CFG 16384 B), `tekst` (BRB.CFG 4293 B, menu tekstowe) i `za-duzy`
(poprawna składnia, 16385 B: BPR ma ją odrzucić i zatrzymać się przed jądrem). Jądro, moduły i program BPR są te same co
w głównym ISO, dysku nie ma w żadnym etapie. Wszystko leży w .brb-build/bpr-limit-konfiguracji/proba-*/.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

import dev_workflow as W
import proba_instalatora as P
import waliduj_iso_brb as V

KAT = W.ROOT / '.brb-build/bpr-limit-konfiguracji'
LIMIT = V.limit_odczytu_cfg()
ISO = 'BursztynOS-TEST-KONFIGURACJI.iso'
ETAPY = (('glowne', None, 'auto', 'Główne ISO Live: zwykła konfiguracja, menu graficzne'),
         ('grafika', LIMIT, 'auto', f'BRB.CFG {LIMIT} B: menu graficzne i start do pulpitu'),
         ('tekst', 4293, 'tekst', 'BRB.CFG 4293 B: menu tekstowe i start do pulpitu'),
         ('za-duzy', LIMIT + 1, 'auto', f'BRB.CFG {LIMIT + 1} B: komunikat BRB-E210, jądro nie startuje'))
OPIS = f'plik BRB.CFG przekracza dopuszczalny rozmiar {LIMIT // 1024} KiB'


def iso_etapu(p, etap):
    return W.ISO if etap == 'glowne' else p / etap / ISO


def zbuduj(kat, rozmiar, interfejs):
    W.run([sys.executable, 'narzedzia/brb/zbuduj_iso_brb6.py', '--brb', W.EFI, '--jadro', W.PUBLIC, '--tapety', W.WORK / 'tapety.pak',
           '--instalator-efi', W.WORK / '.installer-build/BOOTX64.EFI', '--katalog', kat, '--iso', kat / ISO,
           '--epoka', json.loads(W.MANIFEST.read_text())['epoka'], f'--cfg-dodatkowe=--rozmiar={rozmiar}',
           f'--cfg-dodatkowe=--interfejs={interfejs}'],
          env=dict(os.environ, MUZYKA_W_ISO='0', BURSZTYN_SETTINGS_BINARY=str(W.WORK / 'ustawienia.bin')))


def dodaj_bajt(kat):
    """Generator odmawia pliku ponad limit, więc nadmiarowy bajt trafia dopiero do efi.img w gotowym ISO (ten sam rozmiar obrazu)."""
    iso, img, cfg = kat / ISO, kat / 'efi.img', kat / 'BRB.CFG'
    dane = bytearray(iso.read_bytes())
    pvd = next(d for t, _, d in V.deskryptory(dane) if t == 1)
    w = next(x for s, x in V.drzewo_iso(dane, V.u32(pvd, 158), V.u32(pvd, 166)) if s.upper() == '/EFI.IMG')
    od, do = w['lba'] * V.SEKTOR, w['lba'] * V.SEKTOR + w['rozmiar']
    img.write_bytes(dane[od:do])
    cfg.write_bytes(cfg.read_bytes() + b'\n')
    W.run(['mcopy', '-o', '-i', img, cfg, '::/EFI/BURSZTYN/BRB.CFG'], env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))
    if img.stat().st_size != w['rozmiar']:
        raise SystemExit('efi.img zmienił rozmiar')
    dane[od:do] = img.read_bytes()
    iso.write_bytes(dane)
    img.unlink()
    m = json.loads((kat / 'iso-brb6-manifest.json').read_text())
    m['sha256_iso'] = W.sha(iso)
    m['efi_img']['pliki']['/EFI/BURSZTYN/BRB.CFG']['sha256'] = W.sha(cfg)
    W.zapis(kat / 'iso-brb6-manifest.json', m)


def skontroluj(iso, manifest, kat, etap):
    """Walidator struktury i kod BPR: trzy ISO muszą przejść, za duże musi zostać odrzucone wyłącznie za rozmiar BRB.CFG."""
    m = json.loads(manifest.read_text())
    if W.sha(iso) != m['sha256_iso']:
        raise SystemExit(f'{iso}: SHA-256 niezgodny z manifestem')
    bledy = V.waliduj6(iso.read_bytes(), m)[0]
    ok, opis = P.sprawdz_rozruch(iso, kat)
    if etap == 'za-duzy':
        if ok or len(bledy) != 1 or 'BRB-E210' not in bledy[0] or opis.count('BRB-E210') != 2:   # źródła i obraz EFI
            raise SystemExit(f'ISO za dużej konfiguracji nie zostało odrzucone zgodnie z oczekiwaniem: {bledy} / {opis}')
    elif bledy or not ok:
        raise SystemExit(f'{etap}: {bledy or opis}')
    elif 'OK obraz EFI' not in opis:
        raise SystemExit(f'{etap}: BPR w ISO nie pochodzi z bieżącej budowy. Ponów: make iso-brb-live MUZYKA_W_ISO=0')
    return m, opis


def przygotuj(_):
    if not W.ISO.is_file() or not W.MANIFEST.is_file():
        raise SystemExit('Najpierw: make -j1 iso-brb-live MUZYKA_W_ISO=0')
    p = KAT / time.strftime('proba-%Y%m%d-%H%M%S')
    p.mkdir(parents=True)                              # nowa próba nigdy nie nadpisuje poprzedniej
    wykaz = {}
    for etap, rozmiar, interfejs, _ in ETAPY:
        kat = p / etap
        kat.mkdir()
        if rozmiar:
            zbuduj(kat, min(rozmiar, LIMIT), interfejs)
            if rozmiar > LIMIT:
                dodaj_bajt(kat)
        manifest = kat / 'iso-brb6-manifest.json' if rozmiar else W.MANIFEST
        m, opis = skontroluj(iso_etapu(p, etap), manifest, kat, etap)
        cfg = (kat if rozmiar else W.PACK) / 'BRB.CFG'
        wykaz[etap] = {'iso_sha256': m['sha256_iso'], 'iso_rozmiar': iso_etapu(p, etap).stat().st_size, 'cfg_rozmiar': cfg.stat().st_size,
                       'efi_sha256': m['efi_img']['pliki']['/EFI/BOOT/BOOTX64.EFI']['sha256'], 'efi_rozmiar': W.EFI.stat().st_size,
                       'jadro_sha256': m['pliki_iso_modulow']['/BOOT/SYSTEM_OPERACYJNY.BIN']['sha256']}
        shutil.copyfile('/usr/share/OVMF/OVMF_VARS_4M.fd', kat / 'VARS.fd')
        (kat / 'VARS.fd').chmod(0o600)
        print(f'--- {etap}\n{opis}', flush=True)
    if len({(x['efi_sha256'], x['jadro_sha256']) for x in wykaz.values()}) != 1:
        raise SystemExit('ISO próby mają różne BPR albo jądro')
    W.zapis(p / 'wykaz.json', wykaz)
    print(json.dumps(wykaz, indent=1))
    print(f'Dalej: python3 narzedzia/brb/proba_konfiguracji.py polecenia {p.name}')


def katalog(nazwa):
    p = KAT / nazwa
    if not re.fullmatch(r'proba-\d{8}-\d{6}', nazwa) or p.is_symlink() or not (p / 'wykaz.json').is_file():
        raise SystemExit(f'Nie ma próby {nazwa} w {KAT}')
    return p, json.loads((p / 'wykaz.json').read_text())


def polecenia(o):
    p, wykaz = katalog(o.proba)
    ram = W.profil_ram('2048')
    opcje = argparse.Namespace(qemu='qemu-system-x86_64', ram='2048', siec='0', audiodev=None, code=P.CODE)
    for etap, _, _, opis in ETAPY:
        iso, zmienne = iso_etapu(p, etap), p / etap / 'VARS.fd'
        if W.sha(iso) != wykaz[etap]['iso_sha256']:
            raise SystemExit(f'{iso}: suma inna niż przy przygotowaniu próby. Przygotuj nową próbę')
        if not P.prywatny(zmienne):
            raise SystemExit(f'{zmienne}: nie jest prywatnym plikiem tej próby')
        W.ISO, glowne = iso, W.ISO
        q = W.qemu_args(opcje, zmienne)
        W.ISO = glowne
        if P.napedy(q) != ({str(zmienne)}, {str(iso), P.CODE}):
            raise SystemExit(f'{etap}: polecenie używa innych plików niż pliki próby')
        print(f'# {opis}\n{P.uruchomienie(q, f"{o.proba}-{etap}", p / etap, ram)}\n')


def sprawdz(o):
    p, _ = katalog(o.proba)
    t = {}
    for etap, *_ in ETAPY:
        f = p / etap / f'{o.proba}-{etap}.obciazenie.log'
        t[etap] = f.read_text(errors='replace') if f.is_file() else ''
    zly = t['za-duzy']
    pulpit = {e: all(z in t[e] for z in W.PULPIT) and '[BRB] konfiguracja: BRB.CFG poprawny' in t[e] for e, *_ in ETAPY}
    wyniki = {
        'główne ISO: BPR i start do pulpitu': pulpit['glowne'],
        f'BRB.CFG {LIMIT} B odczytany w całości': f'BRB.CFG rozmiar={LIMIT} B' in t['grafika'],
        f'BRB.CFG {LIMIT} B: menu graficzne': 'uklad=graficzny' in t['grafika'],
        f'BRB.CFG {LIMIT} B: start do pulpitu': pulpit['grafika'],
        'BRB.CFG 4293 B: menu tekstowe': '[BRB] menu:' in t['tekst'] and 'uklad=graficzny' not in t['tekst'],
        'BRB.CFG 4293 B: start do pulpitu': pulpit['tekst'],
        'za duży BRB.CFG: właściwy komunikat i rozmiary': f'BRB-E210 {OPIS} - konfiguracja wbudowana' in zly
        and f'Rozmiar pliku: {LIMIT + 1} B, limit: {LIMIT} B.' in zly and '64 MiB' not in zly,
        'za duży BRB.CFG: jądro nie wystartowało': 'BRB-E204' in zly and not any(z in zly for z in W.PULPIT),
        'brak awarii jądra': all(t.values()) and not any(z in x for x in t.values() for z in W.AWARIE),
    }
    for n, ok in wyniki.items():
        print(('TAK  ' if ok else 'NIE  ') + n)
    for e, x in t.items():
        if not x:
            print(f'Etap {e}: brak logu, polecenie nie było uruchomione')
    return 0 if all(wyniki.values()) else 1


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    s = a.add_subparsers(dest='co', required=True)
    s.add_parser('przygotuj')
    for n in ('polecenia', 'sprawdz'):
        s.add_parser(n).add_argument('proba')
    o = a.parse_args()
    return {'przygotuj': przygotuj, 'polecenia': polecenia, 'sprawdz': sprawdz}[o.co](o)


if __name__ == '__main__':
    sys.exit(main())
