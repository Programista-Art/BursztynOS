#pragma once
#include <stddef.h>
#include <stdint.h>
#include "tozsamosc_obrazu.h"
#include "krypto_weryfikacja.h"
namespace TozsamoscProduktu {
inline constexpr size_t MAKS_DOKUMENT=2560,MAKS_KOMPONENTOW=16,MAKS_KANDYDATOW=4,MAKS_KLUCZY=16,MAKS_ZAKRESOW=32;
inline constexpr uint8_t D_SIGNATURE[32]="BURSZTYN:APP-IDENTITY:1";
inline constexpr uint8_t D_RELEASE[32]="BURSZTYN:APP-RELEASE:1";
inline constexpr uint8_t D_KEY[32]="BURSZTYN:APP-KEY:1";
static_assert(sizeof(D_SIGNATURE)==32 && sizeof(D_RELEASE)==32 && sizeof(D_KEY)==32,
              "32-bajtowe etykiety separacji dziedzin");
struct Bufor {const uint8_t* dane=nullptr;size_t rozmiar=0;};
enum class Stan : uint32_t { Ok, Uwierzytelniona, BrakDokumentu, ZlyArgument, ZlyFormat,
    Nieobslugiwane, NieznanyKlucz, BrakZakresu, NiezgodnyPodpis, NiezgodnyObraz,
    Niejednoznaczna, BrakPamieci, CryptoNiedostepne, CryptoBlad, ZlaKonfiguracja, BrakObrazu, Limit };
struct Naglowek {uint8_t wydawca[32]{},produkt[32]{},klucz[32]{};uint64_t epoka=0,sekwencja=0;uint32_t kanal=0,architektura=0x3e;};
struct Wpis {uint8_t komponent[16]{};uint16_t format=0,architektura=0x3e,abi=1,algorytm=1;
    uint64_t rozmiar=0;uint8_t sha256[32]{};uint32_t rola_deklarowana=0;};
// Widok pozycza NIEZMIENNY, prywatny bufor. Wlasciciel utrzymuje go i trust
// przez calosc synchronicznej operacji, w tym crypto-yield. Brak pointerow w wyniku.
class Widok {
    Bufor bufor_{};uint16_t liczba_=0;
    friend Stan parsuj(Bufor,Widok&);
public:
    bool naglowek(Naglowek&)const;
    bool wpis(size_t,Wpis&)const;
    size_t liczba()const{return liczba_;}
    Bufor body()const{return {bufor_.dane,liczba_?256+128*size_t(liczba_):0};}
    const uint8_t* podpis()const{return liczba_?bufor_.dane+256+128*size_t(liczba_):nullptr;}
};
Stan parsuj(Bufor,Widok&);
// Wyjscie nie moze nakladac sie z wejsciem. Na bledzie po rozpoczeciu zapisu zerowane.
Stan koduj(const Naglowek&,const Wpis*,size_t,Bufor podpis,uint8_t*,size_t);
struct Klucz {uint16_t algorytm=1,kodowanie=1;uint8_t n[256]{},e[3]{1,0,1};};
struct KluczZaufany {Klucz publiczny{};uint8_t id[32]{};};
struct Zakres {uint8_t wydawca[32]{},produkt[32]{},klucz[32]{},komponent[16]{};};
struct Konfiguracja {const KluczZaufany* klucze=nullptr;size_t liczba_kluczy=0;
    const Zakres* zakresy=nullptr;size_t liczba_zakresow=0;uint64_t rewizja=0;};
// Zaufanie pozycza niezmienne tablice Konfiguracja; wlasciciel utrzymuje ich
// czas zycia i niezmiennosc przez calosc operacji, wlacznie z crypto-yield.
class Zaufanie {
    Konfiguracja cfg_{};bool poprawne_=false;
    friend Stan waliduj(const Konfiguracja&,Zaufanie&);
    friend Stan autoryzuj(const Widok&,const Zaufanie&,const KluczZaufany*&);
    friend uint64_t rewizja(const Zaufanie&);
public:
    bool poprawne()const{return poprawne_;}
};
// Brak domyslnych kluczy; {} jest legalna pusta konfiguracja, niczego nie uwierzytelnia.
Stan identyfikator_klucza(const Klucz&,uint8_t out[32]);
Stan waliduj(const Konfiguracja&,Zaufanie&);
Stan autoryzuj(const Widok&,const Zaufanie&,const KluczZaufany*&);
uint64_t rewizja(const Zaufanie&);
Stan skrot_dokumentu(const Widok&,bool release,uint8_t out[32]);
Stan weryfikuj(const Widok&,const KluczZaufany&);
// Wywolujacy dostarcza ImageId z 5A oraz RZECZYWISTE zwalidowane arch/ABI.
// Nie korzysta sie ze sciezek ani nie oblicza nowej definicji SHA obrazu.
struct Obraz {const TozsamoscObrazu::Obraz* id=nullptr;uint16_t architektura=0,abi=0;};
Stan dopasuj(const Widok&,const Obraz&,Wpis&);
struct Tozsamosc {uint8_t wydawca[32]{},produkt[32]{},komponent[16]{},klucz[32]{},wydanie[32]{};
    uint64_t epoka=0,sekwencja=0,rewizja_zaufania=0;uint32_t kanal=0,rola_deklarowana=0;};
static_assert(sizeof(Tozsamosc)==176,"Ograniczony wynik bez pointerow i praw");
enum class EtapPodpisu : uint32_t { NieSprawdzono=0, Poprawny=1, Niezgodny=2, BladCrypto=3 };
enum class EtapAutoryzacji : uint32_t { Brak=0, Upowazniony=1, NieznanyKlucz=2, BrakZakresu=3 };
struct Wynik {Stan stan=Stan::BrakDokumentu;EtapPodpisu stan_podpisu=EtapPodpisu::NieSprawdzono;
    EtapAutoryzacji stan_autoryzacji=EtapAutoryzacji::Brak;uint64_t diagnostyka=0;uint32_t unikalne=0,rsa=0;Tozsamosc tozsamosc{};};
// Diagnostyka to niezalezna od kolejnosci bitmapa Stan; nie jest nadaniem praw.
Wynik rozstrzygnij(const Bufor*,size_t,const Zaufanie&,const Obraz&);
}
