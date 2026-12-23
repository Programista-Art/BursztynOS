#!/usr/bin/env python3
"""Manifest migracji BRB (.brb-build + wejscia budowy ISO spoza .brb-build) na nowe srodowisko.

Tylko odczyt zrodel. Kazdy plik dostaje decyzje WLACZ/WYKLUCZ, kategorie i powod (pierwsza pasujaca regula).
Rozmiar zajety liczony raz na i-wezel (twarde dowiazania), pliki rzadkie: rozmiar pozorny vs zajety.
Wyjscie (katalog podany argumentem):
  manifest-wlaczone.tsv   sciezka, pozorny_B, zajety_B, linki, inode, sha256, kategoria, powod
  manifest-wykluczone.tsv sciezka, pozorny_B, zajety_B, linki, inode, sha256 (tylko pliki > 1 MiB pozornie lub
                          artefakty kluczowe; reszta '-'), kategoria, powod
  lista-rsync.txt         lista plikow do rsync --files-from (wzgledem katalogu repozytorium)
  podsumowanie.txt        sumy
  SHA256SUMS              sha256sum-kompatybilna lista plikow wlaczonych (weryfikacja: sha256sum -c)
Uzycie: manifest_migracji.py KATALOG_WYJSCIOWY
"""
import hashlib
import os
import re
import sys
from pathlib import Path

R = Path(__file__).resolve().parents[2]
os.chdir(R)
WY = Path(sys.argv[1])

ZEWNETRZNE = {
    'tapety.pak': ('WEJSCIE-BUDOWY', 'wejscie iso-brb5/6 (ignorowane przez Git); bajtowa odtwarzalnosc ISO Fazy 6'),
    '.installer-build/BOOTX64.EFI': ('WEJSCIE-BUDOWY', 'ladunek instalatora (GRUB standalone 30d596b7) w ISO Fazy 6; '
                                     'ignorowany przez Git, wynik grub-mkstandalone zalezny od wersji GRUB'),
}

# Jawne pliki/katalogi (najwyzszy priorytet).
JAWNE_WLACZ = [
    (r'^\.brb-build/4c-s2/jadro-v1/', 'JADRO-ZAAKCEPTOWANE', 'jadro 4C-S2 (75668e08), ELF i niezalezny zamrozony ELF 138f2e83 — wejscie BRB5/BRB6_JADRO'),
    (r'^\.brb-build/5/pliki/', 'ARTEFAKT-ZAAKCEPTOWANY', 'kopie zaakceptowane Fazy 5 (ISO 5f9c7201, BRB a80c5632, jadro) tylko do odczytu'),
    (r'^\.brb-build/6/BursztynOS-BRB-eksperymentalny\.iso$', 'ARTEFAKT-ZAAKCEPTOWANY', 'ISO Fazy 6 0079343185b4 (BRB6_ISO)'),
    (r'^\.brb-build/6/pliki/', 'ARTEFAKT-ZAAKCEPTOWANY', 'kopia r/o BRB Fazy 6 b91f4044'),
    (r'^\.brb-build/uefi/[^/]+$', 'ARTEFAKT-ZAAKCEPTOWANY', 'BRB_EFI b91f4044 + wersja debug i metadane budowy (Makefile: zaleznosc iso-brb6)'),
    (r'^\.brb-build/r1b/produkcyjne/', 'JADRO-WEJSCIOWE', 'R1B/R2/R4B_JADRO i mutanty_4b.py JADRO (Makefile, runner)'),
    (r'^\.brb-build/4c-s/jadro/', 'JADRO-WEJSCIOWE', 'R4CS_JADRO_ELF (Makefile)'),
    (r'^\.brb-build/jadro/', 'JADRO-WEJSCIOWE', 'BRB_JADRO (Makefile) i diag_grub_ovmf.py --jadro'),
    (r'^\.brb-build/4c-d/jadro-v2/', 'JADRO-WEJSCIOWE', 'jadro-wabik 4C-D w fikstury6.sh (fikstura wabik)'),
    (r'^\.brb-build/4c-s2/diag/system_operacyjny\.', 'JADRO-WEJSCIOWE', 'jadro diagnostyczne 0186b6c6 (stres 6/luki, --audyt-elf)'),
    (r'^\.brb-build/grub-fixture/(fixture-grub\.iso|grub-mkrescue\.log)$', 'DOWOD-NVS', 'fikstura GRUB UEFI 4A-R (domyslne --iso diag_grub_ovmf.py); grub-mkrescue nieodtwarzalne miedzy wersjami GRUB'),
    (r'^\.brb-build/4c-s2/fixture-bios/(fixture-grub\.iso|grub-mkrescue\.log)$', 'FIKSTURA', 'fikstura GRUB BIOS 4C-S2 (bios.py); grub-mkrescue zalezne od wersji GRUB'),
    (r'^\.brb-build/r2/pliki-jadra/', 'FIKSTURA', 'jadra-fikstury negatywne R2 (brak sledzonego generatora — nieodtwarzalne)'),
    (r'^\.brb-build/6/fikstury/[^/]+\.iso$', 'FIKSTURA', 'korpus T-ISO (sumy w raporcie Fazy 6)'),
    (r'^\.brb-build/audyt-miejsca-2026-12-01/(?!__pycache__)', 'MANIFEST-SPRZATANIA', 'manifesty i dzienniki wczesniejszego sprzatania'),
    (r'^\.brb-build/migracja-', 'MANIFEST-MIGRACJI', 'ten manifest'),
]

