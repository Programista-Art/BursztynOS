/*
 * Bursztyn OS - Physical Memory Manager (PMM)
 *
 * Bitmapowy alokator fizycznych ramek 4 KiB.
 *
 * Wlasciwosci:
 *  - poprawne parsowanie struktury informacji Multiboot2,
 *  - uwalnianie tylko pelnych ramek nalezacych do MEMORY_AVAILABLE,
 *  - stale zabezpieczenie obrazu jadra, Multiboot2, modulow i framebufferu,
 *  - ochrona przed przydzieleniem MMIO LAPIC/IOAPIC,
 *  - ochrona przed double-free i zwalnianiem ramek spoza RAM,
 *  - next-fit zamiast skanowania zawsze od ramki 0,
 *  - synchronizacja PMM spinlockiem + lokalnym wylaczeniem IRQ,
 *  - brak zgadywania ilosci RAM, gdy mapa Multiboot2 jest uszkodzona.
 *
 * UWAGA O OBECNEJ ARCHITEKTURZE:
 *
 * boot.S tworzy tymczasowy identity mapping 0..4 GiB, ale nie tworzy HHDM.
 * Po inicjalizacji VMM ramki PMM sa dereferencjonowane przez walidowany
 * Direct-Map. Limit alokacji ponizej 1 GiB pozostaje wymaganiem DMA obecnych
 * sterownikow, a nie zalozeniem PA==VA.
 *
 * FAZA R1A (rozdzielenie PA/VA, docs/brb/decyzja-relokacja-jadra.md):
 *  - PMM nie interpretuje juz symboli linkera (__kernel_start/__kernel_end, VA) jako adresow fizycznych.
 *    Rezerwuje RZECZYWISTY podklad fizyczny obrazu opisany w zwalidowanym kontrakcie pamieci rozruchu
 *    (kontrakt_pamieci.h). Dla MB2 podklad jest MIERZONY przez aktywne tablice stron boot.S.
 *  - Obraz jadra nie jest juz dopisywany do puli "dostepnej" pamieci: jego ramki trafiaja wylacznie do
 *    Direct-Map (statyczne tablice stron obrazu sa czytane przez HHDM) i sa stale zarezerwowane.
 *  - Obraz lezacy na pamieci innej niz typ 1 (ACPI NVS, zarezerwowana, ACPI reclaimable, uszkodzona) albo
 *    poza RAM jest KRYTYCZNYM bledem wlasnosci pamieci: PMM konczy fail-closed i NIE zamienia takiej pamieci
 *    w dostepna. Uwaga: jadro moze takie nadpisanie jedynie WYKRYC po wejsciu - nie cofnie zniszczenia danych
 *    firmware dokonanego wczesniej przez zewnetrzny program rozruchowy.
 */

#if !defined(BURSZTYN_PMM_HOST_TEST) && !defined(BURSZTYN_LOCK_HOST_TEST)
#include "jadro/arch/diag_opoznienia_irq.h"
#endif
#include "pamiec.h"
#include "pmm_diagnostics.h"
#include "kontrakt_pamieci.h"
#include "hhdm_kontrakt.h"
#ifdef BURSZTYN_LOCK_HOST_TEST
extern uint64_t host_memory_irq_save();
extern void host_memory_irq_restore(uint64_t);
#endif

#include <stdint.h>
#include <stddef.h>

/* =========================================================================
 * STALE
 * ========================================================================= */

static uint64_t diagnostic_ram_bytes=0;
extern "C" uint64_t pmm_diagnostic_ram_bytes(){return diagnostic_ram_bytes;}

namespace {

constexpr uint64_t ROZMIAR_STRONY =
    static_cast<uint64_t>(ROZMIAR_RAMKI);

/*
 * PMM sledzi dokladnie pierwsze 4 GiB przestrzeni fizycznej.
 */
constexpr uint64_t MAKS_ADRES_FIZYCZNY_PMM =
    0x0000000100000000ULL;

constexpr uint64_t MAX_RAMEK =
    MAKS_ADRES_FIZYCZNY_PMM / ROZMIAR_STRONY;

constexpr uint64_t ROZMIAR_MAPY_BITOWEJ =
    MAX_RAMEK / 8ULL;

/*
 * Obecne urzadzenia DMA bez gwarantowanego adresowania 64-bitowego wymagaja
 * ramek ponizej 1 GiB.
 */
constexpr uint64_t MAKS_ADRES_ALOKOWALNY =
    0x0000000040000000ULL;

constexpr uint64_t MAX_RAMEK_ALOKOWALNYCH =
    MAKS_ADRES_ALOKOWALNY / ROZMIAR_STRONY;

constexpr uint64_t GRANICA_NISKIEJ_PAMIECI =
    0x00100000ULL;

/*
 * Standardowe adresy xAPIC/IOAPIC dla obecnego PC/QEMU.
 * ACPI MADT powinno docelowo zastapic hardkodowany adres IOAPIC.
 */
constexpr uint64_t LAPIC_MMIO =
    0xFEE00000ULL;

constexpr uint64_t IOAPIC_MMIO =
    0xFEC00000ULL;

constexpr uint32_t MULTIBOOT_TAG_TYPE_MODULE =
    3U;

constexpr uint32_t MULTIBOOT_MIN_TOTAL_SIZE =
    16U;

constexpr uint32_t MULTIBOOT_TAG_HEADER_SIZE =
    8U;

constexpr uint32_t MULTIBOOT_MMAP_HEADER_SIZE =
    16U;

constexpr uint32_t MULTIBOOT_MMAP_ENTRY_MIN_SIZE =
    sizeof(WpisMapyPamieciMB2);

/* =========================================================================
 * MAPY BITOWE
 * ========================================================================= */

/*
 * mapa_bitowa:
 *   1 = ramka jest aktualnie wolna
 *   0 = ramka jest zajeta / niedostepna
 *
 * Nazwe zachowujemy dla kompatybilnosci z dotychczasowym debugowaniem.
 */
alignas(64)
uint8_t mapa_bitowa[ROZMIAR_MAPY_BITOWEJ] = {};

/*
 * mapa_dostepnosci:
 *   1 = ramka nalezy do poprawnego regionu MEMORY_AVAILABLE i moze byc
 *       w przyszlosci zwolniona,
 *   0 = ramka nigdy nie moze trafic do zwyklego alokatora.
 *
 * Dzieki oddzielnej mapie ZwolnijRamke() nie moze przypadkiem "odblokowac"
 * kernela, framebufferu, MMIO albo nieistniejacej pamieci.
 */
alignas(64)
uint8_t mapa_dostepnosci[ROZMIAR_MAPY_BITOWEJ] = {};

/* Faza 6-S.5a-BOOT-SAFE: ten sam typ co widok rejestru w hhdm_kontrakt.h (walidacja VMM i sanityzacja zwalniania). */
using ZakresHHDM = HhdmKontrakt::Zakres;

constexpr size_t MAKS_ZAKRESOW_HHDM = 128;
constexpr size_t MAKS_WYLACZEN_HHDM = 16;

ZakresHHDM zakresy_hhdm[MAKS_ZAKRESOW_HHDM] = {};
ZakresHHDM wylaczenia_hhdm[MAKS_WYLACZEN_HHDM] = {};
size_t liczba_zakresow_hhdm = 0;
size_t liczba_wylaczen_hhdm = 0;
bool zakresy_hhdm_przepelnione = false;

/*
 * R1B / BOOT-SAFE: HHDM opublikowany przez VMM (InicjalizujVMM, ostatni krok publikacji - po walidacji tablic,
 * aktywacji CR3 i probie odczytu przez HHDM). Do tej chwili PMM nie pisze przez HHDM (sanityzacja niemozliwa = ramka
 * zostaje zajeta). Reset przy kazdej inicjalizacji PMM (nowy rejestr = nowa publikacja).
 */
bool direct_map_aktywny = false;

/* BOOT-SAFE (H4): rozliczenie zwolnien bez sanityzacji (ramki pozostawione zajete - nigdy nie wracaja do puli). */
uint64_t g_zatrzymane_ramki = 0;
uint64_t g_zatrzymane_przed_hhdm = 0;
uint64_t g_odmowy_sanityzacji = 0;
uint32_t g_ostatnia_decyzja = 0;
uint64_t g_ostatnia_bledna_pa = 0;

HhdmKontrakt::Rejestr rejestr_hhdm() {
    return {zakresy_hhdm, liczba_zakresow_hhdm, wylaczenia_hhdm, liczba_wylaczen_hhdm, zakresy_hhdm_przepelnione};
}

uint64_t ostatnia_alokacja = 0;

/* Kursorami dla pul uzytkownika, zeby strony Ring 3 nie przesuwaly puli DMA. */
uint64_t ostatnia_alokacja_uzytkownika_wysoka = 0;
uint64_t ostatnia_alokacja_uzytkownika_niska = 0;

bool pmm_zainicjalizowany = false;

/*
 * Blokada jest potrzebna po uruchomieniu schedulera. Lokalny CLI dodatkowo
 * zabezpiecza jeden CPU przed przerwaniem w srodku operacji PMM.
 */
uint32_t blokada_pmm = 0;

#if BURSZTYNDIAGVIRTIOINPUTINIT || defined(BURSZTYN_PMM_HOST_TEST)
uint64_t diagnostic_multiboot = 0;
#endif

/*
 * Kontrakt pamieci rozruchu (kopia nalezaca do jadra, zyje do konca pracy) i zainstalowany z niego uklad obrazu.
 * Uklad jest publikowany dopiero po pelnym sukcesie inicjalizacji PMM.
 */
KontraktPamieci::KontraktV1 kontrakt_rozruchu = {};
ObrazJadra::Uklad uklad_obrazu = {};
StatusPamieciRozruchu status_rozruchu = {};

/* =========================================================================
 * STRUKTURY MULTIBOOT2 NIEOBECNE W PUBLICZNYM NAGLOWKU
 * ========================================================================= */

struct TagModuluMB2 {
    uint32_t typ;
    uint32_t rozmiar;
    uint32_t mod_start;
    uint32_t mod_end;
} __attribute__((packed));

static_assert(
    sizeof(TagModuluMB2) == 16,
    "Stala czesc tagu modulu Multiboot2 musi miec 16 bajtow"
);

static_assert(
    offsetof(TagModuluMB2, mod_start) == 8,
    "Nieprawidlowy layout tagu modulu Multiboot2"
);

static_assert(
    offsetof(TagModuluMB2, mod_end) == 12,
    "Nieprawidlowy layout tagu modulu Multiboot2"
);

/* =========================================================================
 * SYNCHRONIZACJA
 * ========================================================================= */

struct StanPrzerwan {
    uint64_t rflags;
};

static inline StanPrzerwan wylacz_przerwania() {
    StanPrzerwan stan{};
#if defined(BURSZTYN_LOCK_HOST_TEST)
    stan.rflags = host_memory_irq_save();
#elif !defined(BURSZTYN_PMM_HOST_TEST)
    asm volatile(
        "pushfq\n\t"
        "popq %0\n\t"
        "cli"
        : "=r"(stan.rflags)
        :
        : "memory", "cc"
    );
#endif

    return stan;
}

static inline void przywroc_przerwania(
    StanPrzerwan stan
) {
#if defined(BURSZTYN_LOCK_HOST_TEST)
    host_memory_irq_restore(stan.rflags);
#elif !defined(BURSZTYN_PMM_HOST_TEST)
    if ((stan.rflags & (1ULL << 9)) != 0) {
        asm volatile(
            "sti"
            :
            :
            : "memory"
        );
    }
#else
    (void)stan;
#endif
}

static void zablokuj_pmm() {
    while (__atomic_exchange_n(
               &blokada_pmm,
               1U,
               __ATOMIC_ACQUIRE) != 0U) {

        while (__atomic_load_n(
                   &blokada_pmm,
                   __ATOMIC_RELAXED) != 0U) {
            asm volatile("pause");
        }
    }
}

static void odblokuj_pmm() {
    __atomic_store_n(
        &blokada_pmm,
        0U,
        __ATOMIC_RELEASE
    );
}

class BlokadaPMM {
public:
    BlokadaPMM()
        : stan_(wylacz_przerwania())
#if !defined(BURSZTYN_PMM_HOST_TEST) && !defined(BURSZTYN_LOCK_HOST_TEST)
        , pomiar_(DiagOpoznieniaIrq::Site::Pmm, (stan_.rflags & (1ULL << 9)) != 0)
#endif
    {
        zablokuj_pmm();
    }

