#pragma once
#include "pzb_domeny.h"
// Ograniczajacy kontekst PZB dla wspoldomenowej uslugi Ring 3, nie nowe zrodlo praw.
namespace PzbDelegacja {
enum Status : uint32_t {DOZWOLONA=1,MARTWY_NADAWCA=2,STARA_EPOKA=3,INNA_DOMENA=4,ZAGNIEZDZONA=5,NIEOBSLUGIWANY=6};
struct Kontekst {uint64_t generacja,token,domena,epoka,termin,endpoint;PzbDomeny::Tozsamosc nadawca;uint32_t status;};
class Tabela {
    Kontekst wpisy_[PZB_MAKS_PROCESOW]{};uint64_t nastepny_=1;
public:
    bool ograniczony(PzbDomeny::Tozsamosc t)const{return t.pid>0&&t.pid<PZB_MAKS_PROCESOW&&t.generacja&&wpisy_[t.pid].generacja==t.generacja;}
    bool istnieje(uint32_t pid)const{return pid>0&&pid<PZB_MAKS_PROCESOW&&wpisy_[pid].token;}
    const Kontekst* pobierz(PzbDomeny::Tozsamosc t)const{return istnieje(t.pid)&&wpisy_[t.pid].generacja==t.generacja?&wpisy_[t.pid]:nullptr;}
    uint64_t otworz(PzbDomeny::Tozsamosc odbiorca,PzbDomeny::Tozsamosc nadawca,uint64_t domena,uint64_t epoka,uint64_t endpoint,uint64_t teraz,uint32_t status){
        if(!odbiorca.pid||odbiorca.pid>=PZB_MAKS_PROCESOW||!odbiorca.generacja||pobierz(odbiorca)||nastepny_==UINT64_MAX||teraz>UINT64_MAX-30000)return 0;
        if(nadawca.pid==odbiorca.pid&&nadawca.generacja==odbiorca.generacja)status=NIEOBSLUGIWANY;
        auto& k=wpisy_[odbiorca.pid];k={odbiorca.generacja,nastepny_++,domena,epoka,teraz+30000,endpoint,nadawca,status};return k.token;
    }
    bool wazny(PzbDomeny::Tozsamosc t,const PzbDomeny::Tabela& tab,uint64_t teraz,bool zywy=true)const{
        const auto* k=pobierz(t);if(!k)return !ograniczony(t);
        if(k->status!=DOZWOLONA||!zywy||teraz>k->termin)return false;
        const auto* a=tab.proces(k->nadawca);const auto* b=tab.proces(t);
        if(!a||!b||a->domena!=k->domena||b->domena!=k->domena)return false;
        const auto* d=tab.domena(k->domena);
        if(!d||d->epoka!=k->epoka)return false;
        // Nie obslugujemy delegacji do procesu z luzniejszymi ograniczeniami indywidualnymi.
        return !(tab.ograniczenia(k->nadawca)&~tab.ograniczenia(t));
    }
    bool zakoncz(PzbDomeny::Tozsamosc t,uint64_t token){if(!token||!pobierz(t)||wpisy_[t.pid].token!=token)return false;wpisy_[t.pid]={};wpisy_[t.pid].generacja=t.generacja;return true;}
    void usun(PzbDomeny::Tozsamosc t){if(ograniczony(t))wpisy_[t.pid]={};}
};
#ifndef BURSZTYN_PZB_MODEL_TEST
extern Tabela konteksty;
bool wazny(const proces_t& p);
bool aktywny(const proces_t& p);
bool ograniczony(const proces_t& p);
uint64_t ogranicz_prawa(const proces_t& p,uint64_t prawa);
#endif
}
