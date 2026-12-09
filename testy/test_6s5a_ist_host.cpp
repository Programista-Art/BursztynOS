// Faza 6-S.5a-IST (host, ASan/UBSan): chronione stosy awaryjne IST1..3.
//
// Testowany jest KOD PRODUKCYJNY: jadro/mm/stosy_awaryjne.h (uklad, przygotowanie transakcyjne, wycofanie, publikacja)
// oraz produkcyjna polityka mapowan jadra (jadro/mm/obraz_jadra.h: zastosuj_polityke_mapowania, okno_przecina) i stale
// ukladu z jadro/mm/stos_jadra.h. Model zastepuje WYLACZNIE sprzet/PMM/VMM/TSS: tablice stron gornej polowy (wspolne dla
// klonow albo nieaktualna kopia - brak synchronizacji), pule ramek z wykrywaniem zwolnien zmapowanych ramek, TSS.
// Oczekiwane wartosci (szczyty, indeksy IST, granice straznikow) sa wyliczane w tescie NIEZALEZNIE od naglowka.
//
// Budowa: g++-13 -std=c++17 -O1 -g -Wall -Wextra -Wshadow -Werror -fsanitize=address,undefined
//         -fno-sanitize-recover=all -I<katalog z stosy_awaryjne.h> -Ijadro/mm -I. testy/test_6s5a_ist_host.cpp
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include "stosy_awaryjne.h"
#include "jadro/mm/obraz_jadra.h"
#include "jadro/mm/stos_jadra.h"

namespace SA = StosyAwaryjne;
namespace OJ = ObrazJadra;

static int g_ok = 0, g_bledy = 0;
#define SPRAWDZ(w) do { if (w) { ++g_ok; } else { ++g_bledy; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #w); } } while (0)

// ---- Niezalezne oczekiwania (literaly, nie funkcje naglowka) ----
constexpr uint64_t REGION = 0xFFFF940000200000ULL;                 // BAZA_STOSOW_JADRA + 2 MiB
constexpr uint64_t DOZW_START = 0xFFFF940000000000ULL;
constexpr uint64_t DOZW_KONIEC = 0xFFFF948000000000ULL;            // PML4[296] + 512 GiB
constexpr uint64_t ZAK_START = 0xFFFF940000000000ULL;
constexpr uint64_t ZAK_KONIEC = 0xFFFF940000200000ULL;             // 16 slotow PID x 128 KiB
constexpr uint64_t SLOT = 0x10000, GUARD = 0x1000, STOS = 0x8000;
constexpr uint64_t OCZ_SZCZYT[3] = {REGION + 0x9000, REGION + 0x19000, REGION + 0x29000};
constexpr uint64_t STARE_IST[4] = {0, 0xa33000, 0xa2b000, 0xa23000};   // stosy rozruchowe .bss (dowolne, poprawne)
constexpr uint64_t P = 1, W = 2, U = 4, NXB = 1ULL << 63, MASKA = 0x000FFFFFFFFFF000ULL;

// ---- Model ----
struct Gorna {
    std::map<uint64_t, uint64_t> lisc;   // va -> wpis
    std::map<uint64_t, uint64_t> pde;    // region 2 MiB -> polaczone flagi poziomow posrednich
};
struct Model {
    OJ::Uklad uklad{};
    bool uklad_aktywny = true;
    std::vector<std::shared_ptr<Gorna>> korzenie;
    std::set<uint64_t> przydzielone;
    uint64_t nastepna = 0x40000000ULL;
    uint64_t tablice = 0;
    int alok_do_porazki = -1, map_do_porazki = -1, pub_do_porazki = -1;
    enum class Odmap { OK, ZERO, INNA } odmap = Odmap::OK;
    bool bez_nx = false, zla_ramka = false, duza = false, nx_wymagany = true, pub_zly_odczyt = false;
    bool mapuj_straznik_gorny = false, uszkodz_kanarek_przy_zapisie = false;
    uint64_t flagi_pde = P | W;
    std::vector<uint8_t> pamiec = std::vector<uint8_t>(SA::ROZMIAR_REGIONU, 0x5A);
    uint64_t tss[4] = {STARE_IST[0], STARE_IST[1], STARE_IST[2], STARE_IST[3]};
    int zwolnienia_zmapowanych = 0, podwojne_zwolnienia = 0, publikacje_niekompletne = 0;
    int liczba_alok = 0, liczba_map = 0, liczba_pub = 0, liczba_zwolnien = 0;

