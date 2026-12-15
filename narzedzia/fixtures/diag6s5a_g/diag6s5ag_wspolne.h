#pragma once
/*
 * Bursztyn OS - Faza 6-S.5a-GPU-NATIVE-PREP: WYLACZNIE wariant diagnostyczny natywnej walidacji VirtIO-GPU (GPU-SAFE).
 *
 * Scenariusz GPU1 (pozytywny, bez wstrzykniec): G0 init, G1 kursor, G2 modeset, G3 potwierdzone zwolnienie starego
 * zasobu, WZ zwykle wycofanie przygotowanego trybu, G5 potwierdzony reset, G5R ponowna inicjalizacja. Sterownik
 * scenariusza (diag6s5ag_kernel.inc) wywoluje WYLACZNIE produkcyjne funkcje sterownika; haki (diag6s5ag_virtio_gpu.inc)
 * tylko ZAPISUJA obserwacje - nie zmieniaja zadnej decyzji, polecenia, odpowiedzi ani zwolnienia.
 * Latka (zastosuj_latke_g.py) wstawia punkty WYLACZNIE do izolowanej kopii zrodel; budowa produkcyjna tego pliku nie widzi.
 *
 * Rekord dowodowy: staly uklad bez dopelnien, odczyt hosta po zatrzymaniu VM. Wartosci sa TWIERDZENIAMI JADRA - host
 * porownuje je z niezaleznie odczytanym stanem (g_gpu_drivers przez DWARF, bitmapy PMM, QEMU query-pci / x-query-virtio,
 * rejestry, ELF/CFI). Rozbieznosc = odrzucenie; brak = niekompletne.
 */
#include <stdint.h>
/* Generowany przez zastosuj_latke_g.py WYLACZNIE w kopii diagnostycznej. */
#include "diag6s5ag_scenariusz.h"

#define DIAG6S5AG_GPU1 1

#if !defined(BURSZTYN_DIAG_6S5A_G) || BURSZTYN_DIAG_6S5A_G != 1 || !defined(BURSZTYN_DIAG_6S5A_G_SCENARIUSZ)
#error "6-S.5a-GPU-NATIVE-PREP: brak BURSZTYN_DIAG_6S5A_G_SCENARIUSZ"
#endif
#if BURSZTYN_DIAG_6S5A_G_SCENARIUSZ != DIAG6S5AG_GPU1
#error "6-S.5a-GPU-NATIVE-PREP: nieznany scenariusz"
#endif

#define DIAG6S5AG_MAGIA 0x3150455250555047ULL   /* bajty little-endian: "GPUPREP1" */
#define DIAG6S5AG_WERSJA 1ULL
#define DIAG6S5AG_SLOW 64
#define DIAG6S5AG_ZDARZEN 128
#define DIAG6S5AG_ZAKRESOW 384
#define DIAG6S5AG_PUNKTOW 7

/* Zdarzenie sladu: seq = numer kolejny (od 1) w calym sladzie; kolejnosc seq = kolejnosc wykonania na jedynym vCPU. */
struct Diag6s5aGZdarzenie {
    uint64_t seq;
    uint32_t rodzaj;      // ZD_*
    uint32_t polecenie;   // typ polecenia VirtIO-GPU (ZD_KOMENDA / ZD_BACKING / ZD_KURSOR), indeks punktu (ZD_PUNKT)
    uint64_t a, b, c, d, e;
};
static_assert(sizeof(Diag6s5aGZdarzenie) == 56, "uklad zdarzenia");

/* Zakres fizyczny (koalescencja kolejnych ramek z tablicy frames backingu). */
struct Diag6s5aGZakres {
    uint64_t pa;
    uint64_t strony;
};
static_assert(sizeof(Diag6s5aGZakres) == 16, "uklad zakresu");

struct Diag6s5aGDowod {
    uint64_t magia;
    uint64_t wersja;
    uint64_t scenariusz;
    uint64_t slowa;                 // DIAG6S5AG_SLOW
    uint64_t p[DIAG6S5AG_SLOW];
    uint64_t uzbrojony;             // 1 = haki zapisuja (od rozruchu do konca scenariusza), 0 = rozbrojone
    uint64_t liczba_zdarzen;        // zapisane (<= DIAG6S5AG_ZDARZEN)
    uint64_t przepelnienie_zdarzen; // zdarzenia utracone przy uzbrojeniu (> 0 = dowod niekompletny)
    uint64_t liczba_zakresow;
    uint64_t przepelnienie_zakresow;
    Diag6s5aGZdarzenie z[DIAG6S5AG_ZDARZEN];
    Diag6s5aGZakres zk[DIAG6S5AG_ZAKRESOW];
};
static_assert(sizeof(Diag6s5aGDowod) == 8 * (4 + DIAG6S5AG_SLOW + 5) + 56 * DIAG6S5AG_ZDARZEN + 16 * DIAG6S5AG_ZAKRESOW,
              "uklad rekordu dowodowego");

