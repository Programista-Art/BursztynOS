#!/usr/bin/env python3
"""Faza 6-S.4: JEDNA ograniczona sesja KVM - natywny test cyklu zycia SHM i sprzatania procesu (jadro diagnostyczne).

Zasady (autoryzacja 6-S.4):
  - KVM jawnie (-accel kvm jako jedyny akcelerator) + query-kvm enabled i present; brak powrotu do TCG;
  - MemAvailable >= 4096 MiB przed startem QEMU; jedno QEMU naraz (blokada_qemu.WylacznoscQemu);
  - S3 wlaczone (brak disable_s3); ochrony CPU bez zmian (-cpu max; jadro samo wlacza WP/NXE/SMEP/SMAP);
  - artefakty jednorazowe: ISO Live z jadrem diagnostycznym w .brb-build/6s4/iso (naped optyczny tylko do odczytu),
    prywatna kopia OVMF VARS w katalogu sesji; zadnych dyskow instalacji (zaakceptowane obrazy nie sa dolaczane);
  - katalog sesji musi byc nowy (brak drugiej sesji pod ta sama nazwa).
Weryfikacja: znaczniki [6S4-KVM] jadra diagnostycznego, stan CPU (QMP info registers), porownanie segmentow tylko do
odczytu obrazu jadra w RAM z ELF (pmemsave), globalny audyt W+X i aliasow zapisywalnych (audyt_tablic), zrzut ekranu.
Uzycie: sesja_6s4.py --sesja NAZWA [--limit-rozruchu 600] [--limit-testu 400]
       [--iso ISO --elf ELF --stripped JADRO --manifest JSON]   (Faza 6-S.4-R; domyslnie artefakty kvm-1)
Faza 6-S.4-R: zapis szczytowego RSS QEMU (VmHWM z /proc/PID/status tuz przed zakonczeniem).
"""
import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

R = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(R / 'narzedzia' / 'brb'))
from blokada_qemu import WylacznoscQemu  # noqa: E402
import uruchom_ovmf as U  # noqa: E402
import audyt_tablic  # noqa: E402
from skrot_zasobooszczedny import sha256_pliku  # noqa: E402

K = R / '.brb-build/6s4'
ISO = K / 'iso/BursztynOS-BRB-6s4-diag.iso'
ELF = K / 'diag-src/system_operacyjny.bin'          # symbole jadra faktycznie uruchamianego (wariant diagnostyczny)
STRIPPED = K / 'iso/jadro-diag.stripped'
SESJE = K / 'sesje'
PORAZKI = ['KERNEL-PANIC', 'KRYTYCZNY BLAD', '[BRB-WYJATEK]', '[WEJSCIE64] KRYTYCZNY', 'OBRAZ_NA_ACPI_NVS',
           'Jadro nie zostalo uruchomione']


def sha(p):
    return sha256_pliku(p)[0]


def run(*a):
    return subprocess.run([str(x) for x in a], capture_output=True, text=True, check=True).stdout


def stan_cpu(qmp):
    r = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
    pole = lambda n: int(m[1], 16) if (m := re.search(n + r'=([0-9a-fA-F]+)', r)) else None  # noqa: E731
    cr0, cr4, efer = pole('CR0'), pole('CR4'), pole('EFER')
    if None in (cr0, cr4, efer):
        return {'surowe': r[-600:]}
    return {'CR0': hex(cr0), 'CR4': hex(cr4), 'EFER': hex(efer), 'WP': bool(cr0 >> 16 & 1), 'SMEP': bool(cr4 >> 20 & 1),
            'SMAP': bool(cr4 >> 21 & 1), 'UMIP': bool(cr4 >> 11 & 1), 'PCIDE': bool(cr4 >> 17 & 1), 'NXE': bool(efer >> 11 & 1)}


def segmenty():
    seg = []
    for nr, l in enumerate(x for x in run('x86_64-linux-gnu-readelf', '-lW', ELF).splitlines() if x.strip().startswith('LOAD')):
        p = l.split()
        seg.append({'nr': nr, 'off': int(p[1], 16), 'va': int(p[2], 16), 'filesz': int(p[4], 16), 'memsz': int(p[5], 16),
                    'flg': ''.join(p[6:-1])})
    return seg


def baza_fizyczna(log, seg):
    bazy = re.findall(r'baza fizyczna obrazu=0x([0-9A-Fa-f]+)', log)
    return int(bazy[-1], 16) if bazy else seg[0]['va']


