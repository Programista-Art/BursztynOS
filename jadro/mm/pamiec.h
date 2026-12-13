/*
 * Bursztyn OS - wspolne definicje PMM, VMM i Multiboot2.
 *
 * Ten naglowek opisuje:
 *  - symbole granic obrazu jadra dostarczane przez linker.ld,
 *  - format tagow informacji Multiboot2,
 *  - format wpisow mapy pamieci,
 *  - wspolne stale stronicowania x86_64,
 *  - publiczne API Physical Memory Managera i Virtual Memory Managera.
 *
 * WAZNE:
 * Tagi w strukturze informacji Multiboot2 NIE maja formatu
 * uint16_t type + uint16_t flags. Taki uklad wystepuje w naglowku
 * Multiboot2 zapisanym w obrazie jadra. Tagi przekazane przez GRUB
 * do jadra maja:
 *
 *     uint32_t type;
 *     uint32_t size;
 */

#pragma once

#include <stdint.h>
#include <stddef.h>
#include "wlasnosc_ramek.h"

/* =========================================================================
 * 1. ARCHITEKTURA I PODSTAWOWE STALE PAMIECI
 * ========================================================================= */

static_assert(
    sizeof(void*) == 8,
    "Bursztyn OS wymaga architektury x86_64"
);

static_assert(
    sizeof(uintptr_t) == 8,
    "uintptr_t musi miec 64 bity"
);

/*
 * Zachowujemy dotychczasowa nazwe makra, poniewaz korzystaja z niej
 * istniejace moduly PMM/VMM.
 */
#define ROZMIAR_RAMKI 4096ULL

inline constexpr uint64_t ROZMIAR_RAMKI_4K =
    static_cast<uint64_t>(ROZMIAR_RAMKI);

inline constexpr uint64_t MASKA_OFFSETU_STRONY_4K =
    ROZMIAR_RAMKI_4K - 1ULL;

static_assert(
    (ROZMIAR_RAMKI_4K &
     (ROZMIAR_RAMKI_4K - 1ULL)) == 0,
    "Rozmiar ramki musi byc potega dwojki"
);

/* =========================================================================
 * 2. KANONICZNY UKŁAD PRZESTRZENI ADRESOWEJ BURSZTYN OS (x86_64)
 * =========================================================================
 *
 * 0x0000000000000000 .. 0x0000000000000FFF : Strona zerowa (brak mapowania / NULL guard)
 * 0x0000000000001000 .. 0x00000000000FFFFF : Pamięć niska BIOS/EBDA/VGA
 * 0x0000000000100000 .. __kernel_end        : Kod, rodata, data i BSS jądra (~5.99 MiB)
 * __kernel_end       .. 0x0000000000E00000 : Zapas wzrostu jądra (Kernel Growth Margin)
 * 0x0000000000E00000 .. 0x0000000001000000 : Minimalny margines ochronny (2 MiB Guard Gap)
 * -------------------------------------------------------------------------
 * 0x0000000001000000 .. 0x0000000001000FFF : Ring 3 Nagłówek aplikacji .bur (RING3_BASE = 16 MiB)
 * 0x0000000001001000 .. 0x0000000001008FFF : Ring 3 Kod i stałe (.text / .rodata, domyślnie 32 KiB)
 * 0x0000000001009000 .. 0x0000000001028FFF : Ring 3 Dane zainicjalizowane i BSS (.data / .bss, 128 KiB)
 * 0x0000000800000000 .. 0x00000008FFFFFFFF : Ring 3 Sterta dynamiczna procesu (32 GiB)
 * 0x0000000900000000 .. 0x00000009FFFFFFFF : Ring 3 Pamięć współdzielona SHM (36 GiB)
 * 0x00007FFFF0000000 .. 0x00007FFFF0003FFF : Ring 3 Stos procesu (16 KiB + Guard page poniżej)
 * ========================================================================= */

inline constexpr uint64_t RING3_BASE                 = 0x0000000001000000ULL; // 16 MiB
inline constexpr uint64_t KERNEL_RING3_GUARD_MIN     = 0x0000000000200000ULL; // 2 MiB
inline constexpr uint64_t KERNEL_MAX_END_ALLOWED     = RING3_BASE - KERNEL_RING3_GUARD_MIN; // 0x00E00000 (14 MiB)

inline constexpr uint64_t RING3_DEFAULT_TEXT_VA      = 0x0000000001001000ULL;
inline constexpr uint64_t RING3_DEFAULT_DATA_VA      = 0x0000000001009000ULL;
inline constexpr uint64_t RING3_EXP_DATA_VA          = 0x000000000100D000ULL;
inline constexpr uint64_t RING3_BROWSER_DATA_VA      = 0x0000000001010000ULL;

inline constexpr uint64_t RING3_HEAP_BASE            = 0x0000000800000000ULL; // 32 GiB
inline constexpr uint64_t RING3_SHM_BASE             = 0x0000000900000000ULL; // 36 GiB
inline constexpr uint64_t RING3_STACK_TOP            = 0x00007FFFF0000000ULL;

