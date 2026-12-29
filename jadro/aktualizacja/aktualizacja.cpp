/*
 * Bursztyn OS - aktualizacja systemu (implementacja jadra Ring0).
 */
#include "aktualizacja.h"
#include "aktualizacja_klucz.h"
#include "aktualizacja_rozruch.h"
#include "storage_format.h"
#include "blokowy.h"
#include "wersja_systemu.h"
#include "psf.h"
#include "acpi.h"
#include "siec.h"
#include "heap.h"
#include "grafika.h"
#include "instalator.h"
#include "scheduler.h"
#include "mbedtls/sha256.h"
#include "krypto_weryfikacja.h"
#include "mbedtls/md.h"
#include "wykaz_slotu.h"
#include "../gui/cel_instalacji.h"
#include "../bws/bws_ota.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

extern "C" uint32_t rozmiar_pliku(const char* sciezka);
extern "C" bool czytaj_fragment_pliku(const char* sciezka, uint64_t offset,
                                      char* bufor, uint32_t dlugosc,
                                      uint32_t* odczytano);
extern "C" bool zapisz_fragment_pliku(const char* sciezka, uint64_t offset,
                                      const char* dane, uint32_t dlugosc);

extern bool skopiuj_z_przestrzeni_uzytkownika(void*, const void*, size_t);
extern bool skopiuj_do_przestrzeni_uzytkownika(void*, const void*, size_t);
extern bool skopiuj_string_z_uzytkownika(char*, const char*, size_t);
extern bool czy_bezpieczny_zakres_uzytkownika_do_odczytu(const void*, size_t);
extern bool czy_bezpieczny_zakres_uzytkownika_do_zapisu(void*, size_t);

static bool ota_operacja_systemowa_dozwolona(const proces_t& proces) {
    return (proces.uprawnienia & PRAWO_SYSTEM_CONFIG) == PRAWO_SYSTEM_CONFIG &&
           pzb_ma_co_najmniej_poziom(&proces, PZB_ZAUFANE);
}

static void ota_wykonaj_restart() {
    wypisz_log("[POWER] Restart systemu przez OTA.");
    psf_flush_cache();
    asm volatile("cli" ::: "memory");
    if (acpi_wykonaj_restart()) {
        for (;;) asm volatile("hlt" ::: "memory");
    }
    wypisz_log("[POWER] Restart przez fallback 8042.");
    bool gotowe = false;
    for (uint32_t proby = 0; proby < 1000000U; ++proby) {
        uint8_t stan = 0;
        asm volatile("inb %1, %0" : "=a"(stan) : "Nd"(static_cast<uint16_t>(0x64)));
        if ((stan & 0x02U) == 0) {
            gotowe = true;
            break;
        }
    }
    if (gotowe) {
        asm volatile("outb %0, %1" : : "a"(static_cast<uint8_t>(0xFE)), "Nd"(static_cast<uint16_t>(0x64)));
    }
    for (;;) {
        asm volatile("hlt");
    }
}

/* ---- pomocnicze ---- */
static void akt_log(const char* tekst) { wypisz_log(tekst); }

#ifndef BURSZTYN_OTA_TRACE
#define BURSZTYN_OTA_TRACE 0
#endif

static void akt_trace_log(const char* tekst) {
#if BURSZTYN_OTA_TRACE
    wypisz_log(tekst);
#else
    (void)tekst;
#endif
}

static size_t akt_strlen(const char* s, size_t limit) {
    if (!s) return 0;
    size_t n = 0;
    while (n < limit && s[n] != '\0') ++n;
    return n;
}

static bool akt_napisz_tekst(const char* sciezka, const char* tekst, size_t len) {
    if (!sciezka || !tekst) return false;
    if (len == 0 || len > 8192) return false;
    (void)usun_twor(sciezka);
    if (!utworz_plik(sciezka)) return false;
    if (!zapisz_do_pliku(sciezka, tekst, (uint32_t)len)) {
        (void)usun_twor(sciezka);
        return false;
    }
    return true;
}

static void akt_kopiuj_tekst(char* cel, const char* zrodlo, size_t max_len) {
    if (!cel || max_len == 0) return;
    size_t i = 0;
    if (zrodlo) {
        while (i + 1 < max_len && zrodlo[i] != '\0') {
            cel[i] = zrodlo[i];
            ++i;
        }
    }
    cel[i] = '\0';
}

static void akt_wersja_na_tekst(const akt_wersja_t* w, char* out, size_t max_len) {
    if (!w || !out || max_len < 6) {
        if (out && max_len > 0) out[0] = '\0';
        return;
    }
    size_t pos = 0;
    uint32_t parts[3] = {w->major, w->minor, w->patch};
    for (int p = 0; p < 3; ++p) {
        uint32_t val = parts[p];
        char tmp[12];
        int tlen = 0;
        if (val == 0) {
            tmp[tlen++] = '0';
        } else {
            char rev[12];
            int rlen = 0;
            while (val > 0) {
                rev[rlen++] = static_cast<char>('0' + (val % 10));
                val /= 10;
            }
            while (rlen > 0) {
                tmp[tlen++] = rev[--rlen];
            }
        }
        for (int i = 0; i < tlen && pos + 1 < max_len; ++i) {
            out[pos++] = tmp[i];
        }
        if (p < 2 && pos + 1 < max_len) {
            out[pos++] = '.';
        }
    }
    out[pos] = '\0';
}

static void akt_zlacz_sciezke(const char* dir, const char* plik, char* out, size_t max_len) {
    if (!out || max_len == 0) return;
    size_t pos = 0;
    if (dir) {
        while (pos + 1 < max_len && dir[pos] != '\0') {
            out[pos] = dir[pos];
            ++pos;
        }
    }
    if (pos > 0 && out[pos - 1] != '/' && pos + 1 < max_len) {
        out[pos++] = '/';
    }
    if (plik) {
        size_t j = 0;
        while (pos + 1 < max_len && plik[j] != '\0') {
            out[pos++] = plik[j++];
        }
    }
    out[pos] = '\0';
}

static const char* akt_nazwa_kanalu(uint8_t kanal) {
    switch (kanal) {
        case AKT_KANAL_TESTOWY: return "testowy";
        case AKT_KANAL_ROZWOJOWY: return "rozwojowy";
        case AKT_KANAL_STABILNY:
        default: return "stabilny";
    }
}

/* ---- SHA-256 ---- */
bool aktualizacja_sha256(const uint8_t* dane, size_t len, uint8_t wynik[32]) {
    if (!wynik) return false;
    for (int i = 0; i < 32; ++i) wynik[i] = 0;
    if (!dane && len != 0) return false;
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    if (mbedtls_sha256_starts_ret(&ctx, 0) != 0) {
        mbedtls_sha256_free(&ctx);
        return false;
    }
    if (len > 0 && mbedtls_sha256_update_ret(&ctx, dane, len) != 0) {
        mbedtls_sha256_free(&ctx);
        return false;
    }
    unsigned char out[32];
    if (mbedtls_sha256_finish_ret(&ctx, out) != 0) {
        mbedtls_sha256_free(&ctx);
        return false;
    }
    mbedtls_sha256_free(&ctx);
    for (int i = 0; i < 32; ++i) wynik[i] = out[i];
    for (int i = 0; i < 32; ++i) out[i] = 0;
    return true;
}

/* ---- RSA verify ---- */
bool aktualizacja_weryfikuj_podpis(const uint8_t* dane, size_t len,
                                   const uint8_t podpis[256]) {
    if (!dane || !podpis) return false;
    if (len == 0 || len > AKT_WYKAZ_MAKS_ROZMIAR) return false;
    uint8_t hash[32];
    if (!aktualizacja_sha256(dane, len, hash)) return false;
    static constexpr uint8_t exponent[3]={1,0,1};
    const auto wynik=KryptoWeryfikacja::rsa_sha256(AKTUALIZACJA_KLUCZ_N,256,exponent,3,hash,podpis);
    for(int i=0;i<32;++i)hash[i]=0;
    return wynik==KryptoWeryfikacja::Stan::Ok;
}

/* ---- wykaz ---- */
static BwsOtaBlad akt_sprawdz_wykaz(const char* dane, size_t len, akt_wykaz_t* wykaz_out) {
    if (!dane || len == 0 || len > AKT_WYKAZ_MAKS_ROZMIAR) return BWS_OTA_BLAD_FORMATU_WYKAZU;
    akt_wykaz_t w = {};
    /* Kopia do bufora parsujacego (parser wymaga dostepu liniowego). */
    for (size_t i = 0; i < len; ++i) {
        if (dane[i] == '\0' && i + 1 < len) return BWS_OTA_BLAD_FORMATU_WYKAZU;
    }
    if (akt_parsuj_wykaz(dane, len, &w) != AKT_OK) return BWS_OTA_BLAD_FORMATU_WYKAZU;
    char kanoniczne[1024];
    size_t klen = akt_buduj_kanoniczne(&w, kanoniczne, sizeof(kanoniczne));
    if (klen == 0) return BWS_OTA_BLAD_FORMATU_WYKAZU;
    if (!aktualizacja_weryfikuj_podpis((const uint8_t*)kanoniczne, klen, w.podpis)) return BWS_OTA_BLAD_PODPISU;
    if (wykaz_out) *wykaz_out = w;
    return BWS_OTA_BLAD_BRAK;
}
bool aktualizacja_weryfikuj_wykaz(const char* dane, size_t len, akt_wykaz_t* wykaz_out) {
    return akt_sprawdz_wykaz(dane, len, wykaz_out) == BWS_OTA_BLAD_BRAK;
}

/* ---- pakiet na dysku ---- */
/* Pakiet jest wielokrotnie wiekszy od wolnego miejsca na stercie jadra, wiec nigdy nie lezy w pamieci w calosci. Jadro
 * trzyma tylko te strukture: naglowek z tabela wpisow oraz jedna porcje danych.
 * Plik zrodlowy moze sie zmienic miedzy odczytami, dlatego nie jest zaufany:
 *   - tabela pochodzi z tych samych bajtow, z ktorych policzono SHA-256 zgodny z podpisanym wykazem, i nie jest czytana drugi raz,
 *   - kazdy pozniejszy odczyt wpisu jest liczony od nowa i porownywany z SHA-256 z tej tabeli. */
constexpr uint32_t AKT_PORCJA = 65536;
struct PakietPliku {
    const char* sciezka;
    uint64_t rozmiar;
    uint32_t liczba;
    uint32_t jadra;             /* wpisy bedace jadrem */
    bool jadra_poprawne;        /* wszystkie: ELF, najwyzej 16 MiB */
    uint8_t glowa[AKT_NAGLOWEK_ROZMIAR + AKT_MAKS_LICZBA_WPISOW * AKT_WPIS_ROZMIAR];
    uint8_t porcja[AKT_PORCJA];
};
struct WpisPakietu {
    const uint8_t* wpis;        /* kategoria (32 B, zakonczona NUL) */
    const uint8_t* sciezka;     /* 128 B, zakonczona NUL */
    const uint8_t* sha;
    uint64_t off, roz;
};
static WpisPakietu akt_wpis(const PakietPliku& p, uint32_t e) {
    const uint8_t* w = p.glowa + AKT_NAGLOWEK_ROZMIAR + (size_t)e * AKT_WPIS_ROZMIAR;
    const uint8_t* zakres = w + AKT_WPIS_KATEGORIA_DL + AKT_WPIS_SCIEZKA_DL;
    return {w, w + AKT_WPIS_KATEGORIA_DL, zakres + 16, akt_wczytaj_u64le(zakres), akt_wczytaj_u64le(zakres + 8)};
}
static bool akt_rowne_skroty(const uint8_t* a, const uint8_t* b) {
    uint8_t r = 0;
    for (int i = 0; i < 32; ++i) r |= (uint8_t)(a[i] ^ b[i]);
    return r == 0;
}

/* Czyta [off, off+ile) pliku porcjami do `bufor` (AKT_PORCJA bajtow), liczy SHA-256 i podaje kazda porcje odbiorcy.
 * Odbiorca moze byc pusty. Blad odczytu, odbiorcy i skrotu daje false i wyzerowany wynik. */
typedef bool (*AktOdbiorca)(void* ctx, uint64_t poz, const uint8_t* dane, uint32_t ile);
static bool g_akt_blad_odczytu = false;    /* system plikow nie oddal danych: to nie to samo co zla suma */
__attribute__((noinline)) static bool akt_przejdz_plik(const char* sciezka, uint64_t off, uint64_t ile, uint8_t* bufor,
                                                       uint8_t sha[32], AktOdbiorca odbior = nullptr, void* ctx = nullptr) {
    for (int i = 0; i < 32; ++i) sha[i] = 0;
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    bool ok = mbedtls_sha256_starts_ret(&c, 0) == 0;
    for (uint64_t p = 0; ok && p < ile;) {
        const uint32_t n = ile - p > AKT_PORCJA ? AKT_PORCJA : (uint32_t)(ile - p);
        uint32_t got = 0;
        if (!czytaj_fragment_pliku(sciezka, off + p, (char*)bufor, n, &got) || got != n) {
            g_akt_blad_odczytu = true;
            ok = false;
            break;
        }
        ok = mbedtls_sha256_update_ret(&c, bufor, n) == 0 && (!odbior || odbior(ctx, p, bufor, n));
        p += n;
    }
    uint8_t wynik[32]{};
    ok = ok && mbedtls_sha256_finish_ret(&c, wynik) == 0;
    mbedtls_sha256_free(&c);
    if (ok) for (int i = 0; i < 32; ++i) sha[i] = wynik[i];
    return ok;
}
/* Tresc wpisu od nowa z pliku pakietu; true tylko wtedy, gdy podane bajty zgadzaja sie z uwierzytelniona tabela. */
static bool akt_przejdz_wpis(PakietPliku& p, const WpisPakietu& w, AktOdbiorca odbior = nullptr, void* ctx = nullptr) {
    uint8_t h[32];
    return akt_przejdz_plik(p.sciezka, w.off, w.roz, p.porcja, h, odbior, ctx) && akt_rowne_skroty(h, w.sha);
}

static bool akt_jest_jadrem(const uint8_t* wpis, size_t kat_len, const uint8_t* sc);

/* Struktura, rozmiar, SHA-256 calosci wobec podpisanego wykazu i SHA-256 kazdego wpisu. Bez zapisu na dysk. */
__attribute__((noinline)) static bool akt_otworz_pakiet(PakietPliku& p, const char* sciezka, const akt_wykaz_t* wykaz) {
    p.sciezka = sciezka;
    p.rozmiar = wykaz->rozmiar;
    p.liczba = p.jadra = 0;
    p.jadra_poprawne = true;
    g_akt_blad_odczytu = false;
    if (p.rozmiar == 0 || p.rozmiar > AKT_MAKS_ROZMIAR_PAKIETU || rozmiar_pliku(sciezka) != p.rozmiar) return false;
    for (size_t i = 0; i < sizeof(p.glowa); ++i) p.glowa[i] = 0;
    uint8_t h[32];
    if (!akt_przejdz_plik(sciezka, 0, p.rozmiar, p.porcja, h, [](void* v, uint64_t poz, const uint8_t* d, uint32_t n) {
            auto& x = *static_cast<PakietPliku*>(v);
            for (uint32_t i = 0; i < n && poz + i < sizeof(x.glowa); ++i) x.glowa[poz + i] = d[i];
            return true;
        }, &p) || !akt_rowne_skroty(h, wykaz->sumasha256))
        return false;
    /* Walidator czyta tylko naglowek i tabele (najwyzej sizeof(glowa)); `rozmiar` sluzy mu do kontroli zakresow. */
    if (akt_sprawdz_pakiet(p.glowa, (size_t)p.rozmiar, &p.liczba) != AKT_OK) return false;
    for (uint32_t e = 0; e < p.liczba; ++e) {
        const WpisPakietu w = akt_wpis(p, e);
        struct Elf { uint64_t roz; bool ok; } elf{w.roz, false};
        if (!akt_przejdz_wpis(p, w, [](void* v, uint64_t poz, const uint8_t* d, uint32_t n) {
                auto& x = *static_cast<Elf*>(v);
                if (poz == 0) x.ok = x.roz <= 16ULL * 1024ULL * 1024ULL && InstalacjaCel::elf_poprawny({d, (uint32_t)x.roz}, n);
                return true;
            }, &elf))
            return false;
        size_t kat_len = 0;
        while (kat_len < AKT_WPIS_KATEGORIA_DL && w.wpis[kat_len] != 0) ++kat_len;
        if (akt_jest_jadrem(w.wpis, kat_len, w.sciezka)) {
            ++p.jadra;
            p.jadra_poprawne = p.jadra_poprawne && elf.ok;
        }
    }
    return true;
}

