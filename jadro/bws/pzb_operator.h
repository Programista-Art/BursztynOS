#pragma once
#include "pzb_polityka_api.h"
#include "pzb_domeny.h"
#include "pzb_wejscie.h"
// Zaufana kolejka wejscia, nie uwierzytelnienie czlowieka. Brak IPC do sterowania Tarcza.
namespace PzbOperator {
struct Stan {
    uint64_t generacja=0,wejscie=0,zuzyte=0,tick=0,przygotowane_wejscie=0,termin=0,token=0,pochodzenie=0,chwila_przygotowania=0;
    uint64_t epoka_fokusu=0;
    PzbPolityka::Zadanie zadanie{};
};
class Bramka {
    Stan stany_[PZB_MAKS_PROCESOW]{};
    uint64_t nastepny_=PzbPolityka::PIERWSZE_POTWIERDZENIE;
    Stan* stan(PzbDomeny::Tozsamosc t){
        if(!t.pid||t.pid>=PZB_MAKS_PROCESOW||!t.generacja)return nullptr;
        auto& s=stany_[t.pid];if(s.generacja!=t.generacja){s={};s.generacja=t.generacja;}return &s;
    }
    bool akcja(Stan& s,uint64_t tick,bool fokus){
        if(!fokus||!s.wejscie||s.wejscie==s.zuzyte||tick<s.tick||tick-s.tick>1250)return false;
        s.zuzyte=s.wejscie;return true;
    }
public:
    void wejscie(PzbDomeny::Tozsamosc t,uint64_t tick,uint64_t pochodzenie=0){auto* s=stan(t);if(s&&s->wejscie!=UINT64_MAX){++s->wejscie;s->tick=tick;s->pochodzenie=pochodzenie?pochodzenie:tick;}}
    uint64_t przygotuj(PzbDomeny::Tozsamosc t,const PzbPolityka::Zadanie& z,uint64_t tick,bool fokus,uint64_t chwila=0,uint64_t epoka=1){
        auto* s=stan(t);if(!s||!epoka||!akcja(*s,tick,fokus))return PzbPolityka::BRAK_INTERAKCJI;
        s->token=0;
        if(nastepny_==UINT64_MAX || tick>UINT64_MAX-7500)return PzbPolityka::BLAD;
        s->epoka_fokusu=epoka;s->zadanie=z;s->przygotowane_wejscie=s->wejscie;s->chwila_przygotowania=chwila?chwila:tick;
        if(s->chwila_przygotowania<s->pochodzenie)s->chwila_przygotowania=s->pochodzenie;
        s->termin=tick+7500;s->token=nastepny_++;
        return s->token;
    }
    uint64_t zatwierdz(PzbDomeny::Tozsamosc t,const PzbPolityka::Zadanie& z,uint64_t tick,bool fokus,PzbPolityka::Zadanie& out,uint64_t epoka=1){
        auto* s=stan(t);if(!s)return PzbPolityka::ZLE_POTWIERDZENIE;
        const auto token=s->token;s->token=0; // jednorazowe rowniez przy odmowie
        if(!token||!epoka||epoka!=s->epoka_fokusu||z.potwierdzenie!=token||tick>s->termin)return PzbPolityka::ZLE_POTWIERDZENIE;
        const auto& a=s->zadanie;
        if(z.pid!=a.pid||z.generacja!=a.generacja||z.domena!=a.domena||z.rewizja!=a.rewizja||z.ograniczenia!=a.ograniczenia)return PzbPolityka::ZLE_POTWIERDZENIE;
        if(s->wejscie<=s->przygotowane_wejscie||s->pochodzenie<=s->chwila_przygotowania||!akcja(*s,tick,fokus))return PzbPolityka::BRAK_INTERAKCJI;
        out=a;return PzbPolityka::OK;
    }
    uint64_t termin(PzbDomeny::Tozsamosc t){const auto* s=stan(t);return s?s->termin:0;}
    void anuluj(PzbDomeny::Tozsamosc t){auto* s=stan(t);if(s)s->token=0;}
};
}
