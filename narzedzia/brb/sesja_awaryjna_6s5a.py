#!/usr/bin/env python3
"""Faza 6-S.5a-FAIL-PREP: adapter JEDNEJ natywnej sesji sciezki awaryjnej (F-H1 | F-H4 | F-DMA).

URUCHOMIENIE SESJI (--wykonaj-kvm) WYMAGA OSOBNEJ AUTORYZACJI WLASCICIELA DLA KAZDEJ SESJI. Bez flagi: wylacznie kontrola
tozsamosci (bez QEMU). Testy uzywaja logiki obserwacji z atrapami QMP / pamieci.

Adapter NIE ocenia: zapisuje surowe dowody (COM1, rejestry, bajty symboli z ukladu, ramka F-H4, instrukcje przy RIP F-H1,
stan urzadzenia QEMU F-DMA) do dowody.json + plikow ze skrotami. Decyzja: awaryjne_6s5a.py decyduj (po zatrzymaniu VM).
Reuzyte z sesja_kvm3_6s5a: profil QEMU (KVM, 2 GiB, 1 vCPU, bez COM2), scisle parsowanie rejestrow, rozpoznanie okna,
kontrola wstrzymania; z migawka_6s5a: ZrodloQMP (odczyt przez CR3 z rejestrow, NOWY czytnik na obserwacje).
Profil F-DMA: + '-object rng-builtin,id=rng0 -device virtio-rng-pci,rng=rng0' (jedyne dodatkowe urzadzenie; F-H1/F-H4
bez zmian profilu). Budzet sesji 300 s; MemAvailable >= 4096 MiB przed startem.

6-S.5a-FAIL-AUD-R (adapter fail-aud-r-1, dowody wersja 2): w obserwacjach okna (F-H4 / F-DMA) dodatkowo OGRANICZONY zrzut
stosu (STOS_BAJTY od RSP) przy zatrzymanej VM: strony tlumaczone przez AKTYWNY CR3 tej obserwacji (tablice stron, nie
VA == PA), bajty czytane spod przetlumaczonych PA, zapis 'stos' zwiazany z punktem, numerem, sesja i skrotem surowych
rejestrow tej samej obserwacji. Adapter NIE ustala powrotu do okna (zadnego pola 'rip_powrot_do_okna'): weryfikacja
offline (awaryjne_6s5a.py, CFI + bajty ELF). Katalog dossier wylacznie z zwalidowanej sesji kontraktu (katalog_sesji).

Obserwacje:
  F-H1: po linii [KERNEL-PANIC] + 2 s: stop -> FH1-STOP-1 -> cont -> 5 s -> stop -> FH1-STOP-2 -> quit (brak cont).
  F-H4 / F-DMA: okna '[6S5A-F] PUNKT <n> OKNO' (IF = 0, RIP w diag6s5a_okno_audytu): stop -> obserwacja -> cont; po
  komplecie punktow i 'SCENARIUSZ ZAKONCZONY' + 3 s: quit.
"""
import argparse
import json
import os
import pathlib
import re
import shutil
import signal
import struct
import sys
import time

KAT_N = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(KAT_N))
import awaryjne_6s5a as AW  # noqa: E402
import sesja_kvm3_6s5a as S  # noqa: E402

WERSJA_ADAPTERA = 'fail-aud-r-1'
STOS_BAJTY = 512
BUDZET_S = 300.0
RE_OKNO_F = re.compile(r'\[6S5A-F\] PUNKT (\S+) OKNO ms=(\d+)\r?\n')
PANIKA = '[KERNEL-PANIC] Start zatrzymany'
KONIEC = '[6S5A-F] SCENARIUSZ ZAKONCZONY'
PROFIL_FDMA = ('-object', 'rng-builtin,id=rng0', '-device', 'virtio-rng-pci,rng=rng0')


class BladObserwacji(Exception):
    pass


def zapisz_plik(kat, rel, b):
    p = pathlib.Path(kat) / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    with open(p, 'xb') as f:
        f.write(b)
        f.flush()
        os.fsync(f.fileno())
    return {'plik': rel, 'sha256': AW.sha256_bajtow(b), 'dlugosc': len(b)}


def com1_bajty(czytaj_log):
    return len(czytaj_log().encode('latin-1', 'replace'))


