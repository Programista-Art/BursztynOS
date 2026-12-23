// Faza 6-S.5a-BOOT-SAFE-R (R-A1): test hosta rozliczania zwalniania ramek i zachowania wlasnosci.
//
// Kod testowany (KOD PRODUKCYJNY, ten sam, ktory kompiluje jadro):
//   jadro/mm/wlasnosc_ramek.h    - klasyfikacja wynikow PMM, bilans, wskaznik wlasnosci (sterowniki e1000/AHCI/HDA),
//                                  zniszczenie hierarchii procesu (vmm.cpp); strony zmapowane (grafika, stosy Ring 0) po
//                                  korekcie BOOT-SAFE-R2: test_6s5a_boot_safe_r2_host.cpp (sekcja C usunieta z tego pliku),
//   jadro/gui/bufory_grafiki.cpp - dolaczony w calosci (sloty, rozliczenie `zajete`, GraphicsPerf, zatrzymanie slotu),
//   sterowniki/dma.cpp           - dolaczony w calosci (dma_release / dma_release_wynik, deskryptor zachowany).
// Atrapy: PMM (zbior ramek zajetych, wymuszane wyniki per PA), mapowania jadra (VA -> PA), GraphicsPerf przez naglowek.
// SHM (F1/F2, obiekt zatrzymany, wycofanie shm_create) i zniszczenie przestrzeni w schedulerze: test_6s4_cykl_shm_host.cpp.
// HHDM (R-B1) na produkcyjnym pmm.cpp: test_r1a_pamiec_host.cpp.
//
// Kody wyjscia: 0 = PASS, 1 = co najmniej jedna asercja FAIL, inne = blad infrastruktury.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

static int g_fail = 0, g_ok = 0;
static std::string g_scen;
#define CHECK(c) do { if (c) ++g_ok; else { ++g_fail; std::printf("FAIL [%s] %s:%d: %s\n", g_scen.c_str(), __FILE__, __LINE__, #c); } } while (0)

// ------------------------------------------------------------------------------------------------ atrapy srodowiska
#include "jadro/mm/wlasnosc_ramek.h"

static std::set<uint64_t> g_zajete;                                // ramki przydzielone (PMM)
static std::map<uint64_t, WynikZwolnieniaRamki> g_wymus;           // pa -> wynik (trwale; stan PMM bez zmian)
static std::map<uint64_t, int> g_proby;                            // pa -> wywolania zwolnienia
static uint64_t g_nastepna = 0x20000000ULL;
static int g_alokuj_porazka_po = -1;
static int g_podwojne = 0;

static WynikZwolnieniaRamki pmm_zwolnij(uint64_t pa) {
    ++g_proby[pa];
    auto it = g_wymus.find(pa);
    if (it != g_wymus.end()) return it->second;
    if (!g_zajete.count(pa)) { ++g_podwojne; return WynikZwolnieniaRamki::JUZ_WOLNA; }
    g_zajete.erase(pa);
    return WynikZwolnieniaRamki::ZWOLNIONA;
}
static void reset() {
    g_zajete.clear(); g_wymus.clear(); g_proby.clear(); g_nastepna = 0x20000000ULL; g_alokuj_porazka_po = -1; g_podwojne = 0;
}

