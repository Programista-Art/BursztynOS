// Host: pelny przebieg instalatora na produkcyjnym kodzie: instalator.cpp (maszyna stanow), blokowy.cpp (filtr zapisu),
// tapety.cpp, psf.cpp, storage_format.cpp oraz fragmenty kernel.cpp wyciagniete przez test_instalator_przebieg.py.
// Sprzet to jednorazowy plik; kazdy scenariusz dziala w osobnym procesie. To test hosta, a nie instalacja w maszynie.
//   test_instalator_przebieg <manifest.tsv> <isodir> <program.bin.bz> <katalog> <czesc 0..6>
#include "jadro/gui/plan_instalacji.h"
#include "jadro/gui/cel_instalacji.h"
#include "blob_skompresowany.h"
#include "ekran_format.h"
#include "galeria_pak.h"
#include "galeria_kopiowanie.h"
#include "pamiec.h"
#include "instalator.h"
#include "tapety.h"
#include "blokowy.h"
#include "scheduler.h"
#include "grafika.h"
#include "sterowniki/usb/xhci.h"
#include "../sterowniki/czas/zegar-rtc.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "sha256_host.inc"

namespace IP = InstalacjaPlikow;
using Bajty = std::vector<uint8_t>;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s [%s] blad=%s\n", __FILE__, __LINE__, #x, g_opis.c_str(), g_o.blad); std::exit(1); } } while (0)
static unsigned checks = 0;
static std::string g_opis, g_kat;
static InstalatorOdpowiedz g_o{};

// --- otoczenie jadra ---
static std::set<void*> g_zywe;
static long g_blad_przydzialu = -1, g_przydzialy = 0;
static size_t g_stale = 0;
static std::vector<std::string> g_logi;
void* kmalloc(size_t n) { if (g_przydzialy++ == g_blad_przydzialu) return nullptr; void* p = std::malloc(n); std::memset(p, 0xA7, n); g_zywe.insert(p); return p; }
void kfree(void* p) { if (!p) return; CHECK(g_zywe.erase(p) == 1); std::free(p); }
void wypisz_log(const char* s) { g_logi.push_back(s); }
void klog_serial(const char* s) { g_logi.push_back(s); }
void klog_serial(const char* s, uint32_t) { g_logi.push_back(s); }
bool pobierz_czas_rtc_bezpiecznie(czas_rtc*) { return false; }
bool hpet_dostepny() { return true; }
uint64_t czas_monotoniczny_ns() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return uint64_t(t.tv_sec) * 1000000000ull + uint64_t(t.tv_nsec); }
uint64_t czas_monotoniczny_us() { return czas_monotoniczny_ns() / 1000; }
uint64_t g_multiboot_info_ptr = 0;
void powitanie_punkt_startu() {}
void aktualizacja_przygotuj_system_plikow() {}
void OdblokujZakres(uint64_t, uint64_t) {}
extern "C" bool podpis_sha256(const uint8_t* d, uint64_t n, uint8_t w[32]) { sha256_host(d, n, w); return true; }
static bool g_tozsamosc = true;
extern "C" bool tozsamosc_systemowa_zweryfikuj(const char*, const uint8_t*, uint64_t) { return g_tozsamosc; }
struct NaglowekBur { uint8_t b[64]; };
static void utworz_drabine_katalogow() {}
static void instaluj_wbudowane_programy();
[[maybe_unused]] static void importuj_modul_test8k(uint64_t) {}
#include "przebieg_jadro.inc"
// Atrapy sprzetu i planisty: instalator czyta z nich tylko liczniki diagnostyczne i rozmiar ekranu.
proces_t tablica_procesow[MAKS_PROCESOW] = {};
uint64_t scheduler_liczba_irq_timera() { return 0; }
uint64_t scheduler_liczba_przelaczen() { return 0; }
bool xhci_dostepny() { return false; }
const MozliwosciEkranu& grafika_mozliwosci_ekranu() { static MozliwosciEkranu m{}; return m; }

