/* Faza 6-S.5a-KVM3-P: WYLACZNIE wariant diagnostyczny v3 (izolowana kopia zrodel, -DBURSZTYN_DIAG_6S5A_R3=1).
 * Nakladka v2 (narzedzia/fixtures/diag6s5a_r/) pozostaje bez zmian (artefakt diag v2 odtwarzalny).
 *
 * Ograniczony, PREALOKOWANY bufor zdarzen ramek z EPOKAMI powiazanymi z punktami kontrolnymi:
 *   - bufor statyczny w .bss, pojemnosc 8192 rekordow (bez zmiany), brak alokacji, blokad i wywolan PMM/VMM;
 *   - BEZ zawijania: po zapelnieniu epoki kolejne zdarzenia zwiekszaja tylko 'odrzucone' (i liczniki historyczne);
 *   - epoka e konczy sie w punkcie kontrolnym o numerze e: diag6s5ar3_zamknij_epoke() PRZED oknem audytu (stan
 *     ZAMKNIETA, punkt_konca, nazwa punktu), host przechwytuje migawke w pauzie, diag6s5ar3_otworz_epoke() PO oknie
 *     zeruje WYLACZNIE lokalny indeks (zapisane/odrzucone/nieobserwowane) - sekwencja globalna rosnie dalej
 *     (baza_sekwencji = sekwencja w chwili otwarcia); historia przepelnien (odrzucone_lacznie, epoki_przepelnione,
 *     maska_przepelnionych) nigdy nie jest zerowana;
 *   - GOSC NIE WIE, czy host zapisal migawke: 'stan' opisuje tylko epoke po stronie goscia. Trwalosc przechwycenia
 *     weryfikuje host (ciaglosc baza_sekwencji(e+1) == sekwencja(e) z migawki punktu e);
 *   - tryb PELNY: kazde zdarzenie dostaje numer = ++sekwencja i jest zapisywane (albo odrzucone przy pelnej epoce);
 *     tryb TYLKO_STAN (celowo, po ostatnim punkcie atrybucji): rekordy NIE sa zbierane, sekwencja stoi, liczony jest
 *     tylko licznik 'nieobserwowane' - przedzial celowo nieobserwowany, nie zweryfikowany;
 *   - zapis z IF = 0 (pushfq/cli/przywrocenie) - jeden rdzen, brak przeplotu.
 * Rodzaje: 1 pmm-przydzial (udany), 2 pmm-zadanie-zwolnienia, 3 vmm-tablica-przydzial, 4 vmm-tablica-zadanie-zwolnienia,
 * 5 pmm-przydzial-ciagly (poziom = liczba ramek), 6 pmm-zadanie-zwolnienia-ciaglego (poziom = liczba ramek),
 * 7 pmm-przydzial-nieudany (zadanie bez ramki; poziom = liczba zadanych ramek), 8 pmm-wynik-zwolnienia (poziom = 1
 * gdy ramka zajeta przed i wolna po wywolaniu, 0 = brak zwolnienia: odmowa straznika / podwojne / niepoprawny adres),
 * 9 pmm-wynik-zwolnienia-ciaglego (poziom = liczba ramek faktycznie zwolnionych). Rekord 8 (9) nastepuje BEZPOSREDNIO
 * po rekordzie 2 (6) tego samego adresu (jedna sekcja IF = 0). Zadanie zwolnienia nie jest zwolnieniem.
 * zrodlo = adres powrotu do wywolujacego; cr3 = AKTYWNY CR3 sprzetu w chwili zdarzenia (nie korzen modyfikowany). */
#pragma once
#include <stdint.h>

#ifndef BURSZTYN_DIAG_6S5A_R3
#define BURSZTYN_DIAG_6S5A_R3 0
#endif

#if BURSZTYN_DIAG_6S5A_R3
struct Diag6s5aR3Zdarzenie {
    uint64_t numer;     // globalna sekwencja (1-based)
    uint64_t pa;
    uint64_t zrodlo;
    uint64_t cr3;
    uint32_t rodzaj;
    uint32_t poziom;
};
static_assert(sizeof(Diag6s5aR3Zdarzenie) == 40, "Diag6s5aR3Zdarzenie");

constexpr uint64_t DIAG6S5AR3_MAGIA = 0x5A445233504F4B45ULL;
constexpr uint32_t DIAG6S5AR3_WERSJA = 3;
constexpr uint32_t DIAG6S5AR3_POJEMNOSC = 8192;
constexpr uint64_t DIAG6S5AR3_BRAK_PUNKTU = ~0ULL;
enum : uint32_t {
    DIAG6S5AR3_PMM_PRZYDZIAL = 1, DIAG6S5AR3_PMM_ZADANIE_ZWOLNIENIA = 2, DIAG6S5AR3_VMM_TABLICA = 3,
    DIAG6S5AR3_VMM_TABLICA_ZADANIE_ZWOLNIENIA = 4, DIAG6S5AR3_PMM_CIAGLE = 5, DIAG6S5AR3_PMM_ZADANIE_ZWOLNIENIA_CIAGLEGO = 6,
    DIAG6S5AR3_PMM_PRZYDZIAL_NIEUDANY = 7, DIAG6S5AR3_PMM_WYNIK_ZWOLNIENIA = 8, DIAG6S5AR3_PMM_WYNIK_ZWOLNIENIA_CIAGLEGO = 9
};
enum : uint32_t { DIAG6S5AR3_STAN_OTWARTA = 1, DIAG6S5AR3_STAN_ZAMKNIETA = 2 };
enum : uint32_t { DIAG6S5AR3_TRYB_PELNY = 1, DIAG6S5AR3_TRYB_TYLKO_STAN = 2 };

