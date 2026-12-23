/*
 * Bursztyn OS - Faza 6-S.5a-BOOT-SAFE: test hosta (ASan/UBSan) PRODUKCYJNYCH naglowkow kontraktu pamieci:
 *   jadro/mm/hhdm_kontrakt.h      - rejestr HHDM, decyzja sanityzacji zwalnianych ramek (H4),
 *   jadro/mm/vmm_inicjalizacja.h  - pojemnosc puli PT (H3), walidatory tablic i sekwencja InicjalizujVMM (H1),
 *   jadro/mm/obraz_jadra.h        - plan dolnych 4 GiB i budowa tablic (kod produkcyjny, bez zmian).
 * Wartosci oczekiwane sa literalami albo licza sie niezaleznie od testowanego kodu (np. budowniczy tablic HHDM
 * w tescie odtwarza kontrakt, a nie vmm.cpp). Wyjscie: linie "OK"/"FAIL", kod 1 przy jakimkolwiek FAIL.
 * Argument opcjonalny "--szybko": przeglad baz PA zawezony (kampania mutacyjna).
 */
#include "jadro/mm/vmm_inicjalizacja.h"
#include "jadro/mm/hhdm_kontrakt.h"
#include "jadro/mm/obraz_jadra.h"
#include "jadro/mm/kontrakt_pamieci.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace OJ = ObrazJadra;
namespace KP = KontraktPamieci;
namespace HK = HhdmKontrakt;
namespace VI = VmmInicjalizacja;

static unsigned g_ok = 0, g_bledy = 0;
#define SPRAWDZ(w) do { if (w) ++g_ok; else { ++g_bledy; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #w); } } while (0)

static bool g_szybko = false;

/* ------------------------------------------------------------------------------------------------------------
 * Uklad obrazu z symboli w stylu produkcyjnym (va 1 MiB .. koniec), podklad pod pa0.
 * ---------------------------------------------------------------------------------------------------------- */
static bool uklad(uint64_t koniec, uint64_t pa0, OJ::Uklad* u) {
    const KP::SymboleObrazu s = {0x100000, 0x100050, 0x101000, 0x234000, 0x234000, 0x2B4000, 0x2B4000,
                                 0x2B4000 + 0x10000, koniec};
    const KP::OczekiwanyObraz o = KP::oczekiwany_z_symboli(s);
    *u = {};
    return OJ::zbuduj_uklad(o.va_poczatek, o.rozmiar, pa0, o.segmenty, o.liczba_segmentow, u) == OJ::BladUkladu::OK;
}

