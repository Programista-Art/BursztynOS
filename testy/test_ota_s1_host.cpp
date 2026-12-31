/*
 * Bursztyn OS - OTA-S1 host security verification (GCC 13 ASan/UBSan/LSan).
 * Compiles and links against the REAL jadro/aktualizacja/aktualizacja.cpp
 * and vendored Mbed TLS 2.28.8 with controlled in-memory PSF/ESP/boot-state fixtures.
 */
#include "aktualizacja.h"
#include "aktualizacja_format.h"
#include "aktualizacja_rozruch.h"
#include "storage_format.h"
#include "blokowy.h"
#include "psf.h"
#include "heap.h"
#include "siec.h"
#include "acpi.h"
#include "instalator.h"
#include "scheduler.h"
#include "mbedtls/sha256.h"
#include "mbedtls/md.h"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

/* ---- Global controlled fixture state ---- */
namespace {
struct Fixture {
    std::map<std::string, std::vector<uint8_t>> files;
    std::vector<uint8_t> esp_kernel_a;
    std::vector<uint8_t> esp_kernel_b;
    std::vector<uint8_t> esp_nowe;
    bursztyn_rozruch_stan boot_state{};
    bool boot_state_written = false;
    std::vector<std::string> logs;

    /* Fault injection knobs */
    size_t kmalloc_calls = 0;
    size_t kmalloc_live = 0;
    size_t kmalloc_fail_at = 0;

    /* The package file lives on the disk and may change between reads: before read N flip one byte of it for good. */
    size_t src_reads = 0, src_change_at = 0, src_change_off = 0;
    bool src_restore = false;   /* ...and put it back right after that read (transient change). */

    bool esp_natywny = true;    /* false: disk of the retired boot loader */
    bool esp_ab = true;         /* false: older native disk without A/B kernel areas */
    bool bsp_wskazana = true;   /* false: started without the disk identity passed by BPR */
    bool esp_read_fail = false;
    bool esp_read_partial = false;
    bool esp_read_corrupt_byte = false;

    size_t sha_starts_calls = 0, sha_starts_fail_at = 0;
    size_t sha_update_calls = 0, sha_update_fail_at = 0;
    size_t sha_finish_calls = 0, sha_finish_fail_at = 0;

    void reset_faults() {
        kmalloc_calls = 0;
        kmalloc_fail_at = 0;
        src_reads = src_change_at = src_change_off = 0;
        src_restore = false;
        esp_natywny = esp_ab = bsp_wskazana = true;
        esp_read_fail = false;
        esp_read_partial = false;
        esp_read_corrupt_byte = false;
        sha_starts_calls = sha_starts_fail_at = 0;
        sha_update_calls = sha_update_fail_at = 0;
        sha_finish_calls = sha_finish_fail_at = 0;
    }

    void reset_all() {
        assert(kmalloc_live == 0);
        files.clear();
        esp_kernel_a.assign(2048, 0xA5);
        esp_kernel_b.assign(2048, 0x5A);
        files["/sloty/a/system/konfig/stary.cfg"] = {'a'};
        files["/sloty/b/system/konfig/zbedny.cfg"] = {'b'};
        reset_faults();
        rozruch_stan_poczatkowy(&boot_state, 1, 0, 0);
        assert(aktualizacja_sha256(esp_kernel_a.data(), esp_kernel_a.size(), boot_state.sha256_jadro_a));
        rozruch_podpisz_rekord(&boot_state);
        boot_state_written = false;
        logs.clear();
        reset_faults();
    }
} g_fx;

const char* const PAKIET = "/aktualizacje/pobieranie.tmp";
struct alignas(16) AllocHdr { size_t sz; uint64_t magic; };
Storage::Device g_dev{};
} // namespace

