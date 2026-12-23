/* Faza 6-S.5a-KVM3-V5: inicjalizacja magazynu zdarzen diagnostycznych z polityka FAIL-STOP (V4N-1).
 * WYLACZNIE wariant diagnostyczny (-DBURSZTYN_DIAG_6S5A_R4=1). Ten sam kod jest kompilowany w jadrze (pmm.cpp kopii,
 * srodowisko z prawdziwym PMM/VMM) i w tescie hosta (testy/test_magazyn_kvm3v5_host.cpp, srodowisko-atrapa).
 *
 * Polityka:
 *   - przed publikacja GOTOWY rejestrator jest NIEUZBROJONY;
 *   - PMM/VMM niegotowe albo brak NX w CPU -> BLAD bez alokacji (kod 1 / 6);
 *   - brak ramek -> BLAD (kod 2), nic nie zatrzymano;
 *   - po udanej alokacji pa_zatrzymane/strony_zatrzymane sa zapisywane NATYCHMIAST; kazda dalsza porazka (zakres PA,
 *     zakres HHDM, mapowanie strony: nieobecna / user / RO / bez NX / zla translacja) -> BLAD z kodem i indeksem strony;
 *     ramki POZOSTAJA PRZYDZIELONE w PMM (srodowisko nie ma zadnej operacji zwolnienia - strukturalnie niemozliwe),
 *     nie sa zerowane (zerowanie wylacznie PO weryfikacji wszystkich 80 stron), magazyn NIE jest publikowany;
 *   - ponowna inicjalizacja -> BLAD kod 5 (bez drugiej alokacji, bez zmiany stanu magazynu);
 *   - diag6s5ar5_wymaga_zatrzymania() == true dla kazdego stanu innego niz poprawny GOTOWY: wolajacy (jadro) wypisuje
 *     ograniczona linie na COM1 i zatrzymuje CPU (cli; hlt) BEZ przywracania przerwan - zadna dalsza inicjalizacja,
 *     scenariusz ani pomiar nie jest wykonywany. 80 ramek zostaje zatrzymanych do konca maszyny diagnostycznej
 *     (celowe, terminalne zatrzymanie zasobow - nie sprzatanie i nie przebieg bez wyciekow).
 * Kody: 0 OK, 1 PMM/VMM niegotowe, 2 brak ramek, 3 zakres HHDM, 4 strona nieobecna, 5 ponowna inicjalizacja,
 *       6 brak NX w CPU, 7 strona dostepna dla uzytkownika, 8 strona tylko do odczytu, 9 strona bez NX,
 *       10 translacja na inna ramke, 11 zakres fizyczny niepoprawny (wyrownanie / przepelnienie).
 */
#pragma once
#include <stdint.h>
#include <stddef.h>

#if BURSZTYN_DIAG_6S5A_R4
enum : uint32_t {
    DIAG6S5AR5_OK = 0, DIAG6S5AR5_NIEGOTOWE = 1, DIAG6S5AR5_BRAK_RAMEK = 2, DIAG6S5AR5_ZAKRES_HHDM = 3,
    DIAG6S5AR5_STRONA_NIEOBECNA = 4, DIAG6S5AR5_PONOWNA = 5, DIAG6S5AR5_BRAK_NX_CPU = 6, DIAG6S5AR5_STRONA_USER = 7,
    DIAG6S5AR5_STRONA_RO = 8, DIAG6S5AR5_STRONA_BEZ_NX = 9, DIAG6S5AR5_TRANSLACJA = 10, DIAG6S5AR5_ZAKRES_PA = 11
};
constexpr uint64_t DIAG6S5AR5_BRAK_STRONY = ~0ULL;
constexpr uint64_t DIAG6S5AR5_STRONA = 4096ULL;

struct Diag6s5aR5Mapa {        // efektywne mapowanie strony (AND U/W, OR NX po sciezce) wg VMM
    bool obecna, user, zapis, nx, duza;
    uint32_t poziomy;           // jak VmmEfektywneMapowanie: 2 = lisc 1 GiB, 3 = lisc 2 MiB
    uint64_t pa;                // wpis liscia & maska adresu 4 KiB
};