def porownaj_ram(qmp, kat, log):
    """Segmenty bez W: bajty w RAM goscia == ELF (dokladnie to jadro, ktore zbudowano)."""
    seg, dane = segmenty(), ELF.read_bytes()
    baza = baza_fizyczna(log, seg)
    wynik = []
    for s in seg:
        if 'W' in s['flg']:
            wynik.append({'segment': s['flg'], 'va': hex(s['va']), 'pominiety': 'zapisywalny'})
            continue
        pa = baza + (s['va'] - seg[0]['va'])
        plik = (kat / f'ram-{s["va"]:x}.bin').resolve()
        qmp.polecenie('pmemsave', val=pa, size=s['filesz'], filename=str(plik))
        for _ in range(50):
            if plik.exists() and plik.stat().st_size == s['filesz']:
                break
            time.sleep(0.1)
        ram, ref = plik.read_bytes(), dane[s['off']:s['off'] + s['filesz']]
        wynik.append({'segment': s['flg'], 'va': hex(s['va']), 'pa': hex(pa), 'rozmiar': s['filesz'],
                      'sha256_ram': hashlib.sha256(ram).hexdigest(), 'sha256_elf': hashlib.sha256(ref).hexdigest(),
                      'identyczne': ram == ref})
        plik.unlink()
    return {'baza_fizyczna': hex(baza), 'segmenty': wynik,
            'wszystkie_identyczne': all(x.get('identyczne', True) for x in wynik)}


def audyt_globalny(qmp, kat, log):
    seg = [(f'seg{s["nr"]}[{s["flg"]}]', s['va'], (s['va'] + s['memsz'] + 0xFFF) & ~0xFFF) for s in segmenty()]
    baza = baza_fizyczna(log, segmenty())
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
    (kat / 'audyt-global.txt').write_text(tekst + '\nprzestrzenie: ' + ', '.join(hex(c) for c in cr3s) + '\n')
    return {'przestrzenie': len(cr3s), 'podsumowanie': pod} if pod else {'blad': tekst.splitlines()[0] if tekst else 'brak'}


def czekaj(com1, proc, sukces, limit):
    koniec = time.monotonic() + limit
    while time.monotonic() < koniec:
        t = com1.read_bytes().decode('latin-1') if com1.exists() else ''
        for p in PORAZKI:
            if p in t:
                return 'PORAZKA:' + p, t
        if sukces in t:
            return 'SUKCES', t
        if proc.poll() is not None:
            return f'QEMU-ZAKONCZONY:{proc.returncode}', t
        time.sleep(0.2)
    return 'TIMEOUT', com1.read_bytes().decode('latin-1') if com1.exists() else ''


