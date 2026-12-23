/*
 * BRB - Faza 4B: wybor trybu GOP i walidacja geometrii bufora ramki (logika niezalezna od firmware).
 *
 * UEFI 2.10, 12.9 (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION, EFI_GRAPHICS_PIXEL_FORMAT, EFI_PIXEL_BITMASK).
 * Polityka: architektura-uefi.md §7. Obsluga jadra (sterowniki/grafika/grafika.cpp): tag MB2 8, typ RGB, 32 bpp,
 * pola koloru R=16/8, G=8/8, B=0/8 (XRGB8888 w slowie LE). Zgodne formaty GOP: PixelBlueGreenRedReserved8BitPerColor
 * albo PixelBitMask z maskami R=0x00FF0000, G=0x0000FF00, B=0x000000FF. PixelRedGreenBlueReserved8BitPerColor
 * (XBGR8888) - deterministyczny blad "format nieobslugiwany przez jadro"; PixelBltOnly - brak bufora ramki.
 * Wybor: 1) dokladnie preferowana rozdzielczosc (1280x720), 2) najwiekszy zgodny <= 1920x1080 (pole, potem
 * szerokosc), 3) tryb biezacy, jesli zgodny. Remisy: najnizszy numer trybu.
 * Geometria: szer/wys >= 64, PixelsPerScanLine >= szer, pitch = PPSL * 4 (32 bity), wymagane = pitch * wys
 * <= FrameBufferSize; adres != 0, adres + FrameBufferSize bez przepelnienia i < 2^MAXPHYADDR (adres > 4 GiB
 * dozwolony - pole tagu ma 64 bity). Zakres opisywany jadru = pitch * wys (nigdy wiecej niz firmware zglosilo).
 */
#ifndef BRB_GRAFIKA_TRYB_H
#define BRB_GRAFIKA_TRYB_H

#include <stdint.h>

namespace brb {

constexpr uint32_t GOP_FORMAT_RGBX = 0;     // PixelRedGreenBlueReserved8BitPerColor (XBGR8888)
constexpr uint32_t GOP_FORMAT_BGRX = 1;     // PixelBlueGreenRedReserved8BitPerColor (XRGB8888)
constexpr uint32_t GOP_FORMAT_MASKA = 2;    // PixelBitMask
constexpr uint32_t GOP_FORMAT_BLT = 3;      // PixelBltOnly
constexpr uint32_t GOP_MIN_WYMIAR = 64;
constexpr uint32_t GOP_MAKS_WYMIAR = 16384;

struct TrybGop {
    uint32_t numer;
    uint32_t szerokosc;
    uint32_t wysokosc;
    uint32_t format;
    uint32_t maska_r, maska_g, maska_b, maska_x;
    uint32_t piksele_na_linie;
};

struct PreferencjeGrafiki {
    uint32_t szerokosc;       // 1280 (gfxmode produkcyjnego grub.cfg)
    uint32_t wysokosc;        // 720
    uint32_t maks_szerokosc;  // 1920
    uint32_t maks_wysokosc;   // 1080
};
constexpr PreferencjeGrafiki PREFERENCJE_GRAFIKI = {1280, 720, 1920, 1080};

enum class BladGrafiki : uint8_t {
    Brak = 0,
    BrakProtokolu,
    BrakTrybow,
    FormatXbgr,              // XBGR8888 - nieobslugiwany przez obecne jadro
    FormatBltOnly,           // brak bezposredniego bufora ramki
    FormatNieznany,
    MaskiNiezgodne,          // PixelBitMask z maskami innymi niz XRGB8888
    WymiaryNiepoprawne,
    PitchNiepoprawny,
    BuforZaMaly,             // pitch * wysokosc > FrameBufferSize
    AdresNiepoprawny,        // 0, przepelnienie albo >= 2^MAXPHYADDR
    ZadenTrybNiezgodny,
    BladFirmware,            // QueryMode/SetMode/LocateHandleBuffer
    InfoNiepoprawne,         // SizeOfInfo za male
};

struct OpisFramebuffera {
    uint64_t adres;
    uint64_t rozmiar_firmware;   // FrameBufferSize
    uint64_t rozmiar_widoczny;   // pitch * wysokosc (zakres kontraktu)
    uint32_t pitch;
    uint32_t szerokosc;
    uint32_t wysokosc;
    uint8_t bpp;
    uint8_t poz_r, rozm_r, poz_g, rozm_g, poz_b, rozm_b;
    uint8_t format_gop;
    uint32_t numer_trybu;
};

// Zgodnosc formatu pikseli z jadrem.
BladGrafiki format_zgodny(const TrybGop& t);
// Indeks wybranego trybu w tablicy albo -1 (blad w *blad: ZadenTrybNiezgodny / FormatXbgr gdy jedyne tryby XBGR).
int32_t wybierz_tryb(const TrybGop* tryby, uint32_t liczba, uint32_t biezacy, const PreferencjeGrafiki& p, BladGrafiki* blad);
// Walidacja geometrii trybu wzgledem bufora ramki zgloszonego przez firmware PO ustawieniu trybu.
BladGrafiki waliduj_framebuffer(const TrybGop& t, uint64_t adres, uint64_t rozmiar, unsigned bity_fizyczne,
                                OpisFramebuffera* wynik);
const char* opis_bledu_grafiki(BladGrafiki b);

}  // namespace brb

#endif
