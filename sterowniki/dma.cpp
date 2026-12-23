#include "sterowniki/dma.h"
#include "pamiec.h"

#ifdef BURSZTYN_DMA_HOST_TEST
/* VIRTIO-R, wylacznie test hosta: pamiec hosta dla zakresu fizycznego, ktory PMM udostepnil przez HHDM (decyzje
 * podejmuje produkcyjne FizycznyZakresDoWirtualnego; hak tylko zamienia adres HHDM jadra na pamiec procesu testu).
 * W jadrze makro nie jest zdefiniowane (test strukturalny VIRTIO-R). */
void* dma_host_okno(uint64_t pa, size_t bajty);
#endif

namespace {
constexpr size_t PAGE = 4096;
void* wirtualny_dla(uint64_t pa, size_t bajty) {
    void* const v = FizycznyZakresDoWirtualnego(pa, bajty);
#ifdef BURSZTYN_DMA_HOST_TEST
    return v ? dma_host_okno(pa, bajty) : nullptr;
#else
    return v;
#endif
}
void zero(void* p, size_t n) {
    volatile uint8_t* b = static_cast<volatile uint8_t*>(p);
    for (size_t i = 0; i < n; ++i) b[i] = 0;
}
uint64_t g_dma_zatrzymane = 0, g_dma_anomalie = 0, g_dma_nierozstrzygniete = 0;
uint64_t g_dma_odmowy_nadpisania = 0, g_dma_odmowy_terminalne = 0, g_dma_bez_uprawnien = 0, g_dma_bez_wyciszenia = 0;

/*
 * Rozliczenie wyniku PMM dla deskryptora, ktory trzymal zakres [pa, pa + strony): ZWOLNIONA -> ZWOLNIONY z wymazana
 * tozsamoscia; ZACHOWANA / NIEROZSTRZYGNIETA -> stan terminalny, tozsamosc zostaje; ANOMALIA -> terminalny, bez VA i
 * stron (brak dostepu), PA i rozmiar diagnostycznie. Licznik kazdej klasy osobno.
 */
void rozlicz(DmaBuffer* b, WynikZwolnieniaRamki w) {
    const WlasnoscRamek::Skutek s = WlasnoscRamek::skutek(w);
    if (s == WlasnoscRamek::Skutek::ZWOLNIONA) {
        *b = {};
        b->stan = DmaStan::ZWOLNIONY;
        return;
    }
    b->wynik = static_cast<uint32_t>(w);
    if (s == WlasnoscRamek::Skutek::ZACHOWANA) { b->stan = DmaStan::ZATRZYMANY; ++g_dma_zatrzymane; return; }
    if (s == WlasnoscRamek::Skutek::NIEROZSTRZYGNIETA) { b->stan = DmaStan::NIEROZSTRZYGNIETY; ++g_dma_nierozstrzygniete; return; }
    b->virtual_address = nullptr;
    b->page_count = 0;
    b->stan = DmaStan::ANOMALIA;
    ++g_dma_anomalie;
}
}

/*
 * VIRTIO-R: alokacja NIE nadpisuje deskryptora zywego, zatrzymanego, nierozstrzygnietego ani anomalnego (odmowa bez
 * zmian deskryptora). Wycofanie przydzialu (wyrownanie, brak HHDM) rozlicza jawny wynik PMM: zakres nieprzyjety zostaje
 * w deskryptorze jako zasob terminalny (funkcja zwraca false; wlasciciel nie moze ponownie alokowac w ten deskryptor).
 */