    ~BlokadaPMM() {
        odblokuj_pmm();
#if !defined(BURSZTYN_PMM_HOST_TEST) && !defined(BURSZTYN_LOCK_HOST_TEST)
        pomiar_.finish();
#endif
        przywroc_przerwania(stan_);
    }

    BlokadaPMM(const BlokadaPMM&) = delete;
    BlokadaPMM& operator=(const BlokadaPMM&) = delete;

private:
    StanPrzerwan stan_;
#if !defined(BURSZTYN_PMM_HOST_TEST) && !defined(BURSZTYN_LOCK_HOST_TEST)
    DiagOpoznieniaIrq::Scope pomiar_;
#endif
};

/* =========================================================================
 * PODSTAWOWE OPERACJE BITOWE - WYMAGAJA POSIADANIA BLOKADY PMM
 * ========================================================================= */

static inline bool numer_ramki_poprawny(
    uint64_t numer_ramki
) {
    return numer_ramki < MAX_RAMEK;
}

static inline uint64_t indeks_bajtu(
    uint64_t numer_ramki
) {
    return numer_ramki >> 3;
}

static inline uint8_t maska_bitu(
    uint64_t numer_ramki
) {
    return static_cast<uint8_t>(
        1U << static_cast<uint8_t>(
            numer_ramki & 7ULL)
    );
}

static inline bool bit_ustawiony(
    const uint8_t* mapa,
    uint64_t numer_ramki
) {
    if (!mapa || !numer_ramki_poprawny(numer_ramki)) {
        return false;
    }

    return
        (mapa[indeks_bajtu(numer_ramki)] &
         maska_bitu(numer_ramki)) != 0;
}

static inline void ustaw_bit(
    uint8_t* mapa,
    uint64_t numer_ramki
) {
    if (!mapa || !numer_ramki_poprawny(numer_ramki)) {
        return;
    }

    mapa[indeks_bajtu(numer_ramki)] |=
        maska_bitu(numer_ramki);
}

static inline void wyczysc_bit(
    uint8_t* mapa,
    uint64_t numer_ramki
) {
    if (!mapa || !numer_ramki_poprawny(numer_ramki)) {
        return;
    }

    mapa[indeks_bajtu(numer_ramki)] &=
        static_cast<uint8_t>(
            ~maska_bitu(numer_ramki)
        );
}

static inline bool ramka_dostepna(
    uint64_t numer_ramki
) {
    return bit_ustawiony(
        mapa_dostepnosci,
        numer_ramki
    );
}

static inline bool ramka_wolna(
    uint64_t numer_ramki
) {
    return bit_ustawiony(
        mapa_bitowa,
        numer_ramki
    );
}

static inline void ustaw_ramke_wolna(
    uint64_t numer_ramki
) {
    if (!ramka_dostepna(numer_ramki)) {
        return;
    }

    ustaw_bit(
        mapa_bitowa,
        numer_ramki
    );
}

static inline void ustaw_ramke_zajeta(
    uint64_t numer_ramki
) {
    wyczysc_bit(
        mapa_bitowa,
        numer_ramki
    );
}

static inline void oznacz_ramke_jako_ram(
    uint64_t numer_ramki
) {
    if (!numer_ramki_poprawny(numer_ramki)) {
        return;
    }

    ustaw_bit(
        mapa_dostepnosci,
        numer_ramki
    );

    ustaw_bit(
        mapa_bitowa,
        numer_ramki
    );
}

static inline void zarezerwuj_ramke_na_stale(
    uint64_t numer_ramki
) {
    if (!numer_ramki_poprawny(numer_ramki)) {
        return;
    }

    /*
     * Usuniecie bitu dostepnosci powoduje, ze pozniejsze przypadkowe
     * ZwolnijRamke() nie przywroci tej ramki do puli.
     */
    wyczysc_bit(
        mapa_dostepnosci,
        numer_ramki
    );

    wyczysc_bit(
        mapa_bitowa,
        numer_ramki
    );
}

/* =========================================================================
 * ARYTMETYKA I WYROWNANIE
 * ========================================================================= */

static bool dodaj_u64(
    uint64_t a,
    uint64_t b,
    uint64_t* wynik
) {
    if (!wynik) return false;

    if (a > UINT64_MAX - b) {
        return false;
    }

    *wynik = a + b;
    return true;
}

static bool wyrownaj_w_gore_do_strony(
    uint64_t wartosc,
    uint64_t* wynik
) {
    if (!wynik) return false;

    if ((wartosc & (ROZMIAR_STRONY - 1ULL)) == 0) {
        *wynik = wartosc;
        return true;
    }

    const uint64_t dodatek =
        ROZMIAR_STRONY -
        (wartosc & (ROZMIAR_STRONY - 1ULL));

    return dodaj_u64(
        wartosc,
        dodatek,
        wynik
    );
}

static inline uint64_t wyrownaj_w_dol_do_strony(
    uint64_t wartosc
) {
    return
        wartosc &
        ~(ROZMIAR_STRONY - 1ULL);
}

#if BURSZTYNDIAGVIRTIOINPUTINIT || defined(BURSZTYN_PMM_HOST_TEST)
static bool wyrownaj_w_gore_do_8(
    uint64_t wartosc,
    uint64_t* wynik
) {
    if (!wynik) return false;

    if (wartosc >
        UINT64_MAX -
        MULTIBOOT2_MASKA_WYROWNANIA) {
        return false;
    }

    *wynik =
        (wartosc +
         MULTIBOOT2_MASKA_WYROWNANIA) &
        ~MULTIBOOT2_MASKA_WYROWNANIA;

    return true;
}
#endif

/* =========================================================================
 * BEZPIECZNE KOPIOWANIE MALYCH STRUKTUR
 * ========================================================================= */

static void kopiuj_bajty(
    void* cel,
    const void* zrodlo,
    size_t rozmiar
) {
    if (!cel || !zrodlo) return;

    uint8_t* dst =
        static_cast<uint8_t*>(cel);

    const uint8_t* src =
        static_cast<const uint8_t*>(zrodlo);

    for (size_t i = 0; i < rozmiar; ++i) {
        dst[i] = src[i];
    }
}

/* =========================================================================
 * OPERACJE NA ZAKRESACH - WYMAGAJA POSIADANIA BLOKADY PMM
 * ========================================================================= */

/*
 * Oznacza jako zwykly RAM tylko PELNE strony calkowicie zawarte w regionie
 * MEMORY_AVAILABLE.
 */
static void dodaj_dostepny_zakres(
    uint64_t poczatek,
    uint64_t dlugosc
) {
    if (dlugosc == 0) return;
    if (poczatek >= MAKS_ADRES_FIZYCZNY_PMM) return;

    uint64_t koniec = 0;

    if (dlugosc >
        MAKS_ADRES_FIZYCZNY_PMM - poczatek) {
        koniec = MAKS_ADRES_FIZYCZNY_PMM;
    } else {
        koniec = poczatek + dlugosc;
    }

    uint64_t start_wyrownany = 0;

    if (!wyrownaj_w_gore_do_strony(
            poczatek,
            &start_wyrownany)) {
        return;
    }

    const uint64_t koniec_wyrownany =
        wyrownaj_w_dol_do_strony(
            koniec
        );

    if (start_wyrownany >= koniec_wyrownany) {
        return;
    }

    const uint64_t pierwsza_ramka =
        start_wyrownany / ROZMIAR_STRONY;

    const uint64_t ramka_za_koncem =
        koniec_wyrownany / ROZMIAR_STRONY;

    if (liczba_zakresow_hhdm >=
        MAKS_ZAKRESOW_HHDM) {
        zakresy_hhdm_przepelnione = true;
        return;
    }

    zakresy_hhdm[liczba_zakresow_hhdm++] = {
        start_wyrownany,
        koniec_wyrownany
    };

    for (uint64_t ramka = pierwsza_ramka;
         ramka < ramka_za_koncem;
         ++ramka) {

        oznacz_ramke_jako_ram(ramka);
    }

    if (ramka_za_koncem >
        najwyzsza_znaleziona_ramka) {

        najwyzsza_znaleziona_ramka =
            ramka_za_koncem;
    }
}

/*
 * R1A: dopisuje wyrownany do stron zakres WYLACZNIE do Direct-Map (HHDM), bez nadawania ramkom statusu
 * "dostepnej pamieci". Uzywane dla podkladu obrazu jadra: VMM czyta statyczne tablice stron obrazu przez HHDM,
 * ale ramki obrazu nigdy nie moga trafic do alokatora (mapa_dostepnosci pozostaje 0). Wczesniej obraz byl
 * dopisywany przez dodaj_dostepny_zakres() i dopiero potem rezerwowany - co zamienialo np. ACPI NVS pod obrazem
 * w "dostepna" pamiec. Wynik netto dla obrazu na zwyklym RAM jest identyczny.
 */
static bool dodaj_zakres_direct_map(
    uint64_t poczatek,
    uint64_t dlugosc
) {
    uint64_t koniec = 0;
    if (dlugosc == 0 ||
        (poczatek & (ROZMIAR_STRONY - 1ULL)) != 0 ||
        (dlugosc & (ROZMIAR_STRONY - 1ULL)) != 0 ||
        !dodaj_u64(poczatek, dlugosc, &koniec) ||
        koniec > MAKS_ADRES_FIZYCZNY_PMM) {
        return false;
    }
    if (liczba_zakresow_hhdm >= MAKS_ZAKRESOW_HHDM) {
        zakresy_hhdm_przepelnione = true;
        return false;
    }
    zakresy_hhdm[liczba_zakresow_hhdm++] = {poczatek, koniec};
    if (koniec / ROZMIAR_STRONY > najwyzsza_znaleziona_ramka) {
        najwyzsza_znaleziona_ramka = koniec / ROZMIAR_STRONY;
    }
    return true;
}

/*
 * Rezerwacja stalego obszaru zajmuje kazda strone, ktora choc czesciowo
 * przecina wskazany zakres.
 */
static void zarezerwuj_zakres_na_stale(
    uint64_t poczatek,
    uint64_t dlugosc
) {
    if (dlugosc == 0) return;
    if (poczatek >= MAKS_ADRES_FIZYCZNY_PMM) return;

    uint64_t koniec = 0;

    if (dlugosc >
        MAKS_ADRES_FIZYCZNY_PMM - poczatek) {
        koniec = MAKS_ADRES_FIZYCZNY_PMM;
    } else {
        koniec = poczatek + dlugosc;
    }

    const uint64_t start_wyrownany =
        wyrownaj_w_dol_do_strony(
            poczatek
        );

    uint64_t koniec_wyrownany = 0;

    if (!wyrownaj_w_gore_do_strony(
            koniec,
            &koniec_wyrownany)) {

        koniec_wyrownany =
            MAKS_ADRES_FIZYCZNY_PMM;
    }

    if (koniec_wyrownany >
        MAKS_ADRES_FIZYCZNY_PMM) {

        koniec_wyrownany =
            MAKS_ADRES_FIZYCZNY_PMM;
    }

    if (start_wyrownany >= koniec_wyrownany) {
        return;
    }

    const uint64_t pierwsza_ramka =
        start_wyrownany / ROZMIAR_STRONY;

    const uint64_t ramka_za_koncem =
        koniec_wyrownany / ROZMIAR_STRONY;

    for (uint64_t ramka = pierwsza_ramka;
         ramka < ramka_za_koncem;
         ++ramka) {

        zarezerwuj_ramke_na_stale(
            ramka
        );
    }
}

/*
 * Usuwa z HHDM kazda strone przecinajaca wskazany zakres. Uzywane dla
 * urzadzen i framebufferu, ktore maja dedykowane mapowania z typem cache
 * innym niz WB.
 */
static void usun_zakres_z_hhdm(
    uint64_t poczatek,
    uint64_t dlugosc
) {
    if (dlugosc == 0 ||
        poczatek >= MAKS_ADRES_FIZYCZNY_PMM) {
        return;
    }

    uint64_t koniec = 0;
    if (dlugosc >
        MAKS_ADRES_FIZYCZNY_PMM - poczatek) {
        koniec = MAKS_ADRES_FIZYCZNY_PMM;
    } else {
        koniec = poczatek + dlugosc;
    }

    const uint64_t poczatek_wyrownany =
        wyrownaj_w_dol_do_strony(poczatek);

    uint64_t koniec_wyrownany = 0;
    if (!wyrownaj_w_gore_do_strony(
            koniec,
            &koniec_wyrownany) ||
        koniec_wyrownany >
            MAKS_ADRES_FIZYCZNY_PMM) {
        koniec_wyrownany =
            MAKS_ADRES_FIZYCZNY_PMM;
    }

    if (liczba_wylaczen_hhdm >=
        MAKS_WYLACZEN_HHDM) {
        zakresy_hhdm_przepelnione = true;
        return;
    }

    wylaczenia_hhdm[liczba_wylaczen_hhdm++] = {
        poczatek_wyrownany,
        koniec_wyrownany
    };
}

/*
 * Rezerwacja obszaru modulu Multiboot2.
 * Oznacza ramki jako zajete w mapa_bitowa, aby alokator PMM ich nie przydzielil,
 * ale zachowuje bit w mapa_dostepnosci dla prawidlowego RAM-u, dzieki czemu
 * po zaimportowaniu zawartosci do PSF ramki moga zostac zwolnione do puli (OdblokujZakres).
 */
static void zarezerwuj_zakres_modulu(
    uint64_t poczatek,
    uint64_t dlugosc
) {
    if (dlugosc == 0) return;
    if (poczatek >= MAKS_ADRES_FIZYCZNY_PMM) return;

    uint64_t koniec = 0;

    if (dlugosc >
        MAKS_ADRES_FIZYCZNY_PMM - poczatek) {
        koniec = MAKS_ADRES_FIZYCZNY_PMM;
    } else {
        koniec = poczatek + dlugosc;
    }

    const uint64_t start_wyrownany =
        wyrownaj_w_dol_do_strony(
            poczatek
        );

    uint64_t koniec_wyrownany = 0;

    if (!wyrownaj_w_gore_do_strony(
            koniec,
            &koniec_wyrownany)) {

        koniec_wyrownany =
            MAKS_ADRES_FIZYCZNY_PMM;
    }

    if (koniec_wyrownany >
        MAKS_ADRES_FIZYCZNY_PMM) {

        koniec_wyrownany =
            MAKS_ADRES_FIZYCZNY_PMM;
    }

    if (start_wyrownany >= koniec_wyrownany) {
        return;
    }

    const uint64_t pierwsza_ramka =
        start_wyrownany / ROZMIAR_STRONY;

    const uint64_t ramka_za_koncem =
        koniec_wyrownany / ROZMIAR_STRONY;

    for (uint64_t ramka = pierwsza_ramka;
         ramka < ramka_za_koncem;
         ++ramka) {

        if (!numer_ramki_poprawny(ramka)) {
            continue;
        }

        ustaw_ramke_zajeta(
            ramka
        );
    }
}

/* =========================================================================
 * WALIDACJA STRUKTURY INFORMACJI MULTIBOOT2
 * ========================================================================= */

#if BURSZTYNDIAGVIRTIOINPUTINIT || defined(BURSZTYN_PMM_HOST_TEST)
/* Parser MBI dla diagnostyki wlascicieli stron (inicjalizacja korzysta z adaptera kontraktu). */
struct ZakresMultiboot {
    uint64_t poczatek;
    uint64_t koniec;
};

static bool pobierz_zakres_multiboot(
    uint64_t adres_info_multiboot,
    ZakresMultiboot* wynik
) {
    if (!wynik) return false;
    if (adres_info_multiboot == 0) return false;

    /*
     * Multiboot2 wymaga 8-bajtowego wyrownania adresu struktury.
     */
    if ((adres_info_multiboot &
         (MULTIBOOT2_WYROWNANIE_TAGU - 1ULL)) != 0) {
        return false;
    }

    const uint32_t calkowity_rozmiar =
        *reinterpret_cast<const uint32_t*>(
            adres_info_multiboot
        );

    if (calkowity_rozmiar <
        MULTIBOOT_MIN_TOTAL_SIZE) {
        return false;
    }

    uint64_t koniec = 0;

    if (!dodaj_u64(
            adres_info_multiboot,
            static_cast<uint64_t>(
                calkowity_rozmiar),
            &koniec)) {
        return false;
    }

    if (koniec <= adres_info_multiboot + 8ULL) {
        return false;
    }

    wynik->poczatek =
        adres_info_multiboot;

    wynik->koniec =
        koniec;

    return true;
}

template <typename Funkcja>
static bool przejdz_po_tagach_multiboot(
    const ZakresMultiboot& mb,
    Funkcja funkcja
) {
    uint64_t aktualny =
        mb.poczatek + 8ULL;

    bool znaleziono_koniec = false;

    while (aktualny < mb.koniec) {
        if (mb.koniec - aktualny <
            MULTIBOOT_TAG_HEADER_SIZE) {
            return false;
        }

        const WpisTaguMB2* tag =
            reinterpret_cast<const WpisTaguMB2*>(
                aktualny
            );

        const uint32_t rozmiar =
            tag->rozmiar;

        if (rozmiar <
            MULTIBOOT_TAG_HEADER_SIZE) {
            return false;
        }

        uint64_t koniec_tagu = 0;

        if (!dodaj_u64(
                aktualny,
                static_cast<uint64_t>(rozmiar),
                &koniec_tagu)) {
            return false;
        }

        if (koniec_tagu > mb.koniec) {
            return false;
        }

        if (tag->typ == MULTIBOOT_TAG_TYPE_END) {
            if (rozmiar != 8U) {
                return false;
            }

            znaleziono_koniec = true;
            break;
        }

        if (!funkcja(tag)) {
            return false;
        }

        uint64_t krok = 0;

        if (!wyrownaj_w_gore_do_8(
                static_cast<uint64_t>(rozmiar),
                &krok)) {
            return false;
        }

        if (krok == 0 ||
            krok > mb.koniec - aktualny) {
            return false;
        }

        aktualny += krok;
    }

    return znaleziono_koniec;
}

#endif

/* =========================================================================
 * PARSOWANIE MAPY PAMIECI
 * ========================================================================= */

static bool przetworz_mape_pamieci(
    const WpisTaguMB2* zwykly_tag
) {
    if (!zwykly_tag) return false;

    if (zwykly_tag->rozmiar <
        MULTIBOOT_MMAP_HEADER_SIZE) {
        return false;
    }

    const TagMapyPamieciMB2* mapa =
        reinterpret_cast<const TagMapyPamieciMB2*>(
            zwykly_tag
        );

    if (mapa->rozmiar_wpisu <
        MULTIBOOT_MMAP_ENTRY_MIN_SIZE) {
        return false;
    }

    const uint64_t payload =
        static_cast<uint64_t>(
            mapa->rozmiar -
            MULTIBOOT_MMAP_HEADER_SIZE
        );

    if (payload == 0) {
        return false;
    }

    /*
     * Dodatkowe bajty w przyszlym formacie wpisu sa dozwolone,
     * ale liczba bajtow calego payloadu musi byc wielokrotnoscia
     * entry_size.
     */
    if ((payload %
         static_cast<uint64_t>(
             mapa->rozmiar_wpisu)) != 0) {
        return false;
    }

    const uint64_t liczba_wpisow =
        payload /
        static_cast<uint64_t>(
            mapa->rozmiar_wpisu);

    const uint8_t* baza_wpisow =
        reinterpret_cast<const uint8_t*>(
            zwykly_tag
        ) +
        MULTIBOOT_MMAP_HEADER_SIZE;

    for (uint64_t i = 0;
         i < liczba_wpisow;
         ++i) {

        const uint64_t offset =
            i *
            static_cast<uint64_t>(
                mapa->rozmiar_wpisu);

        WpisMapyPamieciMB2 wpis{};

        kopiuj_bajty(
            &wpis,
            baza_wpisow + offset,
            sizeof(wpis)
        );

        if (wpis.typ_obszaru !=
            MULTIBOOT_MEMORY_AVAILABLE) {
            continue;
        }

        if(wpis.adres_bazowy<=UINT64_MAX-wpis.dlugosc && diagnostic_ram_bytes<=UINT64_MAX-wpis.dlugosc)
            diagnostic_ram_bytes+=wpis.dlugosc;
        dodaj_dostepny_zakres(
            wpis.adres_bazowy,
            wpis.dlugosc
        );
    }

    return true;
}

/* =========================================================================
 * REZERWACJA OBIEKTOW OPISANYCH PRZEZ MULTIBOOT2
 *
 * R1A: moduly i framebuffer sa opisywane przez adapter zgodnosci MB2 jako zakresy kontraktu pamieci rozruchu
 * (KontraktPamieci::zbuduj_z_multiboot2, te same reguly pomijania co dotychczas) i rezerwowane w
 * InicjalizujPMMZKontraktem().
 * ========================================================================= */

/* =========================================================================
 * RESET STANU PMM
 * ========================================================================= */

static void wyzeruj_stan_pmm() {
    diagnostic_ram_bytes=0;
    for (uint64_t i = 0;
         i < ROZMIAR_MAPY_BITOWEJ;
         ++i) {

        mapa_bitowa[i] = 0;
        mapa_dostepnosci[i] = 0;
    }

    for (size_t i = 0;
         i < MAKS_ZAKRESOW_HHDM;
         ++i) {
        zakresy_hhdm[i] = {};
    }

    for (size_t i = 0;
         i < MAKS_WYLACZEN_HHDM;
         ++i) {
        wylaczenia_hhdm[i] = {};
    }

    liczba_zakresow_hhdm = 0;
    liczba_wylaczen_hhdm = 0;
    zakresy_hhdm_przepelnione = false;
    direct_map_aktywny = false;
    g_zatrzymane_ramki = 0;
    g_zatrzymane_przed_hhdm = 0;
    g_odmowy_sanityzacji = 0;
    g_ostatnia_decyzja = 0;
    g_ostatnia_bledna_pa = 0;

    najwyzsza_znaleziona_ramka = 0;
    ostatnia_alokacja = 0;
    ostatnia_alokacja_uzytkownika_wysoka = 0;
    ostatnia_alokacja_uzytkownika_niska = 0;
    pmm_zainicjalizowany = false;
}

/* =========================================================================
 * PUBLICZNE OPERACJE NA POJEDYNCZEJ RAMCE
 * ========================================================================= */

static bool adres_na_numer_ramki(
    uint64_t adres_fizyczny,
    uint64_t* numer_ramki
) {
    if (!numer_ramki) return false;

    if (adres_fizyczny >=
        MAKS_ADRES_FIZYCZNY_PMM) {
        return false;
    }

    *numer_ramki =
        adres_fizyczny /
        ROZMIAR_STRONY;

    return numer_ramki_poprawny(
        *numer_ramki
    );
}

} // namespace

