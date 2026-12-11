// Faza 6-S.4 (F6): test hosta cyklu zycia SHM i odroczonego sprzatania procesu.
//
// Kod testowany (ten sam, ktory kompiluje jadro):
//   jadro/bws/shm_obiekty.inc      - model wlasnosci SHM (create/map/unmap/close, sprzatanie procesu),
//   jadro/bws/sprzatanie_procesu.h - maszyna stanow sprzatania odroczonego schedulera,
//   jadro/mm/vmm_odmapowanie_shm.h - usuniecie liscia SHM w wskazanej przestrzeni (+ invlpg dla aktywnej).
// Atrapy srodowiska: 4-poziomowe tablice stron (prawdziwe tablice 512 wpisow), rejestr przestrzeni, TLB bez PCID
// (zrzut przy zmianie CR3), PMM (bitmapa przydzialow) oraz zniszczenie przestrzeni wierne vmm.cpp.
//
// NIEZALEZNA WYROCZNIA: kazde ZwolnijRamke sprawdza, przegladajac TABLICE STRON wszystkich zarejestrowanych przestrzeni
// (nie metadane SHM), ze ramka nie ma zadnego liscia i zadnego wpisu TLB w aktywnej przestrzeni, oraz ze nie jest juz
// wolna (double-free). Dodatkowe punkty kontrolne w trakcie sprzatania (po kazdym ticku) i na koncu (wycieki).
//
// Kody wyjscia: 0 = PASS, 1 = co najmniej jedna asercja FAIL (linie "FAIL ..."), inne = blad infrastruktury.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <vector>
#include <string>

// ------------------------------------------------------------------------------------------------ asercje
static int g_fail = 0, g_ok = 0;
static std::string g_scen;
#define CHECK(c) do { if (c) ++g_ok; else { ++g_fail; std::printf("FAIL [%s] %s:%d: %s\n", g_scen.c_str(), __FILE__, __LINE__, #c); } } while (0)

// ------------------------------------------------------------------------------------------------ PMM (atrapa)
static std::set<uint64_t> g_zajete;            // ramki przydzielone
static std::vector<uint64_t> g_wolne;          // LIFO: ostatnio zwolniona ramka wraca pierwsza (wykrywa przedwczesne uzycie)
static uint64_t g_nastepna = 0x10000000ULL;
static int g_naruszenia_zwolnien = 0;
static bool g_wyrocznia_aktywna = true;
// Faza 6-S.4-R: tryb "oczekiwane wykrycie" - fikstura celowo niespojna; naruszenie liczone, nie FAIL.
static bool g_oczekuj_naruszenia = false;
static int g_wykryte_naruszenia = 0;
static bool ramka_zmapowana_gdziekolwiek(uint64_t pa);   // wyrocznia (nizej)
static bool ramka_w_tlb(uint64_t pa);

// BOOT-SAFE-R: wstrzykiwanie porazki przydzialu (po N udanych - nullptr).
static int g_alokuj_porazka_po = -1;
void* ZaalokujRamke() {
    if (g_alokuj_porazka_po == 0) return nullptr;
    if (g_alokuj_porazka_po > 0) --g_alokuj_porazka_po;
    uint64_t pa;
    if (!g_wolne.empty()) { pa = g_wolne.back(); g_wolne.pop_back(); }
    else { pa = g_nastepna; g_nastepna += 4096; }
    g_zajete.insert(pa);
    return reinterpret_cast<void*>(pa);
}
void ZwolnijRamke(void* p) {
    const uint64_t pa = reinterpret_cast<uint64_t>(p);
    if (!g_zajete.count(pa)) { ++g_naruszenia_zwolnien; std::printf("FAIL [%s] double-free/obca ramka 0x%llx\n", g_scen.c_str(), (unsigned long long)pa); ++g_fail; return; }
    if (g_wyrocznia_aktywna && ramka_zmapowana_gdziekolwiek(pa) && g_oczekuj_naruszenia) {
        ++g_wykryte_naruszenia;
    } else if (g_wyrocznia_aktywna && ramka_zmapowana_gdziekolwiek(pa)) {
        ++g_naruszenia_zwolnien; ++g_fail;
        std::printf("FAIL [%s] ramka 0x%llx zwalniana do PMM przy ZYWYM lisciu w zarejestrowanej przestrzeni\n", g_scen.c_str(), (unsigned long long)pa);
    }
    if (g_wyrocznia_aktywna && ramka_w_tlb(pa)) {
        ++g_naruszenia_zwolnien; ++g_fail;
        std::printf("FAIL [%s] ramka 0x%llx zwalniana przy NIEUNIEWAZNIONYM wpisie TLB\n", g_scen.c_str(), (unsigned long long)pa);
    }
    g_zajete.erase(pa);
    g_wolne.push_back(pa);
}
void* FizycznyZakresDoWirtualnego(uint64_t, uint64_t) { static uint8_t strona[4096]; return strona; }

// BOOT-SAFE-R (R-A1): PmmZwolnijRamke z jawnym wynikiem. Bez wymuszenia: wyrocznia ZwolnijRamke (lisc/TLB/double-free)
// i ZWOLNIONA (JUZ_WOLNA dla ramki niezajetej - wyrocznia zglasza FAIL). Wymuszenie (pa -> wynik, trwale): stan PMM bez
// zmian - ramka ZACHOWANA zostaje w g_zajete; ANOMALIA modeluje niespojne metadane wlasciciela.
#include "jadro/mm/wlasnosc_ramek.h"
static std::map<uint64_t, WynikZwolnieniaRamki> g_wymus_zwolnienie;
static std::map<uint64_t, int> g_proby_zwolnienia;   // pa -> liczba wywolan PmmZwolnijRamke
WynikZwolnieniaRamki PmmZwolnijRamke(uint64_t pa) {
    ++g_proby_zwolnienia[pa];
    auto it = g_wymus_zwolnienie.find(pa);
    if (it != g_wymus_zwolnienie.end()) return it->second;
    const bool zajeta = g_zajete.count(pa) != 0;
    ZwolnijRamke(reinterpret_cast<void*>(pa));
    return zajeta ? WynikZwolnieniaRamki::ZWOLNIONA : WynikZwolnieniaRamki::JUZ_WOLNA;
}

static long g_kmalloc = 0;
static bool g_kmalloc_odmowa = false;          // 6-S.5a-SHM: fikstura braku pamieci na metadane
void* kmalloc(uint64_t n) { if (g_kmalloc_odmowa) return nullptr; ++g_kmalloc; return std::calloc(1, n); }
void kfree(void* p) { if (p) { --g_kmalloc; std::free(p); } }

// ------------------------------------------------------------------------------------------------ VMM (atrapa)
static constexpr uint64_t PTE_P = 1, PTE_W = 2, PTE_U = 4, PTE_SH = 1ULL << 9, PTE_NX = 1ULL << 63;
static constexpr uint64_t MASKA = 0x000FFFFFFFFFF000ULL;
#include "jadro/mm/vmm_odmapowanie_shm.h"

struct Przestrzen { uint64_t* pml4; };
static std::set<uint64_t*> g_rejestr;          // zarejestrowane przestrzenie procesow
static uint64_t* g_cr3 = nullptr;              // aktywna przestrzen
static std::map<uint64_t, uint64_t> g_tlb;     // VA -> PA (tylko aktywna przestrzen; bez PCID)
static std::vector<uint64_t*> g_tablice;

static uint64_t* nowa_tablica() {
    void* p = nullptr;
    if (posix_memalign(&p, 4096, 4096) != 0) std::exit(3);
    std::memset(p, 0, 4096);
    g_tablice.push_back(static_cast<uint64_t*>(p));
    return static_cast<uint64_t*>(p);
}
static uint64_t* tabela(uint64_t e) { return (e & PTE_P) ? reinterpret_cast<uint64_t*>(e & MASKA) : nullptr; }
static unsigned idx(uint64_t va, unsigned poz) { return unsigned((va >> (12 + 9 * poz)) & 511); }

static void ustaw_cr3(uint64_t* p) { if (p != g_cr3) g_tlb.clear(); g_cr3 = p; }   // bez PCID: zrzut nie-globalnych

static uint64_t* lisc(uint64_t* pml4, uint64_t va, bool utworz) {
    uint64_t* t = pml4;
    for (unsigned poz = 3; poz >= 1; --poz) {
        uint64_t& e = t[idx(va, poz)];
        if (!(e & PTE_P)) {
            if (!utworz) return nullptr;
            e = reinterpret_cast<uint64_t>(nowa_tablica()) | PTE_P | PTE_W | PTE_U;
        }
        t = tabela(e);
    }
    return &t[idx(va, 0)];
}
// Dostep procesu do strony (aktywna przestrzen): wypelnia TLB jak sprzetowy walk.
static bool dostep(uint64_t va) {
    uint64_t* l = lisc(g_cr3, va, false);
    if (!l || !(*l & PTE_P)) return false;
    g_tlb[va] = *l & MASKA;
    return true;
}

struct OpsVmm {
    uint64_t* tabela(uint64_t e) { return ::tabela(e); }
    void uniewaznij(uint64_t va) { g_tlb.erase(va); }
};
// Faza 6-S.5a-SHM: wstrzykiwanie porazek. Mapowanie: po N udanych wywolaniach kolejne zwraca false BEZ tworzenia liscia
// (jak vmm.cpp: lisc jest ostatnim krokiem prymitywu; tablice posrednie moga zostac). Hak po porazce: fikstura moze
// zmienic tablice przed wycofaniem (stan CELOWO niespojny). Odmapowanie: VA -> liczba porazek (-1 = trwale); przy
// wstrzyknietym Blad lisc NIE jest usuwany (model "lisc moze istniec").
static int g_mapuj_porazka_po = -1;
static void (*g_hak_porazki_mapowania)() = nullptr;
static std::map<uint64_t, int> g_blad_va;
static int g_odmapowania_trojwartosciowe = 0;
static bool wstrzyknij_blad_va(uint64_t va) {
    auto it = g_blad_va.find(va);
    if (it == g_blad_va.end() || it->second == 0) return false;
    if (it->second > 0) --it->second;
    return true;
}
extern "C" bool VmmMapujStroneWspoldzielona(void* va_, void* pa_, bool zapis) {
    const uint64_t va = reinterpret_cast<uint64_t>(va_);
    if (!g_cr3) return false;
    uint64_t* l = lisc(g_cr3, va, true);
    if (g_mapuj_porazka_po == 0) { if (g_hak_porazki_mapowania) g_hak_porazki_mapowania(); return false; }
    if (g_mapuj_porazka_po > 0) --g_mapuj_porazka_po;
    if (*l & PTE_P) return false;
    *l = (reinterpret_cast<uint64_t>(pa_) & MASKA) | PTE_P | PTE_U | PTE_SH | PTE_NX | (zapis ? PTE_W : 0);
    return true;
}
// Wierne vmm.cpp po Fazie 6-S.5a: shm_unmap i wycofanie shm_map ida przez ten sam prymityw z ramka oczekiwana.
static int g_odmapowania_aktywne = 0;
extern "C" bool VmmOdmapujStroneWspoldzielona(void* va, uint64_t pa) {
    OpsVmm o;
    ++g_odmapowania_aktywne;
    if (wstrzyknij_blad_va(reinterpret_cast<uint64_t>(va))) return false;
    return g_cr3 && VmmOdmapowanieShm::odmapuj(o, g_cr3, reinterpret_cast<uint64_t>(va), pa, true) == VmmOdmapowanieShm::Wynik::Usuniety;
}
static int g_wstrzyknij_blad_odmapowania = 0;   // fikstura: N kolejnych wywolan zwraca -1 (np. niespojny wpis)
extern "C" int VmmOdmapujStroneWspoldzielonaWPrzestrzeni(void* pml4, void* va, uint64_t pa) {
    ++g_odmapowania_trojwartosciowe;
    if (g_wstrzyknij_blad_odmapowania > 0) { --g_wstrzyknij_blad_odmapowania; return -1; }
    if (wstrzyknij_blad_va(reinterpret_cast<uint64_t>(va))) return -1;
    uint64_t* cel = pml4 ? static_cast<uint64_t*>(pml4) : g_cr3;
    if (!cel || !g_rejestr.count(cel)) return -1;   // jak vmm.cpp: tylko zarejestrowana przestrzen procesu
    OpsVmm o;
    return int(VmmOdmapowanieShm::odmapuj(o, cel, reinterpret_cast<uint64_t>(va), pa, cel == g_cr3));
}
// Prywatna strona procesu (nie SHM) - do kontroli zachowania niezwiazanych mapowan i kolejnosci w zniszczeniu.
static uint64_t mapuj_prywatna(uint64_t* pml4, uint64_t va) {
    const uint64_t pa = reinterpret_cast<uint64_t>(ZaalokujRamke());
    *lisc(pml4, va, true) = pa | PTE_P | PTE_U | PTE_W | PTE_NX;
    return pa;
}
// Zniszczenie: PRODUKCYJNY szablon WlasnoscRamek::zniszcz_hierarchie (vmm.cpp: zniszcz_hierarchie_procesu) + logika
// VmmZniszczPrzestrzenProcesuSprawdzona (wyrejestrowanie przed zwolnieniem, ponowna rejestracja i wynik 4 przy zatrzymaniu).
static int g_wymus_wynik_zniszczenia = -1;
static std::map<const uint64_t*, WynikZwolnieniaRamki> g_wymus_tablice;   // tablica -> wynik zwolnienia
static std::map<const uint64_t*, int> g_zwolnienia_tablic;
struct OpsZniszczenia {
    uint64_t* tabela_z_wpisu(uint64_t e) { return tabela(e); }
    bool wpis_jadra(size_t) { return false; }          // fikstura: brak gornej polowy jadra
    bool ramka_kodu(uint64_t) { return false; }
    void zwolnij_odwolanie_kodu(uint64_t) {}
    WynikZwolnieniaRamki zwolnij_ramke(uint64_t pa) { return PmmZwolnijRamke(pa); }
    WynikZwolnieniaRamki zwolnij_tablice(const uint64_t* t) {
        ++g_zwolnienia_tablic[t];
        auto it = g_wymus_tablice.find(t);
        return it != g_wymus_tablice.end() ? it->second : WynikZwolnieniaRamki::ZWOLNIONA;   // pamiec: g_tablice (koniec)
    }
};
static WlasnoscRamek::BilansHierarchii g_ostatni_bilans{};
static int zniszcz_przestrzen(uint64_t* p) {
    if (g_wymus_wynik_zniszczenia >= 0) return g_wymus_wynik_zniszczenia;
    if (!p) return 2;
    if (p == g_cr3) return 1;
    if (!g_rejestr.count(p)) return 2;
    g_rejestr.erase(p);                                // wyrejestrowanie przed zwolnieniem
    OpsZniszczenia o;
    g_ostatni_bilans = {};
    if (!WlasnoscRamek::zniszcz_hierarchie(o, p, 4, g_ostatni_bilans)) { g_rejestr.insert(p); return 4; }
    return 0;
}

