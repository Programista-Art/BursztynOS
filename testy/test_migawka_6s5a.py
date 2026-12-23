#!/usr/bin/env python3
"""Faza 6-S.5a-AUD: testy migawki offline (narzedzia/brb/migawka_6s5a.py, audyt_offline_6s5a.py).

Zrodlo-atrapa koduje swiat syntetyczny (pomiar_audytora_aud_6s5a.zbuduj) do SUROWYCH struktur jadra (rejestr VMM jako
VA HHDM, tablica procesow wg ukladu, mapy PMM, zakresy HHDM, kontrakt BMPK, tag MB2 6, rejestry `info registers`) -
koder w tym pliku jest niezalezny od parserow migawki. Sprawdzane:
  - rownowaznosc: audyt bezposredni (wejscie fikstury) == sciezka zywa (migawka w pamieci) == offline (dysk);
  - odrzucenie / NIEKOMPLETNE dla uszkodzonych migawek (suma, dlugosc, duplikat, wyrownanie, wersja, brak ramki,
    zrodlo niekompletne, sprzeczne rekordy, plik nadmiarowy, dowiazanie, JSON, przerwanie, MemoryError).
Uzycie: test_migawka_6s5a.py KATALOG_ROBOCZY   (nowy katalog; pozostaje jako dowod)
"""
import contextlib
import importlib.util
import io
import json
import os
import pathlib
import shutil
import struct
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
# argv[2] (opcjonalnie): katalog modulow (kampania mutacji podmienia jeden modul w kopii katalogu)
sys.path.insert(0, sys.argv[2] if len(sys.argv) > 2 else str(KORZEN / 'narzedzia/brb'))
import audyt_tablic as A  # noqa: E402
import migawka_6s5a as M  # noqa: E402
import audyt_offline_6s5a as O  # noqa: E402

spec = importlib.util.spec_from_file_location('pomiar', KORZEN / 'narzedzia/brb/pomiar_audytora_aud_6s5a.py')
G = importlib.util.module_from_spec(spec)
spec.loader.exec_module(G)

ROB = pathlib.Path(sys.argv[1])
ROB.mkdir(parents=True, exist_ok=False)
ok = fail = 0


def sprawdz(w, opis):
    global ok, fail
    if w:
        ok += 1
    else:
        fail += 1
        print(f'FAIL {opis}')


UKLAD = {'proces_rozmiar': 144, 'off_stan': 136, 'off_przestrzen': 24, 'off_cr3': 56, 'maks_procesow': 16,
         'mapa_rozmiar': 131072, 'vmm_maks': 256, 'hhdm_maks_zakresow': 128, 'hhdm_maks_wylaczen': 16,
         'stosy_awaryjne_rozmiar': 0xE0, 'symbole': {'atrapa': 0},
         'kontrakt': {'rozmiar': 2408, 'off_cr3_rozruchu': 48, 'off_liczba': 100, 'off_zakresy': 360, 'maks': 64,
                      'zakres_rozmiar': 32, 'z_off_poczatek': 0, 'z_off_dlugosc': 8, 'z_off_rodzaj': 16, 'z_off_zycie': 20}}
MB2_PA = 0x7D0B6100


