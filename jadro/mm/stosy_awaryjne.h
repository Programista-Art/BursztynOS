#pragma once
/*
 * Faza 6-S.5a-IST: chronione stosy awaryjne IST (IST1 #DF, IST2 NMI, IST3 #MC).
 *
 * Defekt (KVM-2, rekonstrukcja ze zrodel): stosy IST byly tablicami .bss w oknie obrazu jadra. VMM celowo odmawia
 * zmiany mapowan okna obrazu (va_w_oknie_obrazu), wiec proba odmapowania "guard page" #DF zwracala nullptr, a wynik
 * byl ignorowany; NMI i #MC nie mialy nawet proby. Przepelnienie #DF wchodzilo bez wyjatku w stos NMI (sasiedni w .bss).
 *
 * Rozwiazanie (wariant A): trzy dedykowane stosy w gornej polowie, w regionie stosow jadra (PML4[296], wspolny dla
 * WSZYSTKICH CR3 - tablice gornej polowy sa wspoldzielone, nie kopiowane). Ramki z PMM, mapowania wylacznie przez
 * istniejace prymitywy VMM (polityka W1: nadzorca => NX). Uklad slotu (64 KiB):
 *
 *   [straznik dolny 4 KiB, P=0][stos 32 KiB, P=1 RW NX nadzorca][straznik gorny 4 KiB, P=0][wypelnienie, P=0]
 *
 * Statyczne stosy .bss pozostaja stosami rozruchowymi do chwili publikacji i NIGDY nie sa zwalniane (sprzet moze ich
 * uzywac az do atomowej podmiany wpisu IST). Publikacja nastepuje dopiero po pelnym zmapowaniu, weryfikacji
 * efektywnych uprawnien i straznikow we wszystkich korzeniach oraz zapisaniu kanarkow. Kazdy wpis IST jest
 * podmieniany pojedynczym 8-bajtowym zapisem (stary albo nowy stos - oba poprawne w kazdej chwili).
 *
 * Plik czysty (bez zaleznosci od jadra): logika jest wspolna dla jadra (stos_jadra.cpp) i testow hosta
 * (testy/test_6s5a_ist_host.cpp). Operacje sprzetowe/VMM/PMM dostarcza parametr szablonu `Ops`.
 */
#include <stdint.h>
#include <stddef.h>

