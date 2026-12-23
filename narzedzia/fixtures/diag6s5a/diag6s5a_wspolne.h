#pragma once
/* Faza 6-S.5a (akceptacja natywna) - WYLACZNIE wariant diagnostyczny: typy wspolne BWS (diag6s5a_shm*.inc) i sterownika
 * w kernel.cpp (diag6s5a_sterownik.inc). Nie jest dolaczany w budowie produkcyjnej. */
#include <stdint.h>
struct Diag6s5aWstrzykniecie {
    volatile int pid;                       // proces celu (aktualny_pid przy shm_map / wlasciciel przestrzeni przy sprzataniu)
    volatile uint64_t pa_porazka_mapowania; // ramka, ktorej mapowanie ma sie nie udac (jednorazowo)
    volatile uint64_t pa_blad_wycofania;    // ramka, ktorej odmapowanie zwraca Blad bez usuniecia liscia
    volatile uint32_t pozostale_bledy;      // 0xFFFFFFFF = trwale (F2)
    volatile uint32_t mapowania_odrzucone, odmapowania_odrzucone;
};
struct Diag6s5aFailStop {
    volatile uint32_t liczba;
    int pid, stan;
    uint64_t cr3, rsp, przestrzen_pa, baza_stosu, szczyt_stosu, generacja;
    bool zarejestrowana, cr3_zgodny, rsp_w_stosie_procesu;
    bool rekord_jest, rekord_wycofywane;
    uint32_t rekord_stron, mapowania_obiektu;
    uint64_t rekord_adres, lisc_strony0, lisc_strony1;
};
