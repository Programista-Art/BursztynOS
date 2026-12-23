/*
 * BRB - Faza 4B: polityka modulow rozruchu (zbior minimalny dla pierwszego eksperymentalnego rozruchu natywnego).
 *
 * Audyt konsumentow (docs/brb/faza-4b-informacje-rozruchowe.md §2): zaden modul nie jest wymagany przez JADRO do
 * startu - tapety.pak (jadro/gui/tapety.cpp: magic BTPK1, brak = tlo jednolite), test8k.bmp (kernel.cpp,
 * tylko testy), bsf-settings (kernel.cpp, opcjonalny), installer.efi/installer.kernel (tryb instalatora - poza
 * zakresem 4B). Domyslny wpis produkcyjny grub.cfg ("Bursztyn OS", Makefile) laduje WYLACZNIE tapety.pak - BRB
 * odwzorowuje ten zestaw (bez usuwania zasobow) i traktuje tapety.pak jako wymagany przez polityke BRB.
 * Sciezki: /boot/tapety.pak i /boot/test8k.bmp - jak w ISO (Makefile: ISO_DIR/boot). Tylko wolumin BRB.
 *
 * Etykiety = lancuch tagu MB2 typu 3 (konsumenci szukaja go tekst_rowny/tekst_zawiera): ASCII 0x21..0x7E,
 * 1..63 znakow, bez duplikatow. Limity: <= 8 modulow, pojedynczy <= 64 MiB, lacznie <= 128 MiB (adapter jadra
 * pomija > 256 MiB - D-01). Adresy < 4 GiB: tag 3 ma pola 32-bit (mod_start, mod_end), koniec reprezentowalny.
 */
#ifndef BRB_MODULY_ROZRUCHU_H
#define BRB_MODULY_ROZRUCHU_H

#include <stdint.h>

namespace brb {

// Faza 6: 8 -> 32 (pelny zestaw Live: 17 modulow, instalator: 19). Uzasadnienie pojemnosci
// (docs/brb/faza-6-pelne-srodowisko-live.md, "Pojemnosci"): kontrakt jadra KontraktV1 ma MAKS_ZAKRESOW = 64, a zakresy
// bazowe (obraz, informacje, tablice, kontrakt, stos, kod, GDT/IDT/IST, framebuffer) to <= 12 -> 32 + 12 = 44 <= 64;
// tag MB2 typu 3 <= 16 + 64 B -> 32 moduly <= 2,5 KiB w 64 KiB MBI; rejestr zasobow BRB i weryfikator tablic podniesione
// odpowiednio (rejestr_zasobow.h, weryfikacja_tablic.h); suma modulow nadal <= MODULY_MAKS_LACZNIE.
constexpr uint32_t MODULY_MAKS = 32;
constexpr uint64_t MODUL_MAKS_ROZMIAR = 64ULL * 1024 * 1024;
constexpr uint64_t MODULY_MAKS_LACZNIE = 128ULL * 1024 * 1024;
constexpr uint32_t MODUL_MAKS_ETYKIETA = 63;
constexpr uint64_t MODUL_LIMIT_ADRESU = 0xFFFFF000ULL;   // koniec (wylacznie) musi zmiescic sie w 32 bitach

struct OpisModulu {
    const char16_t* sciezka;     // sciezka UEFI na woluminie BRB
    const char* sciezka_ascii;   // do logu
    const char* etykieta;        // lancuch tagu MB2 typu 3
    bool wymagany;
};

// Profil produkcyjny (domyslny): wpis "Bursztyn OS" produkcyjnego grub.cfg + opcjonalny zasob testowy.
extern const OpisModulu MODULY_DOMYSLNE[2];
constexpr uint32_t LICZBA_MODULOW_DOMYSLNYCH = 2;
// Profil minimalny (wylacznie wariant diagnostyczny BRB_PROFIL_MINIMALNY): tapety.pak opcjonalny - jadro startuje
// bez niego (tapety.cpp: tlo jednolite). Nie usuwa zasobow z profilu produkcyjnego.
extern const OpisModulu MODULY_MINIMALNE[2];
constexpr uint32_t LICZBA_MODULOW_MINIMALNYCH = 2;

enum class BladModulu : uint8_t {
    Brak = 0,
    ZaDuzoModulow,
    EtykietaNiepoprawna,
    EtykietaPowtorzona,
    ZaDuzy,                 // pojedynczy > MODUL_MAKS_ROZMIAR
    ZaDuzoLacznie,
    PustyModul,
    AdresNiereprezentowalny,  // koniec > 32 bity
    BrakWymaganego,
    Odczyt,                 // blad warstwy plikow (szczegol: BladPliku)
    Alokacja,
    Kolizja,                // przydzial koliduje z zywym zasobem
    CienOkna,               // modul lezy fizycznie pod VA okna jadra (konsument czyta PA-jako-wskaznik)
    MagicNiepoprawny,       // tapety.pak bez naglowka BTPK1 (konsument by go pominal)
};

struct ZaladowanyModul {
    uint64_t adres;
    uint64_t rozmiar;        // bajty pliku
    uint64_t strony;
    const char* etykieta;
    // FNV-1a 64 zaladowanych bajtow: WYLACZNIE identyfikacja diagnostyczna (porownanie z plikiem w raporcie).
    // Nie zastepuje weryfikacji bajtowej, SHA-256, podpisu ani uwierzytelnienia (przyszly podpisany manifest -
    // bezpieczenstwo.md §5.1 / Faza 13).
    uint64_t odcisk;
};

bool etykieta_poprawna(const char* e);
// Walidacja calej tablicy opisow (liczba, etykiety, duplikaty) - przed jakimkolwiek odczytem.
BladModulu waliduj_opisy(const OpisModulu* opisy, uint32_t liczba);
// Kontrola zaladowanego modulu wzgledem limitow (rozmiar, suma, adres, cien okna VA jadra).
BladModulu waliduj_zaladowany(uint64_t adres, uint64_t rozmiar, uint64_t suma_dotad, uint64_t okno_va, uint64_t okno_dl);
// Kontrola tresci zalezna od etykiety (tapety.pak: magic BTPK1 jak znajdz_modul_tapet w jadrze).
BladModulu waliduj_tresc(const char* etykieta, const uint8_t* dane, uint64_t rozmiar);
const char* opis_bledu_modulu(BladModulu b);
uint64_t odcisk_fnv1a64(const uint8_t* dane, uint64_t n);

}  // namespace brb

#endif
