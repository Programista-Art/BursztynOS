#!/usr/bin/env python3
"""Projekt procedury G4: kontrola na sucho i pełny przebieg syntetyczny. Bez runnera natywnego."""
import argparse
import hashlib
import json
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import akceptacja_gpu_g4_6s5a as AK
import awaryjne_6s5a as AW
import gpu_g4_dma_6s5a as DMA
import gpu_g4_6s5a as F
import gpu_natywne_6s5a as G
import sesja_gpu_g4_6s5a as S
import sesja_gpu_6s5a as GPU
import sesja_kvm3_6s5a as K
import uklad_jadra_kvm3 as UK

LIMITY = {'RAM_MiB': 2048, 'vCPU': 1, 'MemAvailable_min_MiB': 4096, 'MemoryHigh': '2816M',
          'MemoryMax': '3G', 'MemorySwapMax': '256M', 'CPUQuota': '300%', 'adapter_s': 300,
          'uruchamiacz_s': 400, 'timeout_s': 420, 'ponowienia': 0}
ELF = 'f1f8d2c1aadd73ca7c2c396bca05722967d1c3ec5c9c32f313ab015852606283'
ISO = '9ccdb61562d4b4c68e1819a7c94d73e4b713883453e609b6311ed7176c79488b'
ZATWIERDZONE = {
    'elf': ELF, 'iso': ISO,
    'stripped': 'b6ba405451422bd67a5bd74b2bf00e5a163d1ac643f0a7d5517cca2237f7491d',
    'uklad': 'e5ea877a734baf4c5bf95e55be79011810427989bab24f44dfd1880976df9bf8',
    'latka': 'd237c6e469215e7b81134586120ce36a5bcd2d1a42eb7e8288366bf4a4a7299e',
    'manifest_iso': '1feb139237e5a1aa35d4ac3a6a7f142721a62cc84922ee7ca8a1c11e5a45833c',
    'brb_efi': '6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736',
    'instalator_efi': '30d596b7fe3eebab917da381edff280744b14854d573b226ef421721b8b2a06e',
    'inwentarz_prep': '1e012da75463e877d9e66fe01028084093115a375d344cd7d83d3e280bba41fd',
    'inwentarz_gpu2': 'ac15e95314fe58fe8a60112ace4be120c7134482f961b65b3c0b50b45ad70e4e',
    'analiza_qemu': 'ff7e8a92cf8f6b6794b06d42eed88e5194b3c14d20500ad2b6c70d4ab8720d76',
    'analiza_scanout': '60456292fc5d8839b6c3904fca0a185005014f8656a2ac231632d8321494ec34'
}
SZABLON_ARGV = ['qemu-system-x86_64', '-machine', 'pc,hpet=on', '-cpu', 'max', '-accel', 'kvm', '-m', '2G', '-smp', '1',
    '-nodefaults', '-no-user-config', '-vga', 'none', '-device', 'virtio-vga,disable-legacy=on,id=gpu0',
    '-audiodev', 'none,id=snd', '-device', 'intel-hda', '-device', 'hda-output,audiodev=snd',
    '-netdev', 'user,id=n1,restrict=on', '-device', 'e1000,netdev=n1',
    '-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=@OVMF_CODE@',
    '-drive', 'if=pflash,format=raw,unit=1,file=@PRYWATNE_VARS@',
    '-drive', 'if=none,id=cd0,media=cdrom,readonly=on,format=raw,file=@ISO_G4@',
    '-device', 'ide-cd,drive=cd0,bootindex=1', '-boot', 'strict=on', '-serial', 'file:@COM1@',
    '-qmp', 'unix:@QMP@,server=on,wait=off', '-display', 'none']
NARZEDZIA = ('gpu_g4_dma_6s5a.py', 'akceptacja_gpu_g4_6s5a.py', 'sesja_gpu_g4_6s5a.py', 'procedura_gpu_g4_6s5a.py',
            'gpu_g4_6s5a.py', 'gpu_natywne_6s5a.py', 'sesja_gpu_6s5a.py', 'kontekst_v6_6s5a.py', 'migawka_6s5a.py',
            'awaryjne_6s5a.py', 'audyt_tablic.py', 'uklad_jadra_kvm3.py', 'sesja_kvm3_6s5a.py', 'sesja_awaryjna_6s5a.py')


