/* Faza 6-S.5a-KVM3-V6: WYLACZNIE wariant diagnostyczny v6 (izolowana kopia zrodel, -DBURSZTYN_DIAG_6S5A_R6=1).
 * Nakladki v2..v5 (diag6s5a_r, _r3, _r4, _r5) pozostaja bez zmian (artefakty historyczne odtwarzalne, format 4 czytany
 * oryginalnymi narzedziami).
 *
 * FORMAT ZDARZEN = 5 (nowa tozsamosc: magia "EKOP5RDZ", wersja 5, typy Diag6s5aR6*, symbol g_diag6s5ar6_deskryptor).
 * Uklad deskryptora (256 B) i rekordu (40 B) bajtowo jak w formacie 4 - zmienia sie SEMANTYKA rekordow zwolnienia:
 *   v4/v5: opakowania void ZwolnijRamke/ZwolnijCiagleRamki; wynik WNIOSKOWANY z bitmapy PMM (rodzaje 8/9: 1/0, liczba ramek);
 *   v6:    opakowania RZECZYWISTEJ sciezki PmmZwolnijRamke / PmmZwolnijCiagleRamki (produkcja zwraca jawny wynik);
 *          rodzaje 10/11 niosa KOD WynikZwolnieniaRamki (0 ZWOLNIONA ... 6 ZATRZYMANA_BEZ_SANITYZACJI) zwrocony przez PMM.
 *          Rodzaje 8/9 NIE sa emitowane w formacie 5. Opakowania zgodnosci (ZwolnijRamke/ZwolnijCiagleRamki) NIE sa
 *          instrumentowane - wolaja PmmZwolnij*, wiec kazde zadanie jest liczone dokladnie raz.
 * Rodzaje:
 *   1 PMM_PRZYDZIAL (pa)                      2 PMM_ZADANIE_ZWOLNIENIA (pa; KAZDE wywolanie, takze pa 0 / niewyrownane)
 *   3 VMM_TABLICA (pa)                        4 VMM_TABLICA_ZADANIE_ZWOLNIENIA (pa != 0; nastepuje para 2 + 10)
 *   5 PMM_CIAGLE (pa, poziom = ramki)         6 PMM_ZADANIE_ZWOLNIENIA_CIAGLEGO (pa, poziom = zadane ramki, obciete do 2^32-1)
 *   7 PMM_PRZYDZIAL_NIEUDANY                  10 PMM_WYNIK_ZWOLNIENIA_KOD (pa, poziom = kod wyniku)
 *   11 PMM_WYNIK_ZWOLNIENIA_CIAGLEGO_KOD (pa, poziom = kod wyniku; PMM: calosc albo nic - ZWOLNIONA = wszystkie zadane
 *      ramki, kazdy inny kod = zadna ramka nie wrocila do puli)
 * Zadanie (2/6) i wynik (10/11) zapisywane w JEDNEJ sekcji IF = 0 (sasiednie numery, ten sam pa). Zadanie NIE jest
 * zwolnieniem: potwierdzone fizyczne zwolnienie = wylacznie kod 0. Kody 4 (JUZ_WOLNA), 1 i 3 = anomalie wlasnosci
 * wolajacego; 2, 5, 6 = zasob zatrzymany (nierozstrzygniety albo zatrzymany przez PMM).
 *
 * Semantyka epok bez zmian wzgledem v4/v5 (pojemnosc 8192, bez zawijania, sekwencja globalna, maska przepelnien,
 * tryb TYLKO_STAN liczy tylko 'nieobserwowane', zapis z IF = 0, sciezka zapisu nie alokuje i nie zwalnia). */
#pragma once
#include <stdint.h>

#ifndef BURSZTYN_DIAG_6S5A_R6
#define BURSZTYN_DIAG_6S5A_R6 0
#endif

#if BURSZTYN_DIAG_6S5A_R6
struct Diag6s5aR6Zdarzenie {
    uint64_t numer;     // globalna sekwencja (1-based)
    uint64_t pa;
    uint64_t zrodlo;
    uint64_t cr3;
    uint32_t rodzaj;
    uint32_t poziom;
};
static_assert(sizeof(Diag6s5aR6Zdarzenie) == 40, "Diag6s5aR6Zdarzenie");

