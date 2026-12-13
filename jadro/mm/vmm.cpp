/*
 * Bursztyn OS - Virtual Memory Manager (VMM) x86_64
 *
 * Aktualny model:
 *  - czteropoziomowe stronicowanie PML4 -> PDP -> PD -> PT,
 *  - bazowa przestrzen jadra posiada supervisor-only identity map 0..4 GiB,
 *  - HHDM mapuje wylacznie zwykly RAM wskazany przez Multiboot2,
 *  - strona wirtualna 0 jest celowo niezmapowana,
 *  - programy Ring 3 otrzymuja prywatne kopie hierarchii stron,
 *  - flaga USER jest dodawana do przodkow tylko dla konkretnych mapowan
 *    nalezacych do aplikacji,
 *  - istniejace strony 2 MiB sa bezpiecznie rozbijane na strony 4 KiB,
 *  - dynamiczne tablice stron sa dereferencjonowane wylacznie przez HHDM,
 *  - CR0.WP jest wlaczony, aby Ring 0 respektowal strony read-only.
 *
 * FAZA R1A (rozdzielenie PA/VA, docs/brb/decyzja-relokacja-jadra.md):
 *  - adresy fizyczne statycznych tablic stron (st_*) sa wyliczane z zainstalowanego ukladu obrazu
 *    (obraz_jadra.h) zamiast traktowania ich VA z .bss jako PA,
 *  - dolne 4 GiB bazowej przestrzeni sa budowane wedlug planu ObrazJadra: okno obrazu -> rzeczywisty podklad,
 *    alias podkladu (obraz nie-tozsamosciowy) -> brak mapowania, reszta -> tozsamosc; dla obrazu
 *    tozsamosciowego (MB2) wpisy sa identyczne z dotychczasowymi,
 *  - strona uzytkownika nie moze lezec w oknie VA obrazu ani wskazywac ramki podkladu obrazu.
 *  - W^X jadra NIE jest egzekwowane: okno obrazu jest RW+X (strony 2 MiB), a podklad ma dodatkowe aliasy RW
 *    w HHDM (NX) i - dla obrazu tozsamosciowego - jest samym oknem.
 *
 * WAZNE:
 * API ZmapujStrone() nadal zwraca void dla zgodnosci z obecnym pamiec.h.
 * Wewnatrz VMM wszystkie operacje maja jednak wynik bool i w razie bledu
 * nie publikuja niedokonczonego wpisu liscia.
 */

#include "jadro/arch/diag_opoznienia_irq.h"
#include "vmm_zakres.h"
#include "vmm_synchronizacja.h"
#include "zarezerwowane_va.h"
#include "pamiec.h"
#include "pamiec_procesu.h"
#include "obraz_jadra.h"
#include "ramki_kodu.h"
#include "vmm_odmapowanie_shm.h"
#include "vmm_inicjalizacja.h"
#include "hhdm_kontrakt.h"

#include <stdint.h>
#include <stddef.h>

/* =========================================================================
 * STALE x86_64
 * ========================================================================= */

namespace {

constexpr uint64_t ROZMIAR_STRONY_4K = 0x1000ULL;
constexpr uint64_t ROZMIAR_STRONY_2M = 0x200000ULL;
constexpr uint64_t ROZMIAR_STRONY_1G = 0x40000000ULL;

constexpr uint64_t MASKA_INDEKSU = 0x1FFULL;

/*
 * x86_64 dzieli kanoniczna przestrzen adresowa na dwie polowy PML4.
 * Poddrzewa 0..255 naleza do przestrzeni procesu, a 256..511 sa
 * wspoldzielonymi mapowaniami jadra. Ta sama granica obowiazuje przy
 * klonowaniu, zwijaniu nieudanego klonu i niszczeniu procesu.
 */
constexpr size_t PIERWSZY_WSPOLDZIELONY_PML4_JADRA = 256;

static bool pml4_wpis_jadra(size_t indeks) {
    return indeks >= PIERWSZY_WSPOLDZIELONY_PML4_JADRA;
}

constexpr uint64_t PTE_PRESENT   = 1ULL << 0;
constexpr uint64_t PTE_WRITE     = 1ULL << 1;
constexpr uint64_t PTE_USER      = 1ULL << 2;
constexpr uint64_t PTE_PWT       = 1ULL << 3;
constexpr uint64_t PTE_PCD       = 1ULL << 4;
constexpr uint64_t PTE_ACCESSED  = 1ULL << 5;
constexpr uint64_t PTE_DIRTY     = 1ULL << 6;
constexpr uint64_t PTE_PAT_4K    = 1ULL << 7;
constexpr uint64_t PDE_PS        = 1ULL << 7;
constexpr uint64_t PTE_GLOBAL    = 1ULL << 8;
constexpr uint64_t PTE_SHARED    = 1ULL << 9;
constexpr uint64_t PDE_PAT_LARGE = 1ULL << 12;
constexpr uint64_t PTE_NX        = 1ULL << 63;

constexpr uint64_t MASKA_ADRESU_4K =
    0x000FFFFFFFFFF000ULL;

constexpr uint64_t MASKA_ADRESU_2M =
    0x000FFFFFFFE00000ULL;

constexpr uint64_t MASKA_ADRESU_1G =
    0x000FFFFFC0000000ULL;

/*
 * Maska flag liscia 4 KiB MUSI zawierac PTE_NX.
 *
 * Bez bitu 63 kazda strona Ring 3 pozostawala wykonywalna, nawet gdy
 * EFER.NXE bylo wlaczone - PTE_NX byl po prostu obcinany przez maske.
 * To lamalo deklarowane W^X dla .data, sterty i stosu aplikacji.
 */
constexpr uint64_t MASKA_FLAG_LISCIA_4K =
    PTE_PRESENT |
    PTE_WRITE |
    PTE_USER |
    PTE_PWT |
    PTE_PCD |
    PTE_ACCESSED |
    PTE_DIRTY |
    PTE_PAT_4K |
    PTE_GLOBAL |
    PTE_SHARED |
    PTE_NX;

static_assert(
    (MASKA_FLAG_LISCIA_4K & PTE_NX) != 0,
    "Maska flag liscia 4 KiB musi zachowywac bit NX (bit 63)"
);

constexpr uint64_t MASKA_FLAG_ZACHOWANYCH_Z_2M =
    PTE_PRESENT |
    PTE_WRITE |
    PTE_USER |
    PTE_PWT |
    PTE_PCD |
    PTE_ACCESSED |
    PTE_DIRTY |
    PTE_GLOBAL |
    PTE_NX;

constexpr uint64_t MASKA_FLAG_ZACHOWANYCH_Z_1G =
    PTE_PRESENT |
    PTE_WRITE |
    PTE_USER |
    PTE_PWT |
    PTE_PCD |
    PTE_ACCESSED |
    PTE_DIRTY |
    PTE_GLOBAL |
    PTE_NX;

/*
 * Bazowy identity map zachowujemy do 4 GiB, bo obecne sterowniki AHCI,
 * E1000, LAPIC i IOAPIC nadal korzystaja z fizycznych BAR/MMIO jako
 * adresow wirtualnych.
 */
constexpr uint64_t ROZMIAR_IDENTITY_MAP_JADRA =
    4ULL * 1024ULL * 1024ULL * 1024ULL;

constexpr uint64_t LAPIC_MMIO =
    0xFEE00000ULL;

constexpr uint64_t IOAPIC_MMIO =
    0xFEC00000ULL;

constexpr uint64_t CR0_WP =
    1ULL << 16;

constexpr uint32_t CPUID_EXTENDED_FEATURES =
    0x80000001U;

constexpr uint32_t CPUID_NX_BIT =
    1U << 20;

/*
 * CPUID.(EAX=7,ECX=0):EBX
 *   bit 7  = SMEP (Supervisor Mode Execution Prevention)
 *   bit 20 = SMAP (Supervisor Mode Access Prevention)
 */
constexpr uint32_t CPUID_STRUCTURED_FEATURES =
    7U;

constexpr uint32_t CPUID_SMEP_BIT =
    1U << 7;

constexpr uint32_t CPUID_SMAP_BIT =
    1U << 20;

/*
 * CR4:
 *   bit 20 = SMEP
 *   bit 21 = SMAP
 */
constexpr uint64_t CR4_SMEP =
    1ULL << 20;

constexpr uint64_t CR4_SMAP =
    1ULL << 21;

constexpr uint32_t IA32_EFER_MSR =
    0xC0000080U;

constexpr uint64_t IA32_EFER_NXE =
    1ULL << 11;

/* =========================================================================
 * STATYCZNE TABLICE STARTOWE JADRA
 * ========================================================================= */

/*
 * Te tablice sa w .bss obrazu jadra, wiec sa dostepne jeszcze pod
 * poczatkowym identity mapping utworzonym przez boot.S.
 */
alignas(4096)
uint64_t st_pml4[512];

alignas(4096)
uint64_t st_pdp[512];

alignas(4096)
uint64_t st_pd[4][512];

/*
 * HHDM ma osobna hierarchie, aby nigdy nie dziedziczyl identity-map MMIO.
 * Pula PT obsluguje fragmenty 2 MiB na brzegach regionow bez rozszerzania
 * zakresow do MMIO. Przepelnienie konczy inicjalizacje fail-closed.
 */
alignas(4096)
uint64_t st_hhdm_pdp[512];

alignas(4096)
uint64_t st_hhdm_pd[4][512];

constexpr size_t MAKS_CZESCIOWYCH_PT_HHDM = 24;   // Faza 4C-S: + regiony podkladu obrazu (HHDM 4 KiB wg uprawnien)

alignas(4096)
uint64_t st_hhdm_pt[MAKS_CZESCIOWYCH_PT_HHDM][512];

/*
 * Pierwsze 2 MiB sa rozbite na 4 KiB, aby strona NULL mogla pozostac
 * niezmapowana.
 */
alignas(4096)
uint64_t st_pt_pierwsze_2m[512];

/*
 * R1A: tablice PT dla regionow 2 MiB, w ktorych plan ObrazJadra miesza okno obrazu, tozsamosc i dziure aliasu
 * (wylacznie obraz nie-tozsamosciowy; dla MB2 pula pozostaje nieuzywana). Musza lezec w .bss obrazu: przed
 * przelaczeniem CR3 sa osiagalne tylko przez VA okna obrazu, niezaleznie od programu rozruchowego.
 * Faza 6-S.5a-BOOT-SAFE (H3): pojemnosc WYPROWADZONA z kontraktu granicy obrazu (vmm_inicjalizacja.h -
 * dowod: ceil(KERNEL_MAX_END_ALLOWED / 2 MiB) - 1 regionow okna + 2 brzegi podkladu = 6 + 2 = 8). Granice wymusza
 * linker (granica_obrazu.ld z pamiec.h), bramka po linkowaniu i etap GRANICA_OBRAZU; zapotrzebowanie planu jest
 * sprawdzane PRZED budowa (POJEMNOSC_PT_OKNA). Pula nie jest powiekszana - static_assert pilnuje obu wartosci.
 */
constexpr size_t MAKS_PT_OKNA_OBRAZU = VmmInicjalizacja::maks_pt_okna_dla_granicy(KERNEL_MAX_END_ALLOWED);
static_assert(MAKS_PT_OKNA_OBRAZU == 8,
              "H3: pula PT okna obrazu = 6 regionow okna (do KERNEL_MAX_END_ALLOWED) + 2 brzegi podkladu; "
              "zmiana granicy wymaga osobnej decyzji (koszt statyczny 4 KiB na tablice)");

alignas(4096)
uint64_t st_pt_okna_obrazu[MAKS_PT_OKNA_OBRAZU][512];

static_assert(
    sizeof(st_pml4) == ROZMIAR_STRONY_4K,
    "PML4 musi zajmowac jedna strone"
);

static_assert(
    sizeof(st_pdp) == ROZMIAR_STRONY_4K,
    "PDP musi zajmowac jedna strone"
);

static_assert(
    sizeof(st_pd[0]) == ROZMIAR_STRONY_4K,
    "PD musi zajmowac jedna strone"
);

static_assert(
    sizeof(st_pt_pierwsze_2m) == ROZMIAR_STRONY_4K,
    "PT musi zajmowac jedna strone"
);

/* =========================================================================
 * STAN VMM
 * ========================================================================= */

uint64_t* bazowe_pml4_jadra = nullptr;

uint32_t blokada_vmm = 0;

bool vmm_zainicjalizowany = false;

bool nx_aktywny = false;

bool smep_aktywny = false;

bool smap_aktywny = false;

static bool tabela_fizyczna_bezposrednio_dostepna(
    uint64_t adres
);

/* =========================================================================
 * SYNCHRONIZACJA
 * ========================================================================= */

struct StanPrzerwan {
    uint64_t rflags;
};

static inline StanPrzerwan wylacz_przerwania() {
    StanPrzerwan stan{};

    asm volatile(
        "pushfq\n\t"
        "popq %0\n\t"
        "cli"
        : "=r"(stan.rflags)
        :
        : "memory", "cc"
    );

    return stan;
}

static inline void przywroc_przerwania(
    StanPrzerwan stan
) {
    if ((stan.rflags & (1ULL << 9)) != 0) {
        asm volatile(
            "sti"
            :
            :
            : "memory"
        );
    }
}

static void zablokuj_vmm() {
    while (__atomic_exchange_n(
               &blokada_vmm,
               1U,
               __ATOMIC_ACQUIRE) != 0U) {

        while (__atomic_load_n(
                   &blokada_vmm,
                   __ATOMIC_RELAXED) != 0U) {

            asm volatile("pause");
        }
    }
}

static void odblokuj_vmm() {
    __atomic_store_n(
        &blokada_vmm,
        0U,
        __ATOMIC_RELEASE
    );
}

class BlokadaVMM {
public:
    BlokadaVMM(DiagOpoznieniaIrq::Site site = DiagOpoznieniaIrq::Site::Vmm)
        : stan_(wylacz_przerwania()),
          pomiar_(site, (stan_.rflags & (1ULL << 9)) != 0)
    {
        zablokuj_vmm();
    }

    ~BlokadaVMM() {
        odblokuj_vmm();
        pomiar_.finish();
        przywroc_przerwania(stan_);
    }