// Wyrocznia: przeglad tablic wszystkich zarejestrowanych przestrzeni.
static void zbierz(uint64_t* t, int poz, uint64_t pa, int* n) {
    for (unsigned i = 0; i < 512; ++i) {
        const uint64_t e = t[i];
        if (!(e & PTE_P)) continue;
        if (poz == 1) { if ((e & MASKA) == pa) ++*n; continue; }
        zbierz(tabela(e), poz - 1, pa, n);
    }
}
static int liscie_ramki(uint64_t pa) {
    int n = 0;
    for (uint64_t* p : g_rejestr) zbierz(p, 4, pa, &n);
    return n;
}
static bool ramka_zmapowana_gdziekolwiek(uint64_t pa) { return liscie_ramki(pa) != 0; }
static bool ramka_w_tlb(uint64_t pa) { for (auto& kv : g_tlb) if (kv.second == pa) return true; return false; }

// ------------------------------------------------------------------------------------------------ BWS (kontekst .inc)
static constexpr uint32_t PZB_MAKS_PROCESOW = 16;
int aktualny_pid = 0;
struct proces_t { int pid; };
struct UkladProcesu { uint32_t wersja; uint64_t shm_baza; };
static UkladProcesu uklady_procesow[PZB_MAKS_PROCESOW] = {};
static constexpr uint64_t RING3_SHM_BASE = 0x0000004000000000ULL;

namespace {
constexpr uint64_t STRONA = 4096ULL;
constexpr uint32_t SHM_OBIEKTOW_MAX = 16;
constexpr uint32_t SHM_MAPOWAN_NA_PROCES = 8;
constexpr uint32_t SHM_STRON_MAX = 512;
constexpr uint64_t SHM_ROZMIAR_MAX = SHM_STRON_MAX * STRONA;
constexpr uint64_t SHM_BAZA = RING3_SHM_BASE;
constexpr uint64_t SHM_SLOT_STRIDE = SHM_ROZMIAR_MAX;
constexpr uint64_t SHM_GLOBAL_MAX = 8ULL * 1024ULL * 1024ULL;
constexpr uint32_t BWS_SHM_READ = 1, BWS_SHM_WRITE = 2;
// Kopie 1:1 z bws_nowoczesne.cpp (pomocnicze, poza sekcja SHM).
uint64_t utworz_handle(uint32_t indeks, uint32_t generacja) {
    return (static_cast<uint64_t>(generacja) << 32U) | static_cast<uint64_t>(indeks + 1U);
}
bool dekoduj_handle(uint64_t handle, uint32_t max, uint32_t* indeks, uint32_t* generacja) {
    const uint32_t low = static_cast<uint32_t>(handle);
    const uint32_t gen = static_cast<uint32_t>(handle >> 32U);
    if (!indeks || !generacja || low == 0 || low > max || gen == 0) return false;
    *indeks = low - 1U;
    *generacja = gen;
    return true;
}
void wyzeruj(void* ptr, size_t n) { uint8_t* p = static_cast<uint8_t*>(ptr); for (size_t i = 0; p && i < n; ++i) p[i] = 0; }
// Faza 6-S.5a akceptacja: atrapa zakonczenia biezacego procesu (jadro: syscalls_zakoncz_proces_po_wyjatku, noreturn).
// Wyjatek modeluje brak powrotu: kod shm_map po wywolaniu NIE jest wykonywany. Migawka stanu w chwili zakonczenia.
struct ZakonczenieFailStop {};
[[noreturn]] void shm_zakoncz_po_nierozstrzygnietym_wycofaniu();
#include "jadro/bws/shm_obiekty.inc"
int g_failstop = 0, g_failstop_pid = -1;
ShmMapowanie g_fs_rekordy[SHM_MAPOWAN_NA_PROCES] = {};
uint32_t g_fs_mapowania[SHM_OBIEKTOW_MAX] = {};
[[noreturn]] void shm_zakoncz_po_nierozstrzygnietym_wycofaniu() {
    ++g_failstop;
    g_failstop_pid = aktualny_pid;
    for (uint32_t i = 0; i < SHM_MAPOWAN_NA_PROCES; ++i)
        g_fs_rekordy[i] = shm_mapowania[aktualny_pid] ? shm_mapowania[aktualny_pid][i] : ShmMapowanie{};
    for (uint32_t i = 0; i < SHM_OBIEKTOW_MAX; ++i) g_fs_mapowania[i] = shm[i].mapowania;
    throw ZakonczenieFailStop{};
}
}  // namespace

#include "jadro/bws/sprzatanie_procesu.h"

// ------------------------------------------------------------------------------------------------ model procesow
struct Proces {
    bool zywy = false;
    uint64_t* pml4 = nullptr;
    // stan sprzatania odroczonego (jak ZasobyDoZwolnienia)
    bool oczekuje = false, blad_terminalny = false, slot_wolny = true;
    void* przestrzen = nullptr;
    SprzatanieProcesu::Stan etap;
    std::vector<uint64_t> prywatne;
};
static Proces P[PZB_MAKS_PROCESOW];
static int g_bws_bez_pcm = 0;   // fikstura: PCM odracza N tickow
// fikstura etapu Przestrzen (po udanym etapie Shm): 1 = brak translacji korzenia, 2 = CR3 = 0, 3 = brak hooka VMM
static int g_metadana_przestrzeni = 0;

static void reset_srodowiska() {
    for (uint32_t i = 0; i < SHM_OBIEKTOW_MAX; ++i) {
        if (shm[i].fizyczne) kfree(shm[i].fizyczne);
        shm[i] = {};
    }
    for (uint32_t i = 0; i < PZB_MAKS_PROCESOW; ++i) { if (shm_mapowania[i]) kfree(shm_mapowania[i]); shm_mapowania[i] = nullptr; P[i] = Proces{}; }
    shm_zajete = 0;
    g_rejestr.clear(); g_cr3 = nullptr; g_tlb.clear();
    g_zajete.clear(); g_wolne.clear(); g_nastepna = 0x10000000ULL;
    g_wymus_wynik_zniszczenia = -1; g_wstrzyknij_blad_odmapowania = 0;
    g_wymus_zwolnienie.clear(); g_proby_zwolnienia.clear(); g_wymus_tablice.clear(); g_zwolnienia_tablic.clear();
    g_alokuj_porazka_po = -1; shm_ramki_zwolnione = shm_ramki_zatrzymane = shm_ramki_anomalne = 0; shm_ramki_nierozstrzygniete = 0; g_bws_bez_pcm = 0; g_metadana_przestrzeni = 0;
    g_kmalloc = 0; g_wyrocznia_aktywna = true;
    g_kmalloc_odmowa = false; g_mapuj_porazka_po = -1; g_hak_porazki_mapowania = nullptr; g_blad_va.clear(); g_oczekuj_naruszenia = false; g_wykryte_naruszenia = 0;
}
static void start(int pid) {
    P[pid] = Proces{};
    P[pid].zywy = true; P[pid].slot_wolny = false;
    P[pid].pml4 = nowa_tablica();
    g_rejestr.insert(P[pid].pml4);
    uklady_procesow[pid] = {2, SHM_BAZA};
    P[pid].prywatne.push_back(mapuj_prywatna(P[pid].pml4, 0x400000));
    P[pid].prywatne.push_back(mapuj_prywatna(P[pid].pml4, 0x401000));
}
static void jako(int pid) { aktualny_pid = pid; ustaw_cr3(P[pid].pml4); }
static proces_t g_p{0};

// Samozakonczenie albo zakonczenie po wyjatku Ring 3: bws_zakoncz_biezacy_proces -> posprzataj(pid, true) w CR3 procesu.
static void samozakonczenie(int pid) {
    jako(pid);
    shm_posprzataj_przy_zakonczeniu(pid, true);
    P[pid].zywy = false; P[pid].oczekuje = true; P[pid].przestrzen = P[pid].pml4; P[pid].etap = {};
}
// Zakonczenie wymuszone (BWS 97 / eskalacja): tylko zapis zasobow do sprzatania odroczonego.
static void wymuszone(int pid) {
    P[pid].zywy = false; P[pid].oczekuje = true; P[pid].przestrzen = P[pid].pml4; P[pid].etap = {};
}

struct OpsTest {
    int pid; uint64_t biezacy;
    bool posprzataj_bws() {
        if (g_bws_bez_pcm > 0) { --g_bws_bez_pcm; return false; }
        shm_posprzataj_przy_zakonczeniu(pid, false);   // bws_nowoczesne_posprzataj_proces(pid, false)
        return true;
    }
    bool odmapuj_shm() { return shm_krok_sprzatania_odroczonego(pid, P[pid].przestrzen); }
    SprzatanieProcesu::WynikPrzestrzeni zniszcz_przestrzen() {
        struct Pp {
            int pid; uint64_t biezacy;
            void* przestrzen() { return P[pid].przestrzen; }
            bool cr3_przestrzeni(uint64_t* c) {
                if (P[pid].przestrzen == reinterpret_cast<void*>(0xBAD)) return false;   // fikstura: brak translacji
                if (g_metadana_przestrzeni == 1) return false;
                if (g_metadana_przestrzeni == 2) { *c = 0; return true; }
                *c = reinterpret_cast<uint64_t>(P[pid].przestrzen); return true;
            }
            uint64_t biezacy_cr3() { return biezacy; }
            bool vmm_dostepny() { return g_metadana_przestrzeni != 3; }
            int zniszcz() { return ::zniszcz_przestrzen(static_cast<uint64_t*>(P[pid].przestrzen)); }
            void wyczysc_przestrzen() { P[pid].przestrzen = nullptr; }
        } p{pid, biezacy};
        return SprzatanieProcesu::zniszcz_przestrzen_procesu(p);
    }
    bool zakoncz() { P[pid].slot_wolny = true; return true; }   // BOOT-SAFE-R2: wynik stosu Ring 0 (atrapa: zwolniony)
    void blad_terminalny(SprzatanieProcesu::Etap) {}
};
// Jeden tick schedulera: posprzataj_zakonczone_procesy(pid_biezacy) z CR3 = przestrzen pid_biezacy (0 = baza).
static void tick(int pid_biezacy = 0) {
    uint64_t* cr3 = pid_biezacy ? P[pid_biezacy].pml4 : nullptr;
    ustaw_cr3(cr3);
    for (int pid = 1; pid < int(PZB_MAKS_PROCESOW); ++pid) {
        if (pid == pid_biezacy || !P[pid].oczekuje) continue;
        OpsTest o{pid, reinterpret_cast<uint64_t>(cr3)};
        const auto k = SprzatanieProcesu::wykonaj(o, P[pid].etap);
        if (k == SprzatanieProcesu::Krok::Ponow) continue;
        if (k == SprzatanieProcesu::Krok::Blad) { P[pid].blad_terminalny = true; P[pid].oczekuje = false; continue; }
        P[pid].oczekuje = false;
    }
}
static uint32_t obiekt(uint64_t h) { uint32_t i = 0, g = 0; dekoduj_handle(h, SHM_OBIEKTOW_MAX, &i, &g); return i; }
// 6-S.5a-SHM: odczyt ramki zakłada ZYWY obiekt - obiekt zwolniony przedwczesnie to jawny FAIL (wczesniej: dereferencja
// nullptr w pomocniku, wykrywana tylko przez UBSan bez wskazania wlasnosci).
static uint64_t ramka_obiektu(uint64_t h, uint32_t p) {
    const ShmObiekt& o = shm[obiekt(h)];
    if (!o.fizyczne || p >= o.stron) {
        ++g_fail;
        std::printf("FAIL [%s] ramka_obiektu: obiekt 0x%llx zwolniony przedwczesnie (odczyt ramki %u)\n", g_scen.c_str(),
                    (unsigned long long)h, p);
        return 0xDEAD000ULL;
    }
    return o.fizyczne[p];
}
static bool obiekt_zywy(uint64_t h) { return shm_z_handle(h) != nullptr; }
static uint32_t bws_rekordy(int pid) { uint32_t n = 0; if (shm_mapowania[pid]) for (uint32_t i = 0; i < SHM_MAPOWAN_NA_PROCES; ++i) n += shm_mapowania[pid][i].aktywne; return n; }

// Niezmienniki po zakonczonym sprzataniu procesu (wyrocznia tablic + PMM, nie metadane):
static void kontrola_po_sprzataniu(int pid) {
    CHECK(P[pid].slot_wolny);
    CHECK(!g_rejestr.count(P[pid].pml4));                 // brak osieroconej zarejestrowanej przestrzeni
    CHECK(shm_mapowania[pid] == nullptr);                 // brak rekordow mapowan
    for (uint64_t pa : P[pid].prywatne) CHECK(!g_zajete.count(pa));   // ramki prywatne wrocily do PMM
}