class Atrapa:
    """Zrodlo danych jak przy zatrzymanej maszynie: tablice + surowe zmienne jadra zakodowane z wejscia fikstury."""
    def __init__(self, s, wej):
        self.t, self.wej, self.baza = s.t, wej, wej['baza']
        cz = A.CzytnikSlownikowy(s.t)
        self.cz = cz
        z = {}
        z['mapa_bitowa'] = bytes(wej['pmm']['wolne'])
        z['mapa_dostepnosci'] = bytes(wej['pmm']['dostepne'])
        rej = bytearray(8 * 256 + 8)
        for i, k in enumerate(wej['korzenie']):
            struct.pack_into('<Q', rej, 8 * i, A.HHDM + k)
        struct.pack_into('<Q', rej, 8 * 256, wej['liczba_rejestru'])
        z['g_rejestr_przestrzeni'] = bytes(rej)
        tp = bytearray(144 * 16)
        for pid, stan, k in wej['procesy']:
            struct.pack_into('<i', tp, pid * 144 + 136, M.STANY.index(stan))
            struct.pack_into('<Q', tp, pid * 144 + 24, A.HHDM + k if k else 0)
            struct.pack_into('<Q', tp, pid * 144 + 56, k)
        z['tablica_procesow'] = bytes(tp)
        h = wej['hhdm']
        zb, wb = bytearray(16 * 128), bytearray(16 * 16)
        for i, (a, b) in enumerate(h['zakresy']):
            struct.pack_into('<QQ', zb, 16 * i, a, b)
        for i, (a, b) in enumerate(h['wylaczenia']):
            struct.pack_into('<QQ', wb, 16 * i, a, b)
        z['zakresy_hhdm'], z['wylaczenia_hhdm'] = bytes(zb), bytes(wb)
        z['liczba_zakresow_hhdm'] = struct.pack('<Q', len(h['zakresy']))
        z['liczba_wylaczen_hhdm'] = struct.pack('<Q', len(h['wylaczenia']))
        z['zakresy_hhdm_przepelnione'] = bytes([1 if h['przepelnione'] else 0])
        mapa = wej['rozruch']['mapa_pamieci']
        tag = struct.pack('<IIII', 6, 16 + 24 * len(mapa), 24, 0) + b''.join(struct.pack('<QQII', p, d, t, 0) for p, d, t in mapa)
        self.fizyczna = {MB2_PA: tag}
        k = bytearray(2408)
        struct.pack_into('<IHH', k, 0, 0x4B504D42, 1, 0)
        struct.pack_into('<QQI', k, 56, MB2_PA, len(tag), 1)
        struct.pack_into('<I', k, 100, len(wej['rozruch']['kontrakt']))
        for i, r in enumerate(wej['rozruch']['kontrakt']):
            struct.pack_into('<QQIII', k, 360 + 32 * i, r['poczatek'], r['dlugosc'], r['rodzaj'], 1, r['flagi'])
        z['kopia_natywna'] = bytes(k)
        z['globalny_tss'] = bytes(0x68)
        z['tablica_idt'] = bytes(0x1000)
        z['g_stosy_awaryjne'] = bytes(0xE0)
        self.z = z
        self.gdt = bytes(0x70)

    def rejestry_tekst(self):
        return (f'RAX=0000000000000000 RBX=0000000000000000\nRIP=000000000012d4aa RFL=00000046 [---Z-P-] CPL=0 II=0\n'
                f'CS =0010 0000000000000000 ffffffff 00af9b00 DPL=0 CS64 [-RA]\n'
                f'TR =0028 0000000000a48000 00000067 00008b00 DPL=0 TSS64-busy\n'
                f'GDT=     0000000000a47010 0000006f\nIDT=     0000000000a63000 00000fff\n'
                f'CR0=80010033 CR2=0000000000000000 CR3={self.baza:016x} CR4=000006b0\n'
                f'EFER=0000000000000d01\n')

    def tablica(self, pa):
        # jak xp/pmemsave QEMU: kazda ramka RAM goscia jest czytelna (poza tablicami fikstury - zera)
        if pa not in self.t and pa < G.RAM_KONIEC:
            return [0] * 512
        return self.cz.tablica(pa)

    def zmienna(self, nazwa, n):
        b = self.z[nazwa]
        if len(b) != n:
            raise A.BrakDanych(f'{nazwa}: {len(b)} != {n}')
        return b

    def fiz(self, pa, n):
        return self.fizyczna[pa][:n]

    def wirt(self, va, n):
        return self.gdt[:n]

    def tlumacz(self, va):
        return A.tlumacz(self.cz, self.baza, va)


def migawka_z(s, wej, numer=0):
    return M.zbierz_migawke(Atrapa(s, wej), UKLAD, {'cpu': wej['cpu'], 'segmenty': wej['segmenty'], 'shm': wej['shm'],
                                                    'shm_kompletne': True, 'mmio': wej['rozruch']['mmio'],
                                                    'mmio_zrodlo': 'stale architektoniczne (fikstura)',
                                                    'artefakty': {'fikstura': 'pomiar', 'sesja': 'fikstura',
                                                                  'punkt': f'T{numer}', 'numer_punktu': numer},
                                                    'punkt': f'T{numer}'})


def bez_zrodel(w):
    w = json.loads(json.dumps(w))
    if w.get('model_hhdm'):
        w['model_hhdm'].pop('zrodla', None)
    return w


