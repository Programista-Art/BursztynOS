#!/usr/bin/env python3
"""6-S.5a-GPU-NATIVE-PREP: nakladka diagnostyczna natywnej walidacji VirtIO-GPU na IZOLOWANA kopie zrodel (git archive).

    zastosuj_latke_g.py KATALOG --scenariusz GPU1

GPU1 = jedyny scenariusz (pozytywny, bez wstrzykniec). Kazda kotwica musi wystapic DOKLADNIE raz, inaczej blad i brak
zmian w jakimkolwiek pliku (zmiany liczone w pamieci, zapis dopiero po pomyslnym dopasowaniu wszystkich).
Zmieniane pliki kopii: jadro/rdzen/kernel.cpp (definicja rekordu + sterownik scenariusza w miejscu trybu testowego GPU)
oraz sterowniki/virtio/virtio_gpu.cpp (haki OBSERWACJI w galezi jadra; zadna decyzja nie jest zmieniana).
Do kopii trafiaja: pliki nakladki (narzedzia/fixtures/diag6s5a_g/*.h, *.inc) oraz wygenerowany diag6s5ag_scenariusz.h.
Wynik: KATALOG/.diag6s5ag.json (scenariusz, zmienione pliki z sumami SHA-256 przed/po, sumy plikow nakladki).
Nie dotyka repozytorium roboczego. Odmawia, gdy KATALOG jest repozytorium git albo nakladka jest juz obecna
(takze nakladka FAIL-PREP: jeden artefakt = jedna nakladka).

6-S.5a-GPU-NATIVE-FINAL (artefakt GPU1-R, rekord wersja 2): trzy dodatkowe kotwice virtio_gpu.cpp - kasowanie zapisu
zakonczenia na poczatku virtio_gpu_execute_locked (G_EXE), zapis zakonczenia na wejsciu
virtio_gpu_finish_completion_locked (G_FIN) - oraz zmieniona kotwica petli potwierdzenia resetu (G_RP): jedyny odczyt
statusu przypisany do zmiennej lokalnej, ktora steruje TA SAMA decyzja i trafia do dowodu (zadnego drugiego odczytu).
Zadna kotwica nie zmienia polecenia, odpowiedzi, wyniku, decyzji backingu ani PMM.
"""
import argparse
import hashlib
import json
import pathlib
import shutil
import sys

TU = pathlib.Path(__file__).resolve().parent
NAKLADKA = 'narzedzia/fixtures/diag6s5a_g'
NAKLADKA_F = 'narzedzia/fixtures/diag6s5a_f'
PLIKI_NAKLADKI = ('diag6s5ag_wspolne.h', 'diag6s5ag_virtio_gpu.inc', 'diag6s5ag_kernel.inc')
SCENARIUSZE = {'GPU1': 1}
INC = '#include "' + NAKLADKA + '/'

# ------------------------------------------------------------------------------------------------ kernel.cpp
# naglowek wspolny (definiuje BURSZTYN_DIAG_6S5A_G) PRZED nakladka jadra, ktorej tresc jest pod #if tego makra
K_DEF = ('/*\n * Faza R1B: dwa wejscia, jeden potok inicjalizacji.\n',
         INC + 'diag6s5ag_wspolne.h"\n' + INC + 'diag6s5ag_kernel.inc"\n/*\n * Faza R1B: dwa wejscia, jeden potok inicjalizacji.\n')
K_GPU = ('    const uint32_t virtio_gpu_count = virtio_gpu_probe_and_init();\n'
         '    BootTiming::mark("graphics probe end");\n'
         '    if (virtio_gpu_count > 0) {\n'
         '        VirtioGpuDriver* gpu_drv = virtio_gpu_get_driver(0);\n'
         '        if (gpu_drv && gpu_drv->initialized) {\n'
         '            if (tryb_testowy) {\n',
         '    const uint32_t virtio_gpu_count = virtio_gpu_probe_and_init();\n'
         '    BootTiming::mark("graphics probe end");\n'
         '    Diag6s5aG::sonda(virtio_gpu_count);   // 6-S.5a-GPU-NATIVE-PREP, wylacznie wariant diagnostyczny\n'
         '    if (virtio_gpu_count > 0) {\n'
         '        VirtioGpuDriver* gpu_drv = virtio_gpu_get_driver(0);\n'
         '        if (gpu_drv && gpu_drv->initialized) {   // 6-S.5a-GPU-NATIVE-PREP: scenariusz GPU1 raz, bez ponowien\n'
         '            Diag6s5aG::przebieg(gpu_drv, tryb_testowy);\n'
         '            gpu_drv = virtio_gpu_get_driver(0);\n'
         '        }\n'
         '        if (gpu_drv && gpu_drv->initialized) {\n'
         '            if (tryb_testowy) {\n')

