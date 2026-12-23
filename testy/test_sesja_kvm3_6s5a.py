#!/usr/bin/env python3
"""Faza 6-S.5a-AUD-R: testy adaptera sesji KVM-3 (sesja_kvm3_6s5a) na deterministycznych atrapach QMP. BEZ QEMU.

S1 szczesliwa sciezka (stop -> weryfikacja -> nowy czytnik -> publikacja atomowa -> cont), tozsamosc migawki zgodna z
   kontraktem; S2 linia okna niekompletna; S3 punkty pominiete (okno minelo, dwa okna naraz, poza kolejnoscia, spoza
   kontraktu, QEMU nie dziala); S4 rejestry zdeformowane; S5 zly RIP / IF / CPL / CR3 / status; S6 RIP w funkcji
   zegara z / bez powrotu do okna; S7 niekompletne odczyty; S8 VM ruszyla w trakcie; S9 nieaktualny czytnik;
   S10 publikacja nieudana; S11 audyty odroczone; S12 tozsamosc artefaktow przed startem; S13 symbole okna z nm.
Uzycie: test_sesja_kvm3_6s5a.py KATALOG_ROBOCZY [KATALOG_MODULOW]
"""
import copy
import json
import os
import pathlib
import struct
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, sys.argv[2] if len(sys.argv) > 2 else str(KORZEN / 'narzedzia/brb'))
sys.path.insert(1, str(KORZEN / 'testy'))
import audyt_tablic as A  # noqa: E402
import migawka_6s5a as M  # noqa: E402
import sesja_kvm3_6s5a as S  # noqa: E402
import uklad_jadra_kvm3 as UK  # noqa: E402
import inspekcja_ist_6s5a as I  # noqa: E402
import fikstura_kvm3 as F  # noqa: E402

ROB = pathlib.Path(sys.argv[1])
ROB.mkdir(parents=True, exist_ok=False)
ok = fail = 0
OKNO = (0x12d400, 0x12d440)
OKNA = {S.FUNKCJA_OKNA: OKNO, 'czas_monotoniczny_ns()': (0x11ba70, 0x11bb70), 'hpet_odczytaj_tick()': (0x11b9d0, 0x11ba70)}
PUNKTY = ('K0-baza', 'K1-A-B-zywe', 'K2-po-zakonczeniu-A')


def _wyjatek(typ, e, tb):
    # wyjatek w testowanym kodzie = niespelniona wlasnosc (FAIL), nie blad infrastruktury
    import traceback
    miejsce = traceback.extract_tb(tb)[-1] if tb else None
    print(f'FAIL wyjatek {typ.__name__}: {e} @ {miejsce.filename.rsplit("/", 1)[-1] if miejsce else "?"}:{miejsce.lineno if miejsce else "?"}')
    print(f'[6S5A-AUD-R-SESJA] ok={ok} fail={fail + 1}')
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


N = F.Natywna(2, 20000)
SW = (N.s, N.wej)


def linie_punktu(n, nazwa, okno=True, koniec=False, nl=True):
    pid_k = {k: p for p, _, k in n.wej['procesy'] if k}
    l = [f'[6S5A-KVM] PUNKT {nazwa} SHM pid={pid_k[r[0]]} va={r[1]:#018x} pa={r[2]:#018x} wyc={1 if len(r) > 3 else 0} '
         f'przestrzen_pa={r[0]:#018x}\n' for r in n.wej['shm']]
    l.append(f'[6S5A-KVM] PUNKT {nazwa} SHM-REKORDOW={len(n.wej["shm"])} przestrzenie=2 baza_pa={n.wej["baza"]:#018x} '
             f'cr3={n.wej["baza"]:#018x}\n')
    if okno:
        l.append(f'[6S5A-KVM] PUNKT {nazwa} OKNO ms=4000' + ('\n' if nl else ''))
    if koniec:
        l.append(f'[6S5A-KVM] PUNKT {nazwa} KONIEC-OKNA pauza_ms=4000\n')
    return ''.join(l)


class Log:
    def __init__(self, t=''):
        self.t = t

    def __call__(self):
        return self.t


def ktx(n, punkty=PUNKTY, **zm):
    return S.Kontekst(n.kontrakt(punkty=punkty, **zm), n.u, OKNA, n.cpu(), n.wej['segmenty'])


