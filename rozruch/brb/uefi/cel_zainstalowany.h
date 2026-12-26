/*
 * BRB - wpis rodzaj = zainstalowany: identyfikacja dysku zainstalowanego systemu i odczyt stanu rozruchu, TYLKO
 * DO ODCZYTU. Ten sam kod w dwoch wariantach, rozniacych sie wylacznie polityka nosnika startowego:
 *   - produkcyjny brb-x64.efi: cel MUSI byc dyskiem, z ktorego wystartowal BPR, a ESP celu - partycja startowa
 *     (docs/brb/bpr-native-uefi-installation.md);
 *   - historyczny 8-R0 (BRB_ZAINSTALOWANY_8R0): BPR na OSOBNYM nosniku, dysk celu nie moze byc nosnikiem BPR.
 *
 * Identyfikacja (bez kolejnosci enumeracji, bez "pierwszego woluminu FAT", bez dopasowania po nazwie pliku):
 *   1. sciezka urzadzenia nosnika BRB (LoadedImage->DeviceHandle) - dysk, ktorego sciezka jest jej prefiksem,
 *      jest nosnikiem BRB (polityka wariantu wyzej);
 *   2. wszystkie uchwyty Block I/O calych nosnikow (!LogicalPartition, MediaPresent, blok 512 B): naglowek GPT
 *      LBA 1 sprawdzony (CRC, MyLBA, AlternateLBA, zakresy); GUID dysku == dysk_guid - DOKLADNIE jeden dysk;
 *   3. tablica wpisow GPT tego dysku (CRC): ESP (esp_guid, typ ESP) i BSP2 (bsp_guid, typ Bursztyn) dokladnie raz;
 *   4. stan LBA 2046/2047 tego dysku (ReadBlocks z MediaId) - zainstalowany.h: rozstrzygnij_stan;
 *   5. uchwyt Simple File System: ostatni wezel Media/HD z podpisem esp_guid, start/rozmiar = GPT, wezly przed nim
 *      IDENTYCZNE ze sciezka dysku celu - dokladnie jeden; HD z esp_guid na innym dysku = niejednoznacznosc;
 *   6. partycja Block I/O BSP2 (HD z bsp_guid na TYM dysku) - dokladnie jedna (para ESP/BSP2 z jednego dysku).
 * Tylko ReadBlocks (WriteBlocks/FlushBlocks nie sa wolane - w uefi_typy.h nie maja nawet typu funkcji).
 */
#ifndef BRB_UEFI_CEL_ZAINSTALOWANY_H
#define BRB_UEFI_CEL_ZAINSTALOWANY_H

#include "uefi_typy.h"
#include "../wspolne/log_szeregowy.h"
#include "../wspolne/zainstalowany.h"

// Prefiks logu wariantu (dowody 8-R0 zachowuja dawny zapis).
#if defined(BRB_ZAINSTALOWANY_8R0)
#define ZAINST_LOG "[BRB] 8R0: "
#else
#define ZAINST_LOG "[BRB] zainstalowany: "
#endif

namespace brb {

enum class BladCelu : uint8_t {
    Brak = 0,
    Firmware,            // brak uslug / protokolow firmware
    SciezkaBrb,          // sciezka urzadzenia nosnika BRB niedostepna albo uszkodzona
    BrakDysku,           // zaden dysk z GPT o dysk_guid
    WieleDyskow,         // > 1 dysk o dysk_guid (np. klon)
    DyskJestNosnikiemBrb,
    Gpt,                 // tablica wpisow / partycje celu (szczegol: blad_gpt)
    Odczyt,              // ReadBlocks nieudane albo zmiana nosnika
    Stan,                // stan rozruchu (szczegol: stan.blad)
    BrakEsp,             // brak uchwytu SFS ESP na dysku celu
    WieleEsp,
    EspNiejednoznaczna,  // HD esp_guid na innym dysku albo z innym zakresem
    BrakBsp,
    WieleBsp,
    BspNiejednoznaczna,
    DyskNieStartowy,     // wariant produkcyjny: dysk celu nie jest dyskiem startowym BPR
    EspNieStartowa,      // wariant produkcyjny: BPR wystartowal z innej partycji tego dysku
};

struct CelZainstalowany {
    EFI_HANDLE dysk;
    EFI_HANDLE esp_sfs;
    EFI_HANDLE bsp;
    NaglowekGpt gpt;
    PartycjaGpt esp;
    PartycjaGpt bsp_partycja;
    WynikStanu stan;
    BladGpt blad_gpt;
    uint32_t dyski_zbadane;     // cale nosniki z blokiem 512 B
    uint32_t dyski_gpt;         // z poprawnym naglowkiem GPT
};

BladCelu znajdz_cel_zainstalowany(EFI_BOOT_SERVICES* bs, EFI_HANDLE urzadzenie_brb, const Guid& dysk, const Guid& esp,
                                  const Guid& bsp, LogSzeregowy& log, CelZainstalowany* wy);
const char* opis_bledu_celu(BladCelu b);

}  // namespace brb

#endif