struct Plik { std::string sciezka; Bajty dane; bool skompresowany; };
static std::vector<Plik> g_lista;
static void instaluj_wbudowane_programy() {
    for (const auto& p : g_lista) {
        if (p.skompresowany) (void)zapisz_blob_bur(p.sciezka.c_str(), p.dane.data(), p.dane.data() + p.dane.size());
        else (void)zapisz_plik_od_nowa(p.sciezka.c_str(), reinterpret_cast<const char*>(p.dane.data()), uint32_t(p.dane.size()));
    }
    ekran_aplikacja_instalacja_ok = tapety_aplikacja_instalacja_ok = true;
}
static Bajty wczytaj(const std::string& p) { std::ifstream f(p, std::ios::binary); if (!f.good()) { std::fprintf(stderr, "brak %s\n", p.c_str()); std::exit(1); }
    return Bajty((std::istreambuf_iterator<char>(f)), {}); }

// --- sprzet ---
struct Sprzet { int fd = -1; Storage::Device dev; uint64_t zapisy = 0; bool blad_rewalidacji = false; } g_s;
static BlockError s_czytaj(BlockDevice*, uint64_t s, uint32_t n, void* b) { return pread(g_s.fd, b, size_t(n) * 512, off_t(s * 512)) == ssize_t(size_t(n) * 512) ? BlockError::Ok : BlockError::IOError; }
static BlockError s_pisz(BlockDevice*, uint64_t s, uint32_t n, const void* b) { ++g_s.zapisy;
    return pwrite(g_s.fd, b, size_t(n) * 512, off_t(s * 512)) == ssize_t(size_t(n) * 512) ? BlockError::Ok : BlockError::IOError; }
static BlockError s_flush(BlockDevice*) { return BlockError::Ok; }
static BlockError s_rewaliduj(BlockDevice*) { return g_s.blad_rewalidacji ? BlockError::DeviceUnavailable : BlockError::Ok; }
static const BlockOperations g_ops = {s_czytaj, s_pisz, s_flush, s_rewaliduj};
static std::string g_obraz;
static void podlacz(uint64_t bsp_mib) {
    g_obraz = g_kat + "/przebieg-" + std::to_string(getpid()) + ".img";
    g_s.fd = open(g_obraz.c_str(), O_RDWR | O_CREAT | O_EXCL, 0644); CHECK(g_s.fd >= 0);
    if (const char* zachowaj = std::getenv("PRZEBIEG_OBRAZ")) CHECK(std::rename(g_obraz.c_str(), zachowaj) == 0);
    else ::unlink(g_obraz.c_str());                                  // plik znika sam po zakonczeniu procesu
    const uint64_t sektory = (1 + 512 + bsp_mib) * 2048 + 33;
    CHECK(ftruncate(g_s.fd, off_t(sektory * 512)) == 0);
    auto& d = g_s.dev; d = {}; d.ops = &g_ops; d.total_sectors = sektory; d.logical_sector_size = 512; d.physical_sector_size = 4096;
    d.max_transfer_sectors = 128; d.device_type = BlockDeviceType::VirtIO; d.licz_io = true;
    std::strcpy(d.model, "Dysk testowy"); std::strcpy(d.serial, "TEST-0001"); d.sync_state();
    blokowy_inicjalizuj(); CHECK(blokowy_zarejestruj_dysk(&d));
}

