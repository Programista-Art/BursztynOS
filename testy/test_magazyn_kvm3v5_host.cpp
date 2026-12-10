// Faza 6-S.5a-KVM3-V5: test hosta polityki FAIL-STOP inicjalizacji magazynu diagnostycznego (V4N-1).
// Kompiluje TEN SAM kod co jadro diag v5 (narzedzia/fixtures/diag6s5a_r5/diag6s5ar5_magazyn.h) ze srodowiskiem-atrapa.
// Test hosta sprawdza DECYZJE o zatrzymaniu (diag6s5ar5_wymaga_zatrzymania) - NIE dowodzi natywnego zachowania
// cli; hlt (funkcja zatrzymania jadra nie jest tu linkowana ani wykonywana).
// Uzycie: g++-13 -std=c++17 -DBURSZTYN_DIAG_6S5A_R4=1 -I<katalog naglowkow r5> test_magazyn_kvm3v5_host.cpp
#include "diag6s5ar5_epoki.h"
#include "diag6s5ar5_magazyn.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace {
int ok = 0, bledy = 0;
void sprawdz(bool w, const char* opis) {
    if (w) ++ok; else { ++bledy; std::printf("FAIL %s\n", opis); }
}

constexpr uint64_t HHDM = 0xFFFF800000000000ULL;
constexpr uint64_t PA0 = 0x01050000ULL;
constexpr uint64_t STRONY = DIAG6S5AR4_STRONY_MAGAZYNU;

enum class Usterka { BRAK, NIEOBECNA, ZAPYTANIE_NIEUDANE, USER, RO, BEZ_NX, TRANSLACJA };