def katalog_sesji(baza, sesja, scen):
    """Katalog dossier = baza / sesja z kontraktu; sesja scisle 'fail-<SCEN>-<n>' (bez przechodzenia sciezek); baza i jej
    przodkowie nie sa dowiazaniami; katalog sesji NIE moze istniec (brak ponownego uzycia, brak nadpisywania)."""
    if not isinstance(sesja, str) or not re.fullmatch(r'fail-' + re.escape(scen) + r'-[1-9][0-9]{0,5}', sesja):
        raise ValueError(f'sesja kontraktu {sesja!r} poza przestrzenia nazw fail-{scen}-<n>')
    b = pathlib.Path(os.path.abspath(baza))
    for x in [b] + list(b.parents):
        if x.is_symlink():
            raise ValueError(f'dowiazanie w sciezce katalogu sesji: {x}')
    if b.exists() and not b.is_dir():
        raise ValueError(f'{b} nie jest katalogiem')
    k = b / sesja
    if os.path.lexists(k):
        raise ValueError(f'katalog sesji {k} juz istnieje (ponowne uzycie zabronione)')
    return k


def zrzut_stosu(z, rej, punkt, numer, sesja, surowe, n=STOS_BAJTY):
    """Ograniczony zrzut stosu zatrzymanej VM: strony [RSP, RSP+n) tlumaczone przez aktywny CR3 (z.tlumacz), bajty spod
    tych PA (z.fiz). -> (bajty, opis bez pliku). Blad tlumaczenia = wyjatek (stos niedostepny, nie zgadywany)."""
    va, wynik, strony = rej['RSP'], b'', []
    a = va
    while a < va + n:
        s = a & ~0xFFF
        pa = z.tlumacz(s)
        if pa is None:
            raise ValueError(f'strona stosu {s:#x} niezmapowana w CR3 {rej["CR3"]:#x}')
        k = min(va + n, s + 0x1000) - a
        wynik += z.fiz(pa + (a - s), k)
        strony.append({'va': hex(s), 'pa': hex(pa)})
        a += k
    return wynik, {'va': hex(va), 'cr3': hex(rej['CR3']), 'punkt': punkt, 'numer': numer, 'sesja': sesja,
                   'rejestry_sha256': AW.sha256_bajtow(surowe.encode('utf-8')), 'strony': strony}


