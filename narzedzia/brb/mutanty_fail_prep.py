#!/usr/bin/env python3
"""6-S.5a-FAIL-PREP: ograniczona kampania mutacji behawioralnych (wymagane klasy 1-10 z dyrektywy).

Mutant C++ = JEDNA zamiana tekstu (kotwica dokladnie raz) w kopii diagnostycznej scenariusza (kopia hardlinkowa
`cp -al`; zmieniany plik zapisywany jako NOWY i-wezel - oryginal kopii nienaruszony), potem fail_prep_host.py `wykonaj`
w chronionym uruchamiaczu (768M/1G/swap 0, sekwencyjnie). Mutant Python = jedna zamiana w kopii awaryjne_6s5a.py,
test fikstur (testy/test_awaryjne_6s5a.py) z AW_MODUL_KAT.
Klasyfikacja (kompilacja / infrastruktura NIE jest zabiciem):
  ZABITY     - test wykonany, kod 1 (FAIL asercji) / unittest FAILED (failures, bez errors),
  PRZEZYL    - test wykonany, PASS,
  NIEWAZNY   - kotwica nie wystepuje dokladnie raz, blad kompilacji / linkowania / skanu, awaria procesu, ERROR unittest.
Kontrola: przed mutantami wariant niezmutowany kazdego celu musi przejsc (inaczej kampania NIEWAZNA).
Uzycie: mutanty_fail_prep.py --katalog KAT --kopie DIR_Z_SRC [--tylko ID,...]
"""
import argparse
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

KORZEN = pathlib.Path(__file__).resolve().parents[2]
KAT = KORZEN / 'narzedzia/brb'
URUCHAMIACZ = KAT / 'uruchom_obciazenie.py'
HOST = KAT / 'fail_prep_host.py'
TEST_PY = KORZEN / 'testy/test_awaryjne_6s5a.py'
INC = 'narzedzia/fixtures/diag6s5a_f/diag6s5af_kernel.inc'

