// Faza 8-R0: hostowy odczyt pliku z woluminu BSP2 (PSF) w surowej KOPII obrazu dysku - produkcyjny kod
// jadro/fs/psf.cpp (jak installer-unit-test), urzadzenie TYLKO DO ODCZYTU: kazda proba zapisu konczy program bledem.
// Uzycie: czytaj-psf-8r0 OBRAZ.raw START_LBA LICZBA_SEKTOROW SCIEZKA_PSF
// Wypisuje: rozmiar, SHA-256 (jesli dostepny sha256sum - po stronie skryptu) i tresc (do 4 KiB) na stdout.
#include "storage_format.h"
#include "psf.h"
#include "../../sterowniki/czas/zegar-rtc.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

void* kmalloc(size_t n) { return std::malloc(n); }
void kfree(void* p) { std::free(p); }
void wypisz_log(const char*) {}
bool pobierz_czas_rtc_bezpiecznie(czas_rtc*) { return false; }
bool blokowy_zapis_instalatora() { return false; }

static FILE* g_obraz = nullptr;
static unsigned long g_zapisy = 0;

static bool czytaj(void*, uint64_t lba, uint32_t n, void* bufor) {
    if (std::fseek(g_obraz, long(lba * 512), SEEK_SET) != 0) return false;
    return std::fread(bufor, 512, n, g_obraz) == n;
}
static bool zapisz(void*, uint64_t lba, uint32_t n, const void*) {
    ++g_zapisy;
    std::fprintf(stderr, "ODMOWA: proba zapisu LBA %llu (%u sektorow) - urzadzenie tylko do odczytu\n",
                 static_cast<unsigned long long>(lba), n);
    return false;
}
static bool oproznij(void*) { return true; }

int main(int argc, char** argv) {
    if (argc != 5) { std::fprintf(stderr, "uzycie: %s OBRAZ START LICZBA SCIEZKA\n", argv[0]); return 2; }
    g_obraz = std::fopen(argv[1], "rb");
    if (!g_obraz) { std::perror("obraz"); return 2; }
    std::fseek(g_obraz, 0, SEEK_END);
    const uint64_t sektory = uint64_t(std::ftell(g_obraz)) / 512;
    const uint64_t start = std::strtoull(argv[2], nullptr, 10), liczba = std::strtoull(argv[3], nullptr, 10);
    if (!liczba || start + liczba > sektory) { std::fprintf(stderr, "zakres poza obrazem\n"); return 2; }
    static Storage::Device dysk(nullptr, sektory, 512, false, czytaj, zapisz, oproznij);
    Storage::Partition bsp{&dysk, start, liczba};
    std::vector<uint8_t> ram(32u * 1024 * 1024);
    psf_ustaw_partycje(&bsp);
    inicjalizuj_psf(ram.data(), ram.size());
    if (!psf_czy_gotowy()) { std::fprintf(stderr, "PSF nie zamontowany\n"); return 1; }
    std::vector<char> b(4096);
    uint32_t odczytane = 0;
    if (!czytaj_fragment_pliku(argv[4], 0, b.data(), uint32_t(b.size()), &odczytane)) {
        std::printf("BRAK PLIKU %s\n", argv[4]);
        return 1;
    }
    std::printf("PLIK %s ROZMIAR_ODCZYTANY %u ZAPISY_PROBOWANE %lu\n", argv[4], odczytane, g_zapisy);
    std::fwrite(b.data(), 1, odczytane, stdout);
    std::printf("\nKONIEC\n");
    return g_zapisy ? 3 : 0;
}
