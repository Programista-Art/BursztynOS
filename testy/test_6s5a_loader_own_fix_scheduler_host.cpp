/* Faza 6-S.5a-LOADER-OWN-FIX: wykonanie PRODUKCYJNEJ scheduler_rezerwacja_loadera_terminalna (wyciag bajtowy z
 * jadro/bws/scheduler.cpp przez testy/test_6s5a_loader_own_fix_scheduler.py). Zastapione wylacznie: prymitywy IRQ
 * (symulowany IF), klog_serial (licznik + kopia), HPET (brak). Moment publikacji obserwowany przez istniejacy w
 * produkcyjnym ustaw_stan_procesu hak diagnostyczny BURSZTYNDIAGGUIRUNTIME -> gui_perf_block (wolany PRZED zapisem
 * stanu, gdy aktualny_pid wskazuje slot). Logika przejecia, zerowania pol i publikacji nie jest powielana. */
#define BURSZTYNDIAGGUIRUNTIME 1
#include "scheduler.h"
#include "sprzatanie_procesu.h"
#include "zakonczenie_procesu.h"
#include "jadro/dzwiek/pcm_sched_diag.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static long checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); std::abort(); } } while (0)

/* ---- zastepstwa operacji uprzywilejowanych i zewnetrznych ---- */
static bool g_if = true;           // symulowany RFLAGS.IF
static int g_irq_off_calls = 0;
struct StanPrzerwan { uint64_t rflags; };
static inline StanPrzerwan zapisz_i_wylacz_przerwania() { ++g_irq_off_calls; StanPrzerwan s{g_if ? (1ULL << 9) : 0}; g_if = false; return s; }
static inline void przywroc_przerwania(StanPrzerwan s) { if (s.rflags & (1ULL << 9)) g_if = true; }
static std::vector<std::string> g_logi;
static std::vector<bool> g_logi_if;
void klog_serial(const char* s) { g_logi.push_back(s); g_logi_if.push_back(g_if); }
bool hpet_dostepny() { return false; }
uint64_t czas_monotoniczny_ns() { return 0; }

/* ---- globalne schedulera (definicje jak w scheduler.cpp; wartosci poczatkowe identyczne) ---- */
proces_t tablica_procesow[MAKS_PROCESOW] = {};
int aktualny_pid = -1;
volatile uint64_t globalne_zdarzenia_myszy = 1;
static uint64_t licznik_tykniec_zegara = 0;
static uint64_t g_generacja_procesu[MAKS_PROCESOW] = {};
static uint64_t termin_wybudzenia_myszy[MAKS_PROCESOW] = {};
static uint64_t termin_wybudzenia_zdarzenia[MAKS_PROCESOW] = {};
static bool wygasl_timeout_zdarzenia[MAKS_PROCESOW] = {};

/* Obserwacja chwili publikacji (przed zapisem stanu). */
struct Migawka { bool byla; int stan; bool irq_off; bool rekord_terminalny; uint8_t etap; void* przestrzen;
                 uint64_t cr3, rsp, baza, szczyt, pzb, prawa; uint32_t glowa, ogon; uint64_t termin; bool wygasl; };
/* ---- reaper: rejestratory operacji zewnetrznych (wywolania per PID) ---- */
#include "wyciag_hooki.inc"
static void* zasoby_przestrzen_pid(int pid);
struct Wywolania { int bws = 0, pcm = 0, shm = 0, translacja = 0, zniszcz = 0, stos = 0, fpu = 0; void* zniszczona = nullptr; };
static Wywolania g_w[MAKS_PROCESOW];
static int g_wynik_zniszczenia = 0;          // 0 zniszczona
static bool g_stos_zwolnij_ok = true;
static inline uint64_t odczytaj_cr3() { return 0x1000; }   // CR3 jadra (PID 0), rozny od przestrzeni procesu
void fpu_reset_process(int pid) { ++g_w[pid].fpu; }
bool stos_jadra_zwolnij_sprawdzone(int pid) { ++g_w[pid].stos; return g_stos_zwolnij_ok; }
bool WirtualnyDoFizycznego(const void* va, uint64_t* pa) {
    *pa = (reinterpret_cast<uint64_t>(va) & 0xFFFFFFFFULL) & ~0xFFFULL; return true;
}
extern "C" int VmmZniszczPrzestrzenProcesuSprawdzona(void* pml4) {
    for (int i = 1; i < MAKS_PROCESOW; ++i) if (zasoby_przestrzen_pid(i) == pml4) { ++g_w[i].zniszcz; g_w[i].zniszczona = pml4; }
    return g_wynik_zniszczenia;
}
extern "C" bool pcm_posprzataj_proces(uint32_t pid, uint64_t) { ++g_w[pid].pcm; return true; }
extern "C" void bws_nowoczesne_posprzataj_proces(int pid, bool) { ++g_w[pid].bws; }
extern "C" bool bws_nowoczesne_odmapuj_shm_procesu(int pid, void*) { ++g_w[pid].shm; return true; }
static Migawka g_m{};
static int g_publikacje = 0;   // wywolania haka publikacji (ustaw_stan_procesu dla slotu aktualny_pid)
static void gui_perf_block(int pid);

