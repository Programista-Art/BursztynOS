#!/usr/bin/env python3
"""Nakładka G4 na wyłącznie izolowaną kopię źródeł. Jedna kontrolowana odmowa SET_SCANOUT.
Wykorzystuje istniejące haki GPU1-R, bez zmieniania ich plików w repozytorium.
"""
import argparse
import hashlib
import json
import pathlib
import sys

TU = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(TU.parent / 'diag6s5a_g'))
import zastosuj_latke_g as G


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def podmien(s, a, b):
    if s.count(a) != 1:
        raise ValueError(f'Niepoprawna kotwica: {a[:80]!r}')
    return s.replace(a, b, 1)


def zastosuj(katalog):
    kat = pathlib.Path(katalog).resolve()
    if (kat / '.git').exists() or (kat / '.diag6s5ag.json').exists():
        raise ValueError('Wymagana świeża izolowana kopia źródeł')
    G.zastosuj(kat, 'GPU1')
    cel = kat / G.NAKLADKA
    h = cel / 'diag6s5ag_wspolne.h'
    h.write_text(podmien(podmien(h.read_text(), '#define DIAG6S5AG_GPU1 1', '#define DIAG6S5AG_GPU1 2'),
                          '#define DIAG6S5AG_PUNKTOW 7', '#define DIAG6S5AG_PUNKTOW 3'))
    sc = cel / 'diag6s5ag_scenariusz.h'
    sc.write_text(podmien(sc.read_text(), 'BURSZTYN_DIAG_6S5A_G_SCENARIUSZ 1', 'BURSZTYN_DIAG_6S5A_G_SCENARIUSZ 2'))
    k = cel / 'diag6s5ag_kernel.inc'
    s = k.read_text()
    s = podmien(s, '"G0-init", "G1-kursor", "G2-modeset", "G3-potwierdzenie", "WZ-wycofanie", "G5-reset", "G5R-reinit"',
                '"G4-przed", "G4-odmowa", "G4-po"')
    s = podmien(s, 'SCENARIUSZ START GPU1', 'SCENARIUSZ START GPU-G4')
    # GPU1-R podczas rozruchu pozostawia inicjalizacja=true: setup odracza SET_SCANOUT.
    # G4 ma wykonać bezpośrednią gałąź setup, więc używamy właściwego produkcyjnego API prezentacji.
    s = podmien(s, '    punkt(0);',
                '    PrezentacjaStartu::zakoncz_inicjalizacje();\n'
                '    D.p[46] = w(!PrezentacjaStartu::stan().inicjalizacja && PrezentacjaStartu::dozwolona());\n'
                '    punkt(0);')
    a = s.index('    // G1: ksztalt')
    b = s.index('\n}\n}  // namespace Diag6s5aG', a)
    s = s[:a] + '''    D.p[38] = (drv->resource_id == 1) ? 2 : 1;
    D.p[34] = 1;   // uzbrojenie pojedynczej próby poprawnego SET_SCANOUT B
    D.p[39] = w(virtio_gpu_setup_framebuffer(drv, 1024, 768, false));
    punkt(2);
    koniec(D.p[39] == DIAG6S5AG_W_FALSZ && D.p[35] == 1 ? nullptr : "G4: brak rozpoznanej odmowy");
    for (;;) asm volatile("cli; hlt" ::: "memory");
''' + s[b:]
    s = podmien(s, 'static uint32_t g_ksztalt[16 * 16];', '')
    # Po udanym G0 pierwszy punkt ma nazwę G4-przed. Dalej hak z produkcyjnej gałęzi odmowy.
    s = podmien(s, '}  // namespace Diag6s5aG\n#endif', '''}  // namespace Diag6s5aG
extern "C" void diag6s5ag_g4_odmowa(uint32_t rid, const void* va, size_t strony) {
    g_diag6s5ag_dowod.p[36] = reinterpret_cast<uint64_t>(va);
    g_diag6s5ag_dowod.p[37] = strony;
    g_diag6s5ag_dowod.p[42] = rid;
    Diag6s5aG::punkt(1);
}
#endif''')
    k.write_text(s)
    v = cel / 'diag6s5ag_virtio_gpu.inc'
    v.write_text(v.read_text() + (TU / 'g4_wstrzykniecie.inc').read_text())
    p = kat / 'sterowniki/virtio/virtio_gpu.cpp'
    t = p.read_text()
    t = podmien(t, '    const uint32_t cmd_type = static_cast<const VirtioGpuCtrlHdr*>(drv->cmd_vaddr)->type;\n',
                '    diag6s5ag_g4_wstrzyknij(drv->cmd_vaddr, req_len);\n'
                '    const uint32_t cmd_type = static_cast<const VirtioGpuCtrlHdr*>(drv->cmd_vaddr)->type;\n')
    t = podmien(t, '    diag6s5ag_zakonczenie(drv->cmd_vaddr, VIRTIO_GPU_CMD_REQ_MAX_SIZE,',
                '    diag6s5ag_g4_zaobserwuj(drv->cmd_vaddr);\n'
                '    diag6s5ag_zakonczenie(drv->cmd_vaddr, VIRTIO_GPU_CMD_REQ_MAX_SIZE,')
    t = podmien(t, '        gpu_klog("[VIRTIO-GPU] BLAD: set_scanout failed!");',
                '        diag6s5ag_g4_odmowa(new_res_id, fb_vaddr, actual_pages);\n'
                '        gpu_klog("[VIRTIO-GPU] BLAD: set_scanout failed!");')
    p.write_text(t)
    pliki = [kat / 'jadro/rdzen/kernel.cpp', p, h, sc, k, v]
    wynik = {'scenariusz': 'GPU-G4', 'kod': 2, 'wstrzykniecie': 'SET_SCANOUT: szerokość 1024 → 1025 w DMA',
             'pliki': {str(p.relative_to(kat)): sha(p) for p in pliki},
             'nakladka_gpu1': sha(kat / '.diag6s5ag.json'), 'nakladka_g4': sha(TU / 'g4_wstrzykniecie.inc')}
    (kat / '.diag6s5ag4.json').write_text(json.dumps(wynik, indent=2, ensure_ascii=False) + '\n')
    return wynik


if __name__ == '__main__':
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('katalog')
    print(json.dumps(zastosuj(a.parse_args().katalog), indent=2, ensure_ascii=False))
