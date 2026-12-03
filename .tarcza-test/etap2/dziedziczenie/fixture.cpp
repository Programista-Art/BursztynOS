
#include "jadro/bws/pzb_domeny.h"
#include "jadro/bws/scheduler.h"
#include "jadro/bws/uruchamianie_polityka.h"
extern "C" bool real_init(int,uint64_t,uint8_t) asm("__real__ZN9PzbDomeny11inicjalizujEimh");
extern "C" bool wrap_init(int pid,uint64_t base,uint8_t level) asm("__wrap__ZN9PzbDomeny11inicjalizujEimh");
extern "C" bool wrap_init(int pid,uint64_t base,uint8_t level){
    if(uruchamianie::rowne(tablica_procesow[pid].sciezka_pliku,"/menedzer_okien.bur"))base|=PRAWO_INSPEKCJA_BEZPIECZENSTWA;
    if(!real_init(pid,base,level))return false;
#if RESTRICT_TEST
    if(uruchamianie::rowne(tablica_procesow[pid].sciezka_pliku,"/programy/test.cebula/test.bur")){
        PzbDomeny::Tozsamosc t{uint32_t(pid),scheduler_generacja_procesu(pid)};
        auto* p=PzbDomeny::tabela.proces(t);
        if(!p||!PzbDomeny::zastosuj(t,p->domena,PzbDomeny::DOZWOLONE))return false;
    }
#endif
#if RUNTIME_TEST
    if(uruchamianie::rowne(tablica_procesow[pid].sciezka_pliku,"/programy/husarz-worker.cebula/husarz-worker.bur")){
        PzbDomeny::Tozsamosc t{uint32_t(pid),scheduler_generacja_procesu(pid)};
        auto* p=PzbDomeny::tabela.proces(t);if(!p||!PzbDomeny::zastosuj(t,p->domena,PzbDomeny::DOZWOLONE))return false;
    }
#endif
    return true;
}