/* ---- wersja ---- */
bool aktualizacja_biezaca_wersja(akt_wersja_t* out) {
    if (!out) return false;
    /* Domyslnie wbudowana. */
    out->major = BURSZTYN_WERSJA_MAJOR;
    out->minor = BURSZTYN_WERSJA_MINOR;
    out->patch = BURSZTYN_WERSJA_PATCH;
    /* Jesli /system/wersja istnieje i jest poprawna, ma pierwszenstwo
     * (pozwala zachowac wersje po aktualizacji bez rekompilacji). */
    uint32_t rozmiar = rozmiar_pliku(AKT_SCIEZKA_WERSJA);
    if (rozmiar == 0 || rozmiar > 32) return true;
    char bufor[32] = {0};
    /* rozmiar_pliku()==0 oznacza tez blad, wiec odczyt weryfikujemy. */
    uint32_t odczytano = 0;
    /* Czytamy calosc od offsetu 0. */
    char caly[32] = {0};
    bool ok = false;
    /* Prosty odczyt: czytaj_fragment_pliku zwraca false przy bledzie. */
    {
        char tmp[32] = {0};
        uint32_t got = 0;
        if (czytaj_fragment_pliku(AKT_SCIEZKA_WERSJA, 0, tmp, rozmiar > 32 ? 32 : rozmiar, &got) && got == rozmiar) {
            for (uint32_t i = 0; i < got && i < 32; ++i) caly[i] = tmp[i];
            ok = true;
            (void)bufor; (void)odczytano;
        }
    }
    if (!ok) return true;
    /* Oczekujemy "X.Y.Z\n" albo "X.Y.Z". */
    size_t len = (size_t)rozmiar;
    if (len > 0 && caly[len - 1] == '\n') --len;
    if (len == 0 || len > 15) return true;
    akt_wersja_t w = {0, 0, 0};
    if (akt_parsuj_wersje(caly, len, &w) == AKT_OK) *out = w;
    return true;
}

/* ---- PZB ---- */
static bool akt_pzb_ok(const proces_t* proces, uint8_t maks_poziom, uint64_t prawa) {
    if (!proces) return false; /* Ring0 wywoluje z nullptr -> osobna sciezka */
    return pzb_ma_co_najmniej_poziom(proces, maks_poziom) &&
           pzb_ma_prawa(proces, prawa);
}

bool aktualizacja_czy_moze_sprawdzac(const proces_t* proces) {
    return akt_pzb_ok(proces, AKT_PZB_SPRAWDZANIE, PRAWO_SIEC | PRAWO_PLIKI_CZYTAJ);
}
bool aktualizacja_czy_moze_pobierac(const proces_t* proces) {
    return akt_pzb_ok(proces, AKT_PZB_POBIERANIE, PRAWO_SIEC | PRAWO_PLIKI_ZAPISZ);
}
bool aktualizacja_czy_moze_weryfikowac(const proces_t* proces) {
    return akt_pzb_ok(proces, AKT_PZB_WERYFIKACJA, PRAWO_PLIKI_CZYTAJ);
}
bool aktualizacja_czy_moze_instalowac(const proces_t* proces) {
    return akt_pzb_ok(proces, AKT_PZB_INSTALACJA,
                      PRAWO_SYSTEM_CONFIG | PRAWO_PLIKI_ZAPISZ);
}

/* ---- system plikow ---- */
void aktualizacja_przygotuj_system_plikow(void) {
    (void)zapewnij_katalog(AKT_SCIEZKA_KATALOG);
    (void)zapewnij_katalog(AKT_SCIEZKA_PRZYGOTOWANIE);
    (void)zapewnij_katalog("/sloty");
    (void)zapewnij_katalog("/sloty/a");
    (void)zapewnij_katalog("/sloty/a/programy");
    (void)zapewnij_katalog("/sloty/a/system");
    (void)zapewnij_katalog("/sloty/a/system/jadro");
    (void)zapewnij_katalog("/sloty/a/system/biblioteki");
    (void)zapewnij_katalog("/sloty/a/system/konfig");
    (void)zapewnij_katalog("/sloty/a/system/boot");
    (void)zapewnij_katalog("/sloty/b");
    (void)zapewnij_katalog("/sloty/b/programy");
    (void)zapewnij_katalog("/sloty/b/system");
    (void)zapewnij_katalog("/sloty/b/system/jadro");
    (void)zapewnij_katalog("/sloty/b/system/biblioteki");
    (void)zapewnij_katalog("/sloty/b/system/konfig");
    (void)zapewnij_katalog("/sloty/b/system/boot");
    (void)zapewnij_katalog("/system");
    (void)zapewnij_katalog("/system/konfig");
    (void)zapewnij_katalog("/system/jadro");
    (void)zapewnij_katalog("/system/biblioteki");
    (void)zapewnij_katalog("/system/boot");
    /* Plik wersji: utworz przy pierwszym starcie w obu slotach jesli brakuje. */
    if (rozmiar_pliku("/sloty/a/system/wersja") == 0) {
        char probe[4] = {0}; uint32_t got = 0;
        if (!czytaj_fragment_pliku("/sloty/a/system/wersja", 0, probe, 1, &got) || got != 1) {
            (void)akt_napisz_tekst("/sloty/a/system/wersja", BURSZTYN_WERSJA_TEKST "\n",
                                   akt_strlen(BURSZTYN_WERSJA_TEKST "\n", 16));
        }
    }
    if (rozmiar_pliku("/sloty/b/system/wersja") == 0) {
        char probe[4] = {0}; uint32_t got = 0;
        if (!czytaj_fragment_pliku("/sloty/b/system/wersja", 0, probe, 1, &got) || got != 1) {
            (void)akt_napisz_tekst("/sloty/b/system/wersja", BURSZTYN_WERSJA_TEKST "\n",
                                   akt_strlen(BURSZTYN_WERSJA_TEKST "\n", 16));
        }
    }
    if (rozmiar_pliku(AKT_SCIEZKA_WERSJA) == 0) {
        /* rozmiar==0 to tez blad/brak; proba odczytu rozstrzyga. */
        char probe[4] = {0};
        uint32_t got = 0;
        bool istnieje = czytaj_fragment_pliku(AKT_SCIEZKA_WERSJA, 0, probe, 1, &got) && got == 1;
        if (!istnieje) {
            (void)akt_napisz_tekst(AKT_SCIEZKA_WERSJA, BURSZTYN_WERSJA_TEKST "\n",
                                   akt_strlen(BURSZTYN_WERSJA_TEKST "\n", 16));
            akt_log("[AKTUALIZACJA] Zapisano poczatkowa wersje systemu.");
        }
    }
}

/* ---- pobieranie ---- */
bool aktualizacja_pobierz_do_tmp(const char* domena, const char* sciezka_http,
                                 bool https, uint64_t maks_rozmiar) {
    if (!domena || !sciezka_http) return false;
    size_t dl = akt_strlen(domena, 256);
    size_t sl = akt_strlen(sciezka_http, 2048);
    if (dl == 0 || dl > 253 || sl == 0 || sciezka_http[0] != '/') return false;
    if (maks_rozmiar == 0 || maks_rozmiar > AKT_MAKS_ROZMIAR_PAKIETU) return false;
    if (maks_rozmiar > 2U * 1024U * 1024U) maks_rozmiar = 2U * 1024U * 1024U; /* limit PSF direct */
    akt_log("[AKTUALIZACJA] Pobieranie pakietu.");
    uint8_t ip[4] = {0};
    if (!kernel_siec_dns(domena, ip)) {
        akt_log("[AKTUALIZACJA] BLAD pobierania (DNS).");
        return false;
    }
    uint8_t* bufor = (uint8_t*)kmalloc((uint64_t)maks_rozmiar + 1U);
    if (!bufor) {
        akt_log("[AKTUALIZACJA] BLAD pobierania (pamiec).");
        return false;
    }
    for (uint64_t i = 0; i < maks_rozmiar + 1U; ++i) bufor[i] = 0;
    extern uint32_t tcp_zapisano_bajtow;
    tcp_zapisano_bajtow = 0;
    bool ok = https ? kernel_siec_pobierz_https(ip, domena, sciezka_http,
                                                (char*)bufor, (uint32_t)maks_rozmiar)
                    : kernel_siec_pobierz_http(ip, domena, sciezka_http,
                                               (char*)bufor, (uint32_t)maks_rozmiar);
    uint32_t odebrano = tcp_zapisano_bajtow;
    if (!ok || odebrano == 0 || odebrano > maks_rozmiar) {
        for (uint64_t i = 0; i < maks_rozmiar + 1U; ++i) bufor[i] = 0;
        kfree(bufor);
        (void)usun_twor(AKT_SCIEZKA_POBIERANIE_TMP);
        akt_log("[AKTUALIZACJA] BLAD pobierania (siec).");
        return false;
    }
    /* Zapis do pliku tymczasowego kawalek po kawalku (4 KiB). */
    (void)usun_twor(AKT_SCIEZKA_POBIERANIE_TMP);
    if (!utworz_plik(AKT_SCIEZKA_POBIERANIE_TMP)) {
        for (uint64_t i = 0; i < maks_rozmiar + 1U; ++i) bufor[i] = 0;
        kfree(bufor);
        akt_log("[AKTUALIZACJA] BLAD pobierania (plik tymczasowy).");
        return false;
    }
    uint32_t off = 0;
    while (off < odebrano) {
        uint32_t kawa = odebrano - off > 4096 ? 4096 : odebrano - off;
        if (!zapisz_fragment_pliku(AKT_SCIEZKA_POBIERANIE_TMP, off,
                                   (const char*)bufor + off, kawa)) {
            for (uint64_t i = 0; i < maks_rozmiar + 1U; ++i) bufor[i] = 0;
            kfree(bufor);
            (void)usun_twor(AKT_SCIEZKA_POBIERANIE_TMP);
            akt_log("[AKTUALIZACJA] BLAD pobierania (zapis).");
            return false;
        }
        off += kawa;
    }
    for (uint64_t i = 0; i < maks_rozmiar + 1U; ++i) bufor[i] = 0;
    kfree(bufor);
    return true;
}

/* ---- pomocnicze rozruchu i stringow ---- */
static bool akt_tekst_zawiera(const char* zrodlo, const char* szukany) {
    if (!zrodlo || !szukany) return false;
    for (size_t i = 0; zrodlo[i] != '\0'; ++i) {
        size_t j = 0;
        while (szukany[j] != '\0' && zrodlo[i + j] == szukany[j]) ++j;
        if (szukany[j] == '\0') return true;
    }
    return false;
}

uint8_t aktualizacja_aktywny_slot(void) {
    return psf_pobierz_aktywny_slot();
}

uint8_t aktualizacja_nieaktywny_slot(void) {
    return (psf_pobierz_aktywny_slot() == 0) ? 1 : 0;
}

/* =========================================================================
 * Dysk uruchamiany przez BPR (docs/brb/bpr-native-ab-updates.md): stan wylacznie w LBA 2046/2047, bez grubenv.
 * ========================================================================= */

/* Wariant kontrolowanej nieudanej aktualizacji (tylko obrazy testowe): slot oczekujacy restartuje sie bez potwierdzenia. */
#ifndef BURSZTYN_TEST_AWARIA_SLOTU
#define BURSZTYN_TEST_AWARIA_SLOTU 0
#endif

#ifdef BURSZTYN_AKT_TEST_HOSTA
[[noreturn]] void akt_test_restart();
[[noreturn]] static void akt_restart_natychmiast() { akt_test_restart(); }
#else
[[noreturn]] static void akt_restart_natychmiast() {
    asm volatile("cli");
    for (;;) {
        asm volatile("outb %0, $0x64" : : "a"((uint8_t)0xFE));
        asm volatile("hlt");
    }
}
#endif

/* Powod odmowy pokazywany w aplikacji Aktualizacje. */
static const char* g_akt_powod = nullptr;
static BwsOtaBlad g_akt_kod = BWS_OTA_BLAD_INSTALACJI;
static bool g_akt_zly_pakiet = false;      /* ostatnia instalacja: pakiet nie przeszedl weryfikacji */
static bool akt_odmowa(const char* log, const char* powod, BwsOtaBlad kod = BWS_OTA_BLAD_INSTALACJI) {
    akt_log(log);
    g_akt_powod = powod;
    g_akt_kod = kod;
    return false;
}

/* ESP i sektory stanu tego samego dysku, z ktorego dziala system. BPR podal GUID partycji systemowej; inny dysk albo
 * kopia dysku nie sa brane pod uwage. */
static Storage::Device* natywny_dysk(Storage::Partition* esp) {
    const uint8_t* bsp = instalator_bsp_wymagany();
    Storage::Device* dev = blokowy_dysk_systemowy();
    Storage::Partition wskazana{};
    uint32_t ile = 0;
    if (!bsp || !dev || psf_urzadzenie_trwale() != dev || !blokowy_znajdz_bsp_guid(bsp, &wskazana, &ile) || ile != 1 ||
        wskazana.device != dev || !blokowy_esp_systemowy(esp) || esp->device != dev ||
        !Storage::rozruch_weryfikuj_uklad_dysku(dev)) return nullptr;
    return dev;
}

static bool natywny_wycofaj(Storage::Device* dev, bursztyn_rozruch_stan* stan) {
    return rozruch_wykonaj_rollback(stan) && Storage::rozruch_zapisz_sektory(dev, stan);
}

static WykazSlotu::Wersja wersja_oczekujaca(const bursztyn_rozruch_stan& s) {
    return {s.oczekujaca_major, s.oczekujaca_minor, s.oczekujaca_patch};
}

/* Przed jakimkolwiek zapisem na BSP2. Slot oczekujacy dziala dalej tylko wtedy, gdy BPR odnotowal probe, a pliki slotu
 * naleza do tego jadra i sa nienaruszone. */
