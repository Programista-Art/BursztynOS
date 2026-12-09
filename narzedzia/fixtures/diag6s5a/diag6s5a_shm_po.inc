/*
 * Faza 6-S.5a (akceptacja natywna) - WYLACZNIE wariant diagnostyczny. Dolaczany w kopii diagnostycznej
 * jadro/bws/bws_nowoczesne.cpp bezposrednio PO #include "shm_obiekty.inc" (wewnatrz anonimowej przestrzeni nazw;
 * zob. diag6s5a_shm.inc). Funkcje extern "C" dla sterownika: diag6s5a_bws_api.inc (koniec jednostki).
 */
#if BURSZTYN_DIAG_6S5A
#undef VmmMapujStroneWspoldzielona
#undef VmmOdmapujStroneWspoldzielonaWPrzestrzeni
static void diag6s5a_zapisz_failstop() {
    Diag6s5aFailStop& f = g_diag6s5a_fs;
    const int pid = aktualny_pid;
    f.pid = pid;
    f.stan = tablica_procesow[pid].stan;
    f.generacja = scheduler_generacja_procesu(pid);
    asm volatile("mov %%cr3, %0" : "=r"(f.cr3));
    asm volatile("mov %%rsp, %0" : "=r"(f.rsp));
    void* const p = tablica_procesow[pid].przestrzen_adresowa;
    uint64_t pa = 0;
    f.przestrzen_pa = WirtualnyDoFizycznego(p, &pa) ? pa : 0;
    f.zarejestrowana = VmmDiagPrzestrzenZarejestrowana(p);
    f.cr3_zgodny = (f.cr3 & 0x000FFFFFFFFFF000ULL) == f.przestrzen_pa && f.przestrzen_pa != 0;
    f.baza_stosu = tablica_procesow[pid].baza_stosu_jadra;
    f.szczyt_stosu = tablica_procesow[pid].szczyt_stosu_jadra;
    f.rsp_w_stosie_procesu = f.rsp >= f.baza_stosu && f.rsp < f.szczyt_stosu;
    f.rekord_jest = false;
    if (ShmMapowanie* m = shm_mapowania[pid]) {
        for (uint32_t i = 0; i < SHM_MAPOWAN_NA_PROCES; ++i) {
            if (!m[i].aktywne || !m[i].wycofywane) continue;
            f.rekord_jest = true;
            f.rekord_wycofywane = true;
            f.rekord_stron = m[i].stron;
            f.rekord_adres = m[i].adres;
            f.mapowania_obiektu = m[i].obiekt < SHM_OBIEKTOW_MAX ? shm[m[i].obiekt].mapowania : 0xFFFFFFFFU;
            f.lisc_strony0 = VmmDiagWpisLiscia(p, m[i].adres);
            f.lisc_strony1 = VmmDiagWpisLiscia(p, m[i].adres + STRONA);
            break;
        }
    }
    __atomic_add_fetch(&f.liczba, 1U, __ATOMIC_SEQ_CST);
}
#endif
