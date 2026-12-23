// Rzeczywisty kod wlasnosci i cleanup BWS; sam transport jest deterministycznym mockiem.
#include "../jadro/bws/bws_nowoczesne.cpp"
#include <cassert>
#include <cstdio>
int aktualny_pid=3;
proces_t tablica_procesow[MAKS_PROCESOW]{};
static uint64_t gen[MAKS_PROCESOW]{};
extern "C" uint64_t scheduler_generacja_procesu(int pid){return pid>0&&pid<int(MAKS_PROCESOW)?gen[pid]:0;}
static bool busy=false;static unsigned closed=0;
bool siec_operacja_trwa(){return busy;}
bool siec_operacja_rozpocznij(){if(busy)return false;busy=true;return true;}
void siec_operacja_zakoncz(){busy=false;}
extern "C" bool tcp_gniazdo_otwarte(){return false;}
extern "C" void tcp_gniazdo_zamknij(){assert(!socket_stan.aktywny || !busy);++closed;}
#include <cstdlib>
#include <cstring>
volatile bool ekran_zajety=false;
void* kmalloc(size_t n){return std::malloc(n);}
void kfree(void* p){std::free(p);}
void ZwolnijRamke(void*){assert(false&&"fixture nie tworzy SHM");}
// Integracja BRB: SHM zwalnia ramki przez PMM z jawnym wynikiem; fixture nadal nie tworzy SHM.
WynikZwolnieniaRamki PmmZwolnijRamke(uint64_t){assert(false&&"fixture nie tworzy SHM");return WynikZwolnieniaRamki::ZWOLNIONA;}
bool skopiuj_z_przestrzeni_uzytkownika(void* d,const void* p,size_t n){if(!p)return false;std::memcpy(d,p,n);return true;}
bool hpet_dostepny(){return false;}
uint64_t czas_monotoniczny_ns(){return 1;}
static uint64_t tick=1;
uint64_t scheduler_pobierz_tick(){return tick;}
bool skopiuj_do_przestrzeni_uzytkownika(void* d,const void* p,size_t n){if(!d)return false;std::memcpy(d,p,n);return true;}
bool czy_bezpieczny_zakres_uzytkownika_do_zapisu(void* p,size_t){return p!=nullptr;}
bool scheduler_dodaj_zdarzenie(int,const bws_zdarzenie*){return true;}
static unsigned applied=0,denied=0,screen_calls=0,wrong_owner=0;
bool ekran_obsluz(const proces_t&,const EkranZadanie&,EkranOdpowiedz*){++screen_calls;return true;}
bool tapety_obsluz(const proces_t&,const TapetyZadanie&,TapetyOdpowiedz*){++applied;return true;}
bool tapety_obsluz_obraz(const proces_t&,const TapetyObrazZadanie&,TapetyOdpowiedz*){++applied;return true;}
void Tarcza::rejestruj(const proces_t&,uint32_t k){if(k==Tarcza::DELEGACJA)++denied;else{assert(k==Tarcza::WLASNOSC);++wrong_owner;}}
int main(){
    // Rezerwacje IPC nie moga zostac przydzielone jako zwykle kolejki.
    auto endpoint_tapety=ipc_create();assert(endpoint_tapety && endpoint_tapety!=TAPETY_IPC);assert(ipc_close(endpoint_tapety));
    endpoint_generacje[0]=uint32_t(BursztynUI::UslugaUi::ENDPOINT >> 32)-1;
    auto endpoint_ui=ipc_create();assert(endpoint_ui && endpoint_ui!=BursztynUI::UslugaUi::ENDPOINT);assert(ipc_close(endpoint_ui));
    endpoint_generacje[0]=uint32_t(SYSTEM_IPC >> 32)-1;
    auto endpoint_system=ipc_create();assert(endpoint_system && endpoint_system!=SYSTEM_IPC);assert(ipc_close(endpoint_system));
    gen[3]=30;proces_t p{};p.uprawnienia=PRAWO_SIEC;
    auto h=socket_create(p,1);assert(h);socket_stan.polaczony=true;
    assert(bws_socket_cofnij(3,29));assert(closed==0&&socket_stan.aktywny);
    gen[3]=31;assert(!socket_handle_ok(h));assert(bws_socket_cofnij(3,31));assert(closed==0);
    gen[3]=30;busy=true;assert(!bws_socket_cofnij(3,30));assert(socket_stan.aktywny);busy=false;
    assert(bws_socket_cofnij(3,30));assert(closed==1&&!socket_stan.aktywny);
    aktualny_pid=4;gen[4]=40;auto next=socket_create(p,1);assert(next&&next!=h);
    assert(bws_socket_cofnij(3,30));assert(closed==1&&socket_stan.aktywny);
    p.uprawnienia=0;assert(socket_close(p,next));assert(closed==1&&!socket_stan.aktywny);
    assert(wrong_owner>0);socket_generacja=UINT32_MAX;p.uprawnienia=PRAWO_SIEC;assert(!socket_create(p,1));
    p.pid=4;p.poziom_zaufania=4;p.uprawnienia=PRAWO_GUI|PRAWO_PLIKI_CZYTAJ;
    assert(PzbDomeny::tabela.dodaj({4,40},{0,0},p.uprawnienia,true,true));auto id=PzbDomeny::tabela.proces({4,40})->domena;
    uint64_t ep=ipc_create();assert(ep);TapetyZadanie req{};req.wersja=1;req.operacja=TAPETY_ZASTOSUJ;req.odpowiedz=ep;
    BwsIpcWyslij msg{1,0,0,reinterpret_cast<uint64_t>(&req),sizeof req,0};
    assert(ipc_tapety(p,reinterpret_cast<uint64_t>(&msg))==1&&applied==1);
    assert(PzbDomeny::tabela.ustaw_domeny({4,40},id,PRAWO_PLIKI_ZAPISZ));
    assert(ipc_tapety(p,reinterpret_cast<uint64_t>(&msg))==0&&applied==1&&denied==1);
    req.operacja=TAPETY_STAN;assert(ipc_tapety(p,reinterpret_cast<uint64_t>(&msg))==1&&applied==2);
    assert(PzbDomeny::tabela.ustaw_domeny({4,40},id,PRAWO_PLIKI_CZYTAJ));
    assert(ipc_tapety(p,reinterpret_cast<uint64_t>(&msg))==0&&applied==2&&denied==2);
    EkranZadanie display{};display.wersja=1;display.operacja=EKRAN_ZASTOSUJ;display.odpowiedz=ep;
    BwsIpcWyslij dm{1,0,0,reinterpret_cast<uint64_t>(&display),sizeof display,0};
    assert(PzbDomeny::tabela.ustaw_domeny({4,40},id,0));
    assert(ipc_ekran(p,reinterpret_cast<uint64_t>(&dm))==1&&screen_calls==1);
    assert(PzbDomeny::tabela.ustaw_domeny({4,40},id,PRAWO_PLIKI_ZAPISZ));
    assert(ipc_ekran(p,reinterpret_cast<uint64_t>(&dm))==0&&screen_calls==1);
    display.operacja=EKRAN_STAN;assert(ipc_ekran(p,reinterpret_cast<uint64_t>(&dm))==1&&screen_calls==2);
    assert(PzbDomeny::tabela.ustaw_domeny({4,40},id,PRAWO_PLIKI_CZYTAJ));
    display.operacja=EKRAN_TEST;assert(ipc_ekran(p,reinterpret_cast<uint64_t>(&dm))==0&&screen_calls==2);
    // Rzeczywista kolejka IPC, metadane nadane przez jadro i zakres BWS 114 v2.
    assert(PzbDomeny::tabela.ustaw_domeny({4,40},id,0));
    p.uprawnienia=PRAWO_SIEC|PRAWO_PLIKI_CZYTAJ|PRAWO_GUI;tablica_procesow[4]=p;tablica_procesow[4].stan=PROCES_GOTOWY;
    gen[5]=50;tablica_procesow[5]=p;tablica_procesow[5].pid=5;tablica_procesow[5].stan=PROCES_GOTOWY;
    assert(PzbDomeny::tabela.dodaj({5,50},{4,40},p.uprawnienia,false,true));
    aktualny_pid=5;auto endpoint=ipc_create();assert(endpoint);aktualny_pid=4;
    uint32_t dane=123;BwsIpcWyslij job{1,0,0,uint64_t(&dane),sizeof dane,0};
    assert(ipc_send(endpoint,uint64_t(&job))); // przed cofnieciem i przywroceniem
    assert(PzbDomeny::tabela.ustaw_domeny({4,40},id,PRAWO_SIEC));assert(PzbDomeny::tabela.ustaw_domeny({4,40},id,0));
    aktualny_pid=5;BwsIpcOdbierzZlecenie received{};
    assert(!ipc_receive(endpoint,0,2));assert(ipc_receive(endpoint,uint64_t(&received),2));
    assert(received.status==PzbDelegacja::STARA_EPOKA&&received.zlecenie);
    assert(!ma_prawo(tablica_procesow[5],PRAWO_SIEC));assert(!ma_prawo(tablica_procesow[5],PRAWO_PLIKI_CZYTAJ));
    const auto zasobnik_ograniczony=zasobnik_wywolujacy(tablica_procesow[5]);
    assert((zasobnik_ograniczony.prawa & (PRAWO_SIEC|PRAWO_PLIKI_CZYTAJ))==0);
    assert((zasobnik_ograniczony.prawa & PRAWO_GUI)!=0);
    assert(ma_prawo(tablica_procesow[5],PRAWO_GUI));
    assert(!PzbDelegacja::konteksty.zakoncz({4,40},received.zlecenie));
    assert(PzbDelegacja::konteksty.zakoncz({5,50},received.zlecenie));assert(!ma_prawo(tablica_procesow[5],PRAWO_SIEC));assert(!ma_prawo(tablica_procesow[5],PRAWO_PLIKI_CZYTAJ));
    aktualny_pid=4;assert(ipc_send(endpoint,uint64_t(&job)));aktualny_pid=5;
    assert(ipc_receive(endpoint,uint64_t(&received),2));assert(received.status==PzbDelegacja::DOZWOLONA);
    assert(ma_prawo(tablica_procesow[5],PRAWO_SIEC));assert(!ipc_receive(endpoint,uint64_t(&received),2));
    assert(PzbDomeny::tabela.ustaw_domeny({4,40},id,PRAWO_SIEC));assert(PzbDomeny::tabela.ustaw_domeny({4,40},id,0));
    assert(!ma_prawo(tablica_procesow[5],PRAWO_SIEC));
    assert(PzbDelegacja::konteksty.zakoncz({5,50},received.zlecenie));assert(!ma_prawo(tablica_procesow[5],PRAWO_SIEC));assert(!ma_prawo(tablica_procesow[5],PRAWO_PLIKI_CZYTAJ));
    aktualny_pid=4;assert(ipc_send(endpoint,uint64_t(&job)));aktualny_pid=5;
    assert(ipc_receive(endpoint,uint64_t(&received),2)&&received.status==1);
    gen[4]=41;assert(!ma_prawo(tablica_procesow[5],PRAWO_SIEC));gen[4]=40;
    assert(PzbDelegacja::konteksty.zakoncz({5,50},received.zlecenie));assert(!ma_prawo(tablica_procesow[5],PRAWO_SIEC));assert(!ma_prawo(tablica_procesow[5],PRAWO_PLIKI_CZYTAJ));
    // Nie można po completion wystawić sobie nowego autoryzowanego zlecenia.
    aktualny_pid=5;assert(ipc_send(endpoint,uint64_t(&job)));assert(ipc_receive(endpoint,uint64_t(&received),2));
    assert(received.status==PzbDelegacja::NIEOBSLUGIWANY&&!ma_prawo(tablica_procesow[5],PRAWO_SIEC));
    assert(ipc_finish(received.zlecenie,1,0,0));assert(!ma_prawo(tablica_procesow[5],PRAWO_SIEC));
    aktualny_pid=4;assert(ipc_send(endpoint,uint64_t(&job)));aktualny_pid=5;BwsIpcOdbierz legacy{};
    assert(ipc_receive(endpoint,uint64_t(&legacy),0));assert(!ma_prawo(tablica_procesow[5],PRAWO_SIEC));
    aktualny_pid=4;assert(ipc_send(endpoint,uint64_t(&job)));aktualny_pid=5;assert(ipc_receive(endpoint,uint64_t(&received),2));
    assert(received.status==1&&ma_prawo(tablica_procesow[5],PRAWO_SIEC));assert(ipc_finish(received.zlecenie,1,0,0));
    // 116 kończy wyłącznie swój aktywny kontekst. Rezerwacja legacy nie jest tokenem zakresu.
    aktualny_pid=4;assert(PzbDomeny::tabela.dodaj({6,60},{0,0},PRAWO_SIEC,true,true));gen[6]=60;
    assert(PzbDomeny::tabela.zarejestruj_delegacje({4,40},{6,60},PRAWO_SIEC));auto* retained=PzbDomeny::tabela.blokujaca(id);assert(retained);auto reservation=retained->id;
    assert(!ipc_finish(reservation,1,0,0));
    assert(PzbDomeny::tabela.ma_delegacje(id,PRAWO_SIEC));
    aktualny_pid=5;assert(!ipc_finish(received.zlecenie,1,0,0));
    assert(PzbDomeny::tabela.ma_delegacje(id,PRAWO_SIEC));assert(ipc_close(endpoint));
    puts("PASS: rzeczywisty IPC 114 v2, zakolejkowane i odebrane zlecenia, epoki, PID reuse, GUI bez dodatkowych praw");
    for(auto& e:endpoints)if(e.aktywny){for(unsigned i=0;i<IPC_KOLEJKA_MAX;++i)if(e.kolejka[i].dane)kfree(e.kolejka[i].dane);kfree(e.kolejka);e={};}
    puts("PASS: rzeczywista delegacja endpointu Tapety, normalna zgodnosc, jawny zakaz zapisu/odczytu i zdarzenia");
    puts("PASS: rzeczywisty BWS TCP, PID/generacja, stale uchwyty, busy, cleanup bez prawa sieci, nowy wlasciciel");
}
