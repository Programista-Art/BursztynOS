/*
 * BRB - czesci wspolne widokow menu (tekstowego i graficznego): stan menu, skladanie wierszy, teksty.
 * Stan ma jednego wlasciciela - petle w menu_rozruchu.cpp. Widoki tylko go czytaja.
 */
#ifndef BRB_UEFI_MENU_WIDOK_H
#define BRB_UEFI_MENU_WIDOK_H

#include "menu_rozruchu.h"
#include "../wspolne/konfiguracja.h"
#include "../wspolne/utf8.h"
#include "../wspolne/wersja.h"

namespace brb {

struct StanMenu {
    const OpisMenu& opis;
    uint32_t wybrana;
    uint32_t pozostalo_s;    // ten sam licznik decyduje o automatycznym starcie i o tym, co widac na ekranie
    bool wstrzymane;         // odliczanie zatrzymane strzalka
};

constexpr uint32_t POJEMNOSC_WIERSZA = 160;      // CHAR16 na jeden wiersz (z CR LF i NUL)
constexpr uint32_t MAKS_TEKST = 120;             // najdluzszy wiersz menu

inline constexpr char TYTUL_MENU[] = "BURSZTYN OS";
// Skrot widoczny dla uzytkownika: BPR = Bursztynowy Program Rozruchowy. Nazwy wewnetrzne, pliki i kody pozostaja "BRB".
#define BPR_STOPKA(rozdzielacz) "BPR " BRB_WERSJA_TEKST rozdzielacz "UEFI"

// Wiersz skladany w UCS-2 juz po transliteracji: n = liczba znakow.
struct Wiersz {
    char16_t b[POJEMNOSC_WIERSZA];
    uint32_t n = 0;
    Wiersz() { b[0] = 0; }
    void znak(char16_t c) {
        if (n < MAKS_TEKST) { b[n++] = c; b[n] = 0; }
    }
    void ascii(const char* t) { while (*t) znak(char16_t(static_cast<unsigned char>(*t++))); }
    void liczba(uint32_t v) {
        if (v >= 10) liczba(v / 10);
        znak(char16_t(u'0' + v % 10));
    }
    void dopelnij(uint32_t do_ilu) { while (n < do_ilu && n < MAKS_TEKST) znak(u' '); }
    // Tekst UTF-8 w najwyzej 'maks' kolumnach; dluzszy konczy sie wielokropkiem "...".
    void utf8(const char* t, uint32_t maks, bool translit) {
        char16_t x[POJEMNOSC_WIERSZA];
        const WynikUtf8 w = utf8_na_ucs2(t, dlugosc_tekstu(t, POJEMNOSC_WIERSZA * 4), x, POJEMNOSC_WIERSZA);
        if (translit) transliteruj_ascii(x, POJEMNOSC_WIERSZA);
        const uint32_t m = uint32_t(w.zapisane);
        const bool skrot = m > maks || w.obciete;
        const uint32_t ile = !skrot ? m : (maks > 3 ? maks - 3 : maks);
        for (uint32_t i = 0; i < ile && i < m; ++i) znak(x[i]);
        if (skrot && maks > 3) ascii("...");
    }
};

// Komunikat po wyborze, wspolny dla obu widokow; wielokropek dopisuje widok (konsola firmware nie ma U+2026).
inline void zloz_uruchamianie(Wiersz& w, RodzajWpisu rodzaj, const char* nazwa, bool translit) {
    switch (rodzaj) {
        case RodzajWpisu::Instalator: w.utf8("Uruchamianie instalatora", MAKS_TEKST, translit); return;
        case RodzajWpisu::UruchomPonownie: w.utf8("Ponowne uruchamianie", MAKS_TEKST, translit); return;
        case RodzajWpisu::Wylacz: w.utf8("Wyłączanie", MAKS_TEKST, translit); return;
        default: break;
    }
    // Nazwa z BRB.CFG: "Uruchom Bursztyn OS" -> "Uruchamianie Bursztyn OS".
    const char* const czasownik = "Uruchom ";
    uint32_t i = 0;
    while (czasownik[i] && nazwa[i] == czasownik[i]) ++i;
    w.ascii("Uruchamianie ");
    w.utf8(czasownik[i] || !nazwa[i] ? nazwa : nazwa + i, MAKS_TEKST - w.n - 1, translit);
}

}  // namespace brb

#endif
