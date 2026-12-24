/*
 * BRB - menu rozruchu na konsoli tekstowej UEFI: uklad ekranu, rysowanie i klawiatura.
 *
 * Modul nie zna BRB.CFG ani sposobu uruchamiania: dostaje nazwy wpisow i indeks domyslny, zwraca indeks wybrany.
 * Zasada: wykonywana jest zawsze pozycja podswietlona (przed kazdym powrotem podswietlenie == wynik).
 *
 * Uklad zalezy od rozmiaru zgloszonego przez QueryMode dla BIEZACEGO trybu. BRB nie wywoluje SetMode: na konsoli
 * graficznej zmiana trybu tekstowego moze zmienic tryb GOP. Gdy rozmiar jest nieznany albo za maly, albo gdy
 * zawodzi ClearScreen/SetCursorPosition/OutputString, menu przechodzi na liste wypisywana wiersz po wierszu.
 */
#ifndef BRB_UEFI_MENU_ROZRUCHU_H
#define BRB_UEFI_MENU_ROZRUCHU_H

#include "uefi_typy.h"
#include "../wspolne/log_szeregowy.h"

namespace brb {

constexpr uint32_t MENU_MAKS_POZYCJI = 16;       // = CFG_MAKS_WPISOW (static_assert w program.cpp)
constexpr uint32_t MENU_MIN_KOLUMNY = 32;        // ponizej: lista wiersz po wierszu
constexpr uint32_t MENU_MAKS_KOLUMNY = 1000;     // wartosci spoza zakresu = firmware zglasza bzdury
constexpr uint32_t MENU_MAKS_PUSTYCH = 64;       // pobudzenia bez uzytecznego klawisza (dotychczasowy limit)
constexpr uint32_t MENU_WATCHDOG_S = 300;        // UEFI 2.10, 3.1.2: watchdog ustawiany przez firmware przed startem obrazu

enum class UkladMenu : uint8_t { Pelny = 0, Zwarty, Minimalny, Lista };

struct PlanEkranu {
    UkladMenu uklad;
    uint32_t kolumny, wiersze;       // rozmiar konsoli (0 = nieznany)
    uint32_t lewy, szerokosc;        // panel pozycji
    uint32_t w_tytul;                // wiersze ekranu
    uint32_t w_pozycje;
    uint32_t odstep;                 // wiersze na pozycje: 1 albo 2
    uint32_t widoczne;               // ile pozycji miesci sie naraz (>= 1)
    uint32_t w_start, w_pomoc, w_stopka;
};

struct OpisMenu {
    const char* nazwy[MENU_MAKS_POZYCJI];   // UTF-8
    uint32_t liczba;
    uint32_t domyslna;
    uint32_t limit_czasu_s;                 // istniejacy klucz limit_czasu z BRB.CFG
};

enum class PrzyczynaWyboru : uint8_t { LimitCzasu = 0, Enter, Cyfra, BrakZdarzen, BrakKlawiatury, BladKlawiatury };

struct WynikMenu {
    uint32_t wybor;
    PrzyczynaWyboru przyczyna;
    bool nawigacja;                         // uzytkownik uzyl strzalek (odliczanie zatrzymane)
    PlanEkranu plan;                        // uklad na koniec (Lista takze po awarii konsoli)
};

// Czyste obliczenie ukladu; najdluzsza = najdluzsza nazwa w znakach.
PlanEkranu zaplanuj_ekran(uint32_t kolumny, uint32_t wiersze, uint32_t liczba, uint32_t najdluzsza);

WynikMenu menu_rozruchu(EFI_BOOT_SERVICES* bs, EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* wy, EFI_SIMPLE_TEXT_INPUT_PROTOCOL* we,
                        const OpisMenu& opis, bool transliteracja, LogSzeregowy& log);

const char* opis_przyczyny(PrzyczynaWyboru p);   // ASCII, do logu
const char* nazwa_ukladu(UkladMenu u);           // ASCII, do logu

// Oproznienie bufora klawiatury, ograniczone (klawisze nacisniete wczesniej, np. w menu firmware).
EFI_STATUS oproznij_klawiature(EFI_SIMPLE_TEXT_INPUT_PROTOCOL* we);

}  // namespace brb

#endif
