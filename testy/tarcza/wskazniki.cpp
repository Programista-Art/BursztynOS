// Tylko kontrolowany wariant testowy Tarczy. Nie nadaje zadnego prawa ani nie omija wejscia GUI.
#include "jadro/gui/bursztyn_gui.h"
#include "jadro/bws/bws_api.h"
#include "jadro/bws/pzb_polityka_api.h"
#include "jadro/bws/tarcza.h"
#include "jadro/bws/procesy_migawka.h"
#include "jadro/fs/tozsamosc_obrazu.h"
extern "C" __attribute__((noreturn)) void tarcza_start();
extern "C" {uint64_t proba_bws_autoryzowany=0,proba_103_suma=0,proba_103_min=UINT64_MAX,proba_103_max=0,proba_103_probki=0;uint64_t proba_pomiary[6][128]{},proba_probki=128;}
extern "C" {TozsamoscObrazu::Inspekcja proba_identity[16]{};uint64_t proba_identity_ns[128]{};}
static unsigned krok=0;
static void check(bool ok){++krok;if(!ok){char s[64]="[TARCZA-AUTH] FAIL krok=";unsigned p=0;while(s[p])++p;s[p++]=char('0'+krok/10);s[p++]=char('0'+krok%10);s[p++]='\n';s[p]=0;bws_wywolaj(1,(uint64_t)s,0,0,0);bws_zakoncz_proces();}}
extern "C" __attribute__((noreturn)) void _start(){
 using namespace PzbPolityka;
 static MigawkaV2 m;static Tarcza::Migawka e;static PzbPolityka::MigawkaV3 d3;static Tarcza::MigawkaV2 e2;
 check(bws_wywolaj(113,(uint64_t)&m,sizeof m,2,0)==1&&m.zarzadzanie_dostepne==1);
 check(bws_wywolaj(112,(uint64_t)&e,sizeof e,1,0)==1);
 check(bws_wywolaj(112,(uint64_t)&e2,sizeof e2,2,0)==1&&e2.wersja==2&&e2.pojemnosc==512);
 check(bws_wywolaj(113,(uint64_t)&d3,sizeof d3,3,0)==1&&d3.v2.wersja==3);
 const uint64_t bad[]={0,0x100000,0xffffffff80000000ULL,0xffff800000000000ULL,0x0001000000000000ULL,0x400000000000ULL,0x7fffffffffffULL};
 for(auto p:bad){check(bws_wywolaj(115,p,sizeof(Zadanie),1,0)==ZLY_BUFOR);check(bws_wywolaj(113,p,sizeof m,2,0)==Tarcza::ZLY_BUFOR);check(bws_wywolaj(112,p,sizeof e,1,0)==Tarcza::ZLY_BUFOR);check(bws_wywolaj(112,p,sizeof e2,2,0)==Tarcza::ZLY_BUFOR);check(bws_wywolaj(113,p,sizeof d3,3,0)==Tarcza::ZLY_BUFOR);}
 check(bws_wywolaj(113,(uint64_t)&_start,sizeof m,2,0)==Tarcza::ZLY_BUFOR);
 check(bws_wywolaj(112,(uint64_t)&_start,sizeof e,1,0)==Tarcza::ZLY_BUFOR);
 static const Zadanie readonly{1,ANULUJ,0,0,0,0,0,0,0};
 check(bws_wywolaj(115,(uint64_t)&readonly,sizeof readonly,1,0)==OK); // wejscie moze byc tylko do odczytu
 check(bws_wywolaj(115,(uint64_t)&readonly,1,1,0)==ZLY_BUFOR);
 check(bws_wywolaj(115,(uint64_t)&readonly,UINT64_MAX,1,0)==ZLY_BUFOR);
 check(bws_wywolaj(115,(uint64_t)&readonly,sizeof readonly,99,0)==ZLA_WERSJA);
 check(bws_wywolaj(115,(uint64_t)&readonly,sizeof readonly,1,1)==ZLY_BUFOR);
 uint64_t heap=bws_wywolaj(35,4096,0,0,0);check(heap!=0);
 check(bws_wywolaj(115,heap+4096-8,sizeof(Zadanie),1,0)==ZLY_BUFOR);
 check(bws_wywolaj(113,heap+4096-8,sizeof m,2,0)==Tarcza::ZLY_BUFOR);
 for(uint32_t i=0;i<m.liczba;++i)if(m.wpisy[i].flagi&ZARZADZALNA){const auto& w=m.wpisy[i];
  Zadanie z{1,PRZYGOTUJ,w.p.pid,0,w.p.generacja,w.p.domena,w.rewizja,4,0};
  check(bws_wywolaj(115,(uint64_t)&z,sizeof z,1,0)==BRAK_INTERAKCJI);break;
 }
 static struct {BwsProcesyNaglowek n;BwsProcesInfoV2 w[BWS_PROCESY_V2_MAKS];} procesy;
 for(unsigned i=0;i<32;++i){auto t=bws_wywolaj(60,0,0,0,0);check(bws_wywolaj(103,uint64_t(&procesy),sizeof procesy,2,0)==BWS_MIGAWKA_OK);
  auto n=bws_wywolaj(60,0,0,0,0)-t;proba_103_suma+=n;if(n<proba_103_min)proba_103_min=n;if(n>proba_103_max)proba_103_max=n;++proba_103_probki;}
 for(unsigned kind=0;kind<6;++kind)for(unsigned i=0;i<144;++i){auto t=bws_wywolaj(60,0,0,0,0);uint64_t r=0;
  if(kind<2)r=bws_wywolaj(103,uint64_t(&procesy),sizeof procesy,2,kind?BWS_PROCESY_BEZ_POMIARU_PAMIECI:0);
  else if(kind==2)r=bws_wywolaj(113,uint64_t(&d3),sizeof d3,3,0);
  else if(kind==3)r=bws_wywolaj(112,uint64_t(&e),sizeof e,1,0);
  else if(kind==4)r=bws_wywolaj(112,uint64_t(&e2),sizeof e2,2,0);
  else r=bws_wywolaj(115,uint64_t(&readonly),sizeof readonly,1,0);
  const auto elapsed=bws_wywolaj(60,0,0,0,0)-t;check(r==1);if(i>=16)proba_pomiary[kind][i-16]=elapsed;
 }
 using namespace TozsamoscObrazu;
 static Inspekcja identity;
 for(auto address:bad)check(bws_wywolaj(BWS_TOZSAMOSC_OBRAZU,address,sizeof identity,1,0)==TozsamoscObrazu::ZLY_BUFOR);
 check(bws_wywolaj(BWS_TOZSAMOSC_OBRAZU,uint64_t(&_start),sizeof identity,1,0)==TozsamoscObrazu::ZLY_BUFOR);
 check(bws_wywolaj(BWS_TOZSAMOSC_OBRAZU,heap+4096-8,sizeof identity,1,0)==TozsamoscObrazu::ZLY_BUFOR);
 check(bws_wywolaj(BWS_TOZSAMOSC_OBRAZU,uint64_t(&identity),sizeof identity-1,1,0)==TozsamoscObrazu::ZLY_BUFOR);
 check(bws_wywolaj(BWS_TOZSAMOSC_OBRAZU,uint64_t(&identity),sizeof identity,99,0)==TozsamoscObrazu::ZLA_WERSJA);
 for(uint32_t i=0;i<procesy.n.liczba_wpisow;++i){const auto& p=procesy.w[i];if(!p.pid)continue;
  identity={1,sizeof identity,p.pid,0,p.generacja,{}};
  check(bws_wywolaj(BWS_TOZSAMOSC_OBRAZU,uint64_t(&identity),sizeof identity,1,0)==TozsamoscObrazu::OK);
  check(identity.obraz.stan==USTALONA&&identity.obraz.algorytm==SHA256&&identity.obraz.format_bur==2&&identity.obraz.produkt==0);
  proba_identity[p.pid]=identity;
 }
 for(unsigned i=0;i<144;++i){identity.obraz={};auto start=bws_wywolaj(60,0,0,0,0);
  check(bws_wywolaj(BWS_TOZSAMOSC_OBRAZU,uint64_t(&identity),sizeof identity,1,0)==TozsamoscObrazu::OK);
  auto elapsed=bws_wywolaj(60,0,0,0,0)-start;if(i>=16)proba_identity_ns[i-16]=elapsed;
 }
 bws_wywolaj(1,uint64_t("[TARCZA-IDENTITY] BWS117_PASS\n"),0,0,0);
 proba_bws_autoryzowany=1;bws_wywolaj(1,(uint64_t)"[TARCZA-AUTH] WSKAZNIKI_112_113_115_PASS\n",0,0,0);
 tarcza_start();
}