def nowy_kat(nazwa):
    d = ROB / nazwa
    d.mkdir()
    return d


def polecenia(q):
    return [c for c, _ in q.dziennik]


def cont_po_odczytach(q):
    p = polecenia(q)
    ost = max((i for i, c in enumerate(p) if c in ('pmemsave', 'human-monitor-command')), default=-1)
    return p and p[0] == 'stop' and p[-1] == 'cont' and p.count('cont') == 1 and ost < len(p) - 1


def katalogi(d, pref):
    return sorted(x.name for x in d.iterdir() if x.name.startswith(pref))


# ---- S1 szczesliwa sciezka
d = nowy_kat('s1')
q = N.qmp()
log = Log(linie_punktu(N, 'K0-baza'))
P = S.Przechwytywanie(q, d, ktx(N), log)
sprawdz(P.krok() == 1, 'S1 jedno okno')
r = P.rekordy[0]
sprawdz(r['status'] == 'PRZECHWYCONY' and r['migawka'] == 'migawka-00-K0-baza' and (d / 'migawka-00-K0-baza').is_dir(),
        f'S1 przechwycony i opublikowany {r.get("status")} {r.get("blad")} {r.get("zrodla_niekompletne")}')
sprawdz(cont_po_odczytach(q), 'S1 kolejnosc: stop ... odczyty ... cont (jedno, ostatnie)')
sprawdz(not any(x.name.startswith('.staging') for x in d.iterdir()), 'S1 brak pozostalosci staging')
sprawdz(json.loads((d / 'punkt-00-K0-baza.json').read_text())['status'] == 'PRZECHWYCONY', 'S1 rekord punktu na dysku')
try:
    m = M.wczytaj_migawke(d / 'migawka-00-K0-baza')
except M.BladMigawki as e:
    print(f'FAIL S1 brak opublikowanej migawki: {e}')
    print(f'[6S5A-AUD-R-SESJA] ok={ok} fail={fail + 1}')
    sys.exit(1)
sprawdz(m['meta']['tryb'] == 'natywny' and m['meta']['artefakty']['punkt'] == 'K0-baza' and m['meta']['artefakty']['numer_punktu'] == 0,
        'S1 metadane natywne i punkt')
sprawdz(M.sprawdz_tozsamosc(m, N.kontrakt(punkty=PUNKTY), 'K0-baza') == [], f'S1 tozsamosc migawki == kontrakt {M.sprawdz_tozsamosc(m, N.kontrakt(punkty=PUNKTY), "K0-baza")}')
w = M.audytuj_migawke(m, tryb='natywny', kontrakt=N.kontrakt(punkty=PUNKTY), punkt='K0-baza')
sprawdz(w['werdykt'] == 'PASS' and w['tozsamosc']['zgodna'], f'S1 audyt (po VM) PASS, tozsamosc zgodna {w["werdykt"]} {w["braki"][:3]}')
sprawdz(P.krok() == 0 and P.rozliczenie()['werdykt_przechwycenia'] == 'NIEKOMPLETNE' and P.rozliczenie()['nieobsluzone'] == list(PUNKTY[1:]),
        'S1 rozliczenie: brakujace punkty kontraktu => NIEKOMPLETNE')
# ---- S2 linia okna bez konca wiersza nie jest rozpoznawana
d = nowy_kat('s2')
q = N.qmp()
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza', nl=False)))
sprawdz(P.krok() == 0 and not q.dziennik, 'S2 niekompletna linia: brak stop')
# ---- S3 pominiecia
d = nowy_kat('s3a')
q = N.qmp()
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza', koniec=True)))
P.krok()
sprawdz(P.rekordy[0]['status'] == 'POMINIETY' and not katalogi(d, 'migawka') and cont_po_odczytach(q),
        'S3a okno minelo przed zatrzymaniem -> POMINIETY, wznowione')
d = nowy_kat('s3b')
q = N.qmp()
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza') + linie_punktu(N, 'K1-A-B-zywe')))
P.krok()
st = P.rozliczenie()['statusy']
sprawdz(st == {'K0-baza': 'POMINIETY', 'K1-A-B-zywe': 'PRZECHWYCONY'} and P.rozliczenie()['werdykt_przechwycenia'] == 'NIEKOMPLETNE',
        f'S3b dwa okna naraz: pierwsze POMINIETY jawnie {st}')
