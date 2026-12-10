/* Faza 6-S.5a-KVM3-V5: WYLACZNIE wariant diagnostyczny v5 (izolowana kopia zrodel, -DBURSZTYN_DIAG_6S5A_R4=1).
 * v5 = v4 + fail-stop inicjalizacji magazynu (V4N-1): po udanej alokacji i nieudanej weryfikacji HHDM ramki sa
 * ZATRZYMANE (nigdy nie zwalniane, nigdy nie zerowane przez odrzucone mapowanie), rejestrator nieuzbrojony, maszyna
 * diagnostyczna zatrzymana (diag6s5ar5_magazyn.h). FORMAT DESKRYPTORA = 4 (te same przesuniecia, magia i wersja co v4 -
 * narzedzia hosta formatu 4 bez zmian); dawne pola zarezerwowane 224..255 nazwane: pa_zatrzymane, strony_zatrzymane,
 * strona_bledu. Identyfikatory R4 zachowane celowo (kompatybilnosc formatu), wariant budowy rozpoznawalny po symbolu
 * diag6s5ar5_zatrzymanie_diagnostyczne.
 * Historia v4:
 * Nakladki v2 (diag6s5a_r) i v3 (diag6s5a_r3) pozostaja bez zmian (artefakty diag v2/v3 odtwarzalne).
 *
 * Zmiana wzgledem v3 (przyczyna awarii KVM-3 v3): magazyn rekordow (8192 x 40 B = 327 680 B) NIE jest juz czescia
 * statycznego obrazu jadra (.bss) - obraz v3 przekraczal granice architektury __kernel_end <= 0xE00000, co wyczerpywalo
 * pule tablic okna obrazu w VMM. W obrazie zostaje maly DESKRYPTOR (256 B: metadane epok + opis magazynu); magazyn jest
 * przydzielany JEDNORAZOWO (diag6s5ar4_uzbroj) z istniejacego alokatora ramek ciaglych PMM, po pelnej inicjalizacji
 * PMM, VMM i HHDM, PRZED uzbrojeniem rejestratora (wewnetrzna, nierejestrujaca sciezka alokatora - bez rekursji),
 * dostepny przez ustalony kontrakt Direct-Map (HHDM: supervisor, RW, NX), weryfikowany w gosciu (efektywne mapowanie
 * kazdej strony) i zatrzymany do konca sesji (nigdy nie zwalniany, nigdy nie zmienia rozmiaru).
 *
 * Semantyka epok bez zmian wzgledem v3:
 *   - pojemnosc 8192 rekordow, BEZ zawijania (po zapelnieniu: tylko 'odrzucone' + liczniki historyczne);
 *   - epoka e konczy sie w punkcie e: zamknij PRZED oknem audytu, otworz PO oknie (zerowany tylko indeks lokalny),
 *     sekwencja globalna monotoniczna, historia przepelnien nigdy nie zerowana;
 *   - gosc nie wie, czy host zapisal migawke (trwalosc weryfikuje host);
 *   - tryb TYLKO_STAN: bez rekordow, liczony tylko licznik 'nieobserwowane';
 *   - zapis z IF = 0; sciezka zapisu NIE alokuje i NIE zwalnia pamieci (tylko odczyt opublikowanego wskaznika).
 * Stan alokacji: BRAK (0, przed uzbrojeniem), GOTOWY (1: magazyn przydzielony, wyzerowany, zweryfikowany, opublikowany),
 * BLAD (2: rejestrator NIE jest uzbrojony; kod_bledu: 1 PMM/VMM niegotowe, 2 brak ramek, 3 brak HHDM dla zakresu,
 * 4 mapowanie strony niezgodne z kontraktem). BLAD wyklucza akceptacje (host: NIEKOMPLETNE).
 * Rodzaje rekordow 1-9 jak w v3. */
#pragma once
#include <stdint.h>

#ifndef BURSZTYN_DIAG_6S5A_R4
#define BURSZTYN_DIAG_6S5A_R4 0
#endif

#if BURSZTYN_DIAG_6S5A_R4
struct Diag6s5aR4Zdarzenie {
    uint64_t numer;     // globalna sekwencja (1-based)
    uint64_t pa;
    uint64_t zrodlo;
    uint64_t cr3;
    uint32_t rodzaj;
    uint32_t poziom;
};
static_assert(sizeof(Diag6s5aR4Zdarzenie) == 40, "Diag6s5aR4Zdarzenie");

