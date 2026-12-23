#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V6: testy narzedzi hosta dla artefaktu diagnostycznego v6 (format zdarzen 5) - bez QEMU/KVM/TCG.
  U*  uklad: wykrywanie formatu 5 (wylacznosc rejestratorow), deskryptory, sekcja stan_v6 (GPU, VirtIO), braki;
  M*  migawka: obszary diag-obraz i stan-v6 zbierane, wymagane, zapis/odczyt ze schematem dlugosci, brak = niekompletne;
  A*  atrybucja formatu 5: pary 2+10 / 6+11 z RZECZYWISTYM kodem, rekord 4 przed para PMM, klasy skutku, niespojnosci;
  S*  stan_v6: klasy backingu GPU (ZYWY / DOSTEP_MOZLIWY / ODMOWA_PMM / POTWIERDZONE), VirtIO zaparkowane, niespojnosci.
Format 4 (V5) pozostaje pokryty przez testy/test_kvm3v4.py (regresja uruchamiana osobno).
Uzycie: test_kvm3v6.py KATALOG_ROBOCZY [KATALOG_MODULOW]
"""
import contextlib
import copy
import io
import json
import os
import pathlib
import struct
import sys
import types

KORZEN = pathlib.Path(__file__).resolve().parents[1]
MODULY = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else KORZEN / 'narzedzia/brb')
sys.path.insert(0, str(MODULY))
sys.path.insert(1, str(KORZEN / 'testy'))
import migawka_6s5a as M  # noqa: E402
import atrybucja_tablic_6s5a as T  # noqa: E402
import uklad_jadra_kvm3 as UK  # noqa: E402
import stan_v6_6s5a as SV  # noqa: E402
import audyt_tablic as A  # noqa: E402
import fikstura_kvm3 as F  # noqa: E402

_obce = [n for n, m in (('M', M), ('T', T), ('UK', UK), ('SV', SV)) if pathlib.Path(m.__file__).resolve().parent != MODULY.resolve()]
if _obce:
    print(f'BLAD-INFRASTRUKTURY: moduly spoza KATALOG_MODULOW: {_obce}')
    sys.exit(3)
ROB = pathlib.Path(sys.argv[1])
ROB.mkdir(parents=True, exist_ok=False)
ok = fail = 0


def _wyjatek(typ, e, tb):
    import traceback
    m = traceback.extract_tb(tb)[-1] if tb else None
    print(f'FAIL wyjatek {typ.__name__}: {e} @ {m.filename.rsplit("/", 1)[-1] if m else "?"}:{m.lineno if m else "?"}')
    print(f'[6S5A-KVM3V6] ok={ok} fail={fail + 1}')
    sys.stdout.flush()
    os._exit(1)


sys.excepthook = _wyjatek


def sprawdz(w, opis):
    global ok, fail
    if w:
        ok += 1
    else:
        fail += 1
        print(f'FAIL {opis}')


def bezpiecznie(fn):
    try:
        return fn()
    except Exception as e:  # noqa: BLE001
        return f'wyjatek {type(e).__name__}: {e}'


MAGIA5 = 0x5A445235504F4B45
# ======================================================================== U*: uklad
class Wynik:
    def __init__(self, stdout):
        self.stdout, self.stderr, self.returncode = stdout, '', 0


def format_z_nm(tekst):
    st = UK.subprocess.run
    UK.subprocess.run = lambda *a, **k: Wynik(tekst)
    try:
        return bezpiecznie(lambda: UK.format_diag(pathlib.Path('x')))
    finally:
        UK.subprocess.run = st


sprawdz(format_z_nm('0000000000123456 T diag6s5ar6_uzbroj\n') == 5, 'U1 symbol diag6s5ar6_uzbroj -> format 5')
sprawdz(format_z_nm('0000000000123456 T diag6s5ar4_uzbroj\n') == 4, 'U1b format 4 bez zmian')
sprawdz('wyjatek' in str(format_z_nm('1 T diag6s5ar6_uzbroj\n2 T diag6s5ar4_uzbroj\n')),
        'U2 dwa rejestratory (v4 + v6) w jednym artefakcie -> blad (niejednoznaczny)')
GPU = dict(gpu_rozmiar=816, gb_rozmiar=48, vd_rozmiar=512, dma_rozmiar=48, gpu_backing_maks=4, vd_dma_zatrzymane_maks=4,
           gpu_dev=0, gpu_controlq=8, gpu_cursorq=16, gpu_cmd_dma=64, gpu_resource_id=128, gpu_fb_vaddr=152, gpu_fb_pages=168,
           gpu_allocated_frames=240, gpu_cursor_resource_id=248, gpu_cursor_cmd_dma=280, gpu_cursor_vaddr=328,
           gpu_cursor_frames=336, gpu_cursor_pages=344, gpu_old_resource_id=368, gpu_old_fb_vaddr=376,
           gpu_old_allocated_frames=384, gpu_old_fb_pages=392, gpu_initialized=420, gpu_has_error=421,
           gpu_backing_zatrzymane=584, gpu_backing_zatrzymanych=776, gpu_backing_fence_id=784,
           gpu_backing_licznik_zatrzymane=792, gpu_backing_licznik_zwolnione=800, gpu_backing_licznik_odmowy=808,
           gb_stan=0, gb_resource_id=4, gb_vaddr=8, gb_frames=16, gb_pages=24, gb_mem_entries=32, gb_nr_entries=40,
           vd_dma_moze_byc_aktywne=200, vd_dma_terminalny=201, vd_dma_zatrzymanych=202, vd_dma_zatrzymane=208,
           dma_virtual_address=0, dma_physical_address=8, dma_size=16, dma_page_count=24, dma_stan=32, dma_wynik=36,
           dma_wlasciciel=40)


class WW(dict):
    def get(self, k, d=None):
        return dict.get(self, k, 8)


def zbuduj5(rozm=None, gpu=None, braki_sym=()):
    st = (UK.format_diag, UK.gdb, UK.symbole)
    pe = ROB / 'u5.elf'
    pe.write_bytes(b'elf')
    UK.format_diag = lambda e: 5
    w = WW(mg_rozmiar=327680, dz_rozmiar=40, db_rozmiar=256, ob_desk_rozmiar=80, **(gpu or GPU))
    UK.gdb = lambda e, wyr, typy: (w, '')
    roz = dict({'g_diag6s5ar6_deskryptor': 256, 'g_diag6s5ar6_obraz': 80, 'g_gpu_drivers': 816 * 4}, **(rozm or {}))
    UK.symbole = lambda e, s: ({k: 0x1000 for k in s if k not in braki_sym}, {k: roz.get(k, 8) for k in s if k in roz or k in UK.STAN_V6_SYMBOLE},
                               [f'symbol {k}: 0 dopasowan' for k in s if k in braki_sym])
    try:
        return UK.zbuduj(pe, True)
    finally:
        UK.format_diag, UK.gdb, UK.symbole = st


u5 = zbuduj5()
sprawdz(u5['diag']['format'] == 5 and u5['diag']['symbol_deskryptora'] == 'g_diag6s5ar6_deskryptor' and
        u5['diag']['pojemnosc'] == 8192 and u5['diag']['strony_magazynu'] == 80 and u5['diag']['ob_desk_rozmiar'] == 80 and
        not [x for x in u5['braki'] if 'Diag6s5aR6' in x or 'g_diag6s5ar6' in x or 'stan_v6' in x], f'U3 uklad v6: format 5, magazyn 80 stron, deskryptor obrazu {u5["braki"][:3]}')
sprawdz(u5['stan_v6']['uklad']['gpu_sterownikow'] == 4 and 'g_gpu_drivers' in u5['stan_v6']['symbole'] and
        len(u5['stan_v6']['symbole']) == len(UK.STAN_V6_SYMBOLE), 'U4 sekcja stan_v6: wszystkie symbole + 4 sterowniki GPU z ELF')
sprawdz(any('g_diag6s5ar6_obraz' in x for x in zbuduj5(rozm={'g_diag6s5ar6_obraz': 64})['braki']),
        'U5 rozmiar symbolu obrazu != sizeof(Diag6s5aR6Obraz) -> brak')
sprawdz(any('wielokrotnoscia sizeof(VirtioGpuDriver)' in x for x in zbuduj5(rozm={'g_gpu_drivers': 816 * 4 + 8})['braki']),
        'U6 tablica g_gpu_drivers niezgodna z typem -> brak')
sprawdz(any('backing_zatrzymane' in x for x in zbuduj5(gpu=dict(GPU, gpu_backing_maks=5))['braki']),
        'U7 pojemnosc rekordow backingu niezgodna z ukladem pol -> brak')
sprawdz(any('stan_v6' in x and 'g_dma_zatrzymane' in x for x in zbuduj5(braki_sym=('g_dma_zatrzymane',))['braki']),
        'U8 brak symbolu stanu -> brak (uklad odrzucony, brak dowodu nie jest zerem)')
g4 = dict(UK.STAN_V6_SYMBOLE)
sprawdz(all(not any(k in v for v in (UK.SYMBOLE_DIAG4,)) for k in g4) and 'stan_v6' not in UK.TYPY_DIAG4,
        'U9 sekcja stan_v6 nie zmienia ukladu formatu 4 (tozsamosci V5 nienaruszone)')

# ======================================================================== M*: migawka formatu 5
SWIAT = F.G.zbuduj(2, 2000, 'legalny')
UK5 = dict(F.UKLAD_DIAG4, format=5, symbol_deskryptora='g_diag6s5ar6_deskryptor', ob_desk_rozmiar=80,
           ob_magia=0, ob_wersja=8, ob_stan_alokacji=12, ob_kod_bledu=16, ob_pa=24, ob_dane=32, ob_rozmiar=40, ob_strony=48,
           ob_pa_zatrzymane=56, ob_strony_zatrzymane=64, ob_strona_bledu=72, db_pa_zatrzymane=224,
           db_strony_zatrzymane=232, db_strona_bledu=240)
ADR_OBRAZ, ADR_STAN = 0xE41000, 0xE50000


def stan_bajty(gpu_drivers, virtio_devs=b'', vcount=0, nadpisz=None):
    """Surowe bajty symboli stan_v6 (porzadek kluczy), uklad = GPU."""
    rozm = {k: 8 for k in UK.STAN_V6_SYMBOLE}
    rozm.update({'pmm_zainicjalizowany': 1, 'direct_map_aktywny': 1, 'g_stosy_zainicjalizowane': 1, 'grafika_rekordy': 96,
                 'grafika_rozmiary': 32, 'g_stosy_zatrzymane': 64, 'g_virtio_devices': 512 * 4, 'g_virtio_device_count': 4,
                 'g_gpu_drivers': 816 * 4, 'xhci_kontrolery': 64})
    wart = {k: bytes(rozm[k]) for k in rozm}
    wart.update(pmm_zainicjalizowany=b'\x01', direct_map_aktywny=b'\x01', g_stosy_zainicjalizowane=b'\x01',
                g_zatrzymane_ramki=struct.pack('<Q', 3), g_gpu_drivers=gpu_drivers.ljust(816 * 4, b'\0'),
                g_virtio_devices=virtio_devs.ljust(512 * 4, b'\0'), g_virtio_device_count=struct.pack('<I', vcount))
    wart.update(nadpisz or {})
    sym, adr = {}, ADR_STAN
    for k in sorted(rozm):
        sym[k] = adr
        adr += (rozm[k] + 63) & ~63
    return sym, rozm, wart


def sterownik(fb=0, kursor=0, stary=0, rekordy=(), licznik=None, zwolnione=0, dev=0xFFFF800001000000):
    d = bytearray(816)
    struct.pack_into('<Q', d, 0, dev)
    struct.pack_into('<QQ', d, 152, fb, 300 if fb else 0)
    struct.pack_into('<I', d, 128, 7 if fb else 0)
    struct.pack_into('<Q', d, 328, kursor)
    struct.pack_into('<Q', d, 344, 4 if kursor else 0)
    struct.pack_into('<Q', d, 376, stary)
    d[420] = 1
    for j, (st, rid, va, strony) in enumerate(rekordy):
        o = 584 + 48 * j
        d[o] = st
        struct.pack_into('<IQQQ', d, o + 4, rid, va, 0xFFFF800002000000 + j, strony)
    struct.pack_into('<I', d, 776, len(rekordy) if licznik is None else licznik)
    struct.pack_into('<QQQQ', d, 784, 9, len(rekordy), zwolnione, sum(1 for r in rekordy if r[0] == 2))
    return bytes(d)


def urzadzenie(terminalny=False, zaparkowane=()):
    d = bytearray(512)
    d[200], d[201], d[202] = 1, 1 if terminalny else 0, len(zaparkowane)
    for j, (st, pa, strony) in enumerate(zaparkowane):
        struct.pack_into('<QQQQB', d, 208 + 48 * j, 0, pa, strony * 4096, strony, st)
    return bytes(d)


def obraz_desk(pa, **nad):
    o = dict(magia=0x3652365A4152424F, wersja=1, stan=1, kod=0, pa=pa, dane=A.HHDM + pa, rozmiar=524288, strony=128,
             pa_z=pa, strony_z=128, strona=(1 << 64) - 1)
    o.update(nad)
    ob = bytearray(80)
    struct.pack_into('<QIII', ob, 0, o['magia'], o['wersja'], o['stan'], o['kod'])
    struct.pack_into('<QQQQQQQ', ob, 24, o['pa'], o['dane'], o['rozmiar'], o['strony'], o['pa_z'], o['strony_z'], o['strona'])
    return bytes(ob)


def migawka5(gosc, numer, punkt, sterowniki=None, obraz=None, bez_stanu=False, stan_nad=None, urz=(b'', 0), obraz_pmm=True):
    n = F.Natywna(swiat=SWIAT, diagnostyczny=True, format_diag=4,
                  magazyn4=lambda pa: gosc.obraz4(pa, magia=MAGIA5, wersja=5))
    pa_mag = n.pa_magazynu
    if obraz_pmm:                       # jak diag6s5ar6_obraz_inicjuj: 128 ramek przydzielonych w PMM (po magazynie)
        n.przydziel_magazyn4(128)
        n.zmienna('mapa_bitowa', bytes(n.wej['pmm']['wolne']))
    global PA_OBRAZU
    PA_OBRAZU = n.pa_magazynu if obraz_pmm else pa_mag + 80 * 4096
    n.pa_magazynu = pa_mag
    u = n.u
    u['symbole']['g_diag6s5ar6_deskryptor'] = u['symbole'].pop('g_diag6s5ar4_deskryptor')
    u['symbole']['g_diag6s5ar6_obraz'] = ADR_OBRAZ
    u['diag'] = dict(UK5)
    n.blok(ADR_OBRAZ, obraz_desk(PA_OBRAZU, **(obraz or {})))
    sym, rozm, wart = stan_bajty(sterowniki if sterowniki is not None else sterownik(), urz[0], urz[1], stan_nad)
    u['stan_v6'] = {'symbole': sym, 'rozmiary': rozm, 'uklad': dict(GPU, gpu_sterownikow=4)}
    if not bez_stanu:
        for k in sym:
            n.blok(sym[k], wart[k])
    return M.zbierz_migawke(n.zrodlo(), u, n.dodatki(punkt=punkt, numer=numer)), n


g = F.EpokiGoscia(cr3=SWIAT[1]['baza'])
g.uzbroj()
g.zamknij(0, 'K0-baza')
GA = copy.deepcopy(g)
g.otworz(0)
g.zapisz(1, 0x7B005000)
g.zapisz(2, 0x7B005000)
g.zapisz(10, 0x7B005000, poziom=0)            # potwierdzone
g.zapisz(2, 0x7B006000)
g.zapisz(10, 0x7B006000, poziom=6)            # ZATRZYMANA_BEZ_SANITYZACJI
g.zapisz(4, 0x7B007000)
g.zapisz(2, 0x7B007000)
g.zapisz(10, 0x7B007000, poziom=0)            # tablica VMM -> para PMM
g.zapisz(5, 0x7C000000, poziom=16)
g.zapisz(6, 0x7C000000, poziom=16)
g.zapisz(11, 0x7C000000, poziom=0)            # ciagle potwierdzone (16 ramek)
g.zapisz(6, 0x7D000000, poziom=8)
g.zapisz(11, 0x7D000000, poziom=5)            # ODMOWA_STRAZNIKA -> nierozstrzygniete
g.zapisz(2, 0x123)
g.zapisz(10, 0x123, poziom=1)                 # niewyrownany: ADRES_NIEPOPRAWNY (anomalia) - zadanie widoczne
g.zapisz(2, 0x7B008000)
g.zapisz(10, 0x7B008000, poziom=4)            # JUZ_WOLNA (anomalia)
g.zamknij(1, 'K1-A-B-zywe')
GB = copy.deepcopy(g)
MA, _ = migawka5(GA, 0, 'K0-baza')
MB, NB = migawka5(GB, 1, 'K1-A-B-zywe')
sprawdz(all(MB['zrodla'][k]['kompletne'] for k in ('diag-zdarzenia', 'diag-magazyn', 'diag-obraz', 'stan-v6')),
        f'M1 migawka v6: deskryptor, magazyn, deskryptor obrazu, surowy stan - kompletne {[(k, MB["zrodla"][k]["blad"]) for k in ("diag-obraz", "stan-v6") if not MB["zrodla"][k]["kompletne"]]}')
mb_bez, _ = migawka5(GB, 1, 'K1-A-B-zywe', bez_stanu=True)
_wz = M.wymagane_zrodla('natywny', MB['meta'])
sprawdz({'diag-zdarzenia', 'diag-magazyn', 'diag-obraz', 'stan-v6'} <= set(_wz), f'M2a format 5 wymaga literalnie obrazu i stanu: {_wz}')
_wb = bezpiecznie(lambda: M.wej_z_migawki(mb_bez, M.wymagane_zrodla('natywny', mb_bez['meta']))[2])
sprawdz(isinstance(_wb, list) and any('stan-v6' in x for x in _wb), f'M2b brak stanu v6 -> brak w audycie migawki: {str(_wb)[:200]}')
sprawdz(set(M.WYMAGANE_DIAG5) <= set(M.wymagane_zrodla('natywny', MB['meta'])) and
        'stan-v6' not in M.wymagane_zrodla('natywny', {'uklad': {'diag': dict(F.UKLAD_DIAG4)}}),
        'M2 obraz + stan-v6 WYMAGANE dla formatu 5 (format 4 bez zmian)')
pz = ROB / 'm3'
M.zapisz_migawke(MB, pz)
mz = M.wczytaj_migawke(pz)
sprawdz(mz['obszary']['stan-v6'] == MB['obszary']['stan-v6'] and len(mz['obszary']['diag-obraz']) == 80,
        'M3 zapis / odczyt migawki v6: schemat dlugosci obrazu i stanu z ukladu')
sprawdz(not mb_bez['zrodla']['stan-v6']['kompletne'] and 'stan-v6' not in mb_bez['obszary'],
        'M4 surowy stan nieczytelny -> zrodlo niekompletne (nie zero)')
_m = copy.deepcopy(MB)
_m['obszary']['stan-v6'] = _m['obszary']['stan-v6'][:-1]
_m['zrodla']['stan-v6']['dlugosc'] -= 1
pz2 = ROB / 'm5'
M.zapisz_migawke(_m, pz2)
sprawdz('stan-v6' in str(bezpiecznie(lambda: M.wczytaj_migawke(pz2))), 'M5 obciety obszar stan-v6 -> migawka odrzucona (schemat)')

# ======================================================================== A*: atrybucja formatu 5
zd, bz, h = T.historia_epok(MA, MB)
sprawdz(h['status'] == 'KOMPLETNA' and h['format'] == 5 and not bz and len(zd) == 17,
        f'A1 historia formatu 5 KOMPLETNA (17 rekordow, magazyn zweryfikowany) {bz[:2]}')
zw = T.zwolnienia_v5(zd)
sprawdz(zw['zadania_pojedyncze'] == 5 and zw['potwierdzone_pojedyncze'] == 2 and zw['zadania_ciagle'] == 2 and
        zw['zadania_ciagle_ramek'] == 24 and zw['potwierdzone_ciagle_ramek'] == 16 and zw['potwierdzone_ciagle'] == 1,
        f'A2 zadania != potwierdzone zwolnienia (pojedyncze 5/2, ciagle ramki 24/16) {zw}')
sprawdz(zw['skutki_pojedyncze'] == {'zwolnione': 2, 'zachowane': 1, 'anomalie': 2, 'nierozstrzygniete': 0} and
        zw['skutki_ciagle'] == {'zwolnione': 1, 'zachowane': 0, 'anomalie': 0, 'nierozstrzygniete': 1},
        'A3 klasy skutku wg WlasnoscRamek::skutek (zachowane / anomalie / nierozstrzygniete rozdzielone)')
sprawdz(zw['tablice_zadania_zwolnienia_vmm'] == 1 and zw['tablice_vmm_bez_pary_pmm'] == 0 and
        zw['kody_pojedyncze'].get('JUZ_WOLNA') == 1 and zw['kody_ciagle'].get('ODMOWA_STRAZNIKA') == 1,
        'A4 rekord tablicy VMM nie dubluje pary PMM; kody nazwane')


def hist_z(rekordy):
    gg = copy.deepcopy(GA)
    gg.otworz(0)
    for r in rekordy:
        gg.zapisz(*r[:2], poziom=r[2] if len(r) > 2 else 0)
    gg.zamknij(1, 'K1-A-B-zywe')
    mb, _ = migawka5(gg, 1, 'K1-A-B-zywe')
    return T.historia_epok(MA, mb)


for opis, rek in (('zadanie bez wyniku', [(2, 0x7B005000)]),
                  ('zadanie, potem przydzial zamiast wyniku', [(2, 0x7B005000), (1, 0x7B009000)]),
                  ('przydzial, potem wynik bez zadania', [(1, 0x7B009000), (10, 0x7B009000, 0)]),
                  ('wynik formatu 4 (8) zamiast 10', [(2, 0x7B005000), (8, 0x7B005000, 1)]),
                  ('wynik bez zadania', [(10, 0x7B005000, 0)]),
                  ('kod spoza kontraktu (7)', [(2, 0x7B005000), (10, 0x7B005000, 7)]),
                  ('ZWOLNIONA dla adresu niewyrownanego', [(2, 0x7B005008), (10, 0x7B005008, 0)]),
                  ('ZWOLNIONA dla adresu 0', [(2, 0), (10, 0, 0)]),
                  ('ciagle ZWOLNIONA przy 0 ramek', [(6, 0x7C000000, 0), (11, 0x7C000000, 0)]),
                  ('inny pa wyniku', [(2, 0x7B005000), (10, 0x7B006000, 0)]),
                  ('zadanie pojedyncze z poziomem', [(2, 0x7B005000, 3), (10, 0x7B005000, 0)])):
    _, b, hh = hist_z(rek)
    sprawdz(hh['status'] == 'NIEKOMPLETNA' and b, f'A5 niespojnosc formatu 5: {opis} -> NIEKOMPLETNA')
_, b, hh = hist_z([(2, 0x7B005008), (10, 0x7B005008, 1), (6, 0x7C000000, 0), (11, 0x7C000000, 1)])
sprawdz(hh['status'] == 'KOMPLETNA' and not b, 'A6 zadania z niepoprawnym adresem / 0 ramek + odmowa PMM sa poprawnym dowodem')
_d = MB['obszary']['diag-zdarzenia']
_m4 = copy.deepcopy(MB)
_m4['obszary']['diag-zdarzenia'] = struct.pack('<QI', 0x5A445234504F4B45, 4) + _d[12:]
sprawdz(T.historia_epok(MA, _m4)[2]['status'] == 'NIEKOMPLETNA', 'A7 magia/wersja formatu 4 w artefakcie formatu 5 -> odrzucone')

# ======================================================================== S*: stan_v6
r = SV.raport(MB)
sprawdz(r['status'] == 'ZDEKODOWANE' and r['dekodowane']['flagi']['direct_map_aktywny'] is True and
        r['dekodowane']['liczniki']['g_zatrzymane_ramki'] == 3 and len(r['surowe']) == len(UK.STAN_V6_SYMBOLE),
        f'S1 surowe symbole + liczniki PMM/HHDM zdekodowane z ukladu {r["problemy"][:2]}')
st = sterownik(fb=0xFFFF800003000000, kursor=0xFFFF800003400000,
               rekordy=[(1, 11, 0xFFFF800004000000, 300), (2, 12, 0xFFFF800005000000, 4)], zwolnione=3)
ms, _ = migawka5(GB, 1, 'K1-A-B-zywe', sterowniki=st,
                 urz=(urzadzenie(True, [(3, 0x6000000, 2), (4, 0x6100000, 1)]) + urzadzenie(), 2))
rs = SV.raport(ms)
gi = rs['interpretacja']
sprawdz(rs['status'] == 'ZDEKODOWANE' and gi['gpu_klasy'] == {'ZYWY': 2, 'DOSTEP_MOZLIWY': 1, 'ODMOWA_PMM': 1} and
        gi['gpu_potwierdzone_zwolnienia_licznik'] == 3, f'S2 cztery klasy backingu GPU rozdzielone {gi.get("gpu_klasy")} {rs["problemy"][:2]}')
g0 = rs['dekodowane']['gpu'][0]
sprawdz(g0['DOSTEP_MOZLIWY'][0]['resource_id'] == 11 and g0['ODMOWA_PMM'][0]['pages'] == 4 and
        {z['rola'] for z in g0['ZYWY']} == {'fb', 'kursor'}, 'S3 rekordy z tozsamoscia (resource_id, vaddr, strony) bez uprawnien')
sprawdz(gi['virtio_zaparkowane'] == 2 and gi['virtio_terminalne'] == 1 and
        rs['dekodowane']['virtio'][0]['zaparkowane'][1]['stan'] == 'NIEROZSTRZYGNIETY' and
        'uprawnieniem' in rs['dekodowane']['virtio'][0]['zaparkowane'][0]['uwaga'],
        'S4 VirtIO: zaparkowane deskryptory i stan terminalny; tozsamosc oznaczona jako nie-uprawnienie')
for opis, ster, kl in (('licznik rekordow != rekordy', sterownik(rekordy=[(1, 11, 1, 1)], licznik=2), 'backing_zatrzymanych'),
                       ('nieznany stan rekordu', sterownik(rekordy=[(7, 11, 1, 1)]), 'nieznany stan'),
                       ('licznik > pojemnosc', sterownik(rekordy=[], licznik=5), 'pojemnosc')):
    mx, _ = migawka5(GB, 1, 'K1-A-B-zywe', sterowniki=ster)
    rx = SV.raport(mx)
    sprawdz(rx['status'] == 'NIEKOMPLETNE' and any(kl in p for p in rx['problemy']), f'S5 GPU: {opis} -> NIEKOMPLETNE')
mx, _ = migawka5(GB, 1, 'K1-A-B-zywe', urz=(urzadzenie(), 9))
sprawdz(SV.raport(mx)['status'] == 'NIEKOMPLETNE', 'S6 licznik urzadzen VirtIO > pojemnosc tablicy -> NIEKOMPLETNE')
mx, _ = migawka5(GB, 1, 'K1-A-B-zywe', stan_nad={'direct_map_aktywny': b'\x02'})
sprawdz(SV.raport(mx)['status'] == 'NIEKOMPLETNE', 'S7 flaga spoza {0,1} -> NIEKOMPLETNE')
sprawdz('Niekompletne' in str(bezpiecznie(lambda: SV.raport(mb_bez))), 'S8 brak obszaru stan-v6 -> Niekompletne (nie zero)')
_mf = copy.deepcopy(MB)
_mf['meta']['uklad']['stan_v6'] = None
sprawdz('Niekompletne' in str(bezpiecznie(lambda: SV.raport(_mf))), 'S9 uklad bez stan_v6 (artefakt nie v6) -> Niekompletne')
_mf = copy.deepcopy(MB)
_mf['meta']['uklad']['stan_v6']['rozmiary'].pop('g_gpu_drivers')
sprawdz('Niekompletne' in str(bezpiecznie(lambda: SV.raport(_mf))), 'S9b symbole != rozmiary w stan_v6 -> Niekompletne')
_mf = copy.deepcopy(MB)
_mf['meta']['uklad']['stan_v6']['symbole'] = {}
sprawdz('Niekompletne' in str(bezpiecznie(lambda: SV.raport(_mf))), 'S9c pusta lista symboli stan_v6 -> Niekompletne')
kod = SV.main([str(pz), '--wyjscie', str(ROB / 's10.json')])
sprawdz(kod == 0 and json.loads((ROB / 's10.json').read_text())['status'] == 'ZDEKODOWANE', f'S10 CLI na zapisanej migawce: kod {kod}')
sprawdz(SV.main([str(pz2)]) == 2, 'S11 CLI na odrzuconej migawce: kod 2')
sprawdz(r['dekodowane']['obraz_fikstury']['strony'] == 128, 'S12 obraz fikstury: 128 stron zweryfikowanych (translacja, uprawnienia, PMM)')
for opis, kw in (('stan BLAD (zatrzymanie wymagane)', dict(obraz={'stan': 2, 'kod': 8})),
                 ('dane != HHDM + pa', dict(obraz={'dane': 0})),
                 ('pa_zatrzymane != pa', dict(obraz={'pa_z': 0x1000})),
                 ('127 stron', dict(obraz={'strony': 127, 'strony_z': 127})),
                 ('magia', dict(obraz={'magia': 0})),
                 ('ramki nieprzydzielone w PMM', dict(obraz_pmm=False))):
    mx, _ = migawka5(GB, 1, 'K1-A-B-zywe', **kw)
    rx = SV.raport(mx)
    sprawdz(rx['status'] == 'NIEKOMPLETNE' and any('obraz fikstury' in x for x in rx['problemy']), f'S13 obraz fikstury: {opis} -> NIEKOMPLETNE')
print(f'[6S5A-KVM3V6] ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
