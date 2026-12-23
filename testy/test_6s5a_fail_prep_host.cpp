/*
 * Bursztyn OS - Faza 6-S.5a-FAIL-PREP: test hosta (ASan/UBSan) sciezek awaryjnych na KOPII DIAGNOSTYCZNEJ zrodel.
 *
 * Kompilowany trzy razy, osobno dla kazdego scenariusza (FP_SCEN = 1 F-H1, 4 F-H4, 7 F-DMA), z -I<kopia> PRZED -I.,
 * wiec naglowki i jednostki pochodza z kopii po zastosuj_latke_f.py (produkcja 48f0f8d + jedno wstrzykniecie):
 *   F-H1: produkcyjny szablon VmmInicjalizacja::inicjalizuj + diag6s5af_vmm.inc (wstrzykniecie i rekord dowodowy).
 *         Ops = model 1:1 metod OpsInicjalizacjiVmm z kopii (vmm.cpp nie kompiluje sie na hoscie; tekst metod
 *         sprawdza test_6s5a_fail_prep.py). Rejestr CR3 i widok HHDM sa modelem sprzetu.
 *   F-H4: PRODUKCYJNY pmm.cpp z kopii FH4 (BURSZTYN_PMM_HOST_TEST, fikstura PMM z test_r1a_pamiec_host.cpp) +
 *         sterownik scenariusza diag6s5af_kernel.inc (ten sam kod co w jadrze; BURSZTYN_DIAG_6S5AF_HOST zastepuje
 *         wylacznie CR3/cli/okno/okno HHDM ramki).
 *   F-DMA: PRODUKCYJNE virtio_pci.cpp (kopia FDMA), virtqueue.cpp, virtio_rng.cpp, dma.cpp, pmm.cpp (kopia FDMA) na
 *         fiksturze urzadzenia z test_virtio_pci.cpp (tryb PMM) + sterownik scenariusza diag6s5af_kernel.inc.
 *         Atrapa urzadzenia NAPRAWDE wykonuje reset (status 0) - HOST PASS IS NOT NATIVE PASS.
 * Obserwator punktow (diag6s5af_host_okno) czyta stan NIEZALEZNIE od rekordu (bitmapa PMM przez CzyRamkaWolna,
 * liczniki PMM, pamiec ramki, deskryptory) i porownuje z twierdzeniami rekordu - tak jak ma to robic host natywnie.
 * Przypadek kontrolny w kazdym scenariuszu: ta sama sciezka bez uzbrojenia przechodzi (przyczyna = wstrzykniecie).
 * Kody wyjscia: 0 PASS, 1 FAIL asercji, inne = blad infrastruktury (NIE jest zabiciem mutanta).
 */
#ifndef FP_SCEN
#error "FP_SCEN"
#endif
#define BURSZTYN_DIAG_6S5AF_HOST 1

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

static unsigned g_fp_ok = 0, g_fp_bledy = 0;
#define FP(w) do { if (w) ++g_fp_ok; else { ++g_fp_bledy; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #w); } } while (0)

static std::string g_com1;
static uint64_t g_cr3_model = 0x7D0C2000ULL;
[[maybe_unused]] static uint64_t g_czekano_ms = 0;
struct Migawka { std::string punkt; uint64_t p[64]; uint64_t wolne; bool ramka_wolna; uint64_t odmowy, zatrzymane; };
[[maybe_unused]] static std::vector<Migawka> g_migawki;

/* ============================================================================================================ F-H1 */
#if FP_SCEN == 1
#include "jadro/mm/vmm_inicjalizacja.h"
#include "jadro/mm/obraz_jadra.h"
#include "jadro/mm/kontrakt_pamieci.h"
#include "jadro/mm/pamiec.h"
namespace VI = VmmInicjalizacja;
namespace OJ = ObrazJadra;
namespace KP = KontraktPamieci;

/* Stan "PMM" i "VMM" widziany przez diag6s5af_vmm.inc (w jadrze: pmm.cpp / vmm.cpp). */
static PmmStatystykiZwalniania g_st{};
static uint64_t g_wolne = 123456;
static bool g_dm = false;
bool vmm_zainicjalizowany = false;
void PmmPobierzStatystykiZwalniania(PmmStatystykiZwalniania* w) { *w = g_st; }
extern "C" uint64_t pmm_pobierz_wolne_ramki() { return g_wolne; }
bool PmmDirectMapAktywny() { return g_dm; }
extern "C" void SerialLog(const char* s) { g_com1 += s; }

