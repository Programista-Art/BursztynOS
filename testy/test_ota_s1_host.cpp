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
    bursztyn_rozruch_stan boot_state{};
    bool boot_state_written = false;
    bool grubenv_written = false;
    std::string grubenv_confirmed = "A";
    std::string grubenv_pending = "";
    uint32_t grubenv_attempts = 0;
    std::vector<std::string> logs;

    /* Fault injection knobs */
    size_t kmalloc_calls = 0;
    size_t kmalloc_live = 0;
    size_t kmalloc_fail_at = 0;

    bool esp_natywny = false;   /* disk booted by BPR: no grubenv, no A/B updates */
    bool esp_layout_fail = false;
    bool esp_read_fail = false;
    bool esp_read_partial = false;
    bool esp_read_corrupt_byte = false;
    uint32_t esp_override_b_size = 0;
    bool esp_override_b_size_active = false;

    size_t sha_starts_calls = 0, sha_starts_fail_at = 0;
    size_t sha_update_calls = 0, sha_update_fail_at = 0;
    size_t sha_finish_calls = 0, sha_finish_fail_at = 0;

    void reset_faults() {
        kmalloc_calls = 0;
        kmalloc_fail_at = 0;
        esp_natywny = false;
        esp_layout_fail = false;
        esp_read_fail = false;
        esp_read_partial = false;
        esp_read_corrupt_byte = false;
        esp_override_b_size = 0;
        esp_override_b_size_active = false;
        sha_starts_calls = sha_starts_fail_at = 0;
        sha_update_calls = sha_update_fail_at = 0;
        sha_finish_calls = sha_finish_fail_at = 0;
    }

    void reset_all() {
        assert(kmalloc_live == 0);
        files.clear();
        esp_kernel_a.assign(2048, 0xA5);
        esp_kernel_b.assign(2048, 0x5A);
        rozruch_stan_poczatkowy(&boot_state, 1, 0, 1);
        boot_state_written = false;
        grubenv_written = false;
        grubenv_confirmed = "A";
        grubenv_pending = "";
        grubenv_attempts = 0;
        logs.clear();
        reset_faults();
    }
} g_fx;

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
    size_t avail = it->second.size() - static_cast<size_t>(off);
    uint32_t n = avail < len ? static_cast<uint32_t>(avail) : len;
    if (n) std::memcpy(buf, it->second.data() + off, n);
    if (out) *out = n;
    return true;
}
bool kernel_siec_dns(const char*, uint8_t*) { return false; }
bool kernel_siec_pobierz_http(uint8_t*, const char*, const char*, char*, uint32_t, const char*) { return false; }
bool kernel_siec_pobierz_https(uint8_t*, const char*, const char*, char*, uint32_t, const char*) { return false; }
void bursztyn_crypto_yield_point(void) {}
} // extern "C"
uint32_t tcp_zapisano_bajtow = 0;

bool blokowy_esp_systemowy(Storage::Partition* out) {
    if (!out) return false;
    *out = {};
    return true;
}
Storage::Device* blokowy_dysk_systemowy() { return &g_dev; }

