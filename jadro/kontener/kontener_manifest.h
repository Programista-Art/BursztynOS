#pragma once
/*
 * Specyfikacja kontenera aplikacji (kontener.cfg w bundli .uak) - czysty parser, bez zaleznosci od jadra.
 *
 * Model: bundla /kontenery/<id>.uak/ niesie aplikacje WRAZ ze srodowiskiem jej dzialania. Pola startowe
 *   do polityki startu (poziom_zaufania, uprawnienia, plik_startowy) NADAL czyta opis.aplikacji przez
 *   loader (jadro/bws/syscalls.cpp:1942); kontener.cfg opisuje reszte: tier, widok sciezek, limity i
 *   kontrakt ostrosci. Parser NIE ufa zawartosci bundli - kazda granica jest sprawdzana, a jakikolwiek
 *   blad = odmowa cala (nigdy czesciowo zastosowana konfiguracja).
 *
 * Gramatyka swiadomie ta sama co opis.aplikacji (jedno pisanie narzedzi): wiersze "klucz = wartosc",
 *   '#' i ';' komentuja do konca wiersza, wartosc tekstowa w cudzyslowie, lista w nawiasach [ "a", "b" ].
 *   ROZNICA: nieznany klucz jest tutaj bledem. W opis.aplikacji loader pomija go po cichu
 *   (jadro/fs/loader.cpp:1950), wiec literowka w "kontener = 1" dalaby cicho zwykly proces zamiast
 *   kontenera. Tu taka literowka jest odrzucana i raportowana z numerem wiersza.
 *
 * Ostrosc (N3): "skala_logiczna" to kontrakt, nie zyczenie. Jadro wymaga klatki dokladnie
 *   ui_skaluj(logiczna, ekran_skala()) i inna odrzuca (jadro/gui/ui_skala.h, jadro/gui/ekran.cpp) -
 *   nigdy nie interpoluje. Ten parser waliduje tylko format i zakres wymiaru logicznego.
 *
 * Czyste funkcje bez zaleznosci od jadra - testowane na hoscie (testy/test_kontener_manifest_host.cpp).
 */
#include <stddef.h>
#include <stdint.h>