/* =========================================================================================================== */
static void test_rejestr_i_decyzja() {
    std::printf("[BS] A: rejestr HHDM i decyzja sanityzacji (H4)\n");
    const HK::Zakres z[] = {{0x100000, 0x7F000000}, {0x7F000000, 0x7F200000}, {0x80000000, 0xBFF00000}};
    const HK::Zakres w[] = {{0x9001000, 0x97FF000}};
    HK::Rejestr r{z, 3, w, 1, false};
    SPRAWDZ(HK::strona_w_rejestrze(r, 0x100000));
    SPRAWDZ(!HK::strona_w_rejestrze(r, 0xFF000));                   // ponizej zakresu
    SPRAWDZ(!HK::strona_w_rejestrze(r, 0x100800));                  // niewyrownana
    SPRAWDZ(HK::strona_w_rejestrze(r, 0x7EFFF000) && HK::strona_w_rejestrze(r, 0x7F000000));   // styk zakresow
    SPRAWDZ(!HK::strona_w_rejestrze(r, 0x7F200000));                // dziura
    SPRAWDZ(HK::strona_w_rejestrze(r, 0x9000000) && !HK::strona_w_rejestrze(r, 0x9001000) &&
            !HK::strona_w_rejestrze(r, 0x97FE000) && HK::strona_w_rejestrze(r, 0x97FF000));   // wylaczenie (granice)
    SPRAWDZ(!HK::strona_w_rejestrze(r, 0x100000000ULL));            // >= 4 GiB
    {   // Rejestr z zakresem powyzej 4 GiB: HHDM obejmuje tylko dolne 4 GiB - brak dowodu mapowania mimo zakresu.
        const HK::Zakres wys[] = {{0xFFFFE000ULL, 0x200000000ULL}};
        const HK::Rejestr rw{wys, 1, nullptr, 0, false};
        SPRAWDZ(HK::strona_w_rejestrze(rw, 0xFFFFF000ULL) && !HK::strona_w_rejestrze(rw, 0x100000000ULL) &&
                !HK::strona_w_rejestrze(rw, 0x1FFFFF000ULL));
        SPRAWDZ(!HK::przecina_rejestr(rw, 0x100000000ULL, 0x100000) && HK::przecina_rejestr(rw, 0xFFFFF000ULL, 0x2000));
    }
    SPRAWDZ(HK::przecina_rejestr(r, 0x7F000000, 0x400000) && !HK::przecina_rejestr(r, 0x7F200000, 0xE00000));
    SPRAWDZ(!HK::przecina_rejestr(r, 0x9002000, 0x7FC000));          // w calosci w wylaczeniu
    SPRAWDZ(!HK::przecina_rejestr(r, 0x100000000ULL, 0x1000) && !HK::przecina_rejestr(r, 0x100000, 0));
    HK::Rejestr pelny = r;
    pelny.przepelniony = true;
    SPRAWDZ(!HK::strona_w_rejestrze(pelny, 0x100000) && !HK::przecina_rejestr(pelny, 0, 0x100000000ULL));

    auto zapis = [](uint64_t pa) { return !(pa >= 0x7D000000 && pa < 0x7D200000); };   // R/O: "kod obrazu"
    uint64_t b = 0;
    using D = HK::Decyzja;
    SPRAWDZ(HK::ocen_sanityzacje(false, r, 0x200000, 1, zapis, &b) == D::HHDM_NIEOPUBLIKOWANY);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x200000, 1, zapis, &b) == D::ZWOLNIJ);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x7EFF0000, 0x20, zapis, &b) == D::ZWOLNIJ);   // przez styk zakresow
    SPRAWDZ(HK::ocen_sanityzacje(true, pelny, 0x200000, 1, zapis, &b) == D::REJESTR_PRZEPELNIONY);
    // Porazka na pierwszej, srodkowej i ostatniej stronie zakresu ciaglego - zawsze odmowa calosci + wlasciwa strona.
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x9001000, 4, zapis, &b) == D::POZA_REJESTREM && b == 0x9001000);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x8FFF000, 4, zapis, &b) == D::POZA_REJESTREM && b == 0x9001000);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x8FFE000, 4, zapis, &b) == D::POZA_REJESTREM && b == 0x9001000);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x8FFD000, 4, zapis, &b) == D::ZWOLNIJ);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x7F1FE000, 2, zapis, &b) == D::ZWOLNIJ);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x7F1FF000, 2, zapis, &b) == D::POZA_REJESTREM && b == 0x7F200000);
    // Alias tylko do odczytu (pierwsza / srodkowa / ostatnia strona).
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x7D000000, 3, zapis, &b) == D::ALIAS_TYLKO_DO_ODCZYTU && b == 0x7D000000);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x7CFFF000, 3, zapis, &b) == D::ALIAS_TYLKO_DO_ODCZYTU && b == 0x7D000000);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x7D1FF000, 3, zapis, &b) == D::ALIAS_TYLKO_DO_ODCZYTU && b == 0x7D1FF000);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x7D200000, 3, zapis, &b) == D::ZWOLNIJ);
    // Zakres niepoprawny ma pierwszenstwo przed publikacja: 0 ramek, niewyrownany, poza 4 GiB, przepelnienie.
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x200000, 0, zapis, &b) == D::ZAKRES_NIEPOPRAWNY);
    SPRAWDZ(HK::ocen_sanityzacje(false, r, 0x200800, 1, zapis, &b) == D::ZAKRES_NIEPOPRAWNY);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x100000000ULL, 1, zapis, &b) == D::ZAKRES_NIEPOPRAWNY);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0xFFFFF000ULL, 1, zapis, &b) == D::POZA_REJESTREM);   // ostatnia strona: OK zakres
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0xFFFFF000ULL, 2, zapis, &b) == D::ZAKRES_NIEPOPRAWNY);
    SPRAWDZ(HK::ocen_sanityzacje(true, r, 0x200000, UINT64_MAX / 0x1000, zapis, &b) == D::ZAKRES_NIEPOPRAWNY);
    SPRAWDZ(std::strcmp(HK::opis_decyzji(D::ZWOLNIJ), "ZWOLNIJ") == 0);
}