constexpr uint64_t DIAG6S5AR6_MAGIA = 0x5A445235504F4B45ULL;   // "EKOP5RDZ"
constexpr uint32_t DIAG6S5AR6_WERSJA = 5;
constexpr uint32_t DIAG6S5AR6_POJEMNOSC = 8192;
constexpr uint64_t DIAG6S5AR6_BRAK_PUNKTU = ~0ULL;
enum : uint32_t {
    DIAG6S5AR6_PMM_PRZYDZIAL = 1, DIAG6S5AR6_PMM_ZADANIE_ZWOLNIENIA = 2, DIAG6S5AR6_VMM_TABLICA = 3,
    DIAG6S5AR6_VMM_TABLICA_ZADANIE_ZWOLNIENIA = 4, DIAG6S5AR6_PMM_CIAGLE = 5, DIAG6S5AR6_PMM_ZADANIE_ZWOLNIENIA_CIAGLEGO = 6,
    DIAG6S5AR6_PMM_PRZYDZIAL_NIEUDANY = 7, DIAG6S5AR6_PMM_WYNIK_ZWOLNIENIA_KOD = 10,
    DIAG6S5AR6_PMM_WYNIK_ZWOLNIENIA_CIAGLEGO_KOD = 11
};
enum : uint32_t { DIAG6S5AR6_STAN_OTWARTA = 1, DIAG6S5AR6_STAN_ZAMKNIETA = 2 };
enum : uint32_t { DIAG6S5AR6_TRYB_PELNY = 1, DIAG6S5AR6_TRYB_TYLKO_STAN = 2 };
enum : uint32_t { DIAG6S5AR6_ALOKACJA_BRAK = 0, DIAG6S5AR6_ALOKACJA_GOTOWY = 1, DIAG6S5AR6_ALOKACJA_BLAD = 2 };
constexpr uint32_t DIAG6S5AR6_KOD_WYNIKU_MAKS = 6;   // WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI

struct Diag6s5aR6Magazyn {
    Diag6s5aR6Zdarzenie zdarzenia[DIAG6S5AR6_POJEMNOSC];
};
constexpr uint64_t DIAG6S5AR6_ROZMIAR_MAGAZYNU = sizeof(Diag6s5aR6Magazyn);
constexpr uint64_t DIAG6S5AR6_STRONY_MAGAZYNU = (DIAG6S5AR6_ROZMIAR_MAGAZYNU + 4095ULL) / 4096ULL;
static_assert(DIAG6S5AR6_ROZMIAR_MAGAZYNU == 327680ULL && DIAG6S5AR6_STRONY_MAGAZYNU == 80ULL, "magazyn v6: 80 stron");

struct Diag6s5aR6Deskryptor {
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
    uint32_t uzbrojony;             // 112
    uint32_t stan_alokacji;         // 116
    uint32_t kod_bledu;             // 120
    uint32_t rozmiar_rekordu;       // 124
    char punkt_nazwa[64];           // 128
    uint64_t pa_magazynu;           // 192
    Diag6s5aR6Magazyn* magazyn;     // 200
    uint64_t rozmiar_magazynu;      // 208
    uint64_t strony_magazynu;       // 216
    uint64_t pa_zatrzymane;         // 224
    uint64_t strony_zatrzymane;     // 232
    uint64_t strona_bledu;          // 240
    uint64_t zarezerwowane;         // 248
};
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, magia) == 0, "d.magia");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, wersja) == 8, "d.wersja");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, pojemnosc) == 12, "d.pojemnosc");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, epoka) == 16, "d.epoka");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, punkt_poczatku) == 24, "d.punkt_poczatku");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, punkt_konca) == 32, "d.punkt_konca");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, sekwencja) == 40, "d.sekwencja");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, baza_sekwencji) == 48, "d.baza_sekwencji");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, zapisane) == 56, "d.zapisane");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, odrzucone) == 64, "d.odrzucone");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, odrzucone_lacznie) == 72, "d.odrzucone_lacznie");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, epoki_przepelnione) == 80, "d.epoki_przepelnione");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, maska_przepelnionych) == 88, "d.maska_przepelnionych");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, nieobserwowane) == 96, "d.nieobserwowane");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, stan) == 104, "d.stan");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, tryb) == 108, "d.tryb");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, uzbrojony) == 112, "d.uzbrojony");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, stan_alokacji) == 116, "d.stan_alokacji");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, kod_bledu) == 120, "d.kod_bledu");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, rozmiar_rekordu) == 124, "d.rozmiar_rekordu");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, punkt_nazwa) == 128, "d.punkt_nazwa");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, pa_magazynu) == 192, "d.pa_magazynu");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, magazyn) == 200, "d.magazyn");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, rozmiar_magazynu) == 208, "d.rozmiar_magazynu");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, strony_magazynu) == 216, "d.strony_magazynu");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, pa_zatrzymane) == 224, "d.pa_zatrzymane");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, strony_zatrzymane) == 232, "d.strony_zatrzymane");
static_assert(__builtin_offsetof(Diag6s5aR6Deskryptor, strona_bledu) == 240, "d.strona_bledu");
static_assert(sizeof(Diag6s5aR6Deskryptor) == 256, "Diag6s5aR6Deskryptor");