static_assert(RING3_BASE == 0x01000000ULL, "RING3_BASE musi wynosic dokladnie 16 MiB");
static_assert(KERNEL_RING3_GUARD_MIN >= 0x00200000ULL, "Minimalny margines ochronny to 2 MiB");
static_assert(KERNEL_MAX_END_ALLOWED == 0x00E00000ULL, "Granica jadra z marginesem 2 MiB to 14 MiB");
static_assert(RING3_DEFAULT_TEXT_VA > RING3_BASE, "Segment TEXT musi lezec powyzej RING3_BASE");
static_assert(RING3_DEFAULT_DATA_VA > RING3_DEFAULT_TEXT_VA, "Segment DATA musi lezec powyzej TEXT");
static_assert(RING3_HEAP_BASE > RING3_BASE, "Sterta musi lezec powyzej binarow");
static_assert(RING3_SHM_BASE > RING3_HEAP_BASE, "SHM musi lezec powyzej sterty");
static_assert(RING3_STACK_TOP > RING3_SHM_BASE, "Stos musi lezec powyzej SHM");

/* =========================================================================
 * 3. SYMBOLE LINKERA
 * ========================================================================= */

/*
 * __kernel_start i __kernel_end sa symbolami adresowymi utworzonymi przez
 * linker.ld, a nie zwyklymi zmiennymi uint64_t.
 *
 * Poprawne pobranie adresu:
 *
 *   uintptr_t start =
 *       reinterpret_cast<uintptr_t>(__kernel_start);
 *
 * Nie nalezy odczytywac *__kernel_start jako danych.
 */
extern "C" uint8_t __kernel_start[];
extern "C" uint8_t __kernel_end[];

/*
 * Dodatkowe symbole eksportowane przez poprawiony linker.ld.
 * Sa przydatne PMM/VMM do diagnostyki i ochrony konkretnych sekcji.
 */
extern "C" uint8_t __kernel_phys_start[];
extern "C" uint8_t __kernel_phys_end[];

extern "C" uint8_t __text_start[];
extern "C" uint8_t __text_end[];

extern "C" uint8_t __rodata_start[];
extern "C" uint8_t __rodata_end[];

extern "C" uint8_t __data_start[];
extern "C" uint8_t __data_end[];

extern "C" uint8_t __bss_start[];
extern "C" uint8_t __bss_end[];

/* =========================================================================
 * 3. MULTIBOOT2 - TYPY TAGOW INFORMACJI
 * ========================================================================= */

/*
 * To sa typy tagow STRUKTURY INFORMACJI przekazywanej przez bootloader.
 */
#define MULTIBOOT_TAG_TYPE_END          0U
#define MULTIBOOT_TAG_TYPE_MEMORY_MAP   6U
#define MULTIBOOT_TAG_TYPE_FRAMEBUFFER  8U
#define MULTIBOOT_TAG_TYPE_EFI32        11U
#define MULTIBOOT_TAG_TYPE_EFI64        12U
#define MULTIBOOT_TAG_TYPE_ACPI_OLD     14U
#define MULTIBOOT_TAG_TYPE_ACPI_NEW     15U

/*
 * Standard Multiboot2 wymaga wyrownania kazdego tagu informacji do 8 bajtow.
 */
inline constexpr uint64_t MULTIBOOT2_WYROWNANIE_TAGU =
    8ULL;

inline constexpr uint64_t MULTIBOOT2_MASKA_WYROWNANIA =
    MULTIBOOT2_WYROWNANIE_TAGU - 1ULL;

/* =========================================================================
 * 4. WSPOLNY NAGLOWEK TAGU MULTIBOOT2
 * ========================================================================= */

/*
 * Poprawny format tagu informacji Multiboot2:
 *
 * offset 0: uint32_t type
 * offset 4: uint32_t size
 */
struct WpisTaguMB2 {
    uint32_t typ;
    uint32_t rozmiar;
} __attribute__((packed));

static_assert(
    sizeof(WpisTaguMB2) == 8,
    "Naglowek tagu informacji Multiboot2 musi miec 8 bajtow"
);

static_assert(
    offsetof(WpisTaguMB2, typ) == 0,
    "Nieprawidlowy offset pola typ"
);

static_assert(
    offsetof(WpisTaguMB2, rozmiar) == 4,
    "Nieprawidlowy offset pola rozmiar"
);

/* =========================================================================
 * 5. MULTIBOOT2 - MAPA PAMIECI
 * ========================================================================= */

#define MULTIBOOT_MEMORY_AVAILABLE         1U
#define MULTIBOOT_MEMORY_RESERVED          2U
#define MULTIBOOT_MEMORY_ACPI_RECLAIMABLE  3U
#define MULTIBOOT_MEMORY_NVS               4U
#define MULTIBOOT_MEMORY_BADRAM            5U

/*
 * Jeden wpis mapy pamieci Multiboot2.
 */
struct WpisMapyPamieciMB2 {
    uint64_t adres_bazowy;
    uint64_t dlugosc;
    uint32_t typ_obszaru;
    uint32_t zarezerwowane;
} __attribute__((packed));

static_assert(
    sizeof(WpisMapyPamieciMB2) == 24,
    "Wpis mapy pamieci Multiboot2 musi miec 24 bajty"
);

static_assert(
    offsetof(WpisMapyPamieciMB2, adres_bazowy) == 0,
    "Nieprawidlowy offset adresu bazowego mapy pamieci"
);

