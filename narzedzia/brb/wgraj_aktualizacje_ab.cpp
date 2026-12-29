// Host, tylko do proby recznej A/B: zapisuje podpisany wykaz i pakiet na wylaczonym dysku testowym, w /aktualizacje.
// Montowanie i zapis wykonuje produkcyjny PSF jadra; sloty, ESP i stan rozruchu nie sa zmieniane.
//   wgraj_aktualizacje_ab <obraz.img> <wykaz> <bursztyn-X.Y.Z.akt>
//   wgraj_aktualizacje_ab sprawdz <obraz.img> [<wykaz> <bursztyn-X.Y.Z.akt>]
// "sprawdz" otwiera obraz tylko do odczytu (zapisy przy montowaniu zostaja w pamieci) i wypisuje, co system znajdzie pod
// sciezkami z aktualizacja.h. Z wykazem i pakietem: kod 0 tylko wtedy, gdy oba pliki leza tam bajt w bajt.
#include "aktualizacja.h"
#include "storage_format.h"
#include "psf.h"
#include "psf_bootstrap.h"
#include "../../sterowniki/czas/zegar-rtc.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>
using namespace Storage;
using Bajty = std::vector<char>;
void* kmalloc(size_t n) { return std::malloc(n); }
void kfree(void* p) { std::free(p); }
void wypisz_log(const char*) {}
bool pobierz_czas_rtc_bezpiecznie(czas_rtc*) { return false; }
bool blokowy_zapis_instalatora() { return false; }

[[noreturn]] static void blad(const std::string& s) { std::fprintf(stderr, "BLAD: %s\n", s.c_str()); std::exit(2); }
static Bajty plik(const char* s) { std::ifstream f(s, std::ios::binary); Bajty b((std::istreambuf_iterator<char>(f)), {}); if (b.empty()) blad(std::string("brak pliku ") + s); return b; }
static int g_fd = -1;
static bool g_odczyt = false;
static std::map<uint64_t, std::array<char, 512>> g_nakladka;     // tryb "sprawdz": sektory zmienione tylko w pamieci
static bool rd(void*, uint64_t s, uint32_t n, void* b) {
    if (pread(g_fd, b, size_t(n) * 512, off_t(s * 512)) != ssize_t(size_t(n) * 512)) return false;
    for (auto i = g_nakladka.lower_bound(s); i != g_nakladka.end() && i->first < s + n; ++i) std::memcpy(static_cast<char*>(b) + (i->first - s) * 512, i->second.data(), 512);
    return true;
}
static bool wr(void*, uint64_t s, uint32_t n, const void* b) {
    if (!g_odczyt) return pwrite(g_fd, b, size_t(n) * 512, off_t(s * 512)) == ssize_t(size_t(n) * 512);
    for (uint32_t i = 0; i < n; ++i) std::memcpy(g_nakladka[s + i].data(), static_cast<const char*>(b) + size_t(i) * 512, 512);
    return true;
}
static bool fl(void*) { return g_odczyt || fsync(g_fd) == 0; }
static std::vector<uint8_t> g_ram(128u << 20);

static void zapisz(const std::string& cel, const Bajty& d) {
    (void)usun_twor(cel.c_str());
    if (!utworz_plik(cel.c_str())) blad("utworzenie " + cel);
    for (size_t o = 0; o < d.size(); o += 1u << 20)
        if (!zapisz_fragment_pliku(cel.c_str(), o, d.data() + o, uint32_t(std::min<size_t>(d.size() - o, 1u << 20)))) blad("zapis " + cel);
    if (!psf_flush_cache() || !psf_porzuc_czyste_bloki_cache()) blad("trwaly zapis " + cel);
    Bajty k(d.size());
    uint32_t n = 0;
    if (rozmiar_pliku(cel.c_str()) != d.size() || !czytaj_fragment_pliku(cel.c_str(), 0, k.data(), uint32_t(k.size()), &n) || n != k.size() || k != d) blad("odczyt kontrolny " + cel);
}

