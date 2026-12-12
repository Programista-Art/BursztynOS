/*
 * 6-S.5a-FAIL-PREP, scenariusze F-H4 i F-DMA (WYLACZNIE kopia diagnostyczna pmm.cpp; dolaczane w przestrzeni
 * anonimowej przed zeruj_przez_hhdm).
 *
 * F-H4 - punkt wstrzykniecia: predykat zapisu w decyzji sanityzacji (decyzja_sanityzacji -> HhdmKontrakt::
 *   ocen_sanityzacje, argument `zapis_dozwolony`). Dla DOKLADNIE jednej uzbrojonej ramki (g_diag6s5af_pa) predykat
 *   zwraca falsz - jak dla strony z aliasem HHDM tylko do odczytu. Produkcyjna decyzja zwraca ALIAS_TYLKO_DO_ODCZYTU,
 *   produkcyjne liczniki rosna, PmmZwolnijRamke zwraca ZATRZYMANA_BEZ_SANITYZACJI (6) bez zerowania i bez zmiany
 *   bitmapy. Zadna dereferencja HHDM nie jest psuta (brak sztucznego #PF). Inne ramki: predykat produkcyjny bez zmian.
 * F-H4 i F-DMA - obserwacja (BEZ wplywu na wynik): wejscia PmmZwolnijRamke / PmmZwolnijCiagleRamki obejmujace
 *   uzbrojona ramke / zakresy (proba zwolnienia fizycznego widziana niezaleznie od wlasciciela).
 */
#if BURSZTYN_DIAG_6S5A_F && (BURSZTYN_DIAG_6S5A_F_SCENARIUSZ == DIAG6S5AF_FH4 || BURSZTYN_DIAG_6S5A_F_SCENARIUSZ == DIAG6S5AF_FDMA)
inline bool diag6s5af_przecina(uint64_t a, uint64_t n, uint64_t b, uint64_t m) {
    if (n == 0 || m == 0 || n > (1ULL << 40) || m > (1ULL << 40)) return false;
    return a < b + m * ROZMIAR_STRONY && b < a + n * ROZMIAR_STRONY;
}
inline void diag6s5af_wejscie_zwolnienia(uint64_t adres, uint64_t liczba_ramek) {
#if BURSZTYN_DIAG_6S5A_F_SCENARIUSZ == DIAG6S5AF_FH4
    const uint64_t pa = g_diag6s5af_pa;
    if (pa != 0 && diag6s5af_przecina(adres, liczba_ramek, pa, 1)) {
        g_diag6s5af_dowod.p[FH4_WEJSCIA_PA] = g_diag6s5af_dowod.p[FH4_WEJSCIA_PA] + 1;
    }
#else
    for (int i = 0; i < 2; ++i) {
        const uint64_t pa = g_diag6s5af_zakres_pa[i], n = g_diag6s5af_zakres_n[i];
        if (pa != 0 && diag6s5af_przecina(adres, liczba_ramek, pa, n)) {
            g_diag6s5af_dowod.p[FD_WEJSCIA_ZAKRESOW] = g_diag6s5af_dowod.p[FD_WEJSCIA_ZAKRESOW] + 1;
        }
    }
#endif
}
/* Zapis sanityzacji (zeruj_przez_hhdm) obejmujacy uzbrojona ramke / zakresy: oczekiwane 0 w obu scenariuszach. */
inline void diag6s5af_sanityzacja(uint64_t adres, uint64_t bajty) {
    const uint64_t n = (bajty + ROZMIAR_STRONY - 1) / ROZMIAR_STRONY;
#if BURSZTYN_DIAG_6S5A_F_SCENARIUSZ == DIAG6S5AF_FH4
    const uint64_t pa = g_diag6s5af_pa;
    if (pa != 0 && diag6s5af_przecina(adres, n, pa, 1)) {
        g_diag6s5af_dowod.p[FH4_SANITYZACJE_PA] = g_diag6s5af_dowod.p[FH4_SANITYZACJE_PA] + 1;
    }
#else
    for (int i = 0; i < 2; ++i) {
        const uint64_t pa = g_diag6s5af_zakres_pa[i], m = g_diag6s5af_zakres_n[i];
        if (pa != 0 && diag6s5af_przecina(adres, n, pa, m)) {
            g_diag6s5af_dowod.p[FD_SANITYZACJE_ZAKRESOW] = g_diag6s5af_dowod.p[FD_SANITYZACJE_ZAKRESOW] + 1;
        }
    }
#endif
}
#endif
#if BURSZTYN_DIAG_6S5A_F && BURSZTYN_DIAG_6S5A_F_SCENARIUSZ == DIAG6S5AF_FH4
/* Pod BlokadaPMM (wywolanie z decyzja_sanityzacji). `produkcyjny` = wynik reguly ObrazJadra::ramka_dopuszcza_zapis. */
inline bool diag6s5af_fh4_zapis(uint64_t pa, bool produkcyjny) {
    if (g_diag6s5af_pa != 0 && pa == g_diag6s5af_pa) {
        g_diag6s5af_dowod.p[FH4_TRAFIENIA] = g_diag6s5af_dowod.p[FH4_TRAFIENIA] + 1;
        return false;
    }
    return produkcyjny;
}
#endif