static_assert(
    offsetof(WpisMapyPamieciMB2, dlugosc) == 8,
    "Nieprawidlowy offset dlugosci mapy pamieci"
);

static_assert(
    offsetof(WpisMapyPamieciMB2, typ_obszaru) == 16,
    "Nieprawidlowy offset typu obszaru mapy pamieci"
);

/*
 * Naglowek tagu mapy pamieci.
 *
 * Pole wpisy[0] jest swiadomym rozszerzeniem GNU C++ zachowanym dla
 * kompatybilnosci z obecnym kodem pamiec.cpp:
 *
 *     tag->wpisy[i]
 *
 * Nie jest ono fizycznym dodatkowym polem struktury. Pierwszy wpis zaczyna
 * sie dokladnie pod offsetem 16.
 */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#endif

struct TagMapyPamieciMB2 {
    uint32_t typ;
    uint32_t rozmiar;

    uint32_t rozmiar_wpisu;
    uint32_t wersja_wpisu;

    WpisMapyPamieciMB2 wpisy[0];
} __attribute__((packed));

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

static_assert(
    sizeof(TagMapyPamieciMB2) == 16,
    "Naglowek tagu mapy pamieci musi miec 16 bajtow"
);

static_assert(
    offsetof(TagMapyPamieciMB2, wpisy) == 16,
    "Pierwszy wpis mapy pamieci musi zaczynac sie pod offsetem 16"
);

/* =========================================================================
 * 6. MULTIBOOT2 - FRAMEBUFFER
 * ========================================================================= */

/*
 * Wspolna czesc tagu framebuffer.
 *
 * Po tym naglowku standard Multiboot2 moze umiescic dodatkowe pola
 * zalezne od typ_bufora. Obecny renderer Bursztyn OS korzysta z danych
 * wspolnych: adres, pitch, szerokosc, wysokosc i bpp.
 */
struct TagFramebufferMB2 {
    uint32_t typ;
    uint32_t rozmiar;

    uint64_t adres_fizyczny;

    uint32_t pitch;
    uint32_t szerokosc;
    uint32_t wysokosc;

    uint8_t bpp;
    uint8_t typ_bufora;
    uint16_t zarezerwowane;
} __attribute__((packed));

static_assert(
    sizeof(TagFramebufferMB2) == 32,
    "Wspolna czesc tagu framebuffer Multiboot2 musi miec 32 bajty"
);

static_assert(
    offsetof(TagFramebufferMB2, adres_fizyczny) == 8,
    "Nieprawidlowy offset adresu framebufferu"
);

static_assert(
    offsetof(TagFramebufferMB2, pitch) == 16,
    "Nieprawidlowy offset pitch framebufferu"
);

static_assert(
    offsetof(TagFramebufferMB2, szerokosc) == 20,
    "Nieprawidlowy offset szerokosci framebufferu"
);

static_assert(
    offsetof(TagFramebufferMB2, wysokosc) == 24,
    "Nieprawidlowy offset wysokosci framebufferu"
);

static_assert(
    offsetof(TagFramebufferMB2, bpp) == 28,
    "Nieprawidlowy offset BPP framebufferu"
);

/*
 * Wartosci pola typ_bufora wedlug Multiboot2.
 */
#define MULTIBOOT_FRAMEBUFFER_TYPE_INDEXED  0U
#define MULTIBOOT_FRAMEBUFFER_TYPE_RGB      1U
#define MULTIBOOT_FRAMEBUFFER_TYPE_EGA_TEXT 2U

/* =========================================================================
 * 7. FLAGI PTE x86_64
 * ========================================================================= */

/*
 * Nazwy sa prefiksowane VMM_, aby nie kolidowaly z FLAGA_OBECNA /
 * FLAGA_ZAPIS / FLAGA_USER z loader.h.
 */
inline constexpr uint32_t VMM_FLAGA_OBECNA =
    1U << 0;

inline constexpr uint32_t VMM_FLAGA_ZAPIS =
    1U << 1;

inline constexpr uint32_t VMM_FLAGA_PRESENT =
    1U << 0;

inline constexpr uint32_t VMM_FLAGA_USER =
    1U << 2;

inline constexpr uint32_t VMM_FLAGA_PWT =
    1U << 3;

inline constexpr uint32_t VMM_FLAGA_PCD =
    1U << 4;

/* Bit software-available PTE. Oznacza lisc nalezacy do obiektu pamieci
 * wspoldzielonej; niszczenie przestrzeni procesu nie zwalnia wtedy ramki,
 * bo jej lifetime prowadzi warstwa SHM. Bit nigdy nie trafia do Ring 3. */
inline constexpr uint32_t VMM_FLAGA_WSPOLDZIELONA =
    1U << 9;

/*
 * Execute Disable znajduje sie w bicie 63 wpisu PTE. Parametr flag musi byc
 * 64-bitowy, inaczej ten bit jest obcinany i strony Ring 3 pozostaja
 * wykonywalne. Uzywaj VMM_FLAGA_NX dla danych, sterty i stosu.
 */
inline constexpr uint64_t VMM_FLAGA_NX =
    1ULL << 63;

/* =========================================================================
 * 8. API PHYSICAL MEMORY MANAGERA
 * ========================================================================= */

