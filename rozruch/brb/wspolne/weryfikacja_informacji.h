/*
 * BRB - Faza 4B: NIEZALEZNA weryfikacja struktury informacji rozruchu (MBI) wzgledem danych zrodlowych.
 *
 * Niezaleznosc od serializatora (informacje_mb2.cpp) i normalizatora (mapa_normalizowana.cpp): wlasny parser
 * tagow, wlasna tabela "typ EFI -> typ MB2", porownanie z SUROWYMI deskryptorami firmware (bez normalizacji),
 * z bajtami RSDP przeczytanymi ponownie z pamieci firmware, z trybem GOP zgloszonym przez firmware i z rejestrem
 * wlasnosci. Odrzuca: zly total_size/reserved, tag nie na granicy 8 B, tag wychodzacy poza strukture, brak albo
 * zly tag 0, bajty po tagu 0, nieznany typ tagu, duplikat tagu jednokrotnego (1, 2, 6, 8, 12, 14, 15, 21),
 * lancuch bez NUL albo spoza ASCII, niezerowe dopelnienie, modul niezgodny z oczekiwaniem, wpis mapy
 * nieposortowany/nakladajacy sie/pusty/typ spoza 1..5, rozbieznosc typu dowolnego bajtu z deskryptorem firmware,
 * zasob wlasny poza typem 1, NVS innym niz typ 4, framebuffer niezgodny z GOP, kopie RSDP z bledna suma albo
 * rozne od oryginalu, tag 21 rozny od bazy podkladu.
 */
#ifndef BRB_WERYFIKACJA_INFORMACJI_H
#define BRB_WERYFIKACJA_INFORMACJI_H

#include <stdint.h>

namespace brb {

struct ModulOczekiwany {
    uint64_t poczatek;
    uint64_t koniec;
    const char* etykieta;
};

struct ZakresWlasny {
    uint64_t pa;
    uint64_t dlugosc;
};

struct OczekiwaniaInformacji {
    // Surowa migawka firmware (te same bajty, ktore znormalizowano).
    const uint8_t* mapa_firmware;
    uint64_t rozmiar_mapy_firmware;
    uint64_t krok_deskryptora;
    const char* linia_polecen;
    const char* nazwa;
    uint64_t baza_podkladu;
    const ModulOczekiwany* moduly;
    uint32_t liczba_modulow;
    // GOP - wartosci zgloszone przez firmware (Mode/Info) po wyborze trybu.
    uint64_t fb_adres;
    uint64_t fb_rozmiar_firmware;
    uint32_t fb_piksele_na_linie;
    uint32_t fb_szerokosc;
    uint32_t fb_wysokosc;
    // RSDP - bajty ponownie przeczytane z oryginalu (nullptr = brak tagow ACPI oczekiwany).
    const uint8_t* rsdp;
    uint32_t rsdp_dlugosc;
    uint8_t rsdp_rewizja;
    uint64_t tablica_systemowa;   // 0 = tag 12 nieoczekiwany
    const ZakresWlasny* wlasne;   // zasoby, ktore jadro przejmuje (musza byc typem 1)
    uint32_t liczba_wlasnych;
};

enum class BladWeryfikacjiInformacji : uint8_t {
    Brak = 0,
    BrakDanych,
    Naglowek,
    TagNiewyrownany,
    TagPozaStruktura,
    BrakKonca,
    DaneZaKoncem,
    TagNieznany,
    TagPowtorzony,
    TagZlyRozmiar,
    Lancuch,
    Dopelnienie,
    LiniaNiezgodna,
    NazwaNiezgodna,
    ModulNiezgodny,
    MapaNiepoprawna,
    MapaNiezgodnaZFirmware,
    MapaPokrywaLuke,
    ZasobPozaRam,
    FramebufferNiezgodny,
    AcpiNiezgodne,
    Efi64Niezgodny,
    BazaNiezgodna,
    BrakWymaganegoTagu,
};

struct RaportWeryfikacjiInformacji {
    uint32_t tagi;
    uint32_t wpisy_mapy;
    uint32_t moduly;
    uint32_t deskryptory_sprawdzone;
    uint64_t bajty_porownane_z_firmware;
    uint32_t przesuniecie_bledu;
    uint64_t adres_bledu;
};

BladWeryfikacjiInformacji weryfikuj_informacje(const uint8_t* mbi, uint64_t dostepne, const OczekiwaniaInformacji& o,
                                               RaportWeryfikacjiInformacji* r);
const char* opis_bledu_weryfikacji_informacji(BladWeryfikacjiInformacji b);

}  // namespace brb

#endif