/* =========================================================================
 * ZMIENNE PUBLICZNE PMM
 * ========================================================================= */

uint64_t najwyzsza_znaleziona_ramka = 0;

/* =========================================================================
 * API PMM
 * ========================================================================= */

bool CzyZakresWMapowaniuFizycznym(
    uint64_t adres_fizyczny,
    size_t rozmiar
) {
    if (rozmiar == 0 ||
        adres_fizyczny >=
            MAKS_ADRES_FIZYCZNY_PMM) {
        return false;
    }

    const uint64_t n =
        static_cast<uint64_t>(rozmiar);

    if (n >
        MAKS_ADRES_FIZYCZNY_PMM -
            adres_fizyczny) {
        return false;
    }

    const uint64_t koniec =
        adres_fizyczny + n;

    BlokadaPMM blokada;

    if (!pmm_zainicjalizowany ||
        zakresy_hhdm_przepelnione) {
        return false;
    }

    bool w_ram = false;

    for (size_t i = 0;
         i < liczba_zakresow_hhdm;
         ++i) {
        if (adres_fizyczny >=
                zakresy_hhdm[i].poczatek &&
            koniec <=
                zakresy_hhdm[i].koniec) {
            w_ram = true;
            break;
        }
    }

    if (!w_ram) return false;

    for (size_t i = 0;
         i < liczba_wylaczen_hhdm;
         ++i) {
        if (adres_fizyczny <
                wylaczenia_hhdm[i].koniec &&
            koniec >
                wylaczenia_hhdm[i].poczatek) {
            return false;
        }
    }

    return true;
}

