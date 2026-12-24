/*
 * BRB - menu rozruchu: jeden stan, jedna obsluga klawiatury, odliczania i watchdoga; dwa widoki.
 * Widok tekstowy (konsola UEFI) jest w tym module, graficzny w ekran_graficzny.h. Gdy grafika zawiedzie w dowolnej
 * chwili, menu tekstowe przejmuje ten sam stan: pozycje, pozostaly czas i zatrzymanie odliczania.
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
// Watchdog: 300 s to okres, ktory menedzer rozruchu UEFI ustawia przed startem obrazu (UEFI 2.10, 7.5). Kody 0-0xFFFF
// sa zarezerwowane dla firmware, wiec BRB podaje wlasny ("BRB\0").
constexpr uint32_t MENU_WATCHDOG_S = 300;
constexpr uint64_t MENU_WATCHDOG_KOD = 0x42524200;

enum class UkladMenu : uint8_t { Pelny = 0, Zwarty, Minimalny, Lista };

struct PlanEkranu {
    UkladMenu uklad;
    uint32_t kolumny, wiersze;       // rozmiar konsoli (0 = nieznany)
    uint32_t lewy, szerokosc;        // tlo zaznaczenia, wspolne dla wszystkich pozycji; znacznik lezy na lewo od niego
    uint32_t wciecie;                // od krawedzi tla do numeru i od konca najdluzszej nazwy do krawedzi
    uint32_t w_tytul;                // wiersze ekranu
    uint32_t w_pozycje;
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
    bool grafika;                           // menu zakonczylo sie w widoku graficznym
    bool kursor_ukryty;                     // tylko po grafice: kursor konsoli czeka na przywrocenie
    bool watchdog_uzbrojony;                // BRB samo ustawilo watchdog na MENU_WATCHDOG_S (poprzedni stan nieznany)
};

class EkranGraficzny;

// Czyste obliczenie ukladu; najdluzsza = najdluzsza nazwa w znakach.
PlanEkranu zaplanuj_ekran(uint32_t kolumny, uint32_t wiersze, uint32_t liczba, uint32_t najdluzsza);

WynikMenu menu_rozruchu(EFI_BOOT_SERVICES* bs, EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* wy, EFI_SIMPLE_TEXT_INPUT_PROTOCOL* we,
                        const OpisMenu& opis, bool transliteracja, LogSzeregowy& log, EkranGraficzny* grafika = nullptr);

// Wylacza watchdog, ktory menu samo uzbroilo. Wolane, gdy BRB nie uruchomilo systemu i wraca do firmware.
void wylacz_watchdog_menu(EFI_BOOT_SERVICES* bs, LogSzeregowy& log);

const char* opis_przyczyny(PrzyczynaWyboru p);   // ASCII, do logu
const char* nazwa_ukladu(UkladMenu u);           // ASCII, do logu

// Oproznienie bufora klawiatury, ograniczone (klawisze nacisniete wczesniej, np. w menu firmware).
EFI_STATUS oproznij_klawiature(EFI_SIMPLE_TEXT_INPUT_PROTOCOL* we);

}  // namespace brb

#endif
