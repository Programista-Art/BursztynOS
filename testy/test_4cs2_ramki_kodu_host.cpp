/*
 * Faza 4C-S2 - test hosta cyklu zycia ramek kodu aplikacji (fizyczne W^X ramek wykonywalnych).
 *
 * Testuje PRODUKCYJNY kod: jadro/mm/ramki_kodu.h (stany, polityka mapowan, transakcje pieczetowania/odpieczetowania,
 * aktywacja regionow strefy) oraz jadro/mm/vmm_zakres.h (wypelnianie PT przy rozbiciu liscia 2 MiB - wspolne z
 * rozbij_strone_2m w vmm.cpp) i jadro/mm/obraz_jadra.h (polityka W^X jadra 4C-S - musi pozostac nienaruszona).
 * Atrapa Ops modeluje: HHDM (wspolny), mapowanie tozsamosciowe w wielu przestrzeniach (baza + klony, puste sloty),
 * liscie uzytkownika i okna obrazu pod VA == PA, TLB jednego CPU (invlpg / przeladowanie CR3) oraz wstrzykiwanie
 * bledow (alokacja tablic, brak liscia HHDM, lisc 2 MiB w jednej przestrzeni).
 * Oczekiwane wartosci sa liczone niezaleznie w tescie (nie przez wywolanie testowanej funkcji).
 */
#include "jadro/mm/ramki_kodu.h"
#include "jadro/mm/vmm_zakres.h"
#include "jadro/mm/obraz_jadra.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

using namespace RamkiKodu;

static int g_ok = 0, g_bledy = 0;
#define CHECK(c) do { if (c) { ++g_ok; } else { ++g_bledy; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static constexpr uint64_t HHDM = 0xFFFF800000000000ULL;
static constexpr uint64_t MASKA_2M_ZACH = (1ULL << 0) | (1ULL << 1) | (1ULL << 2) | (1ULL << 3) | (1ULL << 4) |
                                          (1ULL << 5) | (1ULL << 6) | (1ULL << 8) | PTE_NX;   // jak vmm.cpp
static constexpr uint64_t BAZOWE_2M = PTE_P | PTE_W | PTE_PS | PTE_NX;    // tozsamosc/HHDM RAM: RW + NX
static constexpr uint64_t DUZA_PAMIEC = 1ULL << 30;                     // RAM 1 GiB w modelu

struct Region {
    uint64_t pde = 0;               // lisc 2 MiB (PS) albo znacznik tablicy
    bool ma_pt = false;
    uint64_t pt[512] = {};
};

struct Tablice {
    std::map<uint64_t, std::unique_ptr<Region>> r;   // klucz: indeks regionu 2 MiB (VA >> 21)
    Region& region(uint64_t va) {
        auto& p = r[va >> 21];
        if (!p) p.reset(new Region());
        return *p;
    }
    void mapuj_tozsamosc_2m(uint64_t od, uint64_t do_) {
        for (uint64_t a = od; a < do_; a += REGION) region(a).pde = (a & 0x000FFFFFFFE00000ULL) | BAZOWE_2M;
    }
};

struct Atrapa {
    Tablice hhdm;                              // klucz = (va_hhdm - HHDM) >> 21
    std::vector<std::unique_ptr<Tablice>> przestrzenie;   // [0] = baza; nullptr = pusty slot rejestru
    int rozbic_do_porazki = -1;                // >= 0: tyle udanych rozbic, potem porazka
    uint64_t pa_bez_hhdm = ~0ULL;              // lisc HHDM nieobecny dla tej ramki
    size_t przestrzen_z_duza = ~size_t(0);     // w tej przestrzeni lisc tozsamosci "pozostaje 2 MiB"
    bool pomin_uniewaznienie = false;          // atrapa CPU bez invlpg (kontrola czulosci modelu TLB)
    // Faza 6 (K14): kontrolowana niespojnosc MIEDZY modyfikacja uprawnien a weryfikacja - przy uniewaznianiu
    // aliasu tozsamosci ramki niespojnosc_pa "rownolegly zapis" przywraca W w lisciu (przestrzen albo HHDM).
    uint64_t niespojnosc_pa = 0;
    size_t niespojnosc_przestrzen = ~size_t(0);
    bool niespojnosc_hhdm = false;
    // Faza 4C-S2-K15: przy uniewaznianiu VA == obcy_pa w przestrzeni obcy_przestrzen pojawia sie lisc U+W tej ramki
    // (symulacja niespojnosci wlasnosci powstalej w trakcie transakcji - po pierwszej kontroli, przed weryfikacja).
    uint64_t obcy_pa = 0;
    size_t obcy_przestrzen = ~size_t(0);
    std::vector<uint64_t> uniewaznienia;
    size_t rozbicia = 0;
    // TLB: aktywna przestrzen + zbuforowane wpisy lisci (strona 4 KiB -> wpis).
    size_t aktywna = 0;
    std::map<uint64_t, uint64_t> tlb;
    // Obserwator stanu w trakcie transakcji (wywolywany z lisc_tozsamosci).
    Metadane* m = nullptr;
    uint64_t obserwowana_pa = 0;
    int obserwacje_mapowania_wykonywalnego = 0;

