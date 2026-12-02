/*
 * Bursztyn OS - Stage 5B.3 integrated host security verification (GCC 13 ASan/UBSan/LSan).
 * Exercises the REAL:
 *   - jadro/fs/tozsamosc_produktu.cpp (BSTAID01 v1 parser/verifier/resolver)
 *   - jadro/fs/tozsamosc_loader.h     (detached .tozsamosc discovery & 2561 B private buffer)
 *   - jadro/fs/tozsamosc_runtime.h    (4864 B runtime sidecar)
 *   - jadro/bws/syscalls.cpp          (real BWS 117 v1 & v2 handler)
 *   - programy/tarcza/okno.h          (real native Tarcza UI data provider v2 & v1 fallback)
 */
#include "../jadro/bws/syscalls.cpp"
#include "tozsamosc_loader.h"
#include "tozsamosc_zaufanie.h"
#include "hooks.h"
#include "expected.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

/* ---- Real BWS 117 fixture boundary (user memory & scheduler) ---- */
proces_t tablica_procesow[MAKS_PROCESOW]{};
static uint64_t g_gens[MAKS_PROCESOW]{};
extern "C" uint64_t scheduler_generacja_procesu(int pid) {
    return pid > 0 && pid < MAKS_PROCESOW ? g_gens[pid] : 0;
}
static uintptr_t g_mem_begin = 0, g_mem_end = 0, g_write_end = UINTPTR_MAX;
static bool g_readable = true, g_writable = true, g_copy_in = true, g_copy_out = true;
static unsigned g_reads = 0, g_writes = 0, g_walks = 0;
static bool in_range(const void* p, size_t n) {
    auto a = reinterpret_cast<uintptr_t>(p);
    return a >= g_mem_begin && a <= g_mem_end && n <= g_mem_end - a;
}
bool czy_bezpieczny_zakres_uzytkownika_do_odczytu(const void* p, size_t n) { return in_range(p, n); }
bool czy_bezpieczny_zakres_uzytkownika_do_zapisu(void* p, size_t n) {
    return in_range(p, n) && uintptr_t(p) <= g_write_end && n <= g_write_end - uintptr_t(p);
}
extern "C" bool bws_vmm_sprawdz_zakres_uzytkownika(const void* p, size_t n, bool write) {
    ++g_walks;
    return in_range(p, n) && (write ? (g_writable && uintptr_t(p) <= g_write_end && n <= g_write_end - uintptr_t(p)) : g_readable);
}
bool skopiuj_z_przestrzeni_uzytkownika(void* d, const void* s, size_t n) {
    ++g_reads; if (!g_copy_in) return false; assert(in_range(s, n)); std::memcpy(d, s, n); return true;
}
bool skopiuj_do_przestrzeni_uzytkownika(void* d, const void* s, size_t n) {
    ++g_writes; if (!g_copy_out) return false; assert(in_range(d, n)); std::memcpy(d, s, n); return true;
}

/* ---- Private buffer & detached I/O tracking ---- */
namespace {
struct IoState {
    size_t buf_live = 0, buf_allocs = 0, buf_fail_at = 0;
    size_t read_calls = 0;
    bool psf_lock_held = false;
    TozsamoscLoader::OdczytWynik next_rc = TozsamoscLoader::OdczytWynik::Ok;
    std::vector<uint8_t> next_data;
    std::string last_path;

