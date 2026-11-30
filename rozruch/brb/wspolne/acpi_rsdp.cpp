#include "acpi_rsdp.h"

#include "pamiec_podstawowa.h"

namespace brb {

// 8868e871-e4f1-11d3-bc22-0080c73c8881 i eb9d2d30-2d88-11d3-9a16-0090273fc14d (uklad EFI_GUID w pamieci, LE).
const uint8_t GUID_ACPI_20[16] = {0x71, 0xE8, 0x68, 0x88, 0xF1, 0xE4, 0xD3, 0x11,
                                  0xBC, 0x22, 0x00, 0x80, 0xC7, 0x3C, 0x88, 0x81};
const uint8_t GUID_ACPI_10[16] = {0x30, 0x2D, 0x9D, 0xEB, 0x88, 0x2D, 0xD3, 0x11,
                                  0x9A, 0x16, 0x00, 0x90, 0x27, 0x3F, 0xC1, 0x4D};

namespace {

uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint64_t le64(const uint8_t* p) { return uint64_t(le32(p)) | uint64_t(le32(p + 4)) << 32; }

bool rowne(const uint8_t* a, const uint8_t* b, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) if (a[i] != b[i]) return false;
    return true;
}

}  // namespace

uint8_t suma_bajtow(const uint8_t* p, uint32_t n) {
    uint8_t s = 0;
    for (uint32_t i = 0; i < n; ++i) s = uint8_t(s + p[i]);
    return s;
}

BladAcpi waliduj_rsdp(const DostepOdczytu& d, uint64_t pa, bool wymagaj_20, WynikAcpi* w) {
    if (!w || !d.czytaj) return BladAcpi::Nieczytelny;
    if (pa == 0 || pa > (1ULL << 52) - ACPI_RSDP_MAKS) return BladAcpi::Nieczytelny;
    const uint8_t* v1 = d.czytaj(d.kontekst, pa, ACPI_RSDP_V1);
    if (!v1) return BladAcpi::Nieczytelny;
    static const uint8_t podpis[8] = {'R', 'S', 'D', ' ', 'P', 'T', 'R', ' '};
    if (!rowne(v1, podpis, 8)) return BladAcpi::ZlaSygnatura;
    if (suma_bajtow(v1, ACPI_RSDP_V1) != 0) return BladAcpi::ZlaSumaV1;
    const uint8_t rewizja = v1[15];
    if (rewizja != 0 && rewizja != 2) return BladAcpi::NieobslugiwanaRewizja;
    if (wymagaj_20 && rewizja != 2) return BladAcpi::NieobslugiwanaRewizja;
    const uint64_t rsdt = le32(v1 + 16);
    uint32_t dl = ACPI_RSDP_V1;
    uint64_t xsdt = 0;
    const uint8_t* pelny = v1;
    if (rewizja == 2) {
        const uint8_t* v2 = d.czytaj(d.kontekst, pa, ACPI_RSDP_V2);
        if (!v2) return BladAcpi::Nieczytelny;
        dl = le32(v2 + 20);
        if (dl < ACPI_RSDP_V2 || dl > ACPI_RSDP_MAKS) return BladAcpi::ZlaDlugosc;
        pelny = d.czytaj(d.kontekst, pa, dl);   // dopiero teraz: dokladnie Length bajtow
        if (!pelny) return BladAcpi::Nieczytelny;
        if (suma_bajtow(pelny, dl) != 0) return BladAcpi::ZlaSumaRozszerzona;
        xsdt = le64(pelny + 24);
        if (xsdt == 0 || xsdt >= (1ULL << 52)) return BladAcpi::ZlyAdresTablic;
    } else if (rsdt == 0) {
        return BladAcpi::ZlyAdresTablic;
    }
    w->rewizja = rewizja;
    w->dlugosc = dl;
    w->adres = pa;
    w->rsdt = rsdt;
    w->xsdt = xsdt;
    brb_memset(w->kopia, 0, sizeof(w->kopia));
    brb_memcpy(w->kopia, pelny, dl);
    return BladAcpi::Brak;
}