// Atrapy API jadra wymagane przez bufory_grafiki.cpp i dma.cpp (pamiec.h).
static std::map<uint64_t, uint64_t> g_mapy;                        // VA -> PA (mapowania jadra)
static int g_mapuj_porazka_po = -1;
bool hpet_dostepny() { return false; }
uint64_t czas_monotoniczny_ns() { return 0; }
void* ZaalokujRamke() {
    if (g_alokuj_porazka_po == 0) return nullptr;
    if (g_alokuj_porazka_po > 0) --g_alokuj_porazka_po;
    const uint64_t pa = g_nastepna; g_nastepna += 4096; g_zajete.insert(pa);
    return reinterpret_cast<void*>(pa);
}
void* ZaalokujCiagleRamki(size_t n) {
    const uint64_t pa = g_nastepna; g_nastepna += n * 4096;
    for (size_t i = 0; i < n; ++i) g_zajete.insert(pa + i * 4096);
    return reinterpret_cast<void*>(pa);
}
WynikZwolnieniaRamki PmmZwolnijRamke(uint64_t pa) { return pmm_zwolnij(pa); }
WynikZwolnieniaRamki PmmZwolnijCiagleRamki(uint64_t pa, uint64_t n) {
    // Calosc albo nic (jak pmm.cpp): wymuszenie dla pierwszej ramki rozstrzyga caly zakres.
    ++g_proby[pa];
    auto it = g_wymus.find(pa);
    if (it != g_wymus.end()) return it->second;
    for (uint64_t i = 0; i < n; ++i) if (!g_zajete.count(pa + i * 4096)) return WynikZwolnieniaRamki::JUZ_WOLNA;
    for (uint64_t i = 0; i < n; ++i) g_zajete.erase(pa + i * 4096);
    return WynikZwolnieniaRamki::ZWOLNIONA;
}
void ZwolnijRamke(void* p) { (void)pmm_zwolnij(reinterpret_cast<uint64_t>(p)); }
void ZwolnijCiagleRamki(void* p, size_t n) { (void)PmmZwolnijCiagleRamki(reinterpret_cast<uint64_t>(p), n); }
static uint8_t g_hhdm[64 * 4096];
void* FizycznyZakresDoWirtualnego(uint64_t, size_t n) { return n <= sizeof g_hhdm ? g_hhdm : nullptr; }
extern "C" bool VmmMapujNowaStroneJadra(void* va, void* pa) {
    const uint64_t v = reinterpret_cast<uint64_t>(va);
    if (g_mapuj_porazka_po == 0) return false;
    if (g_mapuj_porazka_po > 0) --g_mapuj_porazka_po;
    if (g_mapy.count(v)) return false;
    g_mapy[v] = reinterpret_cast<uint64_t>(pa);
    return true;
}
extern "C" void* VmmOdmapujBuforGrafiki(void* va) {
    auto it = g_mapy.find(reinterpret_cast<uint64_t>(va));
    if (it == g_mapy.end()) return nullptr;
    const uint64_t pa = it->second;
    g_mapy.erase(it);
    return reinterpret_cast<void*>(pa);
}

#include "jadro/gui/bufory_grafiki.cpp"
#include "sterowniki/dma.cpp"

// ------------------------------------------------------------------------------------------------ A. klasyfikacja
static void t_klasyfikacja() {
    g_scen = "klasyfikacja"; reset();
    using W = WynikZwolnieniaRamki; using S = WlasnoscRamek::Skutek;
    CHECK(WlasnoscRamek::skutek(W::ZWOLNIONA) == S::ZWOLNIONA);
    CHECK(WlasnoscRamek::skutek(W::ZATRZYMANA_BEZ_SANITYZACJI) == S::ZACHOWANA);
    CHECK(WlasnoscRamek::skutek(W::ODMOWA_STRAZNIKA) == S::NIEROZSTRZYGNIETA);   // R2: odmowa nie jest dowodem wlasnosci
    CHECK(WlasnoscRamek::skutek(W::PMM_NIEGOTOWY) == S::NIEROZSTRZYGNIETA);
    CHECK(WlasnoscRamek::skutek(W::JUZ_WOLNA) == S::ANOMALIA);
    CHECK(WlasnoscRamek::skutek(W::NIE_ZARZADZANA) == S::ANOMALIA);
    CHECK(WlasnoscRamek::skutek(W::ADRES_NIEPOPRAWNY) == S::ANOMALIA);
    CHECK(WlasnoscRamek::skutek(static_cast<W>(99)) == S::NIEROZSTRZYGNIETA);   // R2: nieznane nie jest zwolnione
    WlasnoscRamek::Bilans b{};
    CHECK(b.calkowite());
    b.dolicz(S::ZWOLNIONA); CHECK(b.calkowite() && b.zwolnione == 1);
    b.dolicz(S::ANOMALIA); CHECK(!b.calkowite() && b.anomalie == 1);
    WlasnoscRamek::Bilans c{}; c.dolicz(S::ZACHOWANA); CHECK(!c.calkowite() && c.zachowane == 1 && c.zwolnione == 0);
}

