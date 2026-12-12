#pragma once
/*
 * Bursztyn OS - Faza 6-S.5a-FAIL-PREP: WYLACZNIE warianty diagnostyczne sciezek awaryjnych.
 *
 * Jeden artefakt = jeden scenariusz (makro BURSZTYN_DIAG_6S5A_F_SCENARIUSZ):
 *   1 = F-H1  porazka InicjalizujVMM w etapie 7 (walidacja HHDM PO zapisie CR3),
 *   4 = F-H4  odmowa sanityzacji PMM (kod 6 ZATRZYMANA_BEZ_SANITYZACJI) dla jednej dedykowanej ramki,
 *   7 = F-DMA niepotwierdzone wyciszenie urzadzenia VirtIO-RNG (zadanie resetu bez obserwowanego statusu 0).
 * Latka (zastosuj_latke_f.py) wstawia WYLACZNIE punkty wybranego scenariusza; budowa produkcyjna tego pliku nie widzi.
 * Wstrzykniecie nie jest aktywowane z Ring 3 ani z konfiguracji uruchomieniowej: uzbraja je wylacznie kod scenariusza
 * jadra (F-H4, F-DMA) albo stala kompilacji (F-H1).
 *
 * Rekord dowodowy: 64 slowa 64-bit (brak dopelnien, staly uklad, odczyt hosta po zatrzymaniu VM). Wartosci sa
 * TWIERDZENIAMI JADRA - host porownuje je z niezaleznie odczytanym stanem (rejestry, bitmapa PMM, struktury
 * produkcyjne, stan urzadzenia QEMU). Rozbieznosc = odrzucenie.
 */
#include <stdint.h>
/* Generowany przez zastosuj_latke_f.py WYLACZNIE w kopii diagnostycznej: BURSZTYN_DIAG_6S5A_F = 1 i scenariusz. */
#include "diag6s5af_scenariusz.h"

#define DIAG6S5AF_FH1 1
#define DIAG6S5AF_FH4 4
#define DIAG6S5AF_FDMA 7

#if !defined(BURSZTYN_DIAG_6S5A_F) || BURSZTYN_DIAG_6S5A_F != 1 || !defined(BURSZTYN_DIAG_6S5A_F_SCENARIUSZ)
#error "6-S.5a-FAIL-PREP: brak BURSZTYN_DIAG_6S5A_F_SCENARIUSZ"
#endif
#if BURSZTYN_DIAG_6S5A_F_SCENARIUSZ != DIAG6S5AF_FH1 && BURSZTYN_DIAG_6S5A_F_SCENARIUSZ != DIAG6S5AF_FH4 && \
    BURSZTYN_DIAG_6S5A_F_SCENARIUSZ != DIAG6S5AF_FDMA
#error "6-S.5a-FAIL-PREP: nieznany scenariusz"
#endif

#define DIAG6S5AF_MAGIA 0x31504552504C4146ULL   /* bajty little-endian: "FALPREP1" */
#define DIAG6S5AF_WERSJA 1ULL
#define DIAG6S5AF_SLOW 64

struct Diag6s5aFDowod {
    uint64_t magia;
    uint64_t wersja;
    uint64_t scenariusz;
    uint64_t slowa;          // DIAG6S5AF_SLOW
    uint64_t p[DIAG6S5AF_SLOW];
};
static_assert(sizeof(Diag6s5aFDowod) == 8 * (4 + DIAG6S5AF_SLOW), "uklad rekordu dowodowego");

