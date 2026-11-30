#define BURSZTYN_PZB_MODEL_TEST
#include "pzb_domeny.h"
#include <cassert>
#include <cstdio>
using namespace PzbDomeny;
#include <initializer_list>
int main(){
    const uint64_t base=PRAWO_SIEC|PRAWO_PLIKI_CZYTAJ|PRAWO_PLIKI_ZAPISZ|PRAWO_URUCHOM_PROGRAM;
    Tabela t;
    assert(!t.dodaj({0,1},{0,0},base,true,true));
    assert(!t.dodaj({1,0},{0,0},base,true,true));
    assert(t.dodaj({1,10},{0,0},base,true,true));
    assert(!t.dodaj({1,11},{0,0},base,true,true));
    assert(t.dodaj({2,20},{1,10},base,false,true));
    assert(t.dodaj({3,30},{2,20},base,false,true));
    auto id=t.proces({1,10})->domena;
    assert(t.domena(id)->czlonkowie==3);
    // Potomkowie istniejacy przed ograniczeniem i tworzeni po nim.
    assert(t.ustaw_domeny({1,10},id,PRAWO_SIEC));
    for(auto p:{Tozsamosc{1,10},Tozsamosc{2,20},Tozsamosc{3,30}})assert(!(t.efektywne(p)&PRAWO_SIEC));
    assert(t.dodaj({4,40},{3,30},base|PRAWO_GUI,false,true));
    assert(!(t.efektywne({4,40})&PRAWO_SIEC));
    assert(t.proces({4,40})->bazowe&PRAWO_SIEC); // manifest nie usuwa ograniczenia domeny
    t.usun({1,999});assert(t.domena(id)->czlonkowie==4);
    t.usun({1,10});assert(t.domena(id)->czlonkowie==3);
    assert(t.dodaj({1,11},{0,0},base,true,true));auto nowa=t.proces({1,11})->domena;
    assert(nowa!=id && (t.efektywne({1,11})&PRAWO_SIEC));
    assert(!(t.efektywne({4,40})&PRAWO_SIEC));
    assert(!t.ustaw_domeny({1,10},id,0));
    assert(!t.ustaw_domeny({1,11},id,0));
    assert(!t.przekazanie_argumentu({3,30},{1,11}));
    assert(t.przekazanie_argumentu({3,30},{4,40}));
    assert(!t.aktualny_kontekst({2,20},id,false));
    assert(!t.aktualny_kontekst({1,10},id));
    assert(!t.aktualny_kontekst({1,11},id));
    assert(!t.ustaw_domeny({2,20},id,UINT64_MAX));
    assert(t.ustaw_wlasne({2,20},PRAWO_PLIKI_ZAPISZ));
    assert(t.dodaj({5,50},{2,20},base,false,true));
    assert(t.ustaw_wlasne({2,20},0));
    assert(t.ustaw_domeny({2,20},id,0)); // przywrocenie domeny nie usuwa dziedziczonego maskowania
    assert(t.efektywne({5,50})==(base&~PRAWO_PLIKI_ZAPISZ));
    assert(!(t.efektywne({5,50})&PRAWO_GUI)); // odtworzenie nigdy nie powieksza bazowych
    assert(t.dodaj({6,60},{0,0},base,true,false));
    assert(!t.ustaw_domeny({6,60},t.proces({6,60})->domena,PRAWO_SIEC));
    for(unsigned i=2;i<=5;++i){t.usun({i,i*10});}
    assert(!t.domena(id));
    for(unsigned i=0;i<10000;++i){assert(t.dodaj({7,100+i},{0,0},base,true,true));auto d=t.proces({7,100+i})->domena;assert(d>nowa);t.usun({7,100+i});}
    printf("PASS: domeny, stare i nowe potomstwo, wielopokoleniowosc, smierc rodzica, PID reuse, stale IPC, przywracanie; tabela %zu B\n",sizeof t);
}