#include "narzedzia/fixtures/diag6s5a_f/diag6s5af_wspolne.h"
static_assert(BURSZTYN_DIAG_6S5A_F_SCENARIUSZ == DIAG6S5AF_FH1, "kopia FH1");
void serial_wypisz(const char* s) { g_com1 += s; }
#include "narzedzia/fixtures/diag6s5a_f/diag6s5af_kernel.inc"   // FH1: wylacznie definicja rekordu
#include "narzedzia/fixtures/diag6s5a_f/diag6s5af_vmm.inc"

/* Model OpsInicjalizacjiVmm z kopii FH1: metody 1:1 (te same wywolania diag6s5af_*, ta sama kolejnosc). */
struct OpsFh1 {
    uint64_t st_pml4[512]{};        // okno obrazu
    uint64_t hhdm[512]{};           // widok tej samej strony przez alias HHDM w nowym CR3 (model sprzetu)
    uint64_t pa = 0x7D0C3000ULL;
    bool bez_wstrzykniecia = false; // przypadek kontrolny: porownanie produkcyjne (st_pml4[0])
    OJ::Uklad u{};
    uint64_t* pml4_hhdm = nullptr;
    uint64_t* bazowe = nullptr;
    bool juz_gotowy() const { return vmm_zainicjalizowany; }
    bool pmm_gotowy() const { return true; }
    const OJ::Uklad* uklad() const { return &u; }
    void wlacz_ochrony() {}
    VI::Wynik przygotuj() { return {VI::Etap::OK, 0, 0}; }
    uint64_t pa_pml4() const { return pa; }
    VI::WynikWalidacji waliduj_hhdm() const { return {VI::BladTablic::OK, 0}; }
    VI::WynikWalidacji waliduj_okno() const { return {VI::BladTablic::OK, 0}; }
    uint64_t czytaj_cr3() const {
        const uint64_t v = g_cr3_model;
        diag6s5af_fh1_cr3(FH1_CR3_ODCZYTY, FH1_CR3_ODCZYT0, v);
        return v;
    }
    void zapisz_cr3(uint64_t p) { diag6s5af_fh1_cr3(FH1_CR3_ZAPISY, FH1_CR3_ZAPIS0, p); g_cr3_model = p; }
    bool hhdm_czytelny(uint64_t p_) {
        diag6s5af_fh1_licz(FH1_HHDM_PROBY);
        uint64_t* p = (!vmm_zainicjalizowany && !g_dm && (g_cr3_model & ~0xFFFULL) == p_) ? hhdm : nullptr;
        if (!p) return false;
        const volatile uint64_t* v = p;
        const uint64_t ocz = bez_wstrzykniecia ? st_pml4[0]
            : diag6s5af_fh1_oczekiwanie(st_pml4[0], v[0], st_pml4[VI::INDEKS_PML4_HHDM], v[VI::INDEKS_PML4_HHDM], p_);
        if (v[0] != ocz || v[VI::INDEKS_PML4_HHDM] != st_pml4[VI::INDEKS_PML4_HHDM]) return false;
        pml4_hhdm = p;
        g_diag6s5af_dowod.p[FH1_HHDM_WYNIK] = 1;
        return true;
    }
    void publikuj_wp() { diag6s5af_fh1_licz(FH1_PUB_WP); }
    void publikuj_straznika() { diag6s5af_fh1_licz(FH1_PUB_STRAZNIK); }
    void publikuj_gotowosc(uint64_t) {
        diag6s5af_fh1_licz(FH1_PUB_GOTOWOSC);
        bazowe = pml4_hhdm;
        vmm_zainicjalizowany = true;
    }
    void publikuj_hhdm_pmm() { diag6s5af_fh1_licz(FH1_PUB_HHDM_PMM); g_dm = true; }
    void zglos_gotowosc(uint64_t) { diag6s5af_fh1_licz(FH1_ZGLOS_GOTOWOSC); g_com1 += "[VMM] przestrzen jadra\n"; }
};

static void reset_fh1() {
    std::memset(const_cast<uint64_t*>(g_diag6s5af_dowod.p), 0, sizeof(g_diag6s5af_dowod.p));
    g_cr3_model = 0x7D0C2000ULL;
    vmm_zainicjalizowany = false;
    g_dm = false;
    g_com1.clear();
    g_st = {3, 3, 2, 1, 0x5000};
}

