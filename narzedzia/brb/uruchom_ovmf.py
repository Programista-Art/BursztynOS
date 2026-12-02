#!/usr/bin/env python3
"""BRB - pojedyncza sesja testowa QEMU/OVMF dla aplikacji UEFI Fazy 2 (uruchamiac tylko za zgoda wlasciciela).

Bezpieczenstwo danych:
  - jedynym dyskiem jest wirtualny FAT QEMU (vvfat) z katalogu .brb-build/wolumin-testowy, ktory zawiera
    wylacznie EFI/BOOT/BOOTX64.EFI (= brb-x64.efi); brak obrazow .img/.iso Bursztyn OS, brak sieci,
  - firmware: OVMF_CODE tylko do odczytu; zmienne NVRAM w KOPII OVMF_VARS w .brb-build/qemu/ (pliki
    systemowe /usr/share/OVMF nie sa modyfikowane),
  - wszystkie czasy oczekiwania sa ograniczone; QEMU jest zawsze zamykany (quit przez QMP, potem kill).

Scenariusze (dowolna nazwa; katalog wynikow .brb-build/qemu/<scenariusz>):
  domyslnie: czeka na "[BRB] klawiatura: oczekiwanie", zrzut ekranu, wysyla Enter, czeka na koniec,
  --bez-klawisza (albo --scenariusz limit): nie wysyla klawisza; oczekuje powrotu po limicie 60 s.
  --oczekiwany-status 0x...: status w linii "[BRB] zakonczenie" musi byc dokladnie taki,
  --oczekiwany-tekst T (wielokrotnie): kazdy tekst musi wystapic w logu COM1.
Wolumin moze zawierac wylacznie EFI/BOOT/BOOTX64.EFI oraz (Faza 3) boot/system_operacyjny.bin.
Wynik: .brb-build/qemu/<scenariusz>/com1.log, ekran-*.png, qemu.log, polecenie.txt
"""
import argparse
import json
import re
import os
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from blokada_qemu import BladBlokady, WylacznoscQemu  # noqa: E402

KOD = Path('/usr/share/OVMF/OVMF_CODE_4M.fd')
ZMIENNE = Path('/usr/share/OVMF/OVMF_VARS_4M.fd')


class Qmp:
    def __init__(self, sciezka, limit=20.0):
        koniec = time.monotonic() + limit
        while True:
            try:
                self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.s.connect(str(sciezka))
                break
            except OSError:
                if time.monotonic() > koniec:
                    raise
                time.sleep(0.2)
        self.s.settimeout(10)
        self.bufor = b''
        self._czytaj()  # powitanie
        self.polecenie('qmp_capabilities')

    def _czytaj(self):
        while b'\n' not in self.bufor:
            dane = self.s.recv(65536)
            if not dane:
                raise RuntimeError('QMP zamkniete')
            self.bufor += dane
        linia, self.bufor = self.bufor.split(b'\n', 1)
        return json.loads(linia)

    def polecenie(self, nazwa, **argumenty):
        self.s.sendall(json.dumps({'execute': nazwa, 'arguments': argumenty}).encode() + b'\n')
        while True:
            odp = self._czytaj()
            if 'return' in odp or 'error' in odp:
                return odp


def czekaj_na_jeden(log, teksty, limit, krok=0.5):
    """Zwraca pierwszy z tekstow, ktory pojawil sie w logu, albo None po limicie (sekundy)."""
    koniec = time.monotonic() + limit
    while time.monotonic() < koniec:
        if log.exists():
            t = log.read_bytes().decode('latin-1')
            for x in teksty:
                if x in t:
                    return x
        time.sleep(krok)
    return None


def czekaj_na(log, tekst, limit, krok=0.5):
    koniec = time.monotonic() + limit
    while time.monotonic() < koniec:
        if log.exists() and tekst in log.read_bytes().decode('latin-1'):
            return True
        time.sleep(krok)
    return False