    void reset() {
        assert(buf_live == 0);
        buf_allocs = buf_fail_at = read_calls = 0;
        psf_lock_held = false;
        next_rc = TozsamoscLoader::OdczytWynik::Ok;
        next_data.clear();
        last_path.clear();
    }
} g_io;

struct alignas(16) BufHdr { size_t sz; uint64_t magic; };
void* io_alloc(size_t n) {
    ++g_io.buf_allocs;
    if (g_io.buf_fail_at && g_io.buf_allocs == g_io.buf_fail_at) return nullptr;
    auto* h = static_cast<BufHdr*>(std::malloc(sizeof(BufHdr) + n));
    if (!h) return nullptr;
    h->sz = n; h->magic = 0x5b035b03ULL; g_io.buf_live += n;
    std::memset(h + 1, 0xA5, n);
    return h + 1;
}
void io_free(void* p) {
    if (!p) return;
    auto* h = static_cast<BufHdr*>(p) - 1;
    assert(h->magic == 0x5b035b03ULL);
    g_io.buf_live -= h->sz;
    h->magic = 0;
    std::free(h);
}
TozsamoscLoader::OdczytWynik io_read(const char* path, uint8_t* buf, size_t cap, size_t* out) {
    g_io.psf_lock_held = true;
    ++g_io.read_calls;
    g_io.last_path = path ? path : "";
    if (out) *out = 0;
    auto rc = g_io.next_rc;
    if (rc == TozsamoscLoader::OdczytWynik::Ok) {
        size_t n = std::min(cap, g_io.next_data.size());
        if (n) std::memcpy(buf, g_io.next_data.data(), n);
        if (out) *out = n;
    }
    g_io.psf_lock_held = false; /* Lock MUST be released before returning to RSA! */
    return rc;
}

static unsigned g_checks = 0;
#define CHECK(x) do { ++g_checks; assert(x); } while (0)

static std::vector<uint8_t> read_file_bin(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    assert(f);
    return {std::istreambuf_iterator<char>(f), {}};
}
static bool auth_fields_zero(const TozsamoscObrazu::ProduktV2& p) {
    if (p.role_hint || p.epoch || p.sequence || p.channel || p.rezerwa2 || p.trust_build_revision || p.document_bytes) return false;
    for (uint8_t b : p.publisher_id) if (b) return false;
    for (uint8_t b : p.product_local_id) if (b) return false;
    for (uint8_t b : p.release_id) if (b) return false;
    for (uint8_t b : p.signing_key_id) if (b) return false;
    for (uint8_t b : p.component_id) if (b) return false;
    for (uint8_t b : p.rezerwa3) if (b) return false;
    return true;
}

static bool g_yield_ran = false;
static void check_no_psf_lock_on_yield() {
    g_yield_ran = true;
    assert(!g_io.psf_lock_held);
}

static bool g_slot_changed_during_yield = false;
static void simulate_slot_reuse_on_yield() {
    g_slot_changed_during_yield = true;
    g_gens[2] += 1; /* Simulate slot cancellation + PID reuse during BURSZTYN_CRYPTO_YIELD */
}
} // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const std::string dir = argv[1];
    using namespace TozsamoscObrazu;
    using namespace TozsamoscProduktu;
    namespace T = TestIdentity;

    /* 1. Verify empty default trust config in ordinary kernel header. */
    {
        const auto def = TozsamoscZaufanie::domyslna();
        CHECK(def.klucze == nullptr && def.liczba_kluczy == 0);
        CHECK(def.zakresy == nullptr && def.liczba_zakresow == 0 && def.rewizja == 0);
        Zaufanie z{};
        CHECK(waliduj(def, z) == TozsamoscProduktu::Stan::Ok && z.poprawne());
    }

    /* 2. Checked 80-byte sidecar path construction. */
    {
        char out[TozsamoscLoader::MAKS_SCIEZKA_SIDECARA]{};
        CHECK(TozsamoscLoader::zbuduj_sciezke("/programy/tarcza.cebula/tarcza.bur", out));
        CHECK(std::strcmp(out, "/programy/tarcza.cebula/tarcza.bur.tozsamosc") == 0);
        std::string max_ok(69, 'a'); /* 69 + 10 (".tozsamosc") + 1 NUL = 80 */
        CHECK(TozsamoscLoader::zbuduj_sciezke(max_ok.c_str(), out));
        CHECK(std::strlen(out) == 79);
        std::string too_long(70, 'a'); /* 70 + 10 + 1 = 81 > 80 */
        CHECK(!TozsamoscLoader::zbuduj_sciezke(too_long.c_str(), out));
        CHECK(!TozsamoscLoader::zbuduj_sciezke("", out));
        CHECK(!TozsamoscLoader::zbuduj_sciezke(nullptr, out));
    }

    /* Load isolated Stage 5B.2 test fixtures (host-only, NEVER in kernel). */
    auto valid = read_file_bin(dir + "/valid.bin");
    auto role_doc = read_file_bin(dir + "/role.bin");
    auto chan_doc = read_file_bin(dir + "/channel.bin");
    auto wrong_prod = read_file_bin(dir + "/wrong-product.bin");
    auto mod_n = read_file_bin(dir + "/modulus.bin");
    CHECK(mod_n.size() == 256);

    Widok v_valid{};
    CHECK(parsuj({valid.data(), valid.size()}, v_valid) == TozsamoscProduktu::Stan::Ok);
    Naglowek h_valid{};
    CHECK(v_valid.naglowek(h_valid));
    Wpis e_v2{}, e_v1{};
    CHECK(v_valid.wpis(0, e_v2) && v_valid.wpis(1, e_v1));
    CHECK(e_v2.format == 2 && e_v1.format == 1);

    KluczZaufany key{};
    std::memcpy(key.publiczny.n, mod_n.data(), 256);
    CHECK(identyfikator_klucza(key.publiczny, key.id) == TozsamoscProduktu::Stan::Ok);
    CHECK(std::memcmp(key.id, expected_key, 32) == 0);

    std::array<Zakres, 2> sc{};
    for (size_t i = 0; i < 2; ++i) {
        Wpis e{}; CHECK(v_valid.wpis(i, e));
        std::memcpy(sc[i].wydawca, h_valid.wydawca, 32);
        std::memcpy(sc[i].produkt, h_valid.produkt, 32);
        std::memcpy(sc[i].klucz, key.id, 32);
        std::memcpy(sc[i].komponent, e.komponent, 16);
    }
    const Konfiguracja test_trust{&key, 1, sc.data(), 2, 37};
    const TozsamoscLoader::ZrodloOdlaczone io{io_alloc, io_free, io_read};

    auto make_img = [](const Wpis& e) {
        TozsamoscObrazu::Obraz img{};
        img.stan = USTALONA;
        img.algorytm = SHA256;
        img.rozmiar = e.rozmiar;
        img.format_bur = e.format;
        std::memcpy(img.sha256, e.sha256, 32);
        img.pochodzenie = ZAKRES_SYSTEMOWY;
        return img;
    };
    const auto img_v2 = make_img(e_v2);
    const auto img_v1 = make_img(e_v1);

    /* 3. Detached loader: valid BUR v2 & BUR v1 with isolated trust + yield lock check. */
    {
        g_io.reset(); T::reset();
        g_io.next_data = valid;
        g_yield_ran = false;
        T::yield_hook = check_no_psf_lock_on_yield;
        auto p2 = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(g_yield_ran && T::live == 0 && g_io.buf_live == 0);
        CHECK(g_io.last_path == "/app/gui.bur.tozsamosc");
        CHECK(p2.identity_status == ID_UWIERZYTELNIONA);
        CHECK(p2.signature_status == SIG_POPRAWNY);
        CHECK(p2.authority_status == AUTH_UPOWAZNIONY);
        CHECK(p2.discovery_status == DISC_DETACHED);
        CHECK(p2.document_bytes == valid.size());
        CHECK(p2.trust_build_revision == 37 && p2.epoch == 0 && p2.sequence == 1 && p2.channel == 0 && p2.role_hint == 0);
        CHECK(std::memcmp(p2.publisher_id, h_valid.wydawca, 32) == 0);
        CHECK(std::memcmp(p2.product_local_id, h_valid.produkt, 32) == 0);
        CHECK(std::memcmp(p2.component_id, e_v2.komponent, 16) == 0);
        CHECK(std::memcmp(p2.signing_key_id, key.id, 32) == 0);
        CHECK(std::memcmp(p2.release_id, expected_valid_release, 32) == 0);

        /* BUR v1 entry in same signed document */
        g_io.reset(); T::reset();
        g_io.next_data = valid;
        auto p1 = TozsamoscLoader::zweryfikuj_odlaczony("/app/worker.bur", img_v1, 0x3e, 1, test_trust, io);
        CHECK(p1.identity_status == ID_UWIERZYTELNIONA && p1.signature_status == SIG_POPRAWNY && p1.authority_status == AUTH_UPOWAZNIONY);
        CHECK(std::memcmp(p1.component_id, e_v1.komponent, 16) == 0);
        CHECK(T::live == 0 && g_io.buf_live == 0);
    }

    /* 4. Detached loader negative cases & exact stage mapping (signature_status vs authority_status). */
    {
        /* Missing metadata */
        g_io.reset(); T::reset();
        g_io.next_rc = TozsamoscLoader::OdczytWynik::BrakPliku;
        auto p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_BRAK_DOKUMENTU && p.signature_status == SIG_NIE_SPRAWDZONO &&
              p.authority_status == AUTH_BRAK && p.discovery_status == DISC_BRAK && auth_fields_zero(p));

        /* I/O failure & partial read */
        for (auto rc : {TozsamoscLoader::OdczytWynik::BladIO, TozsamoscLoader::OdczytWynik::CzesciowyOdczyt}) {
            g_io.reset(); g_io.next_rc = rc;
            p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
            CHECK(p.identity_status == ID_LIMIT_OOM_IO && p.signature_status == SIG_NIE_SPRAWDZONO &&
                  p.authority_status == AUTH_BRAK && p.discovery_status == DISC_DETACHED && auth_fields_zero(p));
        }

        /* Oversize 2561 B (valid 2560 B max doc + 1 trailing byte) and directory */
        {
            auto max_doc = read_file_bin(dir + "/maximum.bin");
            Widok mv{}; CHECK(parsuj({max_doc.data(), max_doc.size()}, mv) == TozsamoscProduktu::Stan::Ok);
            Naglowek mh{}; CHECK(mv.naglowek(mh));
            std::array<Zakres, 16> msc{};
            for (size_t i = 0; i < 16; ++i) {
                Wpis me{}; CHECK(mv.wpis(i, me));
                std::memcpy(msc[i].wydawca, mh.wydawca, 32); std::memcpy(msc[i].produkt, mh.produkt, 32);
                std::memcpy(msc[i].klucz, key.id, 32); std::memcpy(msc[i].komponent, me.komponent, 16);
            }
            const Konfiguracja max_trust{&key, 1, msc.data(), 16, 37};
            Wpis m0{}; CHECK(mv.wpis(0, m0));
            const auto mimg = make_img(m0);
            g_io.reset(); T::reset(); g_io.next_rc = TozsamoscLoader::OdczytWynik::Ok;
            g_io.next_data = max_doc; g_io.next_data.push_back(0x00); /* 2561 B! */
            p = TozsamoscLoader::zweryfikuj_odlaczony("/app/max.bur", mimg, 0x3e, 1, max_trust, io);
            CHECK(p.identity_status == ID_ZLY_FORMAT && p.signature_status == SIG_NIE_SPRAWDZONO &&
                  p.authority_status == AUTH_BRAK && p.discovery_status == DISC_DETACHED && auth_fields_zero(p));
        }

        g_io.reset(); g_io.next_rc = TozsamoscLoader::OdczytWynik::ZaDuzy;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_ZLY_FORMAT && auth_fields_zero(p));

        g_io.reset(); g_io.next_rc = TozsamoscLoader::OdczytWynik::NiePlik;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_ZLY_FORMAT && auth_fields_zero(p));

        /* Private buffer allocation failure (OOM) */
        g_io.reset(); g_io.buf_fail_at = 1; g_io.next_data = valid;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_LIMIT_OOM_IO && p.signature_status == SIG_NIE_SPRAWDZONO &&
              p.authority_status == AUTH_BRAK && auth_fields_zero(p) && g_io.buf_live == 0);

        /* Path exceeding 80 B */
        g_io.reset(); g_io.next_data = valid;
        std::string longp(70, 'x');
        p = TozsamoscLoader::zweryfikuj_odlaczony(longp.c_str(), img_v2, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_LIMIT_OOM_IO && g_io.read_calls == 0 && auth_fields_zero(p));

        /* Preflight: unavailable ImageId skips discovery & crypto */
        g_io.reset(); g_io.next_data = valid;
        auto no_img = img_v2; no_img.stan = BLAD_SKROTU;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", no_img, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_NIEDOSTEPNY_IMAGE_ID && g_io.read_calls == 0 && auth_fields_zero(p));

        /* Empty default trust config => ID_NIEZNANY_KLUCZ + AUTH_NIEZNANY_KLUCZ + SIG_NIE_SPRAWDZONO */
        g_io.reset(); T::reset(); g_io.next_data = valid;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, TozsamoscZaufanie::domyslna(), io);
        CHECK(p.identity_status == ID_NIEZNANY_KLUCZ && p.authority_status == AUTH_NIEZNANY_KLUCZ &&
              p.signature_status == SIG_NIE_SPRAWDZONO && auth_fields_zero(p));

        /* Unauthorized product / missing component scope => ID_BRAK_UPOWAZNIENIA + AUTH_BRAK_ZAKRESU + SIG_NIE_SPRAWDZONO */
        g_io.reset(); T::reset(); g_io.next_data = wrong_prod;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_BRAK_UPOWAZNIENIA && p.authority_status == AUTH_BRAK_ZAKRESU &&
              p.signature_status == SIG_NIE_SPRAWDZONO && auth_fields_zero(p));

        /* Invalid signature => ID_NIEZGODNOSC_PODPISU + AUTH_UPOWAZNIONY + SIG_NIEZGODNY */
        g_io.reset(); T::reset(); g_io.next_data = valid; g_io.next_data.back() ^= 1;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_NIEZGODNOSC_PODPISU && p.authority_status == AUTH_UPOWAZNIONY &&
              p.signature_status == SIG_NIEZGODNY && auth_fields_zero(p));

        /* Valid signature, wrong actual ABI => ID_NIEZGODNY_OBRAZ + AUTH_UPOWAZNIONY + SIG_POPRAWNY */
        g_io.reset(); T::reset(); g_io.next_data = valid;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 2, test_trust, io);
        CHECK(p.identity_status == ID_NIEZGODNY_OBRAZ && p.authority_status == AUTH_UPOWAZNIONY &&
              p.signature_status == SIG_POPRAWNY && auth_fields_zero(p));

        /* Unsupported version => ID_NIEOBSLUGIWANE + AUTH_BRAK + SIG_NIE_SPRAWDZONO */
        g_io.reset(); T::reset(); g_io.next_data = valid; g_io.next_data[8] = 2;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_NIEOBSLUGIWANE && p.authority_status == AUTH_BRAK &&
              p.signature_status == SIG_NIE_SPRAWDZONO && auth_fields_zero(p));

        /* Unavailable crypto (OOM during RSA) => ID_LIMIT_OOM_IO + SIG_BLAD_CRYPTO (NEVER SIG_NIEZGODNY!) */
        g_io.reset(); T::reset(); g_io.next_data = valid; T::fail_at = 3;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_LIMIT_OOM_IO && p.signature_status == SIG_BLAD_CRYPTO &&
              p.authority_status == AUTH_BRAK && auth_fields_zero(p) && T::live == 0 && g_io.buf_live == 0);

        /* Crypto failure during trust validation => ID_BLAD_CRYPTO + SIG_NIE_SPRAWDZONO */
        g_io.reset(); T::reset(); g_io.next_data = valid; T::operation_fail = 4;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_BLAD_CRYPTO && p.signature_status == SIG_NIE_SPRAWDZONO &&
              p.authority_status == AUTH_BRAK && auth_fields_zero(p) && T::live == 0 && g_io.buf_live == 0);

        /* Internal SHA error during signature verify (after 10 waliduj ops) => ID_BLAD_CRYPTO + SIG_BLAD_CRYPTO */
        g_io.reset(); T::reset(); g_io.next_data = valid; T::operation_fail = 12;
        p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(p.identity_status == ID_BLAD_CRYPTO && p.signature_status == SIG_BLAD_CRYPTO &&
              auth_fields_zero(p) && T::live == 0 && g_io.buf_live == 0);
    }

    /* 5. RoleHint=1 never grants system role or bit 12; generation revalidation after yield prevents stale publication. */
    ProduktV2 auth_role_prod{};
    {
        g_io.reset(); T::reset(); g_io.next_data = role_doc;
        auth_role_prod = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(auth_role_prod.identity_status == ID_UWIERZYTELNIONA && auth_role_prod.role_hint == 1);
        CHECK(img_v2.rola == BRAK_ROLI); /* RoleHint never elevates img.rola! */

        /* Simulate slot generation change during BURSZTYN_CRYPTO_YIELD */
        tablica_procesow[2] = {}; tablica_procesow[2].pid = 2; tablica_procesow[2].stan = PROCES_ZABLOKOWANY;
        g_gens[2] = 50;
        tabela.usun(2);
        const uint64_t gen_before = scheduler_generacja_procesu(2);
        g_io.reset(); T::reset(); g_io.next_data = valid;
        g_slot_changed_during_yield = false;
        T::yield_hook = simulate_slot_reuse_on_yield;
        auto yielded_prod = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
        CHECK(g_slot_changed_during_yield && yielded_prod.identity_status == ID_UWIERZYTELNIONA);
        const uint64_t gen_after = scheduler_generacja_procesu(2);
        CHECK(!TozsamoscLoader::slot_nadal_wlascicielem(gen_before, gen_after, tablica_procesow[2].stan, PROCES_ZABLOKOWANY));
        CHECK(TozsamoscLoader::slot_nadal_wlascicielem(50, 50, PROCES_ZABLOKOWANY, PROCES_ZABLOKOWANY));
        CHECK(!TozsamoscLoader::slot_nadal_wlascicielem(50, 50, PROCES_PUSTY, PROCES_ZABLOKOWANY));
        CHECK(!TozsamoscLoader::wymaga_legacy_podpisu_ok(true, false));
        CHECK(TozsamoscLoader::wymaga_legacy_podpisu_ok(true, true));
        /* Must NOT publish into reused generation! */
        TozsamoscObrazu::Obraz dummy_o{}; ProduktV2 dummy_p{};
        CHECK(!tabela.pobierz_v2(2, gen_before, dummy_o, dummy_p));
        CHECK(!tabela.pobierz_v2(2, gen_after, dummy_o, dummy_p));
    }

    /* 6. Real BWS 117 v2 (320 B) + v1 (96 B) handler verification. */
    {
        proces_t caller{}; caller.pid = 1; caller.poziom_zaufania = 3; caller.uprawnienia = PRAWO_INSPEKCJA_BEZPIECZENSTWA;
        tablica_procesow[2] = {}; tablica_procesow[2].pid = 2; tablica_procesow[2].stan = PROCES_GOTOWY;
        g_gens[2] = 77;
        tabela.zapisz_v2(2, 77, img_v2, auth_role_prod);

        InspekcjaV2 q2{};
        auto reset2 = [&]() {
            q2 = {}; q2.wersja = WERSJA_V2; q2.rozmiar = sizeof(q2); q2.pid = 2; q2.generacja = 77;
            g_mem_begin = uintptr_t(&q2); g_mem_end = g_mem_begin + sizeof(q2);
            g_write_end = UINTPTR_MAX; g_readable = g_writable = g_copy_in = g_copy_out = true;
        };
        auto call2 = [&](uint64_t sz = sizeof(InspekcjaV2), uint64_t ver = WERSJA_V2, uint64_t rsv = 0) {
            return bws_tozsamosc_obrazu(caller, uint64_t(&q2), sz, ver, rsv);
        };

        /* Valid v2 read */
        reset2();
        CHECK(call2() == OK);
        CHECK(q2.wersja == 2 && q2.rozmiar == 320 && q2.pid == 2 && q2.generacja == 77);
        CHECK(q2.obraz.produkt == BRAK_UWIERZYTELNIONEGO_PRODUKTU);
        CHECK(q2.obraz.rola == BRAK_ROLI);
        CHECK(q2.produkt.identity_status == ID_UWIERZYTELNIONA && q2.produkt.signature_status == SIG_POPRAWNY &&
              q2.produkt.authority_status == AUTH_UPOWAZNIONY && q2.produkt.role_hint == 1 &&
              q2.produkt.trust_build_revision == 37 && q2.produkt.discovery_status == DISC_DETACHED &&
              q2.produkt.document_bytes == role_doc.size());
        CHECK(std::memcmp(q2.produkt.publisher_id, h_valid.wydawca, 32) == 0);
        CHECK(std::memcmp(q2.produkt.product_local_id, h_valid.produkt, 32) == 0);

        /* V1 client reading the exact same process still receives 96 B with obraz.produkt == 0 */
        Inspekcja q1{1, sizeof(q1), 2, 0, 77, {}};
        g_mem_begin = uintptr_t(&q1); g_mem_end = g_mem_begin + sizeof(q1);
        CHECK(bws_tozsamosc_obrazu(caller, uint64_t(&q1), sizeof(q1), WERSJA, 0) == OK);
        CHECK(q1.obraz.produkt == BRAK_UWIERZYTELNIONEGO_PRODUKTU && q1.obraz.rozmiar == img_v2.rozmiar);

        /* Caller authorization, versions, exact sizes, zeroed tail, R/W bounds, stale generation, states */
        reset2();
        const auto before_rw = g_reads + g_walks;
        caller.uprawnienia = 0; CHECK(call2() == BRAK_UPRAWNIEN && g_reads + g_walks == before_rw);
        caller.uprawnienia = PRAWO_INSPEKCJA_BEZPIECZENSTWA;
        caller.poziom_zaufania = 4; CHECK(call2() == BRAK_UPRAWNIEN);
        caller.poziom_zaufania = 3;

        CHECK(call2(sizeof(q2), 3) == ZLA_WERSJA);
        CHECK(call2(sizeof(q2), 0) == ZLA_WERSJA);
        CHECK(call2(sizeof(q2), 2, 1) == ZLY_ARGUMENT);
        for (uint64_t badsz : std::initializer_list<uint64_t>{0ULL, 96ULL, 319ULL, 321ULL, UINT64_MAX}) CHECK(call2(badsz, 2) == ZLY_BUFOR);
        g_mem_end--; CHECK(call2() == ZLY_BUFOR); g_mem_end++;
        g_write_end = g_mem_end - 1; CHECK(call2() == ZLY_BUFOR); g_write_end = UINTPTR_MAX;
        g_writable = false; CHECK(call2() == ZLY_BUFOR); g_writable = true;
        g_readable = false; CHECK(call2() == ZLY_BUFOR); g_readable = true;
        g_copy_in = false; CHECK(call2() == ZLY_BUFOR); g_copy_in = true;
        g_copy_out = false; CHECK(call2() == ZLY_BUFOR); g_copy_out = true;

        reset2(); q2.wersja = 1; CHECK(call2() == ZLA_WERSJA);
        reset2(); q2.rozmiar = 319; CHECK(call2() == ZLA_WERSJA);
        reset2(); q2.rezerwa = 1; CHECK(call2() == ZLY_ARGUMENT);
        reset2(); q2.pid = 0; CHECK(call2() == ZLY_ARGUMENT);
        reset2(); q2.pid = 16; CHECK(call2() == ZLY_ARGUMENT);
        reset2(); q2.generacja = 0; CHECK(call2() == ZLY_ARGUMENT);
        reset2(); q2.produkt.rezerwa3[23] = 1; CHECK(call2() == ZLY_ARGUMENT);
        reset2(); q2.generacja = 76; CHECK(call2() == NIEAKTUALNE);

        for (int st : {PROCES_PUSTY, PROCES_ZABLOKOWANY, PROCES_KONCZACY}) {
            tablica_procesow[2].stan = st;
            reset2(); CHECK(call2() == BRAK_CELU);
        }
        tablica_procesow[2].stan = PROCES_GOTOWY;

        /* Transport OK with failed verification zeroes authoritative fields (even if dirty input tried to sneak in!) */
        ProduktV2 dirty_fail = auth_role_prod;
        dirty_fail.identity_status = ID_NIEZGODNOSC_PODPISU;
        dirty_fail.signature_status = SIG_NIEZGODNY;
        tabela.zapisz_v2(2, 77, img_v2, dirty_fail);
        reset2(); CHECK(call2() == OK);
        CHECK(q2.produkt.identity_status == ID_NIEZGODNOSC_PODPISU && q2.produkt.signature_status == SIG_NIEZGODNY);
        CHECK(auth_fields_zero(q2.produkt));

        /* Sidecar cleanup + PID reuse */
        tabela.usun(2);
        reset2(); CHECK(call2() == BRAK_CELU);
        tabela.zapisz_v2(2, 77, img_v2, auth_role_prod);
        g_gens[2] = 78;
        reset2(); q2.generacja = 78; CHECK(call2() == BRAK_CELU);
        g_gens[2] = 77;

        /* 7. Benchmarks: 100 warm-up + 1000 samples (BWS 117 v1, v2, loader detached missing & authenticated). */
        tabela.zapisz_v2(2, 77, img_v2, auth_role_prod);
#ifndef BENCH_ENV_LABEL
#define BENCH_ENV_LABEL "host GCC13 -O1 ASan/UBSan/LSan, not guest or hardware"
#endif
#ifndef BENCH_OUT_NAME
#define BENCH_OUT_NAME "benchmark-5b3.json"
#endif
        std::ofstream bm(dir + "/" + BENCH_OUT_NAME);
        bm << "{\"environment\":\"" BENCH_ENV_LABEL "\",\"warmup\":100,\"samples\":1000,\"operations\":{\n";
        auto run_bench = [&](const char* name, const std::function<void()>& fn, bool last = false) {
            std::vector<uint64_t> ts;
            size_t max_heap = 0, max_alloc = 0;
            for (size_t i = 0; i < 1100; ++i) {
                T::reset(); g_io.buf_allocs = 0;
                auto t0 = std::chrono::steady_clock::now();
                fn();
                auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
                CHECK(T::live == 0 && g_io.buf_live == 0);
                if (i >= 100) {
                    ts.push_back(static_cast<uint64_t>(ns));
                    max_heap = std::max(max_heap, T::peak);
                    max_alloc = std::max(max_alloc, T::allocations);
                }
            }
            std::sort(ts.begin(), ts.end());
            bm << '"' << name << "\":{\"median_ns\":" << (ts[499] + ts[500]) / 2.0
               << ",\"p95_ns\":" << ts[949] << ",\"p99_ns\":" << ts[989]
               << ",\"max_ns\":" << ts.back() << ",\"crypto_peak_heap_bytes\":" << max_heap
               << ",\"crypto_allocations\":" << max_alloc << "}" << (last ? "\n" : ",\n");
        };
        run_bench("bws117_v1", [&]() {
            q1 = {1, sizeof(q1), 2, 0, 77, {}};
            g_mem_begin = uintptr_t(&q1); g_mem_end = g_mem_begin + sizeof(q1);
            CHECK(bws_tozsamosc_obrazu(caller, uint64_t(&q1), sizeof(q1), 1, 0) == OK);
        });
        run_bench("bws117_v2_authenticated", [&]() {
            reset2();
            CHECK(call2() == OK);
        });
        run_bench("loader_detached_missing", [&]() {
            g_io.next_rc = TozsamoscLoader::OdczytWynik::BrakPliku;
            auto p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
            CHECK(p.identity_status == ID_BRAK_DOKUMENTU);
        });
        run_bench("loader_detached_authenticated", [&]() {
            g_io.next_rc = TozsamoscLoader::OdczytWynik::Ok;
            g_io.next_data = valid;
            auto p = TozsamoscLoader::zweryfikuj_odlaczony("/app/gui.bur", img_v2, 0x3e, 1, test_trust, io);
            CHECK(p.identity_status == ID_UWIERZYTELNIONA);
        }, true);
        bm << "}}\n";
    }

    std::cout << "PASS Stage 5B.3 host integration: checks=" << g_checks
              << " live_crypto=" << T::live << " live_bufs=" << g_io.buf_live << "\n";
    return 0;
}
