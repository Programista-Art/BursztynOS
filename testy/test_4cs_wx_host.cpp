/*
 * Bursztyn OS - Faza 4C-S: testy hosta polityki uprawnien stron jadra (W^X w czasie wykonania, aliasy fizyczne).
 *
 * Testowany jest KOD PRODUKCYJNY (jadro/mm/obraz_jadra.h: zbuduj_uklad, zaplanuj_region_2m, zbuduj_dolne_4gib,
 * flagi_strony_bazowej, flagi_hhdm_ramki, ramka_dopuszcza_zapis, zastosuj_polityke_mapowania - te same funkcje
 * wola vmm.cpp) oraz niezalezny analizator uprawnien EFEKTYWNYCH (jadro/mm/plan_przejscia.h: PP::analizuj).
 * Oczekiwania sa liczone w tescie z granic segmentow (stale K_*), nie przez testowane funkcje.
 * Opcjonalnie: sciezka do ELF jadra - uprawnienia segmentow PT_LOAD porownane z polityka (readelf niezaleznie).
 */
#include "jadro/mm/obraz_jadra.h"
#include "jadro/mm/plan_przejscia.h"
#include "jadro/mm/kontrakt_pamieci.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace OJ = ObrazJadra;
namespace PP = PlanPrzejscia;
namespace KP = KontraktPamieci;

static int g_ok = 0, g_bledy = 0;
#define SPRAWDZ(w) do { if (w) { ++g_ok; } else { ++g_bledy; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #w); } } while (0)

// Granice segmentow (jadro produkcyjne, stale jak w test_r1a): .boot R, .text RX, .rodata R, .data/.bss RW.
constexpr uint64_t K_START = 0x100000, K_TEXT = 0x101000, K_RODATA = 0x22B000, K_DATA = 0x2AA000, K_END = 0xD6F000;
constexpr KP::SymboleObrazu SYM = {K_START, 0x100050, K_TEXT, 0x22AD70, K_RODATA, 0x2A9030, K_DATA, 0xD6ED10, K_END};
constexpr uint64_t NX = OJ::PTE_NX_BIT;

static OJ::Uklad uklad_na(uint64_t pa0) {
    const KP::OczekiwanyObraz o = KP::oczekiwany_z_symboli(SYM);
    OJ::Uklad u{};
    if (OJ::zbuduj_uklad(o.va_poczatek, o.rozmiar, pa0, o.segmenty, o.liczba_segmentow, &u) != OJ::BladUkladu::OK) u = {};
    return u;
}

// Oczekiwane uprawnienia strony okna z granic (niezaleznie od funkcji testowanych).
static bool ocz_zapis(uint64_t va) { return va >= K_DATA && va < K_END; }
static bool ocz_wyk(uint64_t va) { return va >= K_TEXT && va < K_RODATA; }

/* ---- A. Segmenty: wyprowadzenie z symboli i odrzucenie kombinacji niepoprawnych ---- */
static void test_segmenty() {
    std::printf("[4C-S] A: segmenty obrazu i kombinacje uprawnien\n");
    const KP::OczekiwanyObraz o = KP::oczekiwany_z_symboli(SYM);
    SPRAWDZ(o.liczba_segmentow == 4);
    const uint32_t ocz[4] = {OJ::ODCZYT, OJ::ODCZYT | OJ::WYKONANIE, OJ::ODCZYT, OJ::ODCZYT | OJ::ZAPIS};
    for (uint32_t i = 0; i < 4 && i < o.liczba_segmentow; ++i) SPRAWDZ(o.segmenty[i].uprawnienia == ocz[i]);
    OJ::Segment s[4];
    for (uint32_t i = 0; i < 4; ++i) s[i] = o.segmenty[i];
    OJ::Uklad u{};
    s[1].uprawnienia = OJ::ODCZYT | OJ::ZAPIS | OJ::WYKONANIE;   // kod zapisywalny
    SPRAWDZ(OJ::zbuduj_uklad(o.va_poczatek, o.rozmiar, 0x2005000, s, 4, &u) != OJ::BladUkladu::OK);
    s[1] = o.segmenty[1];
    s[2].va += 0x800;                                            // segment nie na granicy strony (wspolna strona)
    SPRAWDZ(OJ::zbuduj_uklad(o.va_poczatek, o.rozmiar, 0x2005000, s, 4, &u) != OJ::BladUkladu::OK);
    s[2] = o.segmenty[2];
    SPRAWDZ(OJ::zbuduj_uklad(o.va_poczatek, o.rozmiar, 0x2005800, s, 4, &u) != OJ::BladUkladu::OK);   // PA niewyrownany
    SPRAWDZ(OJ::zbuduj_uklad(o.va_poczatek, o.rozmiar, 0x2005000, s, 4, &u) == OJ::BladUkladu::OK);
}

