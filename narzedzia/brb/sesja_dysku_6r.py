#!/usr/bin/env python3
"""Faza 6-R: jedna sesja rozruchu ZAINSTALOWANEGO jednorazowego dysku (bez ISO) do weryfikacji GUI przez QMP.

Uzywa bez zmian gosc()/stan_cpu() z instalacja_brb6r.py (ta sama linia QEMU, ten sam backend --akcel, kontrola
query-kvm) oraz katalogu dowiazan symboli <przebieg>/korzen-symboli utworzonego przez instalacja_brb6r.py.

  uruchom: rozruch dysku przebiegu, oczekiwanie na pulpit, zapis dowodow (stan CPU, zrzut), zwolnienie polaczenia QMP
           (gniazdo przyjmuje wtedy klienta 'qmp'), czekanie na zakonczenie QEMU albo --limit; na koniec kontrola
           SHA dysku kontrolnego. Jedno QEMU (blokada_qemu).
  qmp:     klient sterujacy dzialajaca sesja: ekran PLIK | klik X Y | klawisz K | tekst NAPIS | rejestry | zakoncz
Uzycie: sesja_dysku_6r.py uruchom --przebieg P --nazwa N [--akcel kvm] [--bez-s3] [--limit S]
        sesja_dysku_6r.py qmp --przebieg P --nazwa N POLECENIE [ARG...]
"""
import argparse
import json
import sys
import time
from pathlib import Path

R = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(R / 'narzedzia' / 'instalator'))
sys.path.insert(0, str(R / 'narzedzia' / 'brb'))
from blokada_qemu import WylacznoscQemu  # noqa: E402
import qemu_install as Q  # noqa: E402
import instalacja_brb6r as I  # noqa: E402


def katalogi(o):
    d = R / '.brb-build' / '6r' / 'instalacja' / o.przebieg
    k = d / 'korzen-symboli'
    if not (d / 'wynik.json').is_file() or not k.is_dir():
        raise SystemExit(f'sesja_dysku_6r: brak przebiegu {d} albo korzen-symboli')
    Q.ROOT = k
    return d, k


def uruchom(o):
    d, k = katalogi(o)
    wynik_inst = json.loads((d / 'wynik.json').read_text())
    if not wynik_inst.get('complete_verified'):
        raise SystemExit('sesja_dysku_6r: instalacja przebiegu nie ma COMPLETE verified')
    target, sentinel = d / 'target.img', d / 'sentinel.img'
    sentinel_hash = wynik_inst['sentinel_sha256']
    kat = d / o.nazwa
    if kat.exists():
        raise SystemExit(f'sesja_dysku_6r: {kat} istnieje - nowa sesja wymaga nowej nazwy')
    wynik = {'nazwa': o.nazwa, 'akcel': o.akcel, 's3': not o.bez_s3, 'iso': None}
    with WylacznoscQemu(60):
        g = I.gosc(kat, target, sentinel, None, s3=not o.bez_s3, akcel=o.akcel)
        try:
            wynik['kvm'] = g.kvm
            stan, log = I.czekaj_wynik(g, 'System operacyjny gotowy!',
                                       ['OBRAZ_NA_ACPI_NVS', 'KRYTYCZNY BLAD', '[KERNEL-PANIC]', '[PF]'], 900)
            if stan == 'SUKCES':
                stan2, log = I.czekaj_wynik(g, '[SYSTEM] Pulpit gotowy', ['[KERNEL-PANIC]', '[PF]'], 300)
                stan = 'SUKCES' if stan2 == 'SUKCES' else 'SYSTEM-GOTOWY-BEZ-PULPITU:' + stan2
            wynik['rozruch'] = stan
            wynik['bsp_gpt'] = '[BSP] Wybrano kompletny wolumin GPT' in log
            wynik['bez_trybu_instalatora'] = '[INSTALL] Installer mode ready' not in log
            wynik['timeouty_virtio'] = [l.strip() for l in log.splitlines() if '[VIRTIO-BLK] TIMEOUT' in l]
            wynik['stan_cpu'] = I.stan_cpu(g)
            time.sleep(3)
            g.q.screenshot(kat / 'pulpit.png')
            (kat / 'sesja.json').write_text(json.dumps(wynik, indent=2, ensure_ascii=False) + '\n')
            if stan != 'SUKCES':
                print('SESJA: rozruch nieudany: ' + stan, flush=True)
                return 1
            (kat / 'qmp-gniazdo').write_text(str(g.qmp_path))
            g.q.f.close()      # makefile trzyma wlasny deskryptor - bez tego QEMU nie widzi rozlaczenia
            g.q.sock.close()   # zwolnienie gniazda dla klienta 'qmp'
            print(f'SESJA GOTOWA: {g.qmp_path}', flush=True)
            koniec = time.monotonic() + o.limit
            while g.proc.poll() is None and time.monotonic() < koniec:
                time.sleep(0.5)
            wynik['zakonczenie'] = 'QEMU zakonczony' if g.proc.poll() is not None else 'LIMIT'
        finally:
            if g.proc.poll() is None:
                g.proc.terminate()
                g.proc.wait(timeout=30)
            I.zamknij(g)
    wynik['sentinel'] = 'NIEZMIENIONY' if Q.sha(sentinel) == sentinel_hash else 'ZMIENIONY'
    (kat / 'sesja.json').write_text(json.dumps(wynik, indent=2, ensure_ascii=False) + '\n')
    print(json.dumps(wynik, indent=2, ensure_ascii=False), flush=True)
    return 0 if wynik['sentinel'] == 'NIEZMIENIONY' else 3


def qmp(o):
    d, k = katalogi(o)
    kat = d / o.nazwa
    q = Q.Qmp(Path((kat / 'qmp-gniazdo').read_text().strip()), kernel=k / 'system_operacyjny.bin')
    p, a = o.polecenie, o.argumenty
    if p == 'ekran':
        q.screenshot(kat / a[0])
    elif p == 'klik':
        q.click(int(a[0]), int(a[1]))
    elif p == 'klawisz':
        for x in a:
            q.key(x)
    elif p == 'tekst':
        for c in ' '.join(a):
            q.key({' ': 'spc', '.': 'dot', '-': 'minus', '/': 'slash', '_': 'shift-minus'}.get(
                c, ('shift-' + c.lower()) if c.isupper() else c))
    elif p == 'rejestry':
        print(q.hmp('info registers'))
    elif p == 'zakoncz':
        q.call('quit')
    else:
        raise SystemExit('nieznane polecenie')
    print('OK', p, *a)


def main():
    a = argparse.ArgumentParser()
    s = a.add_subparsers(dest='tryb', required=True)
    u = s.add_parser('uruchom')
    u.add_argument('--przebieg', required=True)
    u.add_argument('--nazwa', required=True)
    u.add_argument('--akcel', choices=['tcg', 'kvm'], default='tcg')
    u.add_argument('--bez-s3', action='store_true')
    u.add_argument('--limit', type=float, default=1800)
    c = s.add_parser('qmp')
    c.add_argument('--przebieg', required=True)
    c.add_argument('--nazwa', required=True)
    c.add_argument('polecenie')
    c.add_argument('argumenty', nargs='*')
    o = a.parse_args()
    return uruchom(o) if o.tryb == 'uruchom' else qmp(o)


if __name__ == '__main__':
    sys.exit(main())
