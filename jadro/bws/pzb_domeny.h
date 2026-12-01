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
struct Domena {uint64_t id, ograniczenia;uint32_t czlonkowie;bool zarzadzalna;uint64_t rewizja=1;uint32_t referencje=0;uint64_t epoka=1;uint64_t blokada=0;};
// Obce argumenty nie maja protokolu zakonczenia: rezerwacja trwa do konca domeny odbiorcy.
struct Delegacja {uint64_t id,domena,rewizja,zakres;Tozsamosc od,do_;uint64_t odbiorca_domena;};
class Tabela {
    Slot procesy_[MAKS]{};
    Domena domeny_[MAKS]{};
    uint64_t nastepna_=1;
    Delegacja delegacje_[32]{};uint64_t nastepna_delegacja_=1;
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
        const uint64_t id=p->domena;procesy_[t.pid]={};
        for(auto& d:domeny_)if(d.id==id){if(d.czlonkowie)--d.czlonkowie;if(d.rewizja!=UINT64_MAX)++d.rewizja;break;}
        // Odbiorca mogl utworzyc potomkow. Praca konczy sie dopiero z ostatnim czlonkiem jego domeny.
        for(auto& c:delegacje_)if(c.id){const auto* d=domena(c.odbiorca_domena);
            const auto* a=domena(c.domena);
            if(!d||!d->czlonkowie||!a||!a->czlonkowie){for(auto& x:domeny_)if(x.id==c.domena){if(x.referencje)--x.referencje;break;}c={};}
        }
        // Cykle delegacji nie utrzymuja domen bez zywych odbiorcow.
        for(auto& d:domeny_)if(d.id&&!d.czlonkowie&&!d.referencje)d={};
    }
    bool dodaj(Tozsamosc t,Tozsamosc rodzic,uint64_t bazowe,bool niezalezna,bool zarzadzalna){
        if(!t.pid||t.pid>=MAKS||!t.generacja||procesy_[t.pid].generacja)return false;
        const Slot* r=proces(rodzic);
        uint64_t id=0,dziedziczone=0;
        if(!niezalezna && rodzic.pid){
            if(!r || !domena(r->domena))return false;
            if(domena(r->domena)->rewizja==UINT64_MAX||domena(r->domena)->blokada)return false;
            id=r->domena;dziedziczone=r->wlasne|r->dziedziczone;
        }else{
            if(!nastepna_ || nastepna_==UINT64_MAX)return false;
            for(auto& d:domeny_)if(!d.id){d={nastepna_++,0,0,zarzadzalna};id=d.id;break;}
            if(!id)return false;
        }
        for(auto& d:domeny_)if(d.id==id){++d.czlonkowie;++d.rewizja;break;}
        procesy_[t.pid]={t.generacja,id,bazowe & uint64_t(PRAWA_ZNANE),0,dziedziczone};
        return true;
    }
    uint64_t ograniczenia(Tozsamosc t) const {
        const auto* p=proces(t);if(!p)return DOZWOLONE;
        const auto* d=domena(p->domena);return d?p->wlasne|p->dziedziczone|d->ograniczenia|d->blokada:DOZWOLONE;
    }
    uint64_t efektywne(Tozsamosc t) const {
        const auto* p=proces(t);return p?p->bazowe & ~ograniczenia(t):0;
    }
    // Prywatna operacja modelu jadra. Nie stanowi autoryzacji zadania Ring 3.
    bool ustaw_domeny(Tozsamosc cel,uint64_t id,uint64_t maska){
        const auto* p=proces(cel);if(!p||p->domena!=id||(maska&~DOZWOLONE))return false;
        for(auto& d:domeny_)if(d.id==id && d.zarzadzalna){if(d.rewizja==UINT64_MAX || d.epoka==UINT64_MAX || ma_delegacje(id,d.ograniczenia^maska))return false;d.ograniczenia=maska;++d.rewizja;++d.epoka;return true;}
        return false;
    }
    bool ustaw_wlasne(Tozsamosc cel,uint64_t maska){
        if(!proces(cel)||(maska&~DOZWOLONE))return false;
        auto* p=&procesy_[cel.pid];
        for(auto& d:domeny_)if(d.id==p->domena){if(d.epoka==UINT64_MAX||d.rewizja==UINT64_MAX||d.blokada)return false;++d.epoka;++d.rewizja;p->wlasne=maska;return true;}
        return false;
    }
    uint32_t wolne_domeny() const {uint32_t n=0;for(const auto& d:domeny_)if(!d.id)++n;return n;}
    bool ma_delegacje(uint64_t id,uint64_t zakres=DOZWOLONE) const {
        for(const auto& c:delegacje_)if(c.id&&c.domena==id&&(c.zakres&zakres))return true;
        return false;
    }
    bool zarejestruj_delegacje(Tozsamosc od,Tozsamosc do_,uint64_t zakres){
        const auto* a=proces(od);const auto* b=proces(do_);if(!a||!b||(zakres&~DOZWOLONE))return false;
        if(blokada(od)||blokada(do_))return false;
        if(a->domena==b->domena || !zakres)return true;
        if(ograniczenia(od)&zakres)return false;
        uint64_t potrzebne[MAKS]{};Tozsamosc inicjatorzy[MAKS]{};
        for(uint32_t i=0;i<MAKS;++i)if(domeny_[i].id==a->domena&&domeny_[i].zarzadzalna){potrzebne[i]=zakres;inicjatorzy[i]=od;}
        // Domkniecie przechodnie: zagniezdzony odbiorca nie gubi pierwotnego zleceniodawcy.
        for(const auto& c:delegacje_)if(c.id&&c.odbiorca_domena==a->domena)
            for(uint32_t i=0;i<MAKS;++i)if(domeny_[i].id==c.domena){potrzebne[i]|=c.zakres&zakres;inicjatorzy[i]=c.od;break;}
        unsigned wolne=0,nowe=0;for(const auto& c:delegacje_)if(!c.id)++wolne;
        for(uint32_t i=0;i<MAKS;++i)if(potrzebne[i]){
            if(domeny_[i].id==b->domena){potrzebne[i]=0;continue;}
            if(domeny_[i].ograniczenia&potrzebne[i])return false;
            bool istnieje=false;for(const auto& c:delegacje_)if(c.id&&c.domena==domeny_[i].id&&c.odbiorca_domena==b->domena)istnieje=true;
            if(!istnieje)++nowe;
        }
        if(nowe>wolne || nastepna_delegacja_>UINT64_MAX-nowe)return false;
        // Po sprawdzeniu pojemnosci publikacja nie moze zawiesc ani oddac CPU.
        for(uint32_t i=0;i<MAKS;++i)if(potrzebne[i]){
            auto& d=domeny_[i];Delegacja* cel=nullptr;
            for(auto& c:delegacje_)if(c.id&&c.domena==d.id&&c.odbiorca_domena==b->domena){cel=&c;break;}
            if(cel){cel->zakres|=potrzebne[i];continue;}
            for(auto& c:delegacje_)if(!c.id){c={nastepna_delegacja_++,d.id,d.rewizja,potrzebne[i],inicjatorzy[i],do_,b->domena};++d.referencje;break;}
        }
        return true;
    }
    uint64_t blokada(Tozsamosc t)const {const auto* p=proces(t);const auto* d=p?domena(p->domena):nullptr;return d?d->blokada:0;}
    bool rozpocznij_zmiane(uint64_t id){for(auto& d:domeny_)if(d.id==id){if(d.blokada||d.rewizja==UINT64_MAX||d.epoka==UINT64_MAX)return false;d.blokada=DOZWOLONE;return true;}return false;}
    void zakoncz_zmiane(uint64_t id){for(auto& d:domeny_)if(d.id==id)d.blokada=0;}
    const Delegacja* blokujaca(uint64_t id,uint64_t zakres=DOZWOLONE)const {for(const auto& c:delegacje_)if(c.id&&c.domena==id&&(c.zakres&zakres))return &c;return nullptr;}
    uint32_t liczba_rezerwacji()const {uint32_t n=0;for(const auto& c:delegacje_)if(c.id)++n;return n;}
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
uint64_t zastosuj_wersje(Tozsamosc cel,uint64_t domena,uint64_t maska,uint64_t rewizja,bool (*autoryzacja)(void*)=nullptr,void* kontekst=nullptr);
#endif
}