constexpr uint64_t DIAG6S5AR4_MAGIA = 0x5A445234504F4B45ULL;   // "EKOP4RDZ"
constexpr uint32_t DIAG6S5AR4_WERSJA = 4;
constexpr uint32_t DIAG6S5AR4_POJEMNOSC = 8192;
constexpr uint64_t DIAG6S5AR4_BRAK_PUNKTU = ~0ULL;
enum : uint32_t {
    DIAG6S5AR4_PMM_PRZYDZIAL = 1, DIAG6S5AR4_PMM_ZADANIE_ZWOLNIENIA = 2, DIAG6S5AR4_VMM_TABLICA = 3,
    DIAG6S5AR4_VMM_TABLICA_ZADANIE_ZWOLNIENIA = 4, DIAG6S5AR4_PMM_CIAGLE = 5, DIAG6S5AR4_PMM_ZADANIE_ZWOLNIENIA_CIAGLEGO = 6,
    DIAG6S5AR4_PMM_PRZYDZIAL_NIEUDANY = 7, DIAG6S5AR4_PMM_WYNIK_ZWOLNIENIA = 8, DIAG6S5AR4_PMM_WYNIK_ZWOLNIENIA_CIAGLEGO = 9
};
enum : uint32_t { DIAG6S5AR4_STAN_OTWARTA = 1, DIAG6S5AR4_STAN_ZAMKNIETA = 2 };
enum : uint32_t { DIAG6S5AR4_TRYB_PELNY = 1, DIAG6S5AR4_TRYB_TYLKO_STAN = 2 };
enum : uint32_t { DIAG6S5AR4_ALOKACJA_BRAK = 0, DIAG6S5AR4_ALOKACJA_GOTOWY = 1, DIAG6S5AR4_ALOKACJA_BLAD = 2 };

/* Magazyn rekordow (poza obrazem jadra). Typ widoczny w DWARF przez wskaznik w deskryptorze: host wyprowadza
 * pojemnosc = sizeof(Diag6s5aR4Magazyn) / sizeof(Diag6s5aR4Zdarzenie) z artefaktu, nie z deklaracji goscia. */
struct Diag6s5aR4Magazyn {
    Diag6s5aR4Zdarzenie zdarzenia[DIAG6S5AR4_POJEMNOSC];
};
constexpr uint64_t DIAG6S5AR4_ROZMIAR_MAGAZYNU = sizeof(Diag6s5aR4Magazyn);
constexpr uint64_t DIAG6S5AR4_STRONY_MAGAZYNU = (DIAG6S5AR4_ROZMIAR_MAGAZYNU + 4095ULL) / 4096ULL;
static_assert(DIAG6S5AR4_ROZMIAR_MAGAZYNU == 327680ULL && DIAG6S5AR4_STRONY_MAGAZYNU == 80ULL, "magazyn v4: 80 stron");

