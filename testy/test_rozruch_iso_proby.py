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

        # Granice rozmiaru BRB.CFG: generator, walidator oraz czytnik i parser BPR (źródła i, gdy ISO ma bieżący BPR, obraz EFI).
        limit = V.limit_odczytu_cfg()
        inw = (proba / 'inwentarz-grub-cfg.txt').read_text()
        cfg = t / 'cfg'

        def generuj(*arg, inwentarz=inw):
            cfg.unlink(missing_ok=True)
            (t / 'inw').write_text(inwentarz)
            return subprocess.run([sys.executable, ROOT / 'narzedzia/brb/generuj_brb_cfg6.py', '--inwentarz', t / 'inw', '--wyjscie', cfg,
                                   '--mapa', t / 'mapa', *arg], capture_output=True, text=True)

        prog = t / 'sprawdz'
        subprocess.run(P.kompilacja(prog), cwd=ROOT, check=True)
        efi = P.obraz_efi(t)

        def bpr(plik):
            w = subprocess.run([prog, iso, plik, *efi], capture_output=True, text=True)
            return w.returncode == 0, w.stdout.strip() + w.stderr.strip()

        for n in (4095, 4096, 4097, 4293, limit - 1, limit):
            w = generuj(f'--rozmiar={n}')
            assert w.returncode == 0 and cfg.stat().st_size == n, w.stderr
            V.sprawdz_rozmiar_cfg(n)
            ok, opis = bpr(cfg)
            assert ok and f'OK BRB.CFG: {n} z {limit} B' in opis and opis.count('OK obraz EFI') == bool(efi), opis
        print(f'przyjęte: BRB.CFG 4095, 4096, 4097, 4293, {limit - 1}, {limit} B; obraz EFI: {"tak" if efi else "NIE (brak budowy)"}')
        tresc = cfg.read_bytes()
        cfg.write_bytes(tresc + b'\n')                  # nadal poprawna składnia, o jeden bajt za dużo
        ok, opis = bpr(cfg)
        assert not ok and f'BRB-E210 plik BRB.CFG przekracza dopuszczalny rozmiar {limit // 1024} KiB' in opis, opis
        assert f'{limit + 1} B' in opis and 'jadr' not in opis and '64 MiB' not in opis, opis
        assert opis.count('BRB-E210') == (2 if efi else 1), opis   # ta sama decyzja źródeł i obrazu EFI
        print('odrzucone:', opis)
        for nazwa, zla in (('ucięty w połowie wiersza', tresc[:700]), ('bajt NUL w treści', tresc[:-9] + b'\0' + tresc[-8:])):
            cfg.write_bytes(zla)
            ok, opis = bpr(cfg)
            assert not ok and 'BRB-E9' in opis and 'BRB-E2' not in opis, opis
            print(f'odrzucone: {nazwa}: {opis}')
        for n in (0, limit + 1):
            try:
                V.sprawdz_rozmiar_cfg(n)
            except V.Blad:
                continue
            raise AssertionError(f'przyjęty rozmiar BRB.CFG {n}')
        w = generuj(f'--rozmiar={limit + 1}')
        assert w.returncode and 'BRB-E210' in w.stderr and not cfg.exists(), w.stderr
        print('odrzucone: generator:', w.stderr.strip())

        # Konfiguracja, która zatrzymała próbę 20261225-123501: pliki testowe w obu wpisach menu.
        moduly = ''.join(x + '\n' for x in inw.splitlines() if 'PLAN_TEST' in x)
        assert moduly.count('\n') == sum('/PLAN_TEST_' in x for x in manifest['pliki_iso_modulow'])
        live, z, reszta = inw.partition('menuentry "Bursztyn OS Instalator"')
        w = generuj(inwentarz=live.replace('    boot\n', moduly + '    boot\n') + z + reszta)
        ok, opis = bpr(cfg)
        assert w.returncode == 0 and ok, w.stderr + opis
        print(f'przyjęte: pliki testowe w obu wpisach, {cfg.stat().st_size} B')

        if len(sys.argv) > 2:
            zla = Path(sys.argv[2]).resolve()
            iso_z, man_z = wczytaj(zla)
            b = V.waliduj6(iso_z.read_bytes(), man_z)[0]
            assert any('BRB-E210' in x for x in b), b
            ok, opis = P.sprawdz_rozruch(iso_z, t)
            assert not ok and 'BRB-E210' in opis, opis
            print('odrzucone: rzeczywiste wadliwe ISO (jego BPR ma stary limit):', opis)
            stara = zla / 'BRB.CFG'
            assert stara.stat().st_size == 4293 and sorted(stara.read_bytes().split(b'\n')) == sorted(cfg.read_bytes().split(b'\n'))
            ok, opis = bpr(stara)
            assert ok, opis
            print('przyjęte: oryginalny BRB.CFG 4293 B przez poprawiony BPR')
    print('test_rozruch_iso_proby: PASS')


if __name__ == '__main__':
    main()
