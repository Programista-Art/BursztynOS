// Faza 6-S.5a-KVM3-V6: test hosta polityki FAIL-STOP OBU obowiazkowych buforow diagnostycznych (magazyn zdarzen 80 stron,
// obraz fikstury Diag6s4 128 stron) oraz kontraktu rejestracji zwolnien formatu 5 (zadanie + kod wyniku PMM).
// Kompiluje TEN SAM kod co jadro diag v6 (narzedzia/fixtures/diag6s5a_r6/*.h) ze srodowiskiem-atrapa.
// Sprawdzana jest DECYZJA o zatrzymaniu i model kolejnosci wolajacego (kernel.cpp kopii) - NIE natywne cli; hlt.
// Uzycie: g++-13 -std=c++17 -DBURSZTYN_DIAG_6S5A_R6=1 -DDIAG6S5AR6_HOST=1 -I<katalog r6> test_magazyn_kvm3v6_host.cpp
#include "diag6s5ar6_epoki.h"
#include "diag6s5ar6_magazyn.h"

#include <cstdio>
#include <cstring>
#include <vector>

Diag6s5aR6Deskryptor g_diag6s5ar6_deskryptor;   // jak w jadrze (pmm.cpp kopii): globalny deskryptor w .bss
Diag6s5aR6Obraz g_diag6s5ar6_obraz;

namespace {
int ok = 0, bledy = 0;
void sprawdz(bool w, const char* opis) {
    if (w) ++ok; else { ++bledy; std::printf("FAIL %s\n", opis); }
}

constexpr uint64_t HHDM = 0xFFFF800000000000ULL;
constexpr uint64_t PA0 = 0x01050000ULL;

enum class Usterka { BRAK, NIEOBECNA, ZAPYTANIE_NIEUDANE, USER, RO, BEZ_NX, TRANSLACJA };

struct Atrapa {
    bool pmm = true, vmm = true, nx = true;
    uint64_t pa_przydzialu = PA0;
    int hhdm_tryb = 0;                     // 0 poprawny, 1 brak, 2 przesuniety o strone
    uint64_t baza = HHDM;
    Usterka usterka = Usterka::BRAK;
    uint64_t strona_usterki = 0;
    int lisc = 1;
    int przydzialy = 0;
    uint64_t pmm_przydzielone = 0;         // nigdy nie zmniejszane: srodowisko nie ma operacji zwolnienia
    std::vector<uint64_t> zapytania;
    int zerowania = 0;
    size_t zapytan_przed_zerowaniem = 0;
    uint64_t zerowane_va = 0, zerowane_n = 0;