# (id, klasa dyrektywy, scenariusz/cel, plik, stary, nowy, opis)
MUTANTY = [
    ('M01', 1, 'FH1', 'jadro/mm/vmm_inicjalizacja.h',
     '        o.zapisz_cr3(cr3_poprzedni);\n        return {Etap::HHDM_NIEDOSTEPNY, 0, pa};\n',
     '        o.zapisz_cr3(cr3_poprzedni);\n',
     'kontynuacja po porazce etapu 7 (brak return - publikacja mimo bledu)'),
    ('M02', 2, 'FH1', 'jadro/mm/vmm_inicjalizacja.h',
     '    if (!o.hhdm_czytelny(pa)) {\n', '    o.publikuj_hhdm_pmm();\n    if (!o.hhdm_czytelny(pa)) {\n',
     'przedwczesna publikacja gotowosci HHDM dla PMM (przed walidacja etapu 7)'),
    ('M03', 3, 'FH1', 'jadro/mm/vmm_inicjalizacja.h',
     '        o.zapisz_cr3(cr3_poprzedni);\n        return {Etap::HHDM_NIEDOSTEPNY, 0, pa};\n',
     '        return {Etap::HHDM_NIEDOSTEPNY, 0, pa};\n', 'brak przywrocenia CR3 po porazce etapu 7'),
    ('M04', 4, 'FH4', 'jadro/mm/pmm.cpp',
     '    if (decyzja_sanityzacji(adres, 1) != HhdmKontrakt::Decyzja::ZWOLNIJ) {\n'
     '        return WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI;\n',
     '    if (decyzja_sanityzacji(adres, 1) != HhdmKontrakt::Decyzja::ZWOLNIJ) {\n        ustaw_ramke_wolna(numer_ramki);\n'
     '        return WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI;\n', 'ramka zatrzymana wraca do puli wolnych'),
    ('M05', 5, 'FH4', 'jadro/mm/wlasnosc_ramek.h',
     '         : w == WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI ? Skutek::ZACHOWANA\n',
     '         : w == WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI ? Skutek::ZWOLNIONA\n',
     'odmowa (kod 6) klasyfikowana jako udane zwolnienie'),
    ('M06', 6, 'FDMA', 'sterowniki/virtio/virtio_rng.cpp',
     '        if (!reset_confirmed) {\n            klog_impl("[VIRTIO-RNG] ERROR: device reset timed out',
     '        reset_confirmed = true;   // MUTANT\n        if (!reset_confirmed) {\n'
     '            klog_impl("[VIRTIO-RNG] ERROR: device reset timed out',
     'niepotwierdzony reset traktowany jako potwierdzony (sterownik)'),
    ('M06b', 6, 'FDMA', 'sterowniki/virtio/virtio_pci.cpp',
     '    return dev->common_cfg && virtio_pci_get_status(dev) == 0;\n', '    return true;   // MUTANT\n',
     'zadanie resetu traktowane jako wyciszenie (transport)'),
    ('M07', 7, 'FDMA', 'sterowniki/virtio/virtqueue.cpp',
     '    if (dma_przenies(&dev->dma_zatrzymane[dev->dma_zatrzymanych], buffer)) ++dev->dma_zatrzymanych;\n',
     '    *buffer = DmaBuffer{};   // MUTANT\n', 'odrzucenie metadanych zatrzymanego deskryptora DMA'),
    ('M08a', 8, 'FH4', INC,
     '    const WynikZwolnieniaRamki wy = PmmZwolnijRamke(pa);   // RZECZYWISTE zwolnienie fizyczne (produkcja)\n',
     '    WynikZwolnieniaRamki wy = PmmZwolnijRamke(pa);   // MUTANT\n'
     '    if (wy != WynikZwolnieniaRamki::ZWOLNIONA) wy = PmmZwolnijRamke(pa);\n',
     'automatyczne ponowienie zwolnienia ramki terminalnej (wlasciciel)'),
    ('M08b', 8, 'FDMA', 'sterowniki/virtio/virtqueue.cpp',
     '        dma_zatrzymaj_bez_wyciszenia(buffer);\n        virtio_dma_zaparkuj(dev, buffer);\n        return false;\n',
     '        dma_zatrzymaj_bez_wyciszenia(buffer);\n        virtio_dma_zaparkuj(dev, buffer);\n'
     '        if (dev->dma_zatrzymanych) { DmaBuffer& z = dev->dma_zatrzymane[dev->dma_zatrzymanych - 1];\n'
     '            z.stan = DmaStan::ZYWY; z.wlasciciel = &z; (void)platforma_dma_zwolnij(&z); }   // MUTANT\n'
     '        return false;\n', 'ponowienie zwolnienia zaparkowanego (terminalnego) deskryptora DMA'),
    ('M09', 9, 'POLITYKA', 'awaryjne_6s5a.py',
     "        if self.braki or not self.spelnione:\n", "        if not self.spelnione:   # MUTANT\n",
     'polityka akceptuje brakujace dowody (braki ignorowane)'),
    ('M10', 10, 'POLITYKA', 'awaryjne_6s5a.py',
     "    oc.wymagaj(all(l.strip() == '' for l in ls[i[3] + 1:]), ",
     "    oc.wymagaj(True, ", 'polityka akceptuje kontynuacje goscia po fail-stop'),
    ('P01', 3, 'POLITYKA', 'awaryjne_6s5a.py',
     "        oc.wymagaj(r['CR3'] & 0x000FFFFFFFFFF000 == cr3_p, ", "        oc.wymagaj(True, ",
     'polityka nie sprawdza przywrocenia CR3 (rejestry)'),
    ('P02', 4, 'POLITYKA', 'awaryjne_6s5a.py',
     "        oc.wymagaj(st[p]['zajeta'], ", "        oc.wymagaj(True, ", 'polityka nie sprawdza bitmapy PMM (F-H4)'),
    ('P03', 7, 'POLITYKA', 'awaryjne_6s5a.py',
     "    oc.wymagaj(k1.get('park0') == (rng_pa, STAN_DMA['ZATRZYMANY'], DMA_WYNIK_BRAK_WYCISZENIA),",
     "    oc.wymagaj(True,", 'polityka nie sprawdza tozsamosci zaparkowanego deskryptora (F-DMA)'),
]


