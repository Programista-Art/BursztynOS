/* Faza 6-S.5a-KVM3-V6: inicjalizacja OBU obowiazkowych buforow diagnostycznych z polityka FAIL-STOP (wzorzec V5).
 * WYLACZNIE wariant diagnostyczny (-DBURSZTYN_DIAG_6S5A_R6=1). Ten sam kod w jadrze (pmm.cpp kopii) i w tescie hosta
 * (testy/test_magazyn_kvm3v6_host.cpp, srodowisko-atrapa).
 *
 * Bufory:
 *   magazyn zdarzen  80 stron (327 680 B)  deskryptor g_diag6s5ar6_deskryptor  (.bss)  - przed Diag6s5a::przebieg
 *   obraz fikstury  128 stron (524 288 B)  deskryptor g_diag6s5ar6_obraz       (.bss)  - przed Diag6s4::przebieg
 * Oba przydzialy po publikacji HHDM (petla PID 0), przez wewnetrzna (nierejestrujaca) sciezke alokatora ciaglego.
 *
 * Wspolny rdzen diag6s5ar6_przydziel_zakres (logika V5 bez zmian, sparametryzowana liczba stron):
 *   - PMM/VMM niegotowe -> kod 1, brak NX w CPU -> kod 6 (bez alokacji); brak ramek -> kod 2 (nic nie zatrzymano);
 *   - natychmiast po udanej alokacji: pa_zatrzymane / strony_zatrzymane (dokladne metadane wlasnosci);
 *   - zakres PA (11), zakres HHDM (3), kazda strona: nieobecna / zapytanie nieudane (4), user (7), RO (8), bez NX (9),
 *     translacja na inna ramke (10) -> strona_bledu = i, natychmiastowy powrot;
 *   - przy KAZDEJ porazce po alokacji: ramki ZATRZYMANE w PMM (srodowisko nie ma operacji zwolnienia - strukturalnie),
 *     brak zerowania (jedyny zapis po weryfikacji calego przedzialu), brak publikacji wskaznika;
 *   - ponowna inicjalizacja -> kod 5 (bez drugiej alokacji).
 * diag6s5ar6_*_wymaga_zatrzymania == true dla kazdego stanu innego niz poprawny GOTOWY: jadro wypisuje ograniczona
 * linie (COM1 + 0xE9) i zatrzymuje CPU (cli; hlt) bez przywracania przerwan - zadna dalsza inicjalizacja ani scenariusz.
 * Kody jak V5: 0 OK, 1 niegotowe, 2 brak ramek, 3 HHDM, 4 nieobecna, 5 ponowna, 6 brak NX, 7 user, 8 RO, 9 bez NX,
 * 10 translacja, 11 zakres PA.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>

#if BURSZTYN_DIAG_6S5A_R6
enum : uint32_t {
    DIAG6S5AR6_OK = 0, DIAG6S5AR6_NIEGOTOWE = 1, DIAG6S5AR6_BRAK_RAMEK = 2, DIAG6S5AR6_ZAKRES_HHDM = 3,
    DIAG6S5AR6_STRONA_NIEOBECNA = 4, DIAG6S5AR6_PONOWNA = 5, DIAG6S5AR6_BRAK_NX_CPU = 6, DIAG6S5AR6_STRONA_USER = 7,
    DIAG6S5AR6_STRONA_RO = 8, DIAG6S5AR6_STRONA_BEZ_NX = 9, DIAG6S5AR6_TRANSLACJA = 10, DIAG6S5AR6_ZAKRES_PA = 11
};
constexpr uint64_t DIAG6S5AR6_BRAK_STRONY = ~0ULL;
constexpr uint64_t DIAG6S5AR6_STRONA = 4096ULL;

struct Diag6s5aR6Mapa {        // efektywne mapowanie strony (AND U/W, OR NX po sciezce) wg VMM
    bool obecna, user, zapis, nx, duza;
    uint32_t poziomy;           // 2 = lisc 1 GiB, 3 = lisc 2 MiB
    uint64_t pa;
};

/* Wynik rdzenia: pola zatrzymania zapisywane NATYCHMIAST po alokacji (przez wskazniki do deskryptora wolajacego). */
struct Diag6s5aR6Przydzial {
    uint64_t* pa_zatrzymane;
    uint64_t* strony_zatrzymane;
    uint64_t* strona_bledu;
    uint64_t pa;                // wyjscie przy OK
    uint64_t va;                // wyjscie przy OK
};