__attribute__((noinline)) static void natywny_sprawdz_rozruch(uint8_t slot) {
    Storage::Partition esp{};
    Storage::Device* dev = natywny_dysk(&esp);
    bursztyn_rozruch_stan stan{};
    if (!dev || !Storage::rozruch_odczytaj_sektory(dev, &stan)) {
        akt_log("[ROZRUCH] BLAD: stan rozruchu niedostepny. Uruchomiony slot nie zostanie potwierdzony.");
        return;
    }
#ifdef BURSZTYN_TEST_JADRO
    akt_log("[TEST] Jadro proby A/B: " BURSZTYN_TEST_JADRO);
#endif
    if (slot == stan.slot_potwierdzony) {
        akt_log("[ROZRUCH] Slot potwierdzony, rozruch przez BPR.");
        if (stan.stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY) {
            akt_log("[ROZRUCH] Slot oczekujacy nie zostal uruchomiony. Oznaczony jako nieudany.");
            if (!natywny_wycofaj(dev, &stan)) akt_log("[ROZRUCH] BLAD zapisu stanu rozruchu.");
        } else if (stan.stan_oczekujacego == BURSZTYN_STAN_NIEUDANY) {
            akt_log("[ROZRUCH] Ostatnia aktualizacja nieudana. Dziala poprzedni slot.");
        }
        return;
    }
    const char* wada = "BPR nie odnotowal proby uruchomienia";
    if (stan.slot_oczekujacy == slot && stan.stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY && stan.licznik_prob == stan.maks_prob) {
        akt_log(slot ? "[ROZRUCH] Proba uruchomienia slotu B." : "[ROZRUCH] Proba uruchomienia slotu A.");
#if BURSZTYN_TEST_AWARIA_SLOTU
        akt_log("[TEST] Kontrolowana awaria przed potwierdzeniem slotu.");
        akt_restart_natychmiast();
#endif
        const uint8_t* jadro = rozruch_skrot_slotu(&stan, slot);
        auto* r = static_cast<WykazSlotu::Robocze*>(kmalloc(sizeof(WykazSlotu::Robocze)));
        wada = !r || !jadro ? "brak pamieci albo skrotu jadra" : WykazSlotu::wada(*r, slot, wersja_oczekujaca(stan), jadro);
        if (r) kfree(r);
        if (!wada) {
            akt_log("[ROZRUCH] Pliki slotu zgodne z wykazem.");
            return;
        }
    }
    akt_log("[ROZRUCH] Slot odrzucony, powrot do potwierdzonego. Przyczyna:");
    akt_log(wada);
    if (stan.stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY && !natywny_wycofaj(dev, &stan))
        akt_log("[ROZRUCH] BLAD zapisu stanu rozruchu.");
    akt_restart_natychmiast();
}

/* true tylko wtedy, gdy potwierdzenie jest na dysku (albo nie bylo czego potwierdzac). */
__attribute__((noinline)) static bool natywny_potwierdz(uint8_t slot) {
    Storage::Partition esp{};
    Storage::Device* dev = natywny_dysk(&esp);
    bursztyn_rozruch_stan stan{};
    if (!dev || !Storage::rozruch_odczytaj_sektory(dev, &stan)) {
        akt_log("[ROZRUCH] BLAD: stan rozruchu niedostepny. Slot niepotwierdzony.");
        return false;
    }
    if (stan.slot_oczekujacy != slot || stan.stan_oczekujacego != BURSZTYN_STAN_OCZEKUJACY) return slot == stan.slot_potwierdzony;
    if (!rozruch_potwierdz_sukces(&stan, (bursztyn_slot_t)slot) || !psf_flush_cache() || !Storage::rozruch_zapisz_sektory(dev, &stan)) {
        akt_log("[ROZRUCH] BLAD zapisu potwierdzenia. Nastepny start moze wrocic do poprzedniego slotu.");
        return false;
    }
    akt_log(slot ? "[ROZRUCH] Slot B potwierdzony." : "[ROZRUCH] Slot A potwierdzony.");
    return true;
}

static bool akt_jest_jadrem(const uint8_t* wpis, size_t kat_len, const uint8_t* sc) {
    if (kat_len == 4 && akt_porownaj_bajty(wpis, "boot", 4) == 0) return true;
    return kat_len == 5 && akt_porownaj_bajty(wpis, "jadro", 5) == 0 &&
           (akt_tekst_zawiera((const char*)sc, "system_operacyjny") || akt_tekst_zawiera((const char*)sc, "jadro") ||
            akt_tekst_zawiera((const char*)sc, "kernel"));
}

/* Wszystko, co da sie sprawdzic bez zapisu. Po sukcesie *stan to biezacy rekord, a *r nalezy do wolajacego. */
__attribute__((noinline)) static bool natywny_przygotuj(const PakietPliku& p, const akt_wykaz_t* wykaz, uint8_t aktywny,
                                                        Storage::Partition* esp, Storage::Device** dev, bursztyn_rozruch_stan* stan,
                                                        WykazSlotu::Robocze** r) {
    const uint8_t cel = aktywny ? 0 : 1;
    if (!(*dev = natywny_dysk(esp)))
        return akt_odmowa("[AKTUALIZACJA] Odmowa: dysk systemowy nie jest jednoznaczny. System bez zmian.",
                          "Nie można jednoznacznie wskazać dysku systemowego. System bez zmian.");
    if (!Storage::esp_natywny_ab(*esp, aktywny))
        return akt_odmowa("[AKTUALIZACJA] Odmowa: aktualizacje A/B wymagaja nowszego ukladu ESP. System bez zmian.",
                          "Ten system zainstalowano starszą wersją. Aktualizacje wymagają migracji dysku. System bez zmian.");
    if (!Storage::rozruch_odczytaj_sektory(*dev, stan) || stan->slot_potwierdzony != aktywny || !rozruch_skrot_slotu(stan, aktywny))
        return akt_odmowa("[AKTUALIZACJA] Odmowa: dzialajacy slot nie jest potwierdzony w stanie rozruchu. System bez zmian.",
                          "Działający system nie jest potwierdzony w stanie rozruchu. System bez zmian.");
    bursztyn_rozruch_stan proba = *stan;
    if (!rozruch_ustaw_oczekujacy(&proba, (bursztyn_slot_t)cel, wykaz->wersjasystemu.major, wykaz->wersjasystemu.minor,
                                  wykaz->wersjasystemu.patch, rozruch_skrot_slotu(stan, aktywny)))
        return akt_odmowa("[AKTUALIZACJA] Odmowa: wersja nie jest nowsza od potwierdzonej. System bez zmian.",
                          "Wersja aktualizacji nie jest nowsza od działającej. System bez zmian.");
    uint64_t pakiet = 0;
    for (uint32_t e = 0; e < p.liczba; ++e) pakiet += WykazSlotu::na_dysku(akt_wpis(p, e).roz);
    if (p.jadra > 1 || !p.jadra_poprawne)
        return akt_odmowa("[AKTUALIZACJA] Odmowa: jadro w pakiecie jest niepoprawne albo jest ich kilka. System bez zmian.",
                          "Jądro w pakiecie aktualizacji jest niepoprawne. System bez zmian.");
    *r = static_cast<WykazSlotu::Robocze*>(kmalloc(sizeof(WykazSlotu::Robocze)));
    if (!*r) return akt_odmowa("[AKTUALIZACJA] Odmowa: brak pamieci. System bez zmian.", "Brak pamięci jądra na aktualizację. System bez zmian.", BWS_OTA_BLAD_PAMIECI);
    WykazSlotu::Miejsce kopia{}, stare{};
    PsfStatystyki s{};
    if (!WykazSlotu::zajmuje(**r, aktywny, true, &kopia) || !WykazSlotu::zajmuje(**r, cel, false, &stare) || !psf_statystyki(&s))
        return akt_odmowa("[AKTUALIZACJA] Odmowa: nie mozna odczytac plikow slotow. System bez zmian.",
                          "Nie można odczytać plików systemowych. System bez zmian.");
    /* Pakiet lezy na dysku dwa razy (przygotowanie i slot). Zwalniane miejsce starego slotu liczy sie dopiero po
     * przygotowaniu, wiec obie granice sa sprawdzane osobno. */
    constexpr uint64_t ZAPAS = 4ULL * 1024ULL * 1024ULL;
    if (s.wolne_bajty < pakiet + ZAPAS || s.wolne_bajty + stare.bajty < 2 * pakiet + kopia.bajty + ZAPAS ||
        s.wolne_wezly + stare.wezly < 2ULL * p.liczba + kopia.wezly + 64)
        return akt_odmowa("[AKTUALIZACJA] Odmowa: za malo miejsca na partycji systemowej. System bez zmian.",
                          "Za mało miejsca na partycji systemowej. System bez zmian.");
    return true;
}

/* Slot docelowy: niedokonczona aktualizacja uniewazniona, stare pliki usuniete, pliki aktywnego slotu skopiowane. */
__attribute__((noinline)) static bool natywny_otworz_slot(Storage::Device* dev, bursztyn_rozruch_stan* stan, uint8_t aktywny, WykazSlotu::Robocze& r) {
    if (stan->stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY && !natywny_wycofaj(dev, stan)) {
        akt_log("[AKTUALIZACJA] BLAD uniewaznienia poprzedniej aktualizacji.");
        return false;
    }
    const uint8_t cel = aktywny ? 0 : 1;
    if (!WykazSlotu::wyczysc(r, cel) || !WykazSlotu::uzupelnij(r, aktywny, cel)) {
        akt_log("[AKTUALIZACJA] BLAD przygotowania plikow slotu docelowego.");
        return false;
    }
    return true;
}

/* SHA-256 jadra slotu liczony w trakcie odczytu z ESP, bez bufora na cale jadro. */
enum class SkrotJadra { Ok, BladOdczytu, BladSkrotu };
__attribute__((noinline)) static SkrotJadra akt_skrot_jadra_esp(const Storage::Partition& esp, uint8_t slot, uint32_t* ile, uint8_t sha[32]) {
    struct Stan { mbedtls_sha256_context c; bool ok; } s{};
    for (int i = 0; i < 32; ++i) sha[i] = 0;
    mbedtls_sha256_init(&s.c);
    s.ok = mbedtls_sha256_starts_ret(&s.c, 0) == 0;
    const bool odczyt = s.ok && Storage::esp_przejdz_jadro_slotu(esp, slot, ile, [](void* v, const uint8_t* d, uint32_t n) {
        auto& x = *static_cast<Stan*>(v);
        return x.ok = mbedtls_sha256_update_ret(&x.c, d, n) == 0;
    }, &s);
    uint8_t wynik[32]{};
    if (odczyt) s.ok = mbedtls_sha256_finish_ret(&s.c, wynik) == 0;
    mbedtls_sha256_free(&s.c);
    if (!s.ok) return SkrotJadra::BladSkrotu;
    if (!odczyt) return SkrotJadra::BladOdczytu;
    for (int i = 0; i < 32; ++i) sha[i] = wynik[i];
    return SkrotJadra::Ok;
}

/* Pakiet bez jadra: jadro aktywnego slotu, zgodne z potwierdzonym skrotem. */
__attribute__((noinline)) static bool natywny_kopiuj_jadro(const Storage::Partition& esp, const bursztyn_rozruch_stan& stan, uint8_t aktywny, uint8_t sha[32]) {
    const uint8_t* wzor = rozruch_skrot_slotu(&stan, aktywny);
    const uint8_t cel = aktywny ? 0 : 1;
    uint32_t n = 0, m = 0;
    const bool ok = wzor && akt_skrot_jadra_esp(esp, aktywny, &n, sha) == SkrotJadra::Ok && WykazSlotu::rowne(sha, wzor, 32) &&
                    Storage::esp_kopiuj_jadro_slotu(esp, cel) && akt_skrot_jadra_esp(esp, cel, &m, sha) == SkrotJadra::Ok && m == n &&
                    WykazSlotu::rowne(sha, wzor, 32);
    if (!ok) akt_log("[AKTUALIZACJA] BLAD kopiowania jadra aktywnego slotu na ESP.");
    return ok;
}

/* Wykaz slotu, trwaly zapis BSP2, pelna kontrola odczytem z dysku i dopiero potem aktywacja jednym rekordem stanu. */
__attribute__((noinline)) static bool natywny_aktywuj(Storage::Device* dev, bursztyn_rozruch_stan* stan, uint8_t cel, const akt_wersja_t& w,
                                                      const uint8_t sha[32], WykazSlotu::Robocze& r) {
    const WykazSlotu::Wersja wersja{w.major, w.minor, w.patch};
    if (!WykazSlotu::zapisz(r, cel, wersja, sha) || !psf_flush_cache() || !psf_porzuc_czyste_bloki_cache()) {
        akt_log("[AKTUALIZACJA] BLAD trwalego zapisu slotu. Slot nieaktywowany.");
        return false;
    }
    if (const char* wada = WykazSlotu::wada(r, cel, wersja, sha)) {
        akt_log("[AKTUALIZACJA] BLAD kontroli slotu odczytem z dysku. Slot nieaktywowany.");
        akt_log(wada);
        return false;
    }
    akt_log(cel ? "[AKTUALIZACJA] Weryfikacja slotu B zakonczona." : "[AKTUALIZACJA] Weryfikacja slotu A zakonczona.");
    if (!rozruch_ustaw_oczekujacy(stan, (bursztyn_slot_t)cel, w.major, w.minor, w.patch, sha)) {
        akt_log("[AKTUALIZACJA] BLAD aktualizacji stanu rozruchu.");
        return false;
    }
    if (!Storage::rozruch_zapisz_sektory(dev, stan)) {
        akt_log("[AKTUALIZACJA] BLAD zapisu sektorow stanu rozruchu.");
        (void)natywny_wycofaj(dev, stan);              // jedna z kopii mogla juz aktywowac slot
        return false;
    }
    /* Kopie robocze nie sa potrzebne; niepowodzenie nie wplywa na slot. */
    (void)WykazSlotu::przejdz(r, AKT_SCIEZKA_PRZYGOTOWANIE, [](WykazSlotu::Co co, const char* s) {
        if (co == WykazSlotu::Co::Plik) (void)usun_twor(s);
        return true;
    });
    (void)psf_flush_cache();
    akt_log(cel ? "[AKTUALIZACJA] Slot B oczekuje na uruchomienie." : "[AKTUALIZACJA] Slot A oczekuje na uruchomienie.");
    akt_log("[AKTUALIZACJA] Wymagane ponowne uruchomienie.");
    return true;
}

