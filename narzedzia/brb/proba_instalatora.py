#!/usr/bin/env python3
"""Ręczna próba instalatora z planem większym niż 128 plików. NIE uruchamia QEMU: przygotowuje pliki i wypisuje polecenia.

  proba_instalatora.py przygotuj [--pliki N]   osobne ISO testowe (produkcyjne jądro + N małych plików) i nowy pusty dysk
  proba_instalatora.py polecenia PRÓBA         polecenia następnego etapu (uruchamia właściciel): najpierw Live i instalacja,
                                               a po ukończonej instalacji start z dysku
  proba_instalatora.py sprawdz PRÓBA           wynik: logi trzech prób i treść plików PLAN_TEST odczytana z dysku testowego

Pliki testowe to moduły bsf/PLAN_TEST_nn.TXT: jądro kopiuje je do /czcionki/ttf jak noty licencyjne czcionek, więc plan
rośnie bez specjalnego jądra. Są tylko we wpisie instalatora, bo tylko tam powiększają plan. Wszystko leży
w .brb-build/instalator-pojemnosc/; ISO w katalogu głównym, istniejące dyski i urządzenia hosta nie są używane. Przed wypisaniem poleceń `sprawdz_izolacje` odrzuca każdy inny plik dyskowy.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import stat
import subprocess
import sys
import tempfile
import time


def tresc(i):
    """Treść pliku PLAN_TEST_{i+1}: ta sama przy budowie ISO i przy kontroli dysku."""
    return f'Bursztyn OS: plik testowy planu instalacji {i + 1}\n' * (1 + 97 * i)


if os.environ.get('BURSZTYN_ETAP_PLIKI_TESTOWE'):      # krok pakowania w stagingu zbuduj_iso_brb6, zaraz po package_bsf
    cel = Path(sys.argv[1]) / 'czcionki/ttf'
    moduly = ''
    for i in range(int(os.environ['BURSZTYN_ETAP_PLIKI_TESTOWE'])):
        nazwa = f'PLAN_TEST_{i + 1:02}.TXT'
        (cel / nazwa).write_text(tresc(i))
        moduly += f'    module2 /czcionki/ttf/{nazwa} bsf/{nazwa}\n'
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from inwentarz_modulow import INWENTARZ
    cfg = Path(sys.argv[1]) / INWENTARZ
    live, znacznik, instalator = cfg.read_text().partition('menuentry "Bursztyn OS Instalator"')
    instalator, n = re.subn(r'(?m)^([ \t]*)boot[ \t]*$', lambda m: moduly + m.group(1) + 'boot', instalator)
    if n != 1:
        sys.exit('proba_instalatora: nieoczekiwany układ wpisu instalatora')
    cfg.write_text(live + znacznik + instalator)
    sys.exit(0)

import dev_workflow as W                               # noqa: E402
import waliduj_iso_brb as V                             # noqa: E402

KAT = W.ROOT / '.brb-build/instalator-pojemnosc'
DYSK_MIB = 4096
CODE = '/usr/share/OVMF/OVMF_CODE_4M.fd'
ETAPY = (('live', 'Start systemu Live z menu BPR, bez żadnego dysku'),
         ('instalacja', 'Instalacja z ISO testowego na pusty dysk testowy'),
         ('dysk', 'Start z zainstalowanego dysku testowego, bez ISO'))


def kompilacja(prog):
    """sprawdz_rozruch_brb.cpp z produkcyjnymi źródłami BPR."""
    return [os.environ.get('HOST_CXX', 'g++-13'), '-std=c++17', '-O1', '-Wall', '-Wextra', '-DBRB_TEST_HOSTA', '-I.',
            'narzedzia/brb/sprawdz_rozruch_brb.cpp', *(f'rozruch/brb/wspolne/{m}.cpp' for m in
            ('konfiguracja', 'zainstalowany', 'iso9660', 'moduly_rozruchu', 'elf64', 'pamiec_podstawowa', 'log_szeregowy')),
            'rozruch/brb/uefi/plik_jadra.cpp', '-o', prog]


def obraz_efi(kat):
    """[program BPR z bieżącej budowy, adresy jego funkcji] dla sprawdz_rozruch_brb; [] bez budowy."""
    debug = W.EFI.with_suffix('.debug.efi')
    if not W.EFI.is_file() or not debug.is_file():
        return []
    symbole = Path(kat) / 'symbole'
    symbole.write_text(subprocess.check_output(['nm', '-C', debug], text=True))
    return [W.EFI, symbole]


def sprawdz_rozruch(iso, kat):
    """BRB.CFG, jądro i wszystkie moduły odczytane z ISO produkcyjnym kodem BPR skompilowanym na hoście (bez QEMU)."""
    dane = iso.read_bytes()
    pvd = next(d for t, _, d in V.deskryptory(dane) if t == 1)
    efi = next(x for s, x in V.drzewo_iso(dane, V.u32(pvd, 158), V.u32(pvd, 166)) if s.upper() == '/EFI.IMG')
    pliki = {s.upper(): d for s, d in V.fat_pliki(dane[efi['lba'] * V.SEKTOR:efi['lba'] * V.SEKTOR + efi['rozmiar']])[1]}
    del dane
    bpr, konf = pliki['/EFI/BOOT/BOOTX64.EFI'], pliki['/EFI/BURSZTYN/BRB.CFG']
    if V.limit_odczytu_cfg(bpr) != V.limit_odczytu_cfg():   # ISO ze starszym BPR: jego limitu nie ma w bieżących źródłach
        try:
            V.sprawdz_rozmiar_cfg(len(konf), bpr)
        except V.Blad as e:
            return False, f'BLAD {e}'
    with tempfile.TemporaryDirectory(dir=kat) as t:
        cfg, prog = Path(t) / 'BRB.CFG', Path(t) / 'sprawdz'
        cfg.write_bytes(konf)
        # Gdy BPR w ISO to bieżąca budowa, działa też czytnik i parser z samego obrazu EFI.
        z_iso = obraz_efi(t) if W.EFI.is_file() and W.EFI.read_bytes() == bpr else []
        subprocess.run(kompilacja(prog), cwd=W.ROOT, check=True)
        w = subprocess.run([prog, iso, cfg, *z_iso], capture_output=True, text=True)
    return w.returncode == 0, w.stdout.strip() or w.stderr.strip() or f'kod {w.returncode}'


def wymagaj_rozruchu(iso, kat):
    ok, opis = sprawdz_rozruch(iso, kat)
    if not ok:
        raise SystemExit(f'BPR nie uruchomi jądra z {iso.name}:\n{opis}\nPrzygotuj nową próbę')
    return opis


def przygotuj(o):
    for p in (W.PUBLIC, W.EFI, W.WORK / 'tapety.pak', W.MANIFEST, W.ISO):
        if not p.is_file():
            raise SystemExit(f'Brak {p}. Najpierw: make iso-brb-live MUZYKA_W_ISO=0')
    if W.sha(W.ISO) != json.loads(W.MANIFEST.read_text())['sha256_iso']:
        raise SystemExit('ISO w katalogu głównym nie pochodzi z ostatniej budowy. Ponów: make iso-brb-live MUZYKA_W_ISO=0')
    proba = KAT / time.strftime('proba-%Y%m%d-%H%M%S')
    proba.mkdir(parents=True)                          # nowa próba nigdy nie nadpisuje poprzedniej
    import zbuduj_iso_brb6 as Z
    os.environ.update(BURSZTYN_ETAP_PLIKI_TESTOWE=str(o.pliki), MUZYKA_W_ISO='0',
                      BURSZTYN_SETTINGS_BINARY=str(W.WORK / 'ustawienia.bin'))
    i = Z.SKRYPTY.index('package_bsf') + 1
    Z.SKRYPTY = [*Z.SKRYPTY[:i], 'brb/proba_instalatora', *Z.SKRYPTY[i:]]
    epoka = json.loads(W.MANIFEST.read_text())['epoka']
    iso = proba / 'BursztynOS-TEST-INSTALATORA.iso'
    sys.argv = ['zbuduj_iso_brb6.py', '--brb', str(W.EFI), '--jadro', str(W.PUBLIC), '--tapety', str(W.WORK / 'tapety.pak'),
                '--katalog', str(proba), '--iso', str(iso),
                '--epoka', str(epoka), '--cfg-dodatkowe=--interfejs=auto']   # menu jak w głównym ISO
    Z.main()
    os.environ.pop('BURSZTYN_ETAP_PLIKI_TESTOWE')
    m = json.loads((proba / 'iso-brb6-manifest.json').read_text())
    testowe = [n for n in m['pliki_iso_modulow'] if '/PLAN_TEST_' in n]
    if len(testowe) != o.pliki or m['pliki_iso_modulow']['/BOOT/SYSTEM_OPERACYJNY.BIN']['sha256'] != W.sha(W.PUBLIC):
        raise SystemExit('ISO testowe niezgodne z oczekiwaniem')
    W.run([sys.executable, 'narzedzia/brb/waliduj_iso_brb.py', iso, '--faza6', proba / 'iso-brb6-manifest.json',
           '--raport', proba / 'walidacja.json'])
    opis = wymagaj_rozruchu(iso, proba)
    with open(proba / 'cel-testowy.img', 'xb') as f:
        f.truncate(DYSK_MIB << 20)                     # plik rzadki: miejsce zajmuje dopiero zapis
    for n in (f'VARS-{e}.fd' for e, _ in ETAPY):
        shutil.copyfile('/usr/share/OVMF/OVMF_VARS_4M.fd', proba / n)
        (proba / n).chmod(0o600)
    print(f'Próba: {proba}\nISO testowe: +{o.pliki} plików, SHA-256 {m["sha256_iso"]}\n{opis}\n'
          f'Dalej: python3 narzedzia/brb/proba_instalatora.py polecenia {proba.name}')


def prywatny(p, rozmiar=None):
    """Zwykły plik użytkownika bez dowiązań: nie urządzenie hosta, nie cudzy obraz podstawiony pod nazwą próby."""
    s = p.lstat()
    return stat.S_ISREG(s.st_mode) and s.st_nlink == 1 and s.st_uid == os.getuid() and (rozmiar is None or s.st_size == rozmiar)


def katalog(nazwa):
    p = KAT / nazwa
    if not re.fullmatch(r'proba-\d{8}-\d{6}', nazwa) or not p.is_dir() or p.resolve() != KAT.resolve() / nazwa:
        raise SystemExit(f'Nie ma próby {nazwa} w {KAT}')
    pliki = [(p / 'cel-testowy.img', DYSK_MIB << 20), *((p / f'VARS-{e}.fd', None) for e, _ in ETAPY),
             (p / 'BursztynOS-TEST-INSTALATORA.iso', None)]
    for f, n in pliki:
        if not os.path.lexists(f) or not prywatny(f, n):
            raise SystemExit(f'{f}: brak pliku albo nie jest to prywatny plik tej próby. Przygotuj nową próbę')
    return p


def napedy(q):
    """(zapisywalne, tylko do odczytu) pliki napędów polecenia QEMU; inny sposób podłączenia dysku = odmowa."""
    zapis, odczyt = set(), set()
    for i, x in enumerate(q):
        if x == '-drive':
            opcje = q[i + 1].split(',')
            plik = [y[5:] for y in opcje if y.startswith('file=')]
            if len(plik) != 1:
                raise SystemExit(f'Nieoczekiwany napęd QEMU: {q[i + 1]}')
            (odczyt if 'readonly=on' in opcje else zapis).add(plik[0])
        elif x in ('-blockdev', '-hda', '-hdb', '-hdc', '-hdd', '-cdrom', '-snapshot', '-virtfs', '-fsdev', '-usbdevice', '-mtdblock',
                   '-sd', '-pflash', '-kernel') or 'vfio' in x or 'usb-host' in x or 'scsi-generic' in x:
            raise SystemExit(f'Niedozwolona opcja QEMU w próbie: {x}')
    return zapis, odczyt


def sprawdz_izolacje(q, p, etap):
    """Polecenie QEMU może pisać wyłącznie do VARS tego etapu i (poza Live) do dysku tej próby."""
    zapis, odczyt = napedy(q)
    dozwolony = {f'{p}/VARS-{etap}.fd'} | (set() if etap == 'live' else {f'{p}/cel-testowy.img'})
    iso = set() if etap == 'dysk' else {f'{p}/BursztynOS-TEST-INSTALATORA.iso'}
    if zapis != dozwolony or odczyt != iso | {CODE}:
        raise SystemExit(f'Polecenie etapu {etap} używa innych plików niż pliki próby: {sorted(zapis | odczyt)}')


def uruchomienie(q, nazwa, kat, ram):
    """Polecenie dla właściciela: QEMU z limitami pamięci i blokadą jednej maszyny naraz; log w `kat`."""
    q[0] = shutil.which(q[0]) or q[0]
    return shlex.join([sys.executable, str(W.ROOT / 'narzedzia/brb/uruchom_obciazenie.py'), '--id', nazwa, '--katalog', str(kat),
                       '--min-avail-mib', str(ram['host']), '--memory-high', f"{ram['high']}M", '--memory-max', f"{ram['max']}M",
                       '--swap-max', '256M', '--cpu-quota', '300%', '--limit', '7200', '--', sys.executable,
                       str(W.ROOT / 'narzedzia/brb/blokada_qemu.py'), '--czekaj', '0', '--', *q])


def polecenia(o):
    p = katalog(o.proba)
    iso = p / 'BursztynOS-TEST-INSTALATORA.iso'
    m = json.loads((p / 'iso-brb6-manifest.json').read_text())
    if W.sha(iso) != m['sha256_iso']:
        raise SystemExit(f'{iso}: SHA-256 niezgodny z manifestem próby')
    wymagaj_rozruchu(iso, p)
    ram = W.profil_ram('2048')
    opcje = argparse.Namespace(qemu='qemu-system-x86_64', ram='2048', siec='0', audiodev=None, code=CODE)
    dysk = ['-drive', f'if=none,id=cel,format=raw,file={p}/cel-testowy.img', '-device', 'virtio-blk-pci,drive=cel,disable-legacy=on']
    W.ISO = iso
    etapy = ('live', 'instalacja')
    if (p / 'cel-testowy.img').stat().st_blocks:       # instalacja tylko na pusty dysk, start tylko z ukończonej instalacji
        if not pliki_z_dysku(p, 1)[0]:
            raise SystemExit('Dysk testowy zawiera nieukończoną instalację. Przygotuj nową próbę')
        etapy = ('dysk',)
    for etap, opis in ETAPY:
        if etap not in etapy:
            continue
        q = W.qemu_args(opcje, p / f'VARS-{etap}.fd')
        if etap == 'dysk':
            i = next(i for i, x in enumerate(q) if 'media=cdrom' in x)
            # Starsze instalacje startują przez GRUB; z S3 firmware OVMF zajmuje 0x800000 i jądro odmawia startu
            # (OBRAZ_NA_ACPI_NVS, znane sprzed tej zmiany). Konfiguracja testowa T-R1A-UEFI, nie obejście w systemie.
            q = q[:i - 1] + ['-global', 'PIIX4_PM.disable_s3=1']
        q += [] if etap == 'live' else dysk
        sprawdz_izolacje(q, p, etap)
        print(f'# {opis}\n{uruchomienie(q, f"{o.proba}-{etap}", p, ram)}\n')
    if 'dysk' not in etapy:
        print('# Start z dysku: po ukończonej instalacji uruchom to samo narzędzie ponownie; wypisze trzecie polecenie.')


def pliki_z_dysku(p, ile):
    """Obecność i treść PLAN_TEST_* na dysku testowym. Obraz jest otwierany tylko do odczytu."""
    with tempfile.TemporaryDirectory(dir=p) as kat:
        kat = Path(kat)
        prog = kat / 'odczyt'
        inkl = [f'-Ijadro/{d}' for d in ('fs', 'mm', 'arch', 'bws', 'gui', 'rdzen', 'diag', 'aktualizacja')]
        subprocess.run([os.environ.get('HOST_CXX', 'g++-13'), '-std=gnu++17', '-O2', '-I.', *inkl, '-Isterowniki/magazyn', '-Isterowniki/czas',
                        '-DBURSZTYN_PSF_HOST_TEST', 'narzedzia/brb/odczyt_obrazu_bsp.cpp', 'jadro/fs/psf.cpp',
                        'jadro/fs/storage_format.cpp', '-o', prog], cwd=W.ROOT, check=True)
        (kat / 'pliki').mkdir()
        nazwy = [f'PLAN_TEST_{i + 1:02}.TXT' for i in range(ile)]
        w = subprocess.run([prog, p / 'cel-testowy.img', kat / 'pliki', *(f'/czcionki/ttf/{n}' for n in nazwy)],
                           capture_output=True, text=True)
        if w.stderr:
            print(w.stderr.strip())
        jest = [(kat / 'pliki' / n).is_file() for n in nazwy]
        zgodne = [j and (kat / 'pliki' / n).read_bytes() == tresc(i).encode() for i, (n, j) in enumerate(zip(nazwy, jest))]
    for n, j, z in zip(nazwy, jest, zgodne):
        if not z:
            print(f'{n}: ' + ('inna treść' if j else 'brak na dysku'))
    return sum(jest), sum(zgodne)


def sprawdz(o):
    p = katalog(o.proba)
    t = {}
    for e, _ in ETAPY:
        f = p / f'{o.proba}-{e}.obciazenie.log'
        t[e] = f.read_text(errors='replace') if f.is_file() else ''
    ile = sum('/PLAN_TEST_' in n for n in json.loads((p / 'iso-brb6-manifest.json').read_text())['pliki_iso_modulow'])
    inst = t['instalacja']
    plan = re.search(r'\[INSTALL\] PLAN OK: files=(\d+)/(\d+).*', inst)
    wer = re.search(r'\[INSTALL\] VERIFY files OK: files=(\d+)', inst)
    jest, zgodne = pliki_z_dysku(p, ile)
    wyniki = {
        'BPR uruchomił system Live do pulpitu': '[BRB] etap 1' in t['live'] and all(z in t['live'] for z in W.PULPIT),
        'plan ma co najmniej 140 plików systemowych': bool(plan and int(plan[1]) >= 140),
        'źródła i dysk docelowy sprawdzone przed pierwszym zapisem': '[INSTALL] SOURCES OK, TARGET OK' in inst,
        'zweryfikowano dokładnie tyle plików, ile było w planie': bool(plan and wer and plan[1] == wer[1]),
        'instalacja zakończona i zweryfikowana': '[INSTALL] COMPLETE verified' in inst,
        f'na dysku są wszystkie pliki PLAN_TEST ({jest} z {ile})': ile > 0 and jest == ile,
        f'treść plików PLAN_TEST jest zgodna ({zgodne} z {ile})': ile > 0 and zgodne == ile,
        'start z dysku do pulpitu bez ISO': all(z in t['dysk'] for z in W.PULPIT) and (
            '[BRB] etap 1' not in t['dysk'] or 'rodzaj=zainstalowany' in t['dysk']),
        'brak awarii jądra i błędu krytycznego instalacji': all(t.values()) and not any(z in x for x in t.values() for z in W.AWARIE)
        and '[INSTALL] Instalacja nie powiodla sie' not in inst,
    }
    if plan:
        print(plan[0].strip())
    for n, ok in wyniki.items():
        print(('TAK  ' if ok else 'NIE  ') + n)
    return 0 if all(wyniki.values()) else 1


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    s = a.add_subparsers(dest='co', required=True)
    x = s.add_parser('przygotuj')
    x.add_argument('--pliki', type=int, default=12, choices=range(1, 14), metavar='1-13')   # BRB: do 32 modułów na wpis
    for n in ('polecenia', 'sprawdz'):
        s.add_parser(n).add_argument('proba')
    o = a.parse_args()
    return {'przygotuj': przygotuj, 'polecenia': polecenia, 'sprawdz': sprawdz}[o.co](o)


if __name__ == '__main__':
    sys.exit(main())
