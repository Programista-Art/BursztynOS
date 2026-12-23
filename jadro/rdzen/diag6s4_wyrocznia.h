#pragma once
/*
 * Faza 6-S.4-R - WYLACZNIE diagnostyka (sterownik testu natywnego w kernel.cpp pod BURSZTYN_DIAG_SHM_6S4 i test hosta
 * testy/test_6s4_cykl_shm_host.cpp). Czysta ocena cyklu zycia przestrzeni adresowej testowanego procesu:
 *   licznik przed uruchomieniem N, podczas zycia N + 1, po zakonczonym sprzataniu N,
 *   TA konkretna przestrzen (wskaznik z tablicy procesow) zarejestrowana podczas zycia i niezarejestrowana po.
 * Sesja kvm-1 oczekiwala blednie N - 1 po sprzataniu (N zmierzone PRZED uruchomieniem procesu).
 */
#include <stdint.h>

namespace Diag6s4Wyrocznia {

enum : uint32_t {
    BLAD_LICZNIK_ZYWY = 1U << 0,          // podczas zycia licznik != N + 1
    BLAD_LICZNIK_PO = 1U << 1,            // po sprzataniu licznik != N
    BLAD_ZAREJESTROWANA_ZYWY = 1U << 2,   // przestrzen procesu niezarejestrowana podczas zycia
    BLAD_ZAREJESTROWANA_PO = 1U << 3,     // przestrzen procesu nadal zarejestrowana po sprzataniu (wyciek)
    BLAD_WSKAZNIK = 1U << 4,              // brak wskaznika przestrzeni procesu
};

struct CyklPrzestrzeni {
    uint64_t przed, zywy, po;
    bool zarejestrowana_zywy, zarejestrowana_po, wskaznik;
};

inline uint32_t ocen(const CyklPrzestrzeni& c) {
    uint32_t m = 0;
    if (c.zywy != c.przed + 1) m |= BLAD_LICZNIK_ZYWY;
    if (c.po != c.przed) m |= BLAD_LICZNIK_PO;
    if (!c.zarejestrowana_zywy) m |= BLAD_ZAREJESTROWANA_ZYWY;
    if (c.zarejestrowana_po) m |= BLAD_ZAREJESTROWANA_PO;
    if (!c.wskaznik) m |= BLAD_WSKAZNIK;
    return m;
}

}  // namespace Diag6s4Wyrocznia
