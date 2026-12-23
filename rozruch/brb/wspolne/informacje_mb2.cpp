#include "informacje_mb2.h"

#include "pamiec_podstawowa.h"

namespace brb {

namespace {

void z32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i)); }
void z64(uint8_t* p, uint64_t v) { for (int i = 0; i < 8; ++i) p[i] = uint8_t(v >> (8 * i)); }

// Dlugosc lancucha ASCII drukowalnego (0x20..0x7E) albo -1 (pusty, za dlugi, znak spoza zakresu).
int32_t dlugosc_ascii(const char* s, uint32_t maks) {
    if (!s) return -1;
    uint32_t n = 0;
    while (s[n]) {
        const unsigned char c = static_cast<unsigned char>(s[n]);
        if (c < 0x20 || c > 0x7E || n >= maks) return -1;
        ++n;
    }
    return n ? int32_t(n) : -1;
}

struct Pisarz {
    uint8_t* b;
    uint32_t poj;
    uint32_t off;
    uint32_t tagi;
    // Otwiera tag o rozmiarze `rozmiar` (bez dopelnienia); zwraca wskaznik albo nullptr (brak miejsca).
    uint8_t* tag(uint32_t typ, uint32_t rozmiar) {
        if (off % 8 != 0 || rozmiar < 8) return nullptr;
        const uint32_t krok = (rozmiar + 7u) & ~7u;
        if (krok < rozmiar || poj < off || poj - off < krok) return nullptr;
        uint8_t* t = b + off;
        brb_memset(t, 0, krok);   // dopelnienie i pola zarezerwowane = 0
        z32(t, typ);
        z32(t + 4, rozmiar);
        off += krok;
        ++tagi;
        return t;
    }
};

}  // namespace

