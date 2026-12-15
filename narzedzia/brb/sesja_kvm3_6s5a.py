#!/usr/bin/env python3
"""Faza 6-S.5a-AUD-R / KVM3-P: adapter sesji KVM-3 (WERSJA kvm3-2; kvm3-1 = AUD-R, zachowany w historii). Historyczne adaptery (sesja_6s5a.py, kopie w
.brb-build/6s5a-nat/v2/) pozostaja bez zmian - ten plik ich NIE zastepuje.

URUCHOMIENIE SESJI (main) WYMAGA OSOBNEJ AUTORYZACJI WLASCICIELA. Testy uzywaja wylacznie logiki punktow z atrapami QMP.

Zasady:
  - tozsamosc: NIEZALEZNY kontrakt tozsamosci (migawka_6s5a.wczytaj_kontrakt_tozsamosci) sprawdzany PRZED startem QEMU:
    SHA-256 ELF diagnostycznego, jadra stripped, ISO, BRB EFI, ukladu (kanoniczny, z pliku ukladu kvm3), adaptera
    (ten plik); uklad musi pochodzic z tego ELF (uklad.elf_sha256) i miec wersje kvm3-1; rodzaj artefaktu zgodny;
  - adresy: WYLACZNIE z rzeczywistego artefaktu - uklad_jadra_kvm3 (DWARF + nm -C -S) i inspekcja_ist_6s5a.parsuj_nm
    (poprawiony parser: nazwy ze spacjami). Symbol stos_ist_double_fault (sprzed IST) NIE jest uzywany;
  - punkt kontrolny rozpoznawany TYLKO po kompletnej linii 'PUNKT <n> OKNO ms=<d>\\n'; kolejnosc punktow = kontrakt;
  - po 'stop': query-status (running=false, status=paused), ponowny odczyt COM1 (brak 'PUNKT <n> KONIEC-OKNA'),
    rejestry parsowane SCISLE (kazde pole dokladnie raz), IF = 0, CPL = 0, CR3 = baza z twierdzenia punktu; V6-OBS-R
    (kvm3-4): ograniczony zrzut stosu (512 B od RSP, aktywny CR3) zachowany dla KAZDEGO punktu w stos-NN-<n>.bin i
    kontekst obserwacji WYLACZNIE sciezka A (RIP w diag6s5a_okno_audytu) albo B (zweryfikowana sciezka powrotu z
    surowych rejestrow, bajtow stosu, CFI i miejsc wywolan ELF - kontekst_v6_6s5a); heurystyka kvm3-3 (dowolny adres
    okna w 64 slowach stosu przy RIP w funkcji zegara) USUNIETA; brak / niejednoznaczny dowod = punkt odrzucony;
  - przechwycenie: NOWY czytnik (ZrodloQMP + nowy plik tymczasowy) na kazdy punkt - brak pamieci podrecznej miedzy
    punktami; pelna migawka ograniczona (migawka_6s5a.zbierz_migawke, budzety migawki); po przechwyceniu ponownie
    status + rejestry (VM nie ruszyla w trakcie odczytu);
  - publikacja: katalog roboczy .staging-NN-<n> -> weryfikacja wczytaj_migawke -> atomowy rename:
      migawka-NN-<n>      wylacznie gdy wszystkie zrodla kompletne i VM pozostala wstrzymana,
      NIEKOMPLETNA-NN-<n> gdy cokolwiek niekompletne (dowod zachowany, NIGDY jako kompletna),
      NIEUDANA-NN-<n>     gdy zapis / weryfikacja zapisu zawiodla;
  - 'cont' DOPIERO po zakonczeniu przechwycenia (takze po bledzie); kazdy punkt zapisany w punkt-NN-<n>.json;
  - punkt pominiety (okno minelo, dwa okna naraz, poza kolejnoscia, spoza kontraktu) jest JAWNIE rozliczony - nigdy
    cicho; brak punktu z kontraktu => sesja NIEKOMPLETNA;
  - audyty (audyt_offline_6s5a, atrybucja_tablic_6s5a) WYLACZNIE po zatrzymaniu VM - adapter zapisuje liste polecen.
Uzycie (osobna autoryzacja): sesja_kvm3_6s5a.py --kontrakt K.json --iso ISO --elf ELF --stripped JADRO --efi BRB.efi
                             --uklad UKLAD.json --katalog .brb-build/6s5a-kvm3/sesje
"""
import argparse
import hashlib
import json
import os
import pathlib
import re
import shutil
import signal
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import audyt_tablic as A  # noqa: E402
import migawka_6s5a as M  # noqa: E402
import inspekcja_ist_6s5a as I  # noqa: E402
import uklad_jadra_kvm3 as UK  # noqa: E402
import kontekst_v6_6s5a as KX  # noqa: E402

