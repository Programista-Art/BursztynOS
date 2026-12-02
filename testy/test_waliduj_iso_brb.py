#!/usr/bin/env python3
"""Faza 5: testy mutacyjne niezaleznego walidatora ISO BRB (narzedzia/brb/waliduj_iso_brb.py).

Mutacje wykonywane W PAMIECI na kopii zbudowanego ISO (bez zapisu na dysk). Kazda mutacja musi zostac wykryta
(lista bledow niepusta), a obraz oryginalny musi przejsc. Uzycie:
  test_waliduj_iso_brb.py ISO BRB.EFI BRB.CFG JADRO TAPETY
"""
import hashlib
import os
import struct
import sys

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(R, 'narzedzia/brb'))
import waliduj_iso_brb as W  # noqa: E402

ok = bledy = 0


def check(c, opis):
    global ok, bledy
    if c:
        ok += 1
    else:
        bledy += 1
        print('FAIL', opis)


def sha(b):
    return hashlib.sha256(b).hexdigest()


def main():
    iso_p, brb_p, cfg_p, jadro_p, tapety_p = sys.argv[1:6]
    iso = open(iso_p, 'rb').read()
    pliki = {'/EFI/BOOT/BOOTX64.EFI': brb_p, '/EFI/BURSZTYN/BRB.CFG': cfg_p,
             '/boot/system_operacyjny.bin': jadro_p, '/boot/tapety.pak': tapety_p}
    ocz = {k: sha(open(v, 'rb').read()) for k, v in pliki.items()}
    b, rap = W.waliduj(iso, ocz)
    check(b == [], f'oryginal powinien przejsc: {b}')
    kat = rap['el_torito']['katalog_lba'] * W.SEKTOR
    wpis = rap['el_torito']['wpisy'][0]
    img_o = wpis['lba'] * W.SEKTOR
    img = iso[img_o:img_o + rap['fat']['rozmiar']]

    def popraw_sume(m):
        w = bytearray(m[kat:kat + 32])
        w[28:30] = b'\x00\x00'
        s = sum(struct.unpack('<16H', bytes(w))) & 0xFFFF
        w[28:30] = struct.pack('<H', (-s) & 0xFFFF)
        m[kat:kat + 32] = w

    def mut(nazwa, f, oczekiwane=None):
        m = bytearray(iso)
        f(m)
        bb, _ = W.waliduj(bytes(m), oczekiwane or ocz)
        check(bb != [], f'mutacja niewykryta: {nazwa}')
        return bb

    # El Torito
    mut('platforma walidacyjna 0x00 (BIOS) z poprawna suma', lambda m: (m.__setitem__(kat + 1, 0), popraw_sume(m)))
    mut('zla suma kontrolna wpisu walidacyjnego', lambda m: m.__setitem__(kat + 28, m[kat + 28] ^ 0xFF))
    mut('brak bajtu klucza 0x55', lambda m: m.__setitem__(kat + 30, 0))
    mut('Header ID != 1', lambda m: (m.__setitem__(kat, 2), popraw_sume(m)))
    mut('wpis domyslny nierozruchowy', lambda m: m.__setitem__(kat + 32, 0x00))
    mut('wskaznik wpisu niepoprawny', lambda m: m.__setitem__(kat + 32, 0x44))
    mut('emulacja dyskietki 1.44', lambda m: m.__setitem__(kat + 33, 2))
    mut('Sector Count niezgodny', lambda m: m.__setitem__(slice(kat + 38, kat + 40), struct.pack('<H', 100)))
    mut('LBA obrazu niezgodne z /efi.img', lambda m: m.__setitem__(slice(kat + 40, kat + 44),
                                                                    struct.pack('<I', wpis['lba'] + 1)))
    br = 17 * W.SEKTOR   # deskryptor Boot Record (LBA 17 dla xorriso)
    if iso[br + 7:br + 30] == b'EL TORITO SPECIFICATION':
        mut('Boot Record bez El Torito', lambda m: m.__setitem__(slice(br + 7, br + 30), b'X' * 23))
    # ISO9660
    mut('PVD: rozmiar woluminu != plik', lambda m: m.__delitem__(slice(len(m) - W.SEKTOR, len(m))))
    mut('brak sygnatury CD001', lambda m: m.__setitem__(slice(16 * W.SEKTOR + 1, 16 * W.SEKTOR + 6), b'XXXXX'))
    # FAT / zawartosc
    i_brb = img.find(open(brb_p, 'rb').read()[:4096])
    check(i_brb > 0, 'BRB znaleziony w efi.img')
    mut('zmieniony bajt BOOTX64.EFI', lambda m: m.__setitem__(img_o + i_brb + 300, m[img_o + i_brb + 300] ^ 1))
    i_cfg = img.find(b'linia = bursztyn.refresh=60')
    check(i_cfg > 0, 'BRB.CFG znaleziony w efi.img')
    mut('zmieniona linia polecen w BRB.CFG', lambda m: m.__setitem__(img_o + i_cfg + 26, ord('9')))
    i_nazwa = img.find(b'BOOTX64 EFI')
    check(i_nazwa > 0, 'wpis katalogu BOOTX64 EFI znaleziony')
    mut('BOOTX64.EFI przemianowany na GRUBX64.EFI', lambda m: m.__setitem__(slice(img_o + i_nazwa, img_o + i_nazwa + 11),
                                                                           b'GRUBX64 EFI'))
    mut('sygnatura FAT 55AA usunieta', lambda m: m.__setitem__(img_o + 510, 0))
    mut('oczekiwany dodatkowy plik (zestaw niezgodny)', lambda m: None,
        dict(ocz, **{'/boot/installer.efi': '0' * 64}))
    mut('brak oczekiwanego pliku', lambda m: None, {k: v for k, v in ocz.items() if k != '/boot/tapety.pak'})
    # lancuch FAT: pierwszy wpis klastra danych wskazuje sam na siebie (petla)
    res, spf = W.u16(img, 14), W.u16(img, 22)
    fat0 = img_o + res * 512
    mut('petla w tablicy FAT', lambda m: (m.__setitem__(slice(fat0 + 3 * 2, fat0 + 3 * 2 + 2), struct.pack('<H', 3)),
                                         m.__setitem__(slice(fat0 + spf * 512 + 6, fat0 + spf * 512 + 8),
                                                       struct.pack('<H', 3))))
    mut('kopie FAT niezgodne', lambda m: m.__setitem__(fat0 + 100, m[fat0 + 100] ^ 0xFF))
    # PE (bezposrednio)
    pe = bytearray(open(brb_p, 'rb').read())
    check(W.pe_sprawdz(bytes(pe))['podsystem'] == 10, 'PE oryginal')
    off = W.u32(pe, 0x3C)
    opt = off + 24
    rozm_opt = W.u16(pe, off + 20)

    def pe_blad(nazwa, f):
        p = bytearray(pe)
        f(p)
        try:
            W.pe_sprawdz(bytes(p))
            check(False, f'PE mutacja niewykryta: {nazwa}')
        except W.Blad:
            check(True, nazwa)

    pe_blad('podsystem 3 (konsola)', lambda p: p.__setitem__(slice(opt + 68, opt + 70), struct.pack('<H', 3)))
    pe_blad('maszyna i386', lambda p: p.__setitem__(slice(off + 4, off + 6), struct.pack('<H', 0x14C)))
    pe_blad('sekcja .text W+X', lambda p: p.__setitem__(slice(opt + rozm_opt + 36, opt + rozm_opt + 40),
                                                        struct.pack('<I', W.u32(p, opt + rozm_opt + 36) | 0x80000000)))
    pe_blad('brak NX_COMPAT', lambda p: p.__setitem__(slice(opt + 70, opt + 72), struct.pack('<H', W.u16(p, opt + 70) & ~0x100)))
    pe_blad('sygnatura GRUB w danych', lambda p: p.__setitem__(slice(len(p) - 8, len(p) - 4), b'GRUB'))
    pe_blad('brak MZ', lambda p: p.__setitem__(0, 0))
    print(f'walidator ISO BRB (mutacje w pamieci): {ok} PASS, {bledy} FAIL')
    return 1 if bledy else 0


if __name__ == '__main__':
    sys.exit(main())
