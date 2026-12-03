
#include <stdint.h>
#include "jadro/bws/bws_api.h"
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
    0x1000ULL, 0x4e000ULL, 0x1001000ULL,
    0x4f000ULL, 0x20000ULL, 0x104f000ULL
};
}


#include "jadro/bws/tarcza.h"
static Tarcza::Migawka m;
static void log_s(const char* s){bws_wywolaj(1,(uint64_t)s,0,0,0);}
#define C(c) do{if(!(c)){log_s("[PZB-AUTHORIZED] FAIL\n");for(;;){};}}while(0)
extern "C" __attribute__((noreturn)) void _start(){
    C(bws_wywolaj(112,(uint64_t)&m,sizeof m,1,0)==1);
    C(bws_wywolaj(112,0,sizeof m,1,0)==3);
    C(bws_wywolaj(112,0xFFFFFFFF80000000ULL,~0ULL,1,0)==3);
    C(bws_wywolaj(112,0x400000000000ULL,sizeof m,1,0)==3);
    C(bws_wywolaj(112,(uint64_t)&_start,sizeof m,1,0)==3);
    C(bws_wywolaj(112,(uint64_t)&m,1,1,0)==3);
    C(bws_wywolaj(112,(uint64_t)&m,sizeof m,2,0)==4);
    C(bws_wywolaj(112,0x7fffffffffffULL,sizeof m,1,0)==3);
    uint64_t heap=bws_wywolaj(35,4096,0,0,0);C(heap!=0);
    C(bws_wywolaj(112,heap+4096-8,sizeof m,1,0)==3);
    log_s("[PZB-AUTHORIZED] INVALID_POINTERS_PASS\n");
    bws_wywolaj(10,(uint64_t)"/programy/test.cebula/test.bur",0,0,0);
    for(;;)bws_wywolaj(60,0,0,0,0);
}