/* ---- Required kernel symbol stubs (controlled fixtures) ---- */
int aktualny_pid = 1;
void wypisz_log(const char* msg) { if (msg) g_fx.logs.emplace_back(msg); }
bool acpi_wykonaj_restart() { return false; }
bool instalator_tryb() { return false; }
bool instalator_system_zainstalowany() { return true; }
bool skopiuj_string_z_uzytkownika(char*, const char*, size_t) { return false; }
bool skopiuj_do_przestrzeni_uzytkownika(void*, const void*, size_t) { return false; }
bool czy_bezpieczny_zakres_uzytkownika_do_zapisu(void*, size_t) { return false; }

uint64_t heap_zajete_bajty() { return g_fx.kmalloc_live; }
uint64_t heap_najwiekszy_wolny() { return 0; }
void* kmalloc(size_t n) {
    ++g_fx.kmalloc_calls;
    if (g_fx.kmalloc_fail_at && g_fx.kmalloc_calls == g_fx.kmalloc_fail_at) return nullptr;
    auto* h = static_cast<AllocHdr*>(std::malloc(sizeof(AllocHdr) + (n ? n : 1)));
    if (!h) return nullptr;
    h->sz = n;
    h->magic = 0x07A5107A51ULL;
    g_fx.kmalloc_live += n;
    /* Fill with non-zero poison to expose any uninitialized read! */
    std::memset(h + 1, 0xCC, n ? n : 1);
    return h + 1;
}

void kfree(void* p) {
    if (!p) return;
    auto* h = static_cast<AllocHdr*>(p) - 1;
    assert(h->magic == 0x07A5107A51ULL);
    g_fx.kmalloc_live -= h->sz;
    h->magic = 0;
    std::free(h);
}

extern "C" {
bool czy_katalog_istnieje(const char* sc) { return sc && std::strcmp(sc, "/sloty") == 0; }
bool zapewnij_katalog(const char*) { return true; }
uint8_t psf_pobierz_aktywny_slot(void) { return 0; } /* Slot A active */
void psf_ustaw_aktywny_slot(uint8_t) {}
bool psf_flush_cache() { return true; }
bool utworz_plik(const char* sc) { if (!sc) return false; g_fx.files[sc] = {}; return true; }
bool usun_twor(const char* sc) { if (!sc) return false; g_fx.files.erase(sc); return true; }
uint32_t rozmiar_pliku(const char* sc) {
    if (!sc) return 0;
    auto it = g_fx.files.find(sc);
    return it == g_fx.files.end() ? 0 : static_cast<uint32_t>(it->second.size());
}
bool zapisz_do_pliku(const char* sc, const char* dane, uint32_t len) {
    if (!sc || (!dane && len)) return false;
    g_fx.files[sc].assign(reinterpret_cast<const uint8_t*>(dane),
                          reinterpret_cast<const uint8_t*>(dane) + len);
    return true;
}
bool zapisz_fragment_pliku(const char* sc, uint64_t off, const char* dane, uint32_t len) {
    if (!sc || (!dane && len)) return false;
    auto& v = g_fx.files[sc];
    if (off + len > v.size()) v.resize(off + len, 0);
    if (len) std::memcpy(v.data() + off, dane, len);
    return true;
}
bool czytaj_fragment_pliku(const char* sc, uint64_t off, char* buf, uint32_t len, uint32_t* out) {
    if (out) *out = 0;
    if (!sc || !buf) return false;
    auto it = g_fx.files.find(sc);
    if (it == g_fx.files.end() || off > it->second.size()) return false;
    const bool zmiana = std::strcmp(sc, PAKIET) == 0 && ++g_fx.src_reads == g_fx.src_change_at;
    if (zmiana) it->second[g_fx.src_change_off] ^= 0x20;
    size_t avail = it->second.size() - static_cast<size_t>(off);
    uint32_t n = avail < len ? static_cast<uint32_t>(avail) : len;
    if (n) std::memcpy(buf, it->second.data() + off, n);
    if (zmiana && g_fx.src_restore) it->second[g_fx.src_change_off] ^= 0x20;
    if (out) *out = n;
    return true;
}
bool kernel_siec_dns(const char*, uint8_t*) { return false; }
bool kernel_siec_pobierz_http(uint8_t*, const char*, const char*, char*, uint32_t, const char*) { return false; }
bool kernel_siec_pobierz_https(uint8_t*, const char*, const char*, char*, uint32_t, const char*) { return false; }
void bursztyn_crypto_yield_point(void) {}
} // extern "C"
uint32_t tcp_zapisano_bajtow = 0;