    Model() {
        // Uklad obrazu z granic jadra produkcyjnego (jak test_4cs_wx_host): okno [1 MiB, ~13 MiB).
        OJ::Segment s[2] = {{0x100000, 0x200000, 0x200000, OJ::ODCZYT | OJ::WYKONANIE, 0},
                            {0x300000, 0xA70000, 0xA70000, OJ::ODCZYT | OJ::ZAPIS, 0}};
        SPRAWDZ(OJ::zbuduj_uklad(0x100000, 0xC70000, 0x100000, s, 2, &uklad) == OJ::BladUkladu::OK);
        korzenie.push_back(std::make_shared<Gorna>());
    }
    void klon_wspolny() { korzenie.push_back(korzenie[0]); }
    void klon_nieaktualny() { korzenie.push_back(std::make_shared<Gorna>(*korzenie[0])); }
    bool zmapowana_gdziekolwiek(uint64_t pa) const {
        for (auto& g : korzenie)
            for (auto& kv : g->lisc)
                if ((kv.second & P) && (kv.second & MASKA) == pa) return true;
        return false;
    }
    bool obecna(size_t k, uint64_t va) const { return korzenie[k]->lisc.count(va & ~0xFFFULL) != 0; }
    uint64_t wolne() const { return 1000000 - przydzielone.size() - tablice; }
};

struct Ops {
    Model& m;
    explicit Ops(Model& mm) : m(mm) {}
    bool w_oknie_obrazu(uint64_t va, uint64_t n) { return !m.uklad_aktywny || OJ::okno_przecina(m.uklad, va, n); }
    uint32_t liczba_korzeni() { return static_cast<uint32_t>(m.korzenie.size()); }
    bool efektywne(uint32_t k, uint64_t va, SA::Efektywne* out) {
        if (k >= m.korzenie.size() || !out) return false;
        *out = {};
        const Gorna& g = *m.korzenie[k];
        auto it = g.lisc.find(va & ~0xFFFULL);
        if (it == g.lisc.end()) return true;
        auto ip = g.pde.find(va >> 21);
        const uint64_t pde = ip == g.pde.end() ? (P | W) : ip->second;
        const uint64_t e = it->second;
        out->obecna = (e & P) && (pde & P);
        out->user = (e & U) && (pde & U);
        out->zapis = (e & W) && (pde & W);
        out->nx = (e & NXB) || (pde & NXB);
        out->duza = m.duza;
        out->pa = (e & MASKA) ^ (m.zla_ramka ? 0x1000ULL : 0ULL);
        return true;
    }
    bool nx_wymagany() { return m.nx_wymagany; }
    uint64_t alokuj_ramke() {
        if (m.alok_do_porazki == 0) return 0;
        if (m.alok_do_porazki > 0) --m.alok_do_porazki;
        ++m.liczba_alok;
        const uint64_t pa = m.nastepna;
        m.nastepna += 0x1000;
        m.przydzielone.insert(pa);
        return pa;
    }
    void zwolnij_ramke(uint64_t pa) {
        ++m.liczba_zwolnien;
        if (!m.przydzielone.count(pa)) ++m.podwojne_zwolnienia;
        if (m.zmapowana_gdziekolwiek(pa)) ++m.zwolnienia_zmapowanych;
        m.przydzielone.erase(pa);
    }
    bool mapuj(uint64_t va, uint64_t pa) {
        ++m.liczba_map;
        if (m.map_do_porazki == 0) return false;
        if (m.map_do_porazki > 0) --m.map_do_porazki;
        Gorna& g = *m.korzenie[0];
        if ((va & 0xFFF) || (pa & 0xFFF) || g.lisc.count(va)) return false;
        if (OJ::okno_przecina(m.uklad, va, 0x1000)) return false;            // va_w_oknie_obrazu (vmm.cpp)
        uint64_t flagi = P | W;
        if (!OJ::zastosuj_polityke_mapowania(&m.uklad, false, pa, &flagi, NXB)) return false;   // polityka W1 produkcyjna
        if (m.bez_nx) flagi &= ~NXB;
        if (!g.pde.count(va >> 21)) { g.pde[va >> 21] = m.flagi_pde; ++m.tablice; }
        g.lisc[va] = pa | flagi;
        if (m.mapuj_straznik_gorny) g.lisc[REGION + GUARD + STOS] = 0x7000000ULL | P | W | NXB;   // obca ramka na strazniku
        return true;
    }
    uint64_t odmapuj(uint64_t va) {
        Gorna& g = *m.korzenie[0];
        auto it = g.lisc.find(va);
        if (it == g.lisc.end()) return 0;
        const uint64_t pa = it->second & MASKA;
        if (m.odmap == Model::Odmap::ZERO) return 0;                       // odmowa: strona pozostaje zmapowana
        g.lisc.erase(it);
        return m.odmap == Model::Odmap::INNA ? (pa ^ 0x1000ULL) : pa;
    }
    uint8_t* wskaznik(uint64_t va) {
        if (va < REGION || va >= REGION + SA::ROZMIAR_REGIONU || !m.obecna(0, va)) return nullptr;
        return &m.pamiec[va - REGION];
    }
    uint64_t wolne_ramki() { return m.wolne(); }
    bool publikuj_ist(uint32_t ist, uint64_t szczyt) {
        ++m.liczba_pub;
        if (m.pub_do_porazki == 0) return false;
        if (m.pub_do_porazki > 0) --m.pub_do_porazki;
        // Wyrocznia: publikowany stos musi byc kompletny w KAZDYM korzeniu i miec kanarek; straznicy nieobecni.
        bool ok = ist >= 1 && ist <= 3 && szczyt >= REGION + STOS && szczyt <= REGION + SA::ROZMIAR_REGIONU;
        for (size_t k = 0; ok && k < m.korzenie.size(); ++k) {
            for (uint64_t va = szczyt - STOS; va < szczyt; va += 0x1000) {
                SA::Efektywne e{};
                ok = ok && efektywne(static_cast<uint32_t>(k), va, &e) && e.obecna && !e.user && e.zapis && e.nx;
            }
            ok = ok && !m.obecna(k, szczyt - STOS - GUARD) && !m.obecna(k, szczyt);
        }
        if (ok) { uint64_t kan; std::memcpy(&kan, &m.pamiec[szczyt - STOS - REGION], 8); ok = kan == SA::KANAREK; }
        if (!ok) ++m.publikacje_niekompletne;
        m.tss[ist] = m.pub_zly_odczyt ? szczyt + 16 : szczyt;
        return true;
    }
    uint64_t odczytaj_ist(uint32_t ist) { return ist <= 3 ? m.tss[ist] : 0; }
};