/*
 * BOOT-SAFE-R (R-B1): KONTRAKT DOSTEPU HHDM. Wynik jest wskaznikiem DO DEREFERENCJI, wiec wymaga trzech warunkow:
 *   1. HHDM opublikowany przez VMM (direct_map_aktywny - ostatnia operacja InicjalizujVMM, po walidacji H1 i
 *      aktywacji CR3; przed nia pod BAZA_MAPOWANIA_FIZYCZNEGO + pa moze nie byc zadnego mapowania),
 *   2. caly przedzial [pa, pa + rozmiar) w rejestrze HHDM (CzyZakresWMapowaniuFizycznym: rozmiar > 0, bez
 *      przepelnienia, ponizej MAKS_ADRES_FIZYCZNY_PMM, w jednym zakresie RAM, bez przeciecia wylaczen),
 *   3. PMM zainicjalizowany (sprawdzane w 2).
 * Prawo zapisu NIE wynika z wyniku: aliasy ramek R/O podkladu obrazu sa tylko do odczytu (hhdm_kontrakt.h,
 * ObrazJadra::ramka_dopuszcza_zapis) - zapisujacy wywolujacy uzywaja wylacznie ramek PMM (nigdy obrazu).
 * Sama arytmetyka adresu (bez dereferencji) nie wymaga tego API. Kontrolowana walidacja rozruchowa po aktywacji CR3,
 * a przed publikacja, jest wylacznie w vmm.cpp (OpsInicjalizacjiVmm::hhdm_czytelny) - nie przez ta funkcje.
 * Odczyt flagi publikacji bez BlokadaPMM (jeden zapis, release/acquire); CzyZakresWMapowaniuFizycznym bierze
 * BlokadaPMM - nie wolno wolac tej funkcji pod BlokadaPMM (kolejnosc VMM -> PMM, bez rekursji).
 */
void* FizycznyZakresDoWirtualnego(
    uint64_t adres_fizyczny,
    size_t rozmiar
) {
    if (!__atomic_load_n(&direct_map_aktywny, __ATOMIC_ACQUIRE)) {
        return nullptr;
    }

    if (!CzyZakresWMapowaniuFizycznym(
            adres_fizyczny,
            rozmiar)) {
        return nullptr;
    }

    return reinterpret_cast<void*>(
        BAZA_MAPOWANIA_FIZYCZNEGO +
        adres_fizyczny
    );
}

bool WirtualnyDoFizycznego(
    const void* adres_wirtualny,
    uint64_t* adres_fizyczny
) {
    if (!adres_wirtualny ||
        !adres_fizyczny) {
        return false;
    }

    const uint64_t va =
        reinterpret_cast<uint64_t>(
            adres_wirtualny
        );

    if (va < BAZA_MAPOWANIA_FIZYCZNEGO ||
        va >= BAZA_MAPOWANIA_FIZYCZNEGO +
            ROZMIAR_MAPOWANIA_FIZYCZNEGO) {
        return false;
    }

    const uint64_t fiz =
        va - BAZA_MAPOWANIA_FIZYCZNEGO;

    if (!CzyZakresWMapowaniuFizycznym(
            fiz,
            1U)) {
        return false;
    }

    *adres_fizyczny = fiz;
    return true;
}

void OdblokujRamke(
    uint64_t adres_fizyczny
) {
    BlokadaPMM blokada;

    if (!pmm_zainicjalizowany) {
        return;
    }

    uint64_t numer_ramki = 0;

    if (!adres_na_numer_ramki(
            adres_fizyczny,
            &numer_ramki)) {
        return;
    }

    /*
     * Nie zmieniamy bitu mapa_dostepnosci.
     * Ramka stale zarezerwowana nie moze zostac "ożywiona" tym API.
     */
    ustaw_ramke_wolna(
        numer_ramki
    );

    if (numer_ramki <
        ostatnia_alokacja) {
        ostatnia_alokacja =
            numer_ramki;
    }
}

void OdblokujZakres(
    uint64_t adres_fizyczny,
    uint64_t dlugosc
) {
    if (dlugosc == 0 || adres_fizyczny >= MAKS_ADRES_FIZYCZNY_PMM) {
        return;
    }

    BlokadaPMM blokada;

    if (!pmm_zainicjalizowany) {
        return;
    }

    uint64_t start_wyrownany = wyrownaj_w_dol_do_strony(adres_fizyczny);
    uint64_t koniec = 0;

    if (!dodaj_u64(adres_fizyczny, dlugosc, &koniec)) {
        koniec = MAKS_ADRES_FIZYCZNY_PMM;
    }
    if (koniec > MAKS_ADRES_FIZYCZNY_PMM) {
        koniec = MAKS_ADRES_FIZYCZNY_PMM;
    }

    uint64_t koniec_wyrownany = 0;
    if (!wyrownaj_w_gore_do_strony(koniec, &koniec_wyrownany)) {
        koniec_wyrownany = MAKS_ADRES_FIZYCZNY_PMM;
    }
    if (koniec_wyrownany > MAKS_ADRES_FIZYCZNY_PMM) {
        koniec_wyrownany = MAKS_ADRES_FIZYCZNY_PMM;
    }

    const uint64_t pierwsza_ramka = start_wyrownany / ROZMIAR_STRONY;
    const uint64_t ramka_za_koncem = koniec_wyrownany / ROZMIAR_STRONY;
    const uint64_t limit_niski = GRANICA_NISKIEJ_PAMIECI / ROZMIAR_STRONY;

    /* R1A: ramki RZECZYWISTEGO podkladu obrazu (nie VA z linkera); i tak maja mapa_dostepnosci == 0. */
    const uint64_t k_start_ramka = uklad_obrazu.pa_poczatek / ROZMIAR_STRONY;
    const uint64_t k_end_ramka = uklad_obrazu.pa_koniec / ROZMIAR_STRONY;

    uint64_t najnizsza_odblokowana = UINT64_MAX;

    for (uint64_t ramka = pierwsza_ramka; ramka < ramka_za_koncem; ++ramka) {
        if (!numer_ramki_poprawny(ramka)) {
            continue;
        }

        if (ramka < limit_niski) {
            continue;
        }

        if (ramka >= k_start_ramka && ramka < k_end_ramka) {
            continue;
        }

        if (!ramka_dostepna(ramka)) {
            continue;
        }

        if (ramka_wolna(ramka)) {
            continue;
        }

        ustaw_ramke_wolna(ramka);

        if (ramka < najnizsza_odblokowana) {
            najnizsza_odblokowana = ramka;
        }
    }

    if (najnizsza_odblokowana < ostatnia_alokacja) {
        ostatnia_alokacja = najnizsza_odblokowana;
    }
}

void ZabezpieczRamke(
    uint64_t adres_fizyczny
) {
    BlokadaPMM blokada;

    if (!pmm_zainicjalizowany) {
        return;
    }

    uint64_t numer_ramki = 0;

    if (!adres_na_numer_ramki(
            adres_fizyczny,
            &numer_ramki)) {
        return;
    }

    ustaw_ramke_zajeta(
        numer_ramki
    );
}

bool CzyRamkaWolna(
    uint64_t adres_fizyczny
) {
    BlokadaPMM blokada;

    if (!pmm_zainicjalizowany) {
        return false;
    }

    uint64_t numer_ramki = 0;

    if (!adres_na_numer_ramki(
            adres_fizyczny,
            &numer_ramki)) {
        return false;
    }

    return
        ramka_dostepna(numer_ramki) &&
        ramka_wolna(numer_ramki);
}

/* =========================================================================
 * INICJALIZACJA
 * ========================================================================= */

/*
 * R1A: srodowisko adaptera rozruchu.
 *
 * Jadro: symbole linkera (VA), dostep do pamieci rozruchu przez PA-jako-wskaznik WYLACZNIE ponizej 4 GiB
 * (gwarancja mapy tozsamosciowej boot.S przed VMM, FLAGA_TOZSAMOSC_4GIB_PRZED_VMM) i pomiar podkladu obrazu
 * przejsciem po AKTYWNYCH tablicach stron (CR3). Host: wartosci podstawiane przez testy (PmmHost).
 */
#ifdef BURSZTYN_PMM_HOST_TEST
namespace PmmHost {
KontraktPamieci::SymboleObrazu symbole = {0x100000ULL, 0x100050ULL, 0x101000ULL, 0x17F000ULL, 0x180000ULL,
                                          0x1BF000ULL, 0x1C0000ULL, 0x1FF800ULL, 0x200000ULL};
bool (*tlumacz)(uint64_t va, uint64_t* pa) = nullptr;            // nullptr = PA == VA
const uint8_t* (*dostep)(uint64_t pa, uint64_t n) = nullptr;   // nullptr = adres hosta (dotychczasowe testy)
uint64_t cr3 = 0;
/* BOOT-SAFE: host nie ma HHDM - zerowanie przy zwalnianiu trafia tu (nullptr = brak efektu, jak dawniej). Wolane
 * WYLACZNIE po decyzji ZWOLNIJ kontraktu sanityzacji, z tym samym zakresem, ktory jadro zeruje przez HHDM. */
void (*zeruj)(uint64_t pa, uint64_t bajty) = nullptr;
} // namespace PmmHost
#endif

#ifndef BURSZTYN_PMM_HOST_TEST
/* Konce zawartosci segmentow PT_LOAD (linker.ld); reszta symboli jest w pamiec.h. */
extern "C" uint8_t __boot_end[];
extern "C" uint8_t __kernel_dynamic_end[];
#endif

