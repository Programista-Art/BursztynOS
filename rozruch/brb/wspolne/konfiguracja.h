/*
 * BRB - parser konfiguracji BRB.CFG: pelna gramatyka (Faza 6, docs/brb/specyfikacja-techniczna.md 8) oraz zgodny
 * podzbior Fazy 5. Jeden modul, wspolne pomocniki i ta sama polityka parametrow/modulow dla obu formatow.
 *
 * Plik: \EFI\BURSZTYN\BRB.CFG na woluminie, z ktorego uruchomiono BRB. Wykrycie formatu po pierwszym wierszu
 * niebedacym komentarzem: "[globalne]" -> pelna gramatyka; "wersja = 1" -> podzbior Fazy 5 (jeden wpis, sciezki '\boot\').
 * Brak pliku albo JAKIKOLWIEK blad -> konfiguracja wbudowana (zachowanie Fazy 5) z jawnym wpisem w logu; nigdy stan
 * czesciowy. Brak pliku i plik bledny sa rozroznialne (osobne komunikaty BRB).
 *
 * Pelna gramatyka (docs/brb/faza-6-pelne-srodowisko-live.md, "Gramatyka BRB.CFG"):
 *   UTF-8 bez BOM (UTF-8 spoza ASCII wylacznie w wartosci `nazwa`), <= 16 KiB, wiersze <= 256 B, LF albo CRLF;
 *   '#' na poczatku wiersza (po spacjach) = komentarz; puste wiersze ignorowane;
 *   [globalne] dokladnie raz i jako pierwsza sekcja; [wpis] 1..16;
 *   klucz = wartosc; klucze [a-z_]; wartosc bez spacji brzegowych albo w cudzyslowach "..." (bez '"' w srodku,
 *   bez sekwencji ucieczki); znak '#' w wartosci niecytowanej = blad (niejednoznacznosc z komentarzem);
 *   globalne: wersja_formatu=1 (wymagane), domyslny (nazwa albo 1..16, domyslnie 1), limit_czasu 0..30 (3),
 *             grafika SZERxWYS z listy jadra albo auto (1280x720), tekst_ascii tak|nie (nie), port_szeregowy tak|nie (tak),
 *             interfejs tekst|grafika|auto (tekst) - wyglad menu; grafika i auto wracaja do tekstu, gdy ekran sie nie nadaje;
 *   wpis: nazwa (wymagana, <= 64 znaki UTF-8), rodzaj system|instalator|diagnostyczny|uruchom_ponownie|wylacz
 *         (awaryjny - odrzucany do decyzji P-07; diagnostyczny - wylacznie w wariancie BRB_KONFIGURACJA_DIAGNOSTYCZNA),
 *         jadro (sciezka ISO 9660 '/', wymagana dla system/instalator/diagnostyczny, zakazana dla akcji),
 *         parametry (lista dozwolonych parametrow jadra - nie sam prefiks bursztyn.), modul (<= MODULY_MAKS,
 *         "sciezka etykieta [opcjonalny]"), slot - odrzucany (system zainstalowany: Faza 8).
 * Polityka: parametry z listy dozwolonych (nazwa i wartosc dokladnie, wg rodzaju wpisu); bursztyn.install=1 wymagany
 * w instalatorze i zakazany gdzie indziej; moduly opcjonalne wylacznie zdjecia.pak / muzyka.pak / test8k.bmp; wpisy
 * system/instalator musza zawierac wymagane zasoby Live (tapety.pak, bsf-settings, >= 1 czcionka bsf/), instalator
 * dodatkowo installer.efi i installer.kernel - poprawna skladniowo konfiguracja nie moze ich pominac ani oslabic.
 */
#ifndef BRB_KONFIGURACJA_H
#define BRB_KONFIGURACJA_H

#include <stdint.h>

#include "moduly_rozruchu.h"