void aktualizacja_sprawdz_rozruch(uint64_t mbi) {
    uint8_t uruchomiony_slot = 0; // 0 = A, 1 = B
    bool awaria_testowa = false;
    bool wymus_zainstalowany = false;

    if (mbi != 0) {
        const volatile uint32_t* info = reinterpret_cast<const volatile uint32_t*>(mbi);
        const uint32_t calosc = info[0];
        if (calosc >= 16 && mbi <= UINT64_MAX - calosc) {
            uint64_t off = 8;
            while (off + 8 <= calosc) {
                const uint32_t* tag = reinterpret_cast<const uint32_t*>(mbi + off);
                uint32_t typ = tag[0];
                uint32_t rozmiar = tag[1];
                if (rozmiar < 8 || off + rozmiar > calosc) break;
                if (typ == 1 && rozmiar > 8) {
                    const char* cmdline = reinterpret_cast<const char*>(mbi + off + 8);
                    if (akt_tekst_zawiera(cmdline, "bursztyn.slot=B")) {
                        uruchomiony_slot = 1;
                    } else if (akt_tekst_zawiera(cmdline, "bursztyn.slot=A")) {
                        uruchomiony_slot = 0;
                    }
                    if (akt_tekst_zawiera(cmdline, "bursztyn.awaria_slotu=B") ||
                        akt_tekst_zawiera(cmdline, "bursztyn.test_rollback=1")) {
                        awaria_testowa = true;
                    }
                    if (akt_tekst_zawiera(cmdline, "bursztyn.installed=1")) {
                        wymus_zainstalowany = true;
                    }
                    break;
                }
                if (typ == 0) break;
                off = (off + rozmiar + 7ULL) & ~7ULL;
            }
        }
    }

    psf_ustaw_aktywny_slot(uruchomiony_slot);

    bool jest_zainstalowany = instalator_system_zainstalowany() || wymus_zainstalowany;
    if (!jest_zainstalowany) {
        akt_log("[ROZRUCH] Srodowisko instalacyjne / Live ISO. Pominiecie walidacji partycji A/B LBA 2046/2047.");
        return;
    }
    if (instalator_bsp_wymagany()) {                   // parametr dodaje tylko BPR uruchomiony z dysku systemu
        natywny_sprawdz_rozruch(uruchomiony_slot);
        return;
    }

    bursztyn_rozruch_stan stan{};
    bool stan_odczytany = false;
    Storage::Device* dev = blokowy_dysk_systemowy();
    if (dev) {
        if (Storage::rozruch_weryfikuj_uklad_dysku(dev)) {
            stan_odczytany = Storage::rozruch_odczytaj_sektory(dev, &stan);
        } else {
            akt_log("[ROZRUCH] BLAD: Uklad dysku narusza zarezerwowane sektory stanu rozruchu LBA 2046/2047.");
        }
    }
    if (!stan_odczytany) {
        bursztyn_rozruch_stan k0{}, k1{};
        uint32_t g0 = 0, g1 = 0;
        bool r0 = czytaj_fragment_pliku("/aktualizacje/stan_rozruchu.k0", 0, (char*)&k0, sizeof(k0), &g0) && g0 == sizeof(k0);
        bool r1 = czytaj_fragment_pliku("/aktualizacje/stan_rozruchu.k1", 0, (char*)&k1, sizeof(k1), &g1) && g1 == sizeof(k1);
        if (r0 || r1) {
            stan_odczytany = rozruch_wybierz_poprawna_kopie(r0 ? &k0 : nullptr, r1 ? &k1 : nullptr, &stan);
        }
    }

    Storage::Partition esp{};
    char grub_potw[4]{'A', 0};
    char grub_oczek[16]{'B', 'R', 'A', 'K', 0};
    uint32_t grub_proby = 0;
    const bool esp_jest = blokowy_esp_systemowy(&esp);
    bool grub_ok = esp_jest && Storage::esp_odczytaj_grubenv(esp, grub_potw, grub_oczek, &grub_proby);

    if (stan_odczytany) {
        akt_log("[ROZRUCH] Stan rozruchu odczytany pomyslnie.");
        if (uruchomiony_slot == stan.slot_potwierdzony) {
            /* Uruchomiony zostal slot potwierdzony */
            uint8_t inny_slot = (uruchomiony_slot == 0) ? 1 : 0;
            const char* inny_str = (inny_slot == 1) ? "B" : "A";
            const char* ten_str  = (uruchomiony_slot == 0) ? "A" : "B";

            bool rollback_wykryty = false;
            if (grub_ok && (akt_porownaj_bajty(grub_oczek, "NIEUDANY", 8) == 0 ||
                            (grub_oczek[0] == inny_str[0] && grub_proby >= 1))) {
                rollback_wykryty = true;
            } else if (stan.slot_oczekujacy == inny_slot &&
                       (stan.stan_oczekujacego == BURSZTYN_STAN_NIEUDANY || stan.licznik_prob >= stan.maks_prob)) {
                rollback_wykryty = true;
            }

            if (rollback_wykryty) {
                if (inny_slot == 1) {
                    akt_log("[ROZRUCH] Nieudane uruchomienie slotu B.");
                    akt_log("[ROZRUCH] Powrot do slotu A.");
                } else {
                    akt_log("[ROZRUCH] Nieudane uruchomienie slotu A.");
                    akt_log("[ROZRUCH] Powrot do slotu B.");
                }
                rozruch_wykonaj_rollback(&stan);
                if (dev) Storage::rozruch_zapisz_sektory(dev, &stan);
                (void)zapisz_do_pliku("/aktualizacje/stan_rozruchu.k0", (const char*)&stan, sizeof(stan));
                (void)zapisz_do_pliku("/aktualizacje/stan_rozruchu.k1", (const char*)&stan, sizeof(stan));
                if (blokowy_esp_systemowy(&esp)) {
                    Storage::esp_zapisz_grubenv(esp, ten_str, "BRAK", 0);
                }
            } else if (esp_jest && Storage::esp_natywny(esp)) {
                /* BPR bez parametru bursztyn.bsp (wariant 8-R0): na ESP nie ma grubenv do naprawy. */
                akt_log("[ROZRUCH] Slot potwierdzony, rozruch przez BPR.");
            } else if (!grub_ok || akt_porownaj_bajty(grub_potw, ten_str, 1) != 0) {
                /* Samonaprawa grubenv ze stanu autorytatywnego LBA */
                akt_log("[ROZRUCH] Samonaprawa grubenv rozpoczeta.");
                if (blokowy_esp_systemowy(&esp)) {
                    bool wr_ok = Storage::esp_zapisz_grubenv(esp, ten_str, "BRAK", 0);
                    if (wr_ok) {
                        akt_log("[ROZRUCH] Samonaprawa grubenv zakonczona sukcesem.");
                    } else {
                        akt_log("[ROZRUCH] Blad zapisu esp_zapisz_grubenv!");
                    }
                } else {
                    akt_log("[ROZRUCH] Brak partycji ESP dla samonaprawy grubenv!");
                }
            }
        } else if (stan.slot_oczekujacy == uruchomiony_slot &&
                   stan.stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY &&
                   stan.licznik_prob < stan.maks_prob) {
            /* Uruchomiony zostal autoryzowany slot oczekujacy */
            if (uruchomiony_slot == 1) {
                akt_log("[ROZRUCH] Proba uruchomienia slotu B.");
            } else {
                akt_log("[ROZRUCH] Proba uruchomienia slotu A.");
            }
            if (awaria_testowa) {
                if (uruchomiony_slot == 1) {
                    akt_log("[TEST] Kontrolowana awaria przed potwierdzeniem slotu B.");
                } else {
                    akt_log("[TEST] Kontrolowana awaria przed potwierdzeniem slotu A.");
                }
                asm volatile("cli");
                for (;;) {
                    asm volatile("outb %0, $0x64" : : "a"((uint8_t)0xFE));
                    asm volatile("hlt");
                }
            }
        } else {
            /* KRYTYCZNA NIEZGODNOSC: uruchomiony slot NIE JEST autoryzowany w sektorach LBA! */
            const char* potw_str = (stan.slot_potwierdzony == 1) ? "B" : "A";
            akt_log("[ROZRUCH] BLAD KRYTYCZNY: Nieautoryzowany rozruch slotu!");
            akt_log("[ROZRUCH] Odrzucenie na podstawie kanonicznych sektorow stanu rozruchu.");
            akt_log("[ROZRUCH] Natychmiastowy powrot do potwierdzonego slotu.");
            if (blokowy_esp_systemowy(&esp)) {
                Storage::esp_zapisz_grubenv(esp, potw_str, "NIEUDANY", 0);
            }
            asm volatile("cli");
            for (;;) {
                asm volatile("outb %0, $0x64" : : "a"((uint8_t)0xFE));
                asm volatile("hlt");
            }
        }
    }
}

bool aktualizacja_potwierdz_rozruch(void) {
    if (!instalator_system_zainstalowany()) {
        return true;
    }
    uint8_t running_slot = psf_pobierz_aktywny_slot();
    if (instalator_bsp_wymagany()) return natywny_potwierdz(running_slot);
    bursztyn_rozruch_stan stan{};
    bool stan_odczytany = false;
    Storage::Device* dev = blokowy_dysk_systemowy();
    if (dev) {
        if (Storage::rozruch_weryfikuj_uklad_dysku(dev)) {
            stan_odczytany = Storage::rozruch_odczytaj_sektory(dev, &stan);
        } else {
            akt_log("[ROZRUCH] BLAD: Uklad dysku narusza zarezerwowane sektory stanu rozruchu LBA 2046/2047.");
        }
    }
    if (!stan_odczytany) {
        bursztyn_rozruch_stan k0{}, k1{};
        uint32_t g0 = 0, g1 = 0;
        bool r0 = czytaj_fragment_pliku("/aktualizacje/stan_rozruchu.k0", 0, (char*)&k0, sizeof(k0), &g0) && g0 == sizeof(k0);
        bool r1 = czytaj_fragment_pliku("/aktualizacje/stan_rozruchu.k1", 0, (char*)&k1, sizeof(k1), &g1) && g1 == sizeof(k1);
        if (r0 || r1) {
            stan_odczytany = rozruch_wybierz_poprawna_kopie(r0 ? &k0 : nullptr, r1 ? &k1 : nullptr, &stan);
        }
    }

    if (!stan_odczytany) {
        return true;
    }

    if (stan.slot_oczekujacy == running_slot && stan.stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY) {
        if (!rozruch_potwierdz_sukces(&stan, (bursztyn_slot_t)running_slot)) {
            return false;
        }
        if (dev) {
            if (Storage::rozruch_weryfikuj_uklad_dysku(dev)) {
                Storage::rozruch_zapisz_sektory(dev, &stan);
            }
        }
        (void)zapisz_do_pliku("/aktualizacje/stan_rozruchu.k0", (const char*)&stan, sizeof(stan));
        (void)zapisz_do_pliku("/aktualizacje/stan_rozruchu.k1", (const char*)&stan, sizeof(stan));

        Storage::Partition esp{};
        if (blokowy_esp_systemowy(&esp)) {
            const char* potw_str = (running_slot == 1) ? "B" : "A";
            Storage::esp_zapisz_grubenv(esp, potw_str, "BRAK", 0);
        }

        if (running_slot == 1) {
            akt_log("[ROZRUCH] Slot B potwierdzony.");
        } else {
            akt_log("[ROZRUCH] Slot A potwierdzony.");
        }
    }
    return true;
}

/* ---- instalacja ---- */
/* Zapis wpisu pakietu do pliku i odczyt kontrolny z tego pliku. Zapisane bajty musza zgadzac sie z tabela pakietu. */
__attribute__((noinline)) static bool akt_wypakuj(PakietPliku& p, const WpisPakietu& w, const char* cel) {
    (void)usun_twor(cel);
    if (!utworz_plik(cel)) return false;
    uint8_t h[32];
    const bool ok = akt_przejdz_wpis(p, w, [](void* v, uint64_t poz, const uint8_t* d, uint32_t n) {
        for (uint32_t i = 0; i < n; i += 4096)
            if (!zapisz_fragment_pliku(static_cast<const char*>(v), poz + i, (const char*)d + i, n - i > 4096 ? 4096 : n - i)) return false;
        return true;
    }, const_cast<char*>(cel)) && rozmiar_pliku(cel) == w.roz && akt_przejdz_plik(cel, 0, w.roz, p.porcja, h) && akt_rowne_skroty(h, w.sha);
    if (!ok) (void)usun_twor(cel);
    return ok;
}
/* Jadro z pakietu na ESP. Wpis katalogu slotu zmienia sie dopiero, gdy wszystkie bajty zgodzily sie z tabela. */
__attribute__((noinline)) static bool akt_zapisz_jadro_esp(PakietPliku& p, const WpisPakietu& w, const Storage::Partition& esp, uint8_t slot) {
    Storage::EspZapisSlotu z{};
    return Storage::esp_zapis_start(esp, slot, (uint32_t)w.roz, &z) &&
           akt_przejdz_wpis(p, w, [](void* v, uint64_t, const uint8_t* d, uint32_t n) {
               return Storage::esp_zapis_porcja(static_cast<Storage::EspZapisSlotu*>(v), d, n);
           }, &z) && Storage::esp_zapis_koniec(&z);
}

static bool akt_zainstaluj_pakiet(PakietPliku& pak, const akt_wykaz_t* wykaz);

bool aktualizacja_zainstaluj_plik(const char* sciezka, const akt_wykaz_t* wykaz) {
    if (!sciezka || !wykaz) return false;
    g_akt_powod = nullptr;
    g_akt_kod = BWS_OTA_BLAD_INSTALACJI;
    g_akt_zly_pakiet = false;
    auto* p = static_cast<PakietPliku*>(kmalloc(sizeof(PakietPliku)));
    if (!p) return akt_odmowa("[AKTUALIZACJA] Odmowa: brak pamieci. System bez zmian.", "Brak pamięci jądra na aktualizację. System bez zmian.", BWS_OTA_BLAD_PAMIECI);
    bool ok = akt_otworz_pakiet(*p, sciezka, wykaz);
    g_akt_zly_pakiet = !ok;
    if (!ok && g_akt_blad_odczytu) akt_odmowa("[AKTUALIZACJA] BLAD odczytu pakietu.", "Nie udało się odczytać pakietu aktualizacji z dysku. System bez zmian.", BWS_OTA_BLAD_ODCZYTU);
    else if (!ok) akt_odmowa("[AKTUALIZACJA] BLAD weryfikacji pakietu.", "Pakiet nie zgadza się z podpisanym wykazem (SHA-256). System bez zmian.", BWS_OTA_BLAD_SHA256);
    else ok = akt_zainstaluj_pakiet(*p, wykaz);
    kfree(p);
    return ok;
}

