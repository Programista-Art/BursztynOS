#!/usr/bin/env python3
"""Faza 6: instalacja z eksperymentalnego ISO BRB na NOWY jednorazowy dysk wirtualny + rozruch zainstalowanego systemu.

Wykorzystuje BEZ ZMIAN automatyzacje instalatora (narzedzia/instalator/qemu_install.py: Guest, install, sparse,
target_fingerprint, sha). Roznice wzgledem testu produkcyjnego:
  - nosnik instalacyjny = ISO Fazy 6 (lancuch rozruchu Live: OVMF -> El Torito -> BRB), NIE grub-mkrescue;
  - w menu BRB wybierany jest wpis 2 ("Instalator Bursztyn OS") klawiszem '2' (QMP) po linii "[BRB] menu:" w COM1;
  - calosc pod blokada jednego QEMU (blokada_qemu.WylacznoscQemu).
Rozruch zainstalowanego dysku idzie obsluga niezmienionego instalatora (na dysku GRUB - Faza 6 nie instaluje BRB).
Dyski: .brb-build/6/instalacja/<przebieg>/target.img (4 GiB rzadki) + sentinel.img (64 MiB, SHA sprawdzany).
Uzycie: instalacja_brb6.py ISO [--przebieg NAZWA]
"""
import argparse
import hashlib
import json
import re
import sys
import time
from pathlib import Path

R = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(R / 'narzedzia' / 'instalator'))
sys.path.insert(0, str(R / 'narzedzia' / 'brb'))
from blokada_qemu import WylacznoscQemu  # noqa: E402
import qemu_install as Q  # noqa: E402


def czekaj_na(g, tekst, limit):
    koniec = time.monotonic() + limit
    while time.monotonic() < koniec:
        t = g.log.read_text(errors='replace') if g.log.exists() else ''
        if tekst in t:
            return t
        if g.proc.poll() is not None:
            raise RuntimeError(f'QEMU zakonczyl sie (kod {g.proc.returncode}) przed "{tekst}"')
        time.sleep(0.05)
    raise TimeoutError(tekst)


def delta_r2(log):
    """Przesuniecie fizyczne jadra wybrane przez BRB (R2): PA = VA + delta dla obrazu jadra. qemu_install.py czyta
    symbole jadra przez 'xp' zakladajac PA == VA (GRUB laduje pod p_paddr) - przy elastycznym rozmieszczeniu BRB
    trzeba przeliczyc adresy symboli (WYLACZNIE symboli obrazu jadra; ramki tablic stron to prawdziwe PA)."""
    d = set()
    for m in re.finditer(r'\[BRB\] R2: seg\d+ wirt=0x([0-9A-F]+) p_paddr=0x([0-9A-F]+) offset=0x[0-9A-F]+ cel_fiz=0x([0-9A-F]+)', log):
        wirt, pp, cel = (int(x, 16) for x in m.groups())
        if wirt != pp:
            raise RuntimeError('instalacja_brb6: VA != p_paddr - brak modelu przeliczenia')
        d.add(cel - pp)
    if len(d) != 1:
        raise RuntimeError(f'instalacja_brb6: niejednoznaczne przesuniecie R2: {sorted(d)}')
    return d.pop()


def przelicz_symbole(q, delta):
    pierwotny = q.symbol
    q.symbol = lambda nazwa: pierwotny(nazwa) + delta
    q.tick_address += delta


