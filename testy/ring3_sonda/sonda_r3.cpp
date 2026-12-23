/*
 * Faza 4C-D - WYLACZNIE diagnostyka (nie trafia do artefaktow produkcyjnych).
 * Sonda Ring 3: proba odczytu / zapisu / wykonania stron jadra dostepnych tylko dla nadzorcy (U/S=0).
 * Uruchamiana przez jadro diagnostyczne (BURSZTYN_TEST_RING3_SONDY=1) jako /programy/test.cebula/test.bur
 * z argumentem "K:R:ADRES_HEX" (K = numer, R = r/w/x/c, ADRES = cel wyliczony przez jadro w czasie dzialania).
 * Oczekiwanie: dla r/w/x proces zakonczony przez [USER FAULT] (#PF, wektor 14), jadro i inne procesy dzialaja.
 * "c" = kontrola pozytywna (dostep do wlasnej pamieci, normalne zakonczenie).
 */
#include "bursztyn_gui.h"
#include <stddef.h>
#include <stdint.h>

struct NaglowekBur {
    uint8_t  magia[4];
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
    {'B', 'U', 'R', '\0'}, (uint64_t)&_start,
    0x1000ULL, 0x20000ULL, 0x1001000ULL, 0x21000ULL, 0x20000ULL, 0x1021000ULL
};
}

static volatile uint64_t wlasna = 0x1234;

static void log_s(const char* s) { (void)bws_wywolaj(BWS_WYPISZ, reinterpret_cast<uint64_t>(s), 0, 0, 0); }

extern "C" __attribute__((noreturn)) void _start() {
    char arg[64] = {};
    char linia[160] = {};
    size_t n = 0;
    auto dopisz = [&](const char* s) { while (*s && n + 1 < sizeof linia) linia[n++] = *s++; linia[n] = 0; };
    if (!pobierz_argument_startowy(arg, sizeof arg) || !arg[0] || arg[1] != ':' || !arg[2] || arg[3] != ':') {
        log_s("[R3-SONDA] brak/niepoprawny argument WYNIK=FAIL\n");
        bws_zakoncz_proces();
        for (;;) {}
    }
    uint64_t cel = 0;
    for (const char* p = arg + 4; *p; ++p) {
        const char c = *p;
        const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0) break;
        cel = (cel << 4) | uint64_t(v);
    }
    dopisz("[R3-SONDA] "); dopisz(arg); dopisz(" proba\n");
    log_s(linia);
    const char tryb = arg[2];
    if (tryb == 'c') {
        wlasna = wlasna + 1;                                           // kontrola: wlasne dane RW
        log_s(wlasna == 0x1235 ? "[R3-SONDA] kontrola: dostep do wlasnej pamieci OK WYNIK=OK\n"
                               : "[R3-SONDA] kontrola: WYNIK=FAIL\n");
        bws_zakoncz_proces();
        for (;;) {}
    }
    if (tryb == 't') {   // Faza 4C-S2: zapis Ring 3 do WLASNEJ zapieczetowanej strony kodu (U+X, bez W) -> #PF 0x7
        cel = reinterpret_cast<uint64_t>(&log_s);
        n = 0; dopisz("[R3-SONDA] t: cel wlasny .text VA=0x");
        for (int k = 15; k >= 0; --k) { const char hx[] = "0123456789abcdef"; char z[2] = {hx[(cel >> (4 * k)) & 15], 0}; dopisz(z); }
        dopisz("\n"); log_s(linia);
        *reinterpret_cast<volatile uint8_t*>(cel) = 0xCC;
    } else if (tryb == 'r') {
        const uint64_t v = *reinterpret_cast<volatile const uint64_t*>(cel);
        (void)v;
    } else if (tryb == 'w') {
        *reinterpret_cast<volatile uint64_t*>(cel) = 0xDEADBEEFCAFEF00DULL;
    } else if (tryb == 'x') {
        asm volatile("call *%0" :: "r"(cel) : "memory");
    }
    // Tu dojsc nie wolno: dostep do strony nadzorcy z Ring 3 musi wywolac #PF.
    n = 0; dopisz("[R3-SONDA] "); dopisz(arg); dopisz(" NIE ZABLOKOWANO WYNIK=FAIL\n");
    log_s(linia);
    bws_zakoncz_proces();
    for (;;) {}
}
