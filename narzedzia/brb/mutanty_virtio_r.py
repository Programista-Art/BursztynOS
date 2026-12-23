#!/usr/bin/env python3
"""Faza 6-S.5a-VIRTIO-R: skupiona kampania mutacyjna kontraktu wlasnosci deskryptora DMA (host, sekwencyjnie).

Kazdy mutant przywraca JEDEN defekt (albo oslabia jedna wlasnosc korekty) w kodzie PRODUKCYJNYM: nadpisanie
deskryptora, ponowienie terminalnego zwolnienia, prawo zwolnienia z kopii, wyzerowanie wycofania, brak wyciszenia,
porzucenie deskryptora w sterowniku, restart urzadzenia terminalnego, wybor slotu ze stosem terminalnym.
Silnik (lustro, uruchom, klasyfikacja) z mutanty_boot_safe.py; repozytorium nietkniete. Kampanie historyczne
(mutanty_boot_safe*.py) NIE sa powtarzane.
Wyrocznie:
  V  test-virtio-pci (g++-13, ASan/UBSan): obiekty bazowe w lustrze, mutant = przebudowa JEDNEJ jednostki i linkowanie;
     wybrane przypadki (WYBRANE), kazdy w osobnym procesie (BURSZTYN_HOST_TEST_DOKLADNIE) - budzet pamieci
  Q  testy/test_6s5a_virtio_r_host.cpp (loader + produkcyjny stos_jadra.cpp)
  R  testy/test_6s5a_boot_safe_r_host.cpp (produkcyjny dma.cpp, wynik PMM wymuszany)
  X  test-xhci-physical-mouse-host (produkcyjny xhci.cpp + enumeracja)
  S  testy/test_6s5a_virtio_r_struktura.py
  K  skladnia jadra (x86_64-linux-gnu-g++-13 -fsyntax-only) - tylko klasyfikacja NIEWAZNY
Klasyfikacja jak w mutanty_boot_safe.py: blad kompilacji, TIMEOUT i blad infrastruktury NIE sa wykryciem.
Uzycie: mutanty_virtio_r.py KATALOG_WYJSCIA [--tylko ID,...]
"""
import json
import pathlib
import shutil
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import mutanty_boot_safe as MB  # noqa: E402

DM = 'sterowniki/dma.cpp'
VP = 'sterowniki/virtio/virtio_pci.cpp'
VQ = 'sterowniki/virtio/virtqueue.cpp'
BL = 'sterowniki/virtio/virtio_blk.cpp'
NT = 'sterowniki/virtio/virtio_net.cpp'
XH = 'sterowniki/usb/xhci.cpp'
XE = 'sterowniki/usb/xhci_enumeration.inc'
AC = 'sterowniki/dzwiek/ac97.cpp'
WS = 'jadro/fs/wybor_slotu_procesu.h'
LD = 'jadro/fs/loader.cpp'
K_PLIKI = [DM, VP, VQ, BL, NT, 'sterowniki/virtio/virtio_gpu.cpp', 'sterowniki/virtio/virtio_input.cpp',
           'sterowniki/virtio/virtio_rng.cpp', XH, AC, LD]
HI = ('-I. -Isterowniki/pci -Isterowniki/virtio -Isterowniki/magazyn -Isterowniki/siec -Isterowniki/wejscie '
      '-Isterowniki/czas -Isterowniki/platforma -Isterowniki/grafika -Isterowniki -Ijadro/arch -Ijadro/mm -Ijadro/fs '
      '-Ijadro/bws -Ijadro/gui -Ijadro/siec -Ijadro/aktualizacja -Ijadro/diag -Ijadro/rdzen').split()
V_FL = ['-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Wpedantic', *HI, '-DBURSZTYN_VIRTIO_HOST_TEST',
        '-DBURSZTYN_PMM_HOST_TEST', '-DBURSZTYN_DMA_HOST_TEST', '-fsanitize=address,undefined', '-pthread']
V_TU = ['sterowniki/pci/pci.cpp', 'jadro/mm/pmm.cpp', DM, VP, VQ, 'sterowniki/virtio/virtio_rng.cpp', BL,
        'sterowniki/siec/network_device.cpp', NT, 'sterowniki/virtio/virtio_gpu.cpp', 'sterowniki/wejscie/input_device.cpp',
        'sterowniki/virtio/virtio_input.cpp', 'sterowniki/usb/usb_hid.cpp', 'sterowniki/wejscie/klawiatura.cpp',
        'testy/test_virtio_pci.cpp']