namespace KontenerManifest {

constexpr size_t MAKS_TEKST = 16384;   // kontener.cfg nie podlega limitowi bufora loadera (2047 B) z opis.aplikacji
constexpr size_t MAKS_ID = 40;         // spojne z UstawieniaAplikacji::MAKS_ID (jadro/bws/ustawienia_aplikacji.h:21)
constexpr size_t MAKS_SCIEZKA = 64;    // jadro/fs/loader.cpp:163: sciezka startowa max 63 znaki
constexpr size_t MAKS_SCIEZKA_LOGICZNA = 64;
constexpr size_t MAKS_MAPOWAN = 16;
constexpr size_t MAKS_ZALEZNOSCI = 8;
constexpr size_t MAKS_WERSJA = 24;
constexpr size_t MAKS_WPISOW_KLUCZY = 10;

constexpr uint32_t WERSJA_PLIKU = 1;

// Warstwy widoku plikow (bitmaska). "app" to korzen bundli - czytany zawsze, pozostale sa jawne.
constexpr uint32_t WARSTWA_APP = 1u << 0;
constexpr uint32_t WARSTWA_MIKRO = 1u << 1;
constexpr uint32_t WARSTWA_ZASOBY = 1u << 2;
constexpr uint32_t WARSTWA_PROFIL = 1u << 3;
constexpr uint32_t WARSTWA_WSZYSTKIE = WARSTWA_APP | WARSTWA_MIKRO | WARSTWA_ZASOBY | WARSTWA_PROFIL;

// Domyslne limity (brak klucza "limity") - te same wartosci co w przykladzie specyfikacji.
constexpr uint32_t D_PAMIEC_KIB = 32u * 1024u;
constexpr uint32_t D_KLATKI = 2u;
constexpr uint32_t D_OBROT_MS = 8000u;
constexpr uint32_t D_ZALEGANIE_MS = 15000u;

constexpr uint32_t MAKS_PAMIEC_KIB = 128u * 1024u;   // budzet liczony od wolnych ramek, nie od tej wartosci
constexpr uint32_t MAKS_KLATKI = 4u;                 // SHM 512 stron = 2 MiB/kafelek, 16 obiektow na proces
constexpr uint32_t MIN_KRAWEDZ = 64u;
constexpr uint32_t MAKS_KRAWEDZ = 4096u;
constexpr uint32_t MIN_CZAS_MS = 100u;
constexpr uint32_t MAKS_OBROT_MS = 60000u;
constexpr uint32_t MAKS_ZALEGANIE_MS = 600000u;

enum class Tier : uint8_t { Natywny = 0, Strumien = 1, Wirtualny = 2 };

// Cel mapowania w widoku kontenera: prywatny (katalog ustawien aplikacji) albo tylko-do-odczytu z bundli.
enum class Cel : uint8_t { Prywatny = 0, TylkoOdczyt = 1 };

enum class Blad : uint8_t {
    OK = 0, Pusty, ZaDuzy, Skladnia, NieznanyKlucz, DuplikatKlucza, Id, Tier, Sciezka, Skala, Warstwa,
    Mapowanie, Limity, Zaleznosc, Polityka
};

struct Mapowanie {
    char zrodlo[MAKS_SCIEZKA_LOGICZNA];   // "/dane" - sciezka logiczna, zawsze NUL-terminated
    Cel cel;
};

struct Zaleznosc {
    char nazwa[MAKS_ID];
    char wersja[MAKS_WERSJA];
};

struct Dane {
    uint32_t wersja_pliku;
    Tier tier;
    char id[MAKS_ID];
    char uruchom[MAKS_SCIEZKA];
    char host[MAKS_SCIEZKA];
    uint32_t szer_logiczna;
    uint32_t wys_logiczna;
    uint32_t warstwy;
    Mapowanie mapowania[MAKS_MAPOWAN];
    uint32_t liczba_mapowan;
    Zaleznosc zaleznosci[MAKS_ZALEZNOSCI];
    uint32_t liczba_zaleznosci;
    uint32_t pamiec_kib;
    uint32_t klatki;
    uint32_t obrot_ms;
    uint32_t zaleganie_ms;
};

inline bool tekst_rowny(const char* a, const char* b) {
    if (!a || !b) return false;
    size_t i = 0;
    while (a[i] && b[i] && a[i] == b[i]) ++i;
    return a[i] == '\0' && b[i] == '\0';
}

// Porownanie fragmentu [s, s+n) z NUL-terminated literal (bez wzgledu na wielkosc liter nie robi).
inline bool tekst_rownny_n(const char* s, size_t n, const char* litera) {
    size_t i = 0;
    while (i < n && litera[i] && s[i] == litera[i]) ++i;
    return i == n && litera[i] == '\0';
}

inline char male(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

inline bool znak_segmentu(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '-' || c == '_' || c == '.';
}

// Segment nazwy: niepusty, dozwolone znaki, nie "." ani ".." (ten sam zbior co UstawieniaAplikacji).
inline bool segment_poprawny(const char* s, size_t n) {
    if (n == 0 || n >= MAKS_ID) return false;
    if (n == 1 && s[0] == '.') return false;
    if (n == 2 && s[0] == '.' && s[1] == '.') return false;
    for (size_t i = 0; i < n; ++i) if (!znak_segmentu(s[i])) return false;
    return true;
}

inline bool bialy(char c) { return c == ' ' || c == '\t' || c == '\r'; }
inline bool cyfra(char c) { return c >= '0' && c <= '9'; }
inline size_t dlugosc(const char* s) { size_t n = 0; while (s[n]) ++n; return n; }

// Segment NAZWY PLIKU: ten zbior znakow co segment_poprawny, ale bez limitu MAKS_ID - tu obowiazuje
// tylko laczna granica sciezki/nazwy wpisu (63 znaki). MAKS_ID to limit identyfikatora kontenera, nie pliku.
inline bool segment_nazwy_pliku(const char* s, size_t n) {
    if (n == 0) return false;
    if (n == 1 && s[0] == '.') return false;
    if (n == 2 && s[0] == '.' && s[1] == '.') return false;
    for (size_t i = 0; i < n; ++i) if (!znak_segmentu(s[i])) return false;
    return true;
}

// Sciezka WEWNETRZNA bundli (bez leading '/'): segmenty po '/', laczna dlugosc < MAKS_SCIEZKA.
// To granica realna, nie kaprys: loader przyjmuje sciezke startowa do 63 znakow, wiec pliki musza byc
// ukladane plycej niz "gdziekolwiek w drzewie" - inaczej kontener jest nieuruchamialny.
inline bool sciezka_wewnetrzna(const char* s, size_t n) {
    if (!s || n == 0 || n >= MAKS_SCIEZKA) return false;
    size_t start = 0;
    for (size_t i = 0; i <= n; ++i) {
        if (i != n && s[i] != '/') continue;
        if (!segment_nazwy_pliku(s + start, i - start)) return false;
        start = i + 1;
    }
    return true;
}

// Sciezka LOGICZNA widoku kontenera: "/dane", "/zasoby". Nie "/", nie "/..", bez pustych segmentow.
inline bool sciezka_logiczna(const char* s, size_t n) {
    if (!s || n < 2 || n >= MAKS_SCIEZKA_LOGICZNA || s[0] != '/') return false;
    size_t start = 1;
    for (size_t i = 1; i <= n; ++i) {
        if (i != n && s[i] != '/') continue;
        if (!segment_poprawny(s + start, i - start)) return false;
        start = i + 1;
    }
    return true;
}

// Dozwolone rozszerzenia wpisu bundli .uak (ten sam zestaw utrzymuje narzedzia/kontener_pak.py).
// Kontener NIE niesie bibliotek udostepnianych hoscie: tylko obrazy BUR, konfiguracje i dane.
inline bool rozszerzenie_dozwolone(const char* nazwa, size_t dl) {
    if (!nazwa || dl == 0) return false;
    size_t kropka = dl;
    for (size_t i = 0; i < dl; ++i) if (nazwa[i] == '.') kropka = i;
    if (kropka == 0 || kropka >= dl) return false;
    const size_t el = dl - kropka - 1;
    if (el == 0 || el > 9) return false;
    char e[10] = {};
    for (size_t i = 0; i < el; ++i) e[i] = male(nazwa[kropka + 1 + i]);
    static const char* const DOZWOLONE[] = {
        "bur", "cfg", "aplikacji", "png", "btp", "bmp", "md", "txt", "ttf", "otf", "pak"
    };
    for (const char* d : DOZWOLONE) if (tekst_rownny_n(e, el, d)) return true;
    return false;
}

// Walidacja nazwy wpisu archiwum BZP3: GaleriaPak::nazwa_poprawna odrzuca '/' i '\', wiec separator
// katalogow jest kodowany jako '~' (jadro/fs/galeria_pak.h:73). Tutaj dodatkowo: segmenty po '~'.
inline bool nazwa_wpisu_poprawna(const char* n, size_t dl) {
    if (!n || dl == 0 || dl > 63) return false;
    if (dl == 1 && n[0] == '.') return false;
    if (dl == 2 && n[0] == '.' && n[1] == '.') return false;
    for (size_t i = 0; i < dl; ++i) {
        const char c = n[i];
        if (c < 0x20 || c == 0x7F || c == '/' || c == '\\' || c == '\0') return false;
    }
    size_t start = 0;
    for (size_t i = 0; i <= dl; ++i) {
        if (i != dl && n[i] != '~') continue;
        if (!segment_nazwy_pliku(n + start, i - start)) return false;
        start = i + 1;
    }
    return true;
}

// Bajty jednej klatki RGBA; 0 = wymiar nieprawidlowy albo mnozenie wyszlo poza rozsadny zakres.
inline uint64_t rozmiar_klatki(uint32_t szer, uint32_t wys) {
    if (szer < MIN_KRAWEDZ || wys < MIN_KRAWEDZ || szer > MAKS_KRAWEDZ || wys > MAKS_KRAWEDZ) return 0;
    return static_cast<uint64_t>(szer) * static_cast<uint64_t>(wys) * 4ull;
}

// "/kontenery/" (11) + id + ".uak/" (5) + sciezka wewnetrzna < MAKS_SCIEZKA (64).
// To wlasciwa granica uruchamiania: loader czyta sciezke startowa do 63 znakow (jadro/fs/loader.cpp:163),
// a jej przedrostek zalezy od dlugosci id. Sam id (<= 39) i sama sciezka (<= 63) moga byc poprawne, a i tak
// dac kontener nieuruchamialny - stad kontrola dopiero lacznego ciagu.
inline bool miesci_sie_w_limitcie_startu(const char* id, const char* wewnatrz) {
    if (!id || !wewnatrz) return false;
    const size_t a = dlugosc(id), b = dlugosc(wewnatrz);
    if (a == 0 || b == 0) return false;
    return 11 + a + 5 + b < MAKS_SCIEZKA;
}

inline size_t dlugosc_startu(const char* id, const char* wewnatrz) {
    return 11 + dlugosc(id) + 5 + dlugosc(wewnatrz);
}

namespace Szczegoly {

inline void kopiuj(char* d, size_t cap, const char* s, size_t n) {
    if (!cap) return;
    if (n + 1 > cap) n = cap - 1;   // wolajacy waliduje dlugosc wczesniej; to tylko pas ostatni
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    d[n] = '\0';
}

inline size_t przycinanie(const char* s, size_t n, size_t* i) {
    while (*i < n && bialy(s[*i])) ++(*i);
    return *i;
}

// Wartosc tekstowa w cudzyslowie occupying caly reszte wiersza. false = skladnia.
inline bool wartosc_string(const char* s, size_t n, const char** out, size_t* out_n) {
    size_t i = 0;
    przycinanie(s, n, &i);
    if (i >= n || s[i] != '"') return false;
    ++i;
    const size_t start = i;
    while (i < n && s[i] != '"') {
        if (s[i] == '\n') return false;
        ++i;
    }
    if (i >= n) return false;
    *out = s + start;
    *out_n = i - start;
    ++i;
    while (i < n && bialy(s[i])) ++i;
    return i == n;
}

struct Lista {
    const char* s = nullptr;
    size_t n = 0;
    size_t i = 0;
    Blad blad = Blad::OK;
};

inline bool lista_start(const char* s, size_t n, Lista* L) {
    size_t i = 0;
    przycinanie(s, n, &i);
    if (i >= n || s[i] != '[') return false;
    L->s = s; L->n = n; L->i = i + 1; L->blad = Blad::OK;
    return true;
}

// false = koniec listy (albo blad w L->blad). Elementy sa zawsze w cudzyslowach.
inline bool lista_next(Lista* L, const char** out, size_t* out_n) {
    size_t i = L->i;
    while (i < L->n && (bialy(L->s[i]) || L->s[i] == ',' || L->s[i] == '\n')) ++i;
    if (i >= L->n) { L->blad = Blad::Skladnia; return false; }
    if (L->s[i] == ']') { L->i = i + 1; return false; }
    if (L->s[i] != '"') { L->blad = Blad::Skladnia; return false; }
    ++i;
    const size_t start = i;
    while (i < L->n && L->s[i] != '"' && L->s[i] != '\n') ++i;
    if (i >= L->n || L->s[i] != '"') { L->blad = Blad::Skladnia; return false; }
    *out = L->s + start;
    *out_n = i - start;
    L->i = i + 1;
    return true;
}

inline bool lista_koniec(const Lista* L) {
    size_t i = L->i;
    while (i < L->n && (bialy(L->s[i]) || L->s[i] == ',' || L->s[i] == '\n')) ++i;
    return i == L->n;
}

// "32MiB" -> KiB; "512KiB" -> KiB; "8s" -> ms; "500ms" -> ms. Jednostka musi dokladnie konczyc wartosc.
inline bool liczba_jednostka(const char* s, size_t n, const char* jednostka, uint64_t mnoznik, uint64_t* out) {
    const size_t jl = dlugosc(jednostka);
    if (n <= jl || !cyfra(s[0])) return false;
    size_t i = 0;
    uint64_t v = 0;
    while (i < n && cyfra(s[i])) {
        if (v > (0xFFFFFFFFull / 10ull)) return false;
        v = v * 10ull + static_cast<uint64_t>(s[i] - '0');
        ++i;
    }
    if (i + jl != n) return false;
    for (size_t k = 0; k < jl; ++k) if (male(s[i + k]) != male(jednostka[k])) return false;
    if (mnoznik && v > (0xFFFFFFFFull / mnoznik)) return false;
    *out = v * (mnoznik ? mnoznik : 1ull);
    return true;
}

} // namespace Szczegoly

// "1024x640" (duze lub male X); zakres krawedzi i kontrola pola liczone w rozmiar_klatki().
inline bool parsuj_skale(const char* s, size_t n, uint32_t* szer, uint32_t* wys) {
    size_t x = 0;
    while (x < n && s[x] != 'x' && s[x] != 'X') ++x;
    if (x == 0 || x + 1 >= n) return false;
    uint64_t a = 0, b = 0;
    for (size_t i = 0; i < x; ++i) {
        if (!cyfra(s[i])) return false;
        a = a * 10ull + static_cast<uint64_t>(s[i] - '0');
        if (a > MAKS_KRAWEDZ) return false;
    }
    for (size_t i = x + 1; i < n; ++i) {
        if (!cyfra(s[i])) return false;
        b = b * 10ull + static_cast<uint64_t>(s[i] - '0');
        if (b > MAKS_KRAWEDZ) return false;
    }
    if (a < MIN_KRAWEDZ || b < MIN_KRAWEDZ) return false;
    *szer = static_cast<uint32_t>(a);
    *wys = static_cast<uint32_t>(b);
    return rozmiar_klatki(*szer, *wys) != 0;
}

// "pamiec=32MiB,klatki=2,obrot=8s,zaleganie=15s" - kolejnosc dowolna, wszystkie cztery obowiazkowe.
inline Blad parsuj_limity(const char* s, size_t n, Dane* d) {
    Dane tymczasowe = *d;
    uint32_t widziane = 0;
    size_t start = 0;
    for (size_t i = 0; i <= n; ++i) {
        if (i != n && s[i] != ',') continue;
        const size_t len = i - start;
        if (len == 0) {
            if (i == n && start == n) break;   // pusty ciag po ostatnim przecinku
            return Blad::Limity;
        }
        size_t eq = start;
        while (eq < i && s[eq] != '=') ++eq;
        if (eq >= i) return Blad::Limity;
        const size_t kn = eq - start;
        const size_t vn = i - eq - 1;
        const char* v = s + eq + 1;
        uint64_t wart = 0;
        if (tekst_rownny_n(s + start, kn, "pamiec")) {
            if (!Szczegoly::liczba_jednostka(v, vn, "KiB", 1ull, &wart) &&
                !Szczegoly::liczba_jednostka(v, vn, "MiB", 1024ull, &wart)) return Blad::Limity;
            if (wart == 0 || wart > MAKS_PAMIEC_KIB) return Blad::Limity;
            tymczasowe.pamiec_kib = static_cast<uint32_t>(wart);
            widziane |= 1u;
        } else if (tekst_rownny_n(s + start, kn, "klatki")) {
            if (vn != 1 || !cyfra(v[0]) || v[0] == '0' || v[0] > '0' + static_cast<char>(MAKS_KLATKI)) return Blad::Limity;
            tymczasowe.klatki = static_cast<uint32_t>(v[0] - '0');
            widziane |= 2u;
        } else if (tekst_rownny_n(s + start, kn, "obrot")) {
            if (!Szczegoly::liczba_jednostka(v, vn, "ms", 1ull, &wart) &&
                !Szczegoly::liczba_jednostka(v, vn, "s", 1000ull, &wart)) return Blad::Limity;
            if (wart < MIN_CZAS_MS || wart > MAKS_OBROT_MS) return Blad::Limity;
            tymczasowe.obrot_ms = static_cast<uint32_t>(wart);
            widziane |= 4u;
        } else if (tekst_rownny_n(s + start, kn, "zaleganie")) {
            if (!Szczegoly::liczba_jednostka(v, vn, "ms", 1ull, &wart) &&
                !Szczegoly::liczba_jednostka(v, vn, "s", 1000ull, &wart)) return Blad::Limity;
            if (wart < MIN_CZAS_MS || wart > MAKS_ZALEGANIE_MS) return Blad::Limity;
            tymczasowe.zaleganie_ms = static_cast<uint32_t>(wart);
            widziane |= 8u;
        } else {
            return Blad::Limity;
        }
        start = i + 1;
    }
    if (widziane != 15u) return Blad::Limity;
    if (tymczasowe.obrot_ms > tymczasowe.zaleganie_ms) return Blad::Limity;
    d->pamiec_kib = tymczasowe.pamiec_kib;
    d->klatki = tymczasowe.klatki;
    d->obrot_ms = tymczasowe.obrot_ms;
    d->zaleganie_ms = tymczasowe.zaleganie_ms;
    return Blad::OK;
}

namespace Szczegoly {

inline Blad klucz_kontener(const char* v, size_t n, Dane* d) {
    if (n != 1 || v[0] != '1') return Blad::Polityka;
    d->wersja_pliku = WERSJA_PLIKU;
    return Blad::OK;
}

inline Blad klucz_id(const char* v, size_t n, Dane* d) {
    const char* s = nullptr;
    size_t sn = 0;
    if (!wartosc_string(v, n, &s, &sn)) return Blad::Skladnia;
    if (!segment_poprawny(s, sn)) return Blad::Id;
    kopiuj(d->id, sizeof(d->id), s, sn);
    return Blad::OK;
}

inline Blad klucz_tier(const char* v, size_t n, Dane* d) {
    const char* s = nullptr;
    size_t sn = 0;
    if (!wartosc_string(v, n, &s, &sn)) return Blad::Skladnia;
    if (sn != 1) return Blad::Tier;
    if (s[0] == 'N') d->tier = Tier::Natywny;
    else if (s[0] == 'S') d->tier = Tier::Strumien;
    else if (s[0] == 'V') d->tier = Tier::Wirtualny;   // zarezerwowany: polityka startu odmowi (F3+)
    else return Blad::Tier;
    return Blad::OK;
}

// "uruchom" (obowiazkowy) i "host" (tylko tier S). Pusty host jest dozwolony i znaczy "brak hosta".
inline Blad klucz_sciezka(const char* v, size_t n, char* out, size_t cap, bool obowiazkowa) {
    const char* s = nullptr;
    size_t sn = 0;
    if (!wartosc_string(v, n, &s, &sn)) return Blad::Skladnia;
    if (sn == 0) return obowiazkowa ? Blad::Sciezka : Blad::OK;
    if (!sciezka_wewnetrzna(s, sn)) return Blad::Sciezka;
    kopiuj(out, cap, s, sn);
    return Blad::OK;
}

inline Blad klucz_skala(const char* v, size_t n, Dane* d) {
    size_t i = 0;
    przycinanie(v, n, &i);
    const size_t start = i;
    while (i < n && !bialy(v[i])) ++i;
    if (i == start) return Blad::Skladnia;
    while (i < n && bialy(v[i])) ++i;
    if (i != n) return Blad::Skladnia;
    if (!parsuj_skale(v + start, n - start, &d->szer_logiczna, &d->wys_logiczna)) return Blad::Skala;
    return Blad::OK;
}

inline Blad klucz_warstwy(const char* v, size_t n, Dane* d) {
    Lista L;
    if (!lista_start(v, n, &L)) return Blad::Skladnia;
    bool any = false;
    Blad b = Blad::OK;
    const char* s = nullptr;
    size_t sn = 0;
    while (lista_next(&L, &s, &sn)) {
        any = true;
        char tmp[MAKS_ID] = {};
        if (sn >= sizeof(tmp)) { b = Blad::Warstwa; break; }
        for (size_t k = 0; k < sn; ++k) tmp[k] = male(s[k]);
        if (tekst_rowny(tmp, "app")) d->warstwy |= WARSTWA_APP;
        else if (tekst_rowny(tmp, "mikro")) d->warstwy |= WARSTWA_MIKRO;
        else if (tekst_rowny(tmp, "zasoby")) d->warstwy |= WARSTWA_ZASOBY;
        else if (tekst_rowny(tmp, "profil")) d->warstwy |= WARSTWA_PROFIL;
        else { b = Blad::Warstwa; break; }
    }
    if (b == Blad::OK && L.blad != Blad::OK) b = L.blad;
    else if (b == Blad::OK && !any) b = Blad::Warstwa;
    else if (b == Blad::OK && !lista_koniec(&L)) b = Blad::Skladnia;
    return b;
}

inline Blad klucz_mapowania(const char* v, size_t n, Dane* d) {
    Lista L;
    if (!lista_start(v, n, &L)) return Blad::Skladnia;
    bool any = false;
    Blad b = Blad::OK;
    const char* s = nullptr;
    size_t sn = 0;
    while (lista_next(&L, &s, &sn)) {
        any = true;
        if (d->liczba_mapowan >= MAKS_MAPOWAN) { b = Blad::Mapowanie; break; }
        size_t eq = 0;
        while (eq < sn && s[eq] != '=') ++eq;
        if (eq == 0 || eq + 1 >= sn) { b = Blad::Mapowanie; break; }
        if (!sciezka_logiczna(s, eq)) { b = Blad::Mapowanie; break; }
        const char* c = s + eq + 1;
        const size_t cn = sn - eq - 1;
        Cel cel;
        if (tekst_rownny_n(c, cn, "uzytkownik")) cel = Cel::Prywatny;
        else if (tekst_rownny_n(c, cn, "readonly")) cel = Cel::TylkoOdczyt;
        else { b = Blad::Mapowanie; break; }
        char zrodlo[MAKS_SCIEZKA_LOGICZNA] = {};
        kopiuj(zrodlo, sizeof(zrodlo), s, eq);
        for (uint32_t k = 0; k < d->liczba_mapowan; ++k)
            if (tekst_rowny(d->mapowania[k].zrodlo, zrodlo)) { b = Blad::Mapowanie; break; }
        if (b != Blad::OK) break;
        Mapowanie& m = d->mapowania[d->liczba_mapowan];
        for (size_t k = 0; k < sizeof(zrodlo); ++k) m.zrodlo[k] = zrodlo[k];
        m.cel = cel;
        ++d->liczba_mapowan;
    }
    if (b == Blad::OK && L.blad != Blad::OK) b = L.blad;
    else if (b == Blad::OK && !any) b = Blad::Mapowanie;
    else if (b == Blad::OK && !lista_koniec(&L)) b = Blad::Skladnia;
    return b;
}

inline Blad klucz_limity(const char* v, size_t n, Dane* d) {
    const char* s = nullptr;
    size_t sn = 0;
    if (!wartosc_string(v, n, &s, &sn)) return Blad::Skladnia;
    if (sn == 0) return Blad::Limity;
    return KontenerManifest::parsuj_limity(s, sn, d);
}

inline Blad klucz_zaleznosci(const char* v, size_t n, Dane* d) {
    Lista L;
    if (!lista_start(v, n, &L)) return Blad::Skladnia;
    Blad b = Blad::OK;
    const char* s = nullptr;
    size_t sn = 0;
    while (lista_next(&L, &s, &sn)) {
        if (d->liczba_zaleznosci >= MAKS_ZALEZNOSCI) { b = Blad::Zaleznosc; break; }
        size_t ge = 0;
        while (ge < sn && s[ge] != '>') ++ge;
        if (ge == 0 || ge + 1 >= sn || s[ge + 1] != '=') { b = Blad::Zaleznosc; break; }
        if (!segment_poprawny(s, ge)) { b = Blad::Zaleznosc; break; }
        const char* wersja = s + ge + 2;
        const size_t wn = sn - ge - 2;
        if (wn == 0 || wn >= MAKS_WERSJA) { b = Blad::Zaleznosc; break; }
        bool cyfrowa = true;
        for (size_t k = 0; k < wn; ++k) {
            if (wersja[k] == '.' || cyfra(wersja[k])) continue;
            cyfrowa = false;
            break;
        }
        if (!cyfrowa) { b = Blad::Zaleznosc; break; }
        Zaleznosc& z = d->zaleznosci[d->liczba_zaleznosci];
        kopiuj(z.nazwa, sizeof(z.nazwa), s, ge);
        kopiuj(z.wersja, sizeof(z.wersja), wersja, wn);
        ++d->liczba_zaleznosci;
    }
    if (b == Blad::OK && L.blad != Blad::OK) b = L.blad;
    if (b == Blad::OK && !lista_koniec(&L)) b = Blad::Skladnia;
    return b;
}

} // namespace Szczegoly

inline int rozpoznaj_klucz(const char* s, size_t n) {
    static const char* const NAZWY[] = {
        "kontener", "id", "tier", "uruchom", "host", "skala_logiczna", "warstwy", "mapowania", "limity", "zaleznosci"
    };
    for (int i = 0; i < static_cast<int>(MAKS_WPISOW_KLUCZY); ++i)
        if (tekst_rownny_n(s, n, NAZWY[i])) return i;
    return -1;
}

/*
 * Parsuje caly kontener.cfg. `out` jest wypeinione TYLKO przy Blad::OK; kazda inna wartosc = `out` wyzerowane.
 * `linia` (opcjonalnie) = numer wiersza bledu (1-bazowy).
 */
inline Blad parsuj(const char* tekst, size_t dlugosc, Dane* out, size_t* linia) {
    if (linia) *linia = 0;
    if (!tekst || !out || dlugosc == 0) return Blad::Pusty;
    if (dlugosc > MAKS_TEKST) return Blad::ZaDuzy;

    Dane d = Dane{};
    d.pamiec_kib = D_PAMIEC_KIB;
    d.klatki = D_KLATKI;
    d.obrot_ms = D_OBROT_MS;
    d.zaleganie_ms = D_ZALEGANIE_MS;

    uint32_t widziane = 0;
    size_t poz = 0;
    size_t numer = 1;
    while (poz < dlugosc) {
        size_t koniec = poz;
        while (koniec < dlugosc && tekst[koniec] != '\n') ++koniec;
        size_t granica = koniec;
        bool w_cudzyslowie = false;
        for (size_t k = poz; k < granica; ++k) {
            if (tekst[k] == '"') w_cudzyslowie = !w_cudzyslowie;
            else if (!w_cudzyslowie && (tekst[k] == '#' || tekst[k] == ';')) { granica = k; break; }
        }
        const char* w = tekst + poz;
        const size_t len = granica - poz;   // dlugosc wiersza WZGLEDEM `w`, nie indeks w `tekst`
        size_t i = 0;
        Szczegoly::przycinanie(w, len, &i);
        if (i < len) {
            const size_t start = i;
            while (i < len && w[i] != '=' && w[i] != ':' && !bialy(w[i])) ++i;
            const size_t kn = i - start;
            while (i < len && bialy(w[i])) ++i;
            if (kn == 0 || i >= len || (w[i] != '=' && w[i] != ':')) {
                if (linia) *linia = numer;
                *out = Dane{};
                return Blad::Skladnia;
            }
            ++i;
            while (i < len && bialy(w[i])) ++i;
            const int idx = rozpoznaj_klucz(w + start, kn);
            if (idx < 0) {
                if (linia) *linia = numer;
                *out = Dane{};
                return Blad::NieznanyKlucz;
            }
            if (widziane & (1u << idx)) {
                if (linia) *linia = numer;
                *out = Dane{};
                return Blad::DuplikatKlucza;
            }
            widziane |= 1u << idx;
            const char* val = w + i;
            size_t vn = len - i;
            while (vn && bialy(val[vn - 1])) --vn;   // spacje po wartosci (przed '#' albo przed CRLF)
            Blad b = Blad::OK;
            switch (idx) {
                case 0: b = Szczegoly::klucz_kontener(val, vn, &d); break;
                case 1: b = Szczegoly::klucz_id(val, vn, &d); break;
                case 2: b = Szczegoly::klucz_tier(val, vn, &d); break;
                case 3: b = Szczegoly::klucz_sciezka(val, vn, d.uruchom, sizeof(d.uruchom), true); break;
                case 4: b = Szczegoly::klucz_sciezka(val, vn, d.host, sizeof(d.host), false); break;
                case 5: b = Szczegoly::klucz_skala(val, vn, &d); break;
                case 6: b = Szczegoly::klucz_warstwy(val, vn, &d); break;
                case 7: b = Szczegoly::klucz_mapowania(val, vn, &d); break;
                case 8: b = Szczegoly::klucz_limity(val, vn, &d); break;
                case 9: b = Szczegoly::klucz_zaleznosci(val, vn, &d); break;
                default: b = Blad::NieznanyKlucz; break;
            }
            if (b != Blad::OK) {
                if (linia) *linia = numer;
                *out = Dane{};
                return b;
            }
        }
        poz = koniec + 1;
        ++numer;
    }

    // Klucze wymagane i spojnosc z tierem (N1: tier okresla, co musi byc).
    if (!(widziane & (1u << 0)) || d.wersja_pliku != WERSJA_PLIKU) { *out = Dane{}; return Blad::Polityka; }
    if (!(widziane & (1u << 1)) || d.id[0] == '\0') { *out = Dane{}; return Blad::Id; }
    if (!(widziane & (1u << 2))) { *out = Dane{}; return Blad::Polityka; }
    if (!(widziane & (1u << 3)) || d.uruchom[0] == '\0') { *out = Dane{}; return Blad::Sciezka; }
    if (!(widziane & (1u << 6))) { *out = Dane{}; return Blad::Polityka; }
    if (!(widziane & (1u << 7))) { *out = Dane{}; return Blad::Polityka; }
    if (d.warstwy == 0 || (d.warstwy & ~WARSTWA_WSZYSTKIE)) { *out = Dane{}; return Blad::Warstwa; }
    if (!(d.warstwy & WARSTWA_APP)) { *out = Dane{}; return Blad::Warstwa; }   // bez warstwy app nie ma co uruchomic

    const bool ma_hosta = d.host[0] != '\0';
    if (d.tier == Tier::Natywny) {
        // Tier N: proces kontenera JEST aplikacja (N1) - posrednik nie istnieje i nie moze byc zadeklarowany.
        if (ma_hosta) { *out = Dane{}; return Blad::Polityka; }
    } else if (d.tier == Tier::Strumien) {
        if (!ma_hosta) { *out = Dane{}; return Blad::Polityka; }        // bez hosta nie ma wlasciciela warstwy
        if (!(widziane & (1u << 5))) { *out = Dane{}; return Blad::Skala; }   // kontrakt ostrosci obligatoryjny
    } else {
        if (!ma_hosta) { *out = Dane{}; return Blad::Polityka; }
        if (!(widziane & (1u << 5))) { *out = Dane{}; return Blad::Skala; }
    }

    // Laczna sciezka startowa (przedrostek zalezy od id) - patrz miesci_sie_w_limitcie_startu().
    if (!miesci_sie_w_limitcie_startu(d.id, d.uruchom)) { *out = Dane{}; return Blad::Sciezka; }
    if (ma_hosta && !miesci_sie_w_limitcie_startu(d.id, d.host)) { *out = Dane{}; return Blad::Sciezka; }

    *out = d;
    return Blad::OK;
}

inline const char* opis(Blad b) {
    switch (b) {
        case Blad::OK: return "ok";
        case Blad::Pusty: return "pusty lub null";
        case Blad::ZaDuzy: return "powyzej limitu rozmiaru";
        case Blad::Skladnia: return "skladnia wiersza";
        case Blad::NieznanyKlucz: return "nieznany klucz";
        case Blad::DuplikatKlucza: return "duplikat klucza";
        case Blad::Id: return "nieprawidlowe id";
        case Blad::Tier: return "nieznany tier";
        case Blad::Sciezka: return "sciezka startowa poza dozwolona";
        case Blad::Skala: return "skala_logiczna poza zakresem";
        case Blad::Warstwa: return "nieznana warstwa";
        case Blad::Mapowanie: return "nieprawidlowe mapowanie";
        case Blad::Limity: return "nieprawidlowe limity";
        case Blad::Zaleznosc: return "nieprawidlowa zaleznosc";
        case Blad::Polityka: return "sprzecznosc z tierem lub brak wymaganych kluczy";
    }
    return "?";
}

} // namespace KontenerManifest