BladInformacji serializuj_informacje(const DaneInformacji& d, uint8_t* bufor, uint32_t pojemnosc, UkladInformacji* u,
                                     BladNormalizacji* blad_mapy) {
    if (blad_mapy) *blad_mapy = BladNormalizacji::Brak;
    if (!bufor || !u || !d.mapa || !d.framebuffer) return BladInformacji::BrakDanych;
    brb_memset(u, 0, sizeof(*u));
    if (reinterpret_cast<uintptr_t>(bufor) % 8 != 0) return BladInformacji::Wyrownanie;
    if (pojemnosc > MB2_MAKS_ROZMIAR) pojemnosc = MB2_MAKS_ROZMIAR;
    if (pojemnosc < 16) return BladInformacji::BrakPojemnosci;
    brb_memset(bufor, 0, 8);
    Pisarz p{bufor, pojemnosc, 8, 0};

    const int32_t ll = dlugosc_ascii(d.linia_polecen, MB2_MAKS_LINIA);
    if (ll < 0) return BladInformacji::LiniaNiepoprawna;
    uint8_t* t = p.tag(MB2_LINIA, 8 + uint32_t(ll) + 1);
    if (!t) return BladInformacji::BrakPojemnosci;
    brb_memcpy(t + 8, d.linia_polecen, uint32_t(ll));   // NUL: z wyzerowania

    const int32_t ln = dlugosc_ascii(d.nazwa, MB2_MAKS_NAZWA);
    if (ln < 0) return BladInformacji::NazwaNiepoprawna;
    t = p.tag(MB2_NAZWA, 8 + uint32_t(ln) + 1);
    if (!t) return BladInformacji::BrakPojemnosci;
    brb_memcpy(t + 8, d.nazwa, uint32_t(ln));

    if (d.baza_ladowania == 0 || d.baza_ladowania > 0xFFFFFFFFULL || d.baza_ladowania % 0x1000)
        return BladInformacji::BazaNiereprezentowalna;
    t = p.tag(MB2_BAZA, 12);
    if (!t) return BladInformacji::BrakPojemnosci;
    z32(t + 8, uint32_t(d.baza_ladowania));

    if (d.liczba_modulow && !d.moduly) return BladInformacji::ModulNiepoprawny;
    for (uint32_t i = 0; i < d.liczba_modulow; ++i) {
        const ModulMb2& m = d.moduly[i];
        const int32_t le = dlugosc_ascii(m.etykieta, 255);
        if (le < 0 || m.poczatek == 0 || m.koniec <= m.poczatek || m.koniec > 0xFFFFFFFFULL) return BladInformacji::ModulNiepoprawny;
        t = p.tag(MB2_MODUL, 16 + uint32_t(le) + 1);
        if (!t) return BladInformacji::BrakPojemnosci;
        z32(t + 8, uint32_t(m.poczatek));
        z32(t + 12, uint32_t(m.koniec));
        brb_memcpy(t + 16, m.etykieta, uint32_t(le));
    }

    const OpisFramebuffera& f = *d.framebuffer;
    if (f.adres == 0 || f.bpp != 32 || f.pitch == 0 || f.szerokosc == 0 || f.wysokosc == 0 ||
        uint64_t(f.pitch) * f.wysokosc > f.rozmiar_firmware || uint64_t(f.szerokosc) * 4 > f.pitch)
        return BladInformacji::FramebufferNiepoprawny;
    t = p.tag(MB2_FRAMEBUFFER, 32 + 6);
    if (!t) return BladInformacji::BrakPojemnosci;
    z64(t + 8, f.adres);
    z32(t + 16, f.pitch);
    z32(t + 20, f.szerokosc);
    z32(t + 24, f.wysokosc);
    t[28] = f.bpp;
    t[29] = 1;   // MULTIBOOT_FRAMEBUFFER_TYPE_RGB; t[30..31] = reserved (0)
    t[32] = f.poz_r; t[33] = f.rozm_r; t[34] = f.poz_g; t[35] = f.rozm_g; t[36] = f.poz_b; t[37] = f.rozm_b;

    if (d.tablica_systemowa) {
        t = p.tag(MB2_EFI64, 16);
        if (!t) return BladInformacji::BrakPojemnosci;
        z64(t + 8, d.tablica_systemowa);
    }

    if (d.acpi) {
        const WynikAcpi& a = *d.acpi;
        if (a.blad != BladAcpi::Brak || a.dlugosc < ACPI_RSDP_V1 || a.dlugosc > ACPI_RSDP_MAKS ||
            (a.rewizja == 2) != (a.dlugosc >= ACPI_RSDP_V2) || suma_bajtow(a.kopia, ACPI_RSDP_V1) != 0 ||
            suma_bajtow(a.kopia, a.dlugosc) != 0)
            return BladInformacji::AcpiNiepoprawne;
        t = p.tag(MB2_ACPI_STARY, 8 + ACPI_RSDP_V1);
        if (!t) return BladInformacji::BrakPojemnosci;
        brb_memcpy(t + 8, a.kopia, ACPI_RSDP_V1);
        if (a.rewizja == 2) {
            t = p.tag(MB2_ACPI_NOWY, 8 + a.dlugosc);
            if (!t) return BladInformacji::BrakPojemnosci;
            brb_memcpy(t + 8, a.kopia, a.dlugosc);
        }
    }

    u->przes_mapy = p.off;
    u->liczba_tagow = p.tagi;
    z32(bufor, p.off);   // tymczasowo; przebuduj_mape dopisuje 6 + 0 i ustawia total_size
    return przebuduj_mape(*d.mapa, bufor, pojemnosc, u, blad_mapy);
}

