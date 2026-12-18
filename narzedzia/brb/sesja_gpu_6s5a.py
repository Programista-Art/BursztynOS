#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-NATIVE-ADAPTER: izolowany adapter obserwacji JEDNEJ natywnej sesji VirtIO-GPU (kvm-gpu-<n>, GPU1).

URUCHOMIENIE SESJI (--wykonaj-kvm) WYMAGA OSOBNEJ AUTORYZACJI WLASCICIELA (procedura: sprawdz -> uruchom -> akceptuj).
Bez flagi: wylacznie kontrola tozsamosci i walidacja polecenia (bez QEMU, kod 10). Ten etap NIE uruchamia QEMU.

Adapter NIE ocenia (zadnych pol logicznych kontekstu): zapisuje surowe dowody do dossier (format GN.FORMAT_DOWODOW,
wersja 2), decyzja: gpu_natywne_6s5a.py decyduj (po zatrzymaniu VM). Ponowne uzycie BEZ ZMIAN:
  sesja_kvm3_6s5a   - zatwierdzony profil QEMU 6-S.5a (KVM, 2 GiB, 1 vCPU, jeden port szeregowy, ISO tylko do odczytu,
                      QMP), scisly parser 'info registers', zapis atomowy, kody wyjscia, bramka pamieci;
  sesja_awaryjna_6s5a - zapis pliku dowodu ze skrotem (tryb 'x', fsync);
  kontekst_v6_6s5a  - ograniczony zrzut stosu 512 B (tlumaczenie przez aktywny CR3, bajty spod PA; FAIL-AUD-R);
  migawka_6s5a      - ZrodloQMP (odczyt przez tablice stron CR3 tej obserwacji), zbierz / zapisz / wczytaj migawke
                      (tablice stron TEJ obserwacji -> K4 / K5 offline);
  uruchom_ovmf      - transport QMP, OVMF; blokada_qemu - wylacznosc QEMU.
Jedyna zmiana profilu wzgledem zatwierdzonego profilu V6: '-vga std -global VGA.vgamem_mb=64' ->
'-vga none -device virtio-gpu-pci' (2D; bez VirGL, bez blob - wlasciwosci domyslne, weryfikowane offline z
x-query-virtio-status). Okna '[6S5A-G] PUNKT <n> OKNO ms=4000' w kolejnosci kontraktu: stop -> obserwacja -> cont.
Obserwacja: surowe query-status i 'info registers' (przed i po), bajty symboli GPU z ukladu (rekord, sterownik,
urzadzenia VirtIO, obie bitmapy PMM, liczniki sanityzacji), stos 512 B, migawka, surowe QMP: query-pci,
x-query-virtio, x-query-virtio-status (pelne odpowiedzi, takze bledy). Brak / blad = obserwacja niekompletna.

6-S.5a-GPU-PROFILE-R (gpu-adapter-2): profil grafiki z kontraktu ('profil_grafiki'; brak pola = historyczny
virtio-gpu-pci, polityka v3). Profil virtio-vga (polityka v4): '-vga none -device virtio-vga,disable-legacy=on,id=gpu0'
- jeden kontroler; OVMF QemuVideoDxe daje BRB liniowy GOP (Virtio10Dxe pozostawia virtio-vga QemuVideoDxe), jadro
steruje tym samym urzadzeniem przez VirtIO-GPU. id=gpu0 wiaze query-pci (qdev_id) z x-query-virtio
(/machine/peripheral/gpu0/virtio-backend). Dodatkowo: wczesne surowe QMP (query-pci, x-query-virtio, status) PRZED
oczekiwaniem na znaczniki jadra; odmowa rozruchu BRB przed jadrem ('Jadro nie zostalo uruchomione') konczy sesje
powodem ODMOWA-ROZRUCHU-BRB (kod 5) - to brak dowodow GPU, nie porazka GPU, i nie jest ponawiana.