struct Diag6s5aR4Deskryptor {
    uint64_t magia;                 // 0
    uint32_t wersja;                // 8
    uint32_t pojemnosc;             // 12
    uint64_t epoka;                 // 16
    uint64_t punkt_poczatku;        // 24
    uint64_t punkt_konca;           // 32
    uint64_t sekwencja;             // 40
    uint64_t baza_sekwencji;        // 48
    uint64_t zapisane;              // 56
    uint64_t odrzucone;             // 64
    uint64_t odrzucone_lacznie;     // 72
    uint64_t epoki_przepelnione;    // 80
    uint64_t maska_przepelnionych;  // 88
    uint64_t nieobserwowane;        // 96
    uint32_t stan;                  // 104
    uint32_t tryb;                  // 108
    uint32_t uzbrojony;             // 112 (1 wylacznie przy stan_alokacji == GOTOWY)
    uint32_t stan_alokacji;         // 116 BRAK / GOTOWY / BLAD
    uint32_t kod_bledu;             // 120 przy BLAD
    uint32_t rozmiar_rekordu;       // 124 == sizeof(Diag6s5aR4Zdarzenie)
    char punkt_nazwa[64];           // 128
    uint64_t pa_magazynu;           // 192 pierwsza ramka (ciagly zakres PMM)
    Diag6s5aR4Magazyn* magazyn;     // 200 VA w HHDM: BAZA_MAPOWANIA_FIZYCZNEGO + pa_magazynu
    uint64_t rozmiar_magazynu;      // 208 bajty
    uint64_t strony_magazynu;       // 216 liczba ramek 4 KiB
    uint64_t pa_zatrzymane;         // 224 v5: pierwsza ramka przydzialu (0 = brak); ustawiane ZARAZ po alokacji
    uint64_t strony_zatrzymane;     // 232 v5: liczba ramek przydzialu zatrzymanych do konca maszyny
    uint64_t strona_bledu;          // 240 v5: indeks strony, na ktorej weryfikacja odrzucila mapowanie (~0 = n/d)
    uint64_t zarezerwowane;         // 248
};
// uklad deskryptora = kontrakt z narzedziami hosta (uklad_jadra_kvm3 TYPY_DIAG4 / DWARF) - kazde pole
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, magia) == 0, "Diag6s5aR4Deskryptor.magia");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, wersja) == 8, "Diag6s5aR4Deskryptor.wersja");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, pojemnosc) == 12, "Diag6s5aR4Deskryptor.pojemnosc");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, epoka) == 16, "Diag6s5aR4Deskryptor.epoka");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, punkt_poczatku) == 24, "Diag6s5aR4Deskryptor.punkt_poczatku");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, punkt_konca) == 32, "Diag6s5aR4Deskryptor.punkt_konca");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, sekwencja) == 40, "Diag6s5aR4Deskryptor.sekwencja");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, baza_sekwencji) == 48, "Diag6s5aR4Deskryptor.baza_sekwencji");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, zapisane) == 56, "Diag6s5aR4Deskryptor.zapisane");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, odrzucone) == 64, "Diag6s5aR4Deskryptor.odrzucone");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, odrzucone_lacznie) == 72, "Diag6s5aR4Deskryptor.odrzucone_lacznie");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, epoki_przepelnione) == 80, "Diag6s5aR4Deskryptor.epoki_przepelnione");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, maska_przepelnionych) == 88, "Diag6s5aR4Deskryptor.maska_przepelnionych");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, nieobserwowane) == 96, "Diag6s5aR4Deskryptor.nieobserwowane");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, stan) == 104, "Diag6s5aR4Deskryptor.stan");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, tryb) == 108, "Diag6s5aR4Deskryptor.tryb");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, uzbrojony) == 112, "Diag6s5aR4Deskryptor.uzbrojony");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, stan_alokacji) == 116, "Diag6s5aR4Deskryptor.stan_alokacji");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, kod_bledu) == 120, "Diag6s5aR4Deskryptor.kod_bledu");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, rozmiar_rekordu) == 124, "Diag6s5aR4Deskryptor.rozmiar_rekordu");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, punkt_nazwa) == 128, "Diag6s5aR4Deskryptor.punkt_nazwa");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, pa_magazynu) == 192, "Diag6s5aR4Deskryptor.pa_magazynu");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, magazyn) == 200, "Diag6s5aR4Deskryptor.magazyn");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, rozmiar_magazynu) == 208, "Diag6s5aR4Deskryptor.rozmiar_magazynu");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, strony_magazynu) == 216, "Diag6s5aR4Deskryptor.strony_magazynu");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, pa_zatrzymane) == 224, "Diag6s5aR4Deskryptor.pa_zatrzymane");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, strony_zatrzymane) == 232, "Diag6s5aR4Deskryptor.strony_zatrzymane");
static_assert(__builtin_offsetof(Diag6s5aR4Deskryptor, strona_bledu) == 240, "Diag6s5aR4Deskryptor.strona_bledu");
static_assert(sizeof(Diag6s5aR4Deskryptor) == 256, "Diag6s5aR4Deskryptor");

extern "C" Diag6s5aR4Deskryptor g_diag6s5ar4_deskryptor;
extern "C" void diag6s5ar4_uzbroj();
extern "C" void diag6s5ar4_zamknij_epoke(uint64_t numer_punktu, const char* nazwa);
extern "C" void diag6s5ar4_otworz_epoke(uint64_t numer_punktu, uint32_t tryb);

static inline void diag6s5ar4_zapisz(uint32_t rodzaj, uint64_t pa, uint64_t zrodlo, uint32_t poziom) {
    uint64_t fl;
    asm volatile("pushfq; pop %0; cli" : "=r"(fl) :: "memory");
    Diag6s5aR4Deskryptor& b = g_diag6s5ar4_deskryptor;
    if (b.uzbrojony) {   // uzbrojony == 1 tylko po publikacji GOTOWY (magazyn != nullptr, zweryfikowany)
        if (b.tryb != DIAG6S5AR4_TRYB_PELNY) {
            ++b.nieobserwowane;
        } else {
            const uint64_t numer = ++b.sekwencja;
            const uint64_t i = b.zapisane;
            if (i < b.pojemnosc) {
                uint64_t cr3;
                asm volatile("mov %%cr3, %0" : "=r"(cr3));
                Diag6s5aR4Zdarzenie& z = b.magazyn->zdarzenia[i];
                z.pa = pa;
                z.zrodlo = zrodlo;
                z.cr3 = cr3 & ~0xFFFULL;
                z.rodzaj = rodzaj;
                z.poziom = poziom;
                z.numer = numer;
                asm volatile("" ::: "memory");
                b.zapisane = i + 1;
            } else {
                if (b.odrzucone == 0) {
                    ++b.epoki_przepelnione;
                    b.maska_przepelnionych |= 1ULL << (b.epoka < 63 ? b.epoka : 63);
                }
                ++b.odrzucone;
                ++b.odrzucone_lacznie;
            }
        }
    }
    if (fl & (1ULL << 9)) asm volatile("sti" ::: "memory");
}

#define DIAG6S5AR4_POWROT() reinterpret_cast<uint64_t>(__builtin_return_address(0))
#endif
