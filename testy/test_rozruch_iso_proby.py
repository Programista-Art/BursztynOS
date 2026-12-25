#!/usr/bin/env python3
"""Czy walidacja offline odrzuca ISO, z którego BPR nie uruchomi jądra? Regresja próby 20261225-123501 (BRB-E210/E204).

Użycie: test_rozruch_iso_proby.py KATALOG_PRÓBY [KATALOG_WADLIWEJ_PRÓBY]
Każdy obraz sprawdzają dwa niezależne narzędzia: waliduj_iso_brb.py i sprawdz_rozruch_brb.cpp (kod BPR). Bez QEMU.
Mutacje powstają w kopii obrazu, a sumy w manifeście są do nich dopasowane: wykryć je musi treść, nie sama suma.
"""
import copy
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'narzedzia/brb'))
import proba_instalatora as P  # noqa: E402
import waliduj_iso_brb as V  # noqa: E402

JADRO, TAPETY = '/BOOT/SYSTEM_OPERACYJNY.BIN', '/BOOT/TAPETY.PAK'


def wczytaj(proba):
    return proba / 'BursztynOS-TEST-INSTALATORA.iso', json.loads((proba / 'iso-brb6-manifest.json').read_text())


def main():
    proba = Path(sys.argv[1]).resolve()
    iso, manifest = wczytaj(proba)
    dane = iso.read_bytes()
    bledy, raport = V.waliduj6(dane, manifest)
    assert bledy == [], bledy
    with tempfile.TemporaryDirectory(dir=ROOT / '.installertest') as t:
        t = Path(t)
        ok, opis = P.sprawdz_rozruch(iso, t)
        assert ok, opis
        print(opis)
        drzewo = dict(V.drzewo_iso(dane, *(V.u32(dane, 16 * V.SEKTOR + 156 + o) for o in (2, 10))))

        def rekord(sciezka):                           # przesunięcie rekordu katalogu pliku w obrazie
            w = drzewo[sciezka]
            rodzic = drzewo[sciezka.rsplit('/', 1)[0]]
            i = dane.index(w['nazwa'], rodzic['lba'] * V.SEKTOR, rodzic['lba'] * V.SEKTOR + rodzic['rozmiar'])
            return i - 33

        def mutacja(nazwa, f, pliki=(), walidator=True):
            m, man = bytearray(dane), copy.deepcopy(manifest)
            f(m)
            for sc in pliki:
                w = drzewo[sc]
                man['pliki_iso_modulow'][sc]['sha256'] = hashlib.sha256(m[w['lba'] * V.SEKTOR:w['lba'] * V.SEKTOR + w['rozmiar']]).hexdigest()
            if walidator:
                assert V.waliduj6(bytes(m), man)[0], f'walidator przepuścił: {nazwa}'
            zly = t / 'zly.iso'
            zly.write_bytes(m)
            ok, opis = P.sprawdz_rozruch(zly, t)
            assert not ok, f'kod BPR przepuścił: {nazwa}'
            print(f'odrzucone: {nazwa}: {opis}', flush=True)

        def zmien(o):
            return lambda m: m.__setitem__(o, m[o] ^ 0x15)

        mutacja('jądro bez nagłówka ELF', zmien(drzewo[JADRO]['lba'] * V.SEKTOR + 1), [JADRO])
        mutacja('brak pliku jądra (inna nazwa)', lambda m: m.__setitem__(rekord(JADRO) + 33, ord('X')))
        mutacja('jądro ponad 64 MiB w katalogu ISO', lambda m: m.__setitem__(
            slice(rekord(JADRO) + 10, rekord(JADRO) + 18), (65 << 20).to_bytes(4, 'little') + (65 << 20).to_bytes(4, 'big')))
        # Treść nagłówka tapet zna tylko kod BPR; walidator pilnuje jej sumą z manifestu.
        mutacja('tapety bez nagłówka BTPK1', zmien(drzewo[TAPETY]['lba'] * V.SEKTOR), [TAPETY], walidator=False)

        # Granica rozmiaru BRB.CFG i generator, który miał ją wcześniej ustawioną na 16 KiB.
        limit = V.limit_odczytu_cfg()
        V.sprawdz_rozmiar_cfg(limit)
        for n in (0, limit + 1):
            try:
                V.sprawdz_rozmiar_cfg(n)
            except V.Blad:
                continue
            raise AssertionError(f'przyjęty rozmiar BRB.CFG {n}')
        inw = (proba / 'inwentarz-grub-cfg.txt').read_text()
        moduly = ''.join(x + '\n' for x in inw.splitlines() if 'PLAN_TEST' in x)
        assert moduly.count('\n') == sum('/PLAN_TEST_' in x for x in manifest['pliki_iso_modulow'])
        live, z, reszta = inw.partition('menuentry "Bursztyn OS Instalator"')
        (t / 'inw').write_text(live.replace('    boot\n', moduly + '    boot\n') + z + reszta)
        w = subprocess.run([sys.executable, ROOT / 'narzedzia/brb/generuj_brb_cfg6.py', '--inwentarz', t / 'inw', '--wyjscie', t / 'cfg',
                            '--mapa', t / 'mapa'], capture_output=True, text=True)
        assert w.returncode and 'BRB-E210' in w.stderr and not (t / 'cfg').exists(), w.stderr
        print('odrzucone: generator, pliki testowe w obu wpisach:', w.stderr.strip())

        if len(sys.argv) > 2:
            zla = Path(sys.argv[2]).resolve()
            iso_z, man_z = wczytaj(zla)
            b = V.waliduj6(iso_z.read_bytes(), man_z)[0]
            assert any('BRB-E210' in x for x in b), b
            ok, opis = P.sprawdz_rozruch(iso_z, t)
            assert not ok and 'BRB-E210' in opis, opis
            print('odrzucone: rzeczywiste wadliwe ISO:', opis)
    print('test_rozruch_iso_proby: PASS')


if __name__ == '__main__':
    main()
