/*
 * 6-S.5a-FAIL-PREP, scenariusz F-H1 (WYLACZNIE kopia diagnostyczna vmm.cpp; dolaczane przed OpsInicjalizacjiVmm).
 *
 * Punkt wstrzykniecia: etap 7 kontraktu InicjalizujVMM (OpsInicjalizacjiVmm::hhdm_czytelny) - pierwsza walidacja
 * wykonywana PO zapisie CR3. Odczyt bazowego PML4 przez alias HHDM w nowym CR3 jest wykonywany NAPRAWDE (produkcyjne
 * hhdm_walidacji_rozruchu, ta sama sciezka i te same warunki); znieksztalcone jest wylacznie OCZEKIWANIE dla wpisu 0
 * (bit 9 AVL), wiec porownanie produkcyjne zwraca niezgodnosc. Szablon VmmInicjalizacja::inicjalizuj (niezmieniony)
 * przywraca poprzedni CR3 i zwraca HHDM_NIEDOSTEPNY; kernel.cpp (niezmieniony) wola zatrzymaj_start_pamieci.
 * Nic nie ustawia flag gotowosci ani wynikow - obserwujemy tylko wywolania Ops (liczniki, wartosci CR3).
 */
#if BURSZTYN_DIAG_6S5A_F && BURSZTYN_DIAG_6S5A_F_SCENARIUSZ == DIAG6S5AF_FH1
namespace {
inline void diag6s5af_fh1_cr3(unsigned licznik, unsigned pierwszy, uint64_t v) {
    const uint64_t n = g_diag6s5af_dowod.p[licznik];
    if (n < 4) g_diag6s5af_dowod.p[pierwszy + n] = v;
    g_diag6s5af_dowod.p[licznik] = n + 1;
}
inline void diag6s5af_fh1_licz(unsigned i) { g_diag6s5af_dowod.p[i] = g_diag6s5af_dowod.p[i] + 1; }

void diag6s5af_fh1_hex(char* b, uint64_t v) {
    b[0] = '0'; b[1] = 'x';
    for (int i = 0; i < 16; ++i) b[2 + i] = "0123456789ABCDEF"[(v >> (60 - 4 * i)) & 0xFU];
    b[18] = 0;
}

/* Oczekiwanie dla wpisu PML4[0] po wstrzyknieciu + zapis wartosci w rekordzie. Wywolywane w etapie 7 pod BlokadaVMM,
 * nowy CR3 aktywny, HHDM nieopublikowany. Odczyt PMM (statystyki, licznik wolnych) - kolejnosc VMM -> PMM dozwolona. */
uint64_t diag6s5af_fh1_oczekiwanie(uint64_t st0, uint64_t v0, uint64_t st256, uint64_t v256, uint64_t pa) {
    volatile Diag6s5aFDowod& d = g_diag6s5af_dowod;
    const uint64_t ocz = st0 ^ DIAG6S5AF_FH1_MASKA;
    d.p[FH1_HHDM_V0] = v0;
    d.p[FH1_ST_PML4_0] = st0;
    d.p[FH1_OCZEKIWANY_WSTRZ] = ocz;
    d.p[FH1_HHDM_V256] = v256;
    d.p[FH1_ST_PML4_256] = st256;
    d.p[FH1_PA_PML4] = pa;
    PmmStatystykiZwalniania st{};
    PmmPobierzStatystykiZwalniania(&st);
    d.p[FH1_WOLNE_PRZY_WSTRZ] = pmm_pobierz_wolne_ramki();
    d.p[FH1_ODMOWY_PRZY_WSTRZ] = st.odmowy_sanityzacji;
    d.p[FH1_ZATRZYMANE_PRZY_WSTRZ] = st.zatrzymane_ramki;
    d.p[FH1_DIRECT_MAP_PRZY_WSTRZ] = PmmDirectMapAktywny() ? 1 : 0;
    d.p[FH1_VMM_GOTOWY_PRZY_WSTRZ] = vmm_zainicjalizowany ? 1 : 0;
    diag6s5af_fh1_licz(FH1_WSTRZYKNIECIA);
    char a[19], b[19], c[19];
    diag6s5af_fh1_hex(a, d.p[FH1_CR3_ODCZYT0]);
    diag6s5af_fh1_hex(b, pa);
    diag6s5af_fh1_hex(c, ocz);
    char linia[160] = "[6S5A-F] FH1 WSTRZYKNIECIE etap=7 cr3_poprzedni=";
    size_t n = 0;
    while (linia[n]) ++n;
    auto dopisz = [&](const char* t) { while (*t && n + 1 < sizeof(linia)) linia[n++] = *t++; linia[n] = 0; };
    dopisz(a); dopisz(" cr3_nowy="); dopisz(b); dopisz(" oczekiwany_pml4_0="); dopisz(c); dopisz("\n");
    SerialLog(linia);
    return ocz;
}
} // namespace
#endif