JAWNE_WYKLUCZ = [
    (r'^\.brb-build/5/BursztynOS-BRB-eksperymentalny\.iso$', 'ISO-DUPLIKAT', 'identyczne z 5/pliki/…5f9c7201…iso; sciezke kanoniczna odtworzyc kopia po migracji'),
    (r'^\.brb-build/6r/odtwarzalnosc/ponowna\.iso$', 'ISO-DUPLIKAT', 'identyczne z ISO Fazy 6 (dowod odtwarzalnosci w raporcie)'),
    (r'^\.brb-build/6r/muzyka/muzyka\.iso$', 'ISO-ODTWARZALNE', 'wariant z muzyka (prywatne nagrania); MUZYKA_W_ISO=1 + builder Fazy 6'),
    (r'^\.brb-build/6r/fikstury-natywne/muzyka-mala/(fikstura\.iso|muzyka-mp3\.pak)$', 'ISO-ODTWARZALNE', 'wariant z prywatnymi nagraniami; odtwarzalny builderem (--zastap)'),
    (r'^\.brb-build/6r/burv1/iso/burv1-diag\.iso$', 'ISO-ODTWARZALNE', 'narzedzia/brb/burv1_6r.py + builder Fazy 6'),
    (r'^\.brb-build/6r/burv1/(jadro-burv1\.|.*\.(elf|bin|bz)$)', 'ODTWARZALNE', 'narzedzia/brb/burv1_6r.py (linkowanie z obiektow sprawdzonych na 75668e08)'),
    (r'^\.brb-build/6/luki/stres/diag-stres\.iso$', 'ISO-ODTWARZALNE', 'builder Fazy 6 + jadro diag 4c-s2/diag (wlaczone)'),
    (r'^\.brb-build/6r/burv1/bazowe\.stripped$', 'DUPLIKAT', 'odtworzone 75668e08 (kontrola burv1_6r.py) — identyczne z jadrem 4C-S2'),
    (r'^\.brb-build/6/inwentarz/', 'POSREDNIE', 'kopia stagingu buildera Fazy 6 (moduly ISO; odtwarzalna)'),
    (r'^\.brb-build/r1b/wolumin-r1b/', 'WOLUMIN-ODTWARZALNY', 'wolumin testowy R1B (kopia jadra)'),
    (r'^\.brb-build/r1b/testowe/system_operacyjny\.stripped$', 'JADRO-HISTORYCZNE', 'wariant BURSZTYN_TEST_WEJSCIE64=1 (make, commit R1B)'),
    (r'^\.brb-build/qemu-diag/[^/]+/jadro-(przed|wejscie)\.bin$', 'ZRZUT-OBRAZU', 'zrzut 13 MB obrazu jadra; wynik w analiza.txt; diag_grub_ovmf.py'),
]

