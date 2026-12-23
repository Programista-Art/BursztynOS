#include "moduly_rozruchu.h"

namespace brb {

const OpisModulu MODULY_DOMYSLNE[2] = {
    {u"\\boot\\tapety.pak", "\\boot\\tapety.pak", "tapety.pak", true},
    {u"\\boot\\test8k.bmp", "\\boot\\test8k.bmp", "test8k.bmp", false},
};

const OpisModulu MODULY_MINIMALNE[2] = {
    {u"\\boot\\tapety.pak", "\\boot\\tapety.pak", "tapety.pak", false},
    {u"\\boot\\test8k.bmp", "\\boot\\test8k.bmp", "test8k.bmp", false},
};

namespace {

bool rowne(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

}  // namespace

bool etykieta_poprawna(const char* e) {
    if (!e || !*e) return false;
    uint32_t n = 0;
    for (; e[n]; ++n) {
        if (n >= MODUL_MAKS_ETYKIETA) return false;
        const unsigned char c = static_cast<unsigned char>(e[n]);
        if (c < 0x21 || c > 0x7E) return false;
    }
    return true;
}

BladModulu waliduj_opisy(const OpisModulu* opisy, uint32_t liczba) {
    if (liczba > MODULY_MAKS) return BladModulu::ZaDuzoModulow;
    if (liczba && !opisy) return BladModulu::EtykietaNiepoprawna;
    for (uint32_t i = 0; i < liczba; ++i) {
        if (!opisy[i].sciezka || !etykieta_poprawna(opisy[i].etykieta)) return BladModulu::EtykietaNiepoprawna;
        for (uint32_t j = 0; j < i; ++j)
            if (rowne(opisy[i].etykieta, opisy[j].etykieta)) return BladModulu::EtykietaPowtorzona;
    }
    return BladModulu::Brak;
}

BladModulu waliduj_zaladowany(uint64_t adres, uint64_t rozmiar, uint64_t suma_dotad, uint64_t okno_va, uint64_t okno_dl) {
    if (rozmiar == 0) return BladModulu::PustyModul;
    if (rozmiar > MODUL_MAKS_ROZMIAR) return BladModulu::ZaDuzy;
    if (suma_dotad > MODULY_MAKS_LACZNIE || rozmiar > MODULY_MAKS_LACZNIE - suma_dotad) return BladModulu::ZaDuzoLacznie;
    if (adres == 0 || adres > MODUL_LIMIT_ADRESU || rozmiar > MODUL_LIMIT_ADRESU - adres) return BladModulu::AdresNiereprezentowalny;
    const uint64_t k = adres + rozmiar;
    if (okno_dl && adres < okno_va + okno_dl && okno_va < k) return BladModulu::CienOkna;
    return BladModulu::Brak;
}

BladModulu waliduj_tresc(const char* etykieta, const uint8_t* dane, uint64_t rozmiar) {
    if (!etykieta || !dane) return BladModulu::PustyModul;
    if (rowne(etykieta, "tapety.pak")) {
        if (rozmiar < 32 || dane[0] != 'B' || dane[1] != 'T' || dane[2] != 'P' || dane[3] != 'K' || dane[4] != '1')
            return BladModulu::MagicNiepoprawny;
    }
    return BladModulu::Brak;
}

uint64_t odcisk_fnv1a64(const uint8_t* dane, uint64_t n) {
    uint64_t h = 0xCBF29CE484222325ULL;
    for (uint64_t i = 0; i < n; ++i) {
        h ^= dane[i];
        h *= 0x100000001B3ULL;
    }
    return h;
}

const char* opis_bledu_modulu(BladModulu b) {
    switch (b) {
        case BladModulu::Brak: return "brak bledu";
        case BladModulu::ZaDuzoModulow: return "za duzo modulow";
        case BladModulu::EtykietaNiepoprawna: return "niepoprawna etykieta modulu";
        case BladModulu::EtykietaPowtorzona: return "powtorzona etykieta modulu";
        case BladModulu::ZaDuzy: return "modul wiekszy niz 64 MiB";
        case BladModulu::ZaDuzoLacznie: return "moduly lacznie ponad 128 MiB";
        case BladModulu::PustyModul: return "pusty modul";
        case BladModulu::AdresNiereprezentowalny: return "adres modulu poza 32 bitami";
        case BladModulu::BrakWymaganego: return "brak wymaganego modulu";
        case BladModulu::Odczyt: return "blad odczytu modulu";
        case BladModulu::Alokacja: return "przydzial pamieci modulu nieudany";
        case BladModulu::Kolizja: return "przydzial modulu koliduje z zywym zasobem";
        case BladModulu::CienOkna: return "modul fizycznie pod VA okna jadra";
        case BladModulu::MagicNiepoprawny: return "niepoprawny naglowek tresci modulu";
    }
    return "?";
}

}  // namespace brb
