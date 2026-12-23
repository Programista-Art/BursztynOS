// Faza 4C-D: przenoszenie tworow PSF (psf_przenies_twor_wynik) po przeniesieniu migawek wezlow (2 x 4 KiB)
// ze stosu na sterte jadra. Prawdziwy psf.cpp (BURSZTYN_PSF_HOST_TEST), RAM-dysk w pamieci hosta.
// Sprawdza: sukces, bledy walidacji, wycofanie na etapach 1-3 (stan wezlow bajt w bajt), odmowe przy braku
// pamieci na migawki (fail-closed, bez zmian), brak wycieku (ASan) i zwolnienie blokady.
#include "../jadro/fs/psf.cpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static unsigned checks = 0, scenarios = 0, alokacje = 0, zwolnienia = 0;
static bool odmow_alokacji = false;
void* kmalloc(size_t n) { if (odmow_alokacji) return nullptr; ++alokacje; return std::malloc(n); }
void kfree(void* p) { if (p) { ++zwolnienia; std::free(p); } }
void wypisz_log(const char*) {}
bool pobierz_czas_rtc_bezpiecznie(czas_rtc*) { return false; }
bool blokowy_zapis_instalatora() { return false; }
bool instalator_system_zainstalowany() { return false; }
Storage::Device* blokowy_dysk_systemowy() { return nullptr; }
bool blokowy_esp_systemowy(Storage::Partition*) { return false; }
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); std::abort(); } } while (0)

struct Ram {
    static constexpr size_t bytes = 16 * 1024 * 1024;
    std::vector<uint8_t> area;
    Ram() : area(bytes, 0) {
        ++scenarios; psf_ustaw_partycje(nullptr); psf_wlacz_translacje_slotow(false);
        inicjalizuj_psf(area.data(), bytes);
        CHECK(psf_czy_gotowy());
        CHECK(utworz_katalog("/a")); CHECK(utworz_katalog("/b")); CHECK(utworz_katalog("/a/pod"));
        CHECK(utworz_plik("/a/x"));
    }
    ~Ram() { CHECK(!psf_test_lock_held()); psf_test_move_failure(0); odmow_alokacji = false; }
};

static uint64_t id(const char* p) { return rozwiaz_sciezke(p, nullptr, false); }

struct Stan {   // migawka do porownania po wycofaniu
    wezel_indeksowy a{}, b{};
    bool x_w_a = false, x_w_b = false;
    static Stan teraz() {
        Stan s; std::memcpy(&s.a, pobierz_wezel(id("/a")), sizeof(s.a)); std::memcpy(&s.b, pobierz_wezel(id("/b")), sizeof(s.b));
        s.x_w_a = id("/a/x") != 0; s.x_w_b = id("/b/x") != 0; return s;
    }
    bool rowny(const Stan& o) const {
        return !std::memcmp(&a, &o.a, sizeof(a)) && !std::memcmp(&b, &o.b, sizeof(b)) && x_w_a == o.x_w_a && x_w_b == o.x_w_b;
    }
};

int main() {
    {   Ram r; const unsigned z0 = zwolnienia, a0 = alokacje;
        CHECK(psf_przenies_twor_wynik("/a/x", "/b") == PSF_MOVE_OK);
        CHECK(id("/a/x") == 0); CHECK(id("/b/x") != 0);
        CHECK(alokacje - a0 == zwolnienia - z0);   // migawka zwolniona
        CHECK(psf_przenies_twor_wynik("/b/x", "/b") == PSF_MOVE_OK);   // ten sam rodzic: bezpieczny no-op
    }
    {   Ram r;
        CHECK(psf_przenies_twor_wynik("/a", "/a/pod") == PSF_MOVE_SELF_DESCENDANT);
        CHECK(psf_przenies_twor_wynik("/brak", "/b") == PSF_MOVE_MISSING_SOURCE);
        CHECK(psf_przenies_twor_wynik("/", "/b") == PSF_MOVE_ROOT);
        CHECK(psf_przenies_twor_wynik("/a/x", "/brak") == PSF_MOVE_BAD_DESTINATION);
        CHECK(utworz_plik("/b/x")); CHECK(psf_przenies_twor_wynik("/a/x", "/b") == PSF_MOVE_COLLISION);
    }
    for (unsigned etap = 1; etap <= 3; ++etap) {
        Ram r; const Stan przed = Stan::teraz(); const unsigned z0 = zwolnienia, a0 = alokacje;
        psf_test_move_failure(etap);
        const auto w = psf_przenies_twor_wynik("/a/x", "/b");
        CHECK(w == (etap == 3 ? PSF_MOVE_COMMIT_FAILED : PSF_MOVE_PREPARE_FAILED));
        psf_test_move_failure(0);
        CHECK(Stan::teraz().rowny(przed));          // wycofanie z migawek na stercie: wezly bajt w bajt
        CHECK(alokacje - a0 == zwolnienia - z0);
        CHECK(psf_przenies_twor_wynik("/a/x", "/b") == PSF_MOVE_OK);   // po wycofaniu operacja nadal mozliwa
    }
    {   Ram r; const Stan przed = Stan::teraz();
        odmow_alokacji = true;
        CHECK(psf_przenies_twor_wynik("/a/x", "/b") == PSF_MOVE_PREPARE_FAILED);   // fail-closed
        odmow_alokacji = false;
        CHECK(Stan::teraz().rowny(przed)); CHECK(!psf_test_lock_held());
    }
    std::printf("PSF przenoszenie (4C-D, migawki na stercie): %u checks PASS, %u scenarios, ASan/UBSan\n", checks, scenarios);
    return 0;
}