/* Hooki sa w tescie zdefiniowane (rejestratory), wiec produkcyjne sprawdzenia `if (hook)` sa zawsze prawdziwe:
 * -Waddress wynika wylacznie z zastepstw testu, nie z kodu produkcyjnego (w jadrze symbole sa slabe). */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Waddress"
namespace {
#include "wyciag_rekord.inc"
#include "wyciag_reaper.inc"
}
#pragma GCC diagnostic pop
static void* zasoby_przestrzen_pid(int pid) { return zasoby_do_zwolnienia[pid].przestrzen_adresowa; }
#include "wyciag_przejecie.inc"

static void gui_perf_block(int pid) {
    ++g_publikacje;
    const proces_t& p = tablica_procesow[pid];
    const ZasobyDoZwolnienia& z = zasoby_do_zwolnienia[pid];
    g_m = {true, p.stan, !g_if, z.blad_terminalny, static_cast<uint8_t>(z.etap.etap), z.przestrzen_adresowa,
           p.cr3, p.kernel_rsp, p.baza_stosu_jadra, p.szczyt_stosu_jadra, p.poziom_zaufania, p.uprawnienia,
           kolejki_zdarzen[pid].glowa, kolejki_zdarzen[pid].ogon, termin_wybudzenia_zdarzenia[pid], wygasl_timeout_zdarzenia[pid]};
}

namespace RT = SprzatanieProcesu::RezerwacjaTerminalna;
static void* const P1 = reinterpret_cast<void*>(0xffff800000123000ULL);
static void* const P2 = reinterpret_cast<void*>(0xffff800000456000ULL);
static void* const S1 = reinterpret_cast<void*>(0xffff800000a00000ULL);

static void reset() {
    for (int i = 0; i < MAKS_PROCESOW; ++i) {
        tablica_procesow[i] = {}; zasoby_do_zwolnienia[i] = {}; kolejki_zdarzen[i] = {};
        termin_wybudzenia_myszy[i] = termin_wybudzenia_zdarzenia[i] = 0; wygasl_timeout_zdarzenia[i] = false;
        g_generacja_procesu[i] = 0; g_w[i] = {}; g_niespojnosc_sprzatania_zgloszona[i] = false;
    }
    g_wynik_zniszczenia = 0; g_stos_zwolnij_ok = true;
    g_logi.clear(); g_logi_if.clear(); g_m = {}; g_publikacje = 0; g_if = true; aktualny_pid = -1; licznik_tykniec_zegara = 0;
}

/* Slot jak u loadera w trakcie budowy: ZABLOKOWANY, pola wykonania ustawione (albo nie - przed inicjalizacja). */
static void rezerwacja(int pid, uint64_t gen, bool pola) {
    proces_t& p = tablica_procesow[pid];
    p.pid = static_cast<uint64_t>(pid); p.stan = PROCES_ZABLOKOWANY; g_generacja_procesu[pid] = gen;
    std::snprintf(p.sciezka_pliku, sizeof p.sciezka_pliku, "/APPS/TEST%d.BUR", pid);
    if (pola) {
        p.przestrzen_adresowa = P1; p.cr3 = 0x123000; p.kernel_rsp = 0xffff800000a03f00ULL;
        p.baza_stosu_jadra = reinterpret_cast<uint64_t>(S1); p.szczyt_stosu_jadra = p.baza_stosu_jadra + 0x4000;
        p.poziom_zaufania = 2; p.uprawnienia = 0xff;
        kolejki_zdarzen[pid].glowa = 3; kolejki_zdarzen[pid].ogon = 1; termin_wybudzenia_zdarzenia[pid] = 99;
        wygasl_timeout_zdarzenia[pid] = true;
    }
}