namespace StosyAwaryjne {

inline constexpr uint64_t STRONA = 4096ULL;
inline constexpr uint32_t LICZBA = 3;                            // IST1..IST3
inline constexpr uint64_t ROZMIAR_STOSU = 32ULL * 1024ULL;       // == ROZMIAR_STOSU_IST (tss.cpp, static_assert)
inline constexpr uint64_t STRONY_STOSU = ROZMIAR_STOSU / STRONA;
inline constexpr uint64_t ROZMIAR_STRAZNIKA = STRONA;
inline constexpr uint64_t ROZMIAR_SLOTU = 64ULL * 1024ULL;
inline constexpr uint64_t ROZMIAR_REGIONU = LICZBA * ROZMIAR_SLOTU;
inline constexpr uint64_t KANAREK = 0xB0057E11CADA0001ULL;        // == KERNEL_STACK_CANARY (stos_jadra.h)
inline constexpr uint8_t ZNAK_WODNY = 0xCC;                      // == STACK_WATERMARK_BYTE

static_assert(ROZMIAR_STOSU % STRONA == 0 && STRONY_STOSU >= 1, "stos: wielokrotnosc strony");
static_assert(ROZMIAR_STRAZNIKA + ROZMIAR_STOSU + ROZMIAR_STRAZNIKA <= ROZMIAR_SLOTU, "slot miesci oba strazniki");
static_assert(ROZMIAR_SLOTU % STRONA == 0, "slot wyrownany do strony");

/* Indeks 0..2 -> wpis IST 1..3 (wektory: 8 #DF, 2 NMI, 18 #MC). */
constexpr uint32_t indeks_ist(uint32_t i) { return i + 1; }
constexpr uint64_t baza_slotu(uint64_t region, uint32_t i) { return region + static_cast<uint64_t>(i) * ROZMIAR_SLOTU; }
constexpr uint64_t straznik_dolny(uint64_t region, uint32_t i) { return baza_slotu(region, i); }
constexpr uint64_t podstawa(uint64_t region, uint32_t i) { return baza_slotu(region, i) + ROZMIAR_STRAZNIKA; }
constexpr uint64_t szczyt(uint64_t region, uint32_t i) { return podstawa(region, i) + ROZMIAR_STOSU; }
constexpr uint64_t straznik_gorny(uint64_t region, uint32_t i) { return szczyt(region, i); }

inline bool kanoniczny(uint64_t a) {
    const uint64_t g = a >> 47;
    return g == 0 || g == 0x1FFFFULL;
}

/*
 * Walidacja ukladu PRZED jakakolwiek alokacja. Region musi:
 *  - byc wyrownany do strony, kanoniczny w calosci, w gornej polowie (nadzorca, wspolne tablice),
 *  - lezec w calosci w [dozwolony_start, dozwolony_koniec) (region stosow jadra) bez przepelnienia arytmetyki,
 *  - nie zachodzic na [zakazany_start, zakazany_koniec) (sloty stosow procesow),
 *  - nie przecinac okna obrazu (redundantnie wobec VMM - stos awaryjny nigdy nie lezy w obrazie).
 * Szczyty musza byc 16-bajtowo wyrownane (ABI + CPU wyrownuje RSP z IST do 16).
 */
template <class Ops>
bool uklad_poprawny(Ops& o, uint64_t region, uint64_t dozwolony_start, uint64_t dozwolony_koniec,
                    uint64_t zakazany_start, uint64_t zakazany_koniec) {
    if (region == 0 || (region & (STRONA - 1)) != 0) return false;
    if (region > UINT64_MAX - ROZMIAR_REGIONU) return false;
    const uint64_t koniec = region + ROZMIAR_REGIONU;
    if (!kanoniczny(region) || !kanoniczny(koniec - 1)) return false;
    if ((region >> 47) == 0) return false;                                  // tylko gorna polowa
    if (dozwolony_koniec <= dozwolony_start) return false;
    if (region < dozwolony_start || koniec > dozwolony_koniec) return false;
    if (zakazany_koniec > zakazany_start && region < zakazany_koniec && koniec > zakazany_start) return false;
    if (o.w_oknie_obrazu(region, ROZMIAR_REGIONU)) return false;
    for (uint32_t i = 0; i < LICZBA; ++i) {
        if ((szczyt(region, i) & 0xFULL) != 0) return false;
        if (straznik_gorny(region, i) + ROZMIAR_STRAZNIKA > baza_slotu(region, i) + ROZMIAR_SLOTU) return false;
    }
    return true;
}

enum class Wynik : uint8_t {
    OK = 0,
    ZLY_UKLAD,             // walidacja ukladu (przed alokacja)
    ZLY_STAN,              // juz przygotowane/opublikowane albo stan niespojny
    ZAJETY,                // ktorakolwiek strona slotu juz obecna (kolizja z istniejacym mapowaniem)
    BRAK_RAMKI,            // PMM
    BLAD_MAPOWANIA,        // VMM odmowil
    ZLE_UPRAWNIENIA,       // efektywny wpis stosu nie jest P/!U/W/NX/4K albo wskazuje inna ramke
    STRAZNIK_OBECNY,       // straznik (P=0) obecny w ktorymkolwiek korzeniu
    BLAD_KANARKA,          // kanarek nie przetrwal (przed publikacja)
    BLAD_PUBLIKACJI,       // wpis TSS po zapisie nie odpowiada szczytowi (stan sprzetu niepewny => zatrzymanie)
};

inline const char* opis(Wynik w) {
    switch (w) {
        case Wynik::OK: return "OK";
        case Wynik::ZLY_UKLAD: return "niepoprawny uklad regionu stosow awaryjnych";
        case Wynik::ZLY_STAN: return "niepoprawny stan (powtorna inicjalizacja)";
        case Wynik::ZAJETY: return "strona slotu stosu awaryjnego juz zmapowana";
        case Wynik::BRAK_RAMKI: return "brak ramki PMM";
        case Wynik::BLAD_MAPOWANIA: return "VMM odmowil mapowania strony stosu";
        case Wynik::ZLE_UPRAWNIENIA: return "efektywne uprawnienia strony stosu niepoprawne";
        case Wynik::STRAZNIK_OBECNY: return "strona straznika obecna";
        case Wynik::BLAD_KANARKA: return "kanarek stosu awaryjnego uszkodzony";
        case Wynik::BLAD_PUBLIKACJI: return "wpis IST w TSS nie odpowiada szczytowi";
    }
    return "?";
}

/* Efektywne mapowanie strony (kombinacja WSZYSTKICH poziomow): P, U = AND, W = AND, NX = OR. */
struct Efektywne {
    bool obecna;
    bool user;
    bool zapis;
    bool nx;
    bool duza;
    uint64_t pa;
};

struct Stan {
    uint64_t region;
    uint64_t ramki[LICZBA][STRONY_STOSU];   // wlasnosc: od alokacji do konca zycia jadra (nigdy nie zwalniane po publikacji)
    bool przygotowane;
    bool opublikowane;
    uint32_t ramki_zatrzymane;              // ramki NIEzwrocone do PMM po nieudanym odmapowaniu (wyciek zamiast use-after-free)
    uint64_t wolne_przed;                   // diagnostyka narzutu: wolne ramki PMM przed/po (ramki stosow + nowe tablice)
    uint64_t wolne_po;
};

/* Wymagany efektywny stan strony stosu `va` z ramka `pa` w korzeniu `k`. */
template <class Ops>
bool strona_stosu_poprawna(Ops& o, uint32_t k, uint64_t va, uint64_t pa) {
    Efektywne e{};
    if (!o.efektywne(k, va, &e)) return false;
    if (!e.obecna || e.user || !e.zapis || e.duza || e.pa != pa) return false;
    if (o.nx_wymagany() && !e.nx) return false;
    return true;
}

template <class Ops>
bool strona_nieobecna(Ops& o, uint32_t k, uint64_t va) {
    Efektywne e{};
    if (!o.efektywne(k, va, &e)) return false;   // blad odczytu = nie potwierdzono (fail-closed)
    return !e.obecna;
}

/*
 * Wycofanie nieudanego przygotowania (nic nie zostalo opublikowane). Ramka wraca do PMM WYLACZNIE gdy odmapowanie
 * zwrocilo dokladnie te ramke albo strona nigdy nie zostala zmapowana; w kazdym innym przypadku ramka jest zatrzymana
 * (mozliwy wyciek, nigdy zwolnienie wciaz zmapowanej ramki).
 */
template <class Ops>
void wycofaj(Ops& o, Stan& s, uint32_t zmapowane) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < LICZBA; ++i) {
        for (uint64_t j = 0; j < STRONY_STOSU; ++j, ++n) {
            const uint64_t pa = s.ramki[i][j];
            if (pa == 0) continue;
            if (n < zmapowane) {
                const uint64_t zwrocone = o.odmapuj(podstawa(s.region, i) + j * STRONA);
                if (zwrocone != pa) { ++s.ramki_zatrzymane; s.ramki[i][j] = 0; continue; }
            }
            o.zwolnij_ramke(pa);
            s.ramki[i][j] = 0;
        }
    }
    s.przygotowane = false;
}