    BlokadaVMM(const BlokadaVMM&) = delete;
    BlokadaVMM& operator=(const BlokadaVMM&) = delete;

private:
    StanPrzerwan stan_;
    DiagOpoznieniaIrq::Scope pomiar_;
};

/* =========================================================================
 * CR0 / CR3 / TLB
 * ========================================================================= */

static inline uint64_t odczytaj_cr3() {
    uint64_t cr3 = 0;

    asm volatile(
        "mov %%cr3, %0"
        : "=r"(cr3)
        :
        : "memory"
    );

    return cr3;
}

static inline uint64_t* pml4_z_cr3() {
    const uint64_t fizyczny =
        odczytaj_cr3() &
        MASKA_ADRESU_4K;

    if (!tabela_fizyczna_bezposrednio_dostepna(
            fizyczny)) {
        return nullptr;
    }

    return static_cast<uint64_t*>(
        FizycznyZakresDoWirtualnego(
            fizyczny,
            ROZMIAR_STRONY_4K
        )
    );
}

static inline void zapisz_cr3(
    uint64_t* pml4
) {
    if (!pml4) return;

    uint64_t adres = 0;
    if (!WirtualnyDoFizycznego(
            pml4,
            &adres) ||
        !tabela_fizyczna_bezposrednio_dostepna(
            adres)) {
        return;
    }

    asm volatile(
        "mov %0, %%cr3"
        :
        : "r"(adres)
        : "memory"
    );
}

static inline void uniewaznij_tlb(
    uint64_t adres_wirtualny
) {
    asm volatile(
        "invlpg (%0)"
        :
        : "r"(adres_wirtualny)
        : "memory"
    );
}

static inline void wlacz_cr0_wp() {
    uint64_t cr0 = 0;

    asm volatile(
        "mov %%cr0, %0"
        : "=r"(cr0)
    );

    cr0 |= CR0_WP;

    asm volatile(
        "mov %0, %%cr0"
        :
        : "r"(cr0)
        : "memory"
    );
}

static void wlacz_nx_jezeli_obslugiwane() {
    uint32_t maksymalny_lisc = 0;

    asm volatile(
        "cpuid"
        : "=a"(maksymalny_lisc)
        : "a"(0x80000000U)
        : "rbx", "rcx", "rdx", "memory"
    );

    if (maksymalny_lisc <
        CPUID_EXTENDED_FEATURES) {
        nx_aktywny = false;
        return;
    }

    uint32_t edx = 0;
    uint32_t eax = 0;
    uint32_t ebx = 0;
    uint32_t ecx = 0;

    asm volatile(
        "cpuid"
        : "=a"(eax),
          "=b"(ebx),
          "=c"(ecx),
          "=d"(edx)
        : "a"(CPUID_EXTENDED_FEATURES)
        : "memory"
    );

    if ((edx & CPUID_NX_BIT) == 0) {
        nx_aktywny = false;
        return;
    }

    uint32_t efer_lo = 0;
    uint32_t efer_hi = 0;

    asm volatile(
        "rdmsr"
        : "=a"(efer_lo),
          "=d"(efer_hi)
        : "c"(IA32_EFER_MSR)
        : "memory"
    );

    uint64_t efer =
        static_cast<uint64_t>(efer_lo) |
        (static_cast<uint64_t>(efer_hi) << 32);

    efer |= IA32_EFER_NXE;
    efer_lo = static_cast<uint32_t>(efer);
    efer_hi = static_cast<uint32_t>(efer >> 32);

    asm volatile(
        "wrmsr"
        :
        : "c"(IA32_EFER_MSR),
          "a"(efer_lo),
          "d"(efer_hi)
        : "memory"
    );

    nx_aktywny = true;
}

/*
 * Wlacza SMEP i SMAP, jezeli procesor je obsluguje.
 *
 * SMEP: Ring 0 nie moze WYKONYWAC kodu z pamieci Ring 3. Zamyka cala klase
 * atakow "ret2usr", w ktorej jadro zostaje zmuszone do skoku pod adres
 * kontrolowany przez aplikacje.
 *
 * SMAP: Ring 0 nie moze CZYTAC ani PISAC pamieci Ring 3 bez flagi AC.
 * Wymaga to istnienia straznikow stac()/clt() wokol kazdego celowego
 * dostepu - patrz OknoUzytkownika w pamiec.h.
 *
 * Brak wsparcia sprzetowego nie jest bledem: system dziala dalej, tylko
 * z slabsza izolacja. Flaga jest raportowana w diagnostyce.
 */
static void wlacz_smep_smap_jezeli_obslugiwane() {
    uint32_t maksymalny_lisc = 0;

    asm volatile(
        "cpuid"
        : "=a"(maksymalny_lisc)
        : "a"(0U)
        : "rbx", "rcx", "rdx", "memory"
    );

    if (maksymalny_lisc < CPUID_STRUCTURED_FEATURES) {
        return;
    }

    uint32_t eax = CPUID_STRUCTURED_FEATURES;
    uint32_t ebx = 0;
    uint32_t ecx = 0;
    uint32_t edx = 0;

    asm volatile(
        "cpuid"
        : "+a"(eax),
          "=b"(ebx),
          "=c"(ecx),
          "=d"(edx)
        : "c"(0U)
        : "memory"
    );

    uint64_t nowe_flagi = 0;

    if ((ebx & CPUID_SMEP_BIT) != 0) {
        nowe_flagi |= CR4_SMEP;
    }
    if ((ebx & CPUID_SMAP_BIT) != 0) {
        nowe_flagi |= CR4_SMAP;
    }

    if (nowe_flagi == 0) {
        return;
    }

    uint64_t cr4 = 0;
    asm volatile(
        "mov %%cr4, %0"
        : "=r"(cr4)
        :
        : "memory"
    );

    cr4 |= nowe_flagi;

    asm volatile(
        "mov %0, %%cr4"
        :
        : "r"(cr4)
        : "memory"
    );

    /* Potwierdzamy odczytem, ze sprzet przyjal oba bity. */
    uint64_t po = 0;
    asm volatile(
        "mov %%cr4, %0"
        : "=r"(po)
        :
        : "memory"
    );

    smep_aktywny =
        (po & CR4_SMEP) != 0;
    smap_aktywny =
        (po & CR4_SMAP) != 0;
}

/* =========================================================================
 * WALIDACJA ADRESOW
 * ========================================================================= */

static bool adres_kanoniczny(
    uint64_t adres
) {
    const uint64_t gorne =
        adres >> 48;

    const bool bit47 =
        ((adres >> 47) & 1ULL) != 0;

    if (!bit47) {
        return gorne == 0;
    }

    return gorne == 0xFFFFULL;
}

static bool adres_user_kanoniczny(
    uint64_t adres
) {
    return
        adres_kanoniczny(adres) &&
        ((adres >> 47) & 1ULL) == 0;
}

static bool adres_strony_poprawny(
    uint64_t adres
) {
    return
        adres_kanoniczny(adres) &&
        (adres & (ROZMIAR_STRONY_4K - 1ULL)) == 0;
}

static bool adres_fizyczny_strony_poprawny(
    uint64_t adres
) {
    if ((adres &
         (ROZMIAR_STRONY_4K - 1ULL)) != 0) {
        return false;
    }

    /*
     * Obecny VMM obsluguje fizyczne adresy do 52 bitow.
     */
    return
        (adres & ~MASKA_ADRESU_4K) == 0;
}

static bool tabela_fizyczna_bezposrednio_dostepna(
    uint64_t adres
) {
    return
        adres != 0 &&
        (adres &
         (ROZMIAR_STRONY_4K - 1ULL)) == 0 &&
        CzyZakresWMapowaniuFizycznym(
            adres,
            ROZMIAR_STRONY_4K
        );
}

static uint64_t fizyczny_adres_tabeli(
    const uint64_t* tabela
) {
    uint64_t fiz = 0;

    if (!WirtualnyDoFizycznego(
            tabela,
            &fiz) ||
        !tabela_fizyczna_bezposrednio_dostepna(
            fiz)) {
        return 0;
    }

    return fiz;
}

/*
 * R1A: fizyczny adres statycznej tablicy stron z .bss obrazu. Tlumaczenie WYLACZNIE przez okno obrazu
 * zainstalowane przez PMM z kontraktu pamieci rozruchu - nigdy przez zalozenie PA == VA.
 */
static uint64_t pa_tabeli_statycznej(
    const uint64_t* tabela
) {
    const ObrazJadra::Uklad* uklad = ObrazJadraAktywny();
    if (!uklad || !tabela) return 0;
    Adresy::AdresFizyczny pa;
    if (!ObrazJadra::zakres_va_na_pa(
            *uklad,
            Adresy::AdresWirtualny(reinterpret_cast<uint64_t>(tabela)),
            Adresy::RozmiarBajtow(ROZMIAR_STRONY_4K),
            &pa) ||
        !adres_fizyczny_strony_poprawny(pa.wartosc)) {
        return 0;
    }
    return pa.wartosc;
}

/*
 * R1A: okno VA obrazu jadra jest wypelniane wylacznie przy budowie bazowej przestrzeni (zbuduj_dolne_4gib).
 * Kazde pozniejsze mapowanie albo odmapowanie strony w tym oknie (np. mapowanie BAR-u VA == PA trafiajace w okno,
 * strona uzytkownika) zastapiloby kod lub dane jadra - odmowa. Brak ukladu = odmowa (fail-closed).
 */
static bool va_w_oknie_obrazu(
    uint64_t va
) {
    const ObrazJadra::Uklad* uklad = ObrazJadraAktywny();
    return !uklad || ObrazJadra::okno_przecina(*uklad, va, ROZMIAR_STRONY_4K);
}

/*
 * Faza 6-S.5a-BOOT-SAFE (H4, niezmiennik utrzymania HHDM - hhdm_kontrakt.h): liscie okna HHDM buduje wylacznie
 * InicjalizujVMM; potem zmienia je tylko rozbicie (te same PA/uprawnienia) i strefa kodu (OpsRamekKodu, bezposrednio).
 * Ogolne API mapowania i odmapowania stron jadra odmawia VA w tym oknie - inaczej alias ramki z rejestru moglby
 * zniknac, zmienic ramke albo uprawnienia, a PMM zerowalby przez niego przy zwalnianiu.
 */
static bool va_w_oknie_hhdm(
    uint64_t va
) {
    return va >= BAZA_MAPOWANIA_FIZYCZNEGO && va - BAZA_MAPOWANIA_FIZYCZNEGO < ROZMIAR_MAPOWANIA_FIZYCZNEGO;
}

/* =========================================================================
 * INDEKSY TABLIC
 * ========================================================================= */

static inline uint16_t indeks_pml4(
    uint64_t adres
) {
    return static_cast<uint16_t>(
        (adres >> 39) &
        MASKA_INDEKSU
    );
}

static inline uint16_t indeks_pdp(
    uint64_t adres
) {
    return static_cast<uint16_t>(
        (adres >> 30) &
        MASKA_INDEKSU
    );
}

static inline uint16_t indeks_pd(
    uint64_t adres
) {
    return static_cast<uint16_t>(
        (adres >> 21) &
        MASKA_INDEKSU
    );
}

static inline uint16_t indeks_pt(
    uint64_t adres
) {
    return static_cast<uint16_t>(
        (adres >> 12) &
        MASKA_INDEKSU
    );
}

/* =========================================================================
 * OPERACJE NA STRONACH TABLIC
 * ========================================================================= */

void WyzerujStrone(
    void* wskaznik
) {
    if (!wskaznik) return;

    uint64_t* tabela =
        static_cast<uint64_t*>(
            wskaznik
        );

    for (size_t i = 0;
         i < 512;
         ++i) {

        tabela[i] = 0;
    }
}

#ifndef BURSZTYN_DIAG_VMM_SELFTEST
#define BURSZTYN_DIAG_VMM_SELFTEST 0
#endif
#if BURSZTYN_DIAG_VMM_SELFTEST
static int g_diag_alok_do_porazki = -1;   // >=0: tyle udanych alokacji tablic stron, potem porazka (wstrzykiwanie bledow)
#endif
/* Faza 4C-S2: licznik ramek tablic stron (osobno od ramek aplikacji) - testy cyklu zycia i koszt rozbic strefy kodu. */
static uint64_t g_tablice_przydzielone = 0;
static uint64_t g_tablice_zwolnione = 0;
static WynikZwolnieniaRamki zwolnij_ramke_tablicy(uint64_t fiz) {
    if (!fiz) return WynikZwolnieniaRamki::ADRES_NIEPOPRAWNY;
    /* BOOT-SAFE (H4): licznik tylko dla FAKTYCZNEGO zwolnienia - ramka zatrzymana przez PMM (brak sanityzacji)
     * pozostaje zajeta i jest widoczna w PmmStatystykiZwalniania, nie jako zwolniona tablica. R-A1: wynik dla
     * wlasciciela (zniszczenie hierarchii zatrzymuje wpis rodzica przy ZACHOWANA). */
    const WynikZwolnieniaRamki w = PmmZwolnijRamke(fiz);
    if (w == WynikZwolnieniaRamki::ZWOLNIONA) ++g_tablice_zwolnione;
    return w;
}

static uint64_t* alokuj_tabele_stron() {
#if BURSZTYN_DIAG_VMM_SELFTEST
    if (g_diag_alok_do_porazki == 0) return nullptr;
    if (g_diag_alok_do_porazki > 0) --g_diag_alok_do_porazki;
#endif
    void* ramka =
        ZaalokujRamke();

    if (!ramka) {
        return nullptr;
    }

    const uint64_t fiz =
        reinterpret_cast<uint64_t>(
            ramka
        );

    if (!tabela_fizyczna_bezposrednio_dostepna(
            fiz)) {

        /*
         * PMM nie powinien obecnie wydac takiej ramki.
         */
        ZwolnijRamke(ramka);
        return nullptr;
    }

    uint64_t* tabela =
        static_cast<uint64_t*>(
            FizycznyZakresDoWirtualnego(
                fiz,
                ROZMIAR_STRONY_4K
            )
        );

    if (!tabela) {
        ZwolnijRamke(ramka);
        return nullptr;
    }

    WyzerujStrone(
        tabela
    );

    ++g_tablice_przydzielone;
    return tabela;
}

static uint64_t* tabela_z_wpisu(
    uint64_t wpis
) {
    if ((wpis & PTE_PRESENT) == 0) {
        return nullptr;
    }

    const uint64_t fiz =
        wpis &
        MASKA_ADRESU_4K;

    if (!tabela_fizyczna_bezposrednio_dostepna(
            fiz)) {
        return nullptr;
    }

    return static_cast<uint64_t*>(
        FizycznyZakresDoWirtualnego(
            fiz,
            ROZMIAR_STRONY_4K
        )
    );
}

static uint64_t flagi_tabeli_posredniej(
    bool user
) {
    uint64_t flagi =
        PTE_PRESENT |
        PTE_WRITE;

    if (user) {
        flagi |= PTE_USER;
    }

    return flagi;
}

/* =========================================================================
 * ROZBIJANIE DUZYCH STRON
 * ========================================================================= */

static bool rozbij_strone_1g(
    uint64_t* pdp,
    uint16_t indeks,
    bool wymagaj_user
) {
    if (!pdp) return false;

    const uint64_t stary =
        pdp[indeks];

    if ((stary & PTE_PRESENT) == 0 ||
        (stary & PDE_PS) == 0) {
        return false;
    }

    uint64_t* nowy_pd =
        alokuj_tabele_stron();

    if (!nowy_pd) {
        return false;
    }

    const uint64_t baza =
        stary &
        MASKA_ADRESU_1G;

    uint64_t flagi_liscia =
        stary &
        MASKA_FLAG_ZACHOWANYCH_Z_1G;

    if ((stary & PDE_PAT_LARGE) != 0) {
        flagi_liscia |=
            PDE_PAT_LARGE;
    }

    /*
     * Po rozbiciu 1 GiB otrzymujemy 512 stron po 2 MiB.
     */
    for (uint64_t i = 0;
         i < 512;
         ++i) {

        nowy_pd[i] =
            (baza +
             i * ROZMIAR_STRONY_2M) |
            flagi_liscia |
            PDE_PS;
    }

    const bool user =
        wymagaj_user ||
        ((stary & PTE_USER) != 0);

    const uint64_t nowy_pd_fiz =
        fizyczny_adres_tabeli(nowy_pd);

    if (nowy_pd_fiz == 0) {
        return false;
    }

    pdp[indeks] =
        (nowy_pd_fiz &
         MASKA_ADRESU_4K) |
        flagi_tabeli_posredniej(user);

    return true;
}

static bool rozbij_strone_2m(
    uint64_t* pd,
    uint16_t indeks,
    bool wymagaj_user
) {
    if (!pd) return false;

    const uint64_t stary =
        pd[indeks];

    if ((stary & PTE_PRESENT) == 0 ||
        (stary & PDE_PS) == 0) {
        return false;
    }

    uint64_t* nowy_pt =
        alokuj_tabele_stron();

    if (!nowy_pt) {
        return false;
    }

    /*
     * PAT dla duzej strony znajduje sie w bicie 12, w PTE 4 KiB odpowiada mu bit 7. Faza 4C-S2: logika wspolna z testem
     * hosta (vmm_zakres.h: wypelnij_pt_z_liscia_2m). Tablica jest kompletna, zanim wpis PD zostanie na nia przelaczony.
     */
    VmmZakres::wypelnij_pt_z_liscia_2m(stary, MASKA_FLAG_ZACHOWANYCH_Z_2M, nowy_pt);

    const bool user =
        wymagaj_user ||
        ((stary & PTE_USER) != 0);

    const uint64_t nowy_pt_fiz =
        fizyczny_adres_tabeli(nowy_pt);

    if (nowy_pt_fiz == 0) {
        return false;
    }

    pd[indeks] =
        (nowy_pt_fiz &
         MASKA_ADRESU_4K) |
        flagi_tabeli_posredniej(user);

    return true;
}

/* =========================================================================
 * TWORZENIE POSREDNICH TABLIC
 * ========================================================================= */

static bool pobierz_lub_utworz_pdp(
    uint64_t* pml4,
    uint16_t indeks,
    bool user,
    uint64_t** wynik
) {
    if (!pml4 || !wynik) return false;

    uint64_t& wpis =
        pml4[indeks];

    if ((wpis & PTE_PRESENT) == 0) {
        uint64_t* nowa =
            alokuj_tabele_stron();

        if (!nowa) return false;

        const uint64_t nowa_fiz =
            fizyczny_adres_tabeli(nowa);

        if (nowa_fiz == 0) return false;

        wpis =
            (nowa_fiz &
             MASKA_ADRESU_4K) |
            flagi_tabeli_posredniej(user);
    } else {
        /*
         * Bit PS w PML4 jest zarezerwowany.
         */
        if ((wpis & PDE_PS) != 0) {
            return false;
        }

        if (user) {
            wpis |= PTE_USER;
        }

        wpis |=
            PTE_PRESENT |
            PTE_WRITE;
    }

    *wynik =
        tabela_z_wpisu(wpis);

    return *wynik != nullptr;
}

static bool pobierz_lub_utworz_pd(
    uint64_t* pdp,
    uint16_t indeks,
    bool user,
    uint64_t** wynik
) {
    if (!pdp || !wynik) return false;

    uint64_t& wpis =
        pdp[indeks];

    if ((wpis & PTE_PRESENT) != 0 &&
        (wpis & PDE_PS) != 0) {

        if (!rozbij_strone_1g(
                pdp,
                indeks,
                user)) {
            return false;
        }
    }

    if ((wpis & PTE_PRESENT) == 0) {
        uint64_t* nowa =
            alokuj_tabele_stron();

        if (!nowa) return false;

        const uint64_t nowa_fiz =
            fizyczny_adres_tabeli(nowa);

        if (nowa_fiz == 0) return false;

        wpis =
            (nowa_fiz &
             MASKA_ADRESU_4K) |
            flagi_tabeli_posredniej(user);
    } else {
        if (user) {
            wpis |= PTE_USER;
        }

        wpis |=
            PTE_PRESENT |
            PTE_WRITE;
    }

    *wynik =
        tabela_z_wpisu(wpis);

    return *wynik != nullptr;
}

static bool pobierz_lub_utworz_pt(
    uint64_t* pd,
    uint16_t indeks,
    bool user,
    uint64_t** wynik
) {
    if (!pd || !wynik) return false;

    uint64_t& wpis =
        pd[indeks];

    if ((wpis & PTE_PRESENT) != 0 &&
        (wpis & PDE_PS) != 0) {

        if (!rozbij_strone_2m(
                pd,
                indeks,
                user)) {
            return false;
        }
    }

    if ((wpis & PTE_PRESENT) == 0) {
        uint64_t* nowa =
            alokuj_tabele_stron();

        if (!nowa) return false;

        const uint64_t nowa_fiz =
            fizyczny_adres_tabeli(nowa);

        if (nowa_fiz == 0) return false;

        wpis =
            (nowa_fiz &
             MASKA_ADRESU_4K) |
            flagi_tabeli_posredniej(user);
    } else {
        if (user) {
            wpis |= PTE_USER;
        }

        wpis |=
            PTE_PRESENT |
            PTE_WRITE;
    }

    *wynik =
        tabela_z_wpisu(wpis);

    return *wynik != nullptr;
}

/* =========================================================================
 * MAPOWANIE STRONY 4 KiB
 * ========================================================================= */

extern "C" void SerialLog(const char*);
/* Rejestr zywych klonow PML4 procesow (pod BlokadaVMM): cele synchronizacji pozniejszych mapowan jadra. */
constexpr size_t VMM_MAKS_PRZESTRZENI = 256;
static VmmSynchronizacja::Rejestr<VMM_MAKS_PRZESTRZENI> g_rejestr_przestrzeni;
/* Faza 4C-S2: metadane strefy kodu aplikacji (ramki_kodu.h). Wszystkie przejscia pod BlokadaVMM. */
static RamkiKodu::Metadane g_ramki_kodu;
static bool zapewnij_slot_jadra_vmm(unsigned idx);

#ifndef BURSZTYN_DIAG_LATE_KMAP
#define BURSZTYN_DIAG_LATE_KMAP 0
#endif
#if BURSZTYN_DIAG_LATE_KMAP
extern "C" void SerialLog(const char*);
static bool g_diag_proces_utworzony = false;
static unsigned g_diag_late_log = 0;
static void diag_late_kmap(const uint64_t* pml4, uint64_t va, bool user) {
    if (user || !g_diag_proces_utworzony) return;
    static unsigned razem = 0, niskich = 0, w_procesie = 0;
    ++razem; if (va < 0x0000800000000000ULL) ++niskich; if (pml4 != bazowe_pml4_jadra) ++w_procesie;
    if ((razem & 63U) == 1U) {
        char c[120]; size_t m = 0;
        auto put2 = [&](const char* t) { while (*t && m + 1 < sizeof(c)) c[m++] = *t++; };
        auto num = [&](unsigned v) { char t[12]; int k = 0; do { t[k++] = char('0' + v % 10); v /= 10; } while (v); while (k) c[m++] = t[--k]; };
        put2("[LATE-KMAP] total="); num(razem); put2(" low="); num(niskich); put2(" under_process_cr3="); num(w_procesie);
        c[m] = 0; SerialLog(c);
    }
    if (g_diag_late_log > 200) return;
    const bool niska = va < 0x0000800000000000ULL;
    const unsigned slot = static_cast<unsigned>((va >> 39) & 511U);
    const bool w_bazie = bazowe_pml4_jadra && (bazowe_pml4_jadra[slot] & PTE_PRESENT);
    const bool w_biezacym = (pml4[slot] & PTE_PRESENT) != 0;
    const bool baza = pml4 == bazowe_pml4_jadra;
    if (!niska && w_bazie && w_biezacym) return;     // gorna polowa, slot wspolny: bez logu
    ++g_diag_late_log;
    char b[160]; size_t n = 0;
    auto put = [&](const char* t) { while (*t && n + 1 < sizeof(b)) b[n++] = *t++; };
    auto hex = [&](uint64_t v) { put("0x"); for (int sh = 60; sh >= 0; sh -= 4) { char c = "0123456789abcdef"[(v >> sh) & 15]; if (n + 1 < sizeof(b)) b[n++] = c; } };
    put("[LATE-KMAP] va="); hex(va); put(niska ? " low" : " high"); put(baza ? " base" : " proc");
    put(w_bazie ? " slot_in_base" : " NO_SLOT_IN_BASE"); put(w_biezacym ? " slot_in_cur" : " NO_SLOT_IN_CUR");
    b[n] = 0; SerialLog(b);
}
#endif

static bool mapuj_strone_wewnetrznie(
    uint64_t* pml4,
    uint64_t adres_wirtualny,
    uint64_t adres_fizyczny,
    uint64_t flagi
) {
    if (!pml4) return false;

    if (!adres_strony_poprawny(
            adres_wirtualny)) {
        return false;
    }

    if (!adres_fizyczny_strony_poprawny(
            adres_fizyczny)) {
        return false;
    }

    const bool user =
        (flagi & PTE_USER) != 0;

    if (va_w_oknie_obrazu(adres_wirtualny) || va_w_oknie_hhdm(adres_wirtualny)) {
        return false;
    }

    if (user) {
        if (!adres_user_kanoniczny(
                adres_wirtualny)) {
            return false;
        }

        /*
         * Nie pozwalamy Ring 3 mapowac strony NULL.
         */
        if (adres_wirtualny <
            ROZMIAR_STRONY_4K) {
            return false;
        }

        /*
         * R1A: strona uzytkownika nie moze przykryc okna VA obrazu jadra ani wskazywac ramki podkladu obrazu
         * (aliasu kodu/danych jadra w Ring 3). Brak ukladu = odmowa.
         */
        const ObrazJadra::Uklad* uklad = ObrazJadraAktywny();
        if (!uklad ||
            !ObrazJadra::mapowanie_uzytkownika_dozwolone(
                *uklad, adres_wirtualny, adres_fizyczny)) {
            return false;
        }
    }

#if BURSZTYN_DIAG_LATE_KMAP
    diag_late_kmap(pml4, adres_wirtualny, user);
#endif
    /* Mapowanie jadra w gornej polowie wymaga SPOLNEGO slotu PML4: tworzymy go w bazie i propagujemy do zywych klonow,
     * zamiast zakladac prywatny PDP w tej (byc moze procesowej) przestrzeni. */
#if defined(BURSZTYN_DIAG_VMM_NO_SYNC) && BURSZTYN_DIAG_VMM_NO_SYNC
    if (false &&
#else
    if (
#endif
        !user && indeks_pml4(adres_wirtualny) >= 256 && bazowe_pml4_jadra &&
        !zapewnij_slot_jadra_vmm(indeks_pml4(adres_wirtualny))) {
        return false;
    }
    uint64_t* pdp = nullptr;
    uint64_t* pd = nullptr;
    uint64_t* pt = nullptr;

    if (!pobierz_lub_utworz_pdp(
            pml4,
            indeks_pml4(adres_wirtualny),
            user,
            &pdp)) {
        return false;
    }

    if (!pobierz_lub_utworz_pd(
            pdp,
            indeks_pdp(adres_wirtualny),
            user,
            &pd)) {
        return false;
    }

    if (!pobierz_lub_utworz_pt(
            pd,
            indeks_pd(adres_wirtualny),
            user,
            &pt)) {
        return false;
    }

    uint64_t flagi_liscia =
        flagi &
        MASKA_FLAG_LISCIA_4K;

    /*
     * Faza 4C-S - centralna polityka mapowan dynamicznych (obraz_jadra.h: zastosuj_polityke_mapowania): nadzorca
     * zawsze NX, uzytkownik W => NX, brak zapisywalnego mapowania ramek kodu / danych tylko do odczytu jadra.
     */
    if (!ObrazJadra::zastosuj_polityke_mapowania(ObrazJadraAktywny(), user, adres_fizyczny, &flagi_liscia,
                                                 nx_aktywny ? PTE_NX : 0ULL)) {
        return false;
    }

    /*
     * ZmapujStrone oznacza utworzenie aktywnego mapowania.
     */
    flagi_liscia |=
        PTE_PRESENT;

    /*
     * Faza 4C-S2 - polityka ramek kodu aplikacji (ramki_kodu.h), w KAZDEJ przestrzeni i dla kazdego wywolujacego:
     *  - mapowanie U+X wylacznie dla ramki ZAPIECZETOWANEJ (bez zapisywalnych aliasow), liczone w metadanych,
     *  - ramka w stanie innym niz ZWYKLA nie dostaje zadnego innego mapowania (HHDM/tozsamosc/okna tymczasowe z W,
     *    mapowania nadzorcy tylko do odczytu, mapowania uzytkownika bez X),
     *  - istniejacego mapowania uzytkownika ramki kodu nie wolno nadpisac (licznik odwolan musi byc dokladny).
     */
    {
        const uint64_t stary = pt[indeks_pt(adres_wirtualny)];
        const bool wykonanie = user && (!nx_aktywny || (flagi_liscia & PTE_NX) == 0);
        const RamkiKodu::Stan stan_ramki = RamkiKodu::stan(g_ramki_kodu, adres_fizyczny);
        if (((stary & PTE_PRESENT) && (stary & PTE_USER) &&
             RamkiKodu::stan(g_ramki_kodu, stary & MASKA_ADRESU_4K) != RamkiKodu::Stan::ZWYKLA) ||
            !RamkiKodu::mapowanie_dozwolone(stan_ramki, user, (flagi_liscia & PTE_WRITE) != 0, wykonanie) ||
            (stan_ramki == RamkiKodu::Stan::ZAPIECZETOWANA &&
             RamkiKodu::dodaj_odwolanie(g_ramki_kodu, adres_fizyczny) != RamkiKodu::Wynik::OK)) {
            ++g_ramki_kodu.st.odmowy_mapowan;
            return false;
        }
    }

    pt[indeks_pt(adres_wirtualny)] =
        (adres_fizyczny &
         MASKA_ADRESU_4K) |
        flagi_liscia;

    uniewaznij_tlb(
        adres_wirtualny
    );

    return true;
}

/* =========================================================================
 * WALKER TABLIC STRON
 * ========================================================================= */

struct WynikWalkera {
    bool obecna;
    bool user;
    bool zapisywalna;
    bool duza;
    uint64_t wpis;
    uint64_t rozmiar_strony;
};

static WynikWalkera sprawdz_mapowanie(
    uint64_t* pml4,
    uint64_t adres
) {
    WynikWalkera wynik{};

    if (!pml4 ||
        !adres_kanoniczny(adres)) {
        return wynik;
    }

    const uint64_t e4 =
        pml4[indeks_pml4(adres)];

    if ((e4 & PTE_PRESENT) == 0) {
        return wynik;
    }

    bool user =
        (e4 & PTE_USER) != 0;

    bool write =
        (e4 & PTE_WRITE) != 0;

    uint64_t* pdp =
        tabela_z_wpisu(e4);

    if (!pdp) {
        return wynik;
    }

    const uint64_t e3 =
        pdp[indeks_pdp(adres)];

    if ((e3 & PTE_PRESENT) == 0) {
        return wynik;
    }

    user =
        user &&
        ((e3 & PTE_USER) != 0);

    write =
        write &&
        ((e3 & PTE_WRITE) != 0);

    if ((e3 & PDE_PS) != 0) {
        wynik.obecna = true;
        wynik.user = user;
        wynik.zapisywalna = write;
        wynik.duza = true;
        wynik.wpis = e3;
        wynik.rozmiar_strony =
            ROZMIAR_STRONY_1G;

        return wynik;
    }

    uint64_t* pd =
        tabela_z_wpisu(e3);

    if (!pd) {
        return wynik;
    }

    const uint64_t e2 =
        pd[indeks_pd(adres)];

    if ((e2 & PTE_PRESENT) == 0) {
        return wynik;
    }

    user =
        user &&
        ((e2 & PTE_USER) != 0);

    write =
        write &&
        ((e2 & PTE_WRITE) != 0);

    if ((e2 & PDE_PS) != 0) {
        wynik.obecna = true;
        wynik.user = user;
        wynik.zapisywalna = write;
        wynik.duza = true;
        wynik.wpis = e2;
        wynik.rozmiar_strony =
            ROZMIAR_STRONY_2M;

        return wynik;
    }

    uint64_t* pt =
        tabela_z_wpisu(e2);

    if (!pt) {
        return wynik;
    }

    const uint64_t e1 =
        pt[indeks_pt(adres)];

    if ((e1 & PTE_PRESENT) == 0) {
        return wynik;
    }

    user =
        user &&
        ((e1 & PTE_USER) != 0);

    write =
        write &&
        ((e1 & PTE_WRITE) != 0);

    wynik.obecna = true;
    wynik.user = user;
    wynik.zapisywalna = write;
    wynik.duza = false;
    wynik.wpis = e1;
    wynik.rozmiar_strony =
        ROZMIAR_STRONY_4K;

    return wynik;
}

/* =========================================================================
 * KLONOWANIE HIERARCHII
 * ========================================================================= */

/*
 * poziom:
 *   4 = PML4
 *   3 = PDP
 *   2 = PD
 *   1 = PT
 */
/* =========================================================================
 * SYNCHRONIZACJA MAPOWAN JADRA Z KLONAMI PROCESOW (zob. vmm_synchronizacja.h)
 * ========================================================================= */

static uint64_t* wskaznik_liscia_4k(uint64_t* pml4, uint64_t va, bool* huge) {
    if (huge) *huge = false;
    if (!pml4 || !adres_kanoniczny(va)) return nullptr;
    uint64_t* tab = pml4;
    const unsigned idx[4] = {unsigned(indeks_pml4(va)), unsigned(indeks_pdp(va)), unsigned(indeks_pd(va)), unsigned(indeks_pt(va))};
    for (unsigned i = 0; i < 3; ++i) {
        const uint64_t e = tab[idx[i]];
        if (!(e & PTE_PRESENT)) return nullptr;
        if (i > 0 && (e & PDE_PS)) { if (huge) *huge = true; return nullptr; }
        tab = tabela_z_wpisu(e);
        if (!tab) return nullptr;
    }
    return &tab[idx[3]];
}

struct OpsVmm {
    uint64_t* cele[1 + VMM_MAKS_PRZESTRZENI];
    size_t n;
    OpsVmm() : n(g_rejestr_przestrzeni.cele(bazowe_pml4_jadra, cele, sizeof(cele) / sizeof(cele[0]))) {}
    size_t liczba_celow() const { return n; }
    bool konflikt_uzytkownika(size_t i, uint64_t va) {
        const WynikWalkera w = sprawdz_mapowanie(cele[i], va);
        return w.obecna && w.user;
    }
    bool przygotuj_tabele(size_t i, uint64_t va) {
        uint64_t *pdp = nullptr, *pd = nullptr, *pt = nullptr;
        return pobierz_lub_utworz_pdp(cele[i], indeks_pml4(va), false, &pdp) &&
               pobierz_lub_utworz_pd(pdp, indeks_pdp(va), false, &pd) &&
               pobierz_lub_utworz_pt(pd, indeks_pd(va), false, &pt);
    }
    uint64_t odczytaj_lisc(size_t i, uint64_t va) {
        uint64_t* p = wskaznik_liscia_4k(cele[i], va, nullptr);
        return p ? *p : 0;
    }
    bool zapisz_lisc(size_t i, uint64_t va, uint64_t pa, uint64_t flagi) {
        return mapuj_strone_wewnetrznie(cele[i], va, pa, flagi);
    }
    void ustaw_lisc_surowy(size_t i, uint64_t va, uint64_t wpis) {
        uint64_t* p = wskaznik_liscia_4k(cele[i], va, nullptr);
        if (p) { *p = wpis; uniewaznij_tlb(va); }
    }
    bool lisc_jest_4k(size_t i, uint64_t va) {
        bool huge = false;
        (void)wskaznik_liscia_4k(cele[i], va, &huge);
        return !huge;
    }
    uint64_t slot_celu(size_t i, unsigned idx) { return cele[i][idx]; }
    void ustaw_slot_celu(size_t i, unsigned idx, uint64_t wpis) { cele[i][idx] = wpis; }
    uint64_t alokuj_slot_pdp() {
        uint64_t* t = alokuj_tabele_stron();
        if (!t) return 0;
        const uint64_t fiz = fizyczny_adres_tabeli(t);
        if (!fiz) return 0;
        return (fiz & MASKA_ADRESU_4K) | flagi_tabeli_posredniej(false);
    }
};

static bool zapewnij_slot_jadra_vmm(unsigned idx) {
    OpsVmm o;
    return VmmSynchronizacja::zapewnij_slot_jadra(o, idx);
}

/* =========================================================================
 * FAZA 4C-S2: STREFA KODU APLIKACJI - operacje na prawdziwych tablicach (kontrakt Ops z ramki_kodu.h)
 * ========================================================================= */

/* Rozbija lisc 1 GiB / 2 MiB pokrywajacy `va` na tablice nizszego poziomu z IDENTYCZNYMI PA, uprawnieniami, PAT i NX
 * (rozbij_strone_1g/2m). Brak mapowania = nic do zrobienia (true). Tablica nowego poziomu jest wypelniona zanim
 * wpis wyzszego poziomu zostanie na nia przelaczony. */
static bool rozbij_do_4k(uint64_t* pml4, uint64_t va) {
    if (!pml4) return true;
    const uint64_t e4 = pml4[indeks_pml4(va)];
    if (!(e4 & PTE_PRESENT)) return true;
    uint64_t* pdp = tabela_z_wpisu(e4);
    if (!pdp) return false;
    if ((pdp[indeks_pdp(va)] & (PTE_PRESENT | PDE_PS)) == (PTE_PRESENT | PDE_PS) &&
        !rozbij_strone_1g(pdp, indeks_pdp(va), false)) return false;
    const uint64_t e3 = pdp[indeks_pdp(va)];
    if (!(e3 & PTE_PRESENT)) return true;
    uint64_t* pd = tabela_z_wpisu(e3);
    if (!pd) return false;
    if ((pd[indeks_pd(va)] & (PTE_PRESENT | PDE_PS)) == (PTE_PRESENT | PDE_PS) &&
        !rozbij_strone_2m(pd, indeks_pd(va), false)) return false;
    return true;
}

/* Cel 0 = przestrzen bazowa jadra, cel i>0 = slot i-1 rejestru zywych klonow (pusty slot = brak przestrzeni). Bez
 * tablicy celow na stosie (wywolywane takze z rekurencyjnego zniszcz_hierarchie_procesu). */
struct OpsRamekKodu {
    uint64_t* przestrzen(size_t i) const {
        if (i == 0) return bazowe_pml4_jadra;
        return i - 1 < VMM_MAKS_PRZESTRZENI ? g_rejestr_przestrzeni.wpisy[i - 1] : nullptr;
    }
    size_t liczba_przestrzeni() const { return 1 + VMM_MAKS_PRZESTRZENI; }
    uint64_t va_hhdm(uint64_t pa) const { return BAZA_MAPOWANIA_FIZYCZNEGO + pa; }
    bool rozbij_hhdm(uint64_t pa_2m) { return rozbij_do_4k(bazowe_pml4_jadra, va_hhdm(pa_2m)); }
    bool rozbij_tozsamosc(size_t i, uint64_t va_2m) { return rozbij_do_4k(przestrzen(i), va_2m); }
    uint64_t* lisc_hhdm(uint64_t pa) { return wskaznik_liscia_4k(bazowe_pml4_jadra, va_hhdm(pa), nullptr); }
    uint64_t* lisc_tozsamosci(size_t i, uint64_t va, bool* duza) {
        uint64_t* p = przestrzen(i);
        if (!p) { if (duza) *duza = false; return nullptr; }
        return wskaznik_liscia_4k(p, va, duza);
    }
    void uniewaznij(uint64_t va) { uniewaznij_tlb(va); }
};

static void log_hex(const char* prefiks, const char* tekst, uint64_t a, const char* tekst2, uint64_t b) {
    char z[160];
    size_t n = 0;
    auto put = [&](const char* t) { while (t && *t && n + 1 < sizeof(z)) z[n++] = *t++; };
    auto hex = [&](uint64_t v) {
        put("0x");
        for (int sh = 60; sh >= 0; sh -= 4) if (n + 1 < sizeof(z)) z[n++] = "0123456789ABCDEF"[(v >> sh) & 0xF];
    };
    put(prefiks);
    put(tekst);
    hex(a);
    if (tekst2) { put(tekst2); hex(b); }
    put("\n");
    z[n] = 0;
    SerialLog(z);
}
static void log_ramek_kodu(const char* tekst, uint64_t a, const char* tekst2 = nullptr, uint64_t b = 0) {
    log_hex("[RAMKI-KODU] ", tekst, a, tekst2, b);
}

/*
 * BOOT-SAFE-R (R-A1) / R2: zwrot do PMM odpieczetowanej (ZWYKLA, bez odwolan) ramki kodu. ZACHOWANA albo (R2)
 * NIEROZSTRZYGNIETA: ramka zostaje zajeta i przechodzi do ISTNIEJACEJ kwarantanny strefy kodu
 * (RamkiKodu::kwarantanna_po_odmowie_pmm - nigdy do PMM, zadnych nowych mapowan) - tozsamosc w bajcie stanu. Alias HHDM
 * pozostaje RW+NX nadzorcy (przywrocony przez odpieczetuj; licznik 0, brak liscia U - K15), co jest zgodne z
 * kontraktem strefy: W^X dotyczy ramek z mapowaniem wykonywalnym, a KWARANTANNA wyklucza kazde nowe mapowanie
 * (raport BOOT-SAFE-R2 F3). ANOMALIA: PMM nie uznaje ramki za zajeta - stan bez zmian, tylko log (nie wolno oznaczac
 * ramki, ktora moze juz nalezec do kogos innego). true wylacznie dla ZWOLNIONA. Pod BlokadaVMM.
 */
static bool zwolnij_odpieczetowana_ramke_kodu(uint64_t fiz) {
    const WynikZwolnieniaRamki w = PmmZwolnijRamke(fiz);
    const WlasnoscRamek::Skutek s = WlasnoscRamek::skutek(w);
    if (s == WlasnoscRamek::Skutek::ZWOLNIONA) return true;
    if (WlasnoscRamek::tozsamosc_zachowana(s)) {
        (void)RamkiKodu::kwarantanna_po_odmowie_pmm(g_ramki_kodu, fiz);
        log_ramek_kodu("KWARANTANNA (PMM nie przyjal ramki kodu) pa=", fiz, " wynik=", static_cast<uint64_t>(w));
    } else {
        log_ramek_kodu("ANOMALIA zwolnienia ramki kodu pa=", fiz, " wynik=", static_cast<uint64_t>(w));
    }
    return false;
}

/* Usuniecie jednego odwolania wykonywalnego (lisc uzytkownika zostal juz wyzerowany w niszczonej, niezarejestrowanej
 * przestrzeni). Ostatnie odwolanie: odpieczetowanie (W=1 aliasom we wszystkich ZYWYCH przestrzeniach) i zwrot do PMM.
 * Niespojnosc => kwarantanna (ramka nigdy nie wraca do PMM). Pod BlokadaVMM. */
static void zwolnij_odwolanie_kodu(uint64_t fiz) {
    uint8_t zostalo = 0;
    const RamkiKodu::Wynik w = RamkiKodu::usun_odwolanie(g_ramki_kodu, fiz, &zostalo);
    if (w != RamkiKodu::Wynik::OK) {
        uint8_t* b = RamkiKodu::wpis(g_ramki_kodu, fiz);
        if (b && RamkiKodu::stan_z_bajtu(*b) != RamkiKodu::Stan::KWARANTANNA) {
            *b = RamkiKodu::bajt(RamkiKodu::Stan::KWARANTANNA, 0);
            ++g_ramki_kodu.st.kwarantanna;
        }
        log_ramek_kodu("KWARANTANNA (licznik odwolan) pa=", fiz);
        return;
    }
    if (zostalo != 0) return;
    OpsRamekKodu o;
    const RamkiKodu::Wynik wo = RamkiKodu::odpieczetuj(o, g_ramki_kodu, fiz);
    if (wo != RamkiKodu::Wynik::OK) {
        log_ramek_kodu("KWARANTANNA (odpieczetowanie) pa=", fiz);
        return;
    }
    (void)zwolnij_odpieczetowana_ramke_kodu(fiz);
}

/* Straznik PMM (pmm_ustaw_straznika_zwalniania): bez blokady VMM, tylko odczyt bajtu stanu. */
static bool straznik_zwalniania_ramek(uint64_t pa) {
    return RamkiKodu::zwolnienie_do_pmm_dozwolone(g_ramki_kodu, pa);
}

/* Wspolne wejscie mapowan jadra: dolna polowa po utworzeniu pierwszego procesu jest synchronizowana ze WSZYSTKIMI
 * przestrzeniami; gorna idzie zwyklym torem (slot PML4 zapewnia mapuj_strone_wewnetrznie). Pod BlokadaVMM. */
static bool mapuj_jadro_z_routingiem(uint64_t* aktualne, uint64_t va, uint64_t pa, uint64_t flagi) {
#if defined(BURSZTYN_DIAG_VMM_NO_SYNC) && BURSZTYN_DIAG_VMM_NO_SYNC
    return mapuj_strone_wewnetrznie(aktualne, va, pa, flagi);   // KONTROLA NEGATYWNA: zachowanie sprzed poprawki
#endif
    if (!(flagi & PTE_USER) && va < VmmZakres::KONIEC_DOLNEJ_POLOWY && g_rejestr_przestrzeni.liczba > 0) {
        /* Nowe stale VA jadra w dolnej polowie musza byc centralnie zarezerwowane (identity-mapa < 4 GiB wyjatkiem). */
        if (!(va < VmmZakres::LIMIT_IDENTITY_MAPY || ZarezerwowaneVA::koliduje_z_jadrem(va, va + ROZMIAR_STRONY_4K))) {
            SerialLog("[VMM] pozne mapowanie jadra poza zarezerwowanymi oknami VA: odmowa");
            return false;
        }
        OpsVmm o;
        return VmmSynchronizacja::mapuj_globalnie(o, va, pa, flagi) == VmmSynchronizacja::Wynik::OK;
    }
    return mapuj_strone_wewnetrznie(aktualne, va, pa, flagi);
}

static void zwolnij_sklonowane_tabele_bez_lisci(
    uint64_t* tabela,
    int poziom
) {
    if (!tabela ||
        poziom < 1 ||
        poziom > 4) {
        return;
    }

    if (poziom > 1) {
        for (size_t i = 0;
             i < 512;
             ++i) {

            /*
             * sklonuj_hierarchie() kopiuje wysokie wpisy PML4 przez
             * wartosc. Ich poddrzewa naleza do jadra i sa wspoldzielone
             * przez wszystkie CR3. Zwijanie nieudanej kopii nie moze
             * zwracac ich tablic do PMM.
             */
            if (poziom == 4 && pml4_wpis_jadra(i)) {
                continue;
            }

            const uint64_t wpis =
                tabela[i];

            if ((wpis & PTE_PRESENT) == 0) {
                continue;
            }

            if ((poziom == 3 ||
                 poziom == 2) &&
                (wpis & PDE_PS) != 0) {
                continue;
            }

            uint64_t* dziecko =
                tabela_z_wpisu(wpis);

            if (!dziecko) {
                continue;
            }

            zwolnij_sklonowane_tabele_bez_lisci(
                dziecko,
                poziom - 1
            );
        }
    }

    zwolnij_ramke_tablicy(
        fizyczny_adres_tabeli(tabela)
    );
}

static uint64_t* sklonuj_hierarchie(
    const uint64_t* zrodlo,
    int poziom
) {
    if (!zrodlo ||
        poziom < 1 ||
        poziom > 4) {
        return nullptr;
    }

    uint64_t* kopia =
        alokuj_tabele_stron();

    if (!kopia) {
        return nullptr;
    }

    for (size_t i = 0;
         i < 512;
         ++i) {

        const uint64_t wpis =
            zrodlo[i];

        if ((wpis & PTE_PRESENT) == 0) {
            kopia[i] = 0;
            continue;
        }

        /*
         * Na poziomie PML4 wpisy dolnej polowy kanonicznej (0..255) sa
         * prywatne dla procesu i wymagaja sklonowania hierarchii. Wpisy
         * gornej polowy (256..511) sa wspoldzielonymi strukturami jadra
         * i sa kopiowane bezposrednio.
         */
        if (poziom == 4 && pml4_wpis_jadra(i)) {
            kopia[i] = wpis;
            continue;
        }

        /*
         * PT zawiera juz liscie 4 KiB.
         */
        if (poziom == 1) {
            kopia[i] = wpis;
            continue;
        }

        /*
         * 1 GiB na poziomie PDP albo 2 MiB na poziomie PD sa liscmi
         * i pozostaja wspoldzielonym mapowaniem fizycznym.
         */
        if ((poziom == 3 ||
             poziom == 2) &&
            (wpis & PDE_PS) != 0) {

            kopia[i] = wpis;
            continue;
        }

        const uint64_t fiz_dziecka =
            wpis &
            MASKA_ADRESU_4K;

        if (!tabela_fizyczna_bezposrednio_dostepna(
                fiz_dziecka)) {

            zwolnij_sklonowane_tabele_bez_lisci(
                kopia,
                poziom
            );

            return nullptr;
        }

        const uint64_t* stare_dziecko =
            static_cast<const uint64_t*>(
                FizycznyZakresDoWirtualnego(
                    fiz_dziecka,
                    ROZMIAR_STRONY_4K
                )
            );

        if (!stare_dziecko) {
            zwolnij_sklonowane_tabele_bez_lisci(
                kopia,
                poziom
            );
            return nullptr;
        }

        uint64_t* nowe_dziecko =
            sklonuj_hierarchie(
                stare_dziecko,
                poziom - 1
            );

        if (!nowe_dziecko) {
            zwolnij_sklonowane_tabele_bez_lisci(
                kopia,
                poziom
            );

            return nullptr;
        }

        const uint64_t nowe_dziecko_fiz =
            fizyczny_adres_tabeli(
                nowe_dziecko
            );

        if (nowe_dziecko_fiz == 0) {
            zwolnij_sklonowane_tabele_bez_lisci(
                kopia,
                poziom
            );
            return nullptr;
        }

        kopia[i] =
            (nowe_dziecko_fiz &
             MASKA_ADRESU_4K) |
            (wpis & ~MASKA_ADRESU_4K);
    }

    return kopia;
}

/* =========================================================================
 * NISZCZENIE PRZESTRZENI PROCESU
 * ========================================================================= */

/*
 * BOOT-SAFE-R (R-A1): zniszczenie z zachowaniem wlasnosci - WlasnoscRamek::zniszcz_hierarchie (czysty szablon,
 * test hosta testy/test_6s5a_boot_safe_r_host.cpp). Ramka prywatna nieprzyjeta przez PMM: lisc PRZYWROCONY, tablica i
 * przodkowie zatrzymani (wpisy rodzicow zostaja) - zadna ramka zatrzymana nie traci metadanych. Poddrzewa zwolnione w
 * calosci sa odpinane od rodzica (ponowne wywolanie nie zwolni ich drugi raz). Pod BlokadaVMM; przestrzen
 * niezarejestrowana na czas operacji i nieaktywna (bez PCID: brak wpisow TLB).
 */
static_assert(WlasnoscRamek::BIT_P == PTE_PRESENT && WlasnoscRamek::BIT_U == PTE_USER &&
              WlasnoscRamek::BIT_PS == PDE_PS && WlasnoscRamek::BIT_WSPOLDZIELONA == PTE_SHARED &&
              WlasnoscRamek::MASKA_ADRESU == MASKA_ADRESU_4K, "bity WlasnoscRamek zgodne z vmm.cpp");
static uint64_t g_ramki_procesu_zatrzymane = 0;   // R-A1: ramki prywatne procesow nieprzyjete przez PMM
static uint64_t g_ramki_procesu_anomalne = 0;
static uint64_t g_ramki_procesu_nierozstrzygniete = 0;   // R2: odmowa PMM bez potwierdzenia wlasnosci (lisc zostaje)
static uint64_t g_przestrzenie_zatrzymane = 0;
struct OpsZniszczeniaHierarchii {
    uint64_t* tabela_z_wpisu(uint64_t wpis) { return ::tabela_z_wpisu(wpis); }
    bool wpis_jadra(size_t i) { return pml4_wpis_jadra(i); }
    bool ramka_kodu(uint64_t pa) { return RamkiKodu::stan(g_ramki_kodu, pa) != RamkiKodu::Stan::ZWYKLA; }
    void zwolnij_odwolanie_kodu(uint64_t pa) { ::zwolnij_odwolanie_kodu(pa); }
    WynikZwolnieniaRamki zwolnij_ramke(uint64_t pa) { return PmmZwolnijRamke(pa); }
    WynikZwolnieniaRamki zwolnij_tablice(const uint64_t* t) { return zwolnij_ramke_tablicy(fizyczny_adres_tabeli(t)); }
};

static bool zniszcz_hierarchie_procesu(uint64_t* tabela, int poziom, WlasnoscRamek::BilansHierarchii* bilans) {
    OpsZniszczeniaHierarchii o;
    WlasnoscRamek::BilansHierarchii b{};
    const bool ok = WlasnoscRamek::zniszcz_hierarchie(o, tabela, poziom, b);
    g_ramki_procesu_zatrzymane += b.liscie.zachowane;
    g_ramki_procesu_anomalne += b.liscie.anomalie;
    g_ramki_procesu_nierozstrzygniete += b.liscie.nierozstrzygniete;
    if (bilans) *bilans = b;
    return ok;
}

/* =========================================================================
 * BUDOWA BAZOWEJ PRZESTRZENI JADRA
 * ========================================================================= */

static VmmInicjalizacja::Wynik przygotuj_mapowania_jadra() {
    using VmmInicjalizacja::Etap;
    WyzerujStrone(st_pml4);
    WyzerujStrone(st_pdp);
    WyzerujStrone(st_hhdm_pdp);

    for (size_t i = 0;
         i < 4;
         ++i) {
        WyzerujStrone(st_pd[i]);
        WyzerujStrone(st_hhdm_pd[i]);
    }

    for (size_t i = 0;
         i < MAKS_CZESCIOWYCH_PT_HHDM;
         ++i) {
        WyzerujStrone(st_hhdm_pt[i]);
    }

    WyzerujStrone(
        st_pt_pierwsze_2m
    );

    for (size_t i = 0;
         i < MAKS_PT_OKNA_OBRAZU;
         ++i) {
        WyzerujStrone(st_pt_okna_obrazu[i]);
    }

    const ObrazJadra::Uklad* uklad = ObrazJadraAktywny();

    if (!uklad) {
        return {Etap::PMM_NIEGOTOWY, 0, 0};
    }

    const uint64_t pa_pdp = pa_tabeli_statycznej(st_pdp);

    if (pa_pdp == 0) {
        return {Etap::PA_TABELI_STATYCZNEJ, 0, 0};
    }

    /*
     * Brak PTE_USER jest tutaj celowy.
     * Ring 3 nie moze otrzymac dostepu do calej fizycznej pamieci tylko
     * dlatego, ze aplikacja uzywa adresow w tej samej czesci PML4.
     */
    st_pml4[0] =
        (pa_pdp &
         MASKA_ADRESU_4K) |
        PTE_PRESENT |
        PTE_WRITE;

    for (uint64_t gigabajt = 0;
         gigabajt < 4;
         ++gigabajt) {

        const uint64_t pa_pd = pa_tabeli_statycznej(st_pd[gigabajt]);

        if (pa_pd == 0) {
            return {Etap::PA_TABELI_STATYCZNEJ, 1, gigabajt};
        }

        st_pdp[gigabajt] =
            (pa_pd &
             MASKA_ADRESU_4K) |
            PTE_PRESENT |
            PTE_WRITE;
    }

    /*
     * Dolne 4 GiB wedlug planu ObrazJadra (obraz_jadra.h):
     *  - pierwsze 2 MiB jako 4 KiB, PTE[0] = 0 -> NULL dereference wywola #PF,
     *  - okno obrazu -> rzeczywisty podklad fizyczny,
     *  - alias podkladu obrazu nie-tozsamosciowego -> brak mapowania,
     *  - reszta jako supervisor-only tozsamosc (strony 2 MiB, MMIO APIC z PWT+PCD dla zgodnosci z apic.cpp).
     * Dla obrazu tozsamosciowego (MB2) wynik jest identyczny z dotychczasowym ukladem tablic.
     */
    ObrazJadra::TabliceDolne4GiB tablice{
        st_pd,
        st_pt_pierwsze_2m,
        st_pt_okna_obrazu,
        MAKS_PT_OKNA_OBRAZU,
        0
    };

    if (!ObrazJadra::zbuduj_dolne_4gib(
            *uklad,
            tablice,
            [](const uint64_t* tabela) { return pa_tabeli_statycznej(tabela); },
            nx_aktywny ? PTE_NX : 0ULL)) {
        return {Etap::BUDOWA_DOLNYCH_4GIB, static_cast<uint32_t>(tablice.uzyte_pt), tablice.uzyte_pt};
    }

    /*
     * HHDM posiada osobne PDP/PD/PT. Kazdy lisc powstaje dopiero po
     * potwierdzeniu w PMM, ze caly odwzorowywany zakres jest zwyklym RAM-em.
     * Dzieki temu LAPIC, IOAPIC, HPET, BAR-y PCI i LFB nie otrzymuja aliasu
     * WB pod 0xFFFF800000000000.
     */
    const uint64_t flagi_hhdm_liscia =
        PTE_PRESENT |
        PTE_WRITE |
        (nx_aktywny ? PTE_NX : 0ULL);

    bool znaleziono_ram = false;
    size_t uzyte_pt_hhdm = 0;

    for (uint64_t gigabajt = 0;
         gigabajt < 4;
         ++gigabajt) {

        bool pd_ma_wpis = false;

        for (uint64_t i = 0;
             i < 512;
             ++i) {

            const uint64_t fiz =
                gigabajt *
                    ROZMIAR_STRONY_1G +
                i *
                    ROZMIAR_STRONY_2M;

            /*
             * Faza 4C-S: region 2 MiB przecinajacy podklad obrazu jadra jest zawsze mapowany stronami 4 KiB -
             * ramki kodu i danych tylko do odczytu dostaja w HHDM mapowanie bez prawa zapisu (brak zapisywalnego
             * aliasu ramek wykonywalnych), ramki danych zapisywalnych - RW; wszystko z NX.
             */
            const bool region_obrazu =
                fiz < uklad->pa_koniec && uklad->pa_poczatek < fiz + ROZMIAR_STRONY_2M;

            if (!region_obrazu &&
                CzyZakresWMapowaniuFizycznym(
                    fiz,
                    ROZMIAR_STRONY_2M)) {

                st_hhdm_pd[gigabajt][i] =
                    (fiz & MASKA_ADRESU_2M) |
                    flagi_hhdm_liscia |
                    PDE_PS;

                pd_ma_wpis = true;
                znaleziono_ram = true;
                continue;
            }

            bool pt_ma_wpis = false;

            for (uint64_t j = 0;
                 j < 512;
                 ++j) {

                const uint64_t strona =
                    fiz +
                    j * ROZMIAR_STRONY_4K;

                if (!CzyZakresWMapowaniuFizycznym(
                        strona,
                        ROZMIAR_STRONY_4K)) {
                    continue;
                }

                if (uzyte_pt_hhdm >=
                    MAKS_CZESCIOWYCH_PT_HHDM) {
                    return {Etap::POJEMNOSC_PT_HHDM, static_cast<uint32_t>(uzyte_pt_hhdm), strona};
                }

                st_hhdm_pt[uzyte_pt_hhdm][j] =
                    (strona & MASKA_ADRESU_4K) |
                    ObrazJadra::flagi_hhdm_ramki(*uklad, strona, nx_aktywny ? PTE_NX : 0ULL);

                pt_ma_wpis = true;
                znaleziono_ram = true;
            }

            if (pt_ma_wpis) {
                const uint64_t pa_pt = pa_tabeli_statycznej(st_hhdm_pt[uzyte_pt_hhdm]);
                if (pa_pt == 0) {
                    return {Etap::PA_TABELI_STATYCZNEJ, 2, fiz};
                }
                st_hhdm_pd[gigabajt][i] =
                    (pa_pt &
                     MASKA_ADRESU_4K) |
                    PTE_PRESENT |
                    PTE_WRITE;

                ++uzyte_pt_hhdm;
                pd_ma_wpis = true;
            }
        }

        if (pd_ma_wpis) {
            const uint64_t pa_pd = pa_tabeli_statycznej(st_hhdm_pd[gigabajt]);
            if (pa_pd == 0) {
                return {Etap::PA_TABELI_STATYCZNEJ, 3, gigabajt};
            }
            st_hhdm_pdp[gigabajt] =
                (pa_pd &
                 MASKA_ADRESU_4K) |
                PTE_PRESENT |
                PTE_WRITE;
        }
    }

    if (!znaleziono_ram) {
        return {Etap::BRAK_RAM_HHDM, 0, 0};
    }

    const uint64_t pa_hhdm_pdp = pa_tabeli_statycznej(st_hhdm_pdp);

    if (pa_hhdm_pdp == 0) {
        return {Etap::PA_TABELI_STATYCZNEJ, 4, 0};
    }

    st_pml4[256] =
        (pa_hhdm_pdp &
         MASKA_ADRESU_4K) |
        PTE_PRESENT |
        PTE_WRITE;

    return {Etap::OK, 0, 0};
}

} // namespace

/* =========================================================================
 * PUBLICZNY STAN NX
 * ========================================================================= */

/*
 * Warstwy, ktore publikuja strony Ring 3 (sterta BWS, SHM, loader), musza
 * wiedziec, czy sprzet obsluguje bit NX. Bez tego nie da sie uczciwie
 * zdecydowac, czy strona danych ma byc niewykonywalna.
 */
extern "C" bool vmm_nx_aktywny() {
    return nx_aktywny;
}

extern "C" bool vmm_smep_aktywny() {
    return smep_aktywny;
}

extern "C" bool vmm_smap_aktywny() {
    return smap_aktywny;
}

extern "C" int& vmm_okno_uzytkownika_glebokosc() {
    /*
     * Licznik zagniezdzen okien SMAP. Jednordzeniowe jadro nie jest
     * wywlaszczane w trakcie obslugi BWS, wiec zwykly int wystarcza.
     */
    static int glebokosc = 0;
    return glebokosc;
}

/* =========================================================================
 * PUBLICZNY WSKAZNIK DLA ZGODNOSCI ZE STARYM KODEM
 * ========================================================================= */

/*
 * Nie nalezy traktowac tej zmiennej jako jedynego zrodla prawdy.
 * Scheduler moze przelaczyc CR3 w asemblerze. Publiczne funkcje VMM
 * odczytuja aktualny CR3 bezposrednio z procesora.
 */
uint64_t* globalne_pml4 = nullptr;

/* =========================================================================
 * MAPOWANIE
 * ========================================================================= */

bool ZmapujStroneSprawdzona(
    void* adres_wirtualny,
    void* adres_fizyczny,
    uint32_t flagi
) {
    BlokadaVMM blokada;

    if (!vmm_zainicjalizowany) {
        return false;
    }

    uint64_t* aktualne =
        pml4_z_cr3();

    if (!aktualne) {
        return false;
    }

    globalne_pml4 =
        aktualne;

    return mapuj_jadro_z_routingiem(
        aktualne,
        reinterpret_cast<uint64_t>(
            adres_wirtualny),
        reinterpret_cast<uint64_t>(
            adres_fizyczny),
        flagi
    );
}

extern "C" void SerialLog(const char*);
void ZmapujStrone(void* va,void* pa,uint32_t flags) {
    (void)ZmapujStroneSprawdzona(va,pa,flags);
}

bool ZmapujStrone64Sprawdzona(
    void* adres_wirtualny,
    void* adres_fizyczny,
    uint64_t flagi
) {
    BlokadaVMM blokada;

    if (!vmm_zainicjalizowany) {
        return false;
    }

    uint64_t* aktualne =
        pml4_z_cr3();

    if (!aktualne) {
        return false;
    }

    globalne_pml4 =
        aktualne;

    return mapuj_jadro_z_routingiem(
        aktualne,
        reinterpret_cast<uint64_t>(
            adres_wirtualny),
        reinterpret_cast<uint64_t>(
            adres_fizyczny),
        flagi
    );
}

static bool vmm_mapuj_nowa_strone_procesu_wewnetrznie(
    uint64_t* pml4,
    void* va,
    void* pa,
    bool zapis,
    bool wykonuj
) {
    const uint64_t adres = reinterpret_cast<uint64_t>(va);
    if (!vmm_zainicjalizowany || !nx_aktywny || (zapis && wykonuj) || !pml4 || !pa || adres < RING3_BASE ||
        !adres_user_kanoniczny(adres) || (adres & 4095U) ||
        (reinterpret_cast<uint64_t>(pa) & 4095U)) return false;
    const auto obecne = sprawdz_mapowanie(pml4, adres);
    /* Powyzej identity-mapy 4 GiB w przestrzeni procesu nie ma niczego, co wolno zastapic: obecna strona
     * jadra (okna zarezerwowane_va.h, klonowane z dolnej polowy) NIE moze zostac nadpisana strona
     * uzytkownika (jadro pisaloby/czytalo wtedy pamiec procesu). Identity-mapa < 4 GiB nadal jest dzielona. */
    if (!VmmZakres::wolno_mapowac_strone_uzytkownika(obecne.obecna, obecne.user, adres)) return false;

    uint64_t flagi = VMM_FLAGA_OBECNA | VMM_FLAGA_USER;
    if (zapis) flagi |= VMM_FLAGA_ZAPIS;

    /*
     * Strona Ring 3 jest wykonywalna tylko wtedy, gdy wywolujacy jawnie
     * o to poprosil (segment kodu). Wszystkie pozostale mapowania uzyskuja
     * NX, o ile sprzet obsluguje bit 63 - inaczej W^X bylby pozorny.
     */
    if (!wykonuj && nx_aktywny) {
        flagi |= VMM_FLAGA_NX;
    }

    return mapuj_strone_wewnetrznie(pml4, adres,
        reinterpret_cast<uint64_t>(pa), flagi);
}

/* Czy w BAZOWEJ przestrzeni jadra (zrodlo klonow procesow) zakres [start,koniec) jest calkowicie niezmapowany?
 * ASLR loadera losuje ponownie, gdy nie - niezaleznie od recznej listy zarezerwowane_va.h. */
extern "C" bool VmmZakresWolnyWBazie(uint64_t start, uint64_t koniec) {
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany || !bazowe_pml4_jadra) return false;
    return VmmZakres::zakres_wolny(bazowe_pml4_jadra, start, koniec,
        [](uint64_t wpis) -> const uint64_t* {
            if (!tabela_fizyczna_bezposrednio_dostepna(wpis & MASKA_ADRESU_4K)) return nullptr;
            return static_cast<const uint64_t*>(FizycznyZakresDoWirtualnego(wpis & MASKA_ADRESU_4K, ROZMIAR_STRONY_4K));
        });
}

