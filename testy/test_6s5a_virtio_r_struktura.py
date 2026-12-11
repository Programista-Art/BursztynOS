#!/usr/bin/env python3
"""Faza 6-S.5a-VIRTIO-R: niezmienniki strukturalne kontraktu wlasnosci deskryptora DMA i propagacji w sterownikach.

Integracja produkcyjna, ktorej testy hosta nie wykonuja w calosci (sciezki jadra, flagi budowy):
  V1  dma.cpp: alokacja odmawia deskryptora niewolnego PRZED wyzerowaniem; prawo zwolnienia = ZYWY i wlasciciel == this;
      deskryptor terminalny zwraca zapamietany wynik bez PMM; hak hosta BURSZTYN_DMA_HOST_TEST tylko w #ifdef,
  V2  zaden sterownik nie odtwarza deskryptora z pol (zapis physical_address/virtual_address/page_count poza dma.cpp),
  V3  sterowniki VirtIO / xHCI / AC97 nie wolaja wariantu void dma_release (wynik zwolnienia propagowany);
      pozostale wolania void (OHCI, xHCI allocate_dma, HDA) dotycza deskryptora pozostajacego u wlasciciela,
  V4  VirtIO: flaga mozliwego DMA ustawiana przy zapisie DRIVER_OK, czyszczona wylacznie odczytem statusu 0;
      virtio_dma_zwolnij sprawdza wyciszenie PRZED zwolnieniem; probe/cleanup nie zeruja urzadzenia z zaparkowanym DMA;
      urzadzenie terminalne nie tworzy kolejek ani przydzialow,
  V5  sciezki odrzucenia DRIVER_OK (blk/gpu/net): reset urzadzenia PRZED zwolnieniem DMA,
  V6  xHCI: enumeracja nie porzuca deskryptora (brak `data={}`); free_device nie zeruje urzadzenia po niepotwierdzonym
      zwolnieniu; kontroler terminalny nie enumeruje i nie przydziela struktur,
  V6a AC97: platforma trzyma jedyny deskryptor; zwolnienie niepotwierdzone czyni platforme terminalna,
  V7  loader: wybor slotu przez WyborSlotuProcesu::wybierz z kontrola slotu stosu terminalnego,
  V8  hak hosta BURSZTYN_DMA_HOST_TEST nie jest definiowany przez budowe jadra.
Kody wyjscia: 0 PASS, 1 FAIL.
"""
import re
import sys
from pathlib import Path

KORZEN = Path(__file__).resolve().parent.parent
wyniki = []


def sprawdz(warunek, opis):
    wyniki.append(bool(warunek))
    print(('PASS ' if warunek else 'FAIL ') + opis)


def czytaj(p):
    return (KORZEN / p).read_text(encoding='utf-8')


def cialo(tekst, naglowek):
    i = tekst.find(naglowek)
    if i < 0:
        return ''
    j = tekst.find('{', i)
    g = 0
    for k in range(j, len(tekst)):
        if tekst[k] == '{':
            g += 1
        elif tekst[k] == '}':
            g -= 1
            if g == 0:
                return tekst[j:k + 1]
    return ''


def bez_komentarzy(t):
    t = re.sub(r'/\*.*?\*/', lambda m: '\n' * m.group(0).count('\n'), t, flags=re.S)
    return re.sub(r'//[^\n]*', '', t)


dma = bez_komentarzy(czytaj('sterowniki/dma.cpp'))
dmah = bez_komentarzy(czytaj('sterowniki/dma.h'))

# V1
za = cialo(dma, 'bool dma_allocate(')
sprawdz(0 <= za.find('if (!dma_wolny(*out))') < za.find('*out = {};'),
        'V1 dma_allocate: deskryptor niewolny odrzucony przed wyzerowaniem (brak nadpisania tozsamosci)')
zr = cialo(dma, 'WynikZwolnieniaRamki dma_release_wynik(')
sprawdz(0 <= zr.find('if (dma_terminalny(*buffer))') < zr.find('buffer->wlasciciel != buffer') < zr.find('PmmZwolnijCiagleRamki('),
        'V1 dma_release_wynik: terminalny i bez prawa (stan/wlasciciel) rozstrzygniete przed wywolaniem PMM')
sprawdz('b.wlasciciel == &b' in dmah and 'b.stan == DmaStan::ZYWY' in dmah,
        'V1 dma_zywy: prawo zwolnienia = ZYWY i wlasciciel == adres deskryptora')