#define DIAG6S5AR5_BARIERA() asm volatile("" ::: "memory")
extern "C" [[noreturn]] void diag6s5ar5_zatrzymanie_diagnostyczne();   // jadro (pmm.cpp kopii); host: nieuzywane

/* Srodowisko S: pmm_gotowy(), vmm_gotowy(), nx_gotowy(), przydziel_ciagle(strony) -> pa|0,
 * baza_hhdm(), hhdm_zakres(pa, n) -> va|0, mapowanie(va, Diag6s5aR5Mapa&) -> bool, zeruj(va, n).
 * Brak jakiejkolwiek operacji zwolnienia - celowo. */
template <class S>
uint32_t diag6s5ar5_przydziel_magazyn(Diag6s5aR4Deskryptor& b, S& s) {
    const uint64_t n = DIAG6S5AR4_ROZMIAR_MAGAZYNU;
    const uint64_t strony = DIAG6S5AR4_STRONY_MAGAZYNU;
    if (!s.pmm_gotowy() || !s.vmm_gotowy()) return DIAG6S5AR5_NIEGOTOWE;
    if (!s.nx_gotowy()) return DIAG6S5AR5_BRAK_NX_CPU;           // ochrona wymagana: brak = fail-closed
    const uint64_t pa = s.przydziel_ciagle(strony);
    if (!pa) return DIAG6S5AR5_BRAK_RAMEK;
    b.pa_zatrzymane = pa;                                         // od tej chwili ramki sa zatrzymane (nigdy zwalniane)
    b.strony_zatrzymane = strony;
    DIAG6S5AR5_BARIERA();
    if ((pa & (DIAG6S5AR5_STRONA - 1ULL)) || n - 1ULL > ~0ULL - pa) return DIAG6S5AR5_ZAKRES_PA;
    const uint64_t baza = s.baza_hhdm();
    if (pa > ~0ULL - baza) return DIAG6S5AR5_ZAKRES_HHDM;
    const uint64_t va = s.hhdm_zakres(pa, n);
    // polotwarty [va, va + n): wylaczny koniec 2^64 dopuszczalny matematycznie (va + n - 1 <= 2^64 - 1)
    if (!va || va != baza + pa || n - 1ULL > ~0ULL - va) return DIAG6S5AR5_ZAKRES_HHDM;
    for (uint64_t i = 0; i < strony; ++i) {
        const uint64_t v = va + i * DIAG6S5AR5_STRONA;
        Diag6s5aR5Mapa m{};
        uint32_t kod = DIAG6S5AR5_OK;
        if (!s.mapowanie(v, m) || !m.obecna) {
            kod = DIAG6S5AR5_STRONA_NIEOBECNA;
        } else {
            uint64_t rozm = DIAG6S5AR5_STRONA;
            if (m.duza) rozm = m.poziomy == 2 ? (1ULL << 30) : (1ULL << 21);
            const uint64_t tl = (m.pa & ~(rozm - 1ULL)) | (v & (rozm - 1ULL));
            if (m.user) kod = DIAG6S5AR5_STRONA_USER;
            else if (!m.zapis) kod = DIAG6S5AR5_STRONA_RO;
            else if (!m.nx) kod = DIAG6S5AR5_STRONA_BEZ_NX;
            else if (tl != pa + i * DIAG6S5AR5_STRONA) kod = DIAG6S5AR5_TRANSLACJA;
        }
        if (kod) {
            b.strona_bledu = i;
            return kod;                                           // BEZ zerowania, BEZ zwolnienia
        }
    }
    s.zeruj(va, n);                                               // jedyny zapis: po weryfikacji calego przedzialu
    b.pa_magazynu = pa;
    b.rozmiar_magazynu = n;
    b.strony_magazynu = strony;
    b.magazyn = reinterpret_cast<Diag6s5aR4Magazyn*>(va);
    return DIAG6S5AR5_OK;
}

