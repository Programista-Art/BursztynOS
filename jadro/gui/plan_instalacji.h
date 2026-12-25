#pragma once
// Plan plikow systemowych instalatora: rosnaca, ograniczona kolekcja na stercie jadra i pelna kontrola planu
// PRZED pierwszym zapisem na dysk. Wspolny kod jadra (jadro/rdzen/kernel.cpp) i testow hosta
// (testy/test_instalator_pojemnosc.cpp, testy/test_instalacja_host.cpp).
// Opis i uzasadnienie granic: docs/brb/bursztyn-installer-capacity.md.
#include "jadro/gui/instalacja_plikow.h"
#include "jadro/mm/heap.h"
#include "jadro/fs/storage_format.h"
#include "jadro/fs/psf.h"
#include "jadro/fs/psf_bootstrap.h"

namespace InstalacjaPlikow {

// --- granice ---
// BSP2 ma stala tablice wezlow: jeden wezel = jeden blok 4 KiB, 1024 wezly na partycje. Kazdy plik i katalog
// zajmuje jeden wezel, wiec to format dysku, a nie pamiec jadra, wyznacza gorna granice liczby plikow.
constexpr uint32_t WEZLY_BSP2 = 1024;
constexpr uint32_t WEZLY_TAPET_MAKS = 128;      // = TAPETY_PAKIET_MAX (tapety.cpp: static_assert)
constexpr uint32_t WEZLY_STANU = 8;             // katalogi i konfiguracja tapet, kopie stanu rozruchu, zapas
constexpr uint32_t WEZLY_UZYTKOWNIKA = 128;     // wolne po instalacji: ustawienia, dokumenty, aktualizacje
constexpr uint32_t BLOKI_REZERWY = 256;         // 1 MiB: pliki stanu, inwentarz tapet, wzrost katalogow
constexpr uint32_t MAKS_PLIKOW_PLANU = 640;     // miesci sie takze przy najwiekszym dozwolonym pakiecie tapet
constexpr uint32_t PRZYROST_PLANU = 64;         // pamiec rosnie z liczba plikow; nadmiar < 64 wpisow
static_assert(1 + LICZBA_KATALOGOW_SYSTEMOWYCH + WEZLY_TAPET_MAKS + WEZLY_STANU + WEZLY_UZYTKOWNIKA +
                  MAKS_PLIKOW_PLANU <= WEZLY_BSP2, "granica planu przekracza tablice wezlow BSP2");

// --- kolekcja ---
// Bez konstruktorow i destruktorow globalnych: stan zerowy = pusta. Zwolnienie jest jawne (zwolnij).
template <class T> struct Kolekcja {
    T* dane;
    uint32_t pojemnosc;
    T& operator[](uint32_t i) { return dane[i]; }
    const T& operator[](uint32_t i) const { return dane[i]; }
    uint64_t bajty() const { return uint64_t(pojemnosc) * sizeof(T); }
    void zwolnij() { if (dane) kfree(dane); dane = nullptr; pojemnosc = 0; }
    // Zapewnia miejsce na `ile` elementow (<= maks), powiekszajac o wielokrotnosc `przyrost`. Nieudany przydzial
    // nie zmienia dotychczasowej zawartosci. Nowe elementy sa wyzerowane.
    bool zapewnij(uint32_t ile, uint32_t maks, uint32_t przyrost) {
        if (ile <= pojemnosc) return true;
        if (ile > maks || !przyrost) return false;
        const uint64_t w_gore = (uint64_t(ile) + przyrost - 1) / przyrost * przyrost;
        const uint32_t nowa = w_gore > maks ? maks : uint32_t(w_gore);
        if (nowa > UINT64_MAX / sizeof(T)) return false;
        T* d = static_cast<T*>(kmalloc(uint64_t(nowa) * sizeof(T)));
        if (!d) return false;
        for (uint32_t i = 0; i < nowa; ++i) d[i] = i < pojemnosc ? dane[i] : T{};
        if (dane) kfree(dane);
        dane = d; pojemnosc = nowa;
        return true;
    }
};

// --- wymagania dyskowe ---
constexpr uint64_t BLOK = PSF_ROZMIAR_BLOKU;
struct Zasoby { uint64_t bloki, wezly; };

// Bloki danych pliku razem z blokami wskaznikow (490 bezposrednich, posredni, podwojnie posredni).
inline uint64_t bloki_pliku(uint64_t rozmiar) {
    const uint64_t d = rozmiar / BLOK + (rozmiar % BLOK != 0);
    uint64_t w = 0;
    if (d > PSF_MAX_BLOKOW_W_WEZLE) w = 1;
    const uint64_t prog = uint64_t(PSF_MAX_BLOKOW_W_WEZLE) + PSF_PTRS_PER_BLOCK;
    if (d > prog) w += 1 + (d - prog + PSF_PTRS_PER_BLOCK - 1) / PSF_PTRS_PER_BLOCK;
    return d + w;
}
// Gorne oszacowanie zasobow pakietu `pliki` plikow o lacznym rozmiarze <= `bajty` (podzial nieznany).
inline Zasoby zasoby_pakietu(uint64_t bajty, uint32_t pliki) {
    const uint64_t d = bajty / BLOK + 1 + pliki;
    return Zasoby{d + d / PSF_PTRS_PER_BLOCK + 3ull * pliki, pliki};
}
// Dokladne zasoby opcjonalnej galerii: kazde zdjecie to jeden wezel i jego bloki; wpisy powiekszaja /dane/zdjecia.
// Plik tymczasowy kopiowania zmienia tylko nazwe, wiec nie zajmuje dodatkowego wezla. W: pole `rozmiar`.
template <class W> inline Zasoby zasoby_galerii(const W* wpisy, uint32_t liczba) {
    Zasoby z{uint64_t(liczba) / 64 + 1, liczba};
    for (uint32_t i = 0; i < liczba; ++i) z.bloki += bloki_pliku(wpisy[i].rozmiar);
    return z;
}
// Czy galeria miesci sie OBOK czesci obowiazkowej i rezerwy uzytkownika. `potrzebne` pochodzi ze sprawdz_plan.
// Przyczyna::Brak = tak; inaczej *ile / *jest w wezlach albo bajtach.
inline Przyczyna miejsce_na_galerie(const Zasoby& potrzebne, const Zasoby& galeria, const Zasoby& partycja,
                                    uint64_t* ile, uint64_t* jest) {
    const uint64_t wezly = potrzebne.wezly + WEZLY_UZYTKOWNIKA + galeria.wezly;
    if (wezly > partycja.wezly) { *ile = wezly; *jest = partycja.wezly; return Przyczyna::BrakWezlow; }
    if (galeria.bloki > UINT64_MAX / BLOK - potrzebne.bloki || potrzebne.bloki + galeria.bloki > partycja.bloki) {
        *ile = galeria.bloki * BLOK;
        *jest = partycja.bloki > potrzebne.bloki ? (partycja.bloki - potrzebne.bloki) * BLOK : 0;
        return Przyczyna::BrakMiejsca;
    }
    return Przyczyna::Brak;
}
// Zasoby pustej partycji BSP2 o `sektory` sektorach 512 B: geometria sformatuj_ram_dysk (psf.cpp); zgodnosc
// z prawdziwym formatem sprawdza testy/test_instalator_pojemnosc.cpp.
inline bool zasoby_partycji(uint64_t sektory, Zasoby* z) {
    if (!z || sektory <= 8 || sektory > Storage::BspMaxBytes / 512) return false;
    const uint64_t bloki = (sektory - 8) / (BLOK / 512);
    const uint64_t bitmapa = ((bloki + 7) / 8 + BLOK - 1) / BLOK;
    if (!bitmapa || 1 + bitmapa >= bloki) return false;
    const uint64_t reszta = bloki - 1 - bitmapa;
    if (reszta < 2) return false;
    uint64_t wezly = WEZLY_BSP2;
    if (wezly >= reszta / 2) wezly = reszta / 4;
    if (!wezly) wezly = 1;
    if (wezly >= reszta) return false;
    *z = Zasoby{reszta - wezly, wezly};
    return true;
}

// --- kontrola planu ---
inline uint32_t dlugosc_do(const char* s, uint32_t maks) { uint32_t n = 0; while (s && n < maks && s[n]) ++n; return n; }
inline bool rowne_sciezki(const char* a, const char* b) {
    size_t i = 0;
    while (a[i] && a[i] == b[i]) ++i;
    return a[i] == b[i];
}
// Sciezka bezwzgledna: skladniki 1..55 B poprawnego UTF-8, bez '.', '..', '//', koncowego '/', '\\' i znakow
// sterujacych. "/sloty/..." to fizyczne nazwy drzew /programy i /system (translacja slotow PSF): ten sam plik
// mialby dwie sciezki, wiec plan przyjmuje tylko nazwy logiczne.
inline bool sciezka_planu_poprawna(const char* s) {
    if (!s || s[0] != '/' || dlugosc_do(s, MAKS_SCIEZKA) >= MAKS_SCIEZKA) return false;
    uint32_t i = 1, start = 1;
    for (;;) {
        const uint8_t c = uint8_t(s[i]);
        if (c == '/' || c == 0) {
            const uint32_t n = i - start;
            if (!n || n >= PSF_MAX_NAZWA) return false;
            if (s[start] == '.' && (n == 1 || (n == 2 && s[start + 1] == '.'))) return false;
            if (!c) break;
            start = ++i;
            continue;
        }
        if (c < 0x20 || c == 0x7F || c == '\\') return false;
        const uint32_t k = c < 0x80 ? 1 : c >= 0xC2 && c <= 0xDF ? 2 : c >= 0xE0 && c <= 0xEF ? 3 : c >= 0xF0 && c <= 0xF4 ? 4 : 0;
        if (!k) return false;
        for (uint32_t j = 1; j < k; ++j) if ((uint8_t(s[i + j]) & 0xC0) != 0x80) return false;
        i += k;
    }
    const char* sloty = "/sloty";
    uint32_t j = 0;
    while (sloty[j] && s[j] == sloty[j]) ++j;
    return sloty[j] || (s[j] && s[j] != '/');
}

// Pelna kontrola planu (tylko odczyt, bez alokacji). W: pola `path`, `data`, `size`. `dodatkowe`: zasoby
// pozostalych obowiazkowych etapow (tapety). Galeria jest opcjonalna: osobno liczy ja miejsce_na_galerie.
// Zwraca false i Diagnoza (etap PLAN) przy pierwszej niezgodnosci; `potrzebne` = zasoby bez rezerwy uzytkownika.
template <class W>
inline bool sprawdz_plan(const W* pliki, uint32_t liczba, const char* const* katalogi, size_t liczba_katalogow,
                         const Zasoby& dodatkowe, uint64_t sektory_partycji, Zasoby* potrzebne, Diagnoza* d) {
    auto blad = [&](Przyczyna p, const char* s, uint64_t ocz = 0, uint64_t odcz = 0) {
        ustaw(d, Etap::Plan, p, s, ocz, odcz);
        return false;
    };
    if (!pliki || !liczba) return blad(Przyczyna::PlanPusty, "(plan)");
    if (liczba > MAKS_PLIKOW_PLANU) return blad(Przyczyna::Limit, "(plan)", MAKS_PLIKOW_PLANU, liczba);
    uint64_t bajty = 0, bloki = 0;
    for (uint32_t i = 0; i < liczba; ++i) {
        const W& e = pliki[i];
        if (!sciezka_planu_poprawna(e.path)) return blad(Przyczyna::Sciezka, e.path);
        if ((e.size && !e.data) || bloki_pliku(e.size) > PSF_MAX_BLOCKS_DUZY) return blad(Przyczyna::Nieobslugiwany, e.path);
        for (size_t k = 0; k < liczba_katalogow; ++k)
            if (rowne_sciezki(e.path, katalogi[k])) return blad(Przyczyna::Konflikt, e.path);
        for (uint32_t j = 0; j < i; ++j)
            if (rowne_sciezki(e.path, pliki[j].path)) return blad(Przyczyna::Duplikat, e.path);
        if (bajty > UINT32_MAX - uint64_t(e.size)) return blad(Przyczyna::BrakMiejsca, e.path, bajty + e.size, UINT32_MAX);
        bajty += e.size;                       // licznik postepu instalatora jest 32-bitowy
        bloki += bloki_pliku(e.size);          // <= 640 * 2^20: bez przepelnienia
    }
    // Katalog nadrzedny musi byc na liscie katalogow tworzonych przez instalator. Plik uzyty jako katalog innego
    // wpisu daje osobna przyczyne.
    for (uint32_t i = 0; i < liczba; ++i) {
        char rodzic[MAKS_SCIEZKA];
        kopiuj(rodzic, sizeof(rodzic), pliki[i].path);
        uint32_t n = dlugosc_do(rodzic, MAKS_SCIEZKA);
        while (n && rodzic[n - 1] != '/') --n;
        if (n <= 1) continue;                  // plik w korzeniu
        rodzic[n - 1] = 0;
        bool jest = false;
        for (size_t k = 0; k < liczba_katalogow && !jest; ++k) jest = rowne_sciezki(rodzic, katalogi[k]);
        if (jest) continue;
        for (uint32_t j = 0; j < liczba; ++j)
            if (rowne_sciezki(rodzic, pliki[j].path)) return blad(Przyczyna::Konflikt, pliki[i].path);
        return blad(Przyczyna::BrakKatalogu, pliki[i].path);
    }
    Zasoby partycja{};
    if (!zasoby_partycji(sektory_partycji, &partycja)) return blad(Przyczyna::BrakMiejsca, "(plan)");
    const uint64_t wezly = 1 + liczba_katalogow + liczba + dodatkowe.wezly + WEZLY_STANU;
    // Wpis katalogu ma 64 B: katalogi zajmuja najwyzej jeden niepelny blok na katalog i po bloku na 64 wpisy.
    bloki += 1 + liczba_katalogow + wezly / 64 + 1 + BLOKI_REZERWY;
    if (dodatkowe.bloki > UINT64_MAX - bloki) return blad(Przyczyna::BrakMiejsca, "(plan)");
    bloki += dodatkowe.bloki;
    if (potrzebne) *potrzebne = Zasoby{bloki, wezly};
    if (wezly + WEZLY_UZYTKOWNIKA > partycja.wezly)
        return blad(Przyczyna::BrakWezlow, "(plan)", wezly + WEZLY_UZYTKOWNIKA, partycja.wezly);
    if (bloki > partycja.bloki) return blad(Przyczyna::BrakMiejsca, "(plan)", bloki * BLOK, partycja.bloki * BLOK);
    return true;
}

}  // namespace InstalacjaPlikow
