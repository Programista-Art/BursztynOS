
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
    uint64_t s=bws_wywolaj(BWS_SOCKET_CREATE,1,0,0,0);
    CHECK_BWS(0 ? s!=0 : s==0,"Nieprawidlowe prawo sieci wnuka po smierci rodzica");
    uint64_t create=bws_wywolaj(BWS_UTWORZ_PLIK,(uint64_t)"/uzytkownicy/pzb-proba.txt",0,0,0);
    CHECK_BWS(0 ? create!=0 : create==0,"Nieprawidlowe prawo zapisu wnuka");
    log_s(0 ? "[PZB-BASELINE] WNUK_SIEC_I_ZAPIS\n":"[PZB-DOMAIN] WNUK_ODMOWA_SIECI_I_ZAPISU\n");
    if(s)bws_wywolaj(BWS_SOCKET_CLOSE,s,0,0,0);
    bws_zakoncz_proces();for(;;){}
}
