#!/usr/bin/env python3
"""Faza 6-S.5a-LOADER-OWN-FIX: wykonanie PRODUKCYJNEJ funkcji scheduler_rezerwacja_loadera_terminalna na hoscie.

Wycina z jadro/bws/scheduler.cpp fragmenty BEZ ZMIAN (rekord ZasobyDoZwolnienia, kolejki zdarzen, odczyt/zapis stanu,
warunek uruchamialnosci, budzenie po timeoucie/myszy/klawiaturze, usuwanie zdarzen, zadanie zakonczenia, reaper
posprzataj_zakonczone_procesy z deklaracjami hookow, logi i sama funkcja przejecia), sprawdza, ze kazdy fragment jest bajtowym podciagiem zrodla, zapisuje je do KATALOG/wyciag_*.inc
z manifestem SHA-256, kompiluje testy/test_6s5a_loader_own_fix_scheduler_host.cpp (g++-13, ASan/UBSan) i uruchamia.
Zastepowane sa wylacznie: prymitywy IRQ (pushfq/cli/sti), odczyt CR3, klog_serial, HPET (pcm_sched_now -> 0) oraz
operacje zewnetrzne reapera (hooki BWS/GUI/PCM/SHM, VMM, translacja, stos Ring 0, FPU) jako rejestratory wywolan.
Uzycie: python3 -I testy/test_6s5a_loader_own_fix_scheduler.py KATALOG_WYJSCIA
"""
import hashlib
import os
import pathlib
import subprocess
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
ZRODLO = KORZEN / 'jadro/bws/scheduler.cpp'


def blok(src, poczatek, z_srednikiem=False):
    """Fragment od `poczatek` do zamykajacej klamry pierwszego bloku (pomija napisy, znaki i komentarze)."""
    i = src.index(poczatek)
    assert src.count(poczatek) == 1, poczatek
    j = src.index('{', i)
    g, k = 0, j
    while True:
        c = src[k]
        if src.startswith('//', k):
            k = src.index('\n', k)
            continue
        if src.startswith('/*', k):
            k = src.index('*/', k) + 2
            continue
        if c in '"\'':
            k += 1
            while src[k] != c:
                k += 2 if src[k] == '\\' else 1
        elif c == '{':
            g += 1
        elif c == '}':
            g -= 1
            if g == 0:
                k += 1
                break
        k += 1
    if z_srednikiem:
        k = src.index(';', k) + 1
    return src[i:k]


def zakres(src, poczatek, koniec):
    i = src.index(poczatek)
    assert src.count(poczatek) == 1, poczatek
    k = src.index(koniec, i) + len(koniec)
    return src[i:k]


def main():
    wyj = pathlib.Path(sys.argv[1]).resolve()
    wyj.mkdir(parents=True, exist_ok=True)
    src = ZRODLO.read_text()
    grupy = {
        # Deklaracje hookow (slabych) reapera - bez zmian; definicje-zastepstwa w tescie hosta.
        'wyciag_hooki.inc': [
            zakres(src, 'extern "C" bool pcm_posprzataj_proces(', ';'),
            zakres(src, '/* Faza 6-S.4: zniszczenie z jawnym wynikiem',
                   'extern "C" void bws_gui_zwolnij_mysz_procesu(\n    int pid\n) __attribute__((weak));'),
        ],
        'wyciag_rekord.inc': [
            zakres(src, 'static bool jawne_czekanie_sieci[MAKS_PROCESOW]{};', ';'),
            zakres(src, 'constexpr uint32_t ROZMIAR_KOLEJKI_ZDARZEN = 128;', 'KolejkaZdarzen kolejki_zdarzen[MAKS_PROCESOW] = {};'),
            zakres(src, 'struct ZasobyDoZwolnienia {', '] = {};'),
            blok(src, 'static inline int odczytaj_stan_procesu('),
            blok(src, 'static inline void ustaw_stan_procesu('),
            blok(src, 'static inline bool pid_poprawny('),
            blok(src, 'static inline bool pid_uzytkownika('),
            blok(src, 'static bool cr3_poprawne('),
            blok(src, 'static bool stos_jadra_procesu_poprawny('),
            blok(src, 'static bool proces_moze_byc_uruchomiony('),
            blok(src, 'static inline uint64_t pcm_sched_now('),
            blok(src, 'static bool tick_osiagnal_termin('),
            blok(src, 'static void obsluz_timeouty_myszy('),
            blok(src, 'extern "C" void WybudzProcesyOczekujaceNaMysz('),
            blok(src, 'void scheduler_usun_zdarzenia_procesu(int pid) {'),
            blok(src, 'extern "C" void scheduler_wybudz_klawiature() {'),
            blok(src, 'static int zazadaj_zakonczenia_impl('),
        ],
        # Reaper (odroczone sprzatanie) z logiem bledu terminalnego - bez zmian.
        'wyciag_reaper.inc': [
            blok(src, '__attribute__((noinline, cold)) static void zglos_blad_terminalny_sprzatania('),
            zakres(src, 'static bool g_niespojnosc_sprzatania_zgloszona[MAKS_PROCESOW] = {};', ';'),
            blok(src, '__attribute__((noinline, cold)) static void zglos_niespojnosc_sprzatania('),
            blok(src, 'static void posprzataj_zakonczone_procesy('),
        ],
        'wyciag_przejecie.inc': [
            zakres(src, 'static_assert(SprzatanieProcesu::RezerwacjaTerminalna::STAN_REZERWACJI', ');'),
            blok(src, '__attribute__((noinline, cold)) static void zglos_rezerwacje_terminalna('),
            blok(src, '__attribute__((noinline, cold)) static void zglos_odmowe_rezerwacji('),
            blok(src, 'extern "C" bool scheduler_rezerwacja_loadera_terminalna('),
        ],
    }
    manifest = [f'{hashlib.sha256(src.encode()).hexdigest()}  jadro/bws/scheduler.cpp']
    for nazwa, fragmenty in grupy.items():
        for f in fragmenty:
            if src.find(f) < 0:
                raise SystemExit('BLAD: fragment nie jest bajtowym podciagiem zrodla')
            manifest.append(f'{hashlib.sha256(f.encode()).hexdigest()}  {nazwa}: {f.splitlines()[0][:90]}')
        (wyj / nazwa).write_text('\n\n'.join(fragmenty) + '\n')
    (wyj / 'wyciag.sha256').write_text('\n'.join(manifest) + '\n')
    print(f'wyciag: {sum(len(v) for v in grupy.values())} fragmentow, identycznych bajtowo ze zrodlem')
    hi = ('-I. -Ijadro/arch -Ijadro/mm -Ijadro/fs -Ijadro/bws -Ijadro/gui -Ijadro/siec -Ijadro/aktualizacja -Ijadro/diag '
          '-Ijadro/rdzen -Isterowniki/pci -Isterowniki/virtio -Isterowniki/czas -Isterowniki/platforma '
          '-Isterowniki/magazyn -Isterowniki/grafika -Isterowniki/siec -Isterowniki/wejscie -Isterowniki').split()
    binarny = wyj / 'test-scheduler-przejecie'
    subprocess.run(['g++-13', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', '-fno-omit-frame-pointer', f'-I{wyj}', *hi,
                    'testy/test_6s5a_loader_own_fix_scheduler_host.cpp', '-o', str(binarny)], cwd=KORZEN, check=True)
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
    r = subprocess.run([str(binarny)], cwd=KORZEN, env=env)
    binarny.unlink()
    return r.returncode


if __name__ == '__main__':
    sys.exit(main())