    Atrapa(size_t n) {
        hhdm.mapuj_tozsamosc_2m(0, DUZA_PAMIEC);
        for (size_t i = 0; i < n; ++i) {
            przestrzenie.emplace_back(new Tablice());
            przestrzenie.back()->mapuj_tozsamosc_2m(0, DUZA_PAMIEC);
        }
    }
    // --- kontrakt Ops ---
    size_t liczba_przestrzeni() { return przestrzenie.size(); }
    uint64_t va_hhdm(uint64_t pa) { return HHDM + pa; }
    bool rozbij(Region& g) {
        if (!(g.pde & PTE_P) || g.ma_pt) return true;
        if (rozbic_do_porazki == 0) return false;
        if (rozbic_do_porazki > 0) --rozbic_do_porazki;
        VmmZakres::wypelnij_pt_z_liscia_2m(g.pde, MASKA_2M_ZACH, g.pt);   // produkcyjna logika rozbicia
        g.ma_pt = true;
        g.pde = PTE_P | PTE_W;
        ++rozbicia;
        return true;
    }
    bool rozbij_hhdm(uint64_t pa_2m) { return rozbij(hhdm.region(pa_2m)); }
    bool rozbij_tozsamosc(size_t i, uint64_t va_2m) {
        if (!przestrzenie[i]) return true;
        return rozbij(przestrzenie[i]->region(va_2m));
    }
    uint64_t* lisc_hhdm(uint64_t pa) {
        if (pa == pa_bez_hhdm) return nullptr;
        Region& g = hhdm.region(pa);
        if (!(g.pde & PTE_P) || !g.ma_pt) return nullptr;
        return &g.pt[(pa >> 12) & 511];
    }
    uint64_t* lisc_tozsamosci(size_t i, uint64_t va, bool* duza) {
        if (duza) *duza = false;
        if (m && obserwowana_pa && mapowanie_dozwolone(stan(*m, obserwowana_pa), true, false, true))
            ++obserwacje_mapowania_wykonywalnego;
        if (!przestrzenie[i]) return nullptr;
        if (i == przestrzen_z_duza) { if (duza) *duza = true; return nullptr; }
        Region& g = przestrzenie[i]->region(va);
        if (!(g.pde & PTE_P)) return nullptr;
        if (!g.ma_pt) { if (duza) *duza = true; return nullptr; }
        return &g.pt[(va >> 12) & 511];
    }
    void uniewaznij(uint64_t va) {
        if (niespojnosc_pa && va == niespojnosc_pa) {
            bool d = false;
            if (niespojnosc_przestrzen != ~size_t(0)) {
                uint64_t* t = lisc_tozsamosci(niespojnosc_przestrzen, va, &d);
                if (t) *t |= PTE_W;
            }
            if (niespojnosc_hhdm) {
                uint64_t* h = lisc_hhdm(va);
                if (h) *h |= PTE_W;
            }
        }
        if (obcy_pa && va == obcy_pa && obcy_przestrzen != ~size_t(0)) {
            bool d = false;
            uint64_t* t = lisc_tozsamosci(obcy_przestrzen, va, &d);
            if (t) *t = obcy_pa | PTE_P | PTE_U | PTE_W | PTE_NX;
            obcy_pa = 0;
        }
        uniewaznienia.push_back(va);
        if (!pomin_uniewaznienie) tlb.erase(va & ~0xFFFULL);
    }
    // --- model CPU ---
    uint64_t chodz(size_t i, uint64_t va) {
        if (va >= HHDM) {
            Region& g = hhdm.region(va - HHDM);
            if (!(g.pde & PTE_P)) return 0;
            return g.ma_pt ? g.pt[((va - HHDM) >> 12) & 511] : g.pde;
        }
        if (!przestrzenie[i]) return 0;
        Region& g = przestrzenie[i]->region(va);
        if (!(g.pde & PTE_P)) return 0;
        return g.ma_pt ? g.pt[(va >> 12) & 511] : g.pde;
    }
    bool zapis_nadzorcy(uint64_t va) {          // CR0.WP=1: zapis tylko przez wpis z W
        const uint64_t s = va & ~0xFFFULL;
        auto it = tlb.find(s);
        const uint64_t e = it != tlb.end() ? it->second : (tlb[s] = chodz(aktywna, va));
        return (e & PTE_P) && (e & PTE_W);
    }
    void przelacz(size_t i) { aktywna = i; tlb.clear(); }   // mov cr3 bez PCID: TLB nie-globalne wyczyszczone
    bool wszedzie_rw(uint64_t pa) {
        uint64_t* h = lisc_hhdm(pa);
        if (!h || !(*h & PTE_W)) return false;
        for (size_t i = 0; i < przestrzenie.size(); ++i) {
            bool d = false;
            uint64_t* t = lisc_tozsamosci(i, pa, &d);
            if (t && alias_tozsamosci(*t, pa) && !(*t & PTE_W)) return false;
        }
        return true;
    }
    bool nigdzie_w(uint64_t pa) {
        uint64_t* h = lisc_hhdm(pa);
        if (!h || (*h & PTE_W)) return false;
        for (size_t i = 0; i < przestrzenie.size(); ++i) {
            bool d = false;
            uint64_t* t = lisc_tozsamosci(i, pa, &d);
            if (d || (t && alias_tozsamosci(*t, pa) && (*t & PTE_W))) return false;
        }
        return true;
    }
    bool uniewazniono(uint64_t va) {
        for (uint64_t u : uniewaznienia) if ((u & ~0xFFFULL) == (va & ~0xFFFULL)) return true;
        return false;
    }
};

static std::unique_ptr<Metadane> nowe_metadane() {
    std::unique_ptr<Metadane> m(new Metadane());
    std::memset(m.get(), 0, sizeof(Metadane));
    return m;
}

// Ramka przygotowana jak w loaderze: region aktywny, stan INICJALIZACJA.
static bool przygotuj(Atrapa& o, Metadane& m, uint64_t pa) {
    return aktywuj_region(o, m, pa) == Wynik::OK && rozpocznij_inicjalizacje(m, pa) == Wynik::OK;
}

static void test_rozbicie_2m() {
    // Lisc 2 MiB z PAT (bit 12), PWT, PCD, A, D, G, U, NX: wszystkie 512 lisci musza zachowac translacje i atrybuty.
    const uint64_t baza = 0x40200000ULL;
    const uint64_t stary = baza | PTE_P | PTE_W | PTE_U | (1ULL << 3) | (1ULL << 4) | (1ULL << 5) | (1ULL << 6) |
                           PTE_PS | (1ULL << 8) | (1ULL << 12) | PTE_NX;
    uint64_t pt[512];
    VmmZakres::wypelnij_pt_z_liscia_2m(stary, MASKA_2M_ZACH, pt);
    bool ok = true;
    for (uint64_t i = 0; i < 512; ++i) {
        const uint64_t ocz = (baza + i * 0x1000) | PTE_P | PTE_W | PTE_U | (1ULL << 3) | (1ULL << 4) | (1ULL << 5) |
                             (1ULL << 6) | (1ULL << 7) /* PAT 4K */ | (1ULL << 8) | PTE_NX;
        if (pt[i] != ocz) ok = false;
    }
    CHECK(ok);
    // Bez PAT: bit 7 liscia 4 KiB (PAT) nie moze sie pojawic (PS 2 MiB nie przecieka).
    VmmZakres::wypelnij_pt_z_liscia_2m(baza | PTE_P | PTE_PS | PTE_NX, MASKA_2M_ZACH, pt);
    CHECK(pt[0] == (baza | PTE_P | PTE_NX) && pt[511] == ((baza + 511 * 0x1000) | PTE_P | PTE_NX));
    CHECK((pt[7] & (1ULL << 7)) == 0);
}