/* ---- B. Ramki obrazu: zapis, HHDM, tozsamosc, granice i przepelnienie ---- */
static void test_ramki() {
    std::printf("[4C-S] B: aliasy ramek obrazu (HHDM, tozsamosc, granice)\n");
    for (uint64_t baza : {uint64_t(0x100000), uint64_t(0x2005000), uint64_t(0x3CA97000), uint64_t(0x7CD34000)}) {
        const OJ::Uklad u = uklad_na(baza);
        SPRAWDZ(u.poprawny);
        bool ok = true;
        for (uint64_t pa = baza; pa < baza + (K_END - K_START); pa += 0x1000) {
            const uint64_t va = K_START + (pa - baza);
            const uint64_t h = OJ::flagi_hhdm_ramki(u, pa, NX);
            if (((h & OJ::PTE_W) != 0) != ocz_zapis(va) || !(h & NX) || !(h & OJ::PTE_P)) ok = false;
            if (OJ::ramka_dopuszcza_zapis(u, pa) != ocz_zapis(va)) ok = false;
            // Strona okna: zapis tylko .data/.bss, wykonanie tylko .text.
            const uint64_t fo = OJ::flagi_strony_bazowej(u, OJ::PlanStrony{OJ::RodzajStrony::OKNO_OBRAZU, pa}, va, NX);
            if (((fo & OJ::PTE_W) != 0) != ocz_zapis(va) || ((fo & NX) == 0) != ocz_wyk(va)) ok = false;
        }
        SPRAWDZ(ok);
        // Granice: ramka tuz przed i tuz za podkladem - zwykly RAM (zapis dozwolony, NX).
        SPRAWDZ(OJ::ramka_dopuszcza_zapis(u, baza - 0x1000) && OJ::ramka_dopuszcza_zapis(u, baza + (K_END - K_START)));
        SPRAWDZ(OJ::flagi_hhdm_ramki(u, baza + (K_END - K_START), NX) == (OJ::PTE_P | OJ::PTE_W | NX));
        SPRAWDZ(!OJ::ramka_dopuszcza_zapis(u, baza + (K_TEXT - K_START)) && !OJ::ramka_dopuszcza_zapis(u, baza + (K_RODATA - K_START)));
        SPRAWDZ(OJ::ramka_dopuszcza_zapis(u, ~0ULL & ~0xFFFULL) && OJ::ramka_dopuszcza_zapis(u, 0));   // poza podkladem
        // Strona tozsamosciowa pod PA ramki kodu (MB2: okno == tozsamosc) nigdy nie dostaje zapisu.
        const OJ::PlanStrony p{OJ::RodzajStrony::TOZSAMOSC, baza + (K_TEXT - K_START)};
        SPRAWDZ(!(OJ::flagi_strony_bazowej(u, p, p.pa, NX) & OJ::PTE_W) && (OJ::flagi_strony_bazowej(u, p, p.pa, NX) & NX));
    }
    const OJ::Uklad pusty{};
    SPRAWDZ(OJ::ramka_dopuszcza_zapis(pusty, 0x1000));   // brak ukladu: polityka dynamiczna i tak odmawia (test D)
}

