#include "blok_iso.h"

#include "../wspolne/pamiec_podstawowa.h"

#include <stddef.h>

namespace brb {

namespace {

constexpr EFI_GUID GUID_DEVICE_PATH = EFI_DEVICE_PATH_PROTOCOL_GUID;
constexpr EFI_GUID GUID_BLOCK_IO = EFI_BLOCK_IO_PROTOCOL_GUID;
constexpr UINT32 MAKS_WEZLOW = 32;
constexpr UINT32 MAKS_DLUGOSC_SCIEZKI = 1024;

// Bufor sektora czytnika (katalogi, deskryptory). Wyrownanie 4096 >= dopuszczalne IoAlign.
alignas(4096) UINT8 g_sektor[ISO_SEKTOR];
// Kopia sciezki rodzica (wezly przed ostatnim + wezel konca).
alignas(8) UINT8 g_sciezka_rodzica[MAKS_DLUGOSC_SCIEZKI];

UINT32 dlugosc_wezla(const EFI_DEVICE_PATH_PROTOCOL* w) { return UINT32(w->Length[0]) | (UINT32(w->Length[1]) << 8); }
bool koniec(const EFI_DEVICE_PATH_PROTOCOL* w) {
    return w->Type == EFI_DP_TYP_KONIEC && w->SubType == EFI_DP_PODTYP_KONIEC;
}

BladIso czytaj_sektory(void* k, uint64_t lba, uint32_t sektory, uint8_t* bufor) {
    NosnikIso* n = static_cast<NosnikIso*>(k);
    if (!n || !n->bio || !n->bio->Media || sektory == 0) return BladIso::Odczyt;
    const EFI_BLOCK_IO_MEDIA* m = n->bio->Media;
    if (!m->MediaPresent || m->MediaId != n->media_id) {     // wymiana nosnika w trakcie
        ++n->zmiany_nosnika;
        n->status = EFI_MEDIA_CHANGED;
        return BladIso::Odczyt;
    }
    const UINT64 mnoznik = ISO_SEKTOR / n->rozmiar_bloku;          // 1 (2048) albo 4 (512)
    if (lba > (~0ULL) / mnoznik) return BladIso::Przepelnienie;
    const UINT64 blok = lba * mnoznik;
    const UINT64 bloki = UINT64(sektory) * mnoznik;
    if (blok + bloki < blok || blok + bloki - 1 > n->ostatni_blok) return BladIso::ZakresPozaWoluminem;
    const EFI_STATUS s = n->bio->ReadBlocks(n->bio, n->media_id, blok, UINTN(UINT64(sektory) * ISO_SEKTOR), bufor);
    n->status = s;
    if (s == EFI_MEDIA_CHANGED || s == EFI_NO_MEDIA) { ++n->zmiany_nosnika; return BladIso::Odczyt; }
    return EFI_ERROR(s) ? BladIso::Odczyt : BladIso::Brak;
}

uint16_t le16(const UINT8* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t le32(const UINT8* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }

// Katalog El Torito na otwartym woluminie: dokladnie jeden rozruchowy wpis UEFI (0xEF), z ktorego wystartowal BRB.
// Poczatek partycji w wezle jest w blokach nosnika (USB: 512 B, wiec RBA * 4); przy bloku 512 B czesc firmware podaje
// w wezle CD-ROM wprost RBA.
bool el_torito_zgodny(NosnikIso& n, LogSzeregowy& log) {
    static const char SYG[] = "EL TORITO SPECIFICATION";
    uint32_t katalog = 0;
    bool jest = false;
    for (uint32_t i = 0; i < ISO_MAKS_DESKRYPTOROW; ++i) {
        if (czytaj_sektory(&n, ISO_PIERWSZY_DESKRYPTOR + i, 1, g_sektor) != BladIso::Brak) return false;
        if (g_sektor[0] == 255) break;
        if (g_sektor[0] != 0) continue;
        bool rowne = true;
        for (uint32_t k = 0; k < sizeof(SYG) - 1; ++k) rowne &= g_sektor[7 + k] == UINT8(SYG[k]);
        if (!rowne) continue;
        if (jest) { log.linia("[BRB] ISO: wiele deskryptorow El Torito - odmowa"); return false; }
        jest = true;
        katalog = le32(g_sektor + 0x47);
    }
    if (!jest || katalog < ISO_PIERWSZY_DESKRYPTOR || katalog >= n.wolumin.sektory_woluminu) return false;
    if (czytaj_sektory(&n, katalog, 1, g_sektor) != BladIso::Brak) return false;
    const UINT8* c = g_sektor;
    if (c[0] != 1 || c[30] != 0x55 || c[31] != 0xAA) return false;
    uint16_t suma = 0;
    for (uint32_t k = 0; k < 32; k += 2) suma = uint16_t(suma + le16(c + k));
    if (suma != 0) return false;
    uint32_t zgodne = 0;
    auto wpis = [&](const UINT8* e, UINT8 platforma) {
        const UINT64 rba = le32(e + 8);
        if (e[0] == 0x88 && platforma == 0xEF &&
            (n.poczatek_obrazu == rba * (ISO_SEKTOR / n.rozmiar_bloku) || (!n.z_partycji && n.poczatek_obrazu == rba))) ++zgodne;
    };
    wpis(c + 32, c[1]);
    for (uint32_t o = 64; o + 32 <= ISO_SEKTOR;) {
        const UINT8* h = c + o;
        if (h[0] != 0x90 && h[0] != 0x91) break;
        const uint32_t liczba = le16(h + 2);
        o += 32;
        for (uint32_t k = 0; k < liczba && o + 32 <= ISO_SEKTOR; ++k, o += 32) wpis(c + o, h[1]);
        if (h[0] == 0x91) break;
    }
    log.tekst("[BRB] ISO: katalog El Torito LBA=");
    log.dziesietnie(katalog);
    log.tekst(" wpisy UEFI zgodne z partycja startowa (poczatek ");
    log.dziesietnie(n.poczatek_obrazu);
    log.tekst(")=");
    log.dziesietnie(zgodne);
    log.znak('\n');
    return zgodne == 1;
}

BladNosnika porazka(NosnikIso* n, BladNosnika b, LogSzeregowy& log, const char* opis) {
    n->blad = b;
    log.tekst("[BRB] nosnik ISO: ODMOWA - ");
    log.tekst(opis_bledu_nosnika(b));
    if (opis) {
        log.tekst(" (");
        log.tekst(opis);
        log.tekst(")");
    }
    log.znak('\n');
    return b;
}

}  // namespace

BladNosnika otworz_nosnik_rodzica(EFI_BOOT_SERVICES* bs, EFI_HANDLE obraz_urz, LogSzeregowy& log, NosnikIso* n) {
    brb_memset(n, 0, sizeof(*n));
    n->bs = bs;
    if (!bs || !bs->HandleProtocol || !bs->LocateDevicePath || !obraz_urz)
        return porazka(n, BladNosnika::BrakSciezkiUrzadzenia, log, "brak uslug firmware");
    EFI_DEVICE_PATH_PROTOCOL* dp = nullptr;
    EFI_STATUS s = bs->HandleProtocol(obraz_urz, &GUID_DEVICE_PATH, reinterpret_cast<VOID**>(&dp));
    if (EFI_ERROR(s) || !dp) return porazka(n, BladNosnika::BrakSciezkiUrzadzenia, log, nullptr);
    // Ograniczony spacer: znajdz ostatni wezel przed koncem.
    const UINT8* p = reinterpret_cast<const UINT8*>(dp);
    UINT32 offset = 0, poprzedni = ~0u, wezly = 0;
    for (;;) {
        if (offset + sizeof(EFI_DEVICE_PATH_PROTOCOL) > MAKS_DLUGOSC_SCIEZKI || ++wezly > MAKS_WEZLOW)
            return porazka(n, BladNosnika::SciezkaNiepoprawna, log, "za dluga sciezka urzadzenia");
        const EFI_DEVICE_PATH_PROTOCOL* w = reinterpret_cast<const EFI_DEVICE_PATH_PROTOCOL*>(p + offset);
        const UINT32 dl = dlugosc_wezla(w);
        if (dl < sizeof(EFI_DEVICE_PATH_PROTOCOL) || offset + dl > MAKS_DLUGOSC_SCIEZKI)
            return porazka(n, BladNosnika::SciezkaNiepoprawna, log, "niepoprawna dlugosc wezla");
        if (koniec(w)) break;
        poprzedni = offset;
        offset += dl;
    }
    if (poprzedni == ~0u) return porazka(n, BladNosnika::NieCdrom, log, "pusta sciezka urzadzenia");
    const EFI_DEVICE_PATH_PROTOCOL* cd = reinterpret_cast<const EFI_DEVICE_PATH_PROTOCOL*>(p + poprzedni);
    const bool cdrom = cd->SubType == EFI_DP_PODTYP_CDROM && dlugosc_wezla(cd) == sizeof(EFI_CDROM_DEVICE_PATH);
    n->z_partycji = cd->SubType == EFI_DP_PODTYP_DYSK && dlugosc_wezla(cd) == sizeof(EFI_HARDDRIVE_DEVICE_PATH);
    if (cd->Type != EFI_DP_TYP_MEDIA || (!cdrom && !n->z_partycji))
        return porazka(n, BladNosnika::NieCdrom, log, "ostatni wezel nie jest Media/CD-ROM ani Media/HardDrive");
    static_assert(offsetof(EFI_CDROM_DEVICE_PATH, PartitionStart) == offsetof(EFI_HARDDRIVE_DEVICE_PATH, PartitionStart));
    brb_memcpy(&n->poczatek_obrazu, p + poprzedni + offsetof(EFI_CDROM_DEVICE_PATH, PartitionStart), sizeof(UINT64));
    if (poprzedni == 0) return porazka(n, BladNosnika::BrakRodzica, log, "brak wezlow urzadzenia przed partycja startowa");
    // Sciezka rodzica: wezly [0, poprzedni) + koniec.
    brb_memcpy(g_sciezka_rodzica, p, poprzedni);
    EFI_DEVICE_PATH_PROTOCOL* kon = reinterpret_cast<EFI_DEVICE_PATH_PROTOCOL*>(g_sciezka_rodzica + poprzedni);
    kon->Type = EFI_DP_TYP_KONIEC;
    kon->SubType = EFI_DP_PODTYP_KONIEC;
    kon->Length[0] = 4;
    kon->Length[1] = 0;
    EFI_DEVICE_PATH_PROTOCOL* reszta = reinterpret_cast<EFI_DEVICE_PATH_PROTOCOL*>(g_sciezka_rodzica);
    EFI_HANDLE rodzic = nullptr;
    s = bs->LocateDevicePath(&GUID_BLOCK_IO, &reszta, &rodzic);
    if (EFI_ERROR(s) || !rodzic || !reszta) return porazka(n, BladNosnika::BrakRodzica, log, "LocateDevicePath(BlockIo)");
    if (reinterpret_cast<UINT8*>(reszta) != g_sciezka_rodzica + poprzedni || !koniec(reszta))
        return porazka(n, BladNosnika::RodzicNiedokladny, log, "sciezka uchwytu nie jest identyczna ze sciezka rodzica");
    if (rodzic == obraz_urz) return porazka(n, BladNosnika::RodzicNiedokladny, log, "rodzic == uchwyt obrazu");
    EFI_BLOCK_IO_PROTOCOL* bio = nullptr;
    s = bs->HandleProtocol(rodzic, &GUID_BLOCK_IO, reinterpret_cast<VOID**>(&bio));
    if (EFI_ERROR(s) || !bio || !bio->Media || !bio->ReadBlocks) return porazka(n, BladNosnika::BrakBlockIo, log, nullptr);
    const EFI_BLOCK_IO_MEDIA* m = bio->Media;
    if (!m->MediaPresent) return porazka(n, BladNosnika::BrakNosnika, log, nullptr);
    if (m->LogicalPartition) return porazka(n, BladNosnika::PartycjaLogiczna, log, "rodzic jest partycja, nie nosnikiem");
    if (m->BlockSize != 512 && m->BlockSize != 2048) return porazka(n, BladNosnika::RozmiarBloku, log, nullptr);
    if (n->z_partycji && m->BlockSize != 512)
        return porazka(n, BladNosnika::RozmiarBloku, log, "partycja MBR na nosniku o bloku innym niz 512 B");
    if (m->IoAlign > 1 && ((m->IoAlign & (m->IoAlign - 1)) || m->IoAlign > 4096))
        return porazka(n, BladNosnika::Wyrownanie, log, nullptr);
    const UINT64 mnoznik = ISO_SEKTOR / m->BlockSize;
    if (m->LastBlock == ~0ULL || (m->LastBlock + 1) / mnoznik < ISO_PIERWSZY_DESKRYPTOR + 2)
        return porazka(n, BladNosnika::ZaMalyNosnik, log, nullptr);
    n->bio = bio;
    n->rodzic = rodzic;
    n->media_id = m->MediaId;
    n->rozmiar_bloku = m->BlockSize;
    n->ostatni_blok = m->LastBlock;
    log.tekst("[BRB] nosnik ISO: rodzic zidentyfikowany (sciezka identyczna, bez wezla partycji) blok=");
    log.dziesietnie(m->BlockSize);
    log.tekst(" ostatni=");
    log.dziesietnie(m->LastBlock);
    log.tekst(" media_id=");
    log.dziesietnie(m->MediaId);
    log.tekst(" tylko_odczyt=");
    log.dziesietnie(m->ReadOnly);
    log.tekst(" io_align=");
    log.dziesietnie(m->IoAlign);
    log.tekst(n->z_partycji ? " partycja_mbr=" : " obraz_el_torito=");
    log.dziesietnie(n->poczatek_obrazu);
    log.znak('\n');
    const UrzadzenieIso u{n, czytaj_sektory, (m->LastBlock + 1) / mnoznik};
    n->blad_iso = iso_otworz(u, g_sektor, &n->wolumin);
    if (n->blad_iso != BladIso::Brak) return porazka(n, BladNosnika::Iso, log, opis_bledu_iso(n->blad_iso));
    if (!el_torito_zgodny(*n, log))
        return porazka(n, BladNosnika::ElTorito, log, "obraz El Torito BRB nie pochodzi z tego nosnika");
    n->otwarty = true;
    log.tekst("[BRB] nosnik ISO: ISO 9660 otwarte, wolumin=");
    log.dziesietnie(n->wolumin.sektory_woluminu);
    log.linia(" sektorow (przestrzen podstawowa, Rock Ridge/Joliet ignorowane)");
    return BladNosnika::Brak;
}

WynikPliku wczytaj_plik_iso(NosnikIso& n, const char* sciezka, UINT64 maks, BuforJadra* wy, LogSzeregowy& log,
                            UINT64 maks_adres) {
    WynikPliku w{EFI_SUCCESS, BladPliku::Brak, 0};
    if (!wy) return WynikPliku{EFI_INVALID_PARAMETER, BladPliku::ZlyProtokol, 0};
    *wy = BuforJadra{0, 0, 0};
    if (!n.otwarty) return WynikPliku{EFI_NOT_READY, BladPliku::NosnikIso, 0};
    PlikIso p;
    BladIso b = iso_znajdz(n.wolumin, sciezka, g_sektor, &p);
    if (b != BladIso::Brak) {
        n.blad_iso = b;
        log.tekst("[BRB] ISO: ");
        log.tekst(sciezka);
        log.tekst(": ");
        log.linia(opis_bledu_iso(b));
        if (b == BladIso::NieZnaleziono) return WynikPliku{EFI_NOT_FOUND, BladPliku::BrakPliku, 0};
        if (b == BladIso::NieZwyklyPlik) return WynikPliku{EFI_LOAD_ERROR, BladPliku::Katalog, 0};
        return WynikPliku{EFI_LOAD_ERROR, BladPliku::PlikIso, 0};
    }
    if (p.rozmiar == 0) return WynikPliku{EFI_LOAD_ERROR, BladPliku::PustyPlik, 0};
    if (p.rozmiar > maks) return WynikPliku{EFI_BAD_BUFFER_SIZE, BladPliku::ZaDuzyPlik, 0, p.rozmiar};
    const UINT64 bajty = (UINT64(p.rozmiar) + 4095) & ~4095ULL;     // strony, >= sektory*2048
    const UINTN strony = UINTN(bajty / 4096);
    EFI_PHYSICAL_ADDRESS adres = maks_adres ? maks_adres : 0;
    EFI_STATUS s = n.bs->AllocatePages(maks_adres ? AllocateMaxAddress : AllocateAnyPages, EfiLoaderData, strony, &adres);
    if (EFI_ERROR(s) || adres == 0) return WynikPliku{EFI_ERROR(s) ? s : EFI_OUT_OF_RESOURCES, BladPliku::Alokacja, 0};
    UINT8* cel = reinterpret_cast<UINT8*>(static_cast<uintptr_t>(adres));
    b = iso_czytaj(n.wolumin, p, cel, bajty);
    if (b != BladIso::Brak) {
        n.bs->FreePages(adres, strony);
        n.blad_iso = b;
        log.tekst("[BRB] ISO: odczyt ");
        log.tekst(sciezka);
        log.tekst(": ");
        log.linia(opis_bledu_iso(b));
        return WynikPliku{n.status && EFI_ERROR(n.status) ? n.status : EFI_LOAD_ERROR, BladPliku::Odczyt, 0};
    }
    for (UINT64 k = p.rozmiar; k < bajty; ++k) cel[k] = 0;
    log.tekst("[BRB] ISO: ");
    log.tekst(sciezka);
    log.tekst(" rozmiar=");
    log.dziesietnie(p.rozmiar);
    log.tekst(" B lba=");
    log.dziesietnie(p.lba);
    log.linia(" (urzadzenie nadrzedne, ReadBlocks)");
    *wy = BuforJadra{adres, strony, p.rozmiar};
    return w;
}

const char* opis_bledu_nosnika(BladNosnika b) {
    switch (b) {
        case BladNosnika::Brak: return "brak bledu";
        case BladNosnika::BrakSciezkiUrzadzenia: return "brak sciezki urzadzenia obrazu BRB";
        case BladNosnika::SciezkaNiepoprawna: return "niepoprawna sciezka urzadzenia";
        case BladNosnika::NieCdrom: return "BPR nie zostal uruchomiony z plyty ani z pendrive z obrazem ISO";
        case BladNosnika::BrakRodzica: return "brak urzadzenia nadrzednego z Block I/O";
        case BladNosnika::RodzicNiedokladny: return "urzadzenie nadrzedne niejednoznaczne";
        case BladNosnika::BrakBlockIo: return "brak poprawnego Block I/O";
        case BladNosnika::BrakNosnika: return "brak nosnika";
        case BladNosnika::PartycjaLogiczna: return "urzadzenie nadrzedne jest partycja logiczna";
        case BladNosnika::RozmiarBloku: return "nieobslugiwany rozmiar bloku urzadzenia";
        case BladNosnika::Wyrownanie: return "nieobslugiwane wyrownanie IoAlign";
        case BladNosnika::ZaMalyNosnik: return "nosnik za maly";
        case BladNosnika::Iso: return "niepoprawny system plikow ISO 9660";
        case BladNosnika::ElTorito: return "katalog El Torito niezgodny z obrazem BRB";
    }
    return "nieznany blad nosnika";
}

}  // namespace brb