static void test_przejscia() {
    Atrapa o(3);
    auto m = nowe_metadane();
    const uint64_t pa = 0x01234000ULL;
    CHECK(stan(*m, pa) == Stan::ZWYKLA);
    CHECK(rozpocznij_inicjalizacje(*m, pa) == Wynik::POZA_STREFA);      // region nieaktywny
    CHECK(pieczetuj(o, *m, pa) == Wynik::POZA_STREFA);
    CHECK(aktywuj_region(o, *m, pa) == Wynik::OK);
    CHECK(m->liczba_regionow == 1 && m->st.aktywacje_regionow == 1);
    CHECK(aktywuj_region(o, *m, pa + 0x1000) == Wynik::OK && m->liczba_regionow == 1);   // idempotentne
    // Niedozwolone przejscia z ZWYKLA.
    CHECK(pieczetuj(o, *m, pa) == Wynik::STAN);
    CHECK(odpieczetuj(o, *m, pa) == Wynik::STAN);
    CHECK(porzuc_inicjalizacje(*m, pa) == Wynik::STAN);
    CHECK(dodaj_odwolanie(*m, pa) == Wynik::STAN);
    // ZWYKLA -> INICJALIZACJA
    CHECK(rozpocznij_inicjalizacje(*m, pa) == Wynik::OK && stan(*m, pa) == Stan::INICJALIZACJA);
    CHECK(rozpocznij_inicjalizacje(*m, pa) == Wynik::STAN);
    CHECK(odpieczetuj(o, *m, pa) == Wynik::STAN);
    CHECK(dodaj_odwolanie(*m, pa) == Wynik::STAN);
    CHECK(!zwolnienie_do_pmm_dozwolone(*m, pa));
    // Inicjalizacja: zapisywalna przez wszystkie aliasy nadzorcy, nigdzie niewykonywalna (NX w HHDM i tozsamosci).
    CHECK(o.wszedzie_rw(pa));
    CHECK((*o.lisc_hhdm(pa) & PTE_NX) != 0);
    CHECK(!mapowanie_dozwolone(Stan::INICJALIZACJA, true, false, true));
    // INICJALIZACJA -> ZWYKLA (porzucenie)
    CHECK(porzuc_inicjalizacje(*m, pa) == Wynik::OK && stan(*m, pa) == Stan::ZWYKLA && zwolnienie_do_pmm_dozwolone(*m, pa));
    // Pelny cykl.
    CHECK(rozpocznij_inicjalizacje(*m, pa) == Wynik::OK);
    o.m = m.get();
    o.obserwowana_pa = pa;
    CHECK(pieczetuj(o, *m, pa) == Wynik::OK);
    CHECK(o.obserwacje_mapowania_wykonywalnego == 0);   // w trakcie PIECZETOWANIE polityka nie dopuszcza U+X
    o.obserwowana_pa = 0;
    CHECK(stan(*m, pa) == Stan::ZAPIECZETOWANA && odwolania(*m, pa) == 0);
    CHECK(o.nigdzie_w(pa));
    CHECK(o.uniewazniono(HHDM + pa) && o.uniewazniono(pa));
    CHECK(pieczetuj(o, *m, pa) == Wynik::STAN);               // podwojne pieczetowanie
    CHECK(porzuc_inicjalizacje(*m, pa) == Wynik::STAN);
    CHECK(rozpocznij_inicjalizacje(*m, pa) == Wynik::STAN);
    CHECK(!zwolnienie_do_pmm_dozwolone(*m, pa));
    CHECK(dodaj_odwolanie(*m, pa) == Wynik::OK && odwolania(*m, pa) == 1);
    CHECK(odpieczetuj(o, *m, pa) == Wynik::ODWOLANIA);       // przedwczesne przywrocenie zapisu
    CHECK(o.nigdzie_w(pa) && stan(*m, pa) == Stan::ZAPIECZETOWANA);
    uint8_t zostalo = 9;
    CHECK(usun_odwolanie(*m, pa, &zostalo) == Wynik::OK && zostalo == 0);
    CHECK(usun_odwolanie(*m, pa, &zostalo) == Wynik::ODWOLANIA);   // podwojne zwolnienie odwolania
    o.uniewaznienia.clear();
    CHECK(odpieczetuj(o, *m, pa) == Wynik::OK);
    CHECK(stan(*m, pa) == Stan::ZWYKLA && *wpis(*m, pa) == 0 && zwolnienie_do_pmm_dozwolone(*m, pa));
    CHECK(o.wszedzie_rw(pa));
    CHECK(o.uniewazniono(HHDM + pa) && o.uniewazniono(pa));
    CHECK(odpieczetuj(o, *m, pa) == Wynik::STAN);             // podwojne odpieczetowanie
    CHECK(m->st.pieczecie == 1 && m->st.odpieczetowania == 1 && m->st.zapieczetowane_teraz == 0);
}

static void test_polityka() {
    // Kazda kombinacja (stan, user, zapis, wykonanie) - oczekiwania zapisane recznie.
    struct P { Stan s; bool u, w, x, ocz; };
    const P tab[] = {
        {Stan::ZWYKLA, false, false, false, true}, {Stan::ZWYKLA, false, true, false, true},
        {Stan::ZWYKLA, true, true, false, true},   {Stan::ZWYKLA, true, false, false, true},
        {Stan::ZWYKLA, true, false, true, false},  {Stan::ZWYKLA, true, true, true, false},
        {Stan::ZAPIECZETOWANA, true, false, true, true},
        {Stan::ZAPIECZETOWANA, true, true, true, false},    // W+X uzytkownika
        {Stan::ZAPIECZETOWANA, true, true, false, false},   // zapisywalny alias w innym procesie
        {Stan::ZAPIECZETOWANA, true, false, false, false},  // nieliczony alias RO uzytkownika
        {Stan::ZAPIECZETOWANA, false, true, false, false},  // okno tymczasowe / HHDM / tozsamosc z W
        {Stan::ZAPIECZETOWANA, false, false, false, false}, // nieliczony alias RO nadzorcy
    };
    for (const P& p : tab) CHECK(mapowanie_dozwolone(p.s, p.u, p.w, p.x) == p.ocz);
    for (Stan s : {Stan::INICJALIZACJA, Stan::PIECZETOWANIE, Stan::ODPIECZETOWYWANIE, Stan::KWARANTANNA})
        for (int k = 0; k < 8; ++k) CHECK(!mapowanie_dozwolone(s, k & 1, k & 2, k & 4));
}