/* =========================================================================================================== */
static void test_pojemnosc_pt() {
    std::printf("[BS] B: pojemnosc puli PT okna obrazu (H3)\n");
    SPRAWDZ(VI::maks_pt_okna_dla_granicy(0xE00000) == 8);
    SPRAWDZ(VI::maks_pt_okna_dla_granicy(0xE00001) == 9 && VI::maks_pt_okna_dla_granicy(0x1000000) == 9);
    SPRAWDZ(VI::maks_pt_okna_dla_granicy(0xC00001) == 8 && VI::maks_pt_okna_dla_granicy(0xC00000) == 7);
    SPRAWDZ(VI::maks_pt_okna_dla_granicy(0x200000) == 2);

    // Przeglad baz PA (kod produkcyjny obraz_jadra.h) dla obrazu konczacego sie DOKLADNIE na granicy 14 MiB.
    std::vector<uint64_t> bazy;
    for (uint64_t i = 0; i < 1024; ++i) bazy.push_back(0x7D000000ULL + i * 0x1000);   // dwa okresy 2 MiB
    const uint64_t krok = g_szybko ? 0x7000 : 0x1000;
    for (uint64_t p = 0x100000; p < 0x2000000; p += krok) bazy.push_back(p);           // 1..32 MiB, takze nad oknem
    for (uint64_t i = 0; i < 512; i += (g_szybko ? 7 : 1)) bazy.push_back(0x40000000ULL - 0x100000 + i * 0x1000);   // granica 1 GiB
    bazy.push_back(0x100000000ULL - 0xD00000);                                          // obraz konczy sie pod 4 GiB
    size_t maks = 0, zle = 0, odrzucone = 0;
    std::vector<uint64_t> pula(8 * 512), pd(4 * 512), pt0(512);
    auto pa_tabeli = [](const uint64_t* t) { return (reinterpret_cast<uint64_t>(t) + 0xFFFULL) & ~0xFFFULL; };
    for (size_t k = 0; k < bazy.size(); ++k) {
        OJ::Uklad u{};
        if (!uklad(0xE00000, bazy[k], &u)) { ++odrzucone; continue; }
        const VI::Wynik w = VI::sprawdz_plan_obrazu(&u, 0xE00000, 8);
        const size_t n = OJ::potrzebne_tablice_pt(u);
        if (w.etap != VI::Etap::OK || n > 8) ++zle;
        if (n > maks) maks = n;
        if (k % 97 == 0) {   // budowa produkcyjna na probce: pula 8 wystarcza, uzyte == potrzebne
            OJ::TabliceDolne4GiB t{reinterpret_cast<uint64_t(*)[512]>(pd.data()), pt0.data(),
                                   reinterpret_cast<uint64_t(*)[512]>(pula.data()), 8, 0};
            if (!OJ::zbuduj_dolne_4gib(u, t, pa_tabeli, 0) || t.uzyte_pt != n) ++zle;
        }
    }
    std::printf("  bazy %zu, odrzucone uklady %zu, maks PT %zu, naruszenia %zu\n", bazy.size(), odrzucone, maks, zle);
    SPRAWDZ(odrzucone == 0 && zle == 0);
    SPRAWDZ(maks == 8);   // ograniczenie jest scisle (nie tylko <=) - zero zapasu, zgodnie z przegladem V4

    // Obraz tozsamosciowy (MB2): tylko regiony okna (6).
    OJ::Uklad id{};
    SPRAWDZ(uklad(0xE00000, 0x100000, &id) && OJ::tozsamosciowy(id) && OJ::potrzebne_tablice_pt(id) == 6);

    // Granica przekroczona o strone: etap GRANICA_OBRAZU (zanim cokolwiek zostanie zbudowane).
    OJ::Uklad duzy{};
    SPRAWDZ(uklad(0xE01000, 0x7D000000, &duzy));
    VI::Wynik w = VI::sprawdz_plan_obrazu(&duzy, 0xE00000, 8);
    SPRAWDZ(w.etap == VI::Etap::GRANICA_OBRAZU && w.szczegol == 0xE01000);
    // Z pominieciem granicy (model obrazu v2/v3) plan potrzebuje 9 PT: etap POJEMNOSC_PT_OKNA, a budowa z pula 8 odmawia.
    bool znaleziono = false;
    for (uint64_t i = 0; i < 512 && !znaleziono; ++i) {
        OJ::Uklad u{};
        if (!uklad(0xE01000, 0x7D000000ULL + i * 0x1000, &u) || OJ::potrzebne_tablice_pt(u) != 9) continue;
        znaleziono = true;
        w = VI::sprawdz_plan_obrazu(&u, 0x1000000, 8);
        SPRAWDZ(w.etap == VI::Etap::POJEMNOSC_PT_OKNA && w.szczegol == 9);
        OJ::TabliceDolne4GiB t{reinterpret_cast<uint64_t(*)[512]>(pd.data()), pt0.data(),
                               reinterpret_cast<uint64_t(*)[512]>(pula.data()), 8, 0};
        SPRAWDZ(!OJ::zbuduj_dolne_4gib(u, t, pa_tabeli, 0));
    }
    SPRAWDZ(znaleziono);
    SPRAWDZ(VI::sprawdz_plan_obrazu(nullptr, 0xE00000, 8).etap == VI::Etap::PMM_NIEGOTOWY);
    OJ::Uklad zly{};
    SPRAWDZ(VI::sprawdz_plan_obrazu(&zly, 0xE00000, 8).etap == VI::Etap::PMM_NIEGOTOWY);
    OJ::Uklad dok{};
    SPRAWDZ(uklad(0xE00000, 0x7D000000, &dok) && VI::sprawdz_plan_obrazu(&dok, 0xE00000, 8).etap == VI::Etap::OK);
    SPRAWDZ(VI::sprawdz_plan_obrazu(&dok, 0xE00000, 7).etap == VI::Etap::POJEMNOSC_PT_OKNA ||
            OJ::potrzebne_tablice_pt(dok) <= 7);
}

