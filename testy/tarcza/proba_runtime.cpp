// Zwykla aplikacja BUR PZB 4. Tylko kontrolowane obrazy testowe, bez dodatkowych praw.
#define BURSZTYN_UI_CZCIONKA_SYSTEMOWA 1
#include "jadro/gui/bursztyn_gui.h"
#include "bursztyn_ui/bursztyn_ui.h"
#include "jadro/bws/bws_api.h"
#include "jadro/bws/pzb_polityka_api.h"
#ifndef PROBA_ROLA
#define PROBA_ROLA 0
#endif
#ifndef PROBA_PORT
#define PROBA_PORT 19090
#endif
extern "C" {uint64_t proba_sukces=0,proba_odmowa=0,proba_stary_uchwyt=0,proba_potomek=0,proba_nieuprawniony=0,proba_odczyt_ok=0,proba_odczyt_odmowa=0,proba_zapis_ok=0,proba_zapis_odmowa=0;}
static uint64_t socket_=0,stary_=0,endpoint_=0,odbiorca_=0,zlecenie_=0,rodzic_=0;static bool tryb_zapisu=false,tryb_delegacji=false;
static void wiadomosc(uint64_t endpoint,uint32_t kod){BwsIpcWyslij d{1,0,0,uint64_t(&kod),sizeof kod,0};bws_wywolaj(69,endpoint,uint64_t(&d),0,0);}
static void start_delegacji(){
 if(!endpoint_)endpoint_=bws_wywolaj(68,0,0,0,0);
 char arg[80]="/zlecenie/";unsigned n=9;char digits[24];unsigned m=0;uint64_t v=endpoint_;
 do{digits[m++]=char('0'+v%10);v/=10;}while(v);while(m)arg[n++]=digits[--m];arg[n]=0;
 bws_wywolaj(10,uint64_t("/programy/husarz-worker.cebula/husarz-worker.bur"),uint64_t(arg),0,0);
}
static void delegacja_probe(){
 if(tryb_delegacji){
  if(!zlecenie_){BwsIpcOdbierzZlecenie r{};if(bws_wywolaj(114,endpoint_,uint64_t(&r),sizeof r,2)){zlecenie_=r.zlecenie;}}
  if(zlecenie_){char buf[16];if(bws_wywolaj(5,uint64_t("/programy/husarz-worker.cebula/husarz-worker.bur"),uint64_t(buf),sizeof buf,0))++proba_odczyt_ok;else ++proba_odczyt_odmowa;}
 }else if(endpoint_){BwsIpcOdbierz r{};if(bws_wywolaj(70,endpoint_,uint64_t(&r),0,0)){if(r.rozmiar==sizeof(uint64_t)){uint64_t e=0;__builtin_memcpy(&e,r.dane,sizeof e);odbiorca_=e;wiadomosc(e,1);}else if(r.rozmiar==sizeof(uint32_t)&&odbiorca_)wiadomosc(odbiorca_,1);}}
}
static void log(const char* s){bws_wywolaj(1,(uint64_t)s,0,0,0);}
static bool send(uint64_t s,const char* text,uint32_t n){BwsIoResult r{};return bws_wywolaj(81,s,(uint64_t)text,n,(uint64_t)&r)==1&&r.status==BWS_IO_OK&&r.bajty==n;}
static bool otworz(){
 const uint8_t ip[]={10,0,2,2};socket_=bws_wywolaj(79,1,0,0,0);
 if(!socket_)return false;
 if(bws_wywolaj(80,socket_,(uint64_t)ip,PROBA_PORT,0)!=1){bws_wywolaj(83,socket_,0,0,0);socket_=0;return false;}
 return true;
}
static void probe(void*){
 delegacja_probe();if(tryb_delegacji)return;
 char data[16]{};
 const char* self=PROBA_ROLA==3?"/programy/grajek.cebula/grajek.bur":"/programy/przegladarka.cebula/przegladarka.bur";
 if(bws_wywolaj(5,(uint64_t)self,(uint64_t)data,sizeof data,0))++proba_odczyt_ok;else if(!proba_odczyt_odmowa++)log("[TARCZA-E2E] ODCZYT_ODMOWA\n");
 if(tryb_zapisu||PROBA_ROLA==3){
  const char* path=PROBA_ROLA==3?"/uzytkownicy/domyslny/Ustawienia/grajek/tarcza-proba.txt":"/uzytkownicy/tarcza-proba.txt";
  bws_wywolaj(2,(uint64_t)path,0,0,0);
  if(bws_wywolaj(3,(uint64_t)path,(uint64_t)"syntetyczne",11,0)){if(!proba_zapis_ok++)log("[TARCZA-E2E] ZAPIS_PRZED_OK\n");}
  else if(!proba_zapis_odmowa++)log("[TARCZA-E2E] ZAPIS_ODMOWA\n");return;
 }
 if(!socket_&&!otworz()){if(!proba_odmowa++)log("[TARCZA-E2E] SIEC_ODMOWA\n");return;}
 if(stary_){if(!send(stary_,"stary\n",6)){proba_stary_uchwyt=1;log("[TARCZA-E2E] STARY_UCHWYT_NIE_ODZYL\n");}stary_=0;}
 if(send(socket_,PROBA_ROLA==2?"odzysk\n":proba_odmowa?"po\n":"przed\n",PROBA_ROLA==2?7:proba_odmowa?3:6)){
  if(!proba_sukces++)log("[TARCZA-E2E] SIEC_PRZED_OK\n");
  if(proba_odmowa)log("[TARCZA-E2E] SIEC_PO_PRZYWROCENIU_OK\n");
#if PROBA_ROLA==2
  bws_wywolaj(83,socket_,0,0,0);log("[TARCZA-E2E] NIEZALEZNY_ODZYSK_OK\n");bws_zakoncz_proces();
#endif
 }else{stary_=socket_;socket_=0;if(!proba_odmowa++)log("[TARCZA-E2E] AKTYWNE_TCP_ODMOWA\n");}
}
extern "C" __attribute__((noreturn)) void _start(){
 PzbPolityka::Zadanie z{};proba_nieuprawniony=bws_wywolaj(115,(uint64_t)&z,sizeof z,1,0)==PzbPolityka::BRAK_UPRAWNIEN;
 if(bws_wywolaj(BWS_TOZSAMOSC_OBRAZU,0,96,1,0)!=2){log("[TARCZA-E2E] FAIL_117_UPRAWNIENIE\n");bws_zakoncz_proces();}
 if(!proba_nieuprawniony){log("[TARCZA-E2E] FAIL_UPRAWNIENIE\n");bws_zakoncz_proces();}
#if PROBA_ROLA==2
 char argument[64]{};bws_wywolaj(45,(uint64_t)argument,sizeof argument,0,0);
 tryb_delegacji=argument[1]=='z'&&argument[2]=='l';
 tryb_zapisu=argument[1]=='z'&&!tryb_delegacji;
 if(tryb_delegacji){uint64_t rodzic=0;for(unsigned i=9;argument[i]>='0'&&argument[i]<='9';++i)rodzic=rodzic*10+argument[i]-'0';
  rodzic_=rodzic;endpoint_=bws_wywolaj(68,0,0,0,0);BwsIpcWyslij d{1,0,0,uint64_t(&endpoint_),sizeof endpoint_,0};bws_wywolaj(69,rodzic,uint64_t(&d),0,0);
 }
 if(argument[1]=='p'){
  bool deny=!bws_wywolaj(79,1,0,0,0);log(deny?"[TARCZA-E2E] POTOMEK_MANIFEST_ODMOWA\n":"[TARCZA-E2E] FAIL_POTOMEK\n");bws_zakoncz_proces();
 }
#endif
 BursztynUI::AplikacjaGUI app;
 BursztynUI::Okno okno(tryb_delegacji?"Próba kontekstu zlecenia":PROBA_ROLA==3?"Próba własnych ustawień":PROBA_ROLA==1?"Niezależna próba":tryb_zapisu?"Próba zapisu":PROBA_ROLA==2?"Odzyskanie zasobu":"Próba sieci Tarczy",520,260);
 auto& panel=okno.dodaj<BursztynUI::Panel>(BursztynUI::Orientacja::Pionowa);
 panel.dodaj<BursztynUI::Etykieta>("Kontrolowane połączenie localhost. Bez danych użytkownika.");
#if PROBA_ROLA==1
 panel.dodaj<BursztynUI::Etykieta>("Niezależna domena. Uruchamia odbiorcę zasobu TCP.");
 bws_wywolaj(10,(uint64_t)"/programy/husarz-worker.cebula/husarz-worker.bur",(uint64_t)"/odzysk",0,0);
 panel.dodaj<BursztynUI::Przycisk>("Uruchom próbę zapisu").przy_kliknieciu([](BursztynUI::Przycisk*,void*){bws_wywolaj(10,(uint64_t)"/programy/husarz-worker.cebula/husarz-worker.bur",(uint64_t)"/zapis",0,0);});
#else
 auto& btn=panel.dodaj<BursztynUI::Przycisk>("Sprawdź potomka z manifestem sieci");
 btn.przy_kliknieciu([](BursztynUI::Przycisk*,void*){proba_potomek=bws_wywolaj(10,(uint64_t)"/programy/husarz-worker.cebula/husarz-worker.bur",(uint64_t)"/potomek",0,0);});
 if(tryb_delegacji){panel.dodaj<BursztynUI::Przycisk>("Zakończ stare zlecenie i odbierz nowe").przy_kliknieciu([](BursztynUI::Przycisk*,void*){
  bws_wywolaj(116,zlecenie_,1,0,0);zlecenie_=0;wiadomosc(rodzic_,2);
 });}
 else if(PROBA_ROLA==0)panel.dodaj<BursztynUI::Przycisk>("Uruchom próbę kontekstu zlecenia").przy_kliknieciu([](BursztynUI::Przycisk*,void*){start_delegacji();});
 app.ustaw_zadanie_okresowe(250,probe,nullptr);
#endif
#if PROBA_ROLA==3
 bws_wywolaj(46,(uint64_t)"/uzytkownicy/domyslny/Ustawienia/grajek",0,0,0);
#endif
 (void)app.uruchom(okno);if(socket_)bws_wywolaj(83,socket_,0,0,0);bws_zakoncz_proces();
}
