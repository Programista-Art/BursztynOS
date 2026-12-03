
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
#include "jadro/bws/procesy_migawka.h"
static Tarcza::Migawka m;
static struct {BwsProcesyNaglowek n;BwsProcesInfoV2 wpisy[16];} procesy;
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
    uint64_t start=bws_wywolaj(60,0,0,0,0);
    for(unsigned i=0;i<16;++i)C(bws_wywolaj(103,(uint64_t)&procesy,sizeof procesy,2,0)==1);
    uint64_t duration=bws_wywolaj(60,0,0,0,0)-start;
    char perf[96]="[PZB-PERF] BWS103_16_NS=";unsigned pos=0;while(perf[pos])++pos;
    char digits[24];unsigned n=0;do{digits[n++]=char('0'+duration%10);duration/=10;}while(duration);
    while(n)perf[pos++]=digits[--n];perf[pos++]='\n';perf[pos]=0;log_s(perf);
    log_s("[PZB-AUTHORIZED] INVALID_POINTERS_PASS\n");
    bws_wywolaj(10,(uint64_t)"/programy/test.cebula/test.bur",0,0,0);
    
    bool checked=false;
    for(;;){
        if(!checked&&bws_wywolaj(112,(uint64_t)&m,sizeof m,1,0)==1){
            for(unsigned i=0;i<m.liczba;++i)if(m.wpisy[i].bws==81&&m.wpisy[i].kategoria==Tarcza::JAWNE_OGRANICZENIE){
                uint64_t s=bws_wywolaj(79,1,0,0,0);C(s!=0);bws_wywolaj(83,s,0,0,0);
                log_s("[PZB-RUNTIME] INNY_PROCES_ODZYSKAL_TCP\n");checked=true;break;
            }
        }
        bws_wywolaj(60,0,0,0,0);
    }

}
