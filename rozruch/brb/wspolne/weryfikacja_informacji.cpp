#include "weryfikacja_informacji.h"

namespace brb {

namespace {

using B = BladWeryfikacjiInformacji;

uint32_t r32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint64_t r64(const uint8_t* p) { return uint64_t(r32(p)) | uint64_t(r32(p + 4)) << 32; }

// Niezalezna tabela (UEFI 2.10 tab. 7-6 -> Multiboot2 3.6.8), celowo NIE wspoldzielona z mapa_normalizowana.cpp.
uint32_t oczekiwany_typ(uint32_t efi, uint64_t atrybuty) {
    const bool runtime = (atrybuty >> 63) & 1;
    switch (efi) {
        case 1: case 2: case 3: case 4: case 7: return runtime ? 2 : 1;   // Loader*, BootServices*, Conventional
        case 9: return 3;    // ACPIReclaim
        case 10: return 4;   // ACPIMemoryNVS
        case 8: return 5;    // Unusable
        default: return 2;   // Reserved, Runtime*, MMIO*, PalCode, Persistent, Unaccepted, nieznane
    }
}

bool lancuch_ok(const uint8_t* p, uint32_t n, uint32_t* dl) {
    for (uint32_t i = 0; i < n; ++i) {
        if (p[i] == 0) {
            for (uint32_t j = i + 1; j < n; ++j) if (p[j]) return false;   // po NUL tylko zera
            *dl = i;
            return i > 0;
        }
        if (p[i] < 0x20 || p[i] > 0x7E) return false;
    }
    return false;
}

bool rowne_lancuchy(const uint8_t* a, uint32_t n, const char* b) {
    if (!b) return false;
    for (uint32_t i = 0; i < n; ++i) if (static_cast<uint8_t>(b[i]) != a[i] || !b[i]) return false;
    return b[n] == 0;
}

uint8_t suma(const uint8_t* p, uint32_t n) {
    uint8_t s = 0;
    for (uint32_t i = 0; i < n; ++i) s = uint8_t(s + p[i]);
    return s;
}

// Typ MB2 pod adresem a wg mapy (0 = luka).
// Typ wpisu mapy pod adresem a (0 = luka). *koniec ZAWSZE > a: koniec wpisu albo poczatek nastepnego wpisu za luka
// (~0 gdy brak) - petle wolajace postepuja niezaleznie od tego, czy wynik zostanie uznany za blad.
uint32_t typ_pod(const uint8_t* wpisy, uint32_t n, uint64_t a, uint64_t* koniec) {
    uint64_t nastepny = ~0ULL;
    for (uint32_t i = 0; i < n; ++i) {
        const uint8_t* e = wpisy + i * 24;
        const uint64_t p = r64(e), k = p + r64(e + 8);
        if (a >= p && a < k) { *koniec = k; return r32(e + 16); }
        if (p > a && p < nastepny) nastepny = p;
    }
    *koniec = nastepny;
    return 0;
}

}  // namespace

BladWeryfikacjiInformacji weryfikuj_informacje(const uint8_t* mbi, uint64_t dostepne, const OczekiwaniaInformacji& o,
                                               RaportWeryfikacjiInformacji* r) {
    RaportWeryfikacjiInformacji lok{};
    if (!r) r = &lok;
    *r = RaportWeryfikacjiInformacji{};
    auto blad = [&](B b, uint32_t off, uint64_t adres = 0) { r->przesuniecie_bledu = off; r->adres_bledu = adres; return b; };
    if (!mbi || dostepne < 16 || !o.mapa_firmware || o.krok_deskryptora < 40) return B::BrakDanych;
    const uint32_t calosc = r32(mbi);
    if (calosc < 16 || calosc > dostepne || calosc % 8 || r32(mbi + 4) != 0) return blad(B::Naglowek, 0);

    uint32_t widziane = 0;   // maska typow jednokrotnych
    uint32_t moduly = 0;
    const uint8_t* mapa = nullptr;
    uint32_t mapa_n = 0;
    bool koniec = false, fb = false, acpi_stary = false, acpi_nowy = false, efi = false, baza = false, linia = false, nazwa = false;
    uint32_t off = 8;
    while (off < calosc) {
        if (off % 8) return blad(B::TagNiewyrownany, off);
        if (calosc - off < 8) return blad(B::TagPozaStruktura, off);
        const uint8_t* t = mbi + off;
        const uint32_t typ = r32(t), rozm = r32(t + 4);
        if (rozm < 8 || rozm > calosc - off) return blad(B::TagPozaStruktura, off);
        const uint32_t krok = (rozm + 7u) & ~7u;
        if (krok > calosc - off) return blad(B::TagPozaStruktura, off);
        for (uint32_t i = rozm; i < krok; ++i) if (t[i]) return blad(B::Dopelnienie, off + i);
        ++r->tagi;
        const bool jednokrotny = typ == 1 || typ == 2 || typ == 6 || typ == 8 || typ == 12 || typ == 14 || typ == 15 || typ == 21;
        if (jednokrotny) {
            if (widziane & (1u << typ)) return blad(B::TagPowtorzony, off);
            widziane |= 1u << typ;
        }
        uint32_t dl = 0;
        switch (typ) {
            case 0:
                if (rozm != 8) return blad(B::TagZlyRozmiar, off);
                if (off + 8 != calosc) return blad(B::DaneZaKoncem, off);
                koniec = true;
                break;
            case 1:
                if (!lancuch_ok(t + 8, rozm - 8, &dl)) return blad(B::Lancuch, off);
                if (rozm != 8 + dl + 1) return blad(B::TagZlyRozmiar, off);   // postac kanoniczna: jeden NUL
                if (!rowne_lancuchy(t + 8, dl, o.linia_polecen)) return blad(B::LiniaNiezgodna, off);
                linia = true;
                break;
            case 2:
                if (!lancuch_ok(t + 8, rozm - 8, &dl)) return blad(B::Lancuch, off);
                if (rozm != 8 + dl + 1) return blad(B::TagZlyRozmiar, off);
                if (!rowne_lancuchy(t + 8, dl, o.nazwa)) return blad(B::NazwaNiezgodna, off);
                nazwa = true;
                break;
            case 21:
                if (rozm != 12) return blad(B::TagZlyRozmiar, off);
                if (r32(t + 8) != o.baza_podkladu || o.baza_podkladu > 0xFFFFFFFFULL) return blad(B::BazaNiezgodna, off);
                baza = true;
                break;
            case 3: {
                if (rozm < 17 || !lancuch_ok(t + 16, rozm - 16, &dl)) return blad(B::Lancuch, off);
                if (rozm != 16 + dl + 1) return blad(B::TagZlyRozmiar, off);
                if (moduly >= o.liczba_modulow || !o.moduly) return blad(B::ModulNiezgodny, off);
                const ModulOczekiwany& m = o.moduly[moduly];
                if (r32(t + 8) != m.poczatek || r32(t + 12) != m.koniec || m.koniec <= m.poczatek ||
                    !rowne_lancuchy(t + 16, dl, m.etykieta))
                    return blad(B::ModulNiezgodny, off, m.poczatek);
                ++moduly;
                break;
            }
            case 6: {
                if (rozm < 16 || r32(t + 8) != 24 || r32(t + 12) != 0 || (rozm - 16) % 24) return blad(B::MapaNiepoprawna, off);
                mapa = t + 16;
                mapa_n = (rozm - 16) / 24;
                break;
            }
            case 8: {
                if (rozm != 38) return blad(B::TagZlyRozmiar, off);
                const uint64_t pitch = uint64_t(o.fb_piksele_na_linie) * 4;
                if (r64(t + 8) != o.fb_adres || r32(t + 16) != pitch || r32(t + 20) != o.fb_szerokosc ||
                    r32(t + 24) != o.fb_wysokosc || t[28] != 32 || t[29] != 1 || t[30] || t[31] ||
                    t[32] != 16 || t[33] != 8 || t[34] != 8 || t[35] != 8 || t[36] != 0 || t[37] != 8 ||
                    pitch * o.fb_wysokosc > o.fb_rozmiar_firmware || o.fb_adres == 0)
                    return blad(B::FramebufferNiezgodny, off);
                fb = true;
                break;
            }
            case 12:
                if (rozm != 16 || o.tablica_systemowa == 0 || r64(t + 8) != o.tablica_systemowa) return blad(B::Efi64Niezgodny, off);
                efi = true;
                break;
            case 14:
            case 15: {
                const uint32_t n = rozm - 8;
                const uint32_t ocz = typ == 14 ? 20u : o.rsdp_dlugosc;
                if (!o.rsdp || n != ocz || (typ == 15 && o.rsdp_rewizja != 2) || suma(t + 8, n) != 0)
                    return blad(B::AcpiNiezgodne, off);
                for (uint32_t i = 0; i < n; ++i) if (t[8 + i] != o.rsdp[i]) return blad(B::AcpiNiezgodne, off + 8 + i);
                (typ == 14 ? acpi_stary : acpi_nowy) = true;
                break;
            }
            default:
                return blad(B::TagNieznany, off);
        }
        off += krok;
        if (koniec) break;
    }
    if (!koniec) return blad(B::BrakKonca, off);
    if (!linia || !nazwa || !baza || !fb || !mapa || moduly != o.liczba_modulow) return B::BrakWymaganegoTagu;
    if ((o.tablica_systemowa != 0) != efi) return B::Efi64Niezgodny;
    if (o.rsdp && (!acpi_stary || (o.rsdp_rewizja == 2) != acpi_nowy)) return B::AcpiNiezgodne;
    r->moduly = moduly;
    r->wpisy_mapy = mapa_n;

    // Mapa: sortowanie, brak nakladania, typy 1..5, niepuste.
    uint64_t poprz_k = 0;
    uint64_t bajty_mapy = 0;
    for (uint32_t i = 0; i < mapa_n; ++i) {
        const uint8_t* e = mapa + i * 24;
        const uint64_t p = r64(e), n = r64(e + 8);
        const uint32_t ty = r32(e + 16);
        if (n == 0 || p > ~0ULL - n || ty < 1 || ty > 5 || r32(e + 20) != 0 || (i && p < poprz_k))
            return blad(B::MapaNiepoprawna, 0, p);
        poprz_k = p + n;
        bajty_mapy += n;
    }
    // Kazdy bajt kazdego deskryptora firmware ma w mapie oczekiwany typ (niezalezna tabela).
    const uint64_t liczba = o.rozmiar_mapy_firmware / o.krok_deskryptora;
    uint64_t bajty_fw = 0;
    for (uint64_t i = 0; i < liczba; ++i) {
        const uint8_t* d = o.mapa_firmware + i * o.krok_deskryptora;
        const uint32_t efi_typ = r32(d);
        const uint64_t p = r64(d + 8), strony = r64(d + 24), atr = r64(d + 32);
        if (strony == 0 || strony > (~0ULL - p) / 4096) return blad(B::MapaNiezgodnaZFirmware, 0, p);
        const uint64_t k = p + strony * 4096;
        const uint32_t ocz = oczekiwany_typ(efi_typ, atr);
        uint64_t a = p;
        // Postep: blad albo a := min(kon, k) > a (kon > a gwarantuje typ_pod, a kontrola ponizej nie polega na tym);
        // co najwyzej mapa_n + 1 iteracji na deskryptor (kazdy krok konczy sie na granicy wpisu albo na k).
        while (a < k) {
            uint64_t kon = 0;
            const uint32_t ty = typ_pod(mapa, mapa_n, a, &kon);
            if (ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);
            if (kon <= a) return blad(B::MapaNiepoprawna, 0, a);   // brak postepu: nie powinno wystapic
            a = kon < k ? kon : k;
        }
        bajty_fw += k - p;
        ++r->deskryptory_sprawdzone;
    }
    if (bajty_mapy != bajty_fw) return blad(B::MapaPokrywaLuke, 0);   // mapa opisuje cos spoza deskryptorow
    r->bajty_porownane_z_firmware = bajty_fw;
    // Zasoby przejmowane przez jadro: w calosci typ 1.
    for (uint32_t i = 0; i < o.liczba_wlasnych && o.wlasne; ++i) {
        const ZakresWlasny& z = o.wlasne[i];
        // Zakres pusty albo z przepelnieniem konca bylby "sprawdzony" przez zero iteracji - odrzucany jawnie.
        if (z.dlugosc == 0 || z.pa > ~0ULL - z.dlugosc) return blad(B::ZasobPozaRam, 0, z.pa);
        uint64_t a = z.pa;
        const uint64_t k = z.pa + z.dlugosc;
        // Postep: kazda iteracja konczy sie bledem albo a := kon > a (typ_pod + jawna kontrola); <= mapa_n + 1 iteracji.
        while (a < k) {
            uint64_t kon = 0;
            if (typ_pod(mapa, mapa_n, a, &kon) != 1) return blad(B::ZasobPozaRam, 0, a);
            if (kon <= a) return blad(B::MapaNiepoprawna, 0, a);
            a = kon;
        }
    }
    return B::Brak;
}

const char* opis_bledu_weryfikacji_informacji(BladWeryfikacjiInformacji b) {
    switch (b) {
        case B::Brak: return "brak bledu";
        case B::BrakDanych: return "brak danych";
        case B::Naglowek: return "zly naglowek MBI";
        case B::TagNiewyrownany: return "tag niewyrownany do 8 B";
        case B::TagPozaStruktura: return "tag poza struktura";
        case B::BrakKonca: return "brak tagu koncowego";
        case B::DaneZaKoncem: return "dane za tagiem koncowym";
        case B::TagNieznany: return "nieoczekiwany typ tagu";
        case B::TagPowtorzony: return "powtorzony tag jednokrotny";
        case B::TagZlyRozmiar: return "zly rozmiar tagu";
        case B::Lancuch: return "lancuch bez NUL albo spoza ASCII";
        case B::Dopelnienie: return "niezerowe dopelnienie";
        case B::LiniaNiezgodna: return "linia polecen niezgodna";
        case B::NazwaNiezgodna: return "nazwa programu niezgodna";
        case B::ModulNiezgodny: return "modul niezgodny z oczekiwaniem";
        case B::MapaNiepoprawna: return "niepoprawny tag mapy";
        case B::MapaNiezgodnaZFirmware: return "typ mapy niezgodny z deskryptorem firmware";
        case B::MapaPokrywaLuke: return "mapa opisuje pamiec spoza deskryptorow firmware";
        case B::ZasobPozaRam: return "zasob przejmowany przez jadro poza typem 1";
        case B::FramebufferNiezgodny: return "framebuffer niezgodny z GOP";
        case B::AcpiNiezgodne: return "kopia RSDP niezgodna z oryginalem";
        case B::Efi64Niezgodny: return "tag tablicy systemowej EFI niezgodny";
        case B::BazaNiezgodna: return "tag bazy ladowania niezgodny z podkladem";
        case B::BrakWymaganegoTagu: return "brak wymaganego tagu";
    }
    return "?";
}

}  // namespace brb
