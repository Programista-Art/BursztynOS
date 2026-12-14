#define BURSZTYN_ROZLICZANIE_IO_HOST 1
#include "../jadro/bws/rozliczanie_io.h"
inline void rozliczanie_io_pliku(int pid,RozliczanieIo::Rodzaj r,uint64_t n){RozliczanieIo::dodaj(RozliczanieIo::g_tabela,pid,1,1,r,n);}
#define BURSZTYN_PZB_ZEGAR 1
#include "pzb_fs_harness.h"
#include <cassert>
#include <memory>
int aktualny_pid=1;
static uint64_t zegar=1;
bool hpet_dostepny(){return true;}
uint64_t czas_monotoniczny_ns(){return zegar;}
static bool verified=true,busy_policy=false;static int focused=1;static void (*w_cleanup)()=nullptr;
extern "C" bool loader_tarcza_zweryfikowana(uint32_t pid,uint64_t g){return verified&&pid==1&&g==1;}
extern "C" int bws_gui_aktywny_pid(){return focused;}
bool siec_operacja_trwa(){return busy_policy;}
extern "C" bool bws_socket_cofnij(uint32_t,uint64_t){if(w_cleanup){auto f=w_cleanup;w_cleanup=nullptr;f();}return true;}
int main(){
 using namespace PzbPolityka;
 auto& manager=tablica_procesow[1];manager.pid=1;manager.poziom_zaufania=3;manager.uprawnienia=PRAWO_INSPEKCJA_BEZPIECZENSTWA|PRAWO_ZARZADZANIE_POLITYKA|PRAWO_GUI;manager.stan=PROCES_GOTOWY;
 auto& target=tablica_procesow[2];target.pid=2;target.poziom_zaufania=4;target.uprawnienia=PRAWO_SIEC|PRAWO_GUI;target.stan=PROCES_GOTOWY;
 assert(PzbDomeny::tabela.dodaj({1,1},{0,0},manager.uprawnienia,true,false));
 assert(PzbDomeny::tabela.dodaj({2,1},{0,0},target.uprawnienia,true,true));auto id=PzbDomeny::tabela.proces({2,1})->domena;
 Zadanie z{1,PRZYGOTUJ,2,0,1,id,PzbDomeny::tabela.domena(id)->rewizja,PRAWO_SIEC,0};
 auto call=[&](){g_ostatni_bws=115;return tarcza_zmien(manager,(uint64_t)&z,sizeof z,1,0);};
 manager.uprawnienia &=~PRAWO_ZARZADZANIE_POLITYKA;assert(call()==BRAK_UPRAWNIEN);
 manager.uprawnienia |=PRAWO_ZARZADZANIE_POLITYKA;verified=false;assert(call()==BRAK_UPRAWNIEN);verified=true;
 assert(tarcza_zmien(manager,0,sizeof z,1,0)==ZLY_BUFOR);
 assert(tarcza_zmien(manager,(uint64_t)&z,sizeof z-1,1,0)==ZLY_BUFOR);
 assert(tarcza_zmien(manager,(uint64_t)&z,UINT64_MAX,1,0)==ZLY_BUFOR);
 assert(tarcza_zmien(manager,(uint64_t)&z,sizeof z,2,0)==ZLA_WERSJA);
 ++z.generacja;assert(call()==NIEAKTUALNE);--z.generacja;
 ++z.domena;assert(call()==BRAK_CELU);--z.domena;
 ++z.rewizja;assert(call()==NIEAKTUALNE);--z.rewizja;
 z.ograniczenia=PRAWO_SYSTEM_CONFIG;assert(call()==NIEOBSLUGIWANE);z.ograniczenia=PRAWO_SIEC;
 assert(call()==BRAK_INTERAKCJI);
 bws_zdarzenie e{};auto wejscie=[&](){e.timestamp=++zegar;tarcza_wejscie(manager,e);};e.typ=BWS_ZDARZENIE_IPC_READY;wejscie();assert(call()==BRAK_INTERAKCJI);
 e.typ=BWS_ZDARZENIE_MYSZ_UP;wejscie();auto token=call();assert(token>=PIERWSZE_POTWIERDZENIE);
 z.operacja=ZATWIERDZ;z.potwierdzenie=token;
 // Ten sam porządek co w grafice: router widzi fizyczne make/break,
 // lecz filtr wybudzenia nie przekazuje zdarzeń do bramki operatora.
 Bezczynnosc::wygaszony=true;
 auto wake_key=[&](bool down){
   bool nowa=PzbWejscie::router.klawisz(28,down);
   bool tlum=Bezczynnosc::klawisz_wybudzenia(28,down);
   if(!tlum){e.typ=BWS_ZDARZENIE_KLAWISZ_FIZYCZNY;e.x=down;e.dx=nowa;wejscie();}
   return tlum;
 };
 assert(wake_key(true));Bezczynnosc::wygaszony=false;assert(wake_key(false));
 assert(!Bezczynnosc::liczba_klawiszy_fizycznych && !Bezczynnosc::liczba_klawiszy_wybudzenia);
 Bezczynnosc::wygaszony=true;assert(Bezczynnosc::mysz_wybudzenia(1));
 Bezczynnosc::wygaszony=false;assert(Bezczynnosc::mysz_wybudzenia(0));
 assert(!Bezczynnosc::przyciski_fizyczne && !Bezczynnosc::przyciski_wybudzenia);
 assert(call()==BRAK_INTERAKCJI); // wybudzenie nie jest nową autoryzacją
 e.typ=BWS_ZDARZENIE_MYSZ_UP;
 z.operacja=PRZYGOTUJ;z.potwierdzenie=0;wejscie();token=call();assert(token>=PIERWSZE_POTWIERDZENIE);
 z.operacja=ZATWIERDZ;z.potwierdzenie=token;wejscie();busy_policy=true;assert(call()==ZAJETY);assert(target.uprawnienia&PRAWO_SIEC);busy_policy=false;
 z.operacja=PRZYGOTUJ;z.potwierdzenie=0;wejscie();token=call();
 z.operacja=ZATWIERDZ;z.potwierdzenie=token;wejscie();assert(call()==OK);assert(!(target.uprawnienia&PRAWO_SIEC));assert(call()==NIEAKTUALNE);
 z.rewizja=PzbDomeny::tabela.domena(id)->rewizja;z.ograniczenia=0;z.operacja=PRZYGOTUJ_DOMYSLNE;z.potwierdzenie=0;wejscie();token=call();assert(token>=PIERWSZE_POTWIERDZENIE);
 z.operacja=ZATWIERDZ;z.potwierdzenie=token;wejscie();assert(call()==OK);assert(target.uprawnienia==PRAWO_SIEC+PRAWO_GUI);
 // Zmiana czlonkostwa po przygotowaniu musi odrzucic potwierdzenie.
 z.rewizja=PzbDomeny::tabela.domena(id)->rewizja;z.operacja=PRZYGOTUJ;z.ograniczenia=4;z.potwierdzenie=0;wejscie();token=call();assert(token>=PIERWSZE_POTWIERDZENIE);
 assert(PzbDomeny::tabela.dodaj({3,1},{2,1},PRAWO_SIEC,false,true));
 z.operacja=ZATWIERDZ;z.potwierdzenie=token;wejscie();assert(call()==NIEAKTUALNE);assert(target.uprawnienia&PRAWO_SIEC);
 // Takze autoryzowany operator nie moze dowolnie zmieniac poziomu, bazy i innych bitow.
 z.rewizja=PzbDomeny::tabela.domena(id)->rewizja;z.operacja=PRZYGOTUJ;z.ograniczenia=UINT64_MAX;z.potwierdzenie=0;assert(call()==NIEOBSLUGIWANE);
 z.pid=1;z.domena=PzbDomeny::tabela.proces({1,1})->domena;z.rewizja=PzbDomeny::tabela.domena(z.domena)->rewizja;z.operacja=PRZYGOTUJ;z.potwierdzenie=0;assert(call()==CHRONIONY);
 // Nowy fizyczny make, tekst i repeat: tylko pierwszy może zasilić bramkę.
 z.pid=2;z.domena=id;z.rewizja=PzbDomeny::tabela.domena(id)->rewizja;z.ograniczenia=PRAWO_SIEC;z.operacja=PRZYGOTUJ;z.potwierdzenie=0;
 e.typ=BWS_ZDARZENIE_MYSZ_UP;wejscie();token=call();assert(token>=PIERWSZE_POTWIERDZENIE);bramka_operatora.anuluj({1,1});
 e.typ=BWS_ZDARZENIE_KLAWISZ;wejscie();assert(call()==BRAK_INTERAKCJI);
 e.typ=BWS_ZDARZENIE_KLAWISZ_FIZYCZNY;e.x=1;e.dx=0;wejscie();assert(call()==BRAK_INTERAKCJI);
 e.dx=1;wejscie();token=call();assert(token>=PIERWSZE_POTWIERDZENIE);
 PzbWejscie::router.zmiana_fokusu(++zegar);PzbWejscie::router.zmiana_fokusu(++zegar);
 z.operacja=ZATWIERDZ;z.potwierdzenie=token;wejscie();assert(call()==ZLE_POTWIERDZENIE);
 z.operacja=PRZYGOTUJ;z.potwierdzenie=0;wejscie();token=call();assert(token>=PIERWSZE_POTWIERDZENIE);
 z.operacja=ZATWIERDZ;z.potwierdzenie=token;wejscie();
 w_cleanup=[](){assert(!proces_ma_prawo(tablica_procesow[2],PRAWO_SIEC));assert(!proces_ma_prawo(tablica_procesow[2],PRAWO_PLIKI_CZYTAJ));PzbWejscie::router.zmiana_fokusu(++zegar);g_ostatni_bws=60;};
 assert(call()==AUTORYZACJA_PO_COFNIECIU);assert(target.uprawnienia&PRAWO_SIEC);assert(!PzbDomeny::tabela.blokada({2,1}));
 assert(call()==ZLE_POTWIERDZENIE); // token został zużyty również przy przerwanym cleanup
 auto events=std::make_unique<Tarcza::MigawkaV2>();Tarcza::dziennik.pobierz(*events);bool saw=false;
 for(uint32_t i=0;i<events->liczba;++i){auto& a=events->wpisy[i];if(a.powod==AUTORYZACJA_PO_COFNIECIU){assert(a.pid==1&&a.pid_celu==2&&a.generacja_celu==1&&a.domena_celu==id&&a.bws==115);saw=true;}}
 assert(saw);
 puts("PASS: rzeczywisty handler BWS 115, autoryzacja, inspekcja bez mutacji, tozsamosc, wersje, zakresy, stale cele, interakcja, busy, cofniecie i przywrocenie");
 return 0;
}