/* ---- C. Plan dolnych 4 GiB: podzial regionow, PAT/PCD, NULL, wyczerpanie puli ---- */
struct Tablice {
    alignas(4096) uint64_t pd[4][512];
    alignas(4096) uint64_t pt0[512];
    alignas(4096) uint64_t pula[8][512];
};
static void test_plan() {
    std::printf("[4C-S] C: plan dolnych 4 GiB (podzial 2 MiB, PCD/PWT, NULL, pula)\n");
    for (uint64_t baza : {uint64_t(0x100000), uint64_t(0x2100000), uint64_t(0x3CA97000)}) {
        const OJ::Uklad u = uklad_na(baza);
        // Region przecinajacy okno -> zawsze PT 4 KiB (nawet gdy podklad wyrownany do 2 MiB).
        for (uint64_t r = 0x200000; r < 0xE00000; r += 0x200000)
            SPRAWDZ(OJ::zaplanuj_region_2m(u, r).rodzaj == OJ::RodzajRegionu::TABLICA_4K);
        static Tablice t;
        std::memset(&t, 0xCC, sizeof t);
        OJ::TabliceDolne4GiB d{t.pd, t.pt0, t.pula, 8, 0};
        const bool ok = OJ::zbuduj_dolne_4gib(u, d, [&](const uint64_t* tab) -> uint64_t {
            if (tab == t.pt0) return 0x7F000000;
            for (int i = 0; i < 8; ++i) if (tab == t.pula[i]) return 0x7F100000 + 0x1000ULL * i;
            return 0;
        }, NX);
        SPRAWDZ(ok);
        SPRAWDZ(t.pt0[0] == 0);                                                       // NULL niezmapowany
        // APIC: lisc 2 MiB z PWT|PCD i NX zachowane razem.
        const uint64_t lapic = t.pd[3][(0xFEE00000ULL >> 21) & 511];
        SPRAWDZ((lapic & 0x18) == 0x18 && (lapic & NX) && (lapic & 0x80) && (lapic & OJ::MASKA_ADRESU_2M) == 0xFEE00000ULL);
        // Kazdy lisc 2 MiB tozsamosci: RW + NX, bez U.
        bool liscie = true;
        for (int g = 0; g < 4; ++g) for (int i = 0; i < 512; ++i) {
            const uint64_t e = t.pd[g][i];
            if ((e & 1) && (e & 0x80) && (!(e & NX) || (e & 4) || !(e & 2))) liscie = false;
        }
        SPRAWDZ(liscie);
        std::memset(&t, 0xCC, sizeof t);
        OJ::TabliceDolne4GiB d2{t.pd, t.pt0, t.pula, 1, 0};   // za mala pula: fail-closed
        SPRAWDZ(!OJ::zbuduj_dolne_4gib(u, d2, [&](const uint64_t* tab) -> uint64_t { return tab == t.pt0 ? 0x7F000000 : 0x7F100000; }, NX) ||
                OJ::potrzebne_tablice_pt(u) <= 1);
    }
}

/* ---- D. Polityka mapowan dynamicznych (vmm.cpp: kazde mapowanie po inicjalizacji) ---- */
static void test_polityka_dynamiczna() {
    std::printf("[4C-S] D: polityka mapowan dynamicznych (proby W+X, aliasy kodu)\n");
    const OJ::Uklad u = uklad_na(0x3CA97000);
    const uint64_t kod = 0x3CA97000 + (K_TEXT - K_START), ro = 0x3CA97000 + (K_RODATA - K_START);
    const uint64_t dane = 0x3CA97000 + (K_DATA - K_START), ram = 0x10000000;
    struct P { bool user; uint64_t pa; uint64_t f; bool ok; uint64_t ocz_nx; const char* opis; };
    const P przypadki[] = {
        {false, ram, OJ::PTE_W, true, NX, "nadzorca RW -> RW+NX"},
        {false, ram, 0, true, NX, "nadzorca R (prosba o X) -> NX wymuszone"},
        {false, kod, OJ::PTE_W, false, 0, "nadzorca W na ramke kodu -> odmowa"},
        {false, ro, OJ::PTE_W, false, 0, "nadzorca W na ramke .rodata -> odmowa"},
        {false, kod, 0, true, NX, "nadzorca R na ramke kodu -> R+NX"},
        {false, dane, OJ::PTE_W, true, NX, "nadzorca W na ramke danych -> RW+NX"},
        {true, ram, OJ::PTE_W, true, NX, "uzytkownik W -> NX"},
        {true, ram, 0, true, 0, "uzytkownik R+X (kod aplikacji) -> X zachowane"},
        {true, kod, OJ::PTE_W, false, 0, "uzytkownik W na ramke kodu jadra -> odmowa"},
    };
    for (const P& p : przypadki) {
        uint64_t f = p.f;
        const bool w = OJ::zastosuj_polityke_mapowania(&u, p.user, p.pa, &f, NX);
        const bool dobrze = w == p.ok && (!w || (f & NX) == p.ocz_nx);
        if (!dobrze) std::printf("  przypadek '%s': wynik=%d flagi=%llx\n", p.opis, int(w), (unsigned long long)f);
        SPRAWDZ(dobrze);
        if (w) SPRAWDZ(!((f & OJ::PTE_W) && !(f & NX)));   // nigdy W+X przy NX dostepnym
    }
    uint64_t f = OJ::PTE_W;
    SPRAWDZ(!OJ::zastosuj_polityke_mapowania(nullptr, false, ram, &f, NX));   // brak ukladu + zapis -> fail-closed
    f = 0;
    SPRAWDZ(OJ::zastosuj_polityke_mapowania(nullptr, false, ram, &f, NX) && (f & NX));
    SPRAWDZ(!OJ::zastosuj_polityke_mapowania(&u, false, ram, nullptr, NX));
    // Wyczerpujaco: kazda ramka podkladu x {nadzorca, uzytkownik} x {R, W}: wynik W tylko dla danych, zawsze bez W+X.
    uint32_t naruszenia = 0;
    for (uint64_t pa = 0x3CA97000; pa < 0x3CA97000 + (K_END - K_START); pa += 0x1000)
        for (int user = 0; user < 2; ++user)
            for (uint64_t fl : {uint64_t(0), OJ::PTE_W}) {
                uint64_t g = fl;
                const bool w = OJ::zastosuj_polityke_mapowania(&u, user != 0, pa, &g, NX);
                if (w && (g & OJ::PTE_W) && !ocz_zapis(K_START + (pa - 0x3CA97000))) ++naruszenia;
                if (w && (g & OJ::PTE_W) && !(g & NX)) ++naruszenia;
            }
    SPRAWDZ(naruszenia == 0);
}