static bool w_logu(size_t i, const char* fragment) { return i < g_logi.size() && g_logi[i].find(fragment) != std::string::npos; }

/* Zadna istniejaca sciezka wyboru/budzenia/zakonczenia nie czyni slotu uruchamialnym ani nie zmienia rekordu. */
static void sciezki_istniejace(int pid, int stan_oczekiwany) {
    const ZasobyDoZwolnienia przed = zasoby_do_zwolnienia[pid];
    CHECK(!proces_moze_byc_uruchomiony(pid));
    WybudzProcesyOczekujaceNaMysz();
    scheduler_wybudz_klawiature();
    licznik_tykniec_zegara = ~0ULL >> 2; termin_wybudzenia_myszy[pid] = 1; termin_wybudzenia_zdarzenia[pid] = 1;
    obsluz_timeouty_myszy();
    termin_wybudzenia_myszy[pid] = 0; termin_wybudzenia_zdarzenia[pid] = 0;
    CHECK(tablica_procesow[pid].stan == stan_oczekiwany);
    const int wz = zazadaj_zakonczenia_impl(pid, false);
    const int wt = zazadaj_zakonczenia_impl(pid, true);
    if (stan_oczekiwany == PROCES_KONCZACY) CHECK(wz == 2 && wt == 2);   // JuzWTrakcie - bez skutku
    else CHECK(wz == 0 && wt == 0);                                     // Zajety - odmowa
    CHECK(tablica_procesow[pid].stan == stan_oczekiwany && !proces_moze_byc_uruchomiony(pid));
    CHECK(std::memcmp(&przed, &zasoby_do_zwolnienia[pid], sizeof przed) == 0);
    CHECK(g_if);
}

/* ---- PRODUKCYJNY reaper (posprzataj_zakonczone_procesy) ---- */
static bool bez_operacji(int pid) {
    const Wywolania& w = g_w[pid];
    return !w.bws && !w.pcm && !w.shm && !w.zniszcz && !w.stos && !w.fpu;
}
static void tiki(int n, int pid_biezacy = 0) { for (int i = 0; i < n; ++i) posprzataj_zakonczone_procesy(pid_biezacy); }

/* Slot niedozwolony dla reapera: po wielu cyklach slot i rekord bajtowo bez zmian, zero operacji zwolnienia. */
static void nietkniety(int pid, int cykle) {
    const proces_t slot = tablica_procesow[pid]; const ZasobyDoZwolnienia rek = zasoby_do_zwolnienia[pid];
    const uint64_t gen = g_generacja_procesu[pid];
    tiki(cykle);
    const proces_t& p = tablica_procesow[pid]; const ZasobyDoZwolnienia& z = zasoby_do_zwolnienia[pid]; const Wywolania& w = g_w[pid];
    if (std::memcmp(&slot, &p, sizeof slot) || std::memcmp(&rek, &z, sizeof rek) || !bez_operacji(pid))
        std::fprintf(stderr, "REAPER NIEDOZWOLONE SPRZATANIE pid=%d gen=%llu stan %d->%d slot.przestrzen %p->%p slot.stos 0x%llx->0x%llx "
                    "rekord.przestrzen %p->%p rekord.oczekuje %d->%d zniszcz=%d (przestrzen %p) stos=%d bws=%d pcm=%d shm=%d fpu=%d\n",
                    pid, (unsigned long long)g_generacja_procesu[pid], slot.stan, p.stan, slot.przestrzen_adresowa, p.przestrzen_adresowa,
                    (unsigned long long)slot.baza_stosu_jadra, (unsigned long long)p.baza_stosu_jadra, rek.przestrzen_adresowa,
                    z.przestrzen_adresowa, rek.oczekuje, z.oczekuje, w.zniszcz, w.zniszczona, w.stos, w.bws, w.pcm, w.shm, w.fpu);
    CHECK(std::memcmp(&slot, &tablica_procesow[pid], sizeof slot) == 0);
    CHECK(std::memcmp(&rek, &zasoby_do_zwolnienia[pid], sizeof rek) == 0);
    CHECK(bez_operacji(pid) && g_generacja_procesu[pid] == gen);
    CHECK(tablica_procesow[pid].stan != PROCES_PUSTY && tablica_procesow[pid].stan != PROCES_GOTOWY);
    CHECK(!proces_moze_byc_uruchomiony(pid));
}