bool dma_allocate(size_t size, size_t alignment, DmaBuffer* out) {
    if (!out) return false;
    if (!dma_wolny(*out)) { ++g_dma_odmowy_nadpisania; return false; }
    *out = {};
    if (size == 0 || alignment == 0 || (alignment & (alignment - 1U)) != 0 ||
        alignment > PAGE || size > SIZE_MAX - (PAGE - 1U)) return false;
    const size_t pages = (size + PAGE - 1U) / PAGE;
    void* const physical = ZaalokujCiagleRamki(pages);
    if (!physical) return false;
    const uint64_t address = reinterpret_cast<uint64_t>(physical);
    void* const virtual_address = (address & static_cast<uint64_t>(alignment - 1U)) == 0
        ? wirtualny_dla(address, pages * PAGE) : nullptr;
    if (!virtual_address) {
        out->physical_address = address;
        out->size = size;
        out->page_count = pages;
        out->stan = DmaStan::ZYWY;
        out->wlasciciel = out;
        rozlicz(out, PmmZwolnijCiagleRamki(address, pages));
        return false;
    }

    zero(virtual_address, pages * PAGE);
    out->virtual_address = virtual_address;
    out->physical_address = address;
    out->size = size;
    out->page_count = pages;
    out->stan = DmaStan::ZYWY;
    out->wynik = 0;
    out->wlasciciel = out;
    return true;
}

/*
 * BOOT-SAFE-R (R-A1) / R2 / VIRTIO-R: zwolnienie z jawnym wynikiem. Prawo zwolnienia ma WYLACZNIE deskryptor ZYWY
 * (z dma_allocate). Deskryptor terminalny: zapamietany wynik, bez wywolania PMM (brak automatycznych ponowien; zmiana
 * warunkow PMM nie czyni go zwalnialnym). Deskryptor pusty/zwolniony albo odtworzony z pol (nieZYWY z tozsamoscia):
 * ADRES_NIEPOPRAWNY bez wywolania PMM - stara kopia mogla wskazywac ramke juz przydzielona innemu wlascicielowi, wiec
 * ochrona nie polega na JUZ_WOLNA. Zakres ciagly: PMM rozstrzyga calosc-albo-nic.
 */
WynikZwolnieniaRamki dma_release_wynik(DmaBuffer* buffer) {
    if (!buffer) return WynikZwolnieniaRamki::ADRES_NIEPOPRAWNY;
    if (dma_terminalny(*buffer)) { ++g_dma_odmowy_terminalne; return static_cast<WynikZwolnieniaRamki>(buffer->wynik); }
    if (buffer->stan != DmaStan::ZYWY || buffer->wlasciciel != buffer) {   // odtworzony z pol albo kopia
        if (!dma_wolny(*buffer)) ++g_dma_bez_uprawnien;
        return WynikZwolnieniaRamki::ADRES_NIEPOPRAWNY;
    }
    const WynikZwolnieniaRamki w = PmmZwolnijCiagleRamki(buffer->physical_address, buffer->page_count);
    rozlicz(buffer, w);
    return w;
}

bool dma_zwolnij_potwierdzone(DmaBuffer* buffer) {
    if (!buffer) return false;
    if (dma_wolny(*buffer)) return true;
    return dma_release_wynik(buffer) == WynikZwolnieniaRamki::ZWOLNIONA;
}

bool dma_przenies(DmaBuffer* cel, DmaBuffer* zrodlo) {
    if (!cel || !zrodlo || cel == zrodlo || !dma_wolny(*cel)) return false;
    const bool zywy = dma_zywy(*zrodlo);
    *cel = *zrodlo;
    cel->wlasciciel = zywy ? cel : nullptr;
    *zrodlo = DmaBuffer{};
    return true;
}

void dma_zatrzymaj_bez_wyciszenia(DmaBuffer* buffer) {
    if (!buffer || !dma_zywy(*buffer)) return;
    buffer->stan = DmaStan::ZATRZYMANY;
    buffer->wynik = DMA_WYNIK_BRAK_WYCISZENIA;
    ++g_dma_bez_wyciszenia;
}

void dma_release(DmaBuffer* buffer) { (void)dma_release_wynik(buffer); }

uint64_t dma_bufory_zatrzymane() { return g_dma_zatrzymane; }
uint64_t dma_bufory_anomalne() { return g_dma_anomalie; }
uint64_t dma_bufory_nierozstrzygniete() { return g_dma_nierozstrzygniete; }
uint64_t dma_odmowy_nadpisania() { return g_dma_odmowy_nadpisania; }
uint64_t dma_odmowy_terminalne() { return g_dma_odmowy_terminalne; }
uint64_t dma_odmowy_bez_uprawnien() { return g_dma_bez_uprawnien; }
uint64_t dma_zatrzymane_bez_wyciszenia() { return g_dma_bez_wyciszenia; }
