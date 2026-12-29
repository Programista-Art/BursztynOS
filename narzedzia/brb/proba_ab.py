#!/usr/bin/env python3
"""Ręczna próba aktualizacji A/B natywnej instalacji BPR. NIE uruchamia QEMU: przygotowuje pliki, wypisuje polecenia i sprawdza dowody.

  proba_ab.py przygotuj          jądra próbne 1.0.1, 1.0.2 i 1.0.3 (klucz testowy), testowe ISO, podpisane pakiety i pusty dysk
  proba_ab.py polecenia PRÓBA    polecenie następnego kroku; po każdym zakończonym kroku uruchom ponownie
  proba_ab.py sprawdz PRÓBA      wynik punktów A-I z konsoli szeregowej i z dysków
  proba_ab.py przecwicz PRÓBA    próba generalna bez maszyny wirtualnej na plikach tej próby: instalacja z jej ISO kodem instalatora,
                                 brak wykazu, wgranie, aktualizacja do slotu B i wycofanie nieudanej wersji. Dyski próby nie są zmieniane

1.0.3 celowo restartuje komputer przed potwierdzeniem. Ten scenariusz działa na osobnej kopii dysku. Wszystko leży w
.brb-build/bpr-ab/; dyski i urządzenia hosta nie są używane, a główne ISO i drzewo budowy nie są zmieniane.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

import blokada_qemu
import dev_workflow as W
import proba_instalatora as P
import proba_natywna as N

KAT = W.ROOT / '.brb-build/bpr-ab'
DRZEWO, JADRA = KAT / 'drzewo', KAT / 'jadra'
ISO, DYSK, DYSK_AWARIA = 'BursztynOS-PROBA-AB.iso', 'cel-ab.img', 'cel-ab-awaria.img'
DYSK_MIB = 4096
BAZA, NOWA, ZLA = '1.0.1', '1.0.2', '1.0.3'
ETAPY = (('instalacja', 'A. W menu BPR wybierz "Instalator Bursztyn OS", zainstaluj na dysku testowym i wyłącz maszynę'),
         ('aktualizacja', f'B-E. Pierwszy start z dysku (slot A), bez ISO. Na pulpicie otwórz "Aktualizacje Systemu": "Sprawdź aktualizacje", '
                          f'"Pobierz aktualizację", "Zainstaluj aktualizację" ({NOWA}), '
                          '"Uruchom ponownie". Poczekaj na pulpit po restarcie i wyłącz system'),
         ('po-aktualizacji', 'F. Zimny start ze slotu B. Po pojawieniu się pulpitu wyłącz system'),
         ('awaria', f'G-H. KOPIA dysku: tak samo zainstaluj aktualizację {ZLA} i wybierz "Uruchom ponownie". System sam zrestartuje się drugi raz '
                    'i wróci do poprzedniej wersji. Poczekaj na pulpit i wyłącz system'),
         ('po-awarii', 'I. KOPIA dysku: zimny start po wycofanej aktualizacji. Po pojawieniu się pulpitu wyłącz system'))
STARY_START = 'start-a'                                # próby sprzed 2026-12-29 miały osobny pierwszy start, jeszcze bez plików aktualizacji
SRODKI = '[TEST] Jadro proby A/B: '
KLUCZE = W.ROOT / 'narzedzia/aktualizacje'


def buduj_jadra():
    """Trzy warianty bieżącego jądra w osobnej kopii drzewa budowy. Różnią się wersją, kluczem testowym i kontrolowaną awarią."""
    opis, wzor = JADRA / 'wykaz.json', W.sha(W.KERNEL)
    if opis.is_file():
        w = json.loads(opis.read_text())
        if w['jadro_glowne'] == wzor and all((JADRA / f'{v}.bin').is_file() and W.sha(JADRA / f'{v}.bin') == w[v] for v in (BAZA, NOWA, ZLA)):
            print('Jądra próbne bez zmian.')
            return
    opis.unlink(missing_ok=True)
    JADRA.mkdir(parents=True, exist_ok=True)
    if DRZEWO.exists():
        shutil.rmtree(DRZEWO)                          # wyłącznie własna kopia tego narzędzia
    subprocess.run(['cp', '-a', '--reflink=auto', W.WORK, DRZEWO], check=True)
    akt, wersja = DRZEWO / 'jadro/aktualizacja/aktualizacja.cpp', DRZEWO / 'jadro/rdzen/wersja_systemu.h'
    akt0, wersja0 = akt.read_text(), wersja.read_text()
    cc, cxx = W.compiler('gcc-13'), W.compiler('g++-13')
    env = {k: v for k, v in os.environ.items() if not k.startswith(('BURSZTYN', 'BRB', 'MAKE', 'MFLAGS'))}
    suma = {'jadro_glowne': wzor}
    for v in (BAZA, NOWA, ZLA):
        akt.write_text(f'#define BURSZTYN_TEST_JADRO "{v}"\n' + ('#define BURSZTYN_TEST_AWARIA_SLOTU 1\n' if v == ZLA else '') + akt0)
        nowa, n = re.subn(r'(#define BURSZTYN_WERSJA_PATCH) \d+', rf'\1 {v.split(".")[2]}', wersja0)
        if n != 1:
            raise SystemExit('wersja_systemu.h: nie znaleziono numeru wersji')
        wersja.write_text(nowa)
        print(f'[PROBA-AB] Jądro {v}', flush=True)
        W.run(['make', '-j1', f'CC={cc}', f'CXX={cxx}', f'NAPISY_POWITANIA_HOSTCXX={cxx}', 'CROSS=x86_64-linux-gnu-', 'BRB_BUILD=.brb-build',
               'MUZYKA_W_ISO=0', 'BURSZTYN_AKT_TRUST_ROOT=test', 'system_operacyjny.bin'], DRZEWO, env)
        W.run([sys.executable, 'narzedzia/package_release_kernel.py', 'system_operacyjny.bin', JADRA / f'{v}.bin', 'x86_64-linux-gnu-objcopy'], DRZEWO, env)
        dane = (JADRA / f'{v}.bin').read_bytes()
        if (SRODKI + v).encode() not in dane or (b'Kontrolowana awaria przed potwierdzeniem slotu.\0' in dane) != (v == ZLA):
            raise SystemExit(f'Jądro {v} nie jest oczekiwanym wariantem próbnym')
        suma[v] = W.sha(JADRA / f'{v}.bin')
    W.zapis(opis, suma)


def pakiet(p, v):
    """Pakiet z jądrem i jednym plikiem systemowym, podpisany publicznie znanym kluczem testowym z repozytorium."""
    akt, wykaz = p / f'bursztyn-{v}.akt', p / f'{v}.wykaz'
    with tempfile.TemporaryDirectory(dir=p) as t:
        for nazwa, dane in (('jadro/system_operacyjny.bin', (JADRA / f'{v}.bin').read_bytes()), ('konfig/proba-ab.txt', f'Proba A/B, wersja {v}\n'.encode())):
            (Path(t) / nazwa).parent.mkdir()
            (Path(t) / nazwa).write_bytes(dane)
        n = [sys.executable, KLUCZE / 'podpisz_aktualizacje.py']
        W.run([*n, 'zbuduj-pakiet', '--zrodlo', t, '--wyjscie', akt])
    W.run([*n, 'podpisz-wykaz', '--pakiet', akt, '--wersja', v, '--minimalna', '0.1.0', '--kanal', 'stabilny',
           '--prywatny', KLUCZE / 'klucz-testowy-prywatny.pem', '--wyjscie', wykaz])


def przygotuj(_):
    if not W.ISO.is_file() or W.sha(W.ISO) != json.loads(W.MANIFEST.read_text())['sha256_iso']:
        raise SystemExit('Brak aktualnego ISO. Najpierw: make -j1 iso-brb-live MUZYKA_W_ISO=0')
    buduj_jadra()
    p = KAT / time.strftime('proba-%Y%m%d-%H%M%S')
    p.mkdir(parents=True)                              # nowa próba nigdy nie nadpisuje poprzedniej
    import zbuduj_iso_brb6 as Z
    os.environ.update(MUZYKA_W_ISO='0', BURSZTYN_SETTINGS_BINARY=str(W.WORK / 'ustawienia.bin'))
    sys.argv = ['zbuduj_iso_brb6.py', '--brb', str(W.EFI), '--jadro', str(JADRA / f'{BAZA}.bin'), '--tapety', str(W.WORK / 'tapety.pak'),
                '--instalator-natywny', '--katalog', str(p), '--iso', str(p / ISO),
                '--epoka', str(json.loads(W.MANIFEST.read_text())['epoka']), '--cfg-dodatkowe=--interfejs=auto']
    Z.main()
    opis = P.wymagaj_rozruchu(p / ISO, p)
    bpr, jadro = N.sumy_iso(p / ISO)
    if W.sha(bpr) != W.sha(W.EFI) or W.sha(jadro) != W.sha(JADRA / f'{BAZA}.bin'):
        raise SystemExit('ISO testowe nie zawiera bieżącego BPR albo jądra próbnego')
    for v in (NOWA, ZLA):
        shutil.copyfile(JADRA / f'{v}.bin', p / f'jadro-{v}.bin')
        pakiet(p, v)
    with open(p / DYSK, 'xb') as f:
        f.truncate(DYSK_MIB << 20)                     # plik rzadki: miejsce zajmuje dopiero zapis
    for e, _ in ETAPY:
        shutil.copyfile('/usr/share/OVMF/OVMF_VARS_4M.fd', p / f'VARS-{e}.fd')
        (p / f'VARS-{e}.fd').chmod(0o600)
    wykaz = {n: W.sha(p / n) for n in (ISO, 'bpr.efi', 'jadro.bin', *(f'{a}{v}{b}' for v in (NOWA, ZLA) for a, b in (('jadro-', '.bin'), ('bursztyn-', '.akt'), ('', '.wykaz'))))}
    W.zapis(p / 'wykaz.json', wykaz)
    print(f'{opis}\nPróba: {p}\n' + '\n'.join(f'SHA-256 {n}: {h}' for n, h in wykaz.items())
          + f'\nDalej: python3 narzedzia/brb/proba_ab.py polecenia {p.name}')


def katalog(nazwa):
    p = KAT / nazwa
    if not re.fullmatch(r'proba-\d{8}-\d{6}', nazwa) or p.is_symlink() or not (p / 'wykaz.json').is_file():
        raise SystemExit(f'Nie ma próby {nazwa} w {KAT}')
    wykaz = json.loads((p / 'wykaz.json').read_text())
    pliki = [(p / DYSK, DYSK_MIB << 20), *((p / f'VARS-{e}.fd', None) for e, _ in ETAPY), *((p / n, None) for n in wykaz)]
    if os.path.lexists(p / DYSK_AWARIA):
        pliki.append((p / DYSK_AWARIA, DYSK_MIB << 20))
    for f, n in pliki:
        if not os.path.lexists(f) or not P.prywatny(f, n):
            raise SystemExit(f'{f}: brak pliku albo nie jest to prywatny plik tej próby. Przygotuj nową próbę')
    for n, h in wykaz.items():
        if W.sha(p / n) != h:
            raise SystemExit(f'{p / n}: suma inna niż przy przygotowaniu próby. Przygotuj nową próbę')
    return p


def log(p, etap):
    f = p / f'{p.name}-{etap}.obciazenie.log'
    return f.read_text(errors='replace') if f.is_file() else ''


def stan(p, obraz, a, b):
    """(opisy, stan slotów) dysku, na którym w slotach A i B mają być podane jądra."""
    try:
        opisy = N.sprawdz_dysk(p / obraz, p, p / 'bpr.efi', p / a, p / b if b else None)
    except (RuntimeError, subprocess.CalledProcessError) as e:
        return [f'{obraz}: {e}'], {}
    w = next(x for x in opisy if x.startswith('STAN '))
    return opisy, dict(x.split('=', 1) for x in w.split()[1:])


J_BAZA, J_NOWA, J_ZLA = 'jadro.bin', f'jadro-{NOWA}.bin', f'jadro-{ZLA}.bin'


def po_starcie(t, jadro):
    """Fragment konsoli od ostatniego startu podanego jądra próbnego; pusty, gdy późniejszy był start innego."""
    i = t.rfind(SRODKI)
    return t[i:] if i >= 0 and t[i:].startswith(SRODKI + jadro) else ''


def gotowy(t, jadro):
    return all(z in po_starcie(t, jadro) for z in W.PULPIT)


def wgraj(p, obraz, v):
    """Wykaz i pakiet trafiają na wyłączony dysk testowy, tak jak pobrane pliki; instaluje je dopiero system. Potem odczyt kontrolny:
    oba pliki muszą leżeć bajt w bajt pod ścieżkami, których szuka jądro."""
    with tempfile.TemporaryDirectory(dir=p) as t, blokada_qemu.WylacznoscQemu(0):
        prog = Path(t) / 'wgraj'
        inkl = [f'-Ijadro/{d}' for d in ('fs', 'mm', 'arch', 'bws', 'gui', 'rdzen', 'diag', 'aktualizacja')]
        W.run([os.environ.get('HOST_CXX', 'g++-13'), '-std=gnu++17', '-O2', '-I.', *inkl, '-Isterowniki/magazyn', '-Isterowniki/czas',
               '-DBURSZTYN_PSF_HOST_TEST', 'narzedzia/brb/wgraj_aktualizacje_ab.cpp', 'jadro/fs/psf.cpp', 'jadro/fs/storage_format.cpp', '-o', prog])
        pliki = [p / obraz, p / f'{v}.wykaz', p / f'bursztyn-{v}.akt']
        if subprocess.run([prog, 'sprawdz', *pliki], capture_output=True).returncode:
            W.run([prog, *pliki])
        w = subprocess.run([prog, 'sprawdz', *pliki], capture_output=True, text=True)
        if w.returncode:
            raise SystemExit(f'Pliki aktualizacji {v} nie leżą na dysku {obraz} tam, gdzie szuka ich system:\n{w.stdout}{w.stderr}')
        print('\n'.join('# ' + x for x in w.stdout.strip().splitlines()))


def nastepny(p):
    """Etap wynika z zawartości dysków, a nie tylko z logów; None = wszystkie wykonane."""
    if not (p / DYSK).stat().st_blocks:
        return 'instalacja'
    if not (p / DYSK_AWARIA).exists():
        opisy, s = stan(p, DYSK, J_BAZA, None)
        if s.get('potwierdzony') == 'A' and s['oczekujacy'] == '-':
            wgraj(p, DYSK, NOWA)                       # przed pierwszym startem: system nigdy nie działa bez plików aktualizacji
            return 'aktualizacja'
        opisy, s = stan(p, DYSK, J_BAZA, J_NOWA)
        if s.get('potwierdzony') == 'A' and s['oczekujacy'] == 'B' and s['stan'] == 'oczekujacy':
            print(f'# Wersja {NOWA} jest już zainstalowana w slocie B i czeka na uruchomienie. Tylko uruchom system i poczekaj na pulpit.')
            return 'aktualizacja'
        if s.get('potwierdzony') != 'B':
            raise SystemExit('Dysk testowy w nieoczekiwanym stanie, próba zatrzymana:\n' + '\n'.join(opisy))
        if not gotowy(log(p, 'po-aktualizacji'), NOWA):
            return 'po-aktualizacji'
        W.zapis(p / 'dysk-przed-awaria.json', {'sha256': W.sha(p / DYSK)})
        tymczasowy = p / (DYSK_AWARIA + '.tmp')
        subprocess.run(['cp', '--sparse=always', '--reflink=auto', p / DYSK, tymczasowy], check=True)
        wgraj(p, tymczasowy.name, ZLA)
        tymczasowy.rename(p / DYSK_AWARIA)
    if stan(p, DYSK_AWARIA, J_BAZA, J_NOWA)[1]:
        return 'awaria'
    opisy, s = stan(p, DYSK_AWARIA, J_ZLA, J_NOWA)
    if s.get('potwierdzony') == 'B' and s['stan'] == 'oczekujacy':
        print(f'# Wersja {ZLA} jest już zainstalowana w slocie A i czeka na uruchomienie. Tylko uruchom system i poczekaj na pulpit.')
        return 'awaria'
    if s.get('potwierdzony') != 'B' or s['stan'] != 'nieudany':
        raise SystemExit('Kopia dysku w nieoczekiwanym stanie, próba zatrzymana:\n' + '\n'.join(opisy))
    return None if gotowy(log(p, 'po-awarii'), NOWA) else 'po-awarii'


def argumenty(p, etap):
    """Polecenie QEMU etapu; odmowa, gdy używałoby czegokolwiek poza plikami tej próby."""
    opcje = argparse.Namespace(qemu='qemu-system-x86_64', ram='2048', siec='0', audiodev=None, code=P.CODE)
    W.ISO, glowne = p / ISO, W.ISO
    q = W.qemu_args(opcje, p / f'VARS-{etap}.fd')
    W.ISO = glowne
    dysk = str(p / (DYSK_AWARIA if etap in ('awaria', 'po-awarii') else DYSK))
    zapis, odczyt = {str(p / f'VARS-{etap}.fd'), dysk}, {P.CODE}
    if etap == 'instalacja':
        odczyt.add(str(p / ISO))
    else:
        i = next(i for i, x in enumerate(q) if 'media=cdrom' in x)
        q = q[:i - 1] + ['-global', 'PIIX4_PM.disable_s3=1']
    q += ['-drive', f'if=none,id=cel,format=raw,file={dysk}', '-device', 'virtio-blk-pci,drive=cel,disable-legacy=on']
    if P.napedy(q) != (zapis, odczyt):
        raise SystemExit(f'Polecenie etapu {etap} używa innych plików niż pliki próby')
    return q


def polecenia(o):
    p = katalog(o.proba)
    etap = nastepny(p)
    if not etap:
        print(f'Wszystkie etapy wykonane. Wynik: python3 narzedzia/brb/proba_ab.py sprawdz {p.name}')
        return
    print(f'# {dict(ETAPY)[etap]}\n{P.uruchomienie(argumenty(p, etap), f"{p.name}-{etap}", p, W.profil_ram("2048"))}\n\n'
          f'# Potem: python3 narzedzia/brb/proba_ab.py polecenia {p.name}')


def przecwicz(o):
    """Te same pliki i ten sam kod co w próbie ręcznej, ale bez maszyny: instalator, PSF, aktualizacja przez BWS, wybór slotu BPR."""
    p = katalog(o.proba)
    isodir = W.ROOT / 'isodir'
    test = '.brb-build/host/ab/test-bpr-ab'
    cxx = os.environ.get('HOST_CXX', 'g++-13')
    W.run(['make', '-j1', f'HOST_CXX={cxx}', test])
    with tempfile.TemporaryDirectory(dir=KAT, prefix='przecwicz-') as t:
        t = Path(t)
        pary = [x.split('\t') for x in (p / 'mapa-iso.tsv').read_text().splitlines()]    # nazwy ISO 9660 -> ścieżki systemu
        subprocess.run(['xorriso', '-osirrox', 'on', '-indev', p / ISO, *(a for z, do in pary for a in ('-extract', z, f'{t}/iso{do}'))],
                       check=True, capture_output=True)
        subprocess.run(['chmod', '-R', 'u+w', t / 'iso'], check=True)
        W.run([sys.executable, 'narzedzia/instalator/manifest_instalacji.py', isodir, t / 'manifest'])
        dysk = t / 'cwiczenie.img'
        print('\n[1/4] Instalacja z ISO próby na nowym dysku', flush=True)
        W.run([sys.executable, 'testy/test_instalator_przebieg.py', t / 'manifest/manifest.tsv', t / 'iso', p / 'bpr.efi', '9'],
              W.ROOT, dict(os.environ, PRZEBIEG_ZACHOWAJ=str(dysk), HOST_CXX=cxx))
        env = dict(os.environ, AB_DYSK=str(dysk), ASAN_OPTIONS='detect_leaks=0')

        def dyski(a, b, **oczekiwane):
            opisy = N.sprawdz_dysk(dysk, t, p / 'bpr.efi', p / a, p / b if b else None)
            print('\n'.join(opisy), flush=True)
            s = dict(x.split('=', 1) for x in next(x for x in opisy if x.startswith('STAN ')).split()[1:])
            if any(s.get(k) != v for k, v in oczekiwane.items()):
                raise SystemExit(f'Stan dysku inny niż oczekiwany {oczekiwane}')
        dyski(J_BAZA, None, potwierdzony='A')
        print('\n[2/4] System bez plików aktualizacji (zgłoszenie z próby 20261229-064254)', flush=True)
        W.run([test, 'dysk-bez-wykazu'], W.ROOT, env)
        for nr, v, co, a in ((3, NOWA, 'dysk-aktualizacja', J_BAZA), (4, ZLA, 'dysk-awaria', J_ZLA)):
            print(f'\n[{nr}/4] Wgranie {v} narzędziem próby, potem Sprawdź, Pobierz, Zainstaluj i restart', flush=True)
            for n in (f'{v}.wykaz', f'bursztyn-{v}.akt'):
                shutil.copyfile(p / n, t / n)
            wgraj(t, dysk.name, v)
            W.run([test, co, v], W.ROOT, env)
            dyski(a, J_NOWA, potwierdzony='B', wersja=NOWA, stan='potwierdzony' if v == NOWA else 'nieudany')
    print('\nPróba generalna zakończona powodzeniem. To test na hoście: nie zastępuje próby w maszynie wirtualnej.')


def kolejno(t, *znaczniki):
    """Znaczniki występują w tej kolejności."""
    i = 0
    for z in znaczniki:
        i = t.find(z, i)
        if i < 0:
            return False
        i += len(z)
    return True


BEZ_GRUB = '[INSTALL] BOOT PAYLOAD: BPR (natywny, bez GRUB), SHA-256 BPR i jadra zgodne z manifestem.'   # jedyne zdanie systemu z tym słowem
AWARIA = '[TEST] Kontrolowana awaria przed potwierdzeniem slotu.'
SKOK, KONTRAKT = '[BRB] 4C skok: wejscie_jadra64', '[ROZRUCH] Wejscie natywne 64-bit: kontrakt przyjety.'
Z_JADRA = ('[WEJSCIE64]', '[ROZRUCH]', '[VMM]', '[SYSTEM]', SRODKI)


def ocen_starty(t):
    """(opisy, wady) wszystkich startów maszyny w logu konsoli. Start = od wczytania programu przez firmware do następnego takiego wczytania.
    Każdy musi przejść przez BPR, każdy start jądra musi skończyć się pulpitem, a każdy restart musi mieć w logu zapowiedź.
    Jedyny wyjątek to awaria kontrolowana: jądro 1.0.3, próba odnotowana przez BPR, dokładny komunikat i nic po nim."""
    opisy, wady = [], []
    wstep, *starty = re.split(r'(?=BdsDxe: loading )', t)
    if not starty:
        return opisy, ['brak śladu startu maszyny']
    if any(z in wstep for z in ('[BRB]', *Z_JADRA)):
        wady.append('start bez śladu firmware')
    for i, s in enumerate(starty, 1):
        wiersze = [re.sub(r'\x1b\[[0-9;=]*[A-Za-z]', '', x).strip() for x in s.splitlines()]
        w = lambda x: wady.append(f'start {i}: {x}')
        obce = [x for x in wiersze if 'grub' in x.lower() and x != BEZ_GRUB]
        if obce:
            w(f'ślad GRUB: {obce[0][:120]}')
        for x in wiersze:
            if any(z in x for z in W.AWARIE):
                w(f'awaria jądra: {x[:120]}')
        if s.count('BdsDxe: starting ') != 1 or s.count('[BRB] etap 1: wejscie UEFI') != 1:
            w('firmware nie uruchomił BPR dokładnie raz')
        ostatni = i == len(starty)
        if not any(z in s for z in Z_JADRA):
            akcja = '[BRB] akcja: ponowne uruchomienie' in s
            opisy.append(f'{i}. BPR, bez startu jądra' + (' (w menu wybrano "Uruchom ponownie")' if akcja else ''))
            if not akcja:
                w('BPR nie uruchomił jądra')
            continue
        if not kolejno(s, '[BRB] etap 1: wejscie UEFI', SKOK, KONTRAKT) or s.count(SKOK) != 1 or s.count(KONTRAKT) != 1:
            w('jądro nie zostało uruchomione przez BPR')
        m = re.search(re.escape(SRODKI) + r'(\S+)', s)
        jadro = m[1] if m else 'z ISO'
        if AWARIA in s:
            i_a = s.index(AWARIA) + len(AWARIA)
            opisy.append(f'{i}. BPR, jądro {jadro}: awaria kontrolowana')
            if jadro != ZLA or not kolejno(s, 'proba uruchomienia slotu', 'odnotowana na dysku', SKOK, SRODKI + ZLA, AWARIA):
                w('komunikat awarii kontrolowanej poza jej scenariuszem')
            if re.sub(r'\x1b\[[0-9;=]*[A-Za-z]', '', s[i_a:]).strip():
                w('jądro działało dalej po awarii kontrolowanej')
            if ostatni:
                w('po awarii kontrolowanej maszyna nie wystartowała ponownie')
            continue
        pulpit = all(z in s for z in W.PULPIT)
        zapowiedz = next((x for x in ('[POWER] Restart', '[POWER] Shutdown') if x in s), '')
        opisy.append(f'{i}. BPR, jądro {jadro}: ' + ('pulpit' if pulpit else 'BEZ PULPITU')
                     + {'[POWER] Restart': ', restart z systemu', '[POWER] Shutdown': ', wyłączenie z systemu', '': ', koniec logu' if ostatni else ''}[zapowiedz])
        if not pulpit:
            w(f'jądro {jadro} nie doszło do pulpitu')
        if not ostatni and not zapowiedz:
            w(f'jądro {jadro}: restart bez zapowiedzi (cichy reset albo zamknięte okno maszyny)')
    return opisy, wady


def sprawdz(o):
    p = katalog(o.proba)
    t, stary = {e: log(p, e) for e, _ in ETAPY}, log(p, STARY_START)
    starty = {e: ocen_starty(x) for e, x in (*t.items(), *([(STARY_START, stary)] if stary else []))}
    pierwszy = stary or t['aktualizacja'].split('Weryfikacja slotu')[0]
    pulpit = W.PULPIT[0]                               # jądro zgłasza go tuż przed potwierdzeniem slotu
    opisy, s = stan(p, DYSK, J_BAZA, J_NOWA)
    opisy2, s2 = stan(p, DYSK_AWARIA, J_ZLA, J_NOWA) if (p / DYSK_AWARIA).exists() else (['Kopia dysku: jeszcze nie powstała'], {})
    print('\n'.join(['Dysk główny:', *opisy, 'Kopia po nieudanej aktualizacji:', *opisy2]))
    przed = p / 'dysk-przed-awaria.json'
    wyniki = {
        'A: instalacja natywna ukończona, ESP zweryfikowana odczytem': kolejno(t['instalacja'], '[INSTALL] VERIFY ESP OK', '[INSTALL] COMPLETE verified'),
        f'B: start z dysku ze slotu A, jądro {BAZA}, pulpit': gotowy(pierwszy, BAZA),
        f'C: aktualizacja {NOWA} zapisana i zweryfikowana w slocie B': kolejno(t['aktualizacja'], SRODKI + BAZA, 'Weryfikacja slotu B zakonczona.', 'Slot B oczekuje na uruchomienie.'),
        f'D: BPR odnotował próbę i uruchomił slot B z jądrem {NOWA}': kolejno(t['aktualizacja'], 'Slot B oczekuje na uruchomienie.', 'proba uruchomienia slotu B odnotowana na dysku', SRODKI + NOWA, '[ROZRUCH] Pliki slotu zgodne z wykazem.'),
        'E: slot B potwierdzony dopiero po gotowym pulpicie': kolejno(t['aktualizacja'], SRODKI + NOWA, pulpit, '[ROZRUCH] Slot B potwierdzony.') and t['aktualizacja'].count('Slot B potwierdzony.') == 1,
        f'E: zimny start ze slotu B, jądro {NOWA}, pulpit': gotowy(t['po-aktualizacji'], NOWA),
        f'F: potwierdzony slot B, w slocie A nadal nienaruszone jądro {BAZA}': s.get('potwierdzony') == 'B' and s.get('wersja') == NOWA and s.get('oczekujacy') == '-',
        f'G: slot A z jądrem {ZLA} uruchomiony raz i kontrolowanie przerwany przed potwierdzeniem':
            kolejno(t['awaria'], SRODKI + NOWA, 'Slot A oczekuje na uruchomienie.', 'proba uruchomienia slotu A odnotowana na dysku', SRODKI + ZLA, '[TEST] Kontrolowana awaria')
            and t['awaria'].count(SRODKI + ZLA) == 1 and 'Slot A potwierdzony.' not in t['awaria'],
        'H: BPR sam wrócił do slotu B, pulpit gotowy': kolejno(t['awaria'], '[TEST] Kontrolowana awaria', 'slot oczekujacy odrzucony', SRODKI + NOWA, pulpit) and gotowy(t['awaria'], NOWA),
        'H: stan rozruchu: potwierdzony B, aktualizacja oznaczona jako nieudana': s2.get('potwierdzony') == 'B' and s2.get('wersja') == NOWA and s2.get('stan') == 'nieudany',
        f'I: kolejny zimny start działa ze slotu B, bez ponawiania {ZLA}': gotowy(t['po-awarii'], NOWA) and SRODKI + ZLA not in t['po-awarii'],
        'scenariusz awarii nie zmienił głównego dysku próby': przed.is_file() and json.loads(przed.read_text())['sha256'] == W.sha(p / DYSK),
        'wszystkie starty przez BPR, bez GRUB i bez awarii jądra': not any(wady for _, wady in starty.values()),
    }
    for n, ok in wyniki.items():
        print(('TAK  ' if ok else 'NIE  ') + n)
    for e, (opisy, wady) in starty.items():            # dowód ostatniego punktu: każdy start osobno
        print('\n'.join([f'Starty, etap {e}:', *(f'  {x}' for x in opisy), *(f'  WADA: {x}' for x in wady)]))
    for e in ('aktualizacja', 'awaria'):               # pomiar jądra tuż przed sprawdzeniem i instalacją pakietu
        for x in re.findall(r'(?:Sterta jadra \(|Sprawdzanie: |Pakiet zgodny |Odmowa)[^\r\n]*', t[e]):
            print(f'Etap {e}: {x}')
    for e, _ in ETAPY:
        if not t[e]:
            print(f'Etap {e}: brak logu, polecenie nie było uruchomione')
    return 0 if all(wyniki.values()) else 1


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    s = a.add_subparsers(dest='co', required=True)
    s.add_parser('przygotuj')
    for n in ('polecenia', 'sprawdz', 'przecwicz'):
        s.add_parser(n).add_argument('proba')
    o = a.parse_args()
    return {'przygotuj': przygotuj, 'polecenia': polecenia, 'sprawdz': sprawdz, 'przecwicz': przecwicz}[o.co](o)


if __name__ == '__main__':
    sys.exit(main())
