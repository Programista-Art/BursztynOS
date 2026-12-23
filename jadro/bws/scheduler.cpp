/*
 * Bursztyn OS - scheduler Round-Robin
 *
 * Odpowiada za:
 *  - tablice procesow,
 *  - wybor kolejnego procesu GOTOWEGO,
 *  - zapis/odtworzenie kernel_rsp,
 *  - przelaczanie CR3,
 *  - aktualizacje TSS.rsp0 oraz stosu SYSCALL,
 *  - asynchroniczne oczekiwanie na zdarzenia myszy,
 *  - timeout oczekiwania na mysz,
 *  - wykrywanie uruchomionej instancji programu,
 *  - odroczone zwalnianie zasobow zakonczonych procesow.
 *
 * WAZNE:
 * PrzelaczKontekst() jest wywolywane przez dispatcher IDT dopiero po
 * wyslaniu EOI Local APIC. Kod przerwania nastepnie ustawia RSP na wartosc
 * zwrocona przez scheduler i wykonuje iretq.
 *
 * Scheduler nie przelacza procesu w srodku zwyklego SYSCALL. BWS38
 * oraz jawne oczekiwania sieciowe sa wyjatkami: HLT i timer buduja rame
 * RejestryStanowe na prywatnym stosie, a idt.cpp wznawia syscall po wakeup.
 */

#include "scheduler.h"
extern "C" bool pcm_posprzataj_proces(uint32_t, uint64_t) __attribute__((weak));
#include "idt.h"
#include "punkt_zwrotu_syscalla.h"
#include "zakonczenie_procesu.h"
#include "sprzatanie_procesu.h"
#include "rozliczanie_cpu.h"
#include "procesy_migawka.h"
#include "fpu.h"
#include "gui_runtime_diag.h"
#include "pzb.h"
#include "pamiec.h"
#include "heap.h"
#include "stos_jadra.h"
#include "grafika.h"
#include "hpet.h"
#include "sterowniki/dzwiek/hda_praca_odroczona.h"
#include "jadro/dzwiek/pcm_sched_diag.h"

#ifdef BURSZTYN_DIAG_PROC_LIFECYCLE
extern void klog_serial(const char*);
extern "C" uint64_t pmm_pobierz_wolne_ramki();
#endif
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifndef BURSZTYN_DIAG_BOOT
#define BURSZTYN_DIAG_BOOT 0
#endif

/* =========================================================================
 * ZGODNOSC KONFIGURACJI
 * ========================================================================= */

static_assert(
    MAKS_PROCESOW == PZB_MAKS_PROCESOW,
    "scheduler.h i pzb.h maja rozne limity procesow"
);

/* =========================================================================
 * GLOBALNY STAN SCHEDULERA
 * ========================================================================= */

proces_t tablica_procesow[MAKS_PROCESOW] = {};

int aktualny_pid = -1;

bool wielozadaniowosc_aktywna = false;

/*
 * Event counter myszy.
 *
 * Wartosci zaczynamy od 1, aby 0 moglo pozostac naturalna wartoscia
 * niezainicjalizowanych snapshotow.
 */
volatile uint64_t globalne_zdarzenia_myszy = 1;

uint64_t ostatnie_zdarzenie_myszy_procesu[
    MAKS_PROCESOW
] = {};

/*
 * Monotoniczny licznik wywolan planisty przez timer.
 * Nie jest to czas w milisekundach - dopoki timer APIC nie jest
 * skalibrowany, jednostka pozostaje "tickiem schedulera".
 */
static uint64_t licznik_tykniec_zegara = 0;
static uint64_t licznik_irq_timera = 0;
static uint64_t g_liczba_ticktow_odroczonych = 0;   // tiki, ktore trafily w Ring 0 (bez PrzelaczKontekst)
static uint64_t licznik_przelaczen_kontekstu = 0;
static uint64_t licznik_wybudzen_event = 0;
static bool jawne_czekanie_sieci[MAKS_PROCESOW]{};
static int g_rr_powrot_po_boost = -1;

static inline uint64_t pcm_sched_now(int pid) {
    return (pid > 0 && PcmSchedDiag::is_tracked(static_cast<uint32_t>(pid)) && hpet_dostepny())
        ? czas_monotoniczny_ns() : 0;
}

/*
 * Menedzer zadan: rozliczanie czasu CPU (rozliczanie_cpu.h) i tozsamosc slotu.
 * Generacja jest globalnie monotoniczna (64 bity - nie zawija sie w praktyce)
 * i nadawana przy KAZDEJ rezerwacji slotu przez loader, wiec para
 * (pid, generacja) jednoznacznie wskazuje jeden proces takze po ponownym
 * uzyciu PID. Stan zmieniany wylacznie z wylaczonymi przerwaniami.
 */
static_assert(RozliczanieCpu::MAKS == MAKS_PROCESOW, "rozliczanie CPU: rozmiar tablicy procesow");
static RozliczanieCpu::Stan g_rozliczanie_cpu;
static uint64_t g_generacja_procesu[MAKS_PROCESOW] = {};
static uint64_t g_czas_startu_procesu[MAKS_PROCESOW] = {};
static uint64_t g_nastepna_generacja = 1;
extern "C" uint32_t timer_scheduler_hz();

/*
 * Stary kod wybudzal wszystkie procesy myszy co 20 tickow.
 * Zachowujemy podobna semantyke jako indywidualny timeout procesu.
 */
static constexpr uint64_t TIMEOUT_MYSZY_TICKI = 20ULL;

static uint64_t termin_wybudzenia_myszy[
    MAKS_PROCESOW
] = {};

static uint64_t termin_wybudzenia_zdarzenia[
    MAKS_PROCESOW
] = {};
static bool wygasl_timeout_zdarzenia[MAKS_PROCESOW] = {};

namespace {
/* Burst klawiatury nie moze konkurowac z gestem myszy o 31 slotow. Ruch i
 * timer sa koalescowane, a 127 wpisow daje zapas dla zdarzen krawedziowych
 * podczas kosztownego redraw aplikacji Ring 3. */
constexpr uint32_t ROZMIAR_KOLEJKI_ZDARZEN = 128;
struct KolejkaZdarzen {
    bws_zdarzenie wpisy[ROZMIAR_KOLEJKI_ZDARZEN];
    uint32_t glowa;
    uint32_t ogon;
    uint64_t przepelnienia;
};
KolejkaZdarzen kolejki_zdarzen[MAKS_PROCESOW] = {};
}

/* =========================================================================
 * POLACZENIE Z TSS / SYSCALL / VMM
 * ========================================================================= */

extern "C" void ustaw_stos_jadra_tss(
    uint64_t rsp0
);

extern uint64_t bezpieczny_stos_jadra;

/*
 * Hook istnieje w poprawionym vmm.cpp.
 *
 * Weak pozostawia scheduler kompatybilny z wersja VMM bez tego API.
 * Brak hooka oznacza wyciek tablic stron po zakonczeniu procesu, ale nie
 * ryzykujemy zwolnienia pamieci niewlasciwym mechanizmem.
 */
extern "C" void ZniszczPrzestrzenAdresowaProcesu(
    void* pml4
) __attribute__((weak));

/* Faza 6-S.4: zniszczenie z jawnym wynikiem (0 zniszczona, 1 aktywna, 2 niepoprawna, 3 VMM niegotowy). */
extern "C" int VmmZniszczPrzestrzenProcesuSprawdzona(void* pml4) __attribute__((weak));

extern "C" void bws_nowoczesne_posprzataj_proces(
    int pid,
    bool aktywny_cr3
) __attribute__((weak));

/* Faza 6-S.4 (F6): usuniecie lisci SHM z (nieaktywnej) przestrzeni procesu przed zwolnieniem referencji. */
extern "C" bool bws_nowoczesne_odmapuj_shm_procesu(int pid, void* przestrzen) __attribute__((weak));

/*
 * Kompozytor eksportuje usun_warstwe z linkowaniem C++ (skladacz_obrazu.h). Dawna deklaracja extern "C" nigdy sie
 * nie rozwiazywala (slaby symbol = nullptr), wiec proces zakonczony z zewnatrz (BWS 97/104, eskalacja okien
 * podrzednych) zostawial warstwe okna: zamrozone, niezamykalne okno na pasku zadan i niezwolniony bufor warstwy.
 */
void usun_warstwe(
    int pid
) __attribute__((weak));

uint64_t skladacz_obrazu_bajty_warstwy(int pid) __attribute__((weak));

/* Powiadomienie Menedzera Okien o zamknieciu okna (jak przy zwyklym wyjsciu BWS 32); kolejka zdarzen jest bezpieczna z IRQ. */
extern "C" void bws_gui_powiadom_lifecycle(
    uint32_t typ,
    int pid
) __attribute__((weak));

extern "C" void bws_gui_usun_stan_procesu(
    int pid
) __attribute__((weak));

/* Okna podrzedne: zakonczenie wlasciciela konczy dzieci, zakonczenie dziecka oddaje fokus wlascicielowi. */
extern "C" void okna_podrzedne_przed_sprzataniem(
    int pid
) __attribute__((weak));
extern "C" void okna_podrzedne_tick() __attribute__((weak));

extern "C" void bws_gui_zwolnij_mysz_procesu(
    int pid
) __attribute__((weak));

/* =========================================================================
 * POMOCNICZE OPERACJE CPU
 * ========================================================================= */

