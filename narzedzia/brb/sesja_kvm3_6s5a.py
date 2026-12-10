#!/usr/bin/env python3
"""Faza 6-S.5a-AUD-R: adapter sesji KVM-3 (WERSJA kvm3-1). Historyczne adaptery (sesja_6s5a.py, kopie w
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
    rejestry parsowane SCISLE (kazde pole dokladnie raz), IF = 0, CPL = 0, CR3 = baza z twierdzenia punktu, RIP w
    diag6s5a_okno_audytu albo w dozwolonej funkcji zegara z adresem powrotu do okna na stosie;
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
import struct
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import audyt_tablic as A  # noqa: E402
import migawka_6s5a as M  # noqa: E402
import inspekcja_ist_6s5a as I  # noqa: E402
import uklad_jadra_kvm3 as UK  # noqa: E402

WERSJA_ADAPTERA = 'kvm3-1'
BUDZET_S = 300.0
ZAPAS_PRZECHWYCENIA_S = 30.0
RE_OKNO = re.compile(r'PUNKT (\S+) OKNO ms=(\d+)\r?\n')
FUNKCJA_OKNA = 'diag6s5a_okno_audytu'
FUNKCJE_ZEGARA = ('czas_monotoniczny_ns()', 'hpet_odczytaj_tick()')
SLOWA_STOSU = 64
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
    """Z listy parsuj_nm (nm -C -S rzeczywistego ELF): zakres okna i dozwolonych funkcji zegara (adres, rozmiar)."""
    z = {}
    for n in (FUNKCJA_OKNA,) + FUNKCJE_ZEGARA:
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
    """Niezmienne dane sesji: kontrakt, uklad, zakresy okna, dostawcy CPU i segmentow (oba z dowodem)."""
    def __init__(self, kontrakt, uklad, okna, cpu, segmenty):
        self.kontrakt, self.uklad, self.okna, self.cpu, self.segmenty = kontrakt, uklad, okna, cpu, segmenty

    def artefakty(self, punkt, numer):
        a = {k: self.kontrakt.get(k) for k in ('commit', 'rodzaj_artefaktu', 'instrumentacja_sha256', 'sesja') + M.POLA_SHA}
        a.update(punkt=punkt, numer_punktu=numer, adapter_wersja=WERSJA_ADAPTERA)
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


def rip_w_oknie(ktx, rej, zrodlo):
    """RIP w funkcji okna albo w funkcji zegara wywolanej z okna (adres powrotu do okna w pierwszych slowach stosu)."""
    a, b = ktx.okna[FUNKCJA_OKNA]
    if a <= rej['RIP'] < b:
        return True, FUNKCJA_OKNA
    for n in FUNKCJE_ZEGARA:
        c, d = ktx.okna[n]
        if c <= rej['RIP'] < d:
            try:
                st = zrodlo.wirt(rej['RSP'], 8 * SLOWA_STOSU)
            except Exception as e:  # noqa: BLE001
                return False, f'{n}: stos nieczytelny ({e})'
            if any(a <= v < b for v in struct.unpack(f'<{SLOWA_STOSU}Q', st)):
                return True, f'{n} (powrot do {FUNKCJA_OKNA} na stosie)'
            return False, f'{n} bez adresu powrotu do okna na stosie'
    return False, f'RIP {rej["RIP"]:#x} poza oknem'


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
        w_oknie, opis = rip_w_oknie(ktx, rej, zrodlo)
        spoj = {'IF=0': not rej['RFL'] >> 9 & 1, 'CPL=0': rej['CS'] & 3 == 0, 'RIP w oknie': w_oknie,
                'CR3=baza (twierdzenie)': tw['baza_pa'] is not None and tw['baza_pa'] == rej['CR3'] & A.MASKA_ADRESU}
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
        return {'oczekiwane': self.oczekiwane, 'statusy': st, 'nieobsluzone': brak,
                'werdykt_przechwycenia': 'KOMPLETNE' if kompletna else 'NIEKOMPLETNE'}

    def audyty_odroczone(self, sciezka_kontraktu):
        """Polecenia audytu do wykonania PO zatrzymaniu VM (pod uruchamiaczem, budzet audytora 640 MiB)."""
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


def polecenie_qemu(kod_ovmf, zmienne, iso, com1, sock):
    """Profil 6-S.5a v2 (KVM-2) bez zmian: JEDEN port szeregowy (bez COM2), 2 GiB, 1 vCPU, KVM jedynym akceleratorem."""
    return ['qemu-system-x86_64', *PROFIL_QEMU,
            '-drive', f'if=pflash,format=raw,unit=0,readonly=on,file={kod_ovmf}',
            '-drive', f'if=pflash,format=raw,unit=1,file={zmienne}',
            '-drive', f'if=none,id=cd0,media=cdrom,readonly=on,format=raw,file={iso}',
            '-device', 'ide-cd,drive=cd0,bootindex=1', '-boot', 'strict=on',
            '-serial', f'file:{com1}', '-qmp', f'unix:{sock},server=on,wait=off', '-display', 'none']


def main():  # pragma: no cover - uruchamia QEMU/KVM: WYLACZNIE po osobnej autoryzacji wlasciciela (procedura KVM-3)
    a = argparse.ArgumentParser()
    for x in ('--kontrakt', '--iso', '--elf', '--stripped', '--efi', '--uklad', '--katalog'):
        a.add_argument(x, required=True)
    a.add_argument('--wykonaj-kvm3', action='store_true', help='bez flagi: tylko kontrola tozsamosci (bez QEMU)')
    o = a.parse_args()
    import subprocess
    import threading
    kontrakt, bk = M.wczytaj_kontrakt_tozsamosci(o.kontrakt)
    if bk:
        print('ODMOWA: kontrakt:', bk)
        return 4
    uklad = json.loads(pathlib.Path(o.uklad).read_text())
    b = sprawdz_artefakty_startowe(kontrakt, {'elf_sha256': o.elf, 'stripped_sha256': o.stripped, 'iso_sha256': o.iso,
                                              'efi_sha256': o.efi}, uklad)
    if b:
        print('ODMOWA: tozsamosc artefaktow:', b)
        return 4
    okna = zakresy_okna(I.parsuj_nm(subprocess.run(['x86_64-linux-gnu-nm', '-C', '-S', o.elf], capture_output=True,
                                                   text=True, check=True).stdout))
    if not o.wykonaj_kvm3:
        print(json.dumps({'tozsamosc': 'ZGODNA', 'okna': {k: [hex(x), hex(y)] for k, (x, y) in okna.items()},
                          'qemu': 'NIE URUCHOMIONO (brak --wykonaj-kvm3)'}, indent=1))
        return 0
    from blokada_qemu import WylacznoscQemu
    import uruchom_ovmf as U
    import sesja_6s4 as S4
    import sesja_6s5a as H                       # historyczny adapter: tylko segmenty_audytora (bez zmian)
    mem = int(re.search(r'MemAvailable:\s+(\d+)', pathlib.Path('/proc/meminfo').read_text())[1]) >> 10
    if mem < 4096:
        print(f'SESJA: BLOCKED - MemAvailable {mem} MiB < 4096 MiB')
        return 4
    if not re.fullmatch(r'[A-Za-z0-9_-]+', kontrakt['sesja']):
        print('ODMOWA: niedozwolona nazwa sesji')
        return 4
    kat = pathlib.Path(o.katalog) / kontrakt['sesja']
    kat.mkdir(parents=True, exist_ok=False)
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
        try:
            qmp = U.Qmp(sock, limit=30)
            w['query-kvm'] = qmp.polecenie('query-kvm').get('return')
            if not (w['query-kvm'] or {}).get('enabled') or not w['query-kvm'].get('present'):
                w['wynik'] = 'BLOCKED: KVM nieaktywne - bez powrotu do TCG'
                return 4
            stan, _ = S4.czekaj(com1, proc, GOTOWY, max(1, termin - time.monotonic()))
            w['rozruch'] = stan
            if stan != 'SUKCES':
                w['wynik'] = 'BLOCKED: rozruch ' + stan
                return 1
            while time.monotonic() < termin - ZAPAS_PRZECHWYCENIA_S:
                log = czytaj()
                if P is None and RE_OKNO.search(log):
                    seg = H.segmenty_audytora(S4.ELF, S4.baza_fizyczna(log, S4.segmenty()))
                    cpu = metadane_cpu_kvm3(log, qmp, pathlib.Path('/proc/cpuinfo').read_text())
                    w['cpu'] = cpu
                    P = Przechwytywanie(qmp, kat, Kontekst(kontrakt, uklad, okna, cpu, seg), czytaj,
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
            return 0
        finally:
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
            zapis()
            print(json.dumps({k: w.get(k) for k in ('query-kvm', 'rozruch', 'test', 'rozliczenie', 'qemu_vmhwm_kib',
                                                    'qemu_czas_s', 'iso_po')}, indent=1, ensure_ascii=False, default=str))


if __name__ == '__main__':
    sys.exit(main())