extern "C" bool VmmNxGotowy() { return nx_aktywny; }
extern "C" bool VmmMapujStroneBurV2WPrzestrzeni(void* root, void* va, void* pa, uint64_t flags) {
    BlokadaVMM blokada;
    if (flags & ~(PTE_WRITE | PTE_NX)) return false;
    return vmm_mapuj_nowa_strone_procesu_wewnetrznie(
        static_cast<uint64_t*>(root), va, pa,
        (flags & PTE_WRITE) != 0, (flags & PTE_NX) == 0);
}
extern "C" bool VmmMapujStroneBurV2(void* va, void* pa, uint64_t flags) {
    return VmmMapujStroneBurV2WPrzestrzeni(pml4_z_cr3(), va, pa, flags);
}

extern "C" bool VmmMapujNowaStroneProcesu(
    void* va,
    void* pa,
    bool zapis,
    bool wykonuj
) {
    BlokadaVMM blokada;
    return vmm_mapuj_nowa_strone_procesu_wewnetrznie(
        pml4_z_cr3(), va, pa, zapis, wykonuj);
}

extern "C" bool VmmMapujNowaStroneWPrzestrzeniProcesu(
    void* pml4,
    void* va,
    void* pa,
    bool zapis,
    bool wykonuj
) {
    BlokadaVMM blokada;
    return vmm_mapuj_nowa_strone_procesu_wewnetrznie(
        static_cast<uint64_t*>(pml4), va, pa, zapis, wykonuj);
}

