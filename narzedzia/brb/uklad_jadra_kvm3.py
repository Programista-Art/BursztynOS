#!/usr/bin/env python3
"""Faza 6-S.5a-AUD-R: uklad struktur jadra dla adaptera KVM-3 i migawki v2 - WYLACZNIE z rzeczywistego artefaktu ELF.

Zrodla: DWARF (gdb -batch: sizeof, offsetof przez `ptype /o`, stale constexpr) i tablica symboli (`nm -C -S`, parser
inspekcja_ist_6s5a.parsuj_nm - nazwy ze spacjami, np. "(anonymous namespace)::shm"). Zadnych adresow ani rozmiarow
wpisanych na stale; zaden symbol nie jest zgadywany (dokladnie jedno dopasowanie, inaczej brak).
Brak dowolnego pola wymaganego => 'braki' niepuste, kod 1 (adapter KVM-3 odmawia uzycia ukladu).
Sekcja 'diag' (bufor zdarzen ramek 6-S.5a-AUD-R) jest wymagana tylko dla artefaktu diagnostycznego (--diagnostyczny).
6-S.5a-KVM3-P: bufor z epokami (diag v3) wykrywany po symbolu diag6s5ar3_uzbroj -> typy Diag6s5aR3*, diag.format = 3,
diag.pojemnosc z DWARF; dla diag v2 (format 1) wynik i tozsamosc ukladu bez zmian.
6-S.5a-KVM3-V4: deskryptor epok + magazyn poza obrazem (diag v4) wykrywany po symbolu diag6s5ar4_uzbroj -> typy
Diag6s5aR4*, diag.format = 4, symbol deskryptora g_diag6s5ar4_deskryptor (db_rozmiar = sizeof deskryptora), rozmiar
magazynu = sizeof('Diag6s5aR4Magazyn') z DWARF, pojemnosc = rozmiar_magazynu / dz_rozmiar, strony = ceil(/4096);
uklady v2/v3 bez zmian.
6-S.5a-KVM3-V6: format 5 (diag v6, symbol diag6s5ar6_uzbroj) -> typy Diag6s5aR6* (uklad deskryptora/rekordu jak v4,
nowa magia/wersja i semantyka rekordow zwolnien z kodem wyniku), symbol g_diag6s5ar6_deskryptor, dodatkowo deskryptor
bufora fikstury g_diag6s5ar6_obraz (Diag6s5aR6Obraz) oraz sekcja 'stan_v6': SUROWE symbole stanu produkcyjnego (adres,
rozmiar z ELF; zadnych interpretacji) i uklad DWARF VirtioGpuDriver / VirtioGpuBacking / VirtioPciDevice / DmaBuffer.
Formaty 1/3/4 i ich 'uklad_sha256' bez zmian (sekcje v6 powstaja wylacznie dla formatu 5).

Uzycie: uklad_jadra_kvm3.py ELF WYJSCIE.json [--diagnostyczny]
Wyjscie zawiera 'uklad_sha256' = SHA-256 kanonicznego JSON ukladu (bez pol diagnostycznych narzedzia) - tozsamosc ukladu
w kontrakcie tozsamosci akceptacji natywnej.
"""
import hashlib
import json
import pathlib
import re
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import inspekcja_ist_6s5a as I  # noqa: E402