/* ------------------------------------------------------------------------------------------------------------
 * Model tablic stron: tablice w pamieci hosta, "PA" przydzielane sztucznie; tabela(pa) -> wskaznik.
 * ---------------------------------------------------------------------------------------------------------- */
struct Tablice {
    std::vector<std::vector<uint64_t>> t;
    std::map<uint64_t, size_t> pa_na_idx;
    uint64_t nastepny = 0x20000000;
    uint64_t nowa() {
        t.emplace_back(512, 0);
        const uint64_t pa = nastepny;
        nastepny += 0x1000;
        pa_na_idx[pa] = t.size() - 1;
        return pa;
    }
    uint64_t* p(uint64_t pa) { auto it = pa_na_idx.find(pa); return it == pa_na_idx.end() ? nullptr : t[it->second].data(); }
};

static const HK::Zakres Z_HHDM[] = {{0x100000, 0x7F000000}, {0x80000000, 0xBFF00000}};
static const HK::Zakres W_HHDM[] = {{0x9001000, 0x97FF000}};
static const uint64_t NX = 1ULL << 63;

/* Niezalezny budowniczy HHDM wg kontraktu (nie kod vmm.cpp). Zwraca PA PML4. */
static uint64_t zbuduj_hhdm(Tablice& T, const HK::Rejestr& r, const OJ::Uklad& u, uint64_t* pa_pdp_out = nullptr) {
    const uint64_t pml4 = T.nowa(), pdp = T.nowa();
    T.p(pml4)[256] = pdp | VI::P | VI::W;
    if (pa_pdp_out) *pa_pdp_out = pdp;
    for (uint64_t g = 0; g < 4; ++g) {
        uint64_t pd = 0;
        for (uint64_t i = 0; i < 512; ++i) {
            const uint64_t reg = g * 0x40000000ULL + i * 0x200000ULL;
            if (!HK::przecina_rejestr(r, reg, 0x200000)) continue;
            if (!pd) { pd = T.nowa(); T.p(pdp)[g] = pd | VI::P | VI::W; }
            bool caly = true;
            for (uint64_t j = 0; j < 512 && caly; ++j) {
                const uint64_t s = reg + j * 0x1000;
                caly = HK::strona_w_rejestrze(r, s) && OJ::ramka_dopuszcza_zapis(u, s);
            }
            if (caly) { T.p(pd)[i] = reg | VI::P | VI::W | VI::PS | NX; continue; }
            const uint64_t pt = T.nowa();
            T.p(pd)[i] = pt | VI::P | VI::W;
            for (uint64_t j = 0; j < 512; ++j) {
                const uint64_t s = reg + j * 0x1000;
                if (HK::strona_w_rejestrze(r, s)) T.p(pt)[j] = s | VI::P | (OJ::ramka_dopuszcza_zapis(u, s) ? VI::W : 0) | NX;
            }
        }
    }
    return pml4;
}

/* Wpis liscia HHDM dla PA (4K albo 2M); pd_out - wpis PD. */
static uint64_t* lisc(Tablice& T, uint64_t pml4, uint64_t pa, uint64_t** pd_wpis = nullptr) {
    uint64_t* pdp = T.p(T.p(pml4)[256] & VI::MASKA_4K);
    uint64_t* pd = T.p(pdp[pa >> 30] & VI::MASKA_4K);
    uint64_t& e2 = pd[(pa >> 21) & 511];
    if (pd_wpis) *pd_wpis = &e2;
    if (e2 & VI::PS) return &e2;
    return &T.p(e2 & VI::MASKA_4K)[(pa >> 12) & 511];
}