    bool pmm_gotowy() { return pmm; }
    bool vmm_gotowy() { return vmm; }
    bool nx_gotowy() { return nx; }
    uint64_t przydziel_ciagle(uint64_t strony) {
        ++przydzialy;
        if (!pa_przydzialu) return 0;
        pmm_przydzielone += strony;
        return pa_przydzialu;
    }
    uint64_t baza_hhdm() { return baza; }
    uint64_t hhdm_zakres(uint64_t pa, uint64_t) {
        if (hhdm_tryb == 1) return 0;
        return baza + pa + (hhdm_tryb == 2 ? 4096 : 0);
    }
    bool mapowanie(uint64_t va, Diag6s5aR6Mapa& m) {
        const uint64_t i = (va - (baza + pa_przydzialu)) / 4096;
        zapytania.push_back(i);
        const uint64_t pa = pa_przydzialu + i * 4096;
        m = Diag6s5aR6Mapa{true, false, true, true, lisc != 1, lisc == 3 ? 2u : (lisc == 2 ? 3u : 4u), pa & ~0xFFFULL};
        if (lisc == 2) m.pa = pa & ~((1ULL << 21) - 1);
        if (lisc == 3) m.pa = pa & ~((1ULL << 30) - 1);
        if (i == strona_usterki) {
            switch (usterka) {
                case Usterka::NIEOBECNA: m.obecna = false; break;
                case Usterka::ZAPYTANIE_NIEUDANE: return false;
                case Usterka::USER: m.user = true; break;
                case Usterka::RO: m.zapis = false; break;
                case Usterka::BEZ_NX: m.nx = false; break;
                case Usterka::TRANSLACJA: m.pa += (lisc == 1 ? 4096 : (lisc == 2 ? (1ULL << 21) : (1ULL << 30))); break;
                case Usterka::BRAK: break;
            }
        }
        return true;
    }
    void zeruj(uint64_t va, uint64_t n) {
        ++zerowania;
        zapytan_przed_zerowaniem = zapytania.size();
        zerowane_va = va;
        zerowane_n = n;
    }
};

// Wspolny widok obu buforow: ten sam scenariusz porazki sprawdzany dla magazynu i obrazu.
struct Widok {
    uint32_t stan, kod;
    uint64_t pa_z, strony_z, strona, pa_pub, strony_pub;
    bool wskaznik;            // opublikowany wskaznik (magazyn / dane)
    bool uzbrojony;           // tylko magazyn (obraz: false)
    bool zatrzymanie;
};

Widok uruchom(int bufor, Atrapa& a) {
    if (bufor == 1) {
        Diag6s5aR6Deskryptor b;
        std::memset(&b, 0, sizeof(b));
        diag6s5ar6_uzbroj_z(b, a);
        return {b.stan_alokacji, b.kod_bledu, b.pa_zatrzymane, b.strony_zatrzymane, b.strona_bledu, b.pa_magazynu,
                b.strony_magazynu, b.magazyn != nullptr, b.uzbrojony == 1, diag6s5ar6_wymaga_zatrzymania(b)};
    }
    Diag6s5aR6Obraz o;
    std::memset(&o, 0, sizeof(o));
    diag6s5ar6_obraz_inicjuj_z(o, a);
    return {o.stan_alokacji, o.kod_bledu, o.pa_zatrzymane, o.strony_zatrzymane, o.strona_bledu, o.pa, o.strony,
            o.dane != nullptr, false, diag6s5ar6_obraz_wymaga_zatrzymania(o)};
}

const char* NAZWA[3] = {"", "magazyn", "obraz"};
uint64_t strony_bufora(int bufor) { return bufor == 1 ? DIAG6S5AR6_STRONY_MAGAZYNU : DIAG6S5AR6_STRONY_OBRAZU; }

void porazka_po_alokacji(int bufor, const char* opis, Atrapa a, uint32_t kod, uint64_t strona) {
    const uint64_t S = strony_bufora(bufor);
    const Widok w = uruchom(bufor, a);
    char t[256];
    std::snprintf(t, sizeof(t), "[%s] %s: kod %u (oczekiwany %u)", NAZWA[bufor], opis, w.kod, kod);
    sprawdz(w.kod == kod && w.stan == DIAG6S5AR6_ALOKACJA_BLAD, t);
    std::snprintf(t, sizeof(t), "[%s] %s: brak zerowania przez odrzucone mapowanie", NAZWA[bufor], opis);
    sprawdz(a.zerowania == 0, t);
    std::snprintf(t, sizeof(t), "[%s] %s: dokladne metadane zatrzymania (pa, strony) i ramki nadal przydzielone", NAZWA[bufor], opis);
    sprawdz(a.pmm_przydzielone == S && w.pa_z == a.pa_przydzialu && w.strony_z == S, t);
    std::snprintf(t, sizeof(t), "[%s] %s: brak publikacji (wskaznik, pa, strony), rejestrator nieuzbrojony", NAZWA[bufor], opis);
    sprawdz(!w.wskaznik && w.pa_pub == 0 && w.strony_pub == 0 && !w.uzbrojony, t);
    std::snprintf(t, sizeof(t), "[%s] %s: indeks strony bledu", NAZWA[bufor], opis);
    sprawdz(w.strona == strona, t);
    std::snprintf(t, sizeof(t), "[%s] %s: weryfikacja przerwana na stronie bledu", NAZWA[bufor], opis);
    sprawdz(strona == DIAG6S5AR6_BRAK_STRONY ? a.zapytania.empty() : (a.zapytania.size() == strona + 1), t);
    std::snprintf(t, sizeof(t), "[%s] %s: wymagane zatrzymanie diagnostyczne", NAZWA[bufor], opis);
    sprawdz(w.zatrzymanie, t);
}

void testy_bufora(int bufor) {
    const uint64_t S = strony_bufora(bufor);
    const uint64_t N = S * 4096;
    char t[200];
    {
        Atrapa a;
        const Widok w = uruchom(bufor, a);
        std::snprintf(t, sizeof(t), "[%s] S1 sukces: GOTOWY, opublikowany, bez zatrzymania", NAZWA[bufor]);
        sprawdz(w.stan == DIAG6S5AR6_ALOKACJA_GOTOWY && w.kod == 0 && w.wskaznik && w.pa_pub == PA0 && w.strony_pub == S &&
                !w.zatrzymanie && (bufor != 1 || w.uzbrojony), t);
        std::snprintf(t, sizeof(t), "[%s] S2 jedno zerowanie calego zakresu PO weryfikacji wszystkich stron", NAZWA[bufor]);
        sprawdz(a.zerowania == 1 && a.zapytan_przed_zerowaniem == S && a.zerowane_va == HHDM + PA0 && a.zerowane_n == N, t);
        std::snprintf(t, sizeof(t), "[%s] S3 weryfikowany pelny przedzial 0..%llu", NAZWA[bufor], (unsigned long long)(S - 1));
        sprawdz(a.zapytania.size() == S && a.zapytania.front() == 0 && a.zapytania.back() == S - 1, t);
        std::snprintf(t, sizeof(t), "[%s] S4 metadane wlasnosci = opublikowany przydzial", NAZWA[bufor]);
        sprawdz(w.pa_z == PA0 && w.strony_z == S && w.strona == DIAG6S5AR6_BRAK_STRONY && a.przydzialy == 1, t);
    }
    for (int lisc = 2; lisc <= 3; ++lisc) {
        Atrapa a; a.lisc = lisc;
        std::snprintf(t, sizeof(t), "[%s] S5 liscie %s: translacja z przesunieciem", NAZWA[bufor], lisc == 2 ? "2 MiB" : "1 GiB");
        sprawdz(uruchom(bufor, a).stan == DIAG6S5AR6_ALOKACJA_GOTOWY, t);
        Atrapa c; c.lisc = lisc; c.usterka = Usterka::TRANSLACJA; c.strona_usterki = 40;
        porazka_po_alokacji(bufor, lisc == 2 ? "S6 lisc 2 MiB zla ramka" : "S6 lisc 1 GiB zla ramka", c, DIAG6S5AR6_TRANSLACJA, 40);
    }
    struct { const char* opis; bool pmm, vmm, nx; uint32_t kod; } bez[] = {
        {"F1 PMM niegotowy", false, true, true, DIAG6S5AR6_NIEGOTOWE},
        {"F2 VMM/HHDM niegotowe", true, false, true, DIAG6S5AR6_NIEGOTOWE},
        {"F3 brak NX w CPU", true, true, false, DIAG6S5AR6_BRAK_NX_CPU}};
    for (auto& x : bez) {
        Atrapa a; a.pmm = x.pmm; a.vmm = x.vmm; a.nx = x.nx;
        const Widok w = uruchom(bufor, a);
        std::snprintf(t, sizeof(t), "[%s] %s: kod, brak alokacji i zatrzymanych ramek, zatrzymanie", NAZWA[bufor], x.opis);
        sprawdz(w.kod == x.kod && a.przydzialy == 0 && w.pa_z == 0 && w.strony_z == 0 && !w.wskaznik && a.zerowania == 0 &&
                w.zatrzymanie, t);
    }
    {
        Atrapa a; a.pa_przydzialu = 0;
        const Widok w = uruchom(bufor, a);
        std::snprintf(t, sizeof(t), "[%s] F4 brak ramek (alokacja nieudana): kod 2, nic nie zatrzymano, zatrzymanie", NAZWA[bufor]);
        sprawdz(w.kod == DIAG6S5AR6_BRAK_RAMEK && a.przydzialy == 1 && a.pmm_przydzielone == 0 && w.pa_z == 0 && !w.wskaznik &&
                w.zatrzymanie, t);
    }
    { Atrapa a; a.hhdm_tryb = 1; porazka_po_alokacji(bufor, "F5 HHDM niedostepny dla zakresu", a, DIAG6S5AR6_ZAKRES_HHDM, DIAG6S5AR6_BRAK_STRONY); }
    { Atrapa a; a.hhdm_tryb = 2; porazka_po_alokacji(bufor, "F6 VA HHDM != baza + pa", a, DIAG6S5AR6_ZAKRES_HHDM, DIAG6S5AR6_BRAK_STRONY); }
    const uint64_t strony_testu[] = {0, S / 2 - 3, S - 1};
    const char* nazwy[] = {"pierwsza", "posrednia", "ostatnia"};
    struct { Usterka u; uint32_t kod; const char* opis; } usterki[] = {
        {Usterka::NIEOBECNA, DIAG6S5AR6_STRONA_NIEOBECNA, "brak mapowania"},
        {Usterka::ZAPYTANIE_NIEUDANE, DIAG6S5AR6_STRONA_NIEOBECNA, "zapytanie VMM nieudane"},
        {Usterka::RO, DIAG6S5AR6_STRONA_RO, "uprawnienia: tylko do odczytu"},
        {Usterka::TRANSLACJA, DIAG6S5AR6_TRANSLACJA, "niepoprawna translacja"},
        {Usterka::USER, DIAG6S5AR6_STRONA_USER, "uprawnienia: dostep uzytkownika"},
        {Usterka::BEZ_NX, DIAG6S5AR6_STRONA_BEZ_NX, "uprawnienia: brak NX"}};
    for (auto& u : usterki) {
        for (int k = 0; k < 3; ++k) {
            Atrapa a; a.usterka = u.u; a.strona_usterki = strony_testu[k];
            char opis[120];
            std::snprintf(opis, sizeof(opis), "F7 %s, strona %s", u.opis, nazwy[k]);
            porazka_po_alokacji(bufor, opis, a, u.kod, strony_testu[k]);
        }
    }
    { Atrapa a; a.pa_przydzialu = PA0 + 8; porazka_po_alokacji(bufor, "F8 pa niewyrownany", a, DIAG6S5AR6_ZAKRES_PA, DIAG6S5AR6_BRAK_STRONY); }
    { Atrapa a; a.pa_przydzialu = 0xFFFFFFFFFFFF0000ULL; porazka_po_alokacji(bufor, "F9 pa + n przepelnia", a, DIAG6S5AR6_ZAKRES_PA, DIAG6S5AR6_BRAK_STRONY); }
    { Atrapa a; a.pa_przydzialu = 0x0000800000000000ULL; porazka_po_alokacji(bufor, "F10 HHDM + pa przepelnia", a, DIAG6S5AR6_ZAKRES_HHDM, DIAG6S5AR6_BRAK_STRONY); }
    { Atrapa a; a.pa_przydzialu = 0x0000800000001000ULL; porazka_po_alokacji(bufor, "F10b zawiniecie do niezerowego VA", a, DIAG6S5AR6_ZAKRES_HHDM, DIAG6S5AR6_BRAK_STRONY); }
    { Atrapa a; a.pa_przydzialu = 0x0000800000000000ULL - 0x1000; porazka_po_alokacji(bufor, "F11 koniec VA poza 2^64", a, DIAG6S5AR6_ZAKRES_HHDM, DIAG6S5AR6_BRAK_STRONY); }
    {
        Atrapa a; a.pa_przydzialu = 0x0000800000000000ULL - N;
        std::snprintf(t, sizeof(t), "[%s] F12 wylaczny koniec dokladnie 2^64 arytmetycznie poprawny", NAZWA[bufor]);
        sprawdz(uruchom(bufor, a).stan == DIAG6S5AR6_ALOKACJA_GOTOWY, t);
    }
}
}  // namespace