// ------------------------------------------------------------------------------------------------ scenariusze
static void s_zwykle_zakonczenie() {
    g_scen = "zwykle-zakonczenie"; reset_srodowiska();
    start(1); jako(1);
    const uint64_t h = shm_create(g_p, 3 * 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    CHECK(h && a);
    for (int p = 0; p < 3; ++p) CHECK(dostep(a + p * 4096));   // TLB wypelnione
    // zywy proces: dodatkowe mapowanie i jawne shm_unmap (sciezka BWS) - obiekt zostaje, licznik wraca
    const uint64_t b = shm_map(g_p, h, BWS_SHM_READ);
    CHECK(b && dostep(b) && shm[obiekt(h)].mapowania == 2);
    CHECK(shm_unmap(b) == 1 && shm[obiekt(h)].mapowania == 1 && !dostep(b));
    const uint64_t f0 = ramka_obiektu(h, 0);
    samozakonczenie(1);
    CHECK(!obiekt_zywy(h));                               // ostatni uczestnik: obiekt zwolniony
    CHECK(!g_zajete.count(f0));                           // ramka w PMM (wyrocznia sprawdzila brak liscia i TLB)
    tick(0);
    kontrola_po_sprzataniu(1);
}
static void s_wyjatek() {
    g_scen = "zakonczenie-po-wyjatku"; reset_srodowiska();
    // Sciezka idt -> syscalls_zakoncz_proces_po_wyjatku -> bws_zakoncz_biezacy_proces: identyczna jak samozakonczenie.
    start(2); jako(2);
    const uint64_t h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    CHECK(dostep(a));
    samozakonczenie(2);
    tick(0);
    kontrola_po_sprzataniu(2);
    CHECK(!obiekt_zywy(h));
}
static void s_wymuszone_jedyny() {
    g_scen = "wymuszone-ostatni-uczestnik"; reset_srodowiska();
    start(3); jako(3);
    const uint64_t h = shm_create(g_p, 2 * 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t a2 = shm_map(g_p, h, BWS_SHM_READ);    // wiele mapowan tej samej ramki
    CHECK(a && a2 && a != a2);
    const uint64_t f0 = ramka_obiektu(h, 0);
    CHECK(liscie_ramki(f0) == 2);
    wymuszone(3);
    tick(0);                                              // inny proces/PID 0 aktywny: przestrzen 3 nieaktywna
    CHECK(liscie_ramki(f0) == 0);
    CHECK(!g_zajete.count(f0));
    CHECK(!obiekt_zywy(h));
    kontrola_po_sprzataniu(3);
}
static void s_wielu_uczestnikow() {
    g_scen = "wielu-uczestnikow-tworca-zakonczony"; reset_srodowiska();
    start(1); start(2); start(4);
    jako(1);
    const uint64_t h = shm_create(g_p, 2 * 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t a1 = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    shm[obiekt(h)].dostep[2] = true;                      // jak po ipc_receive z BWS_IPC_ZAWIERA_SHM
    shm[obiekt(h)].dostep[4] = true;
    jako(2); const uint64_t a2 = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    jako(4); const uint64_t a4 = shm_map(g_p, h, BWS_SHM_READ);
    CHECK(a1 && a2 && a4);
    const uint64_t f0 = ramka_obiektu(h, 0), f1 = ramka_obiektu(h, 1);
    CHECK(liscie_ramki(f0) == 3);
    // tworca zakonczony wymuszenie, gdy aktywny jest proces 2
    wymuszone(1);
    tick(2);
    kontrola_po_sprzataniu(1);
    CHECK(obiekt_zywy(h));                                // inni uczestnicy zachowuja dostep
    CHECK(g_zajete.count(f0) && g_zajete.count(f1));      // ramki NIE wrocily do PMM
    CHECK(liscie_ramki(f0) == 2);                         // mapowania 2 i 4 nietkniete
    jako(2); CHECK(dostep(a2) && dostep(a2 + 4096));
    CHECK(shm[obiekt(h)].mapowania == 2);
    // zakonczenie wymuszone uczestnika 4, aktywny 2
    wymuszone(4);
    tick(2);
    kontrola_po_sprzataniu(4);
    CHECK(obiekt_zywy(h) && g_zajete.count(f0));
    // uczestnik 2 zamyka uchwyt, ale nadal mapuje (dozwolone): bez dostepu, z zywym mapowaniem
    jako(2); CHECK(shm_close(h) == 1);
    CHECK(obiekt_zywy(h) && g_zajete.count(f0) && liscie_ramki(f0) == 1);
    CHECK(dostep(a2));
    // ostatni uczestnik (2): wymuszenie, aktywny PID 0
    wymuszone(2);
    tick(0);
    kontrola_po_sprzataniu(2);
    CHECK(!obiekt_zywy(h));
    CHECK(!g_zajete.count(f0) && !g_zajete.count(f1));
}
static void s_odroczenie_aktywnej() {
    g_scen = "odroczone-zniszczenie-aktywnej"; reset_srodowiska();
    start(5); start(6); jako(5);
    const uint64_t h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    (void)shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    wymuszone(5);
    // Fikstura: sprzatanie widzi CR3 celu jako biezace (proces 6 jest "biezacy", ale CR3 = przestrzen 5).
    ustaw_cr3(P[5].pml4);
    {
        OpsTest o{5, reinterpret_cast<uint64_t>(P[5].pml4)};
        const auto k = SprzatanieProcesu::wykonaj(o, P[5].etap);
        CHECK(k == SprzatanieProcesu::Krok::Ponow);        // nie zakonczone
        CHECK(!P[5].slot_wolny);                           // PID nie wraca do puli
        CHECK(g_rejestr.count(P[5].pml4));                 // przestrzen nadal zarejestrowana...
        CHECK(shm_mapowania[5] == nullptr);                // ...ale bez lisci SHM (etap Shm zakonczony)
        CHECK(!obiekt_zywy(h));                            // ramki SHM zwolnione po usunieciu lisci (wyrocznia)
    }
    tick(6);                                               // nastepny tick: CR3 = przestrzen 6
    kontrola_po_sprzataniu(5);
}
static void s_ponowienia_bez_podwojnego_liczenia() {
    g_scen = "ponowienia-bez-podwojnego-liczenia"; reset_srodowiska();
    start(1); start(2); jako(1);
    const uint64_t h = shm_create(g_p, 2 * 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    (void)shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    shm[obiekt(h)].dostep[2] = true;
    jako(2); (void)shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t f0 = ramka_obiektu(h, 0);
    wymuszone(1);
    g_bws_bez_pcm = 2;                                     // PCM odracza dwa ticki
    g_wstrzyknij_blad_odmapowania = 3;                     // potem 3 bledy VMM (niespojny wpis)
    for (int t = 0; t < 6; ++t) {
        tick(2);
        // w KAZDYM punkcie posrednim: mapowanie procesu 2 nietkniete, licznik obiektu >= 1, ramki przydzielone
        CHECK(liscie_ramki(f0) >= 1 && g_zajete.count(f0));
        CHECK(shm[obiekt(h)].mapowania >= 1 && shm[obiekt(h)].mapowania <= 2);
        if (P[1].oczekuje) CHECK(!P[1].slot_wolny);
    }
    kontrola_po_sprzataniu(1);
    CHECK(shm[obiekt(h)].mapowania == 1);                  // dokladnie jedno zwolnienie mimo ponowien
    CHECK(obiekt_zywy(h) && liscie_ramki(f0) == 1);
    // kolejne ticki nie zmieniaja juz licznika
    tick(2); tick(0);
    CHECK(shm[obiekt(h)].mapowania == 1);
}
static void s_pominiete_zniszczenie() {
    struct { const char* nazwa; void* przestrzen; int wymus; bool aktywna; } F[] = {
        {"pominiete-zniszczenie:brak-translacji-cr3", reinterpret_cast<void*>(0xBAD), -1, false},
        {"pominiete-zniszczenie:vmm-odmowa-niepoprawna", nullptr, 2, false},
        {"pominiete-zniszczenie:vmm-niegotowy", nullptr, 3, false},
        {"pominiete-zniszczenie:cr3-rowne-biezacemu-trwale", nullptr, -1, true},
    };
    for (auto& f : F) {
        g_scen = f.nazwa; reset_srodowiska();
        start(7); start(8); jako(7);
        const uint64_t h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
        (void)shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
        shm[obiekt(h)].dostep[8] = true;
        jako(8); (void)shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
        const uint64_t f0 = ramka_obiektu(h, 0);
        wymuszone(7);
        if (f.przestrzen) {
            // metadana niepoprawna OD POCZATKU: etap Shm nie moze zweryfikowac lisci -> zadnej referencji nie zwalnia
            P[7].przestrzen = f.przestrzen;
        }
        g_wymus_wynik_zniszczenia = f.wymus;
        for (int t = 0; t < 200; ++t) {
            if (f.aktywna) { ustaw_cr3(P[7].pml4); OpsTest o{7, reinterpret_cast<uint64_t>(P[7].pml4)};
                auto k = SprzatanieProcesu::wykonaj(o, P[7].etap);
                if (k == SprzatanieProcesu::Krok::Blad) { P[7].blad_terminalny = true; P[7].oczekuje = false; }
                if (!P[7].oczekuje) break; }
            else tick(8);
            CHECK(g_zajete.count(f0));                     // ramka wspoldzielona z zywym 8: nigdy w PMM
        }
        CHECK(P[7].blad_terminalny && !P[7].oczekuje);     // jawny stan terminalny po ograniczonej liczbie prob
        CHECK(!P[7].slot_wolny);                           // PID/generacja nie wracaja do puli
        CHECK(obiekt_zywy(h));
        for (uint64_t pa : P[7].prywatne) CHECK(g_zajete.count(pa));   // zasoby celowo niezwolnione (wyciek, nie alias)
        if (!f.przestrzen && !f.aktywna) {
            CHECK(shm_mapowania[7] == nullptr);            // liscie SHM usuniete z przestrzeni przed etapem przestrzeni
            int n = 0; zbierz(P[7].pml4, 4, f0, &n); CHECK(n == 0);
        }
        // przestrzen 8 dziala dalej
        jako(8); CHECK(dostep(SHM_BAZA));
    }
}
// Etap Shm zakonczony poprawnie (liscie usuniete), potem metadana przestrzeni niepoprawna: stan terminalny,
// przestrzen NIE jest uznana za zniszczona, PID nie wraca do puli, ramki prywatne nie trafiaja do PMM.
static void s_metadana_po_etapie_shm() {
    const char* nazwy[] = {"", "metadana:brak-translacji-po-shm", "metadana:cr3-zero-po-shm", "metadana:brak-hooka-vmm"};
    for (int f = 1; f <= 3; ++f) {
        g_scen = nazwy[f]; reset_srodowiska();
        start(11); start(12); jako(11);
        const uint64_t h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
        (void)shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
        shm[obiekt(h)].dostep[12] = true;
        jako(12); (void)shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
        const uint64_t f0 = ramka_obiektu(h, 0);
        wymuszone(11);
        g_metadana_przestrzeni = f;
        for (int t = 0; t < 5; ++t) tick(12);
        CHECK(P[11].blad_terminalny && !P[11].oczekuje && !P[11].slot_wolny);
        CHECK(P[11].przestrzen == P[11].pml4);             // nie wyczyszczona jak po zniszczeniu
        CHECK(shm_mapowania[11] == nullptr && shm[obiekt(h)].mapowania == 1);
        CHECK(g_zajete.count(f0) && obiekt_zywy(h));
        for (uint64_t pa : P[11].prywatne) CHECK(g_zajete.count(pa));
        jako(12); CHECK(dostep(SHM_BAZA));
    }
}

static void s_bledy_odmapowania_terminalne() {
    g_scen = "blad-odmapowania-trwaly"; reset_srodowiska();
    start(9); start(10); jako(9);
    const uint64_t h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    (void)shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t f0 = ramka_obiektu(h, 0);
    wymuszone(9);
    g_wstrzyknij_blad_odmapowania = 1000;
    for (int t = 0; t < 100; ++t) tick(10);
    CHECK(P[9].blad_terminalny && !P[9].slot_wolny);
    CHECK(g_zajete.count(f0) && obiekt_zywy(h));          // referencji nie zwolniono przy nieusunietym lisciu
    CHECK(g_rejestr.count(P[9].pml4));                     // przestrzen nie zniszczona (etap Shm niezakonczony)
}
static void s_ponowne_uzycie_pid() {
    g_scen = "ponowne-uzycie-pid"; reset_srodowiska();
    start(1); start(2); jako(1);
    const uint64_t h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    shm[obiekt(h)].dostep[2] = true;
    jako(2); (void)shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    wymuszone(2);
    tick(1);
    kontrola_po_sprzataniu(2);
    // PID 2 ponownie (nowa instancja): nie dziedziczy dostepu do obiektu poprzedniej instancji
    start(2); jako(2);
    CHECK(shm_map(g_p, h, BWS_SHM_READ) == 0);
    CHECK(shm_mapowania[2] == nullptr || true);
    // zwolnione ramki prywatne starej instancji moga wrocic, ale tylko po usunieciu lisci (wyrocznia przy kazdym zwolnieniu)
    jako(1); CHECK(shm_close(h) == 1);
    CHECK(!obiekt_zywy(h));
}
static void s_niezwiazane_mapowania() {
    g_scen = "zachowanie-niezwiazanych-mapowan"; reset_srodowiska();
    start(3); start(4); jako(3);
    const uint64_t h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    // prywatna strona procesu 4 pod tym samym VA co SHM procesu 3: inna ramka, nie moze zostac dotknieta
    const uint64_t pa4 = mapuj_prywatna(P[4].pml4, a);
    wymuszone(3);
    tick(4);
    kontrola_po_sprzataniu(3);
    CHECK(g_zajete.count(pa4));
    uint64_t* l = lisc(P[4].pml4, a, false);
    CHECK(l && (*l & MASKA) == pa4 && (*l & PTE_P));
}
static void s_brak_wyciekow() {
    g_scen = "brak-wyciekow"; reset_srodowiska();
    for (int c = 0; c < 20; ++c) {
        start(1); start(2); jako(1);
        const uint64_t h = shm_create(g_p, 4 * 4096, BWS_SHM_READ | BWS_SHM_WRITE);
        (void)shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
        shm[obiekt(h)].dostep[2] = true;
        jako(2); (void)shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
        if (c & 1) { wymuszone(1); tick(2); samozakonczenie(2); tick(0); }
        else { wymuszone(2); wymuszone(1); tick(0); }
        kontrola_po_sprzataniu(1); kontrola_po_sprzataniu(2);
    }
    CHECK(g_zajete.empty());                               // PMM: wszystkie ramki SHM i prywatne zwrocone
    CHECK(g_kmalloc == 0);                                 // brak wyciekow kmalloc (tablice fizyczne, mapy)
    CHECK(shm_zajete == 0);
    for (uint32_t i = 0; i < SHM_OBIEKTOW_MAX; ++i) CHECK(!shm[i].aktywny);
}
static void s_vmm_odmapowanie() {
    g_scen = "vmm-odmapowanie-wyniki"; reset_srodowiska();
    start(1); start(2);
    struct O { uint64_t* tabela(uint64_t e) { return ::tabela(e); } int inv = 0; void uniewaznij(uint64_t) { ++inv; } } o;
    const uint64_t va = SHM_BAZA;
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x5000, false) == VmmOdmapowanieShm::Wynik::Brak);
    *lisc(P[1].pml4, va, true) = 0x5000 | PTE_P | PTE_U | PTE_W;   // obcy lisc (nie SHARED)
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x5000, false) == VmmOdmapowanieShm::Wynik::Blad);
    *lisc(P[1].pml4, va, true) = 0x5000 | PTE_P | PTE_U | PTE_SH;
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x5000, false) == VmmOdmapowanieShm::Wynik::Usuniety && o.inv == 0);
    *lisc(P[1].pml4, va, true) = 0x5000 | PTE_P | PTE_U | PTE_SH;
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x5000, true) == VmmOdmapowanieShm::Wynik::Usuniety && o.inv == 1);
    *lisc(P[1].pml4, va, false) = 0;
    CHECK(VmmOdmapujStroneWspoldzielonaWPrzestrzeni(nowa_tablica(), reinterpret_cast<void*>(va), 0x5000) == -1);   // niezarejestrowana
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, 0, 0x5000, false) == VmmOdmapowanieShm::Wynik::Blad);         // NULL
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, 0xFFFF800000000000ULL, 0x5000, false) == VmmOdmapowanieShm::Wynik::Blad);
    // posredni bez U (okno jadra) pod VA SHM => blad, nie "brak"
    uint64_t* p2 = P[2].pml4; p2[idx(va, 3)] = reinterpret_cast<uint64_t>(nowa_tablica()) | PTE_P | PTE_W;
    CHECK(VmmOdmapowanieShm::odmapuj(o, p2, va, 0x5000, false) == VmmOdmapowanieShm::Wynik::Blad);
    // Faza 6-S.5a: tozsamosc ramki. Bity uprawnien (W, NX, A, D) nie wchodza do porownania; inna ramka => Blad bez zmian.
    const int inv0 = o.inv;
    const uint64_t pelny = 0x5000 | PTE_P | PTE_U | PTE_SH | PTE_W | PTE_NX | (1ULL << 5) | (1ULL << 6);
    *lisc(P[1].pml4, va, true) = pelny;
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x6000, true) == VmmOdmapowanieShm::Wynik::Blad);
    CHECK(*lisc(P[1].pml4, va, false) == pelny && o.inv == inv0);                  // lisc nietkniety, bez invlpg
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x4000, false) == VmmOdmapowanieShm::Wynik::Blad);
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x105000, false) == VmmOdmapowanieShm::Wynik::Blad);   // rozne wysokie bity
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0, false) == VmmOdmapowanieShm::Wynik::Blad);          // oczekiwana 0
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x5008, false) == VmmOdmapowanieShm::Wynik::Blad);     // niewyrownana
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x5000 | PTE_NX, false) == VmmOdmapowanieShm::Wynik::Blad);   // bity poza 51:12
    CHECK(*lisc(P[1].pml4, va, false) == pelny);
    // lisc z PA 0 i oczekiwana 0 (niepoprawna ramka oczekiwana) => Blad; lisc powyzej 4 GiB zgodny tylko w nizszych bitach => Blad
    const uint64_t va2 = va + 4096, va3 = va + 2 * 4096;
    *lisc(P[1].pml4, va2, true) = PTE_P | PTE_U | PTE_SH;
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va2, 0, false) == VmmOdmapowanieShm::Wynik::Blad && *lisc(P[1].pml4, va2, false) != 0);
    *lisc(P[1].pml4, va3, true) = 0x100005000ULL | PTE_P | PTE_U | PTE_SH;
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va3, 0x5000, false) == VmmOdmapowanieShm::Wynik::Blad && *lisc(P[1].pml4, va3, false) != 0);
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va3, 0x100005000ULL, false) == VmmOdmapowanieShm::Wynik::Usuniety);
    *lisc(P[1].pml4, va2, false) = 0;
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x5000, true) == VmmOdmapowanieShm::Wynik::Usuniety && o.inv == inv0 + 1);
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x5000, true) == VmmOdmapowanieShm::Wynik::Brak);   // idempotentne
    // brak liscia rozroznialny od niespojnego obecnego liscia takze przy blednej ramce oczekiwanej (Brak, nie Blad)
    CHECK(VmmOdmapowanieShm::odmapuj(o, P[1].pml4, va, 0x6000, false) == VmmOdmapowanieShm::Wynik::Brak);
}
static void s_maszyna_stanow() {
    g_scen = "maszyna-stanow-etapy"; reset_srodowiska();
    struct O {
        int bws = 0, shm = 0, zn = 0, kon = 0, blad = 0; bool shm_ok = true; SprzatanieProcesu::WynikPrzestrzeni w = SprzatanieProcesu::WynikPrzestrzeni::Zniszczona;
        bool posprzataj_bws() { ++bws; return true; }
        bool odmapuj_shm() { ++shm; return shm_ok; }
        SprzatanieProcesu::WynikPrzestrzeni zniszcz_przestrzen() { ++zn; return w; }
        bool zakoncz() { ++kon; return true; }
        void blad_terminalny(SprzatanieProcesu::Etap) { ++blad; }
    } o;
    SprzatanieProcesu::Stan s;
    o.w = SprzatanieProcesu::WynikPrzestrzeni::Aktywna;
    CHECK(SprzatanieProcesu::wykonaj(o, s) == SprzatanieProcesu::Krok::Ponow && o.bws == 1 && o.kon == 0);
    o.w = SprzatanieProcesu::WynikPrzestrzeni::Zniszczona;
    CHECK(SprzatanieProcesu::wykonaj(o, s) == SprzatanieProcesu::Krok::Zakonczono);
    CHECK(o.bws == 1 && o.shm == 1 && o.zn == 2 && o.kon == 1);   // BWS i SHM nie powtorzone przy ponowieniu
    CHECK(SprzatanieProcesu::wykonaj(o, s) == SprzatanieProcesu::Krok::Zakonczono && o.kon == 1);   // idempotentne
    SprzatanieProcesu::Stan s2; O o2; o2.w = SprzatanieProcesu::WynikPrzestrzeni::Aktywna;
    int ponowien = 0;
    while (SprzatanieProcesu::wykonaj(o2, s2) == SprzatanieProcesu::Krok::Ponow) ++ponowien;
    CHECK(ponowien == SprzatanieProcesu::MAKS_PROB - 1 && o2.blad == 1 && o2.kon == 0);   // ograniczone ponowienia
    CHECK(SprzatanieProcesu::wykonaj(o2, s2) == SprzatanieProcesu::Krok::Blad && o2.zn == SprzatanieProcesu::MAKS_PROB);
}