// ------------------------------------------------------------------------------------------------ B. wskaznik wlasnosci
static void t_wskaznik() {
    using W = WynikZwolnieniaRamki;
    const W wyniki[] = {W::ZWOLNIONA, W::ADRES_NIEPOPRAWNY, W::PMM_NIEGOTOWY, W::NIE_ZARZADZANA, W::JUZ_WOLNA,
                        W::ODMOWA_STRAZNIKA, W::ZATRZYMANA_BEZ_SANITYZACJI};
    for (W w : wyniki) {
        g_scen = "wskaznik-" + std::to_string(static_cast<unsigned>(w)); reset();
        void* r = ZaalokujRamke();
        const uint64_t pa = reinterpret_cast<uint64_t>(r);
        if (w != W::ZWOLNIONA) g_wymus[pa] = w;
        WlasnoscRamek::Bilans b{};
        const auto s = WlasnoscRamek::zwolnij_wskaznik(r, pmm_zwolnij, &b);
        const bool zachowana = WlasnoscRamek::tozsamosc_zachowana(s);
        CHECK(zachowana == (w == W::PMM_NIEGOTOWY || w == W::ODMOWA_STRAZNIKA || w == W::ZATRZYMANA_BEZ_SANITYZACJI));
        CHECK(zachowana ? r == reinterpret_cast<void*>(pa) : r == nullptr);   // metadane tylko dla zachowanej
        CHECK(b.zwolnione == (w == W::ZWOLNIONA ? 1u : 0u));
        // Brak ponownej proby na wskazniku wyzerowanym (ZWOLNIONA/ANOMALIA): nie zwalnia cudzej ramki.
        (void)WlasnoscRamek::zwolnij_wskaznik(r, pmm_zwolnij, &b);
        CHECK(g_proby[pa] == (zachowana ? 2 : 1));
    }
    g_scen = "wskaznik-nullptr"; reset();
    void* n = nullptr; WlasnoscRamek::Bilans b{};
    CHECK(WlasnoscRamek::zwolnij_wskaznik(n, pmm_zwolnij, &b) == WlasnoscRamek::Skutek::ZWOLNIONA && b.zwolnione == 0 && g_proby.empty());
}

