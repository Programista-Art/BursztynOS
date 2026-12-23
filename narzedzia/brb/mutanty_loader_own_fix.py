#!/usr/bin/env python3
"""Faza 6-S.5a-LOADER-OWN-FIX (D-1): skupiona kampania mutacyjna nowych niezmiennikow wlasnosci (host, sekwencyjnie).

Kazdy mutant przywraca JEDEN defekt w kodzie PRODUKCYJNYM (jadro/fs/loader.cpp, jadro/bws/sprzatanie_procesu.h albo
jadro/bws/scheduler.cpp).
Lustro: git archive HEAD (bez docs/) + nakladka plikow zmienionych w drzewie roboczym + wyciagi .hda-test/repair/*.inc
+ test_dzwieku.bin; repozytorium nietkniete.
Wyrocznie:
  T  test runtime loadera (testy/test_dzwieku_loader.cpp, produkcyjny loader.cpp, g++-13, ASan/UBSan, trace=0),
  H  ten sam test w wariancie -DTEST_BRAK_HOOKA_ZNISZCZENIA (slaby VmmZniszczPrzestrzenProcesuSprawdzona nierozwiazany),
  S  test strukturalny testy/test_6s5a_loader_own_fix_struktura.py,
  P  wykonanie PRODUKCYJNEJ scheduler_rezerwacja_loadera_terminalna (testy/test_6s5a_loader_own_fix_scheduler.py).
Wykrycie: wyrocznia T/H/P zakonczona porazka asercji (linia "FAIL ") albo bledem sanitizera; S - kod != 0.
Blad kompilacji, TIMEOUT i blad infrastruktury NIE sa wykryciem (klasyfikacja NIEWAZNY).
Uzycie: mutanty_loader_own_fix.py KATALOG_WYJSCIA --tylko-lustro      (osobne obciazenie: lustro)
        mutanty_loader_own_fix.py KATALOG_WYJSCIA --istniejace-lustro  (osobne obciazenie: kampania)
Lustro i kampania w osobnych obciazeniach: pamiec podreczna stron lustra nie obciaza cgroupu kampanii.
"""
import json
import os
import pathlib
import shutil
import subprocess
import sys
import time

KORZEN = pathlib.Path(__file__).resolve().parents[2]
LO = 'jadro/fs/loader.cpp'
SP = 'jadro/bws/sprzatanie_procesu.h'
SC = 'jadro/bws/scheduler.cpp'
HI = ('-I. -Ijadro/arch -Ijadro/mm -Ijadro/fs -Ijadro/bws -Ijadro/gui -Ijadro/siec -Ijadro/aktualizacja -Ijadro/diag '
      '-Ijadro/rdzen -Isterowniki/pci -Isterowniki/virtio -Isterowniki/czas -Isterowniki/platforma -Isterowniki/magazyn '
      '-Isterowniki/grafika -Isterowniki/siec -Isterowniki/wejscie -Isterowniki').split()
FL = ['g++-13', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Wpedantic', '-fno-omit-frame-pointer', '-fno-pie',
      '-no-pie', '-ffunction-sections', '-fdata-sections', '-fsanitize=address,undefined', '-Wl,--gc-sections']
ENV = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')