WERSJA_UKLADU = 'kvm3-1'
# typ -> {pole: klucz} ; typy z anonimowej przestrzeni nazw w cudzyslowie gdb
TYPY = {
    "'KontraktPamieci::KontraktV1'": {'cr3_rozruchu': 'k_off_cr3_rozruchu', 'liczba_zakresow': 'k_off_liczba', 'zakresy': 'k_off_zakresy'},
    "'KontraktPamieci::Zakres'": {'poczatek': 'z_off_poczatek', 'dlugosc': 'z_off_dlugosc', 'rodzaj': 'z_off_rodzaj',
                                  'czas_zycia': 'z_off_zycie'},
    "'(anonymous namespace)::ShmObiekt'": {'aktywny': 'so_aktywny', 'generacja': 'so_generacja', 'owner_pid': 'so_wlasciciel',
                                           'flagi': 'so_flagi', 'stron': 'so_stron', 'rozmiar': 'so_rozmiar',
                                           'fizyczne': 'so_fizyczne', 'dostep': 'so_dostep', 'mapowania': 'so_mapowania',
                                           'wiadomosci': 'so_wiadomosci'},
    "'(anonymous namespace)::ShmMapowanie'": {'aktywne': 'sm_aktywne', 'handle': 'sm_handle', 'adres': 'sm_adres',
                                              'rozmiar': 'sm_rozmiar', 'obiekt': 'sm_obiekt', 'wycofywane': 'sm_wycofywane',
                                              'stron': 'sm_stron'},
    "'RamkiKodu::Metadane'": {'indeks_regionu': 'rk_off_indeks', 'pa_regionu': 'rk_off_pa_regionu', 'ramki': 'rk_off_ramki',
                              'liczba_regionow': 'rk_off_liczba'},
}
TYPY_DIAG = {"'Diag6s5aRZdarzenie'": {'numer': 'dz_numer', 'pa': 'dz_pa', 'zrodlo': 'dz_zrodlo', 'cr3': 'dz_cr3',
                                      'rodzaj': 'dz_rodzaj', 'poziom': 'dz_poziom'},
             "'Diag6s5aRBufor'": {'magia': 'db_magia', 'wersja': 'db_wersja', 'pojemnosc': 'db_pojemnosc',
                                  'zapisane': 'db_zapisane', 'przepelnienie': 'db_przepelnienie', 'uzbrojony': 'db_uzbrojony',
                                  'zdarzenia': 'db_zdarzenia'}}
# 6-S.5a-KVM3-P: format v3 bufora (epoki) - wykrywany po symbolu diag6s5ar3_uzbroj; uklad v1 (diag v2) bez zmian
POLA_BUFORA_V3 = ('magia', 'wersja', 'pojemnosc', 'epoka', 'punkt_poczatku', 'punkt_konca', 'sekwencja', 'baza_sekwencji',
                  'zapisane', 'odrzucone', 'odrzucone_lacznie', 'epoki_przepelnione', 'maska_przepelnionych', 'nieobserwowane',
                  'stan', 'tryb', 'uzbrojony', 'punkt_nazwa', 'zdarzenia')
TYPY_DIAG3 = {"'Diag6s5aR3Zdarzenie'": dict(TYPY_DIAG["'Diag6s5aRZdarzenie'"]),
              "'Diag6s5aR3Bufor'": {p: 'db_' + p for p in POLA_BUFORA_V3}}
WYRAZENIA_DIAG3 = {'dz_rozmiar': "sizeof('Diag6s5aR3Zdarzenie')", 'db_rozmiar': "sizeof('Diag6s5aR3Bufor')"}
# 6-S.5a-KVM3-V4: deskryptor (staly, w obrazie) + magazyn rekordow (poza obrazem, opis w deskryptorze)
POLA_DESKRYPTORA_V4 = tuple(p for p in POLA_BUFORA_V3 if p != 'zdarzenia') + (
    'stan_alokacji', 'kod_bledu', 'rozmiar_rekordu', 'pa_magazynu', 'magazyn', 'rozmiar_magazynu', 'strony_magazynu')
TYPY_DIAG4 = {"'Diag6s5aR4Zdarzenie'": dict(TYPY_DIAG["'Diag6s5aRZdarzenie'"]),
              "'Diag6s5aR4Deskryptor'": {p: 'db_' + p for p in POLA_DESKRYPTORA_V4}}
WYRAZENIA_DIAG4 = {'dz_rozmiar': "sizeof('Diag6s5aR4Zdarzenie')", 'db_rozmiar': "sizeof('Diag6s5aR4Deskryptor')",
                   'mg_rozmiar': "sizeof('Diag6s5aR4Magazyn')"}
