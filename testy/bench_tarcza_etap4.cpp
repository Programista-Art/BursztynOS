// Rzeczywisty handler 115 i adaptery PZB, makiety transportu/pamięci fixture hostowego.
#define main assertions_main
#include "test_pzb_zarzadzanie_host.cpp"
#undef main
#include <algorithm>
#include <chrono>
#include <vector>
using Clock=std::chrono::steady_clock;
static volatile uint64_t wynik_bench=0;
static void raport(const char* nazwa,std::vector<uint64_t>& x,bool comma=true){
 std::sort(x.begin(),x.end());std::printf("%s\"%s\":{\"n\":%zu,\"min\":%llu,\"median\":%.1f,\"max\":%llu,\"p95\":%llu,\"p99\":%llu}",comma?",":"",nazwa,x.size(),(unsigned long long)x.front(),(double(x[(x.size()-1)/2])+double(x[x.size()/2]))/2.0,(unsigned long long)x.back(),(unsigned long long)x[(x.size()*95+99)/100-1],(unsigned long long)x[(x.size()*99+99)/100-1]);
}
template<class F>static std::vector<uint64_t> mierz(F f,unsigned batch=1){std::vector<uint64_t> v;for(unsigned i=0;i<288;++i){auto t=Clock::now();for(unsigned n=0;n<batch;++n)f();auto dt=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-t).count();if(i>=32)v.push_back(uint64_t(dt)/batch);}return v;}
int main(){
 using namespace PzbPolityka;
 auto& manager=tablica_procesow[1];manager.pid=1;manager.poziom_zaufania=3;manager.uprawnienia=PRAWO_GUI|PRAWO_INSPEKCJA_BEZPIECZENSTWA|PRAWO_ZARZADZANIE_POLITYKA;manager.stan=PROCES_GOTOWY;
 auto& target=tablica_procesow[2];target.pid=2;target.poziom_zaufania=4;target.uprawnienia=PRAWO_GUI|PRAWO_SIEC|PRAWO_PLIKI_CZYTAJ;target.stan=PROCES_GOTOWY;
 assert(PzbDomeny::tabela.dodaj({1,1},{0,0},manager.uprawnienia,true,false));assert(PzbDomeny::tabela.dodaj({2,1},{0,0},target.uprawnienia,true,true));auto id=PzbDomeny::tabela.proces({2,1})->domena;
 bws_zdarzenie e{};e.typ=BWS_ZDARZENIE_MYSZ_UP;Zadanie z{};std::vector<uint64_t> prep,confirm;
 for(unsigned i=0;i<288;++i){z={1,PRZYGOTUJ,2,0,1,id,PzbDomeny::tabela.domena(id)->rewizja,i%2?PRAWO_PLIKI_CZYTAJ:0,0};e.timestamp=++zegar;tarcza_wejscie(manager,e);g_ostatni_bws=115;
  auto t=Clock::now();auto r=tarcza_zmien(manager,uint64_t(&z),sizeof z,1,0);auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-t).count();assert(r>=PIERWSZE_POTWIERDZENIE);if(i>=32)prep.push_back(ns);
  z.operacja=ZATWIERDZ;z.potwierdzenie=r;e.timestamp=++zegar;tarcza_wejscie(manager,e);
  t=Clock::now();r=tarcza_zmien(manager,uint64_t(&z),sizeof z,1,0);ns=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-t).count();assert(r==OK);if(i>=32)confirm.push_back(ns);
 }
 auto& worker=tablica_procesow[3];worker=target;worker.pid=3;assert(PzbDomeny::tabela.dodaj({3,1},{2,1},PzbDomeny::tabela.proces({2,1})->bazowe,false,true));
 auto token=PzbDelegacja::konteksty.otworz({3,1},{2,1},id,PzbDomeny::tabela.domena(id)->epoka,1,1,PzbDelegacja::DOZWOLONA);assert(token);
 auto validation=mierz([&](){assert(PzbDelegacja::wazny(worker));wynik_bench=wynik_bench+1;},128);
 auto log=std::make_unique<Tarcza::Dziennik>();Tarcza::ZdarzenieV2 event{};event.pid=2;event.generacja=1;event.domena=id;event.bws=82;event.kategoria=Tarcza::SIEC;event.decyzja=Tarcza::ODMOWA;
 auto repeated=mierz([&](){log->dodaj(event);},128);
 auto distinct=mierz([&](){++event.generacja;log->dodaj(event);},128);
 auto snap=std::make_unique<Tarcza::MigawkaV2>();auto retrieval=mierz([&](){log->pobierz(*snap);wynik_bench=wynik_bench+snap->liczba;});
 std::printf("{");raport("115-przygotuj",prep,false);raport("115-zatwierdz",confirm);raport("walidacja-delegacji",validation);raport("log-identyczne",repeated);raport("log-rozne",distinct);raport("log-odczyt-v2-448",retrieval);std::printf("}\n");
 assert(PzbDelegacja::konteksty.zakoncz({3,1},token));
}
