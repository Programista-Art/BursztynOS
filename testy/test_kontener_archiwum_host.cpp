// Testy hosta: bundla kontenera jako kontener BZP3 (jadro/fs/galeria_pak.h) + walidacja wpisu glowa
// jadrowa (jadro/kontener/kontener_manifest.h). Cel: udowodnic, ze NIE trzeba nowego formatu archiwum -
// wystarczy wstrzyknac PredykatRozszerzenia (galeria_pak.h:110) i separator '~' (nazwa_poprawna odrzuca
// '/' i '\', galeria_pak.h:73). Opcjonalny argument: sciezka prawdziwej bundli z narzedzia/kontener_pak.py.
#include "../jadro/fs/galeria_pak.h"
#include "../jadro/kontener/kontener_manifest.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace GaleriaPak;

static int g_ok = 0, g_fail = 0;
#define CHECK(c)                                                      \
    do {                                                              \
        if (c) {                                                      \
            ++g_ok;                                                   \
        } else {                                                      \
            ++g_fail;                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
        }                                                             \
    } while (0)

// --- SHA-256 referencyjna (tylko testy; jadro ma podpis_sha256 z zaleznosciami) ---
static uint32_t rr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
static bool sha256(const uint8_t* d, uint64_t n, uint8_t out[32]) {
    static const uint32_t K[64] = {0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::vector<uint8_t> m(d, d + n);
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; --i) m.push_back(static_cast<uint8_t>((n * 8) >> (i * 8)));
    for (size_t o = 0; o < m.size(); o += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (uint32_t(m[o + 4 * i]) << 24) | (uint32_t(m[o + 4 * i + 1]) << 16) |
                   (uint32_t(m[o + 4 * i + 2]) << 8) | m[o + 4 * i + 3];
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rr(w[i - 15], 7) ^ rr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rr(w[i - 2], 17) ^ rr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], dd = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rr(e, 6) ^ rr(e, 11) ^ rr(e, 25), ch = (e & f) ^ (~e & g), t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rr(a, 2) ^ rr(a, 13) ^ rr(a, 22), mj = (a & b) ^ (a & c) ^ (b & c), t2 = S0 + mj;
            hh = g; g = f; f = e; e = dd + t1; dd = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += dd; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 4; ++j) out[4 * i + j] = static_cast<uint8_t>(h[i] >> (24 - 8 * j));
    return true;
}

// Predykat wpisu bundli: rozszerzenie z glowy kontenera, nazwa po '~' tez z niej.
static bool uak_rozszerzenie(const uint8_t* n, uint32_t dl) {
    if (!n || dl == 0 || dl > 63) return false;
    char buf[64];
    for (uint32_t i = 0; i < dl; ++i) buf[i] = static_cast<char>(n[i]);
    buf[dl] = '\0';
    return KontenerManifest::nazwa_wpisu_poprawna(buf, dl) &&
           KontenerManifest::rozszerzenie_dozwolone(buf, dl);
}

static void p32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>(x >> (8 * i)));
}

struct Dane {
    std::string nazwa;
    std::vector<uint8_t> bajty;
};

