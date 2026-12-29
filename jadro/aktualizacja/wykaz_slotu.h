#pragma once
// Pliki systemowe slotu A/B na BSP2 i ich wykaz /sloty/{a,b}/system/pliki.slotu (docs/brb/bpr-native-ab-updates.md).
// Wykaz laczy zawartosc slotu z wersja i skrotem jadra z rekordu stanu rozruchu. Jest suma kontrolna, nie podpisem:
// pochodzenie plikow sprawdza podpis pakietu przed zapisem.
#include <stddef.h>
#include <stdint.h>
#include "heap.h"
#include "psf.h"
#include "aktualizacja_rozruch.h"
#include "mbedtls/sha256.h"

namespace WykazSlotu {

constexpr uint32_t PORCJA = 65536, LISTA = 16384, GLEBOKOSC = 8, SCIEZKA = 256;
constexpr uint32_t MAKS_PLIKOW = 1024, MAKS_B = 192 * 1024, SKROT = 32;
constexpr const char* NAZWA = "/system/pliki.slotu";

// Bufory robocze na stercie: listy katalogow nie mieszcza sie w limicie ramki stosu jadra.
struct Robocze {
    char lista[GLEBOKOSC][LISTA];
    uint32_t poz[GLEBOKOSC];
    char sciezka[SCIEZKA], druga[SCIEZKA];
    uint8_t porcja[PORCJA];
};

inline uint32_t dl(const char* s) { uint32_t n = 0; while (s[n]) ++n; return n; }
inline bool rowne(const void* a, const void* b, uint32_t n) {
    const uint8_t *x = static_cast<const uint8_t*>(a), *y = static_cast<const uint8_t*>(b);
    uint8_t r = 0;
    while (n--) r |= uint8_t(*x++ ^ *y++);
    return r == 0;
}
inline void kopiuj(void* a, const void* b, uint32_t n) {
    uint8_t* x = static_cast<uint8_t*>(a);
    const uint8_t* y = static_cast<const uint8_t*>(b);
    while (n--) *x++ = *y++;
}
inline bool zlacz(char wy[SCIEZKA], const char* a, const char* b) {
    const uint32_t na = dl(a), nb = dl(b);
    if (na + nb >= SCIEZKA) return false;
    kopiuj(wy, a, na);
    kopiuj(wy + na, b, nb + 1);
    return true;
}
inline const char* korzen(uint8_t slot) { return slot ? "/sloty/b" : "/sloty/a"; }
constexpr uint32_t KORZEN_B = 8;   // dlugosc "/sloty/a"

enum class Co : uint8_t { Plik, Katalog, KoniecKatalogu };

// Drzewo od katalogu `od`, w glab. f(co, sciezka) zwraca false = przerwij. Lista katalogu jest migawka, wiec f moze
// usunac biezacy plik albo zakonczony katalog. Sciezka nalezy do przejscia i nie wolno jej zmieniac.
template <class F> bool przejdz(Robocze& r, const char* od, F f) {
    if (!zlacz(r.sciezka, od, "")) return false;
    uint32_t g = 0, n = dl(r.sciezka);
    if (!wylistuj_katalog(r.sciezka, r.lista[0], LISTA)) return false;
    r.poz[0] = 0;
    for (;;) {
        const char* w = r.lista[g] + r.poz[g];
        if (!*w) {                                     // koniec katalogu
            if (!f(Co::KoniecKatalogu, static_cast<const char*>(r.sciezka))) return false;
            if (!g) return true;
            --g;
            while (r.sciezka[n] != '/') --n;
            r.sciezka[n] = 0;
            continue;
        }
        const bool kat = rowne(w, "[KAT]  ", 7);       // format wylistuj_katalog(): znacznik 7 B, nazwa, LF
        if (!kat && !rowne(w, "[PLIK] ", 7)) return false;
        uint32_t k = 7;
        while (w[k] && w[k] != '\n') ++k;
        if (w[k] != '\n' || k == 7 || n + 1 + (k - 7) >= SCIEZKA) return false;
        r.poz[g] += k + 1;
        const uint32_t stare = n;
        r.sciezka[n++] = '/';
        kopiuj(r.sciezka + n, w + 7, k - 7);
        n += k - 7;
        r.sciezka[n] = 0;
        if (!f(kat ? Co::Katalog : Co::Plik, static_cast<const char*>(r.sciezka))) return false;
        if (kat) {
            if (g + 1 >= GLEBOKOSC) return false;
            ++g;
            r.poz[g] = 0;
            if (!wylistuj_katalog(r.sciezka, r.lista[g], LISTA)) return false;
        } else {
            n = stare;
            r.sciezka[n] = 0;
        }
    }
}

inline bool rozmiar(const char* sciezka, uint32_t* wy) {
    psf_metadane m{};
    if (!pobierz_metadane_tworu(sciezka, &m) || m.typ != TYP_PLIK || m.rozmiar > UINT32_MAX) return false;
    *wy = uint32_t(m.rozmiar);
    return true;
}

// SHA-256 pliku; przy `kopia` zapisuje te same bajty do drugiego, nowego pliku.
inline bool skrot(Robocze& r, const char* sciezka, uint32_t* ile, uint8_t wy[SKROT], const char* kopia = nullptr) {
    if (!rozmiar(sciezka, ile)) return false;
    if (kopia) {
        (void)usun_twor(kopia);
        if (!utworz_plik(kopia)) return false;
    }
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    bool ok = mbedtls_sha256_starts_ret(&c, 0) == 0;
    for (uint32_t p = 0; ok && p < *ile;) {
        const uint32_t n = *ile - p > PORCJA ? PORCJA : *ile - p;
        uint32_t got = 0;
        ok = czytaj_fragment_pliku(sciezka, p, reinterpret_cast<char*>(r.porcja), n, &got) && got == n &&
             mbedtls_sha256_update_ret(&c, r.porcja, n) == 0 &&
             (!kopia || zapisz_fragment_pliku(kopia, p, reinterpret_cast<const char*>(r.porcja), n));
        p += n;
    }
    ok = ok && mbedtls_sha256_finish_ret(&c, wy) == 0;
    mbedtls_sha256_free(&c);
    return ok;
}

// Plikow jadra i rozruchu nie przenosi sie miedzy slotami, wykaz kazdy slot ma wlasny.
inline bool wlasne_slotu(const char* wzgledna) {
    return rowne(wzgledna, "/system/jadro/", 14) || rowne(wzgledna, "/system/boot/", 13) ||
           (dl(wzgledna) == dl(NAZWA) && rowne(wzgledna, NAZWA, dl(NAZWA)));
}

struct Miejsce { uint64_t bajty; uint32_t wezly; };
constexpr uint64_t na_dysku(uint64_t n) { return (n + 4095) / 4096 * 4096 + (n > 4096 ? 8192 : 4096); }   // z zapasem na bloki posrednie
inline bool zajmuje(Robocze& r, uint8_t slot, bool do_kopii, Miejsce* m) {
    *m = {};
    return przejdz(r, korzen(slot), [&](Co co, const char* s) {
        uint32_t n = 0;
        if (co == Co::KoniecKatalogu || (co == Co::Plik && do_kopii && wlasne_slotu(s + KORZEN_B))) return true;
        if (co == Co::Plik && !rozmiar(s, &n)) return false;
        m->bajty += na_dysku(n);
        ++m->wezly;
        return true;
    });
}

inline bool wyczysc(Robocze& r, uint8_t slot) {
    return przejdz(r, korzen(slot), [&](Co co, const char* s) {
        if (co == Co::Katalog || (co == Co::KoniecKatalogu && !s[KORZEN_B])) return true;
        return usun_twor(s);
    });
}

// Pusty slot `cel` dostaje pliki slotu `zrodlo`; kazdy plik jest odczytany po zapisie.
inline bool uzupelnij(Robocze& r, uint8_t zrodlo, uint8_t cel) {
    return przejdz(r, korzen(zrodlo), [&](Co co, const char* s) {
        if (co == Co::KoniecKatalogu) return true;
        if (!zlacz(r.druga, korzen(cel), s + KORZEN_B)) return false;
        if (co == Co::Katalog) return zapewnij_katalog(r.druga);
        if (wlasne_slotu(s + KORZEN_B)) return true;
        uint32_t a = 0, b = 0;
        uint8_t ha[SKROT], hb[SKROT];
        return skrot(r, s, &a, ha, r.druga) && skrot(r, r.druga, &b, hb) && a == b && rowne(ha, hb, SKROT);
    });
}

struct Wersja { uint32_t major, minor, patch; };
struct Naglowek {
    char magia[8];
    uint32_t liczba;
    Wersja wersja;
    uint8_t slot, zera[3];
    uint8_t jadro[SKROT];
} __attribute__((packed));
constexpr char MAGIA[9] = "BSLOT001";
// Po naglowku `liczba` wpisow: rozmiar u32, SHA-256, dlugosc sciezki u8, sciezka od /sloty/x. Na koncu SHA-256 calosci.
constexpr uint32_t WPIS_STALE = 4 + SKROT + 1;

inline bool skrot_bufora(const uint8_t* d, uint32_t n, uint8_t wy[SKROT]) { return mbedtls_sha256_ret(d, n, wy, 0) == 0; }

inline bool zapisz(Robocze& r, uint8_t slot, const Wersja& w, const uint8_t jadro[SKROT]) {
    if (!zlacz(r.druga, korzen(slot), NAZWA)) return false;
    (void)usun_twor(r.druga);
    uint8_t* d = static_cast<uint8_t*>(kmalloc(MAKS_B));
    if (!d) return false;
    Naglowek h{};
    kopiuj(h.magia, MAGIA, 8);
    h.wersja = w;
    h.slot = slot;
    kopiuj(h.jadro, jadro, SKROT);
    uint32_t p = sizeof(h);
    bool ok = przejdz(r, korzen(slot), [&](Co co, const char* s) {
        if (co != Co::Plik) return true;
        const uint32_t n = dl(s + KORZEN_B);
        uint32_t ile = 0;
        if (h.liczba >= MAKS_PLIKOW || p + WPIS_STALE + n + SKROT > MAKS_B || !skrot(r, s, &ile, d + p + 4)) return false;
        kopiuj(d + p, &ile, 4);
        d[p + 4 + SKROT] = uint8_t(n);
        kopiuj(d + p + WPIS_STALE, s + KORZEN_B, n);
        p += WPIS_STALE + n;
        ++h.liczba;
        return true;
    });
    kopiuj(d, &h, sizeof(h));
    ok = ok && h.liczba && skrot_bufora(d, p, d + p) && zlacz(r.druga, korzen(slot), NAZWA) && utworz_plik(r.druga);
    for (uint32_t i = 0; ok && i < p + SKROT; i += 4096)
        ok = zapisz_fragment_pliku(r.druga, i, reinterpret_cast<const char*>(d + i), p + SKROT - i > 4096 ? 4096 : p + SKROT - i);
    kfree(d);
    return ok;
}

// nullptr = kazdy plik wykazu istnieje, ma wlasciwy rozmiar i skrot, a slot nalezy do tej wersji i tego jadra.
inline const char* wada(Robocze& r, uint8_t slot, const Wersja& w, const uint8_t jadro[SKROT]) {
    uint32_t n = 0;
    if (!zlacz(r.druga, korzen(slot), NAZWA) || !rozmiar(r.druga, &n) || n < sizeof(Naglowek) + SKROT || n > MAKS_B)
        return "brak wykazu plikow slotu";
    uint8_t* d = static_cast<uint8_t*>(kmalloc(n));
    if (!d) return "brak pamieci na wykaz slotu";
    const char* zle = nullptr;
    for (uint32_t i = 0; !zle && i < n; i += 4096) {
        const uint32_t k = n - i > 4096 ? 4096 : n - i;
        uint32_t got = 0;
        if (!czytaj_fragment_pliku(r.druga, i, reinterpret_cast<char*>(d + i), k, &got) || got != k) zle = "blad odczytu wykazu slotu";
    }
    uint8_t h[SKROT];
    const uint32_t koniec = n - SKROT;
    Naglowek g{};
    if (!zle && (!skrot_bufora(d, koniec, h) || !rowne(h, d + koniec, SKROT))) zle = "uszkodzony wykaz slotu";
    if (!zle) {
        kopiuj(&g, d, sizeof(g));
        if (!rowne(g.magia, MAGIA, 8) || !g.liczba || g.liczba > MAKS_PLIKOW) zle = "nieznany format wykazu slotu";
        else if (g.slot != slot || !rowne(&g.wersja, &w, sizeof(w)) || !rowne(g.jadro, jadro, SKROT))
            zle = "pliki slotu nie naleza do tego jadra";
    }
    uint32_t p = sizeof(Naglowek);
    for (uint32_t i = 0; !zle && i < g.liczba; ++i) {
        uint32_t ile = 0, jest = 0;
        if (koniec - p < WPIS_STALE || koniec - p - WPIS_STALE < d[p + 4 + SKROT]) { zle = "uszkodzony wykaz slotu"; break; }
        const uint32_t m = d[p + 4 + SKROT];
        if (m >= SCIEZKA - KORZEN_B) { zle = "uszkodzony wykaz slotu"; break; }
        kopiuj(&ile, d + p, 4);
        kopiuj(r.sciezka, korzen(slot), KORZEN_B);
        kopiuj(r.sciezka + KORZEN_B, d + p + WPIS_STALE, m);
        r.sciezka[KORZEN_B + m] = 0;
        if (!skrot(r, r.sciezka, &jest, h) || jest != ile || !rowne(h, d + p + 4, SKROT)) zle = "uszkodzony lub brakujacy plik slotu";
        p += WPIS_STALE + m;
    }
    if (!zle && p != koniec) zle = "uszkodzony wykaz slotu";
    kfree(d);
    return zle;
}

}  // namespace WykazSlotu