SYMBOLE_DIAG4 = {'g_diag6s5ar4_deskryptor': r'(.+::)?g_diag6s5ar4_deskryptor', 'diag6s5a_okno_audytu': r'diag6s5a_okno_audytu'}
# 6-S.5a-KVM3-V6: format 5 (diag v6)
TYPY_DIAG5 = {"'Diag6s5aR6Zdarzenie'": dict(TYPY_DIAG["'Diag6s5aRZdarzenie'"]),
              "'Diag6s5aR6Deskryptor'": {p: 'db_' + p for p in POLA_DESKRYPTORA_V4 + ('pa_zatrzymane', 'strony_zatrzymane',
                                                                                    'strona_bledu')},
              "'Diag6s5aR6Obraz'": {p: 'ob_' + p for p in ('magia', 'wersja', 'stan_alokacji', 'kod_bledu', 'pa', 'dane',
                                                           'rozmiar', 'strony', 'pa_zatrzymane', 'strony_zatrzymane',
                                                           'strona_bledu')}}
WYRAZENIA_DIAG5 = {'dz_rozmiar': "sizeof('Diag6s5aR6Zdarzenie')", 'db_rozmiar': "sizeof('Diag6s5aR6Deskryptor')",
                   'mg_rozmiar': "sizeof('Diag6s5aR6Magazyn')", 'ob_desk_rozmiar': "sizeof('Diag6s5aR6Obraz')"}
SYMBOLE_DIAG5 = {'g_diag6s5ar6_deskryptor': r'(.+::)?g_diag6s5ar6_deskryptor', 'g_diag6s5ar6_obraz': r'(.+::)?g_diag6s5ar6_obraz',
                 'diag6s5a_okno_audytu': r'diag6s5a_okno_audytu'}
# Surowe dowody stanu produkcyjnego (wylacznie format 5): klucz -> wzorzec nazwy (dokladnie jedno dopasowanie w nm).
AN = r'\(anonymous namespace\)::'
STAN_V6_SYMBOLE = {
    'pmm_zainicjalizowany': AN + 'pmm_zainicjalizowany', 'direct_map_aktywny': AN + 'direct_map_aktywny',
    'g_zatrzymane_ramki': AN + 'g_zatrzymane_ramki', 'g_zatrzymane_przed_hhdm': AN + 'g_zatrzymane_przed_hhdm',
    'g_odmowy_sanityzacji': AN + 'g_odmowy_sanityzacji', 'g_odmowy_straznika': r'(.+::)?g_odmowy_straznika',
    'shm_ramki_zatrzymane': AN + 'shm_ramki_zatrzymane', 'shm_ramki_nierozstrzygniete': AN + 'shm_ramki_nierozstrzygniete',
    'grafika_rekordy': AN + 'rekordy', 'grafika_rozmiary': AN + 'rozmiary',
    'g_stosy_zatrzymane': AN + 'g_stosy_zatrzymane', 'g_stosy_zainicjalizowane': AN + 'g_stosy_zainicjalizowane',
    'g_przestrzenie_zatrzymane': AN + 'g_przestrzenie_zatrzymane', 'g_ramki_procesu_zatrzymane': AN + 'g_ramki_procesu_zatrzymane',
    'g_tablice_przydzielone': AN + 'g_tablice_przydzielone', 'g_tablice_zwolnione': AN + 'g_tablice_zwolnione',
    'g_dma_zatrzymane': AN + 'g_dma_zatrzymane', 'g_dma_anomalie': AN + 'g_dma_anomalie',
    'g_dma_nierozstrzygniete': AN + 'g_dma_nierozstrzygniete', 'g_dma_odmowy_nadpisania': AN + 'g_dma_odmowy_nadpisania',
    'g_dma_odmowy_terminalne': AN + 'g_dma_odmowy_terminalne', 'g_dma_bez_uprawnien': AN + 'g_dma_bez_uprawnien',
    'g_dma_bez_wyciszenia': AN + 'g_dma_bez_wyciszenia',
    'g_virtio_devices': AN + 'g_virtio_devices', 'g_virtio_device_count': AN + 'g_virtio_device_count',
    'g_gpu_drivers': AN + 'g_gpu_drivers', 'xhci_kontrolery': AN + 'kontrolery',
}
POLA_GPU = ('dev', 'controlq', 'cursorq', 'resource_id', 'fb_vaddr', 'fb_pages', 'allocated_frames',
            'cursor_resource_id', 'cursor_vaddr', 'cursor_frames', 'cursor_pages', 'old_resource_id',
            'old_fb_vaddr', 'old_allocated_frames', 'old_fb_pages', 'initialized', 'has_error', 'backing_zatrzymane',
            'backing_zatrzymanych', 'backing_fence_id', 'backing_licznik_zatrzymane', 'backing_licznik_zwolnione',
            'backing_licznik_odmowy')