// Buduje kontener BZP3 dokladnie jak narzedzia/kontener_pak.py (ten sam uklad i te same pola).
static std::vector<uint8_t> zbuduj(const std::vector<Dane>& wpisy, int przesun_tabeli = 0,
                                  bool popsuj_sume = false, bool zostaw_ogon = false) {
    std::vector<uint8_t> tabela;
    uint32_t poz = ROZMIAR_NAGLOWKA;
    for (const auto& w : wpisy) poz += static_cast<uint32_t>(1 + w.nazwa.size() + 12);
    poz += static_cast<uint32_t>(przesun_tabeli);
    std::vector<uint8_t> dane;
    for (const auto& w : wpisy) {
        tabela.push_back(static_cast<uint8_t>(w.nazwa.size()));
        tabela.insert(tabela.end(), w.nazwa.begin(), w.nazwa.end());
        p32(tabela, static_cast<uint32_t>(w.bajty.size()));
        p32(tabela, poz);
        p32(tabela, crc32(w.bajty.data(), w.bajty.size()));
        poz += static_cast<uint32_t>(w.bajty.size());
        dane.insert(dane.end(), w.bajty.begin(), w.bajty.end());
    }
    std::vector<uint8_t> out;
    out.insert(out.end(), {'B', 'Z', 'P', '3'});
    p32(out, WERSJA);
    p32(out, static_cast<uint32_t>(wpisy.size()));
    p32(out, static_cast<uint32_t>(tabela.size()));
    uint8_t skrot[32];
    sha256(tabela.data(), tabela.size(), skrot);
    if (popsuj_sume) skrot[0] = static_cast<uint8_t>(skrot[0] ^ 0xFF);
    out.insert(out.end(), skrot, skrot + 32);
    out.insert(out.end(), tabela.begin(), tabela.end());
    out.insert(out.end(), dane.begin(), dane.end());
    if (zostaw_ogon) out.push_back(0);
    return out;
}

static std::vector<uint8_t> slowo(const char* s) {
    return std::vector<uint8_t>(s, s + std::strlen(s));
}

static Blad blad(const std::vector<uint8_t>& blob, uint32_t* liczba = nullptr) {
    std::vector<Wpis> w(MAKS_WPISOW);
    uint32_t n = 0;
    const Blad b = parsuj(blob.data(), blob.size(), w.data(), &n, sha256, uak_rozszerzenie);
    if (liczba) *liczba = n;
    return b;
}

static bool przejsciowy(const std::vector<uint8_t>& blob, uint32_t* liczba = nullptr) {
    const Blad b = blad(blob, liczba);
    if (b != Blad::OK) std::printf("  odrzucone: %s\n", opis(b));
    return b == Blad::OK;
}

// Odrzucenie Z KONKRETNEGO powodu, nie "jakiegokolwiek" - inaczej test przechodzi tez wtedy,
// gdy archiwum wywala sie na cos nieistotnego (np. zly uklad) i nic nie udowadnia.
static bool odrzucone(const std::vector<uint8_t>& blob, Blad oczekiwany) {
    const Blad b = blad(blob);
    if (b != oczekiwany) std::printf("  %s, oczekiwano: %s\n", opis(b), opis(oczekiwany));
    return b == oczekiwany;
}

// Ten sam archiwum, ale bez jawnego predykatu: parsuj() bierze wartosc domyslowa
// rozszerzenie_obrazu (galeria_pak.h:111). Tak czyta kontener BZP3 kazdy kod, ktory nie pamietal
// o predykacie .uak - to jest dokladnie ryzyko R12, wiec test musi mierzyc roznice miedzy tymi dwojgiem.
static Blad blad_bez_predykatu(const std::vector<uint8_t>& blob, uint32_t* liczba = nullptr) {
    std::vector<Wpis> w(MAKS_WPISOW);
    uint32_t n = 0;
    const Blad b = parsuj(blob.data(), blob.size(), w.data(), &n, sha256);
    if (liczba) *liczba = n;
    return b;
}