/* Uklad obrazu jak w test_6s5a_boot_safe_host.cpp (symbole w stylu produkcyjnym, podklad 0x7D000000). */
static bool uklad(uint64_t koniec, uint64_t pa0, OJ::Uklad* u) {
    const KP::SymboleObrazu s = {0x100000, 0x100050, 0x101000, 0x234000, 0x234000, 0x2B4000, 0x2B4000,
                                 0x2B4000 + 0x10000, koniec};
    const KP::OczekiwanyObraz o = KP::oczekiwany_z_symboli(s);
    *u = {};
    return OJ::zbuduj_uklad(o.va_poczatek, o.rozmiar, pa0, o.segmenty, o.liczba_segmentow, u) == OJ::BladUkladu::OK;
}

static void przygotuj(OpsFh1& o) {
    FP(uklad(0xD99000, 0x7D000000, &o.u));
    for (int i = 0; i < 512; ++i) o.st_pml4[i] = o.hhdm[i] = 0;
    o.st_pml4[0] = o.hhdm[0] = 0x7D0C4003ULL;
    o.st_pml4[VI::INDEKS_PML4_HHDM] = o.hhdm[VI::INDEKS_PML4_HHDM] = 0x7D0C5003ULL;
    o.st_pml4[511] = o.hhdm[511] = 0x7D0C6003ULL;
}

static void test_fh1() {
    std::printf("[FP] F-H1: porazka etapu 7 po zapisie CR3 przez produkcyjny szablon\n");
    {   // Kontrola: ta sama sekwencja bez wstrzykniecia publikuje gotowosc (przyczyna porazki = wstrzykniecie).
        reset_fh1();
        OpsFh1 o; przygotuj(o); o.bez_wstrzykniecia = true;
        const VI::Wynik w = VI::inicjalizuj(o, 0xE00000, 8);
        if (w.etap != VI::Etap::OK) std::printf("  kontrola: etap %u\n", unsigned(w.etap));
        FP(w.etap == VI::Etap::OK && vmm_zainicjalizowany && g_dm && g_cr3_model == o.pa);
        FP(g_diag6s5af_dowod.p[FH1_WSTRZYKNIECIA] == 0 && g_diag6s5af_dowod.p[FH1_HHDM_WYNIK] == 1);
    }
    reset_fh1();
    OpsFh1 o; przygotuj(o);
    const uint64_t cr3_poprzedni = g_cr3_model;
    const VI::Wynik w = VI::inicjalizuj(o, 0xE00000, 8);
    volatile Diag6s5aFDowod& D = g_diag6s5af_dowod;
    FP(D.magia == DIAG6S5AF_MAGIA && D.scenariusz == DIAG6S5AF_FH1 && D.slowa == DIAG6S5AF_SLOW);
    // Wynik produkcyjnego szablonu: etap 11 (HHDM_NIEDOSTEPNY), szczegol = PA nowego PML4, kod 0.
    FP(w.etap == VI::Etap::HHDM_NIEDOSTEPNY && uint32_t(w.etap) == 11 && w.kod == 0 && w.szczegol == o.pa);
    // CR3: odczyt poprzedniego, zapis nowego, odczyt potwierdzajacy, zapis przywracajacy (ostatni) - dokladnie.
    FP(D.p[FH1_CR3_ODCZYTY] == 2 && D.p[FH1_CR3_ODCZYT0] == cr3_poprzedni && D.p[FH1_CR3_ODCZYT0 + 1] == o.pa);
    FP(D.p[FH1_CR3_ZAPISY] == 2 && D.p[FH1_CR3_ZAPIS0] == o.pa && D.p[FH1_CR3_ZAPIS0 + 1] == cr3_poprzedni);
    FP(g_cr3_model == cr3_poprzedni);
    // Walidacja: jeden rzeczywisty odczyt przez HHDM (rowny oknu), oczekiwanie znieksztalcone wylacznie bitem 9.
    FP(D.p[FH1_HHDM_PROBY] == 1 && D.p[FH1_WSTRZYKNIECIA] == 1 && D.p[FH1_HHDM_WYNIK] == 0);
    FP(D.p[FH1_HHDM_V0] == o.st_pml4[0] && D.p[FH1_ST_PML4_0] == o.st_pml4[0] &&
       D.p[FH1_OCZEKIWANY_WSTRZ] == (o.st_pml4[0] ^ 0x200ULL) && D.p[FH1_HHDM_V256] == D.p[FH1_ST_PML4_256]);
    FP(D.p[FH1_PA_PML4] == o.pa);
    // Brak publikacji: WP, straznik, gotowosc VMM, HHDM dla PMM, zgloszenie - zero wywolan; stan nieopublikowany.
    FP(D.p[FH1_PUB_WP] == 0 && D.p[FH1_PUB_STRAZNIK] == 0 && D.p[FH1_PUB_GOTOWOSC] == 0 &&
       D.p[FH1_PUB_HHDM_PMM] == 0 && D.p[FH1_ZGLOS_GOTOWOSC] == 0);
    FP(!vmm_zainicjalizowany && !g_dm && o.bazowe == nullptr);
    FP(D.p[FH1_DIRECT_MAP_PRZY_WSTRZ] == 0 && D.p[FH1_VMM_GOTOWY_PRZY_WSTRZ] == 0);
    FP(D.p[FH1_WOLNE_PRZY_WSTRZ] == g_wolne && D.p[FH1_ODMOWY_PRZY_WSTRZ] == 2 && D.p[FH1_ZATRZYMANE_PRZY_WSTRZ] == 3);
    FP(g_com1.find("[6S5A-F] FH1 WSTRZYKNIECIE etap=7 cr3_poprzedni=0x000000007D0C2000 cr3_nowy=0x000000007D0C3000 "
                   "oczekiwany_pml4_0=0x000000007D0C4203\n") != std::string::npos);
    FP(g_com1.find("[VMM] przestrzen jadra") == std::string::npos);
    // Ponowne wywolanie (np. sciezka bledu wolajaca drugi raz) nie omija porazki i nie publikuje.
    const VI::Wynik w2 = VI::inicjalizuj(o, 0xE00000, 8);
    FP(w2.etap == VI::Etap::HHDM_NIEDOSTEPNY && !vmm_zainicjalizowany && !g_dm && g_cr3_model == cr3_poprzedni);
}
#endif