/*
 * Najwyzszy numer/indeks ramki odnaleziony przez PMM.
 * Zachowujemy istniejacy typ i semantyke implementacji.
 */
extern uint64_t najwyzsza_znaleziona_ramka;

/*
 * Oznacza ramke zawierajaca podany adres fizyczny jako zajeta.
 */
void ZabezpieczRamke(uint64_t adres_fizyczny);

/*
 * Oznacza ramke zawierajaca podany adres fizyczny jako dostepna.
 * Wywoluj tylko dla pamieci, ktora rzeczywiscie nalezy do PMM.
 */
void OdblokujRamke(uint64_t adres_fizyczny);

/*
 * Oznacza caly zakres fizyczny jako dostepny (o ile ramki naleza do RAM).
 * Przydatne m.in. do zwalniania modulow Multiboot2 po ich zaimportowaniu.
 */
void OdblokujZakres(uint64_t adres_fizyczny, uint64_t dlugosc);

/*
 * Modul przekazany przez bootloader Multiboot2.
 */
struct ModulMB2 {
    uint64_t start;
    uint64_t koniec;
    uint64_t rozmiar;
    const char* cmdline;
    bool poprawny;
};

/*
 * Rezerwuje jedna fizyczna ramke 4 KiB.
 *
 * Zwraca:
 *   fizyczny adres poczatku ramki,
 *   nullptr przy braku dostepnej pamieci.
 */
void* ZaalokujRamke();

/*
 * Rezerwuje ramke dla pamieci uzytkownika. Alokator preferuje pule
 * powyzej 1 GiB, a na maszynach z mniejsza iloscia RAM bezpiecznie
 * korzysta z pozostalej puli. Ramki sa zerowane przed publikacja.
 */
void* ZaalokujRamkeUzytkownika();

/* Fizycznie ciagly przebieg ramek 4 KiB (dla DMA). */
void* ZaalokujCiagleRamki(size_t liczba_ramek);

/*
 * Zwraca ramke do PMM (Faza 6-S.5a-BOOT-SAFE, H4 - kontrakt w jadro/mm/hhdm_kontrakt.h i pmm.cpp "ZWALNIANIE").
 * Ramka wraca do puli WYLACZNIE po wyzerowaniu przez HHDM, a to jest dozwolone tylko po publikacji HHDM przez VMM
 * i gdy kazda strona ma w rejestrze HHDM zapisywalny alias. Inaczej ramki POZOSTAJA zajete (zatrzymane) - wynik
 * ZATRZYMANA_BEZ_SANITYZACJI i liczniki PmmStatystykiZwalniania. Ciagly zakres: calosc albo nic.
 * Wskaznik powinien byc adresem otrzymanym z ZaalokujRamke() / ZaalokujCiagleRamki().
 */
/* Definicja WynikZwolnieniaRamki i klasyfikacja skutkow dla wlasciciela (R-A1): jadro/mm/wlasnosc_ramek.h. */
WynikZwolnieniaRamki PmmZwolnijRamke(uint64_t adres_fizyczny);
WynikZwolnieniaRamki PmmZwolnijCiagleRamki(uint64_t adres_fizyczny, uint64_t liczba_ramek);
/*
 * Interfejs zgodnosci: ten sam kontrakt, wynik tylko w statystykach PMM. R-A1 (BOOT-SAFE-R): dozwolony WYLACZNIE
 * tam, gdzie wynik nie zmienia rozliczenia ani publikacji wlasciciela - wycofanie swiezo przydzielonej, nigdy
 * nieopublikowanej ramki (jedyne metadane to zmienna lokalna) i samotesty. Kazdy pozostaly wywolujacy jest
 * sklasyfikowany w docs/brb/faza-6-s-5a-boot-safe-r.md; wlasciciele zasobow uzywaja PmmZwolnij* i WlasnoscRamek.
 */
void ZwolnijRamke(void* adres_fizyczny);
void ZwolnijCiagleRamki(void* adres_fizyczny, size_t liczba_ramek);
struct PmmStatystykiZwalniania {
    uint64_t zatrzymane_ramki;        // ramki pozostawione zajete (sanityzacja niemozliwa) od inicjalizacji PMM
    uint64_t zatrzymane_przed_hhdm;   // w tym przed publikacja HHDM
    uint64_t odmowy_sanityzacji;      // liczba odmow (wywolan)
    uint32_t ostatnia_decyzja;        // HhdmKontrakt::Decyzja
    uint64_t ostatnia_bledna_pa;      // pierwsza strona, ktora zablokowala ostatnia zgode
};
void PmmPobierzStatystykiZwalniania(PmmStatystykiZwalniania* wynik);
/*
 * Faza 4C-S2 (strefa kodu, ramki_kodu.h): wolna ramka z [pa_od, pa_do) wedlug tych samych regul co ZaalokujRamke
 * (dostepnosc, limit DMA, ramka 0). nullptr = brak wolnej ramki w zakresie.
 */
void* ZaalokujRamkeWZakresie(uint64_t pa_od, uint64_t pa_do);
/*
 * Faza 4C-S2: straznik zwalniania ustawiany przez VMM. ZwolnijRamke/ZwolnijCiagleRamki odmawiaja (ramka pozostaje
 * zajeta - kwarantanna), gdy straznik zwroci false: ramka kodu w stanie innym niz ZWYKLA nie moze wrocic do puli.
 * Straznik jest wywolywany pod BlokadaPMM i NIE moze brac BlokadyVMM (kolejnosc blokad VMM -> PMM).
 */
