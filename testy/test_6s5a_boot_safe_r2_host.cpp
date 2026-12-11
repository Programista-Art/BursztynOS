// Faza 6-S.5a-BOOT-SAFE-R2: test hosta domkniecia wlasnosci ramek zatrzymanych.
//
// Kod testowany (KOD PRODUKCYJNY, ten sam, ktory kompiluje jadro):
//   jadro/mm/wlasnosc_ramek.h      - cztery klasy skutku, rekord terminalny, zwolnij_strony_zmapowane, hierarchia,
//   jadro/gui/bufory_grafiki.cpp   - dolaczony w calosci (slot terminalny, rekord, brak ponownego mapowania),
//   jadro/mm/stos_jadra.cpp        - dolaczony w calosci (BURSZTYN_STOS_HOST_TEST: COM1 -> atrapa), slot stosu Ring 0,
//   jadro/bws/sprzatanie_procesu.h - maszyna stanow schedulera (stos niezwolniony -> BladTerminalny),
//   jadro/mm/ramki_kodu.h          - kwarantanna odpieczetowanej ramki kodu i efektywne uprawnienia,
//   sterowniki/dma.cpp             - dolaczony w calosci (wynik nierozstrzygniety: deskryptor zachowany).
// Wyrocznia PMM: zbior ramek zajetych + wymuszane wyniki per PA (stan bez zmian przy odmowie), licznik prob per PA,
// wykrywanie podwojnego zwolnienia. Wyrocznia mapowan: VA -> PA, licznik WSZYSTKICH wywolan mapowania (proba ponownego
// zmapowania ramki nieprzyjetej = FAIL niezaleznie od jej wyniku).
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

#include "jadro/mm/wlasnosc_ramek.h"
#include "jadro/mm/pamiec.h"

// ------------------------------------------------------------------------------------------------ atrapa PMM
static std::set<uint64_t> g_zajete;
static std::map<uint64_t, WynikZwolnieniaRamki> g_wymus;           // pa -> wynik (trwale; stan PMM bez zmian)
static std::map<uint64_t, int> g_proby;                            // pa -> wywolania zwolnienia
static uint64_t g_nastepna = 0x20000000ULL;
static int g_podwojne = 0;
static WynikZwolnieniaRamki pmm_zwolnij(uint64_t pa) {
    ++g_proby[pa];
    auto it = g_wymus.find(pa);
    if (it != g_wymus.end()) return it->second;
    if (!g_zajete.count(pa)) { ++g_podwojne; return WynikZwolnieniaRamki::JUZ_WOLNA; }
    g_zajete.erase(pa);
    return WynikZwolnieniaRamki::ZWOLNIONA;
}
static uint64_t nowa_ramka() { const uint64_t pa = g_nastepna; g_nastepna += 4096; g_zajete.insert(pa); return pa; }

// ------------------------------------------------------------------------------------------------ atrapa VMM (jadro)
static std::map<uint64_t, uint64_t> g_mapy;                        // VA -> PA
static int g_mapowan = 0;                                          // wszystkie wywolania VmmMapujNowaStroneJadra
static bool g_mapuj_odmawiaj = false;                              // kazde mapowanie odrzucone (np. przywrocenie)
static std::string g_com1;

static void reset() {
    g_zajete.clear(); g_wymus.clear(); g_proby.clear(); g_nastepna = 0x20000000ULL; g_podwojne = 0;
    g_mapy.clear(); g_mapowan = 0; g_mapuj_odmawiaj = false; g_com1.clear();
}

// API jadra (pamiec.h) wymagane przez dolaczone pliki produkcyjne.
bool hpet_dostepny() { return false; }
uint64_t czas_monotoniczny_ns() { return 0; }
void* ZaalokujRamke() { return reinterpret_cast<void*>(nowa_ramka()); }
void* ZaalokujCiagleRamki(size_t n) {
    const uint64_t pa = g_nastepna; g_nastepna += n * 4096;
    for (size_t i = 0; i < n; ++i) g_zajete.insert(pa + i * 4096);
    return reinterpret_cast<void*>(pa);
}
WynikZwolnieniaRamki PmmZwolnijRamke(uint64_t pa) { return pmm_zwolnij(pa); }
WynikZwolnieniaRamki PmmZwolnijCiagleRamki(uint64_t pa, uint64_t n) {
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
    ++g_mapowan;
    if (g_mapuj_odmawiaj) return false;
    const uint64_t v = reinterpret_cast<uint64_t>(va);
    if (g_mapy.count(v)) return false;                              // jak VMM: brak nadpisania obecnego liscia
    g_mapy[v] = reinterpret_cast<uint64_t>(pa);
    return true;
}
static void* odmapuj(void* va) {
    auto it = g_mapy.find(reinterpret_cast<uint64_t>(va));
    if (it == g_mapy.end()) return nullptr;
    const uint64_t pa = it->second;
    g_mapy.erase(it);
    return reinterpret_cast<void*>(pa);
}
extern "C" void* VmmOdmapujBuforGrafiki(void* va) { return odmapuj(va); }
extern "C" void* VmmOdmapujStroneJadra(void* va) { return odmapuj(va); }
// Pozostale symbole stos_jadra.cpp (sciezki IST / diagnostyka - niewywolywane w tym tescie).
extern "C" void* VmmDiagBazowePml4() { return nullptr; }
extern "C" size_t VmmDiagKorzenie(void**, size_t) { return 0; }
extern "C" uint64_t VmmDiagLiczbaPrzestrzeni() { return 0; }
extern "C" bool VmmDiagEfektywneMapowanie(void*, uint64_t, VmmEfektywneMapowanie*) { return false; }
extern "C" bool VmmNxGotowy() { return true; }
void* PobierzAktualnePML4() { return nullptr; }
uint64_t pmm_pobierz_wolne_ramki() { return 0; }
extern "C" uint64_t tss_ist_podstawa(uint32_t) { return 0; }
extern "C" uint64_t tss_ist_szczyt(uint32_t) { return 0; }
extern "C" bool tss_publikuj_ist(uint32_t, uint64_t) { return false; }
extern "C" { uint8_t stack_bottom[16]; uint8_t stack_top[16]; }