static void test_walidacja_hhdm() {
    std::printf("[BS] C: walidacja tablic HHDM wobec rejestru (H1 etap 5, niezmiennik H4)\n");
    HK::Rejestr r{Z_HHDM, 2, W_HHDM, 1, false};
    OJ::Uklad u{};
    SPRAWDZ(uklad(0xD99000, 0x7D000000, &u));
    auto zapis = [&u](uint64_t pa) { return OJ::ramka_dopuszcza_zapis(u, pa); };
    using B = VI::BladTablic;
    auto waliduj = [&](Tablice& T, uint64_t pml4, uint64_t nx = NX) {
        return VI::waliduj_hhdm(T.p(pml4), [&T](uint64_t pa) -> const uint64_t* { return T.p(pa); }, r, zapis, nx);
    };
    {
        Tablice T;
        const uint64_t pml4 = zbuduj_hhdm(T, r, u);
        const VI::WynikWalidacji w = waliduj(T, pml4);
        SPRAWDZ(w.blad == B::OK);
        SPRAWDZ(waliduj(T, pml4, 0).blad == B::UPRAWNIENIA);   // NX obecny, choc EFER.NXE wylaczone
    }
    struct Mutacja { const char* nazwa; B oczekiwany; uint64_t adres; void (*f)(Tablice&, uint64_t); };
    const Mutacja m[] = {
        {"brak liscia strony z rejestru (4K)", B::BRAK_MAPOWANIA, 0x9000000,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0x9000000) = 0; }},
        {"lisc tylko do odczytu dla ramki zapisywalnej", B::UPRAWNIENIA, 0x9000000,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0x9000000) &= ~VI::W; }},
        {"bledne tlumaczenie (inna ramka)", B::TLUMACZENIE, 0x9000000,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0x9000000) += 0x1000; }},
        {"nadmiarowe mapowanie strony z wylaczenia", B::NADMIAROWE_MAPOWANIE, 0x9001000,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0x9001000) = 0x9001000 | VI::P | VI::W | NX; }},
        {"bit U w lisciu", B::UPRAWNIENIA, 0x9000000,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0x9000000) |= VI::U; }},
        {"brak NX w lisciu", B::UPRAWNIENIA, 0x9000000,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0x9000000) &= ~NX; }},
        {"zapisywalny alias ramki kodu obrazu", B::UPRAWNIENIA, 0x7D001000,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0x7D001000) |= VI::W; }},
        {"lisc 2M: brak (region RAM)", B::BRAK_MAPOWANIA, 0x40000000,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0x40000000) = 0; }},
        {"lisc 2M: tylko do odczytu", B::UPRAWNIENIA, 0xFFFF800040000000ULL,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0x40000000) &= ~VI::W; }},
        {"lisc 2M: inna ramka", B::TLUMACZENIE, 0xFFFF800040000000ULL,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0x40000000) += 0x200000; }},
        {"lisc 2M nad dziura (nadmiarowy)", B::NADMIAROWE_MAPOWANIE, 0x7F000000,
         [](Tablice& T, uint64_t p) {
             uint64_t* pdp = T.p(T.p(p)[256] & VI::MASKA_4K);
             T.p(pdp[1] & VI::MASKA_4K)[(0x7F000000 >> 21) & 511] = 0x7F000000 | VI::P | VI::W | VI::PS | NX; }},
        {"lisc 2M obejmujacy ramki kodu obrazu", B::UPRAWNIENIA, 0x7D000000,
         [](Tablice& T, uint64_t p) { uint64_t* e = nullptr; lisc(T, p, 0x7D000000, &e); *e = 0x7D000000 | VI::P | VI::W | VI::PS | NX; }},
        {"wpis PD bez W", B::WPIS_POSREDNI_FLAGI, 0xFFFF800009000000ULL,
         [](Tablice& T, uint64_t p) { uint64_t* e = nullptr; lisc(T, p, 0x9000000, &e); *e &= ~VI::W; }},
        {"wpis PD z U", B::WPIS_POSREDNI_FLAGI, 0xFFFF800009000000ULL,
         [](Tablice& T, uint64_t p) { uint64_t* e = nullptr; lisc(T, p, 0x9000000, &e); *e |= VI::U; }},
        {"wpis PD wskazuje nieznana tablice", B::TABELA_NIEZNANA, 0x10000000,
         [](Tablice& T, uint64_t p) { uint64_t* e = nullptr; lisc(T, p, 0x9000000, &e); *e = 0x10000000 | VI::P | VI::W; }},
        {"PDP[4] (>= 4 GiB) niepusty", B::POZA_OKNEM_HHDM, 0xFFFF800100000000ULL,
         [](Tablice& T, uint64_t p) { T.p(T.p(p)[256] & VI::MASKA_4K)[4] = 0x100000000ULL | VI::P | VI::W | VI::PS; }},
        {"brak PDP dla GiB z RAM", B::BRAK_MAPOWANIA, 0x80000000,
         [](Tablice& T, uint64_t p) { T.p(T.p(p)[256] & VI::MASKA_4K)[2] = 0; }},
        {"PML4[256] nieobecny", B::WPIS_POSREDNI_BRAK, 0xFFFF800000000000ULL,
         [](Tablice& T, uint64_t p) { T.p(p)[256] = 0; }},
        {"PML4[256] z U", B::WPIS_POSREDNI_FLAGI, 0xFFFF800000000000ULL,
         [](Tablice& T, uint64_t p) { T.p(p)[256] |= VI::U; }},
        {"wpis nieobecny z resztkowymi bitami", B::UPRAWNIENIA, 0x9001000,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0x9001000) = 0x9001000; }},
        {"ostatnia strona RAM ponizej 4 GiB bez liscia", B::BRAK_MAPOWANIA, 0xBFEFF000,
         [](Tablice& T, uint64_t p) { *lisc(T, p, 0xBFEFF000) = 0; }},
    };
    for (const Mutacja& x : m) {
        Tablice T;
        const uint64_t pml4 = zbuduj_hhdm(T, r, u);
        x.f(T, pml4);
        const VI::WynikWalidacji w = waliduj(T, pml4);
        const bool ok = w.blad == x.oczekiwany && w.adres == x.adres;
        if (!ok) std::printf("  mutacja '%s': blad %u adres 0x%llx (oczekiwano %u, 0x%llx)\n", x.nazwa, unsigned(w.blad),
                             (unsigned long long)w.adres, unsigned(x.oczekiwany), (unsigned long long)x.adres);
        SPRAWDZ(ok);
    }
    SPRAWDZ(VI::waliduj_hhdm(nullptr, [](uint64_t) -> const uint64_t* { return nullptr; }, r, zapis, NX).blad == B::KORZEN);
    // Rejestr przepelniony: kazde mapowanie jest nadmiarowe (walidacja nie przepusci HHDM bez rejestru).
    Tablice T;
    const uint64_t pml4 = zbuduj_hhdm(T, r, u);
    HK::Rejestr rp = r;
    rp.przepelniony = true;
    SPRAWDZ(VI::waliduj_hhdm(T.p(pml4), [&T](uint64_t pa) -> const uint64_t* { return T.p(pa); }, rp, zapis, NX).blad ==
            B::NADMIAROWE_MAPOWANIE);
}