# ------------------------------------------------------------------------------------------------ virtio_gpu.cpp
G_INC = ('#define gpu_klog klog_serial\n',
         '#define gpu_klog klog_serial\n' + INC + 'diag6s5ag_virtio_gpu.inc"   // 6-S.5a-GPU-NATIVE-PREP: haki obserwacji\n')
G_ALOK = ('    void* va = bufor_grafiki_alokuj_strony(total_bytes, out_frames, max_pages, out_page_count);\n'
          '    if (!va) return false;\n    *out_vaddr = va;\n    return true;\n',
          '    void* va = bufor_grafiki_alokuj_strony(total_bytes, out_frames, max_pages, out_page_count);\n'
          '    if (!va) return false;\n    *out_vaddr = va;\n'
          '    diag6s5ag_alokacja(va, out_frames, *out_page_count);\n    return true;\n')
G_ZWOL = ('    (void)frames;\n    (void)page_count;\n    return !vaddr || bufor_grafiki_zwolnij_sprawdzone(vaddr);\n',
          '    if (!vaddr) return true;\n'
          '    volatile Diag6s5aGZdarzenie* diag_z = diag6s5ag_zwolnienie_przed(vaddr, frames, page_count);\n'
          '    const bool diag_w = bufor_grafiki_zwolnij_sprawdzone(vaddr);\n'
          '    diag6s5ag_zwolnienie_wynik(diag_z, diag_w);\n    return diag_w;\n')
G_NIEWYSL = ('    if (!virtio_gpu_controlq_ready_locked(drv)) return false;\n\n    /* Bufor polecen jest wolny (IDLE)',
             '    if (!virtio_gpu_controlq_ready_locked(drv)) { diag6s5ag_komenda_niewyslana(req, req_len); return false; }\n\n'
             '    /* Bufor polecen jest wolny (IDLE)')
G_KOM = ('    gpu_memcpy(drv->cmd_vaddr, req, req_len);\n'
         '    return virtio_gpu_execute_locked(drv, req_len, resp_len, false, resp, expected_resp_type);\n',
         '    gpu_memcpy(drv->cmd_vaddr, req, req_len);\n'
         '    GpuWynikKomendy diag_w = GpuWynikKomendy::NIE_WYSLANA;   // wylacznie odczyt wyniku (parametr opcjonalny)\n'
         '    const bool diag_ok = virtio_gpu_execute_locked(drv, req_len, resp_len, false, resp, expected_resp_type, &diag_w);\n'
         '    diag6s5ag_komenda(req, req_len, diag_ok, resp, static_cast<uint8_t>(diag_w));\n'
         '    return diag_ok;\n')
G_ATT = ('                                    &resp, VIRTIO_GPU_RESP_OK_NODATA, wynik);\n'
         '    *wynik = virtio_gpu_backing_wynik_fence(*wynik, resp, fence_id);\n',
         '                                    &resp, VIRTIO_GPU_RESP_OK_NODATA, wynik);\n'
         '    const GpuWynikKomendy diag_przed = *wynik;\n'
         '    *wynik = virtio_gpu_backing_wynik_fence(*wynik, resp, fence_id);\n'
         '    diag6s5ag_backing(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, resource_id, fence_id, resp,\n'
         '                      static_cast<uint8_t>(diag_przed), static_cast<uint8_t>(*wynik));\n')
G_DET = ('    (void)virtio_gpu_execute_locked(drv, sizeof(req), sizeof(resp), false, &resp, VIRTIO_GPU_RESP_OK_NODATA, &w);\n'
         '    return virtio_gpu_backing_wynik_fence(w, resp, req.hdr.fence_id);\n',
         '    (void)virtio_gpu_execute_locked(drv, sizeof(req), sizeof(resp), false, &resp, VIRTIO_GPU_RESP_OK_NODATA, &w);\n'
         '    const GpuWynikKomendy diag_po = virtio_gpu_backing_wynik_fence(w, resp, req.hdr.fence_id);\n'
         '    diag6s5ag_backing(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, resource_id, req.hdr.fence_id, resp,\n'
         '                      static_cast<uint8_t>(w), static_cast<uint8_t>(diag_po));\n'
         '    return diag_po;\n')
