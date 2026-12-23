#include "iso9660.h"

namespace brb {

namespace {

uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint16_t be16(const uint8_t* p) { return uint16_t((p[0] << 8) | p[1]); }
uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
uint32_t be32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]); }

// Pola dwukierunkowe (ECMA-119 7.2.3 / 7.3.3): obie polowki musza byc zgodne.
bool dw16(const uint8_t* p, uint16_t* w) { *w = le16(p); return be16(p + 2) == *w; }
bool dw32(const uint8_t* p, uint32_t* w) { *w = le32(p); return be32(p + 4) == *w; }

bool cd001(const uint8_t* d) { return d[1] == 'C' && d[2] == 'D' && d[3] == '0' && d[4] == '0' && d[5] == '1'; }

char wielka(char c) { return (c >= 'a' && c <= 'z') ? char(c - 32) : c; }
bool dznak(char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

// Sektory zajete przez extent (sufit), z kontrola przepelnienia.
bool sektory_extentu(uint32_t lba, uint32_t rozmiar, uint64_t woluminu, BladIso* b) {
    const uint64_t s = (uint64_t(rozmiar) + ISO_SEKTOR - 1) / ISO_SEKTOR;
    if (lba < ISO_PIERWSZY_DESKRYPTOR && rozmiar) { *b = BladIso::ZakresPozaWoluminem; return false; }
    const uint64_t koniec = uint64_t(lba) + s;
    if (koniec < lba) { *b = BladIso::Przepelnienie; return false; }
    if (koniec > woluminu) { *b = BladIso::ZakresPozaWoluminem; return false; }
    return true;
}

struct Rekord {
    uint32_t lba, rozmiar;
    uint8_t flagi;
    const uint8_t* nazwa;
    uint8_t dl_nazwy;
};

// Walidacja jednego rekordu katalogu (r wskazuje bajt dlugosci; dostepne `dostepne` bajtow do konca sektora).
BladIso rekord(const uint8_t* r, uint32_t dostepne, Rekord* wy) {
    const uint32_t n = r[0];
    if (n < 34) return BladIso::RekordNiepoprawny;
    if (n > dostepne) return BladIso::RekordPrzekraczaSektor;
    if (r[1] != 0) return BladIso::RekordNiepoprawny;                 // rozszerzone atrybuty nieobslugiwane
    uint32_t lba, rozmiar;
    uint16_t wol;
    if (!dw32(r + 2, &lba) || !dw32(r + 10, &rozmiar) || !dw16(r + 28, &wol)) return BladIso::PoleDwukierunkowe;
    if (wol != 1) return BladIso::RekordNiepoprawny;
    if (r[26] != 0 || r[27] != 0) return BladIso::Przeplot;
    const uint8_t fl = r[25];
    if (fl & 0x80) return BladIso::MultiExtent;
    if (fl & 0x04) return BladIso::PlikSkojarzony;
    const uint32_t dn = r[32];
    if (dn == 0 || 33 + dn > n) return BladIso::RekordNiepoprawny;
    *wy = Rekord{lba, rozmiar, fl, r + 33, uint8_t(dn)};
    return BladIso::Brak;
}

// Identyfikator -> nazwa bez wersji (wielkie litery). Zwraca dlugosc albo -1 przy niepoprawnym.
int nazwa_podstawowa(const Rekord& r, char* wy) {
    const bool katalog = r.flagi & 0x02;
    uint32_t n = r.dl_nazwy;
    uint32_t koniec = n;
    for (uint32_t i = 0; i < n; ++i)
        if (r.nazwa[i] == ';') { koniec = i; break; }
    if (koniec != n) {
        if (katalog) return -1;
        const uint32_t cyfry = n - koniec - 1;
        if (cyfry == 0 || cyfry > 5) return -1;
        uint32_t v = 0;
        for (uint32_t i = koniec + 1; i < n; ++i) {
            const uint8_t c = r.nazwa[i];
            if (c < '0' || c > '9') return -1;
            v = v * 10 + (c - '0');
        }
        if (v < 1 || v > 32767) return -1;
    }
    uint32_t kropki = 0, m = 0;
    for (uint32_t i = 0; i < koniec; ++i) {
        const char c = char(r.nazwa[i]);
        if (c == '.') {
            if (katalog || ++kropki > 1) return -1;
        } else if (!dznak(c)) {
            return -1;                         // tylko d-znaki (wielkie litery) w przestrzeni podstawowej
        }
        wy[m++] = c;
    }
    if (!katalog) {
        if (kropki != 1 && koniec != n) return -1;      // plik z wersja wymaga separatora '.'
        if (m && wy[m - 1] == '.') --m;                 // "NAZWA." -> "NAZWA"
        if (m && wy[0] == '.' && m == 1) return -1;
    }
    if (m == 0 || m > ISO_MAKS_SKLADNIK) return -1;
    wy[m] = 0;
    return int(m);
}

bool rowne_bez_wielkosci(const char* a, uint32_t na, const char* b, uint32_t nb) {
    if (na != nb) return false;
    for (uint32_t i = 0; i < na; ++i)
        if (wielka(a[i]) != wielka(b[i])) return false;
    return true;
}

// Przeszukanie jednego katalogu (extent kat_lba/kat_rozmiar) za skladnikiem. Sprawdza kazdy rekord katalogu
// (takze po trafieniu) - wykrywa niejednoznacznosc i uszkodzenia w calym katalogu.
BladIso szukaj_w_katalogu(const WoluminIso& w, uint32_t kat_lba, uint32_t kat_rozmiar, const char* skl, uint32_t dl,
                          uint8_t* buf, PlikIso* wy) {
    BladIso b = BladIso::Brak;
    if (kat_rozmiar == 0 || kat_rozmiar % ISO_SEKTOR) return BladIso::RekordNiepoprawny;
    if (kat_rozmiar > ISO_MAKS_KATALOG) return BladIso::KatalogZaDuzy;
    if (!sektory_extentu(kat_lba, kat_rozmiar, w.sektory_woluminu, &b)) return b;
    const uint32_t sektory = kat_rozmiar / ISO_SEKTOR;
    uint32_t trafienia = 0, numer = 0;
    for (uint32_t s = 0; s < sektory; ++s) {
        b = w.u.czytaj(w.u.kontekst, uint64_t(kat_lba) + s, 1, buf);
        if (b != BladIso::Brak) return b;
        uint32_t o = 0;
        while (o < ISO_SEKTOR) {
            if (buf[o] == 0) break;            // reszta sektora = wypelnienie (ECMA-119 6.8.1.1)
            Rekord r;
            b = rekord(buf + o, ISO_SEKTOR - o, &r);
            if (b != BladIso::Brak) return b;
            o += buf[o];
            if (numer < 2) {                    // '.' i '..'
                if (r.dl_nazwy != 1 || r.nazwa[0] != numer || !(r.flagi & 0x02)) return BladIso::BrakKropek;
                if (numer == 0 && (r.lba != kat_lba || r.rozmiar != kat_rozmiar)) return BladIso::BrakKropek;
                ++numer;
                continue;
            }
            ++numer;
            char nazwa[ISO_MAKS_SKLADNIK + 1];
            const int dn = nazwa_podstawowa(r, nazwa);
            if (dn < 0) return BladIso::IdentyfikatorNiepoprawny;
            if (!sektory_extentu(r.lba, r.rozmiar, w.sektory_woluminu, &b)) return b;
            if (rowne_bez_wielkosci(nazwa, uint32_t(dn), skl, dl)) {
                if (++trafienia > 1) return BladIso::NazwaNiejednoznaczna;
                *wy = PlikIso{r.lba, r.rozmiar, bool(r.flagi & 0x02)};
            }
        }
    }
    if (numer < 2) return BladIso::BrakKropek;
    return trafienia ? BladIso::Brak : BladIso::NieZnaleziono;
}

}  // namespace

