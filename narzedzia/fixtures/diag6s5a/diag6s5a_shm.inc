/*
 * Faza 6-S.5a (akceptacja natywna) - WYLACZNIE wariant diagnostyczny (BURSZTYN_DIAG_6S5A). NIE jest czescia zrodel
 * produkcyjnych: plik dolaczany tylko w izolowanej kopii .brb-build/6s5a-nat/diag-src (latka
 * narzedzia/fixtures/diag6s5a/zastosuj_latke.py) do jadro/bws/bws_nowoczesne.cpp PRZED funkcja fail-stop i PRZED
 * #include "shm_obiekty.inc".
 *
 * 1. Deterministyczne, waskie wstrzykniecie bledow (bez uszkadzania pamieci jadra):
 *    - porazka VmmMapujStroneWspoldzielona dla jednej wskazanej ramki obiektu (pid celu) - jednorazowa,
 *    - Blad (-1) VmmOdmapujStroneWspoldzielonaWPrzestrzeni dla jednej wskazanej ramki: lisc NIE jest usuwany (stan
 *      rzeczywisty: lisc istnieje), ograniczona liczba razy (F1: 2 = wycofanie w shm_map + sprzatanie w sciezce
 *      wyjscia w CR3 procesu; dopiero etap Shm odroczonego sprzatania schedulera usuwa lisc) albo trwale (F2: stan
 *      terminalny sprzatania).
 *    Przekierowanie wylacznie preprocesorem w tej jednostce (#define przed shm_obiekty.inc, #undef po nim).
 * 2. Zapis stanu w chwili decyzji fail-stop (przed wejsciem w istniejaca sciezke zakonczenia).
 * 3. Odczyty diagnostyczne obiektow i rekordow SHM dla sterownika w kernel.cpp.
 */
#ifndef BURSZTYN_DIAG_6S5A
#define BURSZTYN_DIAG_6S5A 0
#endif
#if BURSZTYN_DIAG_6S5A
extern "C" bool VmmDiagPrzestrzenZarejestrowana(void* pml4);
extern "C" uint64_t VmmDiagWpisLiscia(void* pml4, uint64_t va);
#include "narzedzia/fixtures/diag6s5a/diag6s5a_wspolne.h"
Diag6s5aWstrzykniecie g_diag6s5a_inj = {-1, 0, 0, 0, 0, 0};
Diag6s5aFailStop g_diag6s5a_fs = {};
extern "C" uint64_t scheduler_generacja_procesu(int pid);

static bool diag6s5a_cel(void* przestrzen) {
    const int p = g_diag6s5a_inj.pid;
    if (p <= 0 || p >= static_cast<int>(PZB_MAKS_PROCESOW)) return false;
    return aktualny_pid == p || (przestrzen && przestrzen == tablica_procesow[p].przestrzen_adresowa);
}
static bool diag6s5a_mapuj(void* va, void* pa, bool zapis) {
    if (g_diag6s5a_inj.pa_porazka_mapowania && reinterpret_cast<uint64_t>(pa) == g_diag6s5a_inj.pa_porazka_mapowania &&
        diag6s5a_cel(nullptr)) {
        g_diag6s5a_inj.pa_porazka_mapowania = 0;
        ++g_diag6s5a_inj.mapowania_odrzucone;
        return false;
    }
    return VmmMapujStroneWspoldzielona(va, pa, zapis);
}
static int diag6s5a_odmapuj_w(void* przestrzen, void* va, uint64_t pa) {
    if (g_diag6s5a_inj.pa_blad_wycofania && pa == g_diag6s5a_inj.pa_blad_wycofania && diag6s5a_cel(przestrzen) &&
        g_diag6s5a_inj.pozostale_bledy) {
        if (g_diag6s5a_inj.pozostale_bledy != 0xFFFFFFFFU) --g_diag6s5a_inj.pozostale_bledy;
        ++g_diag6s5a_inj.odmapowania_odrzucone;
        return -1;
    }
    return VmmOdmapujStroneWspoldzielonaWPrzestrzeni(przestrzen, va, pa);
}
struct ShmMapowanie;
static void diag6s5a_zapisz_failstop();   // definicja po shm_obiekty.inc (wymaga ShmMapowanie / shm)
#define DIAG6S5A_PRZED_FAILSTOP() diag6s5a_zapisz_failstop()
#define VmmMapujStroneWspoldzielona diag6s5a_mapuj
#define VmmOdmapujStroneWspoldzielonaWPrzestrzeni diag6s5a_odmapuj_w
#else
#define DIAG6S5A_PRZED_FAILSTOP() ((void)0)
#endif
