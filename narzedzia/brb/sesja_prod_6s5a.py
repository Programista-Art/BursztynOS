#!/usr/bin/env python3
"""Faza 6-S.5a-BOOT-SAFE-NATIVE: adapter JEDNEJ produkcyjnej sesji KVM z jedna migawka po rozruchu (WERSJA prod-1).

Nowy plik - adaptery historyczne (sesja_kvm3_6s5a.py, sesja_6s5a.py, sesja_6s4.py) pozostaja bez zmian i sa tylko
importowane (profil QEMU, scisly parser rejestrow, czekanie na rozruch, segmenty obrazu).

URUCHOMIENIE QEMU (--wykonaj-kvm) WYMAGA AUTORYZACJI WLASCICIELA. Testy (testy/test_sesja_prod_6s5a.py) uzywaja wylacznie
atrap QMP / zrodla / migawki.

Roznice wobec adaptera KVM-3 (artefakt diagnostyczny):
  - artefakt produkcyjny NIE ma okien punktow kontrolnych, rejestratora zdarzen V5 ani twierdzen COM1 - adapter niczego
    takiego nie udaje: brak historii zdarzen = NIE ZBIERANO (nie "pusta historia");
  - jeden punkt kontraktu: PUNKT_PROD (po 'System operacyjny gotowy!' i zwloce ustalenia);
  - spokoj w chwili zatrzymania NIE jest zakladany (QEMU 'stop' nie daje IF=0 ani CPL=0). Migawka moze byc opublikowana
    jako kompletna tylko gdy przy zatrzymaniu: (1) wszystkie spinlocki jadra z BLOKADY sa wolne (odczyt z pamieci goscia),
    (2) IF=1 (brak sekcji z wylaczonymi przerwaniami - SHM / procesy chronione cli na 1 vCPU), (3) CPL=0 i CPU w petli
    bezczynnosci jadra (bajt pod RIP-1 == HLT 0xF4), (4) CR3 == baza przestrzeni jadra z JEDYNEJ linii COM1
    '[VMM] przestrzen jadra baza-cr3=0x...' (audytor przyjmuje CR3 jako korzen bazy - CR3 procesu dalby falszywy obraz
    korzeni). Po przechwyceniu warunki i rejestry sa sprawdzane ponownie.
    Niespelnienie => 'cont', krotka pauza i nowa proba (ten sam przebieg QEMU, bez restartu), maks. MAKS_PROB prob;
    wyczerpanie => brak migawki kompletnej (NIESPOJNY), nigdy PASS. OGRANICZENIE (jawne): kryterium nie wyklucza
    sciezek jadra wykonywanych z IF=1 bez blokady i wywlaszczonych - to heurystyka spokoju, nie dowod transakcyjny;
  - metadane CPU audytora: z hiperwizora (QOM phys-bits / pdpe1gb, host przy host-phys-bits); CPUID goscia NIE jest
    obserwowany (brak linii [6S5A-KVM] CPU w produkcji) - zrodlo zapisane jawnie w metadanych;
  - kontrakt tozsamosci v1 (rodzaj 'produkcyjny', instrumentacja null, punkty == [PUNKT_PROD]); tozsamosc narzedzi
    hosta: osobny manifest (manifest_narzedzi_kvm3p, wejscia WEJSCIA_PROD) weryfikowany przed startem i po imporcie
    leniwym; skrot manifestu podawany niezaleznie (--manifest-sha256);
  - liczniki zwalniania PMM (g_zatrzymane_ramki, ...) czytane z pamieci goscia w zatrzymaniu migawki; liczby zadan i
    sukcesow zwolnien NIE istnieja w produkcji (nie sa raportowane jako zero).
Audyty offline (audyt_offline_6s5a --tryb natywny) WYLACZNIE po zakonczeniu QEMU - adapter zapisuje liste polecen.
"""
import argparse
import hashlib
import json
import os
import pathlib
import re
import shutil
import signal
import struct
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import audyt_tablic as A  # noqa: E402
import inspekcja_ist_6s5a as I  # noqa: E402
import migawka_6s5a as M  # noqa: E402
import sesja_kvm3_6s5a as K  # noqa: E402
import uklad_jadra_kvm3 as UK  # noqa: E402

