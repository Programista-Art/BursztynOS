// Faza 6-S.5a-VIRTIO-R: WYLACZNIE testy hosta USB (xHCI/OHCI) z wlasna atrapa dma_allocate/dma_release.
// Uzupelnia API sterowniki/dma.h o funkcje kontraktu stanu deskryptora, zbudowane na atrapie testu. Atrapa
// zwalnia zawsze z potwierdzeniem (pamiec procesu testu) - polityka sterownika, nie zachowanie PMM/sprzetu.
// Wolajacy: dma_allocate testu MUSI ustawic stan=ZYWY i wlasciciel=out (dma_atrapa_oznacz_zywy).
#pragma once
#include "sterowniki/dma.h"

static inline void dma_atrapa_oznacz_zywy(DmaBuffer* b) { b->stan = DmaStan::ZYWY; b->wynik = 0; b->wlasciciel = b; }
// Wymuszona odmowa (polityka sterownika): zwolnienie zakresu o tym PA "nieprzyjete przez PMM" -> deskryptor ZATRZYMANY.
static uint64_t g_dma_atrapa_odmowa_pa = 0;

bool dma_zwolnij_potwierdzone(DmaBuffer* b) {
    if (!b || dma_wolny(*b)) return true;
    if (!dma_zywy(*b)) return false;   // terminalny / kopia: brak prawa zwolnienia
    if (g_dma_atrapa_odmowa_pa && b->physical_address == g_dma_atrapa_odmowa_pa) {
        b->stan = DmaStan::ZATRZYMANY;
        b->wynik = static_cast<uint32_t>(WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI);
        return false;
    }
    dma_release(b);
    b->stan = DmaStan::ZWOLNIONY;
    return true;
}

void dma_zatrzymaj_bez_wyciszenia(DmaBuffer* b) {
    if (!b || !dma_zywy(*b)) return;
    b->stan = DmaStan::ZATRZYMANY;
    b->wynik = DMA_WYNIK_BRAK_WYCISZENIA;
}

bool dma_przenies(DmaBuffer* cel, DmaBuffer* zrodlo) {
    if (!cel || !zrodlo || cel == zrodlo || !dma_wolny(*cel)) return false;
    const bool zywy = dma_zywy(*zrodlo);
    *cel = *zrodlo;
    cel->wlasciciel = zywy ? cel : nullptr;
    *zrodlo = DmaBuffer{};
    return true;
}