/* =========================================================================================================== */
static void test_walidacja_okna() {
    std::printf("[BS] D: walidacja okna obrazu (plan produkcyjny zbuduj_dolne_4gib)\n");
    for (uint64_t pa0 : {0x7D000000ULL, 0x100000ULL, 0x7D0B4000ULL}) {
        OJ::Uklad u{};
        SPRAWDZ(uklad(0xDFC000, pa0, &u));
        Tablice T;
        const uint64_t pml4 = T.nowa(), pdp = T.nowa();
        uint64_t pd_pa[4];
        for (int g = 0; g < 4; ++g) { pd_pa[g] = T.nowa(); T.p(pdp)[g] = pd_pa[g] | VI::P | VI::W; }
        T.p(pml4)[0] = pdp | VI::P | VI::W;
        const uint64_t pt0 = T.nowa();
        uint64_t pula[8];
        for (int i = 0; i < 8; ++i) pula[i] = T.nowa();
        // zbuduj_dolne_4gib pisze do ciaglych tablic: bufory robocze, potem kopia do modelu z PA.
        static uint64_t pd[4][512], p0[512], pl[8][512];
        std::memset(pd, 0, sizeof pd); std::memset(p0, 0, sizeof p0); std::memset(pl, 0, sizeof pl);
        OJ::TabliceDolne4GiB t{pd, p0, pl, 8, 0};
        auto pa_tab = [&](const uint64_t* x) -> uint64_t {
            if (x == p0) return pt0;
            for (int i = 0; i < 8; ++i) if (x == pl[i]) return pula[i];
            return 0;
        };
        SPRAWDZ(OJ::zbuduj_dolne_4gib(u, t, pa_tab, NX));
        for (int g = 0; g < 4; ++g) std::memcpy(T.p(pd_pa[g]), pd[g], sizeof pd[g]);
        std::memcpy(T.p(pt0), p0, sizeof p0);
        for (int i = 0; i < 8; ++i) std::memcpy(T.p(pula[i]), pl[i], sizeof pl[i]);
        auto tab = [&T](uint64_t pa) -> const uint64_t* { return T.p(pa); };
        SPRAWDZ(VI::waliduj_okno_obrazu(T.p(pml4), tab, u, NX).blad == VI::BladTablic::OK);
        // Mutacje: strona okna z inna ramka / bez X na .text / z W na .text / nieobecna; strona NULL obecna; U w PDP.
        auto pte = [&](uint64_t va) -> uint64_t& {
            uint64_t* pdx = T.p(T.p(pdp)[va >> 30] & VI::MASKA_4K);
            return T.p(pdx[(va >> 21) & 511] & VI::MASKA_4K)[(va >> 12) & 511];
        };
        const uint64_t text = 0x150000, dane = 0x400000;
        uint64_t kopia = pte(text);
        pte(text) += 0x1000;
        SPRAWDZ(VI::waliduj_okno_obrazu(T.p(pml4), tab, u, NX).blad == VI::BladTablic::TLUMACZENIE);
        pte(text) = kopia | NX;
        SPRAWDZ(VI::waliduj_okno_obrazu(T.p(pml4), tab, u, NX).blad == VI::BladTablic::UPRAWNIENIA);
        pte(text) = kopia | VI::W;
        SPRAWDZ(VI::waliduj_okno_obrazu(T.p(pml4), tab, u, NX).blad == VI::BladTablic::UPRAWNIENIA);
        pte(text) = kopia;
        kopia = pte(dane);
        pte(dane) = 0;
        const VI::WynikWalidacji w = VI::waliduj_okno_obrazu(T.p(pml4), tab, u, NX);
        SPRAWDZ(w.blad == VI::BladTablic::BRAK_MAPOWANIA && w.adres == dane);
        pte(dane) = kopia;
        pte(0) = 0 | VI::P;
        SPRAWDZ(VI::waliduj_okno_obrazu(T.p(pml4), tab, u, NX).blad == VI::BladTablic::NADMIAROWE_MAPOWANIE);
        pte(0) = 0;
        T.p(pdp)[0] |= VI::U;
        SPRAWDZ(VI::waliduj_okno_obrazu(T.p(pml4), tab, u, NX).blad == VI::BladTablic::WPIS_POSREDNI_FLAGI);
        T.p(pdp)[0] &= ~VI::U;
        SPRAWDZ(VI::waliduj_okno_obrazu(T.p(pml4), tab, u, NX).blad == VI::BladTablic::OK);
        uint64_t* pdx = T.p(T.p(pdp)[0] & VI::MASKA_4K);
        const uint64_t e2 = pdx[1];
        pdx[1] = 0x200000 | VI::P | VI::W | VI::PS;   // region okna jako lisc 2 MiB (W^X niemozliwe)
        SPRAWDZ(VI::waliduj_okno_obrazu(T.p(pml4), tab, u, NX).blad == VI::BladTablic::WPIS_POSREDNI_FLAGI);
        pdx[1] = e2;
        SPRAWDZ(VI::waliduj_okno_obrazu(nullptr, tab, u, NX).blad == VI::BladTablic::KORZEN);
    }
}