TYPY_STAN_V6 = {
    'VirtioGpuDriver': {p: 'gpu_' + p for p in POLA_GPU},
    'VirtioGpuBacking': {p: 'gb_' + p for p in ('stan', 'resource_id', 'vaddr', 'frames', 'pages', 'mem_entries', 'nr_entries')},
    'VirtioPciDevice': {p: 'vd_' + p for p in ('dma_moze_byc_aktywne', 'dma_terminalny', 'dma_zatrzymanych', 'dma_zatrzymane')},
    'DmaBuffer': {p: 'dma_' + p for p in ('virtual_address', 'physical_address', 'size', 'page_count', 'stan', 'wynik', 'wlasciciel')},
}
WYRAZENIA_STAN_V6 = {'gpu_rozmiar': 'sizeof(VirtioGpuDriver)', 'gb_rozmiar': 'sizeof(VirtioGpuBacking)',
                     'vd_rozmiar': 'sizeof(VirtioPciDevice)', 'dma_rozmiar': 'sizeof(DmaBuffer)',
                     # pojedyncze osadzone struktury: `ptype /o` rozwija je (nazwa pola dopiero w linii zamykajacej) -
                     # przesuniecie z wyrazenia (tablice struktur nie sa rozwijane i pozostaja w parserze ptype)
                     'gpu_cmd_dma': '(long)&((VirtioGpuDriver*)0)->cmd_dma',
                     'gpu_cursor_cmd_dma': '(long)&((VirtioGpuDriver*)0)->cursor_cmd_dma'}
WYRAZENIA = {
    'proces_rozmiar': 'sizeof(proces_t)',
    'off_stan': '(long)&((proces_t*)0)->stan',
    'off_przestrzen': '(long)&((proces_t*)0)->przestrzen_adresowa',
    'off_cr3': '(long)&((proces_t*)0)->cr3',
    'maks_procesow': 'sizeof(tablica_procesow)/sizeof(tablica_procesow[0])',
    'k_rozmiar': "sizeof('KontraktPamieci::KontraktV1')",
    'z_rozmiar': "sizeof('KontraktPamieci::Zakres')",
    'shm_obiekt_rozmiar': "sizeof('(anonymous namespace)::ShmObiekt')",
    'shm_mapowanie_rozmiar': "sizeof('(anonymous namespace)::ShmMapowanie')",
    'shm_obiektow_max': "'(anonymous namespace)::SHM_OBIEKTOW_MAX'",
    'shm_mapowan_na_proces': "'(anonymous namespace)::SHM_MAPOWAN_NA_PROCES'",
    'ramki_kodu_rozmiar': "sizeof('RamkiKodu::Metadane')",
}
WYRAZENIA_DIAG = {'dz_rozmiar': "sizeof('Diag6s5aRZdarzenie')", 'db_rozmiar': "sizeof('Diag6s5aRBufor')"}
# klucz -> wzorzec ostatniego czlonu nazwy (dopasowanie calej nazwy po ewentualnym "(anonymous namespace)::")
SYMBOLE = {
    'tablica_procesow': r'tablica_procesow', 'g_rejestr_przestrzeni': r'(.+::)?g_rejestr_przestrzeni',
    'mapa_bitowa': r'(.+::)?mapa_bitowa', 'mapa_dostepnosci': r'(.+::)?mapa_dostepnosci',
    'kopia_natywna': r'.+::kopia_natywna', 'zakresy_hhdm': r'(.+::)?zakresy_hhdm', 'wylaczenia_hhdm': r'(.+::)?wylaczenia_hhdm',
    'liczba_zakresow_hhdm': r'(.+::)?liczba_zakresow_hhdm', 'liczba_wylaczen_hhdm': r'(.+::)?liczba_wylaczen_hhdm',
    'zakresy_hhdm_przepelnione': r'(.+::)?zakresy_hhdm_przepelnione', 'globalny_tss': r'globalny_tss',
    'tablica_idt': r'tablica_idt', 'g_stosy_awaryjne': r'(.+::)?g_stosy_awaryjne',
    'shm': r'\(anonymous namespace\)::shm', 'shm_mapowania': r'\(anonymous namespace\)::shm_mapowania',
    'shm_generacje': r'\(anonymous namespace\)::shm_generacje', 'shm_zajete': r'\(anonymous namespace\)::shm_zajete',
    'g_generacja_procesu': r'g_generacja_procesu', 'g_nastepna_generacja': r'g_nastepna_generacja',
    'g_ramki_kodu': r'(.+::)?g_ramki_kodu',
}
SYMBOLE_DIAG = {'g_diag6s5ar_bufor': r'(.+::)?g_diag6s5ar_bufor', 'diag6s5a_okno_audytu': r'diag6s5a_okno_audytu'}