namespace {

struct StanPrzerwan {
    uint64_t rflags;
};

static inline StanPrzerwan zapisz_i_wylacz_przerwania() {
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

static inline uint64_t odczytaj_cr3() {
    uint64_t cr3 = 0;

    asm volatile(
        "mov %%cr3, %0"
        : "=r"(cr3)
        :
        : "memory"
    );

    /*
     * Dolne 12 bitow to flagi/PCID, nie adres PML4.
     */
    return cr3 &
           0x000FFFFFFFFFF000ULL;
}

static inline int odczytaj_stan_procesu(
    const proces_t& proces
) {
    return __atomic_load_n(
        &proces.stan,
        __ATOMIC_ACQUIRE
    );
}

static inline void ustaw_stan_procesu(
    proces_t& proces,
    int stan
) {
#if BURSZTYNDIAGGUIRUNTIME
    if(stan!=PROCES_GOTOWY && aktualny_pid>=0 && aktualny_pid<int(MAKS_PROCESOW) &&
       &proces==&tablica_procesow[aktualny_pid])gui_perf_block(aktualny_pid);
#endif
    __atomic_store_n(
        &proces.stan,
        stan,
        __ATOMIC_RELEASE
    );
}

static inline bool pid_poprawny(
    int pid
) {
    return
        pid >= 0 &&
        pid < MAKS_PROCESOW;
}

static inline bool pid_uzytkownika(
    int pid
) {
    return
        pid > 0 &&
        pid < MAKS_PROCESOW;
}

static bool cr3_poprawne(
    uint64_t cr3
) {
    return
        cr3 != 0 &&
        (cr3 & 0xFFFULL) == 0;
}

static bool stos_jadra_procesu_poprawny(
    const proces_t& proces
) {
    if (proces.szczyt_stosu_jadra == 0) {
        return false;
    }

    if ((proces.szczyt_stosu_jadra &
         0xFULL) != 0) {
        return false;
    }

    /*
     * PID 0 korzysta z bootowego stosu jadra i nie ma koniecznie
     * baza_stosu_jadra zaalokowanej przez heap.
     */
    if (proces.pid == 0) {
        return true;
    }

    if (proces.baza_stosu_jadra == 0 ||
        proces.szczyt_stosu_jadra <=
            proces.baza_stosu_jadra) {

        return false;
    }

    if (proces.kernel_rsp <
            proces.baza_stosu_jadra ||
        proces.kernel_rsp >=
            proces.szczyt_stosu_jadra) {

        return false;
    }

    return true;
}

static bool proces_moze_byc_uruchomiony(
    int pid
) {
    if (!pid_poprawny(pid)) {
        return false;
    }

    const proces_t& proces =
        tablica_procesow[pid];

    if (odczytaj_stan_procesu(proces) !=
        PROCES_GOTOWY) {

        return false;
    }

    if (proces.kernel_rsp == 0) {
        return false;
    }

    if (!cr3_poprawne(
            proces.cr3)) {

        return false;
    }

    if (!stos_jadra_procesu_poprawny(
            proces)) {

        return false;
    }

    if (pid_uzytkownika(pid)) {
        if (!proces.przestrzen_adresowa) {
            return false;
        }

        if (proces.poziom_zaufania >
            PZB_MAX_POZIOM) {

            return false;
        }
    }

    return true;
}

/* =========================================================================
 * SCIEZKI PROCESOW
 * ========================================================================= */

static bool sciezki_rowne(
    const char* a,
    const char* b
) {
    if (!a || !b) {
        return false;
    }

    for (size_t i = 0;
         i <
            static_cast<size_t>(
                PZB_DLUGOSC_SCIEZKI_PROCESU);
         ++i) {

        const char ca = a[i];
        const char cb = b[i];

        if (ca != cb) {
            return false;
        }

        if (ca == '\0') {
            return true;
        }
    }

    /*
     * Brak NUL w buforze procesu oznacza uszkodzony deskryptor.
     */
    return false;
}

static bool sciezka_wejsciowa_poprawna(
    const char* sciezka
) {
    if (!sciezka) {
        return false;
    }

    for (size_t i = 0;
         i <
            static_cast<size_t>(
                PZB_DLUGOSC_SCIEZKI_PROCESU);
         ++i) {

        if (sciezka[i] == '\0') {
            return i != 0;
        }
    }

    /*
     * Nie obcinamy dlugiej sciezki po cichu.
     */
    return false;
}

/* =========================================================================
 * TIMEOUTY MYSZY
 * ========================================================================= */

static bool tick_osiagnal_termin(
    uint64_t teraz,
    uint64_t termin
) {
    /*
     * Porownanie odporne na zawiniecie uint64_t, jezeli timeout jest
     * znacznie mniejszy niz 2^63 tickow.
     */
    return
        static_cast<int64_t>(
            teraz - termin) >= 0;
}

static void obsluz_timeouty_myszy() {
    for (int pid = 1;
         pid < MAKS_PROCESOW;
         ++pid) {

        proces_t& proces =
            tablica_procesow[pid];
        int stan = odczytaj_stan_procesu(proces);

        if (stan == PROCES_ZABLOKOWANY_MYSZ) {
            const uint64_t termin =
                __atomic_load_n(
                    &termin_wybudzenia_myszy[pid],
                    __ATOMIC_RELAXED
                );

            if (!tick_osiagnal_termin(
                    licznik_tykniec_zegara,
                    termin)) {
                continue;
            }

            ustaw_stan_procesu(
                proces,
                PROCES_GOTOWY
            );
        } else if (stan == PROCES_ZABLOKOWANY_ZDARZENIE) {
            const uint64_t termin =
                __atomic_load_n(
                    &termin_wybudzenia_zdarzenia[pid],
                    __ATOMIC_RELAXED
                );

            if (termin == 0 || !tick_osiagnal_termin(
                    licznik_tykniec_zegara,
                    termin)) {
                continue;
            }

            __atomic_store_n(
                &termin_wybudzenia_zdarzenia[pid],
                0,
                __ATOMIC_RELAXED
            );
            __atomic_store_n(
                &wygasl_timeout_zdarzenia[pid],
                true,
                __ATOMIC_RELEASE
            );

            ustaw_stan_procesu(
                proces,
                PROCES_GOTOWY
            );
            PcmSchedDiag::on_ready(pid, pcm_sched_now(pid), 1);
        }
    }
}

/* =========================================================================
 * ODROCZONE SPRZATANIE PROCESOW
 * ========================================================================= */

/*
 * Stosu Ring 0 nie wolno zwolnic w zakoncz_aktualny_proces(), bo funkcja
 * wykonuje sie wlasnie na tym stosie.
 *
 * Analogicznie PML4 aktualnego procesu nie wolno niszczyc, gdy CR3 nadal
 * na nie wskazuje.
 *
 * Dlatego zasoby sa zapisywane tutaj i zwalniane przy pozniejszym ticku,
 * gdy CPU wykonuje juz inny proces.
 */
struct ZasobyDoZwolnienia {
    void* przestrzen_adresowa;
    void* baza_stosu_jadra;
    bool oczekuje;
    /* Faza 6-S.4: etap sprzatania odroczonego (sprzatanie_procesu.h). blad_terminalny = slot trwale wycofany
     * (zasoby celowo niezwolnione, PID nie wraca do puli); jawny stan, nie ciche skasowanie `oczekuje`. */
    SprzatanieProcesu::Stan etap;
    bool blad_terminalny;
    /* Faza 6-S.5a-LOADER-OWN-FIX (D-1): rekord terminalny rezerwacji loadera (RezerwacjaTerminalna::przejmij).
     * klasa_loadera = 0: rekord nie pochodzi z loadera. Tozsamosc przestrzeni potwierdzona tylko dla klasy Zatrzymana. */
    uint8_t klasa_loadera;
    uint8_t etap_loadera;
    int wynik_vmm;
};

static ZasobyDoZwolnienia zasoby_do_zwolnienia[
    MAKS_PROCESOW
] = {};

#ifdef BURSZTYN_DIAG_PROC_LIFECYCLE
/* Linia "[tag] k1=v1 k2=v2 ..." na porcie szeregowym (wylacznie diagnostyka cyklu zycia procesow). */
static void diag_proc_log(const char* tag, const char* const* klucze, const uint64_t* wartosci, int n) {
    char buf[200]; size_t k = 0;
    auto txt = [&](const char* t) { while (*t && k + 2 < sizeof(buf)) buf[k++] = *t++; };
    auto num = [&](uint64_t v) { char t[24]; int m = 0; do { t[m++] = char('0' + v % 10); v /= 10; } while (v); while (m && k + 2 < sizeof(buf)) buf[k++] = t[--m]; };
    buf[k++] = '['; txt(tag); buf[k++] = ']';
    for (int i = 0; i < n; ++i) { buf[k++] = ' '; txt(klucze[i]); buf[k++] = '='; num(wartosci[i]); }
    buf[k] = 0; klog_serial(buf);
}
static uint64_t diag_proc_czas() { return hpet_dostepny() ? czas_monotoniczny_ns() : 0; }
static int diag_proc_aktywne() { int a = 0; for (int i = 1; i < MAKS_PROCESOW; ++i) if (tablica_procesow[i].stan != PROCES_PUSTY) ++a; return a; }
#endif

/* Faza 6-S.4: log stanu terminalnego poza goraca sciezka timera (bufor nie powieksza ramki przerwania). */
__attribute__((noinline, cold)) static void zglos_blad_terminalny_sprzatania(int pid, SprzatanieProcesu::Etap e) {
    char b[96] = "[SPRZATANIE] BLAD TERMINALNY pid=";
    size_t n = 33;
    b[n++] = char('0' + (pid / 10) % 10); b[n++] = char('0' + pid % 10);
    const char* t = e == SprzatanieProcesu::Etap::Shm ? " etap=shm"
                  : e == SprzatanieProcesu::Etap::Gotowe ? " etap=stos-ring0" : " etap=przestrzen";
    while (*t) b[n++] = *t++;
    t = " - slot wycofany, zasoby niezwolnione\n";
    while (*t && n + 1 < sizeof b) b[n++] = *t++;
    b[n] = 0;
    klog_serial(b);
}

/* LOADER-OWN-FIX (bramka reapera): rekord oczekujacy przy slocie innym niz KONCZACY albo z bledem terminalnym jest
 * niespojny - nie jest upowaznieniem do zwolnienia pamieci. Jeden log na PID (nie co tick); flaga nie jest kasowana,
 * bo taki slot nigdy nie wraca do puli. */
static bool g_niespojnosc_sprzatania_zgloszona[MAKS_PROCESOW] = {};
__attribute__((noinline, cold)) static void zglos_niespojnosc_sprzatania(int pid, int stan, const ZasobyDoZwolnienia& z) {
    if (g_niespojnosc_sprzatania_zgloszona[pid]) return;
    g_niespojnosc_sprzatania_zgloszona[pid] = true;
    char b[160]; size_t n = 0;
    auto txt = [&](const char* t) { while (*t && n + 1 < sizeof b) b[n++] = *t++; };
    auto dec = [&](uint64_t v) { char t[24]; int m = 0; do { t[m++] = char('0' + v % 10); v /= 10; } while (v); while (m && n + 1 < sizeof b) b[n++] = t[--m]; };
    txt("[SPRZATANIE] REKORD NIESPOJNY pid="); dec(static_cast<uint64_t>(pid));
    txt(" gen="); dec(g_generacja_procesu[pid]);
    txt(" stan="); dec(static_cast<uint64_t>(stan));
    txt(z.blad_terminalny ? " blad_terminalny=1" : " blad_terminalny=0");
    txt(" - pominiety, zasoby niezwolnione\n"); b[n] = 0;
    klog_serial(b);
}

static void posprzataj_zakonczone_procesy(
    int pid_biezacy
) {
    const uint64_t biezacy_cr3 =
        odczytaj_cr3();

    for (int pid = 1;
         pid < MAKS_PROCESOW;
         ++pid) {

        if (pid == pid_biezacy) {
            continue;
        }

        ZasobyDoZwolnienia& zasoby =
            zasoby_do_zwolnienia[pid];

        if (!zasoby.oczekuje) {
            continue;
        }

        /*
         * LOADER-OWN-FIX: sprzatane sa wylacznie spojne rekordy oczekujace - slot KONCZACY i brak bledu terminalnego.
         * Kazde legalne ustawienie `oczekuje` (zakoncz_aktualny_proces, zazadaj_zakonczenia_impl) publikuje KONCZACY
         * przy wylaczonych przerwaniach, a blad terminalny zeruje `oczekuje`; inna kombinacja (np. rezerwacja loadera
         * ZABLOKOWANY po odmowie przejecia, z tozsamoscia nowego zasobu w slocie) nie jest zwalniana, czyszczona ani
         * publikowana jako PUSTY. Rekord i slot pozostaja bez zmian.
         */
        const int stan_slotu = odczytaj_stan_procesu(tablica_procesow[pid]);
        if (zasoby.blad_terminalny || stan_slotu != PROCES_KONCZACY) {
            zglos_niespojnosc_sprzatania(pid, stan_slotu, zasoby);
            continue;
        }

        /*
         * Faza 6-S.4 (F6): odroczone sprzatanie jako maszyna stanow (sprzatanie_procesu.h). Kolejnosc ZYWOTNOSCI:
         *   1. BWS/GUI/PCM (jak dotad; PCM moze odroczyc),
         *   2. liscie SHM usuniete z przestrzeni procesu -> dopiero potem referencje (i ewentualnie ramki do PMM),
         *   3. zniszczenie przestrzeni z jawnym wynikiem VMM (wyrejestrowanie -> liscie -> ramki prywatne -> tablice),
         *   4. stos jadra i slot (PID wraca do puli).
         * Wczesniej referencje SHM byly zwalniane bez usuniecia lisci (ramki w PMM nadal zmapowane U w zarejestrowanej
         * przestrzeni), a pominiete zniszczenie przestrzeni i tak konczylo sprzatanie (oczekuje = false).
         */
        struct OpsSprzatania {
            int pid;
            uint64_t biezacy_cr3;
            ZasobyDoZwolnienia& z;
            bool posprzataj_bws() {
                if (okna_podrzedne_przed_sprzataniem)
                    okna_podrzedne_przed_sprzataniem(pid);
                /* Kolejnosc jak w bws_zakoncz_biezacy_proces(): warstwa, powiadomienie WM, stan GUI (fokus nie wraca
                 * do warstwy zakonczonego procesu). Timer wchodzi tu tylko z Ring 3, z bezczynnego PID 0 przy wolnej
                 * blokadzie ekranu albo z jawnych punktow oczekiwania (idt.cpp), wiec blokada ekranu nie jest trzymana. */
                /* Zwykle wyjscie (BWS 32) usunelo juz warstwe i powiadomilo WM - wtedy usun_warstwe nic nie robi
                 * (idempotentne), a powiadomienie nie jest powtarzane. */
                const bool mial_warstwe = skladacz_obrazu_bajty_warstwy && skladacz_obrazu_bajty_warstwy(pid) != 0;
                if (pcm_posprzataj_proces && !pcm_posprzataj_proces(static_cast<uint32_t>(pid),
                        g_generacja_procesu[pid])) return false;
                if (usun_warstwe)
                    usun_warstwe(pid);
                if (mial_warstwe && bws_gui_powiadom_lifecycle)
                    bws_gui_powiadom_lifecycle(BWS_ZDARZENIE_OKNO_ZAMKNIETE, pid);
                if (bws_gui_usun_stan_procesu)
                    bws_gui_usun_stan_procesu(pid);
                if (bws_gui_zwolnij_mysz_procesu)
                    bws_gui_zwolnij_mysz_procesu(pid);
                /* aktywny_cr3 = false: rekordy mapowan SHM NIE sa tu zwalniane (etap Shm ponizej). */
                if (bws_nowoczesne_posprzataj_proces)
                    bws_nowoczesne_posprzataj_proces(pid, false);
                return true;
            }
            bool odmapuj_shm() {
                return !bws_nowoczesne_odmapuj_shm_procesu ||
                       bws_nowoczesne_odmapuj_shm_procesu(pid, z.przestrzen_adresowa);
            }
            void* przestrzen() { return z.przestrzen_adresowa; }
            bool cr3_przestrzeni(uint64_t* cr3) { return WirtualnyDoFizycznego(z.przestrzen_adresowa, cr3); }
            uint64_t biezacy() const { return biezacy_cr3; }
            bool vmm_dostepny() { return VmmZniszczPrzestrzenProcesuSprawdzona != nullptr; }
            int zniszcz() { return VmmZniszczPrzestrzenProcesuSprawdzona(z.przestrzen_adresowa); }
            void wyczysc_przestrzen() { z.przestrzen_adresowa = nullptr; }
            SprzatanieProcesu::WynikPrzestrzeni zniszcz_przestrzen() {
                struct P {
                    OpsSprzatania& o;
                    void* przestrzen() { return o.przestrzen(); }
                    bool cr3_przestrzeni(uint64_t* c) { return o.cr3_przestrzeni(c); }
                    uint64_t biezacy_cr3() { return o.biezacy(); }
                    bool vmm_dostepny() { return o.vmm_dostepny(); }
                    int zniszcz() { return o.zniszcz(); }
                    void wyczysc_przestrzen() { o.wyczysc_przestrzen(); }
                } p{*this};
                return SprzatanieProcesu::zniszcz_przestrzen_procesu(p);
            }
            bool zakoncz() {
                /* Prywatny stos Ring 0 zwalniany z galezi chronionych stosow jadra (po zniszczeniu przestrzeni).
                 * BOOT-SAFE-R2: wynik propagowany - stos niezwolniony => BladTerminalny (slot KONCZACY, baza stosu
                 * zachowana w zasobach, rekord terminalny w stos_jadra.cpp). */
                if (!stos_jadra_zwolnij_sprawdzone(pid)) return false;
                z.baza_stosu_jadra = nullptr;
                return true;
            }
            void blad_terminalny(SprzatanieProcesu::Etap e) { zglos_blad_terminalny_sprzatania(pid, e); }
        } ops{pid, biezacy_cr3, zasoby};

        const SprzatanieProcesu::Krok krok = SprzatanieProcesu::wykonaj(ops, zasoby.etap);
        if (krok == SprzatanieProcesu::Krok::Ponow) continue;   // jeden krok na tick; stan zachowany
        if (krok == SprzatanieProcesu::Krok::Blad) {
            /* Jawny stan terminalny: slot zostaje KONCZACY (nigdy PUSTY - loader go nie uzyje), zasoby pozostaja
             * przypisane (przestrzen niezniszczona, ramki niezwolnione). Brak dalszych prob w ticku. */
            zasoby.blad_terminalny = true;
            zasoby.oczekuje = false;
            continue;
        }

        zasoby.oczekuje = false;
        proces_t& proces=tablica_procesow[pid];
        proces.sciezka_pliku[0]='\0';
        proces.przestrzen_adresowa=nullptr;
        proces.kernel_rsp=0;
        proces.baza_stosu_jadra=0;
        proces.szczyt_stosu_jadra=0;
        fpu_reset_process(pid);
        PcmSchedDiag::reset_pid(static_cast<uint32_t>(pid));
        __atomic_store_n(&jawne_czekanie_sieci[pid],false,__ATOMIC_RELEASE);
        ustaw_stan_procesu(proces,PROCES_PUSTY);
#ifdef BURSZTYN_DIAG_PROC_LIFECYCLE
        {
            static const char* const K[] = {"pid", "t_ns", "wolne_ramki", "aktywne", "cr3_biezacy", "pid_biezacy", "sprzatanie_tick", "irq", "przelaczen", "odroczonych"};
            const uint64_t V[] = {static_cast<uint64_t>(pid), diag_proc_czas(), pmm_pobierz_wolne_ramki(),
                                  static_cast<uint64_t>(diag_proc_aktywne()), biezacy_cr3, static_cast<uint64_t>(pid_biezacy), licznik_tykniec_zegara,
                                  licznik_irq_timera, licznik_przelaczen_kontekstu, g_liczba_ticktow_odroczonych};
            diag_proc_log("PROC-CLEANUP", K, V, 10);
        }
#endif
    }
}

/* =========================================================================
 * INICJALIZACJA SLOTU
 * ========================================================================= */

static void wyzeruj_slot_procesu(
    proces_t& proces,
    uint64_t pid
) {
    proces = {};

    proces.pid = pid;
    proces.poziom_zaufania =
        PZB_PIASKOWNICA;

    proces.uprawnienia =
        PRAWA_BRAK;

    proces.przestrzen_adresowa =
        nullptr;

    proces.kernel_rsp = 0;
    proces.baza_stosu_jadra = 0;
    proces.szczyt_stosu_jadra = 0;
    proces.cr3 = 0;
    proces.granica_sterty = 0;
    proces.sciezka_pliku[0] = '\0';

    ustaw_stan_procesu(
        proces,
        PROCES_PUSTY
    );
}

/* =========================================================================
 * WYBOR NASTEPNEGO PID
 * ========================================================================= */

static int znajdz_nastepny_proces(
    int biezacy
) {
    if (!pid_poprawny(biezacy)) {
        /*
         * Przy uszkodzonym biezacym PID probujemy uratowac system przez
         * wejscie w PID 0.
         */
        if (proces_moze_byc_uruchomiony(0)) {
            return 0;
        }

        return -1;
    }

    // PID0 is the existing worker. Give it one turn when audio work
    // already waited three nominal ticks; preserve round-robin cursor on return
    // so boosted turns never skip or starve user processes.
    if (biezacy != 0 && proces_moze_byc_uruchomiony(0) && hda_pcm_pilny_powrot_pid0()) {
        g_rr_powrot_po_boost = biezacy;
        return 0;
    }

    if (biezacy == 0 && g_rr_powrot_po_boost > 0) {
        const int start = g_rr_powrot_po_boost;
        g_rr_powrot_po_boost = -1;
        for (int krok = 1; krok <= MAKS_PROCESOW; ++krok) {
            const int kandydat = (start + krok) % MAKS_PROCESOW;
            if (kandydat != 0 && proces_moze_byc_uruchomiony(kandydat)) {
                return kandydat;
            }
        }
        return proces_moze_byc_uruchomiony(0) ? 0 : -1;
    }

    /*
     * Typowy round-robin: zaczynamy OD procesu po aktualnym.
     */
    for (int krok = 1;
         krok <= MAKS_PROCESOW;
         ++krok) {

        const int kandydat =
            (biezacy + krok) %
            MAKS_PROCESOW;

        if (proces_moze_byc_uruchomiony(
                kandydat)) {

            return kandydat;
        }
    }

    return -1;
}

} // namespace

bool scheduler_czy_inny_gotowy() {
    if (!pid_poprawny(aktualny_pid)) return false;
    for (int krok = 1; krok < MAKS_PROCESOW; ++krok) {
        const int kandydat = (aktualny_pid + krok) % MAKS_PROCESOW;
        if (proces_moze_byc_uruchomiony(kandydat)) return true;
    }
    return false;
}

extern "C" uint64_t g_ostatni_bws;
/*
 * Tick, ktory trafil w Ring 0 (np. w trakcie syscallu) i NIE wykonal PrzelaczKontekst. Bez tej ksiegowosci proces w ciaglej serii
 * krotkich syscalli (tick prawie zawsze trafia w Ring 0) glodzi cala reszte: nie liczyly sie timeouty oczekiwania
 * (licznik_tykniec_zegara rosl tylko w PrzelaczKontekst), nie dzialalo sprzatanie zakonczonych procesow ani eskalacja okien.
 * Zob. docs/zakonczenie-procesow.md. Wolane z kontekstu IRQ timera (IF=0, jeden rdzen).
 */
static volatile bool g_tick_odroczony = false;

/* Zegar rozliczania: HPET (ns) albo brak (0) - wtedy tryb tickow. */
static uint64_t zegar_rozliczania() { return hpet_dostepny() ? czas_monotoniczny_ns() : 0; }

/* Wolane z wylaczonymi przerwaniami. Wlacza rozliczanie przy pierwszej okazji po starcie wielozadaniowosci. */
static void rozliczanie_zapewnij(int biezacy) {
    if (g_rozliczanie_cpu.zrodlo != RozliczanieCpu::ZRODLO_BRAK) return;
    if (hpet_dostepny()) {
        g_rozliczanie_cpu.wlacz(RozliczanieCpu::ZRODLO_HPET, czas_monotoniczny_ns(), biezacy);
    } else if (const uint32_t hz = timer_scheduler_hz()) {
        g_rozliczanie_cpu.wlacz(RozliczanieCpu::ZRODLO_TICKI, 0, biezacy, 1000000000ULL / hz);
    }
}
extern "C" bool okna_podrzedne_oczekuja() __attribute__((weak));

void scheduler_zarejestruj_odroczony_tick() {
#if !defined(BURSZTYN_DIAG_BASELINE_SCHED)         // BASELINE: zachowanie sprzed poprawki (tylko pomiary A/B)
    ++licznik_tykniec_zegara;                       // czas tickowy plynie takze podczas syscallu
    ++g_liczba_ticktow_odroczonych;
    g_rozliczanie_cpu.tick();                       // tryb tickow: tick w syscallu nalezy do biezacego procesu
    __atomic_store_n(&g_tick_odroczony, true, __ATOMIC_RELEASE);
#endif
    gui_perf_deferred_tick(scheduler_czy_inny_gotowy(), g_ostatni_bws);
}

static_assert(PunktZwrotuSyscalla::STAN_ZABLOKOWANY_MYSZ == PROCES_ZABLOKOWANY_MYSZ &&
              PunktZwrotuSyscalla::STAN_ZABLOKOWANY_ZDARZENIE == PROCES_ZABLOKOWANY_ZDARZENIE,
              "punkt_zwrotu_syscalla.h: stany niezgodne ze scheduler.h");

/*
 * Czy jakis INNY proces czeka na obsluge, ktora wykonuje tylko PrzelaczKontekst (przelaczenie, timeout, sprzatanie,
 * eskalacja)? Decyzja: punkt_zwrotu_syscalla.h. PID 0 liczy sie jako konkurent celowo (obsluga wejscia, USB i
 * kompozytora w jego petli) - zob. komentarz w naglowku.
 */
static bool praca_oczekuje_na_tick() {
    return PunktZwrotuSyscalla::praca_oczekuje(
        aktualny_pid, MAKS_PROCESOW, licznik_tykniec_zegara,
        [](int pid) {
            PunktZwrotuSyscalla::Kandydat k;
            k.sprzatanie_oczekuje = pid > 0 && zasoby_do_zwolnienia[pid].oczekuje;
            k.moze_byc_uruchomiony = proces_moze_byc_uruchomiony(pid);
            k.stan = odczytaj_stan_procesu(tablica_procesow[pid]);
            k.termin_myszy = __atomic_load_n(&termin_wybudzenia_myszy[pid], __ATOMIC_RELAXED);
            k.termin_zdarzenia = __atomic_load_n(&termin_wybudzenia_zdarzenia[pid], __ATOMIC_RELAXED);
            return k;
        },
        [] { return okna_podrzedne_oczekuja && okna_podrzedne_oczekuja(); });   // termin zamkniecia dziecka
}

/*
 * Bezpieczny punkt na WEJSCIU syscallu (brak zamkow jadra, IF=1, poza oknem dostepu do pamieci uzytkownika; to ta sama
 * granica, na ktorej tick w Ring 3 przelacza kontekst): jesli od poprzedniego sprawdzenia tick zostal odroczony, a ktos
 * czeka na obsluge, proces oddaje CPU PROGRAMOWO (int $IDT_WEKTOR_ODDANIA_CPU): ISR zapisuje kompletna rame, wola
 * PrzelaczKontekstProgramowy (sprzatanie, timeouty, wybor nastepnego procesu) i IRETQ wznawia ten syscall, gdy proces
 * znowu dostanie CPU. NIE czeka na przyszle przerwanie. Brak wywlaszczania Ring 0. Oddanie nastepuje najwyzej raz na
 * odroczony tick i tylko, gdy ktos inny czeka (w praktyce zwykle PID 0 - obsluga wejscia/kompozytora - wiec proces w
 * serii syscalli dzieli CPU tak samo, jak proces liczacy w Ring 3).
 */
void scheduler_punkt_zwrotu_syscalla() {
#if defined(BURSZTYN_DIAG_BASELINE_SCHED)
    return;
#endif
    if (!__atomic_load_n(&g_tick_odroczony, __ATOMIC_ACQUIRE)) return;    // szybka sciezka bez pushfq
    __atomic_store_n(&g_tick_odroczony, false, __ATOMIC_RELEASE);         // tick zuzyty: najwyzej jedno oddanie na tick
    const int pid = aktualny_pid;
    uint64_t rflags = 0;
    asm volatile("pushfq\n\tpopq %0" : "=r"(rflags) :: "memory");
    if (PunktZwrotuSyscalla::ocen(true, pid, MAKS_PROCESOW, wielozadaniowosc_aktywna, (rflags & (1ULL << 9)) != 0,
                                  praca_oczekuje_na_tick) != PunktZwrotuSyscalla::Decyzja::Oddaj) return;
    __atomic_store_n(&jawne_czekanie_sieci[pid], true, __ATOMIC_RELEASE);   // zezwolenie dla IDT na przelaczenie z Ring 0
    asm volatile("int %0" :: "i"(IDT_WEKTOR_ODDANIA_CPU) : "memory", "cc");
    __atomic_store_n(&jawne_czekanie_sieci[pid], false, __ATOMIC_RELEASE);
}

/*
 * Kooperacyjny punkt oddania CPU w dlugim syscallu. WYMAGANIA WOLAJACEGO: nie
 * trzyma zadnego zamka jadra (ekran, PSF, sterownik GPU...), ma wlaczone
 * przerwania i znajduje sie poza oknem dostepu do pamieci uzytkownika. Zamki
 * w jadrze sa spinlockami bez wywlaszczenia: oddanie CPU z trzymanym zamkiem
 * zakleszczyloby kazdego, kto czeka na ten zamek w syscallu. Oddaje najwyzej raz
 * na tik zegara i tylko, gdy jakis inny proces jest gotowy.
 */
void scheduler_oddaj_cpu_w_syscallu() {
#if defined(BURSZTYN_DIAG_NO_YIELD) && BURSZTYN_DIAG_NO_YIELD
    return;   // tylko A/B w pomiarach
#endif
    hda_wykonaj_zaplanowana_prace_odroczona();
    static uint64_t ostatni_tik = 0;
    const uint64_t tik = scheduler_pobierz_tick();
    if (tik == ostatni_tik) return;
    ostatni_tik = tik;
    if (!scheduler_czy_inny_gotowy()) return;
    gui_perf_add(0, GP_SYSCALL_YIELD);
    scheduler_odstap_w_czekaniu_sieci();
    ostatni_tik = scheduler_pobierz_tick();   // po wznowieniu (patrz bursztyn_crypto_yield_point)
}

bool scheduler_czeka_w_sieci(int pid) {
    return pid>0 && pid<MAKS_PROCESOW && __atomic_load_n(&jawne_czekanie_sieci[pid],__ATOMIC_ACQUIRE);
}
void scheduler_odstap_w_czekaniu_sieci() {
    const int pid=aktualny_pid;
    const StanPrzerwan irq=zapisz_i_wylacz_przerwania();
    // IRQ handlers and interrupt-disabled critical sections must never yield.
    if(pid>0 && pid<MAKS_PROCESOW && wielozadaniowosc_aktywna && (irq.rflags&(1ULL<<9))) {
        __atomic_store_n(&jawne_czekanie_sieci[pid],true,__ATOMIC_RELEASE);
        asm volatile("sti\n\thlt\n\tcli" ::: "memory","cc");
        __atomic_store_n(&jawne_czekanie_sieci[pid],false,__ATOMIC_RELEASE);
    }
    przywroc_przerwania(irq);
}

/* =========================================================================
 * OCZEKIWANIE NA MYSZ
 * ========================================================================= */

void ZablokujAktualnyProcesNaMyszy() {
    const StanPrzerwan stan_irq =
        zapisz_i_wylacz_przerwania();

    const int pid =
        aktualny_pid;

    if (!pid_uzytkownika(pid)) {
        przywroc_przerwania(
            stan_irq
        );
        return;
    }

    proces_t& proces =
        tablica_procesow[pid];

    if (odczytaj_stan_procesu(proces) !=
        PROCES_GOTOWY) {

        przywroc_przerwania(
            stan_irq
        );
        return;
    }

    const uint64_t aktualne_zdarzenie =
        __atomic_load_n(
            &globalne_zdarzenia_myszy,
            __ATOMIC_ACQUIRE
        );

    const uint64_t ostatnio_widziane =
        __atomic_load_n(
            &ostatnie_zdarzenie_myszy_procesu[pid],
            __ATOMIC_RELAXED
        );

    if (ostatnio_widziane !=
        aktualne_zdarzenie) {

        /*
         * Istnieje niezuzyte zdarzenie. Konsumujemy jego aktualny numer
         * i NIE blokujemy procesu.
         */
        __atomic_store_n(
            &ostatnie_zdarzenie_myszy_procesu[pid],
            aktualne_zdarzenie,
            __ATOMIC_RELEASE
        );

        przywroc_przerwania(
            stan_irq
        );
        return;
    }

    /*
     * Nie wykonujemy tutaj HLT.
     *
     * Funkcja moze byc wywolana z BWS/SYSCALL. Zatrzymanie CPU w Ring 0
     * powodowalo, ze dispatcher IDT celowo nie wykonywal przelaczenia
     * kontekstu (rama SYSCALL != rama IRQ), przez co jeden proces mogl
     * zablokowac cala maszyne.
     *
     * Zamiast tego oznaczamy proces jako oczekujacy i wracamy. Po powrocie
     * do Ring 3 najblizszy timer zapisze standardowa rame IRQ i scheduler
     * bezpiecznie wybierze inne zadanie.
     */
    __atomic_store_n(
        &termin_wybudzenia_myszy[pid],
        licznik_tykniec_zegara +
            TIMEOUT_MYSZY_TICKI,
        __ATOMIC_RELAXED
    );

    ustaw_stan_procesu(
        proces,
        PROCES_ZABLOKOWANY_MYSZ
    );

    przywroc_przerwania(
        stan_irq
    );
}

extern "C" void WybudzProcesyOczekujaceNaMysz() {
    /*
     * Funkcja jest zwykle wywolywana z IRQ12, wiec nie bierze blokady
     * schedulera ani nie wykonuje STI.
     */
    const uint64_t nowe_zdarzenie =
        __atomic_add_fetch(
            &globalne_zdarzenia_myszy,
            1ULL,
            __ATOMIC_RELEASE
        );

    /*
     * Teoretyczne zawiniecie 2^64 zdarzen nie zmienia poprawnosci
     * protokolu snapshotowego w praktycznym czasie zycia systemu.
     */
    (void)nowe_zdarzenie;

    for (int pid = 1;
         pid < MAKS_PROCESOW;
         ++pid) {

        proces_t& proces =
            tablica_procesow[pid];

        if (odczytaj_stan_procesu(proces) ==
            PROCES_ZABLOKOWANY_MYSZ) {

            ustaw_stan_procesu(
                proces,
                PROCES_GOTOWY
            );
            PcmSchedDiag::on_ready(pid, pcm_sched_now(pid), 1);
        }
    }
}

bool scheduler_dodaj_zdarzenie(
    int pid, const bws_zdarzenie* zdarzenie) {
    if (!pid_uzytkownika(pid) || !zdarzenie)
        return false;

    KolejkaZdarzen& q = kolejki_zdarzen[pid];
    const StanPrzerwan irq = zapisz_i_wylacz_przerwania();
    if(zdarzenie->typ==BWS_ZDARZENIE_MYSZ_RUCH)gui_perf_add(pid,GP_MOVE);
    if(zdarzenie->typ==BWS_ZDARZENIE_WSKAZNIK_PRECYZYJNY)gui_perf_add(pid,GP_PRECISE);
    if(zdarzenie->typ==BWS_ZDARZENIE_TIMER)gui_perf_add(pid,GP_TIMER);
    uint32_t glowa = q.glowa;
    const uint32_t ogon = q.ogon;

    /* MOVE zastępuje najnowszy nieodebrany MOVE po ostatniej krawędzi.
       TIMER pomiędzy nimi nie może tworzyć historii pozycji kursora. */
    if ((zdarzenie->typ == BWS_ZDARZENIE_MYSZ_RUCH ||
         zdarzenie->typ == BWS_ZDARZENIE_WSKAZNIK_PRECYZYJNY ||
         zdarzenie->typ == BWS_ZDARZENIE_TIMER) && glowa != ogon) {
        uint32_t szukaj=(glowa+ROZMIAR_KOLEJKI_ZDARZEN-1U)%ROZMIAR_KOLEJKI_ZDARZEN;
        bool znaleziono=false;
        while(true){
            const uint8_t typ=q.wpisy[szukaj].typ;
            if(typ==zdarzenie->typ){znaleziono=true;break;}
            if(typ==BWS_ZDARZENIE_MYSZ_DOWN||typ==BWS_ZDARZENIE_MYSZ_UP||
               typ==BWS_ZDARZENIE_MYSZ_PRAWY_DOWN||
               typ==BWS_ZDARZENIE_MYSZ_PRAWY_UP||
               typ==BWS_ZDARZENIE_KLAWISZ||
               typ==BWS_ZDARZENIE_KLAWISZ_FIZYCZNY||
               typ==BWS_ZDARZENIE_TEXT_INPUT||
               typ==BWS_ZDARZENIE_MYSZ_KOLO||typ==BWS_ZDARZENIE_FOCUS||
               typ==BWS_ZDARZENIE_BLUR||typ==BWS_ZDARZENIE_ZAMKNIJ)break;
            if(szukaj==ogon)break;
            szukaj=(szukaj+ROZMIAR_KOLEJKI_ZDARZEN-1U)%ROZMIAR_KOLEJKI_ZDARZEN;
        }
        if (znaleziono) {
            q.wpisy[szukaj] = *zdarzenie;
            if(zdarzenie->typ!=BWS_ZDARZENIE_TIMER)gui_perf_mark_input();
            if (odczytaj_stan_procesu(tablica_procesow[pid]) ==
                PROCES_ZABLOKOWANY_ZDARZENIE) {
                __atomic_store_n(&termin_wybudzenia_zdarzenia[pid], 0,
                                 __ATOMIC_RELAXED);
                __atomic_store_n(&wygasl_timeout_zdarzenia[pid], false,
                                 __ATOMIC_RELEASE);
                gui_perf_add(pid,GP_WAKE);
                ustaw_stan_procesu(tablica_procesow[pid], PROCES_GOTOWY);
                PcmSchedDiag::on_ready(pid, pcm_sched_now(pid), 2);
            }
            przywroc_przerwania(irq);
            return true;
        }
    }

    uint32_t nastepna = (glowa + 1U) % ROZMIAR_KOLEJKI_ZDARZEN;
    if (nastepna == ogon) {
        /* Dla DOWN/UP/KEY wyrzucamy stary ruch/timer, nigdy krawedz. */
        uint32_t usun = ogon;
        while (usun != glowa &&
               q.wpisy[usun].typ != BWS_ZDARZENIE_MYSZ_RUCH &&
               q.wpisy[usun].typ != BWS_ZDARZENIE_WSKAZNIK_PRECYZYJNY &&
               q.wpisy[usun].typ != BWS_ZDARZENIE_TIMER)
            usun = (usun + 1U) % ROZMIAR_KOLEJKI_ZDARZEN;
        if (usun == glowa) {
            ++q.przepelnienia;
            przywroc_przerwania(irq);
            return false;
        }
        uint32_t i = usun;
        uint32_t kolejny = (i + 1U) % ROZMIAR_KOLEJKI_ZDARZEN;
        while (kolejny != glowa) {
            q.wpisy[i] = q.wpisy[kolejny];
            i = kolejny;
            kolejny = (kolejny + 1U) % ROZMIAR_KOLEJKI_ZDARZEN;
        }
        glowa = (glowa + ROZMIAR_KOLEJKI_ZDARZEN - 1U) %
                ROZMIAR_KOLEJKI_ZDARZEN;
        q.glowa = glowa;
        nastepna = (glowa + 1U) % ROZMIAR_KOLEJKI_ZDARZEN;
        ++q.przepelnienia;
    }
    q.wpisy[glowa] = *zdarzenie;
    if(zdarzenie->typ!=BWS_ZDARZENIE_TIMER)gui_perf_mark_input();
    q.glowa = nastepna;
    if (odczytaj_stan_procesu(tablica_procesow[pid]) ==
        PROCES_ZABLOKOWANY_ZDARZENIE) {
        __atomic_store_n(&termin_wybudzenia_zdarzenia[pid], 0,
                         __ATOMIC_RELAXED);
        __atomic_store_n(&wygasl_timeout_zdarzenia[pid], false,
                         __ATOMIC_RELEASE);
        ustaw_stan_procesu(tablica_procesow[pid], PROCES_GOTOWY);
        PcmSchedDiag::on_ready(pid, pcm_sched_now(pid), 2);
        gui_perf_add(pid,GP_WAKE);
        __atomic_add_fetch(&licznik_wybudzen_event,1ULL,__ATOMIC_RELAXED);
    }
    przywroc_przerwania(irq);
    return true;
}

bool scheduler_pobierz_zdarzenie(
    int pid, bws_zdarzenie* zdarzenie) {
    if (!pid_uzytkownika(pid) || !zdarzenie)
        return false;
    KolejkaZdarzen& q = kolejki_zdarzen[pid];
    const StanPrzerwan irq = zapisz_i_wylacz_przerwania();
    if (q.ogon == q.glowa) {
        przywroc_przerwania(irq);
        return false;
    }
    *zdarzenie = q.wpisy[q.ogon];
    q.ogon = (q.ogon + 1U) % ROZMIAR_KOLEJKI_ZDARZEN;
    przywroc_przerwania(irq);
    return true;
}

void scheduler_czekaj_na_zdarzenie(int pid, uint64_t timeout_ticki) {
    if (!pid_uzytkownika(pid)) return;
    gui_perf_add(pid,GP_WAIT);
    const StanPrzerwan irq = zapisz_i_wylacz_przerwania();
    KolejkaZdarzen& q = kolejki_zdarzen[pid];
    if (q.ogon == q.glowa &&
        odczytaj_stan_procesu(tablica_procesow[pid]) == PROCES_GOTOWY) {
        __atomic_store_n(&wygasl_timeout_zdarzenia[pid], false,
                         __ATOMIC_RELEASE);
        if (timeout_ticki > 0) {
            __atomic_store_n(&termin_wybudzenia_zdarzenia[pid],
                             licznik_tykniec_zegara + timeout_ticki,
                             __ATOMIC_RELAXED);
        } else {
            __atomic_store_n(&termin_wybudzenia_zdarzenia[pid],
                             0,
                             __ATOMIC_RELAXED);
        }
        ustaw_stan_procesu(tablica_procesow[pid],
                           PROCES_ZABLOKOWANY_ZDARZENIE);
        PcmSchedDiag::on_wait_enter(pid, pcm_sched_now(pid));
    }
    przywroc_przerwania(irq);
}

bool scheduler_zuzyj_wygasly_timeout_zdarzenia(int pid) {
    if (!pid_uzytkownika(pid)) return false;
    const StanPrzerwan irq = zapisz_i_wylacz_przerwania();
    const bool wygasl = __atomic_load_n(&wygasl_timeout_zdarzenia[pid],
                                        __ATOMIC_ACQUIRE);
    if (wygasl) {
        __atomic_store_n(&wygasl_timeout_zdarzenia[pid], false,
                         __ATOMIC_RELEASE);
    }
    przywroc_przerwania(irq);
    return wygasl;
}

void scheduler_usun_zdarzenia_procesu(int pid) {
    if (!pid_uzytkownika(pid)) return;
    const StanPrzerwan irq = zapisz_i_wylacz_przerwania();
    kolejki_zdarzen[pid] = {};
    termin_wybudzenia_zdarzenia[pid] = 0;
    wygasl_timeout_zdarzenia[pid] = false;
    przywroc_przerwania(irq);
}

void scheduler_czekaj_na_klawiature(int pid) {
    if (!pid_uzytkownika(pid)) return;
    const StanPrzerwan irq=zapisz_i_wylacz_przerwania();
    if(odczytaj_stan_procesu(tablica_procesow[pid])==PROCES_GOTOWY)
        ustaw_stan_procesu(tablica_procesow[pid],PROCES_ZABLOKOWANY_KLAWIATURA);
    przywroc_przerwania(irq);
}

extern "C" char pobierz_znak_klawiatury();
char scheduler_pobierz_klawisz_lub_zablokuj(int pid) {
    if(!pid_uzytkownika(pid))return 0;
    const StanPrzerwan irq=zapisz_i_wylacz_przerwania();
    const char znak=pobierz_znak_klawiatury();
    if(znak==0&&odczytaj_stan_procesu(tablica_procesow[pid])==PROCES_GOTOWY)
        ustaw_stan_procesu(tablica_procesow[pid],PROCES_ZABLOKOWANY_KLAWIATURA);
    przywroc_przerwania(irq);
    return znak;
}

extern "C" void scheduler_wybudz_klawiature() {
    for(int pid=1;pid<MAKS_PROCESOW;++pid)
        if(odczytaj_stan_procesu(tablica_procesow[pid])==PROCES_ZABLOKOWANY_KLAWIATURA)
            ustaw_stan_procesu(tablica_procesow[pid],PROCES_GOTOWY);
}

uint64_t scheduler_pobierz_tick() {
    return __atomic_load_n(&licznik_tykniec_zegara, __ATOMIC_RELAXED);
}

void scheduler_zarejestruj_irq_timera(){__atomic_add_fetch(&licznik_irq_timera,1ULL,__ATOMIC_RELAXED);}
uint64_t scheduler_liczba_irq_timera(){return __atomic_load_n(&licznik_irq_timera,__ATOMIC_RELAXED);}
uint64_t scheduler_liczba_przelaczen(){return __atomic_load_n(&licznik_przelaczen_kontekstu,__ATOMIC_RELAXED);}
uint64_t scheduler_liczba_wybudzen_event(){return __atomic_load_n(&licznik_wybudzen_event,__ATOMIC_RELAXED);}

/* =========================================================================
 * INICJALIZACJA PLANISTY
 * ========================================================================= */

void InicjalizujPlaniste(
    uint64_t kernel_rsp0,
    uint64_t cr3
) {
    const StanPrzerwan stan_irq =
        zapisz_i_wylacz_przerwania();

    wielozadaniowosc_aktywna =
        false;

    aktualny_pid = -1;

    // No Ring 3 context may run without eager floating-point ownership.
    if (!fpu_initialize()) {
        while (true) asm volatile("cli; hlt");
    }

    licznik_tykniec_zegara = 0;
    g_rr_powrot_po_boost = -1;

    __atomic_store_n(
        &globalne_zdarzenia_myszy,
        1ULL,
        __ATOMIC_RELEASE
    );

    for (int i = 0;
         i < MAKS_PROCESOW;
         ++i) {

        wyzeruj_slot_procesu(
            tablica_procesow[i],
            static_cast<uint64_t>(i)
        );

        ostatnie_zdarzenie_myszy_procesu[i] = 0;
        termin_wybudzenia_myszy[i] = 0;
        kolejki_zdarzen[i] = {};

        zasoby_do_zwolnienia[i] = {};
    }

    /*
     * Fail closed przy ewidentnie uszkodzonych parametrach.
     *
     * kernel_rsp0 jest szczytem bootowego stosu i musi byc wyrownany do 16.
     */
    const uint64_t czysty_cr3 =
        cr3 &
        0x000FFFFFFFFFF000ULL;

    if (kernel_rsp0 == 0 ||
        (kernel_rsp0 & 0xFULL) != 0 ||
        !cr3_poprawne(czysty_cr3)) {

        przywroc_przerwania(
            stan_irq
        );
        return;
    }

    proces_t& jadro =
        tablica_procesow[0];

    jadro.pid = 0;
    jadro.poziom_zaufania =
        PZB_JADRO;

    /*
     * Jadro otrzymuje wszystkie prawa ZNANE obecnej wersji PZB zamiast
     * UINT64_MAX. Nieznane bity nie powinny byc automatycznie traktowane
     * jako przyszle uprawnienia.
     */
    jadro.uprawnienia =
        PRAWA_ZNANE;

    jadro.przestrzen_adresowa =
        FizycznyZakresDoWirtualnego(
            czysty_cr3,
            4096U
        );

    if (!jadro.przestrzen_adresowa) {
        przywroc_przerwania(
            stan_irq
        );
        return;
    }

    /*
     * kernel_rsp zostanie uzupelniony przez pierwsze przerwanie timera.
     * Sam kernel_rsp0 jest szczytem stosu, a nie gotowa rama IRQ.
     */
    jadro.kernel_rsp = 0;

    jadro.baza_stosu_jadra = 0;
    jadro.szczyt_stosu_jadra =
        kernel_rsp0;

    jadro.cr3 =
        czysty_cr3;

    jadro.granica_sterty = 0;

    jadro.sciezka_pliku[0] =
        '\0';

    ustaw_stan_procesu(
        jadro,
        PROCES_GOTOWY
    );

    aktualny_pid = 0;
    aktywny_proces = jadro;

    ustaw_stos_jadra_tss(
        kernel_rsp0
    );

    bezpieczny_stos_jadra =
        kernel_rsp0;

    przywroc_przerwania(
        stan_irq
    );
}

/* =========================================================================
 * PRZELACZENIE KONTEKSTU
 * ========================================================================= */

static uint64_t przelacz_kontekst_impl(uint64_t stary_rsp, bool tick_zegara) {
    /*
     * Funkcja jest wywolywana z interrupt gate - IF jest juz wyzerowane.
     * Nie wykonujemy tutaj STI.
     */
    if (stary_rsp == 0) {
        return 0;
    }

    if (!__atomic_load_n(
            &wielozadaniowosc_aktywna,
            __ATOMIC_ACQUIRE)) {

        return stary_rsp;
    }

    if (!pid_poprawny(
            aktualny_pid)) {

        /*
         * Nie indeksujemy tablicy uszkodzonym PID.
         */
        return stary_rsp;
    }

    const int stary_pid =
        aktualny_pid;

    proces_t& stary_proces =
        tablica_procesow[
            stary_pid];

    /*
     * Zapisujemy rame nawet dla procesu zablokowanego. Po wybudzeniu musi
     * wrocic dokladnie do miejsca przerwania w Ring 3.
     *
     * Proces PUSTY zostal zakonczony i nie potrzebuje juz ramy.
     */
    const int stan_starego=odczytaj_stan_procesu(stary_proces);
    if (stan_starego != PROCES_PUSTY && stan_starego != PROCES_KONCZACY) {
        stary_proces.kernel_rsp =
            stary_rsp;
        stos_probkuj_rsp(stary_pid, stary_rsp);
        if (!stos_weryfikuj_kanarka(stary_pid)) {
            while (true) asm volatile("cli; hlt");
        }
        (void)stos_zmierz_zuzycie(stary_pid);
    }

    /*
     * Nie wolno sprzatac zasobow stary_pid, bo nadal wykonujemy funkcje
     * na jego kernel stack. Sprzatamy jedynie starsze zakonczone procesy.
     */
    posprzataj_zakonczone_procesy(
        stary_pid
    );

    if (tick_zegara) ++licznik_tykniec_zegara;    // tylko prawdziwy tick timera (programowe oddanie CPU nie liczy czasu)
    rozliczanie_zapewnij(stary_pid);
    if (tick_zegara) g_rozliczanie_cpu.tick();     // tryb tickow (bez HPET); przy HPET nic nie robi

    if (okna_podrzedne_tick) okna_podrzedne_tick();   // eskalacja: wymuszone zakonczenie niezamknietych okien podrzednych

    obsluz_timeouty_myszy();

    const int nastepny_pid =
        znajdz_nastepny_proces(
            stary_pid
        );

    if (!pid_poprawny(
            nastepny_pid)) {

        /*
         * PID0 powinien zawsze stanowic bezpieczny idle fallback.
         * Jesli nawet on nie ma prawidlowej ramy, pozostajemy na obecnej.
         */
        return stary_rsp;
    }

    /*
     * Jezeli round-robin wybral ten sam proces, nie wykonujemy
     * niepotrzebnego przelaczenia CR3/TSS.
     */
    if (nastepny_pid ==
        stary_pid) {

        aktywny_proces =
            stary_proces;

        return stary_rsp;
    }

    proces_t& nastepny =
        tablica_procesow[
            nastepny_pid];

    if (!proces_moze_byc_uruchomiony(
            nastepny_pid)) {

        return stary_rsp;
    }

    const uint64_t nowy_rsp =
        nastepny.kernel_rsp;

    const uint64_t nowy_rsp0 =
        nastepny.szczyt_stosu_jadra;

    const uint64_t nowy_cr3 =
        nastepny.cr3 &
        0x000FFFFFFFFFF000ULL;

    uint64_t nowy_cr3_z_hhdm = 0;

    if (nowy_rsp == 0 ||
        nowy_rsp0 == 0 ||
        !cr3_poprawne(
            nowy_cr3) ||
        !WirtualnyDoFizycznego(
            nastepny.przestrzen_adresowa,
            &nowy_cr3_z_hhdm) ||
        nowy_cr3_z_hhdm != nowy_cr3) {

        return stary_rsp;
    }

    /*
     * TSS.rsp0 i stos bramy SYSCALL musza wskazywac NOWY proces zanim
     * wykonamy iretq do jego Ring 3.
     */
    ustaw_stos_jadra_tss(
        nowy_rsp0
    );

    bezpieczny_stos_jadra =
        nowy_rsp0;

    /*
     * CR3 przelaczamy jeszcze na starym stosie Ring 0.
     * Wszystkie stosy Ring 0 sa zaalokowane w globalnej przestrzeni jadra,
     * wiec pozostaja dostepne po zmianie PML4.
     */
    const uint64_t obecny_cr3 =
        odczytaj_cr3();

    if (nowy_cr3 !=
        obecny_cr3) {

        UstawPrzestrzenAdresowa(
            nastepny.przestrzen_adresowa
        );

        /*
         * VMM ma API void, wiec sprawdzamy wynik sprzetowo.
         */
        if (odczytaj_cr3() !=
            nowy_cr3) {

            /*
             * Nie publikujemy nastepnego PID, jezeli CR3 nie zostalo
             * ustawione.
             */
            ustaw_stos_jadra_tss(
                stary_proces.
                    szczyt_stosu_jadra
            );

            bezpieczny_stos_jadra =
                stary_proces.
                    szczyt_stosu_jadra;

            return stary_rsp;
        }
    }

    /*
     * Publikacja aktualnego procesu jest ostatnim krokiem po udanej
     * walidacji i zmianie CR3.
     */
#if BURSZTYN_DIAG_BOOT
    static bool wm_scheduled = false;
    if (nastepny_pid == 1 && !wm_scheduled) {
        wm_scheduled = true;
        klog_serial("[WM-BOOT] scheduled");
    }
#endif
    fpu_switch_process(stary_pid, nastepny_pid);
    gui_perf_switch(nastepny_pid);
    const uint64_t teraz_ns = zegar_rozliczania();
    g_rozliczanie_cpu.przelacz(teraz_ns, nastepny_pid);   // koniec odcinka stary_pid
    PcmSchedDiag::on_preempt(stary_pid, teraz_ns, stan_starego == PROCES_GOTOWY);
    PcmSchedDiag::on_schedule(nastepny_pid, teraz_ns);
    aktualny_pid =
        nastepny_pid;

    ++licznik_przelaczen_kontekstu;

    aktywny_proces =
        nastepny;

    return nowy_rsp;
}

extern "C" uint64_t PrzelaczKontekst(uint64_t stary_rsp) { return przelacz_kontekst_impl(stary_rsp, true); }

/* Programowe oddanie CPU (wektor IDT_WEKTOR_ODDANIA_CPU): ta sama sciezka co tick, ale bez liczenia czasu. */
extern "C" uint64_t PrzelaczKontekstProgramowy(uint64_t stary_rsp) { return przelacz_kontekst_impl(stary_rsp, false); }

/* =========================================================================
 * ZAKONCZENIE PROCESU
 * ========================================================================= */

extern "C" void zakoncz_aktualny_proces() {
    /*
     * Ta funkcja jest wywolywana z BWS/SYSCALL i nie moze bezpiecznie
     * zwolnic wlasnego stosu ani PML4.
     */
    asm volatile(
        "cli"
        :
        :
        : "memory"
    );

    const int pid =
        aktualny_pid;

    if (!pid_uzytkownika(
            pid)) {

        /*
         * PID 0 nie moze zakonczyc sie przez API procesu uzytkownika.
         */
        for (;;) {
            asm volatile(
                "hlt"
                :
                :
                : "memory"
            );
        }
    }

    proces_t& proces =
        tablica_procesow[pid];

    scheduler_usun_zdarzenia_procesu(pid);

    ZasobyDoZwolnienia& zasoby =
        zasoby_do_zwolnienia[pid];

    /*
     * Podwojne zakonczenie tego samego aktywnego procesu oznacza blad
     * logiki. Nie nadpisujemy snapshotu zasobow.
     */
    if (!zasoby.oczekuje) {
        zasoby.przestrzen_adresowa =
            proces.przestrzen_adresowa;

        zasoby.baza_stosu_jadra =
            reinterpret_cast<void*>(
                proces.baza_stosu_jadra
            );

        zasoby.etap = SprzatanieProcesu::Stan{};
        zasoby.oczekuje = true;
    }

    /*
     * PROCES_PUSTY jest istotny dla idt.cpp:
     * timer przerwany w Ring 0 moze wtedy wywolac PrzelaczKontekst(),
     * mimo ze normalnie nie zmieniamy procesu wewnatrz kodu kernela.
     */
    proces.poziom_zaufania =
        PZB_PIASKOWNICA;

    proces.uprawnienia =
        PRAWA_BRAK;

    ustaw_stan_procesu(
        proces,
        PROCES_KONCZACY
    );

    aktywny_proces =
        proces;

    /*
     * Czekamy tylko na najblizszy timer.
     *
     * W przeciwienstwie do starego oczekiwania na mysz jest to poprawne:
     * idt.cpp specjalnie zezwala na przelaczenie procesu Ring 0, gdy jego
     * stan to PROCES_PUSTY.
     *
     * Po zmianie kontekstu wykonanie nigdy nie wroci na ten stos.
     */
    for (;;) {
        asm volatile(
            "sti\n\t"
            "hlt\n\t"
            "cli"
            :
            :
            : "memory", "cc"
        );
    }
}

/*
 * Zadanie zakonczenia procesu NIE-biezacego (BWS 97, eskalacja okien podrzednych). Zob. docs/zakonczenie-procesow.md:
 * zapisuje zasoby do odroczonego zwolnienia (jak samozakonczenie), odbiera prawa, czysci zdarzenia i ustawia KONCZACY;
 * przestrzen adresowa, stos jadra, okno i zasoby BWS zwalnia pozniej posprzataj_zakonczone_procesy() w kontekscie timera.
 * Zwraca 1 (zaakceptowano), 2 (juz w trakcie - idempotentnie), 0 (brak procesu / rezerwacja loadera / PID 0 / proces biezacy).
 * Wolane z syscallu albo z kontekstu timera (IF=0 lub krotka sekcja z cli).
 */
static int zazadaj_zakonczenia_impl(int pid, bool z_timera) {
    const StanPrzerwan stan_irq = zapisz_i_wylacz_przerwania();
    int wynik = 0;
    if (pid >= 0 && pid < MAKS_PROCESOW) {
        proces_t& proces = tablica_procesow[pid];
        const int stan = odczytaj_stan_procesu(proces);
        const ZakonczenieProcesu::Decyzja d = ZakonczenieProcesu::ocen_zadanie(pid, z_timera ? -1 : aktualny_pid, stan, MAKS_PROCESOW);
        ZasobyDoZwolnienia& zasoby = zasoby_do_zwolnienia[pid];
        if (d == ZakonczenieProcesu::Decyzja::Zakoncz || d == ZakonczenieProcesu::Decyzja::JuzWTrakcie) {
            if (!zasoby.oczekuje && !zasoby.blad_terminalny && (proces.przestrzen_adresowa || proces.baza_stosu_jadra)) {
                // takze dla slotu juz oznaczonego KONCZACY bez zapisanych zasobow (stary BWS 97): dopisz je teraz
                zasoby.przestrzen_adresowa = proces.przestrzen_adresowa;
                zasoby.baza_stosu_jadra = reinterpret_cast<void*>(proces.baza_stosu_jadra);
                zasoby.etap = SprzatanieProcesu::Stan{};
                zasoby.oczekuje = true;
            }
            if (d == ZakonczenieProcesu::Decyzja::Zakoncz) {
                proces.poziom_zaufania = PZB_PIASKOWNICA;
                proces.uprawnienia = PRAWA_BRAK;
                scheduler_usun_zdarzenia_procesu(pid);
                ustaw_stan_procesu(proces, PROCES_KONCZACY);
                wynik = 1;
            } else wynik = 2;
        }
    }
#ifdef BURSZTYN_DIAG_PROC_LIFECYCLE
    {
        static const char* const K[] = {"pid", "t_ns", "wynik", "z_timera", "stan", "pid_biezacy", "tick", "irq", "przelaczen", "odroczonych"};
        const uint64_t V[] = {static_cast<uint64_t>(pid < 0 ? 0 : pid), diag_proc_czas(), static_cast<uint64_t>(wynik), z_timera ? 1u : 0u,
                              static_cast<uint64_t>(pid >= 0 && pid < MAKS_PROCESOW ? odczytaj_stan_procesu(tablica_procesow[pid]) : 99),
                              static_cast<uint64_t>(aktualny_pid), licznik_tykniec_zegara,
                              licznik_irq_timera, licznik_przelaczen_kontekstu, g_liczba_ticktow_odroczonych};
        diag_proc_log("PROC-REQ", K, V, 10);
    }
#endif
    przywroc_przerwania(stan_irq);
    return wynik;
}

/* Syscall (BWS 97): proces biezacy to wywolujacy - nigdy nie jest celem. */
extern "C" int scheduler_zazadaj_zakonczenia(int pid) { return zazadaj_zakonczenia_impl(pid, false); }

/* Kontekst timera (PrzelaczKontekst przed wyborem nastepnego procesu): cel moze byc procesem przerwanym przez tick (np.
 * zawieszona petla w Ring 3). Przechodzi w KONCZACY, scheduler nigdy go juz nie wybierze, a jego zasoby zwolni
 * NASTEPNY tick (posprzataj pomija pid_biezacy), juz na stosie innego procesu. */
extern "C" int scheduler_zazadaj_zakonczenia_z_timera(int pid) { return zazadaj_zakonczenia_impl(pid, true); }

/* =========================================================================
 * KONTROLA SINGLE-INSTANCE
 * ========================================================================= */

extern "C" bool czy_proces_uruchomiony(
    const char* sciezka
) {
    /*
     * To API jest przeznaczone dla wskaznika zaufanego kernela.
     * Loader z Ring 3 najpierw kopiuje sciezke do bufora kernela.
     */
    if (!sciezka_wejsciowa_poprawna(
            sciezka)) {

        return false;
    }

    for (int pid = 1;
         pid < MAKS_PROCESOW;
         ++pid) {

        const proces_t& proces =
            tablica_procesow[pid];

        /*
         * PROCES_ZABLOKOWANY jest uzywany przez loader jako rezerwacja
         * slotu podczas budowania procesu. Traktujemy kazdy niepusty stan
         * jako istniejaca instancje.
         */
        const int stan=odczytaj_stan_procesu(proces);
        if (stan==PROCES_PUSTY || stan==PROCES_KONCZACY) {

            continue;
        }

        if (sciezki_rowne(
                proces.sciezka_pliku,
                sciezka)) {

            return true;
        }
    }

    return false;
}


/* =========================================================================
 * MENEDZER ZADAN: TOZSAMOSC SLOTU, BEZCZYNNOSC PID 0, MIGAWKA (BWS 103/104)
 * ========================================================================= */

/* Loader: slot zarezerwowany dla nowego procesu (pod blokada loadera, IF=0). */
/*
 * Faza 6-S.5a-LOADER-OWN-FIX (D-1): rezerwacja loadera (PROCES_ZABLOKOWANY, proces nieopublikowany), ktorej przestrzeni
 * nie zniszczono (wynik VMM != 0 albo brak sprawdzonego hooka), przechodzi w istniejacy stan terminalny sprzatania.
 * Kolejnosc: rekord zasoby_do_zwolnienia[pid] (przestrzen, stos, klasyfikacja, etap, BladTerminalny) -> wyczyszczenie
 * pol wykonania slotu (bez CR3/RSP: nieuruchamialny, pomiary pamieci BWS nie dotykaja przestrzeni) -> publikacja
 * KONCZACY (RELEASE). PID i generacja pozostaja przypisane (slot nigdy nie wraca do puli). Jeden log na rekord;
 * powtorne wywolanie dla tego samego slotu jest odrzucane (false) bez logu. Brak ponowien i odzyskiwania.
 */
static_assert(SprzatanieProcesu::RezerwacjaTerminalna::STAN_REZERWACJI == PROCES_ZABLOKOWANY &&
              SprzatanieProcesu::RezerwacjaTerminalna::STAN_TERMINALNY == PROCES_KONCZACY,
              "RezerwacjaTerminalna: stany musza odpowiadac scheduler.h");
__attribute__((noinline, cold)) static void zglos_rezerwacje_terminalna(int pid, const ZasobyDoZwolnienia& z) {
    char b[200]; size_t n = 0;
    auto txt = [&](const char* t) { while (*t && n + 1 < sizeof b) b[n++] = *t++; };
    auto dec = [&](uint64_t v) { char t[24]; int m = 0; do { t[m++] = char('0' + v % 10); v /= 10; } while (v); while (m && n + 1 < sizeof b) b[n++] = t[--m]; };
    auto hex = [&](uint64_t v) { txt("0x"); for (int s = 60; s >= 0; s -= 4) if (n + 1 < sizeof b) b[n++] = "0123456789abcdef"[(v >> s) & 0xF]; };
    txt("[LOADER] RETENCJA TERMINALNA pid="); dec(static_cast<uint64_t>(pid));
    txt(" gen="); dec(g_generacja_procesu[pid]);
    txt(" wynik_vmm="); if (z.wynik_vmm < 0) { txt("-"); dec(static_cast<uint64_t>(-static_cast<int64_t>(z.wynik_vmm))); } else dec(static_cast<uint64_t>(z.wynik_vmm));
    txt(" klasa="); dec(z.klasa_loadera);
    txt(" etap="); dec(z.etap_loadera);
    txt(" przestrzen="); hex(reinterpret_cast<uint64_t>(z.przestrzen_adresowa));
    txt(z.baza_stosu_jadra ? " stos=zachowany" : " stos=zwolniony");
    txt("\n"); b[n] = 0;
    klog_serial(b);
}

/* LOADER-OWN-FIX: odmowa przejecia (jeden log na odmowe; tozsamosc nowego zasobu, stan slotu, miejsce zachowania). */
__attribute__((noinline, cold)) static void zglos_odmowe_rezerwacji(int pid, int stan, void* przestrzen, void* stos,
                                                                    int wynik_vmm, uint8_t etap, bool w_slocie) {
    char b[200]; size_t n = 0;
    auto txt = [&](const char* t) { while (*t && n + 1 < sizeof b) b[n++] = *t++; };
    auto dec = [&](uint64_t v) { char t[24]; int m = 0; do { t[m++] = char('0' + v % 10); v /= 10; } while (v); while (m && n + 1 < sizeof b) b[n++] = t[--m]; };
    auto hex = [&](uint64_t v) { txt("0x"); for (int s = 60; s >= 0; s -= 4) if (n + 1 < sizeof b) b[n++] = "0123456789abcdef"[(v >> s) & 0xF]; };
    txt("[LOADER] ODMOWA RETENCJI TERMINALNEJ pid="); dec(static_cast<uint64_t>(pid));
    txt(" gen="); dec(g_generacja_procesu[pid]);
    txt(" stan="); dec(static_cast<uint64_t>(stan));
    txt(" wynik_vmm="); if (wynik_vmm < 0) { txt("-"); dec(static_cast<uint64_t>(-static_cast<int64_t>(wynik_vmm))); } else dec(static_cast<uint64_t>(wynik_vmm));
    txt(" etap="); dec(etap);
    txt(" przestrzen="); hex(reinterpret_cast<uint64_t>(przestrzen));
    txt(stos ? " stos=zachowany" : " stos=zwolniony");
    txt(w_slocie ? " tozsamosc=slot-rezerwacji\n" : " tozsamosc=brak-slotu\n"); b[n] = 0;
    klog_serial(b);
}

/*
 * Odmowa przejecia (niedostepna przy poprawnym dzialaniu: slot PUSTY ma zawsze wolny rekord, a rezerwacji loadera nie
 * zmienia zadna inna sciezka - raport LOADER-OWN-FIX). Gdy slot jest nadal rezerwacja (ZABLOKOWANY), a rekord jest
 * zajety: istniejacy rekord NIE jest nadpisywany; tozsamosc NOWEGO zasobu zostaje trwale w polach rezerwacji
 * (przestrzen, stos tylko gdy niezwolniony), przypisana do PID i generacji - slot ZABLOKOWANY nigdy nie wraca do puli
 * (WyborSlotuProcesu wymaga PUSTY, ocen_zadanie -> Zajety, reaper go nie dotyka, pomiar pamieci BWS go pomija).
 * Pola wykonania (CR3, RSP, szczyt stosu) zerowane. Slot w innym stanie nie jest rezerwacja wolajacego - nie jest
 * modyfikowany (tylko log).
 */
extern "C" bool scheduler_rezerwacja_loadera_terminalna(int pid, void* przestrzen, void* baza_stosu_jadra,
                                                        int wynik_vmm, uint8_t etap_loadera) {
    if (pid <= 0 || pid >= MAKS_PROCESOW) return false;
    const StanPrzerwan stan_irq = zapisz_i_wylacz_przerwania();
    proces_t& proces = tablica_procesow[pid];
    ZasobyDoZwolnienia& z = zasoby_do_zwolnienia[pid];
    const int stan = odczytaj_stan_procesu(proces);
    const bool przejeta = SprzatanieProcesu::RezerwacjaTerminalna::przejmij(
        stan, z, przestrzen, baza_stosu_jadra, wynik_vmm, etap_loadera);
    bool w_slocie = false;
    if (!przejeta && stan == SprzatanieProcesu::RezerwacjaTerminalna::STAN_REZERWACJI &&
        wynik_vmm != SprzatanieProcesu::RezerwacjaTerminalna::WYNIK_ZNISZCZONA) {
        proces.przestrzen_adresowa = przestrzen;
        proces.baza_stosu_jadra = reinterpret_cast<uint64_t>(baza_stosu_jadra);
        proces.szczyt_stosu_jadra = 0;
        proces.cr3 = 0;
        proces.kernel_rsp = 0;
        proces.poziom_zaufania = PZB_PIASKOWNICA;
        proces.uprawnienia = PRAWA_BRAK;
        w_slocie = true;
    }
    if (przejeta) {
        proces.przestrzen_adresowa = nullptr;
        proces.cr3 = 0;
        proces.kernel_rsp = 0;
        proces.baza_stosu_jadra = 0;
        proces.szczyt_stosu_jadra = 0;
        proces.poziom_zaufania = PZB_PIASKOWNICA;
        proces.uprawnienia = PRAWA_BRAK;
        kolejki_zdarzen[pid] = {};
        termin_wybudzenia_zdarzenia[pid] = 0;
        wygasl_timeout_zdarzenia[pid] = false;
        ustaw_stan_procesu(proces, SprzatanieProcesu::RezerwacjaTerminalna::STAN_TERMINALNY);
    }
    przywroc_przerwania(stan_irq);
    if (przejeta) zglos_rezerwacje_terminalna(pid, z);
    else zglos_odmowe_rezerwacji(pid, stan, przestrzen, baza_stosu_jadra, wynik_vmm, etap_loadera, w_slocie);
    return przejeta;
}

extern "C" void scheduler_nowy_proces_w_slocie(int pid) {
    if (pid <= 0 || pid >= MAKS_PROCESOW) return;
    const StanPrzerwan stan_irq = zapisz_i_wylacz_przerwania();
    g_generacja_procesu[pid] = g_nastepna_generacja++;
    g_czas_startu_procesu[pid] = zegar_rozliczania();
    g_rozliczanie_cpu.nowy_proces(pid);
    PcmSchedDiag::reset_pid(static_cast<uint32_t>(pid));
    przywroc_przerwania(stan_irq);
}

extern "C" uint64_t scheduler_generacja_procesu(int pid) {
    if (pid <= 0 || pid >= MAKS_PROCESOW) return 0;
    return __atomic_load_n(&g_generacja_procesu[pid], __ATOMIC_ACQUIRE);
}

/* Petla PID 0: wolane z IF=0 tuz przed "sti; hlt" oraz po przebudzeniu. */
extern "C" void scheduler_bezczynnosc_poczatek() {
    if (aktualny_pid != 0) return;
    g_rozliczanie_cpu.bezczynnosc_poczatek(zegar_rozliczania());
}
extern "C" void scheduler_bezczynnosc_koniec() {
    const StanPrzerwan stan_irq = zapisz_i_wylacz_przerwania();
    g_rozliczanie_cpu.bezczynnosc_koniec(zegar_rozliczania());
    przywroc_przerwania(stan_irq);
}

/* Spojna migawka wszystkich slotow: krotka sekcja bez przerwan, bez alokacji i bez kopiowania do Ring 3. */
extern "C" void scheduler_migawka_procesow(SchedulerMigawka* out) {
    if (!out) return;
    const StanPrzerwan stan_irq = zapisz_i_wylacz_przerwania();
    const RozliczanieCpu::Migawka m = g_rozliczanie_cpu.migawka(zegar_rozliczania());
    out->teraz_ns = m.teraz_ns;
    out->rozliczony_ns = m.rozliczony_ns;
    out->bezczynnosc_ns = m.bezczynnosc_ns;
    out->okres_ticku_ns = g_rozliczanie_cpu.okres_ticku_ns;
    out->zrodlo = g_rozliczanie_cpu.zrodlo;
    out->pid_biezacy = aktualny_pid;
    for (int pid = 0; pid < MAKS_PROCESOW; ++pid) {
        const proces_t& q = tablica_procesow[pid];
        SchedulerSlotMigawki& w = out->sloty[pid];
        w = {};
        w.stan = odczytaj_stan_procesu(q);
        w.poziom = q.poziom_zaufania;
        w.uprawnienia = q.uprawnienia;
        w.generacja = pid == 0 ? 0 : g_generacja_procesu[pid];
        w.czas_startu_ns = g_czas_startu_procesu[pid];
        w.cpu_ns = m.cpu_ns[pid];
        w.przestrzen = q.przestrzen_adresowa;
        w.granica_sterty = q.granica_sterty;
        size_t i = 0;
        for (; i + 1 < sizeof(w.sciezka) && i < sizeof(q.sciezka_pliku) && q.sciezka_pliku[i]; ++i)
            w.sciezka[i] = q.sciezka_pliku[i];
        w.sciezka[i] = '\0';
    }
    przywroc_przerwania(stan_irq);
}