extern "C" void pmm_ustaw_straznika_zwalniania(bool (*straznik)(uint64_t pa));
extern "C" uint64_t pmm_odmowy_straznika_zwalniania();
extern "C" uint64_t pmm_pobierz_wolne_ramki();
/* Ramki RAM zarzadzane przez PMM (MEMORY_AVAILABLE w pierwszych 4 GiB, bez obrazu jadra i rezerwacji stalych). */
extern "C" uint64_t pmm_pobierz_dostepne_ramki();

/*
 * Buduje stan PMM na podstawie tagu Memory Map z Multiboot2 i zabezpiecza
 * pamiec zajeta przez jadro oraz struktury startowe.
 */
void InicjalizujPMM(uint64_t adres_info_multiboot);

/*
 * Faza R1A: inicjalizacja PMM z wewnetrznego kontraktu pamieci rozruchu (jadro/mm/kontrakt_pamieci.h).
 * InicjalizujPMM(mbi) jest tymczasowym adapterem zgodnosci Multiboot2, ktory buduje ten kontrakt.
 * Wynik i przyczyna bledu sa dostepne przez PmmStatusRozruchu(); kod 0 = OK, pozostale kody to
 * KontraktPamieci::Blad (m.in. obraz jadra na ACPI NVS - krytyczny blad wlasnosci pamieci).
 */
bool InicjalizujPMMZKontraktem(const void* kontrakt, size_t rozmiar);

struct StatusPamieciRozruchu {
    uint32_t kod;          // KontraktPamieci::Blad
    uint32_t typ_mapy;     // typ wpisu mapy pamieci przy kolizji (np. 4 = ACPI NVS), 0 = brak/dziura
    uint64_t adres;        // najnizszy adres kolizji albo adres struktury, ktorej dotyczy blad
    uint32_t szczegol;     // rodzaj zakresu albo ObrazJadra::BladUkladu
    const char* opis;      // staly tekst diagnostyczny (ASCII)
};
StatusPamieciRozruchu PmmStatusRozruchu();

/*
 * Faza R1B (docs/brb/r1b-wejscie-64bit.md):
 *  - PrzyjmijKontraktNatywny: kontrakt z natywnego wejscia 64-bit (RSI) -> zwalidowana kopia w .bss jadra,
 *  - PmmUstawDirectMapAktywny: VMM zglasza, ze HHDM jest zbudowany i aktywny (CR3 jadra),
 *  - PamiecFizycznaDoOdczytu: ograniczony odczyt PA (HHDM albo tozsamosc potwierdzona planem); nullptr = brak mapowania,
 *  - PmmZasobyRozruchuTozsamosciowe: bramka dla konsumentow MBI/modulow czytajacych PA jako wskaznik.
 */
namespace KontraktPamieci { struct KontraktV1; }
const KontraktPamieci::KontraktV1* PrzyjmijKontraktNatywny(uint64_t pa_kontraktu, uint64_t cr3_aktywny);
void PmmUstawDirectMapAktywny();
/* BOOT-SAFE (H1): gotowosc PMM wymagana przez VMM, widok niezmiennego rejestru HHDM, stan publikacji HHDM. */
namespace HhdmKontrakt { struct Rejestr; }
bool PmmGotowyDlaVmm();
HhdmKontrakt::Rejestr PmmRejestrHhdm();
bool PmmDirectMapAktywny();
const void* PamiecFizycznaDoOdczytu(uint64_t pa, uint64_t n);
bool PmmZasobyRozruchuTozsamosciowe(uint64_t* adres_bledu);

/* =========================================================================
 * 9. API VIRTUAL MEMORY MANAGERA
 * ========================================================================= */

/*
 * Mapuje jedna strone 4 KiB w aktualnej przestrzeni adresowej.
 *
 * Wymagania:
 *   - adres_wirtualny powinien byc wyrownany do 4096,
 *   - adres_fizyczny powinien byc wyrownany do 4096,
 *   - flagi powinny odpowiadac bitom PTE obslugiwanym przez pamiec.cpp.
 *
 * UWAGA: parametr flag jest 32-bitowy, wiec NIE mozna przez niego przekazac
 * VMM_FLAGA_NX. Dla stron Ring 3 z NX uzywaj ZmapujStrone64Sprawdzona().
 *
 * Obecne API zwraca void, wiec kod wywolujacy nie moze jeszcze wykryc
 * bledu mapowania. Docelowo warto zmienic wynik na bool.
 */
void ZmapujStrone(
    void* adres_wirtualny,
    void* adres_fizyczny,
    uint32_t flagi
);

// Checked equivalent for hardware mappings; preserves the existing mapping API.
bool ZmapujStroneSprawdzona(void* va,void* pa,uint32_t flagi);

/*
 * 64-bitowy wariant mapowania w aktualnej przestrzeni adresowej.
 *
 * Rozni sie od ZmapujStrone() wylacznie typem flag: pozwala przekazac
 * VMM_FLAGA_NX (bit 63), ktory nie miesci sie w uint32_t. Zwraca false,
 * gdy mapowanie nie zostalo opublikowane.
 */