6-S.5a-GPU-PROFILE-AUD-R (gpu-adapter-3, wylacznie dla kontraktu POLITYKA_GPU_NATYWNA_6S5A_v5; kontrakty v3 / v4 nadal
otrzymuja dossier gpu-adapter-2 bez zmian schematu): koniec['wczesne_qmp_kontekst'] = DIAGNOSTYCZNY stan COM1 przed i po
wczesnym zbiorze QMP (bajty, przekazanie BRB '[BRB] 4C skok:', znacznik jadra '[WEJSCIE64]' / '[ROZRUCH] Wejscie
natywne', linie '[6S5A-G]', liczba okien, czas monotoniczny) i kolejnosc. Wczesny zbior: przed rozpoczeciem oczekiwania
adaptera na pierwszy znacznik jadra - NIE dowod, ze jadro nie rozpoczelo wykonywania (VM bez -S).
"""
import argparse
import json
import os
import pathlib
import re
import secrets
import shutil
import signal
import sys
import time

KAT_N = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(KAT_N))
import audyt_tablic as A  # noqa: E402
import awaryjne_6s5a as AW  # noqa: E402
import gpu_natywne_6s5a as GN  # noqa: E402
import kontekst_v6_6s5a as KX  # noqa: E402
import migawka_6s5a as M  # noqa: E402
import sesja_awaryjna_6s5a as SA  # noqa: E402
import sesja_kvm3_6s5a as S  # noqa: E402

WERSJA_ADAPTERA = 'gpu-adapter-2'
KOD_ODMOWA_ROZRUCHU = 5   # BRB odmowil rozruchu przed jadrem (brak dowodow GPU; nie porazka GPU)
RE_PRZEKAZANIE_BRB = re.compile(r'\[BRB\] 4C skok:')
RE_ZNACZNIK_JADRA = re.compile(r'^(\[WEJSCIE64\]|\[ROZRUCH\] Wejscie natywne)', re.M)
RE_BLAD_BRB = re.compile(r'\[BRB\] blad fazy [^:\r\n]*: (BRB-E\d{3})[^\r\n]*')
JADRO_NIE_URUCHOMIONE = 'Jadro nie zostalo uruchomione'
BUDZET_S = 300.0
RE_OKNO_G = re.compile(r'\[6S5A-G\] PUNKT (\S+) OKNO ms=(\d+)\r?\n')
KONIEC = '[6S5A-G] SCENARIUSZ ZAKONCZONY'
SYMBOLE_GPU = ('g_diag6s5ag_dowod', 'g_gpu_drivers', 'g_virtio_devices', 'mapa_bitowa', 'mapa_dostepnosci',
               'g_odmowy_sanityzacji', 'g_zatrzymane_ramki')
POLECENIA_QMP = ('query-pci', 'x-query-virtio', 'x-query-virtio-status')
URZADZENIE_GPU = 'virtio-gpu-pci'
# sterowniki grafiki / wyswietlania QEMU inne niz dokladny profil (fallback VGA, wariant GL / VGA / vhost / rutabaga)
GRAFIKA_ZAKAZANA = re.compile(r'(vga|qxl|cirrus|bochs|ramfb|svga|display|gpu|rutabaga)', re.I)
ZAKAZANE_SLOWA = ('tcg', 'virgl', 'blob', 'venus', 'gl=on', 'opengl', 'rutabaga')
ROZMIAR_STOSU = KX.STOS_BAJTY


def urzadzenie_profilu(profil=GN.PROFIL_V3):
    """Dokladny argument -device urzadzenia wyswietlania profilu (v3: virtio-gpu-pci; v4: virtio-vga,...,id=gpu0)."""
    if profil not in GN.PROFILE_GRAFIKI:
        raise ValueError(f'profil grafiki {profil!r}')
    return GN.PROFILE_GRAFIKI[profil]['urzadzenie']


def profil_gpu(profil=GN.PROFIL_V3):
    """Zatwierdzony profil 6-S.5a (S.PROFIL_QEMU) z jedyna zmiana grafiki."""
    p = list(S.PROFIL_QEMU)
    i = p.index('-vga')
    if p[i:i + 4] != ['-vga', 'std', '-global', 'VGA.vgamem_mb=64'] or p.count('-vga') != 1:
        raise ValueError('profil 6-S.5a zmieniony: brak oczekiwanego -vga std -global VGA.vgamem_mb=64')
    return tuple(p[:i] + ['-vga', 'none', '-device', urzadzenie_profilu(profil)] + p[i + 4:])


def polecenie(kod_ovmf, zmienne, iso, com1, sock, profil=GN.PROFIL_V3):
    """Polecenie QEMU: S.polecenie_qemu (dyski, port szeregowy, QMP, -display none) z profilem GPU."""
    p = S.polecenie_qemu(kod_ovmf, zmienne, iso, com1, sock)
    n = len(S.PROFIL_QEMU)
    if p[1:1 + n] != list(S.PROFIL_QEMU):
        raise ValueError('polecenie_qemu nie zaczyna sie profilem 6-S.5a')
    return [p[0], *profil_gpu(profil), *p[1 + n:]]


def wartosci(argv, opcja):
    return [argv[i + 1] for i, x in enumerate(argv[:-1]) if x == opcja]


def sprawdz_polecenie(argv, zmienne_systemowe=None, profil=GN.PROFIL_V3):
    """Synteteczna walidacja wektora argumentow (bez uruchamiania). -> lista bledow (pusta = zgodny z profilem GPU).
    profil: v3 virtio-gpu-pci (domyslny, historyczny) albo v4 virtio-vga (dokladny argument, jeden kontroler)."""
    b = []
    if profil not in GN.PROFILE_GRAFIKI:
        return [f'profil grafiki {profil!r}']
    urz_ocz = urzadzenie_profilu(profil)
    typ = urz_ocz.split(',')[0]
    if not isinstance(argv, list) or not argv or not all(isinstance(x, str) for x in argv):
        return ['argv: nie jest lista napisow']
    if argv[0] != 'qemu-system-x86_64':
        b.append('program != qemu-system-x86_64')
    j = ' '.join(argv).lower()
    b += [f'zakazane slowo {s!r} (TCG / VirGL / blob / GL)' for s in ZAKAZANE_SLOWA if s in j]
    for opc, oczek in (('-accel', ['kvm']), ('-machine', ['pc,hpet=on']), ('-cpu', ['max']), ('-m', ['2G']),
                       ('-smp', ['1']), ('-vga', ['none']), ('-display', ['none'])):
        if wartosci(argv, opc) != oczek:
            b.append(f'{opc}: {wartosci(argv, opc)} != {oczek}')
    for opc in ('-nodefaults', '-no-user-config'):
        if argv.count(opc) != 1:
            b.append(f'brak {opc}')
    for opc in ('-enable-kvm', '-s', '-gdb', '-monitor', '-vnc', '-spice', '-sdl', '-curses', '-nographic', '-kernel',
                '-snapshot', '-loadvm', '-incoming', '-icount'):
        if opc in argv:
            b.append(f'niedozwolona opcja {opc}')
    urz = wartosci(argv, '-device')
    gpu = [u for u in urz if u.split(',')[0] == typ]
    if gpu != [urz_ocz]:
        b.append(f'-device {typ}: {gpu} (dokladnie raz, dokladnie {urz_ocz!r})')
    for u in urz:
        if u.split(',')[0] != typ and GRAFIKA_ZAKAZANA.search(u.split(',')[0]):
            b.append(f'niedozwolony adapter grafiki / wyswietlania: {u}')
    if [x for x in argv if x == '-global' or x.startswith('VGA.')]:
        b.append('-global (wlasciwosci VGA) niedozwolone w profilu GPU')
    se = wartosci(argv, '-serial')
    if len(se) != 1 or not se[0].startswith('file:'):
        b.append(f'-serial: {se} (dokladnie jeden port, plik)')
    q = wartosci(argv, '-qmp')
    if len(q) != 1 or not re.fullmatch(r'unix:[^,]+,server=on,wait=off', q[0]):
        b.append(f'-qmp: {q}')
    dr = wartosci(argv, '-drive')
    if len(dr) != 3:
        b.append(f'-drive: {len(dr)} != 3 (OVMF kod, OVMF zmienne prywatne, ISO)')
    else:
        if not re.fullmatch(r'if=pflash,format=raw,unit=0,readonly=on,file=\S+', dr[0]):
            b.append('OVMF kod: nie pflash unit 0 tylko do odczytu')
        m = re.fullmatch(r'if=pflash,format=raw,unit=1,file=(\S+)', dr[1])
        if not m or (zmienne_systemowe is not None and os.path.abspath(m[1]) == os.path.abspath(zmienne_systemowe)):
            b.append('OVMF zmienne: nie prywatna kopia (pflash unit 1)')
        if not re.fullmatch(r'if=none,id=cd0,media=cdrom,readonly=on,format=raw,file=\S+', dr[2]):
            b.append('ISO: nie cdrom tylko do odczytu')
    return b


# ------------------------------------------------------------------------------------------------ obserwacja
def zapisz_json(kat, rel, obj):
    return SA.zapisz_plik(kat, rel, json.dumps(obj, sort_keys=True, ensure_ascii=True).encode())


def surowe_qmp(qmp, nazwa, **arg):
    """Pelna odpowiedz QMP (z 'return' albo 'error'); blad transportu zapisany, nigdy zastapiony."""
    try:
        odp = qmp.polecenie(nazwa, **arg)
    except Exception as e:  # noqa: BLE001
        odp = {'blad_transportu': f'{type(e).__name__}: {e}'}
    return {'polecenie': nazwa, 'argumenty': arg, 'odpowiedz': odp if isinstance(odp, dict) else {'niepoprawna': str(odp)}}


def zbierz_qmp(qmp, kat, nn, prefiks='obs-'):
    """Surowe dowody urzadzenia z QEMU dla obserwacji: query-pci, x-query-virtio, x-query-virtio-status (sciezka
    virtio-gpu z x-query-virtio TEJ obserwacji; brak jednoznacznej sciezki = brak statusu, nie zgadywanie)."""
    w = {}
    for n in POLECENIA_QMP[:2]:
        w[n] = (surowe_qmp(qmp, n))
    lst = w['x-query-virtio']['odpowiedz'].get('return')
    gpu = [x.get('path') for x in lst if isinstance(x, dict) and x.get('name') == 'virtio-gpu'] if isinstance(lst, list) else []
    if len(gpu) == 1 and isinstance(gpu[0], str):
        w['x-query-virtio-status'] = surowe_qmp(qmp, 'x-query-virtio-status', path=gpu[0])
    return {n: zapisz_json(kat, f'{prefiks}{nn}/qmp-{n}.json', x) for n, x in w.items()}


def zrodlo_obserwacji(qmp, uklad, plik_tmp, surowe, rej):
    """NOWY czytnik migawka_6s5a.ZrodloQMP na obserwacje (bez pamieci podrecznej miedzy punktami); CR3 i tekst rejestrow
    z JUZ odczytanych surowych rejestrow tej obserwacji (jak sesja_kvm3_6s5a.obsluz_punkt)."""
    z = M.ZrodloQMP(qmp, {k: int(v, 16) if isinstance(v, str) else v for k, v in uklad['symbole'].items()}, plik_tmp)
    z._tekst, z.baza = surowe, rej['CR3'] & A.MASKA_ADRESU
    return z


def obserwuj(qmp, kat, nazwa, numer, uklad, czytaj_log, sesja, tryb, zegar=time.monotonic, wersja=WERSJA_ADAPTERA):
    """Jedna obserwacja zatrzymanej VM w oknie punktu. VM NIE jest wznawiana tutaj (wolajacy: cont)."""
    nn = f'{numer:02d}-{nazwa}'
    o = {'punkt': nazwa, 'numer': numer, 'sesja': sesja, 'status': None, 'czas_s': round(zegar(), 3), 'pamiec': {}}
    kat = pathlib.Path(kat)
    staging, tmp = kat / f'.staging-{nn}', (kat / f'tmp-{nn}.bin').resolve()
    try:
        qmp.polecenie('stop')
        ok, o['status_po_stop'] = S.wstrzymana(qmp)     # surowe 'return' query-status
        if not ok:
            raise SA.BladObserwacji('VM nie jest wstrzymana po stop')
        log = czytaj_log()
        o['com1_bajty'] = len(log.encode('latin-1', 'replace'))
        if f'PUNKT {nazwa} KONIEC-OKNA' in log:
            o['status'] = 'POMINIETY'
            o['powod'] = 'okno zakonczone przed zatrzymaniem'
            return o
        surowe = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
        o['rejestry_surowe'] = surowe
        rej = S.parsuj_rejestry_scisle(surowe)
        o['rejestry'] = {k: hex(v) for k, v in rej.items()}
        z = zrodlo_obserwacji(qmp, uklad, tmp, surowe, rej)
        gu = uklad['gpu']
        for n in SYMBOLE_GPU:
            o['pamiec'][n] = SA.zapisz_plik(kat, f'obs-{nn}/{n}.bin', z.wirt(int(gu['symbole'][n], 16), gu['rozmiary'][n]))
        try:
            sb, so = KX.zrzut_stosu(z, rej, nazwa, numer, sesja, surowe)
            o['stos'] = dict(SA.zapisz_plik(kat, f'obs-{nn}/stos.bin', sb), **so)
        except Exception as e:  # noqa: BLE001 - brak stosu: kontekst nieweryfikowalny (nigdy zgadywany)
            o['stos_blad'] = f'{type(e).__name__}: {e}'
        dod = {'cpu': None, 'segmenty': [], 'shm': None, 'punkt': nazwa, 'tryb': tryb,
               'artefakty': {'sesja': sesja, 'punkt': nazwa, 'numer_punktu': numer, 'adapter_wersja': wersja}}
        m = M.zbierz_migawke(z, uklad, dod)
        o['migawka_zrodla_niekompletne'] = sorted(n for n, x in m['zrodla'].items() if not x['kompletne'])
        M.zapisz_migawke(m, staging)
        M.wczytaj_migawke(staging)                   # weryfikacja zapisu (manifest, skroty, schemat)
        cel = kat / f'migawka-{nn}'
        os.rename(staging, cel)
        o['migawka'] = cel.name
        o['migawka_manifest_sha256'] = AW.sha256_bajtow((cel / 'manifest.json').read_bytes())
        o['qmp'] = zbierz_qmp(qmp, kat, nn)
        o['rejestry_surowe_po'] = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
        o['status_po'] = qmp.polecenie('query-status').get('return')
        o['com1_bajty_po'] = len(czytaj_log().encode('latin-1', 'replace'))
        o['status'] = 'PRZECHWYCONY' if 'stos' in o and len(o['qmp']) == len(POLECENIA_QMP) else 'NIEKOMPLETNY'
    except Exception as e:  # noqa: BLE001 - kazdy blad = obserwacja niekompletna (nigdy cichy sukces)
        o['status'] = o['status'] or 'BLAD'
        o['blad'] = f'{type(e).__name__}: {e}'
        if staging.exists():
            os.rename(staging, kat / f'NIEUDANA-{nn}')
    finally:
        if tmp.exists():
            tmp.unlink()
    return o


def nastepny(log, obs, punkty):
    """Kolejne okno z COM1 wzgledem juz przechwyconych: ('OBSERWUJ', n) | ('POZA-KOLEJNOSCIA', n) | None.
    Okno pominiete, zduplikowane albo w innej kolejnosci niz kontrakt = POZA-KOLEJNOSCIA (sesja konczona)."""
    nowe = [m[1] for m in RE_OKNO_G.finditer(log)][len(obs):]
    if not nowe:
        return None
    if len(obs) >= len(punkty) or nowe[0] != punkty[len(obs)] or len(nowe) > 1:
        return 'POZA-KOLEJNOSCIA', nowe[0]
    return 'OBSERWUJ', nowe[0]


def stan_com1(log, zegar):
    """Diagnostyczny stan COM1 (gpu-adapter-3): nie jest dowodem stanu wykonania jadra."""
    return {'com1_bajty': len(log.encode('latin-1', 'replace')), 'przekazanie_brb': bool(RE_PRZEKAZANIE_BRB.search(log)),
            'znacznik_jadra': bool(RE_ZNACZNIK_JADRA.search(log)), 'linie_6s5a_g': log.count('[6S5A-G]'),
            'okna': len(RE_OKNO_G.findall(log)), 'odmowa_brb': JADRO_NIE_URUCHOMIONE in log, 'czas_monotoniczny_s': zegar()}


def odmowa_rozruchu(log):
    """BRB zakonczyl sie przed jadrem: lista kodow BRB-E (moze byc pusta) albo None (brak odmowy w logu)."""
    if JADRO_NIE_URUCHOMIONE not in log:
        return None
    return [m[1] for m in RE_BLAD_BRB.finditer(log)]


def petla_obserwacji(qmp, kat, punkty, uklad, czytaj, sesja, tryb, trwa, termin, zegar=time.monotonic,
                     spij=time.sleep, wczesne=False, wersja=WERSJA_ADAPTERA):
    """Okna COM1 w kolejnosci kontraktu: stop -> obserwacja -> cont. Okno poza kolejnoscia / pominiete konczy sesje.
    Po komplecie: oczekiwanie (ograniczone) na znacznik konca scenariusza. -> (obserwacje, koniec).
    wczesne=True (gpu-adapter-2): surowe QMP urzadzenia PRZED oczekiwaniem na jadro (koniec['wczesne_qmp']).
    Odmowa rozruchu BRB przed pierwszym oknem konczy sesje (ODMOWA-ROZRUCHU-BRB, bez ponowienia)."""
    obs, wq, kx = [], None, None
    if wczesne:
        przed = stan_com1(czytaj(), zegar) if wersja == GN.ADAPTER_V5 else None
        wq = zbierz_qmp(qmp, kat, 'wczesne', prefiks='')
        if przed is not None:
            kx = {'opis': GN.OPIS_WCZESNY, 'przed': przed, 'po': stan_com1(czytaj(), zegar),
                  'kolejnosc': ['stan COM1 przed', *[f'wczesne {n}' for n in wq], 'stan COM1 po',
                                'oczekiwanie na pierwsze okno obserwacji'],
                  'uwaga': 'diagnostyczne; brak znacznika jadra nie dowodzi, ze jadro nie wykonuje sie'}
    dod = {'wczesne_qmp_kontekst': kx} if kx is not None else {}
    while zegar() < termin and trwa() and len(obs) < len(punkty):
        log = czytaj()
        n = nastepny(log, obs, punkty)
        if n is None:
            brb = odmowa_rozruchu(log) if not obs else None
            if brb is not None:
                return obs, dict({'powod': GN.ODMOWA_ROZRUCHU, 'brb': brb}, **({'wczesne_qmp': wq} if wczesne else {}),
                                 **dod)
            spij(0.2)
            continue
        if n[0] == 'POZA-KOLEJNOSCIA':
            obs.append({'punkt': n[1], 'numer': len(obs), 'status': 'POZA-KOLEJNOSCIA-LUB-POMINIETY', 'sesja': sesja})
            break
        obs.append(obserwuj(qmp, kat, n[1], len(obs), uklad, czytaj, sesja, tryb, zegar, wersja))
        qmp.polecenie('cont')
    if len(obs) == len(punkty):
        t1 = zegar()
        while KONIEC not in czytaj() and zegar() < min(termin, t1 + 30) and trwa():
            spij(0.2)
    pelne = len(obs) == len(punkty) and all(x.get('status') == 'PRZECHWYCONY' for x in obs) and KONIEC in czytaj()
    koniec = {'powod': 'ZAKONCZONO-PO-OBSERWACJACH' if pelne else
              ('PROCES-ZAKONCZONY' if not trwa() else 'BUDZET-LUB-NIEKOMPLETNE')}
    if not obs and not pelne and odmowa_rozruchu(czytaj()) is not None:
        koniec = {'powod': GN.ODMOWA_ROZRUCHU, 'brb': odmowa_rozruchu(czytaj())}
    if wczesne:
        koniec['wczesne_qmp'] = wq
        koniec.update(dod)
    return obs, koniec


def zapisz_dossier(kat, kg, obs, koniec, tryb, nonce, artefakty):
    """dowody.json (atomowo) z COM1 (plik com1.log w katalogu sesji, skrot w chwili zapisu)."""
    c = (pathlib.Path(kat) / 'com1.log').read_bytes() if (pathlib.Path(kat) / 'com1.log').exists() else b''
    d = dowody(kg, kg['sesja'], obs, {'plik': 'com1.log', 'sha256': AW.sha256_bajtow(c), 'dlugosc': len(c)}, koniec, tryb,
               nonce, artefakty)
    S.zapisz_json_atomowo(pathlib.Path(kat) / 'dowody.json', d)
    return d


def katalog_sesji(baza, sesja):
    """Katalog dossier = baza / sesja; sesja scisle kvm-gpu-<n>; brak dowiazan w sciezce; katalog NIE moze istniec."""
    if not isinstance(sesja, str) or not re.fullmatch(GN.SESJA_RE, sesja):
        raise ValueError(f'sesja {sesja!r} poza przestrzenia nazw kvm-gpu-<n>')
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


def dowody(kg, sesja, obserwacje, com1_opis, koniec, tryb, nonce, artefakty):
    if tryb not in GN.TRYBY:
        raise ValueError(f'tryb {tryb!r}')
    return {'format': GN.FORMAT_DOWODOW, 'wersja': GN.WERSJA_DOWODOW, 'adapter': wersja_adaptera(kg), 'scenariusz': 'GPU1',
            'sesja': sesja, 'tryb': tryb, 'wykonanie': {'nonce': nonce, 'sesja': sesja} if nonce else None,
            'artefakty': dict(artefakty, kontrakt_sha256=AW.sha256_json(kg)), 'com1': com1_opis,
            'obserwacje': obserwacje, 'koniec': koniec}


def wersja_adaptera(kg):
    """gpu-adapter-3 dla kontraktu v5; gpu-adapter-2 (schemat bez zmian) dla v3 / v4."""
    return GN.ADAPTER_V5 if GN.wersja_polityki(kg) == GN.POLITYKA_V5 else WERSJA_ADAPTERA


def kontrola_startowa(o):
    """Kontrakt (formalnie), tozsamosc zwiazana skrotem z kontraktem, skroty ELF / stripped / ISO z tozsamosci, uklad GPU1,
    manifest narzedzi z kontraktu (pliki na dysku i ZALADOWANE moduly). -> (kg, uklad, bledy)."""
    import manifest_narzedzi_kvm3p as MN
    b = []
    kg = json.loads(pathlib.Path(o.kontrakt).read_text())
    b += GN.bledy_kontraktu(kg)
    if S.sha256_pliku(o.tozsamosc) != kg.get('tozsamosc_sha256'):
        b.append('tozsamosc: skrot pliku != kontrakt')
    toz = json.loads(pathlib.Path(o.tozsamosc).read_text())
    if toz.get('sesja') != kg.get('sesja'):
        b.append('tozsamosc: sesja != kontrakt')
    uklad = json.loads(pathlib.Path(o.uklad).read_text())
    if (uklad.get('gpu') or {}).get('kod') != GN.KOD_GPU1 or uklad.get('braki'):
        b.append('uklad: nie GPU1 albo braki')
    if uklad.get('uklad_sha256') != kg.get('uklad_sha256') or uklad.get('elf_sha256') != kg.get('elf_sha256'):
        b.append('uklad_sha256 / elf_sha256 ukladu != kontrakt')
    art = toz.get('artefakt') or {}
    for k, p in (('elf', o.elf), ('stripped', o.stripped), ('iso', o.iso)):
        h = S.sha256_pliku(p)
        if h != (art.get(k) or {}).get('sha256'):
            b.append(f'{k}: plik {h} != tozsamosc')
    if S.sha256_pliku(o.elf) != kg.get('elf_sha256'):
        b.append('elf: plik != kontrakt')
    man = kg.get('narzedzia')
    b += MN.sprawdz(man, KAT_N) if man else ['kontrakt: brak manifestu narzedzi']
    b += MN.sprawdz_zaladowane(man, KAT_N) if man else []
    return kg, uklad, b


def przebieg(o):  # pragma: no cover - QEMU/KVM: WYLACZNIE po osobnej autoryzacji wlasciciela (jedna sesja = jedna zgoda)
    import subprocess
    import threading
    import uruchom_ovmf as U
    kg, uklad, b = kontrola_startowa(o)
    if b:
        return S.odmowa(f'kontrola startowa: {b}')
    pr = GN.profil_kontraktu(kg)
    pol = polecenie(U.KOD, pathlib.Path('/zmienne-prywatne'), pathlib.Path(o.iso).resolve(), pathlib.Path('/com1'),
                    pathlib.Path('/qmp'), pr)
    bp = sprawdz_polecenie(pol, U.ZMIENNE, pr)
    if bp:
        return S.odmowa(f'polecenie: {bp}')
    if not o.wykonaj_kvm:
        try:
            katalog_sesji(o.katalog, kg['sesja'])
        except ValueError as e:
            return S.odmowa(f'katalog sesji: {e}')
        print(json.dumps({'tozsamosc': 'ZGODNA', 'polecenie': 'ZGODNE', 'profil_grafiki': pr, 'adapter': wersja_adaptera(kg),
                          'argv': pol, 'qemu': 'NIE URUCHOMIONO', 'kod_wyjscia': S.KOD_NA_SUCHO}))
        return S.KOD_NA_SUCHO
    if kg.get('status') != 'ZATWIERDZONY' or not re.fullmatch(r'[0-9a-f]{40}', str(kg.get('narzedzia_commit'))):
        return S.odmowa('kontrakt nie jest ZATWIERDZONY (PROJEKT nie autoryzuje wykonania)')
    if not o.nonce or not re.fullmatch(GN.RE_NONCE, o.nonce):
        return S.odmowa('brak nonce procedury wykonania')
    from blokada_qemu import WylacznoscQemu
    mem = S.mem_available_mib()
    if mem < 4096:
        return S.odmowa(f'MemAvailable {mem} MiB < 4096 MiB')
    try:
        kat = katalog_sesji(o.katalog, kg['sesja'])
    except ValueError as e:
        return S.odmowa(f'katalog sesji: {e}')
    kat.mkdir(parents=True, exist_ok=False)
    zmienne = kat / 'OVMF_VARS_4M.prywatna.fd'
    shutil.copyfile(U.ZMIENNE, zmienne)
    com1, sock = kat / 'com1.log', kat / 'qmp.sock'
    pol = polecenie(U.KOD, zmienne, pathlib.Path(o.iso).resolve(), com1, sock, pr)
    if sprawdz_polecenie(pol, U.ZMIENNE, pr):
        return S.odmowa('polecenie po utworzeniu katalogu niezgodne')
    S.zapisz_json_atomowo(kat / 'polecenie.json', pol)
    czytaj = lambda: com1.read_bytes().decode('latin-1') if com1.exists() else ''  # noqa: E731
    obs, koniec, w = [], {}, {'mem_available_mib_przed': mem, 'adapter': wersja_adaptera(kg)}
    punkty = list(kg['punkty'])
    art = {'elf_sha256': S.sha256_pliku(o.elf), 'stripped_sha256': S.sha256_pliku(o.stripped),
           'iso_sha256': S.sha256_pliku(o.iso), 'uklad_sha256': uklad['uklad_sha256'],
           'adapter_sha256': S.sha256_pliku(pathlib.Path(__file__).resolve())}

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
            w['query-version'] = qmp.polecenie('query-version')
            w['query-kvm'] = qmp.polecenie('query-kvm')
            if not ((w['query-kvm'] or {}).get('return') or {}).get('enabled'):
                koniec = {'powod': 'KVM-NIEAKTYWNE'}
                raise S.PrzerwanieSesji('kvm')
            obs, koniec = petla_obserwacji(qmp, kat, punkty, uklad, czytaj, kg['sesja'], 'natywny',
                                           lambda: proc.poll() is None, termin - 20, wczesne=True,
                                           wersja=wersja_adaptera(kg))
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
                          iso_po='NIEZMIENIONE' if S.sha256_pliku(o.iso) == art['iso_sha256'] else 'ZMIENIONE')
            zapisz_dossier(kat, kg, obs, koniec, 'natywny', o.nonce, art)
            S.zapisz_json_atomowo(kat / 'sesja.json', w)
    kod = 0 if koniec.get('powod') == 'ZAKONCZONO-PO-OBSERWACJACH' else \
        (KOD_ODMOWA_ROZRUCHU if koniec.get('powod') == GN.ODMOWA_ROZRUCHU else S.KOD_NIEKOMPLETNA)
    print(json.dumps({'koniec': koniec, 'obserwacje': [x.get('status') for x in obs], 'kod_wyjscia': kod,
                      'uwaga': 'status sesji nie jest akceptacja: gpu_natywne_6s5a.py decyduj --tryb natywny'}))
    return kod


def main(argv=None):  # pragma: no cover
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    for x in ('--kontrakt', '--tozsamosc', '--iso', '--elf', '--stripped', '--uklad', '--katalog'):
        a.add_argument(x, required=True)
    a.add_argument('--nonce', default=None, help='nonce procedury wykonania (zapisany w ZUZYTA.json)')
    a.add_argument('--wykonaj-kvm', action='store_true', help='bez flagi: tylko kontrola tozsamosci (bez QEMU)')
    return przebieg(a.parse_args(argv))


if __name__ == '__main__':  # pragma: no cover
    sys.exit(main())
