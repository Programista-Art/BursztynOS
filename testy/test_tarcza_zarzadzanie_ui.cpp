#include "bursztyn_ui_host_fixture.h"
#include "../bursztyn_ui/bursztyn_ui.h"
#include "bws_api.h"
#define private public
#include "../programy/tarcza/okno.h"
#undef private
#include <cassert>
static uint64_t maska=0,rewizja=1;static unsigned zapytania=0;static uint64_t commit_wynik=1;static uint64_t ostatnie_opcje=99;
static uint64_t mock(uint64_t nr,uint64_t a,uint64_t,uint64_t,uint64_t opcje){
 using namespace PzbPolityka;
 if(nr==BWS_PROCESY_MIGAWKA){ostatnie_opcje=opcje;
  struct Buf {BwsProcesyNaglowek n;BwsProcesInfoV2 w[16];};auto& b=*(Buf*)a;b={};
  b.n.wersja=2;b.n.rozmiar_naglowka=sizeof b.n;b.n.rozmiar_wpisu=sizeof b.w[0];b.n.liczba_wpisow=b.n.liczba_procesow=1;
  b.w[0].pid=7;b.w[0].generacja=10;b.w[0].stan=1;b.w[0].poziom_pzb=4;b.w[0].uprawnienia=(PRAWO_GUI|PRAWO_SIEC)&~maska;strcpy(b.w[0].sciezka,"/proba.bur");return 1;
 }
 if(nr==BWS_TARCZA_ZDARZENIA){auto& m=*(Tarcza::Migawka*)a;m={};m.wersja=1;return 1;}
 if(nr==BWS_PZB_POLITYKA_MIGAWKA){auto& m=*(MigawkaV2*)a;m={};m.wersja=2;m.liczba=1;m.zarzadzanie_dostepne=1;m.pojemnosc_domen=16;m.obslugiwane=OBSLUGIWANE;
  auto& w=m.wpisy[0];w.p={7,1,10,20,PRAWO_GUI|PRAWO_SIEC,0,0,maska,(PRAWO_GUI|PRAWO_SIEC)&~maska};w.rewizja=rewizja;w.flagi=ZARZADZALNA;++zapytania;return 1;}
 if(nr==BWS_PZB_ZARZADZANIE){const auto& z=*(const Zadanie*)a;
  if(z.operacja==PRZYGOTUJ||z.operacja==PRZYGOTUJ_DOMYSLNE)return 1024;
  if(z.operacja==ANULUJ)return OK;
  if(z.rewizja!=rewizja)return NIEAKTUALNE;
  if(commit_wynik!=OK)return commit_wynik;
  maska=z.ograniczenia;++rewizja;return OK;
 }
 return 0;
}
int main(){
 using namespace TarczaUI;g_test_bws_hook=mock;
 for(int i=0;i<20;++i){auto* o=new OknoTarczy;o->init();o->ustaw_rozmiar(1000,620);o->model.wybierz_indeks(0);o->odrysuj();
  assert(ostatnie_opcje==BWS_PROCESY_BEZ_POMIARU_PAMIECI);o->przeglad->ustaw_aktywna_karte(4);assert(ostatnie_opcje==0);o->przeglad->ustaw_aktywna_karte(2);
  o->siec->ustaw_zaznaczone(true);o->przygotuj(false);assert(!maska&&o->polityki.wpisy[0].domenowe==0);
  o->dialog.zamknij_z_wynikiem(BursztynUI::WynikDialogu::Anuluj);assert(!maska);
  o->siec->ustaw_zaznaczone(true);o->przygotuj(false);unsigned przed=zapytania;o->dialog.zamknij_z_wynikiem(BursztynUI::WynikDialogu::OK);
  assert(maska==PRAWO_SIEC&&zapytania>przed&&!(o->model.wybrany()->uprawnienia&PRAWO_SIEC));
  o->przygotuj(true);assert(maska==PRAWO_SIEC);++rewizja;o->dialog.zamknij_z_wynikiem(BursztynUI::WynikDialogu::OK);assert(maska==PRAWO_SIEC);
  o->przygotuj(true);commit_wynik=PzbPolityka::ZAJETY;o->dialog.zamknij_z_wynikiem(BursztynUI::WynikDialogu::OK);assert(maska==PRAWO_SIEC);commit_wynik=1;
  o->przygotuj(true);o->dialog.zamknij_z_wynikiem(BursztynUI::WynikDialogu::OK);assert(!maska&&o->model.wybrany()->uprawnienia==(PRAWO_GUI|PRAWO_SIEC));
  // Informacja o blokerze musi mieścić się w 256-bajtowej etykiecie, także dla długiego ID.
  o->polityki3.v2.wersja=3;o->polityki3.v2.liczba=1;o->polityki3.v2.wpisy[0].p.domena=20;
  o->polityki3.blokady[0]={20,UINT64_MAX,PzbPolityka::OBSLUGIWANE,16,1};o->wynik_mutacji(PzbPolityka::ZAJETY);
  assert(strstr(o->informacja->tekst(),"18446744073709551615")&&strstr(o->informacja->tekst(),"decyzja operatora")&&strstr(o->informacja->tekst(),"nie kończy procesów."));
  // Zamkniecie okna z otwartym potwierdzeniem nie moze zastosowac maski ani pozostawic popupu.
  o->siec->ustaw_zaznaczone(true);o->przygotuj(false);delete o;assert(!maska);
 }
 puts("PASS: GUI nie stosuje optymistycznej polityki, anulowanie, stale potwierdzenie, busy, pobranie stanu, przywracanie i 20 cykli modalnych");
}
