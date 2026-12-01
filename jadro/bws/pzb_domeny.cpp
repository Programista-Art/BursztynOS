#include "pzb_domeny.h"
#include "scheduler.h"
#include "tarcza.h"
#include "pzb_polityka_api.h"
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
    // Zarzadzanie nie przechodzi do zwyklych potomkow ani domen aplikacji.
    if(!niezalezna){const auto* p=tabela.proces(tozsamosc(aktualny_pid));
        const auto* d=p?tabela.domena(p->domena):nullptr;
        if(!d||d->zarzadzalna)bazowe &= ~PRAWO_ZARZADZANIE_POLITYKA;
    }
    return tabela.dodaj(t,tozsamosc(aktualny_pid),bazowe,niezalezna,poziom>=PZB_UZYTKOWNIK);
}
void usun(int pid){tabela.usun(tozsamosc(pid));}
uint64_t efektywne(int pid){return tabela.efektywne(tozsamosc(pid));}
bool zastosuj(Tozsamosc cel,uint64_t id,uint64_t maska){return zastosuj_wersje(cel,id,maska,0)==PzbPolityka::OK;}
uint64_t zastosuj_wersje(Tozsamosc cel,uint64_t id,uint64_t maska,uint64_t rewizja,bool (*autoryzacja)(void*),void* kontekst){
    using namespace PzbPolityka;
    static bool trwa=false;
    if(trwa)return ZAJETY;
    const auto* p=tabela.proces(cel);const auto* d=tabela.domena(id);
    if(!p||p->domena!=id||!d)return NIEAKTUALNE;
    if(!d->zarzadzalna)return CHRONIONY;
    if(maska&~DOZWOLONE)return NIEOBSLUGIWANE;
    if(rewizja&&d->rewizja!=rewizja)return NIEAKTUALNE;
    if(d->rewizja==UINT64_MAX||d->epoka==UINT64_MAX)return BLAD;
    if(tabela.ma_delegacje(id,d->ograniczenia^maska))return ZAJETY;
    if(siec_operacja_trwa())return ZAJETY;
    // HTTP moze jawnie oddac CPU. Busy odracza zmiane do konca operacji.
    // Punktem skutecznosci jest ponizsza publikacja masek po cleanup TCP.
    const uint64_t oczekiwana=d->rewizja;
    if(!tabela.rozpocznij_zmiane(id))return ZAJETY;
    struct Straznik {bool& b;uint64_t id;Straznik(bool&v,uint64_t i):b(v),id(i){b=true;}~Straznik(){tabela.zakoncz_zmiane(id);b=false;}} straznik(trwa,id);
    for(int pid=1;pid<int(MAKS);++pid){
        const auto t=tozsamosc(pid);const auto* s=tabela.proces(t);
        if(s&&s->domena==id && (maska&PRAWO_SIEC) && !bws_socket_cofnij(t.pid,t.generacja))return COFNIECIE_NIEUDANE;
    }
    d=tabela.domena(id);
    const bool po_cleanup=(maska&PRAWO_SIEC)!=0;
    const auto stan=__atomic_load_n(&tablica_procesow[cel.pid].stan,__ATOMIC_ACQUIRE);
    if(!d||d->rewizja!=oczekiwana||scheduler_generacja_procesu(int(cel.pid))!=cel.generacja||stan==PROCES_PUSTY||stan==PROCES_KONCZACY||stan==PROCES_ZABLOKOWANY)
        return po_cleanup?NIEAKTUALNE_PO_COFNIECIU:NIEAKTUALNE;
    if(autoryzacja&&!autoryzacja(kontekst))return po_cleanup?AUTORYZACJA_PO_COFNIECIU:BRAK_UPRAWNIEN;
    if(!tabela.ustaw_domeny(cel,id,maska))return po_cleanup?NIEAKTUALNE_PO_COFNIECIU:NIEAKTUALNE;
    tabela.zakoncz_zmiane(id); // Od tego miejsca brak yield; publikuj efektywne prawa bez przejściowej blokady.
    for(int pid=1;pid<int(MAKS);++pid){
        const auto t=tozsamosc(pid);const auto* s=tabela.proces(t);
        if(s&&s->domena==id)tablica_procesow[pid].uprawnienia=tabela.efektywne(t);
    }
    Tarcza::ZdarzenieV2 zdarzenie{};zdarzenie.pzb=PZB_JADRO;zdarzenie.kategoria=Tarcza::ZMIANA_POLITYKI;zdarzenie.decyzja=Tarcza::SUKCES;
    zdarzenie.pid_celu=cel.pid;zdarzenie.generacja_celu=cel.generacja;zdarzenie.domena_celu=id;zdarzenie.rewizja=tabela.domena(id)->rewizja;
    zdarzenie.ostatni_czas=scheduler_pobierz_tick();zdarzenie.flagi=Tarcza::CZAS_TICK|Tarcza::CEL_ZWERYFIKOWANY;zdarzenie.powod=OK;
    Tarcza::dziennik.dodaj(zdarzenie);
    return OK;
}
}
