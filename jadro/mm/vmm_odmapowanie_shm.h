#pragma once
/*
 * Faza 6-S.4 (F6): usuniecie liscia SHM (U + SHARED) w WSKAZANEJ przestrzeni procesu - takze nieaktywnej.
 *
 * Wynik trojwartosciowy rozroznia "lisc usuniety", "brak liscia" i "stan niespojny". Wywolujacy (cykl zycia SHM w
 * bws_nowoczesne) zwalnia referencje obiektu WYLACZNIE dla Usuniety/Brak - nigdy przy Blad (lisc moze nadal istniec).
 *
 * Kolejnosc (punkt linearyzacji): wyzerowanie liscia -> uniewaznienie TLB tego VA w AKTYWNEJ przestrzeni. Dla przestrzeni
 * nieaktywnej (bez PCID, CR4.PCIDE = 0) przelaczenie CR3 opuszczajace ja zrzucilo jej wpisy nie-globalne (liscie U nie
 * maja bitu G), wiec invlpg nie jest wymagane; wywolujacy i tak moze je wykonac (nieszkodliwe dla innej przestrzeni).
 *
 * Czysty szablon (bez zaleznosci od jadra): uzywany przez vmm.cpp i test hosta (test_6s4_cykl_shm_host.cpp).
 * Ops:
 *   uint64_t* tabela(uint64_t wpis);      // tablica nizszego poziomu z obecnego wpisu (nullptr = niedostepna)
 *   void uniewaznij(uint64_t va);         // invlpg w aktywnej przestrzeni
 */
#include <stdint.h>

namespace VmmOdmapowanieShm {

inline constexpr uint64_t P = 1ULL << 0;
inline constexpr uint64_t U = 1ULL << 2;
inline constexpr uint64_t PS = 1ULL << 7;
inline constexpr uint64_t SHARED = 1ULL << 9;   // VMM_FLAGA_WSPOLDZIELONA (bit dostepny dla OS)

enum class Wynik : int { Blad = -1, Brak = 0, Usuniety = 1 };

inline unsigned indeks(uint64_t va, unsigned poziom) { return static_cast<unsigned>((va >> (12U + 9U * poziom)) & 511U); }

/* `aktywna`: przestrzen jest zaladowana w CR3 - wtedy uniewaznienie TLB jest WYMAGANE po wyzerowaniu liscia. */
template <class Ops>
Wynik odmapuj(Ops& o, uint64_t* pml4, uint64_t va, bool aktywna) {
    if (!pml4 || (va & 0xFFFULL) != 0 || va < 0x1000ULL || va >= 0x0000800000000000ULL) return Wynik::Blad;
    uint64_t* tab = pml4;
    for (unsigned poziom = 3; poziom >= 1; --poziom) {
        const uint64_t e = tab[indeks(va, poziom)];
        if ((e & P) == 0) return Wynik::Brak;
        if ((e & U) == 0) return Wynik::Blad;                    // mapowanie nadzorcy w oknie SHM: niespojnosc
        if (poziom < 3 && (e & PS) != 0) return Wynik::Blad;     // duza strona: SHM nigdy jej nie tworzy
        tab = o.tabela(e);
        if (!tab) return Wynik::Blad;
    }
    uint64_t& lisc = tab[indeks(va, 0)];
    if ((lisc & P) == 0) return Wynik::Brak;
    if ((lisc & (U | SHARED)) != (U | SHARED)) return Wynik::Blad;   // obcy lisc pod VA SHM: nie zwalniac referencji
    lisc = 0;
    if (aktywna) o.uniewaznij(va);
    return Wynik::Usuniety;
}

}  // namespace VmmOdmapowanieShm