/*
 * Przygotowanie: alokacja, mapowanie, weryfikacja w kazdym korzeniu, kanarek i znak wodny. Bez publikacji.
 * Przy jakimkolwiek bledzie: pelne wycofanie, Stan pusty (poza licznikiem zatrzymanych ramek), TSS nietkniety.
 */
template <class Ops>
Wynik przygotuj(Ops& o, Stan& s, uint64_t region, uint64_t dozwolony_start, uint64_t dozwolony_koniec,
                uint64_t zakazany_start, uint64_t zakazany_koniec) {
    if (s.przygotowane || s.opublikowane) return Wynik::ZLY_STAN;
    for (uint32_t i = 0; i < LICZBA; ++i)
        for (uint64_t j = 0; j < STRONY_STOSU; ++j)
            if (s.ramki[i][j] != 0) return Wynik::ZLY_STAN;
    if (!uklad_poprawny(o, region, dozwolony_start, dozwolony_koniec, zakazany_start, zakazany_koniec))
        return Wynik::ZLY_UKLAD;
    s.region = region;
    s.wolne_przed = o.wolne_ramki();

    const uint32_t korzenie = o.liczba_korzeni();
    if (korzenie == 0) return Wynik::ZLY_STAN;

    // 1. Caly slot (straznicy, stos, wypelnienie) musi byc wolny w kazdym korzeniu.
    for (uint32_t k = 0; k < korzenie; ++k)
        for (uint64_t va = region; va < region + ROZMIAR_REGIONU; va += STRONA)
            if (!strona_nieobecna(o, k, va)) return Wynik::ZAJETY;

    // 2. Ramki (bez mapowania). Brak ramki => zwolnienie dotychczasowych (niezmapowanych).
    for (uint32_t i = 0; i < LICZBA; ++i) {
        for (uint64_t j = 0; j < STRONY_STOSU; ++j) {
            const uint64_t pa = o.alokuj_ramke();
            if (pa == 0 || (pa & (STRONA - 1)) != 0) {
                if (pa != 0) o.zwolnij_ramke(pa);
                wycofaj(o, s, 0);
                return Wynik::BRAK_RAMKI;
            }
            s.ramki[i][j] = pa;
        }
    }

    // 3. Mapowania stron stosu (nigdy straznikow).
    uint32_t zmapowane = 0;
    for (uint32_t i = 0; i < LICZBA; ++i) {
        for (uint64_t j = 0; j < STRONY_STOSU; ++j) {
            if (!o.mapuj(podstawa(region, i) + j * STRONA, s.ramki[i][j])) {
                wycofaj(o, s, zmapowane);
                return Wynik::BLAD_MAPOWANIA;
            }
            ++zmapowane;
        }
    }

    // 4. Weryfikacja efektywnego stanu w KAZDYM korzeniu: stos P/!U/W/NX/4K -> wlasna ramka, straznicy P=0.
    for (uint32_t k = 0; k < korzenie; ++k) {
        for (uint32_t i = 0; i < LICZBA; ++i) {
            for (uint64_t j = 0; j < STRONY_STOSU; ++j) {
                if (!strona_stosu_poprawna(o, k, podstawa(region, i) + j * STRONA, s.ramki[i][j])) {
                    wycofaj(o, s, zmapowane);
                    return Wynik::ZLE_UPRAWNIENIA;
                }
            }
            if (!strona_nieobecna(o, k, straznik_dolny(region, i)) ||
                !strona_nieobecna(o, k, straznik_gorny(region, i))) {
                wycofaj(o, s, zmapowane);
                return Wynik::STRAZNIK_OBECNY;
            }
        }
    }

    // 5. Kanarek na dnie i znak wodny (zapis przez nowe mapowania - potwierdza RW).
    for (uint32_t i = 0; i < LICZBA; ++i) {
        uint8_t* p = o.wskaznik(podstawa(region, i));
        if (!p) { wycofaj(o, s, zmapowane); return Wynik::ZLE_UPRAWNIENIA; }
        for (uint64_t b = sizeof(uint64_t); b < ROZMIAR_STOSU; ++b) p[b] = ZNAK_WODNY;
        *reinterpret_cast<volatile uint64_t*>(p) = KANAREK;
        if (*reinterpret_cast<volatile uint64_t*>(p) != KANAREK) { wycofaj(o, s, zmapowane); return Wynik::BLAD_KANARKA; }
    }

    s.wolne_po = o.wolne_ramki();
    s.przygotowane = true;
    return Wynik::OK;
}

