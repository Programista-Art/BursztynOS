#pragma once
/* Domeny Ograniczen PZB. Dane jadra obok proces_t, bez zmiany ABI procesu.
 * Brak synchronizacji wewnetrznej: wywolujacy zapewnia IF=0 / brak wywlaszczenia.
 * Nie jest to mechanizm izolacji przeplywu informacji pomiedzy aplikacjami. */
#include "pzb.h"
namespace PzbDomeny {
constexpr uint32_t MAKS = PZB_MAKS_PROCESOW;
constexpr uint64_t DOZWOLONE = PRAWO_SIEC | PRAWO_PLIKI_CZYTAJ | PRAWO_PLIKI_ZAPISZ | PRAWO_USTAWIENIA_APLIKACJI;
struct Tozsamosc {uint32_t pid;uint64_t generacja;};
struct Slot {
    uint64_t generacja, domena, bazowe, wlasne, dziedziczone;
};
struct Domena {uint64_t id, ograniczenia;uint32_t czlonkowie;bool zarzadzalna;};
class Tabela {
    Slot procesy_[MAKS]{};
    Domena domeny_[MAKS]{};
    uint64_t nastepna_=1;
public:
    const Slot* proces(Tozsamosc t) const {
        return t.pid>0 && t.pid<MAKS && t.generacja && procesy_[t.pid].generacja==t.generacja
            ? &procesy_[t.pid] : nullptr;
    }
    const Domena* domena(uint64_t id) const {
        if(id)for(const auto& d:domeny_)if(d.id==id)return &d;
        return nullptr;
    }
    void usun(Tozsamosc t){
        const auto* p=proces(t);if(!p)return;
        uint64_t id=p->domena;procesy_[t.pid]={};
        for(auto& d:domeny_)if(d.id==id){if(d.czlonkowie && --d.czlonkowie==0)d={};break;}
    }
    bool dodaj(Tozsamosc t,Tozsamosc rodzic,uint64_t bazowe,bool niezalezna,bool zarzadzalna){
        if(!t.pid||t.pid>=MAKS||!t.generacja||procesy_[t.pid].generacja)return false;
        const Slot* r=proces(rodzic);
        uint64_t id=0,dziedziczone=0;
        if(!niezalezna && rodzic.pid){
            if(!r || !domena(r->domena))return false;
            id=r->domena;dziedziczone=r->wlasne|r->dziedziczone;
        }else{
            if(!nastepna_ || nastepna_==UINT64_MAX)return false;
            for(auto& d:domeny_)if(!d.id){d={nastepna_++,0,0,zarzadzalna};id=d.id;break;}
            if(!id)return false;
        }
        for(auto& d:domeny_)if(d.id==id){++d.czlonkowie;break;}
        procesy_[t.pid]={t.generacja,id,bazowe & uint64_t(PRAWA_ZNANE),0,dziedziczone};
        return true;
    }
    uint64_t ograniczenia(Tozsamosc t) const {
        const auto* p=proces(t);if(!p)return DOZWOLONE;
        const auto* d=domena(p->domena);return d?p->wlasne|p->dziedziczone|d->ograniczenia:DOZWOLONE;
    }
    uint64_t efektywne(Tozsamosc t) const {
        const auto* p=proces(t);return p?p->bazowe & ~ograniczenia(t):0;
    }
    // Prywatna operacja modelu jadra. Nie stanowi autoryzacji zadania Ring 3.
    bool ustaw_domeny(Tozsamosc cel,uint64_t id,uint64_t maska){
        const auto* p=proces(cel);if(!p||p->domena!=id||(maska&~DOZWOLONE))return false;
        for(auto& d:domeny_)if(d.id==id && d.zarzadzalna){d.ograniczenia=maska;return true;}
        return false;
    }
    bool ustaw_wlasne(Tozsamosc cel,uint64_t maska){
        if(!proces(cel)||(maska&~DOZWOLONE))return false;
        procesy_[cel.pid].wlasne=maska;return true;
    }
    bool przekazanie_argumentu(Tozsamosc od,Tozsamosc do_) const {
        const auto* a=proces(od);const auto* b=proces(do_);
        return a&&b&&(!ograniczenia(od)||a->domena==b->domena);
    }
    // Tozsamosc wiadomosci to opis nadawcy, nigdy uprawnienie do dzialania za niego.
    bool aktualny_kontekst(Tozsamosc t,uint64_t id,bool zywy=true) const {
        const auto* p=proces(t);return zywy && p&&p->domena==id;
    }
};
#ifndef BURSZTYN_PZB_MODEL_TEST
extern Tabela tabela;
bool inicjalizuj(int pid,uint64_t bazowe,uint8_t poziom);
void usun(int pid);
uint64_t efektywne(int pid);
// Tylko jadro; przed publikacja maski zamyka zasoby odebranej sieci.
bool zastosuj(Tozsamosc cel,uint64_t domena,uint64_t maska);
#endif
}
