#include "pzb_domeny.h"
#include "scheduler.h"
#include "tarcza.h"
namespace Tarcza {Dziennik dziennik;}
#include <cassert>
#include <cstdio>
proces_t tablica_procesow[MAKS_PROCESOW]{};
int aktualny_pid=0;
static uint64_t generacje[MAKS_PROCESOW]{};
extern "C" uint64_t scheduler_generacja_procesu(int pid){return pid>0&&pid<int(MAKS_PROCESOW)?generacje[pid]:0;}
static bool busy=false,cleanup_ok=true;static unsigned cleanup=0;
bool siec_operacja_trwa(){return busy;}
extern "C" bool bws_socket_cofnij(uint32_t,uint64_t){++cleanup;return cleanup_ok;}
int main(){
    using namespace PzbDomeny;
    const uint64_t base=PRAWO_SIEC|PRAWO_PLIKI_CZYTAJ|PRAWO_PLIKI_ZAPISZ;
    generacje[1]=10;tablica_procesow[1].pid=1;tablica_procesow[1].poziom_zaufania=4;tablica_procesow[1].uprawnienia=base;
    assert(inicjalizuj(1,base,4));aktualny_pid=1;
    generacje[2]=20;tablica_procesow[2].pid=2;tablica_procesow[2].poziom_zaufania=4;tablica_procesow[2].uprawnienia=base;
    assert(inicjalizuj(2,base,4));auto id=tabela.proces({1,10})->domena;
    busy=true;assert(!zastosuj({1,10},id,PRAWO_SIEC));assert(tablica_procesow[2].uprawnienia==base);assert(cleanup==0);
    busy=false;cleanup_ok=false;assert(!zastosuj({1,10},id,PRAWO_SIEC));assert(tabela.domena(id)->ograniczenia==0);
    cleanup_ok=true;assert(zastosuj({1,10},id,PRAWO_SIEC));assert(!(tablica_procesow[1].uprawnienia&PRAWO_SIEC));assert(!(tablica_procesow[2].uprawnienia&PRAWO_SIEC));
    usun(1);generacje[1]=11;aktualny_pid=0;assert(inicjalizuj(1,base,4));assert(!zastosuj({1,10},id,0));assert(!(efektywne(2)&PRAWO_SIEC));
    assert(zastosuj({2,20},id,0));assert(tablica_procesow[2].uprawnienia==base);
    Tarcza::Migawka log;Tarcza::dziennik.pobierz(log);assert(log.liczba==2);
    for(unsigned i=0;i<log.liczba;++i)assert(log.wpisy[i].pid==0&&log.wpisy[i].generacja==0&&log.wpisy[i].bws==0&&log.wpisy[i].kategoria==Tarcza::ZMIANA_POLITYKI);
    puts("PASS: rzeczywisty adapter jadra, odroczenie busy, blad cleanup, publikacja masek, stale tozsamosci");
}
