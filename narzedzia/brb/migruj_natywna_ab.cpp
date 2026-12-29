// Host: przenosi starsza natywna instalacje BPR (jadro bez stalego obszaru, skrot_a w BRB.CFG) na uklad z aktualizacjami A/B.
// Pracuje wylacznie na NOWEJ kopii obrazu: zrodlo jest otwierane tylko do odczytu, plik docelowy nie moze istniec.
// Zmienia ESP (BPR, jadro A, BRB.CFG) i sektory stanu rozruchu LBA 2046/2047; partycja systemowa BSP2 pozostaje bajt w bajt.
//   migruj_natywna_ab <zrodlo.img> <nowy.img> <bprx64.efi> <system_operacyjny.bin>
#include "storage_format.h"
#include "aktualizacja_rozruch.h"
#include "../../jadro/gui/rozruch_natywny.h"
#include "../../jadro/gui/cel_instalacji.h"
#include "../../rozruch/brb/wspolne/sha256.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
using namespace Storage;
using Bajty = std::vector<uint8_t>;
void wypisz_log(const char*) {}

static const char* g_nowy = nullptr;                   // plik utworzony przez to uruchomienie: przy bledzie usuwany
[[noreturn]] static void blad(const std::string& s) { if (g_nowy) unlink(g_nowy); std::fprintf(stderr, "BLAD: %s\n", s.c_str()); std::exit(2); }
static Bajty plik(const char* s) { std::ifstream f(s, std::ios::binary); if (!f) blad(std::string("brak pliku ") + s); return Bajty((std::istreambuf_iterator<char>(f)), {}); }
static int g_fd = -1;
static bool rd(void*, uint64_t s, uint32_t n, void* b) { return pread(g_fd, b, size_t(n) * 512, off_t(s * 512)) == ssize_t(size_t(n) * 512); }
static bool wr(void*, uint64_t s, uint32_t n, const void* b) { return pwrite(g_fd, b, size_t(n) * 512, off_t(s * 512)) == ssize_t(size_t(n) * 512); }
static bool fl(void*) { return fsync(g_fd) == 0; }

static void kopiuj(int z, int d, off_t n) {            // z zachowaniem dziur
    Bajty b(1 << 20);
    for (off_t p = 0; p < n;) {
        const off_t dane = lseek(z, p, SEEK_DATA);
        if (dane < 0 || dane >= n) break;
        off_t k = lseek(z, dane, SEEK_HOLE);
        if (k < 0) blad("odczyt zrodla");
        for (p = dane; p < k;) {
            const ssize_t r = pread(z, b.data(), size_t(std::min<off_t>(k - p, off_t(b.size()))), p);
            if (r <= 0 || pwrite(d, b.data(), size_t(r), p) != r) blad("kopiowanie obrazu");
            p += r;
        }
    }
    if (ftruncate(d, n)) blad("rozmiar kopii");
}

int main(int c, char** v) {
    if (c != 5) { std::fprintf(stderr, "uzycie: <zrodlo.img> <nowy.img> <bprx64.efi> <system_operacyjny.bin>\n"); return 1; }
    const Bajty bpr = plik(v[3]), jadro = plik(v[4]);
    if (!InstalacjaCel::efi_poprawny({bpr.data(), uint32_t(bpr.size())}) || !InstalacjaCel::elf_poprawny({jadro.data(), uint32_t(jadro.size())}))
        blad("BPR albo jadro ma niepoprawny format");
    const int z = open(v[1], O_RDONLY | O_NOFOLLOW);
    struct stat st{};
    if (z < 0 || fstat(z, &st) || !S_ISREG(st.st_mode) || st.st_size % 512) blad("zrodlo nie jest zwyklym plikiem obrazu (urzadzenia sa odrzucane)");
    g_fd = z;
    Device d{nullptr, uint64_t(st.st_size) / 512, 512, false, rd, wr, fl};
    static Table t;
    Partition esp{}, bsp{};
    auto partycje = [&] {
        if (!gpt_read(&d, &t)) blad("niepoprawne GPT");
        for (uint32_t i = 0; i < t.count; ++i) {
            if (equal(t.entries[i].type, EspType, 16)) esp = {&d, t.entries[i].start, t.entries[i].count};
            if (equal(t.entries[i].type, BspType, 16)) bsp = {&d, t.entries[i].start, t.entries[i].count};
        }
    };
    partycje();
    bursztyn_rozruch_stan s{};
    if (!esp.device || !bsp.device || !complete(bsp, t.uuid) || !rozruch_weryfikuj_uklad_dysku(&d)) blad("to nie jest ukonczona instalacja Bursztyn OS");
    if (!esp_natywny(esp)) blad("dysk nie jest uruchamiany przez BPR (instalacja GRUB pozostaje przy swoim sposobie aktualizacji)");
    if (esp_natywny_ab(esp, 0) || esp_natywny_ab(esp, 1)) blad("dysk ma juz uklad A/B, migracja niepotrzebna");
    if (!rozruch_odczytaj_sektory(&d, &s) || s.slot_potwierdzony != BURSZTYN_SLOT_A || s.slot_oczekujacy != BURSZTYN_SLOT_NIEZNANY)
        blad("stan rozruchu inny niz potwierdzony slot A bez oczekujacej aktualizacji");

    const int n = open(v[2], O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (n < 0) blad("plik docelowy istnieje albo nie mozna go utworzyc");
    g_nowy = v[2];
    kopiuj(z, n, st.st_size);
    g_fd = n;
    d = Device{nullptr, uint64_t(st.st_size) / 512, 512, true, rd, wr, fl};
    partycje();
    static char cfg[RozruchNatywny::KONFIGURACJA_MAKS];
    uint8_t ge[16], gb[16];
    for (uint32_t i = 0; i < t.count; ++i) std::memcpy(equal(t.entries[i].type, EspType, 16) ? ge : gb, t.entries[i].uuid, 16);
    const uint32_t dl = RozruchNatywny::konfiguracja(t.uuid, ge, gb, cfg, sizeof(cfg));
    const BootFile fb{bpr.data(), uint32_t(bpr.size())}, fj{jadro.data(), uint32_t(jadro.size())}, fc{reinterpret_cast<uint8_t*>(cfg), dl};
    static FatInstallState f;
    static EspKontrola k;
    if (!dl || !fat_install_start_natywny(esp, fb, fj, fc, &f)) blad("plan ESP");
    while (!f.complete) if (!fat_install_step(&f)) blad("zapis ESP");
    s.generacja += 1;
    brb::sha256(jadro.data(), jadro.size(), s.sha256_jadro_a);
    rozruch_podpisz_rekord(&s);
    if (!rozruch_zapisz_sektory(&d, &s)) blad("zapis stanu rozruchu");
    if (!esp_kontrola_start(esp, fb, fj, fc, &k)) blad("kontrola ESP");
    while (!k.complete) if (!esp_kontrola_step(&k)) blad("kontrola ESP");
    if (!esp_natywny_ab(esp, 0) || fsync(n)) blad("kontrola ukladu A/B");
    std::printf("OK migracja: %s; BSP2 bez zmian, zrodlo nietkniete\n", v[2]);
    return 0;
}
