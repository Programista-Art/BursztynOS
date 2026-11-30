/*
 * BRB - Faza 4B: oryginalny, ograniczony serializator przejsciowej struktury informacji rozruchu w formacie
 * zgodnym z Multiboot2 (specyfikacja Multiboot2 1.0, rozdz. 3.6: naglowek 8 B {total_size, reserved}, tagi
 * wyrownane do 8 B, tag koncowy {0, 8}). To format DANYCH czytany przez obecnych konsumentow jadra (audyt:
 * docs/brb/faza-4b-informacje-rozruchowe.md §2) - nie zaleznosc od GRUB. Wejscie jadra pozostaje natywne
 * (wejscie_jadra64, RSI = kontrakt); `_start` (MB2) nie jest uzywane.
 *
 * Tagi (wylacznie potrzebne konsumentom):
 *   1  linia polecen            kernel.cpp (testy, refresh), aktualizacja.cpp (slot), instalator.cpp (tryb)
 *   2  nazwa programu           "Bursztynowy Program Rozruchowy" (diagnostyka; jadro nie wymaga)
 *   21 baza ladowania (u32)     RZECZYWISTA baza fizyczna podkladu (adapter MB2 jadra porownuje z PA obrazu)
 *   3  moduly (u32 start/koniec + etykieta)   tapety.cpp, kernel.cpp, adapter kontraktu
 *   8  framebuffer RGB 32 bpp (adres u64)     grafika.cpp (pola koloru 16/8, 8/8, 0/8)
 *   12 tablica systemowa EFI x64 (u64)        grafika.cpp (wybor sterownika GOP), instalator.cpp (tryb UEFI)
 *                                             - jadro sprawdza WYLACZNIE obecnosc tagu, nie dereferencjonuje
 *   14 / 15 kopia RSDP v1 / v2  acpi.cpp (suma po calym Length kopii)
 *   6  mapa pamieci (wpisy 24 B) PMM (przez kontrakt), adapter MB2  -- OSTATNI przed tagiem 0 (przebudowa w 4C)
 *   0  koniec
 * Pominiete swiadomie: 4 (basic meminfo - brak konsumenta), 17 (mapa EFI - brak konsumenta), 20 (EFI boot
 * services NIE zakonczone - przekazanie planowane jest PO EBS, tag bylby falszywy), 19 (EFI32).
 * Gwarancje: kontrola pojemnosci przed kazdym zapisem, dopelnienie zerami, lancuchy ASCII 0x20..0x7E z NUL,
 * brak obcinania adresow (pola 32-bit tylko dla wartosci < 2^32 - inaczej blad), rozmiar calkowity w naglowku.
 */
#ifndef BRB_INFORMACJE_MB2_H
#define BRB_INFORMACJE_MB2_H

#include <stdint.h>

#include "acpi_rsdp.h"
#include "grafika_tryb.h"
#include "mapa_normalizowana.h"

namespace brb {

constexpr const char* NAZWA_PROGRAMU_ROZRUCHOWEGO = "Bursztynowy Program Rozruchowy";
// Linia polecen domyslnego wpisu produkcyjnego ("Bursztyn OS", Makefile: BURSZTYN_REFRESH_HZ=60,
// BURSZTYN_VIDEO_MODE=1280x720). Konfiguracja BRB.CFG - pozniejsza faza.
constexpr const char* LINIA_POLECEN_DOMYSLNA = "bursztyn.refresh=60 bursztyn.video=1280x720";
constexpr uint32_t MB2_MAKS_LINIA = 1024;
constexpr uint32_t MB2_MAKS_NAZWA = 64;
constexpr uint32_t MB2_MAKS_ROZMIAR = 1024 * 1024;   // KontraktPamieci::MAKS_ROZMIAR_INFORMACJI

enum Mb2Tag : uint32_t {
    MB2_KONIEC = 0, MB2_LINIA = 1, MB2_NAZWA = 2, MB2_MODUL = 3, MB2_MAPA = 6, MB2_FRAMEBUFFER = 8,
    MB2_EFI64 = 12, MB2_ACPI_STARY = 14, MB2_ACPI_NOWY = 15, MB2_BAZA = 21,
};

struct ModulMb2 {
    uint64_t poczatek;
    uint64_t koniec;      // wylacznie
    const char* etykieta;
};

struct DaneInformacji {
    const char* linia_polecen;
    const char* nazwa;
    uint64_t baza_ladowania;            // PA podkladu (musi byc < 2^32)
    const ModulMb2* moduly;
    uint32_t liczba_modulow;
    const OpisFramebuffera* framebuffer;   // wymagany
    const WynikAcpi* acpi;              // nullptr = brak tagow ACPI
    uint64_t tablica_systemowa;         // 0 = brak tagu 12
    const MapaNormalizowana* mapa;      // wymagana
};

struct UkladInformacji {
    uint32_t rozmiar;                   // total_size
    uint32_t przes_mapy;                // przesuniecie tagu 6
    uint32_t rozmiar_mapy;              // rozmiar tagu 6 (bez dopelnienia)
    uint32_t zakresy_ram;               // wpisy typu 1
    uint32_t liczba_tagow;
};

enum class BladInformacji : uint8_t {
    Brak = 0,
    BrakDanych,
    BrakPojemnosci,
    LiniaNiepoprawna,
    NazwaNiepoprawna,
    ModulNiepoprawny,
    BazaNiereprezentowalna,
    FramebufferNiepoprawny,
    AcpiNiepoprawne,
    Mapa,                // blad zapisz_tag_mapy_mb2 (szczegol: blad_mapy)
    Wyrownanie,
};

BladInformacji serializuj_informacje(const DaneInformacji& d, uint8_t* bufor, uint32_t pojemnosc, UkladInformacji* u,
                                     BladNormalizacji* blad_mapy);
// Plan przebudowy BEZ zapisu: nowy uklad (rozmiar tagu 6, total_size) i kontrola limitu PMM oraz pojemnosci.
BladInformacji planuj_przebudowe_mapy(const MapaNormalizowana& m, uint32_t pojemnosc, const UkladInformacji& teraz,
                                      UkladInformacji* nowy, BladNormalizacji* blad_mapy);
// Przebudowa w miejscu tagu 6 + tagu 0 (Faza 4C po nowej migawce): poprzednie tagi bez zmian, nowy total_size.
// Najpierw planuj_przebudowe_mapy - przy bledzie bufor NIE jest zmieniany.
BladInformacji przebuduj_mape(const MapaNormalizowana& m, uint8_t* bufor, uint32_t pojemnosc, UkladInformacji* u,
                              BladNormalizacji* blad_mapy);
const char* opis_bledu_informacji(BladInformacji b);

}  // namespace brb

#endif