#include "jadro/gui/bufory_grafiki.cpp"
#include "sterowniki/dma.cpp"
#define BURSZTYN_STOS_HOST_TEST 1
#include "jadro/mm/stos_jadra.cpp"
namespace { void stos_host_com1(uint16_t, uint8_t c) { g_com1.push_back(static_cast<char>(c)); } }
#include "jadro/bws/sprzatanie_procesu.h"
#include "jadro/mm/ramki_kodu.h"

using W = WynikZwolnieniaRamki;
using S = WlasnoscRamek::Skutek;
static const W ODMOWY[] = {W::ZATRZYMANA_BEZ_SANITYZACJI, W::PMM_NIEGOTOWY, W::ODMOWA_STRAZNIKA, static_cast<W>(7),
                           static_cast<W>(99)};
static std::string nazwa(W w) { return std::to_string(static_cast<unsigned>(w)); }

// ------------------------------------------------------------------------------------------------ A. klasyfikacja
static void t_klasyfikacja() {
    g_scen = "klasyfikacja"; reset();
    CHECK(WlasnoscRamek::skutek(W::ZWOLNIONA) == S::ZWOLNIONA);
    CHECK(WlasnoscRamek::skutek(W::ZATRZYMANA_BEZ_SANITYZACJI) == S::ZACHOWANA);           // potwierdzone zatrzymanie
    CHECK(WlasnoscRamek::skutek(W::JUZ_WOLNA) == S::ANOMALIA);
    CHECK(WlasnoscRamek::skutek(W::NIE_ZARZADZANA) == S::ANOMALIA);
    CHECK(WlasnoscRamek::skutek(W::ADRES_NIEPOPRAWNY) == S::ANOMALIA);
    CHECK(WlasnoscRamek::skutek(W::PMM_NIEGOTOWY) == S::NIEROZSTRZYGNIETA);              // nic nie sprawdzono
    CHECK(WlasnoscRamek::skutek(W::ODMOWA_STRAZNIKA) == S::NIEROZSTRZYGNIETA);           // wladza strefy kodu
    for (unsigned v : {7u, 8u, 99u, 0xFFFFFFFFu})
        CHECK(WlasnoscRamek::skutek(static_cast<W>(v)) == S::NIEROZSTRZYGNIETA);         // NIEZNANE NIE JEST ZWOLNIONE
    CHECK(!WlasnoscRamek::tozsamosc_zachowana(S::ZWOLNIONA) && !WlasnoscRamek::tozsamosc_zachowana(S::ANOMALIA));
    CHECK(WlasnoscRamek::tozsamosc_zachowana(S::ZACHOWANA) && WlasnoscRamek::tozsamosc_zachowana(S::NIEROZSTRZYGNIETA));
    WlasnoscRamek::Bilans b{};
    b.dolicz(S::NIEROZSTRZYGNIETA);
    CHECK(!b.calkowite() && b.nierozstrzygniete == 1 && b.zachowane == 0 && b.zwolnione == 0 && b.utrzymane() == 1);
    b.dolicz(S::ZACHOWANA); CHECK(b.utrzymane() == 2);
}

// ------------------------------------------------------------------------------------------------ B. wskaznik (sterowniki)
static void t_wskaznik_nieznany() {
    for (W w : ODMOWY) {
        g_scen = "wskaznik-odmowa-" + nazwa(w); reset();
        void* r = ZaalokujRamke(); const uint64_t pa = reinterpret_cast<uint64_t>(r);
        g_wymus[pa] = w;
        WlasnoscRamek::Bilans b{};
        WlasnoscRamek::zwolnij_wskaznik(r, pmm_zwolnij, &b);
        CHECK(r == reinterpret_cast<void*>(pa) && b.utrzymane() == 1 && b.zwolnione == 0);   // tozsamosc zachowana
    }
}