namespace brb {

// JEDYNE zrodlo limitu pliku BRB.CFG: czytnik UEFI (wczytaj_plik_konfiguracji), parser, generator, walidator ISO i
// narzedzia hosta biora go stad (skrypty odczytuja te linie). To rozmiar PLIKU, nie pojemnosc bufora: bufor to pelne
// strony z AllocatePages, a parser dostaje dlugosc i nigdy nie szuka konczacego NUL, wiec 16384 B jest dozwolone.
constexpr uint32_t CFG_MAKS_ROZMIAR_PLIKU = 16384;

// Podzbior Fazy 5 (starszy format, jeden wpis): wlasny, ciasniejszy limit gramatyki sprawdzany tylko przez parser.
constexpr uint32_t CFG_FAZA5_MAKS_ROZMIAR = 4096;
constexpr uint32_t CFG_MAKS_WIERSZ = 255;
constexpr uint32_t CFG_MAKS_SCIEZKA = 96;           // sciezki '\boot\...' (SFS)
constexpr uint32_t CFG_MAKS_LINIA = 255;
constexpr uint32_t CFG_MAKS_PARAMETRY = 16;
constexpr uint32_t CFG_MAKS_TYTUL = 47;
constexpr uint32_t CFG_MAKS_WARTOSC_PARAMETRU = 32;
constexpr uint32_t CFG_WERSJA = 1;
constexpr uint32_t LICZBA_MODULOW_FAZY5 = 8;           // limit podzbioru Fazy 5 (bez zmian)
// Pelna gramatyka (Faza 6).
constexpr uint32_t CFG_PELNY_MAKS_WIERSZ = 256;
constexpr uint32_t CFG_MAKS_WPISOW = 16;
constexpr uint32_t CFG_MAKS_NAZWA_ZNAKI = 64;
constexpr uint32_t CFG_MAKS_NAZWA_B = 192;          // 64 znaki UTF-8 PL (<= 3 B/znak)
constexpr uint32_t CFG_MAKS_SCIEZKA_ISO = 128;
constexpr uint32_t CFG_MAKS_PARAMETRY_B = 1023;     // spec. <= 1024; 1023 + NUL = tag MB2 (MB2_MAKS_LINIA)
constexpr uint32_t CFG_MAKS_LIMIT_CZASU = 30;

constexpr const char16_t* SCIEZKA_KONFIGURACJI = u"\\EFI\\BURSZTYN\\BRB.CFG";
constexpr const char* SCIEZKA_KONFIGURACJI_ASCII = "\\EFI\\BURSZTYN\\BRB.CFG";

enum class BladKonfiguracji : uint8_t {
    Brak = 0,
    Pusta,
    ZaDuza,
    ZnakNiedozwolony,
    ZaDlugiWiersz,
    BrakRownosci,
    KluczNiepoprawny,
    NieznanyKlucz,
    PowtorzonyKlucz,
    PustaWartosc,
    WersjaNiePierwsza,
    ZlaWersja,
    TytulNiepoprawny,
    SciezkaNiepoprawna,
    BrakJadra,
    ModulNiepoprawny,
    ZaDuzoModulow,
    EtykietaNiepoprawna,
    EtykietaPowtorzona,
    LiniaZaDluga,
    ParametrNiedozwolony,
    ZaDuzoParametrow,
    ParametrPowtorzony,
    // Faza 6
    Utf8Niepoprawny,
    SekcjaNiepoprawna,
    BrakSekcjiGlobalnej,
    ZaDuzoWpisow,
    BrakWpisow,
    RodzajNiepoprawny,
    RodzajNieobslugiwany,
    BrakWymaganegoPola,
    PoleZakazane,
    WartoscPozaZakresem,
    CudzyslowNiepoprawny,
    DomyslnyNiepoprawny,
    NazwaNiepoprawna,
    NazwaPowtorzona,
    ModulPolityka,          // modul wymagany oznaczony jako opcjonalny / brak wymaganego zasobu wpisu
#if defined(BRB_ZAINSTALOWANY_8R0)
    // Eksperymentalna Faza 8-R0 (wylacznie wariant BRB_ZAINSTALOWANY_8R0)
    GuidNiepoprawny,
    SkrotNiepoprawny,
#endif
};

enum class RodzajWpisu : uint8_t {
    System = 0, Instalator, Diagnostyczny, UruchomPonownie, Wylacz,
#if defined(BRB_ZAINSTALOWANY_8R0)
    Zainstalowany,   // 8-R0: system zainstalowany z dysku celu (GUID), jadro \\boot\\jadro_{a,b}.bin ze skrotem
#endif
};
enum class InterfejsMenu : uint8_t { Tekst = 0, Grafika, Auto };   // 0 = domyslny we wszystkich formatach
enum class FormatKonfiguracji : uint8_t { Wbudowana = 0, Faza5, Pelny };

struct ModulKonfiguracji {
    char sciezka[CFG_MAKS_SCIEZKA_ISO + 1];
    char16_t sciezka16[CFG_MAKS_SCIEZKA_ISO + 1];   // tylko sciezki SFS (Faza 5); dla ISO - kopia ASCII
    char etykieta[MODUL_MAKS_ETYKIETA + 1];
    bool wymagany;
};

struct WpisKonfiguracji {
    char nazwa[CFG_MAKS_NAZWA_B + 1];
    RodzajWpisu rodzaj;
    char jadro[CFG_MAKS_SCIEZKA_ISO + 1];
    char16_t jadro16[CFG_MAKS_SCIEZKA_ISO + 1];
    char linia[CFG_MAKS_PARAMETRY_B + 1];
    uint32_t liczba_parametrow;
    uint32_t liczba_modulow;
    ModulKonfiguracji moduly[MODULY_MAKS];
#if defined(BRB_ZAINSTALOWANY_8R0)
    // 8-R0 (rodzaj = zainstalowany): identyfikatory celu w postaci dyskowej GPT i przypiete skroty jader slotow.
    uint8_t cel_dysk[16];
    uint8_t cel_esp[16];
    uint8_t cel_bsp[16];
    uint8_t sha256_slotu[2][32];
    bool sha256_jest[2];
#endif
};

// Struktura zawiera wskazniki do wlasnych pol (opisy[]) - nie kopiowac; po przeniesieniu: uzupelnij_opisy().
struct KonfiguracjaBrb {
    uint32_t wersja;
    bool wbudowana;
    FormatKonfiguracji format;
    // globalne
    uint32_t limit_czasu;
    uint32_t domyslny;                    // indeks od 0
    uint32_t grafika_szer, grafika_wys;   // 0 = auto (preferencje BRB)
    bool tekst_ascii;
    bool port_szeregowy;
    InterfejsMenu interfejs;
    uint32_t liczba_wpisow;
    WpisKonfiguracji wpisy[CFG_MAKS_WPISOW];
    // Widok WYBRANEGO wpisu (zgodnosc z Faza 5 i faza 4B): wypelniany przez wybierz_wpis().
    uint32_t wybrany;
    RodzajWpisu rodzaj;
    bool zrodlo_iso;                      // sciezki '/' -> czytnik ISO 9660 nosnika nadrzednego; '\' -> SFS
    char tytul[CFG_MAKS_NAZWA_B + 1];
    char jadro[CFG_MAKS_SCIEZKA_ISO + 1];
    char16_t jadro16[CFG_MAKS_SCIEZKA_ISO + 1];
    char linia[CFG_MAKS_PARAMETRY_B + 1];
    uint32_t liczba_parametrow;
    uint32_t liczba_modulow;
    ModulKonfiguracji moduly[MODULY_MAKS];
    OpisModulu opisy[MODULY_MAKS];
};

struct WynikKonfiguracji {
    BladKonfiguracji blad;
    uint32_t wiersz;
};

WynikKonfiguracji parsuj_konfiguracje(const uint8_t* dane, uint64_t rozmiar, KonfiguracjaBrb* wy);
void konfiguracja_wbudowana(KonfiguracjaBrb* wy);
bool wybierz_wpis(KonfiguracjaBrb* k, uint32_t indeks);   // false: indeks poza zakresem (widok bez zmian)
void uzupelnij_opisy(KonfiguracjaBrb* k);
const char* opis_bledu_konfiguracji(BladKonfiguracji b);
const char* nazwa_rodzaju(RodzajWpisu r);
bool wpis_uruchamia_jadro(RodzajWpisu r);
#if defined(BRB_ZAINSTALOWANY_8R0)
// 8-R0: slot z parametru bursztyn.slot w (zwalidowanej) linii polecen: -1 = brak, 0 = A, 1 = B.
int slot_w_linii(const char* linia);
#endif

}  // namespace brb

#endif