/* ============================================================================================================ F-H4 */
#if FP_SCEN == 4
#define main r1a_main_nieuzywany
#include "testy/test_r1a_pamiec_host.cpp"
#undef main
#include "narzedzia/fixtures/diag6s5a_f/diag6s5af_wspolne.h"
static_assert(BURSZTYN_DIAG_6S5A_F_SCENARIUSZ == DIAG6S5AF_FH4, "kopia FH4");
static uint64_t g_czas = 1000000000ULL;
uint64_t czas_monotoniczny_ns() { return g_czas += 1000; }
void serial_wypisz(const char* s) { g_com1 += s; }
#include "narzedzia/fixtures/diag6s5a_f/diag6s5af_kernel.inc"

static std::map<uint64_t, std::vector<uint64_t>> g_ramki;   // pamiec ramek widziana przez "HHDM" (model)
static std::vector<std::pair<uint64_t, uint64_t>> g_sanityzacje;
static void zeruj_fh4(uint64_t pa, uint64_t bajty) {
    g_sanityzacje.push_back({pa, bajty});
    for (uint64_t o = 0; o < bajty; o += 0x1000) {
        auto it = g_ramki.find(pa + o);
        if (it != g_ramki.end()) std::fill(it->second.begin(), it->second.end(), 0);
    }
}
volatile uint64_t* diag6s5af_host_ramka(uint64_t pa) {
    auto& r = g_ramki[pa];
    r.assign(512, 0xEEEEEEEEEEEEEEEEULL);
    return r.data();
}
#endif

/* ============================================================================================================ F-DMA */
#if FP_SCEN == 7
#define main virtio_main_nieuzywany
#include "testy/test_virtio_pci.cpp"
#undef main
#include "narzedzia/fixtures/diag6s5a_f/diag6s5af_wspolne.h"
static_assert(BURSZTYN_DIAG_6S5A_F_SCENARIUSZ == DIAG6S5AF_FDMA, "kopia FDMA");
void serial_wypisz(const char* s) { g_com1 += s; }
#include "narzedzia/fixtures/diag6s5a_f/diag6s5af_kernel.inc"
volatile uint64_t* diag6s5af_host_ramka(uint64_t) { return nullptr; }
#endif