REGULY = [
    (r'/__pycache__/|\.pyc$', 'WYKLUCZ', 'TYMCZASOWE', 'pamiec podreczna Pythona'),
    (r'/(mutanty-praca|obj|staging|iso-root|iso-src|iso-tree)/', 'WYKLUCZ', 'POSREDNIE', 'drzewa posrednie budowy/mutantow (odtwarzalne)'),
    (r'\.(o|d|a)$', 'WYKLUCZ', 'OBIEKT', 'plik obiektowy/zaleznosci (make)'),
    (r'^\.brb-build/host/', 'WYKLUCZ', 'TEST-SKOMPILOWANY', 'binaria testow hosta (make test-brb-*)'),
    (r'/(woluminy|woluminy-reg|wolumin-mod)/|^\.brb-build/(qemu-woluminy|wolumin-testowy)/', 'WYKLUCZ', 'WOLUMIN-ODTWARZALNY',
     'woluminy FAT testow (dowiazania jader; przygotuj_woluminy.py / make brb-uefi-wolumin)'),
    (r'/(target|sentinel)\.img$', 'WYKLUCZ', 'DYSK-JEDNORAZOWY', 'jednorazowy dysk testowy (sumy w wynik.json/logach)'),
    (r'\.img$', 'WYKLUCZ', 'OBRAZ-POSREDNI', 'obraz posredni (efi.img itp., odtwarzalny builderem)'),
    (r'\.fd$', 'WYKLUCZ', 'KOPIA-FIRMWARE', 'kopia zmiennych OVMF jednego przebiegu (z /usr/share/OVMF)'),
    (r'/test-[a-z0-9-]+$', 'WYKLUCZ', 'TEST-SKOMPILOWANY', 'skompilowany test hosta (make)'),
    (r'^\.brb-build/(r1a|4c-d|4c|4c-s|4b|r2|faza3|faza4a|4c-proba|proba)/.*system_operacyjny\.(bin|stripped)$', 'WYKLUCZ',
     'JADRO-HISTORYCZNE', 'wariant jadra historycznej fazy, nieuzywany przez Makefile/runnery; odtwarzalny z commitu fazy'),
    (r'\.(log|txt|json|jsonl|tsv|md|cfg|CFG|sh|py|out|html|csv)$', 'WLACZ', 'DOWOD-RAPORT', 'raport/log/manifest/skrypt przebiegu'),
    (r'/zrzut-[0-9a-fA-F]+-[a-z-]+\.bin$|/nvs-[a-z]+\.bin$|/mbi\.bin$', 'WLACZ', 'DOWOD-NVS', 'zrzut ACPI NVS / MBI (dowod 0 zmian)'),
    (r'\.(png|jpg)$', 'WLACZ', 'DOWOD-ZRZUT', 'zrzut ekranu przebiegu'),
    (r'\.(efi|EFI)$', 'WLACZ', 'ARTEFAKT-BRB', 'plik wykonywalny BRB/wariant testowy (maly, dowod sum)'),
]


def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(8 << 20), b''):
            h.update(b)
    return h.hexdigest()


def klasyfikuj(p, png_rdzenie, tapety_sha):
    for wz, kat, pow_ in JAWNE_WYKLUCZ:
        if re.search(wz, p):
            return 'WYKLUCZ', kat, pow_
    for wz, kat, pow_ in JAWNE_WLACZ:
        if re.search(wz, p):
            return 'WLACZ', kat, pow_
    if p.endswith('.ppm') and p[:-4] in png_rdzenie:
        return 'WYKLUCZ', 'ZRZUT-DUPLIKAT', 'PPM ma odpowiednik PNG'
    if p.endswith('.pak') and tapety_sha.get(p):
        return 'WYKLUCZ', 'DUPLIKAT', 'kopia tapety.pak (sha jak wlaczony tapety.pak)'
    for wz, dec, kat, pow_ in REGULY:
        if re.search(wz, p):
            return dec, kat, pow_
    return 'WLACZ', 'INNE', 'maly plik przebiegu (domyslnie wlaczony)'