/* Rodzaje zdarzen. */
enum : uint32_t {
    ZD_KOMENDA = 1,        // controlq bez fence (send_command_locked): a=resource_id, b=ok, c=typ odpowiedzi, d=w<<32|h
    ZD_BACKING = 2,        // ATTACH/DETACH z fence: a=resource_id, b=fence wyslany, c=flagi odp | typ odp<<32,
                           //   d=fence_id odpowiedzi, e=wynik przed kontrola fence | wynik koncowy<<8 (GpuWynikKomendy)
    ZD_KURSOR = 3,         // cursorq: a=resource_id, b=zlecone (1/0)
    ZD_ALOKACJA = 4,       // gpu_fb_alloc udane: a=vaddr, b=strony, c=pierwszy zakres, d=liczba zakresow, e=strony w zakresach
    ZD_ZWOLNIENIE = 5,     // gpu_fb_free (vaddr != 0): a=vaddr, b=strony, c=pierwszy zakres, d=liczba zakresow,
                           //   e=wynik (1 zwolnione, 0 odmowa, 2 = w toku: zapis przed wywolaniem, uzupelniany po)
    ZD_ROZSTRZYGNIECIE = 6,// polityka losu backingu: a=resource_id, b=vaddr, c=dostep_zakonczony, d=strony, e=miejsce (1-4)
    ZD_RESET_ZADANIE = 7,  // virtio_gpu_reset: zapis statusu 0 (zadanie): a=dev
    ZD_RESET_POTWIERDZONY = 8,   // odczyt statusu == 0: a=odczytany status, b=pozostale iteracje
    ZD_RESET_NIEPOTWIERDZONY = 9,// brak odczytu 0 w terminie
    ZD_PUNKT = 10,         // granica punktu obserwacji: polecenie = indeks punktu, a = pmm_pobierz_wolne_ramki()
};

/* Indeksy p[]: twierdzenia sterownika scenariusza (wyniki produkcyjnych wywolan, stan prezentacji, PMM). */
enum : unsigned {
    G_ETAP = 0,                 // ostatni osiagniety punkt (1..7)
    G_DRV = 1,                  // adres VirtioGpuDriver (slot 0)
    G_DEV = 2,                  // adres VirtioPciDevice
    G_BDF = 3,                  // bus<<16 | slot<<8 | func
    G_PREZENTACJA = 4,          // PrezentacjaStartu::dozwolona() po przygotowaniu (1)
    G_W_WZORZEC_G0 = 5,         // virtio_gpu_render_test_pattern (pierwsza pelna ramka, SET_SCANOUT odroczony)
    G_W_KURSOR_KSZTALT = 6,     // virtio_gpu_cursor_set_shape
    G_W_KURSOR_RUCH = 7,        // virtio_gpu_cursor_move
    G_W_SETUP_G2 = 8,           // virtio_gpu_setup_framebuffer(1024x768)
    G_W_WZORZEC_G2 = 9,         // virtio_gpu_render_test_pattern (publikacja nowego zasobu)
    G_W_SETUP_WZ = 10,          // virtio_gpu_setup_framebuffer(800x600, prepare_only)
    G_W_WYCOFANIE = 11,         // virtio_gpu_rollback_modeset
    G_W_RESET = 12,             // virtio_gpu_reset
    G_W_REINIT = 13,            // virtio_gpu_init(dev)
    G_WOLNE0 = 14,              // .. 20: pmm_pobierz_wolne_ramki() w punktach 1..7
    G_TRYB_TESTOWY = 21,        // 1 = scenariusz odmowil (tryb testowy produkcji wykonalby wlasna sekwencje)
    G_HPET = 22,                // hpet_dostepny() przy starcie scenariusza
    G_KONIEC = 23,              // 1 = scenariusz zakonczony (rozbrojenie po G5R)
};

#define DIAG6S5AG_W_PRAWDA 1ULL
#define DIAG6S5AG_W_FALSZ 2ULL   /* 0 = wywolanie nie wykonane */

extern "C" {
extern volatile Diag6s5aGDowod g_diag6s5ag_dowod;
}