struct Diag6s5aR3Bufor {
    uint64_t magia;                 // 0
    uint32_t wersja;                // 8
    uint32_t pojemnosc;             // 12
    uint64_t epoka;                 // 16  identyfikator epoki (== numer punktu, ktory ja zamyka)
    uint64_t punkt_poczatku;        // 24  numer punktu otwierajacego (BRAK_PUNKTU = uzbrojenie)
    uint64_t punkt_konca;           // 32  numer punktu zamykajacego (BRAK_PUNKTU = epoka otwarta)
    uint64_t sekwencja;             // 40  globalny licznik zdarzen trybu PELNY (zapisane + odrzucone, wszystkie epoki)
    uint64_t baza_sekwencji;        // 48  sekwencja w chwili otwarcia epoki: pierwszy numer = baza + 1
    uint64_t zapisane;              // 56  rekordy zapisane w epoce
    uint64_t odrzucone;             // 64  rekordy odrzucone w epoce (przepelnienie)
    uint64_t odrzucone_lacznie;     // 72  historia: suma odrzuconych (nigdy nie zerowana)
    uint64_t epoki_przepelnione;    // 80  historia: liczba epok z odrzuceniem
    uint64_t maska_przepelnionych;  // 88  historia: bit e (e < 63), bit 63 = epoka >= 63
    uint64_t nieobserwowane;        // 96  operacje w trybie TYLKO_STAN w epoce (licznik, bez rekordow)
    uint32_t stan;                  // 104 OTWARTA / ZAMKNIETA (stan goscia, nie dowod trwalosci po stronie hosta)
    uint32_t tryb;                  // 108 PELNY / TYLKO_STAN
    uint32_t uzbrojony;             // 112
    uint32_t zarezerwowane0;        // 116
    uint64_t zarezerwowane1;        // 120
    char punkt_nazwa[64];           // 128 nazwa punktu zamykajacego (NUL, obcieta do 63)
    Diag6s5aR3Zdarzenie zdarzenia[DIAG6S5AR3_POJEMNOSC];   // 192
};
static_assert(__builtin_offsetof(Diag6s5aR3Bufor, punkt_nazwa) == 128, "Diag6s5aR3Bufor naglowek");
static_assert(__builtin_offsetof(Diag6s5aR3Bufor, zdarzenia) == 192, "Diag6s5aR3Bufor");

extern "C" Diag6s5aR3Bufor g_diag6s5ar_bufor;
extern "C" void diag6s5ar3_uzbroj();
extern "C" void diag6s5ar3_zamknij_epoke(uint64_t numer_punktu, const char* nazwa);
extern "C" void diag6s5ar3_otworz_epoke(uint64_t numer_punktu, uint32_t tryb);

static inline void diag6s5ar3_zapisz(uint32_t rodzaj, uint64_t pa, uint64_t zrodlo, uint32_t poziom) {
    uint64_t fl;
    asm volatile("pushfq; pop %0; cli" : "=r"(fl) :: "memory");
    Diag6s5aR3Bufor& b = g_diag6s5ar_bufor;
    if (b.uzbrojony) {
        if (b.tryb != DIAG6S5AR3_TRYB_PELNY) {
            ++b.nieobserwowane;
        } else {
            const uint64_t numer = ++b.sekwencja;
            const uint64_t i = b.zapisane;
            if (i < b.pojemnosc) {
                uint64_t cr3;
                asm volatile("mov %%cr3, %0" : "=r"(cr3));
                Diag6s5aR3Zdarzenie& z = b.zdarzenia[i];
                z.pa = pa;
                z.zrodlo = zrodlo;
                z.cr3 = cr3 & ~0xFFFULL;
                z.rodzaj = rodzaj;
                z.poziom = poziom;
                z.numer = numer;
                asm volatile("" ::: "memory");
                b.zapisane = i + 1;
            } else {
                if (b.odrzucone == 0) {
                    ++b.epoki_przepelnione;
                    b.maska_przepelnionych |= 1ULL << (b.epoka < 63 ? b.epoka : 63);
                }
                ++b.odrzucone;
                ++b.odrzucone_lacznie;
            }
        }
    }
    if (fl & (1ULL << 9)) asm volatile("sti" ::: "memory");
}

#define DIAG6S5AR3_POWROT() reinterpret_cast<uint64_t>(__builtin_return_address(0))
#endif
