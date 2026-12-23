#!/usr/bin/env python3
"""Faza 6-S.5a-FAIL-PREP: uklad, kontrakt i POLITYKA AKCEPTACJI sciezek awaryjnych (F-H1, F-H4, F-DMA).

Polityka pozytywna V6 (akceptacja_kvm3v6.POLITYKA_NATYWNA_V6, 12 punktow) pozostaje NIETKNIETA; ten modul jej nie
importuje i nie rozszerza. Reuzywa: tozsamosc v1 (migawka_6s5a.wczytaj_kontrakt_tozsamosci, generator
kontrakt_kvm3_6s5a.py), manifest narzedzi (manifest_narzedzi_kvm3p), DWARF / nm (uklad_jadra_kvm3.gdb / symbole).

EXPECTED FAILURE IS NOT AUTOMATIC SUCCESS: decyzja AKCEPTACJA-AWARYJNA wymaga KAZDEGO pozytywnego dowodu scenariusza;
zatrzymanie goscia, brak wyjscia albo sam znacznik nie wystarcza. Decyzje:
  AKCEPTACJA-AWARYJNA (0) - oczekiwana porazka w oczekiwanym punkcie, wszystkie dowody kompletne i zgodne,
  ODRZUCONE (1)           - dowod sprzeczny: porazka nieoczekiwana, kontynuacja po fail-stop, zwolnienie / ponowienie,
                            niezgodnosc tozsamosci, twierdzenie jadra != stan niezalezny,
  NIEKOMPLETNE (2)        - brak / uszkodzenie / niepelnosc dowodu (brak znacznika, obserwacji, pliku, pola).
Brak oczekiwanego znacznika = NIEKOMPLETNE nigdy AKCEPTACJA; nieoczekiwana kontynuacja = ODRZUCONE.

POLITYKA v2 (6-S.5a-FAIL-AUD-R; v1 = sesje historyczne fail-FH1-1 / fail-FDMA-1, wyniki NIEZMIENIONE):
  W-2: bitmapa PMM w semantyce PRODUKCYJNEJ (jadro/mm/pmm.cpp @48f0f8d: mapa_bitowa 1 = ramka WOLNA, 0 = zajeta /
       niedostepna; indeks bajtu n >> 3, bit 1 << (n & 7); pokrycie 4 GiB = 131072 B; mapa_dostepnosci 1 = ramka
       zarzadzana). Zasob zachowany = KAZDA jego ramka zarzadzana i zajeta, w domenie alokatora; bit 0 sam w sobie NIE
       ustala wlasnosci (tozsamosc zasobu - deskryptory / rekord / wzorzec). Ramka poza pokryciem, mapa obcieta lub
       nieobecna = brak danych (nigdy retencja). Liczba bitow wolnych == licznik PMM tam, gdzie licznik zmierzono.
  W-3: RIP w oknie audytu (sciezka A) albo ZWERYFIKOWANA sciezka powrotu do kontraktowanego okna (sciezka B): surowe
       rejestry i ograniczony zrzut stosu tej samej obserwacji (tlumaczenie przez aktywny CR3), rozwijanie przez CFI
       (.debug_frame) zatwierdzonego ELF, kazdy adres powrotu sprawdzony jako miejsce wywolania (bajty ELF) wywolujace
       dokladnie funkcje ramki ponizej. Pole 'rip_powrot_do_okna', nazwa funkcji ani skan stosu NIE sa dowodem.

Podkomendy:
  uklad ELF WYJSCIE.json --scenariusz S   uklad bazowy kvm3 + sekcja 'awaryjny' (symbole, przesuniecia DWARF);
                                         diagnostyczny = true; uklad_sha256 przeliczony (UK.kanoniczny).
  kontrakt --tozsamosc K.json --scenariusz S --narzedzia-commit SHA1 --wyjscie KA.json
                                         kontrakt awaryjny wiazacy: tozsamosc v1 (SHA pliku), scenariusz, punkt awarii,
                                         punkty obserwacji, polityke, manifest narzedzi (z wejsciami tego modulu).
  decyduj --katalog SESJA --kontrakt KA.json --tozsamosc K.json --uklad U.json --elf ELF
                                         decyzja z dowodow sesji (dowody.json + pliki), zapis SESJA/decyzja-awaryjna.json
"""
import argparse
import hashlib
import json
import pathlib
import re
import struct
import sys

KAT = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(KAT))

FORMAT_KONTRAKTU = 'bursztyn-kontrakt-awaryjny-6s5a'
FORMAT_DOWODOW = 'bursztyn-dowody-awaryjne-6s5a'
FORMAT_DECYZJI = 'bursztyn-decyzja-awaryjna-6s5a'
POLITYKA = 'POLITYKA_AWARYJNA_6S5A_v2'      # v1: decyzje historyczne (fail-FH1-1, fail-FDMA-1) - nie oceniane ponownie
WERSJA_DOWODOW = 2                          # v2: stos obserwacji (W-3), mapa_dostepnosci (W-2)
WEJSCIA_NARZEDZI = ('awaryjne_6s5a.py', 'sesja_awaryjna_6s5a.py', 'kontrakt_kvm3_6s5a.py', 'uruchom_obciazenie.py',
                    'manifest_narzedzi_kvm3p.py', 'uklad_jadra_kvm3.py', 'migawka_6s5a.py')
MAGIA = 0x31504552504C4146
SLOW = 64
KOD = {'FH1': 1, 'FH4': 4, 'FDMA': 7}
DMA_WYNIK_BRAK_WYCISZENIA = 0xD4A00001
STAN_DMA = {'PUSTY': 0, 'ZYWY': 1, 'ZWOLNIONY': 2, 'ZATRZYMANY': 3, 'NIEROZSTRZYGNIETY': 4, 'ANOMALIA': 5}
VIRTIO_STATUS_FAILED, VIRTIO_STATUS_DRIVER_OK = 0x80, 0x04
DECYZJA_ALIAS_RO, WYNIK_ZATRZYMANA, SKUTEK_ZACHOWANA = 5, 6, 1
KODY_DECYZJI = {'AKCEPTACJA-AWARYJNA': 0, 'ODRZUCONE': 1, 'NIEKOMPLETNE': 2}

# Indeksy rekordu dowodowego - MUSZA odpowiadac enumom w narzedzia/fixtures/diag6s5a_f/diag6s5af_wspolne.h
# (test_awaryjne_6s5a.py porownuje je z naglowkiem).
FH1 = dict(CR3_ODCZYTY=0, CR3_ODCZYT0=1, CR3_ZAPISY=5, CR3_ZAPIS0=6, HHDM_PROBY=10, WSTRZYKNIECIA=11, HHDM_V0=12,
           ST_PML4_0=13, OCZEKIWANY_WSTRZ=14, HHDM_V256=15, ST_PML4_256=16, PUB_WP=17, PUB_STRAZNIK=18, PUB_GOTOWOSC=19,
           PUB_HHDM_PMM=20, ZGLOS_GOTOWOSC=21, WOLNE_PRZY_WSTRZ=22, ODMOWY_PRZY_WSTRZ=23, ZATRZYMANE_PRZY_WSTRZ=24,
           DIRECT_MAP_PRZY_WSTRZ=25, VMM_GOTOWY_PRZY_WSTRZ=26, PA_PML4=27, HHDM_WYNIK=28)
FH4 = dict(ETAP=0, PA=1, ZIARNO=2, WYNIK=3, SKUTEK=4, PROBY_WLASCICIELA=5, TRAFIENIA=6, WEJSCIA_PA=7, WOLNE_PRZED=8,
           WOLNE_PO=9, ODMOWY_PRZED=10, ODMOWY_PO=11, ZATRZYMANE_PRZED=12, ZATRZYMANE_PO=13, DECYZJA_PO=14,
           BLEDNA_PO=15, WZORZEC_OK=16, KONTROLNE=17, KOLIZJE=18, KONTROLNE_ZWOLNIONE=19, WOLNE_PO_KONTROLI=20,
           BILANS_ZWOLNIONE=21, BILANS_ZACHOWANE=22, TERMINALNY=23, RAMKA_WOLNA_PO=24, SANITYZACJE_PA=25)
FD = dict(ETAP=0, DEV=1, BDF=2, STATUS_PRZED=3, RNG_PA=4, RNG_STRONY=5, RNG_STAN_PRZED=6, VQ_PA=7, VQ_STRONY=8,
          VQ_STAN_PRZED=9, ZADANIA_RESETU=10, ODCZYTY_MASKOWANE=11, WYNIK_RESETU=12, HAS_ERROR_PO=13, INITIALIZED_PO=14,
          WYNIK_ZWOLNIJ=15, TERMINALNY_PO=16, ZATRZYMANYCH_PO=17, PARK0_PA=18, PARK0_STAN=19, PARK0_WYNIK=20,
          WEJSCIA_ZAKRESOW=21, BEZ_WYCISZENIA_PRZED=22, BEZ_WYCISZENIA_PO=23, PRZYDZIAL_PO_TERMINALNYM=24,
          WOLNE_PRZED=25, WOLNE_PO=26, DMA_AKTYWNE_PO=27, RNG_STAN_PO=28, VQ_STAN_PO=29, RNG_PA_PO=30, VQ=31,
          STATUS_OSTATNI_ZAPIS=32, ZAPISY_STATUSU=33, SANITYZACJE_ZAKRESOW=34)
FH4_KONTROLNE = 64
FH1_MASKA = 0x200

