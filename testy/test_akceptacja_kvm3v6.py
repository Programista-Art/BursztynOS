#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V6-AUD-R: testy ukierunkowane D1 / D2 / D3 (bez QEMU/KVM/TCG).
  R*  arytmetyka przedzialow (przedzial_stron, rozlaczne): przylegajace, obie kolejnosci, ten sam poczatek, czesciowe z obu
      stron, zawieranie, jedna strona, granice, przepelnienie;
  D*  rozlacznosc na migawkach (rzeczywisty uklad V6): translacja z tablic migawki, liczby stron, brak / obciety deskryptor
      (nigdy pusty przedzial), niespojna translacja;
  P*  walidacja semantyczna punktu pozytywnego (D2): cztery kombinacje flag, kodowania spoza bool, brak pola, obciecie,
      zakres profilu (bez profilu warunki nie sa narzucane), tozsamosc, CLI (kody, istniejace wyjscie);
  Z*  decyzja koncowa (D3) na RZECZYWISTEJ sesji adaptera (3 punkty, atrapa QMP) i RZECZYWISTYCH narzedziach: natywna
      polityka odrzuca IST fikstury; model IST WYLACZNIE w tym tescie -> AKCEPTACJA-TESTOWA (nigdy NATYWNA); odrzucenia:
      brak audytu / walidacji / IST, IST FAIL, duplikat, kopia z innego punktu, inna sesja / kontrakt, kolejnosc, przedzial
      stanowy poza K5->K6, brak dowodu stanu ostatniego przedzialu, przechwycenie + nieudany audyt, kod != werdykt,
      znieksztalcony plik, wynik historyczny, podmiana, brak rejestru;
  K*  polityka, adapter (audyty_odroczone), manifest narzedzi.