sprawdz(za.count('out->wlasciciel = out;') == 2 and 'wlasciciel' in cialo(dma, 'bool dma_przenies('),
        'V1 wlasciciel ustawiany wylacznie przez dma_allocate / dma_przenies')
host = [m.start() for m in re.finditer('dma_host_okno', dma)]
blok = dma[dma.find('#ifdef BURSZTYN_DMA_HOST_TEST'):]
sprawdz(host and all(dma.rfind('#ifdef BURSZTYN_DMA_HOST_TEST', 0, p) > dma.rfind('#endif', 0, p) for p in host),
        'V1 hak hosta dma_host_okno wylacznie wewnatrz #ifdef BURSZTYN_DMA_HOST_TEST')

# V2 / V3
sterowniki = [p for p in (KORZEN / 'sterowniki').rglob('*') if p.suffix in ('.cpp', '.inc', '.h') and p.name != 'dma.cpp']
odtw = []
for p in sterowniki:
    t = bez_komentarzy(p.read_text(encoding='utf-8', errors='replace'))
    for m in re.finditer(r'\.(physical_address|virtual_address|page_count)\s*=[^=]', t):
        odtw.append(f'{p.relative_to(KORZEN)}:{t[:m.start()].count(chr(10)) + 1}')
sprawdz(not odtw, 'V2 brak odtwarzania DmaBuffer z pol poza dma.cpp ' + (str(odtw) if odtw else ''))
objete = ['sterowniki/virtio/virtqueue.cpp', 'sterowniki/virtio/virtio_blk.cpp', 'sterowniki/virtio/virtio_net.cpp',
          'sterowniki/virtio/virtio_input.cpp', 'sterowniki/virtio/virtio_rng.cpp', 'sterowniki/virtio/virtio_gpu.cpp',
          'sterowniki/usb/xhci_ring.cpp', 'sterowniki/usb/xhci_enumeration.inc', 'sterowniki/dzwiek/ac97.cpp']
void_wol = [p for p in objete if re.search(r'\bdma_release\(', bez_komentarzy(czytaj(p)))]
sprawdz(not void_wol, 'V3 VirtIO/xHCI ring+enumeracja/AC97 bez wariantu void dma_release ' + (str(void_wol) if void_wol else ''))
xh = bez_komentarzy(czytaj('sterowniki/usb/xhci.cpp'))
sprawdz(len(re.findall(r'\bdma_release\(', xh)) == 1 and 'dma_release(b);' in cialo(xh, 'bool allocate_dma(Controller& xhc'),
        'V3 xHCI: jedyne void dma_release = wycofanie allocate_dma (deskryptor zostaje u wlasciciela przy odmowie)')

# V4
vp = bez_komentarzy(czytaj('sterowniki/virtio/virtio_pci.cpp'))
vq = bez_komentarzy(czytaj('sterowniki/virtio/virtqueue.cpp'))
sprawdz('if (status & VIRTIO_STATUS_DRIVER_OK) dev->dma_moze_byc_aktywne = true;' in cialo(vp, 'void virtio_pci_set_status('),
        'V4 zapis DRIVER_OK ustawia flage mozliwego DMA (zadanie != potwierdzenie)')
sprawdz(len(re.findall(r'dma_moze_byc_aktywne\s*=\s*false', vp)) == 1 and
        'if (s == 0) dev->dma_moze_byc_aktywne = false;' in cialo(vp, 'uint8_t virtio_pci_get_status('),
        'V4 flaga czyszczona wylacznie odczytem statusu 0 (reset zakonczony)')
zw = cialo(vq, 'bool virtio_dma_zwolnij(')
sprawdz(0 <= zw.find('virtio_pci_dma_wyciszone(dev)') < zw.find('platforma_dma_zwolnij('),
        'V4 virtio_dma_zwolnij: wyciszenie sprawdzone przed zwolnieniem; brak wyciszenia -> zatrzymanie')
for nagl in ('void virtio_pci_cleanup(', 'bool virtio_pci_probe('):
    c = cialo(vp, nagl)
    sprawdz(0 <= c.find('dev->dma_terminalny || dev->dma_zatrzymanych') < c.find('*dev = {};'),
            f'V4 {nagl.split("(")[0].split()[-1]}: urzadzenie z zaparkowanym DMA nie jest zerowane')
