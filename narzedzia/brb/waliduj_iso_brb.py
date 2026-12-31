#!/usr/bin/env python3
"""Faza 5: NIEZALEZNA walidacja struktury i zawartosci eksperymentalnego ISO BRB.

Wlasne parsery (bez xorriso/mtools/isoinfo): ISO9660 (PVD, katalog glowny), deskryptor Boot Record El Torito,
katalog rozruchowy (wpis walidacyjny: suma kontrolna, 0x55AA; wpis domyslny i sekcje), obraz FAT12/16 (BPB,
lancuchy klastrow, dlugie nazwy VFAT), naglowki PE32+ BRB. Sprawdza:
  - jedyny wpis rozruchowy: platforma UEFI 0xEF, bez emulacji, wskazuje plik /efi.img (LBA i rozmiar zgodne);
  - Sector Count reprezentuje caly obraz (R-07) - albo 0/1 i rozmiar z katalogu ISO;
  - FAT: dokladnie oczekiwany zestaw plikow, SHA-256 kazdego = oczekiwany;
  - BOOTX64.EFI: PE32+ x86-64, podsystem 10 (EFI application), zadna sekcja W+X, DYNAMIC_BASE + NX_COMPAT;
  - obszar systemowy: pusty albo (wymagane w Fazie 6) MBR z jedna partycja 0xEF rowna /efi.img, bez kodu startowego;
  - brak GRUB: zadnej nazwy *grub* w ISO9660 ani FAT, brak sygnatur GRUB w BOOTX64.EFI;
  - jadro: ELF64 x86-64 ET_EXEC; rozmiar woluminu PVD = rozmiar pliku ISO.
Uzycie: waliduj_iso_brb.py ISO --oczekiwany SCIEZKA_FAT=PLIK ... [--raport raport.json]
Biblioteka: waliduj(bajty_iso, oczekiwane{sciezka: sha256}) -> (bledy, raport).
"""
import argparse
import hashlib
import json
import os
import re
import struct
import sys

SEKTOR = 2048
ZRODLA_BRB = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), 'rozruch/brb')
STARY_LIMIT_CFG = 4096   # wylacznie rozpoznanie historycznych obrazow EFI, nie limit biezacego BPR


class Blad(Exception):
    pass


def u16(b, o):
    return struct.unpack_from('<H', b, o)[0]


def u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


# ------------------------------------------------------------------------------------------------- limity BPR
def stala_brb(plik, nazwa):
    """Wartosc stalej liczbowej wprost z naglowka BPR - bez drugiej kopii limitu, ktora moglaby sie rozjechac."""
    with open(os.path.join(ZRODLA_BRB, plik), encoding='utf-8') as f:
        m = re.search(rf'constexpr uint\d+_t {nazwa} = ([\d\s*ulUL]+);', f.read())
    if not m:
        raise Blad(f'brak stalej {nazwa} w {plik}')
    w = 1
    for x in m[1].split('*'):
        w *= int(x.strip().rstrip('ulUL'))
    return w


def limit_odczytu_cfg(efi=None):
    """Limit pliku BRB.CFG z konfiguracja.h (jedyne zrodlo). `efi`: program BPR z badanego ISO. Obrazy sprzed ujednolicenia
    limitu czytaly najwyzej 4096 B; poznaje sie je po braku nowego komunikatu, ktorego liczbe pilnuje static_assert."""
    limit = stala_brb('wspolne/konfiguracja.h', 'CFG_MAKS_ROZMIAR_PLIKU')
    if efi is not None and f'plik BRB.CFG przekracza dopuszczalny rozmiar {limit // 1024} KiB'.encode() not in efi:
        return STARY_LIMIT_CFG
    return limit


def sprawdz_rozmiar_cfg(n, efi=None):
    if n == 0:
        raise Blad('BRB.CFG jest pusty (BRB-E209)')
    if n > limit_odczytu_cfg(efi):
        raise Blad(f'BRB.CFG ma {n} B, BPR czyta najwyzej {limit_odczytu_cfg(efi)} B (BRB-E210)')