/*
 * Zdejmuje PRYWATNY lisc USER 4 KiB z aktywnej przestrzeni i zwraca jego PA.
 * Lisc wspoldzielony (PTE_SHARED) jest celowo odmawiany: jego wlascicielem
 * jest obiekt SHM, a nie biezacy proces, a zwolnienie ramki do PMM
 * podwojnie zwolniloby te sama ramke.
 */
static void* odmapuj_prywatna_wewnetrznie(
    uint64_t* pml4,
    uint64_t adres_wirtualny
) {
    if (!pml4 || !adres_strony_poprawny(adres_wirtualny) ||
        !adres_user_kanoniczny(adres_wirtualny) ||
        adres_wirtualny < ROZMIAR_STRONY_4K) return nullptr;

    const uint64_t e4 = pml4[indeks_pml4(adres_wirtualny)];
    if ((e4 & (PTE_PRESENT | PTE_USER)) != (PTE_PRESENT | PTE_USER))
        return nullptr;
    uint64_t* pdp = tabela_z_wpisu(e4);
    if (!pdp) return nullptr;
    const uint64_t e3 = pdp[indeks_pdp(adres_wirtualny)];
    if ((e3 & (PTE_PRESENT | PTE_USER)) != (PTE_PRESENT | PTE_USER) ||
        (e3 & PDE_PS) != 0) return nullptr;
    uint64_t* pd = tabela_z_wpisu(e3);
    if (!pd) return nullptr;
    const uint64_t e2 = pd[indeks_pd(adres_wirtualny)];
    if ((e2 & (PTE_PRESENT | PTE_USER)) != (PTE_PRESENT | PTE_USER) ||
        (e2 & PDE_PS) != 0) return nullptr;
    uint64_t* pt = tabela_z_wpisu(e2);
    if (!pt) return nullptr;
    uint64_t& e1 = pt[indeks_pt(adres_wirtualny)];
    if ((e1 & (PTE_PRESENT | PTE_USER)) != (PTE_PRESENT | PTE_USER) ||
        (e1 & PTE_SHARED) != 0) return nullptr;

    void* pa = reinterpret_cast<void*>(e1 & MASKA_ADRESU_4K);
    if (pa == nullptr) return nullptr;
    e1 = 0;
    uniewaznij_tlb(adres_wirtualny);
    return pa;
}

/*
 * Zmienia RW/NX dla calego, juz zmapowanego zakresu USER w aktywnej
 * przestrzeni. Preflight czyni operacje niepodzielna: jeden zly PTE nie
 * zostawia polowy mprotect zmienionej. PROT_NONE nie jest reprezentowalny
 * para RW/NX, wiec ten interfejs go nie obsluguje.
 */
static bool zmien_ochrone_zakresu_wewnetrznie(
    uint64_t* pml4,
    uint64_t adres,
    size_t rozmiar,
    bool zapis,
    bool wykonuj
) {
    if (!pml4 || !nx_aktywny || (zapis && wykonuj) ||
        !adres_strony_poprawny(adres) || rozmiar == 0 ||
        (rozmiar & (ROZMIAR_STRONY_4K - 1ULL)) != 0 ||
        !adres_user_kanoniczny(adres) ||
        adres > UINT64_MAX - (static_cast<uint64_t>(rozmiar) - 1ULL)) {
        return false;
    }

    const uint64_t koniec = adres + static_cast<uint64_t>(rozmiar) - 1ULL;
    if (!adres_user_kanoniczny(koniec)) return false;
    const uint64_t ostatnia = koniec & ~(ROZMIAR_STRONY_4K - 1ULL);

    for (uint64_t va = adres;; va += ROZMIAR_STRONY_4K) {
        const WynikWalkera wpis = sprawdz_mapowanie(pml4, va);
        if (!wpis.obecna || !wpis.user || wpis.duza ||
            (wpis.wpis & PTE_SHARED) != 0) {
            return false;
        }
        if (va == ostatnia) break;
    }

    for (uint64_t va = adres;; va += ROZMIAR_STRONY_4K) {
        uint64_t* pdp = tabela_z_wpisu(pml4[indeks_pml4(va)]);
        uint64_t* pd = pdp ? tabela_z_wpisu(pdp[indeks_pdp(va)]) : nullptr;
        uint64_t* pt = pd ? tabela_z_wpisu(pd[indeks_pd(va)]) : nullptr;
        if (!pt) return false; /* preflight powinien wykluczyc ten przypadek */
        uint64_t& pte = pt[indeks_pt(va)];
        pte = (pte & ~(PTE_WRITE | PTE_NX)) |
              (zapis ? PTE_WRITE : 0) |
              (wykonuj ? 0 : PTE_NX);
        uniewaznij_tlb(va);
        if (va == ostatnia) break;
    }
    return true;
}

extern "C" void* VmmOdmapujStroneProcesu(
    void* adres_wirtualny
) {
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany) return nullptr;
    uint64_t* aktualne = pml4_z_cr3();
    return aktualne ? odmapuj_prywatna_wewnetrznie(
        aktualne, reinterpret_cast<uint64_t>(adres_wirtualny)) : nullptr;
}

extern "C" bool VmmCzyPrywatnaStronaProcesu(
    void* adres_wirtualny
) {
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany) return false;
    uint64_t* aktualne = pml4_z_cr3();
    if (!aktualne) return false;
    const WynikWalkera wynik = sprawdz_mapowanie(
        aktualne, reinterpret_cast<uint64_t>(adres_wirtualny));
    return wynik.obecna && wynik.user && !wynik.duza &&
           (wynik.wpis & PTE_SHARED) == 0;
}

extern "C" bool VmmZmienOchronaZakresuProcesu(
    void* adres_wirtualny,
    size_t rozmiar,
    bool zapis,
    bool wykonuj
) {
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany) return false;
    uint64_t* aktualne = pml4_z_cr3();
    return aktualne && zmien_ochrone_zakresu_wewnetrznie(
        aktualne, reinterpret_cast<uint64_t>(adres_wirtualny),
        rozmiar, zapis, wykonuj);
}

/*
 * Tlumaczy VA -> PA w PODANEJ przestrzeni, bez jej aktywacji (bez CR3, bez
 * adresu wirtualnego Ramki). Loader potrzebuje tego dla obrazu ELF: zapisuje
 * stos, auxv i relokacje do przestrzeni, ktora jeszcze nie jest biezaca, a
 * pozniejsza proba odczytu z CR3 procesu musialaby byc robiona z blokada
 * wrecz przeciwna kolejkosci VMM -> PMM.
 *
 * Przyjmuje wylacznie prywatny lisc 4 KiB Z prawem zapisu (PRESENT|USER|WRITE,
 * bez PDE_PS, bez PTE_SHARED). Warunek zapisywalnosci nie jest formalnoscia:
 * zapis idzie przez alias nadzorcy, wiec bez niego da sie nadpisac
 * zapieczetowany kod aplikacji przez jego wlasna, tylko-odczytowa strone.
 * Pozostale warunki sa te same co przy odmapowywaniu, wiec ramka zwrocona
 * pozniej przez VmmOdmapujStroneProcesu jest ta sama i ma jednego wlasciciela.
 */
extern "C" bool VmmTlumaczPrywatnaStroneWPrzestrzeni(
    void* pml4_wskaznik,
    uint64_t adres_wirtualny,
    uint64_t* adres_fizyczny
) {
    if (!adres_fizyczny) return false;
    *adres_fizyczny = 0;
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany) return false;
    uint64_t* pml4 = static_cast<uint64_t*>(pml4_wskaznik);
    /*
     * Adres NIE musi byc rowny granicy strony: przeznaczeniem tego interfejsu
     * jest zapis bajtowy (wektory startowe na stosie, auxv, relokacje ELF),
     * a wiec cel lezy wewnatrz strony. Wymaganie adres_strony_poprawny
     * odrzucaloby kazdy nie-wyrownany zapis, totez sprawdzamy tylko kanonicznosc
     * i przynaleznosc do polowy usera; offset wewnatrz strony dolaczamy na koncu.
     */
    if (!pml4 || !adres_kanoniczny(adres_wirtualny) ||
        !adres_user_kanoniczny(adres_wirtualny) ||
        adres_wirtualny < ROZMIAR_STRONY_4K) {
        return false;
    }

    const uint64_t e4 = pml4[indeks_pml4(adres_wirtualny)];
    if ((e4 & (PTE_PRESENT | PTE_USER)) != (PTE_PRESENT | PTE_USER))
        return false;
    uint64_t* pdp = tabela_z_wpisu(e4);
    if (!pdp) return false;
    const uint64_t e3 = pdp[indeks_pdp(adres_wirtualny)];
    if ((e3 & (PTE_PRESENT | PTE_USER)) != (PTE_PRESENT | PTE_USER) ||
        (e3 & PDE_PS) != 0) return false;
    uint64_t* pd = tabela_z_wpisu(e3);
    if (!pd) return false;
    const uint64_t e2 = pd[indeks_pd(adres_wirtualny)];
    if ((e2 & (PTE_PRESENT | PTE_USER)) != (PTE_PRESENT | PTE_USER) ||
        (e2 & PDE_PS) != 0) return false;
    uint64_t* pt = tabela_z_wpisu(e2);
    if (!pt) return false;
    const uint64_t e1 = pt[indeks_pt(adres_wirtualny)];
    if ((e1 & (PTE_PRESENT | PTE_USER | PTE_WRITE)) !=
            (PTE_PRESENT | PTE_USER | PTE_WRITE) ||
        (e1 & PTE_SHARED) != 0) return false;

    const uint64_t podstawa = e1 & MASKA_ADRESU_4K;
    if (podstawa == 0) return false;
    *adres_fizyczny = podstawa | (adres_wirtualny & (ROZMIAR_STRONY_4K - 1ULL));
    return true;
}

extern "C" bool VmmMapujNowaStroneJadra(void* va, void* pa) {
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany || !va || !pa ||
        (reinterpret_cast<uint64_t>(va) & 4095U) ||
        (reinterpret_cast<uint64_t>(pa) & 4095U)) return false;
    uint64_t* pml4 = pml4_z_cr3();
    if (!pml4 || sprawdz_mapowanie(pml4, reinterpret_cast<uint64_t>(va)).obecna) return false;
    return mapuj_jadro_z_routingiem(pml4, reinterpret_cast<uint64_t>(va),
        reinterpret_cast<uint64_t>(pa), VMM_FLAGA_OBECNA | VMM_FLAGA_ZAPIS);
}

/* =========================================================================
 * FAZA 4C-S2: PUBLICZNE API RAMEK KODU APLIKACJI (loader BUR v1/v2)
 * ========================================================================= */

/*
 * Ramka do wypelnienia kodem aplikacji (stan INICJALIZACJA: zapis tylko przez aliasy nadzorcy RW+NX, zadnego mapowania
 * wykonywalnego). Najpierw wolne ramki aktywnych regionow strefy (bez nowych rozbic), potem dowolna ramka PMM z
 * aktywacja jej regionu (limit RamkiKodu::MAKS_REGIONOW). nullptr = brak pamieci / strefa pelna (fail-closed).
 */
extern "C" void* VmmZaalokujRamkeKodu() {
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany || !nx_aktywny || !bazowe_pml4_jadra) return nullptr;
    RamkiKodu::Metadane& m = g_ramki_kodu;
    void* ramka = nullptr;
    for (uint32_t k = 0; k < m.liczba_regionow && !ramka; ++k) {
        const uint32_t slot = (m.podpowiedz + k) % m.liczba_regionow;
        ramka = ZaalokujRamkeWZakresie(m.pa_regionu[slot], m.pa_regionu[slot] + RamkiKodu::REGION);
        if (ramka) m.podpowiedz = slot;
    }
    if (!ramka) {
        ramka = ZaalokujRamke();
        if (!ramka) return nullptr;
        const uint64_t pa = reinterpret_cast<uint64_t>(ramka);
        if (!RamkiKodu::region_aktywny(m, pa)) {
            OpsRamekKodu o;
            const RamkiKodu::Wynik w = RamkiKodu::aktywuj_region(o, m, pa);
            if (w != RamkiKodu::Wynik::OK) {
                ZwolnijRamke(ramka);
                log_ramek_kodu("aktywacja regionu odrzucona pa=", pa & ~(RamkiKodu::REGION - 1ULL), " wynik=",
                               static_cast<uint64_t>(w));
                return nullptr;
            }
            log_ramek_kodu("region strefy aktywowany pa=", pa & ~(RamkiKodu::REGION - 1ULL), " regiony=",
                           m.liczba_regionow);
        }
    }
    const uint64_t pa = reinterpret_cast<uint64_t>(ramka);
    const ObrazJadra::Uklad* uklad = ObrazJadraAktywny();
    if (!uklad || !ObrazJadra::ramka_dopuszcza_zapis(*uklad, pa)) {   // PMM nigdy nie wydaje ramek obrazu - bezpiecznik
        ZwolnijRamke(ramka);
        return nullptr;
    }
    if (RamkiKodu::rozpocznij_inicjalizacje(m, pa) != RamkiKodu::Wynik::OK) {
        /* Wolna ramka z nieczystymi metadanymi = niespojnosc: ramka zostaje zatrzymana (nie wraca do puli). */
        log_ramek_kodu("NIESPOJNE metadane wolnej ramki pa=", pa);
        return nullptr;
    }
    return ramka;
}

/* Transakcja pieczetowania (ramki_kodu.h: pieczetuj). false = ramka pozostaje w INICJALIZACJA (bez X nigdzie). */
extern "C" bool VmmZapieczetujRamkeKodu(void* ramka) {
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany) return false;
    OpsRamekKodu o;
    const RamkiKodu::Wynik w = RamkiKodu::pieczetuj(o, g_ramki_kodu, reinterpret_cast<uint64_t>(ramka));
    if (w != RamkiKodu::Wynik::OK) {
        log_ramek_kodu("pieczetowanie odrzucone pa=", reinterpret_cast<uint64_t>(ramka), " wynik=",
                       static_cast<uint64_t>(w));
        return false;
    }
    return true;
}

/*
 * Zwolnienie ramki kodu, ktora NIE ma juz mapowan wykonywalnych (sciezki bledow loadera): INICJALIZACJA -> ZWYKLA ->
 * PMM; ZAPIECZETOWANA z licznikiem 0 -> odpieczetowanie -> PMM. Licznik > 0 albo inny stan = odmowa (false) i ramka
 * NIE trafia do PMM.
 */
