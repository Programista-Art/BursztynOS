/*
 * Faza 6-S.5a (akceptacja natywna) - WYLACZNIE wariant diagnostyczny. Dolaczany na KONCU kopii diagnostycznej
 * jadro/bws/bws_nowoczesne.cpp (poza anonimowa przestrzenia nazw - laczenie extern "C"). Odczyty i sterowanie
 * wstrzyknieciem dla sterownika diag6s5a_sterownik.inc (kernel.cpp).
 */
#if BURSZTYN_DIAG_6S5A
extern "C" bool bws_diag6s5a_obiekt(uint64_t handle, uint32_t* stron, uint64_t* pa, uint32_t pa_max, uint32_t* mapowania) {
    uint32_t oi = 0;
    ShmObiekt* o = shm_z_handle(handle, &oi);
    if (!o) return false;
    if (stron) *stron = o->stron;
    if (mapowania) *mapowania = o->mapowania;
    for (uint32_t i = 0; pa && i < o->stron && i < pa_max; ++i) pa[i] = o->fizyczne[i];
    return true;
}
extern "C" bool bws_diag6s5a_rekord_wycofania(int pid, uint32_t* stron, uint64_t* adres, uint32_t* mapowania) {
    if (pid <= 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW) || !shm_mapowania[pid]) return false;
    for (uint32_t i = 0; i < SHM_MAPOWAN_NA_PROCES; ++i) {
        const ShmMapowanie& m = shm_mapowania[pid][i];
        if (!m.aktywne || !m.wycofywane) continue;
        if (stron) *stron = m.stron;
        if (adres) *adres = m.adres;
        if (mapowania) *mapowania = m.obiekt < SHM_OBIEKTOW_MAX ? shm[m.obiekt].mapowania : 0xFFFFFFFFU;
        return true;
    }
    return false;
}
extern "C" void bws_diag6s5a_uzbroj(int pid, uint64_t pa_mapowania, uint64_t pa_wycofania, uint32_t bledy) {
    g_diag6s5a_inj.pozostale_bledy = bledy;
    g_diag6s5a_inj.pa_porazka_mapowania = pa_mapowania;
    g_diag6s5a_inj.pa_blad_wycofania = pa_wycofania;
    g_diag6s5a_inj.pid = pid;
}
extern "C" void bws_diag6s5a_rozbroj() {
    g_diag6s5a_inj.pa_porazka_mapowania = 0;
    g_diag6s5a_inj.pa_blad_wycofania = 0;
    g_diag6s5a_inj.pid = -1;
}
// Obiekty procesu (wlasciciel) z liczba stron: handle w kolejnosci slotow (identyfikacja po liczbie stron).
extern "C" uint32_t bws_diag6s5a_obiekty_wlasciciela(int pid, uint64_t* h, uint32_t* stron, uint32_t maks) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < SHM_OBIEKTOW_MAX && n < maks; ++i) {
        if (!shm[i].aktywny || shm[i].owner_pid != pid) continue;
        h[n] = utworz_handle(i, shm[i].generacja);
        stron[n++] = shm[i].stron;
    }
    return n;
}
// Rekordy SHM wszystkich procesow (dla audytora hosta przez wyjscie szeregowe): (pid, adres, pa strony, wycofywane).
extern "C" uint32_t bws_diag6s5a_rekordy(int* pid, uint64_t* va, uint64_t* pa, uint8_t* wyc, uint32_t maks) {
    uint32_t n = 0;
    for (int p = 1; p < static_cast<int>(PZB_MAKS_PROCESOW); ++p) {
        if (!shm_mapowania[p]) continue;
        for (uint32_t i = 0; i < SHM_MAPOWAN_NA_PROCES; ++i) {
            const ShmMapowanie& m = shm_mapowania[p][i];
            if (!m.aktywne || m.obiekt >= SHM_OBIEKTOW_MAX || !shm[m.obiekt].fizyczne) continue;
            for (uint32_t s = 0; s < m.stron && s < shm[m.obiekt].stron; ++s) {
                if (n == maks) return 0xFFFFFFFFU;
                pid[n] = p; va[n] = m.adres + uint64_t(s) * STRONA; pa[n] = shm[m.obiekt].fizyczne[s]; wyc[n] = m.wycofywane;
                ++n;
            }
        }
    }
    return n;
}
extern "C" const Diag6s5aFailStop* bws_diag6s5a_failstop() { return &g_diag6s5a_fs; }
extern "C" void bws_diag6s5a_liczniki_wstrzykniec(uint32_t* map, uint32_t* odm) {
    *map = g_diag6s5a_inj.mapowania_odrzucone;
    *odm = g_diag6s5a_inj.odmapowania_odrzucone;
}
#endif