def sha(p):
    with pathlib.Path(p).open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def sprawdz(kg, katalog):
    """Tylko weryfikacja rzeczywistych przypiętych plików projektu, bez uruchomienia QEMU."""
    if kg.get('format') != S.FORMAT or kg.get('status') != 'PROJEKT' or kg.get('sesja') != F.SESJA or \
            kg.get('polityka') != AK.POLITYKA or kg.get('polityka_sha256') != sha(AK.__file__) or \
            kg.get('scenariusz') != 'GPU-G4' or kg.get('kod_scenariusza') != F.SCENARIUSZ or \
            kg.get('punkty') != list(F.PUNKTY) or kg.get('narzedzia_commit') is not None or \
            kg.get('autoryzacja') is not None or kg.get('wykonanie') != 'ZABLOKOWANE':
        raise ValueError('Niezgodny projekt kontraktu G4')
    if kg.get('limity') != LIMITY or kg.get('argv_szablon') != SZABLON_ARGV or \
            GPU.sprawdz_polecenie(kg.get('argv_szablon'), profil=G.PROFIL_V4):
        raise ValueError('Niezgodny profil lub limity')
    if kg.get('modul_qemu_sha256') != DMA.SHA_MODULU or sha(DMA.MODUL_QEMU) != DMA.SHA_MODULU:
        raise ValueError('Moduł QEMU różni się od analizy odmowy G4')
    root = pathlib.Path(katalog)
    art = kg['artefakty']
    if any(art[n]['sha256'] != h for n,h in ZATWIERDZONE.items()):
        raise ValueError('Nieprawidłowy artefakt lub dowód historyczny, wymagane zatwierdzone G4 z drugiej budowy')
    if set(kg.get('narzedzia') or {}) != {'narzedzia/brb/'+n for n in NARZEDZIA}:
        raise ValueError('Brak kompletnego zestawu narzędzi projektu')
    for n,h in kg['narzedzia'].items():
        if sha(root/n) != h: raise ValueError(f'Zmiana narzędzia {n}')
    for wpis in art.values():
        if sha(root / wpis['plik']) != wpis['sha256']:
            raise ValueError(f'Zmiana tożsamości {wpis["plik"]}')
    u = json.loads((root / art['uklad']['plik']).read_text())
    ud = json.loads((root / art['uklad_dma']['plik']).read_text())
    if not (u['elf_sha256'] == ud['elf_sha256'] == kg['elf_sha256'] == ELF and not u.get('braki') and
            u['gpu']['kod'] == F.SCENARIUSZ and UK.kanoniczny(u) == u['uklad_sha256'] == kg['uklad_sha256'] and
            AW.sha256_json(ud) == kg['dma_sha256'] and DMA.zbuduj_uklad(root / art['elf']['plik']) == ud):
        raise ValueError('Niezgodny układ zatwierdzonego artefaktu')
    return {'decyzja': 'PROJEKT-ZGODNY', 'natywna': False, 'kod': 0}


def akceptuj_syntetycznie(kat, kg, uklad, u_dma, elf):
    if (kat / 'decyzja.json').exists():
        raise ValueError('Decyzja syntetyczna już utrwalona')
    w = AK.ocen_dossier(kat, kg, uklad, u_dma, elf)
    try:
        l = json.loads((kat / 'uruchamiacz-syntetyczny.json').read_text())
        if l.get('tryb') != 'syntetyczny' or l.get('sesja') != F.SESJA:
            w['odrzucenia'].append('Obce pochodzenie wyniku uruchamiacza')
        kod, pod = l.get('kod'), l.get('podsumowanie')
        if kod is None or not isinstance(pod, dict) or pod.get('wynik') is None or pod.get('alarmy_agenta') is None:
            w['braki'].append('Brak wyniku uruchamiacza lub strażnika')
        elif kod != 0 or pod['wynik'] != 'OK' or pod['alarmy_agenta'] != 0:
            w['odrzucenia'].append('Nieudane wykonanie uruchamiacza lub strażnika')
        else:
            w['spelnione'].append('Syntetyczny uruchamiacz i strażnik zakończone poprawnie')
    except (OSError, ValueError, TypeError, AttributeError) as ex:
        w['braki'].append(f'Brak wyniku uruchamiacza: {ex}')
    if w['odrzucenia']:
        w.update(decyzja='ODRZUCONE', kod=1)
    elif w['braki']:
        w.update(decyzja='NIEKOMPLETNE', kod=2)
    K.zapisz_json_atomowo(kat / 'decyzja.json', w)
    return w


def wykonaj_syntetycznie(baza, kg, uklad, u_dma, elf, uruchamiacz, **transport):
    """Uruchamiacz jest kontrolowaną fiksturą wywołującą adapter i zwracającą dokument procesu."""
    oczekiwany = pathlib.Path(baza).absolute() / F.SESJA
    if oczekiwany.exists() or oczekiwany.is_symlink():
        raise ValueError('Katalog syntetyczny już istnieje')
    kat, wynik = uruchamiacz(lambda: S.przebieg(baza, kg, uklad, u_dma, **transport))
    if kat != oczekiwany or not (kat / 'dowody.json').is_file():
        raise ValueError('Uruchamiacz zwrócił obcy katalog')
    K.zapisz_json_atomowo(kat / 'uruchamiacz-syntetyczny.json', wynik)
    return kat, akceptuj_syntetycznie(kat, kg, uklad, u_dma, elf)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('tryb', choices=('sprawdz', 'uruchom', 'akceptuj'))
    p.add_argument('--kontrakt', type=pathlib.Path)
    p.add_argument('--katalog', type=pathlib.Path, default=pathlib.Path.cwd())
    o = p.parse_args(argv)
    if o.tryb != 'sprawdz':
        print(json.dumps({'decyzja': 'ZABLOKOWANE', 'natywna': False, 'powod': 'Projekt wymaga finalizacji i odrębnej autoryzacji'}, ensure_ascii=False))
        return 3
    try:
        print(json.dumps(sprawdz(json.loads(o.kontrakt.read_text()), o.katalog), ensure_ascii=False))
        return 0
    except (OSError, ValueError, TypeError, KeyError, AttributeError) as ex:
        print(json.dumps({'decyzja': 'ZABLOKOWANE', 'natywna': False, 'powod': str(ex)}, ensure_ascii=False))
        return 3


if __name__ == '__main__':
    sys.exit(main())
