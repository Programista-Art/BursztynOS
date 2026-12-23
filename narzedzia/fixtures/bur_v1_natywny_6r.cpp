// Faza 6-R: natywna weryfikacja BUR v1 (WYLACZNIE izolowany obraz diagnostyczny .brb-build/6r/burv1/, nigdy w ISO
// Fazy 6 ani w produkcyjnym Makefile). Format BUR v1 bez zmian (naglowek z bur_v1_launcher_prefix.inc).
// -DBV1_ROLA=1: launcher (zastepuje blob menedzer_okien - ladowany przez jadro wprost jako v1),
// -DBV1_ROLA=2: dziecko (zastepuje blob test - ladowane przez loader z systemu plikow jako /programy/test.cebula/test.bur).
#include "narzedzia/fixtures/bur_v1_launcher_prefix.inc"
#include "jadro/bws/bws_procesy.h"
#include "jadro/bws/bws_api.h"

static void say(const char* s) { bws_wywolaj(BWS_WYPISZ, (uint64_t)s, 0, 0, 0); }
static void num(uint64_t u) {
    char t[24]; int k = 0; do { t[k++] = char('0' + u % 10); u /= 10; } while (u);
    char b[24]; int n = 0; while (k) b[n++] = t[--k]; b[n] = 0; say(b);
}
static uint64_t teraz() { return bws_wywolaj(BWS_CZAS_MONOTONICZNY_NS, 0, 0, 0, 0); }
static void pauza_ms(uint64_t ms) { const uint64_t k = teraz() + ms * 1000000ULL; while (teraz() < k) asm volatile("pause"); }
static uint64_t cpl() { uint16_t cs; asm volatile("mov %%cs, %0" : "=r"(cs)); return cs & 3U; }

#if BV1_ROLA == 1
static int dzieci() {   // liczba zywych procesow test.bur
    BwsProcesInfo e[BWS_PROCESY_MAKS]{};
    const auto n = bws_wywolaj(BWS_PROCESY_LISTA, (uint64_t)e, BWS_PROCESY_MAKS, 0, 0);
    int c = 0;
    for (uint64_t i = 0; i < n; ++i) {
        const char* x = e[i].nazwa;
        if (x[0] == 't' && x[1] == 'e' && x[2] == 's' && x[3] == 't' && x[4] == '.' && x[5] == 'b' && x[6] == 'u' &&
            x[7] == 'r' && x[8] == 0 && e[i].stan != 0) ++c;
    }
    return c;
}
// Wolny RAM z migawki procesow (BWS 103, ram_wolna_bajtow); 0 = odmowa (brak prawa).
static uint64_t wolny_ram() {
    static uint8_t bufor[16384] __attribute__((aligned(16)));
    for (auto& b : bufor) b = 0;
    (void)bws_wywolaj(BWS_PROCESY_MIGAWKA, (uint64_t)bufor, sizeof(bufor), 2, 0);
    uint32_t wersja; __builtin_memcpy(&wersja, bufor, 4);
    if (wersja != 2) return 0;                          // odmowa / zly bufor: naglowek nie wypelniony
    uint64_t w; __builtin_memcpy(&w, bufor + 64, 8);   // BwsProcesyNaglowek::ram_wolna_bajtow (offset 64)
    return w;
}
// Jeden cykl: uruchom dziecko z trybem, poczekaj na pojawienie sie i zakonczenie. true = zakonczone w limicie.
static bool cykl(const char* tryb) {
    if (!bws_wywolaj(BWS_URUCHOM_PROGRAM, (uint64_t)"/programy/test.cebula/test.bur", (uint64_t)tryb, 0, 0)) return false;
    const uint64_t k = teraz() + 60ULL * 1000000000ULL;
    while (teraz() < k) { if (dzieci() == 0) return true; pauza_ms(50); }
    return false;
}
extern "C" __attribute__((noreturn)) void _start() {
    say("[BURV1-6R] launcher v1 start CPL="); num(cpl()); say("\n");
    const uint64_t r0 = wolny_ram();
    bool ok = cykl("z");                                   // rozgrzewka (jednorazowe struktury jadra)
    const uint64_t r1 = wolny_ram();
    int udane = ok ? 1 : 0;
    for (int i = 0; i < 8; ++i) {
        const bool c = cykl("z");
        udane += c;
        say("[BURV1-6R] cykl "); num((uint64_t)i + 1); say(c ? " zakonczony" : " TIMEOUT"); say(" wolny_ram="); num(wolny_ram()); say("\n");
    }
    const uint64_t r2 = wolny_ram();
    // Proba zapisu do wlasnego kodu (strona U+X bez W): oczekiwany wyjatek #PF w Ring 3 i zakonczenie dziecka przez jadro.
    const bool w = cykl("w");
    const uint64_t r3 = wolny_ram();
    say("[BURV1-6R] PODSUMOWANIE cykle_udane="); num((uint64_t)udane); say("/9 zapis_kodu_zakonczony="); num(w);
    say(" ram_start="); num(r0); say(" ram_po_rozgrzewce="); num(r1); say(" ram_po_8="); num(r2); say(" ram_po_zapisie="); num(r3);
    say(r1 && r1 == r2 ? " ODZYSK=PELNY" : " ODZYSK=ROZNICA"); say("\n");
    // Dziecko pozostajace (audyt tablic jego przestrzeni).
    bws_wywolaj(BWS_URUCHOM_PROGRAM, (uint64_t)"/programy/test.cebula/test.bur", (uint64_t)"s", 0, 0);
    for (;;) pauza_ms(1000);
}
#elif BV1_ROLA == 2
static volatile uint64_t g_dane = 0x1234;
__attribute__((noinline)) static uint64_t praca(uint64_t x) { for (int i = 0; i < 1000; ++i) x = x * 6364136223846793005ULL + 1; return x; }
extern "C" __attribute__((noreturn)) void _start() {
    char tryb[16]{};
    bws_wywolaj(BWS_ARGUMENT_STARTOWY, (uint64_t)tryb, sizeof(tryb), 0, 0);
    g_dane = praca(g_dane);                                 // kod wykonany, dane zapisywalne
    say("[BURV1-6R] dziecko v1 tryb="); say(tryb); say(" CPL="); num(cpl()); say(" wynik="); num(g_dane & 0xFFFF); say("\n");
    if (tryb[0] == 'w') {
        say("[BURV1-6R] dziecko: zapis do strony kodu\n");
        *(volatile uint8_t*)(void*)&praca = 0xCC;          // musi spowodowac #PF (U+X bez W)
        say("[BURV1-6R] BLAD: zapis do kodu sie powiodl\n");
    }
    if (tryb[0] == 's') {
        say("[BURV1-6R] AUDYT-DZIECKO\n");
        for (;;) asm volatile("pause");                     // bez wywolan systemowych: stabilny CR3 do audytu
    }
    bws_wywolaj(BWS_ZAKONCZ_PROCES, 0, 0, 0, 0);
    for (;;) asm volatile("pause");
}
#else
#error "BV1_ROLA"
#endif