WYBRANE = ['test_virtio_r_descriptor_states_mock', 'test_virtio_r_quiescence_flag',
           'test_virtio_r_blk_partial_cleanup_and_no_restart', 'test_virtio_r_pmm_backed_driver_lifecycle',
           'test_virtio_r_pmm_stale_descriptor_other_owner', 'test_virtio_r_pmm_terminal_and_anomaly',
           'test_virtio_r_pmm_before_hhdm_rollback', 'test_virtio_r_driver_ok_rejected_reset_before_release',
           'test_virtio_blk_dma_quarantine_on_stuck_reset',
           'test_virtio_net_reset_quarantine_on_stuck_device', 'test_virtio_net_negotiation_and_mac',
           'test_input_installer_pmm_dma_addresses', 'test_virtio_gpu_confirmation_lifecycle_and_injected_failures']
# X_FL = flagi Makefile test-xhci-physical-mouse-host (HOST_INCLUDES + POINTING_HOST_FLAGS bez diagnostyki).
X_FL = ['-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Wpedantic', *HI, '-DBURSZTYN_VIRTIO_HOST_TEST',
        '-fno-omit-frame-pointer', '-DBURSZTYN_XHCI_HOST_TEST', '-DBURSZTYN_IDT_HOST_TEST',
        '-DBURSZTYNDIAGXHCIPHYSICALMOUSE=0', '-ffunction-sections', '-fdata-sections', '-fsanitize=address,undefined']
X_SRC = ['testy/test_xhci_physical_mouse.cpp', 'jadro/arch/idt.cpp', 'sterowniki/pci/pci.cpp',
         'sterowniki/usb/hid_pointer.cpp', 'sterowniki/usb/xhci_ring.cpp', 'sterowniki/wejscie/input_device.cpp']