namespace Storage {
const uint8_t EspType[16] = {};
const uint8_t BspType[16] = {};
bool equal(const void* a, const void* b, size_t n) { return std::memcmp(a, b, n) == 0; }
bool gpt_read(Device*, Table*) { return false; }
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
bool esp_odczytaj_uklad(const Partition&, EspLayout* out) {
    if (g_fx.esp_layout_fail || !out) return false;
    *out = {};
    out->jadro_a_size = static_cast<uint32_t>(g_fx.esp_kernel_a.size());
    out->jadro_b_size = g_fx.esp_override_b_size_active
                            ? g_fx.esp_override_b_size
                            : static_cast<uint32_t>(g_fx.esp_kernel_b.size());
    return true;
}
bool esp_natywny(const Partition&) { return g_fx.esp_natywny; }
bool esp_zapisz_jadro_slotu(const Partition&, uint8_t slot, const uint8_t* dane, uint32_t rozmiar) {
    auto& dst = (slot == 0) ? g_fx.esp_kernel_a : g_fx.esp_kernel_b;
    dst.assign(dane, dane + rozmiar);
    return true;
}
bool esp_odczytaj_jadro_slotu(const Partition&, uint8_t slot, uint8_t* bufor, uint32_t maks, uint32_t* got) {
    if (got) *got = 0;
    if (g_fx.esp_read_fail) return false;
    const auto& src = (slot == 0) ? g_fx.esp_kernel_a : g_fx.esp_kernel_b;
    uint32_t n = src.size() < maks ? static_cast<uint32_t>(src.size()) : maks;
    if (g_fx.esp_read_partial && n > 1) n -= 1;
    std::memcpy(bufor, src.data(), n);
    if (g_fx.esp_read_corrupt_byte && n > 0) bufor[n / 2] ^= 0xFF;
    if (got) *got = n;
    return true;
}
bool esp_zapisz_grubenv(const Partition&, const char* potw, const char* oczek, uint32_t proby) {
    g_fx.grubenv_written = true;
    g_fx.grubenv_confirmed = potw ? potw : "";
    g_fx.grubenv_pending = oczek ? oczek : "";
    g_fx.grubenv_attempts = proby;
    return true;
}
bool esp_odczytaj_grubenv(const Partition&, char*, char*, uint32_t*) { return false; }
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

static void verify_unchanged_boot_state(const bursztyn_rozruch_stan& initial) {
    CHECK(!g_fx.boot_state_written);
    CHECK(!g_fx.grubenv_written);
    CHECK(g_fx.grubenv_confirmed == "A");
    CHECK(g_fx.grubenv_pending.empty());
    CHECK(std::memcmp(&g_fx.boot_state, &initial, sizeof(initial)) == 0);
    CHECK(g_fx.files.find("/aktualizacje/stan_rozruchu.k0") == g_fx.files.end());
    CHECK(g_fx.files.find("/aktualizacje/stan_rozruchu.k1") == g_fx.files.end());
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
    akt_wykaz_t wykaz_k{};
    auto pkt_k = build_bakt("jadro", "system_operacyjny.bin", new_kernel, wykaz_k);
    uint8_t expected_new_k_sha[32]{};
    CHECK(aktualizacja_sha256(new_kernel.data(), new_kernel.size(), expected_new_k_sha));

    std::vector<uint8_t> cfg_data = {'k', 'f', 'g', '=', '1', '\n'};
    akt_wykaz_t wykaz_nok{};
    auto pkt_nok = build_bakt("konfig", "ustawienia.conf", cfg_data, wykaz_nok);

    /* 2. Valid baseline: update WITH replacement kernel succeeds and publishes verified ESP kernel SHA. */
    size_t k_kmalloc_esp = 0, k_sha_esp = 0;
    {
        g_fx.reset_all();
        CHECK(aktualizacja_zainstaluj_zweryfikowany(pkt_k.data(), pkt_k.size(), &wykaz_k));
        CHECK(g_fx.boot_state_written && g_fx.grubenv_written);
        CHECK(g_fx.grubenv_confirmed == "A" && g_fx.grubenv_pending == "B");
        CHECK(rozruch_waliduj_rekord(&g_fx.boot_state));
        CHECK(std::memcmp(g_fx.boot_state.sha256_jadro_b, expected_new_k_sha, 32) == 0);
        CHECK(g_fx.kmalloc_live == 0);
        /* Call counts: kmalloc #1=stage verify, #2=ESP check_esp, #3=commit verify.
         * SHA calls: #1=pkg hash, #2=entry hash, #3=stage verify, #4=ESP check_esp, #5=commit verify. */
        k_kmalloc_esp = 2;
        k_sha_esp = 4;
        CHECK(g_fx.kmalloc_calls == 3);
        CHECK(g_fx.sha_starts_calls == 5);
    }

    /* 3. Replacement kernel ESP path faults: alloc, read, partial read, corrupt digest, SHA start/update/finish. */
    for (int mode = 0; mode < 7; ++mode) {
        g_fx.reset_all();
        const auto initial = g_fx.boot_state;
        if (mode == 0) g_fx.kmalloc_fail_at = k_kmalloc_esp;
        else if (mode == 1) g_fx.esp_read_fail = true;
        else if (mode == 2) g_fx.esp_read_partial = true;
        else if (mode == 3) g_fx.esp_read_corrupt_byte = true;
        else if (mode == 4) g_fx.sha_starts_fail_at = k_sha_esp;
        else if (mode == 5) g_fx.sha_update_fail_at = k_sha_esp;
        else if (mode == 6) g_fx.sha_finish_fail_at = k_sha_esp;
        CHECK(!aktualizacja_zainstaluj_zweryfikowany(pkt_k.data(), pkt_k.size(), &wykaz_k));
        verify_unchanged_boot_state(initial);
        auto has_log = [&](const char* needle) {
            for (const auto& s : g_fx.logs) if (s.find(needle) != std::string::npos) return true;
            return false;
        };
        if (mode == 3) CHECK(has_log("BLAD sumy SHA-256 jadra na ESP."));
        if (mode >= 4) CHECK(has_log("BLAD obliczania SHA-256 jadra na ESP.") && !has_log("BLAD sumy SHA-256 jadra na ESP."));
    }

    /* 4. Valid baseline: update WITHOUT replacement kernel measures existing target slot B kernel. */
    size_t nok_kmalloc_cur = 0, nok_sha_cur = 0;
    {
        g_fx.reset_all();
        uint8_t expected_cur_b[32]{};
        CHECK(aktualizacja_sha256(g_fx.esp_kernel_b.data(), g_fx.esp_kernel_b.size(), expected_cur_b));
        g_fx.reset_faults();
        CHECK(aktualizacja_zainstaluj_zweryfikowany(pkt_nok.data(), pkt_nok.size(), &wykaz_nok));
        CHECK(g_fx.boot_state_written && g_fx.grubenv_written);
        CHECK(rozruch_waliduj_rekord(&g_fx.boot_state));
        CHECK(std::memcmp(g_fx.boot_state.sha256_jadro_b, expected_cur_b, 32) == 0);
        CHECK(g_fx.kmalloc_live == 0);
        /* kmalloc #1=stage verify, #2=commit verify, #3=cur_k fallback.
         * SHA #1=pkg hash, #2=entry hash, #3=stage verify, #4=commit verify, #5=cur_k fallback. */
        nok_kmalloc_cur = 3;
        nok_sha_cur = 5;
        CHECK(g_fx.kmalloc_calls == 3);
        CHECK(g_fx.sha_starts_calls == 5);
    }

    /* 5. Existing target slot kernel fallback faults: alloc, layout fail, zero size, oversize, read fail, partial read, SHA start/update/finish. */
    for (int mode = 0; mode < 9; ++mode) {
        g_fx.reset_all();
        const auto initial = g_fx.boot_state;
        if (mode == 0) g_fx.kmalloc_fail_at = nok_kmalloc_cur;
        else if (mode == 1) g_fx.esp_layout_fail = true;
        else if (mode == 2) { g_fx.esp_override_b_size_active = true; g_fx.esp_override_b_size = 0; }
        else if (mode == 3) { g_fx.esp_override_b_size_active = true; g_fx.esp_override_b_size = 16U * 1024U * 1024U + 1; }
        else if (mode == 4) g_fx.esp_read_fail = true;
        else if (mode == 5) g_fx.esp_read_partial = true;
        else if (mode == 6) g_fx.sha_starts_fail_at = nok_sha_cur;
        else if (mode == 7) g_fx.sha_update_fail_at = nok_sha_cur;
        else if (mode == 8) g_fx.sha_finish_fail_at = nok_sha_cur;
        CHECK(!aktualizacja_zainstaluj_zweryfikowany(pkt_nok.data(), pkt_nok.size(), &wykaz_nok));
        verify_unchanged_boot_state(initial);
        CHECK(g_fx.files.find("/sloty/b/system/wersja") == g_fx.files.end());
        if (mode >= 6) {
            bool saw = false;
            for (const auto& s : g_fx.logs) if (s.find("BLAD obliczania SHA-256 istniejacego jadra na ESP.") != std::string::npos) saw = true;
            CHECK(saw);
        }
    }

    /* 5a. Native BPR disk: both package kinds are refused before the first write (BPR would reject a pending slot). */
    for (int mode = 0; mode < 2; ++mode) {
        g_fx.reset_all();
        g_fx.esp_natywny = true;
        const auto initial = g_fx.boot_state;
        const auto files = g_fx.files;
        const auto kernel_a = g_fx.esp_kernel_a, kernel_b = g_fx.esp_kernel_b;
        CHECK(!(mode ? aktualizacja_zainstaluj_zweryfikowany(pkt_nok.data(), pkt_nok.size(), &wykaz_nok)
                     : aktualizacja_zainstaluj_zweryfikowany(pkt_k.data(), pkt_k.size(), &wykaz_k)));
        verify_unchanged_boot_state(initial);
        CHECK(!g_fx.grubenv_written && g_fx.files == files && g_fx.kmalloc_live == 0);
        CHECK(g_fx.esp_kernel_a == kernel_a && g_fx.esp_kernel_b == kernel_b);
        bool saw = false;
        for (const auto& s : g_fx.logs) if (s.find("Odmowa: aktualizacje A/B") != std::string::npos) saw = true;
        CHECK(saw);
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