// ------------------------------------------------------------------------------------------------ C. strony zmapowane
struct OpsStron {
    uint64_t odmapuj(uint64_t va) { return reinterpret_cast<uint64_t>(::odmapuj(reinterpret_cast<void*>(va))); }
    WynikZwolnieniaRamki zwolnij(uint64_t pa) { return pmm_zwolnij(pa); }
};
static constexpr uint64_t VA0 = 0xFFFF950000000000ULL;
static std::vector<uint64_t> zmapuj_strony(unsigned n) {
    std::vector<uint64_t> pa;
    for (unsigned i = 0; i < n; ++i) { pa.push_back(nowa_ramka()); g_mapy[VA0 + i * 4096ULL] = pa.back(); }
    return pa;
}
static void t_strony_odmowa(unsigned k, W w) {
    g_scen = "strony-odmowa-" + std::to_string(k) + "-" + nazwa(w); reset();
    const auto pa = zmapuj_strony(4);
    g_wymus[pa[k]] = w;
    OpsStron o; WlasnoscRamek::Bilans b{}; WlasnoscRamek::RekordZasobu r{};
    const int mapowania = g_mapowan;
    CHECK(!WlasnoscRamek::zwolnij_strony_zmapowane(o, VA0, 4, 4096, b, r));
    // Dokladna tozsamosc ramki nieprzyjetej (nie tylko licznik).
    CHECK(r.terminalny && r.wlasnosc.obecna() && r.wlasnosc.pa == pa[k] && r.wlasnosc.va == VA0 + k * 4096ULL);
    CHECK(r.wlasnosc.wynik == w && WlasnoscRamek::tozsamosc_zachowana(r.wlasnosc.skutek));
    CHECK(r.pozostawione == 3 - k && !r.anomalia.obecna());
    CHECK(b.zwolnione == k && b.utrzymane() == 1 && b.anomalie == 0);
    for (unsigned i = 0; i < k; ++i) CHECK(!g_mapy.count(VA0 + i * 4096ULL) && !g_zajete.count(pa[i]));   // zwolnione
    CHECK(!g_mapy.count(VA0 + k * 4096ULL) && g_zajete.count(pa[k]));          // odmapowana, NIE mapowana ponownie
    for (unsigned i = k + 1; i < 4; ++i)                                        // nietkniete: mapowanie = metadane
        CHECK(g_mapy.count(VA0 + i * 4096ULL) && g_mapy[VA0 + i * 4096ULL] == pa[i] && !g_proby.count(pa[i]));
    CHECK(g_mapowan == mapowania);                                              // zadnej proby ponownego mapowania
    // Powtorne sprzatanie (takze po ustapieniu przyczyny): brak ponowienia i brak podwojnego zwolnienia.
    g_wymus.clear();
    WlasnoscRamek::Bilans b2{};
    CHECK(!WlasnoscRamek::zwolnij_strony_zmapowane(o, VA0, 4, 4096, b2, r));
    CHECK(b2.zwolnione + b2.utrzymane() + b2.anomalie == 0 && g_proby[pa[k]] == 1 && g_podwojne == 0);
    CHECK(r.wlasnosc.pa == pa[k]);
}
static void t_strony() {
    g_scen = "strony-pelne"; reset();
    {
        const auto pa = zmapuj_strony(3);
        OpsStron o; WlasnoscRamek::Bilans b{}; WlasnoscRamek::RekordZasobu r{};
        CHECK(WlasnoscRamek::zwolnij_strony_zmapowane(o, VA0, 3, 4096, b, r));
        CHECK(!r.terminalny && !r.wlasnosc.obecna() && b.zwolnione == 3 && g_zajete.empty() && g_mapy.empty());
    }
    for (W w : ODMOWY) for (unsigned k : {0u, 1u, 3u}) t_strony_odmowa(k, w);
    g_scen = "strony-anomalia"; reset();
    {
        const auto pa = zmapuj_strony(3);
        g_wymus[pa[1]] = W::JUZ_WOLNA;
        OpsStron o; WlasnoscRamek::Bilans b{}; WlasnoscRamek::RekordZasobu r{};
        CHECK(!WlasnoscRamek::zwolnij_strony_zmapowane(o, VA0, 3, 4096, b, r));
        CHECK(r.terminalny && !r.wlasnosc.obecna() && r.anomalia.pa == pa[1] && r.anomalia.wynik == W::JUZ_WOLNA);
        CHECK(b.anomalie == 1 && b.zwolnione == 2 && g_mapy.empty() && g_mapowan == 0);   // anomalia bez ponownego mapowania
        CHECK(g_proby[pa[1]] == 1);
    }
    g_scen = "strony-anomalia-potem-zatrzymanie"; reset();
    {
        const auto pa = zmapuj_strony(4);
        g_wymus[pa[0]] = W::NIE_ZARZADZANA; g_wymus[pa[2]] = W::ZATRZYMANA_BEZ_SANITYZACJI;
        OpsStron o; WlasnoscRamek::Bilans b{}; WlasnoscRamek::RekordZasobu r{};
        CHECK(!WlasnoscRamek::zwolnij_strony_zmapowane(o, VA0, 4, 4096, b, r));
        CHECK(r.anomalia.pa == pa[0] && r.wlasnosc.pa == pa[2] && r.pozostawione == 1 && g_mapy.count(VA0 + 3 * 4096ULL));
    }
    g_scen = "strony-luka"; reset();
    {
        g_mapy[VA0 + 4096] = nowa_ramka();                         // strona 0 niezmapowana (alokacja czesciowa)
        OpsStron o; WlasnoscRamek::Bilans b{}; WlasnoscRamek::RekordZasobu r{};
        CHECK(WlasnoscRamek::zwolnij_strony_zmapowane(o, VA0, 2, 4096, b, r) && b.zwolnione == 1);
    }
}