bool ZmapujStrone64Sprawdzona(
    void* adres_wirtualny,
    void* adres_fizyczny,
    uint64_t flagi
);

/* Loader-only checked mapping in the current private process CR3. A successful
 * call transfers ownership of the frame to that address space; a failed call
 * leaves the frame with the caller. Supervisor identity mappings may be
 * replaced, but an existing USER page must never be overwritten.
 *
 * wykonuj = false oznacza strone danych (RW+NX), true oznacza strone kodu (RX).
 * Executable data is never published to Ring 3. */
extern "C" bool VmmMapujNowaStroneProcesu(
    void* va,
    void* pa,
    bool zapis,
    bool wykonuj
);

/* Loader-only equivalent that edits a trusted, non-active process PML4.
 * Keeping the target CR3 inactive lets the loader leave interrupts enabled
 * between short VMM critical sections while the new address space is built.
 *
 * wykonuj = false oznacza RW+NX, true oznacza RX. */
extern "C" bool VmmMapujNowaStroneWPrzestrzeniProcesu(
    void* pml4,
    void* va,
    void* pa,
    bool zapis,
    bool wykonuj
);

/* Waskie API dla natywnych obiektow SHM. Operuje tylko na aktualnym CR3,
 * stronach 4 KiB USER i nigdy nie publikuje adresu fizycznego Ring 3. */
extern "C" bool VmmMapujStroneWspoldzielona(
    void* adres_wirtualny,
    void* adres_fizyczny,
    bool zapis
);

/* Faza 6-S.5a: lisc jest usuwany tylko, gdy wskazuje `oczekiwana_ramka` (ramka obiektu SHM); niezgodnosc = false. */
extern "C" bool VmmOdmapujStroneWspoldzielona(
    void* adres_wirtualny,
    uint64_t oczekiwana_ramka
);

/* Faza 6-S.4 (F6): lisc SHM w WSKAZANEJ zarejestrowanej przestrzeni procesu (nullptr = biezace CR3), takze
 * nieaktywnej. 1 = usuniety, 0 = brak liscia, -1 = blad, w tym lisc innej ramki niz `oczekiwana_ramka` (Faza 6-S.5a)
 * - referencji SHM nie wolno wtedy zwolnic. */
extern "C" int VmmOdmapujStroneWspoldzielonaWPrzestrzeni(void* pml4, void* adres_wirtualny, uint64_t oczekiwana_ramka);

/* Zdejmuje prywatna strone USER z aktywnego CR3 i zwraca jej PA.
 * Wylacznie wywolujacy, ktory posiada wlasnosc ramki, moze przekazac
 * wynik do ZwolnijRamke(). Stron WSPOLDZIELONA ta funkcja nie zdejmuje. */
extern "C" void* VmmOdmapujStroneProcesu(
    void* adres_wirtualny
);

/* Sprawdza, czy aktywny CR3 ma prywatny lisc USER 4 KiB pod VA. */
extern "C" bool VmmCzyPrywatnaStronaProcesu(
    void* adres_wirtualny
);

/* Zmienia RW/NX dla calego, juz zmapowanego zakresu USER w aktywnym CR3.
 * Funkcja najpierw sprawdza caly zakres, potem modyfikuje PTE i flushuje TLB.
 * PROT_NONE nie jest reprezentowalne przez sam zestaw RW/NX i nie jest
 * obslugiwane przez ten waski interfejs. */
extern "C" bool VmmZmienOchronaZakresuProcesu(
    void* adres_wirtualny,
    size_t rozmiar,
    bool zapis,
    bool wykonuj
);

/* Tlumaczy VA -> PA w PODANEJ (niekoniecznie aktywnej) przestrzeni procesu.
 * Przyjmuje wylacznie prywatny lisc USER 4 KiB: bez stron 2 MiB/1 GiB i bez
 * lisci SHM, wiec ramka pozostaje wlasnoscia tego procesu i moze zostac
 * odmapowana przez VmmOdmapujStroneProcesu. Loader uzywa tego do zapisu
 * stosu, auxv i relokacji ELF przed publikacja procesu. */
extern "C" bool VmmTlumaczPrywatnaStroneWPrzestrzeni(
    void* pml4,
    uint64_t adres_wirtualny,
    uint64_t* adres_fizyczny
);

/* Faza 6-S.4: zniszczenie przestrzeni procesu z jawnym wynikiem: 0 zniszczona, 1 aktywna w CR3 (ponow), 2 niepoprawna
 * (niezarejestrowana/baza/korzen niedostepny - bez zmian), 3 VMM niegotowy, 4 ZATRZYMANA (BOOT-SAFE-R, R-A1: czesc ramek
 * nieprzyjeta przez PMM - hierarchia z metadanymi zachowana i ponownie zarejestrowana; przestrzen NIE jest zniszczona). */
extern "C" int VmmZniszczPrzestrzenProcesuSprawdzona(void* pml4);

/* Czy sprzet obsluguje bit NX i czy EFER.NXE jest wlaczony.
 *
 * Warstwy publikujace strony Ring 3 (sterta BWS, SHM, loader) uzywaja tego
 * do ustawienia VMM_FLAGA_NX na stronach danych. Zwraca false na sprzetach
 * bez NX, gdzie ochrona jest niedostepna sprzetowo. */