def sprawdz_format_cfg(cfg):
    """Starszy format (podzbior Fazy 5: pierwszy wiersz tresci nie jest sekcja) ma w parserze wlasny, ciasniejszy limit."""
    tresc = [x.strip() for x in cfg.split(b'\n') if x.strip() and not x.strip().startswith(b'#')]
    maks = stala_brb('wspolne/konfiguracja.h', 'CFG_FAZA5_MAKS_ROZMIAR')
    if tresc and not tresc[0].startswith(b'[') and len(cfg) > maks:
        raise Blad(f'BRB.CFG w starszym formacie ma {len(cfg)} B, parser przyjmuje najwyzej {maks} B (BRB-E902)')


# ------------------------------------------------------------------------------------------------- ISO9660
def deskryptory(iso):
    wynik = []
    lba = 16
    while True:
        o = lba * SEKTOR
        if o + SEKTOR > len(iso):
            raise Blad('brak terminatora deskryptorow woluminu')
        d = iso[o:o + SEKTOR]
        if d[1:6] != b'CD001':
            raise Blad(f'deskryptor LBA {lba}: brak sygnatury CD001')
        wynik.append((d[0], lba, d))
        if d[0] == 255:
            return wynik
        lba += 1
        if lba > 64:
            raise Blad('za duzo deskryptorow woluminu')


