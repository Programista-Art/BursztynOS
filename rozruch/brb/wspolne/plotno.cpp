#include "plotno.h"

#include "zasoby_grafiki_dane.h"

namespace brb {

namespace {

// Pokrycie 0..15 -> kolor miedzy tlem a kolorem, kanal po kanale.
uint32_t mieszaj(uint32_t tlo, uint32_t kolor, uint32_t a, uint32_t maks) {
    uint32_t w = 0;
    for (uint32_t s = 0; s < 24; s += 8) {
        const uint32_t t = (tlo >> s) & 0xFF, k = (kolor >> s) & 0xFF;
        w |= ((t * (maks - a) + k * a + maks / 2) / maks) << s;
    }
    return w;
}

uint32_t pokrycie(const uint8_t* m, uint32_t szer, uint32_t x, uint32_t y) {
    const uint8_t b = m[y * ((szer + 1) / 2) + x / 2];
    return x & 1 ? b & 15u : b >> 4;
}

struct Zakres { int64_t od, do_; };
Zakres przytnij(int64_t od, int64_t dlugosc, uint32_t granica) {
    Zakres z{od < 0 ? 0 : od, od + dlugosc};
    if (z.do_ > int64_t(granica)) z.do_ = granica;
    return z;
}

// Glif powiekszony calkowita skala z interpolacja dwuliniowa (skala 1: dokladna maska).
void rysuj_glif(const Plotno& p, const Czcionka& c, const Glif& g, uint32_t skala, int64_t x, int64_t y, uint32_t kolor,
                uint32_t tlo) {
    if (g.szer == 0 || g.wys == 0) return;
    const uint8_t* m = c.piksele + g.poczatek;
    const int64_t s = skala, zapas = skala > 1 ? s / 2 : 0;
    const int64_t gx = x - zapas, gy = y - zapas;
    const Zakres zx = przytnij(gx, g.szer * s + 2 * zapas, p.szer), zy = przytnij(gy, g.wys * s + 2 * zapas, p.wys);
    auto probka = [&](int64_t mx, int64_t my) -> uint32_t {
        return mx < 0 || my < 0 || mx >= g.szer || my >= g.wys ? 0 : pokrycie(m, g.szer, uint32_t(mx), uint32_t(my));
    };
    for (int64_t py = zy.od; py < zy.do_; ++py) {
        volatile uint32_t* w = p.piksele + uint64_t(py) * p.krok;
        for (int64_t px = zx.od; px < zx.do_; ++px) {
            uint32_t a, maks;
            if (s == 1) {
                a = probka(px - gx, py - gy);
                maks = 15;
            } else {
                // Srodek piksela w ukladzie maski, w 1/(2s); +2s: bez dzielenia liczb ujemnych.
                const int64_t fx = 2 * (px - x) + 1 - s + 2 * s, fy = 2 * (py - y) + 1 - s + 2 * s;
                const int64_t mx = fx / (2 * s) - 1, my = fy / (2 * s) - 1;
                const uint32_t ux = uint32_t(fx % (2 * s)), uy = uint32_t(fy % (2 * s)), d = uint32_t(2 * s);
                a = (probka(mx, my) * (d - ux) + probka(mx + 1, my) * ux) * (d - uy) +
                    (probka(mx, my + 1) * (d - ux) + probka(mx + 1, my + 1) * ux) * uy;
                maks = 15 * d * d;
            }
            if (a) w[px] = mieszaj(tlo, kolor, a, maks);
        }
    }
}

const Glif& glif_lub_zastepczy(const Czcionka& c, char16_t z) {
    const Glif* g = znajdz_glif(c, z);
    return g ? *g : *znajdz_glif(c, u'?');   // obecnosc '?' gwarantuje czcionka_poprawna()
}

}  // namespace

void rysuj_prostokat(const Plotno& p, int32_t x, int32_t y, int32_t szer, int32_t wys, uint32_t kolor) {
    if (szer <= 0 || wys <= 0) return;
    const Zakres zx = przytnij(x, szer, p.szer), zy = przytnij(y, wys, p.wys);
    for (int64_t py = zy.od; py < zy.do_; ++py) {
        volatile uint32_t* w = p.piksele + uint64_t(py) * p.krok;
        for (int64_t px = zx.od; px < zx.do_; ++px) w[px] = kolor;
    }
}

const Glif* znajdz_glif(const Czcionka& c, char16_t z) {
    uint32_t a = 0, b = c.liczba;
    while (a < b) {
        const uint32_t s = (a + b) / 2;
        if (c.znaki[s] == z) return &c.glify[s];
        if (c.znaki[s] < z) a = s + 1; else b = s;
    }
    return nullptr;
}

uint32_t rysuj_tekst(const Plotno& p, const Czcionka& c, uint32_t skala, int32_t x, int32_t y, const char16_t* t, uint32_t n,
                     uint32_t kolor, uint32_t tlo) {
    uint64_t pioro = 0;   // 1/64 px przed skalowaniem
    for (uint32_t i = 0; i < n; ++i) {
        const Glif& g = glif_lub_zastepczy(c, t[i]);
        const int64_t s = skala;
        rysuj_glif(p, c, g, skala, x + int64_t((pioro * skala + 32) / 64) + g.x * s, y - g.gora * s, kolor, tlo);
        pioro += g.krok;
    }
    return uint32_t((pioro * skala + 63) / 64);
}

uint32_t szerokosc_tekstu(const Czcionka& c, uint32_t skala, const char16_t* t, uint32_t n) {
    uint64_t pioro = 0;
    for (uint32_t i = 0; i < n; ++i) pioro += glif_lub_zastepczy(c, t[i]).krok;
    return uint32_t((pioro * skala + 63) / 64);
}

uint32_t szerokosc_maski(const Maska& m, uint32_t wys) {
    if (wys > m.wys) wys = m.wys;
    return m.wys ? (m.szer * wys + m.wys / 2) / m.wys : 0;
}

void rysuj_maske(const Plotno& p, const Maska& m, int32_t x, int32_t y, uint32_t wys, uint32_t kolor, uint32_t tlo) {
    const uint32_t msz = m.szer, mwys = m.wys;
    if (wys > mwys) wys = mwys;
    const uint32_t szer = szerokosc_maski(m, wys);
    if (szer == 0 || wys == 0) return;
    const Zakres zx = przytnij(x, szer, p.szer), zy = przytnij(y, wys, p.wys);
    for (int64_t py = zy.od; py < zy.do_; ++py) {
        volatile uint32_t* w = p.piksele + uint64_t(py) * p.krok;
        const uint32_t ry = uint32_t(py - y);
        const uint32_t y0 = ry * mwys / wys, y1 = (ry + 1) * mwys / wys;      // wys <= mwys: y1 > y0
        for (int64_t px = zx.od; px < zx.do_; ++px) {
            const uint32_t rx = uint32_t(px - x);
            const uint32_t x0 = rx * msz / szer;
            uint32_t x1 = (rx + 1) * msz / szer;
            if (x1 <= x0) x1 = x0 + 1;
            uint32_t suma = 0;
            for (uint32_t my = y0; my < y1; ++my)
                for (uint32_t mx = x0; mx < x1; ++mx) suma += pokrycie(m.piksele, msz, mx, my);
            if (suma) w[px] = mieszaj(tlo, kolor, suma, 15 * (y1 - y0) * (x1 - x0));
        }
    }
}

bool czcionka_poprawna(const Czcionka& c) {
    if (!c.znaki || !c.glify || !c.piksele || c.liczba == 0) return false;
    for (uint32_t i = 0; i < c.liczba; ++i) {
        if (i && c.znaki[i] <= c.znaki[i - 1]) return false;
        const Glif& g = c.glify[i];
        const uint32_t bajty = ((g.szer + 1u) / 2) * g.wys;
        if (g.poczatek > c.rozmiar || bajty > c.rozmiar - g.poczatek) return false;
    }
    return znajdz_glif(c, u'?') != nullptr;
}

bool zasoby_grafiki_poprawne() {
    using namespace zasoby;
    uint32_t h = 0x811C9DC5u;
    auto dolicz = [&h](const uint8_t* d, uint32_t n) { for (uint32_t i = 0; i < n; ++i) h = (h ^ d[i]) * 0x01000193u; };
    dolicz(LOGO.piksele, (LOGO.szer + 1) / 2 * LOGO.wys);
    const Czcionka* const czcionki[] = {&MALA, &SREDNIA, &DUZA};
    for (const Czcionka* c : czcionki) {
        if (!czcionka_poprawna(*c)) return false;
        dolicz(c->piksele, c->rozmiar);
    }
    return h == SUMA_DANYCH;
}

}  // namespace brb