// --- moduly rozruchowe (Multiboot2, ponizej 4 GiB jak w jadrze) ---
struct Modul { std::string nazwa; uint8_t* p; uint32_t n; };
static std::vector<Modul> g_moduly;
static uint8_t* nisko(size_t n) { void* p = mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0); CHECK(p != MAP_FAILED); return static_cast<uint8_t*>(p); }
static void modul(const char* nazwa, const Bajty& d) { uint8_t* p = nisko(d.size()); std::memcpy(p, d.data(), d.size()); g_moduly.push_back({nazwa, p, uint32_t(d.size())}); }
static Modul& znajdz(const char* n) { for (auto& m : g_moduly) if (m.nazwa == n) return m; std::abort(); }
static void rozruch() {
    static uint8_t* mbi = nisko(8192); std::memset(mbi, 0, 8192);
    uint32_t o = 8; auto u32 = [&](uint32_t i, uint32_t v) { std::memcpy(mbi + i, &v, 4); };
    auto tag = [&](uint32_t typ, const Bajty& d) { u32(o, typ); u32(o + 4, uint32_t(8 + d.size())); if (!d.empty()) std::memcpy(mbi + o + 8, d.data(), d.size()); o = (o + 8 + uint32_t(d.size()) + 7) & ~7u; };
    auto tekst = [](Bajty b, const std::string& s) { b.insert(b.end(), s.begin(), s.end()); b.push_back(0); return b; };
    tag(1, tekst({}, "bursztyn.install=1")); tag(12, Bajty(8));
    for (const auto& m : g_moduly) { Bajty b(8); const uint32_t a = uint32_t(uintptr_t(m.p)), k = a + m.n; std::memcpy(b.data(), &a, 4); std::memcpy(b.data() + 4, &k, 4); tag(3, tekst(b, m.nazwa)); }
    tag(0, {}); u32(0, o);
    g_multiboot_info_ptr = uint64_t(uintptr_t(mbi)); instalator_boot(g_multiboot_info_ptr); instalator_autoryzuj(1);
}

// --- klient instalatora ---
static uint32_t op(uint32_t operacja) {
    proces_t p{}; p.pid = 1; p.poziom_zaufania = PZB_ZAUFANE; p.uprawnienia = PRAWO_SYSTEM_CONFIG; InstalatorZadanie z{}; z.wersja = 1; z.operacja = operacja; z.token = g_o.token; z.zgoda_zrodlo = 1;
    std::strcpy(z.potwierdzenie, "BURSZTYN"); CHECK(instalator_obsluz(p, z, &g_o)); return g_o.status;
}
static bool log_ma(const char* s) { for (const auto& l : g_logi) if (l.find(s) != std::string::npos) return true; return false; }
static uint64_t z_logu(const char* klucz) { for (const auto& l : g_logi) if (l.find("[INSTALL] PLAN OK") == 0) return std::strtoull(l.c_str() + l.find(klucz) + std::strlen(klucz), nullptr, 10); return 0; }
static const char* GOTOWE_ZRODLA = "[INSTALL] SOURCES OK, TARGET OK";
// Kroki do konca kontroli zrodel; false = instalator przerwal.
static bool do_kontroli() {
    uint32_t poprzednie = 0; char b[512]{};
    while (!log_ma(GOTOWE_ZRODLA)) {
        CHECK(blokowy_dysk(0)->write(5, 1, b) != BlockError::Ok && g_s.zapisy == 0);   // filtr zamkniety takze w trakcie kontroli
        if (op(INST_KROK) || g_o.etap == INST_BLAD) return false;
        CHECK(g_o.procent == 0 && g_o.wykonane >= (log_ma(GOTOWE_ZRODLA) ? 0 : poprzednie)); poprzednie = g_o.wykonane;
    }
    return true;
}
static void bez_zapisu(const char* fragment) {
    CHECK(g_s.zapisy == 0 && g_o.status != 0 && g_zywe.size() == g_stale && !log_ma("nieznany"));
    CHECK(std::strstr(g_o.blad, fragment));
    CHECK(op(INST_KROK) != 0 && g_s.zapisy == 0);                    // po odmowie kolejne kroki tez niczego nie zapisza
    std::string s = g_o.blad; for (auto& c : s) if (c == '\n') c = ' ';
    std::printf("odrzucone bez zapisu: %s: %s\n", g_opis.c_str(), s.c_str());
}
static void scenariusz(const std::string& opis, const std::function<void()>& f) {
    std::fflush(stdout);
    const pid_t p = fork();
    if (!p) { g_opis = opis; f(); std::fflush(stdout); std::exit(0); }
    int st = 0; waitpid(p, &st, 0); ++checks;
    if (!WIFEXITED(st) || WEXITSTATUS(st)) { std::fprintf(stderr, "FAIL scenariusz: %s\n", opis.c_str()); std::exit(1); }
}
static void podglad_ok(uint64_t mib) { podlacz(mib); rozruch(); if (op(INST_PODGLAD)) std::fprintf(stderr, "podglad: status %u %s\n", g_o.status, g_o.blad); CHECK(!g_o.status && g_o.token && g_s.zapisy == 0); }