__attribute__((noinline)) static bool akt_zainstaluj_pakiet(PakietPliku& pak, const akt_wykaz_t* wykaz) {
    /* Ochrona przed downgrade / reinstalacja. */
    akt_wersja_t biezaca;
    aktualizacja_biezaca_wersja(&biezaca);
    akt_wersja_t docel = wykaz->wersjasystemu;
    akt_wersja_t mini = wykaz->minimalnawersja;
    if (!akt_czy_dozwolona_aktualizacja(&biezaca, &docel, &mini)) {
        return akt_odmowa("[AKTUALIZACJA] BLAD wersji (downgrade lub ta sama wersja).",
                          "Tej wersji nie można zainstalować na obecnym systemie. System bez zmian.", BWS_OTA_BLAD_WERSJI);
    }

    /* Sprawdz uklad A/B: czy katalog /sloty istnieje */
    if (!czy_katalog_istnieje("/sloty")) {
        return akt_odmowa("[AKTUALIZACJA] BLAD: Wykryto starszy uklad partycji bez obslugi A/B. Aktualizacja wstrzymana.",
                          "Ta instalacja nie ma slotów A/B. System bez zmian.", BWS_OTA_BLAD_UKLADU_DYSKU);
    }

    Storage::Partition esp{};
    if (!blokowy_esp_systemowy(&esp)) {
        return akt_odmowa("[AKTUALIZACJA] BLAD: Brak partycji ESP dla rozruchu A/B.",
                          "Nie znaleziono partycji rozruchowej ESP. System bez zmian.", BWS_OTA_BLAD_UKLADU_DYSKU);
    }
    uint8_t aktywny = psf_pobierz_aktywny_slot();
    uint8_t cel_slot = (aktywny == 0) ? 1 : 0;
    const uint32_t liczba = pak.liczba;

    /* Dysk uruchamiany przez BPR: te same kroki, a dodatkowo kontrole przed pierwszym zapisem i wykaz slotu. */
    const bool natywny = Storage::esp_natywny(esp);
    struct Zwolnij { WykazSlotu::Robocze* r = nullptr; ~Zwolnij() { if (r) kfree(r); } } robocze;
    Storage::Device* dev_natywny = nullptr;
    bursztyn_rozruch_stan stan_natywny{};
    if (natywny && !natywny_przygotuj(pak, wykaz, aktywny, &esp, &dev_natywny, &stan_natywny, &robocze.r)) return false;

    if (aktywny == 0) {
        akt_log("[AKTUALIZACJA] Aktywny slot A.");
        akt_log("[AKTUALIZACJA] Przygotowanie slotu B.");
    } else {
        akt_log("[AKTUALIZACJA] Aktywny slot B.");
        akt_log("[AKTUALIZACJA] Przygotowanie slotu A.");
    }

    (void)zapewnij_katalog(AKT_SCIEZKA_PRZYGOTOWANIE);

    /* Faza 1: staging wszystkich plikow do /aktualizacje/przygotowanie/. */
    for (uint32_t e = 0; e < liczba; ++e) {
        const WpisPakietu w = akt_wpis(pak, e);
        const uint8_t* wpis = w.wpis;
        size_t kat_len = 0;
        while (kat_len < AKT_WPIS_KATEGORIA_DL && wpis[kat_len] != 0) ++kat_len;
        const uint8_t* sc = w.sciezka;
        size_t sc_len = 0;
        while (sc_len < AKT_WPIS_SCIEZKA_DL && sc[sc_len] != 0) ++sc_len;

        char stage[160] = {0};
        {
            size_t p = 0;
            const char* pre = "/aktualizacje/przygotowanie/";
            while (*pre && p < sizeof(stage) - 1) stage[p++] = *pre++;
            for (size_t i = 0; i < kat_len && p < sizeof(stage) - 1; ++i) stage[p++] = (char)wpis[i];
            if (p < sizeof(stage) - 1) stage[p++] = '_';
            for (size_t i = 0; i < sc_len && p < sizeof(stage) - 1; ++i) {
                char c = (char)sc[i];
                stage[p++] = (c == '/') ? '_' : c;
            }
            stage[p] = '\0';
            if (p == 0 || p >= sizeof(stage) - 1) return false;
        }

        if (!akt_wypakuj(pak, w, stage)) {
            akt_log("[AKTUALIZACJA] BLAD przygotowania (staging).");
            return false;
        }
    }

    if (natywny && !natywny_otworz_slot(dev_natywny, &stan_natywny, aktywny, *robocze.r)) return false;

    /* Faza 2: commit do docelowego NIEAKTYWNEGO slotu */
    const char* pref_slotu = (cel_slot == 1) ? "/sloty/b" : "/sloty/a";
    uint8_t sha_jadra[32]{};
    bool jadro_zapisane_esp = false;
    bool sha_jadra_ok = false;

    for (uint32_t e = 0; e < liczba; ++e) {
        const WpisPakietu w = akt_wpis(pak, e);
        const uint8_t* wpis = w.wpis;
        size_t kat_len = 0;
        while (kat_len < AKT_WPIS_KATEGORIA_DL && wpis[kat_len] != 0) ++kat_len;
        const uint8_t* sc = w.sciezka;
        size_t sc_len = 0;
        while (sc_len < AKT_WPIS_SCIEZKA_DL && sc[sc_len] != 0) ++sc_len;

        bool jest_jadro = (kat_len == 5 && akt_porownaj_bajty(wpis, "jadro", 5) == 0);
        bool jest_boot  = (kat_len == 4 && akt_porownaj_bajty(wpis, "boot", 4) == 0);

        if (akt_jest_jadrem(wpis, kat_len, sc)) {
            if (w.roz == 0 || w.roz > 16ULL * 1024ULL * 1024ULL) {
                akt_log("[AKTUALIZACJA] BLAD rozmiaru jadra dla ESP.");
                return false;
            }
            if (!akt_zapisz_jadro_esp(pak, w, esp, cel_slot)) {
                akt_log("[AKTUALIZACJA] BLAD zapisu jadra na ESP.");
                return false;
            }
            uint8_t h_esp[32]{};
            uint32_t esp_got = 0;
            const SkrotJadra wynik_esp = akt_skrot_jadra_esp(esp, cel_slot, &esp_got, h_esp);
            const bool hok = wynik_esp != SkrotJadra::BladSkrotu;
            if (wynik_esp == SkrotJadra::BladOdczytu || (hok && esp_got != w.roz)) {
                akt_log("[AKTUALIZACJA] BLAD weryfikacji jadra na ESP.");
                return false;
            }
            if (!hok) {
                for (int i = 0; i < 32; ++i) { h_esp[i] = 0; sha_jadra[i] = 0; }
                sha_jadra_ok = false;
                akt_log("[AKTUALIZACJA] BLAD obliczania SHA-256 jadra na ESP.");
                return false;
            }
            const uint8_t* oczekiwany = w.sha;
            uint8_t diff = 0;
            uint8_t any = 0;
            for (int i = 0; i < 32; ++i) {
                diff |= (uint8_t)(h_esp[i] ^ oczekiwany[i]);
                any |= h_esp[i];
            }
            if (diff != 0 || any == 0) {
                for (int i = 0; i < 32; ++i) { h_esp[i] = 0; sha_jadra[i] = 0; }
                sha_jadra_ok = false;
                akt_log("[AKTUALIZACJA] BLAD sumy SHA-256 jadra na ESP.");
                return false;
            }
            for (int i = 0; i < 32; ++i) {
                sha_jadra[i] = h_esp[i];
                h_esp[i] = 0;
            }
            jadro_zapisane_esp = true;
            sha_jadra_ok = true;
        }

        char cel[160] = {0};
        const char* sub = nullptr;
        if (jest_jadro) sub = "/system/jadro/";
        else if (kat_len == 9 && akt_porownaj_bajty(wpis, "aplikacje", 9) == 0) sub = "/programy/";
        else if (kat_len == 10 && akt_porownaj_bajty(wpis, "biblioteki", 10) == 0) sub = "/system/biblioteki/";
        else if (kat_len == 6 && akt_porownaj_bajty(wpis, "konfig", 6) == 0) sub = "/system/konfig/";
        else if (jest_boot) sub = "/system/boot/";
        if (!sub) return false;

        size_t p = 0;
        while (pref_slotu[p] && p < sizeof(cel) - 1) { cel[p] = pref_slotu[p]; ++p; }
        size_t sp = 0;
        while (sub[sp] && p < sizeof(cel) - 1) { cel[p++] = sub[sp++]; }
        for (size_t i = 0; i < sc_len && p < sizeof(cel) - 1; ++i) { cel[p++] = (char)sc[i]; }
        cel[p] = '\0';
        if (p >= sizeof(cel) - 1) return false;

        {
            char katalog_tmp[160] = {0};
            size_t cp = 0;
            size_t ostatni_slash = 0;
            for (size_t i = 0; cel[i] != '\0'; ++i) if (cel[i] == '/') ostatni_slash = i;
            for (size_t i = 0; i < ostatni_slash && i < sizeof(katalog_tmp) - 1; ++i) katalog_tmp[cp++] = cel[i];
            katalog_tmp[cp] = '\0';

            char pref[160] = {0};
            size_t pp = 0;
            for (size_t i = 0; katalog_tmp[i] != '\0'; ++i) {
                if (pp < sizeof(pref) - 1) pref[pp++] = katalog_tmp[i];
                if (katalog_tmp[i] == '/' && pp > 1) {
                    pref[pp] = '\0';
                    (void)zapewnij_katalog(pref);
                }
            }
            if (pp > 0) {
                pref[pp] = '\0';
                (void)zapewnij_katalog(pref);
            }
        }

        if (!akt_wypakuj(pak, w, cel)) {
            akt_log("[AKTUALIZACJA] BLAD instalacji (commit).");
            return false;
        }
    }

    if (natywny && !jadro_zapisane_esp) {
        if (!natywny_kopiuj_jadro(esp, stan_natywny, aktywny, sha_jadra)) return false;
        jadro_zapisane_esp = sha_jadra_ok = true;
    }
    if (!jadro_zapisane_esp) {
        Storage::EspLayout lay{};
        if (!Storage::esp_odczytaj_uklad(esp, &lay)) {
            akt_log("[AKTUALIZACJA] BLAD odczytu ukladu ESP dla docelowego slotu.");
            return false;
        }
        uint32_t target_ksize = (cel_slot == 0) ? lay.jadro_a_size : lay.jadro_b_size;
        if (target_ksize == 0 || target_ksize > 16 * 1024 * 1024) {
            akt_log("[AKTUALIZACJA] BLAD: Brak poprawnego jadra w docelowym slocie ESP.");
            return false;
        }
        uint32_t g = 0;
        uint8_t h_cur[32]{};
        const SkrotJadra wynik_esp = akt_skrot_jadra_esp(esp, cel_slot, &g, h_cur);
        const bool hok = wynik_esp != SkrotJadra::BladSkrotu;
        if (wynik_esp == SkrotJadra::BladOdczytu || (hok && g != target_ksize)) {
            akt_log("[AKTUALIZACJA] BLAD odczytu jadra z docelowego slotu ESP.");
            return false;
        }
        uint8_t any = 0;
        if (hok) {
            for (int i = 0; i < 32; ++i) any |= h_cur[i];
        }
        if (!hok || any == 0) {
            for (int i = 0; i < 32; ++i) { h_cur[i] = 0; sha_jadra[i] = 0; }
            sha_jadra_ok = false;
            akt_log("[AKTUALIZACJA] BLAD obliczania SHA-256 istniejacego jadra na ESP.");
            return false;
        }
        for (int i = 0; i < 32; ++i) {
            sha_jadra[i] = h_cur[i];
            h_cur[i] = 0;
        }
        sha_jadra_ok = true;
    }

    if (!sha_jadra_ok) {
        akt_log("[AKTUALIZACJA] BLAD: Brak wiarygodnego skrotu SHA-256 jadra docelowego.");
        return false;
    }

    {
        char sciezka_wersji[64] = {0};
        size_t wp = 0;
        while (pref_slotu[wp]) { sciezka_wersji[wp] = pref_slotu[wp]; ++wp; }
        const char* sw = "/system/wersja";
        size_t sp = 0;
        while (sw[sp] && wp < sizeof(sciezka_wersji) - 1) { sciezka_wersji[wp++] = sw[sp++]; }
        sciezka_wersji[wp] = '\0';

        char tekst[16] = {0};
        size_t p = 0;
        uint32_t cz[3] = {wykaz->wersjasystemu.major, wykaz->wersjasystemu.minor, wykaz->wersjasystemu.patch};
        for (int k = 0; k < 3; ++k) {
            uint32_t v = cz[k];
            char tmp[5]; int tl = 0;
            if (v == 0) tmp[tl++] = '0';
            else { char rev[5]; int rl = 0; while (v > 0) { rev[rl++] = (char)('0' + v % 10); v /= 10; } while (rl > 0) tmp[tl++] = rev[--rl]; }
            for (int i = 0; i < tl && p < sizeof(tekst) - 2; ++i) tekst[p++] = tmp[i];
            if (k < 2 && p < sizeof(tekst) - 2) tekst[p++] = '.';
        }
        if (p < sizeof(tekst) - 1) tekst[p++] = '\n';
        tekst[p] = '\0';
        const bool wersja_ok = akt_napisz_tekst(sciezka_wersji, tekst, p);
        if (natywny && !wersja_ok) {
            akt_log("[AKTUALIZACJA] BLAD zapisu wersji slotu.");
            return false;
        }
    }
    if (natywny) return natywny_aktywuj(dev_natywny, &stan_natywny, cel_slot, docel, sha_jadra, *robocze.r);

    (void)psf_flush_cache();

    if (cel_slot == 1) {
        akt_log("[AKTUALIZACJA] Weryfikacja slotu B zakonczona.");
    } else {
        akt_log("[AKTUALIZACJA] Weryfikacja slotu A zakonczona.");
    }

    bursztyn_rozruch_stan stan{};
    bool stan_ok = false;
    Storage::Device* dev = blokowy_dysk_systemowy();
    if (dev) {
        if (!Storage::rozruch_weryfikuj_uklad_dysku(dev)) {
            akt_log("[AKTUALIZACJA] BLAD: Uklad dysku niezgodny z zarezerwowanymi sektorami stanu rozruchu LBA 2046/2047!");
            return false;
        }
        stan_ok = Storage::rozruch_odczytaj_sektory(dev, &stan);
    }
    if (!stan_ok) {
        bursztyn_rozruch_stan k0{}, k1{};
        uint32_t g0 = 0, g1 = 0;
        bool r0 = czytaj_fragment_pliku("/aktualizacje/stan_rozruchu.k0", 0, (char*)&k0, sizeof(k0), &g0) && g0 == sizeof(k0);
        bool r1 = czytaj_fragment_pliku("/aktualizacje/stan_rozruchu.k1", 0, (char*)&k1, sizeof(k1), &g1) && g1 == sizeof(k1);
        if (r0 || r1) {
            stan_ok = rozruch_wybierz_poprawna_kopie(r0 ? &k0 : nullptr, r1 ? &k1 : nullptr, &stan);
        }
    }
    if (!stan_ok) {
        rozruch_stan_poczatkowy(&stan, biezaca.major, biezaca.minor, biezaca.patch);
    }

    if (!rozruch_ustaw_oczekujacy(&stan, (bursztyn_slot_t)cel_slot, docel.major, docel.minor, docel.patch, sha_jadra)) {
        akt_log("[AKTUALIZACJA] BLAD aktualizacji stanu rozruchu.");
        return false;
    }

    if (dev) {
        if (!Storage::rozruch_weryfikuj_uklad_dysku(dev)) {
            akt_log("[AKTUALIZACJA] BLAD: Uklad dysku narusza zarezerwowane sektory LBA 2046/2047!");
            return false;
        }
        if (!Storage::rozruch_zapisz_sektory(dev, &stan)) {
            akt_log("[AKTUALIZACJA] BLAD zapisu sektorow stanu rozruchu.");
            return false;
        }
    }

    (void)zapisz_do_pliku("/aktualizacje/stan_rozruchu.k0", (const char*)&stan, sizeof(stan));
    (void)zapisz_do_pliku("/aktualizacje/stan_rozruchu.k1", (const char*)&stan, sizeof(stan));

    const char* potw_str = (aktywny == 0) ? "A" : "B";
    const char* oczek_str = (cel_slot == 1) ? "B" : "A";
    if (!Storage::esp_zapisz_grubenv(esp, potw_str, oczek_str, 0)) {
        akt_log("[AKTUALIZACJA] BLAD zapisu grubenv.");
        return false;
    }

    (void)psf_flush_cache();

    if (cel_slot == 1) {
        akt_log("[AKTUALIZACJA] Slot B oczekuje na uruchomienie.");
    } else {
        akt_log("[AKTUALIZACJA] Slot A oczekuje na uruchomienie.");
    }
    akt_log("[AKTUALIZACJA] Wymagane ponowne uruchomienie.");
    return true;
}

/* ---- samotest ---- */
/* Wektor testowy: kanoniczny wykaz 0.2.0 podpisany developerskim kluczem testowym.
 * Podpis wygenerowany hostowo (narzedzia/aktualizacje), zweryfikowany w QEMU. */
static const char AKT_TEST_KANONICZNE[] =
    "wersjaformatu=1\n"
    "wersjasystemu=0.2.0\n"
    "minimalnawersja=0.1.0\n"
    "plik=bursztyn-0.2.0.akt\n"
    "rozmiar=566\n"
    "sumasha256=3ccc093924026f1e757399d44f82c469636202f2a880bb707ebd0bb345cbddd4\n"
    "kanal=stabilny\n";