BladAcpi znajdz_rsdp(const DostepOdczytu& d, uint64_t tablica, uint64_t liczba, WynikAcpi* w) {
    if (!w) return BladAcpi::Nieczytelny;
    brb_memset(w, 0, sizeof(*w));
    w->blad = BladAcpi::BrakRsdp;
    if (tablica == 0 || liczba == 0) return w->blad = BladAcpi::BrakTablicyKonfiguracji;
    if (liczba > ACPI_MAKS_WPISOW_KONFIGURACJI) return w->blad = BladAcpi::ZaDuzoWpisow;
    const uint64_t bajty = liczba * ACPI_ROZMIAR_WPISU_KONFIGURACJI;
    if (tablica > (1ULL << 52) - bajty) return w->blad = BladAcpi::TablicaPozaZakresem;
    const uint8_t* t = d.czytaj ? d.czytaj(d.kontekst, tablica, bajty) : nullptr;
    if (!t) return w->blad = BladAcpi::TablicaPozaZakresem;
    w->wpisy_konfiguracji = uint32_t(liczba);
    w->blad_20 = BladAcpi::BrakRsdp;
    // Pierwszenstwo: ACPI 2.0 (pierwszy wpis, ktory sie waliduje), potem ACPI 1.0.
    for (int przebieg = 0; przebieg < 2; ++przebieg) {
        const uint8_t* guid = przebieg == 0 ? GUID_ACPI_20 : GUID_ACPI_10;
        for (uint64_t i = 0; i < liczba; ++i) {
            const uint8_t* e = t + i * ACPI_ROZMIAR_WPISU_KONFIGURACJI;
            if (!rowne(e, guid, 16)) continue;
            WynikAcpi kand;
            brb_memset(&kand, 0, sizeof(kand));
            const BladAcpi b = waliduj_rsdp(d, le64(e + 16), przebieg == 0, &kand);
            if (b == BladAcpi::Brak) {
                const BladAcpi b20 = w->blad_20;
                brb_memcpy(w, &kand, sizeof(kand));
                w->blad = BladAcpi::Brak;
                w->blad_20 = przebieg == 0 ? BladAcpi::Brak : b20;
                w->z_guid_20 = przebieg == 0;
                w->wpisy_konfiguracji = uint32_t(liczba);
                return BladAcpi::Brak;
            }
            if (przebieg == 0) w->blad_20 = b;
            w->blad = b;
        }
    }
    return w->blad;
}

const char* opis_bledu_acpi(BladAcpi b) {
    switch (b) {
        case BladAcpi::Brak: return "brak bledu";
        case BladAcpi::BrakTablicyKonfiguracji: return "brak tablicy konfiguracji UEFI";
        case BladAcpi::ZaDuzoWpisow: return "za duzo wpisow tablicy konfiguracji";
        case BladAcpi::TablicaPozaZakresem: return "tablica konfiguracji poza opisana pamiecia";
        case BladAcpi::BrakRsdp: return "brak wpisu RSDP ACPI";
        case BladAcpi::Nieczytelny: return "RSDP poza opisana pamiecia";
        case BladAcpi::ZlaSygnatura: return "zla sygnatura RSDP";
        case BladAcpi::ZlaSumaV1: return "zla suma kontrolna RSDP (20 B)";
        case BladAcpi::NieobslugiwanaRewizja: return "nieobslugiwana rewizja RSDP";
        case BladAcpi::ZlaDlugosc: return "niepoprawna dlugosc RSDP";
        case BladAcpi::ZlaSumaRozszerzona: return "zla rozszerzona suma kontrolna RSDP";
        case BladAcpi::ZlyAdresTablic: return "niepoprawny adres RSDT/XSDT";
    }
    return "?";
}

}  // namespace brb
