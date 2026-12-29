/*
 * BRB - czyste (bez firmware) elementy rozruchu ZAINSTALOWANEGO systemu: z dysku startowego (program produkcyjny)
 * i z osobnego nosnika (historyczny wariant 8-R0). Wspolne dla obrazu UEFI i testow hosta.
 *
 *   - GUID tekstowy (8-4-4-4-12, male litery hex) <-> postac dyskowa GPT (pierwsze trzy pola little-endian);
 *   - skrot SHA-256 zapisany jako 64 male litery hex (zerowy skrot odrzucany);
 *   - naglowek GPT (UEFI 2.10 5.3.2) i tablica wpisow (5.3.3): sygnatura, rewizja 1.0, rozmiar naglowka, CRC32
 *     naglowka i tablicy, MyLBA == 1, AlternateLBA == ostatni blok, zakres uzytkowy, wpisy 128 B, <= 128 wpisow,
 *     tablica miedzy naglowkiem a pierwszym blokiem uzytkowym; WYLACZNIE odczyt, zadnej naprawy;
 *   - partycje celu po UNIKALNYCH GUID z konfiguracji: dokladnie jeden wpis ESP (typ C12A7328-...) i jeden BSP2
 *     (typ B21FE73C-...), w zakresie uzytkowym, bez nakladania sie z jakimkolwiek wpisem, bez duplikatow GUID,
 *     sektory stanu rozruchu LBA 2046/2047 poza kazda partycja;
 *   - stan rozruchu (jadro/aktualizacja/aktualizacja_rozruch.h - ta sama walidacja rekordu i wybor kopii) w trybie
 *     TYLKO DO ODCZYTU: rownej generacji z roznymi bajtami nie rozstrzygamy (niejednoznacznosc), slot oczekujacy
 *     (aktywacja, licznik prob, rollback) jest NIEOBSLUGIWANY - odmowa zamiast wyboru A;
 *   - sciezka urzadzenia (UEFI 10.3): ograniczony spacer, porownanie prefiksow, wezel Media/Hard Drive (4/1, 42 B)
 *     z podpisem GUID partycji GPT.
 */
#ifndef BRB_ZAINSTALOWANY_H
#define BRB_ZAINSTALOWANY_H

#include <stddef.h>
#include <stdint.h>

#include "../../../jadro/aktualizacja/aktualizacja_rozruch.h"