/* ---- E. Analiza efektywna calej przestrzeni jadra (okno + tozsamosc + HHDM), kilka baz, kontrole negatywne ---- */
struct Pamiec {
    std::map<uint64_t, uint64_t*> tablice;
    const uint64_t* operator()(uint64_t pa) const {
        auto it = tablice.find(pa);
        return it == tablice.end() ? nullptr : it->second;
    }
};
static PP::RaportWx przestrzen(uint64_t baza, bool stary_hhdm, bool wyk_dane) {
    OJ::Uklad u = uklad_na(baza);
    if (wyk_dane) u.segmenty[3].uprawnienia |= OJ::WYKONANIE;   // mutacja: dane wykonywalne (omija walidacje)
    static Tablice t;
    static uint64_t pdp[512], pml4[512], hpdp[512], hpd[4][512], hpt[16][512];
    std::memset(&t, 0, sizeof t); std::memset(pdp, 0, sizeof pdp); std::memset(pml4, 0, sizeof pml4);
    std::memset(hpdp, 0, sizeof hpdp); std::memset(hpd, 0, sizeof hpd); std::memset(hpt, 0, sizeof hpt);
    Pamiec m;
    m.tablice[0x7E000000] = pml4; m.tablice[0x7E001000] = pdp; m.tablice[0x7F000000] = t.pt0; m.tablice[0x7E003000] = hpdp;
    for (int g = 0; g < 4; ++g) { m.tablice[0x7E010000 + 0x1000ULL * g] = t.pd[g]; m.tablice[0x7E040000 + 0x1000ULL * g] = hpd[g]; }
    for (int i = 0; i < 8; ++i) m.tablice[0x7F100000 + 0x1000ULL * i] = t.pula[i];
    for (int i = 0; i < 16; ++i) m.tablice[0x7E030000 + 0x1000ULL * i] = hpt[i];
    OJ::TabliceDolne4GiB d{t.pd, t.pt0, t.pula, 8, 0};
    SPRAWDZ(OJ::zbuduj_dolne_4gib(u, d, [&](const uint64_t* tab) -> uint64_t {
        if (tab == t.pt0) return 0x7F000000;
        for (int i = 0; i < 8; ++i) if (tab == t.pula[i]) return 0x7F100000 + 0x1000ULL * i;
        return 0;
    }, NX));
    pml4[0] = 0x7E001000 | 3;
    for (int g = 0; g < 4; ++g) pdp[g] = (0x7E010000 + 0x1000ULL * g) | 3;
    pml4[256] = 0x7E003000 | 3;
    // HHDM jak vmm.cpp: region przecinajacy podklad -> PT 4 KiB z flagi_hhdm_ramki; tu tylko regiony podkladu.
    int n = 0;
    for (uint64_t r = baza & ~0x1FFFFFULL; r < u.pa_koniec; r += 0x200000) {
        const int g = int(r >> 30), i = int((r >> 21) & 511);
        hpdp[g] = (0x7E040000 + 0x1000ULL * g) | 3;
        if (stary_hhdm) { hpd[g][i] = r | 0x83 | NX; continue; }
        for (uint64_t j = 0; j < 512; ++j) hpt[n][j] = (r + j * 0x1000) | OJ::flagi_hhdm_ramki(u, r + j * 0x1000, NX);
        hpd[g][i] = (0x7E030000 + 0x1000ULL * n) | 3;
        ++n;
    }
    std::vector<PP::Lisc> bufor(1 << 20);
    return PP::analizuj(0x7E000000, true, [&](uint64_t pa) { return m(pa); }, bufor.data(), bufor.size());
}
static void test_analiza_efektywna() {
    std::printf("[4C-S] E: analiza efektywna przestrzeni jadra (PP::analizuj)\n");
    for (uint64_t baza : {uint64_t(0x100000), uint64_t(0x2005000), uint64_t(0x3CA97000), uint64_t(0x7CD34000)}) {
        const PP::RaportWx r = przestrzen(baza, false, false);
        std::printf("  baza 0x%llx: liscie=%llu W+X=%llu aliasy=%llu user=%llu\n", (unsigned long long)baza,
                    (unsigned long long)r.liscie, (unsigned long long)r.liscie_wx, (unsigned long long)r.aliasy_wx,
                    (unsigned long long)r.liscie_user);
        SPRAWDZ(r.poprawny && r.liscie_wx == 0 && r.aliasy_wx == 0 && r.liscie_user == 0);
        SPRAWDZ(przestrzen(baza, true, false).aliasy_wx > 0);    // kontrola: stary HHDM (RW nad kodem) wykryty
        SPRAWDZ(przestrzen(baza, false, true).liscie_wx > 0);    // kontrola: dane wykonywalne wykryte
    }
}