static SA::Wynik przygotuj(Model& m, SA::Stan& s, uint64_t region = REGION) {
    Ops o(m);
    return SA::przygotuj(o, s, region, DOZW_START, DOZW_KONIEC, ZAK_START, ZAK_KONIEC);
}
static SA::Wynik opublikuj(Model& m, SA::Stan& s) { Ops o(m); return SA::opublikuj(o, s); }

static bool tss_nietkniete(const Model& m) {
    return m.tss[1] == STARE_IST[1] && m.tss[2] == STARE_IST[2] && m.tss[3] == STARE_IST[3];
}
static bool brak_mapowan_regionu(const Model& m) {
    for (size_t k = 0; k < m.korzenie.size(); ++k)
        for (uint64_t va = REGION; va < REGION + SA::ROZMIAR_REGIONU; va += 0x1000)
            if (m.obecna(k, va)) return false;
    return true;
}
static bool stan_pusty(const SA::Stan& s) {
    if (s.przygotowane || s.opublikowane) return false;
    for (auto& r : s.ramki) for (uint64_t pa : r) if (pa) return false;
    return true;
}

/* ---- A. Stale produkcyjne i uklad ---- */
static void test_stale() {
    std::printf("[IST] A: stale produkcyjne, uklad, pojemnosc\n");
    SPRAWDZ(BAZA_STOSOW_AWARYJNYCH == REGION);
    SPRAWDZ(BAZA_STOSOW_JADRA == DOZW_START && KONIEC_REGIONU_STOSOW_JADRA == DOZW_KONIEC);
    SPRAWDZ(BAZA_STOSOW_JADRA + 16 * ROZMIAR_SLOTU_PROCESU_BAJTY == ZAK_KONIEC);
    SPRAWDZ(SA::ROZMIAR_STOSU == STOS && SA::STRONY_STOSU == 8);       // pojemnosc = stary stos .bss (32 KiB)
    SPRAWDZ(SA::ROZMIAR_SLOTU == SLOT && SA::ROZMIAR_STRAZNIKA == GUARD);
    SPRAWDZ(SA::KANAREK == KERNEL_STACK_CANARY && SA::ZNAK_WODNY == STACK_WATERMARK_BYTE);
    SPRAWDZ(SA::LICZBA == 3);
    SPRAWDZ(((REGION >> 39) & 511) == 296 && (((REGION + SA::ROZMIAR_REGIONU - 1) >> 39) & 511) == 296);
    for (uint32_t i = 0; i < 3; ++i) {
        SPRAWDZ(SA::indeks_ist(i) == i + 1);
        SPRAWDZ(SA::szczyt(REGION, i) == OCZ_SZCZYT[i]);
        SPRAWDZ(SA::podstawa(REGION, i) == OCZ_SZCZYT[i] - STOS);
        SPRAWDZ(SA::straznik_dolny(REGION, i) == OCZ_SZCZYT[i] - STOS - GUARD);
        SPRAWDZ(SA::straznik_gorny(REGION, i) == OCZ_SZCZYT[i]);
        SPRAWDZ(OCZ_SZCZYT[i] % 16 == 0 && (OCZ_SZCZYT[i] - STOS) % 4096 == 0);
        SPRAWDZ(SA::straznik_dla_adresu(REGION, OCZ_SZCZYT[i] - STOS - 1) == static_cast<int>(i));
        SPRAWDZ(SA::straznik_dla_adresu(REGION, OCZ_SZCZYT[i] - STOS - GUARD) == static_cast<int>(i));
        SPRAWDZ(SA::straznik_dla_adresu(REGION, OCZ_SZCZYT[i]) == static_cast<int>(i));
        SPRAWDZ(SA::straznik_dla_adresu(REGION, OCZ_SZCZYT[i] + GUARD - 1) == static_cast<int>(i));
        SPRAWDZ(SA::straznik_dla_adresu(REGION, OCZ_SZCZYT[i] - STOS) == -1);
        SPRAWDZ(SA::straznik_dla_adresu(REGION, OCZ_SZCZYT[i] - 8) == -1);
        SPRAWDZ(SA::straznik_dla_adresu(REGION, OCZ_SZCZYT[i] + GUARD) == -1);
    }
    // Stosy rozlaczne, straznik gorny i nastepny dolny rozdzielone wypelnieniem.
    SPRAWDZ(OCZ_SZCZYT[0] + GUARD <= OCZ_SZCZYT[1] - STOS - GUARD);
    SPRAWDZ(OCZ_SZCZYT[1] + GUARD <= OCZ_SZCZYT[2] - STOS - GUARD);
}