# (id, plik, wzorzec, zamiana, wyrocznie, wlasnosc)
MUTANTY = [
    ('M1-ignorowany-wynik-zniszczenia', LO, '    if (wynik == RezerwacjaTerminalna::WYNIK_ZNISZCZONA) {\n        stos_jadra_zwolnij(pid);',
     '    if (true) {\n        stos_jadra_zwolnij(pid);', 'TS', 'I: wynik sprawdzonego zniszczenia nie jest ignorowany'),
    ('M2-zwolnienie-slotu-terminalnego', LO,
     '    odblokuj_loader();\n    przywroc_przerwania(stan);\n\n    /* Fail-closed: bez przejecia',
     '    odblokuj_loader();\n    przywroc_przerwania(stan);\n    zwolnij_rezerwacje_procesu(pid);\n\n    /* Fail-closed: bez przejecia',
     'TS', 'D: slot terminalny nie wraca do puli (PUSTY)'),
    ('M3-wymazanie-tozsamosci-przestrzeni', SP, '    z.przestrzen_adresowa = przestrzen;\n',
     '    z.przestrzen_adresowa = nullptr;\n', 'T', 'B: rekord terminalny zachowuje tozsamosc przestrzeni'),
    ('M4-ponowne-uzycie-slotu-terminalnego', LO, '[](int i) { return tablica_procesow[i].stan == PROCES_PUSTY; }',
     '[](int i) { return tablica_procesow[i].stan == PROCES_PUSTY || tablica_procesow[i].stan == PROCES_KONCZACY; }',
     'TS', 'E/F: slot terminalny nie jest wybierany dla nowego procesu'),
    ('M5-brak-hooka-jako-sukces', LO,
     '    if (!VmmZniszczPrzestrzenProcesuSprawdzona) return RezerwacjaTerminalna::WYNIK_BRAK_HOOKA;',
     '    if (!VmmZniszczPrzestrzenProcesuSprawdzona) return RezerwacjaTerminalna::WYNIK_ZNISZCZONA;',
     'HS', 'UNKNOWN IS NOT SUCCESS: brak sprawdzonego hooka nie jest zniszczeniem'),
    ('M6-zwolnienie-stosu-przy-wyniku-nierozstrzygnietym', SP,
     'constexpr bool stos_mozna_zwolnic(int wynik) { return wynik == WYNIK_ZNISZCZONA || wynik == WYNIK_ZATRZYMANA; }',
     'constexpr bool stos_mozna_zwolnic(int wynik) { return wynik == wynik; }', 'TH',
     'F: stos Ring 0 nie jest zwalniany przy stanie nierozstrzygnietym'),
    ('M7-nadpisanie-rekordu-terminalnego', SP, '    if (z.oczekuje || z.blad_terminalny) return false;\n', '', 'TS',
     'G: istniejacy rekord terminalny nie jest nadpisywany'),
    ('M8-publikacja-gotowy-zamiast-konczacy', SP, 'inline constexpr int STAN_TERMINALNY = 6;',
     'inline constexpr int STAN_TERMINALNY = 1;', 'T', 'A: proces czesciowy nigdy nie staje sie uruchamialny'),
    # Weryfikacja koncowa: produkcyjna funkcja schedulera (wyrocznia P).
    ('M9-odmowa-bez-utrwalenia-tozsamosci', SC,
     '        proces.przestrzen_adresowa = przestrzen;\n        proces.baza_stosu_jadra = reinterpret_cast<uint64_t>(baza_stosu_jadra);\n',
     '', 'P', 'odmowa przejecia nie wymazuje tozsamosci nowego zasobu'),
    ('M10-publikacja-przed-rekordem', SC,
     '    const bool przejeta = SprzatanieProcesu::RezerwacjaTerminalna::przejmij(\n        stan,',
     '    ustaw_stan_procesu(proces, SprzatanieProcesu::RezerwacjaTerminalna::STAN_TERMINALNY);\n'
     '    const bool przejeta = SprzatanieProcesu::RezerwacjaTerminalna::przejmij(\n        stan,',
     'P', 'rekord terminalny kompletny przed publikacja stanu'),
    ('M11-irq-przywrocone-przed-publikacja', SC,
     '        ustaw_stan_procesu(proces, SprzatanieProcesu::RezerwacjaTerminalna::STAN_TERMINALNY);',
     '        przywroc_przerwania(stan_irq);\n        ustaw_stan_procesu(proces, SprzatanieProcesu::RezerwacjaTerminalna::STAN_TERMINALNY);',
     'P', 'publikacja przy wylaczonych przerwaniach'),
    ('M12-odmowa-zapisuje-obcy-slot', SC,
     '    if (!przejeta && stan == SprzatanieProcesu::RezerwacjaTerminalna::STAN_REZERWACJI &&',
     '    if (!przejeta &&', 'P', 'odmowa nie modyfikuje slotu, ktory nie jest rezerwacja wolajacego'),
    ('M13-pola-wykonania-niewyzerowane', SC,
     '        proces.kernel_rsp = 0;\n        proces.baza_stosu_jadra = 0;\n', '', 'P',
     'pola wykonania wyzerowane przed publikacja'),
    ('M14-podwojny-log-retencji', SC, '    if (przejeta) zglos_rezerwacje_terminalna(pid, z);',
     '    if (przejeta) { zglos_rezerwacje_terminalna(pid, z); zglos_rezerwacje_terminalna(pid, z); }', 'P',
     'dokladnie jedno zdarzenie diagnostyczne'),
    # Bramka spojnosci reapera (wyrocznia P: produkcyjny posprzataj_zakonczone_procesy).
    ('M15-usuniecie-bramki-reapera', SC, '        if (zasoby.blad_terminalny || stan_slotu != PROCES_KONCZACY) {',
     '        if (false) {', 'P', 'rezerwacja ZABLOKOWANY nie jest sprzatana jak proces konczacy'),
    ('M16-bramka-bez-warunku-stanu', SC, '        if (zasoby.blad_terminalny || stan_slotu != PROCES_KONCZACY) {',
     '        if (zasoby.blad_terminalny) {', 'P', 'reaper sprzata tylko slot KONCZACY'),
    ('M17-bramka-bez-warunku-bledu-terminalnego', SC, '        if (zasoby.blad_terminalny || stan_slotu != PROCES_KONCZACY) {',
     '        if (stan_slotu != PROCES_KONCZACY) {', 'P', 'rekord z bledem terminalnym nie jest ponawiany'),
    ('M18-log-niespojnosci-co-tick', SC, '    if (g_niespojnosc_sprzatania_zgloszona[pid]) return;\n', '', 'P',
     'jeden log niespojnosci na PID, nie co tick'),
]


