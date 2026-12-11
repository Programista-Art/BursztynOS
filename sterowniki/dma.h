#pragma once
#include <stddef.h>
#include <stdint.h>

struct DmaBuffer {
    void* virtual_address;
    uint64_t physical_address;
    size_t size;
    size_t page_count;
};

bool dma_allocate(size_t size, size_t alignment, DmaBuffer* out);
/* BOOT-SAFE-R (R-A1): przy zakresie nieprzyjetym przez PMM deskryptor NIE jest zerowany (metadane wlasnosci);
 * pelny wynik: dma_release_wynik (WlasnoscRamek, jadro/mm/wlasnosc_ramek.h). */
void dma_release(DmaBuffer* buffer);
enum class WynikZwolnieniaRamki : uint32_t;
WynikZwolnieniaRamki dma_release_wynik(DmaBuffer* buffer);
uint64_t dma_bufory_zatrzymane();
uint64_t dma_bufory_anomalne();
uint64_t dma_bufory_nierozstrzygniete();   // BOOT-SAFE-R2