#define DIAG6S5AR6_BARIERA() asm volatile("" ::: "memory")
extern "C" [[noreturn]] void diag6s5ar6_zatrzymanie_diagnostyczne(uint32_t ktory);   // jadro; host: nieuzywane

template <class S>
uint32_t diag6s5ar6_przydziel_zakres(S& s, uint64_t strony, Diag6s5aR6Przydzial& w) {
    const uint64_t n = strony * DIAG6S5AR6_STRONA;
    if (!s.pmm_gotowy() || !s.vmm_gotowy()) return DIAG6S5AR6_NIEGOTOWE;
    if (!s.nx_gotowy()) return DIAG6S5AR6_BRAK_NX_CPU;
    const uint64_t pa = s.przydziel_ciagle(strony);
    if (!pa) return DIAG6S5AR6_BRAK_RAMEK;
    *w.pa_zatrzymane = pa;                                         // od tej chwili ramki sa zatrzymane (nigdy zwalniane)
    *w.strony_zatrzymane = strony;
    DIAG6S5AR6_BARIERA();
    if ((pa & (DIAG6S5AR6_STRONA - 1ULL)) || n - 1ULL > ~0ULL - pa) return DIAG6S5AR6_ZAKRES_PA;
    const uint64_t baza = s.baza_hhdm();
    if (pa > ~0ULL - baza) return DIAG6S5AR6_ZAKRES_HHDM;
    const uint64_t va = s.hhdm_zakres(pa, n);
    if (!va || va != baza + pa || n - 1ULL > ~0ULL - va) return DIAG6S5AR6_ZAKRES_HHDM;
    for (uint64_t i = 0; i < strony; ++i) {
        const uint64_t v = va + i * DIAG6S5AR6_STRONA;
        Diag6s5aR6Mapa m{};
        uint32_t kod = DIAG6S5AR6_OK;
        if (!s.mapowanie(v, m) || !m.obecna) {
            kod = DIAG6S5AR6_STRONA_NIEOBECNA;
        } else {
            uint64_t rozm = DIAG6S5AR6_STRONA;
            if (m.duza) rozm = m.poziomy == 2 ? (1ULL << 30) : (1ULL << 21);
            const uint64_t tl = (m.pa & ~(rozm - 1ULL)) | (v & (rozm - 1ULL));
            if (m.user) kod = DIAG6S5AR6_STRONA_USER;
            else if (!m.zapis) kod = DIAG6S5AR6_STRONA_RO;
            else if (!m.nx) kod = DIAG6S5AR6_STRONA_BEZ_NX;
            else if (tl != pa + i * DIAG6S5AR6_STRONA) kod = DIAG6S5AR6_TRANSLACJA;
        }
        if (kod) {
            *w.strona_bledu = i;
            return kod;                                            // BEZ zerowania, BEZ zwolnienia
        }
    }
    s.zeruj(va, n);                                                // jedyny zapis: po weryfikacji calego przedzialu
    w.pa = pa;
    w.va = va;
    return DIAG6S5AR6_OK;
}