static void zainstaluj(uint64_t mib, const char* galeria_podglad, const char* galeria_wynik, unsigned zdjecia) {
    podglad_ok(mib); CHECK(std::strstr(g_o.blad, galeria_podglad));
    std::printf("%s: podglad: %s\n", g_opis.c_str(), g_o.blad);
    CHECK(!op(INST_POTWIERDZ) && do_kontroli());
    const uint64_t bloki = z_logu("blocks="), wezly = z_logu("inodes="); CHECK(bloki && wezly);
    while (g_o.etap != INST_KONIEC) { if (op(INST_KROK) || g_o.etap == INST_BLAD) std::fprintf(stderr, "blad: %s\n", g_o.blad); CHECK(g_o.etap != INST_BLAD); }
    CHECK(g_o.procent == 100 && std::strstr(g_o.blad, galeria_wynik) && g_zywe.size() == g_stale);
    CHECK(g_o.pliki_wykonane == g_lista.size() && g_o.pliki_razem == g_lista.size());
    psf_metadane m{}; unsigned jest = 0;
    char lista[32768]{}; if (wylistuj_katalog("/dane/zdjecia", lista, sizeof(lista))) for (const char* c = lista; *c; ++c) jest += *c == '\n';
    CHECK(!pobierz_metadane_tworu("/dane/zdjecia/zdjecie.bzp3tmp", &m) && jest == zdjecia);
    for (const char* s : {"/aktualizacje/stan_rozruchu.k0", "/aktualizacje/stan_rozruchu.k1", "/ustawienia/tapetysystemowe.cfg", "/tapety/manifest.cfg"})
        CHECK(pobierz_metadane_tworu(s, &m) && m.rozmiar);
    // Rzeczywiste zuzycie wezlow (katalogi, pliki, tapety, stan) wobec wyliczenia z podgladu.
    PsfStatystyki st{}; CHECK(psf_statystyki(&st)); const uint64_t uzyte = st.wezly - st.wolne_wezly, uzyte_b = st.bloki_danych - st.wolne_bajty / 4096;
    CHECK(uzyte <= wezly + zdjecia && st.wolne_wezly >= IP::WEZLY_UZYTKOWNIKA);
    std::printf("%s: %zu plikow, zdjecia %u, wezly %llu (plan bez galerii %llu, wolne %llu), bloki %llu (plan %llu): %s\n", g_opis.c_str(), g_lista.size(), zdjecia,
                (unsigned long long)uzyte, (unsigned long long)wezly, (unsigned long long)st.wolne_wezly, (unsigned long long)uzyte_b, (unsigned long long)bloki, g_o.blad);
}