// ---- Model kolejnosci wolajacego (kernel.cpp kopii v6): obraz -> Diag6s4::przebieg -> magazyn -> Diag6s5a::przebieg.
// Zatrzymanie = koniec sekwencji (natywnie cli; hlt bez powrotu). Zwraca liczbe wykonanych krokow obciazenia.
struct Sekwencja {
    int diag6s4 = 0, diag6s5a = 0, zatrzymanie = 0;
    uint32_t ktory = 0;
    char* opublikowany_obraz = nullptr;
};
static Sekwencja wykonaj_sekwencje(Atrapa& ao, Atrapa& am) {
    Sekwencja q;
    std::memset(&g_diag6s5ar6_obraz, 0, sizeof(g_diag6s5ar6_obraz));
    std::memset(&g_diag6s5ar6_deskryptor, 0, sizeof(g_diag6s5ar6_deskryptor));
    diag6s5ar6_obraz_inicjuj_z(g_diag6s5ar6_obraz, ao);
    if (diag6s5ar6_obraz_wymaga_zatrzymania(g_diag6s5ar6_obraz)) { q.zatrzymanie = 1; q.ktory = DIAG6S5AR6_BUFOR_OBRAZ; return q; }
    q.opublikowany_obraz = g_diag6s5ar6_obraz.dane;
    ++q.diag6s4;
    diag6s5ar6_uzbroj_z(g_diag6s5ar6_deskryptor, am);
    if (diag6s5ar6_wymaga_zatrzymania(g_diag6s5ar6_deskryptor)) { q.zatrzymanie = 1; q.ktory = DIAG6S5AR6_BUFOR_MAGAZYN; return q; }
    ++q.diag6s5a;
    return q;
}