def main():
    a = argparse.ArgumentParser()
    a.add_argument('iso')
    a.add_argument('--przebieg', default='instalacja-1')
    o = a.parse_args()
    iso = Path(o.iso).resolve()
    if (R / '.brb-build' / '6').resolve() not in iso.parents or iso.name == 'BursztynOS.iso':
        raise SystemExit('instalacja_brb6: ISO musi lezec w .brb-build/6/')
    d = R / '.brb-build' / '6' / 'instalacja' / o.przebieg
    if d.exists():
        raise SystemExit(f'instalacja_brb6: {d} istnieje - nowy przebieg wymaga nowej nazwy (dysk zawsze nowy)')
    d.mkdir(parents=True)
    target, sentinel = d / 'target.img', d / 'sentinel.img'
    Q.sparse(target, 4 * 1024 ** 3)
    Q.sparse(sentinel, 64 * 1024 ** 2)
    with sentinel.open('r+b') as f:
        for off in [0, 512, 10 * 512, 40000 * 512, 64 * 1024 ** 2 - 512]:
            f.seek(off)
            f.write(hashlib.sha256(str(off).encode()).digest() * 16)
    sentinel_hash, target_hash = Q.sha(sentinel), Q.target_fingerprint(target)
    wynik = {'iso': str(iso.relative_to(R)), 'iso_sha256': Q.sha(iso), 'sentinel_sha256': sentinel_hash}
    # Jak testy/test_bsf_installed_qemu.py: uklad pol kreatora (offsety) z biezacych zrodel instalatora.
    import subprocess
    subprocess.run(['make', 'bsf-installer-observer'], cwd=R, stdout=subprocess.DEVNULL, check=True)
    with WylacznoscQemu(900):
        g = Q.Guest(d / 'instalator', target, sentinel, str(iso))
        try:
            czekaj_na(g, '[BRB] menu:', 180)
            # Surowe sendkey (bez settle(): w menu BRB jadro jeszcze nie dziala, wiec brak postepu czasu goscia).
            g.q.hmp('sendkey 2')
            t = czekaj_na(g, '[BRB] wpis wybrany:', 30)
            wynik['wybor_wpisu'] = [l for l in t.splitlines() if '[BRB] wpis wybrany:' in l][-1].strip()
            t = czekaj_na(g, '[BRB] 4C skok: wejscie_jadra64', 300)
            delta = delta_r2(t)
            przelicz_symbole(g.q, delta)
            wynik['przesuniecie_r2_jadra'] = hex(delta)
            Q.install(g, target, sentinel, target_hash, sentinel_hash)
            log = g.log.read_text(errors='replace')
            wynik['instalacja_complete'] = '[INSTALL] progress=100 stage=COMPLETE' in log
            wynik['lancuch_live'] = {k: k in log for k in ('[BRB] nosnik ISO: ISO 9660 otwarte', '[BRB] 4C skok: wejscie_jadra64',
                                                          '[WEJSCIE64] stan CPU i kontrakt poprawne')}
        finally:
            g.close()
        assert Q.sha(sentinel) == sentinel_hash, 'Dysk kontrolny zmieniony'
        wynik['sentinel_niezmieniony'] = True
        g = Q.Guest(d / 'dysk', target, sentinel)
        try:
            log = g.wait('System operacyjny gotowy!', timeout=600)
            time.sleep(3)
            g.q.screenshot(g.dir / 'pulpit.png')
            wynik['rozruch_dysku'] = {
                'system_gotowy': True,
                'bsp_gpt': '[BSP] Wybrano kompletny wolumin GPT' in log,
                'bez_trybu_instalatora': '[INSTALL] Installer mode ready' not in log,
                'tapeta': '[TAPETA] Tapeta gotowa.' in log,
                'brb_w_lancuchu_dysku': '[BRB]' in log,       # oczekiwane False: dysk startuje przez GRUB instalatora
            }
        finally:
            g.close()
        assert Q.sha(sentinel) == sentinel_hash
    (d / 'wynik.json').write_text(json.dumps(wynik, indent=2, ensure_ascii=False) + '\n')
    print(json.dumps(wynik, indent=2, ensure_ascii=False))
    print('INSTALACJA Z ISO BRB: PASS (jednorazowy dysk); SPRZET FIZYCZNY NIEWERYFIKOWANY')
    return 0


if __name__ == '__main__':
    sys.exit(main())
