// BRB - generator zasobow menu graficznego (narzedzie hosta; nie trafia do obrazu EFI).
//
// BRB nie parsuje PNG ani TTF/OTF. Logo i glify sa przeliczane tutaj, w czasie przygotowania zrodel, do masek
// pokrycia 4-bitowych (dwa piksele w bajcie, starsza polowka po lewej) w naglowku C++:
//   - logo: maska alfa oficjalnego obrazy/logo.png z istniejacego naglowka jadro/gui/logo_maska_dane.h
//     (narzedzia/generuj_maske_logo.py; suma kontrolna PNG przenoszona i sprawdzana testem),
//   - glify: kontury Noto Sans (SIL OFL 1.1) rasteryzowane stb_truetype, jak napisy ekranu powitalnego;
//     strzalki z opisu klawiszy pochodza z DejaVu Sans, bo Noto Sans ich nie ma.
// Zestaw znakow jest staly: ASCII 0x20-0x7E, polskie litery i podstawowa interpunkcja. Duza czcionka sluzy tylko
// dwom stalym naglowkom, wiec zawiera wylacznie ich znaki.
//
// Uzycie: make brb-zasoby-grafiki. Wynik jest deterministyczny i wersjonowany.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "bsf/vendor/stb_truetype.h"
#include "jadro/gui/logo_maska_dane.h"

namespace {

constexpr int STRZALKI[] = {0x2191, 0x2193};      // tylko MALA
struct Rozmiar { const char* nazwa; bool pogrubiona; int em; };
const char NAGLOWKI[] = " ?BURSZTYN OSRozruch przerwany";
const Rozmiar ROZMIARY[] = {{"MALA", false, 18}, {"SREDNIA", false, 24}, {"DUZA", true, 36}};

std::vector<int> znaki(const Rozmiar& r) {
    std::vector<int> z;
    if (r.pogrubiona) {
        const std::string n = NAGLOWKI;
        for (int c = 0x20; c <= 0x7E; ++c)
            if (n.find(char(c)) != std::string::npos) z.push_back(c);
        return z;
    }
    for (int c = 0x20; c <= 0x7E; ++c) z.push_back(c);
    for (int c : {0xA9, 0xAB, 0xB0, 0xB7, 0xBB, 0xD3, 0xD7, 0xF3, 0x104, 0x105, 0x106, 0x107, 0x118, 0x119, 0x141, 0x142,
                  0x143, 0x144, 0x15A, 0x15B, 0x179, 0x17A, 0x17B, 0x17C, 0x2013, 0x2014, 0x201D, 0x201E, 0x2026})
        z.push_back(c);
    if (r.em == 18) z.insert(z.end(), std::begin(STRZALKI), std::end(STRZALKI));
    return z;   // rosnaco: BRB szuka polowkowo
}

std::vector<uint8_t> wczytaj(const char* p) {
    std::vector<uint8_t> d;
    FILE* f = std::fopen(p, "rb");
    if (!f) { std::perror(p); std::exit(1); }
    for (int c; (c = std::fgetc(f)) != EOF;) d.push_back(uint8_t(c));
    std::fclose(f);
    return d;
}

uint32_t fnv(const std::vector<uint8_t>& d) {
    uint32_t h = 0x811C9DC5u;
    for (uint8_t b : d) h = (h ^ b) * 0x01000193u;
    return h;
}

// 8 bitow -> 4 bity, wiersze wyrownane do bajtu.
void spakuj(const uint8_t* p, int w, int h, std::vector<uint8_t>& wy) {
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; x += 2) {
            const int a = (p[y * w + x] * 15 + 127) / 255;
            const int b = x + 1 < w ? (p[y * w + x + 1] * 15 + 127) / 255 : 0;
            wy.push_back(uint8_t(a << 4 | b));
        }
}