/* ---- B. Sukces: baza + klony wspoldzielace gorna polowe ---- */
static void test_sukces() {
    std::printf("[IST] B: przygotowanie i publikacja (baza + 2 klony)\n");
    Model m;
    m.klon_wspolny();
    m.klon_wspolny();
    SA::Stan s{};
    const uint64_t wolne0 = m.wolne();
    SPRAWDZ(przygotuj(m, s) == SA::Wynik::OK);
    SPRAWDZ(s.przygotowane && !s.opublikowane);
    SPRAWDZ(tss_nietkniete(m));                                         // przygotowanie nie publikuje
    SPRAWDZ(m.liczba_alok == 24 && m.przydzielone.size() == 24 && m.liczba_zwolnien == 0);
    SPRAWDZ(m.tablice == 1);                                            // jedna nowa PT (drugi wpis PD regionu)
    SPRAWDZ(s.wolne_przed == wolne0 && s.wolne_przed - s.wolne_po == 25);
    std::set<uint64_t> unikalne;
    for (size_t k = 0; k < m.korzenie.size(); ++k) {
        for (uint32_t i = 0; i < 3; ++i) {
            const uint64_t baza = OCZ_SZCZYT[i] - STOS;
            for (uint64_t j = 0; j < 8; ++j) {
                SA::Efektywne e{};
                Ops o(m);
                SPRAWDZ(o.efektywne(static_cast<uint32_t>(k), baza + j * 0x1000, &e));
                SPRAWDZ(e.obecna && !e.user && e.zapis && e.nx && !e.duza);
                SPRAWDZ(j < SA::STRONY_STOSU && e.pa == s.ramki[i][j < SA::STRONY_STOSU ? j : 0] && m.przydzielone.count(e.pa));
                if (k == 0) unikalne.insert(e.pa);
            }
            SPRAWDZ(!m.obecna(k, baza - GUARD));                        // straznik dolny P=0
            SPRAWDZ(!m.obecna(k, OCZ_SZCZYT[i]));                       // straznik gorny P=0
            for (uint64_t va = OCZ_SZCZYT[i] + GUARD; va < REGION + (i + 1) * SLOT; va += 0x1000)
                SPRAWDZ(!m.obecna(k, va));                              // wypelnienie P=0
        }
    }
    SPRAWDZ(unikalne.size() == 24);
    for (uint32_t i = 0; i < 3; ++i) {
        const uint64_t off = OCZ_SZCZYT[i] - STOS - REGION;
        uint64_t kan = 0;
        std::memcpy(&kan, &m.pamiec[off], 8);
        SPRAWDZ(kan == KERNEL_STACK_CANARY);
        bool znak = true, straznik = true;
        for (uint64_t b = 8; b < STOS; ++b) znak = znak && m.pamiec[off + b] == 0xCC;
        for (uint64_t b = 0; b < GUARD; ++b) straznik = straznik && m.pamiec[off - GUARD + b] == 0x5A && m.pamiec[off + STOS + b] == 0x5A;
        SPRAWDZ(znak);
        SPRAWDZ(straznik);                                              // brak zapisu poza stosem
    }
    SPRAWDZ(opublikuj(m, s) == SA::Wynik::OK);
    SPRAWDZ(s.opublikowane);
    SPRAWDZ(m.tss[1] == OCZ_SZCZYT[0] && m.tss[2] == OCZ_SZCZYT[1] && m.tss[3] == OCZ_SZCZYT[2]);   // #DF/NMI/#MC
    SPRAWDZ(m.publikacje_niekompletne == 0 && m.liczba_pub == 3);
    SPRAWDZ(m.liczba_zwolnien == 0 && m.przydzielone.size() == 24);      // wlasnosc ramek trwala
    // Powtorzenia odrzucone bez skutkow.
    SPRAWDZ(przygotuj(m, s) == SA::Wynik::ZLY_STAN);
    SPRAWDZ(opublikuj(m, s) == SA::Wynik::ZLY_STAN);
    SPRAWDZ(m.liczba_alok == 24 && m.liczba_pub == 3);
    // Klon utworzony PO publikacji (kopia wpisow PML4 gornej polowy przez wartosc = wspolne tablice) widzi stosy.
    m.klon_wspolny();
    for (uint32_t i = 0; i < 3; ++i) SPRAWDZ(m.obecna(m.korzenie.size() - 1, OCZ_SZCZYT[i] - 8) && !m.obecna(m.korzenie.size() - 1, OCZ_SZCZYT[i]));
}

