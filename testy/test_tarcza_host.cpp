#include "tarcza.h"
#include "uruchamianie_polityka.h"
#include <cassert>
#include <cstdio>
#include <chrono>
#include <initializer_list>
int main(){
    using namespace Tarcza;
    for(uint32_t p=0;p<256;++p){
        assert(!uprawniony(0,p));assert(!uprawniony(PRAWO_SYSTEM_CONFIG,p));
        assert(uprawniony(PRAWO_INSPEKCJA_BEZPIECZENSTWA,p)==(p<=3));
        assert(!uprawniony(PRAWO_ZARZADZANIE_PROCESAMI,p));
    }
    auto* a=uruchamianie::znajdz_aplikacje_systemowa("/programy/tarcza.cebula/tarcza.bur");
    assert(a&&a->poziom==3&&uprawniony(a->prawa,a->poziom));
    assert(!(a->prawa&(PRAWO_SYSTEM_CONFIG|PRAWO_SIEC|PRAWO_PLIKI_ZAPISZ|PRAWO_ZARZADZANIE_PROCESAMI|PRAWO_URUCHOM_PROGRAM)));
    assert(PRAWA_UPRZYWILEJOWANE&PRAWO_INSPEKCJA_BEZPIECZENSTWA);
    for(uint64_t nr=0;nr<1000;++nr){
        bool oczekiwany=false;for(auto n:{11,12,13,28,29,30,31,79,80,81,82,83,94,95})if(nr==unsigned(n))oczekiwany=true;
        assert(sieciowy(nr)==oczekiwany);
    }
    assert(!sieciowy(UINT64_MAX));
    const char* settings="/programy/ustawienia.cebula/ustawienia.bur";
    const char* shield="/programy/tarcza.cebula/tarcza.bur";
    for(uint32_t p=0;p<256;++p){
        assert(uruchamianie::ustawienia_moga_otworzyc_tarcze(p,PRAWO_SYSTEM_CONFIG,settings,shield)==(p<=3));
        assert(!uruchamianie::ustawienia_moga_otworzyc_tarcze(p,0,settings,shield));
        assert(!uruchamianie::ustawienia_moga_otworzyc_tarcze(p,PRAWO_SYSTEM_CONFIG,shield,shield));
        assert(!uruchamianie::ustawienia_moga_otworzyc_tarcze(p,PRAWO_SYSTEM_CONFIG,settings,settings));
    }
    assert(!uruchamianie::ustawienia_moga_otworzyc_tarcze(3,PRAWO_SYSTEM_CONFIG,nullptr,shield));
    assert(!uruchamianie::ustawienia_moga_otworzyc_tarcze(3,PRAWO_SYSTEM_CONFIG,settings,"/programy/tarcza.cebula/../tarcza.cebula/tarcza.bur"));
    Dziennik log;Migawka m;log.pobierz(m);assert(m.wersja==1&&m.liczba==0&&m.nadpisane==0);
    auto start=std::chrono::steady_clock::now();
    for(uint32_t i=0;i<1000000;++i)log.dodaj(7,i+1,4,79,SIEC);
    auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
    log.pobierz(m);assert(m.liczba==64&&m.nadpisane==1000000-64);
    for(unsigned i=0;i<64;++i){auto& e=m.wpisy[i];assert(e.pid==7&&e.pzb==4&&e.bws==79&&e.kategoria==SIEC);assert(e.sekwencja==1000000-63+i&&e.generacja==e.sekwencja);}
    log.dodaj(7,1000001,5,112,INSPEKCJA);log.pobierz(m);
    assert(m.wpisy[63].generacja==1000001&&m.wpisy[62].generacja==1000000);
    assert(m.wpisy[63].kategoria==INSPEKCJA);
    printf("PASS: autoryzacja, tabela, kategorie, milion odmow, generacje; %lld ns / milion; bufor %zu B\n",(long long)ns,sizeof log);
}
