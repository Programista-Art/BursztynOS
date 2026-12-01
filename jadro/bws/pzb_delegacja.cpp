#include "pzb_delegacja.h"
#include "scheduler.h"
namespace PzbDelegacja {
Tabela konteksty;
bool aktywny(const proces_t& p){return p.pid<PZB_MAKS_PROCESOW&&konteksty.pobierz({uint32_t(p.pid),scheduler_generacja_procesu(int(p.pid))});}
bool ograniczony(const proces_t& p){return konteksty.ograniczony({uint32_t(p.pid),scheduler_generacja_procesu(int(p.pid))});}
bool wazny(const proces_t& p){
    if(p.pid==0||!ograniczony(p))return true;
    const PzbDomeny::Tozsamosc t{uint32_t(p.pid),scheduler_generacja_procesu(int(p.pid))};
    const auto* k=konteksty.pobierz(t);if(!k)return false;
    const auto a=k->nadawca;
    const bool zywy=a.pid>0&&a.pid<PZB_MAKS_PROCESOW&&scheduler_generacja_procesu(int(a.pid))==a.generacja&&
        __atomic_load_n(&tablica_procesow[a.pid].stan,__ATOMIC_ACQUIRE)!=PROCES_PUSTY&&
        __atomic_load_n(&tablica_procesow[a.pid].stan,__ATOMIC_ACQUIRE)!=PROCES_KONCZACY;
    return konteksty.wazny(t,PzbDomeny::tabela,scheduler_pobierz_tick(),zywy);
}
uint64_t ogranicz_prawa(const proces_t& p,uint64_t prawa){const PzbDomeny::Tozsamosc t{uint32_t(p.pid),scheduler_generacja_procesu(int(p.pid))};return (wazny(p)?prawa:prawa&~PzbDomeny::DOZWOLONE)&~PzbDomeny::tabela.blokada(t);}
}