/* ---- C. Odrzucenia ukladu przed alokacja ---- */
static void test_uklad() {
    std::printf("[IST] C: odrzucenie ukladu przed jakakolwiek alokacja\n");
    const uint64_t zle[] = {
        0,                                   // brak
        REGION + 0x800,                      // niewyrownany do strony
        REGION + 8,                          // niewyrownany (szczyt niewyrownany do 16)
        0x0000700000000000ULL,               // dolna polowa (dostepna dla klonow uzytkownika)
        0x0000800000000000ULL,               // niekanoniczny
        0xFFFF7FFFFFFF0000ULL,               // niekanoniczny
        0xFFFFFFFFFFFF0000ULL,               // przepelnienie arytmetyki konca
        ZAK_START,                           // na slotach PID
        ZAK_KONIEC - 0x10000,                // czesciowo na slotach PID
        DOZW_START - 0x100000,               // ponizej regionu stosow (inny slot PML4)
        DOZW_KONIEC - 0x20000,               // przekracza koniec regionu
        0x100000,                            // okno obrazu
    };
    for (uint64_t r : zle) {
        Model m;
        SA::Stan s{};
        SPRAWDZ(przygotuj(m, s, r) == SA::Wynik::ZLY_UKLAD);
        SPRAWDZ(m.liczba_alok == 0 && m.liczba_map == 0 && tss_nietkniete(m) && stan_pusty(s));
    }
    {   // Brak aktywnego ukladu obrazu => fail-closed (jak va_w_oknie_obrazu w vmm.cpp).
        Model m;
        m.uklad_aktywny = false;
        SA::Stan s{};
        SPRAWDZ(przygotuj(m, s) == SA::Wynik::ZLY_UKLAD);
        SPRAWDZ(m.liczba_alok == 0 && m.liczba_map == 0);
    }
    {   // Odwrocony zakres dozwolony.
        Model m;
        SA::Stan s{};
        Ops o(m);
        SPRAWDZ(SA::przygotuj(o, s, REGION, DOZW_KONIEC, DOZW_START, ZAK_START, ZAK_KONIEC) == SA::Wynik::ZLY_UKLAD);
        SPRAWDZ(m.liczba_alok == 0);
    }
    {   // Granice zakresu dozwolonego (wlacznie) i styk ze slotami PID - akceptowane przez walidacje ukladu.
        Model m;
        Ops o(m);
        SPRAWDZ(SA::uklad_poprawny(o, DOZW_KONIEC - SA::ROZMIAR_REGIONU, DOZW_START, DOZW_KONIEC, ZAK_START, ZAK_KONIEC));
        SPRAWDZ(SA::uklad_poprawny(o, ZAK_KONIEC, DOZW_START, DOZW_KONIEC, ZAK_START, ZAK_KONIEC));
        SPRAWDZ(!SA::uklad_poprawny(o, DOZW_KONIEC - SA::ROZMIAR_REGIONU + 0x1000, DOZW_START, DOZW_KONIEC, ZAK_START, ZAK_KONIEC));
        SPRAWDZ(!SA::uklad_poprawny(o, ZAK_KONIEC - 0x1000, DOZW_START, DOZW_KONIEC, ZAK_START, ZAK_KONIEC));
    }
    {   // Obrona w glebi: nawet przy zakresie dozwolonym = cala przestrzen odrzucamy dolna polowe i adresy niekanoniczne.
        Model m;
        Ops o(m);
        SPRAWDZ(!SA::uklad_poprawny(o, 0x0000700000000000ULL, 0x1000, UINT64_MAX, 0, 0));
        SPRAWDZ(!SA::uklad_poprawny(o, 0x0000800000000000ULL, 0x1000, UINT64_MAX, 0, 0));
        SPRAWDZ(!SA::uklad_poprawny(o, 0xFFFF7FFFFFFF0000ULL, 0x1000, UINT64_MAX, 0, 0));
        SPRAWDZ(!SA::uklad_poprawny(o, 0x00007FFFFFFF0000ULL, 0x1000, UINT64_MAX, 0, 0));   // koniec niekanoniczny
        SPRAWDZ(SA::uklad_poprawny(o, REGION, 0x1000, UINT64_MAX, 0, 0));
    }
    {   // Przepelnienie konca regionu przy braku ukladu obrazu, ktory by go maskowal (okno_przecina jest fail-closed).
        Model m;
        struct OpsBezObrazu : Ops { using Ops::Ops; bool w_oknie_obrazu(uint64_t, uint64_t) { return false; } } o(m);
        SPRAWDZ(!SA::uklad_poprawny(o, 0xFFFFFFFFFFFF0000ULL, DOZW_START, UINT64_MAX, 0, 0));
        SPRAWDZ(!SA::uklad_poprawny(o, 0xFFFFFFFFFFFE0000ULL, DOZW_START, UINT64_MAX, 0, 0));
        SPRAWDZ(!SA::uklad_poprawny(o, 0xFFFFFFFFFFFEB000ULL, DOZW_START, UINT64_MAX, 0, 0));  // zawiniecie w obrebie 40 KiB slotu 1
        SPRAWDZ(SA::uklad_poprawny(o, 0xFFFFFFFFFFFC0000ULL, DOZW_START, UINT64_MAX, 0, 0));   // miesci sie (koniec 0xFFFFFFFFFFFF0000)
        SPRAWDZ(!SA::uklad_poprawny(o, 0xFFFFFFFFFFFD0000ULL, DOZW_START, UINT64_MAX, 0, 0));  // koniec = 2^64 (przepelnienie)
    }
    {   // Brak korzeni.
        Model m;
        m.korzenie.clear();
        SA::Stan s{};
        SPRAWDZ(przygotuj(m, s) == SA::Wynik::ZLY_STAN);
        SPRAWDZ(m.liczba_alok == 0);
    }
    {   // Stan z resztkowa ramka (niespojny) - odmowa.
        Model m;
        SA::Stan s{};
        s.ramki[1][3] = 0x1234000;
        SPRAWDZ(przygotuj(m, s) == SA::Wynik::ZLY_STAN);
        SPRAWDZ(m.liczba_alok == 0);
    }
}