/* Controlled files and ESP. The same path on the real PSF/ESP code, with power loss, runs in testy/test_bpr_ab_host.cpp. */
static const uint8_t g_bsp_guid[16] = {1};
const uint8_t* instalator_bsp_wymagany() { return g_fx.bsp_wskazana ? g_bsp_guid : nullptr; }
const Storage::Device* psf_urzadzenie_trwale() { return &g_dev; }
bool blokowy_znajdz_bsp_guid(const uint8_t*, Storage::Partition* out, uint32_t* n) { *out = {}; out->device = &g_dev; *n = 1; return true; }
extern "C" bool wylistuj_katalog(const char* sc, char* buf, uint32_t max) {
    const std::string p = std::string(sc) + "/";
    std::map<std::string, bool> dzieci;                                      /* name -> directory */
    for (const auto& f : g_fx.files)
        if (f.first.compare(0, p.size(), p) == 0) {
            const size_t k = f.first.find('/', p.size());
            dzieci[f.first.substr(p.size(), k == std::string::npos ? k : k - p.size())] |= k != std::string::npos;
        }
    std::string out;
    for (const auto& d : dzieci) out += (d.second ? "[KAT]  " : "[PLIK] ") + d.first + "\n";
    if (out.size() >= max) return false;
    std::memcpy(buf, out.c_str(), out.size() + 1);
    return true;
}
extern "C" bool pobierz_metadane_tworu(const char* sc, psf_metadane* m) {
    auto it = g_fx.files.find(sc);
    if (it == g_fx.files.end()) return false;
    *m = {};
    m->typ = TYP_PLIK;
    m->rozmiar = it->second.size();
    return true;
}
extern "C" bool psf_czy_gotowy() { return true; }
extern "C" bool psf_zapis_trwaly_aktywny() { return true; }
extern "C" bool psf_statystyki(PsfStatystyki* s) { *s = {}; s->wolne_bajty = 1ULL << 30; s->wolne_wezly = 10000; return true; }
extern "C" bool psf_porzuc_czyste_bloki_cache() { return true; }
[[noreturn]] void akt_test_restart() { std::abort(); }

bool blokowy_esp_systemowy(Storage::Partition* out) {
    if (!out) return false;
    *out = {};
    out->device = &g_dev;
    return true;
}
Storage::Device* blokowy_dysk_systemowy() { return &g_dev; }