extern "C" bool VmmZwolnijRamkeKodu(void* ramka) {
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany) return false;
    const uint64_t pa = reinterpret_cast<uint64_t>(ramka);
    const RamkiKodu::Stan st = RamkiKodu::stan(g_ramki_kodu, pa);
    if (st == RamkiKodu::Stan::INICJALIZACJA) {
        if (RamkiKodu::porzuc_inicjalizacje(g_ramki_kodu, pa) != RamkiKodu::Wynik::OK) return false;
    } else if (st == RamkiKodu::Stan::ZAPIECZETOWANA) {
        OpsRamekKodu o;
        const RamkiKodu::Wynik w = RamkiKodu::odpieczetuj(o, g_ramki_kodu, pa);
        if (w != RamkiKodu::Wynik::OK) {
            log_ramek_kodu("odpieczetowanie odrzucone pa=", pa, " wynik=", static_cast<uint64_t>(w));
            return false;
        }
    } else {
        return false;
    }
    /* BOOT-SAFE (H4): sukces wylacznie, gdy PMM rzeczywiscie przyjal (wyzerowal) ramke - bez falszywego sukcesu.
     * R-A1: ramka nieprzyjeta przechodzi do kwarantanny strefy kodu (metadane zachowane), a nie zostaje ZWYKLA bez
     * wlasciciela. */
    return zwolnij_odpieczetowana_ramke_kodu(pa);
}

/* Diagnostyka: stan (bity 0..2) i licznik odwolan (bity 3..7) ramki; 0 = ZWYKLA albo spoza strefy. */
extern "C" uint8_t VmmDiagStanRamkiKodu(void* ramka) {
    BlokadaVMM blokada;
    const uint8_t* b = RamkiKodu::wpis(g_ramki_kodu, reinterpret_cast<uint64_t>(ramka));
    return b ? *b : 0;
}

/* Diagnostyka: [0] regiony strefy, [1] zapieczetowane teraz, [2] pieczecie, [3] odpieczetowania, [4] porazki
 * pieczetowania, [5] kwarantanna, [6] odmowy mapowan, [7] odmowy PMM, [8] tablice przydzielone, [9] tablice zwolnione. */
extern "C" void VmmDiagStatystykiRamekKodu(uint64_t wynik[10]) {
    BlokadaVMM blokada;
    const RamkiKodu::Statystyki& st = g_ramki_kodu.st;
    wynik[0] = g_ramki_kodu.liczba_regionow;
    wynik[1] = st.zapieczetowane_teraz;
    wynik[2] = st.pieczecie;
    wynik[3] = st.odpieczetowania;
    wynik[4] = st.porazki_pieczetowania;
    wynik[5] = st.kwarantanna;
    wynik[6] = st.odmowy_mapowan;
    wynik[7] = pmm_odmowy_straznika_zwalniania();
    wynik[8] = g_tablice_przydzielone;
    wynik[9] = g_tablice_zwolnione;
}

/* Odmapowanie strony jadra z dolnej polowy WE WSZYSTKICH przestrzeniach (liscie 4K, nie-uzytkownika). Zwraca PA z
 * przestrzeni bazowej (ramke zwalnia wlasciciel mapowania) albo nullptr (brak/konflikt/huge-page). */
extern "C" void* VmmOdmapujStroneJadraGlobalnie(void* va_) {
    const uint64_t va = reinterpret_cast<uint64_t>(va_);
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany || !bazowe_pml4_jadra || !adres_strony_poprawny(va) ||
        va >= VmmZakres::KONIEC_DOLNEJ_POLOWY || va_w_oknie_obrazu(va)) return nullptr;
    if (!(va < VmmZakres::LIMIT_IDENTITY_MAPY || ZarezerwowaneVA::koliduje_z_jadrem(va, va + ROZMIAR_STRONY_4K))) return nullptr;
    OpsVmm o;
    uint64_t stary = 0;
    if (VmmSynchronizacja::odmapuj_globalnie(o, va, &stary) != VmmSynchronizacja::Wynik::OK || !(stary & PTE_PRESENT)) return nullptr;
    return reinterpret_cast<void*>(stary & MASKA_ADRESU_4K);
}

/* Diagnostyka/testy natywne: surowy wpis liscia 4K w wybranej przestrzeni (0 = brak/huge). */
extern "C" uint64_t VmmDiagWpisLiscia(void* pml4, uint64_t va) {
    BlokadaVMM blokada;
    uint64_t* p = wskaznik_liscia_4k(static_cast<uint64_t*>(pml4), va, nullptr);
    return p ? *p : 0;
}
extern "C" void* VmmDiagBazowePml4() { return bazowe_pml4_jadra; }
extern "C" uint64_t VmmDiagWpisPml4(void* pml4, unsigned idx) { return (pml4 && idx < 512) ? static_cast<uint64_t*>(pml4)[idx] : 0; }
extern "C" uint64_t VmmDiagLiczbaPrzestrzeni() { return g_rejestr_przestrzeni.liczba; }

/*
 * 6-S.5a-IST: odczyt (bez modyfikacji) efektywnego mapowania `va` w korzeniu `pml4`: surowe wpisy kazdego poziomu,
 * P, U = AND, W = AND, NX = OR. Zwraca false tylko przy blednych argumentach; brak mapowania = obecna=false.
 */
extern "C" bool VmmDiagEfektywneMapowanie(void* pml4_, uint64_t va, VmmEfektywneMapowanie* out) {
    if (!pml4_ || !out) return false;
    *out = {};
    if (!adres_kanoniczny(va)) return false;
    BlokadaVMM blokada;
    uint64_t* tab = static_cast<uint64_t*>(pml4_);
    const unsigned idx[4] = {unsigned(indeks_pml4(va)), unsigned(indeks_pdp(va)), unsigned(indeks_pd(va)), unsigned(indeks_pt(va))};
    bool user = true, zapis = true, nx = false;
    for (unsigned poziom = 0; poziom < 4; ++poziom) {
        if (!tab) return false;
        const uint64_t e = tab[idx[poziom]];
        out->wpisy[poziom] = e;
        out->poziomy = poziom + 1;
        if (!(e & PTE_PRESENT)) return true;
        user = user && (e & PTE_USER);
        zapis = zapis && (e & PTE_WRITE);
        nx = nx || (e & PTE_NX);
        if (poziom == 3 || (poziom > 0 && (e & PDE_PS))) {
            out->obecna = true;
            out->user = user;
            out->zapis = zapis;
            out->nx = nx;
            out->duza = poziom != 3;
            out->pa = e & MASKA_ADRESU_4K;
            return true;
        }
        tab = tabela_z_wpisu(e);
    }
    return true;
}

/* 6-S.5a-IST: korzenie przestrzeni ([0] = baza, potem zywe klony). */
extern "C" size_t VmmDiagKorzenie(void** out, size_t pojemnosc) {
    if (!out || pojemnosc == 0) return 0;
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany || !bazowe_pml4_jadra) return 0;
    uint64_t* cele[1 + VMM_MAKS_PRZESTRZENI];
    const size_t n = g_rejestr_przestrzeni.cele(bazowe_pml4_jadra, cele, sizeof(cele) / sizeof(cele[0]));
    size_t k = 0;
    for (; k < n && k < pojemnosc; ++k) out[k] = cele[k];
    return k;
}

extern "C" bool VmmMapujStroneWspoldzielona(
    void* adres_wirtualny,
    void* adres_fizyczny,
    bool zapis
) {
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany) return false;
    uint64_t* aktualne = pml4_z_cr3();
    if (!aktualne) return false;
    const uint64_t va = reinterpret_cast<uint64_t>(adres_wirtualny);
    const uint64_t pa = reinterpret_cast<uint64_t>(adres_fizyczny);
    if (sprawdz_mapowanie(aktualne, va).obecna) return false;
    uint64_t flagi = VMM_FLAGA_OBECNA | VMM_FLAGA_USER |
                     VMM_FLAGA_WSPOLDZIELONA;
    if (zapis) flagi |= VMM_FLAGA_ZAPIS;
    /* Pamiec wspoldzielona jest danymi, nigdy kodem. */
    if (nx_aktywny) flagi |= VMM_FLAGA_NX;
    return mapuj_strone_wewnetrznie(aktualne, va, pa, flagi);
}

/* Faza 6-S.5a: shm_unmap i wycofanie shm_map korzystaja z tego samego prymitywu co sprzatanie procesu
 * (VmmOdmapowanieShm::odmapuj) - wspolna weryfikacja VA, flag i tozsamosci ramki; aktywna przestrzen => invlpg. */
struct OpsOdmapowaniaShm {
    uint64_t* tabela(uint64_t wpis) { return tabela_z_wpisu(wpis); }
    void uniewaznij(uint64_t va) { uniewaznij_tlb(va); }
};

extern "C" bool VmmOdmapujStroneWspoldzielona(
    void* adres_wirtualny,
    uint64_t oczekiwana_ramka
) {
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany) return false;
    uint64_t* aktualne = pml4_z_cr3();
    if (!aktualne) return false;
    OpsOdmapowaniaShm o;
    return VmmOdmapowanieShm::odmapuj(o, aktualne, reinterpret_cast<uint64_t>(adres_wirtualny), oczekiwana_ramka, true) ==
           VmmOdmapowanieShm::Wynik::Usuniety;
}

static_assert(VmmOdmapowanieShm::P == PTE_PRESENT && VmmOdmapowanieShm::U == PTE_USER &&
              VmmOdmapowanieShm::PS == PDE_PS && VmmOdmapowanieShm::SHARED == PTE_SHARED &&
              VmmOdmapowanieShm::ADRES == MASKA_ADRESU_4K,
              "vmm_odmapowanie_shm.h: bity PTE musza zgadzac sie z vmm.cpp");

static bool przestrzen_procesu_zarejestrowana(const uint64_t* pml4) {
    if (!pml4 || pml4 == bazowe_pml4_jadra) return false;
    for (uint64_t* p : g_rejestr_przestrzeni.wpisy) if (p == pml4) return true;
    return false;
}

/*
 * Faza 6-S.4 (F6): usuniecie liscia SHM w WSKAZANEJ zarejestrowanej przestrzeni procesu (nullptr = biezace CR3), takze
 * nieaktywnej - sprzatanie odroczone procesu zakonczonego z zewnatrz. Wynik: 1 = lisc usuniety, 0 = brak liscia,
 * -1 = blad (przestrzen niezarejestrowana / baza / niespojny wpis pod VA SHM / lisc innej ramki niz `oczekiwana_ramka`,
 * Faza 6-S.5a). Referencje SHM wolno zwolnic tylko dla 1/0.
 * Punkt linearyzacji: zapis 0 do liscia pod BlokadaVMM; dla przestrzeni aktywnej natychmiast invlpg.
 */
extern "C" int VmmOdmapujStroneWspoldzielonaWPrzestrzeni(void* pml4, void* adres_wirtualny, uint64_t oczekiwana_ramka) {
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany) return -1;
    uint64_t* aktualne = pml4_z_cr3();
    uint64_t* cel = pml4 ? static_cast<uint64_t*>(pml4) : aktualne;
    if (!przestrzen_procesu_zarejestrowana(cel)) return -1;
    OpsOdmapowaniaShm o;
    return static_cast<int>(VmmOdmapowanieShm::odmapuj(o, cel, reinterpret_cast<uint64_t>(adres_wirtualny), oczekiwana_ramka,
                                                       cel == aktualne));
}

/* =========================================================================
 * INICJALIZACJA
 * ========================================================================= */

/*
 * BOOT-SAFE (H1): rozwiazanie PA -> statyczna tablica stron .bss obrazu (walidacja przed przelaczeniem CR3 nie moze
 * czytac przez HHDM). Wylacznie tablice zbudowane przez przygotuj_mapowania_jadra; inny PA = nullptr (TABELA_NIEZNANA).
 */
static const uint64_t* statyczna_tabela_z_pa(uint64_t pa) {
    if (pa == 0) return nullptr;
    auto zgodna = [pa](const uint64_t* t) { return pa_tabeli_statycznej(t) == pa; };
    if (zgodna(st_pml4)) return st_pml4;
    if (zgodna(st_pdp)) return st_pdp;
    if (zgodna(st_hhdm_pdp)) return st_hhdm_pdp;
    if (zgodna(st_pt_pierwsze_2m)) return st_pt_pierwsze_2m;
    for (size_t i = 0; i < 4; ++i) {
        if (zgodna(st_pd[i])) return st_pd[i];
        if (zgodna(st_hhdm_pd[i])) return st_hhdm_pd[i];
    }
    for (size_t i = 0; i < MAKS_CZESCIOWYCH_PT_HHDM; ++i) if (zgodna(st_hhdm_pt[i])) return st_hhdm_pt[i];
    for (size_t i = 0; i < MAKS_PT_OKNA_OBRAZU; ++i) if (zgodna(st_pt_okna_obrazu[i])) return st_pt_okna_obrazu[i];
    return nullptr;
}

static inline void zapisz_cr3_fizyczny(uint64_t pa) {
    asm volatile("mov %0, %%cr3" : : "r"(pa) : "memory");
}

/*
 * Faza 6-S.5a-BOOT-SAFE (H1): fail-closed inicjalizacja VMM - kontrakt etapow i sekwencja w vmm_inicjalizacja.h
 * (VmmInicjalizacja::inicjalizuj, testowana na hoscie). Ponizej wylacznie operacje na sprzecie i stanie VMM.
 * Pierwszy niespelniony etap konczy funkcje BEZ publikacji (vmm_zainicjalizowany, HHDM w PMM, straznik zwalniania,
 * bazowe_pml4_jadra nieustawione); po zapisie CR3 porazka przywraca poprzedni CR3 (tablice rozruchu mapuja okno
 * obrazu, w ktorym wykonuje sie kod). Wywolujacy zatrzymuje start (kernel.cpp: zatrzymaj_start_pamieci).
 */
/*
 * BOOT-SAFE-R (R-B1), przypadek 3: KONTROLOWANA WALIDACJA ROZRUCHOWA HHDM. Jedyny dostep przez HHDM przed publikacja
 * (FizycznyZakresDoWirtualnego zwraca wtedy nullptr). Warunki: InicjalizujVMM w toku (VMM nieopublikowany, PMM nie
 * widzi publikacji HHDM), CR3 = wlasnie aktywowany bazowy PML4 o PA `pa_pml4` (tablice zwalidowane w etapie 5 wobec
 * rejestru PMM), strona wyrownana i w rejestrze HHDM. Funkcja jest statyczna, wywolywana wylacznie z
 * OpsInicjalizacjiVmm::hhdm_czytelny pod BlokadaVMM - po publikacji zawsze zwraca nullptr, wiec nie jest
 * obejsciem dla kodu wykonawczego. Odczyt (porownanie wpisow PML4), bez zapisu.
 */
static uint64_t* hhdm_walidacji_rozruchu(uint64_t pa_pml4) {
    if (vmm_zainicjalizowany || PmmDirectMapAktywny()) return nullptr;
    if ((odczytaj_cr3() & MASKA_ADRESU_4K) != pa_pml4) return nullptr;
    if (!tabela_fizyczna_bezposrednio_dostepna(pa_pml4)) return nullptr;
    return reinterpret_cast<uint64_t*>(BAZA_MAPOWANIA_FIZYCZNEGO + pa_pml4);
}

struct OpsInicjalizacjiVmm {
    uint64_t* pml4_hhdm = nullptr;

    bool juz_gotowy() const { return vmm_zainicjalizowany; }
    bool pmm_gotowy() const { return PmmGotowyDlaVmm(); }
    const ObrazJadra::Uklad* uklad() const { return ObrazJadraAktywny(); }
    void wlacz_ochrony() {
        wlacz_nx_jezeli_obslugiwane();
        wlacz_smep_smap_jezeli_obslugiwane();
    }
    VmmInicjalizacja::Wynik przygotuj() { return przygotuj_mapowania_jadra(); }
    /* R1A: PA bazowego PML4 pochodzi z okna obrazu (nie z VA .bss). */
    uint64_t pa_pml4() const { return pa_tabeli_statycznej(st_pml4); }
    VmmInicjalizacja::WynikWalidacji waliduj_hhdm() const {
        const ObrazJadra::Uklad* u = ObrazJadraAktywny();
        if (!u) return {VmmInicjalizacja::BladTablic::KORZEN, 0};
        return VmmInicjalizacja::waliduj_hhdm(
            st_pml4, statyczna_tabela_z_pa, PmmRejestrHhdm(),
            [u](uint64_t pa) { return ObrazJadra::ramka_dopuszcza_zapis(*u, pa); }, nx_aktywny ? PTE_NX : 0ULL);
    }
    VmmInicjalizacja::WynikWalidacji waliduj_okno() const {
        const ObrazJadra::Uklad* u = ObrazJadraAktywny();
        if (!u) return {VmmInicjalizacja::BladTablic::KORZEN, 0};
        return VmmInicjalizacja::waliduj_okno_obrazu(st_pml4, statyczna_tabela_z_pa, *u, nx_aktywny ? PTE_NX : 0ULL);
    }
    uint64_t czytaj_cr3() const { return odczytaj_cr3(); }
    void zapisz_cr3(uint64_t pa) { zapisz_cr3_fizyczny(pa); }
    /* Etap 7: bazowy PML4 przez alias HHDM (w juz aktywnym CR3) == przez okno obrazu. */
    bool hhdm_czytelny(uint64_t pa) {
        uint64_t* p = hhdm_walidacji_rozruchu(pa);
        if (!p) return false;
        const volatile uint64_t* v = p;
        if (v[0] != st_pml4[0] ||
            v[VmmInicjalizacja::INDEKS_PML4_HHDM] != st_pml4[VmmInicjalizacja::INDEKS_PML4_HHDM]) {
            return false;
        }
        pml4_hhdm = p;
        return true;
    }
    /* Bez CR0.WP zapis z Ring 0 omija read-only PTE (kod aplikacji bez PTE_WRITE, aliasy R/O ramek kodu). */
    void publikuj_wp() { wlacz_cr0_wp(); }
    /* Faza 4C-S2: PMM nie przyjmie z powrotem ramki kodu w stanie innym niz ZWYKLA. */
    void publikuj_straznika() { pmm_ustaw_straznika_zwalniania(straznik_zwalniania_ramek); }
    void publikuj_gotowosc(uint64_t) {
        bazowe_pml4_jadra = pml4_hhdm;
        globalne_pml4 = bazowe_pml4_jadra;
        vmm_zainicjalizowany = true;
    }
    /* R1B / BOOT-SAFE: od teraz PamiecFizycznaDoOdczytu moze uzywac HHDM, a PMM zerowac przez HHDM przy zwalnianiu. */
    void publikuj_hhdm_pmm() { PmmUstawDirectMapAktywny(); }
    void zglos_gotowosc(uint64_t pa) {
        /* Faza 4C-S2: identyfikacja przestrzeni jadra dla zewnetrznego audytu globalnego (PA korzenia). */
        char b[64] = "[VMM] przestrzen jadra baza-cr3=0x";   // 34 znaki + 16 cyfr
        for (int i = 0; i < 16; ++i) b[34 + i] = "0123456789ABCDEF"[(pa >> (60 - 4 * i)) & 0xF];
        b[50] = '\n';
        b[51] = 0;
        SerialLog(b);
    }
};

VmmInicjalizacja::Wynik InicjalizujVMM() {
    BlokadaVMM blokada;
    OpsInicjalizacjiVmm o;
    return VmmInicjalizacja::inicjalizuj(o, KERNEL_MAX_END_ALLOWED, MAKS_PT_OKNA_OBRAZU);
}

/* =========================================================================
 * AKTUALNE PML4
 * ========================================================================= */

extern "C" void* PobierzAktualnePML4() {
    uint64_t* aktualne =
        pml4_z_cr3();

    if (!aktualne) {
        return nullptr;
    }

    globalne_pml4 =
        aktualne;

    return aktualne;
}

/* =========================================================================
 * NOWA PRZESTRZEN PROCESU
 * ========================================================================= */

void* UtworzPrzestrzenAdresowaProcesu() {
    BlokadaVMM blokada(DiagOpoznieniaIrq::Site::VmmClone);

    if (!vmm_zainicjalizowany ||
        !bazowe_pml4_jadra) {
        return nullptr;
    }

    /*
     * Zawsze klonujemy bazowa przestrzen JADRA, a nie aktualne CR3.
     * Gdy proces tworzy kolejny proces przez syscall, jego prywatne mapowania
     * Ring 3 nie moga przeciec do nowego programu.
     */
#if BURSZTYN_DIAG_LATE_KMAP
    g_diag_proces_utworzony = true;
#endif
    uint64_t* nowe_pml4 =
        sklonuj_hierarchie(
            bazowe_pml4_jadra,
            4
        );

    /* Klon + rejestracja sa atomowe wzgledem pozniejszych mapowan jadra (obie czynnosci pod BlokadaVMM): kazde
     * mapowanie albo trafia do klonu przy klonowaniu, albo jest do niego rozgloszone po rejestracji. */
    if (nowe_pml4 && !g_rejestr_przestrzeni.dodaj(nowe_pml4)) {
        /* R-A1: klon nigdy nieopublikowany (same tablice, bez lisci U). Tablica zatrzymana przez PMM nie ma tu miejsca
         * w rejestrze (pelny) - wynik widoczny w PmmStatystykiZwalniania; udokumentowane ograniczenie BOOT-SAFE-R. */
        (void)zniszcz_hierarchie_procesu(nowe_pml4, 4, nullptr);
        return nullptr;
    }
    if (nowe_pml4) {
        /* Faza 4C-S: identyfikacja przestrzeni dla zewnetrznego audytu tablic (PA korzenia; bez danych procesu). */
        const uint64_t pa = fizyczny_adres_tabeli(nowe_pml4);
        char b[80] = "[VMM] przestrzen procesu CR3=0x";
        for (int i = 0; i < 16; ++i) b[31 + i] = "0123456789ABCDEF"[(pa >> (60 - 4 * i)) & 0xF];
        /* Faza 4C-D: liczba wolnych ramek PMM w chwili tworzenia - trend w testach cyklu zycia (wycieki).
         * Faza 4C-S2: osobno ramki tablic stron (zywe) oraz stan strefy kodu. */
        const char* sufiksy[5] = {" wolne_ramki=", " tablice=", " zapieczetowane=", " regiony_kodu=", " kwarantanna="};
        const uint64_t wartosci[5] = {pmm_pobierz_wolne_ramki(), g_tablice_przydzielone - g_tablice_zwolnione,
                                      g_ramki_kodu.st.zapieczetowane_teraz, g_ramki_kodu.liczba_regionow,
                                      g_ramki_kodu.st.kwarantanna};
        char b2[200];
        size_t n = 0;
        for (size_t i = 0; i < 47; ++i) b2[n++] = b[i];
        for (size_t s2 = 0; s2 < 5; ++s2) {
            for (size_t i = 0; sufiksy[s2][i] && n + 1 < sizeof b2; ++i) b2[n++] = sufiksy[s2][i];
            char cyfry[20];
            size_t k = 0;
            uint64_t w = wartosci[s2];
            do { cyfry[k++] = char('0' + w % 10); w /= 10; } while (w && k < sizeof cyfry);
            while (k && n + 2 < sizeof b2) b2[n++] = cyfry[--k];
        }
        b2[n++] = '\n';
        b2[n] = 0;
        SerialLog(b2);
    }

    return nowe_pml4;
}

/* =========================================================================
 * ZMIANA PRZESTRZENI ADRESOWEJ
 * ========================================================================= */

void UstawPrzestrzenAdresowa(
    void* pml4
) {
    if (!pml4) {
        return;
    }

    uint64_t adres = 0;

    if (!WirtualnyDoFizycznego(
            pml4,
            &adres)) {
        return;
    }

    if (!tabela_fizyczna_bezposrednio_dostepna(
            adres)) {
        return;
    }

    BlokadaVMM blokada;

    if (!vmm_zainicjalizowany) {
        return;
    }

    globalne_pml4 =
        static_cast<uint64_t*>(
            pml4
        );

    zapisz_cr3(
        globalne_pml4
    );
}

/* =========================================================================
 * NISZCZENIE PRYWATNEJ PRZESTRZENI PROCESU
 * ========================================================================= */

/*
 * Faza 6-S.4: zniszczenie z jawnym wynikiem (sprzatanie odroczone nie moze uznac przestrzeni za zniszczona, gdy VMM
 * odmowil). 0 = zniszczona (wyrejestrowana, tablice i ramki prywatne zwolnione), 1 = przestrzen aktywna w CR3 (ponow
 * pozniej), 2 = niepoprawna (baza, niezarejestrowana, korzen poza Direct-Map) - nic nie zmieniono, 3 = VMM niegotowy,
 * 4 = ZATRZYMANA (BOOT-SAFE-R, R-A1): czesc ramek nieprzyjeta przez PMM - zwolnione poddrzewa odpiete, reszta
 * hierarchii z metadanymi zachowana i ponownie zarejestrowana; przestrzen NIE jest zniszczona.
 * Kolejnosc: wyrejestrowanie (pozniejsze mapowania jadra nie dotkna tablic) -> zerowanie lisci i zwolnienie ramek
 * (zniszcz_hierarchie_procesu: lisc przed ramka) -> zwolnienie tablic. Przestrzen nieaktywna i bez PCID: brak wpisow TLB.
 */
