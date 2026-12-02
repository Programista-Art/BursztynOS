#pragma once
// Sidecar istniejacego loadera; jeden CPU, wywolujacy zapewnia brak yield
// przy publikacji/odczycie/cleanup. Nie jest rejestrem instalacji ani polityk.
#include "tozsamosc_obrazu.h"
#include "pzb.h"
namespace TozsamoscObrazu {
class Tabela {
    struct Slot {uint64_t generacja;Obraz obraz;};
    Slot sloty_[PZB_MAKS_PROCESOW]{};
    ProduktV2 sloty_produktu_[PZB_MAKS_PROCESOW]{};
public:
    void usun(uint32_t pid){
        if(pid<PZB_MAKS_PROCESOW)sloty_[pid]={};
        if(pid<PZB_MAKS_PROCESOW)sloty_produktu_[pid]={};
    }
    void zapisz(uint32_t pid,uint64_t gen,const Obraz& obraz){
        if(!pid||pid>=PZB_MAKS_PROCESOW||!gen)return;
        sloty_[pid]={gen,obraz};
        sloty_produktu_[pid]={};
    }
    void zapisz_v2(uint32_t pid,uint64_t gen,const Obraz& obraz,const ProduktV2& prod){
        if(!pid||pid>=PZB_MAKS_PROCESOW||!gen)return;
        Obraz czysty_obraz=obraz;
        czysty_obraz.produkt=BRAK_UWIERZYTELNIONEGO_PRODUKTU;
        ProduktV2 czysty=prod;
        if(czysty.identity_status!=ID_UWIERZYTELNIONA){
            wyzeruj_autorytatywne(czysty);
            czysty.document_bytes=0;
        }else{
            czysty.rezerwa2=0;
            for(size_t i=0;i<24;++i)czysty.rezerwa3[i]=0;
        }
        sloty_[pid]={gen,czysty_obraz};
        sloty_produktu_[pid]=czysty;
    }
    bool pobierz(uint32_t pid,uint64_t gen,Obraz& out)const {
        out={};
        if(!pid||pid>=PZB_MAKS_PROCESOW||!gen||sloty_[pid].generacja!=gen)return false;
        out=sloty_[pid].obraz;return true;
    }
    bool pobierz_v2(uint32_t pid,uint64_t gen,Obraz& out,ProduktV2& prod)const {
        out={};prod={};
        if(!pid||pid>=PZB_MAKS_PROCESOW||!gen||sloty_[pid].generacja!=gen)return false;
        out=sloty_[pid].obraz;
        prod=sloty_produktu_[pid];
        return true;
    }
};
static_assert(sizeof(Tabela)==4864,"Ograniczony sidecar 16 x (80 + 224) B");
inline Tabela tabela;
}