def main():
    WY.mkdir(parents=True, exist_ok=True)
    pliki = sorted(str(p) for p in Path('.brb-build').rglob('*') if p.is_file() and not p.is_symlink()
                   and not str(p).startswith(str(WY)))
    pliki += list(ZEWNETRZNE)
    png_rdzenie = {p[:-4] for p in pliki if p.endswith('.png')}
    sha_tapet = sha('tapety.pak')
    tapety = {}
    for p in pliki:
        if p.endswith('.pak') and p != 'tapety.pak' and os.path.getsize(p) == os.path.getsize('tapety.pak'):
            tapety[p] = sha(p) == sha_tapet
    wl, wy = [], []
    for p in pliki:
        st = os.stat(p)
        if p in ZEWNETRZNE:
            dec, kat, pow_ = ('WLACZ',) + ZEWNETRZNE[p]
        else:
            dec, kat, pow_ = klasyfikuj(p, png_rdzenie, tapety)
        wiersz = [p, st.st_size, st.st_blocks * 512, st.st_nlink, st.st_ino, kat, pow_]
        (wl if dec == 'WLACZ' else wy).append(wiersz)
    # sha: wszystkie wlaczone; wykluczone > 1 MiB albo jadra/ISO (do weryfikacji regeneracji)
    for w in wl:
        w.insert(5, sha(w[0]))
    for w in wy:
        w.insert(5, sha(w[0]) if (w[1] > 1 << 20 or re.search(r'\.(iso|stripped|bin|efi)$', w[0])) else '-')

    def suma(lista, idx):
        widz, s = set(), 0
        for w in lista:
            if w[4] in widz:
                continue
            widz.add(w[4])
            s += w[idx]
        return s
    nag = 'sciezka\tpozorny_B\tzajety_B\tlinki\tinode\tsha256\tkategoria\tpowod\n'
    for nazwa, lista in (('manifest-wlaczone.tsv', wl), ('manifest-wykluczone.tsv', wy)):
        with open(WY / nazwa, 'w') as f:
            f.write(nag)
            for w in lista:
                f.write('\t'.join(str(x) for x in w) + '\n')
    (WY / 'lista-rsync.txt').write_text(''.join(w[0] + '\n' for w in wl))
    (WY / 'SHA256SUMS').write_text(''.join(f'{w[5]}  {w[0]}\n' for w in wl))
    kat = {}
    for w in wl:
        k = kat.setdefault(w[6], [0, 0, set()])
        k[0] += 1
        if w[4] not in k[2]:
            k[2].add(w[4])
            k[1] += w[2]
    katx = {}
    for w in wy:
        k = katx.setdefault(w[6], [0, 0, 0, set()])
        k[0] += 1
        k[1] += w[1]
        if w[4] not in k[3]:
            k[3].add(w[4])
            k[2] += w[2]
    linie = [
        f'pliki wlaczone: {len(wl)}; unikalne i-wezly: {len({w[4] for w in wl})}',
        f'WLACZONE pozorny (raz na i-wezel): {suma(wl, 1)} B; zajety: {suma(wl, 2)} B',
        f'pliki wykluczone: {len(wy)}; pozorny: {suma(wy, 1)} B; zajety (raz na i-wezel): {suma(wy, 2)} B',
        '', 'wlaczone wg kategorii (pliki, zajete B):']
    linie += [f'  {k}: {v[0]} plikow, {v[1]} B' for k, v in sorted(kat.items(), key=lambda kv: -kv[1][1])]
    linie += ['', 'wykluczone wg kategorii (pliki, pozorne B, zajete B):']
    linie += [f'  {k}: {v[0]} plikow, {v[1]} B, {v[2]} B' for k, v in sorted(katx.items(), key=lambda kv: -kv[1][2])]
    (WY / 'podsumowanie.txt').write_text('\n'.join(linie) + '\n')
    print('\n'.join(linie))


if __name__ == '__main__':
    main()