extern "C" int VmmZniszczPrzestrzenProcesuSprawdzona(void* pml4) {
    if (!pml4) return 2;
    uint64_t* do_zniszczenia = static_cast<uint64_t*>(pml4);
    BlokadaVMM blokada;
    if (!vmm_zainicjalizowany || !bazowe_pml4_jadra) return 3;
    if (do_zniszczenia == bazowe_pml4_jadra) return 2;
    /* Nigdy nie zwalniamy tablic, z ktorych CPU aktualnie korzysta. */
    if (do_zniszczenia == pml4_z_cr3()) return 1;
    uint64_t fiz = 0;
    if (!WirtualnyDoFizycznego(do_zniszczenia, &fiz) || !tabela_fizyczna_bezposrednio_dostepna(fiz)) return 2;
    if (!przestrzen_procesu_zarejestrowana(do_zniszczenia)) return 2;
    {   /* Faza 4C-S: przestrzen wycofana z audytu (tablice zaraz zostana zwolnione). */
        char b[64] = "[VMM] przestrzen procesu zniszczona CR3=0x";   // 42 znaki + 16 cyfr + NUL
        for (int k = 0; k < 16; ++k) b[42 + k] = "0123456789ABCDEF"[(fiz >> (60 - 4 * k)) & 0xF];
        b[58] = 0;
        SerialLog(b);
        SerialLog("\n");
    }
    /* Najpierw wyrejestrowanie: pozniejsze mapowania jadra nie moga dotknac tablic w trakcie zwalniania. */
    g_rejestr_przestrzeni.usun(do_zniszczenia);
    WlasnoscRamek::BilansHierarchii bilans{};
    if (!zniszcz_hierarchie_procesu(do_zniszczenia, 4, &bilans)) {
        /* BOOT-SAFE-R (R-A1): co najmniej jedna ramka (lisc albo tablica) nieprzyjeta przez PMM. Hierarchia zatrzymana
         * (liscie przywrocone, wpisy rodzicow zachowane) wraca do rejestru przestrzeni - ISTNIEJACEGO rejestru
         * wlasnosci: audyty mapowan widza jej ramki, a synchronizacja mapowan jadra obejmuje ja dalej. Slot zostal
         * zwolniony chwile wczesniej pod ta sama BlokadaVMM, wiec dodanie nie moze sie nie udac. Wynik 4: brak
         * zniszczenia - wlasciciel (scheduler) przechodzi w stan terminalny i zachowuje wskaznik przestrzeni. */
        (void)g_rejestr_przestrzeni.dodaj(do_zniszczenia);
        ++g_przestrzenie_zatrzymane;
        log_hex("[VMM] ", "przestrzen procesu ZATRZYMANA (R-A1, ramki nieprzyjete przez PMM) liscie=",
                bilans.liscie.utrzymane(), " tablice=", bilans.tablice.utrzymane());
        return 4;
    }
    {   /* Faza 4C-S2: bilans po zniszczeniu (ramki PMM, zywe tablice stron, strefa kodu). */
        const char* sufiksy[4] = {"[VMM] po zniszczeniu wolne_ramki=", " tablice=", " zapieczetowane=", " kwarantanna="};
        const uint64_t wartosci[4] = {pmm_pobierz_wolne_ramki(), g_tablice_przydzielone - g_tablice_zwolnione,
                                      g_ramki_kodu.st.zapieczetowane_teraz, g_ramki_kodu.st.kwarantanna};
        char b[160];
        size_t n = 0;
        for (size_t s2 = 0; s2 < 4; ++s2) {
            for (size_t i = 0; sufiksy[s2][i] && n + 1 < sizeof b; ++i) b[n++] = sufiksy[s2][i];
            char cyfry[20];
            size_t k = 0;
            uint64_t w = wartosci[s2];
            do { cyfry[k++] = char('0' + w % 10); w /= 10; } while (w && k < sizeof cyfry);
            while (k && n + 2 < sizeof b) b[n++] = cyfry[--k];
        }
        b[n++] = '\n';
        b[n] = 0;
        SerialLog(b);
    }
    return 0;
}

#ifndef BURSZTYN_DIAG_SHM_6S4
#define BURSZTYN_DIAG_SHM_6S4 0
#endif
#if BURSZTYN_DIAG_SHM_6S4
/*
 * Faza 6-S.4 - WYLACZNIE diagnostyka (niezalezna wyrocznia testu natywnego): liczba obecnych lisci (4K/2M/1G) w bazie
 * jadra i we wszystkich zarejestrowanych przestrzeniach, ktore pokrywaja ramke `pa`, z wylaczeniem dwoch aliasow
 * bezposrednich (HHDM: VA = BAZA_MAPOWANIA_FIZYCZNEGO + pa; tozsamosc nadzorcy: VA == pa). Czyta tylko tablice stron -
 * nie korzysta z metadanych SHM ani PMM. Gorna polowa (wspolne poddrzewa) liczona raz (z bazy).
 */
static uint32_t diag_policz_liscie(const uint64_t* tab, int poziom, uint64_t va_baza, uint64_t pa, bool gorna, uint64_t* pierwszy) {
    uint32_t n = 0;
    const uint64_t rozmiar = 1ULL << (12 + 9 * (poziom - 1));
    for (unsigned i = 0; i < 512; ++i) {
        if (poziom == 4 && (i >= 256) != gorna) continue;
        const uint64_t e = tab[i];
        if (!(e & PTE_PRESENT)) continue;
        uint64_t va = va_baza + uint64_t(i) * rozmiar;
        if (poziom == 4 && i >= 256) va |= 0xFFFF000000000000ULL;
        const bool lisc = poziom == 1 || (poziom < 4 && (e & PDE_PS));
        if (lisc) {
            const uint64_t baza = e & (poziom == 1 ? MASKA_ADRESU_4K : (poziom == 2 ? MASKA_ADRESU_2M : MASKA_ADRESU_1G));
            if (pa < baza || pa >= baza + rozmiar) continue;
            const uint64_t va_pa = va + (pa - baza);
            if (va_pa == BAZA_MAPOWANIA_FIZYCZNEGO + pa) continue;
            if (va_pa == pa && !(e & PTE_USER)) continue;
            if (!n && pierwszy) *pierwszy = va_pa;
            ++n;
            continue;
        }
        const uint64_t* dz = tabela_z_wpisu(e);
        if (dz) n += diag_policz_liscie(dz, poziom - 1, va, pa, gorna, pierwszy && !n ? pierwszy : nullptr);
    }
    return n;
}
extern "C" uint32_t VmmDiagMapowaniaRamki(uint64_t pa, uint64_t* pierwszy_va) {
    BlokadaVMM blokada;
    if (pierwszy_va) *pierwszy_va = 0;
    if (!vmm_zainicjalizowany || !bazowe_pml4_jadra) return 0xFFFFFFFFU;
    uint32_t n = diag_policz_liscie(bazowe_pml4_jadra, 4, 0, pa, true, pierwszy_va);
    n += diag_policz_liscie(bazowe_pml4_jadra, 4, 0, pa, false, pierwszy_va);
    for (uint64_t* p : g_rejestr_przestrzeni.wpisy)
        if (p) n += diag_policz_liscie(p, 4, 0, pa, false, pierwszy_va);
    return n;
}
extern "C" bool VmmDiagPrzestrzenZarejestrowana(void* pml4) {
    BlokadaVMM blokada;
    return przestrzen_procesu_zarejestrowana(static_cast<uint64_t*>(pml4));
}
#endif

/* Dotychczasowe API (loader: wycofanie wlasnej, zarejestrowanej przestrzeni). Zachowanie bez zmian poza tym, ze
 * przestrzen niezarejestrowana nie jest juz niszczona (nikt jej nie tworzy poza UtworzPrzestrzenAdresowaProcesu). */
extern "C" void ZniszczPrzestrzenAdresowaProcesu(
    void* pml4
) {
    (void)VmmZniszczPrzestrzenProcesuSprawdzona(pml4);
}

/*
 * Menedzer zadan (BWS 103): pamiec fizyczna przypisana przestrzeni procesu.
 * Regula liczenia = regula zwalniania (pamiec_procesu.h). Tylko zarejestrowane
 * klony (zywe przestrzenie procesow), nigdy baza jadra ani przestrzen nieznana;
 * odczyt pod blokada VMM z wylaczonymi przerwaniami (krotkie przejscie po
 * prywatnej polowie, bez alokacji i bez dotykania danych procesu).
 */
extern "C" bool VmmPoliczPamiecProcesu(void* pml4, PamiecProcesu::Wynik* wynik) {
    if (!pml4 || !wynik) return false;
    *wynik = PamiecProcesu::Wynik{};
    uint64_t* przestrzen = static_cast<uint64_t*>(pml4);
    BlokadaVMM blokada(DiagOpoznieniaIrq::Site::VmmCount);
    if (!vmm_zainicjalizowany || !bazowe_pml4_jadra || przestrzen == bazowe_pml4_jadra) return false;
    bool zarejestrowana = false;
    for (uint64_t* p : g_rejestr_przestrzeni.wpisy) if (p == przestrzen) { zarejestrowana = true; break; }
    if (!zarejestrowana) return false;
    *wynik = PamiecProcesu::policz(przestrzen,
        [](uint64_t wpis) -> const uint64_t* { return tabela_z_wpisu(wpis); },
        [](size_t indeks) { return pml4_wpis_jadra(indeks); });
    return true;
}

/* =========================================================================
 * WALIDACJA ZAKRESU RING 3 DLA copy_from_user / copy_to_user
 * ========================================================================= */

extern "C" bool bws_vmm_sprawdz_zakres_uzytkownika(
    const void* adres,
    size_t rozmiar,
    bool zapis
) {
    /*
     * Kopiowanie zera bajtow nie dereferencjonuje wskaznika.
     */
    if (rozmiar == 0) {
        return true;
    }

    if (!adres) {
        return false;
    }

    const uint64_t poczatek =
        reinterpret_cast<uint64_t>(
            adres
        );

    if (!adres_user_kanoniczny(
            poczatek) ||
        poczatek <
            ROZMIAR_STRONY_4K) {
        return false;
    }

    const uint64_t minus_jeden =
        static_cast<uint64_t>(
            rozmiar - 1U
        );

    if (poczatek >
        UINT64_MAX - minus_jeden) {
        return false;
    }

    const uint64_t koniec =
        poczatek +
        minus_jeden;

    if (!adres_user_kanoniczny(
            koniec)) {
        return false;
    }

    BlokadaVMM blokada;

    if (!vmm_zainicjalizowany) {
        return false;
    }

    uint64_t* aktualne =
        pml4_z_cr3();

    if (!aktualne) {
        return false;
    }

    /*
     * Sprawdzamy kazda dotknieta strone. Dla huge-page walker zwraca
     * uprawnienia calego liscia, ale krok 4 KiB upraszcza kod i eliminuje
     * ryzyko bledu na granicy mapowan.
     */
    uint64_t strona =
        poczatek &
        ~(ROZMIAR_STRONY_4K - 1ULL);

    const uint64_t ostatnia_strona =
        koniec &
        ~(ROZMIAR_STRONY_4K - 1ULL);

    while (true) {
        const WynikWalkera wynik =
            sprawdz_mapowanie(
                aktualne,
                strona
            );

        if (!wynik.obecna ||
            !wynik.user) {
            return false;
        }

        if (zapis &&
            !wynik.zapisywalna) {
            return false;
        }

        if (strona ==
            ostatnia_strona) {
            break;
        }

        if (strona >
            UINT64_MAX -
            ROZMIAR_STRONY_4K) {
            return false;
        }

        strona +=
            ROZMIAR_STRONY_4K;
    }

    return true;
}

#include "bufory_grafiki.h"
extern "C" void* VmmOdmapujBuforGrafiki(void* adres) {
    const uint64_t va=reinterpret_cast<uint64_t>(adres);
    if(va<BUFORY_GRAFIKI_BAZA || va>=BUFORY_GRAFIKI_BAZA+uint64_t(BUFORY_GRAFIKI_SLOTOW)*BUFORY_GRAFIKI_SLOT || (va&4095)) return nullptr;
    BlokadaVMM guard;
    uint64_t* tab=pml4_z_cr3();
    const unsigned indeksy[4]={unsigned(indeks_pml4(va)),unsigned(indeks_pdp(va)),unsigned(indeks_pd(va)),unsigned(indeks_pt(va))};
    for(unsigned i=0;i<3;++i) {
        if(!tab) return nullptr;
        const uint64_t e=tab[indeksy[i]];
        if(!(e&PTE_PRESENT)||(e&(PTE_USER|PDE_PS))) return nullptr;
        tab=tabela_z_wpisu(e);
    }
    if(!tab) return nullptr;
    uint64_t& e=tab[indeksy[3]];
    if(!(e&PTE_PRESENT)||(e&PTE_USER)) return nullptr;
    void* pa=reinterpret_cast<void*>(e&MASKA_ADRESU_4K);
    e=0; uniewaznij_tlb(va);
    // Puste PT pozostaja wspolne; ich liczba jest ograniczona rozmiarem puli.
    return pa;
}

extern "C" void* VmmOdmapujStroneJadra(void* adres) {
    const uint64_t va = reinterpret_cast<uint64_t>(adres);
    if (!adres_strony_poprawny(va) || va_w_oknie_obrazu(va) || va_w_oknie_hhdm(va)) return nullptr;
    BlokadaVMM guard;
    uint64_t* tab = pml4_z_cr3();
    const unsigned indeksy[4] = {
        unsigned(indeks_pml4(va)),
        unsigned(indeks_pdp(va)),
        unsigned(indeks_pd(va)),
        unsigned(indeks_pt(va))
    };
    for (unsigned i = 0; i < 3; ++i) {
        if (!tab) return nullptr;
        const uint64_t e = tab[indeksy[i]];
        if (!(e & PTE_PRESENT) || (e & (PTE_USER | PDE_PS))) return nullptr;
        tab = tabela_z_wpisu(e);
    }
    if (!tab) return nullptr;
    uint64_t& e = tab[indeksy[3]];
    if (!(e & PTE_PRESENT) || (e & PTE_USER)) return nullptr;
    void* pa = reinterpret_cast<void*>(e & MASKA_ADRESU_4K);
    e = 0;
    uniewaznij_tlb(va);
    return pa;
}

/*
 * Diagnostyczny, read-only odczyt wpisu tablicy stron dla obslugi #PF.
 *
 * Wywolywane wylacznie ze sciezki panic_wyjatek (IF=0, system bedzie
 * zatrzymany). Celowo NIE pobiera BlokadaVMM: przerwany kontekst mogl
 * trzymac te blokade (np. blad w mutatorze VMM), a zakleszczenie w
 * diagnostyce byloby gorsze niz odczyt potencjalnie przejsciowego wpisu.
 * Wynik sluzy wylacznie potwierdzeniu bitu Present; decyzje podejmuja
 * zakres guard page (niezmiennik) oraz bit P kodu bledu #PF.
 */
extern "C" bool VmmDiagnostykaWpisu(uint64_t va, uint64_t* out_wpis) {
    if (out_wpis) {
        *out_wpis = 0;
    }

    uint64_t* pml4 = pml4_z_cr3();
    if (!pml4) {
        return false;
    }

    const WynikWalkera wynik = sprawdz_mapowanie(pml4, va);
    if (out_wpis) {
        *out_wpis = wynik.wpis;
    }

    return wynik.obecna;
}

extern "C" bool VmmTestujWspoldzieloneMapowanieJadra(const void* adres) {    const uint64_t va = reinterpret_cast<uint64_t>(adres);
    if (!adres || !pml4_wpis_jadra(indeks_pml4(va))) return false;

    BlokadaVMM guard;
    if (!vmm_zainicjalizowany || !bazowe_pml4_jadra) return false;

    const WynikWalkera przed = sprawdz_mapowanie(bazowe_pml4_jadra, va);
    if (!przed.obecna || przed.user || !przed.zapisywalna) return false;

    constexpr size_t LICZBA_MAPOWAN_TESTU = 8;
    constexpr size_t INDEKS_SHM = LICZBA_MAPOWAN_TESTU - 1;
    const uint64_t adresy[LICZBA_MAPOWAN_TESTU] = {
        RING3_DEFAULT_TEXT_VA,
        RING3_DEFAULT_DATA_VA,
        RING3_HEAP_BASE,
        RING3_STACK_TOP,
        RING3_STACK_TOP + ROZMIAR_STRONY_4K,
        RING3_STACK_TOP + 2 * ROZMIAR_STRONY_4K,
        RING3_STACK_TOP + 3 * ROZMIAR_STRONY_4K,
        RING3_SHM_BASE
    };

    if (indeks_pml4(RING3_DEFAULT_TEXT_VA) != 0 ||
        indeks_pml4(RING3_DEFAULT_DATA_VA) != 0 ||
        indeks_pml4(RING3_HEAP_BASE) != 0 ||
        indeks_pml4(RING3_SHM_BASE) != 0 ||
        indeks_pml4(RING3_STACK_TOP) != 255) {
        return false;
    }

    const uint64_t wolne_stabilne = pmm_pobierz_wolne_ramki();

    for (size_t proba = 0; proba < 100; ++proba) {
        uint64_t* proces = sklonuj_hierarchie(bazowe_pml4_jadra, 4);
        if (!proces) return false;

        void* ramki[LICZBA_MAPOWAN_TESTU]{};
        bool zmapowane[LICZBA_MAPOWAN_TESTU]{};
        bool poprawne = true;

        for (size_t i = 0; i < LICZBA_MAPOWAN_TESTU; ++i) {
            ramki[i] = ZaalokujRamke();
            if (!ramki[i]) {
                poprawne = false;
                break;
            }

            uint32_t flagi = VMM_FLAGA_OBECNA | VMM_FLAGA_USER;
            if (i != 0) flagi |= VMM_FLAGA_ZAPIS;
            if (i == INDEKS_SHM) flagi |= VMM_FLAGA_WSPOLDZIELONA;

            zmapowane[i] = mapuj_strone_wewnetrznie(
                proces,
                adresy[i],
                reinterpret_cast<uint64_t>(ramki[i]),
                flagi
            );
            if (!zmapowane[i]) {
                poprawne = false;
                break;
            }

            const WynikWalkera wpis = sprawdz_mapowanie(proces, adresy[i]);
            if (!wpis.obecna || !wpis.user ||
                (i != 0 && !wpis.zapisywalna) ||
                ((wpis.wpis & MASKA_ADRESU_4K) !=
                 (reinterpret_cast<uint64_t>(ramki[i]) & MASKA_ADRESU_4K))) {
                poprawne = false;
                break;
            }
        }

        const WynikWalkera kopia = sprawdz_mapowanie(proces, va);
        if (!kopia.obecna || kopia.user || !kopia.zapisywalna ||
            kopia.wpis != przed.wpis) {
            poprawne = false;
        }

        (void)zniszcz_hierarchie_procesu(proces, 4, nullptr);   // samotest: bilans sprawdzany nizej

        for (size_t i = 0; i < LICZBA_MAPOWAN_TESTU; ++i) {
            if (!ramki[i]) continue;

            /*
             * Prywatne, zmapowane liscie zwolnil teardown. Ramka SHM
             * nalezy do obiektu wspoldzielonego, a ramka bez mapowania
             * nadal nalezy do tej funkcji testowej.
             */
            if (!zmapowane[i] || i == INDEKS_SHM) {
                ZwolnijRamke(ramki[i]);
            }
        }

        const WynikWalkera po = sprawdz_mapowanie(bazowe_pml4_jadra, va);
        if (!poprawne || !po.obecna || po.user || !po.zapisywalna ||
            po.wpis != przed.wpis ||
            pmm_pobierz_wolne_ramki() != wolne_stabilne) {
            return false;
        }
    }

    return true;
}


#if BURSZTYN_DIAG_VMM_SELFTEST
/* =========================================================================
 * NATYWNY SAMOTEST SYNCHRONIZACJI MAPOWAN JADRA (tylko build diagnostyczny)
 * Uruchamiany, gdy procesy juz dzialaja: prawdziwe klony PML4, prawdziwe przelaczenia CR3 (z IRQ wylaczonymi),
 * pozne mapowania jadra (dolna polowa i NOWY slot PML4 gornej polowy), konflikt z mapowaniem uzytkownika,
 * wstrzykniety brak pamieci, wielokrotne map/unmap, niszczenie procesow.
 * ========================================================================= */
static void st_log(const char* a, const char* b = "") {
    SerialLog("[VMM-SELFTEST] "); SerialLog(a); SerialLog(b); SerialLog("\n");
}
static unsigned st_bledy = 0, st_ok = 0;
static void st_ok_if(bool c, const char* nazwa) { if (c) ++st_ok; else ++st_bledy; st_log(c ? "PASS " : "FAIL ", nazwa); }

/* Czyta 64-bitowe slowo pod `va` PRZY CR3 = pml4 (IRQ wylaczone na czas odczytu); false, gdy walker nie widzi mapowania
 * (zeby zly wynik testu nie skonczyl sie #PF jadra). */
static bool st_czytaj_w(uint64_t* pml4, uint64_t va, uint64_t* wynik) {
    BlokadaVMM blokada;
    if (!sprawdz_mapowanie(pml4, va).obecna) return false;
    uint64_t* biezace = pml4_z_cr3();
    if (!biezace) return false;
    zapisz_cr3(pml4);
    const uint64_t v = *reinterpret_cast<volatile uint64_t*>(va);
    zapisz_cr3(biezace);
    *wynik = v;
    return true;
}
static bool st_widoczne_wszedzie(uint64_t* const* sp, size_t n, uint64_t va, uint64_t wzorzec) {
    for (size_t i = 0; i < n; ++i) { uint64_t v = 0; if (!st_czytaj_w(sp[i], va, &v) || v != wzorzec) return false; }
    return true;
}
static uint64_t* st_ramka_ze_wzorcem(uint64_t wzorzec, void** pa_out) {
    void* pa = ZaalokujRamke();
    if (!pa) return nullptr;
    uint64_t* w = static_cast<uint64_t*>(FizycznyZakresDoWirtualnego(reinterpret_cast<uint64_t>(pa), ROZMIAR_STRONY_4K));
    if (!w) { ZwolnijRamke(pa); return nullptr; }
    for (size_t i = 0; i < 512; ++i) w[i] = wzorzec;
    *pa_out = pa; return w;
}