bool iso_sciezka_poprawna(const char* s, uint32_t n) {
    if (!s || n < 2 || n > ISO_MAKS_SCIEZKA || s[0] != '/') return false;
    uint32_t i = 1, skladniki = 0;
    while (i <= n) {
        uint32_t j = i, kropki = 0;
        while (j < n && s[j] != '/') {
            const char c = wielka(s[j]);
            if (c == '.') ++kropki;
            else if (!dznak(c)) return false;
            ++j;
        }
        const uint32_t dl = j - i;
        if (dl == 0 || dl > ISO_MAKS_SKLADNIK || kropki > 1) return false;
        if (s[i] == '.' || s[j - 1] == '.') return false;     // bez '.', '..', kropki na brzegu
        if (++skladniki > ISO_MAKS_GLEBOKOSC) return false;
        if (j == n) return true;
        if (kropki) return false;                               // kropka tylko w ostatnim skladniku (pliku)
        i = j + 1;
        if (i == n) return false;                               // koncowy '/'
    }
    return false;
}

BladIso iso_otworz(const UrzadzenieIso& u, uint8_t* buf, WoluminIso* wy) {
    if (!u.czytaj || !buf || !wy) return BladIso::Odczyt;
    if (u.sektory_nosnika < ISO_PIERWSZY_DESKRYPTOR + 2) return BladIso::ZaMalyNosnik;
    bool jest_pvd = false;
    WoluminIso w{u, 0, 0, 0};
    for (uint32_t i = 0; i < ISO_MAKS_DESKRYPTOROW; ++i) {
        const uint64_t lba = ISO_PIERWSZY_DESKRYPTOR + i;
        if (lba >= u.sektory_nosnika) return BladIso::BrakTerminatora;
        const BladIso b = u.czytaj(u.kontekst, lba, 1, buf);
        if (b != BladIso::Brak) return b;
        if (!cd001(buf) || buf[6] != 1) return BladIso::DeskryptorNiepoprawny;
        const uint8_t typ = buf[0];
        if (typ == 255) {
            if (!jest_pvd) return BladIso::BrakPvd;
            *wy = w;
            return BladIso::Brak;
        }
        if (typ == 0) continue;               // Boot Record (El Torito) - zawartosc czyta adapter
        if (typ == 2) {                        // SVD (Joliet): przestrzen podstawowa ma pierwszenstwo
            if (!jest_pvd) return BladIso::BrakPvd;
            continue;
        }
        if (typ != 1) return BladIso::DeskryptorNiepoprawny;
        if (jest_pvd) return BladIso::PvdPowtorzony;
        if (buf[7] != 0 || buf[881] != 1) return BladIso::DeskryptorNiepoprawny;
        uint32_t rozmiar_wol;
        uint16_t zestaw, numer, blok;
        if (!dw32(buf + 80, &rozmiar_wol) || !dw16(buf + 120, &zestaw) || !dw16(buf + 124, &numer) ||
            !dw16(buf + 128, &blok))
            return BladIso::PoleDwukierunkowe;
        if (blok != ISO_SEKTOR) return BladIso::RozmiarBloku;
        if (zestaw != 1 || numer != 1) return BladIso::DeskryptorNiepoprawny;
        if (rozmiar_wol < ISO_PIERWSZY_DESKRYPTOR + 2 || rozmiar_wol > u.sektory_nosnika) return BladIso::RozmiarWoluminu;
        w.sektory_woluminu = rozmiar_wol;
        Rekord r;
        if (buf[156] != 34) return BladIso::RekordNiepoprawny;
        const BladIso br = rekord(buf + 156, 34, &r);
        if (br != BladIso::Brak) return br;
        if (!(r.flagi & 0x02) || r.dl_nazwy != 1 || r.nazwa[0] != 0) return BladIso::RekordNiepoprawny;
        BladIso bz = BladIso::Brak;
        if (!sektory_extentu(r.lba, r.rozmiar, w.sektory_woluminu, &bz)) return bz;
        w.korzen_lba = r.lba;
        w.korzen_rozmiar = r.rozmiar;
        jest_pvd = true;
    }
    return BladIso::BrakTerminatora;
}