/* ---- magazyn zdarzen (format 5) */
template <class S>
void diag6s5ar6_uzbroj_z(Diag6s5aR6Deskryptor& b, S& s) {
    if (b.stan_alokacji != DIAG6S5AR6_ALOKACJA_BRAK) {
        b.uzbrojony = 0;
        DIAG6S5AR6_BARIERA();
        b.stan_alokacji = DIAG6S5AR6_ALOKACJA_BLAD;
        b.kod_bledu = DIAG6S5AR6_PONOWNA;
        return;
    }
    b.uzbrojony = 0;
    DIAG6S5AR6_BARIERA();
    b.magia = DIAG6S5AR6_MAGIA; b.wersja = DIAG6S5AR6_WERSJA; b.pojemnosc = DIAG6S5AR6_POJEMNOSC;
    b.rozmiar_rekordu = sizeof(Diag6s5aR6Zdarzenie);
    b.epoka = 0; b.punkt_poczatku = DIAG6S5AR6_BRAK_PUNKTU; b.punkt_konca = DIAG6S5AR6_BRAK_PUNKTU;
    b.sekwencja = 0; b.baza_sekwencji = 0; b.zapisane = 0; b.odrzucone = 0; b.odrzucone_lacznie = 0;
    b.epoki_przepelnione = 0; b.maska_przepelnionych = 0; b.nieobserwowane = 0;
    for (int i = 0; i < 64; ++i) b.punkt_nazwa[i] = 0;
    b.stan = DIAG6S5AR6_STAN_OTWARTA; b.tryb = DIAG6S5AR6_TRYB_PELNY;
    b.pa_magazynu = 0; b.magazyn = nullptr; b.rozmiar_magazynu = 0; b.strony_magazynu = 0;
    b.pa_zatrzymane = 0; b.strony_zatrzymane = 0; b.strona_bledu = DIAG6S5AR6_BRAK_STRONY;
    Diag6s5aR6Przydzial w{&b.pa_zatrzymane, &b.strony_zatrzymane, &b.strona_bledu, 0, 0};
    const uint32_t kod = diag6s5ar6_przydziel_zakres(s, DIAG6S5AR6_STRONY_MAGAZYNU, w);
    DIAG6S5AR6_BARIERA();
    if (kod) {
        b.kod_bledu = kod;
        b.stan_alokacji = DIAG6S5AR6_ALOKACJA_BLAD;
        return;
    }
    b.pa_magazynu = w.pa;
    b.rozmiar_magazynu = DIAG6S5AR6_ROZMIAR_MAGAZYNU;
    b.strony_magazynu = DIAG6S5AR6_STRONY_MAGAZYNU;
    b.magazyn = reinterpret_cast<Diag6s5aR6Magazyn*>(w.va);
    DIAG6S5AR6_BARIERA();
    b.kod_bledu = 0;
    b.stan_alokacji = DIAG6S5AR6_ALOKACJA_GOTOWY;
    DIAG6S5AR6_BARIERA();
    b.uzbrojony = 1;
}

inline bool diag6s5ar6_wymaga_zatrzymania(const Diag6s5aR6Deskryptor& b) {
    return !(b.magia == DIAG6S5AR6_MAGIA && b.wersja == DIAG6S5AR6_WERSJA &&
             b.stan_alokacji == DIAG6S5AR6_ALOKACJA_GOTOWY && b.kod_bledu == 0 && b.uzbrojony == 1 && b.magazyn &&
             b.strony_magazynu == DIAG6S5AR6_STRONY_MAGAZYNU && b.pa_magazynu == b.pa_zatrzymane &&
             b.strony_zatrzymane == DIAG6S5AR6_STRONY_MAGAZYNU);
}