static void test_aliasy_niebedace_tozsamoscia() {
    // Przestrzen 1: pod VA == PA stoi strona UZYTKOWNIKA (BUR v1 pod RING3_BASE) - nie jest aliasem, nie wolno jej
    // zmieniac. Przestrzen 2: pod VA == PA stoi okno obrazu jadra (inna PA) - tez nie alias. Slot 3 pusty.
    Atrapa o(4);
    o.przestrzenie[3].reset();
    auto m = nowe_metadane();
    const uint64_t pa = 0x01001000ULL;
    CHECK(przygotuj(o, *m, pa));
    bool d = false;
    uint64_t* u = o.lisc_tozsamosci(1, pa, &d);
    *u = 0x7777000ULL | PTE_P | PTE_W | PTE_U | PTE_NX;
    const uint64_t u_przed = *u;
    uint64_t* w = o.lisc_tozsamosci(2, pa, &d);
    *w = 0x00200000ULL | PTE_P;   // RX okno obrazu (inna PA)
    const uint64_t w_przed = *w;
    CHECK(pieczetuj(o, *m, pa) == Wynik::OK);
    CHECK(*u == u_przed && *w == w_przed);
    CHECK(o.nigdzie_w(pa));
    CHECK(dodaj_odwolanie(*m, pa) == Wynik::OK);
    uint8_t z = 0;
    CHECK(usun_odwolanie(*m, pa, &z) == Wynik::OK && odpieczetuj(o, *m, pa) == Wynik::OK);
    CHECK(*u == u_przed && *w == w_przed);    // odpieczetowanie tez nie dotyka cudzych lisci
}

static void test_tlb() {
    // Wpis HHDM zbuforowany w TLB w trakcie inicjalizacji (loader pisze przez HHDM) musi zniknac po pieczetowaniu.
    Atrapa o(2);
    auto m = nowe_metadane();
    const uint64_t pa = 0x02003000ULL;
    CHECK(przygotuj(o, *m, pa));
    o.przelacz(0);
    CHECK(o.zapis_nadzorcy(HHDM + pa));    // inicjalizacja: zapis dozwolony, wpis trafia do TLB
    CHECK(o.zapis_nadzorcy(pa));            // alias tozsamosci tez
    CHECK(pieczetuj(o, *m, pa) == Wynik::OK);
    CHECK(!o.zapis_nadzorcy(HHDM + pa));
    CHECK(!o.zapis_nadzorcy(pa));
    o.przelacz(1);                           // inna przestrzen (klon): po przeladowaniu CR3
    CHECK(!o.zapis_nadzorcy(HHDM + pa) && !o.zapis_nadzorcy(pa));
    // Kontrola czulosci modelu: CPU bez invlpg zachowuje nieaktualny wpis zapisywalny.
    Atrapa o2(1);
    auto m2 = nowe_metadane();
    CHECK(przygotuj(o2, *m2, pa));
    o2.pomin_uniewaznienie = true;
    CHECK(o2.zapis_nadzorcy(HHDM + pa));
    CHECK(pieczetuj(o2, *m2, pa) == Wynik::OK);
    CHECK(o2.zapis_nadzorcy(HHDM + pa));     // stary wpis TLB: oczekiwane bez uniewaznienia
}

static void test_aktywacja_i_rozbicia() {
    Atrapa o(3);
    auto m = nowe_metadane();
    const uint64_t pa = 0x03005000ULL;
    // Porazka alokacji przy rozbiciu w przestrzeni 2: region nieaktywny, rozbicia neutralne (PA/uprawnienia bez zmian).
    o.rozbic_do_porazki = 2;   // HHDM + przestrzen 0 udane, przestrzen 1 udana? (2 udane: HHDM, p0) -> p1 porazka
    CHECK(aktywuj_region(o, *m, pa) == Wynik::ALOKACJA);
    CHECK(!region_aktywny(*m, pa) && m->liczba_regionow == 0);
    CHECK(rozpocznij_inicjalizacje(*m, pa) == Wynik::POZA_STREFA);
    // Neutralnosc: kazdy lisc (rozbity albo nie) mapuje ta sama PA z RW+NX.
    for (size_t i = 0; i < 3; ++i) {
        const uint64_t e = o.chodz(i, pa);
        CHECK((e & PTE_P) && (e & PTE_W) && (e & PTE_NX));
        const uint64_t ocz_pa = (e & PTE_PS) ? (pa & ~(REGION - 1)) : (pa & ~0xFFFULL);
        CHECK((e & MASKA_ADRESU & ~((e & PTE_PS) ? (REGION - 1) : 0)) == ocz_pa);
    }
    o.rozbic_do_porazki = -1;
    CHECK(aktywuj_region(o, *m, pa) == Wynik::OK && m->liczba_regionow == 1);
    const size_t rozbicia = o.rozbicia;
    CHECK(rozbicia == 4);                    // HHDM + 3 przestrzenie, kazda dokladnie raz
    CHECK(aktywuj_region(o, *m, pa) == Wynik::OK && o.rozbicia == rozbicia);   // brak ponownych rozbic
    // Rozbicie zachowuje translacje calego regionu.
    bool d = false;
    for (uint64_t j = 0; j < 512; j += 37) {
        const uint64_t a = (pa & ~(REGION - 1)) + j * 0x1000;
        CHECK((*o.lisc_hhdm(a) & MASKA_ADRESU) == a);
        CHECK((*o.lisc_tozsamosci(2, a, &d) & MASKA_ADRESU) == a);
    }
    // Wyczerpanie metadanych: dokladnie MAKS_REGIONOW regionow.
    auto m2 = nowe_metadane();
    Atrapa o2(1);
    for (size_t k = 0; k < MAKS_REGIONOW; ++k) CHECK(aktywuj_region(o2, *m2, 0x00400000ULL + k * REGION) == Wynik::OK);
    CHECK(aktywuj_region(o2, *m2, 0x00400000ULL + MAKS_REGIONOW * REGION) == Wynik::STREFA_PELNA);
    CHECK(m2->liczba_regionow == MAKS_REGIONOW);
    CHECK(region_aktywny(*m2, 0x00400000ULL) && !region_aktywny(*m2, 0x00400000ULL + MAKS_REGIONOW * REGION));
}