// ------------------------------------------------------------------------------------------------ D. bufory grafiki
static void reset_grafika() {
    for (auto& r : rozmiary) r = 0;
    for (auto& r : rekordy) r = {};
    zajete = 0; alokacje = 0; gotowe = false; statystyki = {};
    GraphicsPerf::graphics_resources = {};
}
static void t_grafika_odmowa(unsigned k, W w, bool odmawiaj_mapowania) {
    g_scen = "grafika-odmowa-" + std::to_string(k) + "-" + nazwa(w) + (odmawiaj_mapowania ? "-mapowania-odrzucane" : "");
    reset(); reset_grafika();
    CHECK(bufory_grafiki_inicjalizuj());
    void* p = bufor_grafiki_alokuj(3 * 4096);
    const uint64_t v = reinterpret_cast<uint64_t>(p);
    uint64_t pa[3]; for (unsigned i = 0; i < 3; ++i) pa[i] = g_mapy[v + i * 4096ULL];
    g_wymus[pa[k]] = w;
    // Odmowa zwolnienia, po ktorej KAZDE mapowanie by sie nie udalo (R: "przywrocenie odrzucone" gubilo PA).
    g_mapuj_odmawiaj = odmawiaj_mapowania;
    const int mapowania = g_mapowan;
    CHECK(!bufor_grafiki_zwolnij_sprawdzone(p));
    CHECK(g_mapowan == mapowania);                                    // zadnego przywracania mapowania
    WlasnoscRamek::RekordZasobu r{};
    CHECK(bufory_grafiki_rekord(1, &r) && r.terminalny && r.wlasnosc.pa == pa[k] && r.wlasnosc.va == v + k * 4096ULL);
    CHECK(r.wlasnosc.wynik == w && r.pozostawione == 2 - k);
    CHECK(g_zajete.count(pa[k]) && !g_mapy.count(v + k * 4096ULL));   // tozsamosc w rekordzie, nie w mapowaniu
    for (unsigned i = k + 1; i < 3; ++i) CHECK(g_mapy[v + i * 4096ULL] == pa[i] && g_zajete.count(pa[i]));
    // Rozliczenie: zajete zmniejszone tylko o strony zwolnione (k); init (1) + 3 - k pozostaje.
    CHECK(bufory_grafiki_bajty() == (1 + 3 - k) * 4096ULL && GraphicsPerf::graphics_resources.live_bytes == (1 + 3 - k) * 4096ULL);
    const auto st = bufory_grafiki_statystyki();
    CHECK(st.ramki_zwolnione == k && st.ramki_zatrzymane + st.ramki_nierozstrzygniete == 1 && st.sloty_zatrzymane == 1);
    CHECK(rozmiary[1] == 3 * 4096);                                   // slot terminalny nie wraca do puli
    // Slot terminalny: brak ponownego uzycia i brak ponowienia (takze po ustapieniu przyczyny).
    g_mapuj_odmawiaj = false; g_wymus.clear();
    CHECK(!bufor_grafiki_zwolnij_sprawdzone(p));
    CHECK(g_proby[pa[k]] == 1 && g_podwojne == 0);
    for (unsigned i = k + 1; i < 3; ++i) CHECK(!g_proby.count(pa[i]));
    void* q = bufor_grafiki_alokuj(4096);
    void* q2 = bufor_grafiki_alokuj(4096);
    CHECK(q && q2 && q != p && q2 != p);
    CHECK(bufory_grafiki_rekord(1, &r) && r.wlasnosc.pa == pa[k]);   // rekord nienaruszony
}
static void t_grafika() {
    for (W w : ODMOWY) for (unsigned k : {0u, 1u, 2u}) t_grafika_odmowa(k, w, false);
    t_grafika_odmowa(1, W::ZATRZYMANA_BEZ_SANITYZACJI, true);
    t_grafika_odmowa(0, W::PMM_NIEGOTOWY, true);
    g_scen = "grafika-anomalia"; reset(); reset_grafika();
    CHECK(bufory_grafiki_inicjalizuj());
    void* a = bufor_grafiki_alokuj(2 * 4096);
    const uint64_t va = reinterpret_cast<uint64_t>(a);
    const uint64_t pa1 = g_mapy[va + 4096];
    g_wymus[pa1] = W::JUZ_WOLNA;
    const int m0 = g_mapowan;
    CHECK(!bufor_grafiki_zwolnij_sprawdzone(a));
    WlasnoscRamek::RekordZasobu r{};
    CHECK(bufory_grafiki_rekord(1, &r) && r.terminalny && !r.wlasnosc.obecna() && r.anomalia.pa == pa1);
    CHECK(g_mapowan == m0 && !g_mapy.count(va + 4096) && bufory_grafiki_statystyki().ramki_anomalne == 1);
    CHECK(bufor_grafiki_alokuj(4096) != a);                          // slot z anomalia tez terminalny
    g_scen = "grafika-pelne"; reset(); reset_grafika();
    CHECK(bufory_grafiki_inicjalizuj());
    void* f = bufor_grafiki_alokuj(2 * 4096);
    CHECK(bufor_grafiki_zwolnij_sprawdzone(f) && bufor_grafiki_alokuj(4096) == f);   // slot zwolniony wraca do puli
    CHECK(bufory_grafiki_rekord(1, &r) && !r.terminalny);
    g_scen = "grafika-rekord-argumenty"; reset(); reset_grafika();
    CHECK(!bufory_grafiki_rekord(BUFORY_GRAFIKI_SLOTOW, &r) && !bufory_grafiki_rekord(0, nullptr));
}