#if FP_SCEN == 4 || FP_SCEN == 7
uint64_t diag6s5af_host_cr3() { return g_cr3_model; }
void diag6s5af_host_czekaj(uint64_t ms) { g_czekano_ms += ms; }
#endif

/* ------------------------------------------------------------------------------------------------ obserwator F-H4 */
#if FP_SCEN == 4
void diag6s5af_host_okno(const char* punkt) {
    Migawka m{};
    m.punkt = punkt;
    for (int i = 0; i < 64; ++i) m.p[i] = g_diag6s5af_dowod.p[i];
    m.wolne = pmm_pobierz_wolne_ramki();
    const uint64_t pa = g_diag6s5af_dowod.p[FH4_PA];
    m.ramka_wolna = pa ? CzyRamkaWolna(pa) : true;
    PmmStatystykiZwalniania st{};
    PmmPobierzStatystykiZwalniania(&st);
    m.odmowy = st.odmowy_sanityzacji;
    m.zatrzymane = st.zatrzymane_ramki;
    g_migawki.push_back(m);
}

static void test_fh4() {
    using W = WynikZwolnieniaRamki;
    std::printf("[FP] F-H4: odmowa sanityzacji (kod 6) na produkcyjnym PMM, dedykowana ramka, bez ponowien\n");
    przygotuj_srodowisko_pmm(SYMBOLE_PRODUKCYJNE);
    // Mapa jak w test_r1a_pamiec_host.cpp sekcja J (RAM, ACPI 64 KiB, RAM powyzej 1 GiB).
    std::vector<WpisMapyPamieciMB2> mapa = {{0x0, 0x9F000, 1, 0}, {0x100000, 0x3FF00000, 1, 0},
                                            {0x40000000, 0x10000, 3, 0}, {0x40010000, 0x3FFF0000, 1, 0}};
    KP::KontraktV1 k = kontrakt_z_mapa(0x3000000, mapa, KP::ZRODLO_BRB_NATYWNE_PRZYSZLE);
    const bool pmm_ok = InicjalizujPMMZKontraktem(&k, sizeof k);
    if (!pmm_ok) std::printf("  PMM: kod %u\n", unsigned(PmmStatusRozruchu().kod));
    FP(pmm_ok && PmmStatusRozruchu().kod == 0);
    PmmUstawDirectMapAktywny();
    PmmHost::zeruj = zeruj_fh4;
    {   // Kontrola: nieuzbrojona ramka przechodzi produkcyjna sanityzacje i wraca do puli.
        void* c = ZaalokujRamke();
        FP(c != nullptr && PmmZwolnijRamke(reinterpret_cast<uint64_t>(c)) == W::ZWOLNIONA && g_sanityzacje.size() == 1);
        FP(g_diag6s5af_dowod.p[FH4_TRAFIENIA] == 0 && g_diag6s5af_dowod.p[FH4_WEJSCIA_PA] == 0);
    }
    g_sanityzacje.clear();
    PmmStatystykiZwalniania st0{};
    PmmPobierzStatystykiZwalniania(&st0);
    const uint64_t wolne0 = pmm_pobierz_wolne_ramki();

    Diag6s5aF::przebieg();

    volatile Diag6s5aFDowod& D = g_diag6s5af_dowod;
    const uint64_t pa = D.p[FH4_PA];
    FP(D.magia == DIAG6S5AF_MAGIA && D.scenariusz == DIAG6S5AF_FH4 && D.p[FH4_ETAP] == 5);
    FP(pa != 0 && g_diag6s5af_pa == pa && (pa & 0xFFF) == 0);
    // Wynik i klasyfikacja wlasciciela (BOOT-SAFE-R2): kod 6 -> ZACHOWANA, terminalny, jedna proba.
    FP(D.p[FH4_WYNIK] == uint64_t(W::ZATRZYMANA_BEZ_SANITYZACJI) && D.p[FH4_WYNIK] == 6);
    FP(D.p[FH4_SKUTEK] == uint64_t(WlasnoscRamek::Skutek::ZACHOWANA) && D.p[FH4_TERMINALNY] == 1);
    FP(D.p[FH4_BILANS_ZWOLNIONE] == 0 && D.p[FH4_BILANS_ZACHOWANE] == 1);
    FP(D.p[FH4_PROBY_WLASCICIELA] == 1 && D.p[FH4_TRAFIENIA] == 1 && D.p[FH4_WEJSCIA_PA] == 1);
    // Produkcyjna decyzja i liczniki: ALIAS_TYLKO_DO_ODCZYTU (5), dokladnie +1 odmowa i +1 ramka zatrzymana.
    FP(D.p[FH4_DECYZJA_PO] == uint64_t(HhdmKontrakt::Decyzja::ALIAS_TYLKO_DO_ODCZYTU) && D.p[FH4_BLEDNA_PO] == pa);
    FP(D.p[FH4_ODMOWY_PO] == D.p[FH4_ODMOWY_PRZED] + 1 && D.p[FH4_ZATRZYMANE_PO] == D.p[FH4_ZATRZYMANE_PRZED] + 1);
    FP(D.p[FH4_ODMOWY_PRZED] == st0.odmowy_sanityzacji);
    // Ramka: zajeta, brak zapisu sanityzacji, wzorzec nienaruszony, licznik wolnych bez zmian.
    FP(D.p[FH4_WOLNE_PO] == D.p[FH4_WOLNE_PRZED] && D.p[FH4_RAMKA_WOLNA_PO] == 0 && D.p[FH4_WZORZEC_OK] == 1);
    FP(D.p[FH4_SANITYZACJE_PA] == 0);
    bool zerowano_pa = false;
    for (const auto& z : g_sanityzacje) if (pa >= z.first && pa < z.first + z.second) zerowano_pa = true;
    FP(!zerowano_pa && !CzyRamkaWolna(pa));
    // Brak ponownego uzycia: 64 przydzialy kontrolne, zadna kolizja, wszystkie zwolnione normalnie.
    FP(D.p[FH4_KONTROLNE] == DIAG6S5AF_FH4_KONTROLNE && D.p[FH4_KOLIZJE] == 0 &&
       D.p[FH4_KONTROLNE_ZWOLNIONE] == DIAG6S5AF_FH4_KONTROLNE && D.p[FH4_WOLNE_PO_KONTROLI] == D.p[FH4_WOLNE_PO]);
    // Niezalezny obserwator punktow: K0 przed (ramka zajeta, wolne == bazowe-1), K1 i K2 zgodne z rekordem.
    FP(g_migawki.size() == 3);
    if (g_migawki.size() == 3) {
        const Migawka &k0 = g_migawki[0], &k1 = g_migawki[1], &k2 = g_migawki[2];
        FP(k0.punkt == "FH4-K0-przed" && k1.punkt == "FH4-K1-po-odmowie" && k2.punkt == "FH4-K2-koniec");
        FP(!k0.ramka_wolna && k0.wolne == wolne0 - 1 && k0.p[FH4_TRAFIENIA] == 0);
        FP(!k1.ramka_wolna && k1.wolne == k0.wolne && k1.odmowy == k0.odmowy + 1 && k1.zatrzymane == k0.zatrzymane + 1);
        FP(!k2.ramka_wolna && k2.wolne == k1.wolne && k2.odmowy == k1.odmowy && k2.p[FH4_TRAFIENIA] == 1);
    }
    // Wyczerpanie puli: zadna z wszystkich wolnych ramek nie jest zatrzymana ramka.
    std::vector<uint64_t> wszystkie;
    for (void* r = ZaalokujRamke(); r; r = ZaalokujRamke()) wszystkie.push_back(reinterpret_cast<uint64_t>(r));
    unsigned kolizje = 0;
    for (uint64_t r : wszystkie) if (r == pa) ++kolizje;
    FP(!wszystkie.empty() && kolizje == 0);   // ZaalokujRamke: tylko zakres przydzialu (limit DMA), nie cala pula
    FP(ZaalokujRamkeWZakresie(pa, pa + 0x1000) == nullptr);   // dokladnie ta ramka nie jest przydzielalna
    for (uint64_t r : wszystkie) PmmZwolnijRamke(r);
    FP(D.p[FH4_TRAFIENIA] == 1 && D.p[FH4_WEJSCIA_PA] == 1 && g_czekano_ms >= 3000);
    FP(g_com1.find("[6S5A-F] FH4 ZWOLNIENIE pa=") != std::string::npos && g_com1.find("wynik=6 skutek=1 terminalny=1") != std::string::npos);
    PmmHost::zeruj = nullptr;
}
#endif

