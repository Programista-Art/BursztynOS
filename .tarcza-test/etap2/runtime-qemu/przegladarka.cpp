
#include <stdint.h>
#include <stddef.h>
#include "jadro/bws/bws_nowoczesne.h"
#include "jadro/bws/bws_api.h"
#include "jadro/bws/pzb.h"
#include "jadro/gui/bursztyn_gui.h"

struct NaglowekBur {
    uint8_t magia[4];
    uint64_t punkt_wejscia;
    uint64_t tekst_przesuniecie;
    uint64_t tekst_rozmiar;
    uint64_t tekst_wirtualny;
    uint64_t dane_przesuniecie;
    uint64_t dane_rozmiar;
    uint64_t dane_wirtualny;
} __attribute__((packed));

extern "C" __attribute__((noreturn)) void _start();

extern "C" {
__attribute__((section(".naglowek"), used))
NaglowekBur naglowek = {
    {'B', 'U', 'R', '\0'},
    (uint64_t)&_start,
    0x1000ULL, 0x80000ULL, 0x1001000ULL,
    0x81000ULL, 0x20000ULL, 0x1081000ULL
};
}

static void log_s(const char* s) {
    (void)bws_wywolaj(BWS_WYPISZ, reinterpret_cast<uint64_t>(s), 0, 0, 0);
}

#define CHECK_BWS(cond, msg) \
    do { \
        if (!(cond)) { \
            log_s("\n[BWS-ABUSE-FAIL] " msg "\n"); \
            bws_zakoncz_proces(); \
            for (;;) {} \
        } \
    } while (0)


extern "C" __attribute__((noreturn)) void _start(){
    char arg[32]={};CHECK_BWS(bws_wywolaj(45,(uint64_t)arg,sizeof arg,0,0)>0,"Brak argumentu IPC");
    uint64_t ep=0;for(unsigned i=0;i<16;++i)ep=(ep<<4)|(arg[i]<='9'?arg[i]-'0':arg[i]-'a'+10);
    uint64_t s=bws_wywolaj(79,1,0,0,0);CHECK_BWS(s!=0,"Nie utworzono gniazda przed cofnieciem");
    uint8_t ip[4]={10,0,2,2};CHECK_BWS(bws_wywolaj(80,s,(uint64_t)ip,40583,0)==1,"Nie nawiazano TCP");
    BwsIoResult result={};const char before[]="przed",after[]="po";
    CHECK_BWS(bws_wywolaj(81,s,(uint64_t)before,5,(uint64_t)&result)==1&&result.bajty==5,"Brak wysylki przed cofnieciem");
    char text[64]={};CHECK_BWS(bws_wywolaj(5,(uint64_t)"/cytaty.txt",(uint64_t)text,sizeof text,0)>0,"Brak odczytu przed cofnieciem");
    log_s("[PZB-RUNTIME] TCP_I_ODCZYT_PRZED_COFlNIECIEM\n");
    CHECK_BWS(bws_wywolaj(10,(uint64_t)"/programy/husarz-worker.cebula/husarz-worker.bur",0,0,0)==1,"Brak dziecka wyzwalajacego kontrolowana zmiane");
    CHECK_BWS(bws_wywolaj(81,s,(uint64_t)after,2,(uint64_t)&result)==0,"Wysylka po cofnieciu");
    CHECK_BWS(bws_wywolaj(79,1,0,0,0)==0,"Nowe gniazdo po cofnieciu");
    CHECK_BWS(bws_wywolaj(5,(uint64_t)"/cytaty.txt",(uint64_t)text,sizeof text,0)==0,"Odczyt po cofnieciu");
    const char data[]="gotowe";BwsIpcWyslij msg={1,0,0,(uint64_t)data,sizeof data,0};
    CHECK_BWS(bws_wywolaj(69,ep,(uint64_t)&msg,0,0)==1,"IPC po cofnieciu nie powinno byc wylaczone");
    log_s("[PZB-RUNTIME] COFNIECIE_PASS\n");bws_zakoncz_proces();for(;;){}
}