// ------------------------------------------------------------------------------------------------ E. stos Ring 0
static void reset_stosy() {
    for (auto& m : g_metryki) m = {};
    for (auto& r : g_stosy_zatrzymane) r = {};
    g_stosy_zainicjalizowane = true;                                // galaz i IST poza zakresem testu
}
static uint64_t baza_stosu(int pid) {
    return BAZA_STOSOW_JADRA + static_cast<uint64_t>(pid) * ROZMIAR_SLOTU_PROCESU_BAJTY + ROZMIAR_GUARD_PAGE_BAJTY;
}
// Slot stosu zmapowany jak po stos_jadra_przydziel (host nie moze pisac pod VA jadra: kanarek/znak wodny pomijane;
// metryki stack_base = 0, wiec zwolnienie nie czyta kanarka).
static std::vector<uint64_t> przygotuj_stos(int pid) {
    std::vector<uint64_t> pa;
    for (unsigned i = 0; i < ROZMIAR_STOSU_JADRA_STRONY; ++i) { pa.push_back(nowa_ramka()); g_mapy[baza_stosu(pid) + i * 4096ULL] = pa.back(); }
    return pa;
}
// Czy stos_jadra_przydziel przechodzi za kontrole slotu terminalnego: przy odrzucanych mapowaniach dochodzi do proby
// mapowania pierwszej strony (i wycofuje ramki) - bez zapisu pod VA jadra.
static bool przydzial_probuje_mapowac(int pid) {
    const bool stare = g_mapuj_odmawiaj; g_mapuj_odmawiaj = true;
    const int m0 = g_mapowan; const size_t z0 = g_zajete.size();
    uint64_t b = 0, t = 0;
    const bool ok = stos_jadra_przydziel(pid, &b, &t);
    const bool probowal = g_mapowan > m0;
    g_mapuj_odmawiaj = stare;
    return !ok && probowal && g_zajete.size() == z0;
}
static void t_stos_odmowa(unsigned k, W w) {
    g_scen = "stos-odmowa-" + std::to_string(k) + "-" + nazwa(w); reset(); reset_stosy();
    const int pid = 3;
    const uint64_t b = baza_stosu(pid);
    const auto pa = przygotuj_stos(pid);
    CHECK(przydzial_probuje_mapowac(pid + 1));                       // kontrola atrapy: slot wolny probuje mapowac
    g_wymus[pa[k]] = w;
    g_mapuj_odmawiaj = true;                                         // gdyby ktos probowal przywracac - i tak odmowa
    const int m0 = g_mapowan;
    CHECK(!stos_jadra_zwolnij_sprawdzone(pid));
    CHECK(g_mapowan == m0);
    WlasnoscRamek::RekordZasobu r{};
    CHECK(stos_jadra_rekord(pid, &r) && r.terminalny && r.wlasnosc.pa == pa[k] && r.wlasnosc.va == b + k * 4096ULL);
    CHECK(r.wlasnosc.wynik == w && r.pozostawione == ROZMIAR_STOSU_JADRA_STRONY - 1 - k);
    CHECK(g_zajete.count(pa[k]) && !g_mapy.count(b + k * 4096ULL));
    for (unsigned i = 0; i < k; ++i) CHECK(!g_zajete.count(pa[i]) && !g_mapy.count(b + i * 4096ULL));
    for (unsigned i = k + 1; i < ROZMIAR_STOSU_JADRA_STRONY; ++i) CHECK(g_mapy[b + i * 4096ULL] == pa[i]);
    CHECK(g_metryki[pid].stack_base == 0);                           // stos nie jest juz zywy
    CHECK(g_com1.find("slot terminalny") != std::string::npos);
    // Slot terminalny: przydzial odmowiony PRZED jakakolwiek alokacja i mapowaniem (takze gdy VA ramki nieprzyjetej
    // jest wolny - mapowanie nad nia zgubiloby tozsamosc), brak ponowienia, wrapper void bez skutku.
    g_mapuj_odmawiaj = false; g_wymus.clear();
    const int m1 = g_mapowan;
    const size_t zajete_przed = g_zajete.size();
    const uint64_t nastepna = g_nastepna;
    uint64_t bb = 0, tt = 0;
    CHECK(!stos_jadra_przydziel(pid, &bb, &tt));
    CHECK(g_mapowan == m1 && g_zajete.size() == zajete_przed && g_nastepna == nastepna);
    CHECK(!stos_jadra_zwolnij_sprawdzone(pid));
    stos_jadra_zwolnij(pid);
    CHECK(g_proby[pa[k]] == 1 && g_podwojne == 0);
    for (unsigned i = k + 1; i < ROZMIAR_STOSU_JADRA_STRONY; ++i) CHECK(!g_proby.count(pa[i]));
    CHECK(stos_jadra_rekord(pid, &r) && r.wlasnosc.pa == pa[k]);
    CHECK(przydzial_probuje_mapowac(pid + 1));                       // inny PID bez zmian
}
static void t_stos() {
    for (W w : ODMOWY) for (unsigned k : {0u, 7u, 15u}) t_stos_odmowa(k, w);
    g_scen = "stos-pelne-i-ponowne-uzycie"; reset(); reset_stosy();
    (void)przygotuj_stos(2);
    CHECK(stos_jadra_zwolnij_sprawdzone(2) && g_zajete.empty() && g_mapy.empty());
    CHECK(przydzial_probuje_mapowac(2));                             // slot zwolniony wraca do uzycia
    g_scen = "stos-anomalia"; reset(); reset_stosy();
    const auto pa = przygotuj_stos(4);
    g_wymus[pa[1]] = W::JUZ_WOLNA;
    const int m0 = g_mapowan;
    CHECK(!stos_jadra_zwolnij_sprawdzone(4));
    WlasnoscRamek::RekordZasobu r{};
    CHECK(stos_jadra_rekord(4, &r) && r.terminalny && r.anomalia.pa == pa[1] && !r.wlasnosc.obecna());
    uint64_t b = 0, t = 0;
    CHECK(g_mapowan == m0 && g_mapy.empty() && !stos_jadra_przydziel(4, &b, &t) && g_mapowan == m0);
    g_scen = "stos-argumenty"; reset(); reset_stosy();
    CHECK(!stos_jadra_rekord(-1, &r) && !stos_jadra_rekord(static_cast<int>(PZB_MAKS_PROCESOW), &r) && !stos_jadra_rekord(0, nullptr));
}

