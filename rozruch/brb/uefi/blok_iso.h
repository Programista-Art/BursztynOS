/*
 * BRB - Faza 6: adapter UEFI Block I/O dla czytnika ISO 9660 (wspolne/iso9660.cpp) - urzadzenie NADRZEDNE nosnika,
 * z ktorego firmware uruchomil BRB: plyta z obrazem El Torito albo pendrive z tym samym obrazem ISO zapisanym w calosci.
 *
 * Identyfikacja (bez przeszukiwania innych urzadzen; docs/brb/faza-6-pelne-srodowisko-live.md, "Urzadzenie nadrzedne"):
 *   1. LoadedImage->DeviceHandle (partycja El Torito) -> jego EFI_DEVICE_PATH (ograniczony spacer: <= 32 wezly,
 *      <= 1024 B, kazdy wezel >= 4 B, wymagany wezel konca);
 *   2. ostatni wezel przed koncem MUSI byc Media/CD-ROM (4/2, 24 B; plyta, a w nowszym firmware takze pendrive) albo
 *      Media/HardDrive (4/1, 42 B; partycja 0xEF z MBR obrazu ISO na pendrive, blok 512 B) - inaczej jawna odmowa;
 *   3. sciezka rodzica = wezly przed ostatnim + koniec; LocateDevicePath(BlockIo) musi zwrocic uchwyt, ktorego sciezka
 *      jest IDENTYCZNA (reszta = wezel konca) - prefiks nie wystarcza; uchwyt rodzica != uchwyt obrazu;
 *   4. Block I/O rodzica: MediaPresent, !LogicalPartition, BlockSize 512 albo 2048, IoAlign 0/1/potega 2 <= 4096,
 *      LastBlock obejmuje deskryptory; MediaId zapamietany - kazdy odczyt z tym MediaId, zmiana = blad;
 *   5. po otwarciu ISO 9660: katalog El Torito na TYM nosniku musi zawierac wpis UEFI (0xEF), ktorego polozenie =
 *      PartitionStart wezla (ten sam obraz, z ktorego wystartowal BRB) - inaczej tozsamosc niejednoznaczna -> odmowa.
 * Tylko ReadBlocks; zadnych zapisow. Arytmetyka LBA sprawdzana; odczyty wylacznie w [0, LastBlock].
 */
#ifndef BRB_UEFI_BLOK_ISO_H
#define BRB_UEFI_BLOK_ISO_H

#include "plik_jadra.h"
#include "uefi_typy.h"
#include "../wspolne/iso9660.h"
#include "../wspolne/log_szeregowy.h"

namespace brb {

enum class BladNosnika : uint8_t {
    Brak = 0,
    BrakSciezkiUrzadzenia,
    SciezkaNiepoprawna,
    NieCdrom,              // ostatni wezel sciezki nie jest ani CD-ROM, ani partycja dysku
    BrakRodzica,
    RodzicNiedokladny,     // LocateDevicePath zwrocil uchwyt o innej (krotszej) sciezce
    BrakBlockIo,
    BrakNosnika,
    PartycjaLogiczna,
    RozmiarBloku,
    Wyrownanie,
    ZaMalyNosnik,
    Iso,                   // struktura ISO 9660 (szczegol: blad_iso)
    ElTorito,              // brak wpisu UEFI zgodnego z partycja startowa
};

struct NosnikIso {
    EFI_BOOT_SERVICES* bs;
    EFI_BLOCK_IO_PROTOCOL* bio;
    EFI_HANDLE rodzic;
    UINT32 media_id;
    UINT32 rozmiar_bloku;
    UINT64 ostatni_blok;
    UINT64 poczatek_obrazu;     // PartitionStart ostatniego wezla (bloki nosnika)
    bool z_partycji;            // wezel HardDrive (MBR na pendrive), nie CD-ROM
    WoluminIso wolumin;
    bool otwarty;
    BladNosnika blad;
    BladIso blad_iso;
    EFI_STATUS status;          // ostatni status firmware (diagnostyka)
    UINT32 zmiany_nosnika;
};

// Identyfikacja i otwarcie. Zapisuje diagnostyke do logu. Bez alokacji (bufor sektora statyczny, wyrownany).
BladNosnika otworz_nosnik_rodzica(EFI_BOOT_SERVICES* bs, EFI_HANDLE urzadzenie_obrazu, LogSzeregowy& log, NosnikIso* wy);
// Odczyt pliku z ISO 9660 nosnika nadrzednego do stron EfiLoaderData (semantyka jak wczytaj_plik_jadra:
// maks_adres != 0 -> AllocateMaxAddress, inaczej AllocateAnyPages; bufor nalezy do wywolujacego).
WynikPliku wczytaj_plik_iso(NosnikIso& n, const char* sciezka, UINT64 maks_rozmiar, BuforJadra* wy, LogSzeregowy& log,
                            UINT64 maks_adres = 0);
const char* opis_bledu_nosnika(BladNosnika b);

}  // namespace brb

#endif