G_ROZ = ('                                                   VirtioGpuMemEntry* entries, uint32_t nr_entries, const char* co) {\n'
         '    if (!vaddr) {\n',
         '                                                   VirtioGpuMemEntry* entries, uint32_t nr_entries, const char* co) {\n'
         '    diag6s5ag_rozstrzygniecie(resource_id, vaddr, dostep_zakonczony, pages, 1);\n'
         '    if (!vaddr) {\n')
G_POR = ('        if (b.stan == GpuBackingStan::DOSTEP_MOZLIWY) {\n            if (gpu_fb_free(b.vaddr, b.frames, b.pages)) {\n',
         '        if (b.stan == GpuBackingStan::DOSTEP_MOZLIWY) {\n'
         '            diag6s5ag_rozstrzygniecie(b.resource_id, b.vaddr, true, b.pages, 2);\n'
         '            if (gpu_fb_free(b.vaddr, b.frames, b.pages)) {\n')
G_KUR1 = ('    drv->cursor_inflight = true;\n    /*\n     * The cursor command buffer',
          '    drv->cursor_inflight = true;\n    diag6s5ag_kursor_zlecone(command, command_size);\n'
          '    /*\n     * The cursor command buffer')
G_KUR2 = ('        if (reap()) return true;\n',
          '        if (reap()) { diag6s5ag_kursor_wynik(true); return true; }\n')
G_KUR3 = ('    drv->cursor_faulted = true;\n    return false;\n}\n\nstatic void virtio_gpu_cursor_release_locked',
          '    drv->cursor_faulted = true;\n    diag6s5ag_kursor_wynik(false);\n    return false;\n}\n\n'
          'static void virtio_gpu_cursor_release_locked')
G_RZ = ('        virtio_pci_set_status(drv->dev, VIRTIO_STATUS_RESET);\n',
        '        diag6s5ag_reset_zadanie(reinterpret_cast<uint64_t>(drv->dev), VIRTIO_STATUS_RESET);\n'
        '        virtio_pci_set_status(drv->dev, VIRTIO_STATUS_RESET);\n')
# GPU1-R: ten sam JEDEN odczyt statusu na iteracje; wartosc zapamietana w zmiennej, ktora steruje warunkiem i dowodem
G_RP = ('        while (spin-- > 0) {\n'
        '            if (virtio_pci_get_status(drv->dev) == VIRTIO_STATUS_RESET) {\n'
        '                reset_confirmed = true;\n                break;\n',
        '        while (spin-- > 0) {\n'
        '            const auto diag_status = virtio_pci_get_status(drv->dev);   // jedyny odczyt: decyzja i dowod\n'
        '            diag6s5ag_reset_odczyt(diag_status);\n'
        '            if (diag_status == VIRTIO_STATUS_RESET) {\n'
        '                reset_confirmed = true;\n'
        '                diag6s5ag_reset_potwierdzony(diag_status, spin);\n'
        '                break;\n')
G_RN = ('    if (!reset_confirmed) {\n        gpu_klog("[VIRTIO-GPU] OSTRZEZENIE: Reset sprzetu niepotwierdzony! Kwarantanna DMA.");\n',
        '    if (!reset_confirmed) {\n        diag6s5ag_reset_niepotwierdzony();\n'
        '        gpu_klog("[VIRTIO-GPU] OSTRZEZENIE: Reset sprzetu niepotwierdzony! Kwarantanna DMA.");\n')
# GPU1-R: zakonczenie controlq - kasowanie na poczatku wykonania, zapis na wejsciu walidacji zakonczenia
G_EXE = ('    *wynik = GpuWynikKomendy::NIE_WYSLANA;\n'
         '    const uint32_t cmd_type = static_cast<const VirtioGpuCtrlHdr*>(drv->cmd_vaddr)->type;\n',
         '    *wynik = GpuWynikKomendy::NIE_WYSLANA;\n'
         '    diag6s5ag_zakonczenie_kasuj();\n'
         '    const uint32_t cmd_type = static_cast<const VirtioGpuCtrlHdr*>(drv->cmd_vaddr)->type;\n')