// ------------------------------------------------------------------------------------------------ F. scheduler
struct OpsSchedulera {
    bool stos_ok = true; int zakonczen = 0, bledow = 0; SprzatanieProcesu::Etap etap_bledu{};
    bool posprzataj_bws() { return true; }
    bool odmapuj_shm() { return true; }
    SprzatanieProcesu::WynikPrzestrzeni zniszcz_przestrzen() { return SprzatanieProcesu::WynikPrzestrzeni::Zniszczona; }
    bool zakoncz() { ++zakonczen; return stos_ok; }
    void blad_terminalny(SprzatanieProcesu::Etap e) { ++bledow; etap_bledu = e; }
};
static void t_scheduler() {
    using namespace SprzatanieProcesu;
    g_scen = "scheduler-stos-niezwolniony";
    OpsSchedulera o; o.stos_ok = false; Stan s{};
    CHECK(wykonaj(o, s) == Krok::Blad);
    CHECK(s.etap == Etap::BladTerminalny && s.etap_bledu == Etap::Gotowe && o.bledow == 1 && o.etap_bledu == Etap::Gotowe);
    CHECK(wykonaj(o, s) == Krok::Blad && o.zakonczen == 1 && o.bledow == 1);   // bez ponowien, jeden log
    g_scen = "scheduler-stos-zwolniony";
    OpsSchedulera p; Stan s2{};
    CHECK(wykonaj(p, s2) == Krok::Zakonczono && s2.etap == Etap::Gotowe && p.zakonczen == 1 && p.bledow == 0);
    CHECK(wykonaj(p, s2) == Krok::Zakonczono && p.zakonczen == 1);
    // Integracja z produkcyjnym stosem: zakoncz() = stos_jadra_zwolnij_sprawdzone.
    g_scen = "scheduler-stos-produkcyjny"; reset(); reset_stosy();
    const auto pa = przygotuj_stos(5);
    g_wymus[pa[2]] = W::PMM_NIEGOTOWY;
    struct OpsProd : OpsSchedulera { bool zakoncz() { ++zakonczen; return stos_jadra_zwolnij_sprawdzone(5); } } q;
    Stan s3{};
    uint64_t b = 0, t = 0;
    CHECK(wykonaj(q, s3) == Krok::Blad && s3.etap_bledu == Etap::Gotowe && !stos_jadra_przydziel(5, &b, &t));
    WlasnoscRamek::RekordZasobu r{};
    CHECK(stos_jadra_rekord(5, &r) && r.wlasnosc.pa == pa[2] && r.wlasnosc.wynik == W::PMM_NIEGOTOWY);
}