/* ---- D. Kolizje z istniejacymi mapowaniami ---- */
static void test_kolizje() {
    std::printf("[IST] D: kolizja z istniejacym mapowaniem (straznik, stos, wypelnienie, klon)\n");
    const uint64_t cele[] = {OCZ_SZCZYT[0] - STOS - GUARD, OCZ_SZCZYT[1] - 0x1000, OCZ_SZCZYT[2],
                             REGION + SLOT - 0x1000, REGION + 3 * SLOT - 0x1000};
    for (uint64_t va : cele) {
        Model m;
        m.korzenie[0]->lisc[va] = 0x7000000 | P | W | NXB;
        SA::Stan s{};
        SPRAWDZ(przygotuj(m, s) == SA::Wynik::ZAJETY);
        SPRAWDZ(m.liczba_alok == 0 && m.liczba_map == 0 && tss_nietkniete(m));
        SPRAWDZ(m.korzenie[0]->lisc.size() == 1);                       // cudze mapowanie nietkniete
    }
    {   // Mapowanie tylko w klonie (np. prywatne) - rowniez kolizja.
        Model m;
        m.klon_nieaktualny();
        m.korzenie[1]->lisc[OCZ_SZCZYT[1] - 0x2000] = 0x7000000 | P | W | NXB;
        SA::Stan s{};
        SPRAWDZ(przygotuj(m, s) == SA::Wynik::ZAJETY);
        SPRAWDZ(m.liczba_alok == 0);
    }
}

/* ---- E. Bledy alokacji w kazdym punkcie ---- */
static void test_alokacja() {
    std::printf("[IST] E: brak ramki po 0..23 udanych alokacjach\n");
    for (int n = 0; n < 24; ++n) {
        Model m;
        m.alok_do_porazki = n;
        SA::Stan s{};
        SPRAWDZ(przygotuj(m, s) == SA::Wynik::BRAK_RAMKI);
        SPRAWDZ(m.przydzielone.empty() && m.liczba_zwolnien == n && m.podwojne_zwolnienia == 0);
        SPRAWDZ(m.liczba_map == 0 && brak_mapowan_regionu(m) && tss_nietkniete(m) && stan_pusty(s));
        SPRAWDZ(s.ramki_zatrzymane == 0);
        // Ponowna proba po ustapieniu bledu - pelny sukces (stan wycofany czysto).
        m.alok_do_porazki = -1;
        SPRAWDZ(przygotuj(m, s) == SA::Wynik::OK && opublikuj(m, s) == SA::Wynik::OK);
        SPRAWDZ(m.tss[1] == OCZ_SZCZYT[0] && m.przydzielone.size() == 24);
    }
}

static void test_ramka_niewyrownana() {
    std::printf("[IST] E2: PMM zwraca niewyrownana ramke\n");
    for (int n : {0, 7, 23}) {
        Model m;
        SA::Stan s{};
        struct OpsN : Ops {
            using Ops::Ops;
            int licznik = 0, cel = 0;
            uint64_t alokuj_ramke() { const uint64_t pa = Ops::alokuj_ramke(); if (licznik++ == cel) { m.przydzielone.erase(pa); m.przydzielone.insert(pa + 8); return pa + 8; } return pa; }
        } o(m);
        o.cel = n;
        SPRAWDZ(SA::przygotuj(o, s, REGION, DOZW_START, DOZW_KONIEC, ZAK_START, ZAK_KONIEC) == SA::Wynik::BRAK_RAMKI);
        SPRAWDZ(m.przydzielone.empty() && m.podwojne_zwolnienia == 0 && m.liczba_map == 0 && tss_nietkniete(m) && stan_pusty(s));
    }
}