static const uint8_t AKT_TEST_PODPIS[256] = {
    0x39, 0xC3, 0xAE, 0x4C, 0x10, 0xE1, 0x80, 0x66, 0xB4, 0x4D, 0xC0, 0x39, 0x72, 0xE7, 0x48, 0x6A,
    0x95, 0x72, 0x51, 0xC0, 0x59, 0x53, 0xC3, 0x63, 0xA5, 0x81, 0xB7, 0x2C, 0x9C, 0x90, 0x90, 0x24,
    0x21, 0x14, 0xC7, 0x92, 0x3B, 0xCD, 0x94, 0x9B, 0x30, 0xEA, 0xF9, 0x16, 0x8A, 0x54, 0xD7, 0xEB,
    0x50, 0x8C, 0xB7, 0x33, 0x6D, 0x78, 0xBA, 0xF1, 0x47, 0x2C, 0x39, 0x7F, 0x1A, 0x25, 0xA3, 0x5D,
    0xEF, 0xE1, 0x2F, 0x1A, 0x55, 0xF2, 0x3F, 0x2C, 0x27, 0xD3, 0xF4, 0x14, 0xD6, 0x97, 0x34, 0xFA,
    0x8B, 0x8F, 0x5E, 0x22, 0x2D, 0xDB, 0xAC, 0x9F, 0x5C, 0xAE, 0xD1, 0x85, 0x35, 0x45, 0x88, 0x75,
    0xDF, 0x74, 0xB5, 0x62, 0x55, 0xA1, 0xD4, 0x08, 0x0D, 0xFE, 0x8E, 0x98, 0x4E, 0x17, 0xF0, 0x0F,
    0xEF, 0x40, 0xBB, 0xFB, 0x4F, 0x86, 0xB9, 0xAA, 0x50, 0xBE, 0x04, 0xCC, 0x73, 0x81, 0x5A, 0xFB,
    0x86, 0x68, 0x3F, 0x3A, 0x8F, 0xC7, 0xC4, 0x75, 0xD3, 0x33, 0xBD, 0x05, 0xCD, 0x3F, 0x54, 0x85,
    0x16, 0x29, 0x7C, 0x55, 0x84, 0x96, 0xF0, 0x64, 0x4A, 0x09, 0x18, 0x8D, 0x1B, 0x37, 0xC9, 0xF8,
    0x61, 0x3D, 0x6D, 0xCC, 0xD4, 0x62, 0x93, 0xE7, 0x52, 0xE7, 0x4A, 0xEB, 0x05, 0x45, 0xBA, 0xE2,
    0x97, 0x1E, 0x2D, 0x10, 0x06, 0x09, 0x93, 0xC8, 0x4B, 0xCD, 0x1D, 0x8F, 0x60, 0xDF, 0xFC, 0x14,
    0xC2, 0xCD, 0x8E, 0xE9, 0xAF, 0xB2, 0xF1, 0x27, 0x12, 0x6D, 0x85, 0xD6, 0xE4, 0xB5, 0x8C, 0x6E,
    0xA2, 0x3F, 0xC1, 0xFC, 0x3A, 0xF1, 0xDF, 0x2D, 0xE6, 0x52, 0x76, 0xAC, 0xE3, 0x42, 0x22, 0xF5,
    0x88, 0x78, 0x82, 0xD0, 0xFA, 0x51, 0x16, 0x47, 0xB4, 0xD0, 0x24, 0x07, 0xE9, 0x22, 0x5B, 0x8B,
    0xA5, 0xA3, 0x81, 0xE8, 0xE5, 0xAF, 0x01, 0xEE, 0x0D, 0x22, 0x26, 0x45, 0xDC, 0x0A, 0xFD, 0xD0,
};

void aktualizacja_samotest_automatyczny(void) {
    akt_log("[AKTUALIZACJA] Sprawdzanie dostepnosci aktualizacji.");
    int zdane = 0, zlane = 0;
    auto raport = [&](const char* nazwa, bool ok, bool oczekiwane_ok) {
        bool zgodne = (ok == oczekiwane_ok);
        if (zgodne) ++zdane; else ++zlane;
        (void)nazwa;
    };
    /* 1. Poprawny wykaz testowy (parser). */
    {
        char bufor[1024];
        size_t p = 0;
        const char* k = AKT_TEST_KANONICZNE;
        while (*k && p < sizeof(bufor) - 1) bufor[p++] = *k++;
        /* Dopisz podpis hex. */
        static const char hx[] = "0123456789abcdef";
        const char* pre = "podpis=";
        /* Plik wykazu ma kolejnosc: ...sumasha256, podpis, kanal.
         * Wektor kanoniczny nie zawiera podpisu, wiec skladamy pelny wykaz. */
        char pelny[1600] = {0};
        size_t q = 0;
        const char* linie[] = {
            "wersjaformatu=1\n", "wersjasystemu=0.2.0\n", "minimalnawersja=0.1.0\n",
            "plik=bursztyn-0.2.0.akt\n", "rozmiar=566\n",
            "sumasha256=3ccc093924026f1e757399d44f82c469636202f2a880bb707ebd0bb345cbddd4\n"
        };
        for (int i = 0; i < 6; ++i) {
            const char* s = linie[i];
            while (*s && q < sizeof(pelny) - 1) pelny[q++] = *s++;
        }
        const char* pp = "podpis=";
        while (*pp && q < sizeof(pelny) - 1) pelny[q++] = *pp++;
        for (int i = 0; i < 256 && q < sizeof(pelny) - 1; ++i) {
            pelny[q++] = hx[(AKT_TEST_PODPIS[i] >> 4) & 0xF];
            if (q < sizeof(pelny) - 1) pelny[q++] = hx[AKT_TEST_PODPIS[i] & 0xF];
        }
        if (q < sizeof(pelny) - 1) pelny[q++] = '\n';
        const char* kl = "kanal=stabilny\n";
        while (*kl && q < sizeof(pelny) - 1) pelny[q++] = *kl++;
        pelny[q] = '\0';
        akt_wykaz_t w;
        int rc = akt_parsuj_wykaz(pelny, q, &w);
        raport("wykaz-poprawny", rc == AKT_OK, true);
        if (rc == AKT_OK) {
            akt_log("[AKTUALIZACJA] Dostepna wersja 0.2.0.");
            /* 2. Weryfikacja podpisu wektora. */
            size_t klen = 0;
            while (AKT_TEST_KANONICZNE[klen] != '\0') ++klen;
            bool sig = aktualizacja_weryfikuj_podpis((const uint8_t*)AKT_TEST_KANONICZNE, klen, AKT_TEST_PODPIS);
#if AKTUALIZACJA_KLUCZ_JEST_TESTOWY
            raport("podpis-poprawny", sig, true);
            if (sig) akt_log("[AKTUALIZACJA] Podpis poprawny (klucz testowy).");
            else akt_log("[AKTUALIZACJA] BLAD weryfikacji podpisu.");
            /* 3. Zly podpis musi zostac odrzucony. */
            uint8_t zly[256];
            for (int i = 0; i < 256; ++i) zly[i] = AKT_TEST_PODPIS[i];
            zly[0] ^= 0x01;
            bool sig2 = aktualizacja_weryfikuj_podpis((const uint8_t*)AKT_TEST_KANONICZNE, klen, zly);
            raport("podpis-zly", sig2, false);
            /* 4. Pelna weryfikacja wykazu (parser+podpis). */
            akt_wykaz_t w2;
            bool ww = aktualizacja_weryfikuj_wykaz(pelny, q, &w2);
            raport("wykaz-weryfikacja", ww, true);
#else
            /* W konfiguracji RELEASE podpis wygenerowany kluczem testowym z repozytorium
             * MUSI zostac bezwzglednie odrzucony (ochrona przed kluczem testowym). */
            raport("podpis-testowy-odrzucony", !sig, true);
            if (!sig) akt_log("[AKTUALIZACJA] Podpis testowy prawidlowo odrzucony w wydaniu (ochrona klucza).");
            else akt_log("[AKTUALIZACJA] BLAD: klucz testowy zaakceptowany w wydaniu!");
            /* Pelna weryfikacja wykazu podpisanego kluczem testowym tez musi zostac odrzucona. */
            akt_wykaz_t w2;
            bool ww = aktualizacja_weryfikuj_wykaz(pelny, q, &w2);
            raport("wykaz-testowy-odrzucony", !ww, true);
#endif
        }
        (void)bufor; (void)p; (void)pre;
    }
    /* 5. Odrzucanie zlych danych (parser fail-closed). */
    {
        akt_wykaz_t w;
        raport("pusty", akt_parsuj_wykaz("", 0, &w) == AKT_OK, false);
        const char dup[] = "wersjaformatu=1\nwersjaformatu=1\n";
        raport("duplikat", akt_parsuj_wykaz(dup, sizeof(dup) - 1, &w) == AKT_OK, false);
        const char zlykanal[] = "wersjaformatu=1\nwersjasystemu=0.2.0\nminimalnawersja=0.1.0\n"
            "plik=bursztyn-0.2.0.akt\nrozmiar=566\n"
            "sumasha256=3ccc093924026f1e757399d44f82c469636202f2a880bb707ebd0bb345cbddd4\n"
            "podpis=00\nkanal=nieznany\n";
        raport("kanal", akt_parsuj_wykaz(zlykanal, sizeof(zlykanal) - 1, &w) == AKT_OK, false);
        const char zlyformat[] = "wersjaformatu=99\nwersjasystemu=0.2.0\nminimalnawersja=0.1.0\n"
            "plik=bursztyn-0.2.0.akt\nrozmiar=566\n"
            "sumasha256=3ccc093924026f1e757399d44f82c469636202f2a880bb707ebd0bb345cbddd4\n"
            "podpis=00\nkanal=stabilny\n";
        raport("format", akt_parsuj_wykaz(zlyformat, sizeof(zlyformat) - 1, &w) == AKT_OK, false);
    }
    /* 6. Wersje: porownanie numeryczne, downgrade. */
    {
        akt_wersja_t a{0, 1, 0}, b{0, 2, 0}, m{0, 1, 0};
        raport("dozwolona", akt_czy_dozwolona_aktualizacja(&a, &b, &m) == 1, true);
        raport("ta-sama", akt_czy_dozwolona_aktualizacja(&b, &b, &m) == 1, false);
        raport("downgrade", akt_czy_dozwolona_aktualizacja(&b, &a, &m) == 1, false);
        akt_wersja_t v1{0, 9, 0}, v2{0, 10, 0};
        raport("numeryczna", akt_porownaj_wersje(&v1, &v2) < 0, true);
    }
    /* 7. Pakiet: poprawny i zly (syntetyczny, w RAM). */
    {
        /* Minimalny pakiet BAKT z 1 wpisem konfig/test.txt. */
        static const uint8_t tresc[] = {'t', 'e', 's', 't'};
        uint8_t pakiet[16 + 256 + 4];
        pakiet[0] = 'B'; pakiet[1] = 'A'; pakiet[2] = 'K'; pakiet[3] = 'T';
        pakiet[4] = 1; pakiet[5] = 0; pakiet[6] = 0; pakiet[7] = 0;
        pakiet[8] = 1; pakiet[9] = 0; pakiet[10] = 0; pakiet[11] = 0;
        pakiet[12] = 0; pakiet[13] = 0; pakiet[14] = 0; pakiet[15] = 0;
        uint8_t* wpis = pakiet + 16;
        for (int i = 0; i < 256; ++i) wpis[i] = 0;
        wpis[0] = 'k'; wpis[1] = 'o'; wpis[2] = 'n'; wpis[3] = 'f'; wpis[4] = 'i'; wpis[5] = 'g';
        uint8_t* sc = wpis + 32;
        const char* nazwa = "test.txt";
        for (int i = 0; nazwa[i]; ++i) sc[i] = (uint8_t)nazwa[i];
        uint64_t off = 16 + 256;
        for (int i = 0; i < 8; ++i) wpis[32 + 128 + i] = (uint8_t)((off >> (8 * i)) & 0xFF);
        uint64_t roz = 4;
        for (int i = 0; i < 8; ++i) wpis[32 + 128 + 8 + i] = (uint8_t)((roz >> (8 * i)) & 0xFF);
        uint8_t h[32]{};
        bool hok = aktualizacja_sha256(tresc, 4, h);
        raport("pakiet-sha256", hok, true);
        if (hok) {
            for (int i = 0; i < 32; ++i) {
                wpis[32 + 128 + 8 + 8 + i] = h[i];
                h[i] = 0;
            }
            pakiet[16 + 256 + 0] = 't'; pakiet[16 + 256 + 1] = 'e';
            pakiet[16 + 256 + 2] = 's'; pakiet[16 + 256 + 3] = 't';
            raport("pakiet-struktura", akt_sprawdz_pakiet(pakiet, sizeof(pakiet), nullptr) == AKT_OK, true);
            pakiet[0] = 'X';
            raport("pakiet-magic", akt_sprawdz_pakiet(pakiet, sizeof(pakiet), nullptr) == AKT_OK, false);
            pakiet[0] = 'B';
        } else {
            for (int i = 0; i < 32; ++i) h[i] = 0;
            raport("pakiet-struktura", false, true);
        }
    }
    if (zlane == 0) {
        akt_log("[AKTUALIZACJA] Samotest: wszystkie kontrole przeszly.");
    } else {
        akt_log("[AKTUALIZACJA] BLAD samotestu.");
    }
    {
        /* Zliczanie bez snprintf: log prosty. */
        (void)zdane; (void)zlane;
    }
}

/* =========================================================================
 * BWS OTA ABI - obsluga Ring 3 (BWS 84: status, BWS 85: polecenie)
 * ========================================================================= */

static BwsOtaStatus g_ota_stan{};
/* SHA-256 pakietu, ktorego tresc jadro rzeczywiscie sprawdzilo od startu systemu. Zgodnosc samego rozmiaru to za malo. */
static uint8_t s_sprawdzony_pakiet[32]{};
static bool s_pakiet_sprawdzony = false;

