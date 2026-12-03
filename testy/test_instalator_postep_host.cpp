// Faza 6-R-P: wlasnosci pomocnikow postepu instalatora (jadro/gui/instalator_format.h), wyczerpujaco.
// - instalator_postep_nowy: wynik >= obecny (monotonicznosc), <= 100, 100 tylko z complete=true;
// - instalator_etap_postepu_poprawny: etap nie maleje i nie wychodzi poza POSTEP_COMPLETE;
// - instalator_podpostep: wynik w [poczatek, koniec] i niemalejacy wzgledem 'wykonane'.
#include "jadro/gui/instalator_format.h"
#include <cstdio>

static int bledy = 0;
#define CHECK(x) do { if (!(x)) { ++bledy; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

int main() {
    for (uint32_t o = 0; o <= 120; ++o)
        for (uint32_t z = 0; z <= 120; ++z)
            for (int c = 0; c < 2; ++c) {
                const uint32_t w = instalator_postep_nowy(o, z, c != 0);
                CHECK(w <= 100);
                CHECK(w >= (o > 100 ? 100 : o));
                if (!c && o < 100) CHECK(w <= 99);
            }
    // Ciag symulowany: dowolne zadania (takze malejace) daja ciag niemalejacy; 100 dopiero po complete.
    uint32_t p = 0, ziarno = 12345;
    for (int i = 0; i < 100000; ++i) {
        ziarno = ziarno * 1103515245u + 12345u;
        const uint32_t n = instalator_postep_nowy(p, (ziarno >> 8) % 101, false);
        CHECK(n >= p && n <= 99);
        p = n;
    }
    CHECK(instalator_postep_nowy(p, 100, true) == 100);
    for (uint32_t a = 0; a <= 9; ++a)
        for (uint32_t b = 0; b <= 9; ++b)
            CHECK(instalator_etap_postepu_poprawny(a, b) == (a <= POSTEP_COMPLETE && b <= POSTEP_COMPLETE && b >= a));
    for (uint32_t razem = 0; razem <= 300; ++razem) {
        uint32_t poprz = 75;
        for (uint32_t wyk = 0; wyk <= razem + 3; ++wyk) {
            const uint32_t v = instalator_podpostep(75, 92, wyk, razem);
            CHECK(v >= 75 && v <= 92);
            CHECK(v >= poprz);
            poprz = v;
        }
    }
    CHECK(instalator_podpostep(75, 92, 0xFFFFFFFFu, 0xFFFFFFFFu) == 92);
    CHECK(instalator_podpostep(92, 75, 1, 2) == 92);
    std::printf("test_instalator_postep_host: %s (%d bledow)\n", bledy ? "FAIL" : "PASS", bledy);
    return bledy ? 1 : 0;
}
