#include "tarcza.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
int main(){
 using namespace Tarcza;
 // Opisy zdarzeń muszą odpowiadać numerom zamrożonego publicznego ABI.
 assert(!std::strcmp(opis_operacji(BWS_UTWORZ_PLIK),"Utworzenie pliku"));
 assert(!std::strcmp(opis_operacji(BWS_CZYTAJ_PLIK),"Odczyt pliku"));
 assert(!std::strcmp(opis_operacji(BWS_LISTUJ_KATALOG),"Lista plików"));
 assert(!std::strcmp(opis_operacji(BWS_ZMIEN_NAZWE),"Zmiana nazwy"));
 assert(!std::strcmp(opis_operacji(BWS_UTWORZ_KATALOG),"Utworzenie katalogu"));
 assert(!std::strcmp(opis_operacji(BWS_ZAPISZ_FRAGMENT_PLIKU),"Zapis fragmentu pliku"));
 assert(!std::strcmp(opis_operacji(BWS_PING),"Ping"));
 assert(!std::strcmp(opis_operacji(BWS_DNS_LEGACY),"DNS"));
 assert(!std::strcmp(opis_operacji(BWS_SOCKET_SEND),"Wysłanie TCP"));
 auto log=std::make_unique<Dziennik>();auto out=std::make_unique<MigawkaV2>();
 ZdarzenieV2 e{};e.pid=3;e.generacja=31;e.domena=7;e.bws=82;e.kategoria=SIEC;e.decyzja=ODMOWA;e.ostatni_czas=10;e.flagi=CZAS_NS;
 log->dodaj(e);e.ostatni_czas=20;for(unsigned i=0;i<100000;++i)log->dodaj(e);
 log->pobierz(*out);assert(out->wersja==2&&out->liczba==1&&out->wpisy[0].wystapienia==100001);
 const auto& a=out->wpisy[0];assert(a.sekwencja==1&&a.ostatnia_sekwencja==100001&&a.pierwszy_czas==10&&a.ostatni_czas==20);
 assert(!out->nadpisane&&!out->utracone_wystapienia&&!out->odrzucone);
 auto inne=[&](auto zmien){auto x=e;zmien(x);log->dodaj(x);};
 inne([](auto&x){++x.generacja;});inne([](auto&x){++x.domena;});inne([](auto&x){++x.pid;});
 inne([](auto&x){++x.bws;});inne([](auto&x){++x.kategoria;});inne([](auto&x){++x.decyzja;});
 inne([](auto&x){++x.powod;});inne([](auto&x){++x.rewizja;});inne([](auto&x){++x.pid_celu;});
 inne([](auto&x){++x.generacja_celu;});inne([](auto&x){++x.domena_celu;});inne([](auto&x){++x.flagi;});
 log->pobierz(*out);assert(out->liczba==13); // Żadne z tych zdarzeń nie jest równoważne.
 ZdarzenieV2 policy=e;policy.bws=115;policy.kategoria=ZMIANA_POLITYKI;policy.decyzja=SUKCES;policy.pid_celu=5;policy.generacja_celu=51;policy.domena_celu=9;
 log->dodaj(policy);
 for(unsigned i=0;i<2000;++i){e.generacja=1000+i;log->dodaj(e);}
 log->pobierz(*out);assert(out->liczba==449&&out->nadpisane==2013-448); // 13 początkowych zwykłych + 2000 nowych.
 bool found=false;uint64_t poprzednia=0;for(unsigned i=0;i<out->liczba;++i){auto& x=out->wpisy[i];assert(x.sekwencja>poprzednia);poprzednia=x.sekwencja;if(x.bws==115){assert(x.pid_celu==5&&x.generacja_celu==51);found=true;}}
 assert(found&&out->utracone_wystapienia==out->nadpisane+100000);
 for(unsigned i=0;i<100;++i){policy.rewizja=i+1;log->dodaj(policy);}
 log->pobierz(*out);assert(out->liczba==512);unsigned count=0;for(unsigned i=0;i<out->liczba;++i)count+=out->wpisy[i].bws==115;assert(count==64);
 Migawka v1{};log->pobierz(v1);assert(v1.wersja==1&&v1.liczba==64&&sizeof v1==2064);
 assert(v1.wpisy[63].sekwencja==out->ostatnia_sekwencja&&v1.nadpisane==out->ostatnia_sekwencja-64);
 auto before=out->nadpisane;
 for(unsigned i=0;i<1000;++i){auto attack=policy;attack.pzb=4;attack.kategoria=ZARZADZANIE_ODMOWA;attack.decyzja=ODMOWA;attack.generacja=10000+i;log->dodaj(attack);}
 log->pobierz(*out);count=0;for(unsigned i=0;i<out->liczba;++i)count+=out->wpisy[i].kategoria==ZMIANA_POLITYKI;assert(count==64&&out->nadpisane>before);
 auto attack=policy;attack.pzb=3;attack.kategoria=ZARZADZANIE_ODMOWA;attack.decyzja=ODMOWA;attack.generacja=99999;
 for(unsigned i=0;i<1000;++i)log->dodaj(attack);
 log->pobierz(*out);count=0;bool aggregate=false;
 for(unsigned i=0;i<out->liczba;++i){const auto& x=out->wpisy[i];count+=x.kategoria==ZMIANA_POLITYKI;if(x.generacja==99999)aggregate=x.wystapienia==1000;}
 assert(count==64&&aggregate);
 std::printf("PASS: v2 aggregation, all identity keys, flood isolation, overwrite occurrences, v1 ABI; logger=%zu snapshot=%zu B\n",sizeof(Dziennik),sizeof(MigawkaV2));
}