def pola_ptype(blok, mapa):
    """`ptype /o` -> {klucz: przesuniecie} dla pol najwyzszego poziomu (pierwsze wystapienie nazwy)."""
    w = {}
    for pole, klucz in mapa.items():
        m = re.search(r'/\*\s+(\d+)\s+\|\s+\d+\s+\*/\s+[^;/]*?\b' + re.escape(pole) + r'\b(\[[^;]*\])?;', blok)
        if m:
            w[klucz] = int(m[1])
    return w


def gdb(elf, wyrazenia, typy):
    pol = ['gdb', '-nx', '-batch', '-ex', 'set max-value-size unlimited', str(elf)]   # bufor diag 6-S.5a-AUD-R > 64 KiB
    for k, e in wyrazenia.items():
        pol += ['-ex', f'printf "{k}=%ld\\n", {e}']
    for t in typy:
        pol += ['-ex', f'echo TYP {t}\\n', '-ex', f'ptype /o {t}']
    out = subprocess.run(pol, capture_output=True, text=True, timeout=600)
    w = {k: int(v) for k, v in re.findall(r'^(\w+)=(-?\d+)$', out.stdout, re.M)}
    for blok in out.stdout.split('TYP ')[1:]:
        t = blok.split('\n', 1)[0].strip()
        if t in typy:
            w.update(pola_ptype(blok, typy[t]))
            m = re.search(r'\bzakresy\[(\d+)\];', blok)
            if m and t == "'KontraktPamieci::KontraktV1'":
                w['k_maks'] = int(m[1])
            if t == "'RamkiKodu::Metadane'":    # stale inline constexpr nie sa w DWARF - wymiary tablic z typu
                m1, m2 = re.search(r'\bpa_regionu\[(\d+)\];', blok), re.search(r'\bindeks_regionu\[(\d+)\];', blok)
                m3 = re.search(r'\bramki\[(\d+)\]\[(\d+)\];', blok)
                if m1 and m2 and m3 and int(m3[1]) == int(m1[1]):
                    w['rk_maks_regionow'], w['rk_regionow_pa'], w['rk_ramek_w_regionie'] = int(m1[1]), int(m2[1]), int(m3[2])
            if t == 'VirtioGpuDriver':           # 6-S.5a-KVM3-V6: pojemnosc rekordow backingu z typu (nie ze stalej)
                m = re.search(r'\bbacking_zatrzymane\[(\d+)\];', blok)
                if m:
                    w['gpu_backing_maks'] = int(m[1])
            if t == 'VirtioPciDevice':
                m = re.search(r'\bdma_zatrzymane\[(\d+)\];', blok)
                if m:
                    w['vd_dma_zatrzymane_maks'] = int(m[1])
    return w, out.stderr[-2000:]


def symbole(elf, wzorce):
    nm = subprocess.run(['x86_64-linux-gnu-nm', '-C', '-S', str(elf)], capture_output=True, text=True, check=True).stdout
    tab = I.parsuj_nm(nm)
    sym, rozm, braki = {}, {}, []
    for k, wz in wzorce.items():
        r = re.compile(r'^' + wz + r'$')
        traf = [t for t in tab if r.match(t[3]) and t[2] in 'bBdDrRtT']
        if len(traf) != 1:
            braki.append(f'symbol {k}: {len(traf)} dopasowan')
            continue
        sym[k], rozm[k] = traf[0][0], traf[0][1]
    return sym, rozm, braki


