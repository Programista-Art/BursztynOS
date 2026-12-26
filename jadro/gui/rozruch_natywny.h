#pragma once
// Natywna instalacja BPR: manifest ladunku rozruchowego (modul installer.manifest) i BRB.CFG zainstalowanego systemu.
// Czysty kod, wspolny dla jadra (jadro/gui/instalator.cpp) i testow hosta. Opis: docs/brb/bpr-native-uefi-installation.md.
#include <stddef.h>
#include <stdint.h>

namespace RozruchNatywny {

struct Plik { uint32_t rozmiar; uint8_t skrot[32]; };
struct Manifest { Plik bpr, jadro; };

inline int cyfra_hex(uint8_t c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

// Dokladna postac (narzedzia/brb/zbuduj_iso_brb6.py), bez spacji dodatkowych i bez niczego po ostatnim wierszu:
//   BURSZTYN-ROZRUCH 1\n
//   bpr <rozmiar> <sha256, 64 male cyfry szesnastkowe>\n
//   jadro <rozmiar> <sha256>\n
inline bool czytaj_manifest(const uint8_t* d, uint32_t n, Manifest* wy) {
    if (!d || !wy) return false;
    *wy = Manifest{};
    uint32_t p = 0;
    auto tekst = [&](const char* s) {
        for (; *s; ++s, ++p) if (p >= n || d[p] != uint8_t(*s)) return false;
        return true;
    };
    auto plik = [&](const char* nazwa, Plik* f) {
        if (!tekst(nazwa)) return false;
        uint32_t v = 0, cyfry = 0;
        for (; p < n && d[p] >= '0' && d[p] <= '9'; ++p, ++cyfry) {
            if (cyfry == 9 || (cyfry && !v)) return false;       // do 999 999 999 B, bez zer wiodacych
            v = v * 10 + uint32_t(d[p] - '0');
        }
        if (!v || !tekst(" ") || n - p < 64) return false;
        for (unsigned i = 0; i < 32; ++i, p += 2) {
            const int a = cyfra_hex(d[p]), b = cyfra_hex(d[p + 1]);
            if (a < 0 || b < 0) return false;
            f->skrot[i] = uint8_t(a << 4 | b);
        }
        f->rozmiar = v;
        return tekst("\n");
    };
    return tekst("BURSZTYN-ROZRUCH 1\n") && plik("bpr ", &wy->bpr) && plik("jadro ", &wy->jadro) && p == n;
}

constexpr uint32_t GUID_ZNAKI = 36;
constexpr unsigned GUID_KOLEJNOSC[16] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};   // GPT: trzy pola little-endian

inline void guid_tekst(const uint8_t g[16], char* wy) {
    static const char hex[] = "0123456789abcdef";
    for (unsigned i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) *wy++ = '-';
        *wy++ = hex[g[GUID_KOLEJNOSC[i]] >> 4];
        *wy++ = hex[g[GUID_KOLEJNOSC[i]] & 15];
    }
}
// Dokladnie 36 znakow, male litery; false = tekst nie jest GUID.
inline bool guid_z_tekstu(const char* s, size_t n, uint8_t g[16]) {
    if (n != GUID_ZNAKI) return false;
    for (unsigned i = 0, p = 0; i < 16; ++i, p += 2) {
        if ((i == 4 || i == 6 || i == 8 || i == 10) && s[p++] != '-') return false;
        const int a = cyfra_hex(uint8_t(s[p])), b = cyfra_hex(uint8_t(s[p + 1]));
        if (a < 0 || b < 0) return false;
        g[GUID_KOLEJNOSC[i]] = uint8_t(a << 4 | b);
    }
    return true;
}

constexpr uint32_t KONFIGURACJA_MAKS = 1024;

// BRB.CFG na ESP zainstalowanego systemu. Tylko pozycje, ktore dzialaja z samego dysku: system, restart, wylaczenie
// (bez instalatora i systemu Live, bo ich zasoby sa wylacznie na ISO). Zwraca rozmiar pliku albo 0, gdy bufor za maly.
inline uint32_t konfiguracja(const uint8_t dysk[16], const uint8_t esp[16], const uint8_t bsp[16],
                             const uint8_t skrot_jadra[32], char* wy, uint32_t pojemnosc) {
    static const char hex[] = "0123456789abcdef";
    uint32_t p = 0;
    bool miesci = true;
    auto znak = [&](char c) { if (p < pojemnosc) wy[p++] = c; else miesci = false; };
    auto tekst = [&](const char* s) { while (*s) znak(*s++); };
    auto guid = [&](const char* klucz, const uint8_t* g) {
        char t[GUID_ZNAKI];
        guid_tekst(g, t);
        tekst(klucz);
        for (char c : t) znak(c);
        znak('\n');
    };
    tekst("# Bursztynowy Program Rozruchowy - system zainstalowany na tym dysku.\n"
          "# Zapisal instalator Bursztyn OS. Identyfikatory i skrot musza zgadzac sie z dyskiem.\n"
          "[globalne]\nwersja_formatu = 1\ndomyslny = 1\nlimit_czasu = 3\ngrafika = 1280x720\nport_szeregowy = tak\n"
          "interfejs = auto\n\n"
          "[wpis]\nnazwa = \"Uruchom Bursztyn OS\"\nrodzaj = zainstalowany\n");
    guid("dysk_guid = ", dysk);
    guid("esp_guid = ", esp);
    guid("bsp_guid = ", bsp);
    tekst("skrot_a = ");
    for (unsigned i = 0; i < 32; ++i) { znak(hex[skrot_jadra[i] >> 4]); znak(hex[skrot_jadra[i] & 15]); }
    tekst("\nparametry = \"bursztyn.installed=1\"\n\n"
          "[wpis]\nnazwa = \"Uruchom ponownie\"\nrodzaj = uruchom_ponownie\n\n"
          "[wpis]\nnazwa = \"Wyłącz komputer\"\nrodzaj = wylacz\n");
    return miesci ? p : 0;
}

}  // namespace RozruchNatywny