/* ----------------------------------------------------------------------------------------- F-H1 (indeksy p[]) */
enum : unsigned {
    FH1_CR3_ODCZYTY = 0,      // liczba odczytow CR3 przez Ops (zapisane pierwsze 4)
    FH1_CR3_ODCZYT0 = 1,      // .. 4
    FH1_CR3_ZAPISY = 5,       // liczba zapisow CR3 przez Ops (zapisane pierwsze 4)
    FH1_CR3_ZAPIS0 = 6,       // .. 9
    FH1_HHDM_PROBY = 10,      // wywolania hhdm_czytelny
    FH1_WSTRZYKNIECIA = 11,   // wstrzykniecia (oczekiwany wpis PML4[0] znieksztalcony)
    FH1_HHDM_V0 = 12,         // PML4[0] odczytany PRZEZ HHDM w nowym CR3
    FH1_ST_PML4_0 = 13,       // PML4[0] przez okno obrazu (rzeczywista wartosc oczekiwana)
    FH1_OCZEKIWANY_WSTRZ = 14,// oczekiwanie po wstrzyknieciu (ST ^ maska)
    FH1_HHDM_V256 = 15,
    FH1_ST_PML4_256 = 16,
    FH1_PUB_WP = 17,          // liczniki wywolan publikacji (oczekiwane 0)
    FH1_PUB_STRAZNIK = 18,
    FH1_PUB_GOTOWOSC = 19,
    FH1_PUB_HHDM_PMM = 20,
    FH1_ZGLOS_GOTOWOSC = 21,
    FH1_WOLNE_PRZY_WSTRZ = 22,   // pmm_pobierz_wolne_ramki() w chwili wstrzykniecia
    FH1_ODMOWY_PRZY_WSTRZ = 23,  // g_odmowy_sanityzacji
    FH1_ZATRZYMANE_PRZY_WSTRZ = 24,
    FH1_DIRECT_MAP_PRZY_WSTRZ = 25,
    FH1_VMM_GOTOWY_PRZY_WSTRZ = 26,
    FH1_PA_PML4 = 27,         // PA bazowego PML4 (nowy CR3)
    FH1_HHDM_WYNIK = 28,      // 0 = hhdm_czytelny zwrocil false, 1 = true
};
#define DIAG6S5AF_FH1_MASKA 0x200ULL   /* bit 9 (AVL, ignorowany przez MMU): oczekiwanie nigdy nie jest rowne odczytowi */

/* ----------------------------------------------------------------------------------------- F-H4 (indeksy p[]) */
enum : unsigned {
    FH4_ETAP = 0,             // postep scenariusza (1 przydzial, 2 wzorzec, 3 zwolnienie, 4 kontrola, 5 koniec)
    FH4_PA = 1,               // dedykowana ramka (uzbrojona)
    FH4_ZIARNO = 2,           // ziarno wzorca
    FH4_WYNIK = 3,            // kod WynikZwolnieniaRamki zwrocony przez PmmZwolnijRamke
    FH4_SKUTEK = 4,           // WlasnoscRamek::Skutek
    FH4_PROBY_WLASCICIELA = 5,// wywolania zwolnienia przez wlasciciela (oczekiwane 1)
    FH4_TRAFIENIA = 6,        // trafienia wstrzykniecia w decyzji sanityzacji (oczekiwane 1)
    FH4_WEJSCIA_PA = 7,       // wejscia PmmZwolnijRamke/PmmZwolnijCiagleRamki obejmujace PA (obserwacja, oczekiwane 1)
    FH4_WOLNE_PRZED = 8,
    FH4_WOLNE_PO = 9,
    FH4_ODMOWY_PRZED = 10,
    FH4_ODMOWY_PO = 11,
    FH4_ZATRZYMANE_PRZED = 12,
    FH4_ZATRZYMANE_PO = 13,
    FH4_DECYZJA_PO = 14,      // g_ostatnia_decyzja po odmowie
    FH4_BLEDNA_PO = 15,       // g_ostatnia_bledna_pa po odmowie
    FH4_WZORZEC_OK = 16,      // twierdzenie jadra: wzorzec nienaruszony po odmowie
    FH4_KONTROLNE = 17,       // liczba przydzialow kontrolnych
    FH4_KOLIZJE = 18,         // przydzial kontrolny == PA (oczekiwane 0)
    FH4_KONTROLNE_ZWOLNIONE = 19,
    FH4_WOLNE_PO_KONTROLI = 20,
    FH4_BILANS_ZWOLNIONE = 21,
    FH4_BILANS_ZACHOWANE = 22,
    FH4_TERMINALNY = 23,      // rekord wlasciciela terminalny (1)
    FH4_RAMKA_WOLNA_PO = 24,  // twierdzenie: CzyRamkaWolna(PA) po odmowie (oczekiwane 0)
    FH4_SANITYZACJE_PA = 25,  // wywolania zeruj_przez_hhdm obejmujace PA (obserwacja, oczekiwane 0)
};
#define DIAG6S5AF_FH4_KONTROLNE 64