G_FIN = ('                                                bool* device_rejected) {\n    *device_rejected = false;\n',
         '                                                bool* device_rejected) {\n    *device_rejected = false;\n'
         '    diag6s5ag_zakonczenie(drv->cmd_vaddr, VIRTIO_GPU_CMD_REQ_MAX_SIZE,\n'
         '                          static_cast<const uint8_t*>(drv->cmd_vaddr) + VIRTIO_GPU_CMD_RESP_OFFSET,\n'
         '                          VIRTIO_GPU_CMD_RESP_MAX_SIZE, used_len, resp_len, exact_len, expected_resp_type);\n')

PLAN = {
    'GPU1': [('jadro/rdzen/kernel.cpp', (K_DEF, K_GPU)),
             ('sterowniki/virtio/virtio_gpu.cpp', (G_INC, G_ALOK, G_ZWOL, G_NIEWYSL, G_KOM, G_ATT, G_DET, G_ROZ, G_POR,
                                                   G_KUR1, G_KUR2, G_KUR3, G_RZ, G_RP, G_RN, G_EXE, G_FIN))],
}


def sha(b):
    return hashlib.sha256(b).hexdigest()


def zastosuj_tekst(tekst, zmiany, nazwa):
    for i, (stary, nowy) in enumerate(zmiany):
        n = tekst.count(stary)
        if n != 1:
            raise ValueError(f'{nazwa}: kotwica {i} wystepuje {n} razy (wymagane 1): {stary[:70]!r}')
        tekst = tekst.replace(stary, nowy, 1)
    return tekst


def naglowek_scenariusza(scen):
    return ('#pragma once\n/* WYGENEROWANY przez zastosuj_latke_g.py - wylacznie kopia diagnostyczna 6-S.5a-GPU-NATIVE-PREP. */\n'
            '#define BURSZTYN_DIAG_6S5A_G 1\n'
            f'#define BURSZTYN_DIAG_6S5A_G_SCENARIUSZ {SCENARIUSZE[scen]}\n')


def zastosuj(katalog, scen):
    kat = pathlib.Path(katalog).resolve()
    if scen not in PLAN:
        raise ValueError(f'nieznany scenariusz {scen}')
    if (kat / '.git').exists():
        raise ValueError('KATALOG jest repozytorium git - nakladka tylko na izolowana kopie')
    # Katalogi nakladek sa SLEDZONE w repozytorium (git archive je zawiera): nalozenie wykrywaja wylacznie znaczniki
    # kopii nalozonej (zapis wyniku i wygenerowany naglowek scenariusza).
    for z in ('.diag6s5ag.json', '.diag6s5af.json', NAKLADKA + '/diag6s5ag_scenariusz.h',
              NAKLADKA_F + '/diag6s5af_scenariusz.h'):
        if (kat / z).exists():
            raise ValueError(f'nakladka juz obecna w KATALOG ({z})')
    nowe, przed = {}, {}
    for rel, zmiany in PLAN[scen]:
        b = (kat / rel).read_bytes()
        przed[rel] = sha(b)
        nowe[rel] = zastosuj_tekst(b.decode('utf-8'), zmiany, rel).encode('utf-8')
    for rel, b in nowe.items():
        (kat / rel).write_bytes(b)
    cel = kat / NAKLADKA
    cel.mkdir(parents=True, exist_ok=True)   # sledzona kopia (git archive) jest zastepowana plikami tej latki
    for p in PLIKI_NAKLADKI:
        shutil.copyfile(TU / p, cel / p)
    (cel / 'diag6s5ag_scenariusz.h').write_text(naglowek_scenariusza(scen))
    wynik = {
        'scenariusz': scen, 'kod_scenariusza': SCENARIUSZE[scen],
        'zmienione': {rel: {'przed': przed[rel], 'po': sha(nowe[rel])} for rel in sorted(nowe)},
        'nakladka': {p: sha((cel / p).read_bytes()) for p in PLIKI_NAKLADKI + ('diag6s5ag_scenariusz.h',)},
        'latka_sha256': sha((TU / 'zastosuj_latke_g.py').read_bytes()),
    }
    (kat / '.diag6s5ag.json').write_text(json.dumps(wynik, indent=2, sort_keys=True) + '\n')
    return wynik


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    a.add_argument('katalog')
    a.add_argument('--scenariusz', required=True, choices=sorted(SCENARIUSZE))
    o = a.parse_args(argv)
    try:
        w = zastosuj(o.katalog, o.scenariusz)
    except (ValueError, OSError) as e:
        print(f'BLAD: {e}', file=sys.stderr)
        return 2
    print(json.dumps(w, indent=2, sort_keys=True))
    return 0


if __name__ == '__main__':
    sys.exit(main())