// ------------------------------------------------------------------------------------------------ D. hierarchia procesu
// Prawdziwe tablice 512 wpisow (wskaznik = "PA" tablicy w atrapie); PML4[256..511] = jadro.
struct Drzewo {
    std::vector<uint64_t*> tablice;
    uint64_t* nowa() { auto* t = static_cast<uint64_t*>(std::aligned_alloc(4096, 4096)); std::memset(t, 0, 4096); tablice.push_back(t); return t; }
    ~Drzewo() { for (auto* t : tablice) std::free(t); }
};
static std::map<const uint64_t*, WynikZwolnieniaRamki> g_wymus_tab;
static std::map<const uint64_t*, int> g_zwolnione_tab;
static std::set<uint64_t> g_kod;
static std::vector<uint64_t> g_odwolania_kodu;
struct OpsHier {
    uint64_t* tabela_z_wpisu(uint64_t e) { return (e & 1) ? reinterpret_cast<uint64_t*>(e & WlasnoscRamek::MASKA_ADRESU) : nullptr; }
    bool wpis_jadra(size_t i) { return i >= 256; }
    bool ramka_kodu(uint64_t pa) { return g_kod.count(pa) != 0; }
    void zwolnij_odwolanie_kodu(uint64_t pa) { g_odwolania_kodu.push_back(pa); }
    WynikZwolnieniaRamki zwolnij_ramke(uint64_t pa) { return pmm_zwolnij(pa); }
    WynikZwolnieniaRamki zwolnij_tablice(const uint64_t* t) {
        ++g_zwolnione_tab[t];
        auto it = g_wymus_tab.find(t);
        return it != g_wymus_tab.end() ? it->second : WynikZwolnieniaRamki::ZWOLNIONA;
    }
};
static constexpr uint64_t P = 1, RW = 2, U = 4, PS = 0x80, SH = 1ULL << 9;
static uint64_t wpis_tab(uint64_t* t) { return reinterpret_cast<uint64_t>(t) | P | RW | U; }
struct Przestrzen {
    Drzewo d; uint64_t* pml4; uint64_t* pdp; uint64_t* pd; uint64_t* pt[3]; uint64_t ramki[3][4];
    Przestrzen() {
        pml4 = d.nowa(); pdp = d.nowa(); pd = d.nowa();
        pml4[0] = wpis_tab(pdp); pdp[0] = wpis_tab(pd);
        for (int t = 0; t < 3; ++t) {
            pt[t] = d.nowa(); pd[t] = wpis_tab(pt[t]);
            for (int i = 0; i < 4; ++i) { ramki[t][i] = reinterpret_cast<uint64_t>(ZaalokujRamke()); pt[t][i] = ramki[t][i] | P | RW | U; }
        }
    }
};
static void reset_hier() { g_wymus_tab.clear(); g_zwolnione_tab.clear(); g_kod.clear(); g_odwolania_kodu.clear(); }