def przelicz_manifest(kat):
    """Spojny manifest po celowej modyfikacji (symulacja migawki uszkodzonej, ale z poprawnymi sumami)."""
    man = json.loads((kat / 'manifest.json').read_text())
    for n in list(man['pliki']):
        b = (kat / n).read_bytes()
        man['pliki'][n] = {'sha256': M.sha256(b), 'dlugosc': len(b)}
    (kat / 'manifest.json').write_bytes(M.json_det(man))


def kopia(zrodlo, nazwa):
    d = ROB / nazwa
    shutil.copytree(zrodlo, d, symlinks=True)
    return d


def odrzucona(kat, fragment, opis):
    try:
        M.wczytaj_migawke(kat)
        sprawdz(False, f'{opis}: migawka przyjeta')
    except M.BladMigawki as e:
        sprawdz(fragment in str(e), f'{opis}: {e}')


def offline(kat):
    return M.audytuj_migawke(M.wczytaj_migawke(kat))


# ---- E1: rownowaznosc na swiecie legalnym (2 korzenie, ~189 tys. lisci)
s, wej = G.zbuduj(2, 189000, 'legalny')
w_bezp = A.audytuj_ramki(A.CzytnikSlownikowy(s.t), wej)
m = migawka_z(s, wej)
sprawdz(all(z['kompletne'] for z in m['zrodla'].values()), f'E1 zrodla kompletne {[(n, z["blad"]) for n, z in m["zrodla"].items() if not z["kompletne"]]}')
w_zywy = M.audytuj_migawke(m)
kat = ROB / 'e1-legalny'
M.zapisz_migawke(m, kat)
w_off = offline(kat)
p_b, p_z, p_o = (M.wynik_porownawczy(x) for x in (w_bezp, w_zywy, w_off))
sprawdz(p_z == p_o, 'E1: sciezka zywa == offline (wszystkie pola)')
sprawdz(bez_zrodel(p_b) == bez_zrodel(p_z), 'E1: audyt bezposredni == sciezka migawki (bez opisu zrodel)')
sprawdz(w_off['werdykt'] == 'PASS' and w_off['liscie_fizyczne'] == 189000, f'E1 werdykt {w_off["werdykt"]} {w_off["braki"][:2]}')
if bez_zrodel(p_b) != bez_zrodel(p_z):
    for k in p_b:
        if bez_zrodel(p_b)[k] != bez_zrodel(p_z)[k]:
            print(' rozne', k, str(p_b[k])[:200], '|', str(p_z[k])[:200])
# ---- E2: rownowaznosc na swiecie z naruszeniami (4 korzenie, gesty i znieksztalcony)
for wariant in ('gesty', 'znieksztalcony'):
    s2, wej2 = G.zbuduj(4, 345000, wariant)
    wb = A.audytuj_ramki(A.CzytnikSlownikowy(s2.t), wej2)
    m2 = migawka_z(s2, wej2)
    wz = M.audytuj_migawke(m2)
    k2 = ROB / f'e2-{wariant}'
    M.zapisz_migawke(m2, k2)
    wo = offline(k2)
    sprawdz(M.wynik_porownawczy(wz) == M.wynik_porownawczy(wo), f'E2 {wariant}: zywa == offline')
    sprawdz(bez_zrodel(M.wynik_porownawczy(wb)) == bez_zrodel(M.wynik_porownawczy(wz)), f'E2 {wariant}: bezposredni == migawka')
    sprawdz(wo['werdykt'] == 'FAIL', f'E2 {wariant}: {wo["werdykt"]}')
    del s2, wej2, m2
# ---- E3: CLI offline - wynik, kody, odmowa nadpisania
def cli(*argv):
    stare = sys.argv
    sys.argv = ['audyt_offline_6s5a.py', *map(str, argv)]
    try:
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            return O.main()
    finally:
        sys.argv = stare


wyj = ROB / 'e3-wynik.json'
sprawdz(cli(kat, '--wyjscie', ROB / 'e3-bez-trybu.json') == 64 and not (ROB / 'e3-bez-trybu.json').exists(),
        'E3 CLI bez --tryb: odmowa (kod 64), brak wyniku')
sprawdz(cli(kat, '--tryb', 'syntetyczny', '--wyjscie', wyj) == 10 and
        json.loads(wyj.read_text())['werdykt'] == 'PASS-SYNTETYCZNY', 'E3 CLI fikstura: PASS-SYNTETYCZNY kod 10 (nigdy 0)')
