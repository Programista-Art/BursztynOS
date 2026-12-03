#!/usr/bin/env python3
"""Faza 8-R0 (EKSPERYMENTALNA): natywny rozruch BRB zainstalowanego systemu testowego kvm1 z OSOBNEGO nosnika.

Bezpieczenstwo danych:
  - oryginaly .brb-build/6r/instalacja/kvm1/{target,sentinel}.img NIGDY nie sa dolaczane do QEMU do zapisu:
    fikstura 'ok' = nakladki qcow2 (backing raw, oryginal otwierany przez QEMU tylko do odczytu, prawa a-w),
    fikstury negatywne = rzadkie KOPIE raw zmodyfikowane na hoscie i dolaczane z readonly=on;
    sentinel zawsze jako nakladka qcow2; pelne SHA-256 oryginalow przed i po kazdej sesji;
  - nosnik BRB: obraz FAT .brb-build/8r0/nosnik/nosnik-8r0.img (readonly=on, bootindex=1, -boot strict=on);
    dysk celu bootindex=2, sentinel bootindex=3 - OVMF przy liscie rozruchowej podlacza (ConnectController) TYLKO
    urzadzenia z tej listy; bez tego dysk celu nie ma Block I/O (BRB odmawia: brak dysku). Przejscie do GRUB po
    odmowie wykluczone: BRB czeka 60 s na klawisz, harness zatrzymuje maszyne natychmiast po znaczniku odmowy;
  - OVMF: CODE tylko do odczytu, prywatna kopia VARS w katalogu sesji (brak nowych wpisow NVRAM w systemie);
  - KVM jawnie (-accel kvm, jedyny akcelerator) + kontrola query-kvm (enabled+present) - brak powrotu do TCG;
    MemAvailable >= 4 GiB przed startem; jedno QEMU (blokada_qemu); S3 wlaczone (brak disable_s3);
  - odmowa BRB / powrot do firmware => natychmiastowe zatrzymanie QEMU (bez przejscia do GRUB na dysku celu).
Pomiar zapisow: query-blockstats (a) na starcie, (b) maszyna zatrzymana przy '[BRB] etap 4C:' (ostatni etap BRB przed
przekazaniem; po ExitBootServices BRB nie ma juz Block I/O) - zapisy BRB, (c) po pulpicie, (d) przy zakonczeniu -
zapisy jadra (osobno).

Uzycie:
  rozruch_8r0.py przygotuj --dysk D --fikstura ok|stan-uszkodzony|stan-oczekujacy|brak-jadra|jadro-uszkodzone
  rozruch_8r0.py uruchom --sesja S --dysk D [--limit 1800]    (pozytywna: pulpit, audyt, zwolnienie QMP)
  rozruch_8r0.py qmp --sesja S POLECENIE [ARG...]              (ekran PLIK | klik X Y | klawisz K... | tekst T | bloki | zakoncz)
  rozruch_8r0.py czytaj --dysk D --sciezka /SCIEZKA/PSF          (odczyt pliku z BSP2 nakladki na hoscie, tylko odczyt)
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
import zlib
from pathlib import Path

R = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(R / 'narzedzia' / 'brb'))
sys.path.insert(0, str(R / 'narzedzia' / 'instalator'))
from blokada_qemu import WylacznoscQemu  # noqa: E402
import uruchom_ovmf as U  # noqa: E402
import audyt_tablic  # noqa: E402
from skrot_zasobooszczedny import sha256_pliku  # noqa: E402  (Faza 8-R0-H: pelny SHA-256 bez zapelniania page cache)

KVM1 = R / '.brb-build/6r/instalacja/kvm1'
ORYG_TARGET, ORYG_SENTINEL = KVM1 / 'target.img', KVM1 / 'sentinel.img'
SHA_TARGET = 'd3dbbe8e5f815fad54317cb2b3f48904fca68de862fcc0b69c551cd6d8da328f'
SHA_SENTINEL = '88d4b8a9509984d2347ce7a5bfb94dcebe0f256243e1bb876c23cca6754dbc7e'
NOSNIK = R / '.brb-build/8r0/nosnik/nosnik-8r0.img'
SHA_NOSNIK = 'a3057ec0dfaaff88725c319dcf01ba2c72d2cc0baf8c4ac4abbb3c0829e01289'
JADRO_ELF = R / '.brb-build/4c-s2/jadro-v1/system_operacyjny.bin'   # symbole jadra 75668e08 (strip)
SHA_JADRO_ELF = None
DYSKI, SESJE = R / '.brb-build/8r0/dyski', R / '.brb-build/8r0/sesje'
ESP_LBA, BSP_LBA, BSP_LICZBA = 2048, 1050624, 5244927 - 1050624 + 1
# Faza 8-R0-K15: opcjonalny profil (zmienna BRB_8R0_PROFIL = plik JSON) - inny zainstalowany dysk, nosnik i SYMBOLE
# jadra faktycznie uruchamianego (nigdy symbole historyczne z innym jadrem). Bez zmiennej: zachowanie 8-R0 bez zmian.
if os.environ.get('BRB_8R0_PROFIL'):
    _p = json.loads(Path(os.environ['BRB_8R0_PROFIL']).read_text())
    ORYG_TARGET, ORYG_SENTINEL = R / _p['target'], R / _p['sentinel']
    SHA_TARGET, SHA_SENTINEL = _p['sha_target'], _p['sha_sentinel']
    NOSNIK, SHA_NOSNIK = R / _p['nosnik'], _p['sha_nosnik']
    JADRO_ELF, SHA_JADRO_ELF = R / _p['jadro_elf'], _p['sha_jadro_elf']
    DYSKI, SESJE = R / _p['katalog'] / 'dyski', R / _p['katalog'] / 'sesje'
    ESP_LBA, BSP_LBA, BSP_LICZBA = _p['esp_lba'], _p['bsp_lba'], _p['bsp_liczba']
    if sha256_pliku(JADRO_ELF)[0] != SHA_JADRO_ELF:
        raise SystemExit('profil 8-R0: ELF symboli jadra ma inny SHA-256 niz w profilu - STOP')
ODMOWY = ['[BRB] 8R0: ODMOWA', '[BRB] blad pliku', '[BRB] klawiatura: oczekiwanie', '[BRB] zakonczenie', '[BRB-WYJATEK]',
          FIRMWARE_PO_BRB := 'BdsDxe: (firmware po wejsciu BRB)']
PORAZKI_JADRA = ['OBRAZ_NA_ACPI_NVS', 'KRYTYCZNY BLAD', '[KERNEL-PANIC]', '[PF]', '[WEJSCIE64] KRYTYCZNY']


def sha(p):
    """Pelny SHA-256 kazdego bajtu logicznego (takze dziur) - wynik jak sha256sum. Faza 8-R0-H: przeczytane zakresy
    zwalniane z page cache (posix_fadvise DONTNEED), bo obraz 4 GiB czytany buforowo zapelnial memory.high scope.
    Blad fadvise lub zmiana pliku w trakcie = wyjatek (bez cichego pominiecia)."""
    return sha256_pliku(p)[0]


def oryginaly():
    return {'target': 'NIEZMIENIONY' if sha(ORYG_TARGET) == SHA_TARGET else 'ZMIENIONY',
            'sentinel': 'NIEZMIENIONY' if sha(ORYG_SENTINEL) == SHA_SENTINEL else 'ZMIENIONY',
            'target_prawa': oct(ORYG_TARGET.stat().st_mode & 0o777), 'sentinel_prawa': oct(ORYG_SENTINEL.stat().st_mode & 0o777)}


def run(*a, **kw):
    return subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True, **kw).stdout


# ---------------------------------------------------------------------------------------------- fikstury dyskow
def nakladka(oryginal, wyj):
    run('qemu-img', 'create', '-q', '-f', 'qcow2', '-F', 'raw', '-b', oryginal.resolve(), wyj)
    return json.loads(run('qemu-img', 'info', '--output=json', '--backing-chain', wyj))


def stan_sektor(raw, lba):
    with open(raw, 'rb') as f:
        f.seek(lba * 512)
        return bytearray(f.read(512))


def zapisz_sektor(raw, lba, dane):
    with open(raw, 'r+b') as f:
        f.seek(lba * 512)
        f.write(dane)


def przygotuj(o):
    d = DYSKI / o.dysk
    if d.exists():
        raise SystemExit(f'{d} istnieje - nowa fikstura wymaga nowej nazwy')
    przed = oryginaly()
    if przed['target'] != 'NIEZMIENIONY' or przed['sentinel'] != 'NIEZMIENIONY':
        raise SystemExit(f'oryginaly kvm1 zmienione przed przygotowaniem: {przed} - STOP')
    d.mkdir(parents=True)
    opis = {'fikstura': o.fikstura, 'oryginaly_przed': przed,
            'sentinel': nakladka(ORYG_SENTINEL, d / 'sentinel.qcow2')}
    if o.fikstura == 'ok':
        opis['target'] = nakladka(ORYG_TARGET, d / 'target.qcow2')
        opis['target_format'], opis['target_tylko_odczyt'] = 'qcow2', False
    else:
        raw = d / 'target.raw'
        run('cp', '--sparse=always', ORYG_TARGET, raw)
        os.chmod(raw, 0o644)
        opis['target_format'], opis['target_tylko_odczyt'] = 'raw', True
        env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
        esp = f'{raw}@@{ESP_LBA * 512}'
        if o.fikstura == 'stan-uszkodzony':          # obie kopie z blednym CRC (bajt w polu padding)
            for lba in (2046, 2047):
                s = stan_sektor(raw, lba)
                s[200] ^= 0x5A
                zapisz_sektor(raw, lba, s)
        elif o.fikstura == 'stan-oczekujacy':        # poprawne CRC, slot B oczekujacy (stan nieobslugiwany w 8-R0)
            for lba in (2046, 2047):
                s = stan_sektor(raw, lba)
                if zlib.crc32(bytes(s[:508])) != int.from_bytes(s[508:], 'little'):
                    raise SystemExit('CRC32 rekordu stanu nie zgadza sie z zlib.crc32 - fikstura niemozliwa')
                s[8:16] = (int.from_bytes(s[8:16], 'little') + 1).to_bytes(8, 'little')
                s[17], s[18], s[19] = 1, 2, 0             # oczekujacy=B, stan=OCZEKUJACY(2), proby=0 (maks bez zmian)
                s[36:40] = (int.from_bytes(s[24:28], 'little') + 1).to_bytes(4, 'little')   # oczekujaca_major > potw.
                s[80:112] = bytes.fromhex('75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9')  # sha B
                s[508:] = zlib.crc32(bytes(s[:508])).to_bytes(4, 'little')
                zapisz_sektor(raw, lba, s)
        elif o.fikstura == 'brak-jadra':
            subprocess.run(['mdel', '-i', esp, '::/boot/jadro_a.bin'], check=True, env=env)
        elif o.fikstura == 'jadro-uszkodzone':        # ten sam rozmiar, 1 bajt zmieniony w srodku pliku
            tmp = d / 'jadro_a.bin'
            subprocess.run(['mcopy', '-i', esp, '::/boot/jadro_a.bin', str(tmp)], check=True, env=env)
            b = bytearray(tmp.read_bytes())
            b[len(b) // 2] ^= 0x01
            tmp.write_bytes(b)
            subprocess.run(['mcopy', '-o', '-i', esp, str(tmp), '::/boot/jadro_a.bin'], check=True, env=env)
            opis['jadro_uszkodzone_sha256'] = sha(tmp)
            tmp.unlink()
        else:
            raise SystemExit('nieznana fikstura')
        os.chmod(raw, 0o444)
        opis['target_raw_sha256'] = sha(raw)
        for lba in (2046, 2047):
            opis[f'lba{lba}'] = stan_sektor(raw, lba)[:24].hex()
    opis['oryginaly_po'] = oryginaly()
    (d / 'fikstura.json').write_text(json.dumps(opis, indent=1, ensure_ascii=False) + '\n')
    print(json.dumps({k: v for k, v in opis.items() if k not in ('sentinel', 'target')}, indent=1, ensure_ascii=False))
    return 0


# ---------------------------------------------------------------------------------------------- sesja QEMU
def bloki(qmp):
    odp = qmp.polecenie('query-blockstats').get('return', [])
    return {x.get('device'): {'wr_operations': x['stats']['wr_operations'], 'wr_bytes': x['stats']['wr_bytes'],
                              'rd_operations': x['stats']['rd_operations'], 'flush_operations': x['stats']['flush_operations']}
            for x in odp if x.get('device') in ('target', 'sentinel', 'nosnik')}


def stan_cpu(qmp):
    r = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
    pole = lambda n: int(m[1], 16) if (m := re.search(n + r'=([0-9a-fA-F]+)', r)) else None  # noqa: E731
    cr0, cr4, efer = pole('CR0'), pole('CR4'), pole('EFER')
    if None in (cr0, cr4, efer):
        return {'surowe': r[-600:]}
    return {'CR0': hex(cr0), 'CR4': hex(cr4), 'EFER': hex(efer), 'WP': bool(cr0 >> 16 & 1), 'SMEP': bool(cr4 >> 20 & 1),
            'SMAP': bool(cr4 >> 21 & 1), 'UMIP': bool(cr4 >> 11 & 1), 'PCIDE': bool(cr4 >> 17 & 1), 'NXE': bool(efer >> 11 & 1)}


def audyt_globalny(qmp, com1, kat):
    out = run('x86_64-linux-gnu-readelf', '-lW', JADRO_ELF)
    seg = []
    for nr, l in enumerate(x for x in out.splitlines() if x.strip().startswith('LOAD')):
        p = l.split()
        va, memsz, flg = int(p[2], 16), int(p[5], 16), ''.join(p[6:-1])
        seg.append((f'seg{nr}[{flg}]', va, (va + memsz + 0xFFF) & ~0xFFF))
    log = com1.read_bytes().decode('latin-1')
    bazy = re.findall(r'baza fizyczna obrazu=0x([0-9A-Fa-f]+)', log)
    baza = int(bazy[-1], 16) if bazy else seg[0][1]
    stan = {}
    for zn, c in re.findall(r'przestrzen procesu (zniszczona )?CR3=0x([0-9A-F]+)', log):
        stan.pop(int(c, 16), None)
        stan[int(c, 16)] = not zn
    m = re.search(r'baza-cr3=0x([0-9A-Fa-f]+)', log)
    baza_cr3 = int(m[1], 16) if m else audyt_tablic.rejestry(qmp)['cr3'] & audyt_tablic.MASKA_ADRESU
    cr3s = [baza_cr3] + [c for c in stan if stan[c] and c != baza_cr3]
    try:
        tekst, pod = audyt_tablic.audytuj_globalnie(qmp, cr3s, baza, seg)
    except Exception as e:  # noqa: BLE001
        tekst, pod = f'BLAD AUDYTU GLOBALNEGO: {e}', None
    (kat / 'audyt-global-pulpit.txt').write_text(tekst + '\nprzestrzenie: ' + ', '.join(hex(c) for c in cr3s) + '\n')
    return pod if pod else {'blad': tekst.splitlines()[0] if tekst else 'brak'}


def polecenie_qemu(kat, d, opis):
    t = d / ('target.qcow2' if opis['target_format'] == 'qcow2' else 'target.raw')
    ro = ',readonly=on' if opis['target_tylko_odczyt'] else ''
    zmienne = kat / 'OVMF_VARS_4M.prywatna.fd'
    shutil.copyfile(U.ZMIENNE, zmienne)
    return ['qemu-system-x86_64', '-machine', 'pc,hpet=on', '-cpu', 'max', '-accel', 'kvm', '-m', '2G', '-smp', '1',
            '-vga', 'std', '-global', 'VGA.vgamem_mb=64', '-audiodev', 'none,id=snd', '-device', 'intel-hda',
            '-device', 'hda-output,audiodev=snd', '-netdev', 'user,id=n1,restrict=on', '-device', 'e1000,netdev=n1',
            '-drive', f'if=pflash,format=raw,unit=0,readonly=on,file={U.KOD}',
            '-drive', f'if=pflash,format=raw,unit=1,file={zmienne}',
            '-drive', f'if=none,id=sentinel,format=qcow2,file={d / "sentinel.qcow2"}',
            '-device', 'virtio-blk-pci,drive=sentinel,disable-legacy=on,bootindex=3',
            '-drive', f'if=none,id=target,format={opis["target_format"]},file={t}{ro}',
            '-device', 'virtio-blk-pci,drive=target,disable-legacy=on,bootindex=2',
            '-drive', f'if=none,id=nosnik,format=raw,readonly=on,file={NOSNIK}',
            '-device', 'virtio-blk-pci,drive=nosnik,disable-legacy=on,bootindex=1', '-boot', 'strict=on',
            '-serial', f'file:{kat / "com1.log"}', '-qmp', f'unix:{kat / "qmp.sock"},server=on,wait=off',
            '-display', 'none']


def czekaj(com1, proc, sukces, porazki, limit):
    koniec = time.monotonic() + limit
    while time.monotonic() < koniec:
        t = com1.read_bytes().decode('latin-1') if com1.exists() else ''
        # 'BdsDxe:' przed BRB = firmware laduje sam BRB (oczekiwane); PO wejsciu BRB = powrot do firmware/inny rozruch
        po_brb = t.split('[BRB] etap 1: wejscie UEFI', 1)[1] if '[BRB] etap 1: wejscie UEFI' in t else ''
        for p in porazki:
            if (p == FIRMWARE_PO_BRB and 'BdsDxe:' in po_brb) or (p != FIRMWARE_PO_BRB and p in t):
                return 'ODMOWA:' + p, t
        if sukces and sukces in t:
            return 'SUKCES', t
        if proc.poll() is not None:
            return f'QEMU-ZAKONCZONY:{proc.returncode}', t
        time.sleep(0.1)
    return 'TIMEOUT', com1.read_bytes().decode('latin-1') if com1.exists() else ''


def uruchom(o):
    d, kat = DYSKI / o.dysk, SESJE / o.sesja
    opis = json.loads((d / 'fikstura.json').read_text())
    if kat.exists():
        raise SystemExit(f'{kat} istnieje - nowa sesja wymaga nowej nazwy')
    mem = int(re.search(r'MemAvailable:\s+(\d+)', Path('/proc/meminfo').read_text())[1]) * 1024
    if mem < 4 << 30:
        print(f'SESJA: BLOCKED - MemAvailable {mem >> 20} MiB < 4096 MiB (KVM niedozwolone)')
        return 4
    if sha(NOSNIK) != SHA_NOSNIK:
        raise SystemExit('nosnik 8-R0 ma inny SHA niz zarejestrowany - STOP')
    efi = subprocess.run(['mcopy', '-i', str(NOSNIK), '::/EFI/BOOT/BOOTX64.EFI', '-'], capture_output=True,
                         env=dict(os.environ, MTOOLS_SKIP_CHECK='1'), check=True).stdout
    if hashlib.sha256(efi).hexdigest() != sha(R / '.brb-build/8r0/uefi/brb-x64-8r0.efi'):
        raise SystemExit('BOOTX64.EFI na nosniku != biezacy brb-x64-8r0.efi - STOP (nieaktualny nosnik)')
    kat.mkdir(parents=True)
    w = {'sesja': o.sesja, 'dysk': o.dysk, 'fikstura': opis['fikstura'], 'mem_available_mib': mem >> 20,
         'oryginaly_przed': oryginaly(), 'nosnik_sha256': SHA_NOSNIK,
         'brb_8r0_sha256': sha(R / '.brb-build/8r0/uefi/brb-x64-8r0.efi')}
    if w['oryginaly_przed']['target'] != 'NIEZMIENIONY' or w['oryginaly_przed']['sentinel'] != 'NIEZMIENIONY':
        raise SystemExit('oryginaly kvm1 zmienione - STOP')
    if opis['target_format'] == 'raw' and sha(d / 'target.raw') != opis['target_raw_sha256']:
        raise SystemExit('kopia fikstury zmieniona od przygotowania - STOP')
    pol = polecenie_qemu(kat, d, opis)
    (kat / 'polecenie.json').write_text(json.dumps(pol, indent=1) + '\n')
    com1 = kat / 'com1.log'
    zapis = lambda: (kat / 'sesja.json').write_text(json.dumps(w, indent=1, ensure_ascii=False) + '\n')  # noqa: E731
    with WylacznoscQemu(60):
        with open(kat / 'qemu.log', 'w') as ql:
            proc = subprocess.Popen(pol, stdout=ql, stderr=subprocess.STDOUT)
        qmp = None
        try:
            qmp = U.Qmp(kat / 'qmp.sock', limit=30)
            w['query-kvm'] = qmp.polecenie('query-kvm').get('return')
            if not (w['query-kvm'] or {}).get('enabled') or not w['query-kvm'].get('present'):
                w['wynik'] = 'BLOCKED: KVM nieaktywne - bez powrotu do TCG'
                return 4
            w['bloki_start'] = bloki(qmp)
            # (b) przekazanie: zatrzymanie maszyny przy ostatnim etapie BRB
            stan, log = czekaj(com1, proc, '[BRB] etap 4C:', ODMOWY, 300)
            w['brb'] = [l.strip() for l in log.splitlines() if '[BRB] 8R0:' in l]
            if stan != 'SUKCES':
                time.sleep(1.5)
                qmp.polecenie('stop')
                w['bloki_odmowa'] = bloki(qmp)
                qmp.polecenie('screendump', filename=str((kat / 'ekran-odmowa.png').resolve()), format='png')
                log = com1.read_bytes().decode('latin-1')
                w['brb'] = [l.strip() for l in log.splitlines() if '[BRB] 8R0:' in l or '[BRB] blad' in l]
                w['przed_przekazaniem'] = stan
                w['jadro_uruchomione'] = '[WEJSCIE64]' in log or 'System operacyjny' in log
                w['wynik'] = 'ODMOWA BRB' if stan.startswith('ODMOWA:[BRB]') else stan
                return 0 if stan.startswith(('ODMOWA:[BRB] 8R0: ODMOWA', 'ODMOWA:[BRB] blad pliku')) else 1
            qmp.polecenie('stop')
            w['bloki_przekazanie'] = bloki(qmp)
            qmp.polecenie('cont')
            # (c) jadro natywne do pulpitu
            stan, log = czekaj(com1, proc, 'System operacyjny gotowy!', PORAZKI_JADRA + ['[BRB] 8R0: ODMOWA', FIRMWARE_PO_BRB], 900)
            if stan == 'SUKCES':
                stan2, log = czekaj(com1, proc, '[SYSTEM] Pulpit gotowy', PORAZKI_JADRA, 300)
                stan = 'SUKCES' if stan2 == 'SUKCES' else 'SYSTEM-GOTOWY-BEZ-PULPITU:' + stan2
            w['rozruch'] = stan
            w['brb'] = [l.strip() for l in log.splitlines() if '[BRB] 8R0:' in l]
            w['brb_4c'] = [l.strip()[:300] for l in log.splitlines() if '[BRB] 4C' in l or '[BRB] etap 4C' in l][:12]
            w['obraz_na_acpi_nvs'] = 'OBRAZ_NA_ACPI_NVS' in log
            w['nvs'] = [l.strip()[:240] for l in log.splitlines() if 'NVS' in l][:16]
            w['bsp_gpt'] = [l.strip() for l in log.splitlines() if '[BSP]' in l][:6]
            w['rozruch_jadra'] = [l.strip() for l in log.splitlines() if '[ROZRUCH]' in l]
            w['linia_jadra'] = [l.strip()[:300] for l in log.splitlines() if 'bursztyn.installed' in l][:4]
            w['timeouty_virtio'] = [l.strip() for l in log.splitlines() if '[VIRTIO-BLK] TIMEOUT' in l]
            w['tryb_instalatora'] = '[INSTALL] Installer mode ready' in log
            if stan != 'SUKCES':
                qmp.polecenie('screendump', filename=str((kat / 'ekran-blad.png').resolve()), format='png')
                w['wynik'] = 'ROZRUCH NIEUDANY: ' + stan
                return 1
            time.sleep(5)
            w['stan_cpu'] = stan_cpu(qmp)
            w['bloki_pulpit'] = bloki(qmp)
            qmp.polecenie('screendump', filename=str((kat / 'pulpit.png').resolve()), format='png')
            qmp.polecenie('stop')
            qmp.s.settimeout(180)
            w['audyt_globalny'] = audyt_globalny(qmp, com1, kat)
            qmp.s.settimeout(10)
            qmp.polecenie('cont')
            w['wynik'] = 'PULPIT'
            zapis()
            # zwolnienie gniazda dla klienta 'qmp' (interakcja GUI), oczekiwanie na zakonczenie
            qmp.s.close()
            qmp = None
            (kat / 'qmp-gniazdo').write_text(str((kat / 'qmp.sock').resolve()))
            print(f'SESJA GOTOWA: {kat / "qmp.sock"}', flush=True)
            koniec = time.monotonic() + o.limit
            while proc.poll() is None and time.monotonic() < koniec:
                time.sleep(0.5)
            w['zakonczenie'] = 'QEMU zakonczony' if proc.poll() is not None else 'LIMIT'
            return 0
        finally:
            if qmp is not None:
                try:
                    qmp.polecenie('quit')
                except Exception:  # noqa: BLE001
                    pass
            try:
                proc.wait(timeout=20)
            except subprocess.TimeoutExpired:
                proc.terminate()
                try:
                    proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
            k = kat / 'bloki-koniec.json'
            if k.exists():
                w['bloki_koniec'] = json.loads(k.read_text())
            w['oryginaly_po'] = oryginaly()
            w['nosnik_po'] = 'NIEZMIENIONY' if sha(NOSNIK) == SHA_NOSNIK else 'ZMIENIONY'
            if opis['target_format'] == 'raw':
                w['kopia_fikstury_po'] = 'NIEZMIENIONA' if sha(d / 'target.raw') == opis['target_raw_sha256'] else 'ZMIENIONA'
            w['sentinel_nakladka_mapa'] = [x for x in json.loads(run('qemu-img', 'map', '--output=json', d / 'sentinel.qcow2'))
                                           if x.get('depth') == 0 and x.get('data')]
            if opis['target_format'] == 'qcow2':
                mapa = json.loads(run('qemu-img', 'map', '--output=json', d / 'target.qcow2'))
                w['target_nakladka_zakresy_zapisane'] = [(x['start'], x['length']) for x in mapa if x.get('depth') == 0 and x.get('data')]
                w['target_nakladka_check'] = run('qemu-img', 'check', d / 'target.qcow2').strip().splitlines()[-1:]
            zapis()
            print(json.dumps({k: w.get(k) for k in ('wynik', 'przed_przekazaniem', 'rozruch', 'brb', 'bloki_przekazanie',
                                                    'bloki_odmowa', 'stan_cpu', 'oryginaly_po', 'nosnik_po')},
                             indent=1, ensure_ascii=False), flush=True)


def qmp_klient(o):
    sys.path.insert(0, str(R / 'narzedzia' / 'instalator'))
    import qemu_install as Q
    kat = SESJE / o.sesja
    q = Q.Qmp(Path((kat / 'qmp-gniazdo').read_text().strip()), kernel=JADRO_ELF)
    # Rozruch natywny BRB: obraz zlinkowany pod VA 0x100000 lezy fizycznie pod 'baza fizyczna obrazu' (ciagly);
    # obserwatory qemu_install czytaja PAMIEC FIZYCZNA (xp) - przesuniecie VA->PA (przy GRUB VA == PA).
    bazy = re.findall(r'baza fizyczna obrazu=0x([0-9A-Fa-f]+)', (kat / 'com1.log').read_bytes().decode('latin-1'))
    przes = int(bazy[-1], 16) - 0x100000 if bazy else 0
    q.tick_address += przes
    symbol = q.symbol
    q.symbol = lambda n: symbol(n) + przes
    p, a = o.polecenie, o.argumenty
    if p == 'ekran':
        q.screenshot(kat / a[0])
    elif p == 'klik':
        q.click(int(a[0]), int(a[1]))
    elif p == 'dwuklik':   # drugie nacisniecie w tym samym miejscu (bez ruchu), potwierdzane przez jadro
        q.click(int(a[0]), int(a[1]), settle=False)
        adres = q.symbol('zaktualizuj_mysze_wspolne(long, long, unsigned char, char const*)::poprzednie_przyciski_gui')
        def przyciski():
            return int(re.search(r':\s*0x([0-9a-fA-F]+)', q.hmp(f'xp /1bx 0x{adres:x}'))[1], 16)
        for stan in (1, 0):
            q.hmp(f'mouse_button {stan}')
            koniec = time.monotonic() + 30
            while bool(przyciski() & 1) != bool(stan):
                if time.monotonic() > koniec:
                    raise TimeoutError('potwierdzenie przycisku')
                time.sleep(0.02)
        q.settle()
    elif p == 'klawisz':
        for x in a:
            q.key(x)
    elif p == 'tekst':
        for c in ' '.join(a):
            q.key({' ': 'spc', '.': 'dot', '-': 'minus', '/': 'slash', '_': 'shift-minus', ':': 'shift-semicolon'}.get(
                c, ('shift-' + c.lower()) if c.isupper() else c))
    elif p in ('bloki', 'zakoncz'):
        b = {x.get('device'): {'wr_operations': x['stats']['wr_operations'], 'wr_bytes': x['stats']['wr_bytes'],
                               'flush_operations': x['stats']['flush_operations']}
             for x in q.call('query-blockstats') if x.get('device') in ('target', 'sentinel', 'nosnik')}
        print(json.dumps(b))
        if p == 'zakoncz':
            (kat / 'bloki-koniec.json').write_text(json.dumps(b, indent=1) + '\n')
            q.call('quit')
    elif p == 'rejestry':
        print(q.hmp('info registers'))
    else:
        raise SystemExit('nieznane polecenie')
    print('OK', p, *a)


def czytaj(o):
    d = DYSKI / o.dysk
    raw = d / 'odczyt-hosta.raw'
    if raw.exists():
        raw.unlink()
    run('qemu-img', 'convert', '-O', 'raw', d / 'target.qcow2', raw)
    os.chmod(raw, 0o444)
    r = subprocess.run([str(R / '.brb-build/8r0/czytaj-psf-8r0'), str(raw), str(BSP_LBA), str(BSP_LICZBA), o.sciezka],
                       capture_output=True, text=True, env=dict(os.environ, ASAN_OPTIONS='detect_leaks=0'))
    print(r.stdout, r.stderr, f'rc={r.returncode}')
    raw.unlink()
    return r.returncode


def main():
    a = argparse.ArgumentParser()
    s = a.add_subparsers(dest='tryb', required=True)
    p = s.add_parser('przygotuj')
    p.add_argument('--dysk', required=True)
    p.add_argument('--fikstura', required=True,
                   choices=['ok', 'stan-uszkodzony', 'stan-oczekujacy', 'brak-jadra', 'jadro-uszkodzone'])
    u = s.add_parser('uruchom')
    u.add_argument('--sesja', required=True)
    u.add_argument('--dysk', required=True)
    u.add_argument('--limit', type=float, default=1800)
    c = s.add_parser('qmp')
    c.add_argument('--sesja', required=True)
    c.add_argument('polecenie')
    c.add_argument('argumenty', nargs='*')
    r = s.add_parser('czytaj')
    r.add_argument('--dysk', required=True)
    r.add_argument('--sciezka', required=True)
    o = a.parse_args()
    for n in (getattr(o, 'dysk', None), getattr(o, 'sesja', None)):
        if n is not None and not re.fullmatch(r'[a-z0-9-]+', n):
            raise SystemExit('niedozwolona nazwa')
    return {'przygotuj': przygotuj, 'uruchom': uruchom, 'qmp': qmp_klient, 'czytaj': czytaj}[o.tryb](o)


if __name__ == '__main__':
    sys.exit(main())
