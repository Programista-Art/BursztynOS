#include "grafika_tryb.h"

#include "pamiec_podstawowa.h"

namespace brb {

BladGrafiki format_zgodny(const TrybGop& t) {
    switch (t.format) {
        case GOP_FORMAT_BGRX: return BladGrafiki::Brak;
        case GOP_FORMAT_RGBX: return BladGrafiki::FormatXbgr;
        case GOP_FORMAT_BLT: return BladGrafiki::FormatBltOnly;
        case GOP_FORMAT_MASKA:
            return (t.maska_r == 0x00FF0000u && t.maska_g == 0x0000FF00u && t.maska_b == 0x000000FFu &&
                    (t.maska_x & 0x00FFFFFFu) == 0)
                       ? BladGrafiki::Brak
                       : BladGrafiki::MaskiNiezgodne;
        default: return BladGrafiki::FormatNieznany;
    }
}

namespace {

bool wymiary_ok(const TrybGop& t) {
    return t.szerokosc >= GOP_MIN_WYMIAR && t.wysokosc >= GOP_MIN_WYMIAR && t.szerokosc <= GOP_MAKS_WYMIAR &&
           t.wysokosc <= GOP_MAKS_WYMIAR && t.piksele_na_linie >= t.szerokosc && t.piksele_na_linie <= GOP_MAKS_WYMIAR;
}

bool kandydat(const TrybGop& t) { return format_zgodny(t) == BladGrafiki::Brak && wymiary_ok(t); }

}  // namespace

int32_t wybierz_tryb(const TrybGop* tryby, uint32_t liczba, uint32_t biezacy, const PreferencjeGrafiki& p, BladGrafiki* blad) {
    if (blad) *blad = BladGrafiki::Brak;
    if (!tryby || liczba == 0) {
        if (blad) *blad = BladGrafiki::BrakTrybow;
        return -1;
    }
    int32_t dokladny = -1, najwiekszy = -1, obecny = -1;
    bool tylko_xbgr = true;
    for (uint32_t i = 0; i < liczba; ++i) {
        const TrybGop& t = tryby[i];
        if (t.format != GOP_FORMAT_RGBX) tylko_xbgr = false;
        if (!kandydat(t)) continue;
        auto lepszy = [&](int32_t j) { return j < 0 || t.numer < tryby[j].numer; };
        if (t.szerokosc == p.szerokosc && t.wysokosc == p.wysokosc && lepszy(dokladny)) dokladny = int32_t(i);
        if (t.szerokosc <= p.maks_szerokosc && t.wysokosc <= p.maks_wysokosc) {
            if (najwiekszy < 0) {
                najwiekszy = int32_t(i);
            } else {
                const TrybGop& n = tryby[najwiekszy];
                const uint64_t pt = uint64_t(t.szerokosc) * t.wysokosc, pn = uint64_t(n.szerokosc) * n.wysokosc;
                if (pt > pn || (pt == pn && (t.szerokosc > n.szerokosc || (t.szerokosc == n.szerokosc && t.numer < n.numer))))
                    najwiekszy = int32_t(i);
            }
        }
        if (t.numer == biezacy) obecny = int32_t(i);
    }
    if (dokladny >= 0) return dokladny;
    if (najwiekszy >= 0) return najwiekszy;
    if (obecny >= 0) return obecny;
    if (blad) *blad = tylko_xbgr ? BladGrafiki::FormatXbgr : BladGrafiki::ZadenTrybNiezgodny;
    return -1;
}

BladGrafiki waliduj_framebuffer(const TrybGop& t, uint64_t adres, uint64_t rozmiar, unsigned bity_fizyczne,
                                OpisFramebuffera* w) {
    if (!w) return BladGrafiki::InfoNiepoprawne;
    brb_memset(w, 0, sizeof(*w));
    const BladGrafiki f = format_zgodny(t);
    if (f != BladGrafiki::Brak) return f;
    if (t.szerokosc < GOP_MIN_WYMIAR || t.wysokosc < GOP_MIN_WYMIAR || t.szerokosc > GOP_MAKS_WYMIAR ||
        t.wysokosc > GOP_MAKS_WYMIAR)
        return BladGrafiki::WymiaryNiepoprawne;
    if (t.piksele_na_linie < t.szerokosc || t.piksele_na_linie > GOP_MAKS_WYMIAR) return BladGrafiki::PitchNiepoprawny;
    const uint64_t pitch = uint64_t(t.piksele_na_linie) * 4;     // <= 65536: miesci sie w polu 32-bit
    const uint64_t wymagane = pitch * t.wysokosc;                 // <= 2^30: bez przepelnienia
    if (bity_fizyczne < 32 || bity_fizyczne > 52) return BladGrafiki::AdresNiepoprawny;
    const uint64_t limit = 1ULL << bity_fizyczne;
    if (adres == 0 || rozmiar == 0 || adres > ~0ULL - rozmiar || adres + rozmiar > limit) return BladGrafiki::AdresNiepoprawny;
    if (wymagane > rozmiar) return BladGrafiki::BuforZaMaly;
    w->adres = adres;
    w->rozmiar_firmware = rozmiar;
    w->rozmiar_widoczny = wymagane;
    w->pitch = uint32_t(pitch);
    w->szerokosc = t.szerokosc;
    w->wysokosc = t.wysokosc;
    w->bpp = 32;
    w->poz_r = 16; w->rozm_r = 8;
    w->poz_g = 8;  w->rozm_g = 8;
    w->poz_b = 0;  w->rozm_b = 8;
    w->format_gop = uint8_t(t.format);
    w->numer_trybu = t.numer;
    return BladGrafiki::Brak;
}

const char* opis_bledu_grafiki(BladGrafiki b) {
    switch (b) {
        case BladGrafiki::Brak: return "brak bledu";
        case BladGrafiki::BrakProtokolu: return "brak protokolu GOP";
        case BladGrafiki::BrakTrybow: return "GOP bez trybow";
        case BladGrafiki::FormatXbgr: return "format XBGR8888 nieobslugiwany przez jadro";
        case BladGrafiki::FormatBltOnly: return "PixelBltOnly - brak bufora ramki";
        case BladGrafiki::FormatNieznany: return "nieznany format pikseli";
        case BladGrafiki::MaskiNiezgodne: return "maski PixelBitMask niezgodne z XRGB8888";
        case BladGrafiki::WymiaryNiepoprawne: return "niepoprawne wymiary trybu";
        case BladGrafiki::PitchNiepoprawny: return "niepoprawny PixelsPerScanLine";
        case BladGrafiki::BuforZaMaly: return "bufor ramki mniejszy niz pitch*wysokosc";
        case BladGrafiki::AdresNiepoprawny: return "niepoprawny adres bufora ramki";
        case BladGrafiki::ZadenTrybNiezgodny: return "zaden tryb GOP nie jest zgodny";
        case BladGrafiki::BladFirmware: return "blad uslugi GOP firmware";
        case BladGrafiki::InfoNiepoprawne: return "niepoprawna struktura informacji trybu";
    }
    return "?";
}

}  // namespace brb
