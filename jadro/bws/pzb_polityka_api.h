#pragma once
#include <stdint.h>
// Odczyt PZB 113, wersja 1. Brak interfejsu mutacji do czasu autoryzacji operatora.
namespace PzbPolityka {
constexpr uint32_t WERSJA=1,MAKS=16;
struct Wpis {
    uint32_t pid, czlonkowie;
    uint64_t generacja,domena,bazowe,wlasne,dziedziczone,domenowe,efektywne;
};
struct Migawka {uint32_t wersja,liczba,zarzadzanie_dostepne,rezerwa;Wpis wpisy[MAKS];};
static_assert(sizeof(Wpis)==64 && sizeof(Migawka)==1040,"ABI inspekcji domen PZB");
}