// ---- rejestracja zwolnien formatu 5
static Diag6s5aR6Zdarzenie g_magazyn_testu[DIAG6S5AR6_POJEMNOSC];
static void uzbroj_testowo(Diag6s5aR6Deskryptor& b, uint64_t pojemnosc) {
    std::memset(&b, 0, sizeof(b));
    b.magia = DIAG6S5AR6_MAGIA; b.wersja = DIAG6S5AR6_WERSJA; b.pojemnosc = static_cast<uint32_t>(pojemnosc);
    b.magazyn = reinterpret_cast<Diag6s5aR6Magazyn*>(g_magazyn_testu);
    b.tryb = DIAG6S5AR6_TRYB_PELNY; b.stan = DIAG6S5AR6_STAN_OTWARTA; b.uzbrojony = 1;
    b.stan_alokacji = DIAG6S5AR6_ALOKACJA_GOTOWY;
}
static int g_pmm_wywolania = 0;
static uint32_t pmm_atrapa(uint32_t kod) { ++g_pmm_wywolania; return kod; }
// model produkcyjnego opakowania zgodnosci: ZwolnijRamke -> (void)PmmZwolnijRamke (jedyna sciezka rejestrujaca)
static uint32_t PmmZwolnijRamke_model(Diag6s5aR6Deskryptor& b, uint64_t pa, uint32_t kod) {
    return diag6s5ar6_zwolnienie_w(b, false, pa, 1, 0x1234, [&]() { return pmm_atrapa(kod); });
}
static void ZwolnijRamke_model(Diag6s5aR6Deskryptor& b, uint64_t pa, uint32_t kod) { (void)PmmZwolnijRamke_model(b, pa, kod); }

