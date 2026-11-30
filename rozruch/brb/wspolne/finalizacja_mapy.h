/*
 * BRB - Faza 4B: przygotowanie potoku mapy ostatecznej dla Fazy 4C (BEZ wywolania ExitBootServices).
 *
 * Problem (UEFI 2.10, 7.4.6): ExitBootServices wymaga MapKey z OSTATNIEGO GetMemoryMap; kazda alokacja miedzy
 * nimi uniewaznia klucz, a EBS moze zawiesc i wymagac ponowienia. Dlatego wszystkie bufory sa przydzielane
 * WCZESNIEJ, a przebudowa (finalizuj_mape) nie alokuje niczego:
 *   bufor firmware   - (n + zapas) deskryptorow x krok, zapas = max(64, n),
 *   mapa robocza     - (n + zapas) zakresow znormalizowanych,
 *   MBI              - stale tagi + tag 6 dla (n + zapas) wpisow + tag 0 (tag 6 jest OSTATNI - przebudowa w miejscu),
 *   kontrakt         - pola mapa_rozmiar / informacje_rozmiar / zakres INFORMACJE aktualizowane spojnie.
 * Kazda proba: walidacja migawki, normalizacja, kontrola, ze zasoby przejmowane przez jadro nadal leza na
 * deskryptorach ladowarki (inaczej "nowy zakres chroniony") i nie dotykaja NVS, przebudowa tagu 6, aktualizacja
 * i walidacja kontraktu kodem jadra. Stan: MIGAWKA albo KONCOWA_PO_EBS - ten drugi TYLKO, gdy wywolujacy
 * potwierdzi udane EBS z tym samym kluczem (Faza 4C). W Fazie 4B BRB nigdy go nie ustawia; pakiet nie jest
 * "gotowy do przekazania", dopoki stan != KONCOWA_PO_EBS i klucz sie nie zgadza (brak publikacji nieaktualnej
 * migawki jako ostatecznej).
 */
#ifndef BRB_FINALIZACJA_MAPY_H
#define BRB_FINALIZACJA_MAPY_H

#include <stdint.h>

#include "informacje_mb2.h"
#include "kontrakt_natywny.h"
#include "mapa_normalizowana.h"
#include "weryfikacja_informacji.h"

namespace brb {

constexpr uint32_t FINALIZACJA_MAKS_PROB = 4;
constexpr uint32_t FINALIZACJA_MIN_ZAPAS = 64;

enum class StanMapy : uint8_t { Brak = 0, Migawka, KoncowaPoEbs };

struct PlanPojemnosci {
    uint64_t bajty_firmware;     // bufor GetMemoryMap
    uint32_t zakresy;            // pojemnosc mapy roboczej
    uint32_t maks_tag_mapy;      // gorne ograniczenie tagu 6
};

enum class BladFinalizacji : uint8_t {
    Brak = 0,
    BrakDanych,
    ZaDuzoProb,
    KrokZmieniony,            // krok deskryptora poza zakresem przewidzianym przez plan
    PojemnoscFirmware,        // mapa wieksza niz wstepnie przydzielony bufor
    Walidacja,                // waliduj_mape (szczegol: blad_mapy)
    Normalizacja,             // normalizuj_mape (szczegol: blad_normalizacji)
    NowyZakresChroniony,      // zasob przejmowany przez jadro nie lezy juz na deskryptorze ladowarki
    NakladanieNaNvs,
    PojemnoscInformacji,      // tag 6 nie miesci sie w MBI
    Kontrakt,                 // kontrakt po aktualizacji odrzucony przez walidator jadra
};

struct Finalizacja {
    // Bufory (wlasnosc BRB, przydzielone wczesniej).
    uint8_t* bufor_firmware;
    uint64_t pojemnosc_firmware;
    MapaNormalizowana mapa;          // zakresy -> bufor roboczy
    uint8_t* mbi;
    uint32_t pojemnosc_mbi;
    UkladInformacji uklad;           // z serializuj_informacje
    KontraktPamieci::KontraktV1* kontrakt;   // w stronie kontraktu
    const ZakresWlasny* przejmowane; // zasoby, ktore jadro przejmuje (musza byc ladowarka)
    uint32_t liczba_przejmowanych;
    uint64_t krok_planowany;
    // Stan.
    StanMapy stan;
    uint64_t klucz;
    uint32_t proby;
    BladMapy blad_mapy;
    BladNormalizacji blad_normalizacji;
    KontraktPamieci::Blad blad_kontraktu;
};

PlanPojemnosci planuj_pojemnosc(uint32_t deskryptory, uint64_t krok);
// Jedna proba finalizacji z migawki juz zapisanej w bufor_firmware (rozmiar, krok, wersja, klucz z GetMemoryMap).
BladFinalizacji finalizuj_mape(Finalizacja* f, uint64_t rozmiar, uint64_t krok, uint32_t wersja, uint64_t klucz,
                               bool po_udanym_ebs);
bool pakiet_gotowy_do_przekazania(const Finalizacja& f, uint64_t klucz_ebs);
// Faza 4C: po udanym ExitBootServices(klucz_ebs) - Migawka z tym samym kluczem -> KoncowaPoEbs (inaczej false).
bool oznacz_mape_po_ebs(Finalizacja* f, uint64_t klucz_ebs);
const char* opis_bledu_finalizacji(BladFinalizacji b);
const char* nazwa_stanu_mapy(StanMapy s);

}  // namespace brb

#endif