extern "C" void VmmSamotestSynchronizacji() {
    static unsigned przebieg = 0;
    ++przebieg;
    st_bledy = 0;
    st_log(przebieg == 1 ? "PRZEBIEG 1 (tworzy trwale wspolne tablice PDP/PD/PT)" : "PRZEBIEG 2 (bilans ramek musi byc DOKLADNY)");
    st_log("START (procesow zywych: ", "");
    { char b[24]; size_t n = 0; uint64_t v = g_rejestr_przestrzeni.liczba; char t[20]; int k = 0; do { t[k++] = char('0' + v % 10); v /= 10; } while (v); while (k) b[n++] = t[--k]; b[n++] = ')'; b[n] = 0; st_log(b); }
    constexpr uint64_t W1 = 0x1111111111111111ULL, W2 = 0x2222222222222222ULL, W3 = 0x3333333333333333ULL;
    constexpr uint64_t VA_L = ZarezerwowaneVA::VMM_SAMOTEST_NISKIE_START;
    constexpr uint64_t VA_H = ZarezerwowaneVA::VMM_SAMOTEST_WYSOKIE;
    const uint64_t wolne0 = pmm_pobierz_wolne_ramki();
    uint64_t* baza = bazowe_pml4_jadra;

    uint64_t* przestrzenie[4] = {baza, nullptr, nullptr, nullptr};
    for (int i = 1; i < 4; ++i) przestrzenie[i] = static_cast<uint64_t*>(UtworzPrzestrzenAdresowaProcesu());
    st_ok_if(przestrzenie[1] && przestrzenie[2] && przestrzenie[3], "utworzono 3 klony procesow");
    if (!(przestrzenie[1] && przestrzenie[2] && przestrzenie[3])) return;
    uint64_t* A = przestrzenie[1]; uint64_t* B = przestrzenie[2]; uint64_t* C = przestrzenie[3];

    // T1: pozne mapowanie jadra w dolnej polowie (okno zarezerwowane) - widoczne w bazie i wszystkich klonach (prawdziwe CR3)
    void *f1 = nullptr, *f2 = nullptr, *f3 = nullptr, *f4 = nullptr, *f5 = nullptr;
    st_ramka_ze_wzorcem(W1, &f1); st_ramka_ze_wzorcem(W2, &f2); st_ramka_ze_wzorcem(W3, &f3);
    st_ok_if(f1 && f2 && f3, "ramki testowe");
    st_ok_if(VmmMapujNowaStroneJadra(reinterpret_cast<void*>(VA_L), f1), "T1 pozne mapowanie dolnej polowy");
    st_ok_if(st_widoczne_wszedzie(przestrzenie, 4, VA_L, W1), "T1 widoczne w bazie + 3 klonach po przelaczeniu CR3");

    // T2: NOWY slot PML4 gornej polowy tworzony z CR3 procesu (A) - propagowany do bazy i wszystkich klonow
    const unsigned slot_h = ZarezerwowaneVA::slot_pml4(VA_H);
    st_ok_if(przebieg > 1 || (baza[slot_h] == 0 && A[slot_h] == 0 && B[slot_h] == 0), "T2 slot PML4 gornej polowy nie istnieje przed testem (przebieg 1; w 2. trwa z 1.)");
    { const StanPrzerwan stan = wylacz_przerwania();       // bez preempcji: CR3 = A na czas wywolania publicznego API
      uint64_t* biezace = pml4_z_cr3(); UstawPrzestrzenAdresowa(A);
      const bool m = VmmMapujNowaStroneJadra(reinterpret_cast<void*>(VA_H), f2);
      UstawPrzestrzenAdresowa(biezace); przywroc_przerwania(stan);
      st_ok_if(m, "T2 mapowanie jadra (API publiczne) z CR3 klonu procesu"); }
    st_ok_if(baza[slot_h] != 0 && baza[slot_h] == A[slot_h] && A[slot_h] == B[slot_h] && B[slot_h] == C[slot_h], "T2 slot PML4 propagowany do bazy i wszystkich klonow");
    st_ok_if(st_widoczne_wszedzie(przestrzenie, 4, VA_H, W2), "T2 mapowanie gornej polowy widoczne wszedzie (CR3)");
    st_ok_if((baza[slot_h] & PTE_USER) == 0, "T2 slot jadra bez PTE_USER (SMAP/izolacja)");

    // T3: konflikt z mapowaniem UZYTKOWNIKA w jednym klonie -> odmowa, zadna przestrzen nie zmieniona
    const uint64_t VA_C = VA_L + 0x2000;
    void* fu = ZaalokujRamke();
    st_ok_if(fu && VmmMapujNowaStroneWPrzestrzeniProcesu(B, reinterpret_cast<void*>(VA_C), fu, true, false), "T3 mapowanie uzytkownika w B pod adresem testowym");
    st_ok_if(!VmmMapujNowaStroneJadra(reinterpret_cast<void*>(VA_C), f3), "T3 pozne mapowanie jadra pod mapowaniem uzytkownika: odmowa");
    st_ok_if(VmmDiagWpisLiscia(A, VA_C) == 0 && VmmDiagWpisLiscia(C, VA_C) == 0 && VmmDiagWpisLiscia(baza, VA_C) == 0, "T3 A/C/baza niezmienione");
    { const uint64_t e = VmmDiagWpisLiscia(B, VA_C);
      st_ok_if((e & PTE_USER) && (e & MASKA_ADRESU_4K) == reinterpret_cast<uint64_t>(fu), "T3 mapowanie uzytkownika w B nienaruszone"); }
    // poza zarezerwowanymi oknami (>= 4 GiB, nie na liscie): odmowa
    st_ok_if(!VmmMapujNowaStroneJadra(reinterpret_cast<void*>(0x150000000ULL), f3), "T3 pozne mapowanie poza zarezerwowanym oknem: odmowa");

    // T4: brak pamieci przy tworzeniu tablic w drugim regionie 2 MiB: false, brak lisci gdziekolwiek, potem sukces
    const uint64_t VA_5 = VA_L + 0x200000 + 0x1000;
    f4 = nullptr; st_ramka_ze_wzorcem(W3 ^ 0xF, &f4);
    if (przebieg == 1) {          // tablice regionu jeszcze nie istnieja (w 2. przebiegu trwaja z 1. - wstrzykniecie bez efektu)
        g_diag_alok_do_porazki = 1;   // pierwsza alokacja tablicy OK, druga zawodzi
        const bool m5 = VmmMapujNowaStroneJadra(reinterpret_cast<void*>(VA_5), f4);
        g_diag_alok_do_porazki = -1;
        st_ok_if(!m5, "T4 wstrzyknieta porazka alokacji tablic: mapowanie odrzucone");
        st_ok_if(VmmDiagWpisLiscia(baza, VA_5) == 0 && VmmDiagWpisLiscia(A, VA_5) == 0 && VmmDiagWpisLiscia(B, VA_5) == 0 && VmmDiagWpisLiscia(C, VA_5) == 0, "T4 brak lisci w jakiejkolwiek przestrzeni");
    }
    st_ok_if(VmmMapujNowaStroneJadra(reinterpret_cast<void*>(VA_5), f4) && st_widoczne_wszedzie(przestrzenie, 4, VA_5, W3 ^ 0xF), "T4 ponowienie po ustapieniu bledu dziala i jest widoczne wszedzie");

    // T5: wielokrotne map/unmap (300x) - brak wycieku ramek tablic po pierwszym obiegu, ramka wlasciciela zwracana
    const uint64_t VA_6 = VA_L + 0x4000;
    st_ramka_ze_wzorcem(0x6666, &f5);
    uint64_t wolne_po_pierwszym = 0; bool petla_ok = true;
    for (int i = 0; i < 300 && petla_ok; ++i) {
        petla_ok = VmmMapujNowaStroneJadra(reinterpret_cast<void*>(VA_6), f5) && st_widoczne_wszedzie(przestrzenie, 4, VA_6, 0x6666);
        void* pa = petla_ok ? VmmOdmapujStroneJadraGlobalnie(reinterpret_cast<void*>(VA_6)) : nullptr;
        petla_ok = petla_ok && pa == f5 && VmmDiagWpisLiscia(baza, VA_6) == 0 && VmmDiagWpisLiscia(A, VA_6) == 0 &&
                   VmmDiagWpisLiscia(B, VA_6) == 0 && VmmDiagWpisLiscia(C, VA_6) == 0;
        if (i == 0) wolne_po_pierwszym = pmm_pobierz_wolne_ramki();
    }
    st_ok_if(petla_ok, "T5 300x map/unmap globalne: widocznosc i odmapowanie we wszystkich przestrzeniach");
    st_ok_if(pmm_pobierz_wolne_ramki() == wolne_po_pierwszym, "T5 brak wycieku ramek tablic w petli");

    // T6: niszczenie procesow - ich tablice wracaja do PMM, ramka jadra (nadal uzywana) NIE jest zwolniona
    const uint64_t wolne_przed_zniszczeniem = pmm_pobierz_wolne_ramki();
    const uint64_t zywe_przed = g_rejestr_przestrzeni.liczba;
    ZniszczPrzestrzenAdresowaProcesu(B); ZniszczPrzestrzenAdresowaProcesu(C);
    st_ok_if(g_rejestr_przestrzeni.liczba == zywe_przed - 2, "T6 klony wyrejestrowane");
    st_ok_if(pmm_pobierz_wolne_ramki() > wolne_przed_zniszczeniem, "T6 tablice zniszczonych procesow zwrocone do PMM (razem z ramka uzytkownika B)");
    uint64_t* pozostale[2] = {baza, A};
    st_ok_if(st_widoczne_wszedzie(pozostale, 2, VA_L, W1) && st_widoczne_wszedzie(pozostale, 2, VA_H, W2), "T6 mapowania jadra nadal wazne w bazie i zywym klonie");
    // pozne mapowanie po zniszczeniu: dociera do zywych (baza + A), bez dotkniecia zwolnionych tablic
    const uint64_t VA_7 = VA_L + 0x6000;
    st_ok_if(VmmMapujNowaStroneJadra(reinterpret_cast<void*>(VA_7), f5) && st_widoczne_wszedzie(pozostale, 2, VA_7, 0x6666), "T6 pozne mapowanie po zniszczeniu procesow");

    // sprzatanie
    (void)VmmOdmapujStroneJadraGlobalnie(reinterpret_cast<void*>(VA_7));
    (void)VmmOdmapujStroneJadraGlobalnie(reinterpret_cast<void*>(VA_5));
    (void)VmmOdmapujStroneJadraGlobalnie(reinterpret_cast<void*>(VA_L));
    { BlokadaVMM blokada;                                  // strona gornej polowy: wspolne tabele, jeden wpis
        uint64_t* pt = wskaznik_liscia_4k(baza, VA_H, nullptr); if (pt) { *pt = 0; uniewaznij_tlb(VA_H); } }
    ZniszczPrzestrzenAdresowaProcesu(A);
    void* ramki[5] = {f1, f2, f3, f4, f5}; for (void* r : ramki) if (r) ZwolnijRamke(r);
    const uint64_t wolne_koniec = pmm_pobierz_wolne_ramki();
    const uint64_t roznica = wolne0 > wolne_koniec ? wolne0 - wolne_koniec : wolne_koniec - wolne0;
    { char b[48]; size_t n = 0; const char* pre = wolne0 >= wolne_koniec ? "ubylo ramek: " : "przybylo ramek: ";
      for (const char* t = pre; *t; ++t) b[n++] = *t;
      uint64_t v = roznica; char t[20]; int k = 0; do { t[k++] = char('0' + v % 10); v /= 10; } while (v); while (k) b[n++] = t[--k]; b[n] = 0; st_log("T7 ", b); }
    // Przebieg 1: pozostaja trwale PDP/PD/PT okna testowego (baza + zywe procesy) - informacyjnie. Przebieg 2: zero.
    st_ok_if(przebieg == 1 ? roznica <= 16 : roznica == 0, "T7 bilans ramek PMM (przebieg 2 = brak wyciekow)");
    st_log(st_bledy == 0 ? "WYNIK: PASS (wszystkie sprawdzenia)" : "WYNIK: FAIL");
}
#endif

#if defined(BURSZTYN_TEST_WX) && BURSZTYN_TEST_WX
/* =========================================================================
 * FAZA 4C-S - WYLACZNIE WARIANT TESTOWY (BURSZTYN_TEST_WX=1): sondy sprzetowego egzekwowania W^X.
 * Kazda sonda zapisuje adres powrotu (etykieta za instrukcja), wykonuje jeden dostep, a hak w idt.cpp
 * (vmm_sonda_obsluz) rejestruje wektor/kod bledu/CR2 i wznawia od etykiety. Cele zapisu sa obiektami
 * OFIARNYMI (sonda_wx_ofiara w .text, sonda_ro w .rodata) - zawodna ochrona nie nadpisze kodu produkcyjnego.
 * Cele skoku zawieraja `jmp *%rax` (powrot do etykiety) - brak wyjatku = FAIL, nie zawieszenie.
 * ========================================================================= */
#include "heap.h"
namespace {
struct Sonda { volatile bool aktywna, trafiona; volatile uint64_t powrot, wektor, kod, cr2, rip; };
Sonda g_sonda;
__attribute__((noinline)) int sonda_wx_ofiara() { asm volatile(""); return 0x4C53; }
__attribute__((section(".rodata.sonda_wx"), used)) alignas(4096) const uint8_t sonda_ro[4096] = {1};
alignas(16) uint8_t sonda_dane[16] = {0xFF, 0xE0};   // jmp *%rax
int g_sondy_ok = 0, g_sondy_bledy = 0;

void sonda_log(const char* nazwa, uint64_t ocz_wektor, uint64_t ocz_kod, uint64_t ocz_cr2) {
    char b[360];
    const char* h = "0123456789ABCDEF";
    size_t n = 0;
    auto t = [&](const char* x) { while (*x && n + 1 < sizeof b) b[n++] = *x++; };
    auto x = [&](uint64_t v) { t("0x"); for (int i = 15; i >= 0 && n + 1 < sizeof b; --i) b[n++] = h[(v >> (4 * i)) & 15]; };
    const bool ok = g_sonda.trafiona && g_sonda.wektor == ocz_wektor && g_sonda.kod == ocz_kod && g_sonda.cr2 == ocz_cr2;
    t("[SONDA-WX] "); t(nazwa); t(": trafiona="); t(g_sonda.trafiona ? "1" : "0");
    t(" wektor="); x(g_sonda.wektor); t(" kod="); x(g_sonda.kod); t(" CR2="); x(g_sonda.cr2);
    t(" oczekiwane wektor="); x(ocz_wektor); t(" kod="); x(ocz_kod); t(" CR2="); x(ocz_cr2);
    t(ok ? " WYNIK=OK\n" : " WYNIK=FAIL\n");
    b[n] = 0;
    SerialLog(b);
    if (ok) ++g_sondy_ok; else ++g_sondy_bledy;
}
void uzbroj() { g_sonda.trafiona = false; g_sonda.wektor = g_sonda.kod = g_sonda.cr2 = 0; g_sonda.aktywna = true; }
void zapis(uint64_t a) {
    uzbroj();
    asm volatile("leaq 1f(%%rip), %%rax\n movq %%rax, %0\n movb $0x90, (%1)\n 1:\n"
                 : "=m"(g_sonda.powrot) : "r"(a) : "rax", "memory");
    g_sonda.aktywna = false;
}
void odczyt(uint64_t a) {
    uzbroj();
    asm volatile("leaq 1f(%%rip), %%rax\n movq %%rax, %0\n movb (%1), %%cl\n 1:\n"
                 : "=m"(g_sonda.powrot) : "r"(a) : "rax", "rcx", "memory");
    g_sonda.aktywna = false;
}
void skok(uint64_t a) {
    uzbroj();
    asm volatile("leaq 1f(%%rip), %%rax\n movq %%rax, %0\n jmp *%1\n 1:\n"
                 : "=m"(g_sonda.powrot) : "r"(a) : "rax", "memory");
    g_sonda.aktywna = false;
}
} // namespace

volatile bool g_czeka_na_nmi = false, g_nmi_potwierdzone = false;   // Faza 4C-D: potwierdzenie audytu przez runner
extern "C" bool vmm_sonda_obsluz(uint64_t wektor, uint64_t kod, uint64_t* rip, uint64_t cr2) {
    if (wektor == 2 && g_czeka_na_nmi) { g_nmi_potwierdzone = true; return true; }   // NMI = "audyt zakonczony"
    if (!g_sonda.aktywna || !rip || (wektor != 14 && wektor != 13)) return false;
    g_sonda.wektor = wektor;
    g_sonda.kod = kod;
    g_sonda.cr2 = cr2;
    g_sonda.rip = *rip;
    g_sonda.trafiona = true;
    g_sonda.aktywna = false;
    *rip = g_sonda.powrot;
    return true;
}

extern "C" void vmm_test_sondy_wx() {
    SerialLog("[SONDA-WX] start: sprzetowe egzekwowanie W^X po inicjalizacji VMM\n");
    // 0. Kontrola: wykonanie kodu jadra (.text) dziala.
    g_sonda.trafiona = false;
    const int v = sonda_wx_ofiara();
    SerialLog(v == 0x4C53 ? "[SONDA-WX] wykonanie .text: WYNIK=OK\n" : "[SONDA-WX] wykonanie .text: WYNIK=FAIL\n");
    if (v == 0x4C53) ++g_sondy_ok; else ++g_sondy_bledy;
    const uint64_t kod = reinterpret_cast<uint64_t>(&sonda_wx_ofiara);
    // 1. Zapis do strony kodu jadra (RX): #PF, P=1 W=1 -> kod 0x3.
    zapis(kod);
    sonda_log("zapis do .text", 14, 0x3, kod);
    // 2. Zapis przez alias HHDM ramki kodu jadra.
    uint64_t pa = 0;
    const ObrazJadra::Uklad* uk = ObrazJadraAktywny();
    if (uk && kod >= uk->va_poczatek && kod < uk->va_koniec) {
        pa = uk->pa_poczatek + (kod - uk->va_poczatek);   // podklad z kontraktu (PA != VA)
        const uint64_t hhdm = BAZA_MAPOWANIA_FIZYCZNEGO + pa;
        zapis(hhdm);
        sonda_log("zapis przez HHDM do ramki .text", 14, 0x3, hhdm);
    } else {
        SerialLog("[SONDA-WX] zapis przez HHDM do ramki .text: brak PA WYNIK=FAIL\n");
        ++g_sondy_bledy;
    }
    // 3. Zapis do .rodata.
    const uint64_t ro = reinterpret_cast<uint64_t>(&sonda_ro[0]);
    zapis(ro);
    sonda_log("zapis do .rodata", 14, 0x3, ro);
    // 4. Wykonanie z .data (RW+NX): #PF, P=1 I/D=1 -> kod 0x11.
    const uint64_t dane = reinterpret_cast<uint64_t>(&sonda_dane[0]);
    skok(dane);
    sonda_log("wykonanie z .data", 14, 0x11, dane);
    // 5. Wykonanie ze sterty jadra.
    uint8_t* sterta = static_cast<uint8_t*>(kmalloc(64));
    if (sterta) {
        sterta[0] = 0xFF; sterta[1] = 0xE0;
        skok(reinterpret_cast<uint64_t>(sterta));
        sonda_log("wykonanie ze sterty", 14, 0x11, reinterpret_cast<uint64_t>(sterta));
    }
    // 6. Wykonanie ze stosu jadra.
    alignas(16) volatile uint8_t stos[16] = {0xFF, 0xE0};
    skok(reinterpret_cast<uint64_t>(&stos[0]));
    sonda_log("wykonanie ze stosu", 14, 0x11, reinterpret_cast<uint64_t>(&stos[0]));
    // 7. Strona NULL i niezmapowany adres kanoniczny: #PF, P=0 -> kod 0.
    odczyt(0);
    sonda_log("odczyt strony NULL", 14, 0x0, 0);
    odczyt(0x0000700000000000ULL);
    sonda_log("odczyt niezmapowanego VA", 14, 0x0, 0x0000700000000000ULL);
    // 8. Wykonanie przez HHDM (RW+NX) ramki danych obrazu (sonda_dane: jmp *%rax).
    if (uk && dane >= uk->va_poczatek && dane < uk->va_koniec) {
        const uint64_t h = BAZA_MAPOWANIA_FIZYCZNEGO + uk->pa_poczatek + (dane - uk->va_poczatek);
        skok(h);
        sonda_log("wykonanie przez HHDM", 14, 0x11, h);
    } else {
        SerialLog("[SONDA-WX] wykonanie przez HHDM: brak PA WYNIK=FAIL\n");
        ++g_sondy_bledy;
    }
    char b[96] = "[SONDA-WX] KONIEC ok=";
    size_t n = 21;
    auto d = [&](int z) { char c[12]; int k = 0; do { c[k++] = char('0' + z % 10); z /= 10; } while (z); while (k) b[n++] = c[--k]; };
    d(g_sondy_ok);
    const char* s = " bledy=";
    while (*s) b[n++] = *s++;
    d(g_sondy_bledy);
    b[n++] = '\n';
    b[n] = 0;
    SerialLog(b);
}
#endif
#if defined(BURSZTYN_TEST_WX) && BURSZTYN_TEST_WX
/* =========================================================================
 * FAZA 4C-D - WYLACZNIE WARIANT TESTOWY (BURSZTYN_TEST_WX=1): unieważnianie TLB oraz natywne kontrole
 * negatywne audytora (uprawnienia poziomow nadrzednych, dziedziczenie przy klonowaniu).
 * Wywolywane po "Pulpit gotowy" (HPET dziala, istnieja procesy). Kazda mutacja jest wycofywana.
 * ========================================================================= */
#include "hpet.h"
#include "zarezerwowane_va.h"
namespace {
/* Deterministyczna synchronizacja z audytem zewnetrznym: jadro czeka, az runner po audycie wstrzyknie NMI
 * (--audyt-nmi). Pomiar czasu okazal sie zawodny (audyt widzial stan z nastepnego etapu). Limit = bezpiecznik. */
void czekaj_s(uint64_t s) {
    g_nmi_potwierdzone = false;
    g_czeka_na_nmi = true;
    const bool hpet = hpet_dostepny();
    const uint64_t t0 = hpet ? czas_monotoniczny_ns() : 0;
    while (!g_nmi_potwierdzone) {
        asm volatile("pause");
        if (hpet && czas_monotoniczny_ns() - t0 > s * 1000000000ULL) { SerialLog("[SONDA-WX] brak NMI potwierdzenia (limit)\n"); break; }
    }
    g_czeka_na_nmi = false;
}
void log_cr3(const char* tekst, uint64_t* pml4) {
    char b[160]; size_t n = 0;
    auto t = [&](const char* x) { while (*x && n + 1 < sizeof b) b[n++] = *x++; };
    const uint64_t pa = pml4 ? fizyczny_adres_tabeli(pml4) : 0;
    t("[SONDA-WX] "); t(tekst); t(" audyt-cr3=0x");
    for (int i = 15; i >= 0 && n + 1 < sizeof b; --i) b[n++] = "0123456789ABCDEF"[(pa >> (4 * i)) & 15];
    b[n++] = '\n'; b[n] = 0;
    SerialLog(b);
}
uint64_t* wpis_pd(uint64_t* pml4, uint64_t va) {
    uint64_t* pdp = pml4 ? tabela_z_wpisu(pml4[indeks_pml4(va)]) : nullptr;
    uint64_t* pd = pdp ? tabela_z_wpisu(pdp[indeks_pdp(va)]) : nullptr;
    return pd ? &pd[indeks_pd(va)] : nullptr;
}
void uniewaznij_2mib(uint64_t va) {
    const uint64_t b = va & ~0x1FFFFFULL;
    for (uint64_t a = b; a < b + 0x200000ULL; a += 4096) uniewaznij_tlb(a);
}
uint64_t g_mut_va = 0, g_mut_lisc = 0, g_mut_pde = 0;
bool zmutowany(uint64_t l) { return ((l ^ (g_mut_lisc | PTE_WRITE)) & ~(PTE_ACCESSED | PTE_DIRTY)) == 0; }
} // namespace

extern "C" void vmm_test_tlb_4cd() {
    const uint64_t va = ZarezerwowaneVA::VMM_SAMOTEST_NISKIE_START;
    void* pa = ZaalokujRamke();
    if (!pa) { SerialLog("[SONDA-TLB] brak ramki WYNIK=FAIL\n"); return; }
    constexpr uint64_t RW = VMM_FLAGA_OBECNA | VMM_FLAGA_ZAPIS | VMM_FLAGA_NX, RO = VMM_FLAGA_OBECNA | VMM_FLAGA_NX;
    // T1: oficjalne obnizenie uprawnien (ZmapujStrone64Sprawdzona RW -> RO) musi uniewaznic translacje.
    bool ok1 = ZmapujStrone64Sprawdzona(reinterpret_cast<void*>(va), pa, RW);
    *reinterpret_cast<volatile uint8_t*>(va) = 0x11;                          // TLB: translacja zapisywalna
    ok1 = ok1 && ZmapujStrone64Sprawdzona(reinterpret_cast<void*>(va), pa, RO);
    zapis(va);
    const bool t1 = ok1 && g_sonda.trafiona && g_sonda.wektor == 14 && g_sonda.kod == 0x3 && g_sonda.cr2 == va;
    sonda_log("TLB T1 zapis po oficjalnym obnizeniu RW->RO", 14, 0x3, va);
    // T2 (kontrola negatywna czulosci): bezposrednia zmiana liscia BEZ invlpg - nieaktualna translacja moze
    // pozwolic na zapis; po invlpg zapis musi zostac zablokowany.
    (void)ZmapujStrone64Sprawdzona(reinterpret_cast<void*>(va), pa, RW);
    *reinterpret_cast<volatile uint8_t*>(va) = 0x22;
    uint64_t* lisc = wskaznik_liscia_4k(pml4_z_cr3(), va, nullptr);
    bool stale = false, po_invlpg = false;
    if (lisc) {
        *lisc &= ~uint64_t(PTE_WRITE);                                       // bez invlpg (celowo)
        zapis(va);
        stale = !g_sonda.trafiona;
        uniewaznij_tlb(va);
        zapis(va);
        po_invlpg = g_sonda.trafiona && g_sonda.kod == 0x3;
    }
    SerialLog(stale ? "[SONDA-TLB] T2 bez invlpg: zapis PRZESZEDL (nieaktualna translacja - test czuly)\n"
                    : "[SONDA-TLB] T2 bez invlpg: zapis zablokowany (emulator nie zachowal translacji - czulosc niewykazana)\n");
    SerialLog(po_invlpg ? "[SONDA-TLB] T2 po invlpg: zapis zablokowany WYNIK=OK\n" : "[SONDA-TLB] T2 po invlpg: WYNIK=FAIL\n");
    void* zw = VmmOdmapujStroneJadraGlobalnie(reinterpret_cast<void*>(va));
    if (zw) ZwolnijRamke(zw);
    SerialLog(t1 && po_invlpg ? "[SONDA-TLB] KONIEC WYNIK=OK\n" : "[SONDA-TLB] KONIEC WYNIK=FAIL\n");
}