sprawdz(cli(kat, '--tryb', 'syntetyczny', '--wyjscie', wyj) == 2, 'E3 CLI odmawia nadpisania wyniku')
sprawdz(json.loads(wyj.read_text())['manifest_sha256'] == M.sha256((kat / 'manifest.json').read_bytes()), 'E3 SHA manifestu w wyniku')
# ---- T: migawki uszkodzone
d = kopia(kat, 't1-suma')
b = bytearray((d / 'ramki.bin').read_bytes()); b[100] ^= 1; (d / 'ramki.bin').write_bytes(bytes(b))
odrzucona(d, 'SHA-256', 'T1 bajt ramki zmieniony')
d = kopia(kat, 't2-brak-ramki')
idx = json.loads((d / 'ramki-indeks.json').read_text())
usun = idx.index(wej['korzenie'][0])                     # PML4 klonu - potrzebny audytorowi
rb = (d / 'ramki.bin').read_bytes()
(d / 'ramki.bin').write_bytes(rb[:usun * 4096] + rb[(usun + 1) * 4096:])
del idx[usun]
(d / 'ramki-indeks.json').write_bytes(M.json_det(idx))
man = json.loads((d / 'manifest.json').read_text()); man['ramek'] -= 1; (d / 'manifest.json').write_bytes(M.json_det(man))
przelicz_manifest(d)
w = offline(d)
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('poza migawka' in x for x in w['braki']), f'T2 brak ramki -> NIEKOMPLETNE {w["braki"][:2]}')
d = kopia(kat, 't3-duplikat')
idx = json.loads((d / 'ramki-indeks.json').read_text()); idx[1] = idx[0]
(d / 'ramki-indeks.json').write_bytes(M.json_det(idx)); przelicz_manifest(d)
odrzucona(d, 'duplikaty', 'T3 duplikat PA')
d = kopia(kat, 't4-wyrownanie')
idx = json.loads((d / 'ramki-indeks.json').read_text()); idx[-1] += 8
(d / 'ramki-indeks.json').write_bytes(M.json_det(idx)); przelicz_manifest(d)
odrzucona(d, 'niewyrownany', 'T4 PA niewyrownany')
d = kopia(kat, 't5-wersja')
man = json.loads((d / 'manifest.json').read_text()); man['wersja'] = 99; (d / 'manifest.json').write_bytes(M.json_det(man))
odrzucona(d, 'wersja', 'T5 wersja formatu')
d = kopia(kat, 't6-brak-manifestu')
os.rename(d / 'manifest.json', d / 'manifest.json.bak')
odrzucona(d, 'brak manifest', 'T6 brak manifestu')
d = kopia(kat, 't7-zrodlo-niekompletne')
man = json.loads((d / 'manifest.json').read_text()); man['zrodla']['shm']['kompletne'] = False
(d / 'manifest.json').write_bytes(M.json_det(man))
w = offline(d)
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('zrodlo shm' in x for x in w['braki']), f'T7 zrodlo niekompletne {w["braki"][:2]}')
d = kopia(kat, 't8-plik-nadmiarowy')
(d / 'dodatkowy.bin').write_bytes(b'x')
w = offline(d)
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and any('spoza manifestu' in x for x in w['braki']), 'T8 plik nadmiarowy')
d = kopia(kat, 't9-json')
(d / 'metadane.json').write_bytes(b'{"uklad": '); przelicz_manifest(d)
odrzucona(d, 'JSON', 'T9 uszkodzony JSON metadanych')
d = kopia(kat, 't10a-sprzecznosc')
man = json.loads((d / 'manifest.json').read_text()); man['zrodla']['pmm-wolne']['kompletne'] = False
(d / 'manifest.json').write_bytes(M.json_det(man))
odrzucona(d, 'sprzecznosc', 'T10a obszar obecny, zrodlo niekompletne')
d = kopia(kat, 't10b-sprzecznosc')
man = json.loads((d / 'manifest.json').read_text()); del man['pliki']['obszar-pmm-wolne.bin']
os.rename(d / 'obszar-pmm-wolne.bin', ROB / 't10b-usuniety-obszar.bin')
(d / 'manifest.json').write_bytes(M.json_det(man))
odrzucona(d, 'sprzecznosc', 'T10b zrodlo kompletne, brak obszaru')
d = kopia(kat, 't11-dlugosc')
with open(d / 'obszar-tss.bin', 'ab') as f:
    f.write(b'\0')
