#pragma once
// Wspolna, tylko odczytowa tozsamosc bajtow BUR. Nie nadaje praw ani ProductId.
#include <stdint.h>
#include <stddef.h>
namespace TozsamoscObrazu {
enum Stan : uint32_t { NIEUSTALONA=0, USTALONA=1, BLAD_SKROTU=2 };
enum Algorytm : uint32_t { BRAK_ALGORYTMU=0, SHA256=1 };
enum Pochodzenie : uint32_t { NIEZNANE=0, ZAKRES_SYSTEMOWY=1, POZA_ZAKRESEM_SYSTEMOWYM=2 };
enum Podpis : uint32_t { NIE_SPRAWDZANO=0, RELEASE_POPRAWNY=1, PODPIS_BRAK_PLIKU=2, PODPIS_BLAD_ODCZYTU=3, PODPIS_ZLY_ROZMIAR=4, PODPIS_NIEZGODNY=5, PODPIS_BRAK_CRYPTO=6 };
enum Systemowa : uint32_t { NIE_POTWIERDZONO=0, WBUDOWANY_SKROT=1, RELEASE_LOADER=2 };
enum Rola : uint32_t { BRAK_ROLI=0, KOMPONENT_WBUDOWANY=1, TARCZA_DOKLADNY_OBRAZ=2 };
enum Produkt : uint32_t { BRAK_UWIERZYTELNIONEGO_PRODUKTU=0 };
struct Obraz {
    uint32_t stan,algorytm;
    uint64_t rozmiar;
    uint8_t sha256[32];
    uint32_t format_bur,pochodzenie,podpis,systemowa,rola,produkt;
};
static_assert(sizeof(Obraz)==72 && offsetof(Obraz,sha256)==16,"ABI tozsamosci obrazu");
// BWS 117: arg1=bufor wejscia/wyjscia, arg2=dokladny rozmiar,
// arg3=wersja 1, arg4=0. Wejscie: wersja,rozmiar,pid,rezerwa=0,generacja;
// obraz musi byc wyzerowany. Sukces zwraca te same PID/generacje i sidecar.
constexpr uint32_t WERSJA=1;
struct Inspekcja {
    uint32_t wersja,rozmiar,pid,rezerwa;
    uint64_t generacja;
    Obraz obraz;
};
static_assert(sizeof(Inspekcja)==96 && offsetof(Inspekcja,obraz)==24,"ABI BWS 117 v1");
enum Wynik : uint64_t { OK=1,BRAK_UPRAWNIEN=2,ZLY_BUFOR=3,ZLA_WERSJA=4,
    BRAK_CELU=5,NIEAKTUALNE=6,ZLY_ARGUMENT=7 };
inline void szesnastkowo(const Obraz& o,char* out,size_t n) {
    if(!out||!n)return;
    out[0]=0;if(n<65||o.stan!=USTALONA||o.algorytm!=SHA256)return;
    constexpr char cyfry[]="0123456789abcdef";
    for(size_t i=0;i<32;++i){out[2*i]=cyfry[o.sha256[i]>>4];out[2*i+1]=cyfry[o.sha256[i]&15];}
    out[64]=0;
}
}