BladIso iso_znajdz(const WoluminIso& w, const char* sciezka, uint8_t* buf, PlikIso* wy) {
    if (!sciezka || !buf || !wy) return BladIso::SciezkaNiepoprawna;
    uint32_t n = 0;
    while (n <= ISO_MAKS_SCIEZKA && sciezka[n]) ++n;
    if (!iso_sciezka_poprawna(sciezka, n)) return BladIso::SciezkaNiepoprawna;
    PlikIso biezacy{w.korzen_lba, w.korzen_rozmiar, true};
    uint32_t i = 1, glebokosc = 0;
    while (i < n) {
        uint32_t j = i;
        while (j < n && sciezka[j] != '/') ++j;
        if (++glebokosc > ISO_MAKS_GLEBOKOSC) return BladIso::ZbytGleboko;
        if (!biezacy.katalog) return BladIso::NieKatalog;
        PlikIso nast{0, 0, false};
        const BladIso b = szukaj_w_katalogu(w, biezacy.lba, biezacy.rozmiar, sciezka + i, j - i, buf, &nast);
        if (b != BladIso::Brak) return b;
        biezacy = nast;
        i = j + 1;
    }
    if (biezacy.katalog) return BladIso::NieZwyklyPlik;
    *wy = biezacy;
    return BladIso::Brak;
}