static void t_hierarchia_pelna() {
    g_scen = "hierarchia-pelne-zwolnienie"; reset(); reset_hier();
    Przestrzen s;
    uint64_t* jadro = s.d.nowa();
    s.pml4[300] = wpis_tab(jadro);                                    // wpis jadra: nigdy przegladany ani zwalniany
    s.pt[0][10] = 0xABC000 | P | RW;                                  // lisc nadzorcy w PT: nie zwalniany
    const uint64_t shm_pa = reinterpret_cast<uint64_t>(ZaalokujRamke());
    s.pt[1][11] = shm_pa | P | RW | U | SH;                           // SHM: tylko usuniecie liscia
    const uint64_t kod_pa = reinterpret_cast<uint64_t>(ZaalokujRamke());
    g_kod.insert(kod_pa); s.pt[2][12] = kod_pa | P | U;               // kod: odwolanie strefy kodu
    s.pd[100] = 0x40000000ULL | P | RW | U | PS;                      // huge-page: nie zwalniana
    OpsHier o; WlasnoscRamek::BilansHierarchii b{};
    CHECK(WlasnoscRamek::zniszcz_hierarchie(o, s.pml4, 4, b));
    CHECK(b.liscie.zwolnione == 12 && b.liscie.calkowite() && b.tablice.zwolnione == 6);
    CHECK(b.liscie_wspoldzielone == 1 && b.odwolania_kodu == 1 && g_odwolania_kodu.size() == 1 && g_odwolania_kodu[0] == kod_pa);
    CHECK(g_zajete.count(shm_pa) && g_zajete.count(kod_pa) && !g_proby.count(shm_pa) && !g_proby.count(kod_pa));
    CHECK(!g_zwolnione_tab.count(jadro) && s.pml4[300] == wpis_tab(jadro));
    CHECK(!g_proby.count(0xABC000) && !g_proby.count(0x40000000ULL));
    CHECK(s.pml4[0] == 0 && s.pdp[0] == 0 && s.pd[0] == 0 && s.pd[1] == 0 && s.pd[2] == 0);   // poddrzewa odpiete
    CHECK(g_podwojne == 0);
}
// Zatrzymanie pierwszego / srodkowego / ostatniego liscia w srodkowej PT.
static void t_hierarchia_zatrzymanie(const char* nazwa, int lisc) {
    g_scen = nazwa; reset(); reset_hier();
    Przestrzen s;
    const uint64_t pa = s.ramki[1][lisc];
    const uint64_t wpis = s.pt[1][lisc];
    g_wymus[pa] = WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI;
    OpsHier o; WlasnoscRamek::BilansHierarchii b{};
    CHECK(!WlasnoscRamek::zniszcz_hierarchie(o, s.pml4, 4, b));
    CHECK(b.liscie.zwolnione == 11 && b.liscie.zachowane == 1);                // kazda ramka rozliczona osobno
    CHECK(s.pt[1][lisc] == wpis);                                             // lisc przywrocony (metadane)
    for (int i = 0; i < 4; ++i) if (i != lisc) CHECK(s.pt[1][i] == 0);
    CHECK(s.pd[0] == 0 && s.pd[2] == 0 && s.pd[1] == wpis_tab(s.pt[1]));     // PT zwolnione odpiete, zatrzymana zostaje
    CHECK(s.pdp[0] == wpis_tab(s.pd) && s.pml4[0] == wpis_tab(s.pdp));        // przodkowie zatrzymani
    CHECK(b.tablice.zwolnione == 2 && !g_zwolnione_tab.count(s.pt[1]) && !g_zwolnione_tab.count(s.pml4));
    CHECK(g_zajete.count(pa) && g_zajete.size() == 1);
    // Jawne ponowienie po ustapieniu przyczyny: tylko zatrzymana ramka i tablice, bez podwojnych zwolnien.
    g_wymus.clear();
    WlasnoscRamek::BilansHierarchii b2{};
    CHECK(WlasnoscRamek::zniszcz_hierarchie(o, s.pml4, 4, b2));
    CHECK(b2.liscie.zwolnione == 1 && b2.tablice.zwolnione == 4 && g_podwojne == 0 && g_zajete.empty());
    CHECK(g_proby[pa] == 2);
    for (int t = 0; t < 3; ++t) for (int i = 0; i < 4; ++i) if (s.ramki[t][i] != pa) CHECK(g_proby[s.ramki[t][i]] == 1);
    for (int t = 0; t < 3; ++t) CHECK(g_zwolnione_tab[s.pt[t]] == 1);
}
static void t_hierarchia_anomalia_i_tablice() {
    g_scen = "hierarchia-anomalia-liscia"; reset(); reset_hier();
    {
        Przestrzen s;
        g_wymus[s.ramki[0][0]] = WynikZwolnieniaRamki::JUZ_WOLNA;
        OpsHier o; WlasnoscRamek::BilansHierarchii b{};
        CHECK(WlasnoscRamek::zniszcz_hierarchie(o, s.pml4, 4, b));             // anomalia nie zatrzymuje
        CHECK(b.liscie.anomalie == 1 && b.liscie.zwolnione == 11 && s.pt[0][0] == 0);
    }
    g_scen = "hierarchia-tablica-zatrzymana"; reset(); reset_hier();
    {
        Przestrzen s;
        g_wymus_tab[s.pt[2]] = WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI;
        OpsHier o; WlasnoscRamek::BilansHierarchii b{};
        CHECK(!WlasnoscRamek::zniszcz_hierarchie(o, s.pml4, 4, b));
        CHECK(b.liscie.zwolnione == 12 && b.tablice.zachowane == 1 && s.pd[2] == wpis_tab(s.pt[2]) && s.pd[0] == 0);
        for (int i = 0; i < 4; ++i) CHECK(s.pt[2][i] == 0);                    // liscie zwolnione, tablica pusta zostaje
    }
    g_scen = "hierarchia-korzen-zatrzymany"; reset(); reset_hier();
    {
        Przestrzen s;
        g_wymus_tab[s.pml4] = WynikZwolnieniaRamki::ODMOWA_STRAZNIKA;
        OpsHier o; WlasnoscRamek::BilansHierarchii b{};
        CHECK(!WlasnoscRamek::zniszcz_hierarchie(o, s.pml4, 4, b));
        CHECK(b.tablice.zwolnione == 5 && b.tablice.nierozstrzygniete == 1 && s.pml4[0] == 0);   // R2: ODMOWA = nierozstrzygnieta
    }
    g_scen = "hierarchia-anomalia-tablicy"; reset(); reset_hier();
    {
        Przestrzen s;
        g_wymus_tab[s.pt[0]] = WynikZwolnieniaRamki::NIE_ZARZADZANA;
        OpsHier o; WlasnoscRamek::BilansHierarchii b{};
        CHECK(WlasnoscRamek::zniszcz_hierarchie(o, s.pml4, 4, b));
        CHECK(b.tablice.anomalie == 1 && s.pd[0] == 0);
    }
    g_scen = "hierarchia-argumenty"; reset(); reset_hier();
    { OpsHier o; WlasnoscRamek::BilansHierarchii b{}; CHECK(!WlasnoscRamek::zniszcz_hierarchie(o, nullptr, 4, b));
      uint64_t t[512] = {}; CHECK(!WlasnoscRamek::zniszcz_hierarchie(o, t, 0, b) && !WlasnoscRamek::zniszcz_hierarchie(o, t, 5, b)); }
}