def wpisy_katalogu(iso, lba, dlugosc):
    o, koniec = lba * SEKTOR, lba * SEKTOR + dlugosc
    if koniec > len(iso):
        raise Blad('katalog ISO poza obrazem')
    wpisy = []
    while o < koniec:
        n = iso[o]
        if n == 0:
            o = (o // SEKTOR + 1) * SEKTOR
            continue
        rec = iso[o:o + n]
        if len(rec) < 34:
            raise Blad('uszkodzony rekord katalogu ISO')
        ln = rec[32]
        nazwa = rec[33:33 + ln]
        flagi = rec[25]
        wpisy.append({'nazwa': nazwa, 'lba': u32(rec, 2), 'rozmiar': u32(rec, 10), 'katalog': bool(flagi & 2)})
        o += n
    return wpisy


def drzewo_iso(iso, lba, dl, prefiks='', glebokosc=0):
    if glebokosc > 8:
        raise Blad('zbyt gleboki katalog ISO')
    out = []
    for w in wpisy_katalogu(iso, lba, dl):
        if w['nazwa'] in (b'\x00', b'\x01'):
            continue
        nazwa = w['nazwa'].split(b';')[0].decode('ascii', 'replace').rstrip('.')
        sc = prefiks + '/' + nazwa
        out.append((sc, w))
        if w['katalog']:
            out += drzewo_iso(iso, w['lba'], w['rozmiar'], sc, glebokosc + 1)
    return out


# ------------------------------------------------------------------------------------------------- El Torito
def el_torito(iso, desk):
    br = [d for t, _, d in desk if t == 0 and d[7:30].rstrip(b'\x00') == b'EL TORITO SPECIFICATION']
    if len(br) != 1:
        raise Blad('brak (albo wiele) deskryptorow Boot Record El Torito')
    kat = u32(br[0], 0x47)
    o = kat * SEKTOR
    if o + SEKTOR > len(iso):
        raise Blad('katalog rozruchowy poza obrazem')
    c = iso[o:o + SEKTOR]
    w = c[0:32]
    if w[0] != 1:
        raise Blad('wpis walidacyjny: Header ID != 1')
    if w[30] != 0x55 or w[31] != 0xAA:
        raise Blad('wpis walidacyjny: brak bajtow klucza 55 AA')
    if sum(struct.unpack('<16H', w)) & 0xFFFF != 0:
        raise Blad('wpis walidacyjny: bledna suma kontrolna')
    platforma_glowna = w[1]
    wpisy = []

    def wpis(e, platforma):
        if e[0] not in (0x88, 0x00):
            raise Blad(f'wpis rozruchowy: niepoprawny wskaznik {e[0]:#x}')
        return {'rozruchowy': e[0] == 0x88, 'emulacja': e[1] & 0x0F, 'segment': u16(e, 2), 'typ_systemu': e[4],
                'sektory_512': u16(e, 6), 'lba': u32(e, 8), 'platforma': platforma}

    wpisy.append(wpis(c[32:64], platforma_glowna))
    o2 = 64
    while o2 + 32 <= SEKTOR:
        h = c[o2:o2 + 32]
        if h[0] not in (0x90, 0x91):
            break
        n = u16(h, 2)
        plat = h[1]
        o2 += 32
        for _ in range(n):
            wpisy.append(wpis(c[o2:o2 + 32], plat))
            o2 += 32
        if h[0] == 0x91:
            break
    return {'katalog_lba': kat, 'platforma_walidacyjna': platforma_glowna, 'wpisy': wpisy}


# ------------------------------------------------------------------------------------------------- MBR (pendrive)
def wady_mbr(iso, poczatek, rozmiar):
    """Obszar systemowy: sama tablica z jedna partycja 0xEF rowna obrazowi El Torito. Zadnego kodu startowego BIOS."""
    wady = []
    if any(iso[:440]) or any(iso[444:446]):
        wady.append('MBR: obszar kodu startowego nie jest pusty')
    if any(iso[512:16 * SEKTOR]):
        wady.append('ISO: dane w obszarze systemowym za sektorem MBR')
    if iso[510:512] != b'\x55\xaa':
        wady.append('MBR: brak sygnatury 55 AA')
    if not any(iso[440:444]):
        wady.append('MBR: brak podpisu dysku')
    if iso[446] != 0 or iso[450] != 0xEF or any(iso[462:510]):
        wady.append('MBR: oczekiwano jednej nieaktywnej partycji typu 0xEF')
    if (u32(iso, 454) * 512, u32(iso, 458) * 512) != (poczatek, rozmiar):
        wady.append('MBR: partycja EFI inna niz obraz El Torito /efi.img')
    return wady


# ------------------------------------------------------------------------------------------------- FAT
def fat_pliki(img):
    if len(img) < 512 or img[510] != 0x55 or img[511] != 0xAA:
        raise Blad('FAT: brak sygnatury 55 AA sektora rozruchowego')
    bps, spc, res, nfat, nroot = u16(img, 11), img[13], u16(img, 14), img[16], u16(img, 17)
    tot = u16(img, 19) or u32(img, 32)
    spf = u16(img, 22)
    if bps not in (512, 1024, 2048, 4096) or spc == 0 or spc & (spc - 1) or nfat == 0 or spf == 0:
        raise Blad('FAT: niepoprawny BPB (FAT32 nie jest uzywany przez Faze 5)')
    if tot * bps > len(img):
        raise Blad('FAT: liczba sektorow wieksza niz obraz')
    root_sek = (nroot * 32 + bps - 1) // bps
    pierwszy_root = res + nfat * spf
    dane0 = pierwszy_root + root_sek
    klastry = (tot - dane0) // spc
    typ = 12 if klastry < 4085 else 16 if klastry < 65525 else 32
    if typ == 32:
        raise Blad('FAT: FAT32 nieoczekiwany')
    fat = img[res * bps:(res + spf) * bps]
    if nfat > 1 and img[(res + spf) * bps:(res + 2 * spf) * bps] != fat:
        raise Blad('FAT: kopie tablicy FAT niezgodne')

    def nastepny(k):
        if typ == 16:
            return u16(fat, k * 2)
        v = u16(fat, k * 3 // 2)
        return (v >> 4) if k & 1 else (v & 0xFFF)

    koniec = 0xFFF8 if typ == 16 else 0xFF8

    def lancuch(k, limit):
        out, widziane = [], set()
        while 2 <= k < koniec:
            if k in widziane or k >= klastry + 2:
                raise Blad('FAT: petla albo klaster poza zakresem')
            widziane.add(k)
            out.append(k)
            if len(out) > limit:
                raise Blad('FAT: lancuch dluzszy niz plik')
            k = nastepny(k)
        return out

    def czytaj(k, rozmiar, katalog=False):
        rk = spc * bps
        limit = (len(img) // rk) + 2 if katalog else (rozmiar + rk - 1) // rk
        dane = b''.join(img[(dane0 + (c - 2) * spc) * bps:(dane0 + (c - 1) * spc) * bps] for c in lancuch(k, limit))
        if not katalog and len(dane) < rozmiar:
            raise Blad('FAT: lancuch krotszy niz rozmiar pliku')
        return dane if katalog else dane[:rozmiar]

    def katalog(surowe, prefiks, gl):
        if gl > 8:
            raise Blad('FAT: zbyt gleboki katalog')
        out, lfn = [], []
        for o in range(0, len(surowe), 32):
            e = surowe[o:o + 32]
            if e[0] == 0:
                break
            if e[0] == 0xE5:
                lfn = []
                continue
            if e[11] == 0x0F:
                lfn.insert(0, e[1:11] + e[14:26] + e[28:32])
                continue
            if e[11] & 0x08:
                lfn = []
                continue
            baza, rozsz = e[0:8].decode('ascii').rstrip(), e[8:11].decode('ascii').rstrip()
            if e[12] & 0x08:     # bity NT: mala litera nazwy / rozszerzenia (krotka nazwa bez LFN)
                baza = baza.lower()
            if e[12] & 0x10:
                rozsz = rozsz.lower()
            krotka = baza + ('.' + rozsz if rozsz else '')
            nazwa = b''.join(lfn).decode('utf-16-le').split('\x00')[0] if lfn else krotka
            lfn = []
            if krotka in ('.', '..'):
                continue
            k = u16(e, 26)
            r = u32(e, 28)
            sc = prefiks + '/' + nazwa
            if e[11] & 0x10:
                out.append((sc + '/', None))
                out += katalog(czytaj(k, 0, True), sc, gl + 1)
            else:
                out.append((sc, czytaj(k, r)))
        return out

    root = img[pierwszy_root * bps:(pierwszy_root + root_sek) * bps]
    return typ, katalog(root, '', 0)


# ------------------------------------------------------------------------------------------------- PE / ELF
def pe_sprawdz(b):
    if b[:2] != b'MZ':
        raise Blad('BOOTX64.EFI: brak MZ')
    pe = u32(b, 0x3C)
    if b[pe:pe + 4] != b'PE\x00\x00':
        raise Blad('BOOTX64.EFI: brak sygnatury PE')
    maszyna, nsek, rozm_opt = u16(b, pe + 4), u16(b, pe + 6), u16(b, pe + 20)
    opt = pe + 24
    if maszyna != 0x8664 or u16(b, opt) != 0x20B:
        raise Blad('BOOTX64.EFI: nie PE32+ x86-64')
    podsystem, dll = u16(b, opt + 68), u16(b, opt + 70)
    if podsystem != 10:
        raise Blad(f'BOOTX64.EFI: podsystem {podsystem} != 10 (EFI application)')
    if not (dll & 0x0040) or not (dll & 0x0100):
        raise Blad('BOOTX64.EFI: brak DYNAMIC_BASE/NX_COMPAT')
    sekcje = []
    for i in range(nsek):
        s = opt + rozm_opt + 40 * i
        nazwa = b[s:s + 8].rstrip(b'\x00').decode('ascii', 'replace')
        ch = u32(b, s + 36)
        if ch & 0x80000000 and ch & 0x20000000:
            raise Blad(f'BOOTX64.EFI: sekcja {nazwa} W+X')
        sekcje.append(nazwa)
    for sygn in (b'GRUB', b'grub', b'GNU GRUB'):
        if sygn in b:
            raise Blad('BOOTX64.EFI: zawiera sygnature GRUB')
    return {'maszyna': hex(maszyna), 'podsystem': podsystem, 'sekcje': sekcje, 'dll': hex(dll)}


def elf_sprawdz(b):
    if b[:4] != b'\x7fELF' or b[4] != 2 or b[5] != 1 or u16(b, 16) != 2 or u16(b, 18) != 62:
        raise Blad('jadro: nie ELF64 LSB ET_EXEC x86-64')
    return {'e_entry': hex(struct.unpack_from('<Q', b, 24)[0]), 'e_phnum': u16(b, 56)}


# ------------------------------------------------------------------------------------------------- calosc
def waliduj(iso, oczekiwane):
    bledy, raport = [], {}

    def kontrola(warunek, opis):
        if not warunek:
            bledy.append(opis)
        return warunek

    try:
        desk = deskryptory(iso)
        pvd = [d for t, _, d in desk if t == 1]
        if not kontrola(len(pvd) == 1, 'brak (albo wiele) PVD'):
            return bledy, raport
        pvd = pvd[0]
        bloki, rozm_bloku = u32(pvd, 80), u16(pvd, 128)
        raport['pvd'] = {'etykieta': pvd[40:72].decode('ascii').rstrip(), 'bloki': bloki, 'blok': rozm_bloku}
        kontrola(rozm_bloku == SEKTOR, 'PVD: rozmiar bloku != 2048')
        kontrola(bloki * rozm_bloku == len(iso), f'PVD: rozmiar woluminu {bloki * rozm_bloku} != plik {len(iso)}')
        root = pvd[156:190]
        drzewo = drzewo_iso(iso, u32(root, 2), u32(root, 10))
        raport['iso9660'] = [s for s, _ in drzewo]
        kontrola(not any('grub' in s.lower() for s, _ in drzewo), 'ISO9660: nazwa zawierajaca grub')
        et = el_torito(iso, desk)
        raport['el_torito'] = et
        rozr = [w for w in et['wpisy'] if w['rozruchowy']]
        kontrola(len(rozr) == 1, f'El Torito: oczekiwano 1 wpisu rozruchowego, jest {len(rozr)}')
        kontrola(all(w['platforma'] == 0xEF for w in et['wpisy']), 'El Torito: wpis spoza platformy UEFI (0xEF)')
        kontrola(et['platforma_walidacyjna'] == 0xEF, 'El Torito: platforma wpisu walidacyjnego != 0xEF')
        if not rozr:
            return bledy, raport
        w = rozr[0]
        kontrola(w['emulacja'] == 0, 'El Torito: wpis z emulacja (wymagane no-emul)')
        efi = [x for s, x in drzewo if s.lower() == '/efi.img']
        if not kontrola(len(efi) == 1, 'ISO9660: brak /efi.img'):
            return bledy, raport
        efi = efi[0]
        kontrola(efi['lba'] == w['lba'], 'El Torito: LBA obrazu != extent /efi.img')
        if w['sektory_512'] not in (0, 1):
            kontrola(w['sektory_512'] * 512 == efi['rozmiar'],
                     f"El Torito: Sector Count {w['sektory_512']}*512 != rozmiar efi.img {efi['rozmiar']} (R-07)")
        raport['usb'] = any(iso[:16 * SEKTOR])
        if raport['usb']:
            for x in wady_mbr(iso, efi['lba'] * SEKTOR, efi['rozmiar']):
                kontrola(False, x)
        img = iso[efi['lba'] * SEKTOR:efi['lba'] * SEKTOR + efi['rozmiar']]
        kontrola(len(img) == efi['rozmiar'], 'efi.img wychodzi poza ISO')
        typ, pliki = fat_pliki(img)
        raport['fat'] = {'typ': typ, 'rozmiar': len(img), 'sha256': hashlib.sha256(img).hexdigest()}
        mapa = {s.lower(): d for s, d in pliki if d is not None}
        raport['fat']['pliki'] = {s: {'rozmiar': len(d), 'sha256': hashlib.sha256(d).hexdigest()}
                                  for s, d in pliki if d is not None}
        kontrola(not any('grub' in s.lower() for s, _ in pliki), 'FAT: nazwa zawierajaca grub')
        ocz = {k.lower(): v for k, v in oczekiwane.items()}
        kontrola(set(mapa) == set(ocz), f'FAT: zestaw plikow {sorted(mapa)} != oczekiwany {sorted(ocz)}')
        for sc, h in ocz.items():
            if sc in mapa:
                kontrola(hashlib.sha256(mapa[sc]).hexdigest() == h, f'FAT: SHA-256 {sc} niezgodny')
        if '/efi/boot/bootx64.efi' in mapa:
            raport['pe'] = pe_sprawdz(mapa['/efi/boot/bootx64.efi'])
        else:
            bledy.append('FAT: brak \\EFI\\BOOT\\BOOTX64.EFI')
        if '/efi/bursztyn/brb.cfg' in mapa:
            cfg = mapa['/efi/bursztyn/brb.cfg']
            sprawdz_rozmiar_cfg(len(cfg), mapa.get('/efi/boot/bootx64.efi'))
            sprawdz_format_cfg(cfg)
        if '/boot/system_operacyjny.bin' in mapa:
            raport['jadro'] = elf_sprawdz(mapa['/boot/system_operacyjny.bin'])
    except Blad as e:
        bledy.append(str(e))
    except (struct.error, IndexError, UnicodeDecodeError) as e:
        bledy.append(f'uszkodzona struktura: {e.__class__.__name__}: {e}')
    return bledy, raport


# ------------------------------------------------------------------------------------------------- Faza 6
def cfg_sciezki(tekst):
    """Lekki, niezalezny odczyt BRB.CFG (pelny format): [(nazwa_wpisu, rodzaj, jadro, [(sciezka, etykieta, opcj)])]."""
    wpisy, akt = [], None
    for linia in tekst.splitlines():
        l = linia.strip()
        if not l or l.startswith('#'):
            continue
        if l == '[wpis]':
            akt = {'nazwa': None, 'rodzaj': None, 'jadro': None, 'moduly': []}
            wpisy.append(akt)
            continue
        if l.startswith('[') or akt is None or '=' not in l:
            continue
        k, v = (x.strip() for x in l.split('=', 1))
        if v.startswith('"') and v.endswith('"'):
            v = v[1:-1]
        if k == 'modul':
            cz = v.split(' ')
            akt['moduly'].append((cz[0], cz[1], len(cz) == 3 and cz[2] == 'opcjonalny'))
        elif k in ('nazwa', 'rodzaj', 'jadro'):
            akt[k] = v
    return wpisy


ZNACZNIKI_GRUB = (b'GNU GRUB', b'GRUB ', b'grub_', b'grubenv', b'GRUBENV', b'grub.cfg', b'/grub/')


def slady_grub(sciezka, dane):
    """Slady GRUB w pliku nosnika; te same zasady dla jadra, BPR i pozostalych plikow."""
    return (['nazwa'] if 'grub' in sciezka.lower() else []) + [z.decode() for z in ZNACZNIKI_GRUB if z in dane]


def sprawdz_ladunek_natywny(iso, drzewo, wpisy, sha_bpr, raport, kontrola):
    """Instalacja natywna (installer.brb): ten sam BPR co w efi.img, manifest zgodny z plikami."""
    inst = [dict((m[1], m[0]) for m in e['moduly']) for e in wpisy if e['rodzaj'] == 'instalator']
    raport['instalator'] = 'natywny' if inst and all('installer.brb' in m for m in inst) else 'niepoprawny' if inst else 'brak'

    def plik(sc):
        w = drzewo.get((sc or '').upper())
        return iso[w['lba'] * SEKTOR:w['lba'] * SEKTOR + w['rozmiar']] if w and not w['katalog'] else b''
    for m in inst:
        kontrola(all(m.get(x) for x in ('installer.brb', 'installer.manifest', 'installer.kernel')) and 'installer.efi' not in m,
                 'BRB.CFG: niepelny albo mieszany ladunek instalatora')
        bpr, jadro = plik(m.get('installer.brb')), plik(m.get('installer.kernel'))
        h = hashlib.sha256
        kontrola(h(bpr).hexdigest() == sha_bpr, 'ISO: BPR instalatora inny niz BPR rozruchowy ISO')
        kontrola(plik(m.get('installer.manifest')).decode('ascii', 'replace') ==
                 f'BURSZTYN-ROZRUCH 1\nbpr {len(bpr)} {h(bpr).hexdigest()}\njadro {len(jadro)} {h(jadro).hexdigest()}\n',
                 'ISO: manifest ladunku instalatora niezgodny z plikami')


def waliduj6(iso, manifest):
    """Faza 6: maly efi.img (BRB + BRB.CFG), sciezki BRB.CFG w ISO 9660 (przestrzen podstawowa), sumy, duplikaty, GRUB."""
    efi = manifest['efi_img']['pliki']
    ocz = {k: v['sha256'] for k, v in efi.items()}
    bledy, raport = waliduj(iso, ocz)
    if bledy:
        return bledy, raport
    if not raport['usb']:
        return ['ISO: brak tablicy MBR z partycja EFI (start z pendrive)'], raport

    def kontrola(w, opis):
        if not w:
            bledy.append(opis)

    pvd = [d for t, _, d in deskryptory(iso) if t == 1][0]
    root = pvd[156:190]
    drzewo = drzewo_iso(iso, u32(root, 2), u32(root, 10))
    # Jednoznacznosc nazw (bez wielkosci liter) w kazdym katalogu - tak jak czytnik BRB.
    widziane = {}
    for sc, w in drzewo:
        k = sc.upper()
        kontrola(k not in widziane, f'ISO: niejednoznaczna nazwa {sc}')
        widziane[k] = w
    kontrola(not any(sc.upper().endswith('/BRB.CFG') for sc, _ in drzewo), 'ISO: kopia BRB.CFG w drzewie ISO 9660 (konflikt)')
    # Odczyt BRB.CFG z FAT i rozwiazanie kazdej sciezki.
    img_w = widziane['/EFI.IMG']
    img = iso[img_w['lba'] * SEKTOR:img_w['lba'] * SEKTOR + img_w['rozmiar']]
    _, pliki_fat = fat_pliki(img)
    cfg = dict((s.lower(), d) for s, d in pliki_fat if d is not None)['/efi/bursztyn/brb.cfg'].decode('utf-8')
    wpisy = cfg_sciezki(cfg)
    raport['wpisy'] = [{'nazwa': e['nazwa'], 'rodzaj': e['rodzaj'], 'moduly': len(e['moduly'])} for e in wpisy]
    oczekiwane = manifest['pliki_iso_modulow']
    sumy = {}
    maks_modulow = stala_brb('wspolne/moduly_rozruchu.h', 'MODULY_MAKS')
    maks_pliku = stala_brb('wspolne/moduly_rozruchu.h', 'MODUL_MAKS_ROZMIAR')
    maks_lacznie = stala_brb('wspolne/moduly_rozruchu.h', 'MODULY_MAKS_LACZNIE')
    maks_jadra = stala_brb('wspolne/elf64.h', 'ELF_MAKS_ROZMIAR_PLIKU')
    kontrola(any(e['jadro'] for e in wpisy), 'BRB.CFG: zaden wpis nie wskazuje jadra')
    for e in wpisy:
        kontrola(e['jadro'] or e['rodzaj'] in ('uruchom_ponownie', 'wylacz'), f'BRB.CFG: wpis {e["nazwa"]} bez jadra')
        kontrola(len(e['moduly']) <= maks_modulow, f'BRB.CFG: wpis {e["nazwa"]} ma {len(e["moduly"])} modulow, limit {maks_modulow}')
        rozmiary = [widziane[m[0].upper()]['rozmiar'] for m in e['moduly'] if m[0].upper() in widziane]
        kontrola(all(0 < r <= maks_pliku for r in rozmiary) and sum(rozmiary) <= maks_lacznie,
                 f'ISO: modul wpisu {e["nazwa"]} pusty albo ponad limit BPR')
        j = widziane.get((e['jadro'] or '').upper())
        if j and not j['katalog']:
            kontrola(j['rozmiar'] <= maks_jadra, f'ISO: jadro ma {j["rozmiar"]} B, limit BPR {maks_jadra} B')
            try:
                elf_sprawdz(iso[j['lba'] * SEKTOR:j['lba'] * SEKTOR + j['rozmiar']])
            except (Blad, struct.error, IndexError) as x:
                bledy.append(f'ISO: {e["jadro"]}: {x}')
        sciezki = ([e['jadro']] if e['jadro'] else []) + [m[0] for m in e['moduly']]
        etyk = [m[1] for m in e['moduly']]
        kontrola(len(set(etyk)) == len(etyk), f'BRB.CFG: powtorzona etykieta we wpisie {e["nazwa"]}')
        for sc in sciezki:
            w = widziane.get(sc.upper())
            if w is None or w['katalog']:
                bledy.append(f'ISO: brak pliku {sc} (wpis {e["nazwa"]})')
                continue
            dane = iso[w['lba'] * SEKTOR:w['lba'] * SEKTOR + w['rozmiar']]
            h = hashlib.sha256(dane).hexdigest()
            sumy[sc] = h
            kontrola(sc in oczekiwane and oczekiwane[sc]['sha256'] == h, f'ISO: SHA-256 {sc} niezgodny z manifestem')
    kontrola(set(sumy) == set(oczekiwane), f'ISO: zestaw plikow modulow {sorted(set(oczekiwane) ^ set(sumy))} niezgodny')
    # Zaden plik ISO 9660 ani efi.img nie moze pochodzic z GRUB ani go konfigurowac.
    grub = [{'plik': 'EFI.IMG:' + sc, 'slady': x} for sc, d in pliki_fat if d is not None and (x := slady_grub(sc, d))]
    for sc, w in drzewo:
        if w['katalog']:
            continue
        dane = iso[w['lba'] * SEKTOR:w['lba'] * SEKTOR + w['rozmiar']]
        if x := slady_grub(sc, dane):
            grub.append({'plik': sc, 'slady': x})
    raport['slady_grub'] = grub
    kontrola(not grub, 'ISO: slady GRUB: ' + ', '.join(f"{g['plik']} ({', '.join(g['slady'])})" for g in grub[:5]))
    sprawdz_ladunek_natywny(iso, widziane, wpisy, efi['/EFI/BOOT/BOOTX64.EFI']['sha256'], raport, kontrola)
    raport['sumy_modulow'] = sumy
    return bledy, raport


def main():
    a = argparse.ArgumentParser()
    a.add_argument('iso')
    a.add_argument('--oczekiwany', action='append', default=[], help='/SCIEZKA/W/FAT=PLIK_LOKALNY')
    a.add_argument('--raport')
    a.add_argument('--faza6', help='manifest iso-brb6-manifest.json (walidacja Fazy 6: maly efi.img + ISO 9660)')
    o = a.parse_args()
    ocz = {}
    for x in o.oczekiwany:
        sc, plik = x.split('=', 1)
        with open(plik, 'rb') as f:
            ocz[sc] = hashlib.sha256(f.read()).hexdigest()
    with open(o.iso, 'rb') as f:
        iso = f.read()
    if o.faza6:
        with open(o.faza6) as f:
            bledy, raport = waliduj6(iso, json.load(f))
    else:
        bledy, raport = waliduj(iso, ocz)
    raport['sha256_iso'] = hashlib.sha256(iso).hexdigest()
    raport['rozmiar_iso'] = len(iso)
    raport['bledy'] = bledy
    raport['wynik'] = 'PASS' if not bledy else 'FAIL'
    if o.raport:
        with open(o.raport, 'w') as f:
            json.dump(raport, f, indent=2, ensure_ascii=False, default=str)
            f.write('\n')
    for b in bledy:
        print('[WALIDACJA ISO] BLAD:', b)
    et = raport.get('el_torito', {})
    print(f"[WALIDACJA ISO] {raport['wynik']} iso={len(iso)} B sha256={raport['sha256_iso']} "
          f"el_torito_wpisy={len(et.get('wpisy', []))} fat={raport.get('fat', {}).get('typ')} "
          f"pliki={len(raport.get('fat', {}).get('pliki', {}))}")
    return 0 if not bledy else 1


if __name__ == '__main__':
    sys.exit(main())