sprawdz('dev->dma_terminalny' in cialo(vq, 'bool virtio_dma_przydziel(') and
        'dev->dma_terminalny' in cialo(vq, 'VirtQueue* virtqueue_create('),
        'V4 urzadzenie terminalne: brak przydzialow i kolejek')

# V5
for plik, znacznik in (('sterowniki/virtio/virtio_blk.cpp', 'Device rejected DRIVER_OK'),
                       ('sterowniki/virtio/virtio_gpu.cpp', 'odrzucilo status DRIVER_OK'),
                       ('sterowniki/virtio/virtio_net.cpp', 'Device rejected DRIVER_OK')):
    t = bez_komentarzy(czytaj(plik))
    i = t.find(znacznik)
    seg = t[i:i + 2500]
    reset = min([x for x in (seg.find('virtio_pci_reset(dev)'), seg.find('drv->dev = dev;')) if x >= 0] or [10**9])
    zw1 = min([x for x in (seg.find('virtqueue_destroy('), seg.find('_dma_free('), seg.find('reset_locked(drv)')) if x >= 0] or [-1])
    sprawdz(i >= 0 and 0 <= reset < 10**9 and reset < zw1, f'V5 {plik}: reset urzadzenia przed zwolnieniem DMA po odrzuceniu DRIVER_OK')

# V6
en = bez_komentarzy(czytaj('sterowniki/usb/xhci_enumeration.inc'))
sprawdz(not re.search(r'\bdata\s*=\s*\{\s*\}', en) and 'zachowaj_dane_enumeracji' in en,
        'V6 enumeracja xHCI: brak porzucenia deskryptora (data={}), zachowanie przez zachowaj_dane_enumeracji')
fd = cialo(xh, 'bool free_device(Controller& xhc')
sprawdz(fd and 0 <= fd.find('if(!ok){d.dma_terminalny=true;') < fd.find('return false;}', fd.find('if(!ok){d.dma_terminalny=true;')) <
        fd.rfind('d=XhciDevice{};') and fd.find('if(ok)ok=dma_zwolnij_potwierdzone(&d.interface_storage);') > 0,
        'V6 free_device: zerowanie urzadzenia dopiero po potwierdzonym zwolnieniu')
sprawdz('if(c.dma_terminalny)returnfalse;' in cialo(xh, 'bool allocate_structures(Controller& c) {').replace(' ', '') and
        'xhc.dma_terminalny' in en,
        'V6 kontroler terminalny: brak przydzialu struktur i enumeracji')

sprawdz('if(!safe_to_free || !dma_zwolnij_potwierdzone(&xhc.enumeration.data)) zachowaj_dane_enumeracji(xhc);' in en,
        'V6 enumeracja xHCI: bez bezpiecznego stanu (Disable Slot / brak transferu) bufor zatrzymany, nie zwalniany')
ac = bez_komentarzy(czytaj('sterowniki/dzwiek/ac97.cpp'))
sprawdz('if (!dma_zwolnij_potwierdzone(&deskryptory[i])) dma_terminalne = true;' in ac and
        'if (dma_terminalne || !out) return false;' in ac and 'DmaBuffer b{' not in ac,
        'V6a AC97: jedyny deskryptor w platformie; zwolnienie niepotwierdzone -> terminalne, brak ponownego przydzialu')

# V7
ld = bez_komentarzy(czytaj('jadro/fs/loader.cpp'))
sprawdz('WyborSlotuProcesu::wybierz(' in ld and 'stos_jadra_slot_terminalny(' in ld,
        'V7 loader: wybor slotu procesu pomija slot stosu Ring 0 terminalny')
ws = bez_komentarzy(czytaj('jadro/fs/wybor_slotu_procesu.h'))
sprawdz('while' not in ws and ws.count('for (') == 1, 'V7 wybor slotu: jedno ograniczone przejscie (bez petli ponowien)')

# V8
mk = czytaj('Makefile')
jadro_flagi = [l for l in mk.splitlines() if l.startswith(('CXXFLAGS', 'KERNEL_CXXFLAGS', 'CFLAGS'))]
sprawdz(not any('BURSZTYN_DMA_HOST_TEST' in l for l in jadro_flagi) and
        all('BURSZTYN_DMA_HOST_TEST' not in l for l in mk.splitlines() if l.startswith('dma.o')),
        'V8 budowa jadra nie definiuje BURSZTYN_DMA_HOST_TEST')

print(f'[VIRTIO-R struktura] {sum(wyniki)}/{len(wyniki)} PASS')
sys.exit(0 if all(wyniki) else 1)