// ------------------------------------------------------------------------------------------------ E. bufory grafiki
static void reset_grafika() {
    for (auto& r : rozmiary) r = 0;
    for (auto& z : rekordy) z = {};
    zajete = 0; alokacje = 0; gotowe = false; statystyki = {};
    GraphicsPerf::graphics_resources = {};
    g_mapy.clear(); g_mapuj_porazka_po = -1;
}
static void t_grafika() {
    g_scen = "grafika-zwolnienie-pelne"; reset(); reset_grafika();
    CHECK(bufory_grafiki_inicjalizuj());
    void* b = bufor_grafiki_alokuj(3 * 4096);
    CHECK(b != nullptr && bufory_grafiki_bajty() == 4 * 4096);
    const uint64_t va = reinterpret_cast<uint64_t>(b);
    CHECK(bufor_grafiki_zwolnij_sprawdzone(b));
    CHECK(bufory_grafiki_bajty() == 4096 && GraphicsPerf::graphics_resources.live_bytes == 4096);
    CHECK(!g_mapy.count(va) && rozmiary[1] == 0 && bufory_grafiki_statystyki().ramki_zwolnione == 3);
    CHECK(bufor_grafiki_alokuj(4096) == b);                         // slot zwolniony wraca do puli

    // Zatrzymanie pierwszej / srodkowej / ostatniej strony i odmowa mapowania: BOOT-SAFE-R2 (test_6s5a_boot_safe_r2_host.cpp)
    // - semantyka przywracania mapowania z R zostala zastapiona rekordem terminalnym slotu.
    g_scen = "grafika-anomalia"; reset(); reset_grafika();
    CHECK(bufory_grafiki_inicjalizuj());
    void* a = bufor_grafiki_alokuj(2 * 4096);
    const uint64_t va2 = reinterpret_cast<uint64_t>(a);
    const uint64_t pa2 = g_mapy[va2 + 4096];
    g_wymus[pa2] = WynikZwolnieniaRamki::JUZ_WOLNA;
    CHECK(!bufor_grafiki_zwolnij_sprawdzone(a));
    CHECK(!g_mapy.count(va2 + 4096));                               // ramki anomalnej nie mapujemy ponownie
    CHECK(bufory_grafiki_bajty() == 2 * 4096 && bufory_grafiki_statystyki().ramki_anomalne == 1);

    g_scen = "grafika-alokacja-czesciowa"; reset(); reset_grafika();
    CHECK(bufory_grafiki_inicjalizuj());
    g_mapuj_porazka_po = 2;                                         // 3. strona nie mapuje sie
    CHECK(bufor_grafiki_alokuj(4 * 4096) == nullptr);
    CHECK(bufory_grafiki_bajty() == 4096 && rozmiary[1] == 0 && g_zajete.size() == 1 && g_podwojne == 0);

    g_scen = "grafika-wskaznik-niepoprawny"; reset(); reset_grafika();
    CHECK(bufory_grafiki_inicjalizuj());
    CHECK(!bufor_grafiki_zwolnij_sprawdzone(reinterpret_cast<void*>(BUFORY_GRAFIKI_BAZA)));      // slot 0 (galaz)
    CHECK(!bufor_grafiki_zwolnij_sprawdzone(reinterpret_cast<void*>(BUFORY_GRAFIKI_BAZA + 1 + BUFORY_GRAFIKI_SLOT)));
    CHECK(bufory_grafiki_bajty() == 4096);
}