static void zmiany_dysku() {
    struct Zmiana { const char* opis; const char* tekst; std::function<void()> f; };
    const std::vector<Zmiana> z = {
        {"numer seryjny", "numer seryjny", [] { g_s.dev.serial[5] ^= 1; }}, {"model", "model", [] { g_s.dev.model[0] ^= 1; }},
        {"rozmiar", "rozmiar dysku", [] { g_s.dev.total_sectors += 2048; g_s.dev.sync_state(); CHECK(ftruncate(g_s.fd, off_t(g_s.dev.total_sectors * 512)) == 0); }},
        {"sektor fizyczny", "rozmiar sektora", [] { g_s.dev.physical_sector_size = 512; }},
        {"tablica partycji", "tablica partycji", [] { CHECK(pwrite(g_s.fd, "inny dysk", 9, 512) == 9); }},
        {"koniec dysku", "tablica partycji", [] { CHECK(pwrite(g_s.fd, "x", 1, off_t(g_s.dev.total_sectors * 512 - 1)) == 1); }},
        {"dysk odlaczony", "", [] { g_s.blad_rewalidacji = true; }},
        {"tylko do odczytu", "", [] { g_s.dev.read_only = true; g_s.dev.sync_state(); }}};
    for (const auto& x : z) {
        scenariusz(std::string(x.opis) + " przed potwierdzeniem", [&] { podglad_ok(1024); x.f(); CHECK(op(INST_POTWIERDZ)); CHECK(g_s.zapisy == 0 && g_o.etap == INST_GOTOWY);
            CHECK(std::strstr(g_o.blad, x.tekst)); CHECK(op(INST_KROK) && g_s.zapisy == 0); instalator_zamknij_proces(1); CHECK(g_zywe.size() == g_stale); });
        scenariusz(std::string(x.opis) + " po potwierdzeniu", [&] { podglad_ok(1024); CHECK(!op(INST_POTWIERDZ)); x.f(); CHECK(!do_kontroli()); bez_zapisu(x.tekst); });
        scenariusz(std::string(x.opis) + " tuz przed pierwszym zapisem", [&] { podglad_ok(1024); CHECK(!op(INST_POTWIERDZ) && do_kontroli() && g_s.zapisy == 0); x.f();
            CHECK(op(INST_KROK) && g_o.etap == INST_BLAD); bez_zapisu(x.tekst); });
    }
}

