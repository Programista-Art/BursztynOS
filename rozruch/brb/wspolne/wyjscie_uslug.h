/*
 * BRB - Faza 4C.1: ograniczona maszyna stanow zakonczenia uslug rozruchowych UEFI (ExitBootServices).
 *
 * UEFI 2.10, 7.4.6 (EFI_BOOT_SERVICES.ExitBootServices): MapKey musi pochodzic z OSTATNIEGO GetMemoryMap; przy
 * nieaktualnym kluczu firmware zwraca EFI_INVALID_PARAMETER i program ladujacy musi ponownie pobrac mape i ponowic
 * wywolanie. Po PIERWSZEJ probie (takze nieudanej) firmware mogl czesciowo wylaczyc uslugi - specyfikacja pozwala
 * wtedy wylacznie na GetMemoryMap i ExitBootServices. Po udanym EBS nie wolno wolac ZADNEJ uslugi rozruchowej.
 *
 * Polityka BRB (scislejsza): maszyna stanow dostaje TYLKO dwa wskazniki uslug firmware (pobierz_mape,
 * zakoncz_uslugi) - strukturalnie nie moze wywolac innej uslugi. Przebudowa pakietu i weryfikacja to funkcje
 * pracujace wylacznie na pamieci wstepnie przydzielonej przez BRB (bez alokacji, bez logowania przez firmware),
 * ograniczone czasowo (petle z niezmiennikami postepu - faza-4b §18). Kazda iteracja: GetMemoryMap -> przebudowa
 * (normalizacja, tag 6 MBI, kontrakt) -> niezalezna weryfikacja -> ExitBootServices(klucz TEJ mapy).
 *   EFI_SUCCESS            -> UslugiZakonczone (mapa ostateczna = mapa tej iteracji),
 *   EFI_INVALID_PARAMETER  -> ponowienie (nowa mapa, przebudowa WSZYSTKICH pol zaleznych),
 *   inny blad / limit prob -> Terminalny,
 *   blad przed pierwsza proba EBS -> PrzedEbs (wywolujacy moze bezpiecznie posprzatac i wrocic do firmware).
 * Limit: EBS_MAKS_PROB = 4 wywolania ExitBootServices lacznie.
 */
#ifndef BRB_WYJSCIE_USLUG_H
#define BRB_WYJSCIE_USLUG_H

#include <stdint.h>

namespace brb {

constexpr uint32_t EBS_MAKS_PROB = 4;
constexpr uint64_t EBS_STATUS_SUKCES = 0;
constexpr uint64_t EBS_STATUS_ZLY_PARAMETR = 0x8000000000000002ULL;   // EFI_INVALID_PARAMETER

struct UslugiWyjscia {
    // GetMemoryMap do bufora wstepnie przydzielonego przez BRB (pojemnosc zna kontekst). Zwraca EFI_STATUS.
    uint64_t (*pobierz_mape)(void* kontekst, uint64_t* rozmiar, uint64_t* klucz, uint64_t* krok, uint32_t* wersja);
    // ExitBootServices(ImageHandle, klucz). Zwraca EFI_STATUS.
    uint64_t (*zakoncz_uslugi)(void* kontekst, uint64_t klucz);
    // Przebudowa pakietu z migawki w buforze (tylko pamiec BRB, bez uslug firmware). false = blad.
    bool (*przebuduj)(void* kontekst, uint64_t rozmiar, uint64_t krok, uint32_t wersja, uint64_t klucz, uint32_t* szczegol);
    // Niezalezna weryfikacja przebudowanego pakietu (tylko pamiec). false = blad.
    bool (*weryfikuj)(void* kontekst, uint32_t* szczegol);
    void* kontekst;
};

enum class StanWyjscia : uint8_t {
    PrzedEbs = 0,        // zadna proba EBS nie nastapila - firmware nienaruszony, dozwolone sprzatanie
    Terminalny,          // po co najmniej jednej probie EBS - wylacznie deterministyczne zatrzymanie
    UslugiZakonczone,    // EBS udane - zadnych uslug rozruchowych
};

enum class BladWyjscia : uint8_t {
    Brak = 0,
    BrakDanych,
    PobranieMapy,        // GetMemoryMap zwrocilo blad (np. bufor za maly - pojemnosc wstepna przekroczona)
    Przebudowa,          // finalizacja mapy/MBI/kontraktu odrzucona (szczegol: BladFinalizacji)
    Weryfikacja,         // niezalezna weryfikacja odrzucila pakiet
    EbsOdrzucone,        // ExitBootServices zwrocilo blad inny niz EFI_INVALID_PARAMETER
    LimitProb,           // EBS_MAKS_PROB odrzucen klucza
};

struct WynikWyjscia {
    StanWyjscia stan;
    BladWyjscia blad;
    uint64_t status;             // ostatni status firmware
    uint32_t proby_ebs;          // liczba wywolan ExitBootServices
    uint32_t pobrania_mapy;      // liczba wywolan GetMemoryMap
    uint32_t odrzucenia_klucza;  // liczba EFI_INVALID_PARAMETER z EBS
    uint32_t szczegol;           // kod szczegolowy przebudowy/weryfikacji
    uint64_t klucz;              // klucz mapy ostatniej iteracji (przy sukcesie: klucz udanego EBS)
    uint64_t rozmiar, krok;
    uint32_t wersja;
};

WynikWyjscia zakoncz_uslugi_rozruchowe(const UslugiWyjscia& u, uint32_t maks_prob = EBS_MAKS_PROB);
const char* opis_bledu_wyjscia(BladWyjscia b);
const char* nazwa_stanu_wyjscia(StanWyjscia s);

}  // namespace brb

#endif