/* ---- F. Bledy mapowania w kazdym punkcie (czesciowe mapowanie) ---- */
static void test_mapowanie() {
    std::printf("[IST] F: odmowa VMM po 0..23 udanych mapowaniach\n");
    for (int n = 0; n < 24; ++n) {
        Model m;
        m.map_do_porazki = n;
        SA::Stan s{};
        SPRAWDZ(przygotuj(m, s) == SA::Wynik::BLAD_MAPOWANIA);
        SPRAWDZ(m.liczba_map == n + 1);
        SPRAWDZ(m.przydzielone.empty() && m.liczba_zwolnien == 24);
        SPRAWDZ(m.zwolnienia_zmapowanych == 0 && m.podwojne_zwolnienia == 0);
        SPRAWDZ(brak_mapowan_regionu(m) && tss_nietkniete(m) && stan_pusty(s) && s.ramki_zatrzymane == 0);
    }
}

/* ---- G. Odmapowanie podczas wycofania zawodzi: zadnego zwolnienia zmapowanej ramki ---- */
static void test_wycofanie_bez_zwolnienia() {
    std::printf("[IST] G: wycofanie przy nieudanym odmapowaniu (wyciek zamiast zwolnienia zmapowanej ramki)\n");
    for (int tryb = 0; tryb < 2; ++tryb) {
        for (int n : {1, 5, 8, 23}) {
            Model m;
            m.map_do_porazki = n;
            m.odmap = tryb == 0 ? Model::Odmap::ZERO : Model::Odmap::INNA;
            SA::Stan s{};
            SPRAWDZ(przygotuj(m, s) == SA::Wynik::BLAD_MAPOWANIA);
            SPRAWDZ(m.zwolnienia_zmapowanych == 0 && m.podwojne_zwolnienia == 0);
            SPRAWDZ(s.ramki_zatrzymane == static_cast<uint32_t>(n));
            SPRAWDZ(m.przydzielone.size() == static_cast<size_t>(n));   // zatrzymane, nie zwrocone
            SPRAWDZ(m.liczba_zwolnien == 24 - n);                         // niezmapowane zwrocone
            SPRAWDZ(tss_nietkniete(m) && !s.przygotowane);
        }
    }
}

/* ---- H. Weryfikacja efektywnych uprawnien i straznikow ---- */
static void test_uprawnienia() {
    std::printf("[IST] H: odrzucenie stosu dostepnego dla uzytkownika / wykonywalnego / tylko do odczytu / obcej ramki\n");
    struct Przypadek { const char* nazwa; void (*ustaw)(Model&); SA::Wynik ocz; };
    const Przypadek p[] = {
        {"PDE z U (dostep Ring 3)", [](Model& m) { m.flagi_pde = P | W | U; }, SA::Wynik::OK},   // U w PDE bez U w lisciu: nadzorca
        {"bez NX (polityka obejsciowa)", [](Model& m) { m.bez_nx = true; }, SA::Wynik::ZLE_UPRAWNIENIA},
        {"PDE tylko do odczytu", [](Model& m) { m.flagi_pde = P; }, SA::Wynik::ZLE_UPRAWNIENIA},
        {"obca ramka", [](Model& m) { m.zla_ramka = true; }, SA::Wynik::ZLE_UPRAWNIENIA},
        {"duza strona", [](Model& m) { m.duza = true; }, SA::Wynik::ZLE_UPRAWNIENIA},
        {"straznik gorny zmapowany", [](Model& m) { m.mapuj_straznik_gorny = true; }, SA::Wynik::STRAZNIK_OBECNY},
        {"klon bez synchronizacji", [](Model& m) { m.klon_nieaktualny(); }, SA::Wynik::ZLE_UPRAWNIENIA},
    };
    for (const Przypadek& c : p) {
        Model m;
        c.ustaw(m);
        SA::Stan s{};
        const SA::Wynik w = przygotuj(m, s);
        if (w != c.ocz) std::printf("  przypadek '%s': wynik %d\n", c.nazwa, static_cast<int>(w));
        SPRAWDZ(w == c.ocz);
        if (c.ocz != SA::Wynik::OK) {
            SPRAWDZ(tss_nietkniete(m) && stan_pusty(s) && m.zwolnienia_zmapowanych == 0);
            SPRAWDZ(m.przydzielone.empty());
        }
    }
    {   // Lisc z U (gdyby VMM/polityka go ustawila): efektywnie user => odrzucenie.
        Model m;
        m.flagi_pde = P | W | U;
        SA::Stan s{};
        struct OpsU : Ops {
            using Ops::Ops;
            bool mapuj(uint64_t va, uint64_t pa) { const bool r = Ops::mapuj(va, pa); if (r) m.korzenie[0]->lisc[va] |= U; return r; }
        } o(m);
        SPRAWDZ(SA::przygotuj(o, s, REGION, DOZW_START, DOZW_KONIEC, ZAK_START, ZAK_KONIEC) == SA::Wynik::ZLE_UPRAWNIENIA);
        SPRAWDZ(tss_nietkniete(m) && m.przydzielone.empty() && m.zwolnienia_zmapowanych == 0);
    }
    {   // Straznik dolny zmapowany przez wspolbiezny maper po mapowaniu stosu.
        Model m;
        SA::Stan s{};
        struct OpsG : Ops {
            using Ops::Ops;
            bool mapuj(uint64_t va, uint64_t pa) {
                const bool r = Ops::mapuj(va, pa);
                if (r && va == OCZ_SZCZYT[1] - 0x1000) m.korzenie[0]->lisc[OCZ_SZCZYT[1] - STOS - GUARD] = 0x7000000 | P | W | NXB;
                return r;
            }
        } o(m);
        SPRAWDZ(SA::przygotuj(o, s, REGION, DOZW_START, DOZW_KONIEC, ZAK_START, ZAK_KONIEC) == SA::Wynik::STRAZNIK_OBECNY);
        SPRAWDZ(tss_nietkniete(m) && m.przydzielone.empty() && m.zwolnienia_zmapowanych == 0);
    }
    {   // CPU bez NX: NX niewymagany (polityka jadra), stos nadal P/!U/W.
        Model m;
        m.nx_wymagany = false;
        m.bez_nx = true;
        SA::Stan s{};
        SPRAWDZ(przygotuj(m, s) == SA::Wynik::OK);
    }
}