static void zle_zrodla() {
    auto po_potwierdzeniu = [](const char* o, const char* t, const std::function<void()>& f) { scenariusz(o, [&] { f(); podglad_ok(1024); CHECK(!op(INST_POTWIERDZ) && !do_kontroli()); bez_zapisu(t); }); };
    auto w_podgladzie = [](const char* o, const char* t, const std::function<void()>& f, uint64_t mib = 1024) { scenariusz(o, [&] { f(); podlacz(mib); rozruch(); CHECK(op(INST_PODGLAD) && !g_o.token); bez_zapisu(t); }); };
    po_potwierdzeniu("tresc programu", "kalkulator.bur", [] { auto& d = g_lista[0].dane; d[d.size() / 2] ^= 4; });
    po_potwierdzeniu("suma CRC programu", "kalkulator.bur", [] { g_lista[0].dane[9] ^= 4; });
    po_potwierdzeniu("rozmiar programu", "kalkulator.bur", [] { ++g_lista[0].dane[4]; });
    po_potwierdzeniu("Ustawienia", "ustawienia.bur", [] { g_tozsamosc = false; });
    po_potwierdzeniu("tresc tapety", "tapet", [] { auto& m = znajdz("tapety.pak"); m.p[m.n - 5] ^= 1; });
    // JPEG i PNG nie maja sumy wewnetrznej (w odroznieniu od BTP): srodek pliku chroni tylko CRC-32 z tabeli pakietu.
    po_potwierdzeniu("srodek zdjecia tapety", "CRC-32", [] { auto& m = znajdz("tapety.pak"); uint32_t o = GaleriaPak::le32(m.p + 16); bool jest = false;
        for (uint32_t i = 0; i < GaleriaPak::le32(m.p + 12) && !jest; ++i) { const uint32_t n = GaleriaPak::le32(m.p + o), dl = GaleriaPak::le32(m.p + o + 4), poz = GaleriaPak::le32(m.p + o + 12);
            if (m.p[poz] == 0xFF || m.p[poz] == 0x89) { m.p[poz + dl / 2] ^= 1; jest = true; }
            o += 16 + (n + 3) / 4 * 4; }
        CHECK(jest); });
    po_potwierdzeniu("tabela tapet", "tapet", [] { znajdz("tapety.pak").p[32] ^= 0x40; });
    po_potwierdzeniu("liczba tapet", "tapet", [] { ++znajdz("tapety.pak").p[12]; });
    w_podgladzie("uciety pakiet tapet", "tapety.pak", [] { znajdz("tapety.pak").n /= 2; });
    w_podgladzie("brak pakietu tapet", "tapety.pak", [] { znajdz("tapety.pak").p[0] = 'X'; });
    w_podgladzie("uciete jadro", "", [] { znajdz("installer.kernel").n /= 2; });
    w_podgladzie("uciety program rozruchowy", "", [] { znajdz("installer.efi").n -= 70000; });
    w_podgladzie("program bez naglowka", "kalkulator.bur", [] { g_lista[0].dane.resize(12); });
    w_podgladzie("za malo miejsca", "Za mało miejsca", [] { for (int i = 0; i < 40; ++i) g_lista.push_back({"/ikonki/duzy" + std::to_string(i), Bajty(4u << 20), false}); }, 130);
    w_podgladzie("za duzo plikow", "640 plików", [] { for (int i = 0; i < 640; ++i) g_lista.push_back({"/ikonki/p" + std::to_string(i), Bajty(3), false}); });
    // Jadro albo program rozruchowy uszkodzone juz po potwierdzeniu.
    scenariusz("jadro uszkodzone po potwierdzeniu", [] { podglad_ok(1024); CHECK(!op(INST_POTWIERDZ)); znajdz("installer.kernel").p[56] = 0xFF; CHECK(!do_kontroli()); bez_zapisu("rozruchowe"); });
    long razem = 0; { int fd[2]; CHECK(pipe(fd) == 0); scenariusz("liczba przydzialow", [&] { podlacz(1024); rozruch(); g_przydzialy = 0; CHECK(!op(INST_PODGLAD)); CHECK(write(fd[1], &g_przydzialy, sizeof(long)) == sizeof(long));
        g_blad_przydzialu = g_przydzialy; CHECK(!op(INST_POTWIERDZ) && do_kontroli()); }); CHECK(read(fd[0], &razem, sizeof(long)) == sizeof(long)); }
    CHECK(razem >= 4);
    for (long i = 0; i < razem; ++i) scenariusz("brak pamieci nr " + std::to_string(i), [&] { podlacz(1024); rozruch(); g_przydzialy = 0; g_blad_przydzialu = i; CHECK(op(INST_PODGLAD)); bez_zapisu("pamięci RAM"); });
    scenariusz("zamkniecie w trakcie kontroli", [] { podglad_ok(1024); CHECK(!op(INST_POTWIERDZ) && !op(INST_KROK)); instalator_zamknij_proces(1); CHECK(g_zywe.size() == g_stale && g_s.zapisy == 0 && !blokowy_zapis_instalatora()); });
    scenariusz("niezgodny token", [] { podglad_ok(1024); g_o.token ^= 2; CHECK(op(INST_POTWIERDZ) && g_s.zapisy == 0 && g_o.etap == INST_GOTOWY); });
}