def obserwuj(qmp, kat, scen, nazwa, numer, uklad, czytaj_log, nowe_zrodlo, okno=True, zegar=time.monotonic, sesja=None):
    """Jedna obserwacja zatrzymanej VM. nowe_zrodlo(surowe_rejestry, rej) -> czytnik (.zmienna/.wirt/.fiz/.tlumacz).
    okno=True: wymagane okno punktu (F-H4/F-DMA); False: gosc zatrzymany (F-H1). VM NIE jest wznawiana tutaj."""
    nn = f'{numer:02d}-{nazwa}'
    o = {'punkt': nazwa, 'numer': numer, 'status': None, 'czas_s': round(zegar(), 3), 'pamiec': {}}
    try:
        qmp.polecenie('stop')
        ok, st = S.wstrzymana(qmp)
        o['status_po_stop'] = st
        if not ok:
            raise BladObserwacji(f'VM nie jest wstrzymana: {st}')
        log = czytaj_log()
        o['com1_bajty'] = len(log.encode('latin-1', 'replace'))
        if okno and f'PUNKT {nazwa} KONIEC-OKNA' in log:
            o['status'] = 'POMINIETY'
            o['powod'] = 'okno zakonczone przed zatrzymaniem'
            return o
        surowe = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
        rej = S.parsuj_rejestry_scisle(surowe)
        o['rejestry'] = {k: hex(v) for k, v in rej.items()}
        o['rejestry_surowe'] = surowe
        m = re.search(r'\bHLT=(\d)', surowe)
        o['hlt'] = int(m[1]) if m else None
        z = nowe_zrodlo(surowe, rej)
        aw = uklad['awaryjny']
        for n in sorted(aw['symbole']):
            o['pamiec'][n] = zapisz_plik(kat, f'obs-{nn}/{n}.bin', z.zmienna(n, aw['rozmiary'][n]))
        if scen == 'FH1':
            o['pamiec']['instrukcje_rip'] = zapisz_plik(kat, f'obs-{nn}/instrukcje_rip.bin', z.wirt(rej['RIP'] - 2, 4))
        if scen == 'FH4':
            mt = re.search(r'\[6S5A-F\] FH4 RAMKA pa=0x([0-9a-f]{16}) ', log)
            if not mt:
                raise BladObserwacji('brak linii FH4 RAMKA (PA ramki nieznana)')
            o['pamiec']['ramka'] = zapisz_plik(kat, f'obs-{nn}/ramka.bin', z.fiz(int(mt[1], 16), 4096))
        if scen == 'FDMA':
            pola = aw['pola']
            rng = z.zmienna('g_virtio_rng', aw['rozmiary']['g_virtio_rng'])
            vq_va = struct.unpack_from('<Q', rng, pola['rng_vq'])[0]
            if vq_va:
                o['pamiec']['virtqueue'] = zapisz_plik(kat, f'obs-{nn}/virtqueue.bin', z.wirt(vq_va, pola['vq_rozmiar']))
            o['urzadzenie_qemu'] = stan_urzadzenia_qemu(qmp)
        if okno:
            a, b = (int(x, 16) for x in aw['funkcje']['diag6s5a_okno_audytu'])
            o['rip_w_oknie'] = a <= rej['RIP'] < b
            try:   # dowod surowy dla sciezki B; jego brak nie psuje obserwacji (ocena: brak dowodu = NIEKOMPLETNE)
                sb, so = zrzut_stosu(z, rej, nazwa, numer, sesja, surowe)
                o['stos'] = dict(zapisz_plik(kat, f'obs-{nn}/stos.bin', sb), **so)
            except Exception as e:  # noqa: BLE001
                o['stos_blad'] = f'{type(e).__name__}: {e}'
        surowe2 = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
        ok2, _ = S.wstrzymana(qmp)
        o['vm_nieruchoma'] = ok2 and surowe2 == surowe
        o['com1_bajty_po'] = com1_bajty(czytaj_log)
        o['status'] = 'PRZECHWYCONY' if o['vm_nieruchoma'] else 'NIEKOMPLETNY'
    except Exception as e:  # noqa: BLE001 - kazdy blad = obserwacja niekompletna (nigdy cichy sukces)
        o['status'] = o['status'] or 'BLAD'
        o['blad'] = f'{type(e).__name__}: {e}'
    return o


def stan_urzadzenia_qemu(qmp):
    """Stan urzadzenia po stronie QEMU (x-query-virtio-status). INFORMACYJNY: nie jest dowodem wyciszenia DMA."""
    lst = qmp.polecenie('x-query-virtio').get('return') or []
    rng = [d for d in lst if 'rng' in str(d.get('name', '')).lower()]
    if len(rng) != 1:
        return {'blad': f'virtio-rng: {len(rng)} urzadzen'}
    s = qmp.polecenie('x-query-virtio-status', path=rng[0]['path']).get('return') or {}
    return {'path': rng[0]['path'], 'status': s.get('status'), 'device-endian': s.get('device-endian'),
            'broken': s.get('broken'), 'disabled': s.get('disabled'), 'uwaga': 'informacyjnie; nie dowodzi wyciszenia'}


def dowody(scen, kontrakt_aw, toz, sesja, obserwacje, com1_opis, koniec, narzedzia_sha):
    art = {k: toz.get(k) for k in ('commit', 'rodzaj_artefaktu', 'instrumentacja_sha256', 'elf_sha256', 'stripped_sha256',
                                   'iso_sha256', 'efi_sha256', 'uklad_sha256', 'adapter_sha256')}
    art.update(kontrakt_awaryjny_sha256=AW.sha256_json(kontrakt_aw), narzedzia_manifest_sha256=narzedzia_sha,
               narzedzia_commit=kontrakt_aw.get('narzedzia_commit'))
    return {'format': AW.FORMAT_DOWODOW, 'wersja': AW.WERSJA_DOWODOW, 'adapter': WERSJA_ADAPTERA, 'scenariusz': scen, 'sesja': sesja,
            'artefakty': art, 'com1': com1_opis, 'obserwacje': obserwacje, 'koniec': koniec}