namespace brb {

constexpr uint32_t GUID_B = 16;
constexpr uint32_t GUID_TEKST = 36;
constexpr uint32_t SKROT_B = 32;
constexpr uint32_t SKROT_TEKST = 64;

struct Guid {
    uint8_t b[GUID_B];   // kolejnosc bajtow jak na dysku (GPT) i w wezle Media/HD
};

bool guid_z_tekstu(const char* s, uint32_t n, Guid* wy);   // false: format, wielkie litery albo GUID zerowy
void guid_na_tekst(const Guid& g, char wy[GUID_TEKST + 1]);
bool guid_rowne(const Guid& a, const Guid& b);
bool guid_zerowy(const Guid& g);
bool skrot_z_tekstu(const char* s, uint32_t n, uint8_t wy[SKROT_B]);   // false: format albo skrot zerowy

extern const Guid GUID_TYP_ESP;   // C12A7328-F81F-11D2-BA4B-00A0C93EC93B
extern const Guid GUID_TYP_BSP;   // B21FE73C-0414-4585-BD07-8AB4980F9C88 (partycja Bursztyn OS, instalator)

// ---- GPT -------------------------------------------------------------------------------------------------------
constexpr uint32_t GPT_BLOK = 512;              // wylacznie sektory 512 B (4Kn nieobslugiwane)
constexpr uint32_t GPT_WPIS = 128;
constexpr uint32_t GPT_MAKS_WPISOW = 128;
constexpr uint32_t GPT_MAKS_TABLICA = GPT_WPIS * GPT_MAKS_WPISOW;   // 16 KiB
constexpr uint64_t LBA_STANU_0 = 2046;
constexpr uint64_t LBA_STANU_1 = 2047;

enum class BladGpt : uint8_t {
    Brak = 0,
    RozmiarBloku,
    ZaMalyDysk,
    Sygnatura,
    Rewizja,
    RozmiarNaglowka,
    Zarezerwowane,
    CrcNaglowka,
    MyLba,
    AlternateLba,
    ZakresUzytkowy,
    TablicaWpisow,
    RozmiarWpisu,
    LiczbaWpisow,
    CrcWpisow,
    WpisNiepoprawny,        // poczatek > koniec, poza zakresem uzytkowym albo GUID unikalny zerowy
    GuidPowtorzony,         // dwa wpisy o tym samym unikalnym GUID
    Nakladanie,             // dwa wpisy nakladaja sie
    KolizjaStanu,           // partycja obejmuje LBA 2046/2047
    BrakEsp,
    BrakBsp,
    TypEsp,                 // wpis o GUID esp_guid ma typ inny niz ESP
    TypBsp,
    GuidyCeluRowne,
};

struct NaglowekGpt {
    Guid dysk;
    uint64_t pierwszy_uzytkowy;
    uint64_t ostatni_uzytkowy;
    uint64_t lba_wpisow;
    uint32_t liczba_wpisow;
    uint32_t crc_wpisow;
    uint32_t bajty_tablicy;      // liczba_wpisow * 128
    uint32_t bloki_tablicy;      // w blokach 512 B (zaokraglone w gore)
};

struct PartycjaGpt {
    uint32_t indeks;
    uint64_t pierwszy;
    uint64_t ostatni;
    Guid typ;
    Guid unikalny;
};

// sektor: blok LBA 1 (GPT_BLOK bajtow); ostatni_blok = LastBlock nosnika.
BladGpt waliduj_naglowek_gpt(const uint8_t* sektor, uint32_t rozmiar_bloku, uint64_t ostatni_blok, NaglowekGpt* wy);
// wpisy: co najmniej n.bajty_tablicy bajtow tablicy (dl = rozmiar bufora).
BladGpt znajdz_partycje_celu(const uint8_t* wpisy, uint64_t dl, const NaglowekGpt& n, const Guid& esp, const Guid& bsp,
                             PartycjaGpt* wy_esp, PartycjaGpt* wy_bsp);
const char* opis_bledu_gpt(BladGpt b);

// ---- Stan rozruchu (tylko odczyt) -----------------------------------------------------------------------------
enum class BladStanu : uint8_t {
    Brak = 0,
    ObieKopieUszkodzone,
    Niejednoznaczny,         // rowna generacja, rozne bajty - zadnego rozstrzygania na korzysc A
    SlotOczekujacy,          // slot oczekujacy A/B (aktywacja/licznik/rollback) - NIEOBSLUGIWANY
};

struct WynikStanu {
    BladStanu blad;
    uint8_t slot;            // 0 = A, 1 = B (gdy blad == Brak)
    uint8_t kopie_poprawne;  // bitowo: 1 = kopia LBA 2046, 2 = kopia LBA 2047
    uint64_t generacja;
};

WynikStanu rozstrzygnij_stan(const uint8_t k0[512], const uint8_t k1[512]);
const char* opis_bledu_stanu(BladStanu b);

// Wybor slotu przy aktualizacjach A/B (docs/brb/bpr-native-ab-updates.md). Ta sama walidacja i ten sam wybor kopii.
struct StanAb {
    BladStanu blad;               // Brak, ObieKopieUszkodzone albo Niejednoznaczny
    uint8_t kopie_poprawne;       // jak w WynikStanu
    uint8_t pierwsza_kopia;       // ktora kopie nadpisac najpierw: uszkodzona albo starsza (0 / 1)
    uint8_t kandydat;             // slot oczekujacy z niewykorzystana proba, inaczej BURSZTYN_SLOT_NIEZNANY
    bool wyczerpany;              // slot oczekujacy zuzyl probe i nie zostal potwierdzony
    bursztyn_rozruch_stan stan;   // wybrana kopia
};
StanAb rozstrzygnij_ab(const uint8_t k0[512], const uint8_t k1[512]);

// ---- Sciezka urzadzenia ---------------------------------------------------------------------------------------
constexpr uint32_t DP_MAKS_WEZLOW = 32;
constexpr uint32_t DP_MAKS_DLUGOSC = 1024;
constexpr uint32_t DP_HD_DLUGOSC = 42;

struct SciezkaUrzadzenia {
    uint32_t dlugosc_bez_konca;   // bajty wezlow przed wezlem konca (calej sciezki)
    uint32_t ostatni;             // przesuniecie ostatniego wezla przed koncem (~0u = pusta)
    uint32_t wezly;
};

// Ograniczony spacer: kazdy wezel >= 4 B, lacznie <= maks i <= DP_MAKS_DLUGOSC, <= DP_MAKS_WEZLOW, wymagany koniec.
bool sciezka_przejdz(const uint8_t* dp, uint32_t maks, SciezkaUrzadzenia* wy);
// Czy wezly a[0, na) sa prefiksem (w granicach wezlow) wezlow b[0, nb) - takze rowne.
bool sciezka_prefiks(const uint8_t* a, uint32_t na, const uint8_t* b, uint32_t nb);

enum class DopasowanieHd : uint8_t {
    Niepoprawna = 0,    // sciezka uszkodzona
    NieHd,              // ostatni wezel nie jest Media/HD z podpisem GUID (np. superfloppy, CD-ROM)
    InnyGuid,           // HD innej partycji
    TenGuidInnyDysk,    // HD z tym samym GUID partycji, ale prefiks urzadzenia inny niz dysk celu - niejednoznacznosc
    TenGuidInnyZakres,  // ten dysk i GUID, ale start/rozmiar niezgodne z GPT
    Pasuje,
};

// dp: sciezka uchwytu (SFS albo BlockIo partycji); dysk: wezly sciezki dysku celu bez wezla konca (dl_dysku B).
DopasowanieHd dopasuj_hd(const uint8_t* dp, uint32_t maks, const uint8_t* dysk, uint32_t dl_dysku, const Guid& g,
                         uint64_t pierwszy, uint64_t ostatni);

}  // namespace brb

#endif