/* Bufor fikstury Diag6s4::obraz (dawniej static char[512 KiB] w .bss obrazu) - 128 ramek PMM przez HHDM.
 * Opis przydzialu (ten deskryptor, 80 B) pozostaje w .bss obrazu: znane miejsce, NIE przez HHDM. */
constexpr uint64_t DIAG6S5AR6_OBRAZ_MAGIA = 0x3652365A4152424FULL;   // "OBRAZ6R6"
constexpr uint32_t DIAG6S5AR6_OBRAZ_WERSJA = 1;
constexpr uint64_t DIAG6S5AR6_ROZMIAR_OBRAZU = 512ULL * 1024ULL;
constexpr uint64_t DIAG6S5AR6_STRONY_OBRAZU = DIAG6S5AR6_ROZMIAR_OBRAZU / 4096ULL;
static_assert(DIAG6S5AR6_STRONY_OBRAZU == 128ULL, "obraz v6: 128 stron");

struct Diag6s5aR6Obraz {
    uint64_t magia;                 // 0
    uint32_t wersja;                // 8
    uint32_t stan_alokacji;         // 12 BRAK / GOTOWY / BLAD
    uint32_t kod_bledu;             // 16
    uint32_t zarezerwowane0;        // 20
    uint64_t pa;                    // 24 opublikowane po weryfikacji (0 = brak)
    char* dane;                     // 32 VA w HHDM, opublikowane po weryfikacji (nullptr = brak)
    uint64_t rozmiar;               // 40
    uint64_t strony;                // 48
    uint64_t pa_zatrzymane;         // 56 ustawiane ZARAZ po alokacji
    uint64_t strony_zatrzymane;     // 64
    uint64_t strona_bledu;          // 72
};
static_assert(__builtin_offsetof(Diag6s5aR6Obraz, stan_alokacji) == 12, "o.stan_alokacji");
static_assert(__builtin_offsetof(Diag6s5aR6Obraz, kod_bledu) == 16, "o.kod_bledu");
static_assert(__builtin_offsetof(Diag6s5aR6Obraz, pa) == 24, "o.pa");
static_assert(__builtin_offsetof(Diag6s5aR6Obraz, dane) == 32, "o.dane");
static_assert(__builtin_offsetof(Diag6s5aR6Obraz, rozmiar) == 40, "o.rozmiar");
static_assert(__builtin_offsetof(Diag6s5aR6Obraz, strony) == 48, "o.strony");
static_assert(__builtin_offsetof(Diag6s5aR6Obraz, pa_zatrzymane) == 56, "o.pa_zatrzymane");
static_assert(__builtin_offsetof(Diag6s5aR6Obraz, strony_zatrzymane) == 64, "o.strony_zatrzymane");
static_assert(__builtin_offsetof(Diag6s5aR6Obraz, strona_bledu) == 72, "o.strona_bledu");
static_assert(sizeof(Diag6s5aR6Obraz) == 80, "Diag6s5aR6Obraz");

