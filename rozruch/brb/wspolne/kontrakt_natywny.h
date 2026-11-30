/*
 * BRB - Faza 4B: budowa wewnetrznego kontraktu natywnego KontraktV1 (jadro/mm/kontrakt_pamieci.h - TA SAMA
 * struktura, wersja 1, 2408 B, bez zmian ukladu) i jego weryfikacja KODEM JADRA.
 *
 * Kontrakt opisuje: zrodlo (ZRODLO_NATYWNE_64), rzeczywisty PA podkladu, stala baze VA, rozmiar obrazu, segmenty
 * z uprawnieniami, CR3 tablic przejscia, mape (tag 6 wewnatrz MBI), MBI oraz zakresy wlasnosci z czasem zycia.
 * Zakresy dodawane zawsze: OBRAZ_JADRA (trwale) i INFORMACJE_ROZRUCHU (trwale, dostep tozsamosciowy). Pozostale -
 * z listy wywolujacego (tablice, odzyskiwalne: kontrakt/stos/kod/GDT/IDT/IST, moduly, framebuffer).
 *
 * Weryfikacja (weryfikuj_kontrakt_jadrem) wywoluje funkcje jadra, nie BRB:
 *   KontraktPamieci::przyjmij_kontrakt_natywny  - z tlumaczeniem VA przez ZBUDOWANE tablice przejscia, czytanymi
 *                                                wylacznie w zakresach kontraktu (jak pmm.cpp) - pierwszy odczyt RSI,
 *   KontraktPamieci::klasyfikuj_wobec_mapy_mb2   - OBRAZ/TABLICE/ODZYSKIWALNY w calosci na typie 1 mapy z MBI,
 *   ObrazJadra::tozsamosc_bezpieczna             - MBI i moduly tozsamosciowe w planie bazowym jadra po VMM,
 *   KontraktPamieci::zasob_tozsamosciowy         - mapa i MBI czytelne przed VMM.
 * Oczekiwany obraz: w BRB z planu ELF (segmenty), w testach hosta - z symboli linkera jadra (nm, niezaleznie).
 */
#ifndef BRB_KONTRAKT_NATYWNY_H
#define BRB_KONTRAKT_NATYWNY_H

#include <stdint.h>

#include "../../../jadro/mm/kontrakt_pamieci.h"

namespace brb {

struct ZasobKontraktu {
    uint64_t pa;
    uint64_t dlugosc;
    uint32_t rodzaj;     // KontraktPamieci::Rodzaj
    uint32_t zycie;      // KontraktPamieci::CzasZycia
    uint32_t flagi;      // KontraktPamieci::FlagaZakresu
};

struct DaneKontraktu {
    const ObrazJadra::Uklad* uklad;
    uint64_t cr3;
    uint64_t mbi_pa;
    uint64_t mbi_rozmiar;
    uint64_t mapa_pa;         // PA tagu 6 (wewnatrz MBI)
    uint64_t mapa_rozmiar;    // rozmiar tagu 6
    const ZasobKontraktu* zasoby;
    uint32_t liczba_zasobow;
};

enum class BladKontraktu : uint8_t {
    Brak = 0,
    BrakDanych,
    ZaDuzoZakresow,
    Walidacja,            // KontraktPamieci::waliduj (szczegol: blad_jadra)
    Przyjecie,            // przyjmij_kontrakt_natywny (szczegol: blad_jadra)
    PokrycieRam,          // klasyfikuj_wobec_mapy_mb2 (szczegol: blad_jadra, adres)
    TozsamoscPoVmm,       // tozsamosc_bezpieczna
    NieczytelnyPrzedVmm,  // zasob_tozsamosciowy(mapa / MBI)
};

struct WynikKontraktu {
    BladKontraktu blad;
    KontraktPamieci::Blad blad_jadra;
    uint64_t adres;
};

BladKontraktu zbuduj_kontrakt(const DaneKontraktu& d, KontraktPamieci::KontraktV1* k, KontraktPamieci::Blad* blad_jadra);

// Dostep do pamieci fizycznej dla weryfikacji (BRB: tozsamosc UEFI; testy: symulacja).
struct DostepKontraktu {
    const uint8_t* (*czytaj)(void* kontekst, uint64_t pa, uint64_t n);
    void* kontekst;
};

// pa_kontraktu - gdzie kontrakt LEZY (czytany przez dostep, jak RSI). cr3 - korzen tablic przejscia.
WynikKontraktu weryfikuj_kontrakt_jadrem(uint64_t pa_kontraktu, uint64_t cr3, const KontraktPamieci::OczekiwanyObraz& ocz,
                                         const DostepKontraktu& d, KontraktPamieci::KontraktV1* kopia);

// Oczekiwany obraz z ukladu (BRB, bez symboli linkera).
KontraktPamieci::OczekiwanyObraz oczekiwany_z_ukladu(const ObrazJadra::Uklad& u);
const char* opis_bledu_kontraktu(BladKontraktu b);

}  // namespace brb

#endif