def uruchom(cmd, cwd, log, timeout):
    t0 = time.time()
    try:
        r = subprocess.run(cmd, cwd=cwd, env=ENV, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
        out, rc = r.stdout.decode('utf-8', 'replace'), r.returncode
    except subprocess.TimeoutExpired:
        out, rc = 'TIMEOUT', None
    log.write_text(out)
    return rc, out, round(time.time() - t0, 1)


def lustro(wyj):
    L = wyj / 'lustro'
    if L.exists():
        raise SystemExit(f'BLAD: {L} istnieje')
    L.mkdir(parents=True)
    a = subprocess.run(['git', 'archive', 'HEAD', '--', '.', ':(exclude)docs'], cwd=KORZEN, stdout=subprocess.PIPE, check=True)
    subprocess.run(['tar', '-x', '-C', str(L)], input=a.stdout, check=True)
    zm = subprocess.run(['git', 'diff', '--name-only', 'HEAD'], cwd=KORZEN, stdout=subprocess.PIPE, text=True, check=True).stdout.split()
    nowe = subprocess.run(['git', 'ls-files', '--others', '--exclude-standard'], cwd=KORZEN, stdout=subprocess.PIPE,
                          text=True, check=True).stdout.split()
    nakladka = sorted(f for f in set(zm + nowe) if not f.startswith(('docs/', '.brb-build/')))
    for f in nakladka + ['.hda-test/repair/vmm_actual.inc', '.hda-test/repair/package_actual.inc',
                         '.hda-test/repair/filesystem_actual.inc', 'test_dzwieku.bin']:
        (L / f).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(KORZEN / f, L / f)
    (wyj / 'nakladka.txt').write_text('\n'.join(nakladka) + '\n')
    return L


def wyrocznia(L, w, kat, nazwa):
    if w == 'P':
        rc, out, t = uruchom(['python3', '-I', 'testy/test_6s5a_loader_own_fix_scheduler.py', str(kat / f'{nazwa}-P')], L,
                             kat / f'{nazwa}-P.log', 600)
        behaw = rc not in (0, None) and ('FAIL ' in out or 'ERROR: AddressSanitizer' in out or 'runtime error' in out)
        linie = [x for x in out.strip().split('\n') if x.startswith('FAIL ')] or out.strip().split('\n')[-1:]
        return {'rc': rc, 'czas_s': t, 'wykrycie': behaw, 'niewazny': rc is None or (rc != 0 and not behaw), 'ostatnia': linie[0][:200]}
    if w == 'S':
        rc, out, t = uruchom(['python3', '-I', 'testy/test_6s5a_loader_own_fix_struktura.py'], L, kat / f'{nazwa}-S.log', 120)
        return {'rc': rc, 'czas_s': t, 'wykrycie': rc not in (0, None), 'niewazny': rc is None, 'ostatnia': out.strip().split('\n')[-1]}
    binarny = kat / f'{nazwa}-{w}.bin'
    extra = ['-DTEST_BRAK_HOOKA_ZNISZCZENIA'] if w == 'H' else []
    rc, out, tk = uruchom(FL + HI + extra + ['-DBURSZTYN_LOADER_RUNTIME_HOST_TEST', '-DBURSZTYN_PSF_HOST_TEST',
                          '-DBURSZTYNDIAGTESTDZWIEKU=0', LO, 'jadro/fs/storage_format.cpp', 'testy/test_dzwieku_loader.cpp',
                          '-o', str(binarny)], L, kat / f'{nazwa}-{w}-kompilacja.log', 600)
    if rc != 0:
        return {'rc_kompilacji': rc, 'wykrycie': False, 'niewazny': True, 'ostatnia': 'KOMPILACJA'}
    rc, out, t = uruchom([str(binarny), 'narzedzia/fixtures/bur_v1_legacy/aktualizacje.bin', 'test_dzwieku.bin'], L,
                         kat / f'{nazwa}-{w}.log', 600)
    binarny.unlink()
    behaw = rc not in (0, None) and ('FAIL ' in out or 'ERROR: AddressSanitizer' in out or 'runtime error' in out)
    linie = [x for x in out.strip().split('\n') if x.startswith('FAIL ')] or out.strip().split('\n')[-1:]
    return {'rc': rc, 'czas_s': round(tk + t, 1), 'wykrycie': behaw, 'niewazny': rc is None or (rc != 0 and not behaw),
            'ostatnia': linie[0][:200]}


def main():
    wyj = pathlib.Path(sys.argv[1]).resolve()
    tryb = sys.argv[2] if len(sys.argv) > 2 else ''
    if tryb not in ('--tylko-lustro', '--istniejace-lustro'):
        raise SystemExit(__doc__)
    if tryb == '--tylko-lustro':
        wyj.mkdir(parents=True, exist_ok=False)
        L = lustro(wyj)
        print('lustro:', L, 'nakladka:', (wyj / 'nakladka.txt').read_text().split())
        return 0
    L = wyj / 'lustro'
    if not L.is_dir() or (wyj / 'logi').exists():
        raise SystemExit('BLAD: brak lustra albo kampania juz wykonana')
    kat = wyj / 'logi'
    kat.mkdir()
    wynik = {'baza': {}, 'mutanty': []}
    for w in 'THSP':
        wynik['baza'][w] = wyrocznia(L, w, kat, 'baza')
        print('baza', w, wynik['baza'][w], flush=True)
    if any(v['wykrycie'] or v['niewazny'] for v in wynik['baza'].values()):
        (wyj / 'wynik.json').write_text(json.dumps(wynik, indent=1, ensure_ascii=False))
        print('BLAD: baza nie przechodzi')
        return 2
    for mid, plik, wz, zam, wyr, wlasnosc in MUTANTY:
        oryg = (L / plik).read_text()
        rek = {'id': mid, 'plik': plik, 'wlasnosc': wlasnosc, 'wyrocznie': {}}
        if oryg.count(wz) != 1:
            rek['status'] = 'NIEWAZNY (wzorzec nie wystepuje dokladnie raz)'
        else:
            (L / plik).write_text(oryg.replace(wz, zam))
            try:
                for w in wyr:
                    rek['wyrocznie'][w] = wyrocznia(L, w, kat, mid)
            finally:
                (L / plik).write_text(oryg)
            wykr = [w for w, v in rek['wyrocznie'].items() if v['wykrycie']]
            rek['status'] = 'WYKRYTY' if wykr else ('NIEWAZNY' if all(v['niewazny'] for v in rek['wyrocznie'].values()) else 'PRZEZYL')
            rek['wykryty_przez'] = wykr
        wynik['mutanty'].append(rek)
        print(mid, rek['status'], rek.get('wykryty_przez'), flush=True)
    (wyj / 'wynik.json').write_text(json.dumps(wynik, indent=1, ensure_ascii=False))
    n = sum(1 for m in wynik['mutanty'] if m['status'] == 'WYKRYTY')
    print(f'[MUTANTY LOADER-OWN-FIX] wykryte {n}/{len(MUTANTY)}')
    return 0 if n == len(MUTANTY) else 1


if __name__ == '__main__':
    sys.exit(main())