/* ------------------------------------------------------------------------------------------------------------
 * Sekwencja InicjalizujVMM na modelu Ops (vmm.cpp: OpsInicjalizacjiVmm).
 * ---------------------------------------------------------------------------------------------------------- */
struct OpsModel {
    std::vector<std::string> log;
    OJ::Uklad u{};
    bool gotowy = false, pmm = true, hhdm = true, cr3_ignoruje = false;
    VI::Wynik przyg{VI::Etap::OK, 0, 0};
    VI::WynikWalidacji wh{VI::BladTablic::OK, 0}, wo{VI::BladTablic::OK, 0};
    uint64_t pa = 0x7D0C3000, cr3 = 0x7D0C2000;
    bool juz_gotowy() { log.push_back("juz_gotowy"); return gotowy; }
    bool pmm_gotowy() { log.push_back("pmm_gotowy"); return pmm; }
    const OJ::Uklad* uklad() { log.push_back("uklad"); return &u; }
    void wlacz_ochrony() { log.push_back("ochrony"); }
    VI::Wynik przygotuj() { log.push_back("przygotuj"); return przyg; }
    uint64_t pa_pml4() { log.push_back("pa"); return pa; }
    VI::WynikWalidacji waliduj_hhdm() { log.push_back("waliduj_hhdm"); return wh; }
    VI::WynikWalidacji waliduj_okno() { log.push_back("waliduj_okno"); return wo; }
    uint64_t czytaj_cr3() { log.push_back("czytaj_cr3"); return cr3; }
    void zapisz_cr3(uint64_t v) { log.push_back("zapisz_cr3:" + std::to_string(v)); if (!cr3_ignoruje) cr3 = v; }
    bool hhdm_czytelny(uint64_t) { log.push_back("hhdm_czytelny"); return hhdm; }
    void publikuj_wp() { log.push_back("pub_wp"); }
    void publikuj_straznika() { log.push_back("pub_straznik"); }
    void publikuj_gotowosc(uint64_t) { log.push_back("pub_gotowosc"); gotowy = true; }
    void publikuj_hhdm_pmm() { log.push_back("pub_hhdm"); }
    void zglos_gotowosc(uint64_t) { log.push_back("zglos"); }
    bool opublikowano() const {
        for (const std::string& s : log) if (s.rfind("pub_", 0) == 0 || s == "zglos") return true;
        return false;
    }
    size_t pozycja(const std::string& s) const {
        for (size_t i = 0; i < log.size(); ++i) if (log[i] == s) return i;
        return SIZE_MAX;
    }
};