namespace {

KontraktPamieci::SymboleObrazu symbole_obrazu() {
#ifdef BURSZTYN_PMM_HOST_TEST
    return PmmHost::symbole;
#else
    return {
        reinterpret_cast<uint64_t>(__kernel_start),
        reinterpret_cast<uint64_t>(__boot_end),
        reinterpret_cast<uint64_t>(__text_start),
        reinterpret_cast<uint64_t>(__text_end),
        reinterpret_cast<uint64_t>(__rodata_start),
        reinterpret_cast<uint64_t>(__rodata_end),
        reinterpret_cast<uint64_t>(__data_start),
        reinterpret_cast<uint64_t>(__kernel_dynamic_end),
        reinterpret_cast<uint64_t>(__kernel_end),
    };
#endif
}

const uint8_t* dostep_rozruchu(uint64_t pa, uint64_t n) {
#ifdef BURSZTYN_PMM_HOST_TEST
    if (PmmHost::dostep) return PmmHost::dostep(pa, n);
    return n ? reinterpret_cast<const uint8_t*>(pa) : nullptr;
#else
    uint64_t koniec = 0;
    if (pa == 0 || n == 0 || !dodaj_u64(pa, n, &koniec) ||
        koniec > KontraktPamieci::LIMIT_DOSTEPU_TOZSAMOSCIOWEGO) {
        return nullptr;
    }
    return reinterpret_cast<const uint8_t*>(pa);
#endif
}

#ifndef BURSZTYN_PMM_HOST_TEST
/*
 * Tlumaczy VA przez aktywne tablice stron (4 poziomy, strony 4 KiB / 2 MiB / 1 GiB). Tablice sa czytane przez
 * PA-jako-wskaznik, co jest poprawne WYLACZNIE przed VMM pod mapa tozsamosciowa boot.S (tablice w .bss obrazu,
 * < 4 GiB). Kazdy adres tablicy jest sprawdzany wzgledem tej granicy.
 */
template <class TabelaDostepna>
bool tlumacz_przez_aktywne_tablice(uint64_t va, uint64_t* pa, TabelaDostepna tabela_dostepna) {
    if (!pa || va >= Adresy::KONIEC_DOLNEJ_POLOWY) return false;
    uint64_t cr3 = 0;
    asm volatile("mov %%cr3, %0" : "=r"(cr3) : : "memory");
    uint64_t tabela = cr3 & ObrazJadra::MASKA_ADRESU_4K;
    for (int poziom = 4; poziom >= 1; --poziom) {
        if (tabela == 0 || tabela > KontraktPamieci::LIMIT_DOSTEPU_TOZSAMOSCIOWEGO - ROZMIAR_STRONY ||
            !tabela_dostepna(tabela)) {
            return false;
        }
        const unsigned przesuniecie = 12U + 9U * static_cast<unsigned>(poziom - 1);
        const uint64_t wpis = reinterpret_cast<const volatile uint64_t*>(tabela)[(va >> przesuniecie) & 0x1FFULL];
        if ((wpis & 1ULL) == 0) return false;
        const uint64_t rozmiar = 1ULL << przesuniecie;
        if (poziom == 1 || ((poziom == 2 || poziom == 3) && (wpis & ObrazJadra::PDE_PS))) {
            const uint64_t baza = wpis & ObrazJadra::MASKA_ADRESU_4K & ~(rozmiar - 1ULL);
            *pa = baza | (va & (rozmiar - 1ULL));
            return true;
        }
        tabela = wpis & ObrazJadra::MASKA_ADRESU_4K;
    }
    return false;
}

uint64_t odczytaj_cr3_rozruchu() {
    uint64_t cr3 = 0;
    asm volatile("mov %%cr3, %0" : "=r"(cr3) : : "memory");
    return cr3;
}
#endif

bool tlumacz_obraz(uint64_t va, uint64_t* pa) {
#ifdef BURSZTYN_PMM_HOST_TEST
    if (PmmHost::tlumacz) return PmmHost::tlumacz(va, pa);
    if (!pa) return false;
    *pa = va;
    return true;
#else
    // MB2: tablice boot.S w .bss obrazu, pod blanketowa tozsamoscia 0..4 GiB boot.S.
    return tlumacz_przez_aktywne_tablice(va, pa, [](uint64_t) { return true; });
#endif
}

void ustaw_status(KontraktPamieci::Blad blad, uint32_t typ, uint64_t adres, uint32_t szczegol) {
    status_rozruchu.kod = static_cast<uint32_t>(blad);
    status_rozruchu.typ_mapy = typ;
    status_rozruchu.adres = adres;
    status_rozruchu.szczegol = szczegol;
    status_rozruchu.opis = KontraktPamieci::opis_bledu(blad);
}

/* Zakresy, ktore program rozruchowy zaladowal do RAM i ktore musza lezec WYLACZNIE na pamieci typu 1. */
bool wymaga_pokrycia_ram(uint32_t rodzaj) {
    return rodzaj == KontraktPamieci::RODZAJ_OBRAZ_JADRA ||
           rodzaj == KontraktPamieci::RODZAJ_TABLICE_STRON_ROZRUCHU ||
           rodzaj == KontraktPamieci::RODZAJ_ODZYSKIWALNY_ROZRUCHU;
}

} // namespace

/* =========================================================================
 * R1B: NATYWNE WEJSCIE 64-BIT, DOSTEP FIZYCZNY, ZASOBY ROZRUCHU
 * ========================================================================= */

namespace {
#ifdef BURSZTYN_PMM_HOST_TEST
bool host_tlumacz_kontraktu(const KontraktPamieci::KontraktV1&, uint64_t va, uint64_t* pa) {
    return tlumacz_obraz(va, pa);
}
#endif
} // namespace

/*
 * Przyjecie kontraktu z natywnego wejscia: odczyt dokladnie sizeof(KontraktV1) spod RSI (tozsamosc < 4 GiB),
 * pelna walidacja kopii, spojnosc z aktywnym CR3 i POMIAR podkladu przez tablice przejscia - wolno czytac tylko
 * tablice lezace w zakresach TABLICE_STRON_ROZRUCHU kontraktu (FLAGA_TOZSAMOSC_ZASOBOW: tylko one sa mapowane).
 * Wynik: kopia w .bss jadra; blad w PmmStatusRozruchu().
 */
const KontraktPamieci::KontraktV1* PrzyjmijKontraktNatywny(uint64_t pa_kontraktu, uint64_t cr3_aktywny) {
    static KontraktPamieci::KontraktV1 kopia_natywna{};
    ObrazJadra::Uklad uklad{};
    ObrazJadra::BladUkladu bu = ObrazJadra::BladUkladu::OK;
    const KontraktPamieci::OczekiwanyObraz oczekiwany = KontraktPamieci::oczekiwany_z_symboli(symbole_obrazu());
    const KontraktPamieci::Blad b = KontraktPamieci::przyjmij_kontrakt_natywny(
        pa_kontraktu, cr3_aktywny, oczekiwany,
        [](uint64_t pa, uint64_t n) { return dostep_rozruchu(pa, n); },
#ifdef BURSZTYN_PMM_HOST_TEST
        host_tlumacz_kontraktu,
#else
        [](const KontraktPamieci::KontraktV1& k, uint64_t va, uint64_t* pa) {
            return tlumacz_przez_aktywne_tablice(va, pa, [&](uint64_t tab) {
                for (uint32_t i = 0; i < k.liczba_zakresow; ++i) {
                    const KontraktPamieci::Zakres& z = k.zakresy[i];
                    if (z.rodzaj == KontraktPamieci::RODZAJ_TABLICE_STRON_ROZRUCHU &&
                        Adresy::zakres_zawiera(z.poczatek, z.dlugosc, tab, ROZMIAR_STRONY)) {
                        return true;
                    }
                }
                return false;
            });
        },
#endif
        &kopia_natywna, &uklad, &bu);
    if (b != KontraktPamieci::Blad::OK) {
        ustaw_status(b, 0, pa_kontraktu, static_cast<uint32_t>(bu));
        return nullptr;
    }
    ustaw_status(KontraktPamieci::Blad::OK, 0, 0, 0);
    return &kopia_natywna;
}

void PmmUstawDirectMapAktywny() {
    __atomic_store_n(&direct_map_aktywny, true, __ATOMIC_RELEASE);
}

/*
 * Ograniczony dostep do pamieci fizycznej do ODCZYTU (R1B). Kolejnosc:
 *   1. Direct-Map (HHDM) - gdy VMM go zbudowal i PMM potwierdza pokrycie (RAM typu 1 + podklad obrazu),
 *   2. tozsamosc w bazowej przestrzeni jadra - tylko strony, ktore plan ObrazJadra mapuje VA == PA (nigdy okno
 *      obrazu nie-tozsamosciowego ani dziura aliasu),
 *   3. przed VMM: tozsamosc rozruchu - MB2 (blanketowa < 4 GiB) albo wylacznie zasoby opisane w kontrakcie.
 * nullptr = brak ustanowionego mapowania; wywolujacy musi miec sciezke zapasowa (np. okno ACPI).
 */
const void* PamiecFizycznaDoOdczytu(uint64_t pa, uint64_t n) {
    uint64_t koniec = 0;
    if (n == 0 || !dodaj_u64(pa, n, &koniec)) return nullptr;
    if (direct_map_aktywny && n <= SIZE_MAX && CzyZakresWMapowaniuFizycznym(pa, static_cast<size_t>(n))) {
        return reinterpret_cast<const void*>(BAZA_MAPOWANIA_FIZYCZNEGO + pa);
    }
    const ObrazJadra::Uklad* u = ObrazJadraAktywny();
    if (!u || koniec > KontraktPamieci::LIMIT_DOSTEPU_TOZSAMOSCIOWEGO) return nullptr;
    if (direct_map_aktywny) {
        return ObrazJadra::tozsamosc_bezpieczna(*u, pa, n) ? reinterpret_cast<const void*>(pa) : nullptr;
    }
    if ((kontrakt_rozruchu.flagi & KontraktPamieci::FLAGA_TOZSAMOSC_4GIB_PRZED_VMM) && ObrazJadra::tozsamosciowy(*u)) {
        return reinterpret_cast<const void*>(pa);
    }
    if ((kontrakt_rozruchu.flagi & KontraktPamieci::FLAGA_TOZSAMOSC_ZASOBOW) &&
        KontraktPamieci::zasob_tozsamosciowy(kontrakt_rozruchu, pa, n)) {
        return reinterpret_cast<const void*>(pa);
    }
    return nullptr;
}

/*
 * Bramka R1B: konsumenci MBI i modulow (kernel.cpp, instalator, tapety, grafika, aktualizacja) czytaja je dzis
 * przez PA-jako-wskaznik. Po VMM wolno to tylko wtedy, gdy kazda strona MBI i kazdego modulu jest w planie
 * tozsamosciowa. Falsz = krytyczny blad startu (dla obrazu tozsamosciowego zawsze prawda).
 */
bool PmmZasobyRozruchuTozsamosciowe(uint64_t* adres_bledu) {
    const ObrazJadra::Uklad* u = ObrazJadraAktywny();
    if (!u) return false;
    const KontraktPamieci::KontraktV1& k = kontrakt_rozruchu;
    if (!ObrazJadra::tozsamosc_bezpieczna(*u, k.informacje_adres, k.informacje_rozmiar)) {
        if (adres_bledu) *adres_bledu = k.informacje_adres;
        return false;
    }
    for (uint32_t i = 0; i < k.liczba_zakresow; ++i) {
        const KontraktPamieci::Zakres& z = k.zakresy[i];
        if ((z.rodzaj == KontraktPamieci::RODZAJ_MODUL || z.rodzaj == KontraktPamieci::RODZAJ_INFORMACJE_ROZRUCHU) &&
            !ObrazJadra::tozsamosc_bezpieczna(*u, z.poczatek, z.dlugosc)) {
            if (adres_bledu) *adres_bledu = z.poczatek;
            return false;
        }
    }
    return true;
}

const ObrazJadra::Uklad* ObrazJadraAktywny() {
    return (pmm_zainicjalizowany && uklad_obrazu.poprawny) ? &uklad_obrazu : nullptr;
}

StatusPamieciRozruchu PmmStatusRozruchu() {
    return status_rozruchu;
}