def polecenie(scen, kod_ovmf, zmienne, iso, com1, sock):
    p = S.polecenie_qemu(kod_ovmf, zmienne, iso, com1, sock)
    if scen == 'FDMA':
        i = p.index('-drive')
        p = p[:i] + list(PROFIL_FDMA) + p[i:]
    assert p.count('-serial') == 1 and '-accel' in p and p[p.index('-accel') + 1] == 'kvm' and p[p.index('-m') + 1] == '2G'
    return p


def przebieg(o):  # pragma: no cover - QEMU/KVM: WYLACZNIE po osobnej autoryzacji wlasciciela (jedna sesja = jedna zgoda)
    import subprocess
    import threading
    import manifest_narzedzi_kvm3p as MN
    import migawka_6s5a as M
    import audyt_tablic as A
    toz, bt = M.wczytaj_kontrakt_tozsamosci(o.tozsamosc)
    if bt:
        return S.odmowa(f'tozsamosc: {bt}')
    ka = json.loads(pathlib.Path(o.kontrakt).read_text())
    bk = AW.bledy_kontraktu_awaryjnego(ka)
    if bk or AW.sha256_pliku(o.tozsamosc) != ka['tozsamosc_sha256'] or ka['sesja'] != toz['sesja']:
        return S.odmowa(f'kontrakt awaryjny: {bk or "niezwiazany z tozsamoscia"}')
    scen = ka['scenariusz']
    bn = MN.sprawdz(ka['narzedzia']) + MN.sprawdz_zaladowane(ka['narzedzia'])
    if bn:
        return S.odmowa(f'narzedzia: {bn}')
    uklad = json.loads(pathlib.Path(o.uklad).read_text())
    if (uklad.get('awaryjny') or {}).get('scenariusz') != scen:
        return S.odmowa('uklad nie jest ukladem awaryjnym tego scenariusza')
    b = S.sprawdz_artefakty_startowe(toz, {'elf_sha256': o.elf, 'stripped_sha256': o.stripped, 'iso_sha256': o.iso,
                                           'efi_sha256': o.efi}, uklad, adapter=pathlib.Path(__file__).resolve())
    if b:
        return S.odmowa(f'artefakty: {b}')
    if not o.wykonaj_kvm:
        try:
            katalog_sesji(o.katalog, ka['sesja'], scen)      # proba na sucho: ta sama walidacja przestrzeni nazw, bez tworzenia
        except ValueError as e:
            return S.odmowa(f'katalog sesji: {e}')
        print(json.dumps({'tozsamosc': 'ZGODNA', 'scenariusz': scen, 'qemu': 'NIE URUCHOMIONO', 'kod_wyjscia': S.KOD_NA_SUCHO}))
        return S.KOD_NA_SUCHO
    from blokada_qemu import WylacznoscQemu
    import uruchom_ovmf as U
    mem = S.mem_available_mib()
    if mem < 4096:
        return S.odmowa(f'MemAvailable {mem} MiB < 4096 MiB')
    try:
        kat = katalog_sesji(o.katalog, ka['sesja'], scen)
    except ValueError as e:
        return S.odmowa(f'katalog sesji: {e}')
    kat.mkdir(parents=True, exist_ok=False)
    zmienne = kat / 'OVMF_VARS_4M.prywatna.fd'
    shutil.copyfile(U.ZMIENNE, zmienne)
    com1, sock = kat / 'com1.log', kat / 'qmp.sock'
    pol = polecenie(scen, U.KOD, zmienne, pathlib.Path(o.iso).resolve(), com1, sock)
    S.zapisz_json_atomowo(kat / 'polecenie.json', pol)
    czytaj = lambda: com1.read_bytes().decode('latin-1') if com1.exists() else ''  # noqa: E731
    obs, koniec, w = [], {}, {'mem_available_mib_przed': mem}
    punkty = list(ka['punkty'])

    def zrodlo_dla(nn):
        def f(surowe, rej):
            z = M.ZrodloQMP(qmp, {k: int(v, 16) for k, v in uklad['awaryjny']['symbole'].items()},
                            (kat / f'tmp-{nn}.bin').resolve())
            z._tekst, z.baza = surowe, rej['CR3'] & A.MASKA_ADRESU
            return z
        return f

    with WylacznoscQemu(60):
        with open(kat / 'qemu.log', 'w') as ql:
            proc = subprocess.Popen(pol, stdout=ql, stderr=subprocess.STDOUT)
        t0 = time.monotonic()
        termin = t0 + BUDZET_S
        straznik = threading.Timer(BUDZET_S, proc.kill)
        straznik.daemon = True
        straznik.start()
        qmp = None
        signal.signal(signal.SIGTERM, lambda *_: (_ for _ in ()).throw(S.Przerwano('SIGTERM')))
        try:
            qmp = U.Qmp(sock, limit=30)
            w['query-kvm'] = qmp.polecenie('query-kvm').get('return')
            if not (w['query-kvm'] or {}).get('enabled'):
                koniec = {'powod': 'KVM-NIEAKTYWNE'}
                raise S.PrzerwanieSesji('kvm')
            while time.monotonic() < termin - 20 and proc.poll() is None and len(obs) < len(punkty):
                log = czytaj()
                if scen == 'FH1':
                    if PANIKA in log:
                        time.sleep(2.0)
                        nn = f'{len(obs):02d}-{punkty[len(obs)]}'
                        obs.append(obserwuj(qmp, kat, scen, punkty[len(obs)], len(obs), uklad, czytaj, zrodlo_dla(nn),
                                            okno=False))
                        if len(obs) < len(punkty):
                            qmp.polecenie('cont')
                            time.sleep(5.0)
                        continue
                else:
                    nowe = [m[1] for m in RE_OKNO_F.finditer(log)][len(obs):]
                    if nowe:
                        n = nowe[0]
                        if n != punkty[len(obs)] or len(nowe) > 1:
                            obs.append({'punkt': n, 'status': 'POZA-KOLEJNOSCIA-LUB-POMINIETY'})
                            break
                        nn = f'{len(obs):02d}-{n}'
                        obs.append(obserwuj(qmp, kat, scen, n, len(obs), uklad, czytaj, zrodlo_dla(nn), sesja=ka['sesja']))
                        qmp.polecenie('cont')
                        continue
                time.sleep(0.2)
            if len(obs) == len(punkty) and scen != 'FH1':
                t1 = time.monotonic()
                while KONIEC not in czytaj() and time.monotonic() < min(termin - 10, t1 + 30):
                    time.sleep(0.2)
                time.sleep(3.0)
            koniec = {'powod': 'ZAKONCZONO-PO-OBSERWACJACH' if len(obs) == len(punkty) else
                      ('QEMU-ZAKONCZYL' if proc.poll() is not None else 'BUDZET')}
        except S.PrzerwanieSesji:
            pass
        except BaseException as e:  # noqa: BLE001
            koniec = {'powod': 'WYJATEK', 'blad': f'{type(e).__name__}: {e}'}
        finally:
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
            koniec.update(qemu_kod=proc.returncode, czas_s=round(time.monotonic() - t0, 1),
                          iso_po='NIEZMIENIONE' if S.sha256_pliku(o.iso) == toz['iso_sha256'] else 'ZMIENIONE')
            c = com1.read_bytes() if com1.exists() else b''
            d = dowody(scen, ka, toz, ka['sesja'], obs, {'plik': 'com1.log', 'sha256': AW.sha256_bajtow(c), 'dlugosc': len(c)},
                       koniec, AW.sha256_json(ka['narzedzia']))
            S.zapisz_json_atomowo(kat / 'dowody.json', d)
            S.zapisz_json_atomowo(kat / 'sesja.json', w)
    kod = 0 if koniec.get('powod') == 'ZAKONCZONO-PO-OBSERWACJACH' else S.KOD_NIEKOMPLETNA
    print(json.dumps({'scenariusz': scen, 'koniec': koniec, 'obserwacje': [x.get('status') for x in obs], 'kod_wyjscia': kod,
                      'uwaga': 'status sesji nie jest akceptacja: awaryjne_6s5a.py decyduj'}))
    return kod


def main():  # pragma: no cover
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    for x in ('--kontrakt', '--tozsamosc', '--iso', '--elf', '--stripped', '--efi', '--uklad', '--katalog'):
        a.add_argument(x, required=True)
    a.add_argument('--wykonaj-kvm', action='store_true', help='bez flagi: tylko kontrola tozsamosci (bez QEMU)')
    return przebieg(a.parse_args())


if __name__ == '__main__':  # pragma: no cover
    sys.exit(main())