/* ------------------------------------------------------------------------------------------------ obserwator F-DMA */
#if FP_SCEN == 7
static VirtioPciDevice* g_fd_dev = nullptr;
struct MigawkaFd { std::string punkt; uint64_t p[64]; uint8_t status_urzadzenia; bool dma_aktywne; uint32_t park; };
static std::vector<MigawkaFd> g_migawki_fd;
void diag6s5af_host_okno(const char* punkt) {
    MigawkaFd m{};
    m.punkt = punkt;
    for (int i = 0; i < 64; ++i) m.p[i] = g_diag6s5af_dowod.p[i];
    m.status_urzadzenia = g_mock.bars[0].mem[20];   // rzeczywisty rejestr atrapy (nie przez sterownik)
    m.dma_aktywne = g_fd_dev ? g_fd_dev->dma_moze_byc_aktywne : false;
    m.park = g_fd_dev ? g_fd_dev->dma_zatrzymanych : 0;
    g_migawki_fd.push_back(m);
}

static void test_fdma() {
    std::printf("[FP] F-DMA: zadanie resetu bez obserwowanego potwierdzenia, produkcyjna polityka VirtIO/DMA/PMM\n");
    g_host_dma_wymus.clear();
    g_use_pmm_dma = true;
    {   // Kontrola: nieuzbrojone urzadzenie - potwierdzony reset, zwolnienie przez PMM, bilans zero.
        InitMultiboot mb; mb.ram(0x3000000, 0x80000); mb.finish();
        PmmUstawDirectMapAktywny();
        const uint64_t wolne = pmm_pobierz_wolne_ramki();
        VirtioPciDevice dev{};
        FP(setup_mock_rng_device(&dev) && virtio_rng_init(&dev));
        FP(pmm_pobierz_wolne_ramki() < wolne);
        FP(virtio_rng_reset() && pmm_pobierz_wolne_ramki() == wolne && dev.dma_zatrzymanych == 0 && !dev.dma_terminalny);
        FP(g_diag6s5af_dowod.p[FD_ODCZYTY_MASKOWANE] == 0 && g_diag6s5af_dowod.p[FD_WEJSCIA_ZAKRESOW] == 0);
    }
    InitMultiboot mb; mb.ram(0x3000000, 0x80000); mb.finish();
    PmmUstawDirectMapAktywny();
    static VirtioPciDevice dev{};
    g_fd_dev = &dev;
    FP(setup_mock_rng_device(&dev) && virtio_rng_init(&dev) && virtio_rng_is_ready());
    const uint64_t wolne0 = pmm_pobierz_wolne_ramki();

    Diag6s5aF::przebieg();

    volatile Diag6s5aFDowod& D = g_diag6s5af_dowod;
    VirtioRngDriver* drv = virtio_rng_get_driver();
    FP(D.magia == DIAG6S5AF_MAGIA && D.scenariusz == DIAG6S5AF_FDMA && D.p[FD_ETAP] == 5);
    FP(D.p[FD_DEV] == reinterpret_cast<uint64_t>(&dev) && g_diag6s5af_urzadzenie == &dev);
    FP((D.p[FD_STATUS_PRZED] & VIRTIO_STATUS_DRIVER_OK) != 0);
    FP(D.p[FD_RNG_STAN_PRZED] == uint64_t(DmaStan::ZYWY) && D.p[FD_VQ_STAN_PRZED] == uint64_t(DmaStan::ZYWY));
    FP(D.p[FD_RNG_PA] != 0 && D.p[FD_VQ_PA] != 0 && D.p[FD_RNG_PA] != D.p[FD_VQ_PA]);
    // Zadanie resetu wykonane (zapis 0), potwierdzenie nieobserwowane (odczyty 0 zamaskowane), reset nieudany.
    FP(D.p[FD_ZADANIA_RESETU] == 1 && D.p[FD_ODCZYTY_MASKOWANE] >= 1 && D.p[FD_WYNIK_RESETU] == 0);
    FP(D.p[FD_HAS_ERROR_PO] == 1 && D.p[FD_INITIALIZED_PO] == 0);
    FP(D.p[FD_STATUS_OSTATNI_ZAPIS] == VIRTIO_STATUS_FAILED);   // sterownik oznacza urzadzenie FAILED po timeoucie
    // Proba zwolnienia przez polityke VirtIO: odmowa (brak wyciszenia), deskryptor zaparkowany z dokladna tozsamoscia.
    FP(D.p[FD_WYNIK_ZWOLNIJ] == 0 && D.p[FD_TERMINALNY_PO] == 1 && D.p[FD_ZATRZYMANYCH_PO] == 1);
    FP(D.p[FD_PARK0_PA] == D.p[FD_RNG_PA] && D.p[FD_PARK0_STAN] == uint64_t(DmaStan::ZATRZYMANY) &&
       D.p[FD_PARK0_WYNIK] == DMA_WYNIK_BRAK_WYCISZENIA);
    FP(D.p[FD_BEZ_WYCISZENIA_PO] == D.p[FD_BEZ_WYCISZENIA_PRZED] + 1);
    FP(D.p[FD_DMA_AKTYWNE_PO] == 1 && D.p[FD_PRZYDZIAL_PO_TERMINALNYM] == 0);
    // Kolejka: deskryptor wciaz ZYWY u wlasciciela (brak zwolnienia); bufor rng przeniesiony do parku (PUSTY u zrodla).
    FP(D.p[FD_VQ_STAN_PO] == uint64_t(DmaStan::ZYWY) && D.p[FD_RNG_STAN_PO] == uint64_t(DmaStan::PUSTY));
    // Zero wejsc PMM i zero sanityzacji dla obu zakresow; licznik wolnych ramek bez zmian (niezaleznie).
    FP(D.p[FD_WEJSCIA_ZAKRESOW] == 0 && D.p[FD_SANITYZACJE_ZAKRESOW] == 0);
    FP(D.p[FD_WOLNE_PO] == D.p[FD_WOLNE_PRZED] && pmm_pobierz_wolne_ramki() == wolne0);
    FP(!CzyRamkaWolna(D.p[FD_RNG_PA]) && !CzyRamkaWolna(D.p[FD_VQ_PA]));
    // Niezalezny stan struktur produkcyjnych (bez rekordu).
    FP(dev.dma_terminalny && dev.dma_zatrzymanych == 1 && dev.dma_zatrzymane[0].physical_address == D.p[FD_RNG_PA]);
    FP(drv->vq != nullptr && dma_zywy(drv->vq->dma) && drv->vq->dma.physical_address == D.p[FD_VQ_PA]);
    FP(drv->dev == &dev && !drv->initialized && drv->has_error);
    // Urzadzenie (atrapa) NAPRAWDE przyjelo reset; sterownik tego nie zaobserwowal - stan urzadzenia to FAILED (0x80).
    FP(g_migawki_fd.size() == 3);
    if (g_migawki_fd.size() == 3) {
        FP(g_migawki_fd[0].punkt == "FDMA-K0-przed" && g_migawki_fd[1].punkt == "FDMA-K1-po-resecie" &&
           g_migawki_fd[2].punkt == "FDMA-K2-koniec");
        FP((g_migawki_fd[0].status_urzadzenia & VIRTIO_STATUS_DRIVER_OK) && g_migawki_fd[0].park == 0);
        FP(g_migawki_fd[1].status_urzadzenia == VIRTIO_STATUS_FAILED && g_migawki_fd[1].dma_aktywne && g_migawki_fd[1].park == 1);
        for (int i : {FD_ZADANIA_RESETU, FD_WEJSCIA_ZAKRESOW, FD_ZAPISY_STATUSU, FD_ZATRZYMANYCH_PO})
            FP(g_migawki_fd[2].p[i] == g_migawki_fd[1].p[i]);   // brak ponowien / restartu po K1
    }
    // Brak restartu: probe / init na urzadzeniu terminalnym odrzucone, brak nowych przydzialow.
    FP(!virtio_rng_init(&dev) && dev.dma_zatrzymanych == 1 && pmm_pobierz_wolne_ramki() == wolne0);
    FP(D.p[FD_WEJSCIA_ZAKRESOW] == 0 && D.p[FD_ZADANIA_RESETU] <= 2);
    FP(g_com1.find("[6S5A-F] FDMA RESET wynik=0 zadania=1") != std::string::npos);
    g_use_pmm_dma = false;
}
#endif

int main() {
#if FP_SCEN == 1
    test_fh1();
#elif FP_SCEN == 4
    test_fh4();
#elif FP_SCEN == 7
    test_fdma();
#endif
    std::printf("[FP] scenariusz %d: OK=%u FAIL=%u\n", FP_SCEN, g_fp_ok, g_fp_bledy);
    return g_fp_bledy ? 1 : 0;
}