def zamien(tekst, stary, nowy):
    n = tekst.count(stary)
    if n != 1:
        raise ValueError(f'kotwica wystepuje {n} razy')
    return tekst.replace(stary, nowy, 1)


def obciazenie(kat, ident, limit, polecenie, env=None):
    pol = [sys.executable, '-I', str(URUCHAMIACZ), '--id', ident, '--katalog', str(kat), '--memory-high', '768M',
           '--memory-max', '1G', '--swap-max', '0', '--limit', str(limit), '--']
    if env:
        pol += ['/usr/bin/env', *[f'{k}={v}' for k, v in env.items()]]
    r = subprocess.run(pol + polecenie, cwd=KORZEN, capture_output=True, text=True, timeout=limit + 300)
    zas = None
    try:
        d = json.loads((pathlib.Path(kat) / f'{ident}.podsumowanie.json').read_text())
        zas = {'wynik': d.get('wynik'), 'obc_cur_max_mib': d['szczyt'].get('obc_cur_max_mib'),
               'min_avail_mib': d['szczyt'].get('min_avail_mib')}
    except (OSError, ValueError, KeyError):
        pass
    return r, zas


def cpp(kat, ident, scen, kopia, cache, plik=None, stary=None, nowy=None):
    """Kopia hardlinkowa + (opcjonalnie) mutacja + host test. Zwraca (kod wykonaj, szczegoly)."""
    rob = kat / f'kopia-{ident}'
    subprocess.run(['cp', '-al', str(kopia), str(rob)], check=True, timeout=600)
    try:
        if plik:
            p = rob / plik
            t = zamien(p.read_text(), stary, nowy)
            p.unlink()                      # nowy i-wezel: oryginal (hardlink) nienaruszony
            p.write_text(t)
        wyn = kat / f'{ident}.wynik.json'
        r, zas = obciazenie(kat, ident, 2400, [sys.executable, '-I', str(HOST), 'wykonaj', '--kopia', str(rob), '--scenariusz',
                                                scen, '--obj', str(kat / f'obj-{ident}'), '--wynik', str(wyn), '--cache', str(cache)])
        try:
            w = json.loads(wyn.read_text())
        except (OSError, ValueError):
            w = {'kod': 3, 'blad': f'brak wyniku (uruchamiacz {r.returncode})'}
        w['zasoby'] = zas
        return w.get('kod', 3), w
    finally:
        shutil.rmtree(rob, ignore_errors=True)
        shutil.rmtree(kat / f'obj-{ident}', ignore_errors=True)