/*
 * Inicjalizacja PMM z kontraktu pamieci rozruchu (R1A). Kontrakt jest walidowany ponownie (obrona w glab), takze
 * wzgledem ukladu z linkera. Kazdy blad konczy fail-closed: PMM pozostaje niezainicjalizowany, uklad obrazu nie
 * jest publikowany, a status opisuje przyczyne (kernel_main zatrzymuje start).
 */
bool InicjalizujPMMZKontraktem(
    const void* dane_kontraktu,
    size_t rozmiar_kontraktu
) {
    BlokadaPMM blokada;

    wyzeruj_stan_pmm();
    uklad_obrazu = {};
    ustaw_status(KontraktPamieci::Blad::OK, 0, 0, 0);

    const KontraktPamieci::OczekiwanyObraz oczekiwany =
        KontraktPamieci::oczekiwany_z_symboli(symbole_obrazu());
    ObrazJadra::Uklad uklad{};
    ObrazJadra::BladUkladu blad_ukladu = ObrazJadra::BladUkladu::OK;
    const KontraktPamieci::Blad blad = KontraktPamieci::waliduj(
        dane_kontraktu, rozmiar_kontraktu, &oczekiwany, &uklad, &blad_ukladu);
    if (blad != KontraktPamieci::Blad::OK) {
        ustaw_status(blad, 0, 0, static_cast<uint32_t>(blad_ukladu));
        return false;
    }
    KontraktPamieci::kopiuj(&kontrakt_rozruchu, dane_kontraktu, sizeof(kontrakt_rozruchu));
    const KontraktPamieci::KontraktV1& k = kontrakt_rozruchu;

    /*
     * Etap 1:
     * Udostepniamy tylko regiony jawnie oznaczone MEMORY_AVAILABLE (jedyny tag 6, zweryfikowany przez adapter).
     */
    const bool mapa_opisana = (k.flagi & KontraktPamieci::FLAGA_TOZSAMOSC_4GIB_PRZED_VMM) ||
                              KontraktPamieci::zasob_tozsamosciowy(k, k.mapa_adres, k.mapa_rozmiar);
    const uint8_t* mapa = mapa_opisana ? dostep_rozruchu(k.mapa_adres, k.mapa_rozmiar) : nullptr;
    if (!mapa) {
        ustaw_status(KontraktPamieci::Blad::MAPA_NIEPOPRAWNA, 0, k.mapa_adres, 0);
        return false;
    }
    const WpisTaguMB2* tag_mapy = reinterpret_cast<const WpisTaguMB2*>(mapa);
    if (tag_mapy->typ != MULTIBOOT_TAG_TYPE_MEMORY_MAP ||
        static_cast<uint64_t>(tag_mapy->rozmiar) != k.mapa_rozmiar ||
        !przetworz_mape_pamieci(tag_mapy) ||
        najwyzsza_znaleziona_ramka == 0) {
        wyzeruj_stan_pmm();
        ustaw_status(KontraktPamieci::Blad::MAPA_NIEPOPRAWNA, 0, k.mapa_adres, 0);
        return false;
    }

    /*
     * Etap 2:
     * Krytyczna kontrola wlasnosci: obraz jadra (i ewentualne tablice/obszary programu rozruchowego) musi lezec
     * w calosci na pamieci typu 1. Nie "naprawiamy" mapy - kolizja z ACPI NVS, pamiecia zarezerwowana (m.in.
     * uslugi runtime firmware), ACPI reclaimable albo uszkodzona konczy start.
     */
    for (uint32_t i = 0; i < k.liczba_zakresow; ++i) {
        const KontraktPamieci::Zakres& z = k.zakresy[i];
        if (!wymaga_pokrycia_ram(z.rodzaj)) continue;
        const KontraktPamieci::WynikKlasyfikacji w =
            KontraktPamieci::klasyfikuj_wobec_mapy_mb2(mapa, k.mapa_rozmiar, z.poczatek, z.dlugosc);
        if (w.blad != KontraktPamieci::Blad::OK) {
            wyzeruj_stan_pmm();
            ustaw_status(w.blad, w.typ, w.adres, z.rodzaj);
            return false;
        }
    }

    /*
     * Etap 3:
     * Pierwszy 1 MiB:
     * IVT/BDA, VGA, BIOS, legacy MMIO oraz adres 0.
     *
     * Rezerwacja adresu 0 jest szczegolnie wazna, poniewaz nullptr jest
     * sygnalem bledu funkcji ZaalokujRamke().
     */
    zarezerwuj_zakres_na_stale(
        0,
        GRANICA_NISKIEJ_PAMIECI
    );

    /*
     * Etap 4:
     * Rzeczywisty podklad fizyczny obrazu (z .boot, .text, .rodata, .data, .bss, tablicami startowymi i stosem
     * z boot.S): Direct-Map bez statusu "dostepnej" pamieci + stala rezerwacja.
     */
    if (!dodaj_zakres_direct_map(uklad.pa_poczatek, ObrazJadra::rozmiar_obrazu(uklad))) {
        wyzeruj_stan_pmm();
        ustaw_status(KontraktPamieci::Blad::ZAKRES_NIEPOPRAWNY, 0, uklad.pa_poczatek, KontraktPamieci::RODZAJ_OBRAZ_JADRA);
        return false;
    }
    zarezerwuj_zakres_na_stale(
        uklad.pa_poczatek,
        ObrazJadra::rozmiar_obrazu(uklad)
    );

    /*
     * Etap 5:
     * Pozostale zakresy rozruchu wedlug rodzaju i czasu zycia:
     *  - informacje rozruchu (MBI) - stale (konsumenci czytaja tagi do konca startu),
     *  - moduly - zajete, ale z zachowaniem bitu dostepnosci (OdblokujZakres po imporcie),
     *  - framebuffer - stale + wylaczenie z Direct-Map (osobne mapowanie z typem cache innym niz WB),
     *  - tablice/obszary programu rozruchowego - stale do czasu zdefiniowania odzyskiwania (R1B).
     */
    for (uint32_t i = 0; i < k.liczba_zakresow; ++i) {
        const KontraktPamieci::Zakres& z = k.zakresy[i];
        switch (z.rodzaj) {
        case KontraktPamieci::RODZAJ_OBRAZ_JADRA:
            break;
        case KontraktPamieci::RODZAJ_MODUL:
            zarezerwuj_zakres_modulu(z.poczatek, z.dlugosc);
            break;
        case KontraktPamieci::RODZAJ_FRAMEBUFFER:
            zarezerwuj_zakres_na_stale(z.poczatek, z.dlugosc);
            usun_zakres_z_hhdm(z.poczatek, z.dlugosc);
            break;
        default:
            zarezerwuj_zakres_na_stale(z.poczatek, z.dlugosc);
            if (z.flagi & KontraktPamieci::ZAKRES_BEZ_DIRECT_MAP) usun_zakres_z_hhdm(z.poczatek, z.dlugosc);
            break;
        }
    }

    /*
     * Etap 6 (tylko obraz nie-tozsamosciowy):
     * fizyczne ramki pod VA okna obrazu traca mape tozsamosciowa (VA pokazuje obraz). Dopoki kazdy konsument
     * PA-jako-wskaznik nie zostanie zmigrowany (R1B), PMM nie wydaje tych ramek - zachowawczo, kosztem ~13 MiB.
     */
    if (!ObrazJadra::tozsamosciowy(uklad)) {
        zarezerwuj_zakres_na_stale(uklad.va_poczatek, ObrazJadra::rozmiar_obrazu(uklad));
    }

    /*
     * Nawet jesli firmware przypadkiem oznaczy MMIO jako RAM, PMM nigdy
     * nie wyda tych stron jako zwyklej pamieci.
     */
    zarezerwuj_zakres_na_stale(
        LAPIC_MMIO,
        ROZMIAR_STRONY
    );

    usun_zakres_z_hhdm(
        LAPIC_MMIO,
        ROZMIAR_STRONY
    );

    zarezerwuj_zakres_na_stale(
        IOAPIC_MMIO,
        ROZMIAR_STRONY
    );

    usun_zakres_z_hhdm(
        IOAPIC_MMIO,
        ROZMIAR_STRONY
    );

    if (zakresy_hhdm_przepelnione) {
        wyzeruj_stan_pmm();
        ustaw_status(KontraktPamieci::Blad::ZA_DUZO_ZAKRESOW, 0, 0, 0);
        return false;
    }

    /*
     * Kursor zaczyna od pierwszej ramki powyzej niskiego 1 MiB.
     */
    ostatnia_alokacja =
        GRANICA_NISKIEJ_PAMIECI /
        ROZMIAR_STRONY;

    uklad_obrazu = uklad;
    pmm_zainicjalizowany = true;
    return true;
}

/*
 * Wejscie zgodnosci Multiboot2 (boot.S -> kernel_main). Tymczasowy adapter buduje kontrakt z MBI i z podkladu
 * zmierzonego przez aktywne tablice stron; potem obowiazuje wspolna sciezka InicjalizujPMMZKontraktem().
 */
void InicjalizujPMM(
    uint64_t adres_info_multiboot
) {
#if BURSZTYNDIAGVIRTIOINPUTINIT || defined(BURSZTYN_PMM_HOST_TEST)
    diagnostic_multiboot = adres_info_multiboot;
#endif

    KontraktPamieci::KontraktV1 kontrakt{};
#ifdef BURSZTYN_PMM_HOST_TEST
    const uint64_t cr3 = PmmHost::cr3;
#else
    const uint64_t cr3 = odczytaj_cr3_rozruchu();
#endif
    const KontraktPamieci::Blad blad = KontraktPamieci::zbuduj_z_multiboot2(
        adres_info_multiboot, symbole_obrazu(), cr3,
        [](uint64_t pa, uint64_t n) { return dostep_rozruchu(pa, n); },
        [](uint64_t va, uint64_t* pa) { return tlumacz_obraz(va, pa); },
        &kontrakt);
    if (blad != KontraktPamieci::Blad::OK) {
        /*
         * Fail closed. Nie zgadujemy "512 MB" ani bazy obrazu, poniewaz prowadzi to
         * do alokacji nieistniejacej albo zarezerwowanej pamieci.
         */
        BlokadaPMM blokada;
        wyzeruj_stan_pmm();
        uklad_obrazu = {};
        ustaw_status(blad, 0, adres_info_multiboot, 0);
        return;
    }
    (void)InicjalizujPMMZKontraktem(&kontrakt, sizeof(kontrakt));
}

/* =========================================================================
 * ALOKACJA - NEXT FIT
 * ========================================================================= */

void* ZaalokujRamke() {
    BlokadaPMM blokada;

    if (!pmm_zainicjalizowany) {
        return nullptr;
    }

    uint64_t limit =
        najwyzsza_znaleziona_ramka;

    if (limit > MAX_RAMEK) {
        limit = MAX_RAMEK;
    }

    /* Limit wspolny dla obecnych sterownikow DMA. */
    if (limit > MAX_RAMEK_ALOKOWALNYCH) {
        limit = MAX_RAMEK_ALOKOWALNYCH;
    }

    if (limit == 0) {
        return nullptr;
    }

    if (ostatnia_alokacja >= limit) {
        ostatnia_alokacja = 0;
    }

    /*
     * Przebieg 1: od kursora do konca.
     */
    for (uint64_t ramka = ostatnia_alokacja;
         ramka < limit;
         ++ramka) {

        if (!ramka_dostepna(ramka) ||
            !ramka_wolna(ramka)) {
            continue;
        }

        ustaw_ramke_zajeta(ramka);

        ostatnia_alokacja =
            ramka + 1ULL;

        if (ostatnia_alokacja >= limit) {
            ostatnia_alokacja = 0;
        }

        const uint64_t adres =
            ramka * ROZMIAR_STRONY;

        /*
         * Ramka 0 jest zawsze stale zarezerwowana. Ten test stanowi
         * dodatkowy bezpiecznik, aby nullptr nigdy nie oznaczal sukcesu.
         */
        if (adres == 0) {
            zarezerwuj_ramke_na_stale(
                ramka
            );
            continue;
        }

        return reinterpret_cast<void*>(
            adres
        );
    }

    /*
     * Przebieg 2: zawijamy do poczatku mapy.
     */
    const uint64_t koniec_drugiego_przebiegu =
        ostatnia_alokacja < limit
            ? ostatnia_alokacja
            : limit;

    for (uint64_t ramka = 0;
         ramka < koniec_drugiego_przebiegu;
         ++ramka) {

        if (!ramka_dostepna(ramka) ||
            !ramka_wolna(ramka)) {
            continue;
        }

        ustaw_ramke_zajeta(ramka);

        ostatnia_alokacja =
            ramka + 1ULL;

        if (ostatnia_alokacja >= limit) {
            ostatnia_alokacja = 0;
        }

        const uint64_t adres =
            ramka * ROZMIAR_STRONY;

        if (adres == 0) {
            zarezerwuj_ramke_na_stale(
                ramka
            );
            continue;
        }

        return reinterpret_cast<void*>(
            adres
        );
    }

    return nullptr;
}