def kanoniczny(u):
    """Tozsamosc ukladu: SHA-256 kanonicznego JSON bez pol narzedzia (stderr gdb, sciezki)."""
    t = {k: v for k, v in u.items() if k not in ('gdb_stderr', 'elf', 'uklad_sha256')}
    return hashlib.sha256((json.dumps(t, sort_keys=True, ensure_ascii=True) + '\n').encode()).hexdigest()


def format_diag(elf):
    """4 = deskryptor + magazyn poza obrazem (diag v4, symbol diag6s5ar4_uzbroj), 3 = bufor z epokami (diag v3,
    symbol diag6s5ar3_uzbroj), 1 = bufor liniowy (diag v2). Oba symbole naraz = blad (niejednoznaczny artefakt)."""
    nm = subprocess.run(['x86_64-linux-gnu-nm', str(elf)], capture_output=True, text=True, check=True).stdout
    v6 = bool(re.search(r'\sT diag6s5ar6_uzbroj$', nm, re.M))
    v4 = bool(re.search(r'\sT diag6s5ar4_uzbroj$', nm, re.M))
    v3 = bool(re.search(r'\sT diag6s5ar3_uzbroj$', nm, re.M))
    if v4 + v3 + v6 > 1:
        raise ValueError('artefakt zawiera wiecej niz jeden rejestrator (v3/v4/v6)')
    return 5 if v6 else 4 if v4 else 3 if v3 else 1


