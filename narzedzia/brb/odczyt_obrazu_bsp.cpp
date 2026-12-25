// Host: odczyt plikow z partycji BSP2 surowego obrazu dysku (proba instalatora), produkcyjnym psf.cpp.
// Obraz jest otwierany TYLKO DO ODCZYTU i mapowany prywatnie: ewentualny zapis PSF zostaje w pamieci procesu.
//   odczyt_obrazu_bsp <obraz.img> <katalog wyjsciowy> <sciezka BSP2>...
// Wynik: jeden wiersz "TAK|BRAK<TAB>rozmiar<TAB>sciezka" na plik; tresc trafia do <katalog>/<nazwa pliku>.
#include "psf.h"
#include "storage_format.h"
#include "sterowniki/czas/zegar-rtc.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

void* kmalloc(size_t n) { return std::malloc(n); }
void kfree(void* p) { std::free(p); }
void wypisz_log(const char*) {}
bool pobierz_czas_rtc_bezpiecznie(czas_rtc*) { return false; }
bool blokowy_zapis_instalatora() { return false; }

static uint8_t* g_mapa;
static uint64_t g_sektory;
static bool rd(void*, uint64_t s, uint32_t n, void* b) { if (!Storage::range(s, n, g_sektory)) return false; std::memcpy(b, g_mapa + s * 512, size_t(n) * 512); return true; }
static bool wr(void*, uint64_t s, uint32_t n, const void* b) { if (!Storage::range(s, n, g_sektory)) return false; std::memcpy(g_mapa + s * 512, b, size_t(n) * 512); return true; }
static bool fl(void*) { return true; }

static int blad(const char* s) { std::fprintf(stderr, "odczyt_obrazu_bsp: %s\n", s); return 1; }
int main(int c, char** v) {
    if (c < 4) return blad("uzycie: <obraz> <katalog> <sciezka>...");
    const int fd = open(v[1], O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st{};
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < (1 << 20)) return blad("obraz nie jest zwyklym plikiem dysku");
    void* m = mmap(nullptr, size_t(st.st_size), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_NORESERVE, fd, 0);
    if (m == MAP_FAILED) return blad("mmap");
    g_mapa = static_cast<uint8_t*>(m); g_sektory = uint64_t(st.st_size) / 512;
    static Storage::Device dysk{nullptr, g_sektory, 512, true, rd, wr, fl};
    static Storage::Table t;
    if (!Storage::gpt_read(&dysk, &t)) return blad("brak poprawnej tablicy GPT");
    static Storage::Partition p{};
    for (uint32_t i = 0; i < t.count && !p.device; ++i)
        if (Storage::equal(t.entries[i].type, Storage::BspType, 16)) p = {&dysk, t.entries[i].start, t.entries[i].count};
    if (!p.device || !Storage::complete(p, t.uuid)) return blad("partycja BSP2 bez znacznika ukonczonej instalacji");
    static std::vector<uint8_t> ram(128u << 20);
    psf_ustaw_partycje(&p); inicjalizuj_psf(ram.data(), uint32_t(ram.size()));
    if (!psf_czy_gotowy() || !psf_urzadzenie_trwale() || !psf_weryfikuj_dysk()) return blad("BSP2 nie przechodzi weryfikacji");
    int zle = 0;
    for (int i = 3; i < c; ++i) {
        psf_metadane d{}; std::vector<char> b; uint32_t n = 0;
        bool ok = pobierz_metadane_tworu(v[i], &d) && d.typ == TYP_PLIK && d.rozmiar <= (64u << 20);
        if (ok) { b.resize(size_t(d.rozmiar) + 1); ok = !d.rozmiar || (czytaj_fragment_pliku(v[i], 0, b.data(), uint32_t(d.rozmiar), &n) && n == d.rozmiar); }
        if (ok) {
            const std::string w = std::string(v[2]) + "/" + (std::strrchr(v[i], '/') ? std::strrchr(v[i], '/') + 1 : v[i]);
            FILE* f = std::fopen(w.c_str(), "wbx"); ok = f && std::fwrite(b.data(), 1, n, f) == n; if (f) ok = !std::fclose(f) && ok;
        }
        std::printf("%s\t%u\t%s\n", ok ? "TAK" : "BRAK", ok ? n : 0, v[i]); zle += !ok;
    }
    return zle ? 2 : 0;
}