/* Pakiet w pobieranie.tmp: juz gotowy albo skopiowany z `zrodlo`; zawsze zweryfikowany z odczytu dysku. */
__attribute__((noinline)) static BwsOtaBlad akt_przygotuj_pobrany(const char* zrodlo, const akt_wykaz_t& wykaz) {
    s_pakiet_sprawdzony = false;
    auto* p = static_cast<PakietPliku*>(kmalloc(sizeof(PakietPliku)));
    if (!p) return BWS_OTA_BLAD_PAMIECI;
    BwsOtaBlad wynik = BWS_OTA_BLAD_BRAK;
    if (!akt_otworz_pakiet(*p, AKT_SCIEZKA_POBIERANIE_TMP, &wykaz)) {
        const auto powod = [] { return g_akt_blad_odczytu ? BWS_OTA_BLAD_ODCZYTU : BWS_OTA_BLAD_SHA256; };
        if (rozmiar_pliku(zrodlo) != wykaz.rozmiar) {
            wynik = powod();
        } else if (!akt_otworz_pakiet(*p, zrodlo, &wykaz)) {
            wynik = powod();
        } else {
            WpisPakietu calosc{nullptr, nullptr, wykaz.sumasha256, 0, wykaz.rozmiar};
            if (!akt_wypakuj(*p, calosc, AKT_SCIEZKA_POBIERANIE_TMP)) wynik = BWS_OTA_BLAD_INSTALACJI;
        }
    }
    kfree(p);
    if (wynik == BWS_OTA_BLAD_BRAK) {
        for (int i = 0; i < 32; ++i) s_sprawdzony_pakiet[i] = wykaz.sumasha256[i];
        s_pakiet_sprawdzony = true;
    }
    return wynik;
}
/* Zajetosc sterty jadra w logu: brak pamieci bez tych liczb nie daje sie wyjasnic po fakcie. */
static void akt_log_sterta(const char* etap) {
    char b[192]{};
    size_t n = 0;
    auto tekst = [&](const char* s) { while (*s && n + 1 < sizeof(b)) b[n++] = *s++; };
    auto liczba = [&](uint64_t v) {
        char c[20];
        int k = 0;
        do { c[k++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (k && n + 1 < sizeof(b)) b[n++] = c[--k];
    };
    tekst("[AKTUALIZACJA] Sterta jadra (");
    tekst(etap);
    tekst("): zajete ");
    liczba(heap_zajete_bajty());
    tekst(" B, najwiekszy wolny blok ");
    liczba(heap_najwiekszy_wolny());
    tekst(" B.");
    akt_log(b);
}
/* Kazda odmowa zostaje w stanie (aplikacja pokazuje stan, a nie kod zwrocony przez polecenie) i w logu szeregowym. Postep
 * wraca do zera: nieudana operacja nie jest ukonczona w zadnej czesci. */
static BwsOtaBlad ota_blad(BwsOtaBlad kod, const char* komunikat) {
    static const char* const opisy[] = {"brak", "brak uprawnien", "zly argument", "brak pliku wykazu", "wykaz nieczytelny", "zly podpis wykazu",
        "niedozwolona wersja", "siec", "brak pliku pakietu", "pakiet niezgodny z wykazem", "zapis lub instalacja", "uklad dysku",
        "stan rozruchu", "blad odczytu systemu plikow", "brak pamieci jadra", "brak katalogu lub sciezka nie jest plikiem"};
    char b[128]{};
    size_t n = 0;
    auto tekst = [&](const char* s) { while (*s && n + 1 < sizeof(b)) b[n++] = *s++; };
    tekst("[AKTUALIZACJA] Odmowa, kod ");
    if (kod >= 10) b[n++] = (char)('0' + kod / 10);
    b[n++] = (char)('0' + kod % 10);
    tekst(": ");
    tekst(kod < sizeof(opisy) / sizeof(opisy[0]) ? opisy[kod] : "nieznany");
    tekst(".");
    akt_log(b);
    g_ota_stan.stan = BWS_OTA_STAN_BLAD;
    g_ota_stan.kod_bledu = kod;
    g_ota_stan.postep_procent = 0;
    akt_kopiuj_tekst(g_ota_stan.komunikat, komunikat, sizeof(g_ota_stan.komunikat));
    return kod;
}
/* rozmiar_pliku() daje 0 dla braku pliku, katalogu i pliku pustego. Tu te przypadki sa rozdzielone. */
static BwsOtaBlad akt_szukaj_pliku(const char* sciezka, BwsOtaBlad brak, uint64_t* rozmiar) {
    psf_metadane m{};
    *rozmiar = 0;
    if (!psf_czy_gotowy()) return BWS_OTA_BLAD_ODCZYTU;
    if (pobierz_metadane_tworu(sciezka, &m)) {
        *rozmiar = m.rozmiar;
        return m.typ == TYP_PLIK ? BWS_OTA_BLAD_BRAK : BWS_OTA_BLAD_SCIEZKI;
    }
    return czy_katalog_istnieje(AKT_SCIEZKA_KATALOG) ? brak : BWS_OTA_BLAD_SCIEZKI;
}
/* Jedyna droga odczytu wykazu dla polecen BWS. Przyczyna odmowy jest zgloszona przez ota_blad(). */
__attribute__((noinline)) static BwsOtaBlad ota_wczytaj_wykaz(akt_wykaz_t* w) {
    uint64_t rozmiar = 0;
    switch (akt_szukaj_pliku(AKT_SCIEZKA_WYKAZ, BWS_OTA_BLAD_BRAK_WYKAZU, &rozmiar)) {
        case BWS_OTA_BLAD_BRAK: break;
        case BWS_OTA_BLAD_BRAK_WYKAZU: return ota_blad(BWS_OTA_BLAD_BRAK_WYKAZU, "Na dysku nie ma pliku wykazu aktualizacji.");
        case BWS_OTA_BLAD_ODCZYTU: return ota_blad(BWS_OTA_BLAD_ODCZYTU, "System plików nie jest gotowy do odczytu wykazu aktualizacji.");
        default: return ota_blad(BWS_OTA_BLAD_SCIEZKI, "Brak katalogu aktualizacji albo w miejscu wykazu nie ma zwykłego pliku.");
    }
    if (rozmiar == 0 || rozmiar > 4096) return ota_blad(BWS_OTA_BLAD_FORMATU_WYKAZU, "Plik wykazu aktualizacji jest pusty albo za duży.");
    const uint32_t n = (uint32_t)rozmiar;
    char* b = static_cast<char*>(kmalloc(n + 1));
    if (!b) return ota_blad(BWS_OTA_BLAD_PAMIECI, "Brak pamięci jądra na odczyt wykazu aktualizacji. System bez zmian.");
    uint32_t got = 0;
    BwsOtaBlad kod = BWS_OTA_BLAD_ODCZYTU;
    if (czytaj_fragment_pliku(AKT_SCIEZKA_WYKAZ, 0, b, n, &got) && got == n) {
        b[n] = '\0';
        kod = akt_sprawdz_wykaz(b, n, w);
    }
    kfree(b);
    if (kod == BWS_OTA_BLAD_ODCZYTU) return ota_blad(kod, "Nie udało się odczytać pliku wykazu aktualizacji z dysku.");
    if (kod == BWS_OTA_BLAD_FORMATU_WYKAZU) return ota_blad(kod, "Plik wykazu aktualizacji jest uszkodzony albo ma nieznany format.");
    if (kod == BWS_OTA_BLAD_PODPISU) return ota_blad(kod, "Podpis cyfrowy wykazu aktualizacji jest niepoprawny.");
    return BWS_OTA_BLAD_BRAK;
}
/* Po bledzie nosnika PSF przestaje zapisywac na dysk do ponownego uruchomienia (kopia robocza zyje tylko w RAM).
 * Pobieranie i instalacja nie maja wtedy sensu, a "blad zapisu" ukrywalby prawdziwa przyczyne. */
static BwsOtaBlad ota_zapis_mozliwy() {
    if (psf_zapis_trwaly_aktywny()) return BWS_OTA_BLAD_BRAK;
    return ota_blad(BWS_OTA_BLAD_ODCZYTU, "Po błędzie dysku zapis jest wyłączony. Uruchom system ponownie i spróbuj jeszcze raz.");
}
/* Pakiet wskazany przez wykaz: sam plik i jego rozmiar. SHA-256 sprawdza sie dopiero przy odczycie tresci. */
static BwsOtaBlad ota_szukaj_pakietu(const char* sciezka, const akt_wykaz_t& w) {
    uint64_t rozmiar = 0;
    const BwsOtaBlad kod = akt_szukaj_pliku(sciezka, BWS_OTA_BLAD_BRAK_PAKIETU, &rozmiar);
    if (kod == BWS_OTA_BLAD_BRAK_PAKIETU) return ota_blad(kod, "Wykaz jest poprawny, ale na dysku nie ma pliku pakietu aktualizacji.");
    if (kod == BWS_OTA_BLAD_ODCZYTU) return ota_blad(kod, "System plików nie jest gotowy do odczytu pakietu aktualizacji.");
    if (kod != BWS_OTA_BLAD_BRAK) return ota_blad(kod, "Brak katalogu aktualizacji albo w miejscu pakietu nie ma zwykłego pliku.");
    if (rozmiar != w.rozmiar) return ota_blad(BWS_OTA_BLAD_SHA256, "Rozmiar pakietu aktualizacji nie zgadza się z podpisanym wykazem.");
    return BWS_OTA_BLAD_BRAK;
}
static uint32_t s_ota_lock = 0;
static uint32_t s_ota_depth = 0;
static int s_ota_owner = -1;
static const char* s_ota_site = nullptr;

GuardOTA::GuardOTA(const char* miejsce)
    : aktywny_(false), pierwotny_(false), miejsce_(miejsce) {
    int my_id = aktualny_pid;
    if (s_ota_owner == my_id && s_ota_depth > 0) {
        s_ota_depth++;
        aktywny_ = true;
        pierwotny_ = false;
        return;
    }
    // Kontrola inwersji hierarchii blokad:
    // GuardOTA (warstwa 4) nie moze byc pobierany, gdy biezacy kontekst trzyma
    // juz GuardStorageFormatter (warstwa 2). Zapobiega zakleszczeniu (deadlock).
    if (Storage::formatter_blokada_wlasciciel() == my_id &&
        Storage::formatter_blokada_glebokosc() > 0) {
        aktywny_ = false;
        pierwotny_ = false;
        return;
    }
    while (__atomic_exchange_n(&s_ota_lock, 1U, __ATOMIC_ACQUIRE) != 0U) {
#if defined(__x86_64__) || defined(_M_X64)
        asm volatile("pause");
#endif
    }
    s_ota_owner = my_id;
    s_ota_depth = 1;
    s_ota_site = miejsce_;
    aktywny_ = true;
    pierwotny_ = true;
}

GuardOTA::~GuardOTA() {
    if (!aktywny_) return;
    if (s_ota_depth > 1) {
        s_ota_depth--;
        return;
    }
    s_ota_depth = 0;
    s_ota_owner = -1;
    s_ota_site = nullptr;
    __atomic_store_n(&s_ota_lock, 0U, __ATOMIC_RELEASE);
}

uint32_t ota_blokada_glebokosc() {
    return __atomic_load_n(&s_ota_depth, __ATOMIC_ACQUIRE);
}

int ota_blokada_wlasciciel() {
    return __atomic_load_n(&s_ota_owner, __ATOMIC_ACQUIRE);
}

const char* ota_blokada_miejsce() {
    return __atomic_load_n(&s_ota_site, __ATOMIC_ACQUIRE);
}

BwsOtaDostepnosc aktualizacja_okresl_dostepnosc(void) {
    GuardOTA guard(__func__);
    akt_trace_log("[OTA TRACE] Determining OTA availability");
    if (!instalator_system_zainstalowany() || instalator_tryb()) {
        return OTA_UNAVAILABLE_LIVE_ENVIRONMENT;
    }

    Storage::Device* dev = blokowy_dysk_systemowy();
    if (!dev) {
        return OTA_BACKEND_ERROR;
    }
    akt_trace_log("[OTA TRACE] Storage device resolved: SATA AHCI");

    akt_trace_log("[OTA TRACE] Reading bootstate / GPT");
    static Storage::Table s_aktualizacja_gpt_table;
    Storage::Table* table = &s_aktualizacja_gpt_table;
    *table = {};
    if (!Storage::gpt_read(dev, table)) {
        return OTA_UNAVAILABLE_LEGACY_LAYOUT;
    }

    bool esp_znalezione = false;
    bool bsp_znalezione = false;
    for (uint32_t i = 0; i < table->count; ++i) {
        const auto& e = table->entries[i];
        if (e.count == 0) continue;
        if (Storage::equal(e.type, Storage::EspType, 16)) esp_znalezione = true;
        if (Storage::equal(e.type, Storage::BspType, 16)) bsp_znalezione = true;
    }

    if (!esp_znalezione || !bsp_znalezione) {
        return OTA_UNAVAILABLE_LEGACY_LAYOUT;
    }

    if (!Storage::rozruch_weryfikuj_uklad_dysku(dev)) {
        return OTA_INVALID_DISK_LAYOUT;
    }

    return OTA_AVAILABLE;
}

uint64_t aktualizacja_bws_status(const proces_t* proces, uint64_t uzytkownik_bufor) {
    akt_trace_log("[OTA TRACE] Kernel entered BWS 84 handler");
    if (!proces || !aktualizacja_czy_moze_sprawdzac(proces)) {
        return 0;
    }
    if (uzytkownik_bufor == 0 ||
        !czy_bezpieczny_zakres_uzytkownika_do_zapisu(
            reinterpret_cast<void*>(uzytkownik_bufor), sizeof(BwsOtaStatus))) {
        return 0;
    }

    GuardOTA guard(__func__);
    BwsOtaStatus out{};
    out.wersja_abi = BWS_OTA_ABI_WERSJA;
    out.aktywny_slot = aktualizacja_aktywny_slot();
    out.nieaktywny_slot = aktualizacja_nieaktywny_slot();
    out.slot_oczekujacy = BURSZTYN_SLOT_NIEZNANY;
    out.stan_oczekujacego = BURSZTYN_STAN_NIEAKTYWNY;

    /* Biezaca wersja jadra / systemu */
    akt_wersja_t cur_ver{};
    if (aktualizacja_biezaca_wersja(&cur_ver)) {
        akt_wersja_na_tekst(&cur_ver, out.biezaca_wersja, sizeof(out.biezaca_wersja));
    } else {
        akt_kopiuj_tekst(out.biezaca_wersja, BURSZTYN_WERSJA_TEKST, sizeof(out.biezaca_wersja));
    }

    BwsOtaDostepnosc dost = aktualizacja_okresl_dostepnosc();
    out.dostepnosc = dost;

    if (dost == OTA_UNAVAILABLE_LIVE_ENVIRONMENT) {
        out.stan = BWS_OTA_STAN_BEZCZYNNA;
        out.kod_bledu = BWS_OTA_BLAD_BRAK;
        akt_kopiuj_tekst(out.komunikat,
            "Aktualizacje systemu są niedostępne w środowisku instalacyjnym. "
            "Zainstaluj Bursztyn OS na dysku, aby korzystać z aktualizacji.",
            sizeof(out.komunikat));
    } else if (dost == OTA_UNAVAILABLE_LEGACY_LAYOUT) {
        out.stan = BWS_OTA_STAN_BEZCZYNNA;
        out.kod_bledu = BWS_OTA_BLAD_BRAK;
        akt_kopiuj_tekst(out.komunikat,
            "Ta instalacja Bursztyn OS nie obsługuje bezpiecznych aktualizacji A/B.",
            sizeof(out.komunikat));
    } else if (dost == OTA_INVALID_DISK_LAYOUT) {
        out.stan = BWS_OTA_STAN_BLAD;
        out.kod_bledu = BWS_OTA_BLAD_UKLADU_DYSKU;
        akt_kopiuj_tekst(out.komunikat,
            "Układ dysku jest niezgodny z wymaganiami bezpiecznych aktualizacji A/B.",
            sizeof(out.komunikat));
    } else if (dost == OTA_BACKEND_ERROR) {
        out.stan = BWS_OTA_STAN_BLAD;
        out.kod_bledu = BWS_OTA_BLAD_STANU_ROZRUCHU;
        akt_kopiuj_tekst(out.komunikat,
            "Wewnętrzny błąd podsystemu aktualizacji (backend error).",
            sizeof(out.komunikat));
    } else {
        /* dost == OTA_AVAILABLE: normalny odczyt */
        /* Stan rozruchu ze stabilnych sektorow lub kopii zapasowych */
        akt_trace_log("[OTA TRACE] Reading bootstate / GPT");
        bursztyn_rozruch_stan rstan{};
        bool rstan_ok = false;
        Storage::Device* dev = blokowy_dysk_systemowy();
        if (dev && Storage::rozruch_weryfikuj_uklad_dysku(dev)) {
            rstan_ok = Storage::rozruch_odczytaj_sektory(dev, &rstan);
        }
        akt_trace_log("[OTA TRACE] Reading grubenv");
        Storage::Partition esp_part{};
        char g_potw[4]{'A', 0};
        char g_oczek[16]{'B', 'R', 'A', 'K', 0};
        uint32_t g_proby = 0;
        if (blokowy_esp_systemowy(&esp_part)) {
            Storage::esp_odczytaj_grubenv(esp_part, g_potw, g_oczek, &g_proby);
        }
        if (!rstan_ok) {
            bursztyn_rozruch_stan k0{}, k1{};
            uint32_t g0 = 0, g1 = 0;
            bool r0 = czytaj_fragment_pliku("/aktualizacje/stan_rozruchu.k0", 0, (char*)&k0, sizeof(k0), &g0) && g0 == sizeof(k0);
            bool r1 = czytaj_fragment_pliku("/aktualizacje/stan_rozruchu.k1", 0, (char*)&k1, sizeof(k1), &g1) && g1 == sizeof(k1);
            if (r0 || r1) {
                rstan_ok = rozruch_wybierz_poprawna_kopie(r0 ? &k0 : nullptr, r1 ? &k1 : nullptr, &rstan);
            }
        }
        if (rstan_ok) {
            out.slot_oczekujacy = rstan.slot_oczekujacy;
            out.stan_oczekujacego = rstan.stan_oczekujacego;
            out.slot_potwierdzony = rstan.slot_potwierdzony == BURSZTYN_SLOT_A ? 1 : rstan.slot_potwierdzony == BURSZTYN_SLOT_B ? 2 : 0;
            if (rstan.stan_oczekujacego == BURSZTYN_STAN_NIEUDANY) {
                out.rollback_wykryty = 1;
            }
            if (rstan.slot_oczekujacy == out.nieaktywny_slot &&
                rstan.stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY) {
                out.restart_wymagany = 1;
            }
        }

        /* Wykaz aktualizacji na dysku */
        uint32_t wsize = rozmiar_pliku(AKT_SCIEZKA_WYKAZ);
        akt_wykaz_t wstruktura{};
        bool wykaz_odczytany = false;
        if (wsize > 0 && wsize <= 4096) {
            char* wbuf = static_cast<char*>(kmalloc(wsize + 1));
            if (wbuf) {
                uint32_t wgot = 0;
                if (czytaj_fragment_pliku(AKT_SCIEZKA_WYKAZ, 0, wbuf, wsize, &wgot) && wgot == wsize) {
                    wbuf[wsize] = '\0';
                    if (aktualizacja_weryfikuj_wykaz(wbuf, wsize, &wstruktura)) {
                        wykaz_odczytany = true;
                        out.podpis_ok = 1;
                        akt_wersja_na_tekst(&wstruktura.wersjasystemu, out.dostepna_wersja, sizeof(out.dostepna_wersja));
                        akt_kopiuj_tekst(out.kanal, akt_nazwa_kanalu(wstruktura.kanal), sizeof(out.kanal));
                        akt_kopiuj_tekst(out.plik_pakietu, wstruktura.plik, sizeof(out.plik_pakietu));
                        out.rozmiar_pakietu = wstruktura.rozmiar;

                        char sciezka_pak[128] = {0};
                        akt_zlacz_sciezke(AKT_SCIEZKA_KATALOG, wstruktura.plik, sciezka_pak, sizeof(sciezka_pak));
                        uint32_t psize = rozmiar_pliku(AKT_SCIEZKA_POBIERANIE_TMP);
                        if (psize == 0) psize = rozmiar_pliku(sciezka_pak);
                        if (psize > 0) {
                            out.pobrano_bajtow = psize;
                            if (psize == wstruktura.rozmiar && s_pakiet_sprawdzony && akt_rowne_skroty(s_sprawdzony_pakiet, wstruktura.sumasha256)) {
                                out.sha256_ok = 1;
                            }
                        }
                    }
                }
                kfree(wbuf);
            }
        }

        /* Konsolidacja biezacego stanu aplikacji z danymi w pamieci */
        if (out.restart_wymagany || g_ota_stan.stan == BWS_OTA_STAN_WYMAGA_RESTARTU) {
            out.stan = BWS_OTA_STAN_WYMAGA_RESTARTU;
            out.restart_wymagany = 1;
            out.postep_procent = 100;
            akt_kopiuj_tekst(out.komunikat, "Aktualizacja zainstalowana. Wymagane ponowne uruchomienie systemu.", sizeof(out.komunikat));
        } else if (out.rollback_wykryty && g_ota_stan.stan == BWS_OTA_STAN_BEZCZYNNA) {
            out.stan = BWS_OTA_STAN_ROLLBACK_WYKRYTY;
            akt_kopiuj_tekst(out.komunikat, "Poprzedni rozruch nie powiódł się. Nastąpił automatyczny powrót do bezpiecznego slotu.", sizeof(out.komunikat));
        } else if (g_ota_stan.stan != BWS_OTA_STAN_BEZCZYNNA) {
            out.stan = g_ota_stan.stan;
            out.kod_bledu = g_ota_stan.kod_bledu;
            out.postep_procent = g_ota_stan.postep_procent;
            akt_kopiuj_tekst(out.komunikat, g_ota_stan.komunikat, sizeof(out.komunikat));
        } else if (wykaz_odczytany) {
            int comp = akt_porownaj_wersje(&wstruktura.wersjasystemu, &cur_ver);
            if (comp > 0) {
                if (out.sha256_ok) {
                    out.stan = BWS_OTA_STAN_POBRANA;
                    out.postep_procent = 100;
                    akt_kopiuj_tekst(out.komunikat, "Pakiet aktualizacji jest pobrany i gotowy do instalacji.", sizeof(out.komunikat));
                } else {
                    out.stan = BWS_OTA_STAN_DOSTEPNA;
                    akt_kopiuj_tekst(out.komunikat, "Dostępna nowa wersja systemu Bursztyn OS.", sizeof(out.komunikat));
                }
            } else {
                out.stan = BWS_OTA_STAN_BEZCZYNNA;
                akt_kopiuj_tekst(out.komunikat, "System jest w pełni zaktualizowany.", sizeof(out.komunikat));
            }
        } else {
            out.stan = BWS_OTA_STAN_BEZCZYNNA;
            akt_kopiuj_tekst(out.komunikat, "System gotowy do sprawdzenia aktualizacji.", sizeof(out.komunikat));
        }
    }

    akt_trace_log("[OTA TRACE] Copying status to user space");
    if (!skopiuj_do_przestrzeni_uzytkownika(reinterpret_cast<void*>(uzytkownik_bufor), &out, sizeof(out))) {
        return 0;
    }
    akt_trace_log("[OTA TRACE] BWS 84 completed successfully");
    return 1;
}

uint64_t aktualizacja_bws_polecenie(const proces_t* proces, uint32_t cmd, uint64_t uzytkownik_arg) {
    if (!proces) {
        return BWS_OTA_BLAD_BRAK_UPRAWNIEN;
    }

    GuardOTA guard(__func__);
    BwsOtaDostepnosc dost = aktualizacja_okresl_dostepnosc();
    if (dost != OTA_AVAILABLE) {
        if (cmd == BWS_OTA_CMD_SPRAWDZ || cmd == BWS_OTA_CMD_POBIERZ || cmd == BWS_OTA_CMD_INSTALUJ) {
            if (dost == OTA_INVALID_DISK_LAYOUT) {
                return BWS_OTA_BLAD_UKLADU_DYSKU;
            }
            return BWS_OTA_BLAD_BRAK_UPRAWNIEN;
        }
    }

    switch (cmd) {
        case BWS_OTA_CMD_SPRAWDZ: {
            if (!aktualizacja_czy_moze_sprawdzac(proces)) {
                return BWS_OTA_BLAD_BRAK_UPRAWNIEN;
            }

            if (uzytkownik_arg != 0) {
                char domena[128] = {0};
                if (skopiuj_string_z_uzytkownika(domena, reinterpret_cast<const char*>(uzytkownik_arg), sizeof(domena))) {
                    if (domena[0] != '\0') {
                        if (aktualizacja_pobierz_do_tmp(domena, "/aktualizacje/wykazaktualizacji.wykaz", true, 4096)) {
                            uint32_t tlen = rozmiar_pliku(AKT_SCIEZKA_POBIERANIE_TMP);
                            if (tlen > 0 && tlen <= 4096) {
                                char* tbuf = static_cast<char*>(kmalloc(tlen));
                                uint32_t rgot = 0;
                                if (tbuf && czytaj_fragment_pliku(AKT_SCIEZKA_POBIERANIE_TMP, 0, tbuf, tlen, &rgot) && rgot == tlen) {
                                    (void)akt_napisz_tekst(AKT_SCIEZKA_WYKAZ, tbuf, tlen);
                                }
                                if (tbuf) kfree(tbuf);
                            }
                        }
                    }
                }
            }

            akt_wykaz_t wstruktura{};
            if (const BwsOtaBlad blad = ota_wczytaj_wykaz(&wstruktura); blad != BWS_OTA_BLAD_BRAK) return blad;

            akt_wersja_t cur_ver{};
            (void)aktualizacja_biezaca_wersja(&cur_ver);

            int comp = akt_porownaj_wersje(&wstruktura.wersjasystemu, &cur_ver);
            if (comp > 0 && !akt_czy_dozwolona_aktualizacja(&cur_ver, &wstruktura.wersjasystemu, &wstruktura.minimalnawersja))
                return ota_blad(BWS_OTA_BLAD_WERSJI, "Zainstalowany system jest za stary na bezpośrednią aktualizację do tej wersji.");
            g_ota_stan.postep_procent = 0;
            if (comp > 0) {
                akt_log("[AKTUALIZACJA] Sprawdzanie: podpisany wykaz poprawny, dostepna nowsza wersja.");
                g_ota_stan.stan = BWS_OTA_STAN_DOSTEPNA;
                g_ota_stan.kod_bledu = BWS_OTA_BLAD_BRAK;
                g_ota_stan.podpis_ok = 1;
                akt_wersja_na_tekst(&wstruktura.wersjasystemu, g_ota_stan.dostepna_wersja, sizeof(g_ota_stan.dostepna_wersja));
                akt_kopiuj_tekst(g_ota_stan.kanal, akt_nazwa_kanalu(wstruktura.kanal), sizeof(g_ota_stan.kanal));
                akt_kopiuj_tekst(g_ota_stan.plik_pakietu, wstruktura.plik, sizeof(g_ota_stan.plik_pakietu));
                g_ota_stan.rozmiar_pakietu = wstruktura.rozmiar;
                akt_kopiuj_tekst(g_ota_stan.komunikat, "Dostępna nowa wersja systemu Bursztyn OS.", sizeof(g_ota_stan.komunikat));
            } else {
                akt_log("[AKTUALIZACJA] Sprawdzanie: podpisany wykaz poprawny, brak nowszej wersji.");
                g_ota_stan.stan = BWS_OTA_STAN_BEZCZYNNA;
                g_ota_stan.kod_bledu = BWS_OTA_BLAD_BRAK;
                akt_kopiuj_tekst(g_ota_stan.komunikat, "System jest w pełni zaktualizowany.", sizeof(g_ota_stan.komunikat));
            }
            return BWS_OTA_BLAD_BRAK;
        }

        case BWS_OTA_CMD_POBIERZ: {
            if (!aktualizacja_czy_moze_pobierac(proces)) {
                return BWS_OTA_BLAD_BRAK_UPRAWNIEN;
            }

            akt_wykaz_t wstruktura{};
            if (const BwsOtaBlad blad = ota_wczytaj_wykaz(&wstruktura); blad != BWS_OTA_BLAD_BRAK) return blad;
            if (const BwsOtaBlad blad = ota_zapis_mozliwy(); blad != BWS_OTA_BLAD_BRAK) return blad;

            char sciezka_pak[128] = {0};
            akt_zlacz_sciezke(AKT_SCIEZKA_KATALOG, wstruktura.plik, sciezka_pak, sizeof(sciezka_pak));

            /* Pelna kopia moze juz czekac w pobieranie.tmp, wtedy zrodlo nie jest potrzebne. */
            if (rozmiar_pliku(AKT_SCIEZKA_POBIERANIE_TMP) != wstruktura.rozmiar)
                if (const BwsOtaBlad blad = ota_szukaj_pakietu(sciezka_pak, wstruktura); blad != BWS_OTA_BLAD_BRAK) return blad;

            akt_log_sterta("pobieranie");
            if (const BwsOtaBlad blad = akt_przygotuj_pobrany(sciezka_pak, wstruktura); blad != BWS_OTA_BLAD_BRAK) {
                return ota_blad(blad, blad == BWS_OTA_BLAD_SHA256 ? "Pakiet aktualizacji nie zgadza się z podpisanym wykazem (SHA-256)."
                                      : blad == BWS_OTA_BLAD_PAMIECI ? "Brak pamięci jądra na sprawdzenie pakietu aktualizacji."
                                      : blad == BWS_OTA_BLAD_ODCZYTU ? "Nie udało się odczytać pakietu aktualizacji z dysku."
                                      : "Nie udało się zapisać pakietu aktualizacji na dysku.");
            }

            akt_log("[AKTUALIZACJA] Pakiet zgodny z podpisanym wykazem, gotowy do instalacji.");
            g_ota_stan.stan = BWS_OTA_STAN_POBRANA;
            g_ota_stan.postep_procent = 100;
            g_ota_stan.pobrano_bajtow = wstruktura.rozmiar;
            g_ota_stan.rozmiar_pakietu = wstruktura.rozmiar;
            g_ota_stan.kod_bledu = BWS_OTA_BLAD_BRAK;
            akt_kopiuj_tekst(g_ota_stan.komunikat, "Pakiet aktualizacji został pobrany i przygotowany.", sizeof(g_ota_stan.komunikat));
            return BWS_OTA_BLAD_BRAK;
        }

        case BWS_OTA_CMD_INSTALUJ: {
            if (!aktualizacja_czy_moze_instalowac(proces)) {
                return BWS_OTA_BLAD_BRAK_UPRAWNIEN;
            }

            akt_wykaz_t wstruktura{};
            if (const BwsOtaBlad blad = ota_wczytaj_wykaz(&wstruktura); blad != BWS_OTA_BLAD_BRAK) return blad;
            if (const BwsOtaBlad blad = ota_zapis_mozliwy(); blad != BWS_OTA_BLAD_BRAK) return blad;

            char sciezka_pak[128] = {0};
            akt_zlacz_sciezke(AKT_SCIEZKA_KATALOG, wstruktura.plik, sciezka_pak, sizeof(sciezka_pak));
            const char* uzywana_sciezka = AKT_SCIEZKA_POBIERANIE_TMP;
            if (rozmiar_pliku(uzywana_sciezka) != wstruktura.rozmiar) {
                uzywana_sciezka = sciezka_pak;
                if (const BwsOtaBlad blad = ota_szukaj_pakietu(sciezka_pak, wstruktura); blad != BWS_OTA_BLAD_BRAK) return blad;
            }
            if (wstruktura.rozmiar > 16 * 1024 * 1024) return ota_blad(BWS_OTA_BLAD_BRAK_PAKIETU, "Pakiet aktualizacji przekracza 16 MiB.");

            akt_log_sterta("instalacja");
            const bool zainstalowano = aktualizacja_zainstaluj_plik(uzywana_sciezka, &wstruktura);

            if (!zainstalowano) {
                if (g_akt_zly_pakiet) s_pakiet_sprawdzony = false;
                return ota_blad(g_akt_kod,
                                g_akt_powod ? g_akt_powod : "Błąd zapisu plików do slotu docelowego lub błąd stanu rozruchu.");
            }

            g_ota_stan.stan = BWS_OTA_STAN_WYMAGA_RESTARTU;
            g_ota_stan.restart_wymagany = 1;
            g_ota_stan.postep_procent = 100;
            g_ota_stan.kod_bledu = BWS_OTA_BLAD_BRAK;
            akt_kopiuj_tekst(g_ota_stan.komunikat, "Aktualizacja zainstalowana pomyślnie. Wymagane ponowne uruchomienie.", sizeof(g_ota_stan.komunikat));
            return BWS_OTA_BLAD_BRAK;
        }

        case BWS_OTA_CMD_REBOOT: {
            if (!ota_operacja_systemowa_dozwolona(*proces)) {
                return BWS_OTA_BLAD_BRAK_UPRAWNIEN;
            }
            ota_wykonaj_restart();
            return BWS_OTA_BLAD_BRAK;
        }

        case BWS_OTA_CMD_POTWIERDZ_ROZRUCH: {
            if (!aktualizacja_czy_moze_instalowac(proces)) {
                return BWS_OTA_BLAD_BRAK_UPRAWNIEN;
            }
            if (!aktualizacja_potwierdz_rozruch()) return BWS_OTA_BLAD_STANU_ROZRUCHU;
            g_ota_stan = BwsOtaStatus{};
            g_ota_stan.stan = BWS_OTA_STAN_BEZCZYNNA;
            akt_kopiuj_tekst(g_ota_stan.komunikat, "Rozruch nowego slotu został pomyślnie potwierdzony.", sizeof(g_ota_stan.komunikat));
            return BWS_OTA_BLAD_BRAK;
        }

        case BWS_OTA_CMD_RESETUJ_STAN: {
            g_ota_stan = BwsOtaStatus{};
            return BWS_OTA_BLAD_BRAK;
        }

        default:
            return BWS_OTA_BLAD_ARGUMENT;
    }
}