// ------------------------------------------------------------------------------------------------ G. kwarantanna kodu
// Ops strefy kodu: jedna przestrzen, liscie HHDM i tozsamosci ramki (bazowo RW+NX nadzorcy), lisc U procesu.
struct OpsKodu {
    uint64_t hhdm = 0, tozs = 0;
    size_t liczba_przestrzeni() { return 1; }
    uint64_t va_hhdm(uint64_t pa) { return 0xFFFF800000000000ULL + pa; }
    uint64_t* lisc_hhdm(uint64_t) { return &hhdm; }
    uint64_t* lisc_tozsamosci(size_t, uint64_t, bool* duza) { *duza = false; return &tozs; }
    void uniewaznij(uint64_t) {}
};
static void t_kod_kwarantanna(W w) {
    using namespace RamkiKodu;
    g_scen = "kod-kwarantanna-" + nazwa(w);
    static Metadane m; m = {};
    const uint64_t pa = 0x30000000ULL + 5 * STRONA;
    m.indeks_regionu[pa / REGION] = 1; m.pa_regionu[0] = pa & ~(REGION - 1); m.liczba_regionow = 1;
    OpsKodu o; o.hhdm = pa | PTE_P | PTE_NX; o.tozs = pa | PTE_P | PTE_NX;     // zapieczetowana: aliasy bez W
    *wpis(m, pa) = bajt(Stan::ZAPIECZETOWANA, 1);
    // Ostatnie odwolanie (lisc U procesu usuniety) -> odpieczetowanie -> PMM odmawia -> KWARANTANNA (produkcyjne kroki).
    uint8_t zostalo = 9;
    CHECK(usun_odwolanie(m, pa, &zostalo) == Wynik::OK && zostalo == 0);
    CHECK(odpieczetuj(o, m, pa) == Wynik::OK && stan(m, pa) == Stan::ZWYKLA);
    CHECK(WlasnoscRamek::tozsamosc_zachowana(WlasnoscRamek::skutek(w)));
    CHECK(kwarantanna_po_odmowie_pmm(m, pa) && stan(m, pa) == Stan::KWARANTANNA && odwolania(m, pa) == 0);
    // Efektywne uprawnienia aliasow: nadzorca RW + NX, bez U, bez X - zaden alias wykonywalny ani uzytkownika.
    for (uint64_t e : {o.hhdm, o.tozs}) CHECK((e & PTE_P) && (e & PTE_W) && (e & PTE_NX) && !(e & PTE_U));
    // Licznik odwolan nie pozwala na dalszy dostep; polityka mapowan odrzuca KAZDE nowe mapowanie.
    CHECK(dodaj_odwolanie(m, pa) == Wynik::STAN && usun_odwolanie(m, pa, &zostalo) == Wynik::STAN);
    for (int u = 0; u < 2; ++u) for (int z = 0; z < 2; ++z) for (int x = 0; x < 2; ++x)
        CHECK(!mapowanie_dozwolone(stan(m, pa), u, z, x));
    // Nigdy z powrotem do alokatora ani do pieczetowania; ponowna kwarantanna idempotentna.
    CHECK(!zwolnienie_do_pmm_dozwolone(m, pa));
    CHECK(pieczetuj(o, m, pa) == Wynik::STAN && rozpocznij_inicjalizacje(m, pa) == Wynik::STAN);
    CHECK(odpieczetuj(o, m, pa) == Wynik::STAN && porzuc_inicjalizacje(m, pa) == Wynik::STAN);
    const uint64_t kw = m.st.kwarantanna;
    CHECK(kwarantanna_po_odmowie_pmm(m, pa) && m.st.kwarantanna == kw);
}
static void t_kod() {
    for (W w : ODMOWY) t_kod_kwarantanna(w);
    using namespace RamkiKodu;
    g_scen = "kod-spoza-strefy-i-inny-stan";
    static Metadane m; m = {};
    CHECK(!kwarantanna_po_odmowie_pmm(m, 0x30000000ULL));           // brak wpisu: brak zmian
    const uint64_t pa = 0x30000000ULL;
    m.indeks_regionu[pa / REGION] = 1; m.pa_regionu[0] = pa; m.liczba_regionow = 1;
    *wpis(m, pa) = bajt(Stan::INICJALIZACJA, 0);
    CHECK(!kwarantanna_po_odmowie_pmm(m, pa) && stan(m, pa) == Stan::INICJALIZACJA && m.st.kwarantanna == 0);
    CHECK(!WlasnoscRamek::tozsamosc_zachowana(WlasnoscRamek::skutek(W::JUZ_WOLNA)));   // anomalia: bez kwarantanny
}