def zbuduj(elf, diagnostyczny):
    braki = []
    fmt = format_diag(elf) if diagnostyczny else None
    wyr_d, typy_d = {5: (WYRAZENIA_DIAG5, TYPY_DIAG5), 4: (WYRAZENIA_DIAG4, TYPY_DIAG4),
                     3: (WYRAZENIA_DIAG3, TYPY_DIAG3)}.get(fmt, (WYRAZENIA_DIAG, TYPY_DIAG))
    wyr = dict(WYRAZENIA, **(wyr_d if diagnostyczny else {}))
    typy = dict(TYPY, **(typy_d if diagnostyczny else {}))
    if fmt == 5:
        wyr.update(WYRAZENIA_STAN_V6)
        typy.update(TYPY_STAN_V6)
    w, err = gdb(elf, wyr, typy)
    sym_d = {5: SYMBOLE_DIAG5, 4: SYMBOLE_DIAG4}.get(fmt, SYMBOLE_DIAG) if diagnostyczny else {}
    sym, rozm, bs = symbole(elf, dict(SYMBOLE, **sym_d))
    braki += bs
    dodatkowe = ['gpu_backing_maks', 'vd_dma_zatrzymane_maks'] if fmt == 5 else []
    for k in list(wyr) + [x for m in typy.values() for x in m.values()] + ['k_maks', 'rk_maks_regionow', 'rk_regionow_pa',
                                                                           'rk_ramek_w_regionie'] + dodatkowe:
        if w.get(k) is None:
            braki.append(f'DWARF: brak {k}')
    u = {k: w.get(k) for k in ('proces_rozmiar', 'off_stan', 'off_przestrzen', 'off_cr3', 'maks_procesow')}
    u['wersja_ukladu'] = WERSJA_UKLADU
    u['diagnostyczny'] = bool(diagnostyczny)
    u['elf_sha256'] = hashlib.sha256(pathlib.Path(elf).read_bytes()).hexdigest()
    u['symbole'], u['rozmiary_symboli'] = sym, rozm
    u['mapa_rozmiar'] = rozm.get('mapa_bitowa')
    if rozm.get('mapa_bitowa') != rozm.get('mapa_dostepnosci'):
        braki.append('rozne rozmiary map PMM')
    u['vmm_maks'] = (rozm['g_rejestr_przestrzeni'] - 8) // 8 if rozm.get('g_rejestr_przestrzeni') else None
    u['kontrakt'] = {'rozmiar': w.get('k_rozmiar'), 'off_cr3_rozruchu': w.get('k_off_cr3_rozruchu'), 'off_liczba': w.get('k_off_liczba'),
                     'off_zakresy': w.get('k_off_zakresy'), 'maks': w.get('k_maks'), 'zakres_rozmiar': w.get('z_rozmiar'),
                     'z_off_poczatek': w.get('z_off_poczatek'), 'z_off_dlugosc': w.get('z_off_dlugosc'),
                     'z_off_rodzaj': w.get('z_off_rodzaj'), 'z_off_zycie': w.get('z_off_zycie')}
    if rozm.get('kopia_natywna') != w.get('k_rozmiar'):
        braki.append('rozmiar kopia_natywna != sizeof(KontraktV1)')
    u['hhdm_maks_zakresow'] = rozm['zakresy_hhdm'] // 16 if 'zakresy_hhdm' in rozm else None
    u['hhdm_maks_wylaczen'] = rozm['wylaczenia_hhdm'] // 16 if 'wylaczenia_hhdm' in rozm else None
    u['stosy_awaryjne_rozmiar'] = rozm.get('g_stosy_awaryjne')
    u['shm'] = {'obiekt_rozmiar': w.get('shm_obiekt_rozmiar'), 'mapowanie_rozmiar': w.get('shm_mapowanie_rozmiar'),
                'obiektow_max': w.get('shm_obiektow_max'), 'mapowan_na_proces': w.get('shm_mapowan_na_proces'),
                **{k: w.get(k) for k in TYPY["'(anonymous namespace)::ShmObiekt'"].values()},
                **{k: w.get(k) for k in TYPY["'(anonymous namespace)::ShmMapowanie'"].values()}}
    if None not in (rozm.get('shm'), w.get('shm_obiekt_rozmiar'), w.get('shm_obiektow_max')) and \
            rozm['shm'] != w['shm_obiekt_rozmiar'] * w['shm_obiektow_max']:
        braki.append('rozmiar shm != sizeof(ShmObiekt) * SHM_OBIEKTOW_MAX')
    if rozm.get('shm_mapowania') is not None and (rozm['shm_mapowania'] % 8 or rozm['shm_mapowania'] == 0):
        braki.append('rozmiar shm_mapowania nie jest tablica wskaznikow')
    u['shm']['procesow'] = rozm['shm_mapowania'] // 8 if rozm.get('shm_mapowania') else None
    u['ramki_kodu'] = {'rozmiar': w.get('ramki_kodu_rozmiar'), 'maks_regionow': w.get('rk_maks_regionow'),
                       'regionow_pa': w.get('rk_regionow_pa'), 'ramek_w_regionie': w.get('rk_ramek_w_regionie'),
                       **{k: w.get(k) for k in TYPY["'RamkiKodu::Metadane'"].values()}}
    if rozm.get('g_ramki_kodu') is not None and rozm['g_ramki_kodu'] != w.get('ramki_kodu_rozmiar'):
        braki.append('rozmiar g_ramki_kodu != sizeof(RamkiKodu::Metadane)')
    u['generacje_rozmiar'] = rozm.get('g_generacja_procesu')
    if u['generacje_rozmiar'] is not None and u['maks_procesow'] is not None and u['generacje_rozmiar'] != 8 * u['maks_procesow']:
        braki.append('rozmiar g_generacja_procesu != 8 * MAKS_PROCESOW')
    if diagnostyczny:
        u['diag'] = {k: w.get(k) for k in list(wyr_d) + [x for m in typy_d.values() for x in m.values()]}
        if fmt == 3:
            u['diag']['format'] = 3
            if None not in (w.get('db_rozmiar'), w.get('db_zdarzenia'), w.get('dz_rozmiar')):
                u['diag']['pojemnosc'] = (w['db_rozmiar'] - w['db_zdarzenia']) // w['dz_rozmiar']
                if (w['db_rozmiar'] - w['db_zdarzenia']) % w['dz_rozmiar']:
                    braki.append('Diag6s5aR3Bufor: rozmiar tablicy zdarzen nie jest wielokrotnoscia rekordu')
        if fmt == 4:
            u['diag']['format'] = 4
            mg, dz = w.get('mg_rozmiar'), w.get('dz_rozmiar')
            if None not in (mg, dz) and dz > 0:
                u['diag']['pojemnosc'] = mg // dz
                u['diag']['rozmiar_magazynu'] = mg
                u['diag']['strony_magazynu'] = (mg + 4095) // 4096
                if mg % dz or mg == 0:
                    braki.append('Diag6s5aR4Magazyn: rozmiar nie jest dodatnia wielokrotnoscia rekordu')
            if rozm.get('g_diag6s5ar4_deskryptor') != w.get('db_rozmiar'):
                braki.append('rozmiar g_diag6s5ar4_deskryptor != sizeof(Diag6s5aR4Deskryptor)')
        elif fmt == 5:
            u['diag']['format'] = 5
            u['diag']['symbol_deskryptora'] = 'g_diag6s5ar6_deskryptor'
            mg, dz = w.get('mg_rozmiar'), w.get('dz_rozmiar')
            if None not in (mg, dz) and dz > 0:
                u['diag']['pojemnosc'] = mg // dz
                u['diag']['rozmiar_magazynu'] = mg
                u['diag']['strony_magazynu'] = (mg + 4095) // 4096
                if mg % dz or mg == 0:
                    braki.append('Diag6s5aR6Magazyn: rozmiar nie jest dodatnia wielokrotnoscia rekordu')
            if rozm.get('g_diag6s5ar6_deskryptor') != w.get('db_rozmiar'):
                braki.append('rozmiar g_diag6s5ar6_deskryptor != sizeof(Diag6s5aR6Deskryptor)')
            if rozm.get('g_diag6s5ar6_obraz') != w.get('ob_desk_rozmiar'):
                braki.append('rozmiar g_diag6s5ar6_obraz != sizeof(Diag6s5aR6Obraz)')
            ss, sr, sb = symbole(elf, STAN_V6_SYMBOLE)
            braki += [f'stan_v6: {b}' for b in sb]
            u['stan_v6'] = {'symbole': ss, 'rozmiary': sr,
                            'uklad': {k: w.get(k) for k in list(WYRAZENIA_STAN_V6) + dodatkowe +
                                      [x for m in TYPY_STAN_V6.values() for x in m.values()]}}
            ug = u['stan_v6']['uklad']
            if None not in (sr.get('g_gpu_drivers'), ug.get('gpu_rozmiar')) and \
                    (ug['gpu_rozmiar'] <= 0 or sr['g_gpu_drivers'] % ug['gpu_rozmiar']):
                braki.append('stan_v6: rozmiar g_gpu_drivers nie jest wielokrotnoscia sizeof(VirtioGpuDriver)')
            elif None not in (sr.get('g_gpu_drivers'), ug.get('gpu_rozmiar')):
                ug['gpu_sterownikow'] = sr['g_gpu_drivers'] // ug['gpu_rozmiar']
            if None not in (ug.get('gb_rozmiar'), ug.get('gpu_backing_maks')) and \
                    ug.get('gpu_backing_zatrzymanych', 0) - ug.get('gpu_backing_zatrzymane', 0) != ug['gb_rozmiar'] * ug['gpu_backing_maks']:
                braki.append('stan_v6: tablica backing_zatrzymane niezgodna z sizeof(VirtioGpuBacking) * pojemnosc')
        elif rozm.get('g_diag6s5ar_bufor') is not None and rozm['g_diag6s5ar_bufor'] != w.get('db_rozmiar'):
            braki.append('rozmiar g_diag6s5ar_bufor != sizeof(bufora diagnostycznego)')
    else:
        u['diag'] = None
    u['braki'] = braki
    u['gdb_stderr'] = err
    u['uklad_sha256'] = kanoniczny(u)
    return u


def main():
    if len(sys.argv) not in (3, 4) or (len(sys.argv) == 4 and sys.argv[3] != '--diagnostyczny'):
        print(__doc__)
        return 2
    elf, wyj = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    u = zbuduj(elf, len(sys.argv) == 4)
    with open(wyj, 'x', encoding='utf-8') as f:
        json.dump(u, f, indent=1, sort_keys=True)
        f.write('\n')
    print(json.dumps({k: v for k, v in u.items() if k not in ('gdb_stderr', 'symbole', 'rozmiary_symboli')}, sort_keys=True))
    return 1 if u['braki'] else 0


if __name__ == '__main__':
    sys.exit(main())
