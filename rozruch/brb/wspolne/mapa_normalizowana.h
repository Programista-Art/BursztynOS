/*
 * BRB - Faza 4B: normalizacja migawki mapy pamieci UEFI do mapy systemu operacyjnego.
 *
 * Wejscie: widok zweryfikowany przez waliduj_mape (mapa_pamieci.h: krok, wersja, wyrownanie, zero stron,
 * przepelnienie, nakladanie). Deskryptory firmware NIE sa modyfikowane - normalizacja tworzy osobna liste.
 *
 * Algorytm (deterministyczny, ograniczony): (1) kazdy deskryptor -> zakres z klasa (klasyfikuj_typ + atrybut
 * EFI_MEMORY_RUNTIME: RAM z tym atrybutem jest uslugami runtime), kontrola limitu 2^52; (2) sortowanie przez
 * wstawianie po adresie poczatku (n <= pojemnosc); (3) kontrola nakladania (po sortowaniu: sasiad); (4) scalanie
 * wylacznie zakresow przylegajacych o tej samej klasie, tym samym typie EFI i tych samych atrybutach; (5) luki
 * zliczane, nigdy nie publikowane jako RAM.
 *
 * Projekcja na tag Multiboot2 typu 6 (spec. Multiboot2 3.6.8) opisuje stan PO udanym ExitBootServices: RAM
 * (typ 1) = Conventional + BootServices + Loader; ACPI reclaim = 3; ACPI NVS = 4; Unusable = 5; wszystko inne
 * (runtime, MMIO, reserved, persistent, unaccepted, nieznane) = 2. Wlasnosc (obraz, tablice, informacje,
 * moduly) NIE jest kodowana typem mapy - opisuja ja zakresy kontraktu (PMM rezerwuje je na typie 1).
 * W Fazie 4B wynik jest zawsze MIGAWKA (finalizacja_mapy.h), nigdy mapa ostateczna.
 */
#ifndef BRB_MAPA_NORMALIZOWANA_H
#define BRB_MAPA_NORMALIZOWANA_H

#include <stdint.h>

#include "mapa_pamieci.h"

