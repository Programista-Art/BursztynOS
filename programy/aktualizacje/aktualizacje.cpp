/*
 * Bursztyn OS - Aplikacja graficzna "Aktualizacje Systemu" (.cebula)
 *
 * Punkt wejscia Ring 3 i naglowek .bur. Okno: okno.h.
 */

#include "loader.h"
#include "okno.h"

using namespace BursztynUI;

extern "C" void _start();
static constexpr uint64_t BUR_TEKST_PRZESUNIECIE = 0x1000ULL;
static constexpr uint64_t BUR_TEKST_ROZMIAR = 0x30000ULL;
static constexpr uint64_t BUR_TEKST_WIRTUALNY = 0x1001000ULL;
static constexpr uint64_t BUR_DANE_PRZESUNIECIE = 0x31000ULL;
static constexpr uint64_t BUR_DANE_ROZMIAR = 0x20000ULL;
static constexpr uint64_t BUR_DANE_WIRTUALNY = 0x1031000ULL;

extern "C" {
__attribute__((section(".naglowek"), used)) NaglowekBur naglowek = {
    {'B','U','R','\0'}, reinterpret_cast<uint64_t>(&_start),
    BUR_TEKST_PRZESUNIECIE, BUR_TEKST_ROZMIAR, BUR_TEKST_WIRTUALNY,
    BUR_DANE_PRZESUNIECIE, BUR_DANE_ROZMIAR, BUR_DANE_WIRTUALNY
};
}
static_assert(sizeof(NaglowekBur) == 60U, "Naglowek .bur musi miec 60 bajtow");
static_assert((BUR_TEKST_PRZESUNIECIE & 0xFFFULL) == 0, "BUR_TEKST_PRZESUNIECIE musi byc wyrownane do 4 KiB");
static_assert((BUR_TEKST_ROZMIAR & 0xFFFULL) == 0, "BUR_TEKST_ROZMIAR musi byc wyrownane do 4 KiB");
static_assert((BUR_TEKST_WIRTUALNY & 0xFFFULL) == 0, "BUR_TEKST_WIRTUALNY musi byc wyrownane do 4 KiB");
static_assert((BUR_DANE_PRZESUNIECIE & 0xFFFULL) == 0, "BUR_DANE_PRZESUNIECIE musi byc wyrownane do 4 KiB");
static_assert((BUR_DANE_ROZMIAR & 0xFFFULL) == 0, "BUR_DANE_ROZMIAR musi byc wyrownane do 4 KiB");
static_assert((BUR_DANE_WIRTUALNY & 0xFFFULL) == 0, "BUR_DANE_WIRTUALNY musi byc wyrownane do 4 KiB");
static_assert(BUR_TEKST_PRZESUNIECIE + BUR_TEKST_ROZMIAR == BUR_DANE_PRZESUNIECIE, "Segmenty w pliku musza byc ciagle");
static_assert(BUR_TEKST_WIRTUALNY + BUR_TEKST_ROZMIAR == BUR_DANE_WIRTUALNY, "Segmenty w VA musza byc ciagle");
static_assert(BUR_TEKST_ROZMIAR <= BUR_MAKS_TEKST_ROZMIAR, "BUR_TEKST_ROZMIAR przekracza maksimum");
static_assert(BUR_DANE_ROZMIAR <= BUR_MAKS_DANE_ROZMIAR, "BUR_DANE_ROZMIAR przekracza maksimum");
static_assert(BUR_TEKST_ROZMIAR + BUR_DANE_ROZMIAR <= BUR_MAKS_CALKOWITY_ROZMIAR, "Calkowity rozmiar przekracza limit");

extern "C" __attribute__((noreturn)) void _start() {
#if BURSZTYN_OTA_TRACE
    bws_wywolaj(1, reinterpret_cast<uint64_t>("[OTA TRACE] aktualizacje Ring 3 main entered\n"), 0, 0, 0);
#endif
    AplikacjaGUI app;
    Aktualizacje::OknoAktualizacji okno;
    (void)app.uruchom(okno);
    bws_zakoncz_proces();
}