# (id, plik, wzorzec, zamiana, wyrocznie, wlasnosc)
MUTANTY = [
    # ---------------- kontrakt deskryptora (dma.cpp)
    ('D1-nadpisanie-deskryptora', DM, '    if (!dma_wolny(*out)) { ++g_dma_odmowy_nadpisania; return false; }\n', '',
     'VRSK', 'alokacja nie nadpisuje deskryptora niewolnego (zywego / terminalnego)'),
    ('D2-ponowienie-terminalnego', DM,
     '    if (dma_terminalny(*buffer)) { ++g_dma_odmowy_terminalne; return static_cast<WynikZwolnieniaRamki>(buffer->wynik); }',
     '    if (dma_terminalny(*buffer)) { buffer->stan = DmaStan::ZYWY; }', 'VRSK',
     'brak automatycznego ponowienia zwolnienia terminalnego po zmianie warunkow PMM'),
    ('D3-prawo-z-kopii', DM, '    if (buffer->stan != DmaStan::ZYWY || buffer->wlasciciel != buffer) {',
     '    if (buffer->stan != DmaStan::ZYWY) {', 'VRSK', 'STALE IDENTITY IS NOT RELEASE AUTHORITY (kopia deskryptora)'),
    ('D4-prawo-z-pol', DM, '    if (buffer->stan != DmaStan::ZYWY || buffer->wlasciciel != buffer) {',
     '    if (buffer->stan == DmaStan::PUSTY && !buffer->physical_address) {', 'VRSK',
     'deskryptor odtworzony z pol nie ma prawa zwolnienia (nie tylko JUZ_WOLNA)'),
    ('D5-wycofanie-zerowane', DM, '        rozlicz(out, PmmZwolnijCiagleRamki(address, pages));\n        return false;',
     '        (void)PmmZwolnijCiagleRamki(address, pages);\n        *out = {};\n        return false;', 'VRSK',
     'wycofanie przydzialu nieprzyjete przez PMM zostaje w deskryptorze (tozsamosc)'),
    ('D6-przeniesienie-bez-prawa', DM, '    cel->wlasciciel = zywy ? cel : nullptr;',
     '    cel->wlasciciel = zywy ? zrodlo : nullptr;', 'VSK', 'przeniesienie przenosi prawo zwolnienia do celu'),
    # ---------------- wyciszenie VirtIO
    ('V1-brak-kontroli-wyciszenia', VQ, '    if (dev && !virtio_pci_dma_wyciszone(dev)) {', '    if (false) {', 'VSK',
     'DEVICE STOP REQUEST IS NOT DMA QUIESCENCE'),
    ('V2-driver-ok-bez-flagi', VP, '    if (status & VIRTIO_STATUS_DRIVER_OK) dev->dma_moze_byc_aktywne = true;', '',
     'VSK', 'zapis DRIVER_OK = DMA mozliwe'),
    ('V3-flaga-czyszczona-zawsze', VP, '    if (s == 0) dev->dma_moze_byc_aktywne = false;',
     '    dev->dma_moze_byc_aktywne = false;', 'VSK', 'wyciszenie = odczytany status 0, nie dowolny odczyt'),
    ('V4-brak-parkowania', VQ,
     '    if (dma_przenies(&dev->dma_zatrzymane[dev->dma_zatrzymanych], buffer)) ++dev->dma_zatrzymanych;', '',
     'VK', 'tozsamosc zatrzymanego bufora zachowana u wlasciciela (urzadzenie)'),
    ('V5-terminalne-przydziela', VQ, '    if (!out || (dev && dev->dma_terminalny)) return false;',
     '    if (!out) return false;', 'VSK', 'urzadzenie terminalne nie dostaje nowych zasobow DMA'),
    ('V6-probe-zeruje-park', VP,
     '    if (dev->dma_terminalny || dev->dma_zatrzymanych) return false;   // VIRTIO-R: nie zerujemy zaparkowanych deskryptorow\n',
     '', 'VSK', 'ponowny probe nie kasuje zaparkowanych deskryptorow'),
    ('V7-blk-wynik-ignorowany', BL, '            dma_ok = blk_dma_free(drv->dev, &drv->ctrl_dma) && dma_ok;',
     '            (void)blk_dma_free(drv->dev, &drv->ctrl_dma);', 'VK', 'RETAINED OWNERSHIP IS NOT SUCCESSFUL RELEASE'),
    ('V8-net-odrzucenie-bez-resetu', NT,
     '        drv->dev = dev;   // VIRTIO-R: zapis DRIVER_OK mogl uaktywnic DMA - potwierdzony reset przed zwolnieniem\n',
     '', 'VSK', 'odrzucenie DRIVER_OK: reset przed zwolnieniem'),
    ('V9-blk-odrzucenie-bez-resetu', BL, '        (void)virtio_pci_reset(dev);\n        virtqueue_destroy(drv->vq);',
     '        virtqueue_destroy(drv->vq);', 'VSK', 'odrzucenie DRIVER_OK: reset przed zwolnieniem'),
    # ---------------- xHCI
    ('X1-free-device-zeruje', XH,
     '    if(!ok){d.dma_terminalny=true;wypisz_log("[xHCI-ERR] DMA urzadzenia zatrzymane terminalnie; slot nie jest zerowany.");return false;}',
     '    if(!ok){d.dma_terminalny=true;}', 'XSK', 'slot z DMA niezwolnionym nie jest zerowany'),
    ('X2-interface-storage-mimo-bledu', XH, '    if(ok)ok=dma_zwolnij_potwierdzone(&d.interface_storage);',
     '    ok=dma_zwolnij_potwierdzone(&d.interface_storage)&&ok;', 'XSK',
     'pamiec extra_hid nie jest zwalniana, gdy pierscienie HID w niej opisane sa zatrzymane'),
    ('X3-enumeracja-bez-bezpiecznego-stanu', XE,
     '    if(!safe_to_free || !dma_zwolnij_potwierdzone(&xhc.enumeration.data)) zachowaj_dane_enumeracji(xhc);',
     '    if(!dma_zwolnij_potwierdzone(&xhc.enumeration.data)) zachowaj_dane_enumeracji(xhc);', 'XSK',
     'bufor enumeracji zwalniany tylko w bezpiecznym stanie'),
    ('X4-kontroler-terminalny-enumeruje', XH, '    if(c.dma_terminalny)return false;   // VIRTIO-R: brak restartu kontrolera z zasobami terminalnymi\n',
     '', 'XSK', 'brak restartu kontrolera z zasobami terminalnymi'),
    # ---------------- AC97
    ('A1-ac97-wynik-ignorowany', AC,
     '            if (!dma_zwolnij_potwierdzone(&deskryptory[i])) dma_terminalne = true;   // deskryptor zostaje w platformie',
     '            (void)dma_zwolnij_potwierdzone(&deskryptory[i]);', 'SK',
     'AC97: zwolnienie niepotwierdzone czyni platforme terminalna'),
    # ---------------- loader
    ('L1-slot-stosu-terminalny-wybierany', WS,
     '        if (czy_stos_terminalny(i)) continue;', '        if (false && czy_stos_terminalny(i)) continue;',
     'QK', 'PID ze stosem terminalnym nie jest wybierany'),
    ('L2-nizszy-slot-blokuje', WS, '        if (czy_stos_terminalny(i)) continue;', '        if (czy_stos_terminalny(i)) return -1;',
     'QK', 'nizszy slot terminalny nie blokuje utworzenia procesu'),
    ('L3-loader-bez-kontroli', LD, '        [](int i) { return stos_jadra_slot_terminalny(i); });',
     '        [](int) { return false; });', 'SK', 'loader uzywa produkcyjnej kontroli slotu stosu'),
]


