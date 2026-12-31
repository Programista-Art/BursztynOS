"""Tablica partycji MBR w obrazie ISO: ten sam plik uruchamia się w UEFI z płyty (El Torito) i z pendrive zapisanego bajt w bajt.

Jedyny wpis ma typ 0xEF (partycja systemowa EFI) i wskazuje obraz /efi.img, ten sam co wpis El Torito. Obszar kodu
zostaje pusty, więc obraz nie startuje w trybie BIOS/CSM. Podpis dysku zależy tylko od efi.img (budowa powtarzalna).
"""
import hashlib
import struct

from waliduj_iso_brb import SEKTOR, Blad, deskryptory, el_torito

TYP_EFI = 0xEF


def dopisz(iso, rozmiar_efi):
    """Zapisuje sektor 0 gotowego ISO; poprzednia zawartość obszaru systemowego musi być pusta."""
    with open(iso, 'r+b') as f:
        d = f.read()
        if any(d[:16 * SEKTOR]):
            raise Blad('MBR: obszar systemowy ISO nie jest pusty')
        wpisy = [w for w in el_torito(d, deskryptory(d))['wpisy'] if w['rozruchowy']]
        if len(wpisy) != 1 or rozmiar_efi % 512:
            raise Blad('MBR: potrzebny dokładnie jeden wpis El Torito i obraz EFI o rozmiarze podzielnym przez 512')
        lba = wpisy[0]['lba'] * SEKTOR
        if not rozmiar_efi or lba + rozmiar_efi > len(d):
            raise Blad('MBR: obraz EFI wychodzi poza ISO')
        s = bytearray(512)
        s[440:444] = hashlib.sha256(d[lba:lba + rozmiar_efi]).digest()[:4]
        # Pola CHS o wartości granicznej: położenie podają wyłącznie LBA (bloki 512 B).
        s[446:462] = struct.pack('<B3sB3sII', 0, b'\xfe\xff\xff', TYP_EFI, b'\xfe\xff\xff', lba // 512, rozmiar_efi // 512)
        s[510:512] = b'\x55\xaa'
        f.seek(0)
        f.write(s)