namespace Storage {
const uint8_t EspType[16] = {};
const uint8_t BspType[16] = {};
bool equal(const void* a, const void* b, size_t n) { return std::memcmp(a, b, n) == 0; }
bool gpt_read(Device*, Table* t) { t->count = 2; t->entries[0].count = t->entries[1].count = 1; return true; }
uint32_t formatter_blokada_glebokosc() { return 0; }
int formatter_blokada_wlasciciel() { return -1; }
bool rozruch_weryfikuj_uklad_dysku(Device*) { return true; }
bool rozruch_odczytaj_sektory(Device*, bursztyn_rozruch_stan* s) {
    if (!s) return false;
    *s = g_fx.boot_state;
    return true;
}
bool rozruch_zapisz_sektory(Device*, const bursztyn_rozruch_stan* s) {
    if (!s) return false;
    g_fx.boot_state = *s;
    g_fx.boot_state_written = true;
    return true;
}
bool esp_natywny(const Partition&) { return g_fx.esp_natywny; }
bool esp_natywny_ab(const Partition&, uint8_t) { return g_fx.esp_ab; }
bool esp_zapis_start(const Partition&, uint8_t slot, uint32_t rozmiar, EspZapisSlotu* s) {
    *s = {};
    s->slot = slot; s->rozmiar = rozmiar; s->otwarty = true;
    g_fx.esp_nowe.clear();
    return true;
}
bool esp_zapis_porcja(EspZapisSlotu* s, const uint8_t* dane, uint32_t ile) {
    assert(s->otwarty && ile && ile <= s->rozmiar - s->zapisano);
    g_fx.esp_nowe.insert(g_fx.esp_nowe.end(), dane, dane + ile);
    s->zapisano += ile;
    return true;
}
bool esp_zapis_koniec(EspZapisSlotu* s) {
    assert(s->otwarty && s->zapisano == s->rozmiar);
    ((s->slot == 0) ? g_fx.esp_kernel_a : g_fx.esp_kernel_b) = g_fx.esp_nowe;
    return true;
}
bool esp_kopiuj_jadro_slotu(const Partition&, uint8_t cel) {
    (cel ? g_fx.esp_kernel_b : g_fx.esp_kernel_a) = cel ? g_fx.esp_kernel_a : g_fx.esp_kernel_b;
    return true;
}
bool esp_przejdz_jadro_slotu(const Partition&, uint8_t slot, uint32_t* got, OdbiorPorcji odbior, void* ctx) {
    if (got) *got = 0;
    if (g_fx.esp_read_fail) return false;
    auto d = (slot == 0) ? g_fx.esp_kernel_a : g_fx.esp_kernel_b;
    if (g_fx.esp_read_partial && d.size() > 1) d.pop_back();
    if (g_fx.esp_read_corrupt_byte && !d.empty()) d[d.size() / 2] ^= 0xFF;
    for (size_t i = 0; i < d.size(); i += 4096)
        if (!odbior(ctx, d.data() + i, static_cast<uint32_t>(std::min<size_t>(4096, d.size() - i)))) return false;
    if (got) *got = static_cast<uint32_t>(d.size());
    return true;
}
} // namespace Storage

/* ---- Wrapped vendored Mbed TLS SHA-256 hooks for fault injection ---- */
extern "C" {
int __real_mbedtls_sha256_starts_ret(mbedtls_sha256_context*, int);
int __real_mbedtls_sha256_update_ret(mbedtls_sha256_context*, const unsigned char*, size_t);
int __real_mbedtls_sha256_finish_ret(mbedtls_sha256_context*, unsigned char[32]);

int __wrap_mbedtls_sha256_starts_ret(mbedtls_sha256_context* c, int is224) {
    ++g_fx.sha_starts_calls;
    if (g_fx.sha_starts_fail_at && g_fx.sha_starts_calls == g_fx.sha_starts_fail_at)
        return MBEDTLS_ERR_MD_FEATURE_UNAVAILABLE;
    return __real_mbedtls_sha256_starts_ret(c, is224);
}
int __wrap_mbedtls_sha256_update_ret(mbedtls_sha256_context* c, const unsigned char* p, size_t n) {
    ++g_fx.sha_update_calls;
    if (g_fx.sha_update_fail_at && g_fx.sha_update_calls == g_fx.sha_update_fail_at)
        return MBEDTLS_ERR_MD_FEATURE_UNAVAILABLE;
    return __real_mbedtls_sha256_update_ret(c, p, n);
}
int __wrap_mbedtls_sha256_finish_ret(mbedtls_sha256_context* c, unsigned char out[32]) {
    ++g_fx.sha_finish_calls;
    if (g_fx.sha_finish_fail_at && g_fx.sha_finish_calls == g_fx.sha_finish_fail_at)
        return MBEDTLS_ERR_MD_FEATURE_UNAVAILABLE;
    return __real_mbedtls_sha256_finish_ret(c, out);
}
} // extern "C"