extern "C" bool vmm_nx_aktywny();
/*
 * Inicjalizuje docelowe tablice stron jadra (Faza 6-S.5a-BOOT-SAFE, H1 - kontrakt etapow w jadro/mm/vmm_inicjalizacja.h).
 * Wynik.etap != OK: gotowosc VMM NIE zostala opublikowana, HHDM nie jest aktywny dla PMM; wywolujacy MUSI zatrzymac
 * start (kernel.cpp: zatrzymaj_start_pamieci) - zaden podsystem zalezny od pamieci nie moze kontynuowac.
 */
namespace VmmInicjalizacja { struct Wynik; }
[[nodiscard]] VmmInicjalizacja::Wynik InicjalizujVMM();

/*
 * Zwraca adres aktualnej tablicy PML4 / wartosc bazowa przestrzeni adresowej
 * w formacie uzywanym przez obecny VMM Bursztyna.
 */
extern "C" void* PobierzAktualnePML4();

/*
 * Tworzy prywatna hierarchie stron dla procesu Ring 3.
 * Wymagane mapowania jadra powinny pozostac dostepne w nowej przestrzeni.
 */
void* UtworzPrzestrzenAdresowaProcesu();

/*
 * Przelacza aktualna przestrzen adresowa na wskazane PML4.
 * Funkcja zmienia kontekst pamieci procesora i powinna byc wywolywana
 * z odpowiednia synchronizacja wzgledem przerwan/schedulera.
 */
void UstawPrzestrzenAdresowa(void* pml4);

/* =========================================================================
 * 10. FUNKCJE POMOCNICZE
 * ========================================================================= */

inline constexpr bool CzyAdresWyrownanyDoStrony(
    uintptr_t adres
) {
    return
        (adres &
         static_cast<uintptr_t>(
             MASKA_OFFSETU_STRONY_4K)) == 0;
}

inline constexpr uintptr_t WyrownajAdresWDolDoStrony(
    uintptr_t adres
) {
    return
        adres &
        ~static_cast<uintptr_t>(
            MASKA_OFFSETU_STRONY_4K);
}

inline constexpr uintptr_t PobierzAdresKernelStart() {
    return reinterpret_cast<uintptr_t>(__kernel_start);
}

inline constexpr uintptr_t PobierzAdresKernelEnd() {
    return reinterpret_cast<uintptr_t>(__kernel_end);
}

/* =========================================================================
 * 11. BEZPOSREDNIE MAPOWANIE PAMIECI FIZYCZNEJ (HHDM / DIRECT-MAP)
 * ========================================================================= */

inline constexpr uint64_t BAZA_MAPOWANIA_FIZYCZNEGO =
    0xFFFF800000000000ULL;

inline constexpr uint64_t ROZMIAR_MAPOWANIA_FIZYCZNEGO =
    0x0000000100000000ULL;

/*
 * HHDM nie jest mapa calej przestrzeni fizycznej. Zawiera tylko pelne
 * strony zwyklego RAM-u zaakceptowane przez mape pamieci Multiboot2.
 * W szczegolnosci nie zawiera MMIO ani framebufferu.
 */
bool CzyZakresWMapowaniuFizycznym(
    uint64_t adres_fizyczny,
    size_t rozmiar
);

/*
 * Zwraca nullptr, jezeli caly zakres nie nalezy do HHDM. Wersja zakresowa
 * powinna byc uzywana zawsze, gdy wywolujacy dereferencjonuje wiecej niz
 * jeden bajt.
 */
void* FizycznyZakresDoWirtualnego(
    uint64_t adres_fizyczny,
    size_t rozmiar
);

/* =========================================================================
 * 13. SMAP - OKNO DOSTEPU DO PAMIECI UZYTKOWNIKA
 * ========================================================================= */

/*
 * Gdy SMAP jest aktywny (CR4.SMAP=1), Ring 0 NIE moze czytac ani pisac
 * pamieci Ring 3 bez flagi AC w RFLAGS. Kazdy celowy dostep musi byc
 * objety para stac()/clt().
 *
 * Reguly:
 *   - stac()/clt() sa No-Op, gdy SMAP nie jest aktywny,
 *   - okno musi byc mozliwie krotkie (bez syscalli i bez kmalloc),
 *   - nie wolno zostawic STAC aktywnego poza blokiem,
 *   - klase RAII (OknoUzytkownika) preferuj ponad reczne pary.
 */
extern "C" bool vmm_smep_aktywny();
extern "C" bool vmm_smap_aktywny();

/*
 * Licznik zagniezdzen okien SMAP. Jeden globalny licznik wystarcza, bo
 * jadro jest jednordzeniowe i nie jest wywlaszczane w trakcie obslugi
 * BWS (patrz komentarz przy BWS57).
 */
extern "C" int& vmm_okno_uzytkownika_glebokosc();

inline void smap_stac() {
    if (vmm_smap_aktywny()) {
        asm volatile("stac" ::: "memory");
    }
}

inline void smap_clt() {
    if (vmm_smap_aktywny()) {
        asm volatile("clac" ::: "memory");
    }
}

