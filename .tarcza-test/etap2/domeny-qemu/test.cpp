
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
    CHECK_BWS(bws_wywolaj(BWS_SOCKET_CREATE,1,0,0,0)==0,"Rodzic ma nieoczekiwane prawo sieci");
    log_s("[PZB-BASELINE] RODZIC_BEZ_SIECI\n");
    uint64_t endpoint=bws_wywolaj(BWS_IPC_CREATE,0,0,0,0);CHECK_BWS(endpoint!=0,"Brak endpointu");
    char arg[17]={};for(unsigned i=0;i<16;++i)arg[i]="0123456789abcdef"[(endpoint>>(60-i*4))&15];
    CHECK_BWS(bws_wywolaj(BWS_URUCHOM_PROGRAM,(uint64_t)"/programy/przegladarka.cebula/przegladarka.bur",(uint64_t)arg,0,0)==1,"Nie uruchomiono dziecka");
    uint64_t end=bws_wywolaj(60,0,0,0,0)+2000000000ULL;while(bws_wywolaj(60,0,0,0,0)<end){}
    BwsIpcOdbierzTozsamosc m={};
    CHECK_BWS(bws_wywolaj(BWS_IPC_ODBIERZ_TOZSAMOSC,endpoint,(uint64_t)&m,sizeof m,1)==1,"Nie odebrano IPC");
    CHECK_BWS(m.generacja_nadawcy>0&&m.domena_nadawcy>0&&!m.kontekst_aktualny&&m.prawa_biezace==0,"Martwy nadawca IPC otrzymal aktualna tozsamosc");
    log_s("[PZB-IPC] MARTWY_NADAWCA_BEZ_AUTORYTETU\n");
    for(;;)bws_wywolaj(BWS_CZAS_MONOTONICZNY_NS,0,0,0,0);
}