static void test_wycofanie() {
    // 1. Lisc 2 MiB w przestrzeni 2 (np. klon bez rozbicia) - porazka po zmianie HHDM i przestrzeni 0..1.
    Atrapa o(4);
    auto m = nowe_metadane();
    const uint64_t pa = 0x04007000ULL;
    CHECK(przygotuj(o, *m, pa));
    o.przestrzen_z_duza = 2;
    o.przelacz(0);
    CHECK(o.zapis_nadzorcy(HHDM + pa));
    CHECK(pieczetuj(o, *m, pa) == Wynik::DUZA_STRONA);
    o.przestrzen_z_duza = ~size_t(0);
    CHECK(stan(*m, pa) == Stan::INICJALIZACJA && odwolania(*m, pa) == 0);
    CHECK(o.wszedzie_rw(pa));               // pelne wycofanie: wszystkie aliasy znowu RW
    CHECK(o.zapis_nadzorcy(HHDM + pa));     // i TLB nie trzyma wpisu z okresu transakcji
    CHECK(m->st.porazki_pieczetowania == 1 && m->st.zapieczetowane_teraz == 0);
    CHECK(pieczetuj(o, *m, pa) == Wynik::OK);   // ponowna proba po usunieciu przyczyny
    // 2. Brak liscia HHDM: nic nie zmienione.
    auto m2 = nowe_metadane();
    Atrapa o2(2);
    const uint64_t pb = 0x05009000ULL;
    CHECK(przygotuj(o2, *m2, pb));
    o2.pa_bez_hhdm = pb;
    CHECK(pieczetuj(o2, *m2, pb) == Wynik::HHDM);
    CHECK(stan(*m2, pb) == Stan::INICJALIZACJA);
    o2.pa_bez_hhdm = ~0ULL;
    CHECK(o2.wszedzie_rw(pb));
    // 3. Odpieczetowanie z niespojnym HHDM: kwarantanna, ramka nie wraca do PMM.
    CHECK(pieczetuj(o2, *m2, pb) == Wynik::OK);
    o2.pa_bez_hhdm = pb;
    CHECK(odpieczetuj(o2, *m2, pb) == Wynik::HHDM);
    CHECK(stan(*m2, pb) == Stan::KWARANTANNA && !zwolnienie_do_pmm_dozwolone(*m2, pb));
    CHECK(rozpocznij_inicjalizacje(*m2, pb) == Wynik::STAN && pieczetuj(o2, *m2, pb) == Wynik::STAN);
    CHECK(m2->st.kwarantanna == 1);
}

static void test_wspoldzielenie_i_procesy() {
    // Ramka kodu wspoldzielona przez dwa procesy: zapis odebrany do ostatniego odwolania.
    Atrapa o(3);
    auto m = nowe_metadane();
    const uint64_t pa = 0x06001000ULL;
    CHECK(przygotuj(o, *m, pa) && pieczetuj(o, *m, pa) == Wynik::OK);
    CHECK(dodaj_odwolanie(*m, pa) == Wynik::OK);            // proces A
    CHECK(!mapowanie_dozwolone(stan(*m, pa), true, true, false));   // proces B: zapisywalny alias uzytkownika
    CHECK(dodaj_odwolanie(*m, pa) == Wynik::OK && odwolania(*m, pa) == 2);   // proces B: U+X
    uint8_t z = 0;
    CHECK(usun_odwolanie(*m, pa, &z) == Wynik::OK && z == 1);
    CHECK(odpieczetuj(o, *m, pa) == Wynik::ODWOLANIA && o.nigdzie_w(pa));
    CHECK(usun_odwolanie(*m, pa, &z) == Wynik::OK && z == 0);
    CHECK(odpieczetuj(o, *m, pa) == Wynik::OK && o.wszedzie_rw(pa));
    // Przepelnienie licznika odwolan.
    CHECK(rozpocznij_inicjalizacje(*m, pa) == Wynik::OK && pieczetuj(o, *m, pa) == Wynik::OK);
    for (int k = 0; k < MAKS_ODWOLAN; ++k) CHECK(dodaj_odwolanie(*m, pa) == Wynik::OK);
    CHECK(dodaj_odwolanie(*m, pa) == Wynik::ODWOLANIA && odwolania(*m, pa) == MAKS_ODWOLAN);
    for (int k = 0; k < MAKS_ODWOLAN; ++k) CHECK(usun_odwolanie(*m, pa, &z) == Wynik::OK);
    CHECK(odpieczetuj(o, *m, pa) == Wynik::OK);

    // Porazka ladowania / anulowanie procesu w polowie: ramki w roznych stanach -> sprzatanie jak w loaderze/VMM.
    const uint64_t r[4] = {0x06002000ULL, 0x06003000ULL, 0x06004000ULL, 0x06005000ULL};
    for (uint64_t a : r) CHECK(przygotuj(o, *m, a));
    CHECK(pieczetuj(o, *m, r[0]) == Wynik::OK && dodaj_odwolanie(*m, r[0]) == Wynik::OK);   // zmapowana
    CHECK(pieczetuj(o, *m, r[1]) == Wynik::OK && dodaj_odwolanie(*m, r[1]) == Wynik::OK);   // zmapowana
    CHECK(pieczetuj(o, *m, r[2]) == Wynik::OK);   // zapieczetowana, mapowanie nieudane
    // r[3]: INICJALIZACJA (blad podczas wypelniania)
    // VmmZwolnijRamkeKodu: r[3] porzucenie, r[2] odpieczetowanie (licznik 0). r[0], r[1]: niszczenie przestrzeni.
    CHECK(porzuc_inicjalizacje(*m, r[3]) == Wynik::OK);
    CHECK(odpieczetuj(o, *m, r[2]) == Wynik::OK);
    CHECK(odpieczetuj(o, *m, r[0]) == Wynik::ODWOLANIA);   // VmmZwolnijRamkeKodu musi odmowic zmapowanej ramce
    for (uint64_t a : {r[0], r[1]}) {
        CHECK(usun_odwolanie(*m, a, &z) == Wynik::OK && z == 0);
        CHECK(odpieczetuj(o, *m, a) == Wynik::OK);
    }
    for (uint64_t a : r) CHECK(stan(*m, a) == Stan::ZWYKLA && zwolnienie_do_pmm_dozwolone(*m, a) && o.wszedzie_rw(a));
    CHECK(m->st.zapieczetowane_teraz == 0);
}

