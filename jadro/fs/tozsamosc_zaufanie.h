#pragma once
// Domyslna niezmienna konfiguracja zaufania BSTA (Etap 5B.3, decyzja B04).
// Zwykle jadro oraz obraz deweloperski MUSZA uzywac pustej konfiguracji {}.
// Brak kluczy produkcyjnych, brak wbudowanych kluczy testowych.
#include "tozsamosc_produktu.h"

#ifdef BURSZTYN_TEST_TRUST_FIXTURE
#include "tozsamosc_zaufanie_test_fixture.h"
#endif

namespace TozsamoscZaufanie {
inline constexpr uint64_t REWIZJA_DOMYSLNA = 0;
inline constexpr TozsamoscProduktu::Konfiguracja KONFIGURACJA_PUSTA = {
    nullptr, 0, nullptr, 0, REWIZJA_DOMYSLNA
};

inline TozsamoscProduktu::Konfiguracja domyslna() {
#ifdef BURSZTYN_TEST_TRUST_FIXTURE
    return test_fixture_konfiguracja();
#else
    return KONFIGURACJA_PUSTA;
#endif
}
} // namespace TozsamoscZaufanie