/* ----------------------------------------------------------------------------------------- F-DMA (indeksy p[]) */
enum : unsigned {
    FD_ETAP = 0,
    FD_DEV = 1,               // adres VirtioPciDevice (uzbrojony)
    FD_BDF = 2,               // bus<<16 | slot<<8 | func
    FD_STATUS_PRZED = 3,      // status urzadzenia przed uzbrojeniem (rzeczywisty odczyt)
    FD_RNG_PA = 4, FD_RNG_STRONY = 5, FD_RNG_STAN_PRZED = 6,
    FD_VQ_PA = 7, FD_VQ_STRONY = 8, FD_VQ_STAN_PRZED = 9,
    FD_ZADANIA_RESETU = 10,   // zapisy statusu 0 do uzbrojonego urzadzenia po uzbrojeniu (zadanie, nie potwierdzenie)
    FD_ODCZYTY_MASKOWANE = 11,// odczyty statusu zastapione wartoscia sprzed resetu (wstrzykniecie)
    FD_WYNIK_RESETU = 12,     // virtio_rng_reset(): 1 = true, 0 = false
    FD_HAS_ERROR_PO = 13, FD_INITIALIZED_PO = 14,
    FD_WYNIK_ZWOLNIJ = 15,    // virtio_dma_zwolnij(dev, &rng.dma): 1 = true, 0 = false
    FD_TERMINALNY_PO = 16, FD_ZATRZYMANYCH_PO = 17,
    FD_PARK0_PA = 18, FD_PARK0_STAN = 19, FD_PARK0_WYNIK = 20,
    FD_WEJSCIA_ZAKRESOW = 21, // wejscia PmmZwolnij* przecinajace zakresy rng/vq (obserwacja, oczekiwane 0)
    FD_BEZ_WYCISZENIA_PRZED = 22, FD_BEZ_WYCISZENIA_PO = 23,
    FD_PRZYDZIAL_PO_TERMINALNYM = 24,   // virtio_dma_przydziel na urzadzeniu terminalnym: 1 = przyjety (blad)
    FD_WOLNE_PRZED = 25, FD_WOLNE_PO = 26,
    FD_DMA_AKTYWNE_PO = 27,   // dev->dma_moze_byc_aktywne po scenariuszu
    FD_RNG_STAN_PO = 28, FD_VQ_STAN_PO = 29, FD_RNG_PA_PO = 30,
    FD_VQ = 31,               // adres VirtQueue
    FD_STATUS_OSTATNI_ZAPIS = 32,   // ostatnia wartosc zapisana do statusu uzbrojonego urzadzenia
    FD_ZAPISY_STATUSU = 33,         // wszystkie zapisy statusu uzbrojonego urzadzenia po uzbrojeniu
    FD_SANITYZACJE_ZAKRESOW = 34,   // wywolania zeruj_przez_hhdm przecinajace zakresy (obserwacja, oczekiwane 0)
};

extern "C" {
extern volatile Diag6s5aFDowod g_diag6s5af_dowod;
/* F-H4 / F-DMA: uzbrojenie (zapisywane WYLACZNIE przez kod scenariusza w kernel.cpp; 0 = rozbrojone). */
extern volatile uint64_t g_diag6s5af_pa;           // F-H4: dokladnie jedna ramka
extern volatile uint64_t g_diag6s5af_zakres_pa[2]; // F-DMA: obserwowane zakresy (rng, vq)
extern volatile uint64_t g_diag6s5af_zakres_n[2];
extern const void* volatile g_diag6s5af_urzadzenie; // F-DMA: dokladnie jedno urzadzenie
}
