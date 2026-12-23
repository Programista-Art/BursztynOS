#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-SAFE: skupiona kampania mutacyjna kontraktu wlasnosci backingu VirtIO-GPU (host, sekwencyjnie).

Kazdy mutant przywraca JEDEN defekt w kodzie PRODUKCYJNYM sterowniki/virtio/virtio_gpu.cpp. Silnik (lustro, uruchom,
klasyfikacja) z mutanty_boot_safe.py, budowa test-virtio-pci z mutanty_virtio_r.py; repozytorium nietkniete.
Wyrocznie:
  V  test-virtio-pci (g++-13, ASan/UBSan): obiekty bazowe w lustrze, mutant = przebudowa virtio_gpu.cpp i linkowanie;
     przypadki test_gpu_safe_* oraz regresja GPU (WYBRANE), kazdy w osobnym procesie (BURSZTYN_HOST_TEST_DOKLADNIE).
     Wykrycie behawioralne: asercja przypadku albo naruszenie niezaleznej wyroczni urzadzenia (gpu_wyrocznia_backingu.h).
  K  skladnia jadra (x86_64-linux-gnu-g++-13 -fsyntax-only) - tylko klasyfikacja NIEWAZNY
Blad kompilacji, TIMEOUT i blad infrastruktury NIE sa wykryciem.
Uzycie: mutanty_gpu_safe.py KATALOG_WYJSCIA [--tylko ID,...]
"""
import json
import pathlib
import shutil
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import mutanty_boot_safe as MB  # noqa: E402
import mutanty_virtio_r as MV  # noqa: E402

GP = 'sterowniki/virtio/virtio_gpu.cpp'
WYBRANE = [
    'test_gpu_safe_s1_has_error_przed_sprzataniem', 'test_gpu_safe_s1_detach_odrzucony', 'test_gpu_safe_s1_detach_timeout',
    'test_gpu_safe_s1_detach_znieksztalcona', 'test_gpu_safe_s1_detach_nieoczekiwana', 'test_gpu_safe_s1_detach_obce_id',
    'test_gpu_safe_s1_detach_bez_fence', 'test_gpu_safe_s1_detach_nieaktualny_fence', 'test_gpu_safe_s2_rollback_nierozstrzygniety', 'test_gpu_safe_s2_rollback_has_error',
    'test_gpu_safe_s3_attach_timeout_wykonany', 'test_gpu_safe_s3_attach_timeout_opozniony',
    'test_gpu_safe_s3_attach_spozniony_w_terminie', 'test_gpu_safe_s3_attach_odrzucony',
    'test_gpu_safe_s3_attach_odrzucony_po_wykonaniu', 'test_gpu_safe_s3_attach_obce_id_i_znieksztalcona',
    'test_gpu_safe_s4_scanout_i_detach_nieudane', 'test_gpu_safe_s4_scanout_nieudany_detach_ok',
    'test_gpu_safe_s5_kursor_attach_timeout', 'test_gpu_safe_s5_kursor_create_odrzucony', 'test_gpu_safe_reset_niepotwierdzony',
    'test_gpu_safe_reset_potwierdzony_odmowa_pmm', 'test_gpu_safe_pelna_struktura', 'test_gpu_safe_pojemnosc_i_blokada',
    'test_gpu_safe_zwykly_cykl',
    'test_virtio_gpu_confirmation_lifecycle_and_injected_failures',
]

# (id, plik, wzorzec, zamiana, wyrocznie, wlasnosc)
MUTANTY = [
    ('G1-ignorowany-blad-detach', GP, '    return virtio_gpu_backing_wynik_fence(w, resp, req.hdr.fence_id);\n}',
     '    return w == GpuWynikKomendy::NIE_WYSLANA ? w : GpuWynikKomendy::POTWIERDZONA;\n}', 'VK',
     'DETACH REQUEST IS NOT DETACH CONFIRMATION (odrzucony/nierozstrzygniety DETACH nie konczy dostepu)'),
    ('G2-timeout-jako-odrzucenie-attach', GP,
     '        GpuSpinLockGuard guard(drv->lock);\n        bool dostep_zakonczony = w_attach == GpuWynikKomendy::NIE_WYSLANA;',
     '        GpuSpinLockGuard guard(drv->lock);\n        bool dostep_zakonczony = w_attach != GpuWynikKomendy::POTWIERDZONA;',
     'VK', 'ATTACH TIMEOUT IS NOT ATTACH REJECTION (nieudany ATTACH nie dowodzi braku przylaczenia)'),
    ('G3-zwolnienie-przy-has-error', GP, '    bool dostep_zakonczony = sprzet_zresetowany;\n    if (!drv->has_error&&!sprzet_zresetowany) {',
     '    bool dostep_zakonczony = sprzet_zresetowany || drv->has_error;\n    if (!drv->has_error&&!sprzet_zresetowany) {',
     'VK', 'has_error nie jest uprawnieniem do zwolnienia'),
    ('G4-zadanie-resetu-jako-potwierdzenie', GP, '    if (!reset_confirmed) {\n        gpu_klog("[VIRTIO-GPU] OSTRZEZENIE: Reset sprzetu niepotwierdzony',
     '    if (false) {\n        gpu_klog("[VIRTIO-GPU] OSTRZEZENIE: Reset sprzetu niepotwierdzony', 'VK',
     'DEVICE STOP REQUEST IS NOT DMA QUIESCENCE (zadanie resetu != potwierdzony reset)'),
    ('G5-utrata-tozsamosci-zatrzymania', GP,
     '        virtio_gpu_backing_zapisz_locked(drv, GpuBackingStan::DOSTEP_MOZLIWY, resource_id, vaddr, frames, pages, entries, nr_entries);\n',
     '', 'VK', 'tozsamosc zatrzymanego backingu zachowana (zasob, VA, ramki, rozmiar, stan)'),
    ('G6-nadpisanie-terminalnego-slotu', GP,
     '    if (drv->backing_zatrzymanych > 0 || drv->fb_vaddr || drv->old_fb_vaddr || drv->cursor_vaddr) {',
     '    if (false) {', 'VK', 'virtio_gpu_init nie zeruje rekordow i nie restartuje urzadzenia z nierozwiazanym backingiem'),
    ('G7-ponowienie-terminalnego-zwolnienia', GP, '        if (b.stan == GpuBackingStan::DOSTEP_MOZLIWY) {',
     '        if (b.stan != GpuBackingStan::PUSTY) {', 'VK',
     'CONFIRMED RESET IS NOT AUTHORIZATION TO RETRY TERMINAL PMM RELEASE'),
    ('G8-obce-zakonczenie-przyjete', GP, '    if (popped != head) return GpuCompletion::Corrupt;\n', '', 'VK',
     'nieaktualne/obce zakonczenie (inny lancuch) nie potwierdza polecenia'),
    ('G9-brak-echa-fence-przyjety', GP, '    if ((resp.flags & VIRTIO_GPU_FLAG_FENCE) == 0 || resp.fence_id != fence_id) {',
     '    if (false) {', 'VK', 'odpowiedz bez echa FENCE/fence_id nie dowodzi zakonczenia przetwarzania'),
    ('G10-nieaktualny-fence-przyjety', GP, '    if ((resp.flags & VIRTIO_GPU_FLAG_FENCE) == 0 || resp.fence_id != fence_id) {',
     '    if ((resp.flags & VIRTIO_GPU_FLAG_FENCE) == 0) {', 'VK',
     'zakonczenie z fence_id innego (wczesniejszego) polecenia nie potwierdza biezacego'),
]


def wyrocznia(w, L, rob, mut_plik=None):
    if w == 'V':
        st, o = MV.zbuduj_v(L, rob, mut_plik)
        if st != 'OK':
            return st, o
        najgorszy, ogon = 'PASS', ''
        for t in WYBRANE:
            env = dict(MB.SAN_ENV, BURSZTYN_HOST_TEST_DOKLADNIE=t)
            kod, o = MB.uruchom([str(rob / 't-v')], L, env)
            if kod == 0 and '[RUN] ' + t not in o:
                kod, o = 'INFRA', f'przypadek {t} nie uruchomiony: ' + o
            r = ('PASS' if kod == 0 else 'ASERCJA' if kod == 1 else 'SANITYZER' if kod in (86, 87)
                 else 'TIMEOUT' if kod == 'TIMEOUT' else 'INFRA')
            if r == 'SANITYZER':
                # Potwierdzenie behawioralne (diagnostyka, nie zmienia klasyfikacji): ten sam przypadek bez LSan.
                k2, o2 = MB.uruchom([str(rob / 't-v')], L, dict(env, ASAN_OPTIONS='detect_leaks=0:exitcode=86'))
                o = o + f'\n[BEHAWIORALNIE bez LSan: rc={k2} asercja={"[FAIL]" in o2} naruszenie={"NARUSZEN" in o2}] ' + \
                    ' '.join(x for x in o2.splitlines() if '[FAIL]' in x)[:400]
            if r != 'PASS' and najgorszy == 'PASS':
                najgorszy, ogon = r, f'{t}: ' + o
        return najgorszy, ogon
    if w == 'K':
        fl = (MB.KORZEN / '.brb-build/6s5a-shm/kernel_cxxflags.txt').read_text().split()
        kod, o = MB.uruchom(['x86_64-linux-gnu-g++-13', *fl, '-Os', '-fsyntax-only', GP], L)
        if kod != 0:
            return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        return 'PASS', ''
    raise ValueError(w)


def main(argv):
    wyj = pathlib.Path(argv[0]).resolve()
    tylko = set(argv[2].split(',')) if len(argv) > 2 and argv[1] == '--tylko' else None
    wyj.mkdir(parents=True, exist_ok=True)
    L = wyj / 'lustro'
    rob = wyj / 'rob'
    rob.mkdir(exist_ok=True)
    MB.lustro(L)
    for m in MUTANTY:
        n = (L / m[1]).read_text().count(m[2])
        if n != 1:
            print(f'[MUT] wzorzec {m[0]} wystepuje {n}x w {m[1]} - kampania przerwana')
            return 2
    baza = {}
    for w in 'VK':
        t0 = time.time()
        baza[w] = wyrocznia(w, L, rob)[0]
        print(f'[MUT] baza {w}: {baza[w]} ({time.time() - t0:.1f}s)', flush=True)
    if any(v != 'PASS' for v in baza.values()):
        print('[MUT] linia bazowa nie jest PASS - kampania przerwana')
        return 2
    wyniki = []
    for (mid, plik, wz, zam, wyr, wlasnosc) in MUTANTY:
        if tylko and mid not in tylko:
            continue
        p = L / plik
        org = p.read_text()
        p.write_text(org.replace(wz, zam, 1))
        t0 = time.time()
        r = {}
        try:
            for w in wyr:
                r[w] = wyrocznia(w, L, rob, plik)
        finally:
            p.write_text(org)
        if 'K' in wyr and r.get('K', ('',))[0] == 'PASS':
            r.pop('K')
        kl = MB.klasyfikuj(r)
        wyniki.append({'id': mid, 'plik': plik, 'wlasnosc': wlasnosc, 'klasyfikacja': kl,
                       'wyrocznie': {k: v[0] for k, v in r.items()}, 'czas_s': round(time.time() - t0, 1),
                       'ogon': {k: v[1][-600:] for k, v in r.items() if v[0] != 'PASS'}})
        print(f'[MUT] {mid:40s} {kl:17s} {wyniki[-1]["wyrocznie"]} {wyniki[-1]["czas_s"]}s', flush=True)
    podsum = {}
    for x in wyniki:
        podsum[x['klasyfikacja']] = podsum.get(x['klasyfikacja'], 0) + 1
    (wyj / 'wyniki.json').write_text(json.dumps({'baza': baza, 'podsumowanie': podsum, 'mutanty': wyniki}, indent=1,
                                                ensure_ascii=False))
    print(f'[MUT] PODSUMOWANIE: {podsum}')
    shutil.rmtree(rob, ignore_errors=True)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