void* ZaalokujRamkeWZakresie(uint64_t pa_od, uint64_t pa_do) {
    BlokadaPMM blokada;
    if (!pmm_zainicjalizowany || pa_do <= pa_od) return nullptr;
    uint64_t limit = najwyzsza_znaleziona_ramka;
    if (limit > MAX_RAMEK) limit = MAX_RAMEK;
    if (limit > MAX_RAMEK_ALOKOWALNYCH) limit = MAX_RAMEK_ALOKOWALNYCH;
    const uint64_t od = (pa_od + ROZMIAR_STRONY - 1ULL) / ROZMIAR_STRONY;
    uint64_t do_ = pa_do / ROZMIAR_STRONY;
    if (do_ > limit) do_ = limit;
    for (uint64_t ramka = od == 0 ? 1 : od; ramka < do_; ++ramka) {
        if (!ramka_dostepna(ramka) || !ramka_wolna(ramka)) continue;
        ustaw_ramke_zajeta(ramka);
        return reinterpret_cast<void*>(ramka * ROZMIAR_STRONY);
    }
    return nullptr;
}

/* Faza 4C-S2: straznik zwalniania (vmm.cpp, ramki_kodu.h). Czytany pod BlokadaPMM, bez blokady VMM. */
static bool (*g_straznik_zwalniania)(uint64_t) = nullptr;
static uint64_t g_odmowy_straznika = 0;
extern "C" void pmm_ustaw_straznika_zwalniania(bool (*straznik)(uint64_t pa)) {
    BlokadaPMM blokada;
    g_straznik_zwalniania = straznik;
}
extern "C" uint64_t pmm_odmowy_straznika_zwalniania() { return g_odmowy_straznika; }
static bool straznik_odmawia(uint64_t pa) {
    if (g_straznik_zwalniania && !g_straznik_zwalniania(pa)) {
        ++g_odmowy_straznika;
        return true;
    }
    return false;
}

void* ZaalokujCiagleRamki(size_t liczba_ramek) {
    if (liczba_ramek == 0 ||
        liczba_ramek > static_cast<size_t>(MAX_RAMEK_ALOKOWALNYCH)) {
        return nullptr;
    }

    BlokadaPMM blokada;
    if (!pmm_zainicjalizowany) return nullptr;

    uint64_t limit = najwyzsza_znaleziona_ramka;
    if (limit > MAX_RAMEK_ALOKOWALNYCH) limit = MAX_RAMEK_ALOKOWALNYCH;
    const uint64_t potrzebne = static_cast<uint64_t>(liczba_ramek);
    if (potrzebne > limit) return nullptr;

    const uint64_t pierwsza = GRANICA_NISKIEJ_PAMIECI / ROZMIAR_STRONY;
    for (uint64_t start = pierwsza; start <= limit - potrzebne; ++start) {
        bool wolne = true;
        for (uint64_t i = 0; i < potrzebne; ++i) {
            if (!ramka_dostepna(start + i) || !ramka_wolna(start + i)) {
                wolne = false;
                start += i;
                break;
            }
        }
        if (!wolne) continue;
        for (uint64_t i = 0; i < potrzebne; ++i) ustaw_ramke_zajeta(start + i);
        ostatnia_alokacja = start + potrzebne;
        if (ostatnia_alokacja >= limit) ostatnia_alokacja = 0;
        return reinterpret_cast<void*>(start * ROZMIAR_STRONY);
    }
    return nullptr;
}

/* =========================================================================
 * ZWALNIANIE (Faza 6-S.5a-BOOT-SAFE, H4: kontrakt sanityzacji - hhdm_kontrakt.h)
 *
 * Higiena pamieci: zwalniana ramka nie moze zachowac tresci poprzedniego wlasciciela (klucze, fragmenty plikow,
 * hasla innego procesu). Ramka wraca do puli WYLACZNIE po wyzerowaniu. Zerowanie przez HHDM jest dozwolone
 * wylacznie, gdy ocen_sanityzacje() == ZWOLNIJ: VMM opublikowal HHDM (po walidacji tablic wobec tego samego
 * rejestru, aktywacji CR3 i probie odczytu) i KAZDA strona zakresu ma w tym rejestrze zapisywalny alias. Ksiegowosc
 * PMM (numer ramki < 4 GiB) NIE jest dowodem istnienia mapowania - tak powstal #PF sesji KVM-3 v3.
 * Bez zgody ramki POZOSTAJA zajete (ZATRZYMANA_BEZ_SANITYZACJI, liczniki), nigdy nie wracaja do puli bez zerowania.
 *
 * Calosc pod BlokadaPMM (cli + spinlock): decyzja, zerowanie i zmiana bitow sa jedna sekcja krytyczna - zaden inny
 * kod nie moze w tym czasie zaalokowac ramki (bit zajety do konca zerowania). Rejestr HHDM jest niezmienny po
 * inicjalizacji PMM, publikacja HHDM jest monotoniczna, a liscie HHDM ramek z rejestru zmienia po publikacji tylko
 * rozbicie (te same PA/uprawnienia) i strefa kodu (ramka != ZWYKLA - odmowa straznika PRZED decyzja), wiec decyzja
 * nie moze sie zdezaktualizowac przed zapisem (brak TOCTOU). Straznik czyta bajt stanu bez blokady VMM (kolejnosc
 * VMM -> PMM). Nie wolno tu wolac FizycznyZakresDoWirtualnego / CzyZakresWMapowaniuFizycznym (BlokadaPMM bez
 * reentrancji) ani niczego, co bierze BlokadaVMM.
 * ========================================================================= */

namespace {

void zeruj_przez_hhdm(uint64_t adres, uint64_t bajty) {
#ifdef BURSZTYN_PMM_HOST_TEST
    if (PmmHost::zeruj) PmmHost::zeruj(adres, bajty);
#else
    volatile uint64_t* slowa = reinterpret_cast<volatile uint64_t*>(BAZA_MAPOWANIA_FIZYCZNEGO + adres);
    const uint64_t liczba_slow = bajty / sizeof(uint64_t);
    for (uint64_t i = 0; i < liczba_slow; ++i) slowa[i] = 0;
#endif
}

/* Pod BlokadaPMM. Zapis dozwolony = ta sama regula, ktora VMM nadal W lisciom HHDM (ObrazJadra::flagi_hhdm_ramki). */
HhdmKontrakt::Decyzja decyzja_sanityzacji(uint64_t adres, uint64_t liczba_ramek) {
    const ObrazJadra::Uklad* u = uklad_obrazu.poprawny ? &uklad_obrazu : nullptr;
    uint64_t bledna = adres;
    const HhdmKontrakt::Decyzja d = HhdmKontrakt::ocen_sanityzacje(
        direct_map_aktywny, rejestr_hhdm(), adres, liczba_ramek,
        [u](uint64_t pa) { return u != nullptr && ObrazJadra::ramka_dopuszcza_zapis(*u, pa); }, &bledna);
    if (d != HhdmKontrakt::Decyzja::ZWOLNIJ) {
        ++g_odmowy_sanityzacji;
        g_zatrzymane_ramki += liczba_ramek;
        if (!direct_map_aktywny) g_zatrzymane_przed_hhdm += liczba_ramek;
        g_ostatnia_decyzja = static_cast<uint32_t>(d);
        g_ostatnia_bledna_pa = bledna;
    }
    return d;
}

} // namespace

namespace {

/*
 * Ramke wolno oddac Ring 3 tylko wowczas, gdy da sie ja wyzerowac bez
 * opuszczenia BlokadaPMM. FizycznyZakresDoWirtualnego jest niedozwolony,
 * bo braloby BlokadaVMM, a kolejnosc blokad to VMM -> PMM.
 */
bool ramke_mozna_wyzerowac(uint64_t numer_ramki) {
#ifdef BURSZTYN_PMM_HOST_TEST
    (void)numer_ramki;
    return true;
#else
    if (!direct_map_aktywny || zakresy_hhdm_przepelnione) return false;
    const uint64_t adres = numer_ramki * ROZMIAR_STRONY;
    return adres <= ROZMIAR_MAPOWANIA_FIZYCZNEGO - ROZMIAR_STRONY;
#endif
}

void zeruj_ramke_uzytkownika(uint64_t numer_ramki) {
    zeruj_przez_hhdm(numer_ramki * ROZMIAR_STRONY, ROZMIAR_STRONY);
}

} // namespace

/*
 * Alokator stron Ring 3. Najpierw wykorzystuje RAM powyzej 1 GiB, aby
 * odseparowac zwykle strony procesu od puli DMA. Na maszynach z mniejsza
 * iloscia pamieci wraca do pozostalego zakresu niskiego, inaczej minimalne
 * konfiguracje QEMU nie moglyby uruchomic nawet pierwszego procesu.
 *
 * Ramka ktorej nie da sie wyzerowac przez HHDM nigdy nie trafia do
 * uzytkownika: bez zerowania bylibysmy kanalem wycieku pamieci jadra.
 */
void* ZaalokujRamkeUzytkownika() {
    BlokadaPMM blokada;
    if (!pmm_zainicjalizowany) return nullptr;

    const uint64_t limit = najwyzsza_znaleziona_ramka < MAX_RAMEK
                               ? najwyzsza_znaleziona_ramka
                               : MAX_RAMEK;
    const uint64_t granica_wysoka = MAX_RAMEK_ALOKOWALNYCH;
    const uint64_t granica_niska = GRANICA_NISKIEJ_PAMIECI / ROZMIAR_STRONY;

    auto szukaj = [&](uint64_t poczatek, uint64_t koniec,
                      uint64_t& kursor) -> void* {
        if (poczatek >= koniec) return nullptr;
        if (kursor < poczatek || kursor >= koniec) kursor = poczatek;

        for (int przebieg = 0; przebieg < 2; ++przebieg) {
            const uint64_t od = przebieg == 0 ? kursor : poczatek;
            const uint64_t do_ = przebieg == 0 ? koniec : kursor;
            for (uint64_t ramka = od; ramka < do_; ++ramka) {
                if (!ramka_dostepna(ramka) || !ramka_wolna(ramka))
                    continue;
                if (!ramke_mozna_wyzerowac(ramka)) continue;

                ustaw_ramke_zajeta(ramka);
                kursor = ramka + 1ULL;
                if (kursor >= koniec) kursor = poczatek;
                zeruj_ramke_uzytkownika(ramka);
                const uint64_t adres = ramka * ROZMIAR_STRONY;
                if (adres == 0) {
                    zarezerwuj_ramke_na_stale(ramka);
                    continue;
                }
                return reinterpret_cast<void*>(adres);
            }
        }
        return nullptr;
    };

    if (void* ramka = szukaj(granica_wysoka, limit,
                             ostatnia_alokacja_uzytkownika_wysoka))
        return ramka;

    const uint64_t koniec_niski =
        limit < granica_wysoka ? limit : granica_wysoka;
    return szukaj(granica_niska, koniec_niski,
                  ostatnia_alokacja_uzytkownika_niska);
}

