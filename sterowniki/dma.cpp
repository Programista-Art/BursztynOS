#include "sterowniki/dma.h"
#include "pamiec.h"

namespace {
constexpr size_t PAGE = 4096;
void zero(void* p, size_t n) {
    volatile uint8_t* b = static_cast<volatile uint8_t*>(p);
    for (size_t i = 0; i < n; ++i) b[i] = 0;
}
}

bool dma_allocate(size_t size, size_t alignment, DmaBuffer* out) {
    if (!out) return false;
    *out = {};
    if (size == 0 || alignment == 0 || (alignment & (alignment - 1U)) != 0 ||
        alignment > PAGE || size > SIZE_MAX - (PAGE - 1U)) return false;
    const size_t pages = (size + PAGE - 1U) / PAGE;
    void* const physical = ZaalokujCiagleRamki(pages);
    if (!physical) return false;
    const uint64_t address = reinterpret_cast<uint64_t>(physical);
    if ((address & static_cast<uint64_t>(alignment - 1U)) != 0) {
        ZwolnijCiagleRamki(physical, pages);
        return false;
    }

    void* const virtual_address =
        FizycznyZakresDoWirtualnego(
            address,
            pages * PAGE
        );

    if (!virtual_address) {
        ZwolnijCiagleRamki(physical, pages);
        return false;
    }

    zero(virtual_address, pages * PAGE);
    out->virtual_address = virtual_address;
    out->physical_address = address;
    out->size = size;
    out->page_count = pages;
    return true;
}

/*
 * BOOT-SAFE-R (R-A1): zwolnienie bufora DMA z jawnym wynikiem. Zakres ciagly: PMM rozstrzyga calosc-albo-nic (kazda
 * ramka sprawdzona i zsanityzowana przed publikacja jako wolna). ZWOLNIONA albo ANOMALIA (zakres nie jest zajetym
 * zakresem zarzadzanym - bufor nie byl wlasnoscia) -> deskryptor zerowany. ZACHOWANA (PMM nie przyjal zakresu) ->
 * deskryptor ZOSTAJE (jedyne metadane wlasnosci zakresu), licznik dma_bufory_zatrzymane. BOOT-SAFE-R2:
 * NIEROZSTRZYGNIETA (PMM_NIEGOTOWY, ODMOWA_STRAZNIKA, wynik nieznany) -> deskryptor ZOSTAJE jako tozsamosc (NIEZNANE
 * NIE JEST ZWOLNIONE), licznik dma_bufory_nierozstrzygniete; brak ponowienia.
 */
namespace { uint64_t g_dma_zatrzymane = 0, g_dma_anomalie = 0, g_dma_nierozstrzygniete = 0; }
WynikZwolnieniaRamki dma_release_wynik(DmaBuffer* buffer) {
    if (!buffer || !buffer->virtual_address || buffer->page_count == 0) return WynikZwolnieniaRamki::ADRES_NIEPOPRAWNY;
    const WynikZwolnieniaRamki w = PmmZwolnijCiagleRamki(buffer->physical_address, buffer->page_count);
    const WlasnoscRamek::Skutek s = WlasnoscRamek::skutek(w);
    if (s == WlasnoscRamek::Skutek::ZACHOWANA) { ++g_dma_zatrzymane; return w; }
    if (s == WlasnoscRamek::Skutek::NIEROZSTRZYGNIETA) { ++g_dma_nierozstrzygniete; return w; }
    if (s == WlasnoscRamek::Skutek::ANOMALIA) ++g_dma_anomalie;
    *buffer = {};
    return w;
}

void dma_release(DmaBuffer* buffer) { (void)dma_release_wynik(buffer); }

uint64_t dma_bufory_zatrzymane() { return g_dma_zatrzymane; }
uint64_t dma_bufory_anomalne() { return g_dma_anomalie; }
uint64_t dma_bufory_nierozstrzygniete() { return g_dma_nierozstrzygniete; }