BladInformacji planuj_przebudowe_mapy(const MapaNormalizowana& m, uint32_t pojemnosc, const UkladInformacji& teraz,
                                      UkladInformacji* nowy, BladNormalizacji* blad_mapy) {
    if (blad_mapy) *blad_mapy = BladNormalizacji::Brak;
    if (!nowy) return BladInformacji::BrakDanych;
    if (pojemnosc > MB2_MAKS_ROZMIAR) pojemnosc = MB2_MAKS_ROZMIAR;
    const uint32_t off = teraz.przes_mapy;
    if (off < 8 || off % 8 || off > pojemnosc) return BladInformacji::Wyrownanie;
    uint32_t rozmiar = 0, ram = 0;
    const BladNormalizacji bm = zapisz_tag_mapy_mb2(m, nullptr, pojemnosc - off, &rozmiar, &ram);   // na sucho
    if (bm != BladNormalizacji::Brak) {
        if (blad_mapy) *blad_mapy = bm;
        return bm == BladNormalizacji::BuforMb2ZaMaly ? BladInformacji::BrakPojemnosci : BladInformacji::Mapa;
    }
    const uint32_t krok = (rozmiar + 7u) & ~7u;
    if (pojemnosc - off < krok || pojemnosc - off - krok < 8) return BladInformacji::BrakPojemnosci;
    *nowy = teraz;
    nowy->rozmiar = off + krok + 8;
    nowy->rozmiar_mapy = rozmiar;
    nowy->zakresy_ram = ram;
    return BladInformacji::Brak;
}

BladInformacji przebuduj_mape(const MapaNormalizowana& m, uint8_t* bufor, uint32_t pojemnosc, UkladInformacji* u,
                              BladNormalizacji* blad_mapy) {
    if (!bufor || !u) return BladInformacji::BrakDanych;
    UkladInformacji plan{};
    const BladInformacji bp = planuj_przebudowe_mapy(m, pojemnosc, *u, &plan, blad_mapy);
    if (bp != BladInformacji::Brak) return bp;   // bufor nietkniety
    if (pojemnosc > MB2_MAKS_ROZMIAR) pojemnosc = MB2_MAKS_ROZMIAR;
    const uint32_t off = u->przes_mapy;
    uint32_t rozmiar = 0, ram = 0;
    if (zapisz_tag_mapy_mb2(m, bufor + off, pojemnosc - off, &rozmiar, &ram) != BladNormalizacji::Brak ||
        rozmiar != plan.rozmiar_mapy)
        return BladInformacji::Mapa;   // niemozliwe po udanym planie (obrona w glab)
    const uint32_t krok = (rozmiar + 7u) & ~7u;
    brb_memset(bufor + off + rozmiar, 0, krok - rozmiar);
    uint8_t* k = bufor + off + krok;
    z32(k, MB2_KONIEC);
    z32(k + 4, 8);
    const uint32_t calosc = off + krok + 8;
    z32(bufor, calosc);
    z32(bufor + 4, 0);
    u->rozmiar = calosc;
    u->rozmiar_mapy = rozmiar;
    u->zakresy_ram = ram;
    return BladInformacji::Brak;
}

const char* opis_bledu_informacji(BladInformacji b) {
    switch (b) {
        case BladInformacji::Brak: return "brak bledu";
        case BladInformacji::BrakDanych: return "brak danych wejsciowych";
        case BladInformacji::BrakPojemnosci: return "za maly bufor informacji rozruchu";
        case BladInformacji::LiniaNiepoprawna: return "niepoprawna linia polecen";
        case BladInformacji::NazwaNiepoprawna: return "niepoprawna nazwa programu";
        case BladInformacji::ModulNiepoprawny: return "niepoprawny opis modulu";
        case BladInformacji::BazaNiereprezentowalna: return "baza ladowania poza 32 bitami";
        case BladInformacji::FramebufferNiepoprawny: return "niepoprawny opis framebuffera";
        case BladInformacji::AcpiNiepoprawne: return "niepoprawna kopia RSDP";
        case BladInformacji::Mapa: return "blad tagu mapy pamieci";
        case BladInformacji::Wyrownanie: return "niewyrownany bufor albo przesuniecie";
    }
    return "?";
}

}  // namespace brb