def _main():
    p = argparse.ArgumentParser()
    p.add_argument('--scenariusz', required=True)
    p.add_argument('--wolumin', default='.brb-build/wolumin-testowy')
    p.add_argument('--iso', default='', help='Faza 5: ISO z .brb-build/5/ jako naped optyczny (ide-cd, tylko odczyt) '
                   'zamiast woluminu vvfat - rozruch El Torito UEFI')
    p.add_argument('--iso-kontroler', choices=('ide', 'virtio-scsi'), default='ide',
                   help='Faza 5: ide = ide-cd (q35: AHCI/SATA, pc: PIIX IDE); virtio-scsi = scsi-cd na virtio-scsi-pci. '
                        'UWAGA: QEMU 8.2.2 + AHCI ATAPI + OVMF: SIGSEGV emulatora (docs/brb/faza-5-eksperymentalne-iso.md)')
    p.add_argument('--qemu', default='qemu-system-x86_64')
    p.add_argument('--bez-klawisza', action='store_true')
    p.add_argument('--maszyna', default='q35', help='q35 (domyslnie) albo pc,hpet=on (jak cele run* produkcji)')
    p.add_argument('--pamiec', default='256', help='rozmiar RAM QEMU, np. 256 albo 2G')
    p.add_argument('--wylacz-s3', action='store_true', help='diagnostyka: -global ICH9-LPC.disable_s3=1 (q35)')
    p.add_argument('--oczekiwany-status')
    p.add_argument('--oczekiwany-tekst', action='append', default=[])
    p.add_argument('--zrzut', action='append', default=[],
                   help='R2: zakres PA:DLUGOSC (hex) zrzucany przez QMP pmemsave (maszyna zatrzymana) przed etapem R2 '
                        'i po zwolnieniu zasobow R2 - porownanie NVS')
    p.add_argument('--audyt-nmi', action='store_true',
                   help='4C-D: po kazdym audycie --audyt wstrzyknij NMI (potwierdzenie dla jadra testowego czekajacego na audyt)')
    p.add_argument('--qemu-arg', action='append', default=[],
                   help='4C-D: dodatkowy argument QEMU (eksperymenty jednej zmiennej, np. -cpu max)')
    p.add_argument('--profil', choices=('std', 'produkcja', 'produkcja-std', 'goly'), default='std',
                   help='produkcja: -cpu max i urzadzenia virtio jak cele run* (bez dyskow i audio)')
    # Faza 4C: po udanym ExitBootServices nie ma powrotu do firmware - koniec testu wyznacza znacznik w COM1.
    p.add_argument('--znacznik-konca', action='append', default=[],
                   help='4C: tekst COM1 konczacy test (zamiast powrotu do firmware); pierwszy = oczekiwany')
    p.add_argument('--limit-konca', type=int, default=120, help='4C: limit czasu na znacznik konca (s)')
    p.add_argument('--zakazany-tekst', action='append', default=[], help='tekst, ktory NIE moze wystapic w COM1')
    p.add_argument('--zrzut-przy', action='append', default=[],
                   help='4C: TEKST=ETYKIETA - zrzut zakresow --zrzut, gdy TEKST pojawi sie w COM1')
    p.add_argument('--nmi-przy', default='', help='4C: wstrzykniecie NMI (QMP inject-nmi) po pojawieniu sie tekstu')
    p.add_argument('--monitor', action='append', default=[],
                   help='4C: polecenie HMP wykonywane po znaczniku konca (wynik do monitor-N.txt)')
    p.add_argument('--czekaj-po-znaczniku', type=float, default=0.0)
    # Faza 4C-S: niezalezny audyt EFEKTYWNYCH uprawnien tablic stron (narzedzia/brb/audyt_tablic.py).
    p.add_argument('--audyt', action='append', default=[], help='TEKST=ETYKIETA: audyt tablic biezacego CR3 po pojawieniu sie tekstu')
    p.add_argument('--audyt-koniec', default='', help='ETYKIETA: audyt po znaczniku konca (i interakcji) dla probkowanych CR3')
    p.add_argument('--audyt-probki', type=int, default=1, help='liczba probek CR3 (rozne przestrzenie procesow)')
    p.add_argument('--audyt-procesy', type=int, default=0,
                   help='4C-S: audyt do N zywych przestrzeni procesow z linii [VMM] przestrzen procesu CR3= (bez zniszczonych)')
    p.add_argument('--audyt-elf', default='', help='ELF jadra (segmenty PT_LOAD -> okno VA obrazu)')
    p.add_argument('--audyt-globalny', action='store_true',
                   help='4C-S2: przy kazdym audycie takze agregacja aliasow fizycznych przez baze i WSZYSTKIE zywe CR3')
    p.add_argument('--akcja', action='append', default=[],
                   help='4C-S: uporzadkowane akcje po znaczniku konca: klik:X,Y | klawisz:QCODE | czekaj:S | zrzut:NAZWA')
    p.add_argument('--klik', action='append', default=[],
                   help='4C: X,Y (piksele ekranu 1280x720) - klikniecie tabletu QMP po znaczniku konca')
    p.add_argument('--klawisz-przy', action='append', default=[],
                   help='Faza 6: TEKST=KOD - klawisz QMP (qcode) wyslany, gdy TEKST pojawi sie w COM1 (np. menu BRB)')
    p.add_argument('--klawisz-po', action='append', default=[],
                   help='4C: kod QMP klawisza wysylany po znaczniku konca (potem zrzut ekran-interakcja.png)')
    a = p.parse_args()
    if not all(c.isalnum() or c in '_-' for c in a.scenariusz):
        print('[OVMF] BLAD: niedozwolona nazwa scenariusza')
        return 2
    bez_klawisza = a.bez_klawisza or a.scenariusz == 'limit'
    wolumin = Path(a.wolumin).resolve()
    iso = Path(a.iso).resolve() if a.iso else None
    if iso is not None:
        if not any((Path('.brb-build') / k).resolve() in iso.parents for k in ('5', '6', '6r')) or iso.suffix != '.iso' \
                or not iso.is_file() \
                or iso.name == 'BursztynOS.iso':
            print('[OVMF] BLAD: --iso dopuszcza wylacznie istniejacy obraz .iso w .brb-build/5/ , .brb-build/6/ lub .brb-build/6r/ (i podkatalogach; nie BursztynOS.iso)')
            return 2
    elif '.brb-build' not in wolumin.parts and 'scratchpad' not in wolumin.parts:
        print('[OVMF] BLAD: wolumin testowy musi lezec w .brb-build/ (albo w scratchpadzie sesji)')
        return 2
    pliki = [] if iso else sorted(str(x.relative_to(wolumin)) for x in wolumin.rglob('*') if x.is_file())
    dozwolone = {'EFI/BOOT/BOOTX64.EFI', 'boot/system_operacyjny.bin', 'boot/tapety.pak', 'boot/test8k.bmp'}   # 4B: moduly
    if not iso and ('EFI/BOOT/BOOTX64.EFI' not in pliki or not set(pliki) <= dozwolone):
        print(f'[OVMF] BLAD: wolumin moze zawierac wylacznie {sorted(dozwolone)}, jest: {pliki}')
        return 2
    wyniki = Path('.brb-build/qemu') / a.scenariusz
    wyniki.mkdir(parents=True, exist_ok=True)
    for stary in ('com1.log', 'qemu.log', 'ekran-oczekiwanie.png', 'ekran-koniec.png'):
        if (wyniki / stary).exists():
            (wyniki / stary).unlink()   # tylko wlasne wyniki poprzedniej sesji w .brb-build/qemu
    zmienne = wyniki / 'OVMF_VARS_4M.kopia.fd'
    shutil.copyfile(ZMIENNE, zmienne)
    qmp_gniazdo = wyniki / 'qmp.sock'
    if qmp_gniazdo.exists():
        qmp_gniazdo.unlink()
    com1 = wyniki / 'com1.log'
    polecenie = [
        a.qemu, '-machine', a.maszyna, '-m', a.pamiec, '-smp', '1', '-nodefaults', '-no-user-config',
        '-drive', f'if=pflash,format=raw,unit=0,readonly=on,file={KOD}',
        '-drive', f'if=pflash,format=raw,unit=1,file={zmienne}',
        *((['-drive', f'if=none,id=cd0,media=cdrom,readonly=on,format=raw,file={iso}'] +
           (['-device', 'ide-cd,drive=cd0,bootindex=1'] if a.iso_kontroler == 'ide' else
            ['-device', 'virtio-scsi-pci,id=scsi0,disable-legacy=on', '-device', 'scsi-cd,bus=scsi0.0,drive=cd0,bootindex=1']))
          if iso else
          ['-drive', f'if=none,id=wolumin,format=raw,readonly=on,file=fat:{wolumin}', '-device', 'virtio-blk-pci,drive=wolumin']),
        '-display', 'none',
        '-serial', f'file:{com1}',
        '-qmp', f'unix:{qmp_gniazdo},server=on,wait=off',
    ]
    if a.profil == 'std':
        polecenie += ['-vga', 'std', '-net', 'none']
    elif a.profil == 'goly':   # 4C-D: tylko -net none; reszta przez --qemu-arg
        polecenie += ['-net', 'none']
    else:   # produkcja: virtio-vga; produkcja-std (4C-D): te same urzadzenia, ale karta std (Bochs VBE)
        karta = (['-vga', 'std'] if a.profil == 'produkcja-std' else
                 ['-vga', 'none', '-device', 'virtio-vga,disable-legacy=on,xres=1280,yres=720'])
        polecenie += ['-cpu', 'max', '-accel', 'tcg,thread=single', *karta,
                      '-netdev', 'user,id=n1,restrict=on', '-device', 'virtio-net-pci,netdev=n1,disable-legacy=on',
                      '-object', 'rng-builtin,id=rng0', '-device', 'virtio-rng-pci,rng=rng0,disable-legacy=on',
                      '-device', 'virtio-keyboard-pci', '-device', 'virtio-mouse-pci', '-device', 'virtio-tablet-pci']
    polecenie += a.qemu_arg
    if a.wylacz_s3:
        polecenie += ['-global', ('ICH9-LPC' if 'q35' in a.maszyna else 'PIIX4_PM') + '.disable_s3=1']
    zakresy = []
    for z in a.zrzut:
        pa, dl = z.split(':')
        zakresy.append((int(pa, 16), int(dl, 16)))
        if zakresy[-1][1] > 0x400000:
            print('[OVMF] BLAD: zrzut ograniczony do 4 MiB na zakres (bez pelnych zrzutow pamieci)')
            return 2
    (wyniki / 'polecenie.txt').write_text(' '.join(polecenie) + '\n')
    print('[OVMF] ' + ' '.join(polecenie))
    with open(wyniki / 'qemu.log', 'w') as qlog:
        proc = subprocess.Popen(polecenie, stdout=qlog, stderr=subprocess.STDOUT)
    wynik = 1
    segmenty = []
    if a.audyt_elf:
        out = subprocess.run(['x86_64-linux-gnu-readelf', '-lW', a.audyt_elf], capture_output=True, text=True).stdout
        for nr, l in enumerate(x for x in out.splitlines() if x.strip().startswith('LOAD')):
            pola = l.split()
            va, memsz, flg = int(pola[2], 16), int(pola[5], 16), ''.join(pola[6:-1])
            segmenty.append((f'seg{nr}[{flg}]', va, (va + memsz + 0xFFF) & ~0xFFF))
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import audyt_tablic

    def audyt(etykieta, cr3=None):
        log = com1.read_bytes().decode('latin-1') if com1.exists() else ''
        bazy = re.findall(r'baza fizyczna obrazu=0x([0-9A-Fa-f]+)', log)
        baza = int(bazy[-1], 16) if bazy else (segmenty[0][1] if segmenty else None)
        if cr3 is None and etykieta.startswith('przejscie'):
            m = re.findall(r'4C skok: .*? CR3=0x([0-9A-Fa-f]+)', log)   # tablice przejscia BRB (przed mov cr3)
            cr3 = int(m[-1], 16) if m else None
        try:
            tekst, pod = audyt_tablic.audytuj(qmp, baza, segmenty or None, cr3)
        except Exception as e:   # bledy odczytu: raport, bez przerywania testu
            tekst, pod = f'BLAD AUDYTU: {e}', None
        nazwa = f'audyt-{etykieta}' + (f'-{cr3:x}' if cr3 is not None else '') + '.txt'
        (wyniki / nazwa).write_text(tekst + '\n')
        print(f'[OVMF] audyt {etykieta}: ' + (tekst.splitlines()[0] if tekst else '') + f' -> {wyniki / nazwa}')
        if pod:
            print(f'[OVMF] audyt {etykieta} podsumowanie: W+X nadzorca={pod["wx_nadzorca"]} B, W+X uzytkownik={pod["wx_uzytkownik"]} B, '
                  f'alias kodu jadra={pod["alias_kodu_jadra"]} B, alias kodu uzytkownika={pod["alias_kodu_uzytkownika"]} B, '
                  f'WP={pod["wp"]} NXE={pod["nxe"]} SMEP={pod["smep"]} SMAP={pod["smap"]} HHDM(obraz)={pod["hhdm_obraz"]}')
        return pod

    def zywe_cr3(log):
        # Faza 4C-D: zywotnosc wg OSTATNIEGO zdarzenia danego CR3 (ramka korzenia bywa uzywana ponownie).
        zdarzenia = re.findall(r'przestrzen procesu (zniszczona )?CR3=0x([0-9A-F]+)', log)
        stan = {}
        for zn, c in zdarzenia:
            stan.pop(int(c, 16), None)
            stan[int(c, 16)] = not zn
        return [c for c in stan if stan[c]], zdarzenia

    def audyt_globalny(etykieta, baza_cr3=None):
        # Faza 4C-S2: aliasy fizyczne zagregowane przez przestrzen jadra i wszystkie zywe klony (maszyna zatrzymana).
        log = com1.read_bytes().decode('latin-1') if com1.exists() else ''
        bazy = re.findall(r'baza fizyczna obrazu=0x([0-9A-Fa-f]+)', log)
        baza = int(bazy[-1], 16) if bazy else (segmenty[0][1] if segmenty else None)
        zywe, _ = zywe_cr3(log)
        if baza_cr3 is None:
            baza_cr3 = audyt_tablic.rejestry(qmp)['cr3'] & audyt_tablic.MASKA_ADRESU
        cr3s = [baza_cr3] + [c for c in zywe if c != baza_cr3]
        try:
            tekst, pod = audyt_tablic.audytuj_globalnie(qmp, cr3s, baza, segmenty or None)
        except Exception as e:
            tekst, pod = f'BLAD AUDYTU GLOBALNEGO: {e}', None
        tekst += '\nprzestrzenie: ' + ', '.join(hex(c) for c in cr3s)
        (wyniki / f'audyt-global-{etykieta}.txt').write_text(tekst + '\n')
        if pod:
            print(f'[OVMF] audyt globalny {etykieta}: przestrzeni={pod["przestrzenie"]} W+X nadzorca={pod["wx_nadzorca"]} B '
                  f'W+X uzytkownik={pod["wx_uzytkownik"]} B alias kodu jadra={pod["alias_kodu_jadra"]} B '
                  f'alias kodu uzytkownika={pod["alias_kodu_uzytkownika"]} B alias RO jadra={pod["alias_ro_jadra"]} B '
                  f'ramki konfliktu={pod["ramki_konfliktu"]} miedzy przestrzeniami={pod["miedzy_przestrzeniami"]} B '
                  f'wg rodzaju={pod["wg_rodzaju"]} kod uzytkownika={pod["kod_uzytkownika"]} B')
        else:
            print(f'[OVMF] audyt globalny {etykieta}: {tekst.splitlines()[0]}')
        return pod

    try:
        qmp = Qmp(qmp_gniazdo)

        def zrzuc(etykieta):
            qmp.polecenie('stop')
            stan = com1.read_bytes().decode('latin-1')
            for pa, dl in zakresy:
                plik = (wyniki / f'zrzut-{pa:x}-{etykieta}.bin').resolve()
                print(f'[OVMF] zrzut {etykieta} {pa:#x}+{dl:#x}:', qmp.polecenie('pmemsave', val=pa, size=dl, filename=str(plik)))
            qmp.polecenie('cont')
            return stan

        if zakresy:
            if not czekaj_na(com1, '[BRB] etap 1: wejscie UEFI', 120, krok=0.02):
                print('[OVMF] BLAD: brak startu BRB')
                return 1
            stan = zrzuc('przed')
            przed_r2 = '[BRB] etap R2' not in stan
            print('[OVMF] zrzut "przed" wykonany', 'PRZED etapem R2 (potwierdzone logiem)' if przed_r2 else 'PO rozpoczeciu R2 (NIEWAZNY)')
            (wyniki / 'zrzut-przed-stan.txt').write_text('przed_r2=%d\n' % przed_r2)
            if not a.znacznik_konca and czekaj_na(com1, '[BRB] R2: zasoby zwolnione', 240):
                zrzuc('po')
        limit = 90
        # 4C: oczekiwanie na klawisz w BRB nastepuje PO etapie jadra - przy przekazaniu sterowania nie wystepuje.
        if not a.znacznik_konca:
            if not czekaj_na(com1, '[BRB] klawiatura: oczekiwanie', 240):
                print('[OVMF] BLAD: brak kamienia milowego oczekiwania na klawisz w 120 s')
                return 1
            time.sleep(2)
            print('[OVMF] zrzut ekranu:', qmp.polecenie('screendump', filename=str((wyniki / 'ekran-oczekiwanie.png').resolve()), format='png'))
            if not bez_klawisza:
                print('[OVMF] klawisz Enter:', qmp.polecenie('send-key', keys=[{'type': 'qcode', 'data': 'ret'}]))
                limit = 30

        def ocen_teksty(log):
            w = 0
            for t in a.oczekiwany_tekst:
                if t not in log:
                    print(f'[OVMF] BLAD: brak tekstu w logu COM1: {t}')
                    w = 1
            for t in a.zakazany_tekst:
                if t in log:
                    print(f'[OVMF] BLAD: zakazany tekst w logu COM1: {t}')
                    w = 1
            if '!!!! X64 Exception' in log:
                print('[OVMF] BLAD: wyjatek procesora zgloszony przez firmware')
                w = 1
            return w

        if a.znacznik_konca:
            # 4C: zrzuty posrednie i NMI w trakcie, potem znacznik konca albo limit czasu (TIMEOUT != zatrzymanie).
            oczekujace = [z.split('=', 1) for z in a.zrzut_przy]
            audyty = [z.split('=', 1) for z in a.audyt]
            nmi = a.nmi_przy
            klawisze_przy = [z.rsplit('=', 1) for z in a.klawisz_przy]
            koniec = time.monotonic() + a.limit_konca
            trafiony = None
            while time.monotonic() < koniec and trafiony is None:
                log = com1.read_bytes().decode('latin-1') if com1.exists() else ''
                for t, et in list(oczekujace):
                    if t in log:
                        zrzuc(et)
                        oczekujace.remove([t, et])
                for t, et in list(audyty):
                    if t in log:
                        qmp.polecenie('stop')
                        qmp.s.settimeout(120)
                        # Faza 4C-D: znacznik moze wskazac CR3 do audytu ("... audyt-cr3=0x...") - np. baza jadra
                        # albo klon procesu; w przeciwnym razie biezacy CR3 (jak dotad).
                        m = re.search(re.escape(t) + r'[^\n]*?audyt-cr3=0x([0-9A-Fa-f]+)', log)
                        audyt(et, int(m.group(1), 16) if m else None)
                        if a.audyt_globalny:
                            m2 = re.search(r'baza-cr3=0x([0-9A-Fa-f]+)', log)
                            audyt_globalny(et, int(m2.group(1), 16) if m2 else None)
                        qmp.s.settimeout(10)
                        qmp.polecenie('cont')
                        if a.audyt_nmi:
                            print(f'[OVMF] NMI po audycie {et}:', qmp.polecenie('inject-nmi'))
                        audyty.remove([t, et])
                for t, kod in list(klawisze_przy):
                    if t in log:
                        print(f'[OVMF] klawisz {kod} przy "{t}":', qmp.polecenie('send-key', keys=[{'type': 'qcode', 'data': kod}]))
                        klawisze_przy.remove([t, kod])
                if nmi and nmi in log:
                    print('[OVMF] NMI:', qmp.polecenie('inject-nmi'))
                    nmi = ''
                for z in a.znacznik_konca:
                    if z in log:
                        trafiony = z
                        break
                if trafiony is None and proc.poll() is not None:
                    # Faza 5: proces QEMU zakonczyl sie sam (np. SIGSEGV emulatora) - to NIE jest zawieszenie goscia.
                    print(f'[OVMF] AWARIA EMULATORA: QEMU zakonczyl sie kodem {proc.returncode} przed znacznikiem konca')
                    return 3
                if trafiony is None:
                    time.sleep(0.5)
            if trafiony is None:
                print(f'[OVMF] TIMEOUT: brak znacznika konca w {a.limit_konca} s (niewyjasnione zawieszenie albo reset)')
                print('[OVMF] zrzut ekranu:', qmp.polecenie('screendump', filename=str((wyniki / 'ekran-timeout.png').resolve()), format='png'))
                for i, m in enumerate(a.monitor):
                    odp = qmp.polecenie('human-monitor-command', **{'command-line': m})
                    (wyniki / f'monitor-{i}.txt').write_text(f'# {m}\n' + str(odp.get('return', odp)))
            else:
                print(f'[OVMF] ZNACZNIK KONCA: {trafiony}')
                time.sleep(a.czekaj_po_znaczniku)
                if zakresy:
                    zrzuc('koniec')
                qmp.s.settimeout(120)
                for i, m in enumerate(a.monitor):
                    odp = qmp.polecenie('human-monitor-command', **{'command-line': m})
                    (wyniki / f'monitor-{i}.txt').write_text(f'# {m}\n' + str(odp.get('return', odp)))
                    print(f'[OVMF] monitor "{m}" -> {wyniki / f"monitor-{i}.txt"}')
                qmp.s.settimeout(10)
                print('[OVMF] zrzut ekranu:', qmp.polecenie('screendump', filename=str((wyniki / 'ekran-koniec.png').resolve()), format='png'))
                for kl in a.klawisz_po:
                    print(f'[OVMF] klawisz {kl}:', qmp.polecenie('send-key', keys=[{'type': 'qcode', 'data': kl}]))
                    time.sleep(3)
                for kl in a.klik:
                    x, y = (int(v) for v in kl.split(','))
                    ax, ay = x * 32767 // 1279, y * 32767 // 719
                    ruch = [{'type': 'abs', 'data': {'axis': 'x', 'value': ax}}, {'type': 'abs', 'data': {'axis': 'y', 'value': ay}}]
                    print(f'[OVMF] klik {x},{y}:', qmp.polecenie('input-send-event', events=ruch))
                    time.sleep(0.5)
                    qmp.polecenie('input-send-event', events=[{'type': 'btn', 'data': {'down': True, 'button': 'left'}}])
                    time.sleep(0.2)
                    qmp.polecenie('input-send-event', events=[{'type': 'btn', 'data': {'down': False, 'button': 'left'}}])
                    time.sleep(4)
                for ak in a.akcja:
                    rodzaj, _, arg = ak.partition(':')
                    if rodzaj == 'klik':
                        x, y = (int(v) for v in arg.split(','))
                        ruch = [{'type': 'abs', 'data': {'axis': 'x', 'value': x * 32767 // 1279}},
                                {'type': 'abs', 'data': {'axis': 'y', 'value': y * 32767 // 719}}]
                        qmp.polecenie('input-send-event', events=ruch)
                        time.sleep(0.5)
                        qmp.polecenie('input-send-event', events=[{'type': 'btn', 'data': {'down': True, 'button': 'left'}}])
                        time.sleep(0.2)
                        qmp.polecenie('input-send-event', events=[{'type': 'btn', 'data': {'down': False, 'button': 'left'}}])
                        time.sleep(3)
                    elif rodzaj == 'klawisz':
                        qmp.polecenie('send-key', keys=[{'type': 'qcode', 'data': arg}])
                        time.sleep(0.4)
                    elif rodzaj == 'czekaj':
                        time.sleep(float(arg))
                    elif rodzaj == 'zrzut':
                        qmp.polecenie('screendump', filename=str((wyniki / f'ekran-{arg}.png').resolve()), format='png')
                    print(f'[OVMF] akcja {ak}')
                if a.klawisz_po or a.klik:
                    print('[OVMF] zrzut ekranu:', qmp.polecenie('screendump', filename=str((wyniki / 'ekran-interakcja.png').resolve()), format='png'))
                if a.audyt_koniec:
                    cr3s = []
                    for _ in range(max(1, a.audyt_probki)):
                        c = audyt_tablic.rejestry(qmp)['cr3'] & audyt_tablic.MASKA_ADRESU
                        if c not in cr3s:
                            cr3s.append(c)
                        time.sleep(0.25)
                    qmp.polecenie('stop')
                    qmp.s.settimeout(120)
                    print(f'[OVMF] audyt {a.audyt_koniec}: rozne CR3 w probkach: {[hex(c) for c in cr3s]}')
                    for c in cr3s:
                        audyt(a.audyt_koniec, c)
                    if a.audyt_procesy:
                        log = com1.read_bytes().decode('latin-1')
                        # Faza 4C-D: zywotnosc wg OSTATNIEGO zdarzenia danego CR3 (ramka korzenia bywa uzywana ponownie:
                        # "zniszczona X" a potem "CR3=X" oznacza zywy proces; zbior zniszczonych by go pominal).
                        zdarzenia = re.findall(r'przestrzen procesu (zniszczona )?CR3=0x([0-9A-F]+)', log)
                        stan = {}
                        for zn, c in zdarzenia:
                            stan.pop(int(c, 16), None)
                            stan[int(c, 16)] = not zn
                        utw = sum(1 for zn, _ in zdarzenia if not zn)
                        znisz = sum(1 for zn, _ in zdarzenia if zn)
                        zywe = [c for c in reversed(list(stan)) if stan[c]][:a.audyt_procesy]
                        print(f'[OVMF] przestrzenie procesow: utworzone={utw} zniszczone={znisz} '
                              f'zywe={sum(stan.values())} audytowane={[hex(c) for c in zywe]}')
                        for c in zywe:
                            audyt(a.audyt_koniec + '-proces', c)
                    if a.audyt_globalny:
                        log = com1.read_bytes().decode('latin-1')
                        m2 = re.search(r'baza-cr3=0x([0-9A-Fa-f]+)', log)
                        audyt_globalny(a.audyt_koniec, int(m2.group(1), 16) if m2 else None)
                    qmp.s.settimeout(10)
                    qmp.polecenie('cont')
                log = com1.read_bytes().decode('latin-1')
                wynik = 0 if trafiony == a.znacznik_konca[0] else 1
                if wynik:
                    print(f'[OVMF] BLAD: znacznik konca inny niz oczekiwany ({a.znacznik_konca[0]})')
                wynik |= ocen_teksty(log)
        elif czekaj_na(com1, '[BRB] zakonczenie: powrot do firmware', limit):
            time.sleep(3)  # firmware po powrocie (menedzer rozruchu)
            print('[OVMF] zrzut ekranu:', qmp.polecenie('screendump', filename=str((wyniki / 'ekran-koniec.png').resolve()), format='png'))
            log = com1.read_bytes().decode('latin-1')
            wynik = 0
            if a.oczekiwany_status:
                oczekiwana = f'[BRB] zakonczenie: powrot do firmware status=0x{int(a.oczekiwany_status, 16):016X}'
                if oczekiwana not in log:
                    print(f'[OVMF] BLAD: brak linii "{oczekiwana}"')
                    wynik = 1
            wynik |= ocen_teksty(log)
        else:
            print(f'[OVMF] BLAD: brak powrotu do firmware w {limit} s')
        qmp.polecenie('quit')
    finally:
        try:
            proc.wait(timeout=15)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=15)
    print(f'[OVMF] QEMU zakonczony kodem {proc.returncode}; log COM1: {com1}')
    return wynik



def main():
    # Faza 6: wylacznosc QEMU po stronie runnera (flock + skan obcych procesow qemu-system-*) przez caly przebieg.
    try:
        with WylacznoscQemu(int(os.environ.get('BRB_QEMU_CZEKAJ', '900'))):
            return _main()
    except BladBlokady as e:
        print(f'[OVMF] BLAD WYLACZNOSCI QEMU: {e}')
        return 4


if __name__ == '__main__':
    sys.exit(main())
