// Rzeczywisty kod wlasnosci i cleanup BWS; sam transport jest deterministycznym mockiem.
#include "../jadro/bws/bws_nowoczesne.cpp"
#include <cassert>
#include <cstdio>
int aktualny_pid=3;
proces_t tablica_procesow[MAKS_PROCESOW]{};
namespace PzbDomeny {Tabela tabela;}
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
bool skopiuj_z_przestrzeni_uzytkownika(void* d,const void* p,size_t n){if(!p)return false;std::memcpy(d,p,n);return true;}
bool hpet_dostepny(){return false;}
uint64_t czas_monotoniczny_ns(){return 1;}
uint64_t scheduler_pobierz_tick(){return 1;}
bool scheduler_dodaj_zdarzenie(int,const bws_zdarzenie*){return true;}
static unsigned applied=0,denied=0;
bool tapety_obsluz(const proces_t&,const TapetyZadanie&,TapetyOdpowiedz*){++applied;return true;}
bool tapety_obsluz_obraz(const proces_t&,const TapetyObrazZadanie&,TapetyOdpowiedz*){++applied;return true;}
void Tarcza::rejestruj(const proces_t&,uint32_t k){assert(k==Tarcza::DELEGACJA);++denied;}
int main(){
    gen[3]=30;proces_t p{};p.uprawnienia=PRAWO_SIEC;
    auto h=socket_create(p,1);assert(h);socket_stan.polaczony=true;
    assert(bws_socket_cofnij(3,29));assert(closed==0&&socket_stan.aktywny);
    gen[3]=31;assert(!socket_handle_ok(h));assert(bws_socket_cofnij(3,31));assert(closed==0);
    gen[3]=30;busy=true;assert(!bws_socket_cofnij(3,30));assert(socket_stan.aktywny);busy=false;
    assert(bws_socket_cofnij(3,30));assert(closed==1&&!socket_stan.aktywny);
    aktualny_pid=4;gen[4]=40;auto next=socket_create(p,1);assert(next&&next!=h);
    assert(bws_socket_cofnij(3,30));assert(closed==1&&socket_stan.aktywny);
    p.uprawnienia=0;assert(socket_close(p,next));assert(closed==1&&!socket_stan.aktywny);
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
    for(auto& e:endpoints)if(e.aktywny){for(unsigned i=0;i<IPC_KOLEJKA_MAX;++i)if(e.kolejka[i].dane)kfree(e.kolejka[i].dane);kfree(e.kolejka);e={};}
    puts("PASS: rzeczywista delegacja endpointu Tapety, normalna zgodnosc, jawny zakaz zapisu/odczytu i zdarzenia");
    puts("PASS: rzeczywisty BWS TCP, PID/generacja, stale uchwyty, busy, cleanup bez prawa sieci, nowy wlasciciel");
}