d = nowy_kat('s3c')
q = N.qmp()
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K1-A-B-zywe')))
P.krok()
sprawdz(P.rekordy[0]['status'] == 'POZA-KOLEJNOSCIA' and not q.dziennik, 'S3c poza kolejnoscia: bez przechwycenia')
d = nowy_kat('s3d')
q = N.qmp()
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K9-obcy')))
P.krok()
sprawdz(P.rekordy[0]['status'] == 'NIEOCZEKIWANY' and not q.dziennik, 'S3d punkt spoza kontraktu')
d = nowy_kat('s3e')
q = N.qmp()
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza')), zyje=lambda: False)
P.krok()
sprawdz(P.rekordy[0]['status'] == 'POMINIETY' and not q.dziennik, 'S3e QEMU nie dziala')
log = Log(linie_punktu(N, 'K0-baza'))
d = nowy_kat('s3f')
q = N.qmp()
etapy = iter([log.t, log.t + linie_punktu(N, 'K0-baza', okno=False, koniec=True)])
P = S.Przechwytywanie(q, d, ktx(N), lambda: next(etapy))
P.krok()
sprawdz(P.rekordy[0]['status'] == 'POMINIETY' and 'KONIEC-OKNA' in P.rekordy[0]['powod'] and cont_po_odczytach(q),
        'S3f okno zakonczone miedzy wykryciem a stop -> POMINIETY')
# ---- S4 rejestry zdeformowane
for nazwa, tekst in (('brak-rip', N.rejestry_tekst().replace('RIP=', 'RXP=')),
                     ('podwojny-rip', N.rejestry_tekst() + 'RIP=000000000012d400\n'),
                     ('krotki-rip', N.rejestry_tekst().replace('RIP=000000000012d4aa', 'RIP=12d4aa')),
                     ('pusty', ''), ('smieci', 'Cannot access registers')):
    d = nowy_kat(f's4-{nazwa}')
    q = N.qmp(rejestry=tekst)
    P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza')))
    P.krok()
    r = P.rekordy[0]
    sprawdz(r['status'] == 'BLAD' and 'rejestry' in r['blad'] and not katalogi(d, 'migawka') and cont_po_odczytach(q) and
            (d / 'punkt-00-K0-baza.json').exists() and 'pmemsave' not in polecenia(q),
            f'S4 rejestry {nazwa}: BLAD, brak przechwycenia, dowod zachowany {r.get("blad")}')
# ---- S5 stan poza oknem
for nazwa, kw in (('if', {'rfl': 0x246}), ('cpl', {'cs': 0x33}),
                  ('status', {'status_po_stop': 'debug'})):
    d = nowy_kat(f's5-{nazwa}')
    q = N.qmp(**kw)
    P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza')))
    P.krok()
    r = P.rekordy[0]
    sprawdz(r['status'] == 'BLAD' and not katalogi(d, 'migawka') and 'pmemsave' not in polecenia(q) and cont_po_odczytach(q),
            f'S5 {nazwa}: odrzucone bez przechwycenia {r.get("blad")}')
# V6-OBS-R: RIP poza oknem -> stos obserwacji zachowany (pmemsave wylacznie stron stosu), migawka NIE powstaje
d = nowy_kat('s5-rip')
q = N.qmp(rip=0x200000)
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza')))
P.krok()
r = P.rekordy[0]
_pm = [a['val'] for n, a in q.dziennik if n == 'pmemsave']
sprawdz(r['status'] == 'BLAD' and not katalogi(d, 'migawka') and cont_po_odczytach(q) and
        r['stos'] and (d / r['stos']['plik']).is_file() and _pm == [int(x['pa'], 16) for x in r['stos']['strony']],
        f'S5 rip: odrzucone bez migawki, zachowany wylacznie dowod stosu {r.get("blad")}')