/* ---- bufor fikstury Diag6s4::obraz */
template <class S>
void diag6s5ar6_obraz_inicjuj_z(Diag6s5aR6Obraz& o, S& s) {
    if (o.stan_alokacji != DIAG6S5AR6_ALOKACJA_BRAK) {
        o.dane = nullptr;
        DIAG6S5AR6_BARIERA();
        o.stan_alokacji = DIAG6S5AR6_ALOKACJA_BLAD;
        o.kod_bledu = DIAG6S5AR6_PONOWNA;
        return;
    }
    o.magia = DIAG6S5AR6_OBRAZ_MAGIA; o.wersja = DIAG6S5AR6_OBRAZ_WERSJA; o.zarezerwowane0 = 0;
    o.pa = 0; o.dane = nullptr; o.rozmiar = 0; o.strony = 0;
    o.pa_zatrzymane = 0; o.strony_zatrzymane = 0; o.strona_bledu = DIAG6S5AR6_BRAK_STRONY;
    DIAG6S5AR6_BARIERA();
    Diag6s5aR6Przydzial w{&o.pa_zatrzymane, &o.strony_zatrzymane, &o.strona_bledu, 0, 0};
    const uint32_t kod = diag6s5ar6_przydziel_zakres(s, DIAG6S5AR6_STRONY_OBRAZU, w);
    DIAG6S5AR6_BARIERA();
    if (kod) {
        o.kod_bledu = kod;
        o.stan_alokacji = DIAG6S5AR6_ALOKACJA_BLAD;
        return;
    }
    o.pa = w.pa;
    o.rozmiar = DIAG6S5AR6_ROZMIAR_OBRAZU;
    o.strony = DIAG6S5AR6_STRONY_OBRAZU;
    o.dane = reinterpret_cast<char*>(w.va);
    DIAG6S5AR6_BARIERA();
    o.kod_bledu = 0;
    o.stan_alokacji = DIAG6S5AR6_ALOKACJA_GOTOWY;
}

inline bool diag6s5ar6_obraz_wymaga_zatrzymania(const Diag6s5aR6Obraz& o) {
    return !(o.magia == DIAG6S5AR6_OBRAZ_MAGIA && o.wersja == DIAG6S5AR6_OBRAZ_WERSJA &&
             o.stan_alokacji == DIAG6S5AR6_ALOKACJA_GOTOWY && o.kod_bledu == 0 && o.dane &&
             o.rozmiar == DIAG6S5AR6_ROZMIAR_OBRAZU && o.strony == DIAG6S5AR6_STRONY_OBRAZU &&
             o.pa == o.pa_zatrzymane && o.strony_zatrzymane == DIAG6S5AR6_STRONY_OBRAZU);
}

/* Ograniczona linia (bez alokacji, bez biblioteki). ktory: 1 = magazyn zdarzen, 2 = obraz fikstury. */
enum : uint32_t { DIAG6S5AR6_BUFOR_MAGAZYN = 1, DIAG6S5AR6_BUFOR_OBRAZ = 2 };
inline size_t diag6s5ar6_linia_bledu(char* bufor, size_t rozmiar, uint32_t ktory, uint32_t kod, uint32_t stan,
                                     uint64_t strona, uint64_t pa_z, uint64_t strony_z) {
    size_t d = 0;
    auto tekst = [&](const char* t) { for (; *t && d + 1 < rozmiar; ++t) bufor[d++] = *t; };
    auto hex = [&](uint64_t v) {
        tekst("0x");
        for (int k = 60; k >= 0; k -= 4) {
            if (d + 1 >= rozmiar) break;
            bufor[d++] = "0123456789abcdef"[(v >> k) & 0xF];
        }
    };
    if (!bufor || rozmiar == 0) return 0;
    tekst("[6S5A-R6] KRYTYCZNY BLAD - ZATRZYMANIE DIAGNOSTYCZNE: ");
    tekst(ktory == DIAG6S5AR6_BUFOR_OBRAZ ? "obraz" : "magazyn");
    tekst(" BLAD kod=");
    hex(kod);
    tekst(" stan=");
    hex(stan);
    tekst(" strona=");
    hex(strona);
    tekst(" pa_z=");
    hex(pa_z);
    tekst(" strony_z=");
    hex(strony_z);
    tekst(" (ramki zatrzymane)\n");
    bufor[d] = 0;
    return d;
}
#endif