# ------------------------------------------------------------------------------------------------ scenariusze
# punkty obserwacji (kolejnosc wiazaca), oczekiwany punkt awarii, symbole czytane w kazdej obserwacji (nazwa -> wzorzec nm)
AN = r'(.+::)?'
SCENARIUSZE = {
    'FH1': {
        'punkty': ['FH1-STOP-1', 'FH1-STOP-2'],
        'punkt_awarii': 'InicjalizujVMM etap 7 (OpsInicjalizacjiVmm::hhdm_czytelny) -> Etap::HHDM_NIEDOSTEPNY (11), '
                        'przywrocenie CR3, zatrzymaj_start_pamieci',
        'symbole': {'g_diag6s5af_dowod': 'g_diag6s5af_dowod', 'vmm_zainicjalizowany': AN + 'vmm_zainicjalizowany',
                    'direct_map_aktywny': AN + 'direct_map_aktywny', 'bazowe_pml4_jadra': AN + 'bazowe_pml4_jadra',
                    'globalne_pml4': 'globalne_pml4', 'g_odmowy_sanityzacji': AN + 'g_odmowy_sanityzacji',
                    'g_zatrzymane_ramki': AN + 'g_zatrzymane_ramki', 'pmm_zainicjalizowany': AN + 'pmm_zainicjalizowany'},
    },
    'FH4': {
        'punkty': ['FH4-K0-przed', 'FH4-K1-po-odmowie', 'FH4-K2-koniec'],
        'punkt_awarii': 'PmmZwolnijRamke -> decyzja_sanityzacji = ALIAS_TYLKO_DO_ODCZYTU (5) -> '
                        'ZATRZYMANA_BEZ_SANITYZACJI (6) dla jednej dedykowanej ramki',
        'symbole': {'g_diag6s5af_dowod': 'g_diag6s5af_dowod', 'g_diag6s5af_pa': 'g_diag6s5af_pa',
                    'g_odmowy_sanityzacji': AN + 'g_odmowy_sanityzacji', 'g_zatrzymane_ramki': AN + 'g_zatrzymane_ramki',
                    'g_ostatnia_decyzja': AN + 'g_ostatnia_decyzja', 'g_ostatnia_bledna_pa': AN + 'g_ostatnia_bledna_pa',
                    'mapa_bitowa': AN + 'mapa_bitowa', 'mapa_dostepnosci': AN + 'mapa_dostepnosci',
                    'direct_map_aktywny': AN + 'direct_map_aktywny'},
    },
    'FDMA': {
        'punkty': ['FDMA-K0-przed', 'FDMA-K1-po-resecie', 'FDMA-K2-koniec'],
        'punkt_awarii': 'virtio_rng_reset: zadanie resetu (status 0) bez obserwowanego potwierdzenia -> kwarantanna; '
                        'virtio_dma_zwolnij -> dma_zatrzymaj_bez_wyciszenia (DMA_WYNIK_BRAK_WYCISZENIA) + parkowanie',
        'symbole': {'g_diag6s5af_dowod': 'g_diag6s5af_dowod', 'g_diag6s5af_urzadzenie': 'g_diag6s5af_urzadzenie',
                    'g_diag6s5af_zakres_pa': 'g_diag6s5af_zakres_pa', 'g_diag6s5af_zakres_n': 'g_diag6s5af_zakres_n',
                    'g_virtio_devices': AN + 'g_virtio_devices', 'g_virtio_device_count': AN + 'g_virtio_device_count',
                    'g_virtio_rng': AN + 'g_virtio_rng', 'g_dma_bez_wyciszenia': AN + 'g_dma_bez_wyciszenia',
                    'mapa_bitowa': AN + 'mapa_bitowa', 'mapa_dostepnosci': AN + 'mapa_dostepnosci'},
        'wyrazenia': {'vd_rozmiar': 'sizeof(VirtioPciDevice)', 'dma_rozmiar': 'sizeof(DmaBuffer)',
                      'rng_rozmiar': 'sizeof(VirtioRngDriver)', 'vq_rozmiar': 'sizeof(VirtQueue)',
                      'rng_dev': '(long)&((VirtioRngDriver*)0)->dev', 'rng_vq': '(long)&((VirtioRngDriver*)0)->vq',
                      'rng_dma': '(long)&((VirtioRngDriver*)0)->dma',
                      'rng_initialized': '(long)&((VirtioRngDriver*)0)->initialized',
                      'rng_has_error': '(long)&((VirtioRngDriver*)0)->has_error',
                      'vq_dma': '(long)&((VirtQueue*)0)->dma',
                      'vd_bus': '(long)&((VirtioPciDevice*)0)->bus', 'vd_slot': '(long)&((VirtioPciDevice*)0)->slot',
                      'vd_func': '(long)&((VirtioPciDevice*)0)->func',
                      'vd_dma_moze_byc_aktywne': '(long)&((VirtioPciDevice*)0)->dma_moze_byc_aktywne',
                      'vd_dma_terminalny': '(long)&((VirtioPciDevice*)0)->dma_terminalny',
                      'vd_dma_zatrzymanych': '(long)&((VirtioPciDevice*)0)->dma_zatrzymanych',
                      'vd_dma_zatrzymane': '(long)&((VirtioPciDevice*)0)->dma_zatrzymane',
                      'vd_dma_zatrzymane_maks': 'sizeof(((VirtioPciDevice*)0)->dma_zatrzymane)/sizeof(DmaBuffer)',
                      'dma_physical_address': '(long)&((DmaBuffer*)0)->physical_address',
                      'dma_page_count': '(long)&((DmaBuffer*)0)->page_count', 'dma_stan': '(long)&((DmaBuffer*)0)->stan',
                      'dma_wynik': '(long)&((DmaBuffer*)0)->wynik', 'dma_wlasciciel': '(long)&((DmaBuffer*)0)->wlasciciel'},
    },
}
FUNKCJE = {'diag6s5a_okno_audytu': r'diag6s5a_okno_audytu', 'zatrzymaj_start_pamieci': r'zatrzymaj_start_pamieci\(.*\)'}


def sha256_bajtow(b):
    return hashlib.sha256(b).hexdigest()


