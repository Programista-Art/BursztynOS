#include "bursztyn_ui_host_fixture.h"
#include "bws_api.h"
#include "../programy/tarcza/okno.h"
#include <cassert>
#include <memory>
int main(){
    using namespace TarczaUI;
    MenedzerZadan::Model m;
    BwsProcesyNaglowek n{};n.wersja=2;n.rozmiar_naglowka=sizeof n;n.rozmiar_wpisu=sizeof(BwsProcesInfoV2);n.liczba_wpisow=n.liczba_procesow=1;
    BwsProcesInfoV2 w{};w.pid=7;w.generacja=100;w.stan=1;w.poziom_pzb=4;w.uprawnienia=PRAWO_SIEC;
    strcpy(w.sciezka,"/test.bur");assert(m.zastosuj(n,&w));m.wybierz_indeks(0);
    Dane p(m,1);char buf[256];assert(p.liczba_wierszy()==13);assert(TarczaUI::prawa[12].bit==PRAWO_ZARZADZANIE_POLITYKA);
    assert(!strcmp(p.pobierz_komorke(2,1,buf,sizeof buf),"Przyznane przez jądro"));
    assert(!strcmp(p.pobierz_komorke(0,1,buf,sizeof buf),"Brak prawa"));
    Dane details(m,2);TozsamoscObrazu::Inspekcja identity{1,sizeof identity,7,0,100,{}};
    details.tozsamosc=&identity;auto& image=identity.obraz;image.stan=TozsamoscObrazu::USTALONA;image.algorytm=TozsamoscObrazu::SHA256;
    image.rozmiar=4097;image.format_bur=2;image.sha256[0]=0xab;image.sha256[31]=0xef;
    assert(details.liczba_wierszy()==20);
    assert(strlen(details.pobierz_komorke(11,1,buf,sizeof buf))==64&&buf[0]=='a'&&buf[63]=='f');
    assert(!strcmp(details.pobierz_komorke(12,1,buf,sizeof buf),"4097 B"));
    assert(!strcmp(details.pobierz_komorke(13,1,buf,sizeof buf),"BUR v2"));
    image.podpis=TozsamoscObrazu::RELEASE_POPRAWNY;
    assert(strstr(details.pobierz_komorke(15,1,buf,sizeof buf),"Poprawny podpis release"));
    assert(strstr(details.pobierz_komorke(17,1,buf,sizeof buf),"Brak odrębnie"));
    assert(!strcmp(details.pobierz_komorke(18,1,buf,sizeof buf),"Brak uwierzytelnionego ProductId"));
    assert(!strcmp(details.pobierz_komorke(19,1,buf,sizeof buf),"Brak uwierzytelnionego PublisherId"));
    image.stan=TozsamoscObrazu::BLAD_SKROTU;assert(!strcmp(details.pobierz_komorke(11,1,buf,sizeof buf),"SHA-256 niedostępne"));
    image.stan=TozsamoscObrazu::USTALONA;++identity.generacja;
    assert(strstr(details.pobierz_komorke(11,1,buf,sizeof buf),"Niedostępne"));--identity.generacja;
    Tarcza::Migawka z{};z.liczba=3;z.wpisy[0]={1,100,7,4,79,1};z.wpisy[1]={2,101,7,4,112,2};z.wpisy[2]={3,100,8,4,79,1};
    Dane e(m,3);e.zdarzenia=&z;assert(e.liczba_wierszy()==3);
    e.tylko_wybrany=true;assert(e.liczba_wierszy()==1&&e.zdarzenie(0)->sekwencja==1);
    e.kategoria=2;assert(e.liczba_wierszy()==0);
    w.generacja=101;assert(m.zastosuj(n,&w));assert(!m.wybrany());assert(p.liczba_wierszy()==0);
    assert(e.liczba_wierszy()==0);m.wybierz_indeks(0);assert(e.liczba_wierszy()==1&&e.zdarzenie(0)->sekwencja==2);
    auto v2=std::make_unique<Tarcza::MigawkaV2>();v2->wersja=2;v2->liczba=3;
    auto& a=v2->wpisy[0];a.pid=1;a.generacja=1;a.domena=10;a.pid_celu=7;a.generacja_celu=101;a.domena_celu=20;a.flagi=Tarcza::CEL_ZWERYFIKOWANY;a.kategoria=Tarcza::ZMIANA_POLITYKI;a.decyzja=Tarcza::SUKCES;a.bws=115;a.powod=1;a.wystapienia=9;
    v2->wpisy[1]=a;v2->wpisy[1].generacja_celu=100;v2->wpisy[1].domena_celu=21;
    v2->wpisy[2]=a;v2->wpisy[2].decyzja=Tarcza::ZAJETE;v2->wpisy[2].kategoria=Tarcza::ZASOB_ZAJETY;
    PzbPolityka::Migawka policy{};policy.liczba=1;policy.wpisy[0].pid=7;policy.wpisy[0].generacja=101;policy.wpisy[0].domena=20;
    e.zdarzenia2=v2.get();e.polityki=&policy;e.kategoria=0;assert(e.liczba_wierszy()==2);
    e.tylko_wybrany=false;e.tylko_domena=true;assert(e.liczba_wierszy()==2);e.wynik=Tarcza::SUKCES;assert(e.liczba_wierszy()==1);
    assert(!strcmp(e.pobierz_komorke(0,4,buf,sizeof buf),"9"));assert(!strcmp(e.pobierz_komorke(0,0,buf,sizeof buf),"Zmiana polityki"));
    e.wynik=Tarcza::ZAJETE;assert(e.liczba_wierszy()==1&&!strcmp(e.pobierz_komorke(0,0,buf,sizeof buf),"Zasób zajęty"));
    for(int i=0;i<5;++i){auto* o=new OknoTarczy;o->init();o->ustaw_rozmiar(640+i*50,420+i*30);o->odswiez();delete o;}
    puts("PASS: prawa, filtry kategorii i PID/generacji, PID reuse, cykl zycia GUI");
}