static void testy_zdarzen() {
    Diag6s5aR6Deskryptor b;
    uzbroj_testowo(b, DIAG6S5AR6_POJEMNOSC);
    g_pmm_wywolania = 0;
    const uint32_t k0 = PmmZwolnijRamke_model(b, 0x200000, 0);
    sprawdz(k0 == 0 && b.zapisane == 2 && g_pmm_wywolania == 1, "E1 zwolnienie pojedyncze: zadanie + wynik, PMM wywolany raz, kod zwrocony bez zmian");
    const Diag6s5aR6Zdarzenie& z0 = g_magazyn_testu[0];
    const Diag6s5aR6Zdarzenie& z1 = g_magazyn_testu[1];
    sprawdz(z0.rodzaj == DIAG6S5AR6_PMM_ZADANIE_ZWOLNIENIA && z1.rodzaj == DIAG6S5AR6_PMM_WYNIK_ZWOLNIENIA_KOD &&
            z0.pa == 0x200000 && z1.pa == 0x200000 && z1.poziom == 0 && z1.numer == z0.numer + 1 && z0.numer == 1,
            "E2 para 2 + 10: ten sam pa, kolejne numery, poziom = kod 0 (ZWOLNIONA)");
    for (uint32_t kod = 1; kod <= DIAG6S5AR6_KOD_WYNIKU_MAKS; ++kod) (void)PmmZwolnijRamke_model(b, 0x300000 + kod * 4096, kod);
    bool kody = true;
    for (uint32_t kod = 1; kod <= DIAG6S5AR6_KOD_WYNIKU_MAKS; ++kod) {
        const Diag6s5aR6Zdarzenie& w = g_magazyn_testu[1 + 2 * kod];
        kody = kody && w.rodzaj == DIAG6S5AR6_PMM_WYNIK_ZWOLNIENIA_KOD && w.poziom == kod;
    }
    sprawdz(kody && b.zapisane == 2 + 2 * DIAG6S5AR6_KOD_WYNIKU_MAKS, "E3 odmowy PMM zapisane z RZECZYWISTYM kodem (1..6), nie jako zwolnienia");
    const uint64_t przed = b.zapisane;
    g_pmm_wywolania = 0;
    ZwolnijRamke_model(b, 0x500000, 0);
    sprawdz(b.zapisane == przed + 2 && g_pmm_wywolania == 1, "E4 opakowanie zgodnosci: jedno zadanie i jeden wynik (brak podwojnego liczenia)");
    const uint64_t p2 = b.zapisane;
    const uint32_t kc = diag6s5ar6_zwolnienie_w(b, true, 0x800000, 16, 0x99, [&]() { return pmm_atrapa(6); });
    const Diag6s5aR6Zdarzenie& c0 = g_magazyn_testu[p2];
    const Diag6s5aR6Zdarzenie& c1 = g_magazyn_testu[p2 + 1];
    sprawdz(kc == 6 && c0.rodzaj == DIAG6S5AR6_PMM_ZADANIE_ZWOLNIENIA_CIAGLEGO && c0.poziom == 16 &&
            c1.rodzaj == DIAG6S5AR6_PMM_WYNIK_ZWOLNIENIA_CIAGLEGO_KOD && c1.poziom == 6 && c1.pa == 0x800000,
            "E5 zwolnienie ciagle: zadanie 6 (16 ramek) + wynik 11 z kodem (6 = zatrzymana, zadna ramka nie wrocila)");
    const uint64_t p3 = b.zapisane;
    (void)diag6s5ar6_zwolnienie_w(b, true, 0x900000, 0x100000005ULL, 0, [&]() { return pmm_atrapa(1); });
    sprawdz(g_magazyn_testu[p3].poziom == 0xFFFFFFFFU, "E6 liczba ramek > 2^32-1 obcieta do 0xFFFFFFFF (nie zawinieta do 5)");
    const uint64_t p4 = b.zapisane;
    (void)PmmZwolnijRamke_model(b, 0, 1);
    sprawdz(b.zapisane == p4 + 2 && g_magazyn_testu[p4].pa == 0 && g_magazyn_testu[p4 + 1].poziom == 1,
            "E7 adres 0 tez rejestrowany (zadanie + ADRES_NIEPOPRAWNY) - kazde wywolanie PMM widoczne");
    // tryb TYLKO_STAN: brak rekordow, PMM nadal wywolany, liczone 'nieobserwowane'
    b.tryb = DIAG6S5AR6_TRYB_TYLKO_STAN;
    const uint64_t p5 = b.zapisane, s5 = b.sekwencja;
    g_pmm_wywolania = 0;
    const uint32_t kt = PmmZwolnijRamke_model(b, 0x600000, 0);
    sprawdz(kt == 0 && g_pmm_wywolania == 1 && b.zapisane == p5 && b.sekwencja == s5 && b.nieobserwowane == 2,
            "E8 TYLKO_STAN: bez rekordow i sekwencji, 2 nieobserwowane, wynik PMM zwrocony");
    // nieuzbrojony: brak zapisu (przed publikacja magazynu)
    Diag6s5aR6Deskryptor n;
    std::memset(&n, 0, sizeof(n));
    g_pmm_wywolania = 0;
    sprawdz(PmmZwolnijRamke_model(n, 0x700000, 4) == 4 && g_pmm_wywolania == 1 && n.zapisane == 0 && n.sekwencja == 0,
            "E9 nieuzbrojony: zero zapisow (magazyn nieopublikowany nie jest dotykany), PMM wywolany");
    // przepelnienie: bez zawijania; wynik po zadaniu odrzucony i liczony
    Diag6s5aR6Deskryptor m;
    uzbroj_testowo(m, 3);
    m.epoka = 5;
    (void)PmmZwolnijRamke_model(m, 0x1000, 0);
    (void)PmmZwolnijRamke_model(m, 0x2000, 0);
    sprawdz(m.zapisane == 3 && m.odrzucone == 1 && m.odrzucone_lacznie == 1 && m.epoki_przepelnione == 1 &&
            (m.maska_przepelnionych & (1ULL << 5)) && m.sekwencja == 4,
            "E10 przepelnienie: bez zawijania, odrzucenie liczone, epoka oznaczona, sekwencja ciagla");
}