static int reaper_scenariusze() {
    int scen = 0;
    /* R1. Poprawny KONCZACY z oczekujacym rekordem: sprzatanie postepuje do PUSTY (semantyka bez zmian). */
    {
        reset(); rezerwacja(2, 21, true); tablica_procesow[2].stan = PROCES_GOTOWY; aktualny_pid = 2;
        CHECK(zazadaj_zakonczenia_impl(2, true) == 1);   // produkcyjne zadanie zakonczenia z timera
        aktualny_pid = -1;
        CHECK(tablica_procesow[2].stan == PROCES_KONCZACY && zasoby_do_zwolnienia[2].oczekuje);
        CHECK(zasoby_do_zwolnienia[2].przestrzen_adresowa == P1);
        tiki(1, 2);                                       // proces biezacy pomijany
        CHECK(bez_operacji(2) && tablica_procesow[2].stan == PROCES_KONCZACY);
        int n = 0; while (tablica_procesow[2].stan == PROCES_KONCZACY && n < 32) { tiki(1); ++n; }
        CHECK(tablica_procesow[2].stan == PROCES_PUSTY && !zasoby_do_zwolnienia[2].oczekuje && !zasoby_do_zwolnienia[2].blad_terminalny);
        CHECK(g_w[2].zniszcz == 1 && g_w[2].zniszczona == P1 && g_w[2].stos == 1 && g_w[2].bws >= 1 && g_w[2].fpu == 1);
        CHECK(!tablica_procesow[2].przestrzen_adresowa && !tablica_procesow[2].kernel_rsp && !tablica_procesow[2].baza_stosu_jadra);
        CHECK(zasoby_do_zwolnienia[2].przestrzen_adresowa == nullptr && zasoby_do_zwolnienia[2].baza_stosu_jadra == nullptr);
        const Wywolania w = g_w[2]; tiki(5);
        CHECK(std::memcmp(&w, &g_w[2], sizeof w) == 0);  // brak ponownego sprzatania
        ++scen;
    }
    /* R2. Blad sprzatania (odmowa zwolnienia stosu) -> BladTerminalny; rekord terminalny nie jest ponawiany. */
    {
        reset(); rezerwacja(4, 41, true); tablica_procesow[4].stan = PROCES_GOTOWY;
        CHECK(zazadaj_zakonczenia_impl(4, true) == 1);
        g_stos_zwolnij_ok = false;
        int n = 0; while (zasoby_do_zwolnienia[4].oczekuje && n < 32) { tiki(1); ++n; }
        CHECK(zasoby_do_zwolnienia[4].blad_terminalny && tablica_procesow[4].stan == PROCES_KONCZACY && g_w[4].stos == 1);
        CHECK(g_logi.size() == 1 && w_logu(0, "[SPRZATANIE] BLAD TERMINALNY pid=04"));
        g_stos_zwolnij_ok = true; g_w[4] = {}; g_logi.clear();
        nietkniety(4, 8);
        CHECK(g_logi.empty());
        ++scen;
    }
    /* R3. NIESPOJNOSC: rezerwacja ZABLOKOWANY + rekord oczekuje (stary zasob) + odmowa przejecia (nowy zasob w slocie)
     *     przez PRODUKCYJNA scheduler_rezerwacja_loadera_terminalna -> reaper nie moze sprzatac ani wymazac tozsamosci. */
    for (int stos = 0; stos < 2; ++stos) {
        reset(); rezerwacja(6, 61, true);
        ZasobyDoZwolnienia& z = zasoby_do_zwolnienia[6];
        z.przestrzen_adresowa = P2; z.oczekuje = true;
        CHECK(!scheduler_rezerwacja_loadera_terminalna(6, P1, stos ? S1 : nullptr, RT::WYNIK_ZATRZYMANA, RT::ETAP_MAPOWANIE));
        CHECK(tablica_procesow[6].stan == PROCES_ZABLOKOWANY && tablica_procesow[6].przestrzen_adresowa == P1);
        g_logi.clear();
        nietkniety(6, 16);
        CHECK(tablica_procesow[6].przestrzen_adresowa == P1 && z.przestrzen_adresowa == P2 && z.oczekuje && g_w[6].zniszczona == nullptr);
        CHECK(g_logi.size() == 1 && w_logu(0, "[SPRZATANIE] REKORD NIESPOJNY pid=6 gen=61 stan=2 blad_terminalny=0"));   // jeden log, nie co tick
        ++scen;
    }
    /* R4. Rekord oczekuje przy kazdym stanie innym niz KONCZACY - nieprzetwarzany. */
    for (int s : {PROCES_PUSTY, PROCES_GOTOWY, PROCES_ZABLOKOWANY, PROCES_ZABLOKOWANY_MYSZ, PROCES_ZABLOKOWANY_ZDARZENIE,
                  PROCES_ZABLOKOWANY_KLAWIATURA}) {
        reset(); rezerwacja(8, 81, true); tablica_procesow[8].stan = s;
        zasoby_do_zwolnienia[8].przestrzen_adresowa = P2; zasoby_do_zwolnienia[8].oczekuje = true;
        const proces_t slot = tablica_procesow[8]; const ZasobyDoZwolnienia rek = zasoby_do_zwolnienia[8];
        tiki(8);
        CHECK(std::memcmp(&slot, &tablica_procesow[8], sizeof slot) == 0 && std::memcmp(&rek, &zasoby_do_zwolnienia[8], sizeof rek) == 0);
        CHECK(bez_operacji(8));
        CHECK(g_logi.size() == 1 && w_logu(0, "REKORD NIESPOJNY pid=8 gen=81 stan=") && w_logu(0, " blad_terminalny=0"));
    }
    ++scen;
    /* R5. Rekord niespojny KONCZACY + oczekuje + blad_terminalny - nie jest ponawiany. */
    {
        reset(); rezerwacja(10, 101, true); tablica_procesow[10].stan = PROCES_KONCZACY;
        zasoby_do_zwolnienia[10].przestrzen_adresowa = P2; zasoby_do_zwolnienia[10].oczekuje = true;
        zasoby_do_zwolnienia[10].blad_terminalny = true;
        nietkniety(10, 8);
        CHECK(g_logi.size() == 1 && w_logu(0, "REKORD NIESPOJNY pid=10 gen=101 stan=6 blad_terminalny=1"));
        ++scen;
    }
    /* R6. Rekord terminalny loadera (udane przejecie) - reaper go nie dotyka w kolejnych cyklach. */
    {
        reset(); rezerwacja(12, 121, true);
        CHECK(scheduler_rezerwacja_loadera_terminalna(12, P1, S1, RT::WYNIK_ZATRZYMANA, RT::ETAP_CR3));
        g_logi.clear();
        nietkniety(12, 16);
        CHECK(g_logi.empty());   // rekord terminalny (oczekuje=false) pomijany bez logu
        CHECK(zasoby_do_zwolnienia[12].przestrzen_adresowa == P1 && zasoby_do_zwolnienia[12].baza_stosu_jadra == S1);
        ++scen;
    }
    /* R7. Rownoczesnie: slot niespojny nie blokuje sprzatania poprawnego slotu obok. */
    {
        reset(); rezerwacja(6, 61, true); zasoby_do_zwolnienia[6].przestrzen_adresowa = P2; zasoby_do_zwolnienia[6].oczekuje = true;
        CHECK(!scheduler_rezerwacja_loadera_terminalna(6, P1, nullptr, RT::WYNIK_ZATRZYMANA, RT::ETAP_MAPOWANIE));
        rezerwacja(7, 71, true); tablica_procesow[7].stan = PROCES_GOTOWY; tablica_procesow[7].przestrzen_adresowa = S1;
        CHECK(zazadaj_zakonczenia_impl(7, true) == 1);
        const proces_t slot6 = tablica_procesow[6]; const ZasobyDoZwolnienia rek6 = zasoby_do_zwolnienia[6];
        tiki(32);
        CHECK(tablica_procesow[7].stan == PROCES_PUSTY && g_w[7].zniszcz == 1);
        CHECK(std::memcmp(&slot6, &tablica_procesow[6], sizeof slot6) == 0 && std::memcmp(&rek6, &zasoby_do_zwolnienia[6], sizeof rek6) == 0);
        CHECK(bez_operacji(6));
        ++scen;
    }
    std::printf("own-fix reaper PASS: %d scenariuszy (produkcyjny posprzataj_zakonczone_procesy)\n", scen);
    return scen;
}