int main(int argc, char** argv) {
    // --- pozytywna bundla wzorcowa ---
    std::vector<Dane> wpisy = {
        {"kontener.cfg", slowo("kontener = 1\nid = \"mikro-edytor\"\n")},
        {"opis.aplikacji", slowo("poziom_zaufania = 5\nplik_startowy = \"jd/edytor.bur\"\n")},
        {"jd~edytor.bur", std::vector<uint8_t>(256, 0x5A)},
        {"zasoby~opis.txt", slowo("zasoba")},
    };
    auto blob = zbuduj(wpisy);
    uint32_t liczba = 0;
    CHECK(przejsciowy(blob, &liczba));
    CHECK(liczba == 4);

    // --- klasa bledow: to samo archiwum, ale z zawartoscia, ktorej jadro nie ma przyjac ---
    auto z_kreska = wpisy;
    z_kreska[2].nazwa = "jd/edytor.bur";                       // separator katalogu w nazwie wpisu
    CHECK(odrzucone(zbuduj(z_kreska), Blad::Nazwa));
    auto z_przekrocznikiem = wpisy;
    z_przekrocznikiem[2].nazwa = std::string(64, 'a') + ".bur";   // ponad MAKS_NAZWA = 63
    CHECK(odrzucone(zbuduj(z_przekrocznikiem), Blad::Tabela));
    auto z_ucieczka = wpisy;
    z_ucieczka[3].nazwa = "..~opis.txt";                       // '~..' po rozwinieciu = ucieczka
    CHECK(odrzucone(zbuduj(z_ucieczka), Blad::Rozszerzenie));
    CHECK(!KontenerManifest::nazwa_wpisu_poprawna("..~opis.txt", 11));
    CHECK(!KontenerManifest::nazwa_wpisu_poprawna("zasoby~..~opis.txt", 18));
    CHECK(!KontenerManifest::sciezka_wewnetrzna("../jadro/edytor.bur", 19));
    auto z_bibs = wpisy;
    z_bibs.push_back({"libc~so.6", std::vector<uint8_t>(16, 1)});   // kontener nie daje hoscie bibliotek
    CHECK(odrzucone(zbuduj(z_bibs), Blad::Rozszerzenie));
    auto z_dupe = wpisy;
    z_dupe.push_back({"JD~edytor.bur", std::vector<uint8_t>(256, 0x5A)});  // ten sam wpis inna wielkoscia liter
    CHECK(odrzucone(zbuduj(z_dupe), Blad::Duplikat));
    auto z_puste = wpisy;
    z_puste[0].bajty.clear();                                  // kontener BZP3 nie niesie zerowych wpism
    CHECK(odrzucone(zbuduj(z_puste), Blad::Rozmiar));
    CHECK(odrzucone(zbuduj(wpisy, 0, true), Blad::SumaTabeli));   // zla suma SHA-256 tabeli
    CHECK(odrzucone(zbuduj(wpisy, 4, false, false), Blad::Uklad)); // luka miedzy tabela a danymi
    CHECK(odrzucone(zbuduj(wpisy, 0, false, true), Blad::Uklad));  // ogon bajtow po ostatnim wpisie

    // --- R12: ochrona przed ucieczka sciezki NIE jest wlasciwoscia kontenera BZP3, tylko predykatu ---
    // Powyzej asercja mowi tylko "odrzucone". To za malo: nie rozroznia obrony przed ucieczka od
    // odrzucenia przez biala liste rozszerzen. Ponizsze pary mierza roznice bezposrednio - ten sam
    // bajt-w-bajt archiwum wchodzi z domyslnym predykatem galerii i jest wyrzucany z jawnym.
    {
        static const char* ucieczki[] = {
            "zasoby~..~ikona.png", "..~ikona.png", "zasoby~..~..~ikona.png", "a~..~b~c.png"
        };
        for (const char* u : ucieczki) {
            const size_t dl = std::strlen(u);
            const uint8_t* b = reinterpret_cast<const uint8_t*>(u);
            // 1) nazwa_poprawna nie widzi problemu: '..' jako segment po '~' jej nie rusza (galeria_pak.h:70).
            CHECK(nazwa_poprawna(b, static_cast<uint32_t>(dl)));
            // 2) i domyslny predykat galerii tez nie widzi, o ile rozszerzenie jest obrazkowe.
            CHECK(rozszerzenie_obrazu(b, static_cast<uint32_t>(dl)));
            // 3) LUKA: bez predykatu .uak cale archiwum przechodzi.
            std::vector<Dane> w = {
                {"tapeta.png", std::vector<uint8_t>(64, 0x11)},
                {u, std::vector<uint8_t>(64, 0x22)},
            };
            const auto blob_ucieczka = zbuduj(w);
            uint32_t liczka = 0;
            if (blad_bez_predykatu(blob_ucieczka, &liczka) != Blad::OK) {
                std::printf("  R12: %s nie zostalo przyjete bez predykatu - asercja przestala mierzyc luke\n", u);
                ++g_fail;
            } else {
                ++g_ok;
            }
            CHECK(liczka == 2);
            // 4) Z jawnym predykatem bundli: odrzucone, a nie "jakos tam".
            CHECK(odrzucone(blob_ucieczka, Blad::Rozszerzenie));
            CHECK(!KontenerManifest::nazwa_wpisu_poprawna(u, dl));
        }
        // Ta sama ucieczka z rozszerzeniem spoza galerii NIE dowodzi ochrony: padla na '.txt', nie na '..'.
        const char* txt = "zasoby~..~opis.txt";
        const uint8_t* tb = reinterpret_cast<const uint8_t*>(txt);
        CHECK(nazwa_poprawna(tb, 18));
        CHECK(!rozszerzenie_obrazu(tb, 18));
        auto blob_txt = zbuduj({{"tapeta.png", std::vector<uint8_t>(64, 0x11)},
                                {txt, std::vector<uint8_t>(64, 0x22)}});
        CHECK(blad_bez_predykatu(blob_txt) == Blad::Rozszerzenie);
        std::printf("  R12: bez predykatu .uak ucieczka z '.png' wchodzi, z '.txt' pada na rozszerzeniu\n");
    }

    // --- prawidlowe nazwy: '~' nie jest znakiem segmentu? JEST (dozwolony jako separator, nie w segmentach)
    auto ok_nazwa = wpisy;
    ok_nazwa[1].nazwa = "opis.aplikacji";
    CHECK(przejsciowy(zbuduj(ok_nazwa)));
    auto zly_segm = wpisy;
    zly_segm[3].nazwa = "zasoby~~opis.txt";                    // pusty segment
    CHECK(odrzucone(zbuduj(zly_segm), Blad::Rozszerzenie));

    // --- uklad bajtowy: ten sam co narzedzia/kontener_pak.py (naglowek + tabela + dane bez wypelnienia)
    uint64_t tabela = 0, dane = 0;
    for (const auto& w : wpisy) {
        tabela += 1 + w.nazwa.size() + 12;
        dane += w.bajty.size();
    }
    CHECK(blob.size() == ROZMIAR_NAGLOWKA + tabela + dane);
    CHECK(blob.size() == 48 + tabela + dane && ROZMIAR_NAGLOWKA == 48);

    // --- prawdziwa bundla z narzedzia/kontener_pak.py (opcjonalnie) ---
    if (argc > 1) {
        std::FILE* f = std::fopen(argv[1], "rb");
        if (!f) {
            std::printf("NIE MA PLIKU: %s\n", argv[1]);
            return 1;
        }
        std::fseek(f, 0, SEEK_END);
        const long rozmiar = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        std::vector<uint8_t> dane(static_cast<size_t>(rozmiar));
        const size_t czytane = std::fread(dane.data(), 1, dane.size(), f);
        std::fclose(f);
        CHECK(czytane == dane.size());
        uint32_t n = 0;
        if (!przejsciowy(dane, &n)) {
            std::printf("FAIL: prawdziwa bundla odrzucona przez parser jadra: %s\n", argv[1]);
            ++g_fail;
        } else {
            std::printf("prawdziwa bundla: %zu B, %u plikow - ACCEPTED przez GaleriaPak::parsuj\n",
                        dane.size(), n);
            ++g_ok;
        }
    }

    std::printf("kontener_archiwum: %d PASS, %d FAIL\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