def py(kat, ident, stary=None, nowy=None):
    with tempfile.TemporaryDirectory() as t:
        src = (KAT / 'awaryjne_6s5a.py').read_text()
        (pathlib.Path(t) / 'awaryjne_6s5a.py').write_text(zamien(src, stary, nowy) if stary else src)
        r, zas = obciazenie(kat, ident, 600, [sys.executable, '-I', str(TEST_PY)], env={'AW_MODUL_KAT': t})
    try:   # uruchamiacz kieruje wyjscie obciazenia do wlasnego dziennika (stdout uruchamiacza = jego JSON)
        out = (kat / f'{ident}.obciazenie.log').read_text(errors='replace')
    except OSError:
        out = r.stdout + r.stderr
    linia = [x for x in out.splitlines() if x.startswith(('OK', 'FAILED'))]
    if r.returncode == 0 and linia and linia[-1].startswith('OK'):
        return 0, {'wynik': linia[-1], 'zasoby': zas}
    if linia and linia[-1].startswith('FAILED') and 'errors=' not in linia[-1]:
        return 1, {'wynik': linia[-1], 'zasoby': zas,
                   'zabijajace': sorted({x.split(' ')[1] for x in out.splitlines() if x.startswith('FAIL: ')})}
    return 3, {'wynik': linia[-1] if linia else f'rc {r.returncode}', 'zasoby': zas}


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    a.add_argument('--katalog', required=True)
    a.add_argument('--kopie', required=True, help='katalog z src-FH1, src-FH4, src-FDMA (zastosuj_latke_f.py)')
    a.add_argument('--tylko')
    o = a.parse_args(argv)
    kat = pathlib.Path(o.katalog).resolve()
    kat.mkdir(parents=True, exist_ok=False)
    cache = kat / 'cache'
    kopie = pathlib.Path(o.kopie).resolve()
    wybor = set(o.tylko.split(',')) if o.tylko else None
    raport = {'kontrola': {}, 'mutanty': []}
    for s in ('FH1', 'FH4', 'FDMA'):
        if wybor and not any(m[2] == s and m[0] in wybor for m in MUTANTY):
            continue
        k, w = cpp(kat, f'kontrola-{s}', s, kopie / f'src-{s}', cache)
        raport['kontrola'][s] = {'kod': k, 'ok': w.get('ok'), 'blad': w.get('blad')}
    if not wybor or any(m[2] == 'POLITYKA' and m[0] in wybor for m in MUTANTY):
        k, w = py(kat, 'kontrola-POLITYKA')
        raport['kontrola']['POLITYKA'] = {'kod': k, **w}
    if any(v['kod'] != 0 for v in raport['kontrola'].values()):
        raport['werdykt'] = 'NIEWAZNA (kontrola niezmutowana nie przeszla)'
        (kat / 'raport.json').write_text(json.dumps(raport, indent=1, ensure_ascii=False) + '\n')
        print(json.dumps(raport['kontrola']))
        return 2
    for ident, klasa, cel, plik, stary, nowy, opis in MUTANTY:
        if wybor and ident not in wybor:
            continue
        try:
            if cel == 'POLITYKA':
                k, w = py(kat, ident, stary, nowy)
            else:
                k, w = cpp(kat, ident, cel, kopie / f'src-{cel}', cache, plik, stary, nowy)
        except (ValueError, subprocess.SubprocessError, OSError) as e:
            k, w = 3, {'blad': f'{type(e).__name__}: {e}'}
        stan = {0: 'PRZEZYL', 1: 'ZABITY'}.get(k, 'NIEWAZNY')
        wpis = {'id': ident, 'klasa': klasa, 'cel': cel, 'plik': plik, 'opis': opis, 'stan': stan,
                'fail': w.get('fail'), 'ok': w.get('ok'), 'blad': w.get('blad'), 'wynik': w.get('wynik'),
                'zabijajace': w.get('zabijajace') or (w.get('test') or {}).get('fail_linie', [])[:6],
                'zasoby': w.get('zasoby')}
        raport['mutanty'].append(wpis)
        print(json.dumps({k2: wpis[k2] for k2 in ('id', 'klasa', 'stan', 'fail', 'blad', 'wynik')}), flush=True)
        (kat / 'raport.json').write_text(json.dumps(raport, indent=1, ensure_ascii=False) + '\n')
    st = [m['stan'] for m in raport['mutanty']]
    klasy = sorted({m['klasa'] for m in raport['mutanty'] if m['stan'] == 'ZABITY'})
    raport['podsumowanie'] = {'zabite': st.count('ZABITY'), 'przezyle': st.count('PRZEZYL'), 'niewazne': st.count('NIEWAZNY'),
                              'klasy_wykryte': klasy, 'klasy_wymagane': list(range(1, 11))}
    (kat / 'raport.json').write_text(json.dumps(raport, indent=1, ensure_ascii=False) + '\n')
    print(json.dumps(raport['podsumowanie']))
    return 0 if st.count('PRZEZYL') == 0 and st.count('NIEWAZNY') == 0 and klasy == list(range(1, 11)) else 1


if __name__ == '__main__':
    sys.exit(main())