WERSJA_ADAPTERA = 'prod-1'
PUNKT_PROD = 'PROD-PO-ROZRUCHU'
BUDZET_S = 300.0
ZWLOKA_USTALENIA_S = 8.0
OBSERWACJA_PO_S = 5.0
MAKS_PROB = 40
PAUZA_PROBY_S = 0.37
ZAPAS_KONCOWY_S = 45.0
BLOKADY = ('blokada_pmm', 'blokada_vmm', 'blokada_loadera', 'blokada_sterty', 'blokada_psf')
LICZNIKI_PMM = ('g_zatrzymane_ramki', 'g_zatrzymane_przed_hhdm', 'g_odmowy_sanityzacji', 'g_ostatnia_decyzja',
                'g_ostatnia_bledna_pa')
WZORZEC_DIAG = re.compile(r'diag6s5a|Diag6s5a|6S5A-R[0-9]')
WEJSCIA_PROD = tuple(sorted(set(('sesja_prod_6s5a.py', 'migawka_6s5a.py', 'audyt_offline_6s5a.py', 'audyt_tablic.py',
                                 'inspekcja_ist_6s5a.py', 'uklad_jadra_kvm3.py', 'kontrakt_kvm3_6s5a.py',
                                 'uruchom_obciazenie.py', 'manifest_narzedzi_kvm3p.py', 'granica_obrazu_kvm3v4.py',
                                 'sesja_kvm3_6s5a.py'))))
KOD_NA_SUCHO, KOD_ODMOWY, KOD_NIEKOMPLETNA = 10, 4, 2
HLT = 0xF4
RE_BAZA = re.compile(r'\[VMM\] przestrzen jadra baza-cr3=0x([0-9A-F]{16})\r?\n')


class BladProby(Exception):
    pass


