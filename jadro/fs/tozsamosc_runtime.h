#pragma once
// Sidecar istniejacego loadera; jeden CPU, wywolujacy zapewnia brak yield
// przy publikacji/odczycie/cleanup. Nie jest rejestrem instalacji ani polityk.
#include "tozsamosc_obrazu.h"
#include "pzb.h"
namespace TozsamoscObrazu {
class Tabela {
    struct Slot {uint64_t generacja;Obraz obraz;};
    Slot sloty_[PZB_MAKS_PROCESOW]{};
public:
    void usun(uint32_t pid){if(pid<PZB_MAKS_PROCESOW)sloty_[pid]={};}
    void zapisz(uint32_t pid,uint64_t gen,const Obraz& obraz){
        if(!pid||pid>=PZB_MAKS_PROCESOW||!gen)return;
        sloty_[pid]={gen,obraz};
    }
    bool pobierz(uint32_t pid,uint64_t gen,Obraz& out)const {
        out={};
        if(!pid||pid>=PZB_MAKS_PROCESOW||!gen||sloty_[pid].generacja!=gen)return false;
        out=sloty_[pid].obraz;return true;
    }
};
static_assert(sizeof(Tabela)==1280,"Ograniczony sidecar 16 x 80 B");
inline Tabela tabela;
}