static bool rowny(const std::string& cel, const Bajty& d) {
    Bajty k(d.size());
    uint32_t n = 0;
    return rozmiar_pliku(cel.c_str()) == d.size() && czytaj_fragment_pliku(cel.c_str(), 0, k.data(), uint32_t(k.size()), &n) && n == k.size() && k == d;
}
static int sprawdz(const std::string& sciezka_pakietu, const Bajty& wykaz, const Bajty& pakiet) {
    std::vector<char> lista(65536);
    const bool katalog = czy_katalog_istnieje(AKT_SCIEZKA_KATALOG);
    std::printf("%s: %s\n", AKT_SCIEZKA_KATALOG, katalog ? "katalog istnieje" : "BRAK KATALOGU");
    if (katalog && wylistuj_katalog(AKT_SCIEZKA_KATALOG, lista.data(), uint32_t(lista.size()))) std::printf("%s\n", lista.data());
    std::printf("%s: %u B\n%s: %u B\n", AKT_SCIEZKA_WYKAZ, rozmiar_pliku(AKT_SCIEZKA_WYKAZ), AKT_SCIEZKA_POBIERANIE_TMP, rozmiar_pliku(AKT_SCIEZKA_POBIERANIE_TMP));
    if (wykaz.empty()) return 0;
    const bool a = rowny(AKT_SCIEZKA_WYKAZ, wykaz), b = rowny(sciezka_pakietu, pakiet);
    std::printf("wykaz %s, %s %s\n", a ? "zgodny" : "BRAK LUB INNY", sciezka_pakietu.c_str(), b ? "zgodny" : "BRAK LUB INNY");
    return a && b ? 0 : 3;
}

int main(int c, char** v) {
    if (c > 1 && !std::strcmp(v[1], "sprawdz")) { g_odczyt = true; --c; ++v; }
    if (c != 4 && !(g_odczyt && c == 2)) { std::fprintf(stderr, "uzycie: [sprawdz] <obraz.img> <wykaz> <bursztyn-X.Y.Z.akt>\n"); return 1; }
    const Bajty wykaz = c == 4 ? plik(v[2]) : Bajty(), pakiet = c == 4 ? plik(v[3]) : Bajty();
    const std::string sciezka = c == 4 ? v[3] : "", cel_pakietu = std::string(AKT_SCIEZKA_KATALOG "/") + sciezka.substr(sciezka.rfind('/') + 1);
    struct stat st{};
    g_fd = open(v[1], (g_odczyt ? O_RDONLY : O_RDWR) | O_NOFOLLOW);
    if (g_fd < 0 || fstat(g_fd, &st) || !S_ISREG(st.st_mode) || st.st_size % 512) blad("dysk nie jest zwyklym plikiem obrazu");
    Device d{nullptr, uint64_t(st.st_size) / 512, 512, true, rd, wr, fl};
    static Table t;
    if (!gpt_read(&d, &t)) blad("niepoprawne GPT");
    Partition bsp{};
    for (uint32_t i = 0; i < t.count; ++i) if (equal(t.entries[i].type, BspType, 16)) { if (bsp.device) blad("kilka partycji BSP2"); bsp = {&d, t.entries[i].start, t.entries[i].count}; }
    if (!bsp.device || !complete(bsp, t.uuid)) blad("brak ukonczonej instalacji");
    psf_ustaw_partycje(&bsp);
    inicjalizuj_psf(g_ram.data(), uint32_t(g_ram.size()));
    if (!psf_czy_gotowy() || !psf_urzadzenie_trwale() || !psf_weryfikuj_dysk()) blad("BSP2 odrzucona przy montowaniu");
    psf_wlacz_translacje_slotow(false);
    if (g_odczyt) return sprawdz(cel_pakietu, wykaz, pakiet);
    if (!zapewnij_katalog(AKT_SCIEZKA_KATALOG)) blad("katalog " AKT_SCIEZKA_KATALOG);
    (void)usun_twor(AKT_SCIEZKA_POBIERANIE_TMP);
    zapisz(cel_pakietu, pakiet);
    zapisz(AKT_SCIEZKA_WYKAZ, wykaz);
    std::printf("OK wgrano %s (%zu B) i %s; BSP2 poprawna\n", cel_pakietu.c_str(), pakiet.size(), AKT_SCIEZKA_WYKAZ);
    return 0;
}
