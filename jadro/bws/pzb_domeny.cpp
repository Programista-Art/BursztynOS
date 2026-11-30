#include "pzb_domeny.h"
#include "scheduler.h"
#include "tarcza.h"
#include "uruchamianie_polityka.h"
extern bool siec_operacja_trwa();
namespace PzbDomeny {
Tabela tabela;
extern "C" bool bws_socket_cofnij(uint32_t pid,uint64_t generacja);
static Tozsamosc tozsamosc(int pid){return {static_cast<uint32_t>(pid),scheduler_generacja_procesu(pid)};}
bool inicjalizuj(int pid,uint64_t bazowe,uint8_t poziom){
    const auto t=tozsamosc(pid);
    // Rezerwacja nowej generacji usuwa tylko stary wpis tego slotu.
    // Zwykly cleanup usuwa go wczesniej; stale wiadomosci nie otrzymuja nowej tozsamosci.
    const auto* stare=tabela.proces(t);if(stare)return false;
    bool niezalezna=aktualny_pid==0;
    if(aktualny_pid>0 && aktualny_pid<int(MAKS)){
        const auto& r=tablica_procesow[aktualny_pid];
        niezalezna=r.poziom_zaufania<=PZB_USLUGI &&
            pzb_ma_prawa(&r,PRAWO_SYSTEM_CONFIG|PRAWO_URUCHOM_PROGRAM) &&
            (uruchamianie::rowne(r.sciezka_pliku,"/menedzer_okien.bur") ||
             uruchamianie::rowne(r.sciezka_pliku,"/programy/menedzer_okien.cebula/menedzer_okien.bur"));
    }
    return tabela.dodaj(t,tozsamosc(aktualny_pid),bazowe,niezalezna,poziom>=PZB_UZYTKOWNIK);
}
void usun(int pid){tabela.usun(tozsamosc(pid));}
uint64_t efektywne(int pid){return tabela.efektywne(tozsamosc(pid));}
bool zastosuj(Tozsamosc cel,uint64_t id,uint64_t maska){
    const auto* p=tabela.proces(cel);const auto* d=tabela.domena(id);
    if(!p||p->domena!=id||!d||!d->zarzadzalna||(maska&~DOZWOLONE))return false;
    if(siec_operacja_trwa())return false;
    // HTTP moze jawnie oddac CPU. Busy odracza zmiane do konca operacji.
    // Punktem skutecznosci jest ponizsza publikacja masek po cleanup TCP.
    for(int pid=1;pid<int(MAKS);++pid){
        const auto t=tozsamosc(pid);const auto* s=tabela.proces(t);
        if(s&&s->domena==id && (maska&PRAWO_SIEC) && !bws_socket_cofnij(t.pid,t.generacja))return false;
    }
    if(!tabela.ustaw_domeny(cel,id,maska))return false;
    for(int pid=1;pid<int(MAKS);++pid){
        const auto t=tozsamosc(pid);const auto* s=tabela.proces(t);
        if(s&&s->domena==id)tablica_procesow[pid].uprawnienia=tabela.efektywne(t);
    }
    Tarcza::dziennik.dodaj(0,0,PZB_JADRO,0,Tarcza::ZMIANA_POLITYKI);
    return true;
}
}