/* ---- BAKT fixture builder ---- */
static std::vector<uint8_t> build_bakt(const std::string& cat, const std::string& path,
                                       const std::vector<uint8_t>& payload, akt_wykaz_t& wykaz) {
    std::vector<uint8_t> pkt(16 + 256 + payload.size(), 0);
    pkt[0] = 'B'; pkt[1] = 'A'; pkt[2] = 'K'; pkt[3] = 'T';
    pkt[4] = 1; /* version 1 */
    pkt[8] = 1; /* entry count 1 */
    uint8_t* w = pkt.data() + 16;
    std::memcpy(w, cat.data(), cat.size());
    std::memcpy(w + 32, path.data(), path.size());
    uint64_t off = 16 + 256;
    uint64_t roz = payload.size();
    std::memcpy(w + 32 + 128, &off, 8);
    std::memcpy(w + 32 + 128 + 8, &roz, 8);
    uint8_t h[32]{};
    assert(aktualizacja_sha256(payload.data(), payload.size(), h));
    std::memcpy(w + 32 + 128 + 16, h, 32);
    std::memcpy(pkt.data() + off, payload.data(), payload.size());

    wykaz = {};
    wykaz.wersjaformatu = 1;
    wykaz.wersjasystemu = {1, 1, 0};
    wykaz.minimalnawersja = {1, 0, 0};
    wykaz.rozmiar = pkt.size();
    assert(aktualizacja_sha256(pkt.data(), pkt.size(), wykaz.sumasha256));
    return pkt;
}

static unsigned g_checks = 0;
#define CHECK(x) do { ++g_checks; assert(x); } while (0)

/* The package is a file on the disk; the kernel gets only its path and the verified manifest. */
static bool instaluj(const std::vector<uint8_t>& pkt, const akt_wykaz_t& wykaz) {
    g_fx.files[PAKIET] = pkt;
    return aktualizacja_zainstaluj_plik(PAKIET, &wykaz);
}

static void verify_unchanged_boot_state(const bursztyn_rozruch_stan& initial) {
    CHECK(!g_fx.boot_state_written);
    CHECK(std::memcmp(&g_fx.boot_state, &initial, sizeof(initial)) == 0);
    CHECK(g_fx.kmalloc_live == 0);
}

