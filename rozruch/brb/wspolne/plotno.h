/*
 * BRB - plotno: ograniczone rysowanie po zwalidowanym buforze ramki XRGB8888 (logika niezalezna od firmware).
 *
 * Kazda operacja jest najpierw przycinana do [0, szer) x [0, wys) w arytmetyce 64-bitowej; poza tym prostokatem nie
 * powstaje zaden zapis. Bufor ramki nigdy nie jest odczytywany (pamiec karty bywa bardzo wolna): krawedzie glifow sa
 * mieszane z kolorem tla podanym przez wywolujacego. Brak alokacji i buforow posrednich.
 */
#ifndef BRB_PLOTNO_H
#define BRB_PLOTNO_H

#include <stdint.h>

namespace brb {

struct Glif {
    uint32_t poczatek;          // bajt w Czcionka::piksele
    uint8_t szer, wys;          // maska 4-bitowa
    int8_t x;                   // lewa krawedz wzgledem piora
    int8_t gora;                // gorna krawedz nad linia bazowa
    uint16_t krok;              // przesuniecie piora w 1/64 px
};

struct Czcionka {
    const uint16_t* znaki;      // rosnaco
    const Glif* glify;
    uint32_t liczba;
    const uint8_t* piksele;
    uint32_t rozmiar;
    int32_t gora, dol;          // zasieg nad i pod linia bazowa
};

struct Maska {
    const uint8_t* piksele;     // 4 bity na piksel, wiersze wyrownane do bajtu
    uint32_t szer, wys;
};

// Zasoby wkompilowane; dane ma wylacznie plotno.cpp (zasoby_grafiki_dane.h).
namespace zasoby {
extern const Maska LOGO;
extern const Czcionka MALA, SREDNIA, DUZA;
}

struct Plotno {
    volatile uint32_t* piksele;
    uint32_t szer, wys;
    uint32_t krok;              // piksele na wiersz (>= szer)
};

constexpr uint32_t PLOTNO_MAKS_SKALA = 4;

void rysuj_prostokat(const Plotno& p, int32_t x, int32_t y, int32_t szer, int32_t wys, uint32_t kolor);

// Tekst UCS-2. Znak spoza czcionki jest rysowany jako '?'. y = linia bazowa. Zwraca szerokosc w pikselach.
uint32_t rysuj_tekst(const Plotno& p, const Czcionka& c, uint32_t skala, int32_t x, int32_t y, const char16_t* t, uint32_t n,
                     uint32_t kolor, uint32_t tlo);
uint32_t szerokosc_tekstu(const Czcionka& c, uint32_t skala, const char16_t* t, uint32_t n);

// Maska 4-bitowa zmniejszona usrednianiem do wysokosci 'wys' (najwyzej rozmiar zrodlowy), z zachowaniem proporcji.
uint32_t szerokosc_maski(const Maska& m, uint32_t wys);
void rysuj_maske(const Plotno& p, const Maska& m, int32_t x, int32_t y, uint32_t wys, uint32_t kolor, uint32_t tlo);

const Glif* znajdz_glif(const Czcionka& c, char16_t z);       // nullptr: brak znaku
bool czcionka_poprawna(const Czcionka& c);                    // granice masek, porzadek znakow, obecnosc '?'
bool zasoby_grafiki_poprawne();                               // wszystkie czcionki i suma danych

}  // namespace brb

#endif