def v_obj(tu):
    return tu.replace('/', '_').replace('.cpp', '.o')


def zbuduj_v(L, rob, mut_plik=None):
    baza = rob / 'v-baza'
    baza.mkdir(exist_ok=True)
    objs = []
    for tu in V_TU:
        o = baza / v_obj(tu)
        if tu == mut_plik:
            o = rob / ('mut-' + v_obj(tu))
            o.unlink(missing_ok=True)
        if not o.exists():
            kod, out = MB.uruchom(['g++-13', *V_FL, '-c', tu, '-o', str(o)], L, limit=1800)
            if kod != 0:
                return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), out
        objs.append(str(o))
    b = rob / 't-v'
    kod, out = MB.uruchom(['g++-13', '-fsanitize=address,undefined', '-pthread', *objs, '-o', str(b)], L, limit=900)
    if kod != 0:
        return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), out
    return 'OK', ''


def wyrocznia(w, L, rob, mut_plik=None):
    if w == 'V':
        if mut_plik and mut_plik not in V_TU and not mut_plik.endswith('.h'):
            return 'PASS', ''   # plik spoza jednostek testu (nie dotyczy)
        st, o = zbuduj_v(L, rob, mut_plik)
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
            if r != 'PASS' and najgorszy == 'PASS':
                najgorszy, ogon = r, f'{t}: ' + o
        return najgorszy, ogon
    if w == 'Q':
        b = rob / 't-q'
        kod, o = MB.uruchom(['g++-13', *MB.BF, '-Wno-shadow', *HI, 'testy/test_6s5a_virtio_r_host.cpp', '-o', str(b)], L)
        if kod != 0:
            return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        kod, o = MB.uruchom([str(b)], L, MB.SAN_ENV)
    elif w == 'R':
        b = rob / 't-r'
        kod, o = MB.uruchom(['g++-13', *MB.BF, '-I.', '-Ijadro/mm', 'testy/test_6s5a_boot_safe_r_host.cpp', '-o', str(b)], L)
        if kod != 0:
            return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        kod, o = MB.uruchom([str(b)], L, MB.SAN_ENV)
    elif w == 'X':
        b = rob / 't-x'
        kod, o = MB.uruchom(['g++-13', *X_FL, *X_SRC, '-Wl,--gc-sections', '-o', str(b)], L, limit=900)
        if kod != 0:
            return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        kod, o = MB.uruchom([str(b)], L, {'ASAN_OPTIONS': 'detect_leaks=1:halt_on_error=1:exitcode=86',
                                          'UBSAN_OPTIONS': 'halt_on_error=1:exitcode=87'})
        # CHECK w pointing_host_stubs.h: wypisuje 'FAIL plik:linia: warunek' i std::abort() -> rc -6 = asercja testu.
        if kod == -6 and 'FAIL testy/' in o:
            kod = 1
    elif w == 'S':
        kod, o = MB.uruchom([sys.executable, '-I', 'testy/test_6s5a_virtio_r_struktura.py'], L)
    elif w == 'K':
        fl = (MB.KORZEN / '.brb-build/6s5a-shm/kernel_cxxflags.txt').read_text().split()
        for f in K_PLIKI:
            kod, o = MB.uruchom(['x86_64-linux-gnu-g++-13', *fl, '-Os', '-fsyntax-only', f], L)
            if kod != 0:
                return ('TIMEOUT' if kod == 'TIMEOUT' else 'KOMPILACJA'), o
        return 'PASS', ''
    else:
        raise ValueError(w)
    if kod == 0:
        return 'PASS', o
    if kod == 1:
        return 'ASERCJA', o
    if kod in (86, 87):
        return 'SANITYZER', o
    if kod == 'TIMEOUT':
        return 'TIMEOUT', o
    return 'INFRA', f'kod {kod}: ' + o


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
    for w in 'VQRXSK':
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