odrzucona(d, 'dlugosc', 'T11 dlugosc niezgodna z manifestem')
d = kopia(kat, 't12-dowiazanie')
os.rename(d / 'obszar-idt.bin', d / 'idt-prawdziwy.bin')
os.symlink('idt-prawdziwy.bin', d / 'obszar-idt.bin')
odrzucona(d, 'dowiazanie', 'T12 dowiazanie symboliczne')
d = kopia(kat, 't13-liczba-ramek')
man = json.loads((d / 'manifest.json').read_text()); man['ramek'] = 10 ** 9; (d / 'manifest.json').write_bytes(M.json_det(man))
odrzucona(d, 'indeks ramek', 'T13 liczba ramek ponad limit / niezgodna')
d = kopia(kat, 't14-nazwa')
man = json.loads((d / 'manifest.json').read_text()); man['pliki']['../poza'] = {'sha256': '0', 'dlugosc': 1}
(d / 'manifest.json').write_bytes(M.json_det(man))
odrzucona(d, 'niedozwolona nazwa', 'T14 sciezka poza katalogiem')
d = kopia(kat, 't15-rejestr-niespojny')                  # spojne sumy, ale licznik rejestru inny niz liczba wpisow
b = bytearray((d / 'obszar-rejestr-vmm.bin').read_bytes()); struct.pack_into('<Q', b, 8 * 256, 5)
(d / 'obszar-rejestr-vmm.bin').write_bytes(bytes(b)); przelicz_manifest(d)
w = offline(d)
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and 'wyliczenie-korzeni-niespojne' in w['rodzaje'], f'T15 sprzeczne rekordy {w["rodzaje"]}')
# T16: przerwanie w trakcie audytu offline -> NIEKOMPLETNE zapisane, kod 130 (nigdy PASS)
stara = M.audytuj_migawke
M.audytuj_migawke = lambda *a: (_ for _ in ()).throw(KeyboardInterrupt())
try:
    kod = cli(kat, '--tryb', 'syntetyczny', '--wyjscie', ROB / 't16-wynik.json')
finally:
    M.audytuj_migawke = stara
w = json.loads((ROB / 't16-wynik.json').read_text())
sprawdz(kod == 130 and w['werdykt'] == 'NIEKOMPLETNE' and w.get('przerwano') is True, f'T16 przerwanie: kod {kod} {w["werdykt"]}')
# T17: MemoryError w audytorze -> NIEKOMPLETNE
stara = A.rozlicz_przedzialy
A.rozlicz_przedzialy = lambda p: (_ for _ in ()).throw(MemoryError())
try:
    w = offline(kat)
finally:
    A.rozlicz_przedzialy = stara
sprawdz(w['werdykt'] == 'NIEKOMPLETNE' and 'brak pamieci' in w['braki'][0], 'T17 MemoryError -> NIEKOMPLETNE')
# T18: odrzucona migawka przez CLI -> NIEKOMPLETNE, kod 2
kod = cli(ROB / 't1-suma', '--tryb', 'syntetyczny', '--wyjscie', ROB / 't18-wynik.json')
w = json.loads((ROB / 't18-wynik.json').read_text())
sprawdz(kod == 2 and w['werdykt'] == 'NIEKOMPLETNE' and 'SHA-256' in w['odrzucona'], 'T18 CLI: migawka odrzucona')
# T19: zapis do istniejacego katalogu migawki - odmowa (dowody nie sa nadpisywane)
try:
    M.zapisz_migawke(m, kat)
    sprawdz(False, 'T19 nadpisanie migawki')
except FileExistsError:
    sprawdz(True, 'T19')
# T20: parsery - rejestry QEMU, tag MB2
r = M.parsuj_rejestry_qemu(Atrapa(s, wej).rejestry_tekst())
sprawdz(r['TR'] == {'selektor': 0x28, 'baza': 0xA48000, 'limit': 0x67} and r['GDT']['baza'] == 0xA47010 and
        r['IDT']['limit'] == 0xFFF and r['CS'] == 0x10 and r['EFER'] == 0xD01, f'T20 rejestry {r}')
try:
    M.parsuj_mapa_mb2(struct.pack('<IIII', 5, 16, 24, 0))
    sprawdz(False, 'T20 tag MB2 zlego typu przyjety')
