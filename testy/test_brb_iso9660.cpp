// Faza 6 (T-ISO): testy hosta czytnika ISO 9660 BRB (rozruch/brb/wspolne/iso9660.cpp) na fiksturach xorriso
// (narzedzia/brb/fikstury_iso_brb.py) + mutacje struktur + fuzzing (ASan/UBSan).
// Uzycie: test-brb-iso9660 KATALOG_FIKSTUR [iteracje_fuzz] [ziarno]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "rozruch/brb/wspolne/iso9660.h"

using namespace brb;

static int g_spr = 0, g_bledy = 0;
#define SPRAWDZ(w)                                                                   \
    do {                                                                             \
        ++g_spr;                                                                     \
        if (!(w)) {                                                                  \
            ++g_bledy;                                                               \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #w);                 \
        }                                                                            \
    } while (0)

struct Nosnik {
    std::vector<uint8_t> d;
    uint64_t odczyty = 0;
    int blad_od = -1;          // >= 0: od tego odczytu blad urzadzenia
};

static BladIso czytaj(void* k, uint64_t lba, uint32_t sektory, uint8_t* buf) {
    Nosnik* n = static_cast<Nosnik*>(k);
    if (n->blad_od >= 0 && int64_t(n->odczyty) >= n->blad_od) return BladIso::Odczyt;
    ++n->odczyty;
    const uint64_t o = lba * ISO_SEKTOR, dl = uint64_t(sektory) * ISO_SEKTOR;
    if (o + dl > n->d.size() || o + dl < o) {   // adapter odmawia odczytu poza nosnikiem
        std::printf("FAIL odczyt poza nosnikiem lba=%llu sektory=%u\n", (unsigned long long)lba, sektory);
        ++g_bledy;
        return BladIso::Odczyt;
    }
    std::memcpy(buf, n->d.data() + o, dl);
    return BladIso::Brak;
}

static UrzadzenieIso urz(Nosnik& n) { return UrzadzenieIso{&n, czytaj, n.d.size() / ISO_SEKTOR}; }

