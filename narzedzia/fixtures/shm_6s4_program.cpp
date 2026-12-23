// Faza 6-S.4 - FIKSTURA DIAGNOSTYCZNA Ring 3 (NIE produkcja). Podmienia programy/test/test.cpp WYLACZNIE w kopii zrodel
// jadra diagnostycznego (.brb-build/6s4/diag-src). Uzywa produkcyjnych wywolan BWS SHM (64..67) bez zmian.
// Role (argument startowy):
//   "A"        - tworca: shm_create(2 stron), dwa mapowania (RW + R) tego samego obiektu, wzorzec, potem trzyma mapowania
//                i zwieksza licznik A (slowo 1 strony 0) do zakonczenia wymuszonego.
//   "B:<hex>"  - uczestnik: mapuje uchwyt tworcy (dostep przyznaje sterownik diagnostyczny jadra - zastepuje IPC),
//                sprawdza wzorzec i ciagle zwieksza licznik B (slowo 2 strony 0); blad wzorca = log + zakonczenie.
//   "C"        - zakonczenie po wyjatku z zywym mapowaniem SHM (zapis pod adres 0 -> #PF Ring 3).
//   "D"        - zwykle zakonczenie (BWS 32) z dwoma zywymi mapowaniami, bez shm_unmap/shm_close.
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

static constexpr uint64_t BUR_TEKST_ROZMIAR      = 0x83000ULL;
static constexpr uint64_t BUR_TEKST_PRZESUNIECIE = 0x1000ULL;
static constexpr uint64_t BUR_TEKST_WIRTUALNY    = 0x1001000ULL;
static constexpr uint64_t BUR_DANE_PRZESUNIECIE  = 0x84000ULL;
static constexpr uint64_t BUR_DANE_WIRTUALNY     = 0x1084000ULL;
static constexpr uint64_t BUR_DANE_ROZMIAR       = 131072ULL;

extern "C" {
    __attribute__((section(".naglowek"), used))
    struct NaglowekBur naglowek = {
        {'B', 'U', 'R', '\0'},
        (uint64_t)&_start,
        BUR_TEKST_PRZESUNIECIE, BUR_TEKST_ROZMIAR, BUR_TEKST_WIRTUALNY,
        BUR_DANE_PRZESUNIECIE, BUR_DANE_ROZMIAR, BUR_DANE_WIRTUALNY
    };
}

static constexpr uint64_t WZORZEC0 = 0x6534A11CE0000001ULL;
static constexpr uint64_t WZORZEC1 = 0x6534B0B000000002ULL;

[[noreturn]] static void koniec() { bws_zakoncz_proces(); for (;;) {} }
static void log(const char* s) { bws_wywolaj(1, reinterpret_cast<uint64_t>(s), 0, 0, 0); }
static void log_hex(const char* opis, uint64_t v) {
    char b[96];
    size_t n = 0;
    while (*opis && n < 60) b[n++] = *opis++;
    for (int i = 15; i >= 0; --i) b[n++] = "0123456789abcdef"[(v >> (4 * i)) & 15];
    b[n++] = '\n';
    b[n] = 0;
    log(b);
}
static void czekaj_ms(uint64_t ms) {
    const uint64_t t0 = gui_czas_monotoniczny_ns();
    bws_zdarzenie z{};
    while (gui_czas_monotoniczny_ns() - t0 < ms * 1000000ULL)
        (void)gui_czekaj_na_zdarzenie_z_timeoutem(&z, 1);   // oddaje CPU (timeout 1 tick)
}
static uint64_t z_hex(const char* s) {
    uint64_t v = 0;
    for (; *s; ++s) {
        const char c = *s;
        const uint64_t d = (c >= '0' && c <= '9') ? uint64_t(c - '0') : (c >= 'a' && c <= 'f') ? uint64_t(c - 'a' + 10) : 99;
        if (d == 99) return 0;
        v = (v << 4) | d;
    }
    return v;
}

