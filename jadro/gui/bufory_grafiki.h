#pragma once
#include "jadro/mm/zarezerwowane_va.h"
#include "jadro/mm/wlasnosc_ramek.h"
#include <stddef.h>
#include <stdint.h>
// Wspolna galaz PML4, supervisor-only. Inicjalizacja przed pierwszym Ring3.
constexpr uint64_t BUFORY_GRAFIKI_BAZA=0xffff900000000000ULL;
static_assert(BUFORY_GRAFIKI_BAZA==ZarezerwowaneVA::GRAFIKA_BUFORY_BAZA,"baza buforow grafiki musi zgadzac sie z zarezerwowane_va.h");
constexpr size_t BUFORY_GRAFIKI_SLOT=64ULL*1024*1024;
constexpr unsigned BUFORY_GRAFIKI_SLOTOW=48;
bool bufory_grafiki_inicjalizuj();
void* bufor_grafiki_alokuj(size_t bajty);
void* bufor_grafiki_alokuj_strony(size_t bajty, void** out_ramki, size_t max_ramek, size_t* out_liczba_ramek);
/* BOOT-SAFE-R (R-A1) / R2: false = co najmniej jedna strona niezwolniona (slot terminalnie zatrzymany), slot juz
 * zatrzymany albo niepoprawny wskaznik. Tozsamosc ramki nieprzyjetej przez PMM zostaje w rekordzie terminalnym slotu
 * (WlasnoscRamek::RekordZasobu), a strony za nia - nietkniete w tablicy stron slotu; wariant bez wyniku
 * (bufor_grafiki_zwolnij) jest wiec bezpieczny dla wywolujacych, ktore i tak porzucaja wskaznik. Slot terminalny nigdy
 * nie wraca do puli (rozmiary[i] != 0). */
bool bufor_grafiki_zwolnij_sprawdzone(void*);
void bufor_grafiki_zwolnij(void*);
struct BuforyGrafikiStatystyki {
    uint64_t ramki_zwolnione, ramki_zatrzymane, ramki_anomalne, ramki_nierozstrzygniete, sloty_zatrzymane;
};
BuforyGrafikiStatystyki bufory_grafiki_statystyki();
/* BOOT-SAFE-R2: kopia rekordu terminalnego slotu (diagnostyka/testy; nie uprawnia do mapowania ani zwalniania). */
bool bufory_grafiki_rekord(unsigned slot, WlasnoscRamek::RekordZasobu* out);
uint64_t bufory_grafiki_bajty();
uint64_t bufory_grafiki_alokacje();