BladIso iso_czytaj(const WoluminIso& w, const PlikIso& p, uint8_t* bufor, uint64_t pojemnosc) {
    if (p.katalog) return BladIso::NieZwyklyPlik;
    BladIso b = BladIso::Brak;
    if (!sektory_extentu(p.lba, p.rozmiar, w.sektory_woluminu, &b)) return b;
    const uint64_t sektory = (uint64_t(p.rozmiar) + ISO_SEKTOR - 1) / ISO_SEKTOR;
    if (!bufor || pojemnosc < sektory * ISO_SEKTOR) return BladIso::BuforZaMaly;
    uint64_t zrobione = 0;
    while (zrobione < sektory) {
        const uint64_t porcja64 = sektory - zrobione < 256 ? sektory - zrobione : 256;   // <= 512 KiB na odczyt
        b = w.u.czytaj(w.u.kontekst, uint64_t(p.lba) + zrobione, uint32_t(porcja64), bufor + zrobione * ISO_SEKTOR);
        if (b != BladIso::Brak) return b;
        zrobione += porcja64;
    }
    for (uint64_t k = p.rozmiar; k < sektory * ISO_SEKTOR; ++k) bufor[k] = 0;
    return BladIso::Brak;
}

const char* opis_bledu_iso(BladIso b) {
    switch (b) {
        case BladIso::Brak: return "brak bledu";
        case BladIso::Odczyt: return "blad odczytu urzadzenia";
        case BladIso::ZaMalyNosnik: return "nosnik za maly na ISO 9660";
        case BladIso::DeskryptorNiepoprawny: return "niepoprawny deskryptor woluminu";
        case BladIso::BrakPvd: return "brak deskryptora podstawowego (PVD)";
        case BladIso::PvdPowtorzony: return "powtorzony PVD";
        case BladIso::BrakTerminatora: return "brak terminatora deskryptorow";
        case BladIso::RozmiarBloku: return "nieobslugiwany rozmiar bloku logicznego (wymagane 2048)";
        case BladIso::RozmiarWoluminu: return "niepoprawny rozmiar woluminu";
        case BladIso::PoleDwukierunkowe: return "niezgodne pole dwukierunkowe (LE/BE)";
        case BladIso::RekordNiepoprawny: return "niepoprawny rekord katalogu";
        case BladIso::RekordPrzekraczaSektor: return "rekord katalogu przekracza granice sektora";
        case BladIso::BrakKropek: return "brak poprawnych rekordow '.' i '..'";
        case BladIso::Przeplot: return "plik z przeplotem (nieobslugiwany)";
        case BladIso::MultiExtent: return "plik wieloczesciowy multi-extent (nieobslugiwany)";
        case BladIso::PlikSkojarzony: return "plik skojarzony (nieobslugiwany)";
        case BladIso::IdentyfikatorNiepoprawny: return "niepoprawny identyfikator pliku";
        case BladIso::NazwaNiejednoznaczna: return "niejednoznaczna nazwa w katalogu";
        case BladIso::ZakresPozaWoluminem: return "extent poza woluminem";
        case BladIso::Przepelnienie: return "przepelnienie arytmetyczne";
        case BladIso::KatalogZaDuzy: return "katalog za duzy";
        case BladIso::SciezkaNiepoprawna: return "niepoprawna sciezka";
        case BladIso::ZbytGleboko: return "zbyt gleboka sciezka";
        case BladIso::NieZnaleziono: return "nie znaleziono pliku";
        case BladIso::NieKatalog: return "skladnik posredni nie jest katalogiem";
        case BladIso::NieZwyklyPlik: return "sciezka wskazuje katalog";
        case BladIso::BuforZaMaly: return "bufor za maly";
    }
    return "nieznany blad ISO";
}

}  // namespace brb