int main() {
    /* 1. Harden rozruch_ustaw_oczekujacy against NULL, all-zero digest, and downgrade. */
    {
        bursztyn_rozruch_stan st{};
        rozruch_stan_poczatkowy(&st, 0, 1, 0);
        const auto saved = st;
        uint8_t zeros[32]{};
        uint8_t valid_sha[32]{};
        valid_sha[0] = 0x42;
        CHECK(!rozruch_ustaw_oczekujacy(&st, BURSZTYN_SLOT_B, 0, 2, 0, nullptr));
        CHECK(std::memcmp(&st, &saved, sizeof(st)) == 0);
        CHECK(!rozruch_ustaw_oczekujacy(&st, BURSZTYN_SLOT_B, 0, 2, 0, zeros));
        CHECK(std::memcmp(&st, &saved, sizeof(st)) == 0);
        CHECK(!rozruch_ustaw_oczekujacy(&st, BURSZTYN_SLOT_B, 0, 1, 0, valid_sha)); /* same version */
        CHECK(std::memcmp(&st, &saved, sizeof(st)) == 0);
        CHECK(rozruch_ustaw_oczekujacy(&st, BURSZTYN_SLOT_B, 0, 2, 0, valid_sha));
        CHECK(rozruch_waliduj_rekord(&st));
        CHECK(st.slot_oczekujacy == BURSZTYN_SLOT_B && st.stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY);
    }

    /* Prepare both update packages: WITH replacement kernel and WITHOUT replacement kernel. */
    std::vector<uint8_t> new_kernel(1024);
    for (size_t i = 0; i < new_kernel.size(); ++i) new_kernel[i] = static_cast<uint8_t>((i * 37 + 13) & 0xFF);
    /* Minimal ELF64 with one PT_LOAD: the native path checks the headers before any write. */
    std::memset(new_kernel.data(), 0, 64 + 56);
    std::memcpy(new_kernel.data(), "\177ELF\2\1\1", 7);
    new_kernel[32] = 64;                                       /* e_phoff */
    new_kernel[54] = 56;                                       /* e_phentsize */
    new_kernel[56] = 1;                                        /* e_phnum */
    new_kernel[64] = 1;                                        /* PT_LOAD */
    new_kernel[64 + 33] = 4;                                   /* p_filesz = 1024 */
    akt_wykaz_t wykaz_k{};
    auto pkt_k = build_bakt("jadro", "system_operacyjny.bin", new_kernel, wykaz_k);
    uint8_t expected_new_k_sha[32]{};
    CHECK(aktualizacja_sha256(new_kernel.data(), new_kernel.size(), expected_new_k_sha));

    std::vector<uint8_t> cfg_data = {'k', 'f', 'g', '=', '1', '\n'};
    akt_wykaz_t wykaz_nok{};
    auto pkt_nok = build_bakt("konfig", "ustawienia.conf", cfg_data, wykaz_nok);

    auto has_log = [&](const char* needle) {
        for (const auto& l : g_fx.logs) if (l.find(needle) != std::string::npos) return true;
        return false;
    };

    /* 2. Valid baselines. WITH a kernel: the record gets the digest read back from the ESP. WITHOUT: the confirmed
     *    kernel of the active slot is copied and checked against the record. Slot A stays confirmed in both cases. */
    size_t alloc_calls[2]{}, sha_calls[2]{};
    for (int nok = 0; nok < 2; ++nok) {
        g_fx.reset_all();
        CHECK(nok ? instaluj(pkt_nok, wykaz_nok) : instaluj(pkt_k, wykaz_k));
        alloc_calls[nok] = g_fx.kmalloc_calls;
        sha_calls[nok] = g_fx.sha_starts_calls;
        CHECK(alloc_calls[nok] >= 3 && sha_calls[nok] >= 8);
        const auto& st = g_fx.boot_state;
        CHECK(g_fx.boot_state_written && rozruch_waliduj_rekord(&st));
        CHECK(st.slot_potwierdzony == BURSZTYN_SLOT_A && st.slot_oczekujacy == BURSZTYN_SLOT_B && st.stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY);
        CHECK(std::memcmp(st.sha256_jadro_b, nok ? st.sha256_jadro_a : expected_new_k_sha, 32) == 0);
        CHECK(g_fx.esp_kernel_b == (nok ? g_fx.esp_kernel_a : new_kernel));
        CHECK(g_fx.files.count("/sloty/b/system/wersja") && g_fx.files.count("/sloty/b/system/konfig/stary.cfg"));
        CHECK(!g_fx.files.count("/sloty/b/system/konfig/zbedny.cfg") && g_fx.files.count("/sloty/b/system/pliki.slotu"));
        CHECK(!g_fx.files.count("/aktualizacje/stan_rozruchu.k0") && !g_fx.files.count("/aktualizacje/stan_rozruchu.k1"));
        CHECK(g_fx.kmalloc_live == 0);
    }

    /* 3. Every allocation and every SHA-256 start/update/finish of both paths may fail: the slot is never activated. */
    size_t esp_sha_faults = 0;
    for (int nok = 0; nok < 2; ++nok)
        for (int kind = 0; kind < 4; ++kind)
            for (size_t at = 1; at <= (kind ? sha_calls[nok] : alloc_calls[nok]); ++at) {
                g_fx.reset_all();
                const auto initial = g_fx.boot_state;
                const auto kernel_a = g_fx.esp_kernel_a;
                (kind == 0 ? g_fx.kmalloc_fail_at : kind == 1 ? g_fx.sha_starts_fail_at
                 : kind == 2 ? g_fx.sha_update_fail_at : g_fx.sha_finish_fail_at) = at;
                CHECK(!(nok ? instaluj(pkt_nok, wykaz_nok) : instaluj(pkt_k, wykaz_k)));
                verify_unchanged_boot_state(initial);
                CHECK(g_fx.esp_kernel_a == kernel_a);
                CHECK(!has_log("BLAD sumy SHA-256 jadra na ESP."));
                if (kind && has_log("BLAD obliczania SHA-256 jadra na ESP.")) ++esp_sha_faults;
            }
    CHECK(esp_sha_faults == 3);

    /* 4. Kernel read back from the ESP: read error, short file, changed byte; a damaged kernel of the active slot. */
    for (int mode = 0; mode < 7; ++mode) {
        const bool nok = mode >= 3;
        g_fx.reset_all();
        const auto initial = g_fx.boot_state;
        if (mode % 3 == 0) g_fx.esp_read_fail = true;
        if (mode % 3 == 1) g_fx.esp_read_partial = true;
        if (mode % 3 == 2) g_fx.esp_read_corrupt_byte = true;
        if (mode == 6) { g_fx.esp_read_fail = false; g_fx.esp_kernel_a[100] ^= 1; }
        CHECK(!(nok ? instaluj(pkt_nok, wykaz_nok) : instaluj(pkt_k, wykaz_k)));
        verify_unchanged_boot_state(initial);
        CHECK(has_log(nok ? "BLAD kopiowania jadra aktywnego slotu" : mode == 2 ? "BLAD sumy SHA-256 jadra na ESP." : "BLAD weryfikacji jadra na ESP."));
    }

    /* 5. Unsupported disks: both package kinds are refused before the first write and the status says why. */
    for (int mode = 0; mode < 6; ++mode) {
        const bool nok = mode % 2;
        g_fx.reset_all();
        if (mode / 2 == 0) g_fx.esp_natywny = false;          /* disk of the retired boot loader */
        else if (mode / 2 == 1) g_fx.esp_ab = false;          /* older native disk: needs migration */
        else g_fx.bsp_wskazana = false;
        const auto initial = g_fx.boot_state;
        auto files = g_fx.files;
        files[PAKIET] = nok ? pkt_nok : pkt_k;
        const auto kernel_a = g_fx.esp_kernel_a, kernel_b = g_fx.esp_kernel_b;
        CHECK(!(nok ? instaluj(pkt_nok, wykaz_nok) : instaluj(pkt_k, wykaz_k)));
        verify_unchanged_boot_state(initial);
        CHECK(g_fx.files == files && g_fx.esp_kernel_a == kernel_a && g_fx.esp_kernel_b == kernel_b);
        CHECK(has_log(mode / 2 == 0 ? "Odmowa: dysk nie ma ukladu rozruchu BPR." : mode / 2 == 1 ? "Odmowa: aktualizacje A/B wymagaja nowszego ukladu ESP."
                                                                                            : "Odmowa: dysk systemowy nie jest jednoznaczny."));
        CHECK(aktualizacja_okresl_dostepnosc() == (mode / 2 == 0 ? OTA_UNAVAILABLE_LEGACY_LAYOUT : OTA_AVAILABLE));
    }

    /* 5a. Start without the disk identity from BPR: a pending record is neither confirmed, rolled back nor rewritten. */
    {
        g_fx.reset_all();
        CHECK(instaluj(pkt_k, wykaz_k));
        const auto pending = g_fx.boot_state;
        const auto files = g_fx.files;
        g_fx.boot_state_written = false;
        g_fx.bsp_wskazana = false;
        aktualizacja_sprawdz_rozruch(0);
        CHECK(!aktualizacja_potwierdz_rozruch());
        CHECK(!g_fx.boot_state_written && std::memcmp(&g_fx.boot_state, &pending, sizeof(pending)) == 0 && g_fx.files == files);
        CHECK(has_log("Start bez dysku wskazanego przez BPR."));
    }

    /* 5b. The package file changes after its verification: whichever read sees the change, no other bytes get installed.
     * 5c. A package whose digest does not match the signed manifest is refused even though every entry is intact. */
    {
        size_t odczyty = 0;
        for (size_t kiedy = 0; kiedy <= odczyty; ++kiedy)
            for (int przywroc = 0; przywroc < (kiedy ? 2 : 1); ++przywroc)
                for (size_t off : {size_t(8), size_t(16 + 160 + 16), size_t(16 + 256), pkt_k.size() - 1}) {
                    g_fx.reset_all();
                    const auto initial = g_fx.boot_state;
                    g_fx.src_change_at = kiedy;
                    g_fx.src_change_off = off;
                    g_fx.src_restore = przywroc != 0;
                    const bool ok = instaluj(pkt_k, wykaz_k);
                    if (!kiedy) { CHECK(ok); odczyty = g_fx.src_reads; continue; }
                    if (off >= 16 + 256) CHECK(!ok);           /* entry data: every read covers it */
                    if (!ok) { verify_unchanged_boot_state(initial); continue; }
                    CHECK(g_fx.esp_kernel_b == new_kernel);
                    CHECK(g_fx.files["/sloty/b/system/jadro/system_operacyjny.bin"] == new_kernel);
                }
        CHECK(odczyty == 5);
        g_fx.reset_all();
        const auto initial = g_fx.boot_state;
        auto inny = pkt_k;
        inny[16 + 256 - 1] ^= 1;                               /* reserved table byte: covered only by the package digest */
        CHECK(!instaluj(inny, wykaz_k));
        verify_unchanged_boot_state(initial);
        CHECK(g_fx.esp_kernel_b != new_kernel);
    }

    /* 6. aktualizacja_sha256 zeroes output buffer on failure (no uninitialized/stale digest leak). */
    {
        g_fx.reset_all();
        uint8_t buf[32];
        std::memset(buf, 0xEE, 32);
        g_fx.sha_finish_fail_at = 1;
        CHECK(!aktualizacja_sha256(cfg_data.data(), cfg_data.size(), buf));
        uint8_t zeros[32]{};
        CHECK(std::memcmp(buf, zeros, 32) == 0);
    }

    /* 7. OTA self-test: passes normally, explicitly FAILS when SHA-256 fails on the synthetic BAKT fixture. */
    size_t selftest_sha_total = 0;
    {
        g_fx.reset_all();
        aktualizacja_samotest_automatyczny();
        bool saw_pass = false, saw_fail = false;
        for (const auto& s : g_fx.logs) {
            if (s.find("wszystkie kontrole przeszly") != std::string::npos) saw_pass = true;
            if (s.find("BLAD samotestu") != std::string::npos) saw_fail = true;
        }
        CHECK(saw_pass && !saw_fail);
        selftest_sha_total = g_fx.sha_starts_calls;
        CHECK(selftest_sha_total >= 1);
    }
    for (int stage = 0; stage < 3; ++stage) {
        g_fx.reset_all();
        /* The synthetic BAKT SHA-256 call is the LAST SHA-256 call in aktualizacja_samotest_automatyczny. */
        if (stage == 0) g_fx.sha_starts_fail_at = selftest_sha_total;
        else if (stage == 1) g_fx.sha_update_fail_at = selftest_sha_total;
        else g_fx.sha_finish_fail_at = selftest_sha_total;
        aktualizacja_samotest_automatyczny();
        bool saw_pass = false, saw_fail = false;
        for (const auto& s : g_fx.logs) {
            if (s.find("wszystkie kontrole przeszly") != std::string::npos) saw_pass = true;
            if (s.find("BLAD samotestu") != std::string::npos) saw_fail = true;
        }
        CHECK(!saw_pass && saw_fail);
    }

    std::cout << "PASS OTA-S1 host security tests: checks=" << g_checks
              << " live_allocs=" << g_fx.kmalloc_live << "\n";
    return 0;
}