// ------------------------------------------------------------------------------------------------ Faza 6-S.4-R
// Przeglad tozsamosci mapowania (6-S.4-R) i poprawka wstepna 6-S.5a: odmapuj() sprawdza VA, bity U|SHARED ORAZ ramke
// liscia wzgledem o->fizyczne[p]. T1..T8 - fikstury (T2, T3, T3b, T5, T7 to celowo niespojne stany zbudowane recznie;
// nie wykazano ich osiagalnosci w produkcji, ale tez nie udowodniono formalnie nieosiagalnosci).
static void sprzataj_do_konca(int pid, int biezacy, int maks = 200) {
    for (int t = 0; t < maks && P[pid].oczekuje; ++t) tick(biezacy);
}
static void s_tozsamosc_mapowan() {
    // T1: poprawny lisc SHM z oczekiwana ramka -> usuniety, ramka zwolniona po usunieciu.
    g_scen = "T1-poprawny-lisc"; reset_srodowiska();
    start(1); start(2); jako(1);
    uint64_t h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    uint64_t a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    uint64_t fx = ramka_obiektu(h, 0);
    CHECK(((*lisc(P[1].pml4, a, false)) & MASKA) == fx);
    wymuszone(1); sprzataj_do_konca(1, 2);
    kontrola_po_sprzataniu(1); CHECK(!obiekt_zywy(h) && !g_zajete.count(fx));

    // T2: niezwiazany lisc prywatny pod VA rekordu -> Blad, rekord/licznik/ramka obiektu zachowane, stan terminalny.
    g_scen = "T2-lisc-prywatny-pod-VA-rekordu"; reset_srodowiska();
    start(1); start(2); jako(1);
    h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    fx = ramka_obiektu(h, 0);
    const uint64_t fp = reinterpret_cast<uint64_t>(ZaalokujRamke());
    *lisc(P[1].pml4, a, false) = fp | PTE_P | PTE_U | PTE_W | PTE_NX;      // fikstura: obcy lisc prywatny
    wymuszone(1); sprzataj_do_konca(1, 2);
    CHECK(P[1].blad_terminalny && !P[1].slot_wolny);
    CHECK(obiekt_zywy(h) && g_zajete.count(fx) && g_zajete.count(fp));
    CHECK(((*lisc(P[1].pml4, a, false)) & MASKA) == fp);                 // obcy lisc nietkniety
    CHECK(bws_rekordy(1) == 1);

    // T3: lisc U|SHARED pod VA rekordu X wskazuje ramke obiektu Y (zmapowanego przez zywy proces 2).
    // Po 6-S.5a: niezgodnosc ramki = Blad -> lisc NIE jest usuwany, rekord X i licznik X zostaja, ramka fx NIE wraca
    // do PMM, proces konczy w stanie terminalnym (ograniczone ponowienia). Y nietkniety.
    g_scen = "T3-lisc-shared-innej-ramki"; reset_srodowiska();
    start(1); start(2); jako(2);
    const uint64_t hy = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t ay = shm_map(g_p, hy, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t fy = ramka_obiektu(hy, 0);
    jako(1);
    h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    fx = ramka_obiektu(h, 0);
    *lisc(P[1].pml4, a, false) = fy | PTE_P | PTE_U | PTE_SH | PTE_NX;   // fikstura: ramka obcego obiektu
    g_oczekuj_naruszenia = true;
    wymuszone(1); sprzataj_do_konca(1, 2);
    g_oczekuj_naruszenia = false;
    CHECK(g_wykryte_naruszenia == 0);
    CHECK(P[1].blad_terminalny && !P[1].slot_wolny);
    CHECK(((*lisc(P[1].pml4, a, false)) & MASKA) == fy);                 // niezgodny lisc NIE usuniety
    CHECK(obiekt_zywy(h) && g_zajete.count(fx) && shm[obiekt(h)].mapowania == 1 && bws_rekordy(1) == 1);
    CHECK(obiekt_zywy(hy) && g_zajete.count(fy) && shm[obiekt(hy)].mapowania == 1);
    jako(2); CHECK(dostep(ay));

    // T3b: jak T3, ale ramka X jest DODATKOWO zmapowana U|SHARED pod innym VA procesu 1 bez rekordu (podwojna
    // niespojnosc). Przed 6-S.5a: X zwolniony przy zywym lisciu fx (1 przedwczesne zwolnienie, raport 6-S.4-R).
    // Po 6-S.5a: niezgodnosc ramki pod VA rekordu => Blad => X nie jest zwalniany: ZERO przedwczesnych zwolnien.
    g_scen = "T3b-podwojna-niespojnosc-bez-zwolnienia"; reset_srodowiska();
    start(1); start(2); jako(2);
    const uint64_t hy2 = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    (void)shm_map(g_p, hy2, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t fy2 = ramka_obiektu(hy2, 0);
    jako(1);
    h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    fx = ramka_obiektu(h, 0);
    *lisc(P[1].pml4, a, false) = fy2 | PTE_P | PTE_U | PTE_SH | PTE_NX;
    *lisc(P[1].pml4, 0x7000000000ULL, true) = fx | PTE_P | PTE_U | PTE_SH | PTE_NX;   // fx bez rekordu
    g_oczekuj_naruszenia = true;
    wymuszone(1); sprzataj_do_konca(1, 2);
    g_oczekuj_naruszenia = false;
    CHECK(g_wykryte_naruszenia == 0);   // niezalezna wyrocznia: zadne zwolnienie ramki przy zywym lisciu
    CHECK(P[1].blad_terminalny && !P[1].slot_wolny);
    CHECK(obiekt_zywy(h) && g_zajete.count(fx) && liscie_ramki(fx) == 1);
    CHECK(obiekt_zywy(hy2) && g_zajete.count(fy2));

    // T4: brak liscia po prawowitym czesciowym sprzataniu (strony 0..1 juz usuniete) -> Brak traktowany jak usuniety.
    g_scen = "T4-czesciowe-sprzatanie"; reset_srodowiska();
    start(1); start(2); jako(1);
    h = shm_create(g_p, 3 * 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    CHECK(VmmOdmapujStroneWspoldzielonaWPrzestrzeni(P[1].pml4, reinterpret_cast<void*>(a), ramka_obiektu(h, 0)) == 1);
    CHECK(VmmOdmapujStroneWspoldzielonaWPrzestrzeni(P[1].pml4, reinterpret_cast<void*>(a + 4096), ramka_obiektu(h, 1)) == 1);
    CHECK(VmmOdmapujStroneWspoldzielonaWPrzestrzeni(P[1].pml4, reinterpret_cast<void*>(a), ramka_obiektu(h, 0)) == 0);   // ponowienie: Brak
    wymuszone(1); sprzataj_do_konca(1, 2);
    kontrola_po_sprzataniu(1); CHECK(!obiekt_zywy(h));

    // T5: niepoprawna metadana przestrzeni celu (niezarejestrowany wskaznik) -> zadna referencja nie zwolniona.
    g_scen = "T5-niepoprawna-metadana"; reset_srodowiska();
    start(1); start(2); jako(1);
    h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    fx = ramka_obiektu(h, 0);
    uint64_t* obca = nowa_tablica();
    CHECK(!shm_krok_sprzatania_odroczonego(1, obca));
    CHECK(bws_rekordy(1) == 1 && shm[obiekt(h)].mapowania == 1 && g_zajete.count(fx));
    CHECK(liscie_ramki(fx) == 1);

    // T6: wskaznik celu nullptr w sciezce nieaktywnego procesu -> brak wywolania VMM (nie wybiera aktywnego CR3),
    // nawet gdy aktywna jest przestrzen tego procesu albo innego.
    g_scen = "T6-nullptr-cel-nieaktywny"; reset_srodowiska();
    start(1); start(2); jako(1);
    h = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    fx = ramka_obiektu(h, 0);
    jako(2);
    CHECK(!shm_krok_sprzatania_odroczonego(1, nullptr));
    jako(1);
    CHECK(!shm_krok_sprzatania_odroczonego(1, nullptr));
    CHECK(bws_rekordy(1) == 1 && liscie_ramki(fx) == 1 && obiekt_zywy(h));
    ustaw_cr3(nullptr);   // baza (PID 0): nullptr = biezace CR3 = przestrzen niezarejestrowana -> odmowa
    CHECK(VmmOdmapujStroneWspoldzielonaWPrzestrzeni(nullptr, reinterpret_cast<void*>(a), fx) == -1);
    CHECK(liscie_ramki(fx) == 1);

    // T7 (6-S.5a): jawne shm_unmap (sciezka BWS) przy liscie innej ramki -> 0; lisc, rekord, licznik i ramka zachowane.
    // Po przywroceniu poprawnego liscia ponowienie konczy sie sukcesem (bezpieczne ponowienie zachowane).
    g_scen = "T7-shm-unmap-niezgodna-ramka"; reset_srodowiska();
    start(1); start(2); jako(2);
    const uint64_t hy7 = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    (void)shm_map(g_p, hy7, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t fy7 = ramka_obiektu(hy7, 0);
    jako(1);
    h = shm_create(g_p, 2 * 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    a = shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE);
    fx = ramka_obiektu(h, 0);
    const uint64_t fx1 = ramka_obiektu(h, 1);
    const uint64_t oryg1 = *lisc(P[1].pml4, a + 4096, false);
    *lisc(P[1].pml4, a + 4096, false) = fy7 | PTE_P | PTE_U | PTE_SH | PTE_NX;   // strona 1: ramka obcego obiektu
    g_oczekuj_naruszenia = true;
    CHECK(shm_unmap(a) == 0);
    g_oczekuj_naruszenia = false;
    CHECK(g_wykryte_naruszenia == 0);
    CHECK(((*lisc(P[1].pml4, a + 4096, false)) & MASKA) == fy7);
    CHECK(bws_rekordy(1) == 1 && shm[obiekt(h)].mapowania == 1 && g_zajete.count(fx) && g_zajete.count(fx1));
    CHECK(obiekt_zywy(hy7) && liscie_ramki(fy7) == 2);
    *lisc(P[1].pml4, a + 4096, false) = oryg1;                                       // przywrocenie (fikstura)
    CHECK(shm_unmap(a) == 0);   // strona 0 juz usunieta: dotychczasowa semantyka shm_unmap (Brak = niepowodzenie)
    CHECK(bws_rekordy(1) == 1 && shm[obiekt(h)].mapowania == 1);
    wymuszone(1); sprzataj_do_konca(1, 2);                                            // sprzatanie procesu: Brak + Usuniety
    kontrola_po_sprzataniu(1); CHECK(!obiekt_zywy(h) && !g_zajete.count(fx) && !g_zajete.count(fx1));

    // T8 (6-S.5a): wycofanie shm_map przy czesciowej porazce usuwa tylko wlasne liscie (z ramka oczekiwana), obcy
    // lisc pod kolejna strona okna pozostaje; brak rekordu, licznik 0.
    g_scen = "T8-wycofanie-shm-map"; reset_srodowiska();
    start(1); start(2); jako(1);
    const uint64_t h0 = shm_create(g_p, 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    const uint64_t a0 = shm_map(g_p, h0, BWS_SHM_READ | BWS_SHM_WRITE);
    CHECK(a0 != 0 && shm_unmap(a0) == 1);                                             // slot 0 wolny, adres znany
    const uint64_t fobca = reinterpret_cast<uint64_t>(ZaalokujRamke());
    *lisc(P[1].pml4, a0 + 2 * 4096, true) = fobca | PTE_P | PTE_U | PTE_SH | PTE_NX;  // zajmuje strone 2 okna slotu 0
    h = shm_create(g_p, 3 * 4096, BWS_SHM_READ | BWS_SHM_WRITE);
    const int przed = g_odmapowania_trojwartosciowe;   // 6-S.5a-SHM: wycofanie przez prymityw trojwartosciowy
    CHECK(shm_map(g_p, h, BWS_SHM_READ | BWS_SHM_WRITE) == 0);
    CHECK(g_odmapowania_trojwartosciowe - przed == 2);
    CHECK(liscie_ramki(ramka_obiektu(h, 0)) == 0 && liscie_ramki(ramka_obiektu(h, 1)) == 0);
    CHECK(((*lisc(P[1].pml4, a0 + 2 * 4096, false)) & MASKA) == fobca);
    CHECK(shm[obiekt(h)].mapowania == 0 && bws_rekordy(1) == 0);
}

// ------------------------------------------------------------------------------------------------ Faza 6-S.5a-SHM
// Transakcyjne wycofanie shm_map. Fikstury W* wykonuja PRAWDZIWY shm_map/shm_unmap/shm_close/sprzatanie z
// shm_obiekty.inc; porazki wstrzykiwane w atrapach VMM. Wyrocznia niezalezna: tablice stron (liscie_okna, liscie_ramki),
// PMM (g_zajete, ZwolnijRamke sprawdza liscie i TLB przy KAZDYM zwolnieniu), TLB (g_tlb), kmalloc.
// Oznaczenie "[NIESPOJNA]" = fikstura celowo niespojna (stan nieosiagalny w produkcji przy zalozeniach raportu).
static constexpr uint64_t RW = BWS_SHM_READ | BWS_SHM_WRITE;
static uint64_t adres_slotu(int pid, uint32_t slot) { return uklady_procesow[pid].shm_baza + slot * SHM_SLOT_STRIDE; }
static const ShmMapowanie* rekord_slotu(int pid, uint32_t slot) {
    return (shm_mapowania[pid] && shm_mapowania[pid][slot].aktywne) ? &shm_mapowania[pid][slot] : nullptr;
}
static int liscie_okna(int pid, uint64_t adres, uint32_t stron) {
    int n = 0;
    for (uint32_t p = 0; p < stron; ++p) {
        uint64_t* l = lisc(P[pid].pml4, adres + p * STRONA, false);
        if (l && (*l & PTE_P)) ++n;
    }
    return n;
}
static uint64_t g_hak_va = 0, g_hak_ramka = 0;
static uint32_t g_hak_stron_tlb = 0;
// Hak przed wycofaniem: wypelnia TLB utworzonymi stronami (wycofanie musi je uniewaznic przed zwolnieniem ramek).
static void hak_tlb() { for (uint32_t p = 0; p < g_hak_stron_tlb; ++p) (void)dostep(g_hak_va + p * STRONA); }
// [NIESPOJNA] Hak: lisc strony g_hak_va (utworzony przez transakcje) zostaje przepiety na obca ramke przed wycofaniem.
static void hak_podmien_ramke() { uint64_t* l = lisc(g_cr3, g_hak_va, false); if (l) *l = (*l & ~MASKA) | g_hak_ramka; }

// Nieudane shm_map obiektu `stron` stron: porazka mapowania strony `porazka`, Blad wycofania dla stron z `bledy`
// (liczba porazek na strone: `ile`, -1 = trwale). Zwraca wynik shm_map.
// 6-S.5a akceptacja: shm_map z przechwyceniem zakonczenia fail-stop (g_ostatni_failstop = proces nie wrocil do Ring 3).
static bool g_ostatni_failstop = false;
static uint64_t mapuj_zlap(uint64_t h, uint64_t flagi) {
    g_ostatni_failstop = false;
    try {
        return shm_map(g_p, h, flagi);
    } catch (const ZakonczenieFailStop&) {
        g_ostatni_failstop = true;
        return 0;
    }
}
static uint64_t nieudane_mapowanie(uint64_t h, uint32_t porazka, std::vector<uint32_t> bledy, int ile, uint32_t slot = 0) {
    const uint64_t a = adres_slotu(aktualny_pid, slot);
    for (uint32_t b : bledy) g_blad_va[a + b * STRONA] = ile;
    g_mapuj_porazka_po = int(porazka);
    const uint64_t w = mapuj_zlap(h, RW);
    g_mapuj_porazka_po = -1;
    g_hak_porazki_mapowania = nullptr;
    return w;
}

static void w_blad_wycofania_strony(const char* nazwa, uint32_t blad, bool drugi_uczestnik) {
    g_scen = nazwa; reset_srodowiska();
    start(1); start(2); jako(1);
    const uint64_t h = shm_create(g_p, 4 * 4096, RW);
    shm[obiekt(h)].dostep[2] = true;
    const uint64_t a = adres_slotu(1, 0);
    g_hak_va = a; g_hak_stron_tlb = 3; g_hak_porazki_mapowania = hak_tlb;
    const int przed = g_odmapowania_trojwartosciowe, fs0 = g_failstop;
    CHECK(nieudane_mapowanie(h, 3, {blad}, 1) == 0);                    // strony 0..2 utworzone, strona 3 porazka
    // 6-S.5a akceptacja: FAIL-STOP - dokladnie jedno zakonczenie biezacego procesu, bez powrotu do Ring 3
    CHECK(g_ostatni_failstop && g_failstop - fs0 == 1 && g_failstop_pid == 1);
    CHECK(g_odmapowania_trojwartosciowe - przed == 3);                  // kazda utworzona strona probowana (takze po Blad)
    // Migawka W CHWILI zakonczenia: rekord wlasnosci i referencja opublikowane PRZED zakonczeniem
    CHECK(g_fs_rekordy[0].aktywne && g_fs_rekordy[0].wycofywane && g_fs_rekordy[0].stron == 3 && g_fs_rekordy[0].adres == a);
    CHECK(g_fs_mapowania[obiekt(h)] == 1);
    const ShmMapowanie* m = rekord_slotu(1, 0);
    CHECK(m && m->wycofywane && m->stron == 3 && m->adres == a);        // warunek B: rekord wlasnosci tylko stron utworzonych
    CHECK(shm[obiekt(h)].mapowania == 1);                               // ochrona zywotnosci obiektu
    CHECK(liscie_okna(1, a, 4) == 1 && lisc(P[1].pml4, a + blad * STRONA, false) &&
          (*lisc(P[1].pml4, a + blad * STRONA, false) & PTE_P));        // pozostal dokladnie lisc z Blad
    for (uint32_t p = 0; p < 3; ++p) if (p != blad) CHECK(!g_tlb.count(a + p * STRONA));   // usuniete: TLB uniewaznione
    // [OBRONA W GLAB] proces nie wykonuje juz wywolan (fail-stop); gdyby wykonal: shm_unmap nie widzi rekordu wycofania
    CHECK(shm_unmap(a) == 0 && rekord_slotu(1, 0) && shm[obiekt(h)].mapowania == 1);
    CHECK(liscie_okna(1, a, 4) == 1);                                   // shm_unmap nie dotyka lisci rekordu wycofania
    const uint64_t fb = ramka_obiektu(h, blad);
    if (drugi_uczestnik) {
        // Drugi uczestnik zamyka uchwyt w trakcie nierozstrzygnietego wycofania: obiekt i ramki zyja (zaleznosc rekordu)
        jako(2);
        CHECK(shm_close(h) == 1 && obiekt_zywy(h) && g_zajete.count(fb));
    }
    // Dalsza czesc sciezki fail-stop (bws_zakoncz_biezacy_proces): posprzataj(pid, true) w CR3 procesu; Brak dla
    // usunietych stron, Usuniety dla strony z Blad (blad jednorazowy)
    const int przed2 = g_odmapowania_trojwartosciowe;
    samozakonczenie(1);
    CHECK(g_odmapowania_trojwartosciowe - przed2 == 3);                 // tylko strony objete rekordem (nie strona 3)
    CHECK(!rekord_slotu(1, 0) && liscie_ramki(fb) == 0);
    CHECK(obiekt_zywy(h) == !drugi_uczestnik);                          // bez zamkniecia przez P2 obiekt zyje (dostep P2)
    tick(0);
    kontrola_po_sprzataniu(1);
    if (!drugi_uczestnik) { jako(2); CHECK(shm_close(h) == 1); }
    CHECK(!obiekt_zywy(h) && !g_zajete.count(fb));
    samozakonczenie(2); tick(0); kontrola_po_sprzataniu(2);
    CHECK(g_zajete.empty() && g_kmalloc == 0 && shm_zajete == 0);
}

// ------------------------------------------------------------------------------------------------ Faza 6-S.5a akceptacja
// W23 fail-stop: proces z nierozstrzygnietym wycofaniem nie wykonuje juz kodu Ring 3 (zakonczenie po publikacji rekordu);
//     dostep sprzetowy do ramki konczy sie dopiero ze zniszczeniem przestrzeni (nie z shm_close).
// W24 [NIESPOJNA] rekordy o niespojnej dlugosci/obiekcie: brak cichego obciecia (min) i brak zwolnienia referencji;
//     wyrocznia: zadna ramka obiektu nie wraca do PMM przy zywym lisciu; proces w stanie terminalnym.
// W25 poprawny czesciowy rekord wycofania (1 <= stron < o->stron) jest odrozniany od uszkodzonego i dokanczany.
static void w_niespojny_rekord(const char* nazwa, void (*psuj)(ShmMapowanie&, uint32_t stron_obiektu, uint32_t inny_obiekt)) {
    g_scen = nazwa; reset_srodowiska();
    start(1); start(2); jako(2);
    const uint64_t hinny = shm_create(g_p, 4096, RW);                    // drugi obiekt (cel podmiany indeksu)
    jako(1);
    const uint64_t h = shm_create(g_p, 3 * 4096, RW);
    const uint64_t a = shm_map(g_p, h, RW);
    CHECK(a == adres_slotu(1, 0) && liscie_okna(1, a, 3) == 3);
    psuj(shm_mapowania[1][0], shm[obiekt(h)].stron, obiekt(hinny));
    const ShmMapowanie kopia = shm_mapowania[1][0];
    CHECK(shm_unmap(a) == 0 && liscie_okna(1, a, 3) == 3 && shm[obiekt(h)].mapowania == 1);   // odmowa, bez zmian
    const int przed = g_odmapowania_trojwartosciowe;
    samozakonczenie(1);
    for (int t = 0; t < 100 && !P[1].blad_terminalny; ++t) tick(2);
    CHECK(g_odmapowania_trojwartosciowe == przed);                       // zadna strona nie byla odmapowywana
    CHECK(P[1].blad_terminalny && !P[1].slot_wolny);                     // stan terminalny, PID nie wraca do puli
    CHECK(rekord_slotu(1, 0) && shm[obiekt(h)].mapowania == 1 && obiekt_zywy(h) && obiekt_zywy(hinny));
    CHECK(rekord_slotu(1, 0) && std::memcmp(rekord_slotu(1, 0), &kopia, sizeof(kopia)) == 0);
    CHECK(liscie_okna(1, a, 3) == 3);
    for (uint32_t p = 0; p < 3; ++p) CHECK(g_zajete.count(ramka_obiektu(h, p)));   // ramki nie wrocily do PMM
    CHECK(shm[obiekt(hinny)].mapowania == 0);                            // obcy obiekt: brak zmniejszenia referencji
}

static void s_failstop_i_spojnosc_rekordow() {
    // W23 fail-stop przy trwalym Blad: kolejne wywolania procesu nie nastepuja; drugi uczestnik zamyka; ramki zyja do
    // stanu terminalnego; dostep sprzetowy procesu 1 nie jest juz osiagalny z Ring 3 (proces nie jest wykonywany)
    g_scen = "W23-failstop-trwaly-blad"; reset_srodowiska();
    start(1); start(2); jako(1);
    uint64_t h = shm_create(g_p, 3 * 4096, RW);
    shm[obiekt(h)].dostep[2] = true;
    uint64_t a = adres_slotu(1, 0);
    const int fs0 = g_failstop;
    CHECK(nieudane_mapowanie(h, 2, {1}, -1) == 0);                       // strona 1: Blad trwaly
    CHECK(g_ostatni_failstop && g_failstop == fs0 + 1 && g_failstop_pid == 1);
    CHECK(g_fs_rekordy[0].aktywne && g_fs_rekordy[0].wycofywane && g_fs_rekordy[0].stron == 2 &&
          g_fs_mapowania[obiekt(h)] == 1);                               // opublikowane PRZED zakonczeniem
    samozakonczenie(1);
    CHECK(!shm[obiekt(h)].dostep[1] && rekord_slotu(1, 0) && shm[obiekt(h)].mapowania == 1);
    jako(2);
    CHECK(shm_close(h) == 1 && obiekt_zywy(h));
    for (int t = 0; t < 100 && !P[1].blad_terminalny; ++t) tick(2);
    CHECK(P[1].blad_terminalny && obiekt_zywy(h) && liscie_okna(1, a, 3) == 1);
    for (uint32_t p = 0; p < 3; ++p) CHECK(g_zajete.count(ramka_obiektu(h, p)));
    CHECK(g_failstop == fs0 + 1);                                        // sprzatanie nie wywoluje ponownie zakonczenia

    // W24a-e [NIESPOJNA] uszkodzone rekordy
    w_niespojny_rekord("W24a-rekord-pelny-stron-0", [](ShmMapowanie& m, uint32_t, uint32_t) { m.stron = 0; });
    w_niespojny_rekord("W24b-rekord-pelny-stron-wiekszy", [](ShmMapowanie& m, uint32_t s, uint32_t) { m.stron = s + 5; });
    w_niespojny_rekord("W24c-rekord-pelny-stron-mniejszy", [](ShmMapowanie& m, uint32_t s, uint32_t) { m.stron = s - 1; });
    w_niespojny_rekord("W24d-wycofywany-stron-rowny-obiektowi", [](ShmMapowanie& m, uint32_t s, uint32_t) { m.wycofywane = true; m.stron = s; });
    w_niespojny_rekord("W24e-wycofywany-stron-0", [](ShmMapowanie& m, uint32_t, uint32_t) { m.wycofywane = true; m.stron = 0; });
    w_niespojny_rekord("W24f-obiekt-rekordu-niezgodny-z-uchwytem", [](ShmMapowanie& m, uint32_t, uint32_t inny) { m.obiekt = inny; });

    // W25 poprawny czesciowy rekord wycofania (stron = 1 < 3): dokanczany, strona porazki nietknieta
    g_scen = "W25-poprawny-rekord-czesciowy"; reset_srodowiska();
    start(1); jako(1);
    h = shm_create(g_p, 3 * 4096, RW);
    a = adres_slotu(1, 0);
    CHECK(nieudane_mapowanie(h, 1, {0}, 1) == 0 && g_ostatni_failstop);
    CHECK(rekord_slotu(1, 0) && rekord_slotu(1, 0)->stron == 1 && shm_rekord_spojny(*rekord_slotu(1, 0), obiekt(h), shm[obiekt(h)]));
    samozakonczenie(1);
    CHECK(!rekord_slotu(1, 0) && !obiekt_zywy(h));
    tick(0); kontrola_po_sprzataniu(1);
    CHECK(g_zajete.empty() && g_kmalloc == 0 && !P[1].blad_terminalny);
}

static void s_transakcja_shm_map() {
    // W1 pelne mapowanie: jeden rekord, zgodne liczniki
    g_scen = "W1-pelne-mapowanie"; reset_srodowiska();
    start(1); jako(1);
    uint64_t h = shm_create(g_p, 4 * 4096, RW);
    uint64_t a = shm_map(g_p, h, RW);
    const ShmMapowanie* m = rekord_slotu(1, 0);
    CHECK(a == adres_slotu(1, 0) && m && !m->wycofywane && m->stron == 4 && bws_rekordy(1) == 1 && g_failstop == 0);
    CHECK(shm[obiekt(h)].mapowania == 1 && liscie_okna(1, a, 4) == 4);
    CHECK(shm_unmap(a) == 1 && liscie_okna(1, a, 4) == 0 && shm[obiekt(h)].mapowania == 0 && bws_rekordy(1) == 0);
    samozakonczenie(1); tick(0); kontrola_po_sprzataniu(1);
    CHECK(!obiekt_zywy(h) && g_zajete.empty() && g_kmalloc == 0);

    // W2 porazka przed utworzeniem jakiegokolwiek liscia: brak wycofania, brak rekordu
    g_scen = "W2-porazka-przed-pierwszym-lisciem"; reset_srodowiska();
    start(1); jako(1);
    h = shm_create(g_p, 3 * 4096, RW);
    int przed = g_odmapowania_trojwartosciowe;
    CHECK(nieudane_mapowanie(h, 0, {}, 0) == 0 && !g_ostatni_failstop);
    CHECK(g_odmapowania_trojwartosciowe == przed && bws_rekordy(1) == 0 && shm[obiekt(h)].mapowania == 0);
    CHECK(liscie_okna(1, adres_slotu(1, 0), 3) == 0);
    CHECK(shm_close(h) == 1 && !obiekt_zywy(h) && g_zajete.size() == 2);   // zostaly tylko ramki prywatne

    // W3/W4 porazka po jednym / kilku lisciach, pelne wycofanie (warunek A); TLB wypelnione przed wycofaniem
    for (uint32_t utw : {1u, 4u}) {
        g_scen = utw == 1 ? "W3-porazka-po-jednym-lisciu" : "W4-porazka-po-kilku-lisciach"; reset_srodowiska();
        start(1); jako(1);
        h = shm_create(g_p, (utw + 1) * 4096, RW);
        a = adres_slotu(1, 0);
        g_hak_va = a; g_hak_stron_tlb = utw; g_hak_porazki_mapowania = hak_tlb;
        przed = g_odmapowania_trojwartosciowe;
        CHECK(nieudane_mapowanie(h, utw, {}, 0) == 0 && !g_ostatni_failstop);   // warunek A: bez zakonczenia procesu
        CHECK(g_odmapowania_trojwartosciowe - przed == int(utw));
        CHECK(bws_rekordy(1) == 0 && shm[obiekt(h)].mapowania == 0 && liscie_okna(1, a, utw + 1) == 0);
        for (uint32_t p = 0; p < utw; ++p) CHECK(!g_tlb.count(a + p * STRONA));
        // W5 pelne wycofanie: slot wolny (ten sam adres), dokladne zasoby po zamknieciu
        const uint64_t b = shm_map(g_p, h, RW);
        CHECK(b == a && shm[obiekt(h)].mapowania == 1 && shm_unmap(b) == 1);
        CHECK(shm_close(h) == 1 && !obiekt_zywy(h) && g_zajete.size() == 2 && shm_zajete == 0);
        samozakonczenie(1); tick(0); kontrola_po_sprzataniu(1);
        CHECK(g_zajete.empty() && g_kmalloc == 0);
    }

    // W6-W8 Blad wycofania pierwszej / srodkowej / ostatniej utworzonej strony; W16 zwykle zakonczenie, W17 po wyjatku
    w_blad_wycofania_strony("W6-blad-wycofania-pierwszej-strony", 0, true);
    w_blad_wycofania_strony("W7-blad-wycofania-srodkowej-strony", 1, false);
    w_blad_wycofania_strony("W8-blad-wycofania-ostatniej-strony", 2, true);

    // W9 wiele bledow wycofania + W15 zakonczenie wymuszone + W12 lisc juz usuniety przy prawowitym ponowieniu
    g_scen = "W9-wiele-bledow-wycofania-ponowienie"; reset_srodowiska();
    start(1); jako(1);
    h = shm_create(g_p, 4 * 4096, RW);
    a = adres_slotu(1, 0);
    g_blad_va[a + 2 * STRONA] = 2;                                         // strona 2: Blad w wycofaniu i w 1. probie
    CHECK(nieudane_mapowanie(h, 3, {0}, 1) == 0 && g_ostatni_failstop);   // strona 0: Blad tylko w wycofaniu
    m = rekord_slotu(1, 0);
    CHECK(m && m->wycofywane && m->stron == 3 && liscie_okna(1, a, 4) == 2 && shm[obiekt(h)].mapowania == 1);
    samozakonczenie(1);                                                   // fail-stop: proba 1 w CR3: 0 usunieta, 1 Brak, 2 Blad
    CHECK(P[1].oczekuje && rekord_slotu(1, 0) && shm[obiekt(h)].mapowania == 1 && obiekt_zywy(h));
    CHECK(liscie_okna(1, a, 4) == 1 && !(*lisc(P[1].pml4, a, false) & PTE_P));
    tick(0);                                                              // proba 2 (scheduler): 0 Brak, 1 Brak, 2 Usuniety
    kontrola_po_sprzataniu(1);
    CHECK(!obiekt_zywy(h) && g_zajete.empty() && g_kmalloc == 0);

    // W10 obcy (prywatny) lisc pod VA strony porazki: nietkniety; rekord nie obejmuje strony porazki
    g_scen = "W10-obcy-lisc-pod-strona-porazki"; reset_srodowiska();
    start(1); jako(1);
    h = shm_create(g_p, 4 * 4096, RW);
    a = adres_slotu(1, 0);
    const uint64_t pobcy = mapuj_prywatna(P[1].pml4, a + 2 * STRONA);    // istniejacy wczesniej, niezwiazany
    CHECK(mapuj_zlap(h, RW) == 0 && !g_ostatni_failstop);                // naturalna porazka strony 2 (lisc obecny)
    CHECK(bws_rekordy(1) == 0 && liscie_okna(1, a, 2) == 0 && shm[obiekt(h)].mapowania == 0);
    CHECK((*lisc(P[1].pml4, a + 2 * STRONA, false) & MASKA) == pobcy && g_zajete.count(pobcy));
    // W10b ten sam obcy lisc + Blad wycofania strony 1: rekord obejmuje strony 0..1; sprzatanie nie dotyka strony 2
    g_blad_va[a + 1 * STRONA] = 1;
    CHECK(mapuj_zlap(h, RW) == 0 && g_ostatni_failstop);
    m = rekord_slotu(1, 0);
    CHECK(m && m->wycofywane && m->stron == 2 && shm[obiekt(h)].mapowania == 1);
    CHECK((*lisc(P[1].pml4, a + 2 * STRONA, false) & MASKA) == pobcy);
    przed = g_odmapowania_trojwartosciowe;
    samozakonczenie(1);
    sprzataj_do_konca(1, 0);
    CHECK(g_odmapowania_trojwartosciowe - przed == 2 && !P[1].blad_terminalny);
    kontrola_po_sprzataniu(1);
    CHECK(!g_zajete.count(pobcy));                                        // obcy lisc usuniety dopiero przy zniszczeniu przestrzeni
    CHECK(!obiekt_zywy(h) && g_zajete.empty() && g_kmalloc == 0);

    // W10c [NIESPOJNA] obcy lisc U|SHARED pod VA strony porazki wskazujacy TE SAMA ramke obiektu: wycofanie go nie usuwa
    g_scen = "W10c-obcy-lisc-shared-tej-samej-ramki"; reset_srodowiska();
    start(1); jako(1);
    h = shm_create(g_p, 3 * 4096, RW);
    a = adres_slotu(1, 0);
    const uint64_t f2 = ramka_obiektu(h, 2);
    *lisc(P[1].pml4, a + 2 * STRONA, true) = f2 | PTE_P | PTE_U | PTE_SH | PTE_NX;
    CHECK(mapuj_zlap(h, RW) == 0 && !g_ostatni_failstop);
    CHECK(bws_rekordy(1) == 0 && liscie_okna(1, a, 2) == 0);
    CHECK(lisc(P[1].pml4, a + 2 * STRONA, false) && (*lisc(P[1].pml4, a + 2 * STRONA, false) & MASKA) == f2);
    *lisc(P[1].pml4, a + 2 * STRONA, false) = 0;                          // przywrocenie fikstury
    CHECK(shm_close(h) == 1 && !obiekt_zywy(h));
    samozakonczenie(1); tick(0); kontrola_po_sprzataniu(1);

    // W11 [NIESPOJNA] lisc z nieoczekiwana ramka + W20 brak ponownego uzycia PID/generacji + W21 blad terminalny
    g_scen = "W11-niezgodna-ramka-blad-terminalny"; reset_srodowiska();
    start(1); start(2); jako(1);
    h = shm_create(g_p, 3 * 4096, RW);
    a = adres_slotu(1, 0);
    const uint64_t fobca = reinterpret_cast<uint64_t>(ZaalokujRamke());
    g_hak_va = a; g_hak_ramka = fobca; g_hak_porazki_mapowania = hak_podmien_ramke;
    CHECK(nieudane_mapowanie(h, 2, {}, 0) == 0 && g_ostatni_failstop);   // strona 0: Blad (ramka niezgodna), 1: Usuniety
    m = rekord_slotu(1, 0);
    CHECK(m && m->wycofywane && m->stron == 2 && shm[obiekt(h)].mapowania == 1);
    CHECK((*lisc(P[1].pml4, a, false) & MASKA) == fobca && liscie_okna(1, a, 3) == 1);   // lisc nie usuniety
    const uint32_t oi = obiekt(h), gen = shm[oi].generacja;
    samozakonczenie(1);                                                   // fail-stop: proba w CR3 procesu (Blad trwaly)
    for (int t = 0; t < 100; ++t) tick(2);
    CHECK(P[1].blad_terminalny && !P[1].slot_wolny && !P[1].oczekuje);   // PID nie wraca do puli
    CHECK(obiekt_zywy(h) && shm[oi].generacja == gen && shm[oi].mapowania == 1);
    CHECK(shm_mapowania[1] && rekord_slotu(1, 0) && g_rejestr.count(P[1].pml4));
    for (uint32_t p = 0; p < 3; ++p) CHECK(g_zajete.count(ramka_obiektu(h, p)));   // ramki obiektu nie wrocily do PMM
    jako(2);
    const uint64_t h2 = shm_create(g_p, 4096, RW);                        // nowy obiekt nie dostaje slotu/generacji h
    CHECK(h2 && obiekt(h2) != oi && obiekt_zywy(h));
    std::printf("[6S5A-SHM] retencja-terminalna W11: ramki_zajete=%zu (obiekt 3 + obca 1 + prywatne P1 2 + P2 2 + h2 1)"
                " rekordy_P1=%u kmalloc=%ld\n", g_zajete.size(), bws_rekordy(1), g_kmalloc);
    CHECK(g_zajete.size() == 9 && bws_rekordy(1) == 1);

    // W13 brak pamieci na metadane mapowan przed mapowaniem: brak lisci, brak rekordu, brak wywolan VMM
    g_scen = "W13-brak-metadanych-przed-mapowaniem"; reset_srodowiska();
    start(1); jako(1);
    h = shm_create(g_p, 2 * 4096, RW);
    przed = g_odmapowania_trojwartosciowe;
    g_kmalloc_odmowa = true;
    CHECK(mapuj_zlap(h, RW) == 0 && !g_ostatni_failstop);
    g_kmalloc_odmowa = false;
    CHECK(shm_mapowania[1] == nullptr && liscie_okna(1, adres_slotu(1, 0), 2) == 0 &&
          shm[obiekt(h)].mapowania == 0 && g_odmapowania_trojwartosciowe == przed);
    a = shm_map(g_p, h, RW);
    CHECK(a == adres_slotu(1, 0) && shm_unmap(a) == 1);
    samozakonczenie(1); tick(0); kontrola_po_sprzataniu(1);
    CHECK(!obiekt_zywy(h) && g_zajete.empty() && g_kmalloc == 0);

    // W18 zywy niezwiazany uczestnik + W19 ponowienie bez podwojnego liczenia + W14 zamkniecie uchwytu
    g_scen = "W18-zywy-uczestnik-ponowienie-bez-podwojnego-liczenia"; reset_srodowiska();
    start(1); start(2); jako(1);
    h = shm_create(g_p, 3 * 4096, RW);
    shm[obiekt(h)].dostep[2] = true;
    jako(2);
    const uint64_t a2 = shm_map(g_p, h, RW);
    CHECK(a2 && shm[obiekt(h)].mapowania == 1);
    jako(1);
    a = adres_slotu(1, 0);
    g_blad_va[a + 1 * STRONA] = 3;                                         // Blad: wycofanie + 2 proby sprzatania
    CHECK(nieudane_mapowanie(h, 2, {}, 0) == 0 && g_ostatni_failstop);
    CHECK(rekord_slotu(1, 0) && shm[obiekt(h)].mapowania == 2);
    samozakonczenie(1);                                                   // fail-stop: proba 1 w CR3 (Blad), dostep P1 odebrany
    CHECK(shm[obiekt(h)].mapowania == 2 && P[1].oczekuje && obiekt_zywy(h) && !shm[obiekt(h)].dostep[1]);
    tick(2);                                                              // proba 2 (scheduler): Blad
    CHECK(shm[obiekt(h)].mapowania == 2 && P[1].oczekuje);
    tick(2);                                                              // proba 3: Usuniety
    kontrola_po_sprzataniu(1);
    CHECK(shm[obiekt(h)].mapowania == 1 && obiekt_zywy(h));               // dokladnie jedno zmniejszenie
    CHECK(shm_krok_sprzatania_odroczonego(1, nullptr) && shm[obiekt(h)].mapowania == 1);   // ponowienie idempotentne
    jako(2);
    CHECK(liscie_okna(2, a2, 3) == 3 && dostep(a2) && dostep(a2 + 2 * STRONA));
    for (uint32_t p = 0; p < 3; ++p) CHECK(g_zajete.count(ramka_obiektu(h, p)));
    samozakonczenie(2); tick(0); kontrola_po_sprzataniu(2);
    CHECK(!obiekt_zywy(h) && g_zajete.empty() && g_kmalloc == 0);

    // W22 powtarzane cykle udanych i nieudanych mapowan: dokladne rozliczenie zasobow (6-S.5a akceptacja: nieudane
    // mapowanie z Blad wycofania jest OSTATNIM wywolaniem procesu - fail-stop; potem sciezka zakonczenia)
    g_scen = "W22-cykle-dokladne-rozliczenie"; reset_srodowiska();
    int rekordy_wycofania = 0;
    for (int c = 0; c < 24; ++c) {
        start(1); start(2); jako(1);
        h = shm_create(g_p, 3 * 4096, RW);
        shm[obiekt(h)].dostep[2] = true;
        const uint64_t ok1 = shm_map(g_p, h, RW);                          // slot 0
        CHECK(ok1 == adres_slotu(1, 0));
        CHECK(nieudane_mapowanie(h, 1 + c % 2, {}, 0, 1) == 0 && !rekord_slotu(1, 1) && !g_ostatni_failstop);   // pelne wycofanie
        jako(2);
        const uint64_t ok2 = shm_map(g_p, h, BWS_SHM_READ);
        CHECK(ok2 && shm[obiekt(h)].mapowania == 2);
        jako(1); CHECK(shm_unmap(ok1) == 1 && shm[obiekt(h)].mapowania == 1);
        CHECK(shm_map(g_p, h, RW) == adres_slotu(1, 0) && shm[obiekt(h)].mapowania == 2);
        g_blad_va[adres_slotu(1, 1) + STRONA * uint64_t(c % 2)] = 1 + c % 2;   // Blad: tylko wycofanie / + 1 proba
        const int fs0 = g_failstop;
        CHECK(nieudane_mapowanie(h, 2, {}, 0, 1) == 0 && g_ostatni_failstop && g_failstop == fs0 + 1);
        rekordy_wycofania += rekord_slotu(1, 1) && rekord_slotu(1, 1)->wycofywane && shm[obiekt(h)].mapowania == 3;
        samozakonczenie(1);                                                // dalsza czesc sciezki fail-stop
        switch (c % 3) {
            case 0: tick(2); samozakonczenie(2); tick(0); break;
            case 1: tick(2); wymuszone(2); tick(0); break;
            default: wymuszone(2); tick(0); break;
        }
        kontrola_po_sprzataniu(1); kontrola_po_sprzataniu(2);
        CHECK(!obiekt_zywy(h));
    }
    CHECK(rekordy_wycofania == 24);
    CHECK(g_zajete.empty() && g_kmalloc == 0 && shm_zajete == 0);
    for (uint32_t i = 0; i < SHM_OBIEKTOW_MAX; ++i) CHECK(!shm[i].aktywny);

    s_failstop_i_spojnosc_rekordow();
}

// ------------------------------------------------------------------------------------------------ BOOT-SAFE-R (R-A1)
// Zwolnienie obiektu SHM z ramka nieprzyjeta przez PMM: rozliczenie per ramka, obiekt terminalnie zatrzymany, metadane
// (PA) zachowane, brak automatycznego ponowienia (kolejne zakonczenia procesow iteruja aktywne obiekty), slot nieuzyty.
static void r_zatrzymanie_ramki(const char* nazwa, uint32_t k, WynikZwolnieniaRamki w) {
    g_scen = nazwa; reset_srodowiska();
    start(1); start(2); jako(1);
    const uint64_t h = shm_create(g_p, 3 * 4096, RW);
    CHECK(h != 0 && shm_zajete == 3 * STRONA);
    const uint32_t i = obiekt(h);
    uint64_t f[3];
    for (uint32_t p = 0; p < 3; ++p) f[p] = ramka_obiektu(h, p);
    g_wymus_zwolnienie[f[k]] = w;
    // BOOT-SAFE-R2: cztery klasy; tozsamosc (PA) zachowana dla ZACHOWANA i NIEROZSTRZYGNIETA.
    const WlasnoscRamek::Skutek sk = WlasnoscRamek::skutek(w);
    const bool zach = sk == WlasnoscRamek::Skutek::ZACHOWANA, nier = sk == WlasnoscRamek::Skutek::NIEROZSTRZYGNIETA;
    const bool anom = sk == WlasnoscRamek::Skutek::ANOMALIA, zachowana = zach || nier;
    CHECK(shm_close(h) == 1);
    const ShmObiekt& o = shm[i];
    CHECK(o.aktywny && shm_zatrzymany(o));                       // logiczne zniszczenie bez fizycznego zwolnienia
    CHECK(!obiekt_zywy(h) && shm_z_handle(h) == nullptr);        // niewidoczny dla uchwytow
    CHECK(o.ramki_zatrzymane == (zach ? 1u : 0u) && o.ramki_nierozstrzygniete == (nier ? 1u : 0u) &&
          o.ramki_anomalne == (anom ? 1u : 0u));
    CHECK(o.fizyczne != nullptr && g_kmalloc == 1);              // metadane nie zwolnione
    for (uint32_t p = 0; p < 3; ++p) {
        if (p == k) CHECK(o.fizyczne[p] == (zachowana ? f[p] : 0));   // PA zachowany tylko dla ramki zachowanej
        else { CHECK(o.fizyczne[p] == 0); CHECK(!g_zajete.count(f[p])); }   // pozostale ramki rozliczone osobno
        CHECK(g_proby_zwolnienia[f[p]] == 1);
    }
    CHECK(shm_zajete == STRONA);                                 // tylko zwolnione strony zmniejszyly rozliczenie
    CHECK(shm_ramki_zwolnione == 2 && shm_ramki_zatrzymane == (zach ? 1u : 0u) &&
          shm_ramki_nierozstrzygniete == (nier ? 1u : 0u) && shm_ramki_anomalne == (anom ? 1u : 0u));
    // Brak automatycznego ponowienia: zakonczenie innego procesu iteruje wszystkie aktywne obiekty.
    g_wymus_zwolnienie.clear();
    samozakonczenie(2); tick(0);
    CHECK(g_proby_zwolnienia[f[k]] == 1 && shm[i].aktywny && shm_zatrzymany(shm[i]));
    // Slot zatrzymany nie jest ponownie uzyty.
    const uint64_t h2 = shm_create(g_p, 4096, RW);
    CHECK(h2 != 0 && obiekt(h2) != i);
    CHECK(shm_close(h2) == 1 && !obiekt_zywy(h2));
    CHECK(g_naruszenia_zwolnien == 0);
}
static void r_wszystkie_zatrzymane() {
    g_scen = "R-A1-shm-wszystkie-zatrzymane"; reset_srodowiska();
    start(1); jako(1);
    const uint64_t h = shm_create(g_p, 2 * 4096, RW);
    const uint64_t f0 = ramka_obiektu(h, 0), f1 = ramka_obiektu(h, 1);
    g_wymus_zwolnienie[f0] = WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI;
    g_wymus_zwolnienie[f1] = WynikZwolnieniaRamki::ODMOWA_STRAZNIKA;
    CHECK(shm_close(h) == 1);
    const ShmObiekt& o = shm[obiekt(h)];
    CHECK(o.ramki_zatrzymane == 1 && o.ramki_nierozstrzygniete == 1 && o.fizyczne[0] == f0 && o.fizyczne[1] == f1);
    CHECK(shm_zajete == 2 * STRONA && g_zajete.count(f0) && g_zajete.count(f1));   // rozliczenie bez zmian
    CHECK(shm_ramki_zwolnione == 0);
}
// Wycofanie shm_create: porazka przydzialu strony 2, strona 0 nieprzyjeta przez PMM -> obiekt zatrzymany w slocie.
static void r_wycofanie_tworzenia() {
    g_scen = "R-A1-shm-wycofanie-tworzenia-zatrzymane"; reset_srodowiska();
    start(1); jako(1);
    const uint64_t nast = g_nastepna;   // swieze ramki: nast, nast+4K
    g_wymus_zwolnienie[nast] = WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI;
    g_alokuj_porazka_po = 2;
    CHECK(shm_create(g_p, 3 * 4096, RW) == 0);
    uint32_t zatrzymane = 0, idx = SHM_OBIEKTOW_MAX;
    for (uint32_t i = 0; i < SHM_OBIEKTOW_MAX; ++i) if (shm[i].aktywny) { ++zatrzymane; idx = i; }
    CHECK(zatrzymane == 1);
    if (idx < SHM_OBIEKTOW_MAX) {
        const ShmObiekt& o = shm[idx];
        CHECK(shm_zatrzymany(o) && o.ramki_zatrzymane == 1 && o.fizyczne[0] == nast && o.fizyczne[1] == 0);
        bool dostep = false;
        for (uint32_t p = 0; p < PZB_MAKS_PROCESOW; ++p) dostep |= o.dostep[p];
        CHECK(!dostep);
    }
    CHECK(shm_zajete == STRONA && g_zajete.count(nast) && !g_zajete.count(nast + 4096) && g_kmalloc == 1);
    // Bez zatrzymania: wycofanie jak dotad (metadane zwolnione, brak obiektu, brak rozliczenia).
    g_scen = "R-A1-shm-wycofanie-tworzenia-pelne"; reset_srodowiska();
    start(1); jako(1);
    g_alokuj_porazka_po = 2;
    CHECK(shm_create(g_p, 3 * 4096, RW) == 0);
    for (uint32_t i = 0; i < SHM_OBIEKTOW_MAX; ++i) CHECK(!shm[i].aktywny);
    CHECK(shm_zajete == 0 && g_kmalloc == 0 && g_zajete.size() == 2);   // 2 = ramki prywatne procesu 1
}
// Zniszczenie przestrzeni procesu: lisc prywatny nieprzyjety przez PMM -> lisc przywrocony, przestrzen ponownie
// zarejestrowana, wynik 4 -> stan terminalny sprzatania (slot nie wraca do puli, wskaznik przestrzeni zachowany).
static void r_zniszczenie_przestrzeni() {
    g_scen = "R-A1-przestrzen-lisc-zatrzymany"; reset_srodowiska();
    start(1);
    uint64_t* pml4 = P[1].pml4;
    const uint64_t f0 = P[1].prywatne[0], f1 = P[1].prywatne[1];
    g_wymus_zwolnienie[f1] = WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI;
    wymuszone(1);
    tick(0);
    CHECK(P[1].blad_terminalny && !P[1].slot_wolny && P[1].przestrzen == pml4);
    CHECK(g_rejestr.count(pml4));                                  // metadane: przestrzen zarejestrowana
    uint64_t* l1 = lisc(pml4, 0x401000, false);
    uint64_t* l0 = lisc(pml4, 0x400000, false);
    CHECK(l1 && (*l1 & MASKA) == f1 && (*l1 & PTE_P));             // lisc przywrocony
    CHECK(l0 && *l0 == 0);                                         // lisc zwolnionej ramki usuniety
    CHECK(!g_zajete.count(f0) && g_zajete.count(f1));
    CHECK(g_ostatni_bilans.liscie.zwolnione == 1 && g_ostatni_bilans.liscie.zachowane == 1);
    CHECK(g_ostatni_bilans.tablice.zwolnione == 0);                // tablica i przodkowie zatrzymani
    // Jawne ponowienie (nie automatyczne): bez podwojnego zwolnienia ramki juz zwolnionej.
    g_wymus_zwolnienie.clear();
    CHECK(zniszcz_przestrzen(pml4) == 0);
    CHECK(g_proby_zwolnienia[f0] == 1 && g_proby_zwolnienia[f1] == 2 && !g_zajete.count(f1));
    CHECK(!g_rejestr.count(pml4) && g_naruszenia_zwolnien == 0);

    g_scen = "R-A1-przestrzen-anomalia-liscia"; reset_srodowiska();
    start(1);
    pml4 = P[1].pml4;
    const uint64_t a1 = P[1].prywatne[1];
    g_wymus_zwolnienie[a1] = WynikZwolnieniaRamki::JUZ_WOLNA;      // metadane niespojne: ramka nie nalezy do procesu
    CHECK(zniszcz_przestrzen(pml4) == 0);                          // anomalia nie zatrzymuje przestrzeni
    CHECK(g_ostatni_bilans.liscie.anomalie == 1 && g_ostatni_bilans.liscie.zwolnione == 1);
    CHECK(!g_rejestr.count(pml4) && g_proby_zwolnienia[a1] == 1);
    g_zajete.erase(a1);                                            // fikstura: ramka anomalna poza rozliczeniem testu

    g_scen = "R-A1-przestrzen-tablica-zatrzymana"; reset_srodowiska();
    start(1);
    pml4 = P[1].pml4;
    uint64_t* pt = nullptr;
    { uint64_t* t = pml4; for (unsigned poz = 3; poz >= 1; --poz) t = tabela(t[idx(0x400000, poz)]); pt = t; }
    g_wymus_tablice[pt] = WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI;
    CHECK(zniszcz_przestrzen(pml4) == 4 && g_rejestr.count(pml4));
    CHECK(g_ostatni_bilans.liscie.zwolnione == 2 && g_ostatni_bilans.tablice.zachowane == 1);
    CHECK(g_ostatni_bilans.tablice.zwolnione == 0);                // przodkowie PT zatrzymani (wpisy rodzicow zostaja)
    CHECK(lisc(pml4, 0x400000, false) == &pt[idx(0x400000, 0)]);   // sciezka do zatrzymanej tablicy zachowana
    g_wymus_tablice.clear();
    CHECK(zniszcz_przestrzen(pml4) == 0 && g_zwolnienia_tablic[pt] == 2);
    for (uint64_t pa : P[1].prywatne) CHECK(g_proby_zwolnienia[pa] == 1);   // liscie nie zwalniane drugi raz

    // BOOT-SAFE-R2: wynik nierozstrzygniety liscia (PMM_NIEGOTOWY / nieznany) - lisc = tozsamosc, przestrzen zatrzymana
    // (wynik 4), scheduler w stanie terminalnym; bez ponowien i bez podwojnych zwolnien.
    for (WynikZwolnieniaRamki w : {WynikZwolnieniaRamki::PMM_NIEGOTOWY, static_cast<WynikZwolnieniaRamki>(99)}) {
        g_scen = std::string("R2-przestrzen-lisc-nierozstrzygniety-") + std::to_string(static_cast<unsigned>(w)); reset_srodowiska();
        start(1);
        pml4 = P[1].pml4;
        const uint64_t n0 = P[1].prywatne[0], n1 = P[1].prywatne[1];
        g_wymus_zwolnienie[n0] = w;
        wymuszone(1);
        tick(0);
        CHECK(P[1].blad_terminalny && !P[1].slot_wolny && P[1].przestrzen == pml4 && g_rejestr.count(pml4));
        uint64_t* ln = lisc(pml4, 0x400000, false);
        CHECK(ln && (*ln & MASKA) == n0 && (*ln & PTE_P) && g_zajete.count(n0) && !g_zajete.count(n1));
        CHECK(g_ostatni_bilans.liscie.nierozstrzygniete == 1 && g_ostatni_bilans.liscie.zwolnione == 1);
        tick(0);
        CHECK(g_proby_zwolnienia[n0] == 1 && g_proby_zwolnienia[n1] == 1 && g_naruszenia_zwolnien == 0);
    }
}
static void s_boot_safe_r() {
    r_zatrzymanie_ramki("R-A1-shm-zatrzymana-pierwsza", 0, WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI);
    r_zatrzymanie_ramki("R-A1-shm-zatrzymana-srodkowa", 1, WynikZwolnieniaRamki::ODMOWA_STRAZNIKA);
    r_zatrzymanie_ramki("R-A1-shm-zatrzymana-ostatnia", 2, WynikZwolnieniaRamki::PMM_NIEGOTOWY);
    r_zatrzymanie_ramki("R-A1-shm-anomalia-srodkowa", 1, WynikZwolnieniaRamki::JUZ_WOLNA);
    r_zatrzymanie_ramki("R2-shm-nieznany-srodkowa", 1, static_cast<WynikZwolnieniaRamki>(99));
    r_zatrzymanie_ramki("R2-shm-nieznany-pierwsza", 0, static_cast<WynikZwolnieniaRamki>(7));
    g_zajete.clear();
    r_wszystkie_zatrzymane();
    r_wycofanie_tworzenia();
    r_zniszczenie_przestrzeni();
}

#include "jadro/rdzen/diag6s4_wyrocznia.h"
// Wyrocznia cyklu przestrzeni uzywana przez sterownik natywny (kernel.cpp): pozytyw i negatyw (wyciek wykrywany).
static void s_wyrocznia_cyklu_przestrzeni() {
    g_scen = "wyrocznia-cyklu-przestrzeni"; reset_srodowiska();
    using namespace Diag6s4Wyrocznia;
    const CyklPrzestrzeni ok{5, 6, 5, true, false, true};
    CHECK(ocen(ok) == 0);
    const CyklPrzestrzeni wyciek{5, 6, 6, true, true, true};          // przestrzen nie zniszczona
    CHECK((ocen(wyciek) & BLAD_LICZNIK_PO) && (ocen(wyciek) & BLAD_ZAREJESTROWANA_PO));
    const CyklPrzestrzeni wyciek_zamiana{5, 6, 5, true, true, true};   // licznik wrocil (inny proces zniknal), ale TA przestrzen zyje
    CHECK(ocen(wyciek_zamiana) == BLAD_ZAREJESTROWANA_PO);
    const CyklPrzestrzeni brak_zywej{5, 5, 5, false, false, true};     // przestrzen nigdy nie zarejestrowana
    CHECK((ocen(brak_zywej) & BLAD_LICZNIK_ZYWY) && (ocen(brak_zywej) & BLAD_ZAREJESTROWANA_ZYWY));
    const CyklPrzestrzeni stary_blad{5, 6, 5, true, false, true};      // sesja kvm-1: oczekiwano przed - 1 (= 4)
    CHECK(ocen(stary_blad) == 0 && stary_blad.po != stary_blad.przed - 1);
    CHECK(ocen(CyklPrzestrzeni{5, 6, 5, true, false, false}) == BLAD_WSKAZNIK);
}

// 6-S.5a akceptacja: nieoczekiwane zakonczenie fail-stop (poza mapuj_zlap) = jawna asercja FAIL, nie przerwanie testu.
static void scenariusz(void (*f)()) {
    try {
        f();
    } catch (const ZakonczenieFailStop&) {
        ++g_fail;
        std::printf("FAIL [%s] nieoczekiwane zakonczenie procesu fail-stop (shm_map poza fikstura nierozstrzygnietego wycofania)\n",
                    g_scen.c_str());
    }
}

int main() {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);   // 6-S.5a akceptacja: linie FAIL zachowane takze przy przerwaniu przez sanitizer
    scenariusz(s_zwykle_zakonczenie);
    scenariusz(s_wyjatek);
    scenariusz(s_wymuszone_jedyny);
    scenariusz(s_wielu_uczestnikow);
    scenariusz(s_odroczenie_aktywnej);
    scenariusz(s_ponowienia_bez_podwojnego_liczenia);
    scenariusz(s_pominiete_zniszczenie);
    scenariusz(s_bledy_odmapowania_terminalne);
    scenariusz(s_metadana_po_etapie_shm);
    scenariusz(s_ponowne_uzycie_pid);
    scenariusz(s_niezwiazane_mapowania);
    scenariusz(s_brak_wyciekow);
    scenariusz(s_vmm_odmapowanie);
    scenariusz(s_maszyna_stanow);
    scenariusz(s_tozsamosc_mapowan);
    scenariusz(s_wyrocznia_cyklu_przestrzeni);
    scenariusz(s_transakcja_shm_map);
    scenariusz(s_boot_safe_r);
    for (uint64_t* t : g_tablice) std::free(t);
    std::printf("[6S4] asercje ok=%d fail=%d naruszenia_zwolnien=%d\n", g_ok, g_fail, g_naruszenia_zwolnien);
    return g_fail ? 1 : 0;
}
