/*
 * BRB - Faza 6: oryginalny, tylko-do-odczytu czytnik ISO 9660 (ECMA-119, 4. wyd.), niezalezny od platformy.
 *
 * Dostep do nosnika WYLACZNIE przez wywolanie zwrotne UrzadzenieIso::czytaj (sektory logiczne 2048 B); adapter UEFI
 * (uefi/blok_iso.cpp) tlumaczy je na bloki urzadzenia nadrzednego. Kod nie alokuje pamieci i nie uzywa rekurencji.
 *
 * Obslugiwany podzbior (docs/brb/faza-6-pelne-srodowisko-live.md, "Podzbior ISO 9660"):
 *   - deskryptory od sektora 16: Boot Record (0) - akceptowany, PVD (1) - dokladnie jeden, pierwszy wsrod typow 1/2,
 *     SVD (2, np. Joliet) - ignorowany (czytamy przestrzen podstawowa), Partition (3) i typy 4..254 - odrzucane,
 *     terminator (255) wymagany w <= ISO_MAKS_DESKRYPTOROW;
 *   - rozmiar bloku logicznego = 2048 (inne odrzucane), pola dwukierunkowe (LE/BE) musza byc zgodne;
 *   - rekordy katalogow: bez rozszerzonych atrybutow (dlugosc EAR = 0), bez przeplotu (unit size = gap = 0),
 *     numer woluminu 1, bez multi-extent (flaga 0x80 -> odrzucenie) i bez plikow skojarzonych (0x04 -> odrzucenie),
 *     rekord nie moze przekraczac granicy sektora; pierwsze dwa rekordy = '.' (extent = wlasny katalog) i '..';
 *   - identyfikatory: katalogi [A-Z0-9_]{1,31}; pliki [A-Z0-9_]* '.' [A-Z0-9_]* (lacznie <= 31, co najmniej jeden
 *     znak) z opcjonalnym ';' + wersja 1..32767; porownanie ze skladnikiem sciezki BEZ rozrozniania wielkosci liter
 *     ASCII; dwa rekordy pasujace do tego samego skladnika (np. wersje ;1 i ;2, plik i katalog) = niejednoznacznosc;
 *   - pola System Use (Rock Ridge/SUSP) sa ignorowane - liczy sie wylacznie nazwa podstawowa;
 *   - sciezka: '/' + skladniki rozdzielone '/', <= ISO_MAKS_SCIEZKA B, glebokosc <= ISO_MAKS_GLEBOKOSC,
 *     bez pustych skladnikow, '.' i '..';
 *   - extent: lba >= 16 i lba + ceil(rozmiar/2048) <= rozmiar woluminu (arytmetyka sprawdzana), wolumin <= nosnik.
 */
#ifndef BRB_ISO9660_H
#define BRB_ISO9660_H

#include <stdint.h>

namespace brb {

constexpr uint32_t ISO_SEKTOR = 2048;
constexpr uint32_t ISO_PIERWSZY_DESKRYPTOR = 16;
constexpr uint32_t ISO_MAKS_DESKRYPTOROW = 32;
constexpr uint32_t ISO_MAKS_GLEBOKOSC = 8;
constexpr uint32_t ISO_MAKS_SCIEZKA = 128;
constexpr uint32_t ISO_MAKS_SKLADNIK = 31;
constexpr uint32_t ISO_MAKS_KATALOG = 512 * ISO_SEKTOR;     // 1 MiB na katalog (ograniczenie przejscia)

enum class BladIso : uint8_t {
    Brak = 0,
    Odczyt,                 // blad urzadzenia (szczegol u adaptera)
    ZaMalyNosnik,
    DeskryptorNiepoprawny,  // brak CD001 / zla wersja / typ odrzucany
    BrakPvd,
    PvdPowtorzony,
    BrakTerminatora,
    RozmiarBloku,
    RozmiarWoluminu,        // 0, < 18 albo > nosnik
    PoleDwukierunkowe,      // LE != BE
    RekordNiepoprawny,      // dlugosc, nazwa, EAR, numer woluminu
    RekordPrzekraczaSektor,
    BrakKropek,             // brak rekordow '.'/'..' albo '.' wskazuje inny katalog
    Przeplot,
    MultiExtent,
    PlikSkojarzony,
    IdentyfikatorNiepoprawny,
    NazwaNiejednoznaczna,
    ZakresPozaWoluminem,
    Przepelnienie,
    KatalogZaDuzy,
    SciezkaNiepoprawna,
    ZbytGleboko,
    NieZnaleziono,
    NieKatalog,
    NieZwyklyPlik,
    BuforZaMaly,
};

struct UrzadzenieIso {
    void* kontekst;
    // Odczyt `sektory` sektorow logicznych 2048 B od `lba` do `bufor` (pojemnosc >= sektory*2048). 0 = sukces.
    BladIso (*czytaj)(void* kontekst, uint64_t lba, uint32_t sektory, uint8_t* bufor);
    uint64_t sektory_nosnika;     // rozmiar nosnika w sektorach 2048 B (z LastBlock urzadzenia)
};

struct WoluminIso {
    UrzadzenieIso u;
    uint64_t sektory_woluminu;
    uint32_t korzen_lba;
    uint32_t korzen_rozmiar;
};

struct PlikIso {
    uint32_t lba;
    uint32_t rozmiar;
    bool katalog;
};

// bufor_sektora: 2048 B roboczych (wywolujacy). Waliduje deskryptory i PVD.
BladIso iso_otworz(const UrzadzenieIso& u, uint8_t* bufor_sektora, WoluminIso* wy);
// Wyszukanie sciezki ("/BOOT/SYSTEM_OPERACYJNY.BIN"). Zwraca zwykly plik albo NieZwyklyPlik dla katalogu.
BladIso iso_znajdz(const WoluminIso& w, const char* sciezka, uint8_t* bufor_sektora, PlikIso* wy);
// Odczyt calego pliku do bufora (pojemnosc >= rozmiar zaokraglony w gore do 2048). Ogon ostatniego sektora - zera.
BladIso iso_czytaj(const WoluminIso& w, const PlikIso& p, uint8_t* bufor, uint64_t pojemnosc);
// Walidacja skladni sciezki (bez dostepu do nosnika) - wspolna z parserem BRB.CFG.
bool iso_sciezka_poprawna(const char* s, uint32_t n);
const char* opis_bledu_iso(BladIso b);

}  // namespace brb

#endif