WERSJA_ADAPTERA = 'kvm3-4'   # V6-OBS-R: stos kazdego punktu + kontekst A/B (kvm3-3: heurystyka skanu stosu, historyczna)
LANCUCH_AKCEPTACJI = 'kvm3v6-obs-r-1'   # V6-OBS-R: lancuch akceptacji z niezalezna weryfikacja kontekstu obserwacji (kvm3v6-aud-r-1: historyczny)
BUDZET_S = 300.0
ZAPAS_PRZECHWYCENIA_S = 30.0
RE_OKNO = re.compile(r'PUNKT (\S+) OKNO ms=(\d+)\r?\n')
FUNKCJA_OKNA = 'diag6s5a_okno_audytu'
STANY_ZYWE = M.STANY_ZYWE
STANY = ['PUSTY', 'GOTOWY', 'ZABLOKOWANY', 'ZABLOKOWANY_MYSZ', 'ZABLOKOWANY_ZDARZENIE', 'ZABLOKOWANY_KLAWIATURA', 'KONCZACY']
# Scisly format `info registers` QEMU (x86_64): pole -> (wzorzec, szerokosc cyfr hex)
POLA_REJESTROW = {'RIP': (r'\bRIP=([0-9a-fA-F]+)', 16), 'RFL': (r'\bRFL=([0-9a-fA-F]+)', 8), 'RSP': (r'\bRSP=([0-9a-fA-F]+)', 16),
                  'CS': (r'\bCS\s*=([0-9a-fA-F]+)\s', 4), 'CR0': (r'\bCR0=([0-9a-fA-F]+)', 8),
                  'CR3': (r'\bCR3=([0-9a-fA-F]+)', 16), 'CR4': (r'\bCR4=([0-9a-fA-F]+)', 8), 'EFER': (r'\bEFER=([0-9a-fA-F]+)', 16)}


class BladPunktu(Exception):
    pass