def sha256_pliku(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


# ------------------------------------------------------------------ kontrakt i symbole (bez QEMU)
def sprawdz_kontrakt_prod(k):
    """Dodatkowe wymagania sesji produkcyjnej ponad M.wczytaj_kontrakt_tozsamosci. Lista bledow."""
    b = []
    if k.get('rodzaj_artefaktu') != 'produkcyjny':
        b.append('kontrakt: rodzaj_artefaktu != produkcyjny')
    if k.get('instrumentacja_sha256') is not None:
        b.append('kontrakt: instrumentacja_sha256 != null')
    if k.get('punkty') != [PUNKT_PROD]:
        b.append(f'kontrakt: punkty != [{PUNKT_PROD}]')
    if 'wersja_kontraktu' in k:
        b.append('kontrakt: sesja produkcyjna uzywa kontraktu v1 (bez planu sledzenia zdarzen)')
    return b


def symbole_prod(nm_tekst):
    """nm -C -S ELF -> ({nazwa: VA}, {nazwa: rozmiar}, bledy). Dokladnie jedno dopasowanie; brak symbolu diag."""
    sym = I.parsuj_nm(nm_tekst)
    adr, rozm, b = {}, {}, []
    for n in BLOKADY + LICZNIKI_PMM:
        try:
            s = I.symbol(sym, n)
        except ValueError as e:
            b.append(str(e))
            continue
        adr[n], rozm[n] = s[0], s[1]
    for n in BLOKADY:
        if n in rozm and rozm[n] != 4:
            b.append(f'{n}: rozmiar {rozm[n]} != 4')
    for n in LICZNIKI_PMM:
        if n in rozm and rozm[n] not in (4, 8):
            b.append(f'{n}: rozmiar {rozm[n]}')
    d = sorted({s[3] for s in sym if WZORZEC_DIAG.search(s[3])})
    if d:
        b.append(f'artefakt zawiera symbole diagnostyczne ({len(d)}), np. {d[:3]}')
    return adr, rozm, b


def metadane_cpu_hiperwizora(qmp, cpuinfo):
    """Metadane CPU audytora WYLACZNIE z dowodu hiperwizora (produkcja nie raportuje CPUID). Jawnie oznaczone."""
    q = {}
    sc = (qmp.polecenie('query-cpus-fast').get('return') or [{}])[0].get('qom-path')
    for p in ('phys-bits', 'host-phys-bits', 'pdpe1gb'):
        o = qmp.polecenie('qom-get', path=sc, property=p) if sc else {}
        q[p] = o.get('return')
    a = re.search(r'address sizes\s*:\s*(\d+) bits physical', cpuinfo)
    h = {'phys_bits': int(a[1]) if a else None, 'pdpe1gb': ' pdpe1gb' in cpuinfo.split('\n\n')[0]}
    pb = q.get('phys-bits')
    if isinstance(pb, int) and not isinstance(pb, bool) and pb > 0:
        maxphy = pb
    elif q.get('host-phys-bits') is True and isinstance(h['phys_bits'], int):
        maxphy = h['phys_bits']
    else:
        maxphy = None
    cpu = {'maxphyaddr': maxphy, 'page1gb': q.get('pdpe1gb') if isinstance(q.get('pdpe1gb'), bool) else None,
           'dowod': {'qom': q, 'host': h},
           'zrodlo': 'hiperwizor (QOM/host); CPUID goscia NIEOBSERWOWANY - artefakt produkcyjny bez linii CPUID',
           'zweryfikowane': False}
    cpu['zweryfikowane'] = maxphy is not None and cpu['page1gb'] is not None and not M.kontrola_cpu(dict(cpu, zweryfikowane=True))
    return cpu


# ------------------------------------------------------------------ ocena spokoju i proba przechwycenia
def u32(b):
    return struct.unpack('<I', b[:4])[0]


def baza_z_com1(log):
    """PA bazy przestrzeni jadra z COM1: dokladnie jedna kompletna linia, inaczej None."""
    t = RE_BAZA.findall(log)
    return int(t[0], 16) if len(t) == 1 else None


def stan_spokoju(zrodlo, rej, sym_rozm, baza_pa):
    """Odczyt blokad i bajtu pod RIP-1. Zwraca (warunki: dict nazwa->bool, szczegoly)."""
    blok = {}
    for n in BLOKADY:
        blok[n] = u32(zrodlo.zmienna(n, sym_rozm[n]))
    if_ = bool(rej['RFL'] >> 9 & 1)
    cpl = rej['CS'] & 3
    bezczynny = False
    bajt = None
    if cpl == 0:
        try:
            bajt = zrodlo.wirt(rej['RIP'] - 1, 1)[0]
            bezczynny = bajt == HLT
        except Exception:  # noqa: BLE001
            bajt = None
    cr3 = rej['CR3'] & A.MASKA_ADRESU
    warunki = {'blokady wolne': all(v == 0 for v in blok.values()), 'IF=1': if_,
               'CPL=0 i bezczynnosc (HLT)': cpl == 0 and bezczynny,
               'CR3=baza (COM1)': baza_pa is not None and cr3 == baza_pa}
    return warunki, {'blokady': blok, 'IF': int(if_), 'CPL': cpl, 'CR3': hex(cr3),
                     'bajt_przed_RIP': None if bajt is None else hex(bajt), 'bezczynnosc_hlt': bezczynny}


def czytaj_liczniki(zrodlo, sym_rozm):
    out = {}
    for n in LICZNIKI_PMM:
        b = zrodlo.zmienna(n, sym_rozm[n])
        out[n] = struct.unpack('<Q' if sym_rozm[n] == 8 else '<I', b[:sym_rozm[n]])[0]
    return out


class Kontekst:
    def __init__(self, kontrakt, uklad, sym_adr, sym_rozm, cpu, segmenty, manifest_sha, baza_pa):
        self.kontrakt, self.uklad, self.sym_adr, self.sym_rozm, self.baza_pa = kontrakt, uklad, sym_adr, sym_rozm, baza_pa
        self.cpu, self.segmenty, self.manifest_sha = cpu, segmenty, manifest_sha

    def artefakty(self):
        a = {k: self.kontrakt.get(k) for k in ('commit', 'rodzaj_artefaktu', 'instrumentacja_sha256', 'sesja') + M.POLA_SHA}
        a.update(punkt=PUNKT_PROD, numer_punktu=0, adapter_wersja=WERSJA_ADAPTERA, narzedzia_manifest_sha256=self.manifest_sha)
        return a

    def symbole(self):
        s = dict(self.uklad['symbole'])
        s.update(self.sym_adr)
        return s


def wstrzymana(qmp):
    return K.wstrzymana(qmp)


def rejestry(qmp):
    t = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
    return t, K.parsuj_rejestry_scisle(t)


def przechwyc(qmp, kat, ktx, fabryka_zrodla, zbierz=M.zbierz_migawke, zapisz=M.zapisz_migawke, wczytaj=M.wczytaj_migawke,
              pauza=time.sleep, zegar=time.monotonic, maks_prob=MAKS_PROB):
    """Do maks_prob zatrzyman w JEDNYM przebiegu QEMU. Kazda proba: stop -> status -> rejestry -> NOWE zrodlo -> spokoj;
    spokoj => migawka + liczniki -> ponowna kontrola (status, rejestry identyczne, spokoj) -> publikacja; zawsze 'cont'.
    Zwraca rekord przechwycenia (status: PRZECHWYCONY | NIEKOMPLETNY | NIESPOJNY | PUBLIKACJA-NIEUDANA | BLAD)."""
    kat = pathlib.Path(kat)
    rek = {'punkt': PUNKT_PROD, 'numer': 0, 'adapter': WERSJA_ADAPTERA, 'proby': [], 'status': None}
    nn = f'00-{PUNKT_PROD}'
    for nr in range(1, maks_prob + 1):
        pr = {'proba': nr}
        rek['proby'].append(pr)
        t0 = zegar()
        staging = kat / f'.staging-{nn}'
        koniec = False
        try:
            qmp.polecenie('stop')
            ok, st = wstrzymana(qmp)
            pr['status_po_stop'] = st
            if not ok:
                raise BladProby(f'VM nie jest wstrzymana po stop: {st}')
            surowe, rej = rejestry(qmp)
            pr['rejestry'] = {k: hex(v) for k, v in rej.items()}
            zrodlo = fabryka_zrodla(qmp, ktx.symbole(), kat / f'tmp-{nn}-{nr}.bin')
            zrodlo._tekst, zrodlo.baza = surowe, rej['CR3'] & A.MASKA_ADRESU
            war, szcz = stan_spokoju(zrodlo, rej, ktx.sym_rozm, ktx.baza_pa)
            pr['spokoj'], pr['spokoj_szczegoly'] = war, szcz
            if not all(war.values()):
                pr['wynik'] = 'BRAK-SPOKOJU'
                continue
            dod = {'cpu': ktx.cpu, 'segmenty': ktx.segmenty, 'shm': None, 'shm_kompletne': False,
                   'artefakty': ktx.artefakty(), 'punkt': PUNKT_PROD, 'tryb': 'natywny'}
            m = zbierz(zrodlo, ktx.uklad, dod)
            rek['liczniki_pmm'] = czytaj_liczniki(zrodlo, ktx.sym_rozm)
            rek['tablice_odczytane'] = len(m['ramki'])
            nk = sorted(n for n, z in m['zrodla'].items() if not z['kompletne'])
            rek['zrodla_niekompletne'] = {n: m['zrodla'][n].get('blad') for n in nk}
            ok2, _ = wstrzymana(qmp)
            surowe2, rej2 = rejestry(qmp)
            war2, szcz2 = stan_spokoju(zrodlo, rej2, ktx.sym_rozm, ktx.baza_pa)
            nieruchoma = ok2 and surowe2 == surowe and szcz2 == szcz
            rek['vm_nieruchoma_w_trakcie'] = nieruchoma
            rek['spokoj_po'] = war2
            m['meta']['spokoj'] = {'warunki': war, 'szczegoly': szcz, 'proba': nr,
                                   'kryterium': 'blokady wolne + IF=1 + CPL=0/HLT + CR3=baza; heurystyka, nie dowod transakcyjny'}
            m['meta']['liczniki_pmm'] = rek['liczniki_pmm']
            kompletna = not nk and nieruchoma and all(war2.values())
            koniec = True
            try:
                zapisz(m, staging)
                wczytaj(staging)
                cel = kat / (f'migawka-{nn}' if kompletna else f'NIEKOMPLETNA-{nn}')
                os.rename(staging, cel)
                rek['migawka'] = cel.name
                rek['status'] = 'PRZECHWYCONY' if kompletna else 'NIEKOMPLETNY'
            except Exception as e:  # noqa: BLE001
                rek['status'] = 'PUBLIKACJA-NIEUDANA'
                rek['blad'] = f'{type(e).__name__}: {e}'
                if staging.exists():
                    os.rename(staging, kat / f'NIEUDANA-{nn}')
                    rek['migawka'] = f'NIEUDANA-{nn}'
        except Exception as e:  # noqa: BLE001
            pr['wynik'] = 'BLAD'
            pr['blad'] = f'{type(e).__name__}: {e}'
            rek['status'] = 'BLAD'
            rek['blad'] = pr['blad']
            koniec = True
            if staging.exists():
                os.rename(staging, kat / f'NIEUDANA-{nn}')
        finally:
            pr['czas_zatrzymania_s'] = round(zegar() - t0, 3)
            qmp.polecenie('cont')                              # wznowienie zawsze po probie
        if koniec:
            break
        pauza(PAUZA_PROBY_S)
    if rek['status'] is None:
        rek['status'] = 'NIESPOJNY'
        rek['powod'] = f'brak spokoju w {maks_prob} probach - migawki nie opublikowano'
    K.zapisz_json_atomowo(kat / f'punkt-{nn}.json', rek)
    return rek


def kod_wyjscia(w):
    pow = []
    for k, opis in (('kvm_nieaktywne', 'KVM nieaktywne (bez TCG)'), ('wyjatek', 'wyjatek wewnetrzny'), ('przerwano', 'przerwano'),
                    ('wyjatek_finalizacji', 'wyjatek finalizacji'), ('budzet_przekroczony', 'budzet QEMU przekroczony')):
        if w.get(k):
            pow.append(f'{opis}: {w[k]}')
    if w.get('rozruch') != 'SUKCES':
        pow.append(f'rozruch: {w.get("rozruch")!r}')
    if w.get('po_przechwyceniu') != 'BEZ-PORAZEK':
        pow.append(f'po przechwyceniu: {w.get("po_przechwyceniu")!r}')
    if (w.get('przechwycenie') or {}).get('status') != 'PRZECHWYCONY':
        pow.append(f'przechwycenie: {(w.get("przechwycenie") or {}).get("status")!r}')
    if w.get('iso_po') != 'NIEZMIENIONE':
        pow.append(f'ISO po sesji: {w.get("iso_po")!r}')
    w['status_sesji'] = {'status': 'NIEKOMPLETNA' if pow else 'PRZECHWYCENIE-KOMPLETNE', 'powody': pow,
                         'uwaga': 'status przechwycenia nie jest akceptacja; akceptacja wylacznie z audytow offline'}
    if w.get('kvm_nieaktywne'):
        return KOD_ODMOWY
    return KOD_NIEKOMPLETNA if pow else 0


def odmowa(powod):
    print(json.dumps({'status_sesji': {'status': 'ODMOWA', 'powody': [powod]}, 'kod_wyjscia': KOD_ODMOWY}, ensure_ascii=False))
    return KOD_ODMOWY


def main():
    try:
        return przebieg_glowny()
    except SystemExit:
        raise
    except BaseException as e:  # noqa: BLE001
        print(json.dumps({'status_sesji': {'status': 'NIEKOMPLETNA', 'powody': [f'wyjatek wewnetrzny: {type(e).__name__}: {e}']},
                          'kod_wyjscia': KOD_NIEKOMPLETNA}, ensure_ascii=False))
        return KOD_NIEKOMPLETNA


def przebieg_glowny():  # pragma: no cover - uruchamia QEMU/KVM wylacznie z --wykonaj-kvm (autoryzacja wlasciciela)
    import subprocess
    import threading
    import manifest_narzedzi_kvm3p as MN
    a = argparse.ArgumentParser()
    for x in ('--kontrakt', '--manifest', '--manifest-sha256', '--iso', '--elf', '--stripped', '--efi', '--uklad', '--katalog'):
        a.add_argument(x, required=True)
    a.add_argument('--wykonaj-kvm', action='store_true', help='bez flagi: tylko kontrole (bez QEMU)')
    o = a.parse_args()
    kontrakt, bk = M.wczytaj_kontrakt_tozsamosci(o.kontrakt)
    if bk:
        return odmowa(f'kontrakt: {bk}')
    bk = sprawdz_kontrakt_prod(kontrakt)
    if bk:
        return odmowa(f'kontrakt produkcyjny: {bk}')
    if sha256_pliku(o.manifest) != o.manifest_sha256:
        return odmowa('manifest narzedzi: skrot != --manifest-sha256')
    manifest = json.loads(pathlib.Path(o.manifest).read_text())
    if tuple(manifest.get('wejscia') or ()) != WEJSCIA_PROD:
        return odmowa('manifest narzedzi: wejscia != WEJSCIA_PROD')
    bn = MN.sprawdz(manifest) + MN.sprawdz_zaladowane(manifest)
    if bn:
        return odmowa(f'tozsamosc narzedzi: {bn}')
    uklad = json.loads(pathlib.Path(o.uklad).read_text())
    b = K.sprawdz_artefakty_startowe(kontrakt, {'elf_sha256': o.elf, 'stripped_sha256': o.stripped, 'iso_sha256': o.iso,
                                                'efi_sha256': o.efi}, uklad, adapter=pathlib.Path(__file__).resolve())
    if b:
        return odmowa(f'tozsamosc artefaktow: {b}')
    nm = subprocess.run(['x86_64-linux-gnu-nm', '-C', '-S', o.elf], capture_output=True, text=True, check=True).stdout
    sym_adr, sym_rozm, bs = symbole_prod(nm)
    if bs:
        return odmowa(f'symbole: {bs}')
    if not o.wykonaj_kvm:
        print(json.dumps({'tozsamosc': 'ZGODNA', 'symbole': {k: hex(v) for k, v in sym_adr.items()},
                          'narzedzia': 'ZGODNE z manifestem', 'qemu': 'NIE URUCHOMIONO (brak --wykonaj-kvm)',
                          'kod_wyjscia': KOD_NA_SUCHO}, indent=1))
        return KOD_NA_SUCHO
    from blokada_qemu import WylacznoscQemu
    import uruchom_ovmf as U
    import sesja_6s4 as S4
    import sesja_6s5a as H
    bn = MN.sprawdz(manifest) + MN.sprawdz_zaladowane(manifest)
    if bn:
        return odmowa(f'tozsamosc narzedzi (po imporcie): {bn}')
    mem = int(re.search(r'MemAvailable:\s+(\d+)', pathlib.Path('/proc/meminfo').read_text())[1]) >> 10
    if mem < 4096:
        return odmowa(f'bramka zasobow: MemAvailable {mem} MiB < 4096 MiB')
    kat = pathlib.Path(o.katalog) / kontrakt['sesja']
    kat.mkdir(parents=True, exist_ok=False)
    kn = kat / 'kopia-narzedzi'
    kn.mkdir()
    for nazwa in sorted(manifest['pliki']):
        shutil.copy2(pathlib.Path(__file__).resolve().parent / nazwa, kn / nazwa)
    S4.ELF = pathlib.Path(o.elf).resolve()
    w = {'sesja': kontrakt['sesja'], 'adapter': WERSJA_ADAPTERA, 'mem_available_mib_przed': mem, 'budzet_s': BUDZET_S,
         'kontrakt_sha256': sha256_pliku(o.kontrakt), 'manifest_sha256': o.manifest_sha256,
         'symbole_prod': {k: hex(v) for k, v in sym_adr.items()}}
    zmienne = kat / 'OVMF_VARS_4M.prywatna.fd'
    shutil.copyfile(U.ZMIENNE, zmienne)
    com1, sock = kat / 'com1.log', kat / 'qmp.sock'
    pol = K.polecenie_qemu(U.KOD, zmienne, pathlib.Path(o.iso).resolve(), com1, sock)
    K.zapisz_json_atomowo(kat / 'polecenie.json', pol)
    czytaj = lambda: com1.read_bytes().decode('latin-1') if com1.exists() else ''  # noqa: E731
    with WylacznoscQemu(60):
        with open(kat / 'qemu.log', 'w') as ql:
            proc = subprocess.Popen(pol, stdout=ql, stderr=subprocess.STDOUT)
        t0 = time.monotonic()
        termin = t0 + BUDZET_S
        straznik = threading.Timer(BUDZET_S, lambda: (w.__setitem__('budzet_przekroczony', True), proc.kill()))
        straznik.daemon = True
        straznik.start()
        qmp = None
        stary = signal.getsignal(signal.SIGTERM)
        signal.signal(signal.SIGTERM, lambda *_: (_ for _ in ()).throw(K.Przerwano('SIGTERM')))
        try:
            try:
                qmp = U.Qmp(sock, limit=30)
                w['query-kvm'] = qmp.polecenie('query-kvm').get('return')
                if not (w['query-kvm'] or {}).get('enabled') or not w['query-kvm'].get('present'):
                    w['kvm_nieaktywne'] = True
                    raise K.PrzerwanieSesji('kvm')
                stan, _ = S4.czekaj(com1, proc, K.GOTOWY, max(1, termin - ZAPAS_KONCOWY_S - time.monotonic()))
                w['rozruch'] = stan
                w['rozruch_s'] = round(time.monotonic() - t0, 1)
                if stan != 'SUKCES':
                    raise K.PrzerwanieSesji('rozruch')
                stan, _ = S4.czekaj(com1, proc, '\x00NIGDY\x00', ZWLOKA_USTALENIA_S)   # ustalenie: tylko porazki
                if stan != 'TIMEOUT':
                    w['rozruch'] = 'PO-GOTOWYM:' + stan
                    raise K.PrzerwanieSesji('ustalenie')
                log = czytaj()
                seg = H.segmenty_audytora(S4.ELF, S4.baza_fizyczna(log, S4.segmenty()))
                cpu = metadane_cpu_hiperwizora(qmp, pathlib.Path('/proc/cpuinfo').read_text())
                w['cpu'] = cpu
                baza_pa = baza_z_com1(log)
                w['baza_cr3_com1'] = hex(baza_pa) if baza_pa is not None else None
                ktx = Kontekst(kontrakt, uklad, sym_adr, sym_rozm, cpu, seg, o.manifest_sha256, baza_pa)
                qmp.s.settimeout(120)
                w['przechwycenie'] = przechwyc(qmp, kat, ktx, M.ZrodloQMP)
                qmp.s.settimeout(10)
                stan, _ = S4.czekaj(com1, proc, '\x00NIGDY\x00', OBSERWACJA_PO_S)
                w['po_przechwyceniu'] = 'BEZ-PORAZEK' if stan == 'TIMEOUT' else stan
            except K.PrzerwanieSesji:
                pass
            except Exception as e:  # noqa: BLE001
                w['wyjatek'] = f'{type(e).__name__}: {e}'
            except (KeyboardInterrupt, K.Przerwano) as e:
                w['przerwano'] = type(e).__name__
        finally:
            signal.signal(signal.SIGTERM, stary)
            try:
                try:
                    w['qemu_vmhwm_kib'] = int(re.search(r'VmHWM:\s+(\d+)', pathlib.Path(f'/proc/{proc.pid}/status').read_text())[1])
                except Exception as e:  # noqa: BLE001
                    w['qemu_vmhwm_kib'] = f'brak: {e}'
                if qmp is not None:
                    try:
                        qmp.polecenie('quit')
                    except Exception:  # noqa: BLE001
                        pass
                try:
                    proc.wait(timeout=15)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
                straznik.cancel()
                w['qemu_kod'], w['qemu_czas_s'] = proc.returncode, round(time.monotonic() - t0, 1)
                w['iso_po'] = 'NIEZMIENIONE' if sha256_pliku(o.iso) == kontrakt['iso_sha256'] else 'ZMIENIONE'
                p = w.get('przechwycenie') or {}
                if p.get('status') == 'PRZECHWYCONY':
                    K.zapisz_json_atomowo(kat / 'audyty-odroczone.json', [[
                        'audyt_offline_6s5a.py', str(kat / p['migawka']), '--tryb', 'natywny', '--kontrakt',
                        str(pathlib.Path(o.kontrakt).resolve()), '--punkt', PUNKT_PROD, '--wyjscie',
                        str(kat / f'audyt-{p["migawka"]}.json'), '--budzet-mib', '640']])
            except BaseException as e:  # noqa: BLE001
                w['wyjatek_finalizacji'] = f'{type(e).__name__}: {e}'
            w['kod_wyjscia'] = kod_wyjscia(w)
            K.zapisz_json_atomowo(kat / 'sesja.json', w)
            print(json.dumps({k: w.get(k) for k in ('query-kvm', 'rozruch', 'rozruch_s', 'po_przechwyceniu', 'qemu_vmhwm_kib',
                                                    'qemu_czas_s', 'iso_po', 'status_sesji', 'kod_wyjscia')},
                             indent=1, ensure_ascii=False, default=str))
    return w['kod_wyjscia']


if __name__ == '__main__':
    sys.exit(main())