/* etap 1: lisc .text W=1, PDE nadrzedny W=0 (efektywnie NIE zapisywalne - audytor ma raportowac 0 B);
 * etap 2: lisc .text W=1 przy W=1 wyzej (audytor ma raportowac W+X nadzorcy 4096 B i alias kodu);
 * etap 3: dziedziczenie - lista przestrzeni, w ktorych lisc jest zmutowany (nowe klony) do audytu;
 * etap 0: wycofanie we wszystkich przestrzeniach (baza + klony). */
extern "C" void vmm_test_mutacja_4cd(int etap) {
    uint64_t* baza = bazowe_pml4_jadra;
    if (!g_mut_va) g_mut_va = reinterpret_cast<uint64_t>(&sonda_wx_ofiara) & ~0xFFFULL;
    uint64_t* lisc = wskaznik_liscia_4k(baza, g_mut_va, nullptr);
    uint64_t* pde = wpis_pd(baza, g_mut_va);
    if (!lisc || !pde) { SerialLog("[SONDA-WX] mutacja: brak wpisow WYNIK=FAIL\n"); return; }
    if (!g_mut_lisc) { g_mut_lisc = *lisc; g_mut_pde = *pde; }
    if (etap == 1) { *lisc = g_mut_lisc | PTE_WRITE; *pde = g_mut_pde & ~uint64_t(PTE_WRITE); }
    else if (etap == 2) { *lisc = g_mut_lisc | PTE_WRITE; *pde = g_mut_pde; }
    else if (etap == 0) {
        *lisc = g_mut_lisc; *pde = g_mut_pde;
        uint64_t* cele[1 + VMM_MAKS_PRZESTRZENI];
        const size_t n = g_rejestr_przestrzeni.cele(baza, cele, sizeof(cele) / sizeof(cele[0]));
        for (size_t i = 0; i < n; ++i) {
            uint64_t* l = wskaznik_liscia_4k(cele[i], g_mut_va, nullptr);
            if (l && zmutowany(*l)) *l = g_mut_lisc;
        }
    }
    uniewaznij_2mib(g_mut_va);
    if (etap == 1) { log_cr3("MUTACJA-1 aktywna (lisc W=1, PDE W=0)", baza); czekaj_s(300); }
    else if (etap == 2) { log_cr3("MUTACJA-2 aktywna (lisc W=1)", baza); czekaj_s(300); }
    else if (etap == 3) {
        uint64_t* cele[1 + VMM_MAKS_PRZESTRZENI];
        const size_t n = g_rejestr_przestrzeni.cele(baza, cele, sizeof(cele) / sizeof(cele[0]));
        unsigned k = 0;
        for (size_t i = 0; i < n; ++i) {
            if (cele[i] == baza) continue;
            uint64_t* l = wskaznik_liscia_4k(cele[i], g_mut_va, nullptr);
            if (l && zmutowany(*l) && k == 0) { log_cr3("MUTACJA-3 klon odziedziczyl", cele[i]); ++k; czekaj_s(300); }
        }
        if (!k) SerialLog("[SONDA-WX] MUTACJA-3 brak klonu z odziedziczonym lisciem\n");
    } else { log_cr3("MUTACJA-KONIEC wycofana", baza); czekaj_s(300); }
}
#endif

#if defined(BURSZTYN_TEST_WX) && BURSZTYN_TEST_WX && defined(BURSZTYN_TEST_4CS2) && BURSZTYN_TEST_4CS2
/* =========================================================================
 * FAZA 4C-S2 - WYLACZNIE WARIANT TESTOWY (BURSZTYN_TEST_WX=1 + BURSZTYN_TEST_4CS2=1): sprzetowe egzekwowanie
 * fizycznego W^X ramek kodu aplikacji. Wszystkie zapisy kontrolne trafiaja w RAMKE OFIARNA (wlasna ramka strefy kodu,
 * zmapowana U+X tylko w przestrzeniach ofiarnych bez procesu) - zawodna ochrona nie zmieni kodu zadnej aplikacji.
 * Wyjatki obsluguje ten sam hak co 4C-S (vmm_sonda_obsluz): wektor, kod bledu, CR2, wznowienie za instrukcja.
 * ========================================================================= */
namespace {
int g4_ok = 0, g4_bledy = 0;
void w4(bool ok, const char* nazwa) {
    char b[200]; size_t n = 0;
    auto t = [&](const char* x) { while (*x && n + 1 < sizeof b) b[n++] = *x++; };
    t("[SONDA-4CS2] "); t(nazwa); t(ok ? " WYNIK=OK\n" : " WYNIK=FAIL\n");
    b[n] = 0;
    SerialLog(b);
    if (ok) ++g4_ok; else ++g4_bledy;
}
bool trafiona(uint64_t kod, uint64_t cr2) {
    return g_sonda.trafiona && g_sonda.wektor == 14 && g_sonda.kod == kod && g_sonda.cr2 == cr2;
}
void z4(uint64_t a, uint64_t kod, const char* nazwa) {   // zapis kontrolny: oczekiwany #PF z kodem `kod`
    zapis(a);
    sonda_log(nazwa, 14, kod, a);
    w4(trafiona(kod, a), nazwa);
}
uint64_t hhdm(void* pa) { return BAZA_MAPOWANIA_FIZYCZNEGO + reinterpret_cast<uint64_t>(pa); }
bool tozsamosc_w(uint64_t* pml4, void* pa) {   // czy pod VA == PA stoi alias nadzorcy tej ramki
    const uint64_t a = reinterpret_cast<uint64_t>(pa);
    const uint64_t e = VmmDiagWpisLiscia(pml4, a);
    return a < (1ULL << 32) && (e & PTE_PRESENT) && !(e & PTE_USER) && (e & MASKA_ADRESU_4K) == a;
}
uint64_t va_testowe() {   // wolne VA uzytkownika w bazie (wiec i w swiezym klonie), powyzej identity-mapy
    for (uint64_t va = 0x0000000500000000ULL; va < 0x0000000600000000ULL; va += 0x10000000ULL)
        if (VmmZakresWolnyWBazie(va, va + 0x2000)) return va;
    return 0;
}
void log_liczby(const char* tekst, const uint64_t* v, size_t n) {
    char b[240]; size_t k = 0;
    auto t = [&](const char* x) { while (*x && k + 1 < sizeof b) b[k++] = *x++; };
    auto d = [&](uint64_t z) { char c[24]; int m = 0; do { c[m++] = char('0' + z % 10); z /= 10; } while (z); while (m && k + 1 < sizeof b) b[k++] = c[--m]; };
    t("[SONDA-4CS2] "); t(tekst);
    for (size_t i = 0; i < n; ++i) { t(i ? "," : " "); d(v[i]); }
    t("\n"); b[k] = 0;
    SerialLog(b);
}
void log_stat(const char* tekst) {
    /* Kolejnosc: regiony, zapieczetowane, pieczecie, odpieczetowania, porazki_pieczetowania, kwarantanna,
     * odmowy_mapowan, odmowy_pmm, tablice_przydzielone, tablice_zwolnione, wolne_ramki_pmm. */
    uint64_t st[10];
    VmmDiagStatystykiRamekKodu(st);
    const uint64_t v[11] = {st[0], st[1], st[2], st[3], st[4], st[5], st[6], st[7], st[8], st[9], pmm_pobierz_wolne_ramki()};
    char b[120]; size_t k = 0;
    for (const char* x = tekst; *x && k + 1 < sizeof b; ++x) b[k++] = *x;
    for (const char* x = " stat="; *x && k + 1 < sizeof b; ++x) b[k++] = *x;
    b[k] = 0;
    log_liczby(b, v, 11);
}
} // namespace

/* Sondy N1..N12 (kolejnosc = cykl zycia ramki). */
extern "C" void vmm_test_4cs2_sondy() {
    SerialLog("[SONDA-4CS2] start: fizyczne W^X ramek kodu aplikacji (ramka ofiarna)\n");
    log_stat("stan poczatkowy");
    uint64_t* const baza = bazowe_pml4_jadra;
    uint64_t* const biezace = static_cast<uint64_t*>(PobierzAktualnePML4());
    const uint64_t VA = va_testowe();
    uint64_t* A = static_cast<uint64_t*>(UtworzPrzestrzenAdresowaProcesu());
    w4(A && VA, "N0 przestrzen ofiarna A i wolne VA uzytkownika");
    if (!A || !VA) return;
    void* zwykla = ZaalokujRamke();
    w4(zwykla && !VmmMapujNowaStroneWPrzestrzeniProcesu(A, reinterpret_cast<void*>(VA), zwykla, false, true),
       "N1 U+X zwyklej (niezapieczetowanej) ramki: odmowa");
    w4(zwykla && !VmmZapieczetujRamkeKodu(zwykla), "N1 pieczetowanie ramki spoza INICJALIZACJA: odmowa");
    void* f = VmmZaalokujRamkeKodu();
    w4(f && VmmDiagStanRamkiKodu(f) == 1, "N2 ramka strefy kodu w stanie INICJALIZACJA");
    if (!f) return;
    // Inicjalizacja: zapis przez HHDM dziala, wykonanie przez kazdy alias - NX (#PF 0x11).
    zapis(hhdm(f));
    w4(!g_sonda.trafiona, "N2 INICJALIZACJA: zapis przez HHDM dozwolony");
    volatile uint8_t* h = reinterpret_cast<volatile uint8_t*>(hhdm(f));
    h[0] = 0xFF; h[1] = 0xE0;                                    // jmp *%rax - brak wyjatku wraca do etykiety
    skok(hhdm(f));
    sonda_log("N2 INICJALIZACJA: wykonanie przez HHDM", 14, 0x11, hhdm(f));
    w4(trafiona(0x11, hhdm(f)), "N2 INICJALIZACJA: wykonanie przez HHDM = NX");
    if (tozsamosc_w(biezace, f)) {
        skok(reinterpret_cast<uint64_t>(f));
        sonda_log("N2 INICJALIZACJA: wykonanie przez tozsamosc", 14, 0x11, reinterpret_cast<uint64_t>(f));
        w4(trafiona(0x11, reinterpret_cast<uint64_t>(f)), "N2 INICJALIZACJA: wykonanie przez tozsamosc = NX");
    }
    w4(!VmmMapujNowaStroneWPrzestrzeniProcesu(A, reinterpret_cast<void*>(VA), f, false, true),
       "N3 U+X przed zakonczeniem pieczetowania: odmowa");
    w4(VmmZapieczetujRamkeKodu(f) && VmmDiagStanRamkiKodu(f) == 3, "N4 pieczetowanie (ZAPIECZETOWANA)");
    w4(!VmmZapieczetujRamkeKodu(f), "N4 ponowne pieczetowanie: odmowa");
    const uint64_t eh = VmmDiagWpisLiscia(baza, hhdm(f));
    w4((eh & PTE_PRESENT) && !(eh & PTE_WRITE) && (eh & PTE_NX), "N4 lisc HHDM: R+NX");
    z4(hhdm(f), 0x3, "N5 zapis nadzorcy przez HHDM zapieczetowanej ramki");
    const bool tozs = tozsamosc_w(biezace, f);
    w4(tozs || reinterpret_cast<uint64_t>(f) >= (1ULL << 32), "N6 alias tozsamosci obecny w biezacej przestrzeni");
    if (tozs) z4(reinterpret_cast<uint64_t>(f), 0x3, "N6 zapis nadzorcy przez tozsamosc zapieczetowanej ramki");
    const uint64_t VO = ZarezerwowaneVA::VMM_SAMOTEST_NISKIE_START;
    w4(!ZmapujStrone64Sprawdzona(reinterpret_cast<void*>(VO), f, VMM_FLAGA_OBECNA | VMM_FLAGA_ZAPIS | VMM_FLAGA_NX) &&
       !ZmapujStrone64Sprawdzona(reinterpret_cast<void*>(VO), f, VMM_FLAGA_OBECNA | VMM_FLAGA_NX) &&
       VmmDiagWpisLiscia(biezace, VO) == 0, "N7 okno tymczasowe nadzorcy (RW i RO) dla zapieczetowanej ramki: odmowa");
    w4(!VmmMapujNowaStroneWPrzestrzeniProcesu(A, reinterpret_cast<void*>(VA), f, true, false) &&
       !VmmMapujNowaStroneWPrzestrzeniProcesu(A, reinterpret_cast<void*>(VA), f, false, false),
       "N7 mapowanie uzytkownika RW / RO-NX zapieczetowanej ramki: odmowa");
    w4(VmmMapujNowaStroneWPrzestrzeniProcesu(A, reinterpret_cast<void*>(VA), f, false, true) &&
       VmmDiagStanRamkiKodu(f) == (3 | (1 << 3)), "N8 U+X zapieczetowanej ramki w A (odwolania=1)");
    w4(!VmmZwolnijRamkeKodu(f) && VmmDiagStanRamkiKodu(f) == (3 | (1 << 3)),
       "N9 przywrocenie zapisu przy aktywnym mapowaniu wykonywalnym: odmowa");
    const uint64_t wolne0 = pmm_pobierz_wolne_ramki();
    ZwolnijRamke(f);
    w4(pmm_pobierz_wolne_ramki() == wolne0 && VmmDiagStanRamkiKodu(f) == (3 | (1 << 3)),
       "N9 PMM odmawia zwrotu zapieczetowanej ramki (straznik)");
    z4(hhdm(f), 0x3, "N9 po odmowie PMM ramka nadal chroniona (HHDM)");
    // Wspoldzielenie przez druga przestrzen + przelaczenie kontekstu.
    uint64_t* B = static_cast<uint64_t*>(UtworzPrzestrzenAdresowaProcesu());
    w4(B && VmmMapujNowaStroneWPrzestrzeniProcesu(B, reinterpret_cast<void*>(VA), f, false, true) &&
       VmmDiagStanRamkiKodu(f) == (3 | (2 << 3)), "N10 wspoldzielenie: U+X w B (odwolania=2)");
    if (B) {
        const StanPrzerwan irq = wylacz_przerwania();
        UstawPrzestrzenAdresowa(B);
        const bool tozs_b = tozsamosc_w(B, f);
        zapis(hhdm(f));
        const bool h_b = trafiona(0x3, hhdm(f));
        bool t_b = true;
        if (tozs_b) { zapis(reinterpret_cast<uint64_t>(f)); t_b = trafiona(0x3, reinterpret_cast<uint64_t>(f)); }
        UstawPrzestrzenAdresowa(biezace);
        przywroc_przerwania(irq);
        w4(h_b, "N11 po przelaczeniu CR3 na B: zapis przez HHDM = #PF 0x3");
        w4(t_b, tozs_b ? "N11 po przelaczeniu CR3 na B: zapis przez tozsamosc = #PF 0x3"
                       : "N11 po przelaczeniu CR3 na B: brak aliasu tozsamosci (strona uzytkownika / brak)");
        ZniszczPrzestrzenAdresowaProcesu(B);
        w4(VmmDiagStanRamkiKodu(f) == (3 | (1 << 3)), "N11 zniszczenie B: odwolania=1, ramka nadal zapieczetowana");
        z4(hhdm(f), 0x3, "N11 po zniszczeniu B zapis przez HHDM nadal zablokowany");
    }
    ZniszczPrzestrzenAdresowaProcesu(A);
    const uint64_t eh2 = VmmDiagWpisLiscia(baza, hhdm(f));
    w4(VmmDiagStanRamkiKodu(f) == 0 && (eh2 & PTE_WRITE) && (eh2 & PTE_NX),
       "N12 zniszczenie ostatniej przestrzeni: odpieczetowanie (ZWYKLA, HHDM RW+NX)");
    // Ponowne uzycie tej samej ramki jako zwyklych danych: zapis dziala, wykonanie nadal NX.
    void* r = ZaalokujRamkeWZakresie(reinterpret_cast<uint64_t>(f), reinterpret_cast<uint64_t>(f) + 4096);
    w4(r == f, "N12 ramka wrocila do PMM i zostala ponownie przydzielona");
    if (r == f) {
        zapis(hhdm(f));
        w4(!g_sonda.trafiona, "N12 ponowne uzycie: zapis przez HHDM dozwolony");
        if (tozsamosc_w(biezace, f)) {
            zapis(reinterpret_cast<uint64_t>(f));
            w4(!g_sonda.trafiona, "N12 ponowne uzycie: zapis przez tozsamosc dozwolony");
        }
        h[0] = 0xFF; h[1] = 0xE0;
        skok(hhdm(f));
        w4(trafiona(0x11, hhdm(f)), "N12 ponowne uzycie: wykonanie przez HHDM = NX");
        ZwolnijRamke(f);
    }
    // N13 (Faza 4C-S2-K15): kontrolowana niespojnosc - obcy lisc U+W+NX TEJ SAMEJ ramki pod VA == PA w zywej
    // przestrzeni C (surowy wpis pod BlokadaVMM, wylacznie jadro diagnostyczne). Oczekiwane: pieczetowanie odrzucone
    // PRZED modyfikacja aliasow (HHDM nadal RW+NX), KWARANTANNA, zwolnienie odrzucone (ramka nie wraca do PMM).
    {
        uint64_t* C = static_cast<uint64_t*>(UtworzPrzestrzenAdresowaProcesu());
        void* g = C ? VmmZaalokujRamkeKodu() : nullptr;
        const uint64_t pg = reinterpret_cast<uint64_t>(g);
        uint64_t oryg = 0;
        bool wstrzyk = false;
        if (C && g) {
            BlokadaVMM blokada;
            uint64_t* l = wskaznik_liscia_4k(C, pg, nullptr);
            if (l && (*l & PTE_PRESENT) && !(*l & PTE_USER) && (*l & MASKA_ADRESU_4K) == pg) {
                oryg = *l;
                *l = pg | PTE_PRESENT | PTE_USER | PTE_WRITE | PTE_NX;
                wstrzyk = true;
            }
        }
        w4(wstrzyk, "N13 obcy lisc U+W ramki pod VA == PA w zywej przestrzeni C (wstrzykniety)");
        if (wstrzyk) {
            w4(!VmmZapieczetujRamkeKodu(g) && VmmDiagStanRamkiKodu(g) == 5, "N13 pieczetowanie odrzucone: KWARANTANNA");
            const uint64_t eg = VmmDiagWpisLiscia(baza, hhdm(g));
            w4((eg & PTE_PRESENT) && (eg & PTE_WRITE) && (eg & PTE_NX), "N13 odmowa przed modyfikacja: HHDM nadal RW+NX");
            w4(VmmDiagWpisLiscia(C, pg) == (pg | PTE_PRESENT | PTE_USER | PTE_WRITE | PTE_NX),
               "N13 obcy lisc nietkniety przez transakcje");
            const uint64_t wolne = pmm_pobierz_wolne_ramki();
            w4(!VmmZwolnijRamkeKodu(g) && pmm_pobierz_wolne_ramki() == wolne && VmmDiagStanRamkiKodu(g) == 5,
               "N13 zwolnienie odrzucone: ramka zatrzymana (nie wraca do PMM)");
            BlokadaVMM blokada;
            uint64_t* l = wskaznik_liscia_4k(C, pg, nullptr);
            if (l) { *l = oryg; uniewaznij_tlb(pg); }
        }
        if (C) ZniszczPrzestrzenAdresowaProcesu(C);
        if (wstrzyk) w4(VmmDiagStanRamkiKodu(g) == 5, "N13 po zniszczeniu C ramka nadal w kwarantannie");
    }
    if (zwykla) ZwolnijRamke(zwykla);
    log_stat("stan koncowy");
    char b[96] = "[SONDA-4CS2] KONIEC ok=";
    size_t n = 23;
    auto d = [&](int z) { char c[12]; int k = 0; do { c[k++] = char('0' + z % 10); z /= 10; } while (z); while (k) b[n++] = c[--k]; };
    d(g4_ok);
    const char* s2 = " bledy=";
    while (*s2) b[n++] = *s2++;
    d(g4_bledy);
    b[n++] = '\n';
    b[n] = 0;
    SerialLog(b);
}

/*
 * Kontrole negatywne audytu globalnego (runner: --audyt ... --audyt-globalny --audyt-nmi). Ramka ofiarna S zmapowana
 * U+X w przestrzeni ofiarnej. etap 1: stan czysty (oczekiwane 0 B); etap 2: W=1 w lisciu HHDM ramki (oczekiwane 4096 B,
 * rodzaj HHDM); etap 3: HHDM przywrocony, W=1 w lisciu tozsamosci ramki WYLACZNIE w przestrzeni bazowej (audyt
 * per-CR3 przestrzeni ofiarnej: 0 B; globalny: 4096 B miedzy przestrzeniami); etap 4: wycofanie (0 B); etap 0: sprzatanie.
 * Mutacje dotycza bitu W aliasu - zaden zapis do ramki nie jest wykonywany.
 */
namespace { uint64_t* g4_s = nullptr; void* g4_f = nullptr; }
extern "C" void vmm_test_4cs2_audyt(int etap) {
    uint64_t* baza = bazowe_pml4_jadra;
    if (etap == 1) {
        const uint64_t VA = va_testowe();
        g4_s = static_cast<uint64_t*>(UtworzPrzestrzenAdresowaProcesu());
        g4_f = VmmZaalokujRamkeKodu();
        const bool ok = g4_s && g4_f && VA && VmmZapieczetujRamkeKodu(g4_f) &&
                        VmmMapujNowaStroneWPrzestrzeniProcesu(g4_s, reinterpret_cast<void*>(VA), g4_f, false, true);
        w4(ok, "A1 ramka ofiarna zapieczetowana i zmapowana U+X w przestrzeni ofiarnej");
        log_cr3("4CS2-AUDYT-1 stan czysty", g4_s);
        czekaj_s(300);
        return;
    }
    if (!g4_s || !g4_f) return;
    const uint64_t pa = reinterpret_cast<uint64_t>(g4_f);
    if (etap == 2 || etap == 3 || etap == 4) {
        BlokadaVMM blokada;
        uint64_t* lh = wskaznik_liscia_4k(baza, hhdm(g4_f), nullptr);
        uint64_t* lt = wskaznik_liscia_4k(baza, pa, nullptr);
        if (lh) { if (etap == 2) *lh |= PTE_WRITE; else *lh &= ~uint64_t(PTE_WRITE); }
        if (lt && (*lt & MASKA_ADRESU_4K) == pa && !(*lt & PTE_USER)) {
            if (etap == 3) *lt |= PTE_WRITE; else *lt &= ~uint64_t(PTE_WRITE);
        }
        uniewaznij_tlb(hhdm(g4_f));
        uniewaznij_tlb(pa);
    }
    if (etap == 2) { log_cr3("4CS2-AUDYT-2 HHDM W=1", g4_s); czekaj_s(300); }
    else if (etap == 3) { log_cr3("4CS2-AUDYT-3 tozsamosc W=1 tylko w bazie", g4_s); czekaj_s(300); }
    else if (etap == 4) { log_cr3("4CS2-AUDYT-4 wycofane", g4_s); czekaj_s(300); }
    else if (etap == 0) {
        ZniszczPrzestrzenAdresowaProcesu(g4_s);
        w4(VmmDiagStanRamkiKodu(g4_f) == 0, "A0 sprzatanie: ramka ofiarna odpieczetowana i zwrocona");
        g4_s = nullptr;
        g4_f = nullptr;
    }
}

/* Statystyki dla stresu cyklu zycia (kernel.cpp) i znacznik audytu globalnego z synchronizacja NMI. */
extern "C" void vmm_test_4cs2_stat(const char* tekst) { log_stat(tekst); }
extern "C" void vmm_test_4cs2_audyt_kamien(const char* tekst) { log_cr3(tekst, bazowe_pml4_jadra); czekaj_s(300); }
#endif