extern "C" Diag6s5aR6Deskryptor g_diag6s5ar6_deskryptor;
extern "C" Diag6s5aR6Obraz g_diag6s5ar6_obraz;
extern "C" void diag6s5ar6_uzbroj();
extern "C" void diag6s5ar6_obraz_inicjuj();
extern "C" void diag6s5ar6_zamknij_epoke(uint64_t numer_punktu, const char* nazwa);
extern "C" void diag6s5ar6_otworz_epoke(uint64_t numer_punktu, uint32_t tryb);

/* Sekcja IF = 0. Host (test): DIAG6S5AR6_HOST - bez instrukcji uprzywilejowanych, CR3 = 0. */
#ifdef DIAG6S5AR6_HOST
#define DIAG6S5AR6_CLI(fl) do { (fl) = 0; } while (0)
#define DIAG6S5AR6_STI(fl) do { (void)(fl); } while (0)
#define DIAG6S5AR6_CR3(x) do { (x) = 0; } while (0)
#else
#define DIAG6S5AR6_CLI(fl) asm volatile("pushfq; pop %0; cli" : "=r"(fl) :: "memory")
#define DIAG6S5AR6_STI(fl) do { if ((fl) & (1ULL << 9)) asm volatile("sti" ::: "memory"); } while (0)
#define DIAG6S5AR6_CR3(x) asm volatile("mov %%cr3, %0" : "=r"(x))
#endif

static inline void diag6s5ar6_zapisz_w(Diag6s5aR6Deskryptor& b, uint32_t rodzaj, uint64_t pa, uint64_t zrodlo,
                                       uint32_t poziom) {
    uint64_t fl;
    DIAG6S5AR6_CLI(fl);
    if (b.uzbrojony) {   // uzbrojony == 1 tylko po publikacji GOTOWY (magazyn != nullptr, zweryfikowany)
        if (b.tryb != DIAG6S5AR6_TRYB_PELNY) {
            ++b.nieobserwowane;
        } else {
            const uint64_t numer = ++b.sekwencja;
            const uint64_t i = b.zapisane;
            if (i < b.pojemnosc) {
                uint64_t cr3;
                DIAG6S5AR6_CR3(cr3);
                Diag6s5aR6Zdarzenie& z = b.magazyn->zdarzenia[i];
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
    DIAG6S5AR6_STI(fl);
}

static inline uint32_t diag6s5ar6_obetnij32(uint64_t n) { return n > 0xFFFFFFFFULL ? 0xFFFFFFFFU : static_cast<uint32_t>(n); }

/* Opakowanie zwolnienia: zadanie + wywolanie RZECZYWISTEJ funkcji PMM + wynik z kodem - w JEDNEJ sekcji IF = 0 (zadne
 * przerwanie nie wstawi rekordu miedzy pare). Kod wyniku jest kodem zwroconym przez PMM (nie wnioskowanym z bitmapy).
 * F: () -> kod (uint32_t). Uzywane identycznie w jadrze (pmm.cpp kopii) i w tescie hosta. */
template <class F>
static inline uint32_t diag6s5ar6_zwolnienie_w(Diag6s5aR6Deskryptor& b, bool ciagle, uint64_t pa, uint64_t liczba,
                                               uint64_t zrodlo, F wywolaj) {
    uint64_t fl;
    DIAG6S5AR6_CLI(fl);
    diag6s5ar6_zapisz_w(b, ciagle ? DIAG6S5AR6_PMM_ZADANIE_ZWOLNIENIA_CIAGLEGO : DIAG6S5AR6_PMM_ZADANIE_ZWOLNIENIA, pa, zrodlo,
                        ciagle ? diag6s5ar6_obetnij32(liczba) : 0U);
    const uint32_t kod = wywolaj();
    diag6s5ar6_zapisz_w(b, ciagle ? DIAG6S5AR6_PMM_WYNIK_ZWOLNIENIA_CIAGLEGO_KOD : DIAG6S5AR6_PMM_WYNIK_ZWOLNIENIA_KOD, pa,
                        zrodlo, kod);
    DIAG6S5AR6_STI(fl);
    return kod;
}

#define diag6s5ar6_zapisz(r, pa, z, p) diag6s5ar6_zapisz_w(g_diag6s5ar6_deskryptor, (r), (pa), (z), (p))
#define DIAG6S5AR6_POWROT() reinterpret_cast<uint64_t>(__builtin_return_address(0))
#endif