def main():
    global ISO, ELF, STRIPPED
    a = argparse.ArgumentParser()
    a.add_argument('--sesja', required=True)
    a.add_argument('--limit-rozruchu', type=int, default=600)
    a.add_argument('--limit-testu', type=int, default=400)
    a.add_argument('--iso', default=str(ISO))
    a.add_argument('--elf', default=str(ELF))
    a.add_argument('--stripped', default=str(STRIPPED))
    a.add_argument('--manifest', default=str(K / 'iso/iso-brb6-manifest.json'))
    o = a.parse_args()
    ISO, ELF, STRIPPED = Path(o.iso).resolve(), Path(o.elf).resolve(), Path(o.stripped).resolve()
    if not re.fullmatch(r'[A-Za-z0-9_-]+', o.sesja):
        raise SystemExit('niedozwolona nazwa sesji')
    kat = SESJE / o.sesja
    if kat.exists():
        raise SystemExit(f'{kat} istnieje - jedna sesja, bez powtorzen pod ta sama nazwa')
    mem = int(re.search(r'MemAvailable:\s+(\d+)', Path('/proc/meminfo').read_text())[1]) >> 10
    if mem < 4096:
        print(f'SESJA: BLOCKED - MemAvailable {mem} MiB < 4096 MiB')
        return 4
    kat.mkdir(parents=True)
    w = {'sesja': o.sesja, 'mem_available_mib_przed': mem, 'iso_sha256': sha(ISO), 'elf_sha256': sha(ELF),
         'jadro_stripped_sha256': sha(STRIPPED)}
    manifest = json.loads(Path(o.manifest).read_text())
    w['iso_manifest'] = {k: manifest[k] for k in manifest if 'sha' in k.lower() or k in ('jadro', 'iso')}
    zmienne = kat / 'OVMF_VARS_4M.prywatna.fd'
    shutil.copyfile(U.ZMIENNE, zmienne)
    com1, sock = kat / 'com1.log', kat / 'qmp.sock'
    pol = ['qemu-system-x86_64', '-machine', 'pc,hpet=on', '-cpu', 'max', '-accel', 'kvm', '-m', '2G', '-smp', '1',
           '-nodefaults', '-no-user-config', '-vga', 'std', '-global', 'VGA.vgamem_mb=64',
           '-audiodev', 'none,id=snd', '-device', 'intel-hda', '-device', 'hda-output,audiodev=snd',
           '-netdev', 'user,id=n1,restrict=on', '-device', 'e1000,netdev=n1',
           '-drive', f'if=pflash,format=raw,unit=0,readonly=on,file={U.KOD}',
           '-drive', f'if=pflash,format=raw,unit=1,file={zmienne}',
           '-drive', f'if=none,id=cd0,media=cdrom,readonly=on,format=raw,file={ISO}',
           '-device', 'ide-cd,drive=cd0,bootindex=1', '-boot', 'strict=on',
           '-serial', f'file:{com1}', '-qmp', f'unix:{sock},server=on,wait=off', '-display', 'none']
    (kat / 'polecenie.json').write_text(json.dumps(pol, indent=1) + '\n')
    zapis = lambda: (kat / 'sesja.json').write_text(json.dumps(w, indent=1, ensure_ascii=False) + '\n')  # noqa: E731
    t0 = time.monotonic()
    with WylacznoscQemu(60):
        with open(kat / 'qemu.log', 'w') as ql:
            proc = subprocess.Popen(pol, stdout=ql, stderr=subprocess.STDOUT)
        qmp = None
        try:
            qmp = U.Qmp(sock, limit=30)
            w['query-kvm'] = qmp.polecenie('query-kvm').get('return')
            if not (w['query-kvm'] or {}).get('enabled') or not w['query-kvm'].get('present'):
                w['wynik'] = 'BLOCKED: KVM nieaktywne - bez powrotu do TCG'
                return 4
            stan, log = czekaj(com1, proc, 'System operacyjny gotowy!', o.limit_rozruchu)
            w['rozruch'] = stan
            w['rozruch_s'] = round(time.monotonic() - t0, 1)
            if stan != 'SUKCES':
                qmp.polecenie('screendump', filename=str((kat / 'ekran-blad.png').resolve()), format='png')
                w['wynik'] = 'BLOCKED: rozruch ' + stan
                return 1
            w['stan_cpu_pulpit'] = stan_cpu(qmp)
            stan, log = czekaj(com1, proc, '[6S4-KVM] TESTY ZAKONCZONE', o.limit_testu)
            w['test'] = stan
            w['test_s'] = round(time.monotonic() - t0, 1)
            qmp.polecenie('screendump', filename=str((kat / 'ekran-koniec.png').resolve()), format='png')
            qmp.polecenie('stop')
            w['stan_cpu_koniec'] = stan_cpu(qmp)
            qmp.s.settimeout(240)
            w['jadro_w_ram'] = porownaj_ram(qmp, kat, log)
            w['audyt_globalny'] = audyt_globalny(qmp, kat, log)
            qmp.s.settimeout(10)
            linie = [l.strip() for l in log.splitlines() if '[6S4-KVM]' in l or '[6S4-R3]' in l]
            w['linie_6s4'] = linie
            w['bledy_6s4'] = [l for l in linie if '[6S4-KVM] BLAD' in l or 'BLAD' in l.split('[6S4-R3]')[-1][:20]]
            wyn = [l for l in linie if '[6S4-KVM] WYNIK' in l]
            w['wynik_jadra'] = wyn[-1] if wyn else None
            w['sprzatanie_terminalne'] = [l.strip() for l in log.splitlines() if '[SPRZATANIE] BLAD TERMINALNY' in l]
            w['kwarantanna'] = [l.strip()[:200] for l in log.splitlines() if 'KWARANTANNA' in l.upper()][:20]
            w['user_fault'] = [l.strip()[:200] for l in log.splitlines() if 'USER FAULT' in l or '[PF]' in l][:20]
            w['timeouty_virtio'] = [l.strip() for l in log.splitlines() if 'TIMEOUT' in l and 'VIRTIO' in l]
            w['przestrzenie_vmm'] = [l.strip()[:200] for l in log.splitlines() if '[VMM] przestrzen procesu' in l or '[VMM] po zniszczeniu' in l]
            ok = (stan == 'SUKCES' and w['wynik_jadra'] and 'WYNIK PASS' in w['wynik_jadra'] and not w['bledy_6s4']
                  and w['jadro_w_ram']['wszystkie_identyczne'] and not w['sprzatanie_terminalne'])
            w['wynik'] = 'PASS' if ok else ('PARTIAL' if stan == 'SUKCES' else 'BLOCKED: test ' + stan)
            return 0 if ok else 1
        finally:
            try:
                st = Path(f'/proc/{proc.pid}/status').read_text()
                w['qemu_vmhwm_kib'] = int(re.search(r'VmHWM:\s+(\d+)', st)[1])
                w['qemu_vmrss_kib_koniec'] = int(re.search(r'VmRSS:\s+(\d+)', st)[1])
            except Exception as e:  # noqa: BLE001
                w['qemu_vmhwm_kib'] = f'brak: {e}'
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
            w['qemu_kod'] = proc.returncode
            w['czas_s'] = round(time.monotonic() - t0, 1)
            w['iso_po'] = 'NIEZMIENIONE' if sha(ISO) == w['iso_sha256'] else 'ZMIENIONE'
            zapis()
            print(json.dumps({k: w.get(k) for k in ('wynik', 'query-kvm', 'rozruch', 'test', 'wynik_jadra', 'bledy_6s4', 'qemu_vmhwm_kib',
                                                    'stan_cpu_koniec', 'audyt_globalny', 'czas_s')},
                             indent=1, ensure_ascii=False)[:6000], flush=True)


if __name__ == '__main__':
    sys.exit(main())