// ------------------------------------------------------------------------------------------------ F. DMA
static void t_dma() {
    g_scen = "dma-zwolnienie"; reset();
    DmaBuffer d{};
    CHECK(dma_allocate(3 * 4096, 4096, &d) && d.page_count == 3);
    CHECK(dma_release_wynik(&d) == WynikZwolnieniaRamki::ZWOLNIONA && d.virtual_address == nullptr && g_zajete.empty());
    CHECK(dma_release_wynik(&d) == WynikZwolnieniaRamki::ADRES_NIEPOPRAWNY);   // deskryptor pusty: bez wywolania PMM
    g_scen = "dma-zatrzymany"; reset();
    DmaBuffer z{};
    CHECK(dma_allocate(2 * 4096, 64, &z));
    const DmaBuffer kopia = z;
    g_wymus[z.physical_address] = WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI;
    const uint64_t przed = dma_bufory_zatrzymane();
    dma_release(&z);                                                // wariant void: deskryptor NIE zerowany
    CHECK(z.physical_address == kopia.physical_address && z.page_count == 2 && z.virtual_address == kopia.virtual_address);
    CHECK(dma_bufory_zatrzymane() == przed + 1 && g_zajete.size() == 2);   // calosc albo nic: obie ramki zajete
    g_wymus.clear();
    // 6-S.5a-VIRTIO-R (zmiana kontraktu): deskryptor terminalny NIE staje sie zwalnialny po zmianie warunkow PMM -
    // jawna ponowna proba zwraca zapamietany wynik bez wywolania PMM (wczesniej: drugie wywolanie zwalnialo).
    CHECK(dma_release_wynik(&z) == WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI && z.stan == DmaStan::ZATRZYMANY);
    CHECK(z.page_count == 2 && g_zajete.size() == 2 && dma_odmowy_terminalne() > 0);
    g_scen = "dma-anomalia"; reset();
    DmaBuffer a{};
    CHECK(dma_allocate(4096, 64, &a));
    g_wymus[a.physical_address] = WynikZwolnieniaRamki::JUZ_WOLNA;
    const uint64_t an = dma_bufory_anomalne();
    CHECK(dma_release_wynik(&a) == WynikZwolnieniaRamki::JUZ_WOLNA && a.page_count == 0 && dma_bufory_anomalne() == an + 1);
}

int main() {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    t_klasyfikacja();
    t_wskaznik();
    t_hierarchia_pelna();
    t_hierarchia_zatrzymanie("hierarchia-zatrzymany-pierwszy", 0);
    t_hierarchia_zatrzymanie("hierarchia-zatrzymany-srodkowy", 1);
    t_hierarchia_zatrzymanie("hierarchia-zatrzymany-ostatni", 3);
    t_hierarchia_anomalia_i_tablice();
    t_grafika();
    t_dma();
    std::printf("[BOOT-SAFE-R] asercje ok=%d fail=%d\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