def sha256_pliku(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def parsuj_rejestry_scisle(t):
    if not isinstance(t, str) or not t:
        raise BladPunktu('rejestry: pusta odpowiedz')
    w = {}
    for n, (wz, szer) in POLA_REJESTROW.items():
        tr = re.findall(wz, t)
        if len(tr) != 1:
            raise BladPunktu(f'rejestry: pole {n} wystepuje {len(tr)} razy')
        if len(tr[0]) != szer:
            raise BladPunktu(f'rejestry: pole {n} ma {len(tr[0])} cyfr (oczekiwane {szer})')
        w[n] = int(tr[0], 16)
    return w


def zakresy_okna(symbole_nm):
    """Z listy parsuj_nm (nm -C -S rzeczywistego ELF): zakres funkcji okna audytu (V6-OBS-R: bez listy funkcji zegara)."""
    z = {}
    for n in (FUNKCJA_OKNA,):
        tr = [s for s in symbole_nm if s[3] == n and s[2] in 'tT']
        if len(tr) != 1 or not tr[0][1]:
            raise BladPunktu(f'symbol {n}: {len(tr)} dopasowan z rozmiarem')
        z[n] = (tr[0][0], tr[0][0] + tr[0][1])
    return z


def twierdzenia_punktu(log, nazwa):
    """Twierdzenia jadra punktu (COM1): rekordy SHM, licznik, baza_pa. TYLKO do porownania - nie sa dowodem."""
    pref = f'[6S5A-KVM] PUNKT {nazwa} '
    tw = [l.rstrip('\r') for l in log.splitlines() if l.startswith(pref)]
    shm = []
    for l in tw:
        m = re.search(r'SHM pid=(\d+) va=0x([0-9a-f]+) pa=0x([0-9a-f]+) wyc=(\d) przestrzen_pa=0x([0-9a-f]+)', l)
        if m:
            r = (int(m[5], 16), int(m[2], 16), int(m[3], 16))
            shm.append(r + (True,) if m[4] == '1' else r)
    n = [int(x[1]) for l in tw if (x := re.search(r'SHM-REKORDOW=(\d+)', l))]
    b = [int(x[1], 16) for l in tw if (x := re.search(r'baza_pa=0x([0-9a-f]+)', l))]
    return {'shm': shm, 'shm_kompletne': len(n) == 1 and n[0] == len(shm), 'baza_pa': b[0] if len(b) == 1 else None}


class Kontekst:
    """Niezmienne dane sesji: kontrakt, uklad, zakresy okna, dostawcy CPU i segmentow (oba z dowodem); V6-OBS-R: ELF
    (awaryjne_6s5a.Elf) i jego sciezka - wymagane dla sciezki B (bez ELF sciezka B jest niemozliwa, nie przyjmowana)."""
    def __init__(self, kontrakt, uklad, okna, cpu, segmenty, elf=None, elf_sciezka=None):
        self.kontrakt, self.uklad, self.okna, self.cpu, self.segmenty = kontrakt, uklad, okna, cpu, segmenty
        self.elf, self.elf_sciezka = elf, elf_sciezka

    def artefakty(self, punkt, numer):
        a = {k: self.kontrakt.get(k) for k in ('commit', 'rodzaj_artefaktu', 'instrumentacja_sha256', 'sesja') + M.POLA_SHA}
        a.update(punkt=punkt, numer_punktu=numer, adapter_wersja=WERSJA_ADAPTERA)
        if self.kontrakt.get('wersja_kontraktu', 1) == 2:
            a.update(narzedzia_manifest_sha256=M.sha256_json(self.kontrakt.get('narzedzia')),
                     narzedzia_commit=self.kontrakt.get('narzedzia_commit'))
        return a


def zapisz_json_atomowo(p, obj):
    p = pathlib.Path(p)
    t = p.with_name('.' + p.name + '.tmp')
    with open(t, 'x', encoding='utf-8') as f:
        json.dump(obj, f, indent=1, ensure_ascii=False, default=str)
        f.flush()
        os.fsync(f.fileno())
    os.rename(t, p)


def wstrzymana(qmp):
    s = qmp.polecenie('query-status').get('return') or {}
    return s.get('running') is False and s.get('status') == 'paused', s


def kontekst_obserwacji(ktx, rej, surowe, zrodlo, kat, nazwa, numer, nn):
    """V6-OBS-R. Zrzut stosu (512 B od RSP, aktywny CR3) zachowany ZAWSZE (stos-NN-<n>.bin), potem kontekst:
    A) RIP w oknie audytu (zakres z nm rzeczywistego ELF); B) kontekst_v6_6s5a.ocen_sciezke (surowe rejestry, bajty
    stosu, CFI i miejsca wywolan ELF). -> (True | False | None, opis, rekord stosu | None, dowod)."""
    sesja = ktx.kontrakt.get('sesja')
    rs, dowod = None, {'wersja': KX.WERSJA, 'sciezka': None}
    try:
        sb, so = KX.zrzut_stosu(zrodlo, rej, nazwa, numer, sesja, surowe)
        plik = f'stos-{nn}.bin'
        with open(kat / plik, 'xb') as f:
            f.write(sb)
            f.flush()
            os.fsync(f.fileno())
        rs = dict(so, plik=plik, sha256=hashlib.sha256(sb).hexdigest(), dlugosc=len(sb))
    except Exception as e:  # noqa: BLE001 - brak stosu: sciezka B niemozliwa (nigdy zgadywana)
        sb, dowod['stos_blad'] = None, f'{type(e).__name__}: {e}'
    a, b = ktx.okna[FUNKCJA_OKNA]
    if a <= rej['RIP'] < b:
        dowod['sciezka'] = 'A'
        return True, 'A: RIP w oknie audytu', rs, dowod
    if ktx.elf is None or ktx.elf_sciezka is None:
        dowod['sciezka'] = 'B'
        return None, 'B: brak ELF - sciezka powrotu nieweryfikowalna', rs, dowod
    pk = {'punkt': nazwa, 'numer': numer, 'rejestry_surowe': surowe, 'rejestry': {k: hex(v) for k, v in rej.items()},
          'stos': rs}
    try:
        w, opis, d = KX.ocen_sciezke(pk, sb, ktx.elf, ktx.elf_sciezka, sesja)
    except Exception as e:  # noqa: BLE001
        return None, f'B: blad weryfikacji ({type(e).__name__}: {e})', rs, dowod
    return w, opis, rs, dict(d, **{k: v for k, v in dowod.items() if k == 'stos_blad'})


def obsluz_punkt(qmp, kat, ktx, nazwa, numer, czytaj_log, zegar=time.monotonic):
    """Jeden punkt kontrolny: stop -> weryfikacja -> przechwycenie (nowy czytnik) -> publikacja -> cont. Zwraca rekord."""
    nn = f'{numer:02d}-{nazwa}'
    pk = {'punkt': nazwa, 'numer': numer, 'adapter': WERSJA_ADAPTERA, 'status': None}
    t0 = zegar()
    staging = kat / f'.staging-{nn}'
    try:
        qmp.polecenie('stop')
        ok, st = wstrzymana(qmp)
        pk['status_po_stop'] = st
        if not ok:
            raise BladPunktu(f'VM nie jest wstrzymana po stop: {st}')
        log = czytaj_log()
        if f'PUNKT {nazwa} KONIEC-OKNA' in log:
            pk['status'] = 'POMINIETY'
            pk['powod'] = 'okno zakonczone przed zatrzymaniem (KONIEC-OKNA w COM1)'
            return pk
        surowe = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
        pk['rejestry_surowe'] = surowe
        rej = parsuj_rejestry_scisle(surowe)
        pk['rejestry'] = {k: hex(v) for k, v in rej.items()}
        tw = twierdzenia_punktu(log, nazwa)
        zrodlo = M.ZrodloQMP(qmp, dict(ktx.uklad['symbole']), (kat / f'tmp-{nn}.bin').resolve())   # NOWY czytnik
        zrodlo._tekst, zrodlo.baza = surowe, rej['CR3'] & A.MASKA_ADRESU      # te same (zweryfikowane) rejestry
        spoj = {'IF=0': not rej['RFL'] >> 9 & 1, 'CPL=0': rej['CS'] & 3 == 0,
                'CR3=baza (twierdzenie)': tw['baza_pa'] is not None and tw['baza_pa'] == rej['CR3'] & A.MASKA_ADRESU}
        if not all(spoj.values()):
            pk['spojnosc'] = spoj
            raise BladPunktu(f'stan wstrzymania poza oknem: {[k for k, v in spoj.items() if not v]}')
        w_oknie, opis, rs, dk = kontekst_obserwacji(ktx, rej, surowe, zrodlo, kat, nazwa, numer, nn)
        pk['stos'], pk['kontekst'] = rs, dict(dk, wynik=w_oknie, opis=opis)
        spoj['kontekst obserwacji (A/B)'] = w_oknie is True
        pk['spojnosc'] = spoj
        pk['rip_opis'] = opis
        if not all(spoj.values()):
            raise BladPunktu(f'stan wstrzymania poza oknem: {[k for k, v in spoj.items() if not v]} ({opis})')
        dod = {'cpu': ktx.cpu, 'segmenty': ktx.segmenty, 'shm': tw['shm'], 'shm_kompletne': tw['shm_kompletne'],
               'artefakty': ktx.artefakty(nazwa, numer), 'punkt': nazwa, 'tryb': 'natywny'}
        m = M.zbierz_migawke(zrodlo, ktx.uklad, dod)
        pk['tablice_odczytane'] = len(m['ramki'])
        nk = sorted(n for n, z in m['zrodla'].items() if not z['kompletne'])
        pk['zrodla_niekompletne'] = {n: m['zrodla'][n].get('blad') for n in nk}
        ok2, st2 = wstrzymana(qmp)
        rej2 = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
        nieruchoma = ok2 and rej2 == surowe
        pk['vm_nieruchoma_w_trakcie'] = nieruchoma
        kompletna = not nk and nieruchoma
        try:
            M.zapisz_migawke(m, staging)
            M.wczytaj_migawke(staging)                     # weryfikacja zapisu (manifest, skroty, schemat)
            cel = kat / (f'migawka-{nn}' if kompletna else f'NIEKOMPLETNA-{nn}')
            os.rename(staging, cel)
            pk['migawka'] = cel.name
            pk['status'] = 'PRZECHWYCONY' if kompletna else 'NIEKOMPLETNY'
        except Exception as e:  # noqa: BLE001
            pk['status'] = 'PUBLIKACJA-NIEUDANA'
            pk['blad'] = f'{type(e).__name__}: {e}'
            if staging.exists():
                os.rename(staging, kat / f'NIEUDANA-{nn}')
                pk['migawka'] = f'NIEUDANA-{nn}'
    except Exception as e:  # noqa: BLE001
        pk['status'] = pk['status'] or 'BLAD'
        pk.setdefault('blad', f'{type(e).__name__}: {e}')
        if staging.exists():
            os.rename(staging, kat / f'NIEUDANA-{nn}')
    finally:
        pk['czas_zatrzymania_s'] = round(zegar() - t0, 3)
        try:
            zapisz_json_atomowo(kat / f'punkt-{nn}.json', pk)
        except Exception as e:  # noqa: BLE001
            pk['blad_zapisu_punktu'] = str(e)
        qmp.polecenie('cont')                               # wznowienie DOPIERO po przechwyceniu / bledzie
    return pk


class Przechwytywanie:
    """Petla punktow (bez QEMU): czytaj_log() -> tekst COM1; zyje() -> czy QEMU dziala."""
    def __init__(self, qmp, kat, ktx, czytaj_log, zyje=lambda: True, zegar=time.monotonic):
        self.qmp, self.kat, self.ktx, self.czytaj_log, self.zyje, self.zegar = qmp, pathlib.Path(kat), ktx, czytaj_log, zyje, zegar
        self.oczekiwane = list(ktx.kontrakt['punkty'])
        self.widziane = set()
        self.rekordy = []

    def krok(self):
        """Obsluguje nowe kompletne linie okien. Zwraca liczbe obsluzonych (0 = brak nowych)."""
        log = self.czytaj_log()
        nowe = [mt[1] for mt in RE_OKNO.finditer(log) if mt[1] not in self.widziane]
        for i, n in enumerate(nowe):
            self.widziane.add(n)
            nr = self.oczekiwane.index(n) if n in self.oczekiwane else None
            oczek = self.nastepny()
            if nr is None:
                self.rekordy.append({'punkt': n, 'status': 'NIEOCZEKIWANY', 'powod': 'punkt spoza kontraktu - bez przechwycenia'})
            elif n != oczek:
                self.rekordy.append({'punkt': n, 'numer': nr, 'status': 'POZA-KOLEJNOSCIA', 'powod': f'oczekiwany {oczek!r}'})
            elif i < len(nowe) - 1:
                self.rekordy.append({'punkt': n, 'numer': nr, 'status': 'POMINIETY',
                                     'powod': 'kolejne okno pojawilo sie przed zatrzymaniem'})
            elif not self.zyje():
                self.rekordy.append({'punkt': n, 'numer': nr, 'status': 'POMINIETY', 'powod': 'QEMU nie dziala'})
            else:
                self.rekordy.append(obsluz_punkt(self.qmp, self.kat, self.ktx, n, nr, self.czytaj_log, self.zegar))
        return len(nowe)

    def nastepny(self):
        rozl = {r['punkt'] for r in self.rekordy}
        return next((p for p in self.oczekiwane if p not in rozl), None)

    def rozliczenie(self):
        st = {r['punkt']: r['status'] for r in self.rekordy}
        brak = [p for p in self.oczekiwane if p not in st]
        kompletna = not brak and all(st.get(p) == 'PRZECHWYCONY' for p in self.oczekiwane) and \
            all(r['status'] == 'PRZECHWYCONY' for r in self.rekordy)
        sl = self.ktx.kontrakt.get('sledzenie') or []
        okna = []
        for i in range(1, len(self.oczekiwane)):
            a, b = self.oczekiwane[i - 1], self.oczekiwane[i]
            if st.get(a) != 'PRZECHWYCONY' or st.get(b) != 'PRZECHWYCONY':
                h = 'NIEKOMPLETNE (brak opublikowanej migawki na granicy okna - historii nie odtwarza sie z pozniejszych migawek)'
            elif i < len(sl) and sl[i] == 'TYLKO_STAN':
                h = 'CELOWO-NIEZBIERANE (atrybucja wylacznie stanowa)'
            else:
                h = 'DO-AUDYTU-OFFLINE (kompletnosc ustala atrybucja po zatrzymaniu VM)'
            okna.append({'przed': a, 'po': b, 'historia_zdarzen': h})
        return {'oczekiwane': self.oczekiwane, 'statusy': st, 'nieobsluzone': brak, 'okna_zdarzen': okna,
                'werdykt_przechwycenia': 'KOMPLETNE' if kompletna else 'NIEKOMPLETNE'}

    def audyty_odroczone(self, sciezka_kontraktu):
        """Polecenia audytu do wykonania PO zatrzymaniu VM (pod uruchamiaczem, budzet audytora 640 MiB).
        KVM3-V6-AUD-R (D3): artefakt formatu 5 (sekcja stan_v6) -> JEDNO obowiazkowe polecenie lancucha akceptacji
        (akceptacja_kvm3v6.py wykonaj): pelny inwentarz z KONTRAKTU (audyt + walidacja stanu V6 kazdego punktu,
        atrybucje kolejnych par) i decyzja koncowa - dekoder stanu nie jest krokiem recznym. Formaty historyczne bez zmian."""
        diag = (self.ktx.uklad.get('diag') or {})
        if diag.get('format') == 5 and self.ktx.uklad.get('stan_v6'):
            import akceptacja_kvm3v6 as A6
            k = str(pathlib.Path(sciezka_kontraktu).resolve())
            return [['akceptacja_kvm3v6.py', 'wykonaj', '--katalog', str(self.kat.resolve()), '--kontrakt', k,
                     '--elf', '<ELF>', '--stripped', '<STRIPPED>', '--iso', '<ISO>', '--efi', '<EFI>', '--uklad', '<UKLAD>'],
                    {'inwentarz_wymagany': [x['id'] for x in A6.polecenia(self.kat, k)],
                     'polityka': A6.POLITYKA_NATYWNA_V6.nazwa}]
        out = []
        pub = [r for r in self.rekordy if r.get('status') == 'PRZECHWYCONY']
        for r in pub:
            out.append(['audyt_offline_6s5a.py', str(self.kat / r['migawka']), '--tryb', 'natywny', '--kontrakt',
                        str(sciezka_kontraktu), '--punkt', r['punkt'], '--wyjscie', str(self.kat / f'audyt-{r["migawka"]}.json')])
        for a, b in zip(pub, pub[1:]):
            out.append(['atrybucja_tablic_6s5a.py', str(self.kat / a['migawka']), str(self.kat / b['migawka']), '--tryb', 'natywny',
                        '--kontrakt', str(sciezka_kontraktu), '--punkt-przed', a['punkt'], '--punkt-po', b['punkt'],
                        '--wyjscie', str(self.kat / f'atrybucja-{a["numer"]:02d}-{b["numer"]:02d}.json')])
        return out


# ------------------------------------------------------------------ tozsamosc i metadane (przed startem / po starcie)
def sprawdz_artefakty_startowe(kontrakt, pliki, uklad, adapter=pathlib.Path(__file__).resolve()):
    """pliki: {'elf_sha256': sciezka, 'stripped_sha256': ..., 'iso_sha256': ..., 'efi_sha256': ...}. Zwraca liste bledow."""
    b = []
    for k, p in pliki.items():
        h = sha256_pliku(p)
        if h != kontrakt.get(k):
            b.append(f'{k}: plik {h} != kontrakt {kontrakt.get(k)}')
    h = sha256_pliku(adapter)
    if h != kontrakt.get('adapter_sha256'):
        b.append(f'adapter_sha256: {h} != kontrakt {kontrakt.get("adapter_sha256")}')
    if uklad.get('wersja_ukladu') != UK.WERSJA_UKLADU or uklad.get('braki'):
        b.append('uklad: wersja != kvm3-1 albo braki')
    if UK.kanoniczny(uklad) != kontrakt.get('uklad_sha256'):
        b.append('uklad_sha256: tozsamosc liczona z ukladu != kontrakt')
    if uklad.get('elf_sha256') != kontrakt.get('elf_sha256'):
        b.append('uklad pochodzi z innego ELF niz kontrakt')
    if bool(uklad.get('diagnostyczny')) != (kontrakt.get('rodzaj_artefaktu') == 'diagnostyczny'):
        b.append('rodzaj artefaktu != uklad.diagnostyczny')
    return b


def metadane_cpu_kvm3(log, qmp, cpuinfo):
    """CPUID goscia (COM1) skrzyzowany z QOM (phys-bits, pdpe1gb, host-phys-bits) i hostem; format migawka.kontrola_cpu."""
    g = re.findall(r'\[6S5A-KVM\] CPU cpuid_maxphyaddr=(\d+) cpuid_page1gb=(\d+)', log)
    q = {}
    sc = (qmp.polecenie('query-cpus-fast').get('return') or [{}])[0].get('qom-path')
    for p in ('phys-bits', 'host-phys-bits', 'pdpe1gb'):
        o = qmp.polecenie('qom-get', path=sc, property=p) if sc else {}
        q[p] = o.get('return')
    a = re.search(r'address sizes\s*:\s*(\d+) bits physical', cpuinfo)
    h = {'phys_bits': int(a[1]) if a else None, 'pdpe1gb': ' pdpe1gb' in cpuinfo.split('\n\n')[0]}
    cpu = {'maxphyaddr': int(g[0][0]) if len(g) == 1 else None, 'page1gb': g[0][1] == '1' if len(g) == 1 else None,
           'dowod': {'qom': q, 'host': h}, 'zrodlo': 'CPUID goscia (COM1) vs QOM/host', 'zweryfikowane': True}
    cpu['zweryfikowane'] = len(g) == 1 and not M.kontrola_cpu(cpu)
    return cpu


PROFIL_QEMU = ('-machine', 'pc,hpet=on', '-cpu', 'max', '-accel', 'kvm', '-m', '2G', '-smp', '1', '-nodefaults',
               '-no-user-config', '-vga', 'std', '-global', 'VGA.vgamem_mb=64', '-audiodev', 'none,id=snd',
               '-device', 'intel-hda', '-device', 'hda-output,audiodev=snd', '-netdev', 'user,id=n1,restrict=on',
               '-device', 'e1000,netdev=n1')
KONIEC_TESTU = '[6S5A-KVM] TESTY ZAKONCZONE'
GOTOWY = 'System operacyjny gotowy!'


KOD_NA_SUCHO = 10   # kontrola tozsamosci bez QEMU zakonczona zgodnie (nie jest wykonaniem natywnym)
KOD_ODMOWY = 4      # odmowa przed wykonaniem (tozsamosc, kontrakt, bramka zasobow) albo KVM nieaktywne
KOD_NIEKOMPLETNA = 2


class PrzerwanieSesji(Exception):
    """6-S.5a-KVM3-V4: wczesne zakonczenie przebiegu (KVM nieaktywne, rozruch nieudany) - ZAWSZE przez finally,
    jeden autorytatywny wynik (poprzednio `return 1/4` w bloku try omijal kod policzony w finally)."""


class Przerwano(BaseException):
    """SIGTERM (np. zewnetrzny timeout) zamieniony na wyjatek: finally zatrzymuje QEMU i zapisuje wynik."""


def mem_available_mib():
    return int(re.search(r'MemAvailable:\s+(\d+)', pathlib.Path('/proc/meminfo').read_text())[1]) >> 10


def odmowa(powod, **dodatkowe):
    """Odmowa przed utworzeniem katalogu sesji: JSON na stdout z TYM SAMYM kodem, ktory zwraca proces."""
    print(json.dumps(dict({'status_sesji': {'status': 'ODMOWA', 'powody': [powod]}, 'kod_wyjscia': KOD_ODMOWY}, **dodatkowe),
                     ensure_ascii=False, default=str))
    return KOD_ODMOWY


def kod_wyjscia(w):
    """Jednoznaczny kod sesji (6-S.5a-KVM3-P; poprzednio kod 0 takze przy BUDZET-WYCZERPANY). 0 = przechwycenie
    KOMPLETNE (rozruch i test jadra SUKCES, wszystkie punkty kontraktu przechwycone, budzet nieprzekroczony, ISO
    niezmienione) - NIE jest akceptacja (ta wynika wylacznie z audytow offline po zatrzymaniu VM); 2 = sesja NIEKOMPLETNA.
    Ustawia w['status_sesji'] z powodami."""
    pow = []
    if w.get('kvm_nieaktywne'):
        pow.append('KVM nieaktywne (bez powrotu do TCG)')
    if w.get('wyjatek'):
        pow.append(f'wyjatek wewnetrzny: {w["wyjatek"]}')
    if w.get('przerwano'):
        pow.append(f'przerwano: {w["przerwano"]}')
    if w.get('wyjatek_finalizacji'):
        pow.append(f'wyjatek finalizacji: {w["wyjatek_finalizacji"]}')
    if w.get('budzet_przekroczony'):
        pow.append('budzet QEMU przekroczony (proces zabity)')
    if w.get('rozruch') != 'SUKCES':
        pow.append(f'rozruch: {w.get("rozruch")!r}')
    if w.get('test') != 'SUKCES':
        pow.append(f'test jadra: {w.get("test")!r}')
    if (w.get('rozliczenie') or {}).get('werdykt_przechwycenia') != 'KOMPLETNE':
        pow.append('przechwycenie punktow niekompletne')
    if w.get('iso_po') != 'NIEZMIENIONE':
        pow.append(f'ISO po sesji: {w.get("iso_po")!r}')
    w['status_sesji'] = {'status': 'NIEKOMPLETNA' if pow else 'PRZECHWYCENIE-KOMPLETNE', 'powody': pow,
                         'uwaga': 'status przechwycenia nie jest akceptacja; akceptacja wylacznie z audytow offline'}
    if w.get('kvm_nieaktywne'):
        return KOD_ODMOWY
    return KOD_NIEKOMPLETNA if pow else 0


def polecenie_qemu(kod_ovmf, zmienne, iso, com1, sock):
    """Profil 6-S.5a v2 (KVM-2) bez zmian: JEDEN port szeregowy (bez COM2), 2 GiB, 1 vCPU, KVM jedynym akceleratorem."""
    return ['qemu-system-x86_64', *PROFIL_QEMU,
            '-drive', f'if=pflash,format=raw,unit=0,readonly=on,file={kod_ovmf}',
            '-drive', f'if=pflash,format=raw,unit=1,file={zmienne}',
            '-drive', f'if=none,id=cd0,media=cdrom,readonly=on,format=raw,file={iso}',
            '-device', 'ide-cd,drive=cd0,bootindex=1', '-boot', 'strict=on',
            '-serial', f'file:{com1}', '-qmp', f'unix:{sock},server=on,wait=off', '-display', 'none']


def main():
    """Jedyny punkt wyjscia: kod procesu == kod_wyjscia w JSON na kazdej sciezce; nieobsluzony wyjatek przed sesja =
    NIEKOMPLETNA (2) z JSON na stdout (nigdy traceback z kodem 1 sprzecznym z raportem)."""
    try:
        return przebieg_glowny()
    except SystemExit:
        raise
    except BaseException as e:  # noqa: BLE001
        print(json.dumps({'status_sesji': {'status': 'NIEKOMPLETNA', 'powody': [f'wyjatek wewnetrzny: {type(e).__name__}: {e}']},
                          'kod_wyjscia': KOD_NIEKOMPLETNA}, ensure_ascii=False))
        return KOD_NIEKOMPLETNA


def przebieg_glowny():  # pragma: no cover - uruchamia QEMU/KVM: WYLACZNIE po osobnej autoryzacji wlasciciela (procedura KVM-3)
    a = argparse.ArgumentParser()
    for x in ('--kontrakt', '--iso', '--elf', '--stripped', '--efi', '--uklad', '--katalog'):
        a.add_argument(x, required=True)
    a.add_argument('--wykonaj-kvm3', action='store_true', help='bez flagi: tylko kontrola tozsamosci (bez QEMU)')
    o = a.parse_args()
    import subprocess
    import threading
    kontrakt, bk = M.wczytaj_kontrakt_tozsamosci(o.kontrakt)
    if bk:
        return odmowa(f'kontrakt: {bk}')
    if kontrakt.get('wersja_kontraktu', 1) != 2:
        return odmowa('sesja KVM-3 wymaga kontraktu v2 (manifest narzedzi, plan sledzenia)')
    bn = M.sprawdz_narzedzia(kontrakt)
    if bn:
        return odmowa(f'tozsamosc narzedzi hosta: {bn}')
    uklad = json.loads(pathlib.Path(o.uklad).read_text())
    b = sprawdz_artefakty_startowe(kontrakt, {'elf_sha256': o.elf, 'stripped_sha256': o.stripped, 'iso_sha256': o.iso,
                                              'efi_sha256': o.efi}, uklad)
    if b:
        return odmowa(f'tozsamosc artefaktow: {b}')
    okna = zakresy_okna(I.parsuj_nm(subprocess.run(['x86_64-linux-gnu-nm', '-C', '-S', o.elf], capture_output=True,
                                                   text=True, check=True).stdout))
    import awaryjne_6s5a as AW
    try:                                                     # V6-OBS-R: sciezka B (CFI, miejsca wywolan) z TEGO ELF;
        elf = AW.Elf(pathlib.Path(o.elf).read_bytes())       # ELF nieczytelny = brak sciezki B (punkty spoza okna
    except (AW.BladElf, OSError):                            # odrzucane), nigdy przyjecie bez dowodu
        elf = None
    if elf is not None and FUNKCJA_OKNA in okna and KX.okno_elf(elf) != okna[FUNKCJA_OKNA]:
        return odmowa(f'okno audytu: nm {okna[FUNKCJA_OKNA]} != .symtab {KX.okno_elf(elf)}')
    if not o.wykonaj_kvm3:
        print(json.dumps({'tozsamosc': 'ZGODNA', 'okna': {k: [hex(x), hex(y)] for k, (x, y) in okna.items()},
                          'narzedzia': 'ZGODNE z manifestem kontraktu', 'qemu': 'NIE URUCHOMIONO (brak --wykonaj-kvm3)', 'kod_wyjscia': KOD_NA_SUCHO},
                         indent=1))
        return KOD_NA_SUCHO
    from blokada_qemu import WylacznoscQemu
    import uruchom_ovmf as U
    import sesja_6s4 as S4
    import sesja_6s5a as H                       # historyczny adapter: tylko segmenty_audytora (bez zmian)
    bn = M.sprawdz_narzedzia(kontrakt)           # po imporcie leniwym: wszystkie zaladowane moduly == manifest
    if bn:
        return odmowa(f'tozsamosc narzedzi hosta (po imporcie): {bn}')
    mem = mem_available_mib()
    if mem < 4096:
        return odmowa(f'bramka zasobow: MemAvailable {mem} MiB < 4096 MiB')
    if not re.fullmatch(r'[A-Za-z0-9_-]+', kontrakt['sesja']):
        return odmowa('niedozwolona nazwa sesji')
    kat = pathlib.Path(o.katalog) / kontrakt['sesja']
    kat.mkdir(parents=True, exist_ok=False)
    kn = kat / 'kopia-narzedzi'                  # zachowane dokladne wersje modulow (manifest kontraktu)
    kn.mkdir()
    for nazwa in sorted(kontrakt['narzedzia']['pliki']):
        shutil.copy2(pathlib.Path(__file__).resolve().parent / nazwa, kn / nazwa)
    S4.ELF = pathlib.Path(o.elf).resolve()
    w = {'sesja': kontrakt['sesja'], 'adapter': WERSJA_ADAPTERA, 'mem_available_mib_przed': mem, 'budzet_s': BUDZET_S,
         'kontrakt_sha256': sha256_pliku(o.kontrakt), 'okna': {k: [hex(x), hex(y)] for k, (x, y) in okna.items()}}
    zapis = lambda: zapisz_json_atomowo(kat / f'sesja-{int(time.monotonic() * 1000)}.json', w)  # noqa: E731
    zmienne = kat / 'OVMF_VARS_4M.prywatna.fd'
    shutil.copyfile(U.ZMIENNE, zmienne)
    com1, sock = kat / 'com1.log', kat / 'qmp.sock'
    pol = polecenie_qemu(U.KOD, zmienne, pathlib.Path(o.iso).resolve(), com1, sock)
    zapisz_json_atomowo(kat / 'polecenie.json', pol)
    czytaj = lambda: com1.read_bytes().decode('latin-1') if com1.exists() else ''  # noqa: E731
    P = None
    with WylacznoscQemu(60):
        with open(kat / 'qemu.log', 'w') as ql:
            proc = subprocess.Popen(pol, stdout=ql, stderr=subprocess.STDOUT)
        t0 = time.monotonic()
        termin = t0 + BUDZET_S
        straznik = threading.Timer(BUDZET_S, lambda: (w.__setitem__('budzet_przekroczony', True), proc.kill()))
        straznik.daemon = True
        straznik.start()
        qmp = None
        stary_sigterm = signal.getsignal(signal.SIGTERM)
        signal.signal(signal.SIGTERM, lambda *_: (_ for _ in ()).throw(Przerwano('SIGTERM')))
        try:
          try:
            qmp = U.Qmp(sock, limit=30)
            w['query-kvm'] = qmp.polecenie('query-kvm').get('return')
            if not (w['query-kvm'] or {}).get('enabled') or not w['query-kvm'].get('present'):
                w['wynik'] = 'BLOCKED: KVM nieaktywne - bez powrotu do TCG'
                w['kvm_nieaktywne'] = True
                raise PrzerwanieSesji('kvm')
            stan, _ = S4.czekaj(com1, proc, GOTOWY, max(1, termin - time.monotonic()))
            w['rozruch'] = stan
            if stan != 'SUKCES':
                w['wynik'] = 'BLOCKED: rozruch ' + stan
                raise PrzerwanieSesji('rozruch')
            while time.monotonic() < termin - ZAPAS_PRZECHWYCENIA_S:
                log = czytaj()
                if P is None and RE_OKNO.search(log):
                    seg = H.segmenty_audytora(S4.ELF, S4.baza_fizyczna(log, S4.segmenty()))
                    cpu = metadane_cpu_kvm3(log, qmp, pathlib.Path('/proc/cpuinfo').read_text())
                    w['cpu'] = cpu
                    P = Przechwytywanie(qmp, kat, Kontekst(kontrakt, uklad, okna, cpu, seg, elf,
                                                           pathlib.Path(o.elf).resolve()), czytaj,
                                        zyje=lambda: proc.poll() is None)
                if P is not None:
                    qmp.s.settimeout(120)
                    n = P.krok()
                    qmp.s.settimeout(10)
                    if n:
                        continue
                por = [x for x in S4.PORAZKI if x in log]
                if por:
                    w['test'] = 'PORAZKA:' + por[0]
                    break
                if KONIEC_TESTU in log:
                    w['test'] = 'SUKCES'
                    break
                if proc.poll() is not None:
                    w['test'] = f'QEMU-ZAKONCZONY:{proc.returncode}'
                    break
                time.sleep(0.2)
            w.setdefault('test', 'BUDZET-WYCZERPANY')
          except PrzerwanieSesji:
            pass
          except Exception as e:  # noqa: BLE001 - wyjatek wewnetrzny: wynik NIEKOMPLETNA, nigdy cichy sukces
            w['wyjatek'] = f'{type(e).__name__}: {e}'
          except (KeyboardInterrupt, Przerwano) as e:
            w['przerwano'] = f'{type(e).__name__}: {e}' if str(e) else type(e).__name__
        finally:
            signal.signal(signal.SIGTERM, stary_sigterm)
            try:   # finalizacja nie moze ominac zapisu wyniku: wyjatek -> NIEKOMPLETNA
                if P is not None:
                    w['punkty'] = P.rekordy
                    w['rozliczenie'] = P.rozliczenie()
                else:
                    w['rozliczenie'] = {'werdykt_przechwycenia': 'NIEKOMPLETNE', 'nieobsluzone': list(kontrakt['punkty'])}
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
                # audyty WYLACZNIE po zatrzymaniu VM (osobne obciazenia pod uruchamiaczem, budzet audytora 640 MiB)
                if P is not None:
                    zapisz_json_atomowo(kat / 'audyty-odroczone.json', P.audyty_odroczone(pathlib.Path(o.kontrakt).resolve()))
            except BaseException as e:  # noqa: BLE001
                w['wyjatek_finalizacji'] = f'{type(e).__name__}: {e}'
            w['kod_wyjscia'] = kod_wyjscia(w)
            zapis()
            print(json.dumps({k: w.get(k) for k in ('query-kvm', 'rozruch', 'test', 'rozliczenie', 'qemu_vmhwm_kib',
                                                    'qemu_czas_s', 'iso_po', 'status_sesji', 'kod_wyjscia')}, indent=1, ensure_ascii=False,
                             default=str))
    return w['kod_wyjscia']


if __name__ == '__main__':
    sys.exit(main())