/* ---- F. Opcjonalnie: ELF jadra (readelf) zgodny z polityka segmentow ---- */
static void test_elf(const char* sciezka) {
    if (!sciezka) { std::printf("[4C-S] F: ELF jadra - NIE URUCHOMIONO (brak sciezki)\n"); return; }
    std::printf("[4C-S] F: segmenty PT_LOAD ELF jadra vs polityka (%s)\n", sciezka);
    std::string pol = std::string("x86_64-linux-gnu-readelf -lW ") + sciezka + " | grep LOAD";
    FILE* f = popen(pol.c_str(), "r");
    SPRAWDZ(f != nullptr);
    if (!f) return;
    char linia[512];
    int n = 0;
    uint64_t poprz_koniec = 0;
    while (std::fgets(linia, sizeof linia, f)) {
        char typ[16], flg[8] = "", fl2[8] = "";
        unsigned long long off, va, pa, fs, ms;
        const int k = std::sscanf(linia, "%15s %llx %llx %llx %llx %llx %7s %7s", typ, &off, &va, &pa, &fs, &ms, flg, fl2);
        if (k < 7) continue;
        std::string fl = std::string(flg) + (k == 8 && fl2[0] != '0' ? fl2 : "");
        const bool w = fl.find('W') != std::string::npos, x = fl.find('E') != std::string::npos;
        SPRAWDZ(!(w && x));                                   // zaden segment W+X
        SPRAWDZ((va & 0xFFF) == 0 && va >= poprz_koniec);     // granice stron, bez wspolnej strony
        poprz_koniec = (va + ms + 0xFFF) & ~0xFFFULL;
        ++n;
    }
    pclose(f);
    SPRAWDZ(n == 4);
}

int main(int argc, char** argv) {
    std::printf("Bursztyn OS - testy hosta Fazy 4C-S (W^X jadra, aliasy fizyczne)\n");
    test_segmenty();
    test_ramki();
    test_plan();
    test_polityka_dynamiczna();
    test_analiza_efektywna();
    test_elf(argc > 1 ? argv[1] : nullptr);
    std::printf("[4C-S] WYNIK: sprawdzenia=%d bledy=%d\n", g_ok + g_bledy, g_bledy);
    return g_bledy ? 1 : 0;
}
