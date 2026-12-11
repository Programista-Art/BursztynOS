#!/usr/bin/env python3
"""Faza 6-S.5a-AUD-R: generator KONTRAKTU TOZSAMOSCI akceptacji natywnej (KVM-3) - z plikow artefaktow, PRZED sesja.

Kontrakt jest zrodlem zaufania niezaleznym od migawek: skroty liczone tu z plikow na dysku hosta (ELF, jadro stripped,
ISO, BRB EFI, adapter), tozsamosc ukladu liczona z danych ukladu (uklad_jadra_kvm3.kanoniczny), instrumentacja =
SHA-256 pliku listy skrotow plikow nakladki diagnostycznej. Kontrakt NIE moze lezec w katalogu sesji/migawek
(audyt to sprawdza); wlasciciel przechowuje go osobno i moze porownac skroty z raportem.
Uzycie: kontrakt_kvm3_6s5a.py --commit SHA1 --rodzaj diagnostyczny|produkcyjny --elf E --stripped S --iso I --efi B
        --uklad U.json --adapter sesja_kvm3_6s5a.py [--instrumentacja LISTA.sha256] --sesja NAZWA --punkty K0,K1,...
        --wyjscie KONTRAKT.json [--narzedzia-commit SHA1 --sledzenie PELNY,...,TYLKO_STAN]
6-S.5a-KVM3-P: z --narzedzia-commit / --sledzenie powstaje kontrakt v2 (wersja_kontraktu = 2): manifest narzedzi hosta z
zaleznosciami przechodnimi (manifest_narzedzi_kvm3p.zbuduj, skroty z dysku), commit narzedzi oddzielny od commitu
zrodla artefaktu (--commit), plan sledzenia epok per punkt.
"""
import argparse
import json
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import migawka_6s5a as M  # noqa: E402
import uklad_jadra_kvm3 as UK  # noqa: E402
from sesja_kvm3_6s5a import sha256_pliku  # noqa: E402


def main():
    a = argparse.ArgumentParser()
    for x in ('--commit', '--rodzaj', '--elf', '--stripped', '--iso', '--efi', '--uklad', '--adapter', '--sesja', '--punkty',
              '--wyjscie'):
        a.add_argument(x, required=True)
    a.add_argument('--instrumentacja')
    a.add_argument('--narzedzia-commit', help='6-S.5a-KVM3-P: commit narzedzi hosta (kontrakt v2; oddzielny od --commit zrodla)')
    a.add_argument('--sledzenie', help='kontrakt v2: tryby epok per punkt (PELNY/TYLKO_STAN, przecinki)')
    o = a.parse_args()
    uklad = json.loads(pathlib.Path(o.uklad).read_text())
    k = {'format': M.FORMAT_KONTRAKTU, 'wersja': 1, 'commit': o.commit, 'rodzaj_artefaktu': o.rodzaj,
         'elf_sha256': sha256_pliku(o.elf), 'stripped_sha256': sha256_pliku(o.stripped), 'iso_sha256': sha256_pliku(o.iso),
         'efi_sha256': sha256_pliku(o.efi), 'uklad_sha256': UK.kanoniczny(uklad), 'adapter_sha256': sha256_pliku(o.adapter),
         'instrumentacja_sha256': sha256_pliku(o.instrumentacja) if o.instrumentacja else None,
         'sesja': o.sesja, 'punkty': [p for p in o.punkty.split(',') if p]}
    bledy = []
    if o.narzedzia_commit or o.sledzenie:
        import manifest_narzedzi_kvm3p as MN
        k.update(wersja_kontraktu=2, narzedzia_commit=o.narzedzia_commit, narzedzia=MN.zbuduj(),
                 sledzenie=[x for x in (o.sledzenie or '').split(',') if x])
        bledy += [f'narzedzia: {x}' for x in MN.sprawdz(k['narzedzia'])]
    if (uklad.get('diag') or {}).get('format') in (3, 4, 5) and k.get('wersja_kontraktu') != 2:
        bledy.append('artefakt z buforem epok (diag v3) wymaga kontraktu v2 (--narzedzia-commit, --sledzenie)')
    if uklad.get('elf_sha256') != k['elf_sha256']:
        bledy.append('uklad nie pochodzi z podanego ELF')
    if uklad.get('braki'):
        bledy.append(f'uklad z brakami: {uklad["braki"]}')
    if bool(uklad.get('diagnostyczny')) != (o.rodzaj == 'diagnostyczny'):
        bledy.append('rodzaj != uklad.diagnostyczny')
    p = pathlib.Path(o.wyjscie)
    with open(p, 'x', encoding='utf-8') as f:
        json.dump(k, f, indent=1, sort_keys=True, ensure_ascii=True)
        f.write('\n')
    _, bk = M.wczytaj_kontrakt_tozsamosci(p)
    bledy += bk
    print(json.dumps({'kontrakt': str(p), 'sha256': sha256_pliku(p), 'bledy': bledy}, ensure_ascii=False))
    return 1 if bledy else 0


if __name__ == '__main__':
    sys.exit(main())
