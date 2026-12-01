#pragma once
#include <stdint.h>
// BWS 113: wersja 1 zachowana; wersja 2 dodaje rewizje. BWS 115: potwierdzanie.
namespace PzbPolityka {
constexpr uint32_t WERSJA=1,MAKS=16;
struct Wpis {
    uint32_t pid, czlonkowie;
    uint64_t generacja,domena,bazowe,wlasne,dziedziczone,domenowe,efektywne;
};
struct Migawka {uint32_t wersja,liczba,zarzadzanie_dostepne,rezerwa;Wpis wpisy[MAKS];};
static_assert(sizeof(Wpis)==64 && sizeof(Migawka)==1040,"ABI inspekcji domen PZB");
// Na tym etapie publicznie zweryfikowana kategoria. Pozostale maski sa tylko inspekcja.
constexpr uint64_t OBSLUGIWANE=(UINT64_C(1)<<0)|(UINT64_C(1)<<1)|(UINT64_C(1)<<2)|(UINT64_C(1)<<8);
struct WpisV2 {Wpis p;uint64_t rewizja;uint32_t flagi,rezerwa;};
constexpr uint32_t ZARZADZALNA=1,DELEGACJA_W_TOKU=2,ZLECENIE_UNIEWAZNIONE=4,KONTEKST_ZLECENIA=8;
struct MigawkaV2 {uint32_t wersja,liczba,zarzadzanie_dostepne,pojemnosc_domen;uint64_t obslugiwane;uint32_t wolne_domeny,rezerwa;WpisV2 wpisy[MAKS];};
static_assert(sizeof(WpisV2)==80 && sizeof(MigawkaV2)==1312,"ABI inspekcji 113 v2");
struct Blokada {uint64_t domena_nadawcy,domena_odbiorcy,zakres;uint32_t czlonkowie,flagi;};
// 113 v3: identyczna migawka v2 + jeden autorytatywny blokujacy odbiorca na proces.
struct MigawkaV3 {MigawkaV2 v2;Blokada blokady[MAKS];};
static_assert(sizeof(Blokada)==32&&sizeof(MigawkaV3)==1824,"ABI 113 v3");
enum Operacja : uint32_t {PRZYGOTUJ=1,PRZYGOTUJ_DOMYSLNE=2,ZATWIERDZ=3,ANULUJ=4};
struct Zadanie {uint32_t wersja,operacja,pid,rezerwa;uint64_t generacja,domena,rewizja,ograniczenia,potwierdzenie;};
static_assert(sizeof(Zadanie)==56,"ABI BWS 115");
enum Wynik : uint64_t {OK=1,BRAK_UPRAWNIEN=2,ZLY_BUFOR=3,ZLA_WERSJA=4,BRAK_CELU=5,
    NIEAKTUALNE=6,NIEOBSLUGIWANE=7,CHRONIONY=8,ZAJETY=9,BLAD=10,BRAK_INTERAKCJI=11,ZLE_POTWIERDZENIE=12,COFNIECIE_NIEUDANE=13,NIEAKTUALNE_PO_COFNIECIU=14,AUTORYZACJA_PO_COFNIECIU=15};
constexpr uint64_t PIERWSZE_POTWIERDZENIE=1024;
inline const char* komunikat(uint64_t r){switch(r){
    case OK:return "Polityka zatwierdzona przez jądro.";
    case BRAK_UPRAWNIEN:return "Brak uprawnienia zweryfikowanej Tarczy do zarządzania.";
    case ZLY_BUFOR:return "Niepoprawny bufor żądania.";
    case ZLA_WERSJA:return "Nieobsługiwana wersja interfejsu.";
    case BRAK_CELU:return "Proces lub domena już nie istnieje.";
    case NIEAKTUALNE:return "Proces, skład lub polityka domeny uległy zmianie. Odśwież i potwierdź ponownie.";
    case NIEOBSLUGIWANE:return "Żądane ograniczenie nie jest publicznie obsługiwane.";
    case CHRONIONY:return "Chroniona domena systemowa — zmiana niedostępna.";
    case ZAJETY:return "Zasób zajęty: operacja sieciowa lub zachowane przekazanie. Polityka bez zmian.";
    case COFNIECIE_NIEUDANE:return "Cleanup nieukończony. Polityka bez zmian; część połączeń TCP mogła zostać zamknięta.";
    case NIEAKTUALNE_PO_COFNIECIU:return "Cel lub skład domeny zmienił się podczas cleanup. Polityka bez zmian; TCP mogły zostać zamknięte.";
    case AUTORYZACJA_PO_COFNIECIU:return "Autoryzacja lub fokus wygasły podczas cleanup. Polityka bez zmian; TCP mogły zostać zamknięte.";
    case BRAK_INTERAKCJI:return "Wymagana nowa lokalna akcja w aktywnym oknie Tarczy.";
    case ZLE_POTWIERDZENIE:return "Potwierdzenie wygasło lub zostało już wykorzystane.";
    default:return "Nie udało się zastosować polityki. Odśwież stan.";
}
}
}
