#!/usr/bin/env python3
"""Faza 6-S.5a (akceptacja natywna): STATYCZNY graf wywolan bezposrednich z wejscia przerwan (dowod zrodlowo-binarny).

Wejscie: ELF jadra (z symbolami). objdump -d; krawedzie = bezposrednie `call`/`jmp` do symboli funkcji (takze tail-call)
ORAZ kazdy natychmiastowy `movabs $imm` rowny adresowi poczatku funkcji (model -mcmodel=large: `movabs $f,%reg; call *%reg`).
Druga regula to nadmierna aproksymacja (pobranie adresu funkcji tez jest krawedzia) - bezpieczna dla dowodu nieosiagalnosci.
Wywolanie posrednie bez rozwiazanego `movabs` w tej samej funkcji pozostaje nieznane i jest raportowane.
Korzenie: WspolnaObslugaPrzerwan oraz zarejestrowane dynamicznie procedury IRQ (wskazniki funkcji; lista jawna).
Wierzcholki ODCIETE (--odetnij): osiagane tylko w warunkach, ktore w trakcie ciala syscallu procesu nie zachodza
(np. PrzelaczKontekst - analiza warunkow w raporcie); raportowane osobno wraz z ich wlasnym osiagalnym zbiorem.
Wynik: ktore funkcje-ujscia (zapis tablic stron, PMM, SHM, niszczenie przestrzeni, sterta) sa osiagalne, sciezka
dowodowa do kazdej oraz lista wywolan posrednich w osiagalnym zbiorze (cele nieznane statycznie - do oceny recznej).
Uzycie: graf_wywolan_irq_6s5a.py ELF WYJSCIE.json
"""
import json
import re
import subprocess
import sys
from collections import deque

A = '(anonymous namespace)::'
KORZENIE = ['WspolnaObslugaPrzerwan', A + 'xhci_irq(void*)', A + 'virtio_input_msix_handler(void*)', A + 'virtio_rng_isr(void*)',
            A + 'virtio_blk_isr(void*)', A + 'virtio_gpu_isr(void*)', A + 'virtio_net_rx_isr(void*)',
            A + 'virtio_net_tx_isr(void*)', A + 'virtio_net_combined_isr(void*)']
ODCIETE = ['PrzelaczKontekst', 'PrzelaczKontekstProgramowy', A + 'zatrzymaj_system()', A + 'zatrzymaj_system_apic()',
           'syscalls_zakoncz_proces_po_wyjatku()']
UJSCIA = [r'mapuj_strone_wewnetrznie', r'^ZwolnijRamke', r'^ZaalokujRamke', r'^ZaalokujCiagleRamki', r'^ZwolnijCiagleRamki',
          r'^Vmm(Mapuj|Odmapuj|Zniszcz|Zaalokuj|Zapieczetuj|Zwolnij)', r'^ZmapujStrone', r'zniszcz_hierarchie_procesu',
          r'sklonuj_hierarchie', r'rozbij_strone_(1g|2m)', r'rozbij_do_4k', r'^UtworzPrzestrzen', r'^ZniszczPrzestrzen',
          r'^UstawPrzestrzenAdresowa', r'^shm_', r'bws_nowoczesne_posprzataj_proces', r'bws_nowoczesne_odmapuj_shm',
          r'^kmalloc', r'^kfree', r'posprzataj_zakonczone_procesy', r'RamkiKodu::', r'VmmSynchronizacja::',
          r'VmmOdmapowanieShm::', r'zakoncz_aktualny_proces']