struct Atrapa {
    bool pmm = true, vmm = true, nx = true;
    uint64_t pa_przydzialu = PA0;          // 0 = brak ramek
    int hhdm_tryb = 0;                     // 0 poprawny, 1 brak (0), 2 przesuniety o strone
    uint64_t baza = HHDM;
    Usterka usterka = Usterka::BRAK;
    uint64_t strona_usterki = 0;
    int lisc = 1;                          // 1 = 4K, 2 = 2M, 3 = 1G (prawidlowe duze liscie)
    // obserwacje
    int przydzialy = 0;
    uint64_t pmm_przydzielone = 0;         // liczba ramek przydzielonych w atrapie PMM (nigdy nie zmniejszana: brak operacji)
    std::vector<uint64_t> zapytania;       // indeksy stron pytanych o mapowanie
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
    bool mapowanie(uint64_t va, Diag6s5aR5Mapa& m) {
        const uint64_t i = (va - (baza + pa_przydzialu)) / 4096;
        zapytania.push_back(i);
        const uint64_t pa = pa_przydzialu + i * 4096;
        m = Diag6s5aR5Mapa{true, false, true, true, lisc != 1, lisc == 3 ? 2u : (lisc == 2 ? 3u : 4u), pa & ~0xFFFULL};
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

Diag6s5aR4Deskryptor swiezy() {
    Diag6s5aR4Deskryptor b;
    std::memset(&b, 0, sizeof(b));
    return b;
}

void porazka_po_alokacji(const char* opis, Atrapa a, uint32_t kod, uint64_t strona) {
    Diag6s5aR4Deskryptor b = swiezy();
    diag6s5ar5_uzbroj_z(b, a);
    char t[256];
    std::snprintf(t, sizeof(t), "%s: kod %u (oczekiwany %u), strona %llu", opis, b.kod_bledu, kod,
                  (unsigned long long)b.strona_bledu);
    sprawdz(b.kod_bledu == kod && b.stan_alokacji == DIAG6S5AR4_ALOKACJA_BLAD, t);
    std::snprintf(t, sizeof(t), "%s: brak zerowania przez odrzucone mapowanie", opis);
    sprawdz(a.zerowania == 0, t);
    std::snprintf(t, sizeof(t), "%s: ramki zatrzymane (PMM 80 przydzielonych, pa/strony zapisane)", opis);
    sprawdz(a.pmm_przydzielone == STRONY && b.pa_zatrzymane == a.pa_przydzialu && b.strony_zatrzymane == STRONY, t);
    std::snprintf(t, sizeof(t), "%s: rejestrator nieuzbrojony, magazyn nieopublikowany", opis);
    sprawdz(b.uzbrojony == 0 && b.magazyn == nullptr && b.pa_magazynu == 0 && b.strony_magazynu == 0, t);
    std::snprintf(t, sizeof(t), "%s: indeks strony bledu", opis);
    sprawdz(b.strona_bledu == strona, t);
    std::snprintf(t, sizeof(t), "%s: weryfikacja zatrzymana na stronie bledu (brak zapytan dalej)", opis);
    sprawdz(strona == DIAG6S5AR5_BRAK_STRONY ? a.zapytania.empty() : (a.zapytania.size() == strona + 1), t);
    std::snprintf(t, sizeof(t), "%s: wymagane zatrzymanie diagnostyczne", opis);
    sprawdz(diag6s5ar5_wymaga_zatrzymania(b), t);
}
}  // namespace

int main() {
    // ---- sukces
    {
        Atrapa a;
        Diag6s5aR4Deskryptor b = swiezy();
        diag6s5ar5_uzbroj_z(b, a);
        sprawdz(b.stan_alokacji == DIAG6S5AR4_ALOKACJA_GOTOWY && b.kod_bledu == 0 && b.uzbrojony == 1, "S1 sukces: GOTOWY, uzbrojony");
        sprawdz(b.magazyn == reinterpret_cast<Diag6s5aR4Magazyn*>(HHDM + PA0) && b.pa_magazynu == PA0 &&
                b.strony_magazynu == STRONY && b.rozmiar_magazynu == DIAG6S5AR4_ROZMIAR_MAGAZYNU, "S2 sukces: opublikowany opis magazynu");
        sprawdz(a.zerowania == 1 && a.zapytan_przed_zerowaniem == STRONY && a.zerowane_va == HHDM + PA0 &&
                a.zerowane_n == DIAG6S5AR4_ROZMIAR_MAGAZYNU, "S3 zerowanie jedno, PO weryfikacji wszystkich 80 stron");
        sprawdz(a.zapytania.size() == STRONY && a.zapytania.front() == 0 && a.zapytania.back() == STRONY - 1,
                "S4 weryfikowany pelny przedzial (strony 0..79)");
        sprawdz(!diag6s5ar5_wymaga_zatrzymania(b) && b.pa_zatrzymane == PA0 && b.strona_bledu == DIAG6S5AR5_BRAK_STRONY,
                "S5 sukces: brak zatrzymania");
        sprawdz(b.magia == DIAG6S5AR4_MAGIA && b.wersja == 4 && b.pojemnosc == 8192 && b.rozmiar_rekordu == 40 &&
                b.stan == DIAG6S5AR4_STAN_OTWARTA && b.tryb == DIAG6S5AR4_TRYB_PELNY && b.punkt_poczatku == DIAG6S5AR4_BRAK_PUNKTU,
                "S6 sukces: deskryptor formatu 4 (8192 x 40 B, epoka 0 otwarta, tryb PELNY)");
        // ponowna inicjalizacja po sukcesie
        const uint64_t sekw = b.sekwencja;
        diag6s5ar5_uzbroj_z(b, a);
        sprawdz(a.przydzialy == 1 && b.kod_bledu == DIAG6S5AR5_PONOWNA && b.stan_alokacji == DIAG6S5AR4_ALOKACJA_BLAD &&
                b.uzbrojony == 0 && b.sekwencja == sekw && diag6s5ar5_wymaga_zatrzymania(b) && a.zerowania == 1,
                "S7 ponowna inicjalizacja: kod 5, bez drugiej alokacji i zerowania, rejestrator wylaczony, zatrzymanie");
    }
    for (int lisc = 2; lisc <= 3; ++lisc) {
        Atrapa a;
        a.lisc = lisc;
        Diag6s5aR4Deskryptor b = swiezy();
        diag6s5ar5_uzbroj_z(b, a);
        sprawdz(b.stan_alokacji == DIAG6S5AR4_ALOKACJA_GOTOWY, lisc == 2 ? "S8 liscie 2 MiB: translacja z przesunieciem" :
                                                                         "S8b liscie 1 GiB: translacja z przesunieciem");
        Atrapa c;
        c.lisc = lisc;
        c.usterka = Usterka::TRANSLACJA;
        c.strona_usterki = 40;
        porazka_po_alokacji(lisc == 2 ? "S9 lisc 2 MiB zla ramka" : "S9b lisc 1 GiB zla ramka", c, DIAG6S5AR5_TRANSLACJA, 40);
    }
    // ---- porazki bez alokacji
    struct { const char* opis; bool pmm, vmm, nx; uint32_t kod; } bez[] = {
        {"F1 PMM niegotowy", false, true, true, DIAG6S5AR5_NIEGOTOWE},
        {"F2 VMM niegotowy", true, false, true, DIAG6S5AR5_NIEGOTOWE},
        {"F3 brak NX w CPU (fail-closed)", true, true, false, DIAG6S5AR5_BRAK_NX_CPU}};
    for (auto& x : bez) {
        Atrapa a;
        a.pmm = x.pmm; a.vmm = x.vmm; a.nx = x.nx;
        Diag6s5aR4Deskryptor b = swiezy();
        diag6s5ar5_uzbroj_z(b, a);
        char t[200];
        std::snprintf(t, sizeof(t), "%s: kod, brak alokacji, brak zatrzymanych ramek, zatrzymanie", x.opis);
        sprawdz(b.kod_bledu == x.kod && a.przydzialy == 0 && b.pa_zatrzymane == 0 && b.strony_zatrzymane == 0 &&
                b.uzbrojony == 0 && a.zerowania == 0 && diag6s5ar5_wymaga_zatrzymania(b), t);
    }
    {
        Atrapa a;
        a.pa_przydzialu = 0;
        Diag6s5aR4Deskryptor b = swiezy();
        diag6s5ar5_uzbroj_z(b, a);
        sprawdz(b.kod_bledu == DIAG6S5AR5_BRAK_RAMEK && a.przydzialy == 1 && a.pmm_przydzielone == 0 && b.pa_zatrzymane == 0 &&
                b.uzbrojony == 0 && a.zerowania == 0 && diag6s5ar5_wymaga_zatrzymania(b),
                "F4 brak ramek: kod 2, nic nie zatrzymano, zatrzymanie");
    }
    // ---- porazki po alokacji (ramki zatrzymane)
    {
        Atrapa a; a.hhdm_tryb = 1;
        porazka_po_alokacji("F5 brak zakresu HHDM", a, DIAG6S5AR5_ZAKRES_HHDM, DIAG6S5AR5_BRAK_STRONY);
    }
    {
        Atrapa a; a.hhdm_tryb = 2;
        porazka_po_alokacji("F6 VA HHDM != baza + pa", a, DIAG6S5AR5_ZAKRES_HHDM, DIAG6S5AR5_BRAK_STRONY);
    }
    const uint64_t strony_testu[] = {0, 37, STRONY - 1};
    const char* nazwy_stron[] = {"pierwsza", "posrednia", "ostatnia"};
    struct { Usterka u; uint32_t kod; const char* opis; } usterki[] = {
        {Usterka::NIEOBECNA, DIAG6S5AR5_STRONA_NIEOBECNA, "brak mapowania"},
        {Usterka::ZAPYTANIE_NIEUDANE, DIAG6S5AR5_STRONA_NIEOBECNA, "zapytanie VMM nieudane"},
        {Usterka::RO, DIAG6S5AR5_STRONA_RO, "tylko do odczytu"},
        {Usterka::TRANSLACJA, DIAG6S5AR5_TRANSLACJA, "zla translacja"},
        {Usterka::USER, DIAG6S5AR5_STRONA_USER, "dostep uzytkownika"},
        {Usterka::BEZ_NX, DIAG6S5AR5_STRONA_BEZ_NX, "brak NX"}};
    for (auto& u : usterki) {
        for (int k = 0; k < 3; ++k) {
            Atrapa a;
            a.usterka = u.u;
            a.strona_usterki = strony_testu[k];
            char opis[120];
            std::snprintf(opis, sizeof(opis), "F7 %s, strona %s", u.opis, nazwy_stron[k]);
            porazka_po_alokacji(opis, a, u.kod, strony_testu[k]);
        }
    }
    // ---- zakresy i przepelnienia (polotwarty przedzial, koniec 2^64)
    {
        Atrapa a; a.pa_przydzialu = PA0 + 8;
        porazka_po_alokacji("F8 pa niewyrownany", a, DIAG6S5AR5_ZAKRES_PA, DIAG6S5AR5_BRAK_STRONY);
    }
    {
        Atrapa a; a.pa_przydzialu = 0xFFFFFFFFFFFF0000ULL;
        porazka_po_alokacji("F9 pa + n przepelnia 2^64", a, DIAG6S5AR5_ZAKRES_PA, DIAG6S5AR5_BRAK_STRONY);
    }
    {
        Atrapa a; a.pa_przydzialu = 0x0000800000000000ULL;   // baza + pa przepelnia
        porazka_po_alokacji("F10 HHDM + pa przepelnia", a, DIAG6S5AR5_ZAKRES_HHDM, DIAG6S5AR5_BRAK_STRONY);
    }
    {
        Atrapa a; a.pa_przydzialu = 0x0000800000001000ULL;   // baza + pa zawija do 0x1000 (niezerowy, == baza + pa mod 2^64)
        porazka_po_alokacji("F10b HHDM + pa zawija do niezerowego VA", a, DIAG6S5AR5_ZAKRES_HHDM, DIAG6S5AR5_BRAK_STRONY);
    }
    {
        Atrapa a; a.pa_przydzialu = 0x0000800000000000ULL - 0x1000;   // VA poczatku poprawny, koniec poza 2^64
        porazka_po_alokacji("F11 koniec przedzialu VA poza 2^64", a, DIAG6S5AR5_ZAKRES_HHDM, DIAG6S5AR5_BRAK_STRONY);
    }
    {
        Atrapa a; a.pa_przydzialu = 0x0000800000000000ULL - DIAG6S5AR4_ROZMIAR_MAGAZYNU;   // wylaczny koniec == 2^64
        Diag6s5aR4Deskryptor b = swiezy();
        diag6s5ar5_uzbroj_z(b, a);
        sprawdz(b.stan_alokacji == DIAG6S5AR4_ALOKACJA_GOTOWY,
                "F12 wylaczny koniec dokladnie 2^64: arytmetycznie poprawny (ostatni bajt 2^64-1); dalsze kontrole decyduja");
    }
    // ---- brak akceptacji po porazce: kazdy stan != poprawny GOTOWY wymaga zatrzymania
    {
        Atrapa a;
        Diag6s5aR4Deskryptor b = swiezy();
        diag6s5ar5_uzbroj_z(b, a);
        Diag6s5aR4Deskryptor c = b; c.magazyn = nullptr;
        Diag6s5aR4Deskryptor d = b; d.kod_bledu = 4;
        Diag6s5aR4Deskryptor e = b; e.uzbrojony = 0;
        Diag6s5aR4Deskryptor f = b; f.pa_zatrzymane = PA0 + 4096;
        Diag6s5aR4Deskryptor g = swiezy();
        sprawdz(diag6s5ar5_wymaga_zatrzymania(c) && diag6s5ar5_wymaga_zatrzymania(d) && diag6s5ar5_wymaga_zatrzymania(e) &&
                diag6s5ar5_wymaga_zatrzymania(f) && diag6s5ar5_wymaga_zatrzymania(g),
                "Z1 kazdy niespojny / nieuzbrojony / nieinicjalizowany stan wymaga zatrzymania (brak akceptacji)");
    }
    // ---- linia bledu: ograniczona, bez przepelnienia bufora
    {
        Atrapa a; a.usterka = Usterka::RO; a.strona_usterki = 79;
        Diag6s5aR4Deskryptor b = swiezy();
        diag6s5ar5_uzbroj_z(b, a);
        char duzy[256];
        const size_t d = diag6s5ar5_linia_bledu(duzy, sizeof(duzy), b);
        sprawdz(d < sizeof(duzy) && std::strncmp(duzy, "[6S5A-R5] KRYTYCZNY BLAD", 24) == 0 && std::strstr(duzy, "kod=0x0000000000000008") && std::strstr(duzy, "strona=0x000000000000004f") &&
                std::strstr(duzy, "pa_zatrzymane=0x0000000001050000") && std::strstr(duzy, "strony_zatrzymane=0x0000000000000050") &&
                duzy[d - 1] == '\n', "L1 linia COM1: kod, strona, zatrzymane ramki");
        bool cale = true;
        for (size_t r : {size_t(1), size_t(2), size_t(17), size_t(64)}) {
            char maly[80];
            std::memset(maly, 'Z', sizeof(maly));
            const size_t dl = diag6s5ar5_linia_bledu(maly, r, b);
            cale = cale && dl < r && maly[dl] == 0 && maly[r] == 'Z';
        }
        sprawdz(cale && diag6s5ar5_linia_bledu(nullptr, 10, b) == 0 && diag6s5ar5_linia_bledu(duzy, 0, b) == 0,
                "L2 linia ograniczona rozmiarem bufora (bez zapisu poza bufor)");
    }
    std::printf("[6S5A-KVM3V5-HOST] ok=%d fail=%d (zadanie zatrzymania sprawdzone na hoscie; natywne cli;hlt NIE)\n", ok, bledy);
    return bledy ? 1 : 0;
}