WynikZwolnieniaRamki PmmZwolnijRamke(uint64_t adres) {
    /*
     * Wymagany dokladny adres poczatku ramki: nie zaokraglamy uszkodzonego wskaznika (inna ramka niz posiadana).
     */
    if (adres == 0 || (adres & (ROZMIAR_STRONY - 1ULL)) != 0) return WynikZwolnieniaRamki::ADRES_NIEPOPRAWNY;

    BlokadaPMM blokada;
    if (!pmm_zainicjalizowany) return WynikZwolnieniaRamki::PMM_NIEGOTOWY;

    uint64_t numer_ramki = 0;
    if (!adres_na_numer_ramki(adres, &numer_ramki)) return WynikZwolnieniaRamki::ADRES_NIEPOPRAWNY;

    /* Ramka spoza MEMORY_AVAILABLE albo stale zarezerwowana (mapa_dostepnosci == 0) nie moze zostac zwolniona. */
    if (!ramka_dostepna(numer_ramki)) return WynikZwolnieniaRamki::NIE_ZARZADZANA;

    /* Powtorne zwolnienie: stan bez zmian (nigdy drugi raz do puli). */
    if (ramka_wolna(numer_ramki)) return WynikZwolnieniaRamki::JUZ_WOLNA;

    /* Faza 4C-S2: ramka kodu zapieczetowana / w przejsciu / w kwarantannie nie wraca do puli (i nie jest zerowana
     * przez alias HHDM, ktory moze byc tylko do odczytu). */
    if (straznik_odmawia(adres)) return WynikZwolnieniaRamki::ODMOWA_STRAZNIKA;

    if (decyzja_sanityzacji(adres, 1) != HhdmKontrakt::Decyzja::ZWOLNIJ) {
        return WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI;
    }

    /* Zerowanie PRZED oznaczeniem jako wolna: dopoki bit jest zajety, nikt inny nie zaalokuje ramki. */
    zeruj_przez_hhdm(adres, ROZMIAR_STRONY);
    ustaw_ramke_wolna(numer_ramki);

    /* Next-fit moze szybko ponownie wykorzystac nizsza zwolniona ramke. */
    if (numer_ramki < ostatnia_alokacja) ostatnia_alokacja = numer_ramki;
    return WynikZwolnieniaRamki::ZWOLNIONA;
}

WynikZwolnieniaRamki PmmZwolnijCiagleRamki(uint64_t adres, uint64_t liczba_ramek) {
    if (adres == 0 || liczba_ramek == 0 || (adres & (ROZMIAR_STRONY - 1ULL)) != 0 ||
        liczba_ramek > MAX_RAMEK_ALOKOWALNYCH) {
        return WynikZwolnieniaRamki::ADRES_NIEPOPRAWNY;
    }

    BlokadaPMM blokada;
    if (!pmm_zainicjalizowany) return WynikZwolnieniaRamki::PMM_NIEGOTOWY;
    const uint64_t start = adres / ROZMIAR_STRONY;
    const uint64_t n = liczba_ramek;
    if (start >= MAX_RAMEK_ALOKOWALNYCH || n > MAX_RAMEK_ALOKOWALNYCH - start) {
        return WynikZwolnieniaRamki::ADRES_NIEPOPRAWNY;
    }

    /* Calosc albo nic: wlasnosc i straznik dla KAZDEJ ramki, zanim cokolwiek zostanie wyzerowane lub zwolnione. */
    for (uint64_t i = 0; i < n; ++i) {
        if (!ramka_dostepna(start + i)) return WynikZwolnieniaRamki::NIE_ZARZADZANA;
        if (ramka_wolna(start + i)) return WynikZwolnieniaRamki::JUZ_WOLNA;
        if (straznik_odmawia((start + i) * ROZMIAR_STRONY)) return WynikZwolnieniaRamki::ODMOWA_STRAZNIKA;   // 4C-S2
    }

    /* Bufor DMA / ciagly - ta sama higiena co pojedyncza ramka; zgoda dla calego zakresu (pierwsza, srodkowa i
     * ostatnia strona tak samo) albo zadna ramka nie wraca do puli. */
    if (decyzja_sanityzacji(adres, n) != HhdmKontrakt::Decyzja::ZWOLNIJ) {
        return WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI;
    }

    zeruj_przez_hhdm(adres, n * ROZMIAR_STRONY);
    for (uint64_t i = 0; i < n; ++i) ustaw_ramke_wolna(start + i);
    if (start < ostatnia_alokacja) ostatnia_alokacja = start;
    return WynikZwolnieniaRamki::ZWOLNIONA;
}

/* Interfejs zgodnosci (wywolujacy bez obslugi wyniku): ten sam kontrakt; porazka jest widoczna w statystykach
 * (PmmPobierzStatystykiZwalniania), ramka nigdy nie wraca do puli bez sanityzacji. */
void ZwolnijRamke(void* adres_fizyczny) {
    (void)PmmZwolnijRamke(reinterpret_cast<uint64_t>(adres_fizyczny));
}

void ZwolnijCiagleRamki(void* adres_fizyczny, size_t liczba_ramek) {
    (void)PmmZwolnijCiagleRamki(reinterpret_cast<uint64_t>(adres_fizyczny), static_cast<uint64_t>(liczba_ramek));
}

void PmmPobierzStatystykiZwalniania(PmmStatystykiZwalniania* wynik) {
    if (!wynik) return;
    BlokadaPMM blokada;
    wynik->zatrzymane_ramki = g_zatrzymane_ramki;
    wynik->zatrzymane_przed_hhdm = g_zatrzymane_przed_hhdm;
    wynik->odmowy_sanityzacji = g_odmowy_sanityzacji;
    wynik->ostatnia_decyzja = g_ostatnia_decyzja;
    wynik->ostatnia_bledna_pa = g_ostatnia_bledna_pa;
}

/*
 * H1: gotowosc PMM wymagana przez InicjalizujVMM (etap PMM_NIEGOTOWY): PMM zainicjalizowany, status rozruchu OK,
 * rejestr HHDM niepusty i nieprzepelniony, uklad obrazu opublikowany.
 */
bool PmmGotowyDlaVmm() {
    BlokadaPMM blokada;
    return pmm_zainicjalizowany && status_rozruchu.kod == 0 && !zakresy_hhdm_przepelnione &&
           liczba_zakresow_hhdm > 0 && uklad_obrazu.poprawny;
}

/*
 * H1: widok rejestru HHDM dla walidacji tablic w InicjalizujVMM. Rejestr jest zapisywany wylacznie przy inicjalizacji
 * PMM (potem niezmienny), wiec widok pozostaje wazny bez blokady; wolane jednowatkowo w trakcie rozruchu.
 */
HhdmKontrakt::Rejestr PmmRejestrHhdm() {
    BlokadaPMM blokada;
    return rejestr_hhdm();
}

/* Czy HHDM zostal opublikowany przez VMM (diagnostyka i testy). */
bool PmmDirectMapAktywny() {
    BlokadaPMM blokada;
    return direct_map_aktywny;
}

extern "C" uint64_t pmm_pobierz_dostepne_ramki() {
    const uint64_t* b = reinterpret_cast<const uint64_t*>(mapa_dostepnosci);
    uint64_t sum = 0;
    for (size_t i = 0; i < ROZMIAR_MAPY_BITOWEJ / sizeof(uint64_t); ++i) {
        sum += static_cast<uint64_t>(__builtin_popcountll(b[i]));
    }
    return sum;
}

extern "C" uint64_t pmm_pobierz_wolne_ramki() {
    const uint64_t* b = reinterpret_cast<const uint64_t*>(mapa_bitowa);
    uint64_t sum = 0;
    for (size_t i = 0; i < ROZMIAR_MAPY_BITOWEJ / sizeof(uint64_t); ++i) {
        sum += static_cast<uint64_t>(__builtin_popcountll(b[i]));
    }
    return sum;
}

#if BURSZTYNDIAGVIRTIOINPUTINIT || defined(BURSZTYN_PMM_HOST_TEST)
uint32_t pmm_diagnostic_lock_state() {
    return __atomic_load_n(&blokada_pmm, __ATOMIC_RELAXED);
}
PmmPageOwner pmm_diagnostic_page_owner(uint64_t physical) {
    if (!pmm_zainicjalizowany || pmm_diagnostic_lock_state() || physical >= MAKS_ADRES_FIZYCZNY_PMM)
        return PmmPageOwner::UNKNOWN;
    const uint64_t page = wyrownaj_w_dol_do_strony(physical);
    if (page < GRANICA_NISKIEJ_PAMIECI ||
        (uklad_obrazu.poprawny && page < uklad_obrazu.pa_koniec && page + ROZMIAR_STRONY > uklad_obrazu.pa_poczatek))
        return PmmPageOwner::KERNEL;
    if (page == LAPIC_MMIO || page == IOAPIC_MMIO) return PmmPageOwner::MMIO;
    ZakresMultiboot mb{};
    if (!pobierz_zakres_multiboot(diagnostic_multiboot, &mb)) return PmmPageOwner::UNKNOWN;
    PmmPageOwner owner = PmmPageOwner::UNKNOWN;
    const bool valid = przejdz_po_tagach_multiboot(mb, [&](const WpisTaguMB2* tag) {
        if (tag->typ == MULTIBOOT_TAG_TYPE_MODULE && tag->rozmiar >= sizeof(TagModuluMB2)) {
            const auto* m = reinterpret_cast<const TagModuluMB2*>(tag);
            if (page < m->mod_end && page + ROZMIAR_STRONY > m->mod_start)
                owner = PmmPageOwner::RESERVED_MODULE;
        } else if (tag->typ == MULTIBOOT_TAG_TYPE_FRAMEBUFFER && tag->rozmiar >= sizeof(TagFramebufferMB2)) {
            const auto* fb = reinterpret_cast<const TagFramebufferMB2*>(tag);
            const uint64_t bytes = uint64_t(fb->pitch) * fb->wysokosc;
            if (bytes <= UINT64_MAX - fb->adres_fizyczny && page < fb->adres_fizyczny + bytes && page + ROZMIAR_STRONY > fb->adres_fizyczny)
                owner = PmmPageOwner::FRAMEBUFFER;
        }
        return true;
    });
    if (!valid) return PmmPageOwner::UNKNOWN;
    if (owner != PmmPageOwner::UNKNOWN) return owner;
    if (!ramka_dostepna(page / ROZMIAR_STRONY)) return PmmPageOwner::RESERVED_FIRMWARE;
    return ramka_wolna(page / ROZMIAR_STRONY) ? PmmPageOwner::FREE : PmmPageOwner::ALLOCATED_PMM;
}
void pmm_diagnostic_dump_modules() {
#if BURSZTYNDIAGVIRTIOINPUTINIT
    ZakresMultiboot mb{};
    if (!pobierz_zakres_multiboot(diagnostic_multiboot, &mb)) return;
    unsigned count = 0;
    przejdz_po_tagach_multiboot(mb, [&](const WpisTaguMB2* tag) {
        if (tag->typ == MULTIBOOT_TAG_TYPE_MODULE && tag->rozmiar >= sizeof(TagModuluMB2)) {
            const auto* m = reinterpret_cast<const TagModuluMB2*>(tag);
            if (++count > 32) return false;
            input_activation_log("module start", m->mod_start);
            input_activation_log("module end", m->mod_end);
        }
        return true;
    });
#endif
}
#endif
