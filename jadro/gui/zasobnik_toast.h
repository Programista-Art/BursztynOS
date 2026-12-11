#pragma once
#include "../bws/powiadomienia.h"

namespace Zasobnik {
struct TekstToastu { char tytul[64]{}; char tresc[256]{}; };
inline TekstToastu tekst_toastu(const BwsPowiadomienieV1& p) {
    TekstToastu t;
    char nadawca[BWS_POW_NADAWCA]{};
    Powiadomienia::oczysc(nadawca, sizeof(nadawca), p.nadawca, sizeof(p.nadawca));
    if (nadawca[0]>='a' && nadawca[0]<='z') nadawca[0]-='a'-'A';
    auto kopiuj = [](char* out, size_t cap, const char* text, size_t limit) {
        size_t n=0;while(n<cap && out[n])++n;
        for(size_t i=0;i<limit && text[i] && n+1<cap;++i)out[n++]=text[i];
        if(n<cap)out[n]=0;
    };
    // Nagłówek pochodzi z tożsamości ustalonej przez jądro, nigdy z tytułu aplikacji.
    if (p.zrodlo==BWS_POW_ZRODLO_SYSTEM) kopiuj(t.tytul,sizeof(t.tytul),"System",7);
    else {
        kopiuj(t.tytul,sizeof(t.tytul),"Aplikacja: ",11);
        kopiuj(t.tytul,sizeof(t.tytul),nadawca,sizeof(nadawca));
    }
    size_t i=0;while(i<sizeof(p.tytul) && nadawca[i] && p.tytul[i]==nadawca[i])++i;
    const bool ten_sam=i<sizeof(nadawca) && i<sizeof(p.tytul) && !nadawca[i] && !p.tytul[i];
    if(!ten_sam && p.tytul[0]) {
        kopiuj(t.tresc,sizeof(t.tresc),p.tytul,sizeof(p.tytul));
        kopiuj(t.tresc,sizeof(t.tresc),": ",3);
    }
    kopiuj(t.tresc,sizeof(t.tresc),p.tresc,sizeof(p.tresc));
    return t;
}
}