except M.BladMigawki:
    sprawdz(True, 'T20b')
# T22: kontrakt zapisu wyniku offline - istniejacy plik nie jest nadpisywany (niezaleznie od kontroli w main)
try:
    O.zapisz(wyj, {'werdykt': 'PASS'})
    sprawdz(False, 'T22 zapisz() nadpisal istniejacy wynik')
except FileExistsError:
    sprawdz(json.loads(wyj.read_text())['werdykt'] == 'PASS-SYNTETYCZNY' and 'manifest_sha256' in json.loads(wyj.read_text()), 'T22')
# T21: determinizm - ta sama migawka zapisana dwa razy daje identyczny manifest
k_a, k_b = ROB / 't21-a', ROB / 't21-b'
sprawdz(M.zapisz_migawke(m, k_a) == M.zapisz_migawke(m, k_b), 'T21 deterministyczny manifest')

# ---- P: atrybucja tablic stron miedzy migawkami (przed / po utworzeniu przestrzeni procesu)
import atrybucja_tablic_6s5a as T  # noqa: E402
import copy as _copy
sB = G.Swiat.__new__(G.Swiat)
sB.t = _copy.deepcopy(s.t)
sB.nast_tab = max(sB.t) + 0x1000
sB.baza = s.baza
wejB = _copy.deepcopy(wej)
k = sB.nowa()
for i in range(256, 512):
    sB.t[k][i] = sB.t[s.baza][i]
sB.t[k][0] = sB.kopia(sB.t[s.baza][0] & A.MASKA_ADRESU, 3) | (sB.t[s.baza][0] & ~A.MASKA_ADRESU & ((1 << 64) - 1))
DANE_NOWE, NIEWYJ = 0x7B000000, 0x7B001000
sB.mapuj(k, 0x10000000, DANE_NOWE, G.P | G.W | G.U | G.NX, posrednie=G.P | G.W | G.U)
nowe_tab = sorted(set(sB.t) - set(s.t))
wolneB = bytearray(wejB['pmm']['wolne'])
for pa in nowe_tab + [DANE_NOWE, NIEWYJ]:
    f = pa >> 12
    wolneB[f >> 3] &= ~(1 << (f & 7))
wejB['pmm']['wolne'] = bytes(wolneB)
wejB['korzenie'].append(k)
wejB['liczba_rejestru'] += 1
wejB['procesy'].append((len(wejB['procesy']) + 1, 'GOTOWY', k))
mB = migawka_z(sB, wejB, numer=1)
w = T.porownaj(m, mB)
sprawdz(w['tablice_po'] - w['tablice_przed'] == len(nowe_tab) and len(w['nowe_tablice']) == len(nowe_tab) and
        not w['usuniete_tablice'], f'P1 nowe tablice {len(w["nowe_tablice"])} == {len(nowe_tab)}')
sprawdz(w['ramki_przydzielone'] == len(nowe_tab) + 2 and len(w['atrybucja_przydzielonych']['tablica']) == len(nowe_tab) and
        w['atrybucja_przydzielonych']['lisc'] == [hex(DANE_NOWE)] and
        w['atrybucja_przydzielonych']['niewyjasniona'] == [hex(NIEWYJ)], f'P2 atrybucja {w["ramki_przydzielone"]} {w["atrybucja_przydzielonych"]["niewyjasniona"]}')
sprawdz(w['werdykt_atrybucji'] == 'NIEWYJASNIONE' and w['nowe_wg_poziomu']['poziom4'] == 1, f'P3 {w["werdykt_atrybucji"]} {w["nowe_wg_poziomu"]}')
w0 = T.porownaj(m, m)
sprawdz(w0['ramki_przydzielone'] is None and w0['werdykt_atrybucji'] == 'NIEKOMPLETNE' and
        any('porzadek punktow' in b for b in w0['braki']), f'P4 ta sama migawka -> NIEKOMPLETNE (6-S.5a-AUD-R) {w0["braki"][:2]}')