namespace brb {

constexpr uint64_t MN_LIMIT_ADRESU = 1ULL << 52;          // architektoniczny MAXPHYADDR x86-64
constexpr uint64_t MN_ATRYBUT_RUNTIME = 0x8000000000000000ULL;
constexpr uint32_t MN_ROZMIAR_WPISU_MB2 = 24;
constexpr uint32_t MN_NAGLOWEK_MB2 = 16;
/*
 * Limit PMM jadra (pmm.cpp): tablica zakresy_hhdm ma MAKS_ZAKRESOW_HHDM = 128 miejsc; JEDNO zajmuje zawsze podklad
 * obrazu (dodaj_zakres_direct_map), kazdy wpis typu 1 zaczynajacy sie ponizej 4 GiB (MAKS_ADRES_FIZYCZNY_PMM) -
 * jedno kolejne; wpisy >= 4 GiB sa przez PMM ignorowane. Przepelnienie = PMM odmawia startu (ZA_DUZO_ZAKRESOW).
 * Efektywny limit: 127 wpisow typu 1 ponizej 4 GiB (po scaleniu sasiednich wpisow tego samego typu).
 */
constexpr uint32_t MN_SLOTY_HHDM_JADRA = 128;
constexpr uint32_t MN_SLOTY_ZAJETE_PRZEZ_OBRAZ = 1;
constexpr uint32_t MN_MAKS_RAM_JADRA = MN_SLOTY_HHDM_JADRA - MN_SLOTY_ZAJETE_PRZEZ_OBRAZ;   // 127
constexpr uint64_t MN_LIMIT_PMM = 0x100000000ULL;

enum class KlasaNormalizowana : uint8_t {
    Dostepna = 1,       // EfiConventionalMemory - wolna juz przed EBS
    OdzyskiwalnaPoEbs,  // EfiBootServicesCode/Data - wolna dopiero po udanym EBS
    Ladowarka,          // EfiLoaderCode/Data - przydzialy ladowarek; po EBS RAM, wlasnosc opisuje kontrakt
    UslugiRuntime,      // Runtime Code/Data, PalCode albo RAM z EFI_MEMORY_RUNTIME - zachowac
    AcpiOdzyskiwalna,
    AcpiNvs,            // nigdy nie odzyskiwana
    Zarezerwowana,
    Mmio,
    Uszkodzona,
    Trwala,
    Niezaakceptowana,
    Nieznana,           // nigdy RAM
};

struct ZakresNormalizowany {
    uint64_t poczatek;
    uint64_t koniec;        // wylacznie
    uint64_t atrybuty;
    uint32_t typ_efi;
    KlasaNormalizowana klasa;
    uint8_t zarezerwowane[3];
};
static_assert(sizeof(ZakresNormalizowany) == 32, "ZakresNormalizowany: 32 B");

enum class BladNormalizacji : uint8_t {
    Brak = 0,
    BrakDanych,
    ZaMaloMiejsca,      // wiecej zakresow niz pojemnosc wyniku
    PozaZakresem,       // koniec > 2^52
    Nakladanie,         // obrona w glab (waliduj_mape juz to sprawdza)
    ZaDuzoZakresowRam,  // > MN_MAKS_RAM_JADRA zakresow typu 1 ponizej 4 GiB po scaleniu (limit PMM jadra)
    BuforMb2ZaMaly,
};

struct MapaNormalizowana {
    ZakresNormalizowany* zakresy;   // bufor dostarczony przez wywolujacego (strony BRB)
    uint32_t pojemnosc;
    uint32_t liczba;
    uint32_t deskryptory;           // liczba deskryptorow firmware
    uint32_t scalone;               // ile deskryptorow wchlonelo scalanie
    uint32_t luki;
    uint64_t bajty_luk;
    uint64_t klucz;                 // MapKey migawki (diagnostyka; nie jest kluczem EBS w 4B)
    uint64_t strony_klasy[13];      // indeks = KlasaNormalizowana
};

KlasaNormalizowana klasa_normalizowana(uint32_t typ_efi, uint64_t atrybuty);
// Typ Multiboot2 (po EBS) dla klasy.
uint32_t typ_mb2(KlasaNormalizowana k);
const char* nazwa_klasy_normalizowanej(KlasaNormalizowana k);
const char* opis_bledu_normalizacji(BladNormalizacji b);

BladNormalizacji normalizuj_mape(const WidokMapy& widok, uint64_t klucz, MapaNormalizowana* wynik);

// Klasa pokrywajaca W CALOSCI [p, p+n) - false, gdy zakres przecina luke albo dwie rozne klasy.
bool klasa_zakresu(const MapaNormalizowana& m, uint64_t p, uint64_t n, KlasaNormalizowana* klasa);
// Czy [p, p+n) przecina jakikolwiek zakres danej klasy.
bool przecina_klase(const MapaNormalizowana& m, uint64_t p, uint64_t n, KlasaNormalizowana klasa);

// Tag MB2 typu 6 (naglowek + wpisy 24 B, scalone sasiednie wpisy tego samego typu MB2). Zwraca rozmiar tagu
// (bez dopelnienia do 8) w *rozmiar i liczbe wpisow typu 1 ponizej 4 GiB (licznik limitu PMM) w *zakresy_ram.
// cel == nullptr: przebieg "na sucho" (tylko rozmiar i kontrola limitu, bez zapisu) - przebudowa atomowa.
BladNormalizacji zapisz_tag_mapy_mb2(const MapaNormalizowana& m, uint8_t* cel, uint32_t pojemnosc, uint32_t* rozmiar,
                                     uint32_t* zakresy_ram);
// Gorne ograniczenie rozmiaru tagu 6 dla mapy (przed scaleniem typow MB2) - planowanie pojemnosci.
uint32_t maks_rozmiar_tagu_mapy(uint32_t zakresy);

}  // namespace brb

#endif
