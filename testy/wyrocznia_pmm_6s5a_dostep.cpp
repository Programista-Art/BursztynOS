/*
 * Bursztyn OS - Faza 6-S.5a-FAIL-AUD-R: jednostka translacji wyroczni PMM z PRODUKCYJNYM jadro/mm/pmm.cpp (bez zmian,
 * BURSZTYN_PMM_HOST_TEST) i akcesorami TYLKO DO ODCZYTU surowych map z anonimowej przestrzeni nazw oraz produkcyjnego
 * predykatu dostepnosci. Zadnej logiki PMM tutaj nie ma.
 */
#include "jadro/mm/pmm.cpp"

extern "C" const uint8_t* wyrocznia_mapa_bitowa() { return mapa_bitowa; }
extern "C" const uint8_t* wyrocznia_mapa_dostepnosci() { return mapa_dostepnosci; }
extern "C" uint64_t wyrocznia_rozmiar_mapy() { return sizeof(mapa_bitowa); }
extern "C" uint64_t wyrocznia_max_ramek() { return MAX_RAMEK; }
extern "C" bool wyrocznia_ramka_dostepna(uint64_t n) { BlokadaPMM b; return ramka_dostepna(n); }