void tablica(FILE* f, const char* nazwa, const std::vector<uint8_t>& d) {
    std::fprintf(f, "constexpr uint8_t %s[%zu] = {", nazwa, d.size());
    for (size_t i = 0; i < d.size(); ++i) std::fprintf(f, "%s%u,", i % 32 ? "" : "\n    ", d[i]);
    std::fprintf(f, "\n};\n");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) {
        std::fprintf(stderr, "uzycie: %s NotoSans-Regular.otf NotoSans-Bold.otf DejaVuSans.ttf WYJSCIE.h\n", argv[0]);
        return 1;
    }
    const std::vector<uint8_t> dane[3] = {wczytaj(argv[1]), wczytaj(argv[2]), wczytaj(argv[3])};
    stbtt_fontinfo f[3];
    for (int i = 0; i < 3; ++i)
        if (!stbtt_InitFont(&f[i], dane[i].data(), stbtt_GetFontOffsetForIndex(dane[i].data(), 0))) {
            std::fprintf(stderr, "niepoprawna czcionka %s\n", argv[1 + i]);
            return 1;
        }
    FILE* wy = std::fopen(argv[4], "wb");
    if (!wy) { std::perror(argv[4]); return 1; }
    std::fprintf(wy,
        "// PLIK GENEROWANY przez narzedzia/brb/generuj_zasoby_grafiki.cpp (make brb-zasoby-grafiki) -- nie edytowac.\n"
        "// Logo: maska alfa oficjalnego obrazy/logo.png (przez jadro/gui/logo_maska_dane.h).\n"
        "// Glify: Noto Sans Regular/Bold v2.015, SIL OFL 1.1 (czcionki/otf/LICENSE-NotoSans.txt).\n"
        "// Strzalki: DejaVu Sans (czcionki/ttf/LICENSE-DejaVu.txt).\n"
        "// Dolaczany wylacznie przez plotno.cpp (jedna kopia danych). Maski 4-bitowe: dwa piksele w bajcie, starsza polowka po lewej, wiersze wyrownane do bajtu.\n"
        "#ifndef BRB_ZASOBY_GRAFIKI_DANE_H\n#define BRB_ZASOBY_GRAFIKI_DANE_H\n\n#include \"plotno.h\"\n\n"
        "namespace brb::zasoby {\n");
    std::fprintf(wy, "constexpr uint32_t SUMA_LOGO_PNG = 0x%08Xu;\n", BursztynLogo::SUMA_KONTROLNA_ZRODLA);
    std::fprintf(wy, "constexpr uint32_t SUMA_CZCIONKI[3] = {0x%08Xu, 0x%08Xu, 0x%08Xu};\n", fnv(dane[0]), fnv(dane[1]),
                 fnv(dane[2]));
    std::vector<uint8_t> logo;
    spakuj(BursztynLogo::MASKA, BursztynLogo::SZEROKOSC, BursztynLogo::WYSOKOSC, logo);
    tablica(wy, "PIKSELE_LOGO", logo);
    std::fprintf(wy, "extern const Maska LOGO = {PIKSELE_LOGO, %d, %d};\n", BursztynLogo::SZEROKOSC, BursztynLogo::WYSOKOSC);
    std::vector<uint8_t> suma_danych = logo;
    for (const Rozmiar& r : ROZMIARY) {
        const std::vector<int> z = znaki(r);
        std::fprintf(wy, "constexpr uint16_t ZNAKI_%s[%zu] = {", r.nazwa, z.size());
        for (size_t i = 0; i < z.size(); ++i) std::fprintf(wy, "%s0x%X,", i % 16 ? "" : "\n    ", z[i]);
        std::fprintf(wy, "\n};\n");
        std::vector<uint8_t> piksele;
        std::string opisy;
        int gora = 0, dol = 0;
        for (int cp : z) {
            const stbtt_fontinfo& c = f[cp >= STRZALKI[0] ? 2 : r.pogrubiona];
            const float s = stbtt_ScaleForMappingEmToPixels(&c, float(r.em));
            if (!stbtt_FindGlyphIndex(&c, cp)) { std::fprintf(stderr, "brak glifu U+%04X\n", cp); return 3; }
            int adv = 0, lsb = 0, x0, y0, x1, y1;
            stbtt_GetCodepointHMetrics(&c, cp, &adv, &lsb);
            stbtt_GetCodepointBitmapBox(&c, cp, s, s, &x0, &y0, &x1, &y1);
            const int w = x1 - x0, h = y1 - y0;
            const size_t poz = piksele.size();
            if (w > 0 && h > 0) {
                std::vector<uint8_t> m(size_t(w) * size_t(h));
                stbtt_MakeCodepointBitmap(&c, m.data(), w, h, w, s, s, cp);
                spakuj(m.data(), w, h, piksele);
                if (-y0 > gora) gora = -y0;
                if (y1 > dol) dol = y1;
            }
            char b[96];
            std::snprintf(b, sizeof b, "    {%zu, %d, %d, %d, %d, %d},\n", poz, w > 0 ? w : 0, h > 0 ? h : 0, x0, -y0,
                          int(std::lround(adv * s * 64)));
            opisy += b;
        }
        tablica(wy, (std::string("PIKSELE_") + r.nazwa).c_str(), piksele);
        std::fprintf(wy, "constexpr Glif GLIFY_%s[%zu] = {\n%s};\n", r.nazwa, z.size(), opisy.c_str());
        std::fprintf(wy, "// em = %d px\nextern const Czcionka %s = {ZNAKI_%s, GLIFY_%s, %zu, PIKSELE_%s, sizeof(PIKSELE_%s), %d, %d};\n",
                     r.em, r.nazwa, r.nazwa, r.nazwa, z.size(), r.nazwa, r.nazwa, gora, dol);
        suma_danych.insert(suma_danych.end(), piksele.begin(), piksele.end());
        std::printf("[BRB-ZASOBY] %s: %zu znakow, %zu B masek, gora %d dol %d\n", r.nazwa, z.size(), piksele.size(), gora, dol);
    }
    std::fprintf(wy, "constexpr uint32_t SUMA_DANYCH = 0x%08Xu;   // FNV-1a: LOGO, potem maski glifow\n", fnv(suma_danych));
    std::fprintf(wy, "}  // namespace brb::zasoby\n\n#endif\n");
    std::fclose(wy);
    std::printf("[BRB-ZASOBY] logo %dx%d: %zu B; lacznie masek %zu B\n", BursztynLogo::SZEROKOSC, BursztynLogo::WYSOKOSC,
                logo.size(), suma_danych.size());
    return 0;
}