static void test_ponowne_uzycie() {
    // 1000 cykli: ta sama ramka, brak przyrostu metadanych i rozbic; po kazdym cyklu stan i bajt czyste.
    Atrapa o(5);
    auto m = nowe_metadane();
    const uint64_t pa = 0x07000000ULL;
    CHECK(aktywuj_region(o, *m, pa) == Wynik::OK);
    const size_t rozbicia = o.rozbicia;
    bool ok = true;
    for (int c = 0; c < 1000; ++c) {
        uint8_t z = 0;
        ok &= rozpocznij_inicjalizacje(*m, pa) == Wynik::OK;
        ok &= pieczetuj(o, *m, pa) == Wynik::OK;
        ok &= dodaj_odwolanie(*m, pa) == Wynik::OK;
        ok &= usun_odwolanie(*m, pa, &z) == Wynik::OK && z == 0;
        ok &= odpieczetuj(o, *m, pa) == Wynik::OK;
        ok &= *wpis(*m, pa) == 0 && o.wszedzie_rw(pa);
        o.uniewaznienia.clear();
    }
    CHECK(ok);
    CHECK(o.rozbicia == rozbicia && m->liczba_regionow == 1 && m->st.aktywacje_regionow == 1);
    CHECK(m->st.pieczecie == 1000 && m->st.odpieczetowania == 1000 && m->st.zapieczetowane_teraz == 0);
    // Nieaktualne metadane wolnej ramki (symulacja bledu): rozpoczecie inicjalizacji odrzucone.
    *wpis(*m, pa + 0x1000) = bajt(Stan::ZAPIECZETOWANA, 1);
    CHECK(rozpocznij_inicjalizacje(*m, pa + 0x1000) == Wynik::STAN);
}

static void test_argumenty() {
    Atrapa o(1);
    auto m = nowe_metadane();
    const uint64_t zle[] = {0x1001ULL, LIMIT_PA, LIMIT_PA + 0x1000ULL, ~0ULL & ~0xFFFULL, ~0ULL};
    for (uint64_t zly : zle) {
        CHECK(aktywuj_region(o, *m, zly) == Wynik::ARGUMENT);
        CHECK(rozpocznij_inicjalizacje(*m, zly) == Wynik::ARGUMENT);
        CHECK(pieczetuj(o, *m, zly) == Wynik::ARGUMENT);
        CHECK(odpieczetuj(o, *m, zly) == Wynik::ARGUMENT);
        CHECK(stan(*m, zly) == Stan::ZWYKLA && wpis(*m, zly) == nullptr);
    }
    CHECK(m->liczba_regionow == 0);
    // Ostatni region ponizej 4 GiB jest poprawny (granica bez przepelnienia).
    CHECK(aktywuj_region(o, *m, LIMIT_PA - 0x1000) == Wynik::OK);
    CHECK(rozpocznij_inicjalizacje(*m, LIMIT_PA - 0x1000) == Wynik::OK);
}

static void test_wx_jadra_bez_zmian() {
    // Polityka 4C-S (obraz_jadra.h) musi nadal odrzucac zapisywalny alias ramek kodu jadra niezaleznie od strefy kodu.
    namespace OJ = ObrazJadra;
    OJ::Segment s[3] = {{0x100000, 0x200000, 0x1F0000, OJ::ODCZYT | OJ::WYKONANIE, 0},
                    {0x300000, 0x100000, 0x100000, OJ::ODCZYT, 0},
                    {0x400000, 0x100000, 0x100000, OJ::ODCZYT | OJ::ZAPIS, 0}};
    OJ::Uklad u{};
    CHECK(OJ::zbuduj_uklad(0x100000, 0x400000, 0x7000000, s, 3, &u) == OJ::BladUkladu::OK);
    uint64_t f = PTE_P | PTE_W;
    CHECK(!OJ::zastosuj_polityke_mapowania(&u, false, 0x7000000, &f, OJ::PTE_NX_BIT));   // tekst jadra przez alias z W
    f = PTE_P | PTE_W;
    CHECK(OJ::zastosuj_polityke_mapowania(&u, false, 0x7300000, &f, OJ::PTE_NX_BIT) && (f & OJ::PTE_NX_BIT));   // .data: RW+NX
    // Strefa kodu nie luzuje polityki jadra: ramka ZWYKLA spoza obrazu z W dla nadzorcy dozwolona tylko gdy obie
    // polityki sie zgadzaja (vmm.cpp: OJ::zastosuj_polityke_mapowania && mapowanie_dozwolone).
    f = PTE_P | PTE_W;
    CHECK(OJ::zastosuj_polityke_mapowania(&u, false, 0x9000000, &f, OJ::PTE_NX_BIT) &&
          mapowanie_dozwolone(Stan::ZWYKLA, false, true, false));
    CHECK(!mapowanie_dozwolone(Stan::ZAPIECZETOWANA, false, true, false));
    CHECK(OJ::flagi_hhdm_ramki(u, 0x7000000, OJ::PTE_NX_BIT) == (PTE_P | OJ::PTE_NX_BIT));    // HHDM tekstu jadra: R+NX
}

// Faza 6, luka K14: niespojnosc wstrzyknieta miedzy modyfikacja uprawnien a weryfikacja. Weryfikacja ponownym
// spacerem MUSI ja wykryc (WERYFIKACJA), wycofac (wszystkie aliasy RW, stan INICJALIZACJA) i nie dopuscic U+X.
static void test_k14_niespojnosc_przed_weryfikacja() {
    for (int wariant = 0; wariant < 3; ++wariant) {
        Atrapa o(3);
        auto m = nowe_metadane();
        const uint64_t pa = 0x03005000ULL + uint64_t(wariant) * 0x1000;
        CHECK(przygotuj(o, *m, pa));
        o.niespojnosc_pa = pa;
        if (wariant == 0) o.niespojnosc_przestrzen = 0;          // baza
        if (wariant == 1) o.niespojnosc_przestrzen = 2;          // klon
        if (wariant == 2) o.niespojnosc_hhdm = true;             // HHDM
        CHECK(pieczetuj(o, *m, pa) == Wynik::WERYFIKACJA);
        CHECK(stan(*m, pa) == Stan::INICJALIZACJA);
        CHECK(!mapowanie_dozwolone(stan(*m, pa), true, false, true));
        CHECK(o.wszedzie_rw(pa));
        CHECK(m->st.porazki_pieczetowania == 1 && m->st.pieczecie == 0 && m->st.zapieczetowane_teraz == 0);
        // Po usunieciu niespojnosci ponowna proba konczy sie sukcesem (transakcja nie zostawia stanu posredniego).
        o.niespojnosc_pa = 0;
        CHECK(pieczetuj(o, *m, pa) == Wynik::OK && o.nigdzie_w(pa));
    }
}

