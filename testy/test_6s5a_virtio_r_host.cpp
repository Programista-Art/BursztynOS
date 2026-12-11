// Faza 6-S.5a-VIRTIO-R: test hosta korekty loadera - wybor slotu procesu z pominieciem slotu stosu Ring 0 terminalnego.
// Uzywa PRODUKCYJNYCH: jadro/fs/wybor_slotu_procesu.h (ta sama funkcja co loader.cpp) oraz jadro/mm/stos_jadra.cpp
// (dolaczony przez srodowisko testu R2: atrapy PMM/VMM z wymuszanym wynikiem zwolnienia per PA).
// Srodowisko R2 dolaczone bez jego main (asercje R2 uruchamia osobny krok regresji).
#define main bsr2_main_nieuzywany
#include "testy/test_6s5a_boot_safe_r2_host.cpp"
#undef main
#include "jadro/fs/wybor_slotu_procesu.h"

namespace {
constexpr int MAKS = 8;   // model tablicy procesow (PID 0 = jadro)
bool g_zajety[MAKS];

int wybierz_slot() {
    int wywolan_pusty = 0;
    const int pid = WyborSlotuProcesu::wybierz(
        MAKS, [&](int i) { ++wywolan_pusty; return !g_zajety[i]; }, [](int i) { return stos_jadra_slot_terminalny(i); });
    CHECK(wywolan_pusty <= MAKS - 1);   // jedno przejscie, bez ponowien
    return pid;
}

// Slot stosu `pid` staje sie terminalny produkcyjna sciezka R2 (PMM odmawia ramki k, rekord terminalny).
void uczyn_terminalnym(int pid, W w) {
    const auto pa = przygotuj_stos(pid);
    g_wymus[pa[1]] = w;
    CHECK(!stos_jadra_zwolnij_sprawdzone(pid) && stos_jadra_slot_terminalny(pid));
}

void t_wybor_slotu() {
    g_scen = "loader-niski-slot-terminalny"; reset(); reset_stosy();
    for (auto& z : g_zajety) z = false;
    CHECK(wybierz_slot() == 1);
    uczyn_terminalnym(1, W::ZATRZYMANA_BEZ_SANITYZACJI);
    CHECK(wybierz_slot() == 2);                                    // nizszy terminalny nie blokuje
    WlasnoscRamek::RekordZasobu r{};
    CHECK(stos_jadra_rekord(1, &r) && r.terminalny);                // rekord terminalny nienaruszony
    uint64_t b = 0, t = 0;
    const int m0 = g_mapowan;
    CHECK(!stos_jadra_przydziel(1, &b, &t) && g_mapowan == m0);     // pamiec stosu terminalnego nie jest uzywana ponownie

    g_scen = "loader-mieszane"; reset(); reset_stosy();
    for (auto& z : g_zajety) z = false;
    g_zajety[1] = g_zajety[3] = true;
    uczyn_terminalnym(2, W::PMM_NIEGOTOWY);
    uczyn_terminalnym(4, W::NIE_ZARZADZANA);                        // anomalia tez terminalna
    CHECK(wybierz_slot() == 5);

    g_scen = "loader-wyczerpanie"; reset(); reset_stosy();
    for (auto& z : g_zajety) z = false;
    for (int i = 1; i < MAKS; i += 2) g_zajety[i] = true;
    for (int i = 2; i < MAKS; i += 2) uczyn_terminalnym(i, W::ODMOWA_STRAZNIKA);
    CHECK(wybierz_slot() == -1);                                   // ograniczona porazka
    CHECK(wybierz_slot() == -1);                                   // stan bez zmian (rekordy nie kasowane)
    for (int i = 2; i < MAKS; i += 2) CHECK(stos_jadra_slot_terminalny(i));

    g_scen = "loader-pid0-i-zakres"; reset(); reset_stosy();
    for (auto& z : g_zajety) z = true;
    g_zajety[0] = false;
    CHECK(wybierz_slot() == -1);                                   // PID 0 (jadro) nigdy
    CHECK(!stos_jadra_slot_terminalny(-1) && !stos_jadra_slot_terminalny(static_cast<int>(PZB_MAKS_PROCESOW)));
}
}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    t_wybor_slotu();
    std::printf("[VIRTIO-R loader] asercje ok=%d fail=%d\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
