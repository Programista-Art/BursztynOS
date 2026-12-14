#pragma once
/* PZB: ograniczony dziennik decyzji w RAM. BWS 112 pozostaje zgodny z wersja 1. */
#include <stdint.h>
#include "pzb.h"
#include "bws_api.h"
namespace Tarcza {
constexpr uint32_t WERSJA = 1, POJEMNOSC = 64;
enum Wynik : uint64_t { OK = 1, BRAK_UPRAWNIEN = 2, ZLY_BUFOR = 3, ZLA_WERSJA = 4 };
enum Kategoria : uint32_t { SIEC = 1, INSPEKCJA = 2, PLIKI = 3, ZASOB_CHRONIONY = 4, JAWNE_OGRANICZENIE = 5, DELEGACJA = 6, ZMIANA_POLITYKI = 7, ZARZADZANIE_ODMOWA = 8, NIEAKTUALNA_POLITYKA = 9, ZASOB_ZAJETY = 10, PRZYWROCENIE = 11, NIEPOPRAWNE_ZADANIE = 12, POTWIERDZENIE_ODRZUCONE = 13, COFNIECIE_ZASOBU_NIEUDANE = 14, BLAD_POLITYKI = 15, WLASNOSC = 16 };
struct Zdarzenie {
    uint64_t sekwencja, generacja;
    uint32_t pid, pzb, bws, kategoria;
};
struct Migawka {
    uint32_t wersja, liczba;
    uint64_t nadpisane;
    Zdarzenie wpisy[POJEMNOSC];
};
static_assert(sizeof(Zdarzenie) == 32 && sizeof(Migawka) == 2064, "ABI Tarczy");
// V2: 512 rekordów, z czego 64 zarezerwowane dla zmian polityki i ich wyników.
constexpr uint32_t WERSJA_V2=2,POJEMNOSC_V2=512,ZNACZACE=64;
enum Decyzja:uint32_t {ODMOWA=1,SUKCES=2,ZAJETE=3,BLAD_OPERACJI=4,STARE_ZLECENIE=5};
enum Flagi:uint32_t {CZAS_NS=1,CZAS_TICK=2,CZAS_KALENDARZOWY=4,CEL_ZWERYFIKOWANY=8};
struct ZdarzenieV2 {
    uint64_t sekwencja,ostatnia_sekwencja,pierwszy_czas,ostatni_czas,pierwszy_kalendarz,ostatni_kalendarz;
    uint64_t generacja,domena,generacja_celu,domena_celu,rewizja,wystapienia;
    uint32_t pid,pid_celu,pzb,bws,kategoria,decyzja,powod,flagi;
};
struct MigawkaV2 {
    uint32_t wersja,liczba,pojemnosc,rozmiar_wpisu;
    uint64_t nadpisane,utracone_wystapienia,odrzucone,ostatnia_sekwencja;
    ZdarzenieV2 wpisy[POJEMNOSC_V2];
};
static_assert(sizeof(ZdarzenieV2)==128&&sizeof(MigawkaV2)==65584,"ABI dziennika 112 v2");
constexpr uint32_t decyzja(uint32_t kat){return kat==ZMIANA_POLITYKI||kat==PRZYWROCENIE?SUKCES:
    kat==ZASOB_ZAJETY?ZAJETE:kat==BLAD_POLITYKI||kat==COFNIECIE_ZASOBU_NIEUDANE||kat==NIEPOPRAWNE_ZADANIE?BLAD_OPERACJI:
    kat==NIEAKTUALNA_POLITYKA?STARE_ZLECENIE:ODMOWA;}
inline const char* opis_operacji(uint32_t bws){switch(bws){
    case BWS_BRAK:return "Publikacja maski domeny";
    case BWS_UTWORZ_PLIK:return "Utworzenie pliku";case BWS_ZAPISZ_PLIK:return "Zapis pliku";
    case BWS_CZYTAJ_PLIK:return "Odczyt pliku";case BWS_LISTUJ_KATALOG:return "Lista plików";
    case BWS_USUN_TWOR:return "Usunięcie pliku";case BWS_ZMIEN_NAZWE:return "Zmiana nazwy";
    case BWS_UTWORZ_KATALOG:return "Utworzenie katalogu";case BWS_CZYTAJ_FRAGMENT_PLIKU:return "Odczyt fragmentu pliku";
    case BWS_ZAPISZ_FRAGMENT_PLIKU:return "Zapis fragmentu pliku";case BWS_KOPIUJ_TWOR:return "Kopiowanie pliku";
    case BWS_URUCHOM_PROGRAM:return "Uruchomienie aplikacji";case BWS_PING:return "Ping";
    case BWS_DNS_LEGACY:case BWS_DNS:return "DNS";case BWS_HTTP_DO_PLIKU_LEGACY:return "Pobranie do pliku";
    case BWS_HTTP:return "HTTP";case BWS_HTTPS:return "HTTPS";
    case BWS_IPC_SEND:return "Wysłanie IPC";case BWS_IPC_RECEIVE:case BWS_IPC_ODBIERZ_TOZSAMOSC:return "Odbiór IPC";
    case BWS_SOCKET_CREATE:return "Utworzenie TCP";case BWS_SOCKET_CONNECT:return "Połączenie TCP";
    case BWS_SOCKET_SEND:return "Wysłanie TCP";case BWS_SOCKET_RECV:return "Odczyt TCP";case BWS_SOCKET_CLOSE:return "Zamknięcie TCP";
    case BWS_HTTP64:return "HTTP 64";case BWS_HTTPS64:return "HTTPS 64";
    case BWS_PROCESY_MIGAWKA:return "Inspekcja procesów";case BWS_TARCZA_ZDARZENIA:return "Odczyt dziennika";
    case BWS_PZB_POLITYKA_MIGAWKA:return "Inspekcja domen";case BWS_PZB_ZARZADZANIE:return "Zarządzanie polityką";
    case BWS_PZB_ZLECENIE_ZAKONCZ:return "Zakończenie zlecenia";default:return "Operacja BWS";
}}
constexpr bool uprawniony(uint64_t prawa, uint32_t poziom) {
    return poziom <= PZB_ZAUFANE && (prawa & PRAWO_INSPEKCJA_BEZPIECZENSTWA);
}
constexpr bool sieciowy(uint64_t nr) {
    return nr == 11 || nr == 12 || nr == 13 || (nr >= 28 && nr <= 31) ||
           (nr >= 79 && nr <= 83) || nr == 94 || nr == 95;
}
/* Wywolywany w niewywlaszczanym dispatcherze Ring 0, jeden CPU jak BWS 103.
 * Przy SMP potrzebna ta sama synchronizacja co dla pozostalego stanu BWS. */
class Dziennik {
public:
    void dodaj(uint32_t pid, uint64_t gen, uint32_t pzb, uint32_t bws, uint32_t kat) {
        ZdarzenieV2 e{};e.pid=pid;e.generacja=gen;e.pzb=pzb;e.bws=bws;e.kategoria=kat;e.decyzja=decyzja(kat);
        dodaj(e);
    }
    void dodaj(ZdarzenieV2 e) {
        if (sekwencja_ == UINT64_MAX) {nasyc(odrzucone_,1);return;} // brak zawijania identyfikatorow
        wpisy_[nastepny_] = {++sekwencja_, e.generacja, e.pid, e.pzb, e.bws, e.kategoria};
        nastepny_ = (nastepny_ + 1) % POJEMNOSC;
        if (liczba_ < POJEMNOSC) ++liczba_; else nasyc(nadpisane_,1);
        const bool wazne=(e.bws==115&&e.pzb<=PZB_ZAUFANE&&e.kategoria!=ZARZADZANIE_ODMOWA)||e.kategoria==ZMIANA_POLITYKI||e.kategoria==PRZYWROCENIE;
        const uint32_t start=wazne?POJEMNOSC_V2-ZNACZACE:0,cap=wazne?ZNACZACE:POJEMNOSC_V2-ZNACZACE;
        auto& next=wazne?nastepny_wazny_:nastepny_zwykly_;
        const uint32_t bucket=hash(e);
        // Stala tablica haszujaca, bez alokacji. W najgorszym razie 512 kolizji.
        for(uint16_t ref=(e.bws==115&&e.pzb<=PZB_ZAUFANE&&e.kategoria!=ZARZADZANIE_ODMOWA)?0:head_[bucket];ref;ref=next_[ref-1]){auto& a=v2_[ref-1];
            if(rownowazne(a,e)){
                a.ostatnia_sekwencja=sekwencja_;a.ostatni_czas=e.ostatni_czas;a.ostatni_kalendarz=e.ostatni_kalendarz;nasyc(a.wystapienia,1);return;
            }
        }
        const uint16_t slot=uint16_t(start+next),ref=uint16_t(slot+1);auto& a=v2_[slot];
        if(a.wystapienia){
            nasyc(nadpisane_v2_,1);nasyc(utracone_,a.wystapienia);
            if(prev_[slot])next_[prev_[slot]-1]=next_[slot];else head_[hash(a)]=next_[slot];
            if(next_[slot])prev_[next_[slot]-1]=prev_[slot];
        }
        prev_[slot]=0;next_[slot]=head_[bucket];if(head_[bucket])prev_[head_[bucket]-1]=ref;head_[bucket]=ref;
        e.sekwencja=e.ostatnia_sekwencja=sekwencja_;e.pierwszy_czas=e.ostatni_czas;
        e.pierwszy_kalendarz=e.ostatni_kalendarz;e.wystapienia=1;a=e;
        next=(next+1)%cap;
    }
    void pobierz(Migawka& out) const {
        out = {}; out.wersja = WERSJA; out.liczba = liczba_; out.nadpisane = nadpisane_;
        for (uint32_t i = 0; i < liczba_; ++i)
            out.wpisy[i] = wpisy_[(nastepny_ + POJEMNOSC - liczba_ + i) % POJEMNOSC];
    }
    void pobierz(MigawkaV2& out)const {
        out={};out.wersja=WERSJA_V2;out.pojemnosc=POJEMNOSC_V2;out.rozmiar_wpisu=sizeof(ZdarzenieV2);
        out.nadpisane=nadpisane_v2_;out.utracone_wystapienia=utracone_;out.odrzucone=odrzucone_;out.ostatnia_sekwencja=sekwencja_;
        // Kolejnosc pierwszego wystapienia, najnowsze wystapienie pozostaje jawne.
        for(const auto& e:v2_)if(e.wystapienia){uint32_t j=out.liczba++;while(j&&out.wpisy[j-1].sekwencja>e.sekwencja){out.wpisy[j]=out.wpisy[j-1];--j;}out.wpisy[j]=e;}
    }
private:
    static void nasyc(uint64_t& a,uint64_t b){a=b>UINT64_MAX-a?UINT64_MAX:a+b;}
    static bool rownowazne(const ZdarzenieV2& a,const ZdarzenieV2& b){
        return a.pid==b.pid&&a.generacja==b.generacja&&a.domena==b.domena&&a.pid_celu==b.pid_celu&&
            a.generacja_celu==b.generacja_celu&&a.domena_celu==b.domena_celu&&a.pzb==b.pzb&&a.bws==b.bws&&
            a.kategoria==b.kategoria&&a.decyzja==b.decyzja&&a.powod==b.powod&&a.rewizja==b.rewizja&&a.flagi==b.flagi;
    }
    static uint32_t hash(const ZdarzenieV2& e){
        uint64_t h=UINT64_C(0x9e3779b97f4a7c15);
        const uint64_t k[]={e.generacja,e.domena,e.generacja_celu,e.domena_celu,e.rewizja,
            uint64_t(e.pid)|(uint64_t(e.pid_celu)<<32),uint64_t(e.bws)|(uint64_t(e.kategoria)<<32),
            uint64_t(e.decyzja)|(uint64_t(e.powod)<<32),uint64_t(e.pzb)|(uint64_t(e.flagi)<<32)};
        for(uint64_t x:k){h^=x+UINT64_C(0x9e3779b97f4a7c15)+(h<<6)+(h>>2);}
        return uint32_t(h^(h>>32))&1023U;
    }
    uint16_t head_[1024]{},next_[POJEMNOSC_V2]{},prev_[POJEMNOSC_V2]{};
    ZdarzenieV2 v2_[POJEMNOSC_V2]{};
    uint64_t nadpisane_v2_=0,utracone_=0,odrzucone_=0;
    uint32_t nastepny_wazny_=0,nastepny_zwykly_=0;
    Zdarzenie wpisy_[POJEMNOSC]{};
    uint64_t sekwencja_ = 0, nadpisane_ = 0;
    uint32_t nastepny_ = 0, liczba_ = 0;
};
extern Dziennik dziennik;
void rejestruj(const proces_t& proces,uint32_t kategoria);
void rejestruj_polityke(const proces_t& proces,uint32_t kategoria,uint32_t powod,uint32_t cel=0,uint64_t generacja=0,uint32_t bws=115);
}
