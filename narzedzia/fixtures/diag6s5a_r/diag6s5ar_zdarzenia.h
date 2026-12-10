/* Faza 6-S.5a-AUD-R: WYLACZNIE wariant diagnostyczny (izolowana kopia zrodel, -DBURSZTYN_DIAG_6S5A_R=1).
 *
 * Ograniczony, PREALOKOWANY bufor zdarzen ramek do atrybucji tablic stron (narzedzia/brb/atrybucja_tablic_6s5a.py):
 *   - bufor statyczny w .bss (brak alokacji w rejestratorze, brak blokad, brak wywolan PMM/VMM);
 *   - liniowy BEZ zawijania: po zapelnieniu kolejne zdarzenia zwiekszaja tylko licznik 'przepelnienie' (wykrywalne
 *     przez hosta -> zdarzenia okna NIEKOMPLETNE); numer = indeks + 1 (ciaglosc sprawdzana przez hosta);
 *   - zapis z IF = 0 (pushfq/cli/przywrocenie) - jeden rdzen, brak przeplotu z przerwaniami;
 *   - nieuzbrojony (uzbrojony = 0) do diag6s5ar_uzbroj() - wywolanie przed punktem K0;
 *   - brak licznika produkcyjnego, brak mapy odwrotnej, brak zmiany polityki PMM/VMM: rejestrator tylko zapisuje.
 * Rodzaje: 1 pmm-przydzial (ZaalokujRamke / ZaalokujRamkeWZakresie), 2 pmm-zwolnienie (zadanie ZwolnijRamke - straznik
 * moze odmowic), 3 vmm-tablica-przydzial (alokuj_tabele_stron), 4 vmm-tablica-zwolnienie (zwolnij_ramke_tablicy),
 * 5 pmm-przydzial-ciagly, 6 pmm-zwolnienie-ciagle (poziom = liczba ramek). zrodlo = adres powrotu do wywolujacego
 * (funkcja wywolujaca -> poziom tablicy ustalany offline z symboli ELF); cr3 = CR3 w chwili zdarzenia (korzen aktywny). */
#pragma once
#include <stdint.h>

#ifndef BURSZTYN_DIAG_6S5A_R
#define BURSZTYN_DIAG_6S5A_R 0
#endif

#if BURSZTYN_DIAG_6S5A_R
struct Diag6s5aRZdarzenie {
    uint64_t numer;
    uint64_t pa;
    uint64_t zrodlo;
    uint64_t cr3;
    uint32_t rodzaj;
    uint32_t poziom;
};
static_assert(sizeof(Diag6s5aRZdarzenie) == 40, "Diag6s5aRZdarzenie");

constexpr uint64_t DIAG6S5AR_MAGIA = 0x5A44524146444941ULL;
constexpr uint32_t DIAG6S5AR_POJEMNOSC = 8192;
enum : uint32_t {
    DIAG6S5AR_PMM_PRZYDZIAL = 1, DIAG6S5AR_PMM_ZWOLNIENIE = 2, DIAG6S5AR_VMM_TABLICA = 3, DIAG6S5AR_VMM_TABLICA_ZWOLNIENIE = 4,
    DIAG6S5AR_PMM_CIAGLE = 5, DIAG6S5AR_PMM_CIAGLE_ZWOLNIENIE = 6
};

struct Diag6s5aRBufor {
    uint64_t magia;
    uint32_t wersja;
    uint32_t pojemnosc;
    uint64_t zapisane;
    uint64_t przepelnienie;
    uint32_t uzbrojony;
    uint32_t zarezerwowane0;
    uint64_t zarezerwowane1[3];
    Diag6s5aRZdarzenie zdarzenia[DIAG6S5AR_POJEMNOSC];
};
static_assert(__builtin_offsetof(Diag6s5aRBufor, zdarzenia) == 64, "Diag6s5aRBufor");

extern "C" Diag6s5aRBufor g_diag6s5ar_bufor;
extern "C" void diag6s5ar_uzbroj();

static inline void diag6s5ar_zapisz(uint32_t rodzaj, uint64_t pa, uint64_t zrodlo, uint32_t poziom) {
    uint64_t fl;
    asm volatile("pushfq; pop %0; cli" : "=r"(fl) :: "memory");
    Diag6s5aRBufor& b = g_diag6s5ar_bufor;
    if (b.uzbrojony) {
        const uint64_t i = b.zapisane;
        if (i < b.pojemnosc) {
            uint64_t cr3;
            asm volatile("mov %%cr3, %0" : "=r"(cr3));
            Diag6s5aRZdarzenie& z = b.zdarzenia[i];
            z.pa = pa;
            z.zrodlo = zrodlo;
            z.cr3 = cr3 & ~0xFFFULL;
            z.rodzaj = rodzaj;
            z.poziom = poziom;
            z.numer = i + 1;
            asm volatile("" ::: "memory");
            b.zapisane = i + 1;
        } else {
            ++b.przepelnienie;
        }
    }
    if (fl & (1ULL << 9)) asm volatile("sti" ::: "memory");
}

#define DIAG6S5AR_POWROT() reinterpret_cast<uint64_t>(__builtin_return_address(0))
#endif