def main():
    elf, wyj = sys.argv[1], sys.argv[2]
    d = subprocess.run(['x86_64-linux-gnu-objdump', '-d', '-C', '--no-show-raw-insn', elf], capture_output=True, text=True,
                       check=True).stdout
    funkcje, krawedzie, posrednie, imm = {}, {}, {}, {}
    # adres -> nazwa ze WSZYSTKICH naglowkow: statyczne funkcje o tej samej nazwie w roznych jednostkach (np.
    # "(anonymous namespace)::serial_wypisz(char const*) [clone .part.0]") maja rozne adresy; wierzcholek grafu = nazwa
    # (scalenie = nadmierna aproksymacja, bezpieczna), ale kazdy adres musi byc rozwiazywalny (blad v1: slownik po nazwie).
    po_adresie = {}
    biezaca = None
    for l in d.splitlines():
        m = re.match(r'^([0-9a-f]+) <(.+)>:$', l)
        if m:
            biezaca = m[2]
            funkcje[biezaca] = int(m[1], 16)
            po_adresie[int(m[1], 16)] = biezaca
            krawedzie.setdefault(biezaca, set())
            continue
        if biezaca is None:
            continue
        m = re.search(r'\t(call|jmp)\s+[0-9a-f]+ <([^>+]+)(\+0x[0-9a-f]+)?>', l)
        if m and m[2] != biezaca and not m[3]:
            krawedzie[biezaca].add(m[2])
            continue
        m = re.search(r'\tmovabs\s+\$0x([0-9a-f]+),', l)
        if m:
            imm.setdefault(biezaca, set()).add(int(m[1], 16))
        elif re.search(r'\t(call|jmp)\s+\*%', l):
            posrednie.setdefault(biezaca, 0)
            posrednie[biezaca] += 1
    for f, zb in imm.items():
        for a in zb:
            if a in po_adresie and po_adresie[a] != f:
                krawedzie[f].add(po_adresie[a])

    def osiagalne(korzenie, odciete):
        rodzic, kol = {k: None for k in korzenie if k in funkcje}, deque(k for k in korzenie if k in funkcje)
        while kol:
            f = kol.popleft()
            if f in odciete:
                continue
            for g in krawedzie.get(f, ()):
                if g not in rodzic:
                    rodzic[g] = f
                    kol.append(g)
        return rodzic

    def sciezka(rodzic, f):
        s = []
        while f is not None:
            s.append(f)
            f = rodzic[f]
        return list(reversed(s))

    brak = [k for k in KORZENIE + ODCIETE if k not in funkcje]
    rodzic = osiagalne(KORZENIE, set(ODCIETE))
    traf = {f: sciezka(rodzic, f) for f in rodzic if any(re.search(u, f) for u in UJSCIA)}
    odc = {o: sorted(f for f in osiagalne([o], set()) if any(re.search(u, f) for u in UJSCIA)) for o in ODCIETE if o in rodzic}
    wynik = {'elf': elf, 'funkcji': len(funkcje), 'korzenie': KORZENIE, 'odciete': ODCIETE, 'brakujace_symbole': brak,
             'osiagalne_z_irq': len(rodzic), 'ujscia_osiagalne': traf,
             'wywolania_posrednie_w_osiagalnych': {f: posrednie[f] for f in sorted(rodzic) if f in posrednie},
             'odciete_osiagniete': sorted(o for o in ODCIETE if o in rodzic), 'ujscia_za_odcieciem': odc,
             'osiagalne': {f: rodzic[f] for f in sorted(rodzic)}}
    json.dump(wynik, open(wyj, 'w'), indent=1, ensure_ascii=False)
    print(json.dumps({k: wynik[k] for k in ('funkcji', 'osiagalne_z_irq', 'brakujace_symbole', 'odciete_osiagniete')},
                     ensure_ascii=False))
    print('UJSCIA osiagalne z IRQ (bez odcietych):')
    for f, s in sorted(traf.items()):
        print('  ', f, ' <- ', ' -> '.join(s))
    print('wywolania posrednie w zbiorze osiagalnym:', len(wynik['wywolania_posrednie_w_osiagalnych']))
    for f, n in wynik['wywolania_posrednie_w_osiagalnych'].items():
        print('  ', n, f)
    return 0


if __name__ == '__main__':
    sys.exit(main())