/* ---- I. Publikacja: kanarek, bledy zapisu TSS, kolejnosc ---- */
static void test_publikacja() {
    std::printf("[IST] I: publikacja - tylko kompletny stos, bez wycofania po zapisie\n");
    {   // Publikacja bez przygotowania.
        Model m;
        SA::Stan s{};
        SPRAWDZ(opublikuj(m, s) == SA::Wynik::ZLY_STAN && m.liczba_pub == 0 && tss_nietkniete(m));
    }
    {   // Kanarek uszkodzony miedzy przygotowaniem a publikacja: stare stosy zostaja.
        for (uint32_t i = 0; i < 3; ++i) {
            Model m;
            SA::Stan s{};
            SPRAWDZ(przygotuj(m, s) == SA::Wynik::OK);
            m.pamiec[OCZ_SZCZYT[i] - STOS - REGION] ^= 1;
            SPRAWDZ(opublikuj(m, s) == SA::Wynik::BLAD_KANARKA);
            SPRAWDZ(m.liczba_pub == 0 && tss_nietkniete(m) && !s.opublikowane);
            SPRAWDZ(m.liczba_zwolnien == 0);                               // ramki nadal wlasnoscia (zmapowane)
        }
    }
    {   // Odmowa zapisu k-tego wpisu: wczesniejsze wpisy wskazuja kompletne stosy, ramki nie sa zwalniane.
        for (int n = 0; n < 3; ++n) {
            Model m;
            SA::Stan s{};
            SPRAWDZ(przygotuj(m, s) == SA::Wynik::OK);
            m.pub_do_porazki = n;
            SPRAWDZ(opublikuj(m, s) == SA::Wynik::BLAD_PUBLIKACJI);
            SPRAWDZ(!s.opublikowane && m.liczba_zwolnien == 0 && m.przydzielone.size() == 24);
            for (int i = 0; i < 3; ++i) SPRAWDZ(m.tss[i + 1] == (i < n ? OCZ_SZCZYT[i] : STARE_IST[i + 1]));
            SPRAWDZ(m.publikacje_niekompletne == 0);
        }
    }
    {   // Odczyt zwrotny niezgodny: blad publikacji.
        Model m;
        SA::Stan s{};
        SPRAWDZ(przygotuj(m, s) == SA::Wynik::OK);
        m.pub_zly_odczyt = true;
        SPRAWDZ(opublikuj(m, s) == SA::Wynik::BLAD_PUBLIKACJI && !s.opublikowane && m.liczba_pub == 1);
    }
}

/* ---- J. Opisy wynikow ---- */
static void test_opisy() {
    std::printf("[IST] J: opisy wynikow\n");
    for (int w = 0; w <= static_cast<int>(SA::Wynik::BLAD_PUBLIKACJI); ++w) {
        const char* o = SA::opis(static_cast<SA::Wynik>(w));
        SPRAWDZ(o && std::strcmp(o, "?") != 0);
    }
}

int main() {
    test_stale();
    test_sukces();
    test_uklad();
    test_kolizje();
    test_alokacja();
    test_ramka_niewyrownana();
    test_mapowanie();
    test_wycofanie_bez_zwolnienia();
    test_uprawnienia();
    test_publikacja();
    test_opisy();
    std::printf("[IST] wynik: %d OK, %d BLEDOW\n", g_ok, g_bledy);
    return g_bledy == 0 ? 0 : 1;
}