/* Kanarki wszystkich stosow (po przygotowaniu). */
template <class Ops>
bool kanarki_poprawne(Ops& o, const Stan& s) {
    if (!s.przygotowane) return false;
    for (uint32_t i = 0; i < LICZBA; ++i) {
        const uint8_t* p = o.wskaznik(podstawa(s.region, i));
        if (!p || *reinterpret_cast<const volatile uint64_t*>(p) != KANAREK) return false;
    }
    return true;
}

/*
 * Publikacja: wymaga kompletnie przygotowanego stanu i nienaruszonych kanarkow. Kazdy wpis IST jest zapisywany
 * pojedynczo i odczytywany zwrotnie. Po pierwszym zapisie nie ma wycofania (sprzet moze juz uzywac nowego stosu):
 * BLAD_PUBLIKACJI oznacza zatrzymanie systemu przez wywolujacego. Ramki pozostaja na zawsze wlasnoscia stosow.
 */
template <class Ops>
Wynik opublikuj(Ops& o, Stan& s) {
    if (!s.przygotowane || s.opublikowane) return Wynik::ZLY_STAN;
    if (!kanarki_poprawne(o, s)) return Wynik::BLAD_KANARKA;
    for (uint32_t i = 0; i < LICZBA; ++i) {
        const uint32_t ist = indeks_ist(i);
        if (!o.publikuj_ist(ist, szczyt(s.region, i)) || o.odczytaj_ist(ist) != szczyt(s.region, i))
            return Wynik::BLAD_PUBLIKACJI;
    }
    s.opublikowane = true;
    return Wynik::OK;
}

/* Czy `va` lezy w stronie straznika ktoregos stosu awaryjnego (indeks 0..2 albo -1). */
inline int straznik_dla_adresu(uint64_t region, uint64_t va) {
    for (uint32_t i = 0; i < LICZBA; ++i) {
        const uint64_t d = straznik_dolny(region, i), g = straznik_gorny(region, i);
        if ((va >= d && va < d + ROZMIAR_STRAZNIKA) || (va >= g && va < g + ROZMIAR_STRAZNIKA)) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace StosyAwaryjne