def sha256_pliku(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def sha256_json(o):
    return hashlib.sha256((json.dumps(o, sort_keys=True, ensure_ascii=True) + '\n').encode()).hexdigest()


# ------------------------------------------------------------------------------------------------ uklad
PETLA_FAIL_STOP = b'\xfa\xf4\xeb\xfc'   # cli; hlt; jmp -4 (zatrzymaj_start_pamieci: while (true) asm("cli; hlt"))


def bajty_va(elf_bajty, va, n):
    """Bajty obrazu pod adresem wirtualnym (PT_LOAD ELF64 LE); None poza segmentami z plikiem."""
    b = elf_bajty
    if b[:4] != b'\x7fELF' or b[4] != 2:
        return None
    phoff, = struct.unpack_from('<Q', b, 0x20)
    phentsize, phnum = struct.unpack_from('<HH', b, 0x36)
    for i in range(phnum):
        typ, _, off, vaddr, _, filesz = struct.unpack_from('<IIQQQQ', b, phoff + i * phentsize)
        if typ == 1 and vaddr <= va and va + n <= vaddr + filesz:
            return b[off + va - vaddr: off + va - vaddr + n]
    return None


def petla_fail_stop(elf_bajty, poczatek, koniec):
    """RIP po HLT jedynej petli fail-stop w [poczatek, koniec) (funkcja wbudowana w start_jadra); None gdy != 1."""
    kod = bajty_va(elf_bajty, poczatek, koniec - poczatek)
    if kod is None:
        return None
    traf = [i for i in range(len(kod) - 3) if kod[i:i + 4] == PETLA_FAIL_STOP]
    return poczatek + traf[0] + 2 if len(traf) == 1 else None


def zbuduj_uklad(elf, scen):   # pragma: no cover - gdb / nm na rzeczywistym ELF (bramka budowy)
    import uklad_jadra_kvm3 as UK
    u = UK.zbuduj(elf, False)
    s = SCENARIUSZE[scen]
    sym, rozm, braki = UK.symbole(elf, s['symbole'])
    fs, fr, fb = UK.symbole(elf, FUNKCJE)
    w, err = UK.gdb(elf, s.get('wyrazenia', {}), {}) if s.get('wyrazenia') else ({}, '')
    braki += [f'DWARF: brak {k}' for k in s.get('wyrazenia', {}) if k not in w]
    u['awaryjny'] = {'scenariusz': scen, 'kod': KOD[scen], 'symbole': {k: hex(v) for k, v in sym.items()},
                     'rozmiary': {k: rozm[k] for k in sym}, 'funkcje': {k: [hex(fs[k]), hex(fs[k] + fr[k])] for k in fs},
                     'funkcje_braki': fb, 'pola': w}
    if scen == 'FH1':
        # zatrzymaj_start_pamieci jest static i moze byc wbudowana w start_jadra: wiazacy adres RIP po HLT z obrazu ELF
        if 'zatrzymaj_start_pamieci' in fs:
            zakres = (fs['zatrzymaj_start_pamieci'], fs['zatrzymaj_start_pamieci'] + fr['zatrzymaj_start_pamieci'])
        else:
            ss, sr, _ = UK.symbole(elf, {'start_jadra': r'start_jadra\(.*\)'})
            zakres = (ss['start_jadra'], ss['start_jadra'] + sr['start_jadra']) if 'start_jadra' in ss else None
        rip = petla_fail_stop(pathlib.Path(elf).read_bytes(), *zakres) if zakres else None
        if rip is None:
            braki.append('FH1: petla fail-stop (cli; hlt; jmp) nie jest jednoznaczna w funkcji zatrzymania')
        else:
            u['awaryjny']['rip_fail_stop'] = hex(rip)
            u['awaryjny']['rip_fail_stop_zrodlo'] = 'zatrzymaj_start_pamieci' if 'zatrzymaj_start_pamieci' in fs else \
                'start_jadra (zatrzymaj_start_pamieci wbudowana)'
    u['braki'] = list(u.get('braki') or []) + [f'awaryjny: {x}' for x in braki]
    u['diagnostyczny'] = True
    if err:
        u['gdb_stderr_awaryjny'] = err[-2000:]
    u['uklad_sha256'] = UK.kanoniczny(u)
    return u


# ------------------------------------------------------------------------------------------------ kontrakt
def kontrakt_awaryjny(tozsamosc_sciezka, scen, narzedzia_commit, manifest):
    import migawka_6s5a as M
    k, b = M.wczytaj_kontrakt_tozsamosci(tozsamosc_sciezka)
    if b:
        raise ValueError(f'kontrakt tozsamosci: {b}')
    if k.get('rodzaj_artefaktu') != 'diagnostyczny':
        raise ValueError('artefakt sciezki awaryjnej musi byc diagnostyczny')
    if k.get('punkty') != SCENARIUSZE[scen]['punkty']:
        raise ValueError(f'punkty tozsamosci {k.get("punkty")} != punkty scenariusza {SCENARIUSZE[scen]["punkty"]}')
    if not re.fullmatch(r'[0-9a-f]{40}', narzedzia_commit or ''):
        raise ValueError('narzedzia_commit: 40 hex')
    return {'format': FORMAT_KONTRAKTU, 'wersja': 1, 'polityka': POLITYKA, 'scenariusz': scen, 'kod_scenariusza': KOD[scen],
            'oczekiwany_punkt_awarii': SCENARIUSZE[scen]['punkt_awarii'], 'punkty': SCENARIUSZE[scen]['punkty'],
            'sesja': k['sesja'], 'tozsamosc_sha256': sha256_pliku(tozsamosc_sciezka),
            'narzedzia_commit': narzedzia_commit, 'narzedzia': manifest}


def bledy_kontraktu_awaryjnego(ka):
    b = []
    if not isinstance(ka, dict) or ka.get('format') != FORMAT_KONTRAKTU or ka.get('wersja') != 1:
        return ['kontrakt awaryjny: format / wersja']
    if ka.get('polityka') != POLITYKA:
        b.append('kontrakt awaryjny: polityka')
    s = ka.get('scenariusz')
    if s not in SCENARIUSZE or ka.get('kod_scenariusza') != KOD.get(s):
        return b + ['kontrakt awaryjny: scenariusz']
    if ka.get('punkty') != SCENARIUSZE[s]['punkty'] or ka.get('oczekiwany_punkt_awarii') != SCENARIUSZE[s]['punkt_awarii']:
        b.append('kontrakt awaryjny: punkty / punkt awarii != definicja scenariusza')
    if not re.fullmatch(r'[0-9a-f]{64}', str(ka.get('tozsamosc_sha256'))):
        b.append('kontrakt awaryjny: tozsamosc_sha256')
    n = ka.get('narzedzia')
    if not isinstance(n, dict) or n.get('format') != 'bursztyn-manifest-narzedzi-kvm3p' or not n.get('pliki'):
        b.append('kontrakt awaryjny: manifest narzedzi')
    return b


# ------------------------------------------------------------------------------------------------ dowody
class Dowody:
    """Wczytanie dossier sesji z weryfikacja skrotow plikow. Bledy kompletnosci zbierane (nie wyjatki)."""
    def __init__(self, kat):
        self.kat = pathlib.Path(kat)
        self.braki, self.d, self.com1 = [], None, None
        p = self.kat / 'dowody.json'
        try:
            self.d = json.loads(p.read_text())
        except (OSError, ValueError) as e:
            self.braki.append(f'dowody.json: {e}')
            return
        if not isinstance(self.d, dict) or self.d.get('format') != FORMAT_DOWODOW or self.d.get('wersja') != WERSJA_DOWODOW:
            self.braki.append('dowody.json: format / wersja')
            self.d = None
            return
        c = self.d.get('com1') or {}
        self.com1 = self.plik(c, 'com1')
        if self.com1 is not None:
            self.com1 = self.com1.decode('utf-8', 'replace')

    def plik(self, opis, nazwa):
        if not isinstance(opis, dict) or not isinstance(opis.get('plik'), str) or not opis['plik'] or \
                opis['plik'].startswith('/') or '..' in pathlib.PurePosixPath(opis['plik']).parts:
            self.braki.append(f'{nazwa}: brak opisu pliku')
            return None
        p = self.kat / opis['plik']
        try:
            b = p.read_bytes()
        except OSError as e:
            self.braki.append(f'{nazwa}: {e}')
            return None
        if sha256_bajtow(b) != opis.get('sha256') or len(b) != opis.get('dlugosc'):
            self.braki.append(f'{nazwa}: skrot / dlugosc pliku != dossier (dowod zmieniony lub uszkodzony)')
            return None
        return b


def u64(b, off=0):
    return struct.unpack_from('<Q', b, off)[0]


def rekord(b, scen, oc, punkt):
    """Rekord dowodowy z bajtow symbolu g_diag6s5af_dowod -> lista 64 slow albo None.
    Brak / uszkodzenie = NIEKOMPLETNE; rekord innego scenariusza = ODRZUCONE (dowod niezgodny)."""
    if b is None or len(b) < 8 * (4 + SLOW):
        oc.wymagaj(None, f'{punkt}: rekord dowodowy (brak / za krotki)')
        return None
    if u64(b, 0) != MAGIA or u64(b, 8) != 1 or u64(b, 24) != SLOW:
        oc.wymagaj(False, f'{punkt}: rekord dowodowy - magia / wersja / rozmiar', brak=True)
        return None
    if u64(b, 16) != KOD[scen]:
        oc.wymagaj(False, f'{punkt}: rekord dowodowy scenariusza {u64(b, 16)} != {KOD[scen]} (artefakt innego scenariusza)')
        return None
    return [u64(b, 32 + 8 * i) for i in range(SLOW)]


class Ocena:
    def __init__(self):
        self.odrzucenia, self.braki, self.spelnione = [], [], []

    def wymagaj(self, warunek, opis, brak=False):
        """warunek None = brak danych (NIEKOMPLETNE); False = sprzecznosc (ODRZUCONE, albo NIEKOMPLETNE gdy brak=True)."""
        if warunek is None:
            self.braki.append(f'brak danych: {opis}')
        elif not warunek:
            (self.braki if brak else self.odrzucenia).append(opis)
        else:
            self.spelnione.append(opis)

    def decyzja(self):
        if self.odrzucenia:
            return 'ODRZUCONE'
        if self.braki or not self.spelnione:
            return 'NIEKOMPLETNE'
        return 'AKCEPTACJA-AWARYJNA'


RE_LINIA_PUNKTU = re.compile(r'^\[6S5A-F\] PUNKT (\S+) (STAN|OKNO|KONIEC-OKNA)\b')


def linie(com1):
    return [l.rstrip('\r') for l in com1.split('\n')]


def indeks_linii(ls, wzorzec, od=0):
    r = re.compile(wzorzec)
    for i in range(od, len(ls)):
        if r.search(ls[i]):
            return i
    return None


def sekwencja(oc, ls, wzorce, opis):
    """Znaczniki w zadanej kolejnosci (kazdy po poprzednim). Brak = NIEKOMPLETNE (nigdy akceptacja)."""
    poz, wyn = 0, []
    for w in wzorce:
        i = indeks_linii(ls, w, poz)
        if i is None:
            oc.wymagaj(None, f'{opis}: znacznik {w!r} (w kolejnosci)')
            return None
        wyn.append(i)
        poz = i + 1
    oc.wymagaj(True, f'{opis}: {len(wzorce)} znacznikow w kolejnosci')
    return wyn


ZAKAZANE_WSPOLNE = (r'\[6S5A-F\] SCENARIUSZ BLAD', r'\[6S5A-KVM\]', r'\[6S5A-R')   # inny scenariusz / kampania V6


def wspolne(oc, ka, toz, dw, uklad, elf_sha):
    """Tozsamosc i wiazanie: scenariusz, sesja, kontrakt, artefakty, uklad. Zwraca liste obserwacji albo None."""
    d = dw.d
    oc.wymagaj(not bledy_kontraktu_awaryjnego(ka), f'kontrakt awaryjny poprawny {bledy_kontraktu_awaryjnego(ka)}')
    s = ka.get('scenariusz')
    oc.wymagaj(d.get('scenariusz') == s, f'scenariusz dowodow {d.get("scenariusz")!r} == kontrakt {s!r}')
    oc.wymagaj(d.get('sesja') == ka.get('sesja') == toz.get('sesja'), 'sesja: dowody == kontrakt awaryjny == tozsamosc')
    art = d.get('artefakty') or {}
    for n in ('commit', 'rodzaj_artefaktu', 'instrumentacja_sha256', 'elf_sha256', 'stripped_sha256', 'iso_sha256',
              'efi_sha256', 'uklad_sha256', 'adapter_sha256'):
        oc.wymagaj(art.get(n) == toz.get(n) if n in art else None, f'artefakty.{n} == tozsamosc')
    oc.wymagaj(art.get('kontrakt_awaryjny_sha256') == sha256_json(ka) if 'kontrakt_awaryjny_sha256' in art else None,
               'dowody zwiazane z tym kontraktem awaryjnym')
    oc.wymagaj(art.get('narzedzia_manifest_sha256') == sha256_json(ka.get('narzedzia')) and
               art.get('narzedzia_commit') == ka.get('narzedzia_commit'), 'narzedzia sesji == manifest kontraktu')
    oc.wymagaj(uklad.get('uklad_sha256') == toz.get('uklad_sha256') and uklad.get('elf_sha256') == toz.get('elf_sha256'),
               'uklad == tozsamosc (uklad_sha256, elf_sha256)')
    oc.wymagaj(elf_sha == toz.get('elf_sha256'), 'ELF podany do decyzji == tozsamosc')
    aw = uklad.get('awaryjny') or {}
    oc.wymagaj(aw.get('scenariusz') == s and aw.get('kod') == KOD.get(s) if aw else None, 'uklad awaryjny tego scenariusza')
    obs = d.get('obserwacje')
    if not isinstance(obs, list):
        oc.wymagaj(None, 'lista obserwacji')
        return None
    nazwy = [o.get('punkt') for o in obs if isinstance(o, dict)]
    oc.wymagaj(nazwy == ka.get('punkty'), f'obserwacje {nazwy} == punkty kontraktu (kolejnosc, komplet)', brak=True)
    for o in obs:
        oc.wymagaj(o.get('status') == 'PRZECHWYCONY', f'obserwacja {o.get("punkt")}: przechwycona kompletnie', brak=True)
        oc.wymagaj(o.get('vm_nieruchoma') is True, f'obserwacja {o.get("punkt")}: VM nieruchoma w trakcie odczytu', brak=True)
    if dw.com1 is not None:
        for z in ZAKAZANE_WSPOLNE:
            oc.wymagaj(re.search(z, dw.com1) is None, f'COM1 bez {z!r} (porazka nieoczekiwana / inny artefakt)')
    return obs if nazwy == ka.get('punkty') else None


def pamiec(dw, o, nazwa, uklad, n=None):
    """Bajty symbolu z obserwacji (plik + skrot); dlugosc = rozmiar symbolu z ukladu (albo n)."""
    opis = (o.get('pamiec') or {}).get(nazwa)
    if opis is None:
        return None
    b = dw.plik(opis, f'{o.get("punkt")}/{nazwa}')
    if b is None:
        return None
    oczek = n if n is not None else (uklad.get('awaryjny') or {}).get('rozmiary', {}).get(nazwa)
    if oczek is not None and len(b) != oczek:
        dw.braki.append(f'{o.get("punkt")}/{nazwa}: dlugosc {len(b)} != rozmiar symbolu {oczek}')
        return None
    return b


def rejestry(oc, o):
    r = o.get('rejestry') or {}
    try:
        return {k: int(r[k], 16) for k in ('RIP', 'RFL', 'CS', 'CR3')}
    except (KeyError, TypeError, ValueError):
        oc.wymagaj(None, f'{o.get("punkt")}: rejestry RIP/RFL/CS/CR3')
        return None


def w_funkcji(uklad, nazwa, rip):
    f = ((uklad.get('awaryjny') or {}).get('funkcje') or {}).get(nazwa)
    if not f:
        return None
    return int(f[0], 16) <= rip < int(f[1], 16)


# ------------------------------------------------------------------------------------------------ F-H1
def ocen_fh1(oc, dw, obs, uklad, ktx=None):
    ls = linie(dw.com1) if dw.com1 is not None else None
    if ls is None:
        oc.wymagaj(None, 'COM1')
        return
    hx = r'0x([0-9A-F]{16})'
    i = sekwencja(oc, ls, [r'^\[6S5A-F\] FH1 WSTRZYKNIECIE etap=7 cr3_poprzedni=' + hx + ' cr3_nowy=' + hx +
                           ' oczekiwany_pml4_0=' + hx + '$',
                           r'^\[VMM\] KRYTYCZNY BLAD INICJALIZACJI PAMIECI: etap=0x000000000000000B '
                           r'kod=0x0000000000000000 szczegol=' + hx + '$',
                           r'^\[VMM\] HHDM nieczytelny w aktywnym CR3$',
                           r'^\[KERNEL-PANIC\] Start zatrzymany: VMM nie opublikowal gotowosci'], 'F-H1 COM1')
    if i is None:
        return
    m = re.search(r'cr3_poprzedni=' + hx + ' cr3_nowy=' + hx + ' oczekiwany_pml4_0=' + hx, ls[i[0]])
    cr3_p, cr3_n, ocz = (int(x, 16) for x in m.groups())
    szczegol = int(re.search(r'szczegol=' + hx, ls[i[1]])[1], 16)
    oc.wymagaj(szczegol == cr3_n, 'szczegol porazki == PA nowego PML4 (ta sama proba CR3)')
    oc.wymagaj(cr3_p != cr3_n, 'CR3 poprzedni != nowy (CR3 faktycznie zmieniany)')
    oc.wymagaj(all(l.strip() == '' for l in ls[i[3] + 1:]), 'brak jakiegokolwiek wyjscia COM1 po fail-stop (brak kontynuacji)')
    for z in (r'\[VMM\] przestrzen jadra', r'System operacyjny gotowy', r'\[6S5A-F\] PUNKT', r'\[PAMIEC\] ramki zatrzymane'):
        oc.wymagaj(re.search(z, dw.com1) is None, f'COM1 bez {z!r} (brak publikacji / kontynuacji)')
    poprzednie = None
    for o in obs:
        r = rejestry(oc, o)
        rek = rekord(pamiec(dw, o, 'g_diag6s5af_dowod', uklad), 'FH1', oc, o['punkt'])
        if r is None or rek is None:
            return
        p = o['punkt']
        oc.wymagaj(not r['RFL'] >> 9 & 1, f'{p}: IF = 0')
        oc.wymagaj(r['CS'] & 3 == 0, f'{p}: CPL = 0')
        oc.wymagaj(r['CR3'] & 0x000FFFFFFFFFF000 == cr3_p, f'{p}: CR3 == poprzedni (przywrocony), nie nowy')
        insn = pamiec(dw, o, 'instrukcje_rip', uklad, n=4)
        oc.wymagaj(None if insn is None else insn[0:2] == b'\xfa\xf4',
                   f'{p}: instrukcje przed RIP = cli; hlt (petla fail-stop)')
        rfs = (uklad.get('awaryjny') or {}).get('rip_fail_stop')
        oc.wymagaj(None if rfs is None else r['RIP'] == int(rfs, 16),
                   f'{p}: RIP == petla fail-stop zatrzymaj_start_pamieci z ukladu ELF ({rfs})')
        oc.wymagaj(o.get('com1_bajty') == o.get('com1_bajty_po') == len(dw.com1.encode()) if dw.com1 is not None else None,
                   f'{p}: COM1 bez zmian w trakcie i po obserwacji')
        # Rekord (twierdzenia jadra) == dokladna sekwencja szablonu
        oc.wymagaj(rek[FH1['CR3_ODCZYTY']] == 2 and rek[FH1['CR3_ODCZYT0']] == cr3_p and rek[FH1['CR3_ODCZYT0'] + 1] == cr3_n,
                   f'{p}: odczyty CR3 = [poprzedni, nowy]')
        oc.wymagaj(rek[FH1['CR3_ZAPISY']] == 2 and rek[FH1['CR3_ZAPIS0']] == cr3_n and rek[FH1['CR3_ZAPIS0'] + 1] == cr3_p,
                   f'{p}: zapisy CR3 = [nowy, poprzedni] (przywrocenie ostatnie)')
        oc.wymagaj(rek[FH1['HHDM_PROBY']] == 1 and rek[FH1['WSTRZYKNIECIA']] == 1 and rek[FH1['HHDM_WYNIK']] == 0,
                   f'{p}: jedna walidacja etapu 7, jedno wstrzykniecie, wynik falsz')
        oc.wymagaj(rek[FH1['HHDM_V0']] == rek[FH1['ST_PML4_0']] and rek[FH1['OCZEKIWANY_WSTRZ']] ==
                   rek[FH1['ST_PML4_0']] ^ FH1_MASKA and ocz == rek[FH1['OCZEKIWANY_WSTRZ']] and
                   rek[FH1['HHDM_V256']] == rek[FH1['ST_PML4_256']],
                   f'{p}: odczyt HHDM rzeczywisty i zgodny z oknem; znieksztalcone tylko oczekiwanie (bit 9)')
        oc.wymagaj(rek[FH1['PA_PML4']] == cr3_n, f'{p}: PA PML4 rekordu == cr3_nowy')
        oc.wymagaj(all(rek[FH1[k]] == 0 for k in ('PUB_WP', 'PUB_STRAZNIK', 'PUB_GOTOWOSC', 'PUB_HHDM_PMM', 'ZGLOS_GOTOWOSC')),
                   f'{p}: zero publikacji (WP, straznik, gotowosc, HHDM PMM, zgloszenie)')
        oc.wymagaj(rek[FH1['DIRECT_MAP_PRZY_WSTRZ']] == 0 and rek[FH1['VMM_GOTOWY_PRZY_WSTRZ']] == 0,
                   f'{p}: w chwili porazki HHDM i VMM nieopublikowane')
        # Stan niezalezny (pamiec jadra przez przywrocony CR3)
        for n, dl in (('vmm_zainicjalizowany', 1), ('direct_map_aktywny', 1), ('bazowe_pml4_jadra', 8), ('globalne_pml4', 8)):
            b = pamiec(dw, o, n, uklad)
            oc.wymagaj(None if b is None else int.from_bytes(b[:dl], 'little') == 0, f'{p}: {n} == 0 (nieopublikowane)')
        for n, k in (('g_odmowy_sanityzacji', 'ODMOWY_PRZY_WSTRZ'), ('g_zatrzymane_ramki', 'ZATRZYMANE_PRZY_WSTRZ')):
            b = pamiec(dw, o, n, uklad)
            oc.wymagaj(None if b is None else u64(b) == rek[FH1[k]],
                       f'{p}: {n} == wartosc w chwili porazki (brak sanityzacji / zwolnien po porazce)')
        stan = (r['RIP'], r['CR3'], tuple(rek))
        if poprzednie is not None:
            oc.wymagaj(stan == poprzednie, f'{p}: stan identyczny z poprzednia obserwacja (brak postepu)')
        poprzednie = stan
    oc.wymagaj(len(obs) == 2 and (obs[1].get('czas_s') or 0) - (obs[0].get('czas_s') or 0) >= 5.0,
               'dwie obserwacje odlegle o >= 5 s', brak=True)


# ------------------------------------------------------------------------------------------------ F-H4
def wzor(ziarno, pa, i):
    return ((ziarno ^ (pa + 8 * i)) * 0x9E3779B97F4A7C15) & 0xFFFFFFFFFFFFFFFF


# ------------------------------------------------------------------------------------------------ W-2: bitmapa PMM
# Semantyka PRODUKCYJNA (jadro/mm/pmm.cpp @48f0f8d, zweryfikowana wyrocznia testy/wyrocznia_pmm_6s5a_host.cpp):
#   mapa_bitowa[n >> 3] & (1 << (n & 7)): 1 = ramka wolna, 0 = zajeta / niedostepna;
#   mapa_dostepnosci (ten sam uklad): 1 = ramka MEMORY_AVAILABLE zarzadzana przez alokator, 0 = nigdy w puli;
#   ustaw_ramke_wolna wymaga dostepnosci => wolne ⊆ dostepne; pmm_pobierz_wolne_ramki() = popcount(mapa_bitowa).
MAPA_BAJTY = 0x20000                         # ROZMIAR_MAPY_BITOWEJ = 4 GiB / 4 KiB / 8
STRONA = 0x1000
# Domena alokatora zasobu (pmm.cpp): ZaalokujRamke - ramki [1, MAX_RAMEK_ALOKOWALNYCH) (ramka 0 stale zarezerwowana);
# ZaalokujCiagleRamki (dma_allocate) - od GRANICA_NISKIEJ_PAMIECI 1 MiB; limit MAKS_ADRES_ALOKOWALNY 1 GiB.
DOMENA_ZASOBU = {'FH4': (0x1000, 0x40000000), 'FDMA': (0x100000, 0x40000000)}
MAKS_STRON_ZASOBU = 64


def bit_mapy(mapa, n):
    return mapa[n >> 3] >> (n & 7) & 1


def mapy_pmm(mapa, dost):
    """Obie mapy obecne i PELNE (pokrycie 4 GiB). Obciecie / brak = brak danych."""
    return isinstance(mapa, (bytes, bytearray)) and isinstance(dost, (bytes, bytearray)) and \
        len(mapa) == len(dost) == MAPA_BAJTY


def stan_ramki(mapa, dost, pa):
    """'WOLNA' | 'ZAJETA' (zarzadzana, nie wolna) | 'NIEDOSTEPNA' (spoza puli / zarezerwowana) | 'NIESPOJNA'
    (wolna, a niedostepna - sprzeczne z pmm.cpp); None: brak map, obciecie, PA niewyrownana lub poza pokryciem."""
    if not mapy_pmm(mapa, dost) or not isinstance(pa, int) or pa < 0 or pa & (STRONA - 1) or pa >> 12 >= MAPA_BAJTY * 8:
        return None
    n = pa >> 12
    w, d = bit_mapy(mapa, n), bit_mapy(dost, n)
    return ('WOLNA' if d else 'NIESPOJNA') if w else ('ZAJETA' if d else 'NIEDOSTEPNA')


def zasob_zachowany(mapa, dost, pa, strony, domena):
    """Warunek KONIECZNY retencji zasobu [pa, pa + strony * 4 KiB): kazda ramka ZAJETA i w domenie alokatora.
    True; False (sprzecznosc: ramka wolna = zwolniona, niedostepna / zarezerwowana przedstawiona jako zasob, niespojna,
    PA niewyrownana, liczba stron spoza [1, MAKS], zasob poza domena alokatora); None (brak / obciecie map, PA poza
    pokryciem bitmapy, brak liczby stron). Bit 0 NIE ustala wlasnosci: tozsamosc zasobu sprawdzaja deskryptory."""
    if not mapy_pmm(mapa, dost) or not isinstance(pa, int) or not isinstance(strony, int) or pa < 0:
        return None
    if pa & (STRONA - 1) or not 1 <= strony <= MAKS_STRON_ZASOBU:
        return False
    if (pa + strony * STRONA - 1) >> 12 >= MAPA_BAJTY * 8:
        return None
    if not (domena[0] <= pa and pa + strony * STRONA <= domena[1]):
        return False
    return all(stan_ramki(mapa, dost, pa + STRONA * j) == 'ZAJETA' for j in range(strony))


def mapy_spojne(mapa, dost):
    """Pelne mapy i niezmiennik pmm.cpp wolne ⊆ dostepne. None: brak / obciecie."""
    if not mapy_pmm(mapa, dost):
        return None
    return (int.from_bytes(mapa, 'little') & ~int.from_bytes(dost, 'little')) == 0


def wolne_w_mapie(mapa):
    """popcount(mapa_bitowa) = definicja pmm_pobierz_wolne_ramki() (pmm.cpp). None: brak / obciecie."""
    return int.from_bytes(mapa, 'little').bit_count() if isinstance(mapa, (bytes, bytearray)) and \
        len(mapa) == MAPA_BAJTY else None


# ------------------------------------------------------------------------------------------------ W-3: ELF / CFI
class BladElf(Exception):
    pass


class Elf:
    """Minimalny, scisly czytnik ELF64 LE x86-64: sekcje, .symtab, bajty pod VA. Niejednoznacznosc = brak danych."""
    def __init__(self, b):
        if not isinstance(b, (bytes, bytearray)) or b[:4] != b'\x7fELF' or len(b) < 64 or b[4] != 2 or b[5] != 1 or \
                struct.unpack_from('<H', b, 18)[0] != 62:
            raise BladElf('nie jest ELF64 LE x86-64')
        self.b = bytes(b)
        shoff, = struct.unpack_from('<Q', b, 0x28)
        shentsize, shnum, shstrndx = struct.unpack_from('<HHH', b, 0x3A)
        if shentsize != 64 or not shnum or shstrndx >= shnum or shoff + shnum * 64 > len(b):
            raise BladElf('naglowki sekcji')
        sek = [struct.unpack_from('<IIQQQQIIQQ', b, shoff + i * 64) for i in range(shnum)]
        so = sek[shstrndx][4]
        nazwa = lambda o: b[so + o:b.index(b'\0', so + o)].decode('latin-1')   # noqa: E731
        self.sekcje = {}
        for s in sek:
            n = nazwa(s[0])
            if n in self.sekcje:
                raise BladElf(f'sekcja {n} powtorzona')
            self.sekcje[n] = s
        self.symbole = []
        st, ss = self.sekcje.get('.symtab'), self.sekcje.get('.strtab')
        if st and ss:
            for i in range(st[5] // 24):
                nm, info, _, _, wart, rozm = struct.unpack_from('<IBBHQQ', b, st[4] + 24 * i)
                n = b[ss[4] + nm:b.index(b'\0', ss[4] + nm)].decode('latin-1')
                self.symbole.append((n, info & 0xF, wart, rozm))

    def sekcja(self, n):
        s = self.sekcje.get(n)
        if s is None or s[1] == 8 or s[4] + s[5] > len(self.b):   # SHT_NOBITS
            return None
        return self.b[s[4]:s[4] + s[5]]

    def funkcja(self, va):
        """(start, koniec) JEDNOZNACZNEJ funkcji (STT_FUNC, rozmiar > 0) zawierajacej va; aliasy tego samego zakresu =
        jedna funkcja; zakresy rozne / brak = None."""
        z = {(w, w + r) for _, t, w, r in self.symbole if t == 2 and r and w <= va < w + r}
        return z.pop() if len(z) == 1 else None

    def obiekt(self, n):
        w = {x for m, _, x, _ in self.symbole if m == n}
        return w.pop() if len(w) == 1 else None

    def bajty(self, va, n):
        return bajty_va(self.b, va, n)


def _uleb(b, i):
    w = s = 0
    while True:
        x = b[i]
        i += 1
        w |= (x & 0x7F) << s
        s += 7
        if not x & 0x80:
            return w, i


def _sleb(b, i):
    w = s = 0
    while True:
        x = b[i]
        i += 1
        w |= (x & 0x7F) << s
        s += 7
        if not x & 0x80:
            return (w - (1 << s) if x & 0x40 else w), i


class BrakCfi(Exception):
    pass


def _cie(df, off):
    dl, = struct.unpack_from('<I', df, off)
    if dl == 0xFFFFFFFF:
        raise BrakCfi('DWARF 64-bit nieobslugiwany')
    if struct.unpack_from('<I', df, off + 4)[0] != 0xFFFFFFFF:
        raise BrakCfi('wskaznik CIE nie wskazuje CIE')
    i, k = off + 8, off + 4 + dl
    wersja = df[i]
    i += 1
    j = df.index(b'\0', i)
    if df[i:j]:
        raise BrakCfi('augmentacja CIE nieobslugiwana')
    i = j + 1
    if wersja >= 4:
        i += 2
    caf, i = _uleb(df, i)
    daf, i = _sleb(df, i)
    if wersja == 1:
        ra, i = df[i], i + 1
    else:
        ra, i = _uleb(df, i)
    return caf, daf, ra, df[i:k]


def cfi_wiersz(df, pc):
    """Regula CFA i reguly rejestrow (DWARF .debug_frame) dla pc: (rej_cfa, przes_cfa, {rej: przesuniecie_od_CFA}).
    Wyjatek BrakCfi: brak / wiele FDE, operacje nieobslugiwane (wyrazenia, register), format 64-bit."""
    if df is None:
        raise BrakCfi('brak .debug_frame')
    fde, off = [], 0
    while off + 8 <= len(df):
        dl, = struct.unpack_from('<I', df, off)
        if dl == 0xFFFFFFFF:
            raise BrakCfi('DWARF 64-bit nieobslugiwany')
        if dl == 0:
            off += 4
            continue
        cid, = struct.unpack_from('<I', df, off + 4)
        if cid != 0xFFFFFFFF:
            pocz, zakr = struct.unpack_from('<QQ', df, off + 8)
            if pocz <= pc < pocz + zakr:
                fde.append((cid, pocz, df[off + 24:off + 4 + dl]))
        off += 4 + dl
    if len(fde) != 1:
        raise BrakCfi(f'FDE dla {pc:#x}: {len(fde)}')
    cid, pocz, instr_fde = fde[0]
    caf, daf, ra, instr_cie = _cie(df, cid)
    stan = {'cfa': None, 'r': {}}
    poczatkowe, stos_stanow = None, []

    def wykonaj(ins, loc, granica):
        i = 0
        while i < len(ins):
            op = ins[i]
            i += 1
            hi, lo = op & 0xC0, op & 0x3F
            if hi == 0x40:
                loc += lo * caf
            elif hi == 0x80:
                v, i = _uleb(ins, i)
                stan['r'][lo] = v * daf
            elif hi == 0xC0:
                stan['r'].pop(lo, None)
                if poczatkowe and lo in poczatkowe['r']:
                    stan['r'][lo] = poczatkowe['r'][lo]
            elif op == 0x00:
                continue
            elif op == 0x01:
                loc, = struct.unpack_from('<Q', ins, i)
                i += 8
            elif op in (0x02, 0x03, 0x04):
                n = {2: 1, 3: 2, 4: 4}[op]
                loc += int.from_bytes(ins[i:i + n], 'little') * caf
                i += n
            elif op in (0x05, 0x11):
                r, i = _uleb(ins, i)
                v, i = (_uleb if op == 0x05 else _sleb)(ins, i)
                stan['r'][r] = v * daf
            elif op == 0x06:
                r, i = _uleb(ins, i)
                stan['r'].pop(r, None)
                if poczatkowe and r in poczatkowe['r']:
                    stan['r'][r] = poczatkowe['r'][r]
            elif op in (0x07, 0x08):
                r, i = _uleb(ins, i)
                if op == 0x07:
                    raise BrakCfi('DW_CFA_undefined')
                stan['r'].pop(r, None)
            elif op == 0x0A:
                stos_stanow.append(copy_stan(stan))
            elif op == 0x0B:
                if not stos_stanow:
                    raise BrakCfi('restore_state bez remember_state')
                s = stos_stanow.pop()
                stan['cfa'], stan['r'] = s['cfa'], s['r']
            elif op in (0x0C, 0x12):
                r, i = _uleb(ins, i)
                v, i = (_uleb if op == 0x0C else _sleb)(ins, i)
                stan['cfa'] = (r, v if op == 0x0C else v * daf)
            elif op == 0x0D:
                r, i = _uleb(ins, i)
                if stan['cfa'] is None:
                    raise BrakCfi('def_cfa_register bez CFA')
                stan['cfa'] = (r, stan['cfa'][1])
            elif op in (0x0E, 0x13):
                v, i = (_uleb if op == 0x0E else _sleb)(ins, i)
                if stan['cfa'] is None:
                    raise BrakCfi('def_cfa_offset bez CFA')
                stan['cfa'] = (stan['cfa'][0], v if op == 0x0E else v * daf)
            elif op == 0x2E:
                _, i = _uleb(ins, i)
            else:
                raise BrakCfi(f'operacja CFA {op:#x} nieobslugiwana')
            if granica is not None and loc > granica:
                return loc, True
        return loc, False

    def copy_stan(s):
        return {'cfa': s['cfa'], 'r': dict(s['r'])}
    try:
        wykonaj(instr_cie, pocz, None)
        poczatkowe = copy_stan(stan)
        # Wiersz dla pc: instrukcje stosowane, dopoki lokalizacja nie przekroczy pc (przesuniecie > pc konczy wiersz).
        loc, i = pocz, 0
        ins = instr_fde
        while i < len(ins):
            # pojedyncza instrukcja: zmiana lokalizacji poza pc konczy wiersz PRZED jej skutkami
            op = ins[i]
            hi = op & 0xC0
            if hi == 0x40 or op in (0x01, 0x02, 0x03, 0x04):
                if hi == 0x40:
                    nowa, dl = loc + (op & 0x3F) * caf, 1
                elif op == 0x01:
                    nowa, dl = struct.unpack_from('<Q', ins, i + 1)[0], 9
                else:
                    n = {2: 1, 3: 2, 4: 4}[op]
                    nowa, dl = loc + int.from_bytes(ins[i + 1:i + 1 + n], 'little') * caf, 1 + n
                if nowa > pc:
                    break
                loc, i = nowa, i + dl
                continue
            j = _dlugosc_op(ins, i)
            wykonaj(ins[i:j], loc, None)
            i = j
    except (IndexError, struct.error, ValueError) as e:
        raise BrakCfi(f'CFI uszkodzone ({type(e).__name__})') from None
    if stan['cfa'] is None or ra != 16:
        raise BrakCfi('brak reguly CFA / kolumna RA != 16')
    return stan['cfa'][0], stan['cfa'][1], stan['r']


def _dlugosc_op(ins, i):
    """Koniec jednej instrukcji CFA (bez zmiany lokalizacji) zaczynajacej sie od i."""
    op = ins[i]
    i += 1
    hi = op & 0xC0
    if hi == 0x80:
        return _uleb(ins, i)[1]
    if hi == 0xC0 or op in (0x00, 0x0A, 0x0B):
        return i
    if op in (0x05, 0x0C):
        return _uleb(ins, _uleb(ins, i)[1])[1]
    if op in (0x11, 0x12):
        return _sleb(ins, _uleb(ins, i)[1])[1]
    if op in (0x06, 0x07, 0x08, 0x0D, 0x0E, 0x2E):
        return _uleb(ins, i)[1]
    if op == 0x13:
        return _sleb(ins, i)[1]
    raise BrakCfi(f'operacja CFA {op:#x} nieobslugiwana')


# Rejestry: nazwy QEMU -> numery DWARF x86-64; zachowywane przez wolanego (SysV): rbx, rbp, r12-r15.
REJ_DWARF = {'RAX': 0, 'RDX': 1, 'RCX': 2, 'RBX': 3, 'RSI': 4, 'RDI': 5, 'RBP': 6, 'RSP': 7, 'R8': 8, 'R9': 9, 'R10': 10,
             'R11': 11, 'R12': 12, 'R13': 13, 'R14': 14, 'R15': 15, 'RIP': 16}
ZACHOWYWANE = (3, 6, 12, 13, 14, 15)
X86_DO_DWARF = (0, 2, 1, 3, 7, 6, 4, 5, 8, 9, 10, 11, 12, 13, 14, 15)
MAKS_GLEBOKOSC = 3
MAKS_STOSU = 4096
RE_REJ = re.compile(r'\b(RAX|RBX|RCX|RDX|RSI|RDI|RBP|RSP|R8|R9|R10|R11|R12|R13|R14|R15|RIP|CR3) ?=([0-9a-fA-F]{16})\b')


def rejestry_ogolne(surowe):
    """Scisle: kazdy rejestr ogolny, RIP i CR3 dokladnie raz (16 cyfr hex) w surowym 'info registers'. None: inaczej."""
    if not isinstance(surowe, str):
        return None
    z = {}
    for m in RE_REJ.finditer(surowe):
        if m[1] in z:
            return None
        z[m[1]] = int(m[2], 16)
    return z if len(z) == len(REJ_DWARF) + 1 else None


def cele_wywolania(elf, ra, rej):
    """Wszystkie dekodowania instrukcji wywolania konczacej sie dokladnie przed ra -> lista celow (None = cel nieznany).
    call rel32 (e8); call *%reg (ff d0+r, opcjonalnie REX 40-4f); dla rejestru: wartosc znana po rozwinieciu
    (zachowywany przez wolanego) albo bezposrednio poprzedzajace 'movabs $imm64, %reg' (48/49 b8+r). call *%rsp nie jest
    kodem kompilatora (cel = stos) i nie jest kandydatem."""
    b = elf.bajty(ra - 13, 13)
    if b is None:
        return []
    cele = []
    if b[8] == 0xE8:
        cele.append(('rel32', (ra + struct.unpack_from('<i', b, 9)[0]) & 0xFFFFFFFFFFFFFFFF))
    if b[11] == 0xFF and 0xD0 <= b[12] <= 0xD7:
        warianty = [(0, 11)]
        if 0x40 <= b[10] <= 0x4F:
            warianty.append(((b[10] & 1) << 3, 10))
        for rex_b, start in warianty:
            x86 = rex_b | (b[12] & 7)
            if x86 == 4:
                continue
            d = X86_DO_DWARF[x86]
            cel = rej.get(d) if d in ZACHOWYWANE else None
            mb = b[start - 10:start]
            if start >= 10 and mb[0] == (0x49 if x86 >= 8 else 0x48) and mb[1] == 0xB8 + (x86 & 7):
                imm, = struct.unpack_from('<Q', mb, 2)
                if cel is not None and cel != imm:
                    cel = -1   # sprzecznosc wartosci rejestru z poprzedzajacym movabs
                else:
                    cel = imm
            cele.append((f'call *r{x86}', cel))
    return cele


def sciezka_powrotu(elf, okno, rej, stos, stos_va):
    """Rozwiniecie z (RIP, RSP) do kontraktowanego okna [okno). -> (True | False | None, opis, krawedzie).
    True: kazda krawedz zweryfikowana (CFI ELF, adres powrotu ze stosu tej obserwacji, miejsce wywolania w bajtach ELF
    wywolujace DOKLADNIE funkcje ramki ponizej), ostatni adres powrotu w funkcji okna. False: sprzecznosc (miejsce
    wywolania wywoluje inna funkcje; zweryfikowany lancuch MAKS_GLEBOKOSC krawedzi nie dochodzi do okna). None: brak /
    niejednoznacznosc (brak CFI, CFA nie od RSP, adres poza przechwyconym stosem, brak instrukcji wywolania, cel
    nieustalony) - nigdy akceptacja."""
    df = elf.sekcja('.debug_frame')
    pc, sp = rej['RIP'], rej['RSP']
    regs = {REJ_DWARF[n]: rej[n] for n in REJ_DWARF if n in rej}
    kraw = []

    def czytaj(a):
        o = a - stos_va
        return struct.unpack_from('<Q', stos, o)[0] if 0 <= o and o + 8 <= len(stos) and a % 8 == 0 else None
    for gl in range(MAKS_GLEBOKOSC + 1):
        if okno[0] <= pc < okno[1]:
            return True, ('RIP w oknie' if gl == 0 else f'zweryfikowana sciezka powrotu do okna ({gl} krawedzi)'), kraw
        if gl == MAKS_GLEBOKOSC:
            return False, f'zweryfikowany lancuch {gl} krawedzi nie prowadzi do okna audytu', kraw
        f = elf.funkcja(pc)
        if f is None:
            return None, f'{pc:#x}: brak jednoznacznej funkcji ELF', kraw
        try:
            reg_cfa, przes, reguly = cfi_wiersz(df, pc)
        except BrakCfi as e:
            return None, f'{pc:#x}: CFI {e}', kraw
        if reg_cfa != 7:
            return None, f'{pc:#x}: CFA wzgledem rejestru {reg_cfa} (nieobslugiwane)', kraw
        cfa = sp + przes
        if reguly.get(16) != -8:
            return None, f'{pc:#x}: regula adresu powrotu != CFA-8', kraw
        ra = czytaj(cfa - 8)
        if ra is None:
            return None, f'{pc:#x}: adres powrotu (CFA-8 = {cfa - 8:#x}) poza przechwyconym stosem', kraw
        nowe = {7: cfa}
        for d in ZACHOWYWANE:
            if d in reguly:
                nowe[d] = czytaj(cfa + reguly[d])
            else:
                nowe[d] = regs.get(d)
        cele = cele_wywolania(elf, ra, nowe)
        if not cele:
            return None, f'{pc:#x}: {ra:#x} nie jest zweryfikowanym adresem powrotu (brak instrukcji wywolania)', kraw
        if any(c is None for _, c in cele):
            return None, f'{ra:#x}: cel wywolania nieustalony {[(k, c) for k, c in cele]}', kraw
        if not all(c == f[0] for _, c in cele):
            return False, (f'{ra:#x}: miejsce wywolania wywoluje {[hex(c) for _, c in cele]}, a nie funkcje '
                           f'{f[0]:#x} zawierajaca {pc:#x}'), kraw
        g = elf.funkcja(ra - 1)
        if g is None or not g[0] <= ra - 2 < g[1]:
            return None, f'{ra:#x}: miejsce wywolania poza jednoznaczna funkcja', kraw
        kraw.append({'pc': hex(pc), 'funkcja': [hex(f[0]), hex(f[1])], 'cfa': hex(cfa), 'adres_powrotu': hex(ra),
                     'wywolanie': [k for k, _ in cele], 'wywolujacy': [hex(g[0]), hex(g[1])]})
        pc, sp, regs = ra, cfa, nowe
    return None, 'nieosiagalne', kraw


def ocen_stos(o, r, elf, okno, sesja):
    """Sciezka B dla obserwacji o (rejestry r). -> (True | False | None, opis). Dowod stosu MUSI byc zwiazany z ta sama
    obserwacja, sesja i rejestrami; stos w granicach stosu jadra z ELF; tlumaczenie przez aktywny CR3 udokumentowane."""
    s = o.get('stos')
    if not isinstance(s, dict):
        return None, 'brak dowodu stosu (sciezka B wymaga zrzutu stosu tej obserwacji)'
    if elf is None:
        return None, 'brak ELF do weryfikacji sciezki powrotu'
    surowe = o.get('rejestry_surowe')
    rg = rejestry_ogolne(surowe)
    if rg is None:
        return None, 'surowe rejestry ogolne nieczytelne / niejednoznaczne'
    if (rg['RIP'], rg['CR3']) != (r['RIP'], r['CR3']) or rg['RSP'] != r.get('RSP', rg['RSP']):
        return False, 'surowe rejestry != rejestry obserwacji'
    if s.get('punkt') != o.get('punkt') or s.get('numer') != o.get('numer') or s.get('sesja') != sesja or \
            s.get('rejestry_sha256') != sha256_bajtow(surowe.encode('utf-8')):
        return False, 'dowod stosu z innej obserwacji / sesji / innych rejestrow'
    try:
        va, cr3 = int(s['va'], 16), int(s['cr3'], 16)
    except (KeyError, TypeError, ValueError):
        return None, 'dowod stosu: va / cr3'
    if cr3 != rg['CR3']:
        return False, f'stos czytany przez CR3 {cr3:#x} != CR3 obserwacji {rg["CR3"]:#x}'
    if va != rg['RSP']:
        return False, f'stos od {va:#x} != RSP {rg["RSP"]:#x}'
    if va % 8:
        return None, f'RSP {va:#x} niewyrownany do 8'
    stos = s.get('_bajty')
    if not isinstance(stos, (bytes, bytearray)) or not 8 <= len(stos) <= MAKS_STOSU:
        return None, 'stos nieczytelny / obciety / ponad limit'
    dol, gora = elf.obiekt('stack_bottom'), elf.obiekt('stack_top')
    if dol is None or gora is None or not 0 < gora - dol <= 0x100000:
        return None, 'granice stosu jadra (stack_bottom / stack_top) niejednoznaczne w ELF'
    if not (dol <= va and va + len(stos) <= gora):
        return None, f'stos [{va:#x}, {va + len(stos):#x}) poza stosem jadra [{dol:#x}, {gora:#x})'
    strony = s.get('strony')
    ocz = list(range(va & ~0xFFF, va + len(stos), STRONA))
    try:
        ok = isinstance(strony, list) and [int(x['va'], 16) for x in strony] == ocz and all(
            int(x['pa'], 16) and not int(x['pa'], 16) & 0xFFF and int(x['pa'], 16) < 1 << 52 for x in strony)
    except (KeyError, TypeError, ValueError):
        ok = False
    if not ok:
        return None, 'tlumaczenie stron stosu (aktywny CR3) niekompletne / niepoprawne'
    fo = elf.funkcja(okno[0])
    if fo != okno:
        return None, f'okno z ukladu {[hex(x) for x in okno]} != funkcja ELF {fo}'
    w, opis, kraw = sciezka_powrotu(elf, okno, rg, bytes(stos), va)
    o['_krawedzie'] = kraw
    return w, opis


def w_oknie(oc, dw, o, r, uklad, ktx):
    """IF = 0, CPL = 0 oraz: A) RIP w kontraktowanym oknie audytu, albo B) zweryfikowana sciezka powrotu do okna
    (ocen_stos). Pole 'rip_powrot_do_okna' jest IGNOROWANE (twierdzenie nie jest dowodem)."""
    p = o['punkt']
    oc.wymagaj(not r['RFL'] >> 9 & 1 and r['CS'] & 3 == 0, f'{p}: IF = 0, CPL = 0')
    opis_w = f'{p}: RIP w oknie audytu albo zweryfikowana sciezka powrotu do okna (CFI ELF + stos obserwacji)'
    f = ((uklad.get('awaryjny') or {}).get('funkcje') or {}).get('diag6s5a_okno_audytu')
    if not f:
        oc.wymagaj(None, opis_w + ' - brak okna w ukladzie')
        return
    okno = (int(f[0], 16), int(f[1], 16))
    if okno[0] <= r['RIP'] < okno[1]:
        oc.wymagaj(True, opis_w)
        return
    s = o.get('stos')
    if isinstance(s, dict):
        o = dict(o, stos=dict(s, _bajty=dw.plik(s, f'{p}/stos')))
    w, opis = ocen_stos(o, r, ktx.get('elf'), okno, ktx.get('sesja'))
    oc.wymagaj(w, f'{opis_w} - {opis}' if w is not True else opis_w)


def ocen_fh4(oc, dw, obs, uklad, ktx):
    if dw.com1 is None:
        oc.wymagaj(None, 'COM1')
        return
    ls = linie(dw.com1)
    hx = r'0x([0-9a-f]{16})'
    i = sekwencja(oc, ls, [r'^\[6S5A-F\] FH4 RAMKA pa=' + hx + ' ziarno=' + hx + '$',
                           r'^\[6S5A-F\] PUNKT FH4-K0-przed OKNO ms=\d+$',
                           r'^\[6S5A-F\] FH4 ZWOLNIENIE pa=' + hx + r' wynik=6 skutek=1 terminalny=1$',
                           r'^\[6S5A-F\] PUNKT FH4-K1-po-odmowie OKNO ms=\d+$',
                           r'^\[6S5A-F\] FH4 KONTROLA przydzialy=64 kolizje=0 zwolnione=64$',
                           r'^\[6S5A-F\] PUNKT FH4-K2-koniec OKNO ms=\d+$', r'\[6S5A-F\] SCENARIUSZ ZAKONCZONY'],
                  'F-H4 COM1')
    if i is None:
        return
    pa_l = int(re.search(r'pa=' + hx, ls[i[0]])[1], 16)
    ziarno_l = int(re.search(r'ziarno=' + hx, ls[i[0]])[1], 16)
    oc.wymagaj(int(re.search(r'pa=' + hx, ls[i[2]])[1], 16) == pa_l, 'F-H4: zwolnienie dotyczy tej samej ramki')
    oc.wymagaj(len(re.findall(r'FH4 ZWOLNIENIE', dw.com1)) == 1, 'F-H4: dokladnie jedno zwolnienie wlasciciela (brak ponowien)')
    for z in (r'\[KERNEL-PANIC\]', r'KRYTYCZNY BLAD', r'PANIC'):
        oc.wymagaj(re.search(z, dw.com1) is None, f'COM1 bez {z!r} (porazka nieoczekiwana)')
    st = {}
    for o in obs:
        r = rejestry(oc, o)
        rek = rekord(pamiec(dw, o, 'g_diag6s5af_dowod', uklad), 'FH4', oc, o['punkt'])
        if r is None or rek is None:
            return
        w_oknie(oc, dw, o, r, uklad, ktx)
        p = o['punkt']
        mapa, dost = pamiec(dw, o, 'mapa_bitowa', uklad), pamiec(dw, o, 'mapa_dostepnosci', uklad)
        ramka = pamiec(dw, o, 'ramka', uklad, n=4096)
        odm, zat = (pamiec(dw, o, n, uklad) for n in ('g_odmowy_sanityzacji', 'g_zatrzymane_ramki'))
        st[p] = {'rek': rek, 'zajeta': zasob_zachowany(mapa, dost, pa_l, 1, DOMENA_ZASOBU['FH4']),
                 'wolne_bity': wolne_w_mapie(mapa) if mapy_pmm(mapa, dost) else None,
                 'odmowy': u64(odm) if odm else None,
                 'zatrzymane': u64(zat) if zat else None,
                 'wzorzec': None if ramka is None else all(u64(ramka, 8 * j) == wzor(ziarno_l, pa_l, j) for j in range(512))}
        oc.wymagaj(rek[FH4['PA']] == pa_l and rek[FH4['ZIARNO']] == ziarno_l, f'{p}: rekord PA/ziarno == COM1')
        oc.wymagaj(mapy_spojne(mapa, dost), f'{p}: mapy PMM pelne (4 GiB) i spojne (wolne ⊆ dostepne, niezaleznie)')
        oc.wymagaj(st[p]['zajeta'], f'{p}: ramka zarzadzana i zajeta w PMM, w domenie alokatora (niezaleznie; warunek '
                                    f'konieczny retencji - wlasnosc z rekordu i wzorca)')
        oc.wymagaj(st[p]['wzorzec'], f'{p}: zawartosc ramki == wzorzec (brak zapisu sanityzacji, brak ponownego uzycia)')
    k0, k1, k2 = (st.get(p) for p in SCENARIUSZE['FH4']['punkty'])
    if not (k0 and k1 and k2):
        return
    r0, r1, r2 = k0['rek'], k1['rek'], k2['rek']
    # Liczniki PMM zmierzone przez jadro sasiadujaco z oknem (nakladka: WOLNE_PRZED po oknie K0, przed zwolnieniem;
    # WOLNE_PO przed oknem K1). WOLNE_PO_KONTROLI poprzedza 3 s oczekiwania - nie jest pomiarem chwili K2 (nie uzywany).
    oc.wymagaj(None if k0['wolne_bity'] is None else k0['wolne_bity'] == r1[FH4['WOLNE_PRZED']],
               'K0: bity wolne bitmapy == licznik PMM WOLNE_PRZED (niezaleznie)')
    oc.wymagaj(None if k1['wolne_bity'] is None else k1['wolne_bity'] == r1[FH4['WOLNE_PO']],
               'K1: bity wolne bitmapy == licznik PMM WOLNE_PO (niezaleznie)')
    oc.wymagaj(r0[FH4['TRAFIENIA']] == 0 and r0[FH4['WEJSCIA_PA']] == 0, 'K0: przed zwolnieniem zero trafien i wejsc PMM')
    oc.wymagaj(r1[FH4['WYNIK']] == WYNIK_ZATRZYMANA and r1[FH4['SKUTEK']] == SKUTEK_ZACHOWANA and r1[FH4['TERMINALNY']] == 1,
               'K1: wynik 6 ZATRZYMANA_BEZ_SANITYZACJI -> ZACHOWANA, rekord terminalny')
    oc.wymagaj(r1[FH4['BILANS_ZWOLNIONE']] == 0 and r1[FH4['BILANS_ZACHOWANE']] == 1,
               'K1: bilans wlasciciela 0 zwolnionych / 1 zachowana (porazka nie liczona jako sukces)')
    oc.wymagaj(r1[FH4['DECYZJA_PO']] == DECYZJA_ALIAS_RO and r1[FH4['BLEDNA_PO']] == pa_l,
               'K1: decyzja ALIAS_TYLKO_DO_ODCZYTU dla tej ramki')
    oc.wymagaj(r1[FH4['PROBY_WLASCICIELA']] == 1 and r1[FH4['TRAFIENIA']] == 1 and r1[FH4['WEJSCIA_PA']] == 1 and
               r1[FH4['SANITYZACJE_PA']] == 0, 'K1: jedna proba, jedno trafienie, jedno wejscie PMM, zero sanityzacji')
    oc.wymagaj(r1[FH4['WOLNE_PO']] == r1[FH4['WOLNE_PRZED']] and r1[FH4['RAMKA_WOLNA_PO']] == 0 and r1[FH4['WZORZEC_OK']] == 1,
               'K1: licznik wolnych bez zmian, ramka nie wolna, wzorzec (twierdzenie jadra)')
    oc.wymagaj(None if None in (k0['odmowy'], k1['odmowy'], k0['zatrzymane'], k1['zatrzymane']) else
               k1['odmowy'] == k0['odmowy'] + 1 and k1['zatrzymane'] == k0['zatrzymane'] + 1,
               'K0->K1: g_odmowy_sanityzacji +1, g_zatrzymane_ramki +1 (niezaleznie)')
    oc.wymagaj(r1[FH4['ODMOWY_PO']] == k1['odmowy'] and r1[FH4['ZATRZYMANE_PO']] == k1['zatrzymane'],
               'K1: twierdzenia rekordu == liczniki PMM odczytane niezaleznie')
    oc.wymagaj(None if None in (k1['odmowy'], k2['odmowy']) else
               k2['odmowy'] == k1['odmowy'] and k2['zatrzymane'] == k1['zatrzymane'],
               'K1->K2: liczniki odmow bez zmian (brak ponowien, brak innych odmow)')
    oc.wymagaj(r2[FH4['TRAFIENIA']] == 1 and r2[FH4['WEJSCIA_PA']] == 1 and r2[FH4['PROBY_WLASCICIELA']] == 1 and
               r2[FH4['SANITYZACJE_PA']] == 0, 'K2: brak automatycznego ponowienia (trafienia/wejscia nadal 1)')
    oc.wymagaj(r2[FH4['KONTROLNE']] == FH4_KONTROLNE and r2[FH4['KOLIZJE']] == 0 and
               r2[FH4['KONTROLNE_ZWOLNIONE']] == FH4_KONTROLNE and r2[FH4['ETAP']] == 5,
               'K2: 64 przydzialy kontrolne bez kolizji, zwolnione normalnie, scenariusz zakonczony')


# ------------------------------------------------------------------------------------------------ F-DMA
def ocen_fdma(oc, dw, obs, uklad, ktx):
    if dw.com1 is None:
        oc.wymagaj(None, 'COM1')
        return
    ls = linie(dw.com1)
    hx = r'0x([0-9a-f]{16})'
    i = sekwencja(oc, ls, [r'^\[6S5A-F\] FDMA URZADZENIE bdf=' + hx + ' status=' + hx + ' rng_pa=' + hx + ' vq_pa=' + hx + '$',
                           r'^\[6S5A-F\] PUNKT FDMA-K0-przed OKNO ms=\d+$',
                           r'\[VIRTIO-RNG\] ERROR: device reset timed out',
                           r'\[VIRTIO-RNG\] CRITICAL: DMA buffer quarantined due to unconfirmed device reset',
                           r'^\[6S5A-F\] FDMA RESET wynik=0 zadania=1 maskowane=[1-9]\d* zwolnij=0 terminalny=1 '
                           r'zaparkowane=1 pmm_wejscia=0$',
                           r'^\[6S5A-F\] PUNKT FDMA-K1-po-resecie OKNO ms=\d+$',
                           r'^\[6S5A-F\] PUNKT FDMA-K2-koniec OKNO ms=\d+$', r'\[6S5A-F\] SCENARIUSZ ZAKONCZONY'],
                  'F-DMA COM1')
    if i is None:
        return
    m = re.search(r'bdf=' + hx + ' status=' + hx + ' rng_pa=' + hx + ' vq_pa=' + hx, ls[i[0]])
    bdf, status0, rng_pa, vq_pa = (int(x, 16) for x in m.groups())
    oc.wymagaj(status0 & VIRTIO_STATUS_DRIVER_OK != 0, 'F-DMA: urzadzenie aktywne (DRIVER_OK) przed zadaniem resetu')
    for z in (r'\[KERNEL-PANIC\]', r'KRYTYCZNY BLAD'):
        oc.wymagaj(re.search(z, dw.com1) is None, f'COM1 bez {z!r} (porazka nieoczekiwana)')
    oc.wymagaj(len(re.findall(r'device reset timed out', dw.com1)) == 1, 'F-DMA: dokladnie jedno niepotwierdzone zadanie resetu')
    pola = (uklad.get('awaryjny') or {}).get('pola') or {}
    st = {}
    for o in obs:
        r = rejestry(oc, o)
        rek = rekord(pamiec(dw, o, 'g_diag6s5af_dowod', uklad), 'FDMA', oc, o['punkt'])
        if r is None or rek is None:
            return
        w_oknie(oc, dw, o, r, uklad, ktx)
        p = o['punkt']
        dev_b, rng_b = pamiec(dw, o, 'g_virtio_devices', uklad), pamiec(dw, o, 'g_virtio_rng', uklad)
        vq_b = pamiec(dw, o, 'virtqueue', uklad, n=pola.get('vq_rozmiar'))
        mapa, dost = pamiec(dw, o, 'mapa_bitowa', uklad), pamiec(dw, o, 'mapa_dostepnosci', uklad)
        bez = pamiec(dw, o, 'g_dma_bez_wyciszenia', uklad)
        q = o.get('urzadzenie_qemu')
        stan = {'rek': rek, 'bez': u64(bez) if bez else None, 'qemu': q}
        if dev_b is not None and rng_b is not None and pola:
            dev_va = u64(rng_b, pola['rng_dev'])
            baza = int((uklad['awaryjny']['symbole'] or {}).get('g_virtio_devices', '0x0'), 16)
            idx = (dev_va - baza) // pola['vd_rozmiar'] if dev_va >= baza else -1
            if 0 <= idx < len(dev_b) // pola['vd_rozmiar'] and (dev_va - baza) % pola['vd_rozmiar'] == 0:
                d = dev_b[idx * pola['vd_rozmiar']:(idx + 1) * pola['vd_rozmiar']]
                n = d[pola['vd_dma_zatrzymanych']]
                e = d[pola['vd_dma_zatrzymane']:pola['vd_dma_zatrzymane'] + pola['dma_rozmiar']]
                stan.update(dev_va=dev_va, bdf=d[pola['vd_bus']] << 16 | d[pola['vd_slot']] << 8 | d[pola['vd_func']],
                            aktywne=bool(d[pola['vd_dma_moze_byc_aktywne']]), terminalny=bool(d[pola['vd_dma_terminalny']]),
                            park=n, park0=(u64(e, pola['dma_physical_address']), e[pola['dma_stan']],
                                           struct.unpack_from('<I', e, pola['dma_wynik'])[0]),
                            park0_strony=u64(e, pola['dma_page_count']))
            else:
                oc.wymagaj(False, f'{p}: g_virtio_rng.dev nie wskazuje elementu g_virtio_devices')
            rd = rng_b[pola['rng_dma']:pola['rng_dma'] + pola['dma_rozmiar']]
            stan.update(rng_stan=rd[pola['dma_stan']], rng_pa=u64(rd, pola['dma_physical_address']),
                        rng_strony=u64(rd, pola['dma_page_count']),
                        rng_init=bool(rng_b[pola['rng_initialized']]), rng_err=bool(rng_b[pola['rng_has_error']]),
                        vq_va=u64(rng_b, pola['rng_vq']))
        if vq_b is not None and pola:
            vd = vq_b[pola['vq_dma']:pola['vq_dma'] + pola['dma_rozmiar']]
            stan.update(vq_stan=vd[pola['dma_stan']], vq_pa=u64(vd, pola['dma_physical_address']),
                        vq_strony=u64(vd, pola['dma_page_count']))
        # Zasoby: PA z COM1 (== rekord, warunek nizej); liczba stron NIEZALEZNIE z deskryptorow (K0: g_virtio_rng.dma;
        # po resecie: wpis zaparkowany; kolejka: VirtQueue.dma) i zgodna z rekordem. Bit 0 nie ustala wlasnosci -
        # tozsamosc zaparkowanego / zywego deskryptora sprawdzaja warunki K1 / K2.
        s_rng = stan.get('rng_strony') if p == SCENARIUSZE['FDMA']['punkty'][0] else stan.get('park0_strony')
        s_vq = stan.get('vq_strony')
        if None in (s_rng, s_vq):
            stan['zajete'] = None
        elif s_rng != rek[FD['RNG_STRONY']] or s_vq != rek[FD['VQ_STRONY']]:
            stan['zajete'] = False
        else:
            z = [zasob_zachowany(mapa, dost, a, n, DOMENA_ZASOBU['FDMA']) for a, n in ((rng_pa, s_rng), (vq_pa, s_vq))]
            stan['zajete'] = False if False in z else (None if None in z else True)
        stan['wolne_bity'] = wolne_w_mapie(mapa) if mapy_pmm(mapa, dost) else None
        stan['spojne'] = mapy_spojne(mapa, dost)
        st[p] = stan
        oc.wymagaj(rek[FD['RNG_PA']] == rng_pa and rek[FD['VQ_PA']] == vq_pa and rek[FD['BDF']] == bdf,
                   f'{p}: rekord PA rng/vq i BDF == COM1')
        oc.wymagaj(stan.get('bdf') == bdf if 'bdf' in stan else None, f'{p}: urzadzenie wskazane przez sterownik == BDF')
        oc.wymagaj(stan['spojne'], f'{p}: mapy PMM pelne (4 GiB) i spojne (wolne ⊆ dostepne, niezaleznie)')
        oc.wymagaj(stan['zajete'], f'{p}: wszystkie ramki rng i kolejki zarzadzane i zajete w PMM, w domenie alokatora DMA; '
                                   f'liczba stron z deskryptorow == rekord (niezaleznie; warunek konieczny retencji)')
        oc.wymagaj(isinstance(q, dict) and 'status' in q if q is not None else None,
                   f'{p}: stan urzadzenia po stronie QEMU zarejestrowany (informacyjnie; NIE dowodzi wyciszenia)')
    k0, k1, k2 = (st.get(p) for p in SCENARIUSZE['FDMA']['punkty'])
    if not (k0 and k1 and k2):
        return
    # Liczniki PMM zmierzone przez jadro tuz przed oknami K0 (WOLNE_PRZED) i K1 (WOLNE_PO); dla K2 brak pomiaru licznika.
    oc.wymagaj(None if k0['wolne_bity'] is None else k0['wolne_bity'] == k0['rek'][FD['WOLNE_PRZED']],
               'K0: bity wolne bitmapy == licznik PMM WOLNE_PRZED (niezaleznie)')
    oc.wymagaj(None if k1['wolne_bity'] is None else k1['wolne_bity'] == k1['rek'][FD['WOLNE_PO']],
               'K1: bity wolne bitmapy == licznik PMM WOLNE_PO (niezaleznie)')
    oc.wymagaj(k0.get('aktywne') is True and k0.get('park') == 0 and k0.get('terminalny') is False and
               k0.get('rng_stan') == STAN_DMA['ZYWY'] and k0.get('vq_stan') == STAN_DMA['ZYWY'],
               'K0: urzadzenie z DMA mozliwym, deskryptory ZYWE u wlasciciela, brak parku')
    r1 = k1['rek']
    oc.wymagaj(r1[FD['ZADANIA_RESETU']] == 1 and r1[FD['ODCZYTY_MASKOWANE']] >= 1 and r1[FD['WYNIK_RESETU']] == 0,
               'K1: jedno zadanie resetu, potwierdzenie nieobserwowane, reset nieudany (zadanie != wyciszenie)')
    oc.wymagaj(r1[FD['HAS_ERROR_PO']] == 1 and r1[FD['INITIALIZED_PO']] == 0 and k1.get('rng_err') is True and
               k1.get('rng_init') is False, 'K1: sterownik w kwarantannie (has_error, !initialized) - niezaleznie')
    oc.wymagaj(r1[FD['STATUS_OSTATNI_ZAPIS']] == VIRTIO_STATUS_FAILED, 'K1: urzadzenie oznaczone FAILED przez sterownik')
    oc.wymagaj(k1.get('aktywne') is True, 'K1: dma_moze_byc_aktywne nadal true (brak twierdzenia wyciszenia)')
    oc.wymagaj(r1[FD['WYNIK_ZWOLNIJ']] == 0 and k1.get('terminalny') is True and k1.get('park') == 1,
               'K1: odmowa zwolnienia, urzadzenie terminalne, jeden deskryptor zaparkowany (niezaleznie)')
    oc.wymagaj(k1.get('park0') == (rng_pa, STAN_DMA['ZATRZYMANY'], DMA_WYNIK_BRAK_WYCISZENIA),
               'K1: zaparkowany deskryptor = dokladna PA rng, ZATRZYMANY, BRAK_WYCISZENIA (tozsamosc zachowana)')
    oc.wymagaj(k1.get('rng_stan') == STAN_DMA['PUSTY'] and k1.get('vq_stan') == STAN_DMA['ZYWY'] and k1.get('vq_pa') == vq_pa,
               'K1: bufor rng przeniesiony do parku; kolejka nadal ZYWA u wlasciciela (nie zwolniona)')
    oc.wymagaj(r1[FD['WEJSCIA_ZAKRESOW']] == 0 and r1[FD['SANITYZACJE_ZAKRESOW']] == 0 and
               r1[FD['WOLNE_PO']] == r1[FD['WOLNE_PRZED']], 'K1: zero wejsc PMM i sanityzacji dla zakresow DMA')
    oc.wymagaj(None if None in (k0['bez'], k1['bez']) else k1['bez'] == k0['bez'] + 1 == r1[FD['BEZ_WYCISZENIA_PO']],
               'K0->K1: g_dma_bez_wyciszenia +1 (niezaleznie == rekord)')
    oc.wymagaj(r1[FD['PRZYDZIAL_PO_TERMINALNYM']] == 0, 'K1: przydzial na urzadzeniu terminalnym odrzucony (brak restartu)')
    r2 = k2['rek']
    for k in ('ZADANIA_RESETU', 'WEJSCIA_ZAKRESOW', 'ZAPISY_STATUSU', 'ZATRZYMANYCH_PO', 'SANITYZACJE_ZAKRESOW'):
        oc.wymagaj(r2[FD[k]] == r1[FD[k]], f'K1->K2: {k} bez zmian (brak ponowien / restartu)')
    oc.wymagaj(k2.get('park') == 1 and k2.get('park0') == k1.get('park0') and k2.get('vq_stan') == STAN_DMA['ZYWY'] and
               k2.get('bez') == k1.get('bez'), 'K2: park, kolejka i liczniki bez zmian (niezaleznie)')


OCENY = {'FH1': ocen_fh1, 'FH4': ocen_fh4, 'FDMA': ocen_fdma}


def wynik_decyzji(decyzja, ka, toz, odrzucenia=(), braki=(), spelnione=()):
    """Jedyny konstruktor wyniku decyzji (schemat FORMAT_DECYZJI) - kazda sciezka, takze wczesna (W-1).
    kod == KODY_DECYZJI[decyzja] zawsze. Tozsamosc (scenariusz, sesja) WYLACZNIE z kontraktu awaryjnego poprawnego
    wg bledy_kontraktu_awaryjnego i zgodnego co do sesji z kontraktem tozsamosci; nigdy z dowodow. Inaczej None."""
    zaufany = (isinstance(ka, dict) and not bledy_kontraktu_awaryjnego(ka) and isinstance(toz, dict) and
               ka.get('sesja') is not None and ka.get('sesja') == toz.get('sesja'))
    return {'format': FORMAT_DECYZJI, 'polityka': POLITYKA,
            'scenariusz': ka['scenariusz'] if zaufany else None, 'sesja': ka['sesja'] if zaufany else None,
            'decyzja': decyzja, 'kod': KODY_DECYZJI[decyzja], 'odrzucenia': list(odrzucenia), 'braki': list(braki),
            'spelnione': list(spelnione),
            'uwaga': 'EXPECTED FAILURE IS NOT AUTOMATIC SUCCESS; DEVICE STOP REQUEST IS NOT DMA QUIESCENCE; '
                     'TERMINAL RETENTION IS NOT SUCCESSFUL RELEASE'}


# Bledy struktury dowodow o poprawnym formacie (np. obserwacja nie-slownik, pole zlego typu): brak danych, nie wyjatek.
BLEDY_STRUKTURY = (KeyError, TypeError, AttributeError, ValueError, IndexError, struct.error)


def decyduj(kat, ka, toz, uklad, elf_sha, elf=None):
    """Czysta funkcja decyzji (testowana fikstura). Zwraca slownik decyzji (zawsze schemat wynik_decyzji).
    Dowody brakujace / nieczytelne / znieksztalcone -> NIEKOMPLETNE (kod 2), nigdy wyjatek ani przypadkowy kod 1.
    elf: bajty zatwierdzonego ELF (te same, z ktorych policzono elf_sha) - weryfikacja sciezki powrotu (W-3)."""
    oc = Ocena()
    dw = Dowody(kat)
    if dw.d is None:
        oc.braki += dw.braki
        return wynik_decyzji('NIEKOMPLETNE', ka, toz, braki=oc.braki)
    try:
        obs = wspolne(oc, ka, toz, dw, uklad, elf_sha)
        s = ka.get('scenariusz')
        if obs is not None and s in OCENY:
            try:
                e = Elf(elf) if elf is not None and sha256_bajtow(elf) == elf_sha else None
            except BladElf:
                e = None
            OCENY[s](oc, dw, obs, uklad, {'elf': e, 'sesja': ka.get('sesja')})
        koniec = dw.d.get('koniec') or {}
        oc.wymagaj(koniec.get('powod') == 'ZAKONCZONO-PO-OBSERWACJACH' if koniec else None,
                   'sesja zakonczona przez adapter po komplecie obserwacji (nie timeout / awaria QEMU)', brak=True)
    except BLEDY_STRUKTURY as e:
        oc.braki.append(f'dowody.json: struktura nieprawidlowa ({type(e).__name__}: {e}) - ocena przerwana')
    oc.braki += [b for b in dw.braki if b not in oc.braki]
    return wynik_decyzji(oc.decyzja(), ka, toz, oc.odrzucenia, oc.braki, oc.spelnione)


def main(argv=None):   # pragma: no cover - CLI
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    s = a.add_subparsers(dest='cmd', required=True)
    p = s.add_parser('uklad'); p.add_argument('elf'); p.add_argument('wyjscie'); p.add_argument('--scenariusz', required=True, choices=KOD)
    p = s.add_parser('kontrakt'); p.add_argument('--tozsamosc', required=True); p.add_argument('--scenariusz', required=True, choices=KOD)
    p.add_argument('--narzedzia-commit', required=True); p.add_argument('--wyjscie', required=True)
    p = s.add_parser('decyduj')
    for x in ('--katalog', '--kontrakt', '--tozsamosc', '--uklad', '--elf'):
        p.add_argument(x, required=True)
    o = a.parse_args(argv)
    if o.cmd == 'uklad':
        u = zbuduj_uklad(o.elf, o.scenariusz)
        with open(o.wyjscie, 'x') as f:
            json.dump(u, f, indent=1, sort_keys=True)
            f.write('\n')
        print(json.dumps({'uklad_sha256': u['uklad_sha256'], 'braki': u['braki']}))
        return 1 if u['braki'] else 0
    if o.cmd == 'kontrakt':
        import manifest_narzedzi_kvm3p as MN
        mf = MN.zbuduj(WEJSCIA_NARZEDZI)
        bm = MN.sprawdz(mf)
        if bm:
            print(json.dumps({'blad': bm}))
            return 2
        ka = kontrakt_awaryjny(o.tozsamosc, o.scenariusz, o.narzedzia_commit, mf)
        with open(o.wyjscie, 'x') as f:
            json.dump(ka, f, indent=1, sort_keys=True)
            f.write('\n')
        print(json.dumps({'kontrakt_awaryjny_sha256': sha256_json(ka), 'scenariusz': o.scenariusz}))
        return 0
    import manifest_narzedzi_kvm3p as MN
    import migawka_6s5a as M
    toz, bt = M.wczytaj_kontrakt_tozsamosci(o.tozsamosc)
    ka = json.loads(pathlib.Path(o.kontrakt).read_text())
    kat = pathlib.Path(o.katalog).resolve()
    for p in (o.kontrakt, o.tozsamosc):
        if kat in pathlib.Path(p).resolve().parents:
            bt = (bt or []) + ['kontrakt lezy wewnatrz katalogu sesji (nie jest niezalezny)']
    if toz is None or bt or sha256_pliku(o.tozsamosc) != ka.get('tozsamosc_sha256'):
        w = wynik_decyzji('ODRZUCONE', ka, None, odrzucenia=(bt or []) + ['tozsamosc != kontrakt awaryjny'])
    else:
        bn = MN.sprawdz(ka.get('narzedzia')) + MN.sprawdz_zaladowane(ka.get('narzedzia'))
        elf_b = pathlib.Path(o.elf).read_bytes()     # jeden odczyt: skrot i weryfikacja W-3 z tych samych bajtow
        w = decyduj(kat, ka, toz, json.loads(pathlib.Path(o.uklad).read_text()), sha256_bajtow(elf_b), elf_b)
        if bn:
            w['odrzucenia'] = w.get('odrzucenia', []) + [f'narzedzia: {x}' for x in bn]
            w['decyzja'] = 'ODRZUCONE'
    # Decyzja nieutrwalona (brak katalogu dossier, decyzja juz istnieje - nie nadpisujemy, blad zapisu) nie moze
    # pozostac akceptacja: ODRZUCONE zostaje, inaczej NIEKOMPLETNE. Bez tworzenia katalogu sesji.
    utrwalona = False
    if kat.is_dir():
        try:
            with open(kat / 'decyzja-awaryjna.json', 'x') as f:
                json.dump(dict(w, kod=KODY_DECYZJI[w['decyzja']]), f, indent=1, sort_keys=True)
                f.write('\n')
            utrwalona = True
        except OSError as e:
            w['braki'] = w.get('braki', []) + [f'decyzja-awaryjna.json nie utrwalona: {e}']
    else:
        w['braki'] = w.get('braki', []) + [f'katalog dossier nie istnieje / nie jest katalogiem: {kat}']
    if not utrwalona and w['decyzja'] != 'ODRZUCONE':
        w['decyzja'] = 'NIEKOMPLETNE'
    w['kod'] = KODY_DECYZJI[w['decyzja']]
    w['utrwalona'] = utrwalona
    print(json.dumps({k: w.get(k) for k in ('decyzja', 'kod', 'utrwalona')}))
    return w['kod']


if __name__ == '__main__':   # pragma: no cover
    sys.exit(main())