/*
 * Zakresowy straznik dostepu do bufora Ring 3.
 *
 * Uzycie:
 *   {
 *       OknoUzytkownika okno(ptr, rozmiar);
 *       ... odczyt ptr[i] ...
 *   }
 *
 * Destruktor zawsze zdejmuje STAC, takze przy wczesnym return.
 *
 * Okna moga sie zagniezdzac (np. batch regionow wola blit pojedynczego
 * regionu). Licznik glebokosci sprawia, ze STAC jest zdejmowany dopiero
 * po wyjsciu z najbardziej zewnetrznego okna.
 */
extern "C" int& vmm_okno_uzytkownika_glebokosc();

class OknoUzytkownika {
public:
    OknoUzytkownika(const void* ptr, size_t rozmiar) {
        aktywny_ = ptr != nullptr && rozmiar != 0 && vmm_smap_aktywny();
        if (aktywny_) {
            int& glebokosc = vmm_okno_uzytkownika_glebokosc();
            if (glebokosc == 0) smap_stac();
            ++glebokosc;
        }
    }
    ~OknoUzytkownika() {
        if (aktywny_) {
            int& glebokosc = vmm_okno_uzytkownika_glebokosc();
            if (glebokosc > 0) --glebokosc;
            if (glebokosc == 0) smap_clt();
        }
    }
    OknoUzytkownika(const OknoUzytkownika&) = delete;
    OknoUzytkownika& operator=(const OknoUzytkownika&) = delete;
private:
    bool aktywny_;
};

inline void* FizycznyDoWirtualnego(
    uint64_t adres_fizyczny
) {
    return FizycznyZakresDoWirtualnego(
        adres_fizyczny,
        1U
    );
}

/*
 * Konwersja jest celowo scisla: adres spoza HHDM (w tym identity VA albo
 * MMIO) nie jest traktowany jak adres fizyczny. Wynik trafia do parametru
 * wyjsciowego, aby fizyczny adres 0 nie kolidowal z wartoscia bledu.
 */
bool WirtualnyDoFizycznego(
    const void* adres_wirtualny,
    uint64_t* adres_fizyczny
);

// Mapowanie nowej strony jadra z wynikiem bledu (bez prawa USER).
extern "C" bool VmmMapujNowaStroneJadra(void* va, void* pa);
extern "C" bool VmmZakresWolnyWBazie(uint64_t start, uint64_t koniec);
extern "C" void* VmmOdmapujStroneJadraGlobalnie(void* va);
extern "C" uint64_t VmmDiagWpisLiscia(void* pml4, uint64_t va);
extern "C" void* VmmDiagBazowePml4();
extern "C" uint64_t VmmDiagWpisPml4(void* pml4, unsigned idx);
extern "C" uint64_t VmmDiagLiczbaPrzestrzeni();
// 6-S.5a-IST: efektywne mapowanie (surowe wpisy wszystkich poziomow; U/W = AND, NX = OR) - wylacznie odczyt.
struct VmmEfektywneMapowanie {
    uint64_t wpisy[4];
    uint32_t poziomy;
    bool obecna;
    bool user;
    bool zapis;
    bool nx;
    bool duza;
    uint64_t pa;
};
extern "C" bool VmmDiagEfektywneMapowanie(void* pml4, uint64_t va, VmmEfektywneMapowanie* out);
extern "C" size_t VmmDiagKorzenie(void** out, size_t pojemnosc);
extern "C" void VmmSamotestSynchronizacji();   // tylko BURSZTYN_DIAG_VMM_SELFTEST=1
/*
 * Faza 4C-S2 (jadro/mm/ramki_kodu.h): ramki kodu aplikacji BUR. Kolejnosc w loaderze dla KAZDEJ strony kodu:
 * VmmZaalokujRamkeKodu -> wypelnienie przez alias nadzorcy (RW+NX) -> VmmZapieczetujRamkeKodu (brak zapisywalnych
 * aliasow) -> mapowanie U+X. Mapowanie U+X niezapieczetowanej ramki jest odrzucane przez VMM. Sciezki bledow:
 * VmmZwolnijRamkeKodu (odmawia, gdy istnieje mapowanie wykonywalne). Zwykle zakonczenie procesu: niszczenie przestrzeni.
 */
extern "C" void* VmmZaalokujRamkeKodu();
extern "C" bool VmmZapieczetujRamkeKodu(void* ramka);
extern "C" bool VmmZwolnijRamkeKodu(void* ramka);
extern "C" uint8_t VmmDiagStanRamkiKodu(void* ramka);
extern "C" void VmmDiagStatystykiRamekKodu(uint64_t wynik[10]);
// Odmapowanie strony jadra; zwraca PA do zwolnienia przez PMM.
extern "C" void* VmmOdmapujStroneJadra(void* va);
// Tylko strony dedykowanej, wspoldzielonej puli grafiki; zwraca PA do PMM.
extern "C" void* VmmOdmapujBuforGrafiki(void* va);
// Regresja: utworzenie i zniszczenie CR3 nie moze zwolnic wysokich tablic jadra.
extern "C" bool VmmTestujWspoldzieloneMapowanieJadra(const void* va);

extern "C" bool VmmNxGotowy();
extern "C" bool VmmMapujStroneBurV2(void*, void*, uint64_t);

extern "C" bool VmmMapujStroneBurV2WPrzestrzeni(void* pml4, void* va, void* pa, uint64_t flags);
