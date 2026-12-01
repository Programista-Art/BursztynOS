#define BURSZTYN_PZB_MODEL_TEST
#include "pzb_delegacja.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace PzbDomeny;
int main(){
 Tabela d;PzbDelegacja::Tabela k;
 Tozsamosc a{1,10},b{2,20},c{3,30};
 const auto rights=DOZWOLONE|PRAWO_GUI;
 assert(d.dodaj(a,{},rights,true,true));auto id=d.proces(a)->domena;
 assert(d.dodaj(b,a,rights,false,true));auto epoch=d.domena(id)->epoka;
 auto token=k.otworz(b,a,id,epoch,51,100,PzbDelegacja::DOZWOLONA);assert(token);
 assert(k.wazny(b,d,100));assert(!k.wazny(b,d,100,false));
 assert(!k.otworz(b,a,id,epoch,51,100,1));assert(!k.zakoncz(c,token));assert(!k.zakoncz(b,token+1));
 // Zmiana czlonkostwa nie zmienia autoryzacji zakolejkowanego zlecenia.
 assert(d.dodaj(c,a,rights,false,true));assert(d.domena(id)->epoka==epoch);assert(k.wazny(b,d,100));
 assert(!k.wazny(b,d,30101));assert(k.zakoncz(b,token));assert(!k.zakoncz(b,token));assert(k.ograniczony(b)&&!k.wazny(b,d,30101));
 token=k.otworz(b,a,id,epoch,51,100,1);assert(token);
 assert(d.ustaw_domeny(a,id,PRAWO_SIEC));assert(!k.wazny(b,d,101));
 assert(d.ustaw_domeny(a,id,0));assert(!k.wazny(b,d,102)); // restore nie reanimuje zlecenia
 assert(k.zakoncz(b,token));epoch=d.domena(id)->epoka;
 token=k.otworz(b,a,id,epoch,51,103,1);assert(k.wazny(b,d,103));
 assert(d.ustaw_wlasne(a,PRAWO_PLIKI_ZAPISZ));assert(!k.wazny(b,d,103));
 assert(k.zakoncz(b,token));epoch=d.domena(id)->epoka;
 token=k.otworz(b,a,id,epoch,51,103,1);assert(!k.wazny(b,d,103));
 assert(k.zakoncz(b,token));assert(d.ustaw_wlasne(a,0));epoch=d.domena(id)->epoka;
 for(auto status:{PzbDelegacja::MARTWY_NADAWCA,PzbDelegacja::STARA_EPOKA,PzbDelegacja::INNA_DOMENA,PzbDelegacja::ZAGNIEZDZONA,PzbDelegacja::NIEOBSLUGIWANY}){
  token=k.otworz(b,a,id,epoch,51,104,status);assert(token&&!k.wazny(b,d,104));assert(k.zakoncz(b,token));
 }
 token=k.otworz(b,a,id,epoch,51,105,1);d.usun(a);assert(!k.wazny(b,d,105));
 assert(d.dodaj({1,11},{},rights,true,true));assert(!k.wazny(b,d,105));assert(!k.zakoncz({2,21},token));
 k.usun(b);assert(!k.ograniczony(b));
 token=k.otworz(c,c,id,d.domena(id)->epoka,51,106,1);assert(token&&!k.wazny(c,d,106));assert(k.zakoncz(c,token)&&!k.wazny(c,d,106));k.usun(c);
 d.usun(b);assert(d.dodaj({2,21},c,rights,false,true));assert(k.wazny({2,21},d,105));
 printf("PASS: kontekst zlecenia PZB, epoki, TTL, PID reuse, scoping, nested, restore; tabela %zu B\n",sizeof k);
}