template <class S>
void diag6s5ar5_uzbroj_z(Diag6s5aR4Deskryptor& b, S& s) {
    if (b.stan_alokacji != DIAG6S5AR4_ALOKACJA_BRAK) {           // jednorazowo: bez drugiej alokacji
        b.uzbrojony = 0;
        DIAG6S5AR5_BARIERA();
        b.stan_alokacji = DIAG6S5AR4_ALOKACJA_BLAD;
        b.kod_bledu = DIAG6S5AR5_PONOWNA;
        return;
    }
    b.uzbrojony = 0;
    DIAG6S5AR5_BARIERA();
    b.magia = DIAG6S5AR4_MAGIA; b.wersja = DIAG6S5AR4_WERSJA; b.pojemnosc = DIAG6S5AR4_POJEMNOSC;
    b.rozmiar_rekordu = sizeof(Diag6s5aR4Zdarzenie);
    b.epoka = 0; b.punkt_poczatku = DIAG6S5AR4_BRAK_PUNKTU; b.punkt_konca = DIAG6S5AR4_BRAK_PUNKTU;
    b.sekwencja = 0; b.baza_sekwencji = 0; b.zapisane = 0; b.odrzucone = 0; b.odrzucone_lacznie = 0;
    b.epoki_przepelnione = 0; b.maska_przepelnionych = 0; b.nieobserwowane = 0;
    for (int i = 0; i < 64; ++i) b.punkt_nazwa[i] = 0;
    b.stan = DIAG6S5AR4_STAN_OTWARTA; b.tryb = DIAG6S5AR4_TRYB_PELNY;
    b.pa_magazynu = 0; b.magazyn = nullptr; b.rozmiar_magazynu = 0; b.strony_magazynu = 0;
    b.pa_zatrzymane = 0; b.strony_zatrzymane = 0; b.strona_bledu = DIAG6S5AR5_BRAK_STRONY;
    const uint32_t kod = diag6s5ar5_przydziel_magazyn(b, s);
    DIAG6S5AR5_BARIERA();
    if (kod) {
        b.kod_bledu = kod;
        b.stan_alokacji = DIAG6S5AR4_ALOKACJA_BLAD;               // magazyn nieopublikowany, rejestrator wylaczony
        return;
    }
    b.kod_bledu = 0;
    b.stan_alokacji = DIAG6S5AR4_ALOKACJA_GOTOWY;
    DIAG6S5AR5_BARIERA();
    b.uzbrojony = 1;
}

inline bool diag6s5ar5_wymaga_zatrzymania(const Diag6s5aR4Deskryptor& b) {
    return !(b.stan_alokacji == DIAG6S5AR4_ALOKACJA_GOTOWY && b.kod_bledu == 0 && b.uzbrojony == 1 && b.magazyn &&
             b.strony_magazynu == DIAG6S5AR4_STRONY_MAGAZYNU && b.pa_magazynu == b.pa_zatrzymane);
}

/* Ograniczona linia diagnostyczna (bez alokacji, bez formatowania z biblioteki). Zwraca dlugosc (< rozmiar). */
inline size_t diag6s5ar5_linia_bledu(char* bufor, size_t rozmiar, const Diag6s5aR4Deskryptor& b) {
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
    // "KRYTYCZNY BLAD" = istniejacy znacznik porazki adaptera (S4.PORAZKI): sesja konczy sie od razu jako NIEKOMPLETNA
    tekst("[6S5A-R5] KRYTYCZNY BLAD - ZATRZYMANIE DIAGNOSTYCZNE: magazyn BLAD kod=");
    hex(b.kod_bledu);
    tekst(" stan=");
    hex(b.stan_alokacji);
    tekst(" strona=");
    hex(b.strona_bledu);
    tekst(" pa_zatrzymane=");
    hex(b.pa_zatrzymane);
    tekst(" strony_zatrzymane=");
    hex(b.strony_zatrzymane);
    tekst(" (ramki zatrzymane; brak akceptacji)\n");   // pelna linia <= 255 znakow (bufor jadra 256 B)
    bufor[d] = 0;
    return d;
}
#endif