d = nowy_kat('s5-cr3')
q = N.qmp()
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza').replace(f'baza_pa={N.wej["baza"]:#018x}', 'baza_pa=0x0000000000001000')))
P.krok()
sprawdz(P.rekordy[0]['status'] == 'BLAD' and 'CR3' in P.rekordy[0]['blad'], 'S5 CR3 != baza z twierdzenia punktu')
# ---- S6 RIP w funkcji zegara
NS = F.Natywna(swiat=SW)
NS.blok(0xD80000, struct.pack('<4Q', 0, 0x11bab0, 0xdead, OKNO[0] + 0x10) + bytes(8 * 60))
d = nowy_kat('s6a')
q = NS.qmp(rip=0x11b9e0)
P = S.Przechwytywanie(q, d, ktx(NS), Log(linie_punktu(NS, 'K0-baza')))
P.krok()
sprawdz(P.rekordy[0]['status'] == 'BLAD' and not katalogi(d, 'migawka') and 'kontekst' in P.rekordy[0]['blad'],
        f'S6a V6-OBS-R: heurystyka kvm3-3 (adres okna gdziekolwiek w slowach stosu przy RIP zegara) WYKRYTA -> odrzucone {P.rekordy[0].get("blad")}')
NS2 = F.Natywna(swiat=SW)
NS2.blok(0xD80000, bytes(8 * 64))
d = nowy_kat('s6b')
q = NS2.qmp(rip=0x11b9e0)
P = S.Przechwytywanie(q, d, ktx(NS2), Log(linie_punktu(NS2, 'K0-baza')))
P.krok()
sprawdz(P.rekordy[0]['status'] == 'BLAD' and not katalogi(d, 'migawka'), 'S6b zegar bez powrotu do okna -> odrzucone')
# ---- S7 niekompletne odczyty
d = nowy_kat('s7a')
q = N.qmp(bledy_pmemsave={F.SYMBOLE['mapa_bitowa']})
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza')))
P.krok()
r = P.rekordy[0]
sprawdz(r['status'] == 'NIEKOMPLETNY' and katalogi(d, 'migawka') == [] and katalogi(d, 'NIEKOMPLETNA') == ['NIEKOMPLETNA-00-K0-baza'] and
        'pmm-wolne' in r['zrodla_niekompletne'] and cont_po_odczytach(q), f'S7a blad pmemsave: NIEKOMPLETNA, nigdy migawka {r.get("status")}')
if (d / 'NIEKOMPLETNA-00-K0-baza').is_dir():
    w = M.audytuj_migawke(M.wczytaj_migawke(d / 'NIEKOMPLETNA-00-K0-baza'), tryb='natywny', kontrakt=N.kontrakt(punkty=PUNKTY),
                          punkt='K0-baza')
    sprawdz(w['werdykt_akceptacji'] == 'NIEKOMPLETNE', 'S7a audyt dowodu niekompletnego -> NIEKOMPLETNE')
else:
    sprawdz(False, 'S7a brak katalogu NIEKOMPLETNA')
d = nowy_kat('s7b')
q = N.qmp(zly_xp={N.wej['korzenie'][-1]})
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza')))
P.krok()
r = P.rekordy[0]
sprawdz(r['status'] in ('NIEKOMPLETNY', 'BLAD') and katalogi(d, 'migawka') == [] and cont_po_odczytach(q), f'S7b xp nieczytelny {r["status"]}')
d = nowy_kat('s7c')
q = N.qmp(bledy_pmemsave={F.ACPI_MADT})
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza')))
P.krok()
sprawdz(P.rekordy[0]['status'] == 'NIEKOMPLETNY' and 'acpi-madt' in P.rekordy[0]['zrodla_niekompletne'], 'S7c MADT nieczytelny')
# ---- S8 VM ruszyla w trakcie przechwycenia
teksty = iter([N.rejestry_tekst(0x12d400), N.rejestry_tekst(0x12d410)])
d = nowy_kat('s8')
q = N.qmp(rejestry=lambda: next(teksty))
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza')))
P.krok()
sprawdz(P.rekordy[0]['status'] == 'NIEKOMPLETNY' and P.rekordy[0]['vm_nieruchoma_w_trakcie'] is False and not katalogi(d, 'migawka'),
        'S8 rejestry zmienione po przechwyceniu -> NIEKOMPLETNA')
# ---- S9 nieaktualny czytnik: swiat zmienia sie miedzy punktami
sB = copy.deepcopy(N.s)
wB = copy.deepcopy(N.wej)
i0 = next(i for i in range(1, 256) if sB.t[N.wej['baza']][i] == 0)
nowa = max(sB.t) + 0x1000
sB.t[nowa] = [0] * 512
sB.t[N.wej['baza']][i0] = nowa | 3
wol = bytearray(wB['pmm']['wolne'])
f = nowa >> 12
wol[f >> 3] &= ~(1 << (f & 7))
wB['pmm']['wolne'] = bytes(wol)
NB = F.Natywna(swiat=(sB, wB))
d = nowy_kat('s9')
q = N.qmp()
log = Log(linie_punktu(N, 'K0-baza'))
P = S.Przechwytywanie(q, d, ktx(N), log)
P.krok()
q.n = NB
log.t += linie_punktu(NB, 'K1-A-B-zywe')
P.krok()
try:
    ma, mb = M.wczytaj_migawke(d / 'migawka-00-K0-baza'), M.wczytaj_migawke(d / 'migawka-01-K1-A-B-zywe')
except M.BladMigawki as e:
    print(f'FAIL S9 brak migawek: {e}')
    print(f'[6S5A-AUD-R-SESJA] ok={ok} fail={fail + 1}')
    sys.exit(1)
sprawdz(nowa in mb['ramki'] and nowa not in ma['ramki'] and bytes(mb['obszary']['pmm-wolne']) == wB['pmm']['wolne'] and
        bytes(ma['obszary']['pmm-wolne']) == N.wej['pmm']['wolne'], 'S9 drugi punkt czyta swiezy stan (nowy czytnik)')
sprawdz(struct.unpack_from('<Q', mb['ramki'][N.wej['baza']], 8 * i0)[0] == nowa | 3, 'S9 tablica bazy odczytana ponownie')
# ---- S10 publikacja nieudana
d = nowy_kat('s10a')
q = N.qmp()
stary = M.zapisz_migawke


def zapis_przerwany(m, kat):
    pathlib.Path(kat).mkdir()
    (pathlib.Path(kat) / 'ramki.bin').write_bytes(b'\0' * 10)
    raise OSError(28, 'brak miejsca (atrapa)')


M.zapisz_migawke = zapis_przerwany
try:
    P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza')))
    P.krok()
finally:
    M.zapisz_migawke = stary
r = P.rekordy[0]
sprawdz(r['status'] == 'PUBLIKACJA-NIEUDANA' and katalogi(d, 'migawka') == [] and katalogi(d, 'NIEUDANA') == ['NIEUDANA-00-K0-baza'] and
        cont_po_odczytach(q), f'S10a zapis przerwany: NIEUDANA, dowod zachowany {r["status"]}')
d = nowy_kat('s10b')
(d / 'migawka-00-K0-baza').mkdir()
(d / 'migawka-00-K0-baza' / 'x').write_text('istniejacy dowod')
q = N.qmp()
P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza')))
P.krok()
sprawdz(P.rekordy[0]['status'] == 'PUBLIKACJA-NIEUDANA' and (d / 'migawka-00-K0-baza' / 'x').read_text() == 'istniejacy dowod',
        'S10b cel istnieje: brak nadpisania istniejacego dowodu')
stary_w = M.wczytaj_migawke
M.wczytaj_migawke = lambda k: (_ for _ in ()).throw(M.BladMigawki('atrapa: weryfikacja zapisu'))
try:
    d = nowy_kat('s10c')
    q = N.qmp()
    P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza')))
    P.krok()
finally:
    M.wczytaj_migawke = stary_w
sprawdz(P.rekordy[0]['status'] == 'PUBLIKACJA-NIEUDANA' and katalogi(d, 'migawka') == [], 'S10c weryfikacja zapisu zawiodla')
# ---- S11 audyty odroczone: zaden audyt w trakcie wstrzymania
stare = (M.audytuj_migawke, A.audytuj_ramki)
M.audytuj_migawke = A.audytuj_ramki = lambda *a, **k: (_ for _ in ()).throw(AssertionError('audyt w trakcie sesji'))
try:
    d = nowy_kat('s11')
    q = N.qmp()
    P = S.Przechwytywanie(q, d, ktx(N), Log(linie_punktu(N, 'K0-baza') + 'x\n'))
    P.krok()
finally:
    M.audytuj_migawke, A.audytuj_ramki = stare
sprawdz(P.rekordy[0]['status'] == 'PRZECHWYCONY', 'S11 przechwycenie bez audytu')
pol = P.audyty_odroczone(ROB / 'kontrakt.json')
sprawdz(len(pol) == 1 and pol[0][0] == 'audyt_offline_6s5a.py' and '--tryb' in pol[0] and 'natywny' in pol[0], 'S11 lista audytow odroczonych')
# ---- S12 tozsamosc artefaktow przed startem
art = nowy_kat('s12')
pliki = {}
for k, t in (('elf_sha256', b'elf'), ('stripped_sha256', b'strip'), ('iso_sha256', b'iso'), ('efi_sha256', b'efi')):
    (art / k).write_bytes(t)
    pliki[k] = art / k
u2 = copy.deepcopy(N.u)
u2['elf_sha256'] = S.sha256_pliku(pliki['elf_sha256'])
u2['uklad_sha256'] = UK.kanoniczny(u2)
k_ok = dict(N.kontrakt(), **{k: S.sha256_pliku(p) for k, p in pliki.items()}, uklad_sha256=UK.kanoniczny(u2),
            adapter_sha256=S.sha256_pliku(S.__file__))
sprawdz(S.sprawdz_artefakty_startowe(k_ok, pliki, u2) == [], f'S12 zgodne artefakty {S.sprawdz_artefakty_startowe(k_ok, pliki, u2)}')
for pole in ('elf_sha256', 'stripped_sha256', 'iso_sha256', 'efi_sha256', 'adapter_sha256', 'uklad_sha256'):
    sprawdz(any(pole in b for b in S.sprawdz_artefakty_startowe(dict(k_ok, **{pole: '0' * 64}), pliki, u2)), f'S12 niezgodne {pole}')
u3 = dict(u2, wersja_ukladu='6s5a')
sprawdz(S.sprawdz_artefakty_startowe(k_ok, pliki, u3) != [], 'S12 uklad starej wersji')
u4 = dict(u2, off_cr3=64)
sprawdz(any('uklad_sha256' in b for b in S.sprawdz_artefakty_startowe(k_ok, pliki, u4)), 'S12 uklad zmieniony (tozsamosc liczona)')
sprawdz(any('rodzaj' in b for b in S.sprawdz_artefakty_startowe(dict(k_ok, rodzaj_artefaktu='diagnostyczny'), pliki, u2)), 'S12 rodzaj')
# ---- S13 symbole okna z nm (rzeczywisty format, nazwy ze spacjami); brak / duplikat
nm = ('000000000012d400 0000000000000040 T diag6s5a_okno_audytu\n000000000011ba70 0000000000000100 T czas_monotoniczny_ns()\n'
      '000000000011b9d0 00000000000000a0 T hpet_odczytaj_tick()\n0000000000c78480 0000000000000400 b (anonymous namespace)::shm\n')
sprawdz(S.zakresy_okna(I.parsuj_nm(nm)) == {S.FUNKCJA_OKNA: OKNO} and not hasattr(S, 'FUNKCJE_ZEGARA'),
        'S13 zakresy okna z nm -C -S (V6-OBS-R: wylacznie okno, bez listy funkcji zegara)')
for zly in (nm.replace('T diag6s5a', 'U diag6s5a'), nm + '000000000012e000 0000000000000010 T diag6s5a_okno_audytu\n'):
    try:
        S.zakresy_okna(I.parsuj_nm(zly))
        sprawdz(False, 'S13 brak/duplikat symbolu okna')
    except S.BladPunktu:
        sprawdz(True, '')
sprawdz('stos_ist_double_fault' not in pathlib.Path(S.__file__).read_text().split('"""', 2)[2], 'S13 brak przestarzalego symbolu w kodzie')
# ---- S14 metadane CPU z dowodem QOM
q = N.qmp()
cpu = S.metadane_cpu_kvm3('[6S5A-KVM] CPU cpuid_maxphyaddr=40 cpuid_page1gb=1 cpuid_lm=1\n', q,
                          'flags : fpu pdpe1gb\naddress sizes : 39 bits physical, 48 bits virtual\n')
sprawdz(cpu['zweryfikowane'] is True and M.kontrola_cpu(cpu) == [], f'S14 CPU zgodny z QOM {cpu}')
cpu = S.metadane_cpu_kvm3('[6S5A-KVM] CPU cpuid_maxphyaddr=46 cpuid_page1gb=1 cpuid_lm=1\n', q, '')
sprawdz(cpu['zweryfikowane'] is False, 'S14 CPUID goscia != QOM -> niezweryfikowane')
cpu = S.metadane_cpu_kvm3('', q, '')
sprawdz(cpu['zweryfikowane'] is False, 'S14 brak linii CPUID -> niezweryfikowane')

print(f'[6S5A-AUD-R-SESJA] ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