int main(int c, char** v) {
    if (c != 6) return 2;
    g_kat = v[4]; const std::string iso = v[2]; const int czesc = std::atoi(v[5]);
    static Bajty ram(128u << 20); psf_ustaw_partycje(nullptr); inicjalizuj_psf(ram.data(), uint32_t(ram.size()));
    CHECK(utworz_plik("/x") && zapisz_do_pliku("/x", "x", 1) && psf_flush_cache()); (void)psf_wolne_bajty(); g_stale = g_zywe.size();
    modul("installer.efi", wczytaj(iso + "/boot/installer/BOOTX64.EFI")); modul("installer.kernel", wczytaj(iso + "/boot/system_operacyjny.bin"));
    modul("tapety.pak", wczytaj(iso + "/boot/tapety.pak"));
    g_lista.push_back({"/programy/kalkulator.cebula/kalkulator.bur", wczytaj(v[3]), true});
    g_lista.push_back({"/programy/ustawienia.cebula/ustawienia.bur", wczytaj(iso + "/boot/ustawienia.bur"), false});
    auto manifest = [&] { std::ifstream m(v[1]); std::string w; while (std::getline(m, w)) { std::istringstream x(w); std::string r, s, p; std::getline(x, r, '\t'); std::getline(x, s, '\t'); std::getline(x, p, '\t');
        if (r == "SYSTEM" && s != g_lista[0].sciezka && s != g_lista[1].sciezka) g_lista.push_back({s, wczytaj(p), false}); } CHECK(g_lista.size() >= 128); };
    auto pakiet = [&](const char* n) { return wczytaj(g_kat + "/../pakiety/" + n); };
    if (czesc == 0) zle_zrodla();
    if (czesc == 1) zmiany_dysku();
    if (czesc == 2) scenariusz("manifest produkcyjny i galeria", [&] { manifest(); const Bajty g = wczytaj(iso + "/boot/zdjecia.pak"); modul("zdjecia.pak", g);
        const unsigned n = GaleriaPak::le32(g.data() + 8); zainstaluj(2048, "zostanie zainstalowana", "Zainstalowane zdjęcia galerii", n); });
    if (czesc == 3) {
        scenariusz("galeria wieksza niz dysk", [&] { modul("zdjecia.pak", pakiet("duza.pak")); zainstaluj(130, "za mało miejsca", "za mało miejsca", 0); });
        scenariusz("bez galerii", [&] { zainstaluj(130, "", "", 0); CHECK(!g_o.blad[0]); });
    }
    if (czesc == 4) {
        scenariusz("galeria ponad limit wezlow", [&] { for (int i = 0; i < 530; ++i) g_lista.push_back({"/ikonki/p" + std::to_string(i), Bajty(3), false});
            modul("zdjecia.pak", pakiet("liczna.pak")); zainstaluj(1024, "za dużo plików", "za dużo plików", 0); });
        scenariusz("640 plikow z produkcyjnymi tapetami", [&] { for (int i = 2; i < 640; ++i) g_lista.push_back({"/ikonki/p" + std::to_string(i), Bajty(3), false}); zainstaluj(1024, "", "", 0); });
    }
    if (czesc == 5) {
        scenariusz("256 zdjec", [&] { modul("zdjecia.pak", pakiet("liczna.pak")); zainstaluj(1024, "Liczba zdjęć: 256", "256 z 256", 256); });
        scenariusz("jedno uszkodzone zdjecie", [&] { modul("zdjecia.pak", pakiet("mala.pak")); auto& m = znajdz("zdjecia.pak"); m.p[m.n - 1] ^= 1; zainstaluj(1024, "Liczba zdjęć: 5", "uszkodzone lub błędne 1", 4); });
        scenariusz("uszkodzona tabela galerii", [&] { modul("zdjecia.pak", pakiet("mala.pak")); znajdz("zdjecia.pak").p[60] ^= 1; zainstaluj(1024, "jest uszkodzony", "jest uszkodzony", 0); });
    }
    if (czesc == 6) scenariusz("obraz dla odczyt_obrazu_bsp", [&] { for (int i = 0; i < 12; ++i) { char n[64]; std::snprintf(n, sizeof(n), "PLAN_TEST_%02d.TXT", i + 1);
        g_lista.push_back({std::string("/czcionki/ttf/") + n, wczytaj(g_kat + "/plan_test/" + n), false}); } zainstaluj(130, "", "", 0); });
    std::printf("test_instalator_przebieg czesc %d: PASS\n", czesc);
}