# ---- Q: adapter QMP (atrapa protokolu: info registers, xp /512gx, pmemsave) daje te sama migawke co zrodlo-atrapa
class AtrapaQMP:
    """Pamiec fizyczna goscia: tablice fikstury + zmienne jadra pod PA == VA (tozsamosc bazy obejmuje niskie VA)."""
    def __init__(self, atrapa, symbole):
        self.a = atrapa
        self.pam = {}
        for nazwa, va in symbole.items():
            b = atrapa.z[nazwa] if nazwa in atrapa.z else atrapa.gdt
            for i in range(0, len(b)):
                self.pam[va + i] = b[i]
        for pa, b in atrapa.fizyczna.items():
            for i in range(len(b)):
                self.pam[pa + i] = b[i]
        self.polecenia = []

    def bajt(self, pa):
        if pa >> 12 << 12 in self.a.t:
            t = self.a.t[pa >> 12 << 12]
            return (t[(pa & 0xFFF) >> 3] >> (8 * (pa & 7))) & 0xFF
        return self.pam.get(pa, 0)

    def polecenie(self, nazwa, **arg):
        self.polecenia.append(nazwa)
        if nazwa == 'human-monitor-command':
            c = arg['command-line']
            if c == 'info registers':
                return {'return': self.a.rejestry_tekst()}
            m_ = __import__('re').match(r'xp /512gx (0x[0-9a-f]+)$', c)
            pa = int(m_[1], 16)
            t = self.a.tablica(pa)
            return {'return': ''.join(f'{pa + 16 * i:016x}: 0x{t[2 * i]:016x} 0x{t[2 * i + 1]:016x}\n' for i in range(256))}
        if nazwa == 'pmemsave':
            pathlib.Path(arg['filename']).write_bytes(bytes(self.bajt(arg['val'] + i) for i in range(arg['size'])))
            return {'return': {}}
        if nazwa in ('cont', 'stop', 'system_reset', 'quit'):
            raise AssertionError(f'adapter migawki wyslal {nazwa}')
        return {'error': {'desc': 'nieznane'}}


SYM_Q = {'mapa_bitowa': 0x1000000, 'mapa_dostepnosci': 0x1020000, 'g_rejestr_przestrzeni': 0x1040000,
         'tablica_procesow': 0x1041000, 'zakresy_hhdm': 0x1042000, 'wylaczenia_hhdm': 0x1043000,
         'liczba_zakresow_hhdm': 0x1043100, 'liczba_wylaczen_hhdm': 0x1043108, 'zakresy_hhdm_przepelnione': 0x1043110,
         'kopia_natywna': 0x1044000, 'globalny_tss': 0x1045000, 'tablica_idt': 0x1046000, 'g_stosy_awaryjne': 0x1047000}
at = Atrapa(s, wej)
qmp = AtrapaQMP(at, dict(SYM_Q, gdt=0xA47010))
zq = M.ZrodloQMP(qmp, SYM_Q, ROB / 'q-tmp.bin')
uq = dict(UKLAD, symbole=SYM_Q)
mq = M.zbierz_migawke(zq, uq, {'cpu': wej['cpu'], 'segmenty': wej['segmenty'], 'shm': wej['shm'], 'shm_kompletne': True,
                               'mmio': wej['rozruch']['mmio'], 'mmio_zrodlo': 'stale architektoniczne (fikstura)',
                               'artefakty': {'fikstura': 'pomiar'}, 'punkt': 'T'})
m_ref = M.zbierz_migawke(Atrapa(s, wej), uq, {'cpu': wej['cpu'], 'segmenty': wej['segmenty'], 'shm': wej['shm'],
                                              'shm_kompletne': True, 'mmio': wej['rozruch']['mmio'],
                                              'mmio_zrodlo': 'stale architektoniczne (fikstura)',
                                              'artefakty': {'fikstura': 'pomiar'}, 'punkt': 'T'})
sprawdz(mq['obszary'] == m_ref['obszary'] and mq['ramki'] == m_ref['ramki'] and mq['zrodla'] == m_ref['zrodla'],
        f'Q1 adapter QMP == zrodlo-atrapa {[n for n in m_ref["obszary"] if mq["obszary"].get(n) != m_ref["obszary"][n]]}')
sprawdz(M.wynik_porownawczy(M.audytuj_migawke(mq)) == M.wynik_porownawczy(M.audytuj_migawke(m_ref)), 'Q2 werdykt adaptera QMP')
sprawdz(set(qmp.polecenia) <= {'human-monitor-command', 'pmemsave'}, f'Q3 tylko odczyt: {set(qmp.polecenia)}')

print(f'[6S5A-AUD-MIGAWKA] ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