// Faza 6, luka K15: lisc UZYTKOWNIKA pod VA liczbowo rownym PA zapieczetowanej ramki. (a) niezwiazany (inna PA) i
// (b) wskazujacy TE SAMA ramke (U, z W i bez W) - ani pieczetowanie, ani odpieczetowanie, ani wycofanie nie moga go
// zmienic (to nie jest alias nadzorcy).
/*
 * K15 (Faza 4C-S2-K15, zmiana oczekiwan): lisc U pod VA == PA zapieczetowywanej ramki.
 *  - ta_sama=0 (lisc wskazuje INNA ramke): niezwiazany - pieczetowanie, odpieczetowanie i wycofanie go nie dotykaja;
 *  - ta_sama=1 (lisc wskazuje TE SAMA ramke, U+W+NX / U / U+W): DAWNIEJ oczekiwano OK (niebezpieczny sukces: ramka
 *    publikowana jako wykonywalna przy zachowanym aliasie uzytkownika). TERAZ: ALIAS_OBCY, KWARANTANNA, zadna zmiana
 *    tablic (odmowa przed modyfikacja), brak zwrotu do PMM, lisc nietkniety.
 * Kazda przestrzen (baza, klony) jest sprawdzana osobno.
 */
static void test_k15_lisc_uzytkownika_pod_va_rowne_pa() {
    const uint64_t warianty[3] = {PTE_P | PTE_U | PTE_W | PTE_NX, PTE_P | PTE_U, PTE_P | PTE_U | PTE_W};
    for (size_t gdzie = 0; gdzie < 3; ++gdzie) {
        for (int w = 0; w < 3; ++w) {
            for (int ta_sama = 0; ta_sama < 2; ++ta_sama) {
                Atrapa o(3);
                auto m = nowe_metadane();
                const uint64_t pa = 0x04007000ULL;
                CHECK(przygotuj(o, *m, pa));
                bool d = false;
                uint64_t* u = o.lisc_tozsamosci(gdzie, pa, &d);
                *u = (ta_sama ? pa : 0x0BAD0000ULL) | warianty[w];
                const uint64_t przed = *u;
                if (ta_sama) {
                    const size_t uniew = o.uniewaznienia.size();
                    CHECK(pieczetuj(o, *m, pa) == Wynik::ALIAS_OBCY);
                    CHECK(stan(*m, pa) == Stan::KWARANTANNA);
                    CHECK(*u == przed);
                    CHECK(o.wszedzie_rw(pa));                         // odmowa PRZED modyfikacja aliasow nadzorcy
                    CHECK(o.uniewaznienia.size() == uniew);
                    CHECK(!zwolnienie_do_pmm_dozwolone(*m, pa));
                    CHECK(porzuc_inicjalizacje(*m, pa) == Wynik::STAN);
                    CHECK(rozpocznij_inicjalizacje(*m, pa) == Wynik::STAN);
                    CHECK(dodaj_odwolanie(*m, pa) == Wynik::STAN);
                    CHECK(!mapowanie_dozwolone(stan(*m, pa), true, false, true));
                    CHECK(m->st.kwarantanna == 1 && m->st.porazki_pieczetowania == 1 && m->st.pieczecie == 0);
                    continue;
                }
                CHECK(pieczetuj(o, *m, pa) == Wynik::OK);
                CHECK(*u == przed);
                CHECK(dodaj_odwolanie(*m, pa) == Wynik::OK);
                uint8_t z = 0;
                CHECK(usun_odwolanie(*m, pa, &z) == Wynik::OK && z == 0);
                CHECK(odpieczetuj(o, *m, pa) == Wynik::OK);
                CHECK(*u == przed);
                // Wycofanie (porazka weryfikacji w innej przestrzeni) tez nie dotyka niezwiazanego liscia.
                CHECK(rozpocznij_inicjalizacje(*m, pa) == Wynik::OK);
                o.niespojnosc_pa = pa;
                o.niespojnosc_przestrzen = (gdzie + 1) % 3;
                CHECK(pieczetuj(o, *m, pa) == Wynik::WERYFIKACJA);
                CHECK(*u == przed);
                CHECK(stan(*m, pa) == Stan::INICJALIZACJA);
            }
        }
    }
}

/* Uprawnienia efektywne x86-64: U i W tylko gdy ustawione na KAZDYM poziomie (tu: PDE atrapy + lisc). */
static bool efektywnie(uint64_t pde, uint64_t lisc, uint64_t bit) { return (pde & bit) && (lisc & bit); }

/* K15: klasyfikacja nie zalezy od uprawnien rodzicow - kazdy lisc U tej ramki jest odrzucany, kanoniczny alias
 * nadzorcy (U=0 w lisciu) jest zabezpieczany niezaleznie od U rodzica. */
static void test_k15_uprawnienia_efektywne() {
    const uint64_t pa = 0x04009000ULL;
    const uint64_t rodzice[3] = {PTE_P | PTE_W | PTE_U, PTE_P | PTE_W, PTE_P | PTE_U};   // U+W, bez U, bez W
    for (int r = 0; r < 3; ++r) {
        // (a) lisc U+W tej ramki: efektywnie uzytkownik zapisywalny / nadzorca zapisywalny / uzytkownik tylko odczyt.
        {
            Atrapa o(2);
            auto m = nowe_metadane();
            CHECK(przygotuj(o, *m, pa));
            Region& g = o.przestrzenie[1]->region(pa);
            g.pde = rodzice[r];
            uint64_t* u = &g.pt[(pa >> 12) & 511];
            *u = pa | PTE_P | PTE_U | PTE_W | PTE_NX;
            const bool ef_w = efektywnie(g.pde, *u, PTE_W), ef_u = efektywnie(g.pde, *u, PTE_U);
            CHECK(ef_w == (r != 2) && ef_u == (r != 1));
            CHECK(pieczetuj(o, *m, pa) == Wynik::ALIAS_OBCY);
            CHECK(stan(*m, pa) == Stan::KWARANTANNA && !zwolnienie_do_pmm_dozwolone(*m, pa));
            CHECK(*u == (pa | PTE_P | PTE_U | PTE_W | PTE_NX));
        }
        // (b) kanoniczny alias nadzorcy (U=0, W=1) pod rodzicem z U albo bez: W zdjete, OK, efektywnie bez W.
        {
            Atrapa o(2);
            auto m = nowe_metadane();
            CHECK(przygotuj(o, *m, pa));
            Region& g = o.przestrzenie[1]->region(pa);
            g.pde = rodzice[r];
            uint64_t* t = &g.pt[(pa >> 12) & 511];
            CHECK((*t & PTE_U) == 0 && (*t & PTE_W) && (*t & MASKA_ADRESU) == pa);
            CHECK(pieczetuj(o, *m, pa) == Wynik::OK);
            CHECK(!efektywnie(g.pde, *t, PTE_W) && !efektywnie(g.pde, *t, PTE_U));
            CHECK(o.nigdzie_w(pa));
        }
    }
}

