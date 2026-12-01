#include "pzb_domeny.h"
#include "scheduler.h"
#include "tarcza.h"
#include "pzb_polityka_api.h"
namespace Tarcza {Dziennik dziennik;}
#include <cassert>
#include <cstdio>
proces_t tablica_procesow[MAKS_PROCESOW]{};
int aktualny_pid=0;
static uint64_t generacje[MAKS_PROCESOW]{};
extern "C" uint64_t scheduler_generacja_procesu(int pid){return pid>0&&pid<int(MAKS_PROCESOW)?generacje[pid]:0;}
uint64_t scheduler_pobierz_tick(){return 1;}
static bool busy=false,cleanup_ok=true;static unsigned cleanup=0,fail_nth=0;static void (*w_cleanup)()=nullptr;
bool siec_operacja_trwa(){return busy;}
extern "C" bool bws_socket_cofnij(uint32_t,uint64_t){++cleanup;if(w_cleanup){auto f=w_cleanup;w_cleanup=nullptr;f();}return cleanup_ok&&cleanup!=fail_nth;}
int main(){
    using namespace PzbDomeny;
    const uint64_t base=PRAWO_SIEC|PRAWO_PLIKI_CZYTAJ|PRAWO_PLIKI_ZAPISZ;
    generacje[1]=10;tablica_procesow[1].pid=1;tablica_procesow[1].stan=PROCES_GOTOWY;tablica_procesow[1].poziom_zaufania=4;tablica_procesow[1].uprawnienia=base;
    assert(inicjalizuj(1,base,4));aktualny_pid=1;
    generacje[2]=20;tablica_procesow[2].pid=2;tablica_procesow[2].stan=PROCES_GOTOWY;tablica_procesow[2].poziom_zaufania=4;tablica_procesow[2].uprawnienia=base;
    assert(inicjalizuj(2,base,4));auto id=tabela.proces({1,10})->domena;
    busy=true;assert(!zastosuj({1,10},id,PRAWO_SIEC));assert(tablica_procesow[2].uprawnienia==base);assert(cleanup==0);
    busy=false;cleanup_ok=false;assert(!zastosuj({1,10},id,PRAWO_SIEC));assert(tabela.domena(id)->ograniczenia==0);
    cleanup_ok=true;assert(zastosuj({1,10},id,PRAWO_SIEC));assert(!(tablica_procesow[1].uprawnienia&PRAWO_SIEC));assert(!(tablica_procesow[2].uprawnienia&PRAWO_SIEC));
    usun(1);generacje[1]=11;aktualny_pid=0;assert(inicjalizuj(1,base,4));assert(!zastosuj({1,10},id,0));assert(!(efektywne(2)&PRAWO_SIEC));
    assert(zastosuj({2,20},id,0));assert(tablica_procesow[2].uprawnienia==base);
    Tarcza::Migawka log;Tarcza::dziennik.pobierz(log);assert(log.liczba==2);
    for(unsigned i=0;i<log.liczba;++i)assert(log.wpisy[i].pid==0&&log.wpisy[i].generacja==0&&log.wpisy[i].bws==0&&log.wpisy[i].kategoria==Tarcza::ZMIANA_POLITYKI);
    aktualny_pid=2;generacje[3]=30;tablica_procesow[3].pid=3;tablica_procesow[3].poziom_zaufania=3;
    assert(inicjalizuj(3,PRAWO_GUI|PRAWO_INSPEKCJA_BEZPIECZENSTWA|PRAWO_ZARZADZANIE_POLITYKA,3));
    assert(!(efektywne(3)&PRAWO_ZARZADZANIE_POLITYKA));assert(efektywne(3)&PRAWO_INSPEKCJA_BEZPIECZENSTWA);
    // Kontrolowane scheduling points wewnątrz rzeczywistego adaptera, bez modyfikacji schedulera.
    auto setup=[&](){tabela=Tabela{};for(int pid=1;pid<=2;++pid){generacje[pid]=100+pid;tablica_procesow[pid]={};tablica_procesow[pid].pid=pid;tablica_procesow[pid].stan=PROCES_GOTOWY;tablica_procesow[pid].poziom_zaufania=4;tablica_procesow[pid].uprawnienia=base;}
        aktualny_pid=0;assert(inicjalizuj(1,base,4));aktualny_pid=1;assert(inicjalizuj(2,base,4));return tabela.proces({1,101})->domena;};
    id=setup();w_cleanup=[](){auto d=tabela.proces({1,101})->domena;assert(tabela.blokada({1,101})==DOZWOLONE);
        assert(!tabela.dodaj({3,303},{1,101},PRAWO_SIEC,false,true));
        assert(!tabela.zarejestruj_delegacje({1,101},{2,102},PRAWO_SIEC));assert(!tabela.ustaw_wlasne({1,101},PRAWO_SIEC));
        assert(zastosuj_wersje({1,101},d,PRAWO_SIEC,0)==PzbPolityka::ZAJETY);};
    assert(zastosuj({1,101},id,PRAWO_SIEC));assert(!tabela.blokada({1,101}));assert(efektywne(1)==(base&~PRAWO_SIEC));
    assert(zastosuj({1,101},id,0));assert(tablica_procesow[1].uprawnienia==base);
    id=setup();w_cleanup=[](){usun(2);tablica_procesow[2].stan=PROCES_PUSTY;};
    assert(zastosuj_wersje({1,101},id,PRAWO_SIEC,0)==PzbPolityka::NIEAKTUALNE_PO_COFNIECIU);
    assert(!tabela.domena(id)->ograniczenia&&!tabela.blokada({1,101}));
    id=setup();w_cleanup=[](){usun(1);tablica_procesow[1].stan=PROCES_KONCZACY;};
    assert(zastosuj_wersje({1,101},id,PRAWO_SIEC,0)==PzbPolityka::NIEAKTUALNE_PO_COFNIECIU);
    assert(tabela.domena(id)->ograniczenia==0&&!tabela.blokada({2,102}));
    id=setup();w_cleanup=[](){tablica_procesow[1].stan=PROCES_KONCZACY;};
    assert(zastosuj_wersje({1,101},id,PRAWO_SIEC,0)==PzbPolityka::NIEAKTUALNE_PO_COFNIECIU);
    assert(tabela.domena(id)->ograniczenia==0&&!tabela.blokada({1,101}));
    id=setup();auto first=cleanup;fail_nth=cleanup+2;
    assert(zastosuj_wersje({1,101},id,PRAWO_SIEC,0)==PzbPolityka::COFNIECIE_NIEUDANE);
    assert(cleanup==first+2&&tabela.domena(id)->ograniczenia==0&&!tabela.blokada({1,101}));fail_nth=0;
    id=setup();assert(zastosuj_wersje({1,101},id,PRAWO_SIEC,0,[](void*){return false;},nullptr)==PzbPolityka::AUTORYZACJA_PO_COFNIECIU);
    assert(tabela.domena(id)->ograniczenia==0&&tablica_procesow[1].uprawnienia==base&&!tabela.blokada({1,101}));
    auto* exhausted=const_cast<Domena*>(tabela.domena(id));exhausted->epoka=UINT64_MAX;auto before=cleanup;
    assert(zastosuj_wersje({1,101},id,PRAWO_SIEC,0)==PzbPolityka::BLAD&&cleanup==before);
    exhausted->epoka=1;exhausted->rewizja=UINT64_MAX;assert(!tabela.dodaj({3,303},{1,101},base,false,true));
    assert(zastosuj_wersje({1,101},id,PRAWO_SIEC,0)==PzbPolityka::BLAD&&cleanup==before);
    puts("PASS: scheduling cleanup, membership, termination, authorization, temporary resource barrier, epoch exhaustion");
    puts("PASS: rzeczywisty adapter jadra, odroczenie busy, blad cleanup, publikacja masek, stale tozsamosci");
}