int main() {
    int scen = 0;
    /* 1. Przejecie (wynik 4, stos zachowany), pola ustawione; obserwacja publikacji. */
    for (int pola = 0; pola <= 1; ++pola) {
        reset(); rezerwacja(3, 42, pola); aktualny_pid = 3;
        const int irq0 = g_irq_off_calls;
        CHECK(scheduler_rezerwacja_loadera_terminalna(3, P1, S1, RT::WYNIK_ZATRZYMANA, RT::ETAP_MAPOWANIE));
        aktualny_pid = -1;
        const ZasobyDoZwolnienia& z = zasoby_do_zwolnienia[3];
        CHECK(z.przestrzen_adresowa == P1 && z.baza_stosu_jadra == S1 && !z.oczekuje && z.blad_terminalny);
        CHECK(z.etap.etap == SprzatanieProcesu::Etap::BladTerminalny && z.etap.etap_bledu == SprzatanieProcesu::Etap::Przestrzen);
        CHECK(z.wynik_vmm == 4 && z.etap_loadera == RT::ETAP_MAPOWANIE && z.klasa_loadera == uint8_t(RT::Klasa::Zatrzymana));
        const proces_t& p = tablica_procesow[3];
        CHECK(p.stan == PROCES_KONCZACY && p.pid == 3 && g_generacja_procesu[3] == 42);
        CHECK(!p.przestrzen_adresowa && !p.cr3 && !p.kernel_rsp && !p.baza_stosu_jadra && !p.szczyt_stosu_jadra);
        CHECK(p.poziom_zaufania == PZB_PIASKOWNICA && p.uprawnienia == PRAWA_BRAK);
        CHECK(std::strcmp(p.sciezka_pliku, "/APPS/TEST3.BUR") == 0);
        // chwila publikacji: rekord kompletny i pola wyzerowane PRZED zapisem stanu, przy IRQ off
        CHECK(g_publikacje == 1);   // dokladnie jedna publikacja stanu
        CHECK(g_m.byla && g_m.stan == PROCES_ZABLOKOWANY && g_m.irq_off && g_m.rekord_terminalny && g_m.przestrzen == P1);
        CHECK(g_m.etap == uint8_t(SprzatanieProcesu::Etap::BladTerminalny));
        CHECK(!g_m.cr3 && !g_m.rsp && !g_m.baza && !g_m.szczyt && g_m.pzb == PZB_PIASKOWNICA && g_m.prawa == PRAWA_BRAK);
        CHECK(!g_m.glowa && !g_m.ogon && !g_m.termin && !g_m.wygasl);
        CHECK(g_if && g_irq_off_calls == irq0 + 1);
        CHECK(g_logi.size() == 1 && g_logi_if[0]);   // dokladnie jeden log, po przywroceniu IRQ
        CHECK(w_logu(0, "[LOADER] RETENCJA TERMINALNA pid=3 gen=42 wynik_vmm=4 klasa=1 etap=1 przestrzen=0xffff800000123000 stos=zachowany"));
        sciezki_istniejace(3, PROCES_KONCZACY);
        /* 2. Ponowne przejecie (inna przestrzen) - odmowa, rekord i slot nienaruszone, log odmowy bez zapisu w slocie. */
        const proces_t slot = tablica_procesow[3]; const ZasobyDoZwolnienia rek = zasoby_do_zwolnienia[3];
        CHECK(!scheduler_rezerwacja_loadera_terminalna(3, P2, nullptr, RT::WYNIK_ZATRZYMANA, RT::ETAP_CR3));
        CHECK(std::memcmp(&slot, &tablica_procesow[3], sizeof slot) == 0 && std::memcmp(&rek, &zasoby_do_zwolnienia[3], sizeof rek) == 0);
        CHECK(g_logi.size() == 2 && w_logu(1, "ODMOWA RETENCJI TERMINALNEJ pid=3 gen=42 stan=6 wynik_vmm=4 etap=2 przestrzen=0xffff800000456000 stos=zwolniony tozsamosc=brak-slotu"));
        CHECK(g_if);
        ++scen;
    }
    /* 3. IF=0 przed wywolaniem pozostaje 0; stos zwolniony -> brak bazy w rekordzie; wynik ujemny w logu. */
    {
        reset(); rezerwacja(5, 7, true); g_if = false;
        CHECK(scheduler_rezerwacja_loadera_terminalna(5, P1, nullptr, RT::WYNIK_BRAK_HOOKA, RT::ETAP_CR3));
        CHECK(!g_if && zasoby_do_zwolnienia[5].baza_stosu_jadra == nullptr && tablica_procesow[5].baza_stosu_jadra == 0);
        CHECK(zasoby_do_zwolnienia[5].klasa_loadera == uint8_t(RT::Klasa::BrakHooka) && zasoby_do_zwolnienia[5].wynik_vmm == -1);
        CHECK(g_logi.size() == 1 && w_logu(0, "wynik_vmm=-1 klasa=5 etap=2") && w_logu(0, "stos=zwolniony"));
        g_if = true; sciezki_istniejace(5, PROCES_KONCZACY); ++scen;
    }
    /* 4. Wyniki nierozstrzygniete 1/2/3/inne - klasyfikacja, stos zachowany. */
    {
        const int wyniki[] = {1, 2, 3, 5, -7};
        const RT::Klasa klasy[] = {RT::Klasa::Aktywna, RT::Klasa::Niepoprawna, RT::Klasa::VmmNiegotowy, RT::Klasa::Nieznany, RT::Klasa::Nieznany};
        for (int i = 0; i < 5; ++i) {
            reset(); rezerwacja(7, 100 + i, true);
            CHECK(scheduler_rezerwacja_loadera_terminalna(7, P1, S1, wyniki[i], RT::ETAP_ARGUMENT));
            CHECK(zasoby_do_zwolnienia[7].klasa_loadera == uint8_t(klasy[i]) && zasoby_do_zwolnienia[7].baza_stosu_jadra == S1);
            CHECK(tablica_procesow[7].stan == PROCES_KONCZACY && g_generacja_procesu[7] == uint64_t(100 + i) && g_logi.size() == 1);
            sciezki_istniejace(7, PROCES_KONCZACY);
        }
        ++scen;
    }
    /* 5. Odmowa: rekord zajety (oczekuje / blad_terminalny) przy slocie ZABLOKOWANY - istniejacy rekord nienaruszony,
     *    tozsamosc NOWEGO zasobu trwale w slocie rezerwacji (PID, generacja), slot nieuruchamialny i niewybieralny. */
    for (int wariant = 0; wariant < 2; ++wariant) {
        for (int stos = 0; stos < 2; ++stos) {
            reset(); rezerwacja(9, 55, true);
            ZasobyDoZwolnienia& z = zasoby_do_zwolnienia[9];
            z.przestrzen_adresowa = P2; z.baza_stosu_jadra = nullptr;
            if (wariant == 0) z.oczekuje = true; else z.blad_terminalny = true;
            const ZasobyDoZwolnienia rek = z;
            CHECK(!scheduler_rezerwacja_loadera_terminalna(9, P1, stos ? S1 : nullptr, RT::WYNIK_ZATRZYMANA, RT::ETAP_MAPOWANIE));
            CHECK(std::memcmp(&rek, &z, sizeof rek) == 0);
            const proces_t& p = tablica_procesow[9];
            CHECK(p.stan == PROCES_ZABLOKOWANY && g_generacja_procesu[9] == 55 && p.pid == 9);
            CHECK(p.przestrzen_adresowa == P1 && p.baza_stosu_jadra == (stos ? reinterpret_cast<uint64_t>(S1) : 0));
            CHECK(!p.cr3 && !p.kernel_rsp && !p.szczyt_stosu_jadra && p.poziom_zaufania == PZB_PIASKOWNICA && p.uprawnienia == PRAWA_BRAK);
            CHECK(g_logi.size() == 1 && w_logu(0, "ODMOWA RETENCJI TERMINALNEJ pid=9 gen=55 stan=2 wynik_vmm=4 etap=1 przestrzen=0xffff800000123000"));
            CHECK(w_logu(0, stos ? "stos=zachowany tozsamosc=slot-rezerwacji" : "stos=zwolniony tozsamosc=slot-rezerwacji"));
            CHECK(g_if);
            sciezki_istniejace(9, PROCES_ZABLOKOWANY);
            CHECK(p.przestrzen_adresowa == P1);   // zadna sciezka nie wymazala tozsamosci
        }
        ++scen;
    }
    /* 6. Odmowa: nieoczekiwany stan slotu (nie rezerwacja wolajacego) - slot i rekord bez zmian, log brak-slotu. */
    {
        const int stany[] = {PROCES_PUSTY, PROCES_GOTOWY, PROCES_ZABLOKOWANY_MYSZ, PROCES_ZABLOKOWANY_ZDARZENIE, PROCES_ZABLOKOWANY_KLAWIATURA, PROCES_KONCZACY};
        for (int s : stany) {
            reset(); rezerwacja(11, 77, true); tablica_procesow[11].stan = s;
            const proces_t slot = tablica_procesow[11]; const ZasobyDoZwolnienia rek = zasoby_do_zwolnienia[11];
            CHECK(!scheduler_rezerwacja_loadera_terminalna(11, P2, S1, RT::WYNIK_ZATRZYMANA, RT::ETAP_CR3));
            CHECK(std::memcmp(&slot, &tablica_procesow[11], sizeof slot) == 0 && std::memcmp(&rek, &zasoby_do_zwolnienia[11], sizeof rek) == 0);
            CHECK(g_logi.size() == 1 && w_logu(0, "tozsamosc=brak-slotu") && g_if);
        }
        ++scen;
    }
    /* 7. Wynik 0 nigdy nie jest retencja; slot bez zmian. Niepoprawny PID: bez skutku, bez logu, bez IRQ. */
    {
        reset(); rezerwacja(4, 9, true);
        const proces_t slot = tablica_procesow[4];
        CHECK(!scheduler_rezerwacja_loadera_terminalna(4, P1, S1, RT::WYNIK_ZNISZCZONA, RT::ETAP_MAPOWANIE));
        CHECK(std::memcmp(&slot, &tablica_procesow[4], sizeof slot) == 0 && !zasoby_do_zwolnienia[4].blad_terminalny);
        CHECK(g_logi.size() == 1 && w_logu(0, "tozsamosc=brak-slotu"));
        const int irq0 = g_irq_off_calls; g_logi.clear();
        for (int pid : {-1, 0, MAKS_PROCESOW, MAKS_PROCESOW + 5})
            CHECK(!scheduler_rezerwacja_loadera_terminalna(pid, P1, S1, RT::WYNIK_ZATRZYMANA, RT::ETAP_MAPOWANIE));
        CHECK(g_irq_off_calls == irq0 && g_logi.empty() && g_if);
        ++scen;
    }
    /* 8. Wiele slotow terminalnych - rekordy niezalezne, bez nadpisania. */
    {
        reset();
        for (int pid = 1; pid < MAKS_PROCESOW; ++pid) {
            rezerwacja(pid, 1000 + pid, true);
            CHECK(scheduler_rezerwacja_loadera_terminalna(pid, reinterpret_cast<void*>(0xffff800010000000ULL + 0x1000ULL * pid),
                                                          nullptr, RT::WYNIK_ZATRZYMANA, RT::ETAP_CR3));
        }
        for (int pid = 1; pid < MAKS_PROCESOW; ++pid) {
            CHECK(zasoby_do_zwolnienia[pid].przestrzen_adresowa == reinterpret_cast<void*>(0xffff800010000000ULL + 0x1000ULL * pid));
            CHECK(tablica_procesow[pid].stan == PROCES_KONCZACY && g_generacja_procesu[pid] == uint64_t(1000 + pid));
            CHECK(!proces_moze_byc_uruchomiony(pid));
        }
        CHECK(g_logi.size() == MAKS_PROCESOW - 1);
        ++scen;
    }
    scen += reaper_scenariusze();
    std::printf("own-fix scheduler PASS: %d scenariuszy, %ld sprawdzen (produkcyjna scheduler_rezerwacja_loadera_terminalna)\n", scen, checks);
    return 0;
}
