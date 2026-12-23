/*
 * BRB - Faza 4B: wykrycie i walidacja RSDP ACPI z tablicy konfiguracji UEFI.
 *
 * UEFI 2.10, 4.6 (EFI_CONFIGURATION_TABLE: EFI_GUID + VOID*, 24 B na x64) i 4.6.1.1 (ACPI_20_TABLE_GUID,
 * ACPI_TABLE_GUID); ACPI 6.5, 5.2.5.3 (RSDP: "RSD PTR ", suma 20 B, Revision 0 = ACPI 1.0 / 2 = ACPI 2.0+,
 * Length i suma rozszerzona po CALEJ strukturze Length bajtow).
 *
 * Kolejnosc odczytu bez czytania poza zwalidowana dlugosc: 20 B (podpis, suma v1, rewizja) -> 36 B (Length) ->
 * Length B (suma rozszerzona po pelnej strukturze w pamieci firmware). Odczyt idzie przez DostepOdczytu, ktory
 * w BRB sprawdza pokrycie zakresu przez mape (bez luk i MMIO). Wynikiem jest KOPIA zwalidowanej struktury -
 * tabele RSDT/XSDT pozostaja w pamieci firmware (adresy fizyczne w kopii), niczego nie przenosimy ani nie
 * nadpisujemy. Akceptowane rewizje: 0 i 2 (inne = jawna odmowa).
 */
#ifndef BRB_ACPI_RSDP_H
#define BRB_ACPI_RSDP_H

#include <stdint.h>

namespace brb {

constexpr uint32_t ACPI_RSDP_V1 = 20;
constexpr uint32_t ACPI_RSDP_V2 = 36;
constexpr uint32_t ACPI_RSDP_MAKS = 256;          // limit BRB (ACPI 6.5: 36 B; jadro przyjmuje <= 4096)
constexpr uint64_t ACPI_MAKS_WPISOW_KONFIGURACJI = 1024;
constexpr uint32_t ACPI_ROZMIAR_WPISU_KONFIGURACJI = 24;

extern const uint8_t GUID_ACPI_20[16];
extern const uint8_t GUID_ACPI_10[16];

struct DostepOdczytu {
    // Zwraca wskaznik do n bajtow pod pa albo nullptr (zakres nieopisany, MMIO, przepelnienie).
    const uint8_t* (*czytaj)(void* kontekst, uint64_t pa, uint64_t n);
    void* kontekst;
};

enum class BladAcpi : uint8_t {
    Brak = 0,
    BrakTablicyKonfiguracji,
    ZaDuzoWpisow,
    TablicaPozaZakresem,
    BrakRsdp,                // zaden wpis ACPI nie daje poprawnego RSDP
    Nieczytelny,
    ZlaSygnatura,
    ZlaSumaV1,
    NieobslugiwanaRewizja,
    ZlaDlugosc,
    ZlaSumaRozszerzona,
    ZlyAdresTablic,          // RSDT/XSDT == 0 albo poza zakresem
};

struct WynikAcpi {
    BladAcpi blad;
    BladAcpi blad_20;        // przyczyna odrzucenia wpisu ACPI 2.0 (diagnostyka)
    bool z_guid_20;
    uint8_t rewizja;
    uint32_t dlugosc;        // bajty kopii (20 dla rewizji 0)
    uint64_t adres;          // PA oryginalu
    uint64_t rsdt;
    uint64_t xsdt;           // 0 dla rewizji 0
    uint32_t wpisy_konfiguracji;
    uint8_t kopia[ACPI_RSDP_MAKS];
};

// Walidacja pojedynczej struktury pod pa (bez tablicy konfiguracji).
BladAcpi waliduj_rsdp(const DostepOdczytu& d, uint64_t pa, bool wymagaj_20, WynikAcpi* w);
// Przeszukanie tablicy konfiguracji (tablica - PA tablicy EFI_CONFIGURATION_TABLE, liczba - NumberOfTableEntries).
BladAcpi znajdz_rsdp(const DostepOdczytu& d, uint64_t tablica, uint64_t liczba, WynikAcpi* w);
const char* opis_bledu_acpi(BladAcpi b);
uint8_t suma_bajtow(const uint8_t* p, uint32_t n);

}  // namespace brb

#endif
