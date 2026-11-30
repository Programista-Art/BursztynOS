#include "bursztyn_ui_host_fixture.h"
#include "bws_api.h"
#include "../programy/tarcza/okno.h"
#include <cassert>
int main(){
    using namespace TarczaUI;
    MenedzerZadan::Model m;
    BwsProcesyNaglowek n{};n.wersja=2;n.rozmiar_naglowka=sizeof n;n.rozmiar_wpisu=sizeof(BwsProcesInfoV2);n.liczba_wpisow=n.liczba_procesow=1;
    BwsProcesInfoV2 w{};w.pid=7;w.generacja=100;w.stan=1;w.poziom_pzb=4;w.uprawnienia=PRAWO_SIEC;
    strcpy(w.sciezka,"/test.bur");assert(m.zastosuj(n,&w));m.wybierz_indeks(0);
    Dane p(m,1);char buf[256];assert(p.liczba_wierszy()==12);
    assert(!strcmp(p.pobierz_komorke(2,1,buf,sizeof buf),"Przyznane przez jądro"));
    assert(!strcmp(p.pobierz_komorke(0,1,buf,sizeof buf),"Brak prawa"));
    Tarcza::Migawka z{};z.liczba=3;z.wpisy[0]={1,100,7,4,79,1};z.wpisy[1]={2,101,7,4,112,2};z.wpisy[2]={3,100,8,4,79,1};
    Dane e(m,3);e.zdarzenia=&z;assert(e.liczba_wierszy()==3);
    e.tylko_wybrany=true;assert(e.liczba_wierszy()==1&&e.zdarzenie(0)->sekwencja==1);
    e.kategoria=2;assert(e.liczba_wierszy()==0);
    w.generacja=101;assert(m.zastosuj(n,&w));assert(!m.wybrany());assert(p.liczba_wierszy()==0);
    assert(e.liczba_wierszy()==0);m.wybierz_indeks(0);assert(e.liczba_wierszy()==1&&e.zdarzenie(0)->sekwencja==2);
    for(int i=0;i<5;++i){auto* o=new OknoTarczy;o->init();o->ustaw_rozmiar(640+i*50,420+i*30);o->odswiez();delete o;}
    puts("PASS: prawa, filtry kategorii i PID/generacji, PID reuse, cykl zycia GUI");
}