// ------------------------------------------------------------------------------------------------ H. DMA nierozstrzygniete
static void t_dma() {
    for (W w : {W::PMM_NIEGOTOWY, W::ODMOWA_STRAZNIKA, static_cast<W>(42)}) {
        g_scen = "dma-nierozstrzygniete-" + nazwa(w); reset();
        DmaBuffer d{};
        CHECK(dma_allocate(2 * 4096, 64, &d));
        const DmaBuffer kopia = d;
        g_wymus[d.physical_address] = w;
        const uint64_t n0 = dma_bufory_nierozstrzygniete(), z0 = dma_bufory_zatrzymane(), a0 = dma_bufory_anomalne();
        CHECK(dma_release_wynik(&d) == w);
        CHECK(d.physical_address == kopia.physical_address && d.page_count == 2 && d.virtual_address == kopia.virtual_address);
        CHECK(dma_bufory_nierozstrzygniete() == n0 + 1 && dma_bufory_zatrzymane() == z0 && dma_bufory_anomalne() == a0);
        CHECK(g_zajete.size() == 2);
    }
}

// ------------------------------------------------------------------------------------------------ I. hierarchia: nieznane
struct OpsHier {
    std::map<const uint64_t*, WynikZwolnieniaRamki> wymus_tab;
    uint64_t* tabela_z_wpisu(uint64_t e) { return (e & 1) ? reinterpret_cast<uint64_t*>(e & WlasnoscRamek::MASKA_ADRESU) : nullptr; }
    bool wpis_jadra(size_t i) { return i >= 256; }
    bool ramka_kodu(uint64_t) { return false; }
    void zwolnij_odwolanie_kodu(uint64_t) {}
    WynikZwolnieniaRamki zwolnij_ramke(uint64_t pa) { return pmm_zwolnij(pa); }
    WynikZwolnieniaRamki zwolnij_tablice(const uint64_t* t) {
        auto it = wymus_tab.find(t); return it != wymus_tab.end() ? it->second : WynikZwolnieniaRamki::ZWOLNIONA;
    }
};
static void t_hierarchia_nieznane() {
    for (W w : {W::PMM_NIEGOTOWY, W::ODMOWA_STRAZNIKA, static_cast<W>(77)}) {
        g_scen = "hierarchia-nierozstrzygniete-" + nazwa(w); reset();
        alignas(4096) static uint64_t pml4[512], pdp[512], pd[512], pt[512];
        std::memset(pml4, 0, 4096); std::memset(pdp, 0, 4096); std::memset(pd, 0, 4096); std::memset(pt, 0, 4096);
        pml4[0] = reinterpret_cast<uint64_t>(pdp) | 7; pdp[0] = reinterpret_cast<uint64_t>(pd) | 7; pd[0] = reinterpret_cast<uint64_t>(pt) | 7;
        const uint64_t f0 = nowa_ramka(), f1 = nowa_ramka();
        pt[0] = f0 | 7; pt[1] = f1 | 7;
        g_wymus[f1] = w;
        OpsHier o; WlasnoscRamek::BilansHierarchii b{};
        CHECK(!WlasnoscRamek::zniszcz_hierarchie(o, pml4, 4, b));
        CHECK(pt[1] == (f1 | 7) && pt[0] == 0 && b.liscie.nierozstrzygniete == 1 && b.liscie.zwolnione == 1);   // lisc = tozsamosc
        CHECK(pd[0] != 0 && pdp[0] != 0 && pml4[0] != 0);
        OpsHier o2; o2.wymus_tab[pt] = w; g_wymus.clear();
        WlasnoscRamek::BilansHierarchii b2{};
        CHECK(!WlasnoscRamek::zniszcz_hierarchie(o2, pml4, 4, b2) && b2.tablice.nierozstrzygniete == 1 && pd[0] != 0);
        CHECK(g_proby[f0] == 1 && g_podwojne == 0);
    }
}

int main() {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    t_klasyfikacja();
    t_wskaznik_nieznany();
    t_strony();
    t_grafika();
    t_stos();
    t_scheduler();
    t_kod();
    t_dma();
    t_hierarchia_nieznane();
    std::printf("[BOOT-SAFE-R2] asercje ok=%d fail=%d\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