extern "C" __attribute__((noreturn)) void _start() {
    static char arg[40] = {};
    if (!pobierz_argument_startowy(arg, sizeof arg)) { log("[6S4-R3] brak argumentu\n"); koniec(); }
    if (arg[0] == 'A' && arg[1] == 0) {
        const uint64_t h = shm_create(2 * 4096, BWS_SHM_READ | BWS_SHM_WRITE);
        auto* m1 = static_cast<volatile uint64_t*>(shm_map(h, BWS_SHM_READ | BWS_SHM_WRITE));
        auto* m2 = static_cast<volatile uint64_t*>(shm_map(h, BWS_SHM_READ));
        if (!h || !m1 || !m2) { log("[6S4-R3] A BLAD create/map\n"); koniec(); }
        m1[0] = WZORZEC0;
        m1[512] = WZORZEC1;
        if (m2[0] != WZORZEC0 || m2[512] != WZORZEC1) { log("[6S4-R3] A BLAD aliasu\n"); koniec(); }
        log_hex("[6S4-R3] A gotowy h=0x", h);
        log_hex("[6S4-R3] A m1=0x", reinterpret_cast<uint64_t>(m1));
        log_hex("[6S4-R3] A m2=0x", reinterpret_cast<uint64_t>(m2));
        for (;;) { m1[1] = m1[1] + 1; if (m2[0] != WZORZEC0) log("[6S4-R3] A BLAD wzorca\n"); czekaj_ms(5); }
    }
    if (arg[0] == 'B' && arg[1] == ':') {
        const uint64_t h = z_hex(arg + 2);
        volatile uint64_t* m = nullptr;
        for (int p = 0; p < 400 && !m; ++p) {
            m = static_cast<volatile uint64_t*>(shm_map(h, BWS_SHM_READ | BWS_SHM_WRITE));
            if (!m) czekaj_ms(10);
        }
        if (!m) { log("[6S4-R3] B BLAD map\n"); koniec(); }
        if (m[0] != WZORZEC0 || m[512] != WZORZEC1) { log("[6S4-R3] B BLAD wzorca poczatkowego\n"); koniec(); }
        log_hex("[6S4-R3] B zmapowane m=0x", reinterpret_cast<uint64_t>(m));
        uint64_t i = 0;
        for (;;) {
            if (m[0] != WZORZEC0 || m[512] != WZORZEC1) {
                log_hex("[6S4-R3] B BLAD wzorca w trakcie m0=0x", m[0]);
                koniec();
            }
            m[2] = m[2] + 1;
            if ((++i & 1023) == 0) m[3] = i;
            czekaj_ms(5);
        }
    }
    if (arg[0] == 'C' && arg[1] == 0) {
        const uint64_t h = shm_create(4096, BWS_SHM_READ | BWS_SHM_WRITE);
        auto* m = static_cast<volatile uint64_t*>(shm_map(h, BWS_SHM_READ | BWS_SHM_WRITE));
        if (!h || !m) { log("[6S4-R3] C BLAD create/map\n"); koniec(); }
        m[0] = WZORZEC0;
        log_hex("[6S4-R3] C gotowy h=0x", h);
        czekaj_ms(300);
        *reinterpret_cast<volatile uint64_t*>(uintptr_t(0)) = 1;   // #PF Ring 3 -> zakonczenie po wyjatku
        for (;;) {}
    }
    if (arg[0] == 'D' && arg[1] == 0) {
        const uint64_t h = shm_create(3 * 4096, BWS_SHM_READ | BWS_SHM_WRITE);
        auto* m1 = static_cast<volatile uint64_t*>(shm_map(h, BWS_SHM_READ | BWS_SHM_WRITE));
        auto* m2 = static_cast<volatile uint64_t*>(shm_map(h, BWS_SHM_READ));
        if (!h || !m1 || !m2) { log("[6S4-R3] D BLAD create/map\n"); koniec(); }
        m1[0] = WZORZEC0;
        log_hex("[6S4-R3] D gotowy h=0x", h);
        czekaj_ms(300);
        log("[6S4-R3] D zwykle zakonczenie bez unmap\n");
        koniec();
    }
    log("[6S4-R3] nieznana rola\n");
    koniec();
}