static std::vector<uint8_t> wczytaj(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

struct Wpis { std::string sc; uint32_t rozmiar; uint32_t ziarno; };

static uint8_t g_sektor[ISO_SEKTOR];

static BladIso otworz_i_znajdz(Nosnik& n, const char* sc, PlikIso* p, WoluminIso* w = nullptr) {
    WoluminIso wl;
    BladIso b = iso_otworz(urz(n), g_sektor, &wl);
    if (b != BladIso::Brak) return b;
    if (w) *w = wl;
    return iso_znajdz(wl, sc, g_sektor, p);
}

static void test_poprawne(const std::string& kat, const std::vector<Wpis>& m) {
    for (const char* nazwa : {"poprawny-rr.iso", "poprawny-joliet.iso", "poprawny-goly.iso"}) {
        std::printf("[test] %s: wszystkie %zu plikow (tresc bajt w bajt)\n", nazwa, m.size());
        Nosnik n{wczytaj(kat + "/" + nazwa)};
        SPRAWDZ(n.d.size() > 0);
        WoluminIso w;
        SPRAWDZ(iso_otworz(urz(n), g_sektor, &w) == BladIso::Brak);
        SPRAWDZ(w.sektory_woluminu == n.d.size() / ISO_SEKTOR);
        for (const Wpis& e : m) {
            PlikIso p;
            const BladIso b = iso_znajdz(w, e.sc.c_str(), g_sektor, &p);
            if (b != BladIso::Brak || p.rozmiar != e.rozmiar) {
                ++g_spr; ++g_bledy;
                std::printf("FAIL %s: %s -> %s rozmiar=%u\n", nazwa, e.sc.c_str(), opis_bledu_iso(b), p.rozmiar);
                continue;
            }
            std::vector<uint8_t> buf((uint64_t(p.rozmiar) + 2047) / 2048 * 2048 + 1, 0xAA);
            SPRAWDZ(iso_czytaj(w, p, buf.data(), buf.size() - 1) == BladIso::Brak);
            bool ok = true;
            for (uint32_t k = 0; k < e.rozmiar; ++k) ok &= buf[k] == uint8_t((k * 31 + e.ziarno) & 0xFF);
            for (uint64_t k = e.rozmiar; k + 1 < buf.size(); ++k) ok &= buf[k] == 0;   // ogon sektora wyzerowany
            ok &= buf.back() == 0xAA;                                                    // bez zapisu poza pojemnoscia
            ++g_spr;
            if (!ok) { ++g_bledy; std::printf("FAIL tresc %s %s\n", nazwa, e.sc.c_str()); }
        }
        PlikIso p;
        // Bez rozrozniania wielkosci liter (konfiguracja moze uzyc malych liter), nazwa bez rozszerzenia.
        SPRAWDZ(iso_znajdz(w, "/boot/system_operacyjny.bin", g_sektor, &p) == BladIso::Brak && p.rozmiar == 3 * 2048 + 17);
        SPRAWDZ(iso_znajdz(w, "/kropka_brak", g_sektor, &p) == BladIso::Brak && p.rozmiar == 10);
        SPRAWDZ(iso_znajdz(w, "/BOOT", g_sektor, &p) == BladIso::NieZwyklyPlik);
        SPRAWDZ(iso_znajdz(w, "/BOOT/BRAK.BIN", g_sektor, &p) == BladIso::NieZnaleziono);
        SPRAWDZ(iso_znajdz(w, "/PUSTY.TXT/X", g_sektor, &p) == BladIso::SciezkaNiepoprawna);   // kropka w skladniku posrednim
        SPRAWDZ(iso_znajdz(w, "/KROPKA_BRAK/X", g_sektor, &p) == BladIso::NieKatalog);
        SPRAWDZ(iso_znajdz(w, "/BOOT/SYSTEM_OPERACYJNY.BIN;1", g_sektor, &p) == BladIso::SciezkaNiepoprawna);
        // Nazwy RR (male litery z myslnikiem) NIE sa widoczne - tylko przestrzen podstawowa.
        SPRAWDZ(iso_znajdz(w, "/CZCIONKI/TTF/NotoColorEmoji-COLRv1.ttf", g_sektor, &p) == BladIso::SciezkaNiepoprawna);
        // Bufor za maly / pusty plik.
        SPRAWDZ(iso_znajdz(w, "/BOOT/TAPETY.PAK", g_sektor, &p) == BladIso::Brak);
        std::vector<uint8_t> maly(1024 * 1024);
        SPRAWDZ(iso_czytaj(w, p, maly.data(), maly.size()) == BladIso::BuforZaMaly);
        SPRAWDZ(iso_znajdz(w, "/PUSTY.TXT", g_sektor, &p) == BladIso::Brak && p.rozmiar == 0);
        // Ogon ostatniego sektora na NOSNIKU niezerowy (smieci za koncem pliku) - bufor musi byc wyzerowany za rozmiarem.
        SPRAWDZ(iso_znajdz(w, "/BOOT/TAPETY.PAK", g_sektor, &p) == BladIso::Brak && p.rozmiar % ISO_SEKTOR != 0);
        {
            const uint64_t ost = (uint64_t(p.lba) + p.rozmiar / ISO_SEKTOR) * ISO_SEKTOR;
            const std::vector<uint8_t> kopia(n.d.begin() + ost, n.d.begin() + ost + ISO_SEKTOR);
            for (uint64_t k = ost + p.rozmiar % ISO_SEKTOR; k < ost + ISO_SEKTOR; ++k) n.d[k] = 0x55;
            std::vector<uint8_t> duzy((uint64_t(p.rozmiar) + 2047) / 2048 * 2048, 0xAA);
            SPRAWDZ(iso_czytaj(w, p, duzy.data(), duzy.size()) == BladIso::Brak);
            bool zera = true;
            for (uint64_t k = p.rozmiar; k < duzy.size(); ++k) zera &= duzy[k] == 0;
            SPRAWDZ(zera);
            std::copy(kopia.begin(), kopia.end(), n.d.begin() + ost);
        }
        // Blad urzadzenia w polowie przejscia.
        n.blad_od = int(n.odczyty) + 3;
        SPRAWDZ(iso_znajdz(w, "/GLEBOKI/A/B/C/D/E/F/PLIK.BIN", g_sektor, &p) == BladIso::Odczyt);
        n.blad_od = -1;
    }
}

static void test_sciezki() {
    std::printf("[test] skladnia sciezek\n");
    const char* dobre[] = {"/A", "/BOOT/SYSTEM_OPERACYJNY.BIN", "/a/b/c/d/e/f/g/h.x", "/x_y.z"};
    for (const char* s : dobre) SPRAWDZ(iso_sciezka_poprawna(s, uint32_t(std::strlen(s))));
    const char* zle[] = {"", "/", "A", "//A", "/A/", "/A/../B", "/A/./B", "/.A", "/A.", "/A.B/C", "/A.B.C", "/A-B",
                         "/A B", "/A;1", "/a/b/c/d/e/f/g/h/i", "\\BOOT\\X", "/AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"};
    for (const char* s : zle) SPRAWDZ(!iso_sciezka_poprawna(s, uint32_t(std::strlen(s))));
    std::string dluga = "/";
    while (dluga.size() < 140) dluga += "AAAAAAAAAA/";
    dluga += "B";
    SPRAWDZ(!iso_sciezka_poprawna(dluga.c_str(), uint32_t(dluga.size())));
}

// Lokalizacja rekordu katalogu po nazwie podstawowej w obrazie (do mutacji).
static long znajdz_rekord(const std::vector<uint8_t>& d, const char* nazwa) {
    const size_t dl = std::strlen(nazwa);
    for (size_t i = 33; i + dl < d.size(); ++i)
        if (d[i - 1] == dl && std::memcmp(&d[i], nazwa, dl) == 0 && d[i - 33] >= 33 + dl) return long(i - 33);
    return -1;
}

static void be32(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void le32(uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static void test_mutacje(const std::string& kat) {
    std::printf("[test] mutacje struktur -> konkretne bledy\n");
    const std::vector<uint8_t> baza = wczytaj(kat + "/poprawny-goly.iso");
    const size_t pvd = 16 * ISO_SEKTOR;
    struct M { const char* opis; const char* sc; BladIso ocz; void (*f)(std::vector<uint8_t>&); };
    static long r_sys, r_boot, r_tapety;
    r_sys = znajdz_rekord(baza, "SYSTEM_OPERACYJNY.BIN;1");
    r_boot = znajdz_rekord(baza, "BOOT");
    r_tapety = znajdz_rekord(baza, "TAPETY.PAK;1");
    SPRAWDZ(r_sys > 0 && r_boot > 0 && r_tapety > 0);
    const M mut[] = {
        {"brak CD001", "/BOOT/TAPETY.PAK", BladIso::DeskryptorNiepoprawny, [](std::vector<uint8_t>& d) { d[16 * 2048 + 1] = 'X'; }},
        {"wersja deskryptora 2", "/BOOT/TAPETY.PAK", BladIso::DeskryptorNiepoprawny, [](std::vector<uint8_t>& d) { d[16 * 2048 + 6] = 2; }},
        {"PVD -> partycja (typ 3)", "/BOOT/TAPETY.PAK", BladIso::DeskryptorNiepoprawny, [](std::vector<uint8_t>& d) { d[16 * 2048] = 3; }},
        {"brak PVD (typ 2 pierwszy)", "/BOOT/TAPETY.PAK", BladIso::BrakPvd, [](std::vector<uint8_t>& d) { d[16 * 2048] = 2; }},
        {"brak terminatora", "/BOOT/TAPETY.PAK", BladIso::DeskryptorNiepoprawny, [](std::vector<uint8_t>& d) {
             for (int s = 17; s < 20; ++s) if (d[s * 2048] == 255) std::memset(&d[s * 2048], 0, 2048); }},
        {"rozmiar bloku 512", "/BOOT/TAPETY.PAK", BladIso::RozmiarBloku, [](std::vector<uint8_t>& d) {
             d[16 * 2048 + 128] = 0; d[16 * 2048 + 129] = 2; d[16 * 2048 + 130] = 2; d[16 * 2048 + 131] = 0; }},
        {"blok LE != BE", "/BOOT/TAPETY.PAK", BladIso::PoleDwukierunkowe, [](std::vector<uint8_t>& d) { d[16 * 2048 + 131] ^= 1; }},
        {"rozmiar woluminu > nosnik", "/BOOT/TAPETY.PAK", BladIso::RozmiarWoluminu, [](std::vector<uint8_t>& d) {
             uint32_t v = 0xFFFFF; le32(&d[16 * 2048 + 80], v); be32(&d[16 * 2048 + 84], v); }},
        {"rozmiar woluminu LE != BE", "/BOOT/TAPETY.PAK", BladIso::PoleDwukierunkowe, [](std::vector<uint8_t>& d) { d[16 * 2048 + 87] ^= 1; }},
        {"rekord korzenia dlugosc 33", "/BOOT/TAPETY.PAK", BladIso::RekordNiepoprawny, [](std::vector<uint8_t>& d) { d[16 * 2048 + 156] = 33; }},
        {"extent pliku LE != BE", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::PoleDwukierunkowe, [](std::vector<uint8_t>& d) { d[r_sys + 9] ^= 1; }},
        {"rozmiar pliku poza woluminem", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::ZakresPozaWoluminem, [](std::vector<uint8_t>& d) {
             le32(&d[r_sys + 10], 0x7FFFFFFF); be32(&d[r_sys + 14], 0x7FFFFFFF); }},
        {"extent w obszarze systemowym", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::ZakresPozaWoluminem, [](std::vector<uint8_t>& d) {
             le32(&d[r_sys + 2], 3); be32(&d[r_sys + 6], 3); }},
        // Pola 32-bitowe liczone w 64 bitach: przepelnienie niemozliwe, wynik = poza woluminem (nie zawiniecie).
        {"lba+rozmiar bliskie 2^32", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::ZakresPozaWoluminem, [](std::vector<uint8_t>& d) {
             le32(&d[r_sys + 2], 0xFFFFFFF0u); be32(&d[r_sys + 6], 0xFFFFFFF0u); le32(&d[r_sys + 10], 0xFFFFFFFFu);
             be32(&d[r_sys + 14], 0xFFFFFFFFu); }},
        {"multi-extent", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::MultiExtent, [](std::vector<uint8_t>& d) { d[r_sys + 25] |= 0x80; }},
        {"plik skojarzony", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::PlikSkojarzony, [](std::vector<uint8_t>& d) { d[r_sys + 25] |= 0x04; }},
        {"przeplot (unit size)", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::Przeplot, [](std::vector<uint8_t>& d) { d[r_sys + 26] = 1; }},
        {"przeplot (gap)", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::Przeplot, [](std::vector<uint8_t>& d) { d[r_sys + 27] = 1; }},
        {"numer woluminu 2", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::RekordNiepoprawny, [](std::vector<uint8_t>& d) {
             d[r_sys + 28] = 2; d[r_sys + 31] = 2; }},
        {"EAR != 0", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::RekordNiepoprawny, [](std::vector<uint8_t>& d) { d[r_sys + 1] = 1; }},
        {"identyfikator male litery", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::IdentyfikatorNiepoprawny, [](std::vector<uint8_t>& d) { d[r_tapety + 33] = 't'; }},
        {"identyfikator myslnik", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::IdentyfikatorNiepoprawny, [](std::vector<uint8_t>& d) { d[r_tapety + 34] = '-'; }},
        {"wersja 0", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::IdentyfikatorNiepoprawny, [](std::vector<uint8_t>& d) { d[r_tapety + 33 + 11] = '0'; }},
        {"duplikat nazwy (TAPETY -> SYSTEM_...)", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::NazwaNiejednoznaczna, [](std::vector<uint8_t>& d) {
             // drugi rekord o identycznej nazwie bazowej: zmiana nazwy w rekordzie tapet na krotka zgodna po wersji
             const char n2[] = "SYSTEM_OPERACYJNY.BIN;2"; d[r_tapety] = uint8_t(33 + 23 + 1); d[r_tapety + 32] = 23;
             std::memcpy(&d[r_tapety + 33], n2, 23); }},
        {"katalog oznaczony jako plik", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::NieKatalog, [](std::vector<uint8_t>& d) { d[r_boot + 25] &= ~0x02; }},
        {"dlugosc rekordu przekracza sektor", "/DUZY/PLIK_299.DAT", BladIso::RekordPrzekraczaSektor, [](std::vector<uint8_t>& d) {
             // ostatni rekord pierwszego sektora katalogu /DUZY: dlugosc siega 2 B za granice sektora
             const long r_duzy = znajdz_rekord(d, "DUZY");
             const uint32_t lba = d[r_duzy + 2] | (d[r_duzy + 3] << 8) | (d[r_duzy + 4] << 16) | (d[r_duzy + 5] << 24);
             size_t o = size_t(lba) * 2048, ost = o;
             while (o < size_t(lba) * 2048 + 2048 && d[o]) { ost = o; o += d[o]; }
             const size_t reszta = size_t(lba) * 2048 + 2048 - ost;
             if (reszta + 2 <= 255) d[ost] = uint8_t(reszta + 2); }},
        {"brak rekordu '.'", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::BrakKropek, [](std::vector<uint8_t>& d) {
             const uint32_t lba = d[r_boot + 2] | (d[r_boot + 3] << 8) | (d[r_boot + 4] << 16) | (d[r_boot + 5] << 24);
             d[lba * 2048 + 33] = 'X'; }},
        {"'.' wskazuje inny katalog", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::BrakKropek, [](std::vector<uint8_t>& d) {
             const uint32_t lba = d[r_boot + 2] | (d[r_boot + 3] << 8) | (d[r_boot + 4] << 16) | (d[r_boot + 5] << 24);
             le32(&d[lba * 2048 + 2], lba + 1); be32(&d[lba * 2048 + 6], lba + 1); }},
        {"katalog > 1 MiB", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::KatalogZaDuzy, [](std::vector<uint8_t>& d) {
             le32(&d[r_boot + 10], 513u * 2048); be32(&d[r_boot + 14], 513u * 2048); }},
        {"rozmiar katalogu nie wielokrotnosc 2048", "/BOOT/SYSTEM_OPERACYJNY.BIN", BladIso::RekordNiepoprawny, [](std::vector<uint8_t>& d) {
             le32(&d[r_boot + 10], 3000); be32(&d[r_boot + 14], 3000); }},
    };
    for (const M& m : mut) {
        Nosnik n{baza};
        m.f(n.d);
        PlikIso p;
        const BladIso b = otworz_i_znajdz(n, m.sc, &p);
        ++g_spr;
        if (b != m.ocz) {
            ++g_bledy;
            std::printf("FAIL mutacja '%s': oczekiwano '%s', jest '%s'\n", m.opis, opis_bledu_iso(m.ocz), opis_bledu_iso(b));
        }
    }
    // Nosnik obciety (ostatni sektor woluminu niedostepny) -> odmowa przed odczytem poza nosnikiem.
    Nosnik obc{std::vector<uint8_t>(baza.begin(), baza.end() - 4096)};
    PlikIso p;
    SPRAWDZ(otworz_i_znajdz(obc, "/BOOT/TAPETY.PAK", &p) == BladIso::RozmiarWoluminu);
    Nosnik maly{std::vector<uint8_t>(baza.begin(), baza.begin() + 10 * 2048)};
    SPRAWDZ(otworz_i_znajdz(maly, "/BOOT/TAPETY.PAK", &p) == BladIso::ZaMalyNosnik);
    (void)pvd;
}

static uint64_t g_los;
static uint32_t los() { g_los ^= g_los << 13; g_los ^= g_los >> 7; g_los ^= g_los << 17; return uint32_t(g_los); }

static void test_fuzz(const std::string& kat, const std::vector<Wpis>& m, uint64_t iteracje, uint64_t ziarno) {
    std::printf("[test] fuzzing mutacyjny: %llu wykonan, ziarno 0x%llx\n", (unsigned long long)iteracje, (unsigned long long)ziarno);
    g_los = ziarno;
    const std::vector<uint8_t> baza = wczytaj(kat + "/poprawny-rr.iso");
    // Obszar mutacji: deskryptory + struktury katalogow (pierwsze sektory az do pierwszych danych plikow).
    const size_t zakres = 64 * ISO_SEKTOR;
    uint64_t poprawne = 0, odrzucone = 0;
    std::vector<uint8_t> d = baza;
    for (uint64_t it = 0; it < iteracje; ++it) {
        const uint32_t n = 1 + los() % 6;
        std::vector<std::pair<size_t, uint8_t>> cofnij;
        for (uint32_t k = 0; k < n; ++k) {
            const size_t poz = 16 * ISO_SEKTOR + los() % (zakres - 16 * ISO_SEKTOR);
            cofnij.push_back({poz, d[poz]});
            const uint32_t op = los() % 4;
            d[poz] = op == 0 ? uint8_t(los()) : op == 1 ? uint8_t(d[poz] ^ (1u << (los() % 8))) : op == 2 ? 0 : 0xFF;
        }
        Nosnik nos{std::vector<uint8_t>()};
        nos.d.swap(d);
        PlikIso p;
        const Wpis& e = m[los() % m.size()];
        WoluminIso w;
        BladIso b = otworz_i_znajdz(nos, e.sc.c_str(), &p, &w);
        if (b == BladIso::Brak) {
            ++poprawne;
            // Wynik "poprawny" musi byc spojny: extent w woluminie, odczyt bez wyjscia poza nosnik (sprawdza atrapa).
            if (p.rozmiar <= 2 * 1024 * 1024) {
                std::vector<uint8_t> buf((uint64_t(p.rozmiar) + 2047) / 2048 * 2048);
                (void)iso_czytaj(w, p, buf.data(), buf.size());
            }
        } else {
            ++odrzucone;
        }
        nos.d.swap(d);
        for (auto it2 = cofnij.rbegin(); it2 != cofnij.rend(); ++it2) d[it2->first] = it2->second;
    }
    SPRAWDZ(d == baza);
    std::printf("  fuzz: poprawne=%llu odrzucone=%llu\n", (unsigned long long)poprawne, (unsigned long long)odrzucone);
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("uzycie: %s KATALOG_FIKSTUR [iteracje] [ziarno]\n", argv[0]); return 2; }
    const std::string kat = argv[1];
    const uint64_t iteracje = argc > 2 ? std::strtoull(argv[2], nullptr, 0) : 1000000;
    const uint64_t ziarno = argc > 3 ? std::strtoull(argv[3], nullptr, 0) : 0x42524236;
    std::vector<Wpis> m;
    std::ifstream f(kat + "/manifest.txt");
    std::string l;
    while (std::getline(f, l)) {
        std::istringstream s(l);
        Wpis e;
        if (s >> e.sc >> e.rozmiar >> e.ziarno) m.push_back(e);
    }
    SPRAWDZ(m.size() == 307);
    test_sciezki();
    test_poprawne(kat, m);
    test_mutacje(kat);
    test_fuzz(kat, m, iteracje, ziarno);
    std::printf("BRB testy ISO 9660: sprawdzenia=%d bledy=%d\n", g_spr, g_bledy);
    return g_bledy ? 1 : 0;
}
