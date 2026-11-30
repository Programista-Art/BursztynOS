#pragma once
/* Tarcza: tylko inspekcja. Bufor odmow w RAM, zadnych danych zasobow. */
#include <stdint.h>
#include "pzb.h"
namespace Tarcza {
constexpr uint32_t WERSJA = 1, POJEMNOSC = 64;
enum Wynik : uint64_t { OK = 1, BRAK_UPRAWNIEN = 2, ZLY_BUFOR = 3, ZLA_WERSJA = 4 };
enum Kategoria : uint32_t { SIEC = 1, INSPEKCJA = 2, PLIKI = 3, ZASOB_CHRONIONY = 4, JAWNE_OGRANICZENIE = 5, DELEGACJA = 6, ZMIANA_POLITYKI = 7 };
struct Zdarzenie {
    uint64_t sekwencja, generacja;
    uint32_t pid, pzb, bws, kategoria;
};
struct Migawka {
    uint32_t wersja, liczba;
    uint64_t nadpisane;
    Zdarzenie wpisy[POJEMNOSC];
};
static_assert(sizeof(Zdarzenie) == 32 && sizeof(Migawka) == 2064, "ABI Tarczy");
constexpr bool uprawniony(uint64_t prawa, uint32_t poziom) {
    return poziom <= PZB_ZAUFANE && (prawa & PRAWO_INSPEKCJA_BEZPIECZENSTWA);
}
constexpr bool sieciowy(uint64_t nr) {
    return nr == 11 || nr == 12 || nr == 13 || (nr >= 28 && nr <= 31) ||
           (nr >= 79 && nr <= 83) || nr == 94 || nr == 95;
}
/* Wywolywany w niewywlaszczanym dispatcherze Ring 0, jeden CPU jak BWS 103.
 * Przy SMP potrzebna ta sama synchronizacja co dla pozostalego stanu BWS. */
class Dziennik {
public:
    void dodaj(uint32_t pid, uint64_t gen, uint32_t pzb, uint32_t bws, uint32_t kat) {
        if (sekwencja_ == UINT64_MAX) return; // brak zawijania identyfikatorow
        wpisy_[nastepny_] = {++sekwencja_, gen, pid, pzb, bws, kat};
        nastepny_ = (nastepny_ + 1) % POJEMNOSC;
        if (liczba_ < POJEMNOSC) ++liczba_; else ++nadpisane_;
    }
    void pobierz(Migawka& out) const {
        out = {}; out.wersja = WERSJA; out.liczba = liczba_; out.nadpisane = nadpisane_;
        for (uint32_t i = 0; i < liczba_; ++i)
            out.wpisy[i] = wpisy_[(nastepny_ + POJEMNOSC - liczba_ + i) % POJEMNOSC];
    }
private:
    Zdarzenie wpisy_[POJEMNOSC]{};
    uint64_t sekwencja_ = 0, nadpisane_ = 0;
    uint32_t nastepny_ = 0, liczba_ = 0;
};
extern Dziennik dziennik;
void rejestruj(const proces_t& proces,uint32_t kategoria);
}