/* K15: wlasciwe pieczetowanie (pozytywne), alias pojawiajacy sie w trakcie transakcji (porazka po modyfikacji:
 * wycofanie aliasow nadzorcy + KWARANTANNA), aliasy pod innym VA / w innej przestrzeni (zapobiegane polityka przy
 * tworzeniu - transakcja ich nie skanuje), zwolnienie i ponowne uzycie ramki. */
static void test_k15_scenariusze() {
    const uint64_t pa = 0x0400B000ULL;
    // 1. Pozytywne: wszystkie przestrzenie maja kanoniczny alias - OK, nigdzie W, polityka dopuszcza tylko U+X bez W.
    {
        Atrapa o(4);
        auto m = nowe_metadane();
        CHECK(przygotuj(o, *m, pa));
        CHECK(pieczetuj(o, *m, pa) == Wynik::OK && stan(*m, pa) == Stan::ZAPIECZETOWANA);
        CHECK(o.nigdzie_w(pa));
        CHECK(mapowanie_dozwolone(Stan::ZAPIECZETOWANA, true, false, true));
        CHECK(!mapowanie_dozwolone(Stan::ZAPIECZETOWANA, true, true, true));
        CHECK(!mapowanie_dozwolone(Stan::ZAPIECZETOWANA, true, true, false));
        CHECK(!mapowanie_dozwolone(Stan::ZAPIECZETOWANA, false, true, false));
    }
    // 2. Obcy lisc pojawia sie miedzy modyfikacja a weryfikacja (w przestrzeni 2): ALIAS_OBCY, aliasy nadzorcy
    //    przywrocone (RW), KWARANTANNA, brak publikacji X i zwrotu do PMM.
    {
        Atrapa o(3);
        auto m = nowe_metadane();
        CHECK(przygotuj(o, *m, pa));
        o.obcy_pa = pa;
        o.obcy_przestrzen = 2;
        CHECK(pieczetuj(o, *m, pa) == Wynik::ALIAS_OBCY);
        CHECK(stan(*m, pa) == Stan::KWARANTANNA);
        CHECK(o.wszedzie_rw(pa));
        CHECK(!zwolnienie_do_pmm_dozwolone(*m, pa));
        CHECK(!mapowanie_dozwolone(stan(*m, pa), true, false, true));
        CHECK(odpieczetuj(o, *m, pa) == Wynik::STAN && stan(*m, pa) == Stan::KWARANTANNA);
    }
    // 3. Alias pod INNYM VA (ta sama przestrzen) i w INNEJ przestrzeni: w stanach INICJALIZACJA, PIECZETOWANIE,
    //    ZAPIECZETOWANA, ODPIECZETOWYWANIE, KWARANTANNA polityka mapowan (wywolywana dla kazdego mapowania niezaleznie
    //    od VA i przestrzeni) odrzuca kazde zapisywalne mapowanie oraz kazde mapowanie nadzorcy i U bez X.
    {
        const Stan stany[5] = {Stan::INICJALIZACJA, Stan::PIECZETOWANIE, Stan::ZAPIECZETOWANA, Stan::ODPIECZETOWYWANIE,
                               Stan::KWARANTANNA};
        for (Stan st : stany)
            for (int user = 0; user < 2; ++user)
                for (int wyk = 0; wyk < 2; ++wyk) {
                    CHECK(!mapowanie_dozwolone(st, user != 0, true, wyk != 0));
                    if (st != Stan::ZAPIECZETOWANA) CHECK(!mapowanie_dozwolone(st, user != 0, false, wyk != 0));
                }
        CHECK(mapowanie_dozwolone(Stan::ZWYKLA, true, true, false));   // zwykla ramka danych - dozwolone (bez X)
    }
    // 4. Zwolnienie i ponowne uzycie: pelny cykl dwukrotnie; potem odpieczetowanie przy nieliczonym lisciu U tej
    //    ramki pod VA == PA (licznik 0) -> KWARANTANNA, aliasy bez zmian (W=0), brak zwrotu do PMM.
    {
        Atrapa o(3);
        auto m = nowe_metadane();
        for (int cykl = 0; cykl < 2; ++cykl) {
            CHECK(przygotuj(o, *m, pa) || rozpocznij_inicjalizacje(*m, pa) == Wynik::OK);
            CHECK(stan(*m, pa) == Stan::INICJALIZACJA);
            CHECK(pieczetuj(o, *m, pa) == Wynik::OK);
            CHECK(dodaj_odwolanie(*m, pa) == Wynik::OK);
            uint8_t z = 9;
            CHECK(usun_odwolanie(*m, pa, &z) == Wynik::OK && z == 0);
            CHECK(odpieczetuj(o, *m, pa) == Wynik::OK && stan(*m, pa) == Stan::ZWYKLA);
            CHECK(zwolnienie_do_pmm_dozwolone(*m, pa) && o.wszedzie_rw(pa));
        }
        CHECK(rozpocznij_inicjalizacje(*m, pa) == Wynik::OK && pieczetuj(o, *m, pa) == Wynik::OK);
        bool d = false;
        uint64_t* u = o.lisc_tozsamosci(1, pa, &d);
        *u = pa | PTE_P | PTE_U;          // U+X bez W, ale NIELICZONE (licznik 0)
        CHECK(odpieczetuj(o, *m, pa) == Wynik::ALIAS_OBCY);
        CHECK(stan(*m, pa) == Stan::KWARANTANNA && !zwolnienie_do_pmm_dozwolone(*m, pa));
        CHECK(*u == (pa | PTE_P | PTE_U));
        CHECK(*o.lisc_hhdm(pa) & PTE_W ? false : true);   // aliasy nadzorcy pozostaja bez W
        CHECK(m->st.zapieczetowane_teraz == 0);
    }
}

int main() {
    test_rozbicie_2m();
    test_przejscia();
    test_polityka();
    test_aliasy_niebedace_tozsamoscia();
    test_tlb();
    test_aktywacja_i_rozbicia();
    test_wycofanie();
    test_wspoldzielenie_i_procesy();
    test_ponowne_uzycie();
    test_argumenty();
    test_wx_jadra_bez_zmian();
    test_k14_niespojnosc_przed_weryfikacja();
    test_k15_lisc_uzytkownika_pod_va_rowne_pa();
    test_k15_uprawnienia_efektywne();
    test_k15_scenariusze();
    std::printf("4C-S2 ramki kodu (host): %d PASS, %d FAIL\n", g_ok, g_bledy);
    return g_bledy ? 1 : 0;
}