Uzycie: test_akceptacja_kvm3v6.py KATALOG_ROBOCZY [KATALOG_MODULOW]
"""
import copy
import hashlib
import json
import re
import os
import pathlib
import shutil
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
MODULY = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else KORZEN / 'narzedzia/brb').resolve()
sys.path[:0] = [str(MODULY), str(KORZEN / 'testy')]
import migawka_6s5a as M  # noqa: E402
import stan_v6_6s5a as SV  # noqa: E402
import akceptacja_kvm3v6 as A6  # noqa: E402
import sesja_kvm3_6s5a as S  # noqa: E402
import manifest_narzedzi_kvm3p as MN  # noqa: E402
import fikstura_kvm3 as F  # noqa: E402
import fikstura_kvm3v6 as V  # noqa: E402

_obce = [m.__name__ for m in (M, SV, A6, S, MN) if pathlib.Path(m.__file__).resolve().parent != MODULY]
if _obce:
    print(f'BLAD-INFRASTRUKTURY: moduly spoza KATALOG_MODULOW: {_obce}')
    sys.exit(3)
ROB = pathlib.Path(sys.argv[1]).resolve()
ROB.mkdir(parents=True, exist_ok=False)
ok = fail = 0
STRONA = 4096


def _wyjatek(typ, e, tb):
    import traceback
    m = traceback.extract_tb(tb)[-1] if tb else None
    print(f'FAIL wyjatek {typ.__name__}: {e} @ {m.filename.rsplit("/", 1)[-1] if m else "?"}:{m.lineno if m else "?"}')
    print(f'[KVM3-V6-AUD-R] ok={ok} fail={fail + 1}')
    sys.stdout.flush()
    os._exit(1)


sys.excepthook = _wyjatek


def sprawdz(w, opis, sz=None):
    global ok, fail
    if w:
        ok += 1
    else:
        fail += 1
        print(f'FAIL {opis} {str(sz)[:400] if sz is not None else ""}', flush=True)


def blad(f):
    try:
        return f()
    except Exception as e:  # noqa: BLE001
        return e


# ======================================================================== R*: arytmetyka przedzialow
P = SV.przedzial_stron
sprawdz(P(0x1000, 1) == (0x1000, 0x2000) and P((1 << 64) - STRONA, 1) == ((1 << 64) - STRONA, 1 << 64), 'R1 przedzial poprawny; koniec == 2^64 dopuszczalny')
for opis, a in (('pa 0', (0, 1)), ('pa niewyrownany', (0x1008, 1)), ('0 stron', (0x1000, 0)), ('strony ujemne', (0x1000, -1)),
                ('pa bool', (True, 1)), ('strony bool', (0x1000, True)), ('pa nie int', ('0x1000', 1)), ('pa ujemny', (-4096, 1)),
                ('pa >= 2^64', (1 << 64, 1)), ('przepelnienie konca', ((1 << 64) - STRONA, 2)), ('przepelnienie duze', (0x1000, 1 << 60))):
    sprawdz(isinstance(blad(lambda a=a: P(*a)), ValueError), f'R2 przedzial niepoprawny: {opis}')
R = SV.rozlaczne
a = (0x10000, 0x10000 + 80 * STRONA)
for opis, b, w in (('przylegajace (obraz po magazynie)', (a[1], a[1] + 128 * STRONA), True),
                   ('przylegajace (obraz przed magazynem)', (a[0] - 128 * STRONA, a[0]), True),
                   ('rozlaczne z przerwa', (a[1] + STRONA, a[1] + 129 * STRONA), True),
                   ('ten sam poczatek', (a[0], a[0] + 128 * STRONA), False),
                   ('czesciowe od gory', (a[0] + 40 * STRONA, a[0] + 168 * STRONA), False),
                   ('czesciowe od dolu', (a[0] - 100 * STRONA, a[0] + 28 * STRONA), False),
                   ('zawieranie (magazyn w obrazie)', (a[0] - 20 * STRONA, a[0] + 108 * STRONA), False),
                   ('jedna strona od gory', (a[1] - STRONA, a[1] + 127 * STRONA), False),
                   ('jedna strona od dolu', (a[0] - 127 * STRONA, a[0] + STRONA), False)):
    sprawdz(R(a, b) is w and R(b, a) is w, f'R3 rozlaczne: {opis} (obie kolejnosci argumentow)')

# ======================================================================== D*: rozlacznosc na migawkach
SW = V.nowy_swiat()
G0 = V.gosc_k0(SW)
S0 = V.SwiatV6(SW, G0)
PM = S0.pa_magazynu


def rap(punkt='K0-baza', numer=0, profil=None, tz=(), **kw):
    s = V.SwiatV6(SW, G0, **kw)
    return SV.raport(s.migawka(punkt, numer), profil, tz), s


r, _ = rap()
rz = r['dekodowane']['rozlacznosc']
sprawdz(r['status'] == 'ZDEKODOWANE' and rz['status'] == 'ZWERYFIKOWANA' and rz['rozne_ramki'] == 208 and
        rz['magazyn'][2] == 80 and rz['obraz'][2] == 128 and r['walidacja']['status'].startswith('NIEWYKONANA'),
        'D1 przylegajace przydzialy (obraz za magazynem): 208 ramek, rozlacznosc ZWERYFIKOWANA; bez profilu walidacja NIEWYKONANA', rz)
for opis, f, oczek in (('obraz przed magazynem (odwrotna kolejnosc)', lambda pm: pm - 128 * STRONA, 'ZWERYFIKOWANA'),
                       ('obraz z przerwa', lambda pm: pm + 300 * STRONA, 'ZWERYFIKOWANA'),
                       ('ten sam poczatek', lambda pm: pm, 'NARUSZENIE'),
                       ('czesciowe nakladanie od gory', lambda pm: pm + 40 * STRONA, 'NARUSZENIE'),
                       ('czesciowe nakladanie od dolu', lambda pm: pm - 100 * STRONA, 'NARUSZENIE'),
                       ('zawieranie magazynu w obrazie', lambda pm: pm - 20 * STRONA, 'NARUSZENIE'),
                       ('jedna strona wspolna od gory', lambda pm: pm + 79 * STRONA, 'NARUSZENIE'),
                       ('jedna strona wspolna od dolu', lambda pm: pm - 127 * STRONA, 'NARUSZENIE')):
    r, _ = rap(obraz_pa=f, przydzielone=((f(PM), 128),))
    rz = r['dekodowane']['rozlacznosc']
    if oczek == 'ZWERYFIKOWANA':
        sprawdz(r['status'] == 'ZDEKODOWANE' and rz['status'] == oczek and rz['rozne_ramki'] == 208, f'D2 {opis}: rozlaczne', rz)
    else:
        sprawdz(r['status'] == 'NARUSZENIE' and rz['status'] == 'NARUSZENIE' and
                any('nakladaja sie' in x for x in r['naruszenia']) and any('roznych ramek' in x for x in r['naruszenia']) and
                rz['rozne_ramki'] < 208, f'D2 {opis}: NARUSZENIE (przedzialy + liczba roznych ramek)', [rz, r['naruszenia']])
# liczby stron / deskryptory
_ob = {'pa': hex(PM + 80 * STRONA), 'strony': 128, '_ramki': list(range((PM >> 12) + 80, (PM >> 12) + 208))}
m0 = S0.migawka('K0-baza', 0)
br, nar, sz = SV.kontrola_rozlacznosci(m0, _ob)
sprawdz(not br and not nar and sz['status'] == 'ZWERYFIKOWANA', 'D3 kontrola_rozlacznosci: wejscie poprawne', [br, nar])
for opis, ob in (('obraz 127 stron', dict(_ob, strony=127, _ramki=_ob['_ramki'][:127])),
                 ('obraz 129 stron', dict(_ob, strony=129, _ramki=_ob['_ramki'] + [(PM >> 12) + 208])),
                 ('ramki z translacji 127 przy 128 w deskryptorze', dict(_ob, _ramki=_ob['_ramki'][:127])),
                 ('obraz niezweryfikowany (None)', None),
                 ('obraz bez dowodu translacji', dict(_ob, _ramki=None))):
    br, nar, sz = SV.kontrola_rozlacznosci(m0, ob)
    sprawdz(br and not nar and sz['status'] == 'NIEZWERYFIKOWANA', f'D4 {opis} -> brak dowodu (nie pusty przedzial)', [br, nar])
_dup = dict(_ob, _ramki=_ob['_ramki'][:127] + [_ob['_ramki'][0]])
br, nar, sz = SV.kontrola_rozlacznosci(m0, _dup)
sprawdz(nar and any('roznych ramek' in x for x in nar), 'D4b translacja: dwie strony obrazu na tej samej ramce -> 207 roznych ramek NARUSZENIE', [br, nar])
for opis, zm in (('brak deskryptora diag-zdarzenia', lambda m: m['obszary'].pop('diag-zdarzenia')),
                 ('obciety deskryptor diag-zdarzenia', lambda m: m['obszary'].__setitem__('diag-zdarzenia', m['obszary']['diag-zdarzenia'][:-8])),
                 ('brak surowego magazynu', lambda m: m['obszary'].pop('diag-magazyn')),
                 ('magazyn: pa wyzerowany', lambda m: m['obszary'].__setitem__('diag-zdarzenia', zeruj_pa(m))),
                 ('brak map PMM', lambda m: m['obszary'].pop('pmm-wolne')),
                 ('format bufora 4', lambda m: m['meta']['uklad']['diag'].__setitem__('format', 4))):
    def zeruj_pa(m):
        u = m['meta']['uklad']['diag']
        b = bytearray(m['obszary']['diag-zdarzenia'])
        b[u['db_pa_magazynu']:u['db_pa_magazynu'] + 8] = bytes(8)
        return bytes(b)
    mx = copy.deepcopy(m0)
    zm(mx)
    br, nar, sz = SV.kontrola_rozlacznosci(mx, _ob)
    sprawdz(br and not nar and sz['status'] == 'NIEZWERYFIKOWANA', f'D5 {opis} -> brak dowodu, nigdy pusty przedzial', [br, nar])
def magazyn_81(m):
    """Spojny magazyn 81-stronicowy (deskryptor + uklad + surowy magazyn): jedynie wymaganie 80 stron go odrzuca."""
    u = m['meta']['uklad']['diag']
    u.update(strony_magazynu=81, rozmiar_magazynu=81 * STRONA)
    b = bytearray(m['obszary']['diag-zdarzenia'])
    b[u['db_strony_magazynu']:u['db_strony_magazynu'] + 8] = (81).to_bytes(8, 'little')
    b[u['db_rozmiar_magazynu']:u['db_rozmiar_magazynu'] + 8] = (81 * STRONA).to_bytes(8, 'little')
    m['obszary']['diag-zdarzenia'] = bytes(b)
    m['obszary']['diag-magazyn'] = bytes(m['obszary']['diag-magazyn']) + bytes(STRONA)


_m81 = copy.deepcopy(m0)
magazyn_81(_m81)
br, nar, sz = SV.kontrola_rozlacznosci(_m81, _ob)
sprawdz(br and any('!= 80 stron' in x for x in br) and sz['status'] == 'NIEZWERYFIKOWANA',
        'D6b spojny magazyn 81 stron (deskryptor == uklad) -> odrzucony przez wymaganie dokladnie 80 stron', [br, nar])
_m80 = copy.deepcopy(m0)
_m80['meta']['uklad']['diag'].update(strony_magazynu=81)
br, nar, sz = SV.kontrola_rozlacznosci(_m80, _ob)
sprawdz(br and sz['status'] == 'NIEZWERYFIKOWANA', 'D6 liczba stron magazynu != 80 (uklad 81) -> odrzucone', br)
_sw7 = V.nowy_swiat()                                            # swiezy swiat: mutacja tablic nie przecieka
r2 = SV.raport(V.SwiatV6(_sw7, V.gosc_k0(_sw7), mapowanie=lambda n, s: V.zmien_mapowanie(n, s.pa_magazynu, strona=33, inna=True))
               .migawka('K0-baza', 0), 'pozytywny-v6')
sprawdz(r2['status'] == 'NIEKOMPLETNE' and any('magazyn zdarzen: strona 33' in x for x in r2['problemy']),
        'D7 niespojna translacja fizyczna/wirtualna strony magazynu -> profil: NIEKOMPLETNE (rozlacznosc niezweryfikowana)', r2['problemy'][:3])
r3, _ = rap(obraz={'dane': 0xFFFF800000000000})
sprawdz(r3['status'] == 'NIEKOMPLETNE' and r3['dekodowane']['rozlacznosc']['status'] == 'NIEZWERYFIKOWANA',
        'D8 deskryptor obrazu: VA != HHDM + pa -> obraz odrzucony, rozlacznosc niezweryfikowana', r3['problemy'][:2])

for opis, wolna, fraza in (('ramka magazynu wolna w PMM', PM + 79 * STRONA, 'magazyn zdarzen'),
                          ('ramka obrazu wolna w PMM', PM + 80 * STRONA + 64 * STRONA, 'obraz fikstury')):
    r, _ = rap(profil='pozytywny-v6', wolne_strony=(wolna,))
    sprawdz(r['status'] == 'NIEKOMPLETNE' and r['dekodowane']['rozlacznosc']['status'] == 'NIEZWERYFIKOWANA' and
            any(fraza in x and 'PMM' in x for x in r['problemy']), f'D9 {opis} -> brak wlasnosci PMM, rozlacznosc niezweryfikowana',
            r['problemy'][:3])

# ======================================================================== P*: walidacja semantyczna punktu (D2)
PR = 'pozytywny-v6'
for pmm, hhdm in ((1, 1), (0, 1), (1, 0), (0, 0)):
    r, _ = rap(profil=PR, stan_nad={'pmm_zainicjalizowany': bytes([pmm]), 'direct_map_aktywny': bytes([hhdm])})
    if pmm and hhdm:
        sprawdz(r['status'] == 'ZWALIDOWANE' and r['walidacja']['status'] == 'ZWALIDOWANE' and not r['naruszenia'],
                'P1 pmm=1 hhdm=1 -> ZWALIDOWANE', r['problemy'][:2])
    else:
        oczek = {k for k, v in (('pmm_zainicjalizowany == 0', pmm), ('direct_map_aktywny == 0', hhdm)) if not v}
        sprawdz(r['status'] == 'NARUSZENIE' and r['dekodowanie'] == 'ZDEKODOWANE' and
                {x for x in oczek if any(x in n for n in r['naruszenia'])} == oczek and len(r['naruszenia']) == len(oczek) and
                r['dekodowane']['flagi']['pmm_zainicjalizowany'] is bool(pmm),
                f'P1 pmm={pmm} hhdm={hhdm} -> NARUSZENIE (wykazane), dane zdekodowane zachowane', r['naruszenia'])
    rb, _ = rap(stan_nad={'pmm_zainicjalizowany': bytes([pmm]), 'direct_map_aktywny': bytes([hhdm])})
    sprawdz(rb['status'] == 'ZDEKODOWANE', f'P2 bez profilu (wczesny rozruch / historyczne): pmm={pmm} hhdm={hhdm} nie narzucane')
for opis, nad in (('pmm = 2', {'pmm_zainicjalizowany': b'\x02'}), ('hhdm = 0xFF', {'direct_map_aktywny': b'\xff'})):
    r, _ = rap(profil=PR, stan_nad=nad)
    sprawdz(r['status'] == 'NIEKOMPLETNE' and not r['naruszenia'], f'P3 kodowanie spoza bool ({opis}) -> NIEKOMPLETNE (znieksztalcone, nie naruszenie)', r)
_sv = copy.deepcopy(V.DANE['stan_v6'])
for k in ('symbole', 'rozmiary'):
    _sv[k].pop('direct_map_aktywny')
r = blad(lambda: rap(profil=PR, sv_uklad=_sv)[0])
sprawdz(isinstance(r, KeyError) or (isinstance(r, dict) and r['status'] == 'NIEKOMPLETNE'), 'P4 brak pola direct_map_aktywny -> NIEKOMPLETNE (nie zero)', r)
br, nar = SV.walidacja_punktu({'flagi': {'pmm_zainicjalizowany': True}}, {'status': 'ZWERYFIKOWANA'}, PR, [])
sprawdz(br and not nar, 'P4b flaga nieobecna w dekodowanych -> brak dowodu (nie zero, nie PASS)', [br, nar])
br, nar = SV.walidacja_punktu({'flagi': {'pmm_zainicjalizowany': True, 'direct_map_aktywny': True}}, {'status': 'NIEZWERYFIKOWANA'}, PR, [])
sprawdz(br and not nar, 'P5 profil: rozlacznosc niezweryfikowana -> brak (rozlacznosc obowiazkowa)', br)
br, nar = SV.walidacja_punktu({'flagi': {'pmm_zainicjalizowany': True, 'direct_map_aktywny': True}}, {'status': 'ZWERYFIKOWANA'}, 'inny', [])
sprawdz(br, 'P6 nieznany profil -> brak (nie PASS)', br)
r, _ = rap(profil=PR, tz=['punkt migawki inny'])
sprawdz(r['status'] == 'NIEKOMPLETNE' and any('tozsamosc' in x for x in r['problemy']), 'P7 profil: niezgodna tozsamosc -> NIEKOMPLETNE')
r, _ = rap(profil=PR, bez=('diag-obraz',))
sprawdz(r['status'] == 'NIEKOMPLETNE', 'P8 profil: brak deskryptora obrazu -> NIEKOMPLETNE')
# CLI na zapisanej migawce z kontraktem
KC = ROB / 'p-kontrakt.json'
_KC = S0.n.kontrakt(punkty=('K0-baza', 'K1-A-B-zywe'), sledzenie=['PELNY', 'PELNY'])
F.kontrakt_do_pliku(_KC, KC)
pz = ROB / 'p-mig'
M.zapisz_migawke(S0.migawka('K0-baza', 0, _KC), pz)
sprawdz(SV.main([str(pz), '--profil', PR, '--kontrakt', str(KC), '--punkt', 'K0-baza', '--wyjscie', str(ROB / 'p1.json')]) == 0 and
        json.loads((ROB / 'p1.json').read_text())['status'] == 'ZWALIDOWANE' and
        json.loads((ROB / 'p1.json').read_text())['migawka']['manifest_sha256'] == M.wczytaj_migawke(pz)['manifest_sha256'],
        'P9 CLI profil: kod 0 ZWALIDOWANE, tozsamosc migawki (manifest) w wyniku')
sprawdz(SV.main([str(pz), '--profil', PR, '--kontrakt', str(KC), '--punkt', 'K1-A-B-zywe', '--wyjscie', str(ROB / 'p2.json')]) == 2,
        'P10 CLI profil: punkt oczekiwany != punkt migawki -> kod 2')
sprawdz(blad(lambda: SV.main([str(pz), '--wyjscie', str(ROB / 'p1.json')])) == 2, 'P11 CLI: istniejacy plik wyniku -> kod 2 (bez nadpisania, nie 1)')
sprawdz(SV.main([str(pz), '--profil', PR]) == 64 and SV.main([str(pz), '--kontrakt', str(KC), '--punkt', 'K0-baza']) == 64,
        'P12 CLI: profil bez kontraktu/punktu albo kontrakt bez profilu -> 64')
pz3 = ROB / 'p-mig-naruszenie'
M.zapisz_migawke(V.SwiatV6(SW, G0, stan_nad={'direct_map_aktywny': b'\x00'}).migawka('K0-baza', 0, _KC), pz3)
sprawdz(SV.main([str(pz3), '--profil', PR, '--kontrakt', str(KC), '--punkt', 'K0-baza', '--wyjscie', str(ROB / 'p3.json')]) == 1 and
        json.loads((ROB / 'p3.json').read_text())['status'] == 'NARUSZENIE', 'P13 CLI: hhdm = 0 przy profilu -> kod 1 NARUSZENIE')
_mt = S0.migawka('K0-baza', 0, _KC)
_mt['obszary']['stan-v6'] = _mt['obszary']['stan-v6'][:-1]
_mt['zrodla']['stan-v6']['dlugosc'] -= 1
pz4 = ROB / 'p-mig-obciete'
M.zapisz_migawke(_mt, pz4)
sprawdz(SV.main([str(pz4), '--profil', PR, '--kontrakt', str(KC), '--punkt', 'K0-baza']) == 2, 'P14 obciete dane stanu -> kod 2')

# ======================================================================== Z*: decyzja koncowa na rzeczywistej sesji (D3)
ART = ROB / 'art'
ART.mkdir()
pliki = {}
import elf_v6_obs_r as ELX   # noqa: E402 - V6-OBS-R: kontekst obserwacji wymaga ELF (syntetyczny, .symtab + .debug_frame)
ELF_SYNT, _ = ELX.zbuduj(ROB / 'elf-synt')
for k, n in (('elf_sha256', 'jadro.elf'), ('stripped_sha256', 'jadro.stripped'), ('iso_sha256', 'obraz.iso'), ('efi_sha256', 'brb.efi')):
    (ART / n).write_bytes(ELF_SYNT.read_bytes() if k == 'elf_sha256' else f'atrapa {n} KVM3-V6-AUD-R'.encode())
    pliki[k] = str(ART / n)
sha = {k: hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest() for k, p in pliki.items()}
PUNKTY3 = ('K0-baza', 'K1-A-B-zywe', 'K2-koniec')
PLAN3 = ('PELNY', 'PELNY', 'TYLKO_STAN')
POL3 = A6.Polityka('TEST-3-punkty', PUNKTY3, PLAN3)
SWZ = V.nowy_swiat()
g0 = V.gosc_k0(SWZ)
g1 = V.gosc_nast(g0, 1, 'K1-A-B-zywe', V.REKORDY_K1)
g2 = V.gosc_nast(g1, 2, 'K2-koniec', (), tryb=2)
swiaty = [V.SwiatV6(SWZ, g, elf_sha256=sha['elf_sha256']) for g in (g0, g1, g2)]
UKL = ART / 'uklad.json'
UKL.write_text(json.dumps(swiaty[0].n.u, sort_keys=True))
zmiany = dict(stripped_sha256=sha['stripped_sha256'], iso_sha256=sha['iso_sha256'], efi_sha256=sha['efi_sha256'],
              adapter_sha256=hashlib.sha256((MODULY / 'sesja_kvm3_6s5a.py').read_bytes()).hexdigest(), sesja='kvm-3-v6-test')
KAT, KP, roz, kroki, PZ = V.sesja(ROB / 'sesja', swiaty, PUNKTY3, list(PLAN3), **zmiany)
sprawdz(roz['werdykt_przechwycenia'] == 'KOMPLETNE' and kroki == (1, 1, 1), 'Z0 adapter: 3 punkty przechwycone', [roz, [r.get('blad') for r in PZ.rekordy]])
d, kod = A6.wykonaj(KAT, KP, pliki, UKL, POL3)
REJ = KAT / 'akceptacja' / 'rejestr.json'
rej = json.loads(REJ.read_text())
sprawdz(len(rej['wpisy']) == 8 and all(w['status'] == 'WYKONANE' for w in rej['wpisy']) and rej['artefakty']['bledy'] == [],
        'Z1 wykonaj: pelny inwentarz 3 audyty + 3 walidacje stanu + 2 atrybucje, artefakty zgodne z kontraktem',
        [(w['id'], w['status'], w.get('kod'), w.get('wyjscie_procesu', '')[-200:]) for w in rej['wpisy']])
sprawdz(d['werdykt'] == 'ODRZUCONE' and kod == 1 and d['przechwycenie'] == 'KOMPLETNE' and
        all('IST' in x or 'audyt FAIL' in x for x in d['naruszenia']) and d['liczniki']['stan_zwalidowany'] == 3 and
        d['liczniki']['przedzialy_sledzone'] == 1 and d['liczniki']['przedzialy_stanowe'] == 1 and d['liczniki']['ist_pass'] == 0,
        'Z2 rzeczywista sciezka: jedynym powodem odrzucenia jest IST fikstury (FAIL) - polityka bez wyjatku IST', d)
_dn = A6.decyduj(KAT, KP)[0]
sprawdz(d['werdykt'] != 'AKCEPTACJA-NATYWNA' and _dn['werdykt'] != 'AKCEPTACJA-NATYWNA' and
        any('punkty != polityka' in x for x in _dn['braki']),
        'Z3 dane syntetyczne nigdy nie daja AKCEPTACJA-NATYWNA (polityka natywna: kontrakt != 12 punktow)')


def ist_model_testowy(kat):
    """WYLACZNIE TEST: model IST dla fikstury bez GDT/TSS/IDT - audyty z jedynym powodem IST FAIL -> PASS; rejestr
    (kod, SHA-256) uaktualniony. Nie istnieje w narzedziach; nie moze dac AKCEPTACJA-NATYWNA."""
    rj = json.loads((kat / 'akceptacja/rejestr.json').read_text())
    for w in rj['wpisy']:
        if w['rodzaj'] != 'audyt':
            continue
        p = pathlib.Path(w['wyjscie'])
        o = json.loads(p.read_text())
        assert o['werdykt'] == 'FAIL' and o['werdykt_audytu'] == 'PASS' and o['wynik']['inspekcja_ist']['werdykt'] == 'FAIL'
        o['wynik']['inspekcja_ist']['werdykt'] = 'PASS'
        o['wynik']['werdykt_akceptacji'] = o['werdykt'] = 'PASS'
        p.write_text(json.dumps(o, indent=1))
        w['kod'], w['wyjscie_sha256'] = 0, A6.sha256_pliku(p)
    (kat / 'akceptacja/rejestr.json').write_text(json.dumps(rj, indent=1))


ist_model_testowy(KAT)
d, kod = A6.decyduj(KAT, KP, POL3)
sprawdz(d['werdykt'] == 'AKCEPTACJA-TESTOWA' and kod == 0 and d['liczniki'] == d['liczniki_wymagane'] and
        d['liczniki']['kontekst_obserwacji'] == 3 and all(x['wynik'] is True and x['sciezka'] == 'A' for x in d['kontekst'].values()),
        'Z4 model IST testowy: komplet wynikow -> AKCEPTACJA-TESTOWA (polityka testowa, nigdy NATYWNA)', d)
sprawdz(A6.decyduj(KAT, KP, copy.copy(POL3))[0]['werdykt'] == 'AKCEPTACJA-TESTOWA' and
        A6.decyduj(KAT, KP)[0]['werdykt'] != 'AKCEPTACJA-NATYWNA', 'Z4b etykieta NATYWNA wylacznie dla stalej polityki natywnej')

# --- odrzucenia: kazdy przypadek na tym samym katalogu, z przywroceniem plikow
WYN = KAT / 'akceptacja'
KOPIA = {p: p.read_bytes() for p in WYN.iterdir()}


def przywroc():
    for p in list(WYN.iterdir()):
        if p not in KOPIA:
            p.unlink()
    for p, b in KOPIA.items():
        p.write_bytes(b)


def rj_edytuj(f):
    o = json.loads(REJ.read_text())
    f(o)
    REJ.write_text(json.dumps(o, indent=1))


def wynik_edytuj(ident, f, kod=None):
    """Zmiana pliku wyniku + rejestr zaktualizowany (SHA-256 i ew. kod) - symuluje wynik wytworzony inaczej."""
    o = json.loads(REJ.read_text())
    w = next(x for x in o['wpisy'] if x['id'] == ident)
    p = pathlib.Path(w['wyjscie'])
    nowy = f(json.loads(p.read_text()))
    p.write_text(nowy if isinstance(nowy, str) else json.dumps(nowy, indent=1))
    w['wyjscie_sha256'] = A6.sha256_pliku(p)
    if kod is not None:
        w['kod'] = kod
    REJ.write_text(json.dumps(o, indent=1))


def przypadek(opis, przygotuj, werdykt='NIEKOMPLETNE', fraza=None):
    przywroc()
    przygotuj()
    d, kod = A6.decyduj(KAT, KP, POL3)
    powody = d.get('braki', []) + d.get('naruszenia', [])
    trafiony = fraza is None or any(fraza in x for x in powody)
    sprawdz(d['werdykt'] == werdykt and kod == A6.KOD_DECYZJI[werdykt] and trafiony, f'Z5 {opis} -> {werdykt}',
            {'werdykt': d['werdykt'], 'powody': powody[:5]})
    przywroc()


def ustaw(o, sciezka, v):
    x = o
    for k in sciezka[:-1]:
        x = x[k]
    if v is KeyError:
        x.pop(sciezka[-1])
    else:
        x[sciezka[-1]] = v
    return o


przypadek('brak audytu punktu (wpis usuniety z rejestru)', lambda: rj_edytuj(lambda o: o['wpisy'].pop(2)), fraza='audyt-01: brak wyniku')
przypadek('brak walidacji stanu punktu (plik usuniety)', lambda: (WYN / 'stan-01-K1-A-B-zywe.json').unlink(), fraza='brak pliku wyniku')
przypadek('brak wyniku IST', lambda: wynik_edytuj('audyt-02', lambda o: ustaw(o, ('wynik', 'inspekcja_ist'), KeyError)),
          fraza='brak wyniku inspekcji IST')
przypadek('IST FAIL', lambda: wynik_edytuj('audyt-01', lambda o: ustaw(o, ('wynik', 'inspekcja_ist', 'werdykt'), 'FAIL')),
          'ODRZUCONE', 'inspekcja IST FAIL')
przypadek('zduplikowany wynik punktu', lambda: rj_edytuj(lambda o: o['wpisy'].insert(1, copy.deepcopy(o['wpisy'][0]))), fraza='zduplikowany')
przypadek('wynik skopiowany z innego punktu (identyczny)', lambda: wynik_edytuj('audyt-01', lambda o: (WYN / 'audyt-00-K0-baza.json').read_text()),
          fraza='skopiowany')
przypadek('wynik skopiowany z innego punktu (zmieniony bajtowo)',
          lambda: wynik_edytuj('stan-01', lambda o: (WYN / 'stan-00-K0-baza.json').read_text() + ' '), fraza='manifest migawki')
przypadek('inna sesja w rejestrze', lambda: rj_edytuj(lambda o: o.__setitem__('sesja', 'kvm-3-v5')), fraza='inna sesja')
przypadek('inny kontrakt w wyniku stanu', lambda: wynik_edytuj('stan-00', lambda o: ustaw(o, ('kontrakt', 'sha256'), 'f' * 64)),
          fraza='kontrakt / punkt oczekiwany')
przypadek('inny kontrakt w wyniku atrybucji', lambda: wynik_edytuj('atrybucja-00-01', lambda o: ustaw(o, ('tozsamosc_wyniku', 'kontrakt', 'sha256'), 'e' * 64)),
          fraza='kontrakt / tryb')
przypadek('kolejnosc przedzialow w rejestrze zamieniona', lambda: rj_edytuj(lambda o: o['wpisy'].__setitem__(slice(6, 8), o['wpisy'][6:8][::-1])),
          fraza='inwentarz')
przypadek('atrybucja z odwrocona para migawek', lambda: wynik_edytuj('atrybucja-00-01', lambda o: ustaw(
    o, ('tozsamosc_wyniku',), dict(o['tozsamosc_wyniku'], przed=o['tozsamosc_wyniku']['po'], po=o['tozsamosc_wyniku']['przed']))),
    fraza='manifest migawki')


def stanowy(o):
    o['werdykt_atrybucji'] = 'WYJASNIONE-STANOWO'
    o['historia_zdarzen'] = dict(o['historia_zdarzen'], status='CELOWO_NIEZBIERANA', tryb='TYLKO_STAN')
    return o


przypadek('przedzial stanowy poza ostatnim (K0->K1)', lambda: wynik_edytuj('atrybucja-00-01', stanowy, kod=4), fraza='nieoczekiwany przedzial stanowy')
przypadek('przedzial sledzony: WYJASNIONE przy historii NIEKOMPLETNA', lambda: wynik_edytuj(
    'atrybucja-00-01', lambda o: ustaw(o, ('historia_zdarzen', 'status'), 'NIEKOMPLETNA')), fraza='bez kompletnej historii')
przypadek('przedzial sledzony: WYJASNIONE bez zdarzen', lambda: wynik_edytuj(
    'atrybucja-00-01', lambda o: ustaw(o, ('zdarzenia',), None)), fraza='bez kompletnej historii')
przypadek('ostatni przedzial: brak dowodu stanu (magazyn)', lambda: wynik_edytuj(
    'atrybucja-01-02', lambda o: ustaw(o, ('historia_zdarzen', 'magazyn'), KeyError)), fraza='bez obowiazkowego dowodu stanu')
przypadek('ostatni przedzial: braki przy WYJASNIONE-STANOWO', lambda: wynik_edytuj(
    'atrybucja-01-02', lambda o: ustaw(o, ('braki',), ['x'])), fraza='bez obowiazkowego dowodu stanu')
przypadek('ostatni przedzial: brak struktury tablic', lambda: wynik_edytuj(
    'atrybucja-01-02', lambda o: ustaw(o, ('tablice_po',), None)), fraza='bez obowiazkowego dowodu stanu')
przypadek('ostatni przedzial: WYJASNIONE zamiast stanowego', lambda: wynik_edytuj(
    'atrybucja-01-02', lambda o: ustaw(o, ('werdykt_atrybucji',), 'WYJASNIONE'), kod=0), fraza='wylacznie stanowy')
przypadek('ostatni przedzial: brak walidacji stanu K2', lambda: (WYN / 'stan-02-K2-koniec.json').unlink(), fraza='stan-02')
przypadek('przechwycenie kompletne + nieudany audyt', lambda: wynik_edytuj(
    'audyt-01', lambda o: ustaw(ustaw(o, ('werdykt',), 'FAIL'), ('wynik', 'werdykt_akceptacji'), 'FAIL'), kod=1), 'ODRZUCONE', 'audyt FAIL')
przypadek('kod 0 przy werdykcie FAIL (niezgodnosc)', lambda: wynik_edytuj('audyt-01', lambda o: ustaw(o, ('werdykt',), 'FAIL')),
          fraza='niezgodny z werdyktem')
przypadek('kod 0 przy stanie NARUSZENIE', lambda: wynik_edytuj('stan-01', lambda o: ustaw(o, ('status',), 'NARUSZENIE')),
          fraza='niezgodny z werdyktem')
przypadek('kod 1 przy atrybucji WYJASNIONE', lambda: rj_edytuj(lambda o: o['wpisy'][6].__setitem__('kod', 1)), fraza='niezgodny z werdyktem')
przypadek('nieznany werdykt', lambda: wynik_edytuj('audyt-00', lambda o: ustaw(o, ('werdykt',), 'OK')), fraza='nieznany werdykt')
przypadek('znieksztalcony plik wyniku', lambda: wynik_edytuj('stan-01', lambda o: '{"status": "ZWALIDOWANE", '), fraza='niepoprawny JSON')
przypadek('wynik historyczny (inna migawka)', lambda: wynik_edytuj('audyt-01', lambda o: ustaw(o, ('manifest_sha256',), '0' * 64)),
          fraza='manifest migawki')
przypadek('rejestr historyczny (inny kontrakt)', lambda: rj_edytuj(lambda o: ustaw(o, ('kontrakt', 'sha256'), '1' * 64)), fraza='inna sesja / kontrakt')
przypadek('podmiana pliku po wykonaniu (SHA-256 != rejestr)', lambda: (WYN / 'stan-00-K0-baza.json').write_text(
    (WYN / 'stan-00-K0-baza.json').read_text() + '\n'), fraza='podmiana')
przypadek('brak rejestru przy komplecie plikow PASS', lambda: REJ.unlink(), fraza='rejestr wykonania')
przypadek('przechwycenie kompletne, brak wszystkich wynikow', lambda: [p.unlink() for p in WYN.iterdir() if p.name != 'rejestr.json'],
          fraza='brak pliku wyniku')
przypadek('polecenie w rejestrze zamienione', lambda: rj_edytuj(lambda o: o['wpisy'][1]['argv'].__setitem__(2, '--bez-profilu')), fraza='zamiana')
przypadek('weryfikacja artefaktow nieudana', lambda: rj_edytuj(lambda o: o['artefakty'].__setitem__('bledy', ['x'])), fraza='artefaktow')
przypadek('profil walidacji pominiety', lambda: wynik_edytuj('stan-02', lambda o: ustaw(ustaw(o, ('profil',), None), ('status',), 'ZDEKODOWANE')),
          fraza='dekodowanie nie jest walidacja')
# --- V6-OBS-R: kontekst obserwacji weryfikowany niezaleznie od adaptera (dowody punktu w katalogu sesji)
PK1 = KAT / 'punkt-01-K1-A-B-zywe.json'
_pk1 = PK1.read_bytes()


def pk_edytuj(f):
    o = json.loads(_pk1)
    f(o)
    PK1.write_text(json.dumps(o, indent=1))


def przypadek_pk(opis, f, werdykt, fraza):
    try:
        przypadek(opis, lambda: pk_edytuj(f), werdykt, fraza)
    finally:
        PK1.write_bytes(_pk1)


def rip_zegara(o):
    o['rejestry_surowe'] = re.sub(r'RIP=[0-9a-f]{16}', 'RIP=000000000011b9d5', o['rejestry_surowe'])
    o['rejestry']['RIP'] = '0x11b9d5'
    o['spojnosc'] = {k: True for k in o['spojnosc']}
    o['kontekst'] = {'wynik': True, 'sciezka': 'B'}
    o['rip_opis'] = 'hpet_odczytaj_tick() (powrot do diag6s5a_okno_audytu na stosie)'


przypadek_pk('kontekst: RIP spoza okna + sfabrykowane pola adaptera (spojnosc / kontekst)', rip_zegara, 'ODRZUCONE',
             'kontekst K1-A-B-zywe')
przypadek_pk('kontekst: rejestry rekordu != surowe', lambda o: o['rejestry'].__setitem__('RIP', '0x11b9d5'), 'ODRZUCONE',
             'kontekst K1-A-B-zywe')
przypadek_pk('kontekst: surowe rejestry niejednoznaczne', lambda o: o.__setitem__('rejestry_surowe', o['rejestry_surowe'] + 'RIP=0000000000000000\n'),
             'NIEKOMPLETNE', 'kontekst K1-A-B-zywe')
_elf_inny = ART / 'jadro-inny.elf'          # poprawny ELF o tych samych symbolach, inny SHA-256 niz kontrakt
_elf_inny.write_bytes(ELF_SYNT.read_bytes() + b'\0')
przypadek('kontekst: ELF z rejestru != kontrakt', lambda: rj_edytuj(lambda o: o['artefakty']['elf_sha256'].__setitem__(
    'sciezka', str(_elf_inny))), 'NIEKOMPLETNE', 'kontekst obserwacji')
_st1 = KAT / 'stos-01-K1-A-B-zywe.bin'
_st1b = _st1.read_bytes()
try:
    przypadek('kontekst: plik stosu punktu podmieniony (SHA-256 != rekord)', lambda: _st1.write_bytes(bytes(x ^ 0xff for x in _st1b)),
              'NIEKOMPLETNE', 'kontekst K1-A-B-zywe')
    przypadek('kontekst: plik stosu punktu usuniety', lambda: _st1.unlink(), 'NIEKOMPLETNE', 'kontekst K1-A-B-zywe')
finally:
    _st1.write_bytes(_st1b)
_niek = KAT / 'NIEKOMPLETNA-01-K1-A-B-zywe'
przypadek('dodatkowe niekompletne przechwycenie w sesji', lambda: _niek.mkdir(), fraza='niekompletne / nieudane')
if _niek.exists():
    _niek.rmdir()
przywroc()
d, kod = A6.decyduj(KAT, KP, POL3)
sprawdz(d['werdykt'] == 'AKCEPTACJA-TESTOWA', 'Z6 po przywroceniu: decyzja powtarzalna (tylko odczyt)', d.get('braki'))
e = blad(lambda: A6.wykonaj(KAT, KP, pliki, UKL, POL3))
sprawdz(isinstance(e, FileExistsError) and A6.main(['wykonaj', '--katalog', str(KAT), '--kontrakt', str(KP), '--elf', pliki['elf_sha256'],
                                                    '--stripped', pliki['stripped_sha256'], '--iso', pliki['iso_sha256'],
                                                    '--efi', pliki['efi_sha256'], '--uklad', str(UKL)]) == 2,
        'Z7 ponowne wykonanie: istniejacy katalog wynikow -> odmowa (wynik historyczny nie zasila sesji)')
# ======================================================================== ZB*: V6-OBS-R - pelna integracja SCIEZKI B
# Rzeczywisty adapter (atrapa QMP) -> surowe rejestry + bajty stosu + migawka -> wykonaj (35/8 polecen offline) ->
# rejestr -> decyduj (niezalezna weryfikacja kontekstu kontekst_v6_6s5a) -> AKCEPTACJA-TESTOWA. Kontekst NIE jest
# wpisywany recznie: ustala go kod produkcyjny. Przypadki negatywne: dowody po przechwyceniu zmienione tak, jak
# zostawilby je wadliwy adapter - rekord adaptera ('kontekst.wynik' True) pozostaje, decyzja musi go zignorowac.
_ES, _SYM = ELX.zbuduj(ROB / 'elf-synt-b')
assert hashlib.sha256(_ES.read_bytes()).digest() == hashlib.sha256(ELF_SYNT.read_bytes()).digest()
import awaryjne_6s5a as _AW  # noqa: E402
_ELF_B = _AW.Elf(ELF_SYNT.read_bytes())
_RSP, _NS = 0xD80000, _SYM['czas_monotoniczny_ns']
_RA_OKNA = (_SYM['okno_ra2'], _SYM['okno_ra1'], _SYM['okno_ra2'])


def _stos(slowa):
    return (b''.join(x.to_bytes(8, 'little') for x in slowa) + bytes(512))[:512]


def _swiat_b(g, ra_okna):
    return V.SwiatV6(SWZ, g, elf_sha256=sha['elf_sha256'],
                     mapowanie=lambda n, s, b=_stos([_SYM['ns_ra'], ra_okna, 0x1111, 0x2222, _NS]): n.blok(_RSP, b),
                     qmp_kw={'rip': _SYM['hpet_ret'], 'ogolne': {'R12': _NS}})


swiaty_b = [_swiat_b(g, r) for g, r in zip((g0, g1, g2), _RA_OKNA)]
KATB, KPB, rozb, krokib, _ = V.sesja(ROB / 'sesja-b', swiaty_b, PUNKTY3, list(PLAN3), elf=_ELF_B, elf_sciezka=ELF_SYNT.resolve(),
                                     **dict(zmiany, sesja='kvm-3-v6-test-b'))
PKB = [json.loads((KATB / f'punkt-{i:02d}-{p}.json').read_text()) for i, p in enumerate(PUNKTY3)]
sprawdz(rozb['werdykt_przechwycenia'] == 'KOMPLETNE' and krokib == (1, 1, 1) and
        all(x['kontekst']['sciezka'] == 'B' and x['kontekst']['wynik'] is True and x['stos'] and
            (KATB / x['stos']['plik']).is_file() for x in PKB),
        'ZB0 adapter: 3 punkty, RIP w hpet (poza oknem), sciezka B, stos zachowany', [(x['status'], x.get('blad')) for x in PKB])
UKLB = ART / 'uklad-b.json'
UKLB.write_text(json.dumps(swiaty_b[0].n.u, sort_keys=True))
db, kodb = A6.wykonaj(KATB, KPB, pliki, UKLB, POL3)
rejb = json.loads((KATB / 'akceptacja/rejestr.json').read_text())
sprawdz(len(rejb['wpisy']) == 8 and all(w['status'] == 'WYKONANE' for w in rejb['wpisy']) and rejb['artefakty']['bledy'] == [] and
        db['liczniki']['kontekst_obserwacji'] == 3 and all('IST' in x or 'audyt FAIL' in x for x in db['naruszenia']),
        'ZB1 wykonaj: pelny inwentarz offline, kontekst 3/3 (jedyne odrzucenie: IST fikstury)', [db.get('braki'), db.get('naruszenia')])
ist_model_testowy(KATB)
db, kodb = A6.decyduj(KATB, KPB, POL3)
sprawdz(db['werdykt'] == 'AKCEPTACJA-TESTOWA' and kodb == 0 and db['liczniki'] == db['liczniki_wymagane'] and
        db['liczniki']['kontekst_obserwacji'] == 3 and
        all(x['wynik'] is True and x['sciezka'] == 'B' and len(x['krawedzie']) == 2 and
            len(x['tlumaczenie']['strony']) == 1 and len(x['tlumaczenie']['strony'][0]['wpisy']) == 4 for x in db['kontekst'].values()),
        'ZB2 decyduj: sciezka B w 3/3 punktach (2 krawedzie, translacja 4 poziomow) -> AKCEPTACJA-TESTOWA', db)
sprawdz(A6.decyduj(KATB, KPB)[0]['werdykt'] != 'AKCEPTACJA-NATYWNA', 'ZB3 dane syntetyczne sciezki B nigdy nie daja AKCEPTACJA-NATYWNA')
_PB1 = KATB / 'punkt-01-K1-A-B-zywe.json'
_PB1B = _PB1.read_bytes()
_ST = {p: p.read_bytes() for p in KATB.glob('stos-*.bin')}
WYNIKI_B = {'pozytywny': {'werdykt': db['werdykt'], 'kod': kodb, 'liczniki': db['liczniki'],
                          'kontekst': {k: {'wynik': v['wynik'], 'sciezka': v['sciezka'],
                                           'adresy_powrotu': [e['adres_powrotu'] for e in v['krawedzie']],
                                           'pa': [s['pa'] for s in v['tlumaczenie']['strony']]} for k, v in db['kontekst'].items()}},
            'negatywne': []}


def przypadek_b(opis, f, werdykt, fraza):
    """Zmiana dowodow punktu K1 (rekord adaptera z 'kontekst.wynik' True zostaje), pelne decyduj, przywrocenie."""
    try:
        o = json.loads(_PB1B)
        f(o)
        _PB1.write_text(json.dumps(o, indent=1))
        assert json.loads(_PB1.read_text())['kontekst']['wynik'] is True
        d, kod = A6.decyduj(KATB, KPB, POL3)
        powody = d.get('braki', []) + d.get('naruszenia', [])
        WYNIKI_B['negatywne'].append({'przypadek': opis, 'werdykt': d['werdykt'], 'kod': kod,
                                      'kontekst_K1': d['kontekst'].get('K1-A-B-zywe', {}).get('opis'),
                                      'liczniki_kontekst': d['liczniki']['kontekst_obserwacji']})
        sprawdz(d['werdykt'] == werdykt and kod == A6.KOD_DECYZJI[werdykt] and any(fraza in x for x in powody) and
                d['liczniki']['kontekst_obserwacji'] == 2,
                f'ZB4 {opis} -> {werdykt} (wynik adaptera True zignorowany)', {'werdykt': d['werdykt'], 'powody': powody[:4]})
    finally:
        _PB1.write_bytes(_PB1B)
        for p in list(KATB.glob('stos-*.bin')):
            if p not in _ST:
                p.unlink()
        for p, b in _ST.items():
            p.write_bytes(b)


def _bez_stosu(o):
    (KATB / o['stos']['plik']).unlink()
    o.pop('stos')


def _obcy(o):
    b = _stos([_SYM['ns_ra'], _SYM['obcy_ra'], 0x1111, 0x2222, _NS, 0, _SYM['okno_ra2']])
    (KATB / o['stos']['plik']).write_bytes(b)
    o['stos'].update(sha256=hashlib.sha256(b).hexdigest(), dlugosc=len(b))


def _zle_pa(o):
    s = o['stos']['strony'][0]
    s['pa'] = hex(int(s['pa'], 16) + 0x1000)


def _cudzy(o):
    o['stos'] = json.loads((KATB / 'punkt-00-K0-baza.json').read_text())['stos']


przypadek_b('brak dowodu stosu (rekord i plik usuniete)', _bez_stosu, 'NIEKOMPLETNE', 'brak dowodu stosu')
przypadek_b('wywolujacy zegar niezwiazany z oknem (obcy_wolajacy), adres okna glebiej na stosie', _obcy, 'NIEKOMPLETNE',
            'kontekst K1-A-B-zywe: B:')
przypadek_b('niespojna translacja fizyczna strony stosu (PA != tablice migawki)', _zle_pa, 'ODRZUCONE', 'K5')
przypadek_b('stos innej obserwacji (rekord i plik punktu K0)', _cudzy, 'ODRZUCONE', 'innej obserwacji')
przypadek_b('stos innej sesji', lambda o: o['stos'].update(sesja='kvm-3-v6-test'), 'ODRZUCONE', 'innej obserwacji')
sprawdz(A6.decyduj(KATB, KPB, POL3)[0]['werdykt'] == 'AKCEPTACJA-TESTOWA', 'ZB5 po przywroceniu: decyzja sciezki B powtarzalna')
(ROB / 'integracja-sciezki-b.json').write_text(json.dumps(WYNIKI_B, indent=1, ensure_ascii=False) + '\n')

# artefakty / narzedzia niezgodne: wykonaj odmawia PRZED audytami
K2 = ROB / 'sesja-2'
K2.mkdir()
(ART / 'obraz.iso').write_bytes(b'inny obraz')
d, kod = A6.wykonaj(K2, KP, pliki, UKL, POL3)
sprawdz(kod == 2 and any('iso_sha256' in x for x in d.get('powody', [])) and not (K2 / 'akceptacja').exists(),
        'Z8 artefakt niezgodny z kontraktem -> odmowa przed audytami', d)
(ART / 'obraz.iso').write_bytes(b'atrapa obraz.iso KVM3-V6-AUD-R')
_k = json.loads(KP.read_text())
_k['narzedzia']['pliki']['akceptacja_kvm3v6.py'] = '0' * 64
KP2 = ROB / 'kontrakt-zly-manifest.json'
F.kontrakt_do_pliku(_k, KP2)
K2b = ROB / 'sesja-2b'
K2b.mkdir()
d, kod = A6.wykonaj(K2b, KP2, pliki, UKL, POL3)
sprawdz(kod == 2 and any('akceptacja_kvm3v6.py' in x for x in d.get('powody', [])) and not (K2b / 'akceptacja').exists(),
        'Z9 implementacja akceptacji spoza manifestu kontraktu -> odmowa (brak cichego uzycia niezmanifestowanej wersji)', d)
del _k['narzedzia']['pliki']['akceptacja_kvm3v6.py']
KP3 = ROB / 'kontrakt-bez-akceptacji.json'
F.kontrakt_do_pliku(_k, KP3)
K2c = ROB / 'sesja-2c'
K2c.mkdir()
d, kod = A6.wykonaj(K2c, KP3, pliki, UKL, POL3)
sprawdz(kod == 2 and any('akceptacja_kvm3v6.py' in x for x in d.get('powody', [])) and not (K2c / 'akceptacja').exists(), 'Z10 manifest kontraktu bez narzedzia akceptacji -> odmowa', d)

# ======================================================================== K*: polityka, adapter, manifest
PN = A6.POLITYKA_NATYWNA_V6
sprawdz(PN.nazwa == 'kvm3-v6-pozytywna-natywna-obs-r' and A6.POLITYKA_HISTORYCZNA_V6 == 'kvm3-v6-pozytywna-natywna' and
        S.LANCUCH_AKCEPTACJI == 'kvm3v6-obs-r-1', 'K0 V6-OBS-R: nowa tozsamosc polityki i lancucha (historyczna zachowana jako stala)')
sprawdz(len(PN.punkty) == 12 and PN.punkty[0] == 'K0-baza' and PN.punkty[10] == 'K5-po-aktywacjach-regionow' and PN.punkty[11] == 'K6-koniec' and
        sum(1 for *_, s in PN.przedzialy() if s == 'PELNY') == 10 and
        [(a, b) for _, a, b, s in PN.przedzialy() if s == 'TYLKO_STAN'] == [('K5-po-aktywacjach-regionow', 'K6-koniec')],
        'K1 polityka natywna: 12 punktow, 11 przedzialow, 10 sledzonych do K5, 1 stanowy K5->K6')
sprawdz(isinstance(blad(lambda: A6.Polityka('x', ('a', 'b', 'c'), ('PELNY', 'TYLKO_STAN', 'PELNY'))), ValueError) and
        isinstance(blad(lambda: A6.Polityka('x', ('a', 'b'), ('TYLKO_STAN', 'PELNY'))), ValueError),
        'K2 polityka: TYLKO_STAN poza ostatnim przedzialem -> odrzucona')
sprawdz({f.name for f in __import__('dataclasses').fields(A6.Polityka)} == {'nazwa', 'punkty', 'sledzenie', 'rodzaj_artefaktu', 'format_diag'} and
        A6.main(['decyduj', '--katalog', str(KAT), '--kontrakt', str(KP), '--bez-ist']) == 64,
        'K3 brak przelacznika wylaczajacego IST (pola polityki, CLI)')
_kn = dict(json.loads(KP.read_text()), punkty=list(PN.punkty), sledzenie=['PELNY'] * 5 + ['TYLKO_STAN'] + ['PELNY'] * 6)
sprawdz(any('plan' in x for x in A6.kontrola_kontraktu(_kn, PN)) and A6.kontrola_kontraktu(dict(_kn, sledzenie=list(PN.sledzenie)), PN) == [] and
        A6.kontrola_kontraktu(dict(_kn, sledzenie=list(PN.sledzenie), punkty=list(PN.punkty[:-1])), PN),
        'K4 kontrakt != polityka natywna (plan / brak punktu) -> odrzucony; zgodny -> przyjety')
inw = A6.polecenia(KAT, KP)
sprawdz(len(inw) == 35 and [x['id'] for x in inw if x['rodzaj'] == 'stan'] == [f'stan-{i:02d}' for i in range(12)] and
        all('--profil' in x['argv'] and 'pozytywny-v6' in x['argv'] for x in inw if x['rodzaj'] == 'stan') and
        all('640' in x['argv'] for x in inw if x['rodzaj'] == 'audyt'),
        'K5 inwentarz natywny: 12 audytow (640 MiB) + 12 walidacji stanu (profil) + 11 atrybucji = 35')
od = PZ.audyty_odroczone(KP)
sprawdz(od[0][:2] == ['akceptacja_kvm3v6.py', 'wykonaj'] and len(od) == 2 and len(od[1]['inwentarz_wymagany']) == 35,
        'K6 adapter (format 5): audyty odroczone = obowiazkowy lancuch akceptacji (stan nie jest krokiem recznym)', od)
_ktx4 = S.Kontekst(json.loads(KP.read_text()), dict(swiaty[0].n.u, diag=dict(F.UKLAD_DIAG4), stan_v6=None), {}, {}, [])
_P4 = S.Przechwytywanie(None, KAT, _ktx4, lambda: '')
_P4.rekordy = [{'punkt': 'K0-baza', 'numer': 0, 'status': 'PRZECHWYCONY', 'migawka': 'migawka-00-K0-baza'},
               {'punkt': 'K1-A-B-zywe', 'numer': 1, 'status': 'PRZECHWYCONY', 'migawka': 'migawka-01-K1-A-B-zywe'}]
od4 = _P4.audyty_odroczone(KP)
sprawdz([x[0] for x in od4] == ['audyt_offline_6s5a.py', 'audyt_offline_6s5a.py', 'atrybucja_tablic_6s5a.py'],
        'K7 adapter (format 4, historyczny): lista polecen bez zmian', od4)
mn = MN.zbuduj()
sprawdz('akceptacja_kvm3v6.py' in mn['pliki'] and 'stan_v6_6s5a.py' in mn['pliki'] and 'akceptacja_kvm3v6.py' in mn['wejscia'] and
        MN.sprawdz(mn) == [], 'K8 manifest narzedzi: narzedzie akceptacji i walidator stanu w manifeście')
_mn = copy.deepcopy(mn)
del _mn['pliki']['akceptacja_kvm3v6.py']
_mn['wejscia'] = [x for x in _mn['wejscia'] if x != 'akceptacja_kvm3v6.py']
sprawdz(any('akceptacja_kvm3v6.py' in x for x in MN.sprawdz(_mn)), 'K9 manifest bez narzedzia akceptacji -> zaleznosc spoza manifestu (adapter)')
print(f'[KVM3-V6-AUD-R] ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