static void test_sekwencja() {
    std::printf("[BS] E: sekwencja InicjalizujVMM - fail-closed, publikacja na koncu (H1)\n");
    auto nowy = []() { OpsModel o; uklad(0xD99000, 0x7D000000, &o.u); return o; };
    {   // Sukces: wszystkie etapy, publikacja w ustalonej kolejnosci, HHDM dla PMM ostatni.
        OpsModel o = nowy();
        const VI::Wynik w = VI::inicjalizuj(o, 0xE00000, 8);
        SPRAWDZ(w.etap == VI::Etap::OK && o.cr3 == o.pa);
        const size_t a = o.pozycja("waliduj_okno"), b = o.pozycja("pub_wp"), c = o.pozycja("pub_straznik"),
                     d = o.pozycja("pub_gotowosc"), e = o.pozycja("pub_hhdm"), f = o.pozycja("zglos"),
                     h = o.pozycja("hhdm_czytelny"), p = o.pozycja("przygotuj"), q = o.pozycja("ochrony");
        SPRAWDZ(q < p && p < a && a < h && h < b && b < c && c < d && d < e && e < f && f == o.log.size() - 1);
        // Ponowne wywolanie: nic nie jest budowane ani przelaczane.
        o.log.clear();
        SPRAWDZ(VI::inicjalizuj(o, 0xE00000, 8).etap == VI::Etap::OK && o.log.size() == 1);
    }
    struct P { const char* nazwa; VI::Etap etap; bool cr3_zapisany; void (*f)(OpsModel&); };
    const P p[] = {
        {"PMM niegotowy", VI::Etap::PMM_NIEGOTOWY, false, [](OpsModel& o) { o.pmm = false; }},
        {"granica obrazu", VI::Etap::GRANICA_OBRAZU, false, [](OpsModel& o) { uklad(0xE01000, 0x7D000000, &o.u); }},
        {"uklad niepoprawny", VI::Etap::PMM_NIEGOTOWY, false, [](OpsModel& o) { o.u = {}; }},
        {"przygotowanie: pula PT HHDM", VI::Etap::POJEMNOSC_PT_HHDM, false,
         [](OpsModel& o) { o.przyg = {VI::Etap::POJEMNOSC_PT_HHDM, 24, 0x1234000}; }},
        {"przygotowanie: dolne 4 GiB", VI::Etap::BUDOWA_DOLNYCH_4GIB, false,
         [](OpsModel& o) { o.przyg = {VI::Etap::BUDOWA_DOLNYCH_4GIB, 8, 8}; }},
        {"PA PML4 = 0", VI::Etap::PA_TABELI_STATYCZNEJ, false, [](OpsModel& o) { o.pa = 0; }},
        {"PA PML4 niewyrownany", VI::Etap::PA_TABELI_STATYCZNEJ, false, [](OpsModel& o) { o.pa = 0x7D0C3008; }},
        {"walidacja HHDM", VI::Etap::WALIDACJA_HHDM, false,
         [](OpsModel& o) { o.wh = {VI::BladTablic::BRAK_MAPOWANIA, 0x9000000}; }},
        {"walidacja okna", VI::Etap::WALIDACJA_OKNA_OBRAZU, false,
         [](OpsModel& o) { o.wo = {VI::BladTablic::TLUMACZENIE, 0x150000}; }},
        {"CR3 nie przyjal zapisu", VI::Etap::AKTYWACJA_CR3, true, [](OpsModel& o) { o.cr3_ignoruje = true; }},
        {"HHDM nieczytelny", VI::Etap::HHDM_NIEDOSTEPNY, true, [](OpsModel& o) { o.hhdm = false; }},
    };
    for (const P& x : p) {
        OpsModel o = nowy();
        x.f(o);
        const uint64_t cr3_przed = o.cr3;
        const VI::Wynik w = VI::inicjalizuj(o, 0xE00000, 8);
        bool ok = w.etap == x.etap && !o.opublikowano() && !o.gotowy && o.cr3 == cr3_przed;
        if (x.cr3_zapisany) {   // po zapisie CR3: ostatnia operacja przywraca poprzedni CR3
            ok = ok && o.log.back() == "zapisz_cr3:" + std::to_string(cr3_przed);
        } else {
            ok = ok && o.pozycja("zapisz_cr3:" + std::to_string(o.pa)) == SIZE_MAX;
        }
        if (x.etap == VI::Etap::GRANICA_OBRAZU || x.etap == VI::Etap::PMM_NIEGOTOWY)
            ok = ok && o.pozycja("przygotuj") == SIZE_MAX && o.pozycja("ochrony") == SIZE_MAX;
        if (!ok) {
            std::printf("  przypadek '%s': etap %u (oczekiwano %u), log:", x.nazwa, unsigned(w.etap), unsigned(x.etap));
            for (const std::string& s : o.log) std::printf(" %s", s.c_str());
            std::printf("\n");
        }
        SPRAWDZ(ok);
    }
    {   // Pojemnosc puli: wyczerpanie wykryte PRZED budowa.
        OpsModel o = nowy();
        const VI::Wynik w = VI::inicjalizuj(o, 0xE00000, OJ::potrzebne_tablice_pt(o.u) - 1);
        SPRAWDZ(w.etap == VI::Etap::POJEMNOSC_PT_OKNA && o.pozycja("przygotuj") == SIZE_MAX && !o.opublikowano());
    }
    SPRAWDZ(std::strlen(VI::opis_etapu(VI::Etap::HHDM_NIEDOSTEPNY)) > 0 && std::strcmp(VI::opis_etapu(VI::Etap::OK), "OK") == 0);
}

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) if (std::strcmp(argv[i], "--szybko") == 0) g_szybko = true;
    test_rejestr_i_decyzja();
    test_pojemnosc_pt();
    test_walidacja_hhdm();
    test_walidacja_okna();
    test_sekwencja();
    std::printf("[BS] WYNIK: OK=%u FAIL=%u\n", g_ok, g_bledy);
    return g_bledy ? 1 : 0;
}