int main() {
    testy_bufora(1);
    testy_bufora(2);
    // ---- ponowna inicjalizacja
    {
        Atrapa a;
        Diag6s5aR6Deskryptor b; std::memset(&b, 0, sizeof(b));
        diag6s5ar6_uzbroj_z(b, a);
        diag6s5ar6_uzbroj_z(b, a);
        sprawdz(a.przydzialy == 1 && b.kod_bledu == DIAG6S5AR6_PONOWNA && b.uzbrojony == 0 && a.zerowania == 1 &&
                diag6s5ar6_wymaga_zatrzymania(b), "R1 magazyn: ponowna inicjalizacja = kod 5, bez drugiej alokacji, zatrzymanie");
        Atrapa c;
        Diag6s5aR6Obraz o; std::memset(&o, 0, sizeof(o));
        diag6s5ar6_obraz_inicjuj_z(o, c);
        diag6s5ar6_obraz_inicjuj_z(o, c);
        sprawdz(c.przydzialy == 1 && o.kod_bledu == DIAG6S5AR6_PONOWNA && o.dane == nullptr && c.zerowania == 1 &&
                o.pa_zatrzymane == PA0 && o.strony_zatrzymane == 128 && diag6s5ar6_obraz_wymaga_zatrzymania(o),
                "R2 obraz: ponowna inicjalizacja = kod 5, wskaznik wycofany, metadane zatrzymania zachowane, zatrzymanie");
    }
    // ---- format deskryptora 5
    {
        Atrapa a;
        Diag6s5aR6Deskryptor b; std::memset(&b, 0, sizeof(b));
        diag6s5ar6_uzbroj_z(b, a);
        sprawdz(b.magia == DIAG6S5AR6_MAGIA && b.wersja == 5 && b.pojemnosc == 8192 && b.rozmiar_rekordu == 40 &&
                b.rozmiar_magazynu == 327680 && b.strony_magazynu == 80 && b.stan == DIAG6S5AR6_STAN_OTWARTA &&
                b.tryb == DIAG6S5AR6_TRYB_PELNY, "D1 deskryptor formatu 5: EKOP5RDZ, wersja 5, 8192 x 40 B, 80 stron");
        Atrapa c;
        Diag6s5aR6Obraz o; std::memset(&o, 0, sizeof(o));
        diag6s5ar6_obraz_inicjuj_z(o, c);
        sprawdz(o.magia == DIAG6S5AR6_OBRAZ_MAGIA && o.wersja == 1 && o.rozmiar == 524288 && o.strony == 128,
                "D2 deskryptor obrazu: OBRAZ6R6, 524 288 B, 128 stron (pojemnosc dawnego bufora .bss bez zmian)");
    }
    // ---- spojnosc wymagana do kontynuacji (kazde odstepstwo = zatrzymanie)
    {
        Atrapa a;
        Diag6s5aR6Deskryptor b; std::memset(&b, 0, sizeof(b));
        diag6s5ar6_uzbroj_z(b, a);
        Diag6s5aR6Deskryptor c = b; c.magazyn = nullptr;
        Diag6s5aR6Deskryptor d = b; d.kod_bledu = 4;
        Diag6s5aR6Deskryptor e = b; e.uzbrojony = 0;
        Diag6s5aR6Deskryptor f = b; f.pa_zatrzymane = PA0 + 4096;
        Diag6s5aR6Deskryptor g; std::memset(&g, 0, sizeof(g));
        Diag6s5aR6Deskryptor h = b; h.strony_zatrzymane = 79;
        Diag6s5aR6Deskryptor i = b; i.wersja = 4;
        sprawdz(diag6s5ar6_wymaga_zatrzymania(c) && diag6s5ar6_wymaga_zatrzymania(d) && diag6s5ar6_wymaga_zatrzymania(e) &&
                diag6s5ar6_wymaga_zatrzymania(f) && diag6s5ar6_wymaga_zatrzymania(g) && diag6s5ar6_wymaga_zatrzymania(h) &&
                diag6s5ar6_wymaga_zatrzymania(i), "Z1 magazyn: kazdy niespojny / nieinicjalizowany stan wymaga zatrzymania");
        Atrapa c2;
        Diag6s5aR6Obraz o; std::memset(&o, 0, sizeof(o));
        diag6s5ar6_obraz_inicjuj_z(o, c2);
        Diag6s5aR6Obraz o1 = o; o1.dane = nullptr;
        Diag6s5aR6Obraz o2 = o; o2.kod_bledu = 9;
        Diag6s5aR6Obraz o3 = o; o3.pa_zatrzymane = PA0 + 4096;
        Diag6s5aR6Obraz o4; std::memset(&o4, 0, sizeof(o4));
        Diag6s5aR6Obraz o5 = o; o5.strony = 127;
        Diag6s5aR6Obraz o6 = o; o6.stan_alokacji = DIAG6S5AR6_ALOKACJA_BLAD;
        Diag6s5aR6Obraz o7 = o; o7.magia = 0;
        Diag6s5aR6Obraz o8 = o; o8.strony_zatrzymane = 127;
        Diag6s5aR6Obraz o9 = o; o9.rozmiar = 4096;
        sprawdz(diag6s5ar6_obraz_wymaga_zatrzymania(o8) && diag6s5ar6_obraz_wymaga_zatrzymania(o9),
                "Z2b obraz: strony_zatrzymane / rozmiar niezgodne z przydzialem -> zatrzymanie");
        sprawdz(!diag6s5ar6_obraz_wymaga_zatrzymania(o) && diag6s5ar6_obraz_wymaga_zatrzymania(o1) &&
                diag6s5ar6_obraz_wymaga_zatrzymania(o2) && diag6s5ar6_obraz_wymaga_zatrzymania(o3) &&
                diag6s5ar6_obraz_wymaga_zatrzymania(o4) && diag6s5ar6_obraz_wymaga_zatrzymania(o5) &&
                diag6s5ar6_obraz_wymaga_zatrzymania(o6) && diag6s5ar6_obraz_wymaga_zatrzymania(o7),
                "Z2 obraz: poprawny GOTOWY kontynuuje; kazdy inny stan wymaga zatrzymania");
    }
    // ---- sekwencja wolajacego: brak obciazenia po porazce obowiazkowego bufora; inicjalizacja czesciowa
    {
        Atrapa ao, am;
        const Sekwencja q = wykonaj_sekwencje(ao, am);
        sprawdz(q.diag6s4 == 1 && q.diag6s5a == 1 && q.zatrzymanie == 0 && q.opublikowany_obraz == reinterpret_cast<char*>(HHDM + PA0),
                "Q1 oba bufory GOTOWE: Diag6s4 i Diag6s5a wykonane; obraz opublikowany po weryfikacji");
    }
    {
        Atrapa ao, am; ao.usterka = Usterka::RO; ao.strona_usterki = 127;
        const Sekwencja q = wykonaj_sekwencje(ao, am);
        sprawdz(q.diag6s4 == 0 && q.diag6s5a == 0 && q.zatrzymanie == 1 && q.ktory == DIAG6S5AR6_BUFOR_OBRAZ &&
                am.przydzialy == 0 && g_diag6s5ar6_obraz.dane == nullptr && g_diag6s5ar6_obraz.pa_zatrzymane == PA0,
                "Q2 porazka obrazu (ostatnia strona): zatrzymanie PRZED Diag6s4, magazyn nieprzydzielony, obraz nieopublikowany");
    }
    {
        Atrapa ao, am; am.usterka = Usterka::BEZ_NX; am.strona_usterki = 0; am.pa_przydzialu = 0x02000000;
        const Sekwencja q = wykonaj_sekwencje(ao, am);
        sprawdz(q.diag6s4 == 1 && q.diag6s5a == 0 && q.zatrzymanie == 1 && q.ktory == DIAG6S5AR6_BUFOR_MAGAZYN &&
                g_diag6s5ar6_obraz.stan_alokacji == DIAG6S5AR6_ALOKACJA_GOTOWY && g_diag6s5ar6_obraz.pa_zatrzymane == PA0 &&
                g_diag6s5ar6_deskryptor.pa_zatrzymane == 0x02000000 && g_diag6s5ar6_deskryptor.strony_zatrzymane == 80 &&
                ao.pmm_przydzielone == 128 && am.pmm_przydzielone == 80,
                "Q3 inicjalizacja czesciowa (obraz OK, magazyn BLAD): brak Diag6s5a, oba przydzialy zatrzymane z dokladnymi metadanymi");
    }
    {
        Atrapa ao, am; ao.pa_przydzialu = 0;
        const Sekwencja q = wykonaj_sekwencje(ao, am);
        sprawdz(q.zatrzymanie == 1 && q.diag6s4 == 0 && g_diag6s5ar6_obraz.pa_zatrzymane == 0 &&
                g_diag6s5ar6_obraz.kod_bledu == DIAG6S5AR6_BRAK_RAMEK, "Q4 brak ramek dla obrazu: zatrzymanie, nic nie zatrzymano");
    }
    testy_zdarzen();
    // ---- linia bledu
    {
        char duzy[256];
        const size_t d = diag6s5ar6_linia_bledu(duzy, sizeof(duzy), DIAG6S5AR6_BUFOR_OBRAZ, 8, 2, 127, PA0, 128);
        sprawdz(d < sizeof(duzy) && std::strncmp(duzy, "[6S5A-R6] KRYTYCZNY BLAD", 24) == 0 && std::strstr(duzy, " obraz BLAD ") &&
                std::strstr(duzy, "kod=0x0000000000000008") && std::strstr(duzy, "strona=0x000000000000007f") &&
                std::strstr(duzy, "pa_z=0x0000000001050000") && std::strstr(duzy, "strony_z=0x0000000000000080") && duzy[d - 1] == '\n',
                "L1 linia COM1 obrazu: znacznik KRYTYCZNY BLAD, kod, strona, zatrzymane ramki, pelna linia");
        const size_t dm = diag6s5ar6_linia_bledu(duzy, sizeof(duzy), DIAG6S5AR6_BUFOR_MAGAZYN, 0xFFFFFFFFu, 0xFFFFFFFFu, ~0ULL, ~0ULL, ~0ULL);
        sprawdz(dm < sizeof(duzy) && duzy[dm - 1] == '\n' && std::strstr(duzy, " magazyn BLAD "), "L2 linia magazynu z maksymalnymi wartosciami miesci sie (z \\n)");
        bool cale = true;
        for (size_t r : {size_t(1), size_t(2), size_t(17), size_t(64)}) {
            char maly[80];
            std::memset(maly, 'Z', sizeof(maly));
            const size_t dl = diag6s5ar6_linia_bledu(maly, r, 1, 1, 2, 3, 4, 5);
            cale = cale && dl < r && maly[dl] == 0 && maly[r] == 'Z';
        }
        sprawdz(cale && diag6s5ar6_linia_bledu(nullptr, 10, 1, 0, 0, 0, 0, 0) == 0 && diag6s5ar6_linia_bledu(duzy, 0, 1, 0, 0, 0, 0, 0) == 0,
                "L3 linia ograniczona rozmiarem bufora");
    }
    std::printf("[6S5A-KVM3V6-HOST] ok=%d fail=%d (decyzje i model kolejnosci na hoscie; natywne cli;hlt NIE)\n", ok, bledy);
    return bledy ? 1 : 0;
}
