// Host: pojemnosc i bezpieczenstwo planu instalatora na PRODUKCYJNYM kodzie jadra. Fragmenty kernel.cpp (plan, zapis
// krokowy, weryfikacja, zwalnianie) wyciaga bez zmian testy/test_instalator_pojemnosc.py; PSF/BSP2 to psf.cpp.
// Zastapione sa tylko: lista plikow (instaluj_wbudowane_programy), sterta (malloc z licznikiem i bledami) i dysk
// (jednorazowy plik). To test hosta, a nie instalacja w maszynie ani na dysku fizycznym.
//   test_instalator_pojemnosc <manifest.tsv|-> <blob.bin.bz> <katalog roboczy> <czesc 0..3>
#include "jadro/gui/plan_instalacji.h"
#include "blob_skompresowany.h"
#include "ekran_format.h"
#include "galeria_pak.h"
#include "galeria_kopiowanie.h"
#include "pamiec.h"
#include "../sterowniki/czas/zegar-rtc.h"
#include <fcntl.h>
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

namespace IP = InstalacjaPlikow;
using P = IP::Przyczyna;
static unsigned checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

// --- sterta: licznik zywych blokow, szczyt, blad n-tego przydzialu ---
static std::set<void*> g_zywe;
static long g_blad_przydzialu = -1, g_przydzialy = 0;   // -1 = bez bledow
void* kmalloc(size_t n) {
    if (g_przydzialy++ == g_blad_przydzialu) return nullptr;
    void* p = std::malloc(n); std::memset(p, 0xA7, n); g_zywe.insert(p); return p;
}
void kfree(void* p) { if (!p) return; CHECK(g_zywe.erase(p) == 1); std::free(p); }
static size_t g_stale = 0;                                 // trwale bufory samego PSF (cache), nie planu
static bool czysto() { return g_zywe.size() == g_stale; }
static std::vector<std::string> g_logi;
void wypisz_log(const char* s) { g_logi.push_back(s); }
bool pobierz_czas_rtc_bezpiecznie(czas_rtc*) { return false; }
static bool g_okno = true;
bool blokowy_zapis_instalatora() { return g_okno; }

struct Dysk {
    int fd; Storage::Device dev; uint64_t zapisy = 0, blad_zapisu_po = UINT64_MAX; bool blad_flush = false; int64_t zepsuj = -1;
    Dysk(int f, uint64_t s) : fd(f), dev{this, s, 512, true, rd, wr, fl} {}
    static bool rd(void* c, uint64_t s, uint32_t n, void* b) { auto& o = *static_cast<Dysk*>(c);
        return Storage::range(s, n, o.dev.sectors) && pread(o.fd, b, size_t(n) * 512, off_t(s * 512)) == ssize_t(size_t(n) * 512); }
    static bool wr(void* c, uint64_t s, uint32_t n, const void* b) { auto& o = *static_cast<Dysk*>(c);
        if (!g_okno || o.zapisy++ >= o.blad_zapisu_po || !Storage::range(s, n, o.dev.sectors)) return false;
        return pwrite(o.fd, b, size_t(n) * 512, off_t(s * 512)) == ssize_t(size_t(n) * 512); }
    static bool fl(void* c) { return !static_cast<Dysk*>(c)->blad_flush; }
};

// --- otoczenie fragmentow kernel.cpp ---
struct NaglowekBur { uint8_t b[64]; };                     // uzywany tylko sizeof
static uint64_t g_multiboot_info_ptr = 0;
static uint64_t g_tapety_bajty = 10977056; static uint32_t g_tapety_pliki = 28; static bool g_tapety_ok = true;
bool tapety_wymagania_instalacji(uint64_t, uint64_t* b, uint32_t* n) { *b = g_tapety_bajty; *n = g_tapety_pliki; return g_tapety_ok; }
// Moduly rozruchowe: w tym tescie zaden nie istnieje (pelny przebieg z modulami: test_instalator_przebieg.cpp).
bool znajdz_modul_mb2(uint64_t, const char*, ModulMB2*) { return false; }
bool instalator_tryb() { return true; }
void OdblokujZakres(uint64_t, uint64_t) {}
bool podpis_sha256(const uint8_t*, uint64_t, uint8_t*) { return false; }
static bool g_tozsamosc = true;
extern "C" bool tozsamosc_systemowa_zweryfikuj(const char*, const uint8_t*, uint64_t) { return g_tozsamosc; }
bool kernel_sprawdz_zrodla_step(uint64_t*, uint64_t*, bool*); const char* kernel_opis_galerii();
void powitanie_punkt_startu() {}
bool hpet_dostepny() { return false; }
uint64_t czas_monotoniczny_us() { return 0; }
void aktualizacja_przygotuj_system_plikow() {}
static void utworz_drabine_katalogow() {}
static void importuj_modul_test8k(uint64_t) {}
static void instaluj_wbudowane_programy();
bool kernel_plan_instalacji_gotowy(); void kernel_zwolnij_plan_instalacji();
#include "instalator_jadro.inc"

struct Plik { std::string sciezka; std::vector<uint8_t> dane; bool skompresowany = false; };
static std::vector<Plik> g_lista;
static std::function<void()> g_po_liscie;
static bool g_ekran_ok = true, g_tapety_app_ok = true;
static void instaluj_wbudowane_programy() {
    for (const auto& p : g_lista) {
        if (p.skompresowany) (void)zapisz_blob_bur(p.sciezka.c_str(), p.dane.data(), p.dane.data() + p.dane.size());
        else (void)zapisz_plik_od_nowa(p.sciezka.c_str(), reinterpret_cast<const char*>(p.dane.data()), uint32_t(p.dane.size()));
    }
    if (g_po_liscie) g_po_liscie();
    ekran_aplikacja_instalacja_ok = g_ekran_ok; tapety_aplikacja_instalacja_ok = g_tapety_app_ok;
}

static std::vector<uint8_t> g_ram(128u << 20);
static std::string g_kat;
static Dysk* g_dysk = nullptr;
static Storage::Partition g_bsp{};

static void zamknij() {
    psf_ustaw_partycje(nullptr); inicjalizuj_psf(g_ram.data(), uint32_t(g_ram.size()));
    if (g_dysk) { close(g_dysk->fd); delete g_dysk; g_dysk = nullptr; ::unlink((g_kat + "/pojemnosc.img").c_str()); }
}
static void nowy_dysk(uint64_t mib) {
    zamknij();
    const std::string p = g_kat + "/pojemnosc.img";
    const int fd = open(p.c_str(), O_RDWR | O_CREAT | O_EXCL, 0644); CHECK(fd >= 0);
    CHECK(ftruncate(fd, off_t(mib << 20)) == 0);
    g_dysk = new Dysk(fd, mib << 11); g_bsp = {&g_dysk->dev, 2048, (mib << 11) - 4096};
}
static void formatuj() {
    uint64_t r = 0, w = 0; bool k = false;
    CHECK(psf_formatuj_instalacje_start(g_bsp, &r));
    while (!k) CHECK(psf_formatuj_instalacje_step(&w, &k));
}
static std::vector<uint8_t> bajty(size_t n, uint32_t z) {
    std::vector<uint8_t> d(n); uint32_t x = z * 2654435761u + 1;
    for (auto& b : d) { x = x * 1664525u + 1013904223u; b = uint8_t(x >> 24); }
    return d;
}
// Realistyczny uklad: istniejace katalogi systemowe (do 2 poziomow), rozmiary na granicach porcji, bloku, segmentu
// i wskaznikow posrednich BSP2.
static std::vector<Plik> lista(uint32_t n) {
    static const char* const kat[] = {"/ikonki/", "/programy/grajek.cebula/", "/dane/programisci/", "/", "/czcionki/ttf/", "/system/konfig/"};
    static const size_t rozm[] = {0, 1, 130, 4095, 4096, 4097, 9000, 65535, 65536, 65537};
    std::vector<Plik> l;
    for (uint32_t i = 0; i < n; ++i) {
        size_t r = rozm[i % 10] + (i % 7 ? 0 : 3);
        if (i == 126) r = 491u * 4096u + 5;                     // blok posredni
        if (i == 128) r = (490u + 512u + 3u) * 4096u;           // podwojnie posredni (plik nr 129)
        char s[96]; std::snprintf(s, sizeof(s), "%splik-%04u.dat", kat[i % 6], i);
        l.push_back({s, bajty(r, i), false});
    }
    return l;
}
static bool przygotuj() { g_logi.clear(); g_przydzialy = 0; return kernel_przygotuj_plan_instalacji(g_bsp.count); }
static bool zrodla() {
    uint64_t w = 0, r = 0, poprzednie = 0; bool k = false; const uint64_t zapisy = g_dysk->zapisy; const long przydzialy = g_przydzialy;
    while (!k) { if (!kernel_sprawdz_zrodla_step(&w, &r, &k)) { CHECK(g_dysk->zapisy == zapisy); return false; }
                 CHECK(w <= r && w >= poprzednie && w - poprzednie <= 65536); poprzednie = w; }
    CHECK(w == r && g_dysk->zapisy == zapisy && g_przydzialy == przydzialy);   // tylko odczyt, bez nowych przydzialow
    return true;
}
static bool rozpocznij(uint64_t* r) { return zrodla() && kernel_instaluj_system_start(r); }
static bool zapis(uint32_t* pliki = nullptr, uint32_t stop_po = UINT32_MAX) {
    uint64_t r = 0, w = 0; uint32_t p = 0, wsz = 0; bool k = false;
    if (!rozpocznij(&r)) return false;
    while (!k) {
        if (!kernel_instaluj_system_step(&w, &p, &wsz, &k)) { if (pliki) *pliki = p; return false; }
        CHECK(w <= r && p <= wsz);
        if (p >= stop_po) { if (pliki) *pliki = p; return true; }
    }
    CHECK(w == r && p == wsz);
    if (pliki) *pliki = p;
    return true;
}
static bool weryfikacja() {
    uint64_t r = 0, w = 0; bool k = false;
    if (!psf_flush_cache() || !psf_weryfikuj_dysk_start(&r)) return false;
    while (!k) if (!psf_weryfikuj_dysk_step(&w, &k)) return false;
    if (!kernel_weryfikuj_system_start(&r)) return false;
    k = false;
    while (!k) if (!kernel_weryfikuj_system_step(&w, &k)) return false;
    return w == r;
}
static void porownaj_po_montazu(const std::vector<Plik>& l, const std::vector<uint8_t>* surowy_blob) {
    psf_ustaw_partycje(&g_bsp);
    inicjalizuj_psf(g_ram.data(), uint32_t(g_ram.size()));
    CHECK(psf_czy_gotowy() && psf_urzadzenie_trwale() && psf_weryfikuj_dysk());
    for (const auto& p : l) {
        const auto& d = p.skompresowany ? *surowy_blob : p.dane;
        psf_metadane m{}; CHECK(pobierz_metadane_tworu(p.sciezka.c_str(), &m) && m.typ == TYP_PLIK && m.rozmiar == d.size());
        std::vector<char> b(d.size() + 1); uint32_t got = 0;
        if (!d.empty()) CHECK(czytaj_fragment_pliku(p.sciezka.c_str(), 0, b.data(), uint32_t(d.size()), &got) && got == d.size() && !std::memcmp(b.data(), d.data(), got));
    }
}
static uint64_t pamiec_planu() { return planowane_pliki.bajty() + pliki_kontrolne.bajty() + segmenty_kontrolne.bajty(); }   // bez bufora rozpakowania

static void pelna_instalacja(const std::vector<Plik>& l, uint64_t mib, const char* opis, const std::vector<uint8_t>* surowy = nullptr) {
    g_lista = l; nowy_dysk(mib);
    CHECK(przygotuj());
    CHECK(g_dysk->zapisy == 0);                                  // plan i kontrola nie pisza na dysk
    CHECK(planowane_liczba == l.size() && kernel_plan_instalacji_gotowy());
    uint64_t suma = 0;
    for (uint32_t i = 0; i < l.size(); ++i) {
        const uint64_t r = l[i].skompresowany ? surowy->size() : l[i].dane.size();
        CHECK(l[i].sciezka == planowane_pliki[i].path && planowane_pliki[i].size == r); suma += r;
    }
    CHECK(planowane_bajty_razem == suma);
    CHECK(planowane_pliki.pojemnosc < l.size() + IP::PRZYROST_PLANU && pliki_kontrolne.pojemnosc == l.size());
    IP::Zasoby partycja{}, potrzebne{}; IP::Diagnoza d{};
    CHECK(IP::zasoby_partycji(g_bsp.count, &partycja));
    CHECK(IP::sprawdz_plan(planowane_pliki.dane, planowane_liczba, KATALOGI_SYSTEMOWE, LICZBA_KATALOGOW_SYSTEMOWYCH,
                           IP::Zasoby{0, 0}, g_bsp.count, &potrzebne, &d));
    const uint64_t pamiec = pamiec_planu(); const size_t bloki_sterty = g_zywe.size(); const bool bufor = bufor_rozpakowania.dane != nullptr;
    formatuj();
    PsfStatystyki przed{}, po{}; CHECK(psf_statystyki(&przed));
    CHECK(przed.bloki_danych == partycja.bloki && przed.wezly == partycja.wezly);   // ta sama geometria co format
    uint32_t zapisane = 0; CHECK(zapis(&zapisane) && zapisane == l.size());
    CHECK(kernel_liczba_plikow_instalacji() == l.size() && pamiec_planu() == pamiec && g_zywe.size() == bloki_sterty - (bufor ? 1 : 0) && !bufor_rozpakowania.dane);
    CHECK(psf_statystyki(&po));
    const uint64_t uzyte_b = (przed.wolne_bajty - po.wolne_bajty) / 4096, uzyte_w = przed.wolne_wezly - po.wolne_wezly;
    CHECK(uzyte_b <= potrzebne.bloki && uzyte_b + IP::BLOKI_REZERWY + 256 > potrzebne.bloki);   // z gory, ale ciasno
    // "/programy" i "/system" to ta sama galaz co "/sloty/a/...", wiec katalogow fizycznych jest mniej niz pozycji listy.
    CHECK(uzyte_w > l.size() + 40 && uzyte_w <= l.size() + LICZBA_KATALOGOW_SYSTEMOWYCH && uzyte_w <= potrzebne.wezly);
    CHECK(weryfikacja());
    kernel_zwolnij_plan_instalacji(); CHECK(czysto()); kernel_zwolnij_plan_instalacji();
    CHECK(!kernel_plan_instalacji_gotowy() && !weryfikacja());
    porownaj_po_montazu(l, surowy);
    std::printf("%s: %zu plikow, %llu B, zweryfikowane i zgodne po ponownym montazu; pamiec planu %llu B, bloki %llu/%llu\n",
                opis, l.size(), (unsigned long long)suma, (unsigned long long)pamiec, (unsigned long long)uzyte_b, (unsigned long long)potrzebne.bloki);
    zamknij();
}
static void odrzucony(P p, const char* sciezka, const char* opis) {
    if (!g_dysk) nowy_dysk(2048);
    const uint64_t zapisy = g_dysk->zapisy;
    CHECK(!przygotuj());
    const IP::Diagnoza* d = kernel_diagnoza_instalacji();
    if (!d || d->przyczyna != p) std::fprintf(stderr, "%s: przyczyna %d\n", opis, d ? int(d->przyczyna) : -1);
    CHECK(d && d->etap == IP::Etap::Plan && d->przyczyna == p);
    if (sciezka) CHECK(!std::strcmp(d->sciezka, sciezka));
    char gui[256]; IP::opisz(*d, gui, sizeof(gui));
    CHECK(std::strlen(gui) < 255 && std::strstr(gui, "dysk bez zmian") && gui[std::strlen(gui) - 1] == '.');
    CHECK(g_dysk->zapisy == zapisy && czysto() && !kernel_plan_instalacji_gotowy());
    uint64_t r = 1; CHECK(!kernel_instaluj_system_start(&r) && r == 0);   // bez planu nie ma zapisu
    unsigned diag = 0; for (const auto& x : g_logi) diag += x.find("[INSTALL DIAG] phase=PLAN") == 0;
    CHECK(diag == 1);
    std::string jeden = gui; for (auto& c : jeden) if (c == '\n') c = ' ';
    std::printf("odrzucony %s: %s\n", opis, jeden.c_str());
}

static void odrzucenia(const std::vector<uint8_t>& blob) {
    g_lista.clear(); odrzucony(P::PlanPusty, nullptr, "0 plikow");
    g_lista = lista(641); odrzucony(P::Limit, g_lista[640].sciezka.c_str(), "641 plikow");
    auto z = [&](std::string s, P p, const char* o) { g_lista = lista(129); g_lista.push_back({s, bajty(10, 1), false});
        odrzucony(p, s.size() < 128 ? s.c_str() : nullptr, o); };
    z(g_lista[5].sciezka, P::Duplikat, "duplikat");
    z("/programy", P::Konflikt, "plik o nazwie katalogu");
    z("/ikonki/plik-0000.dat/x", P::Konflikt, "plik uzyty jako katalog");
    z("/ikonki/nowy/x", P::BrakKatalogu, "brak katalogu nadrzednego");
    for (const char* s : {"/ikonki/../shell.bur", "/ikonki/./x", "/ikonki//x", "/ikonki/", "ikonki/x", "/", "", "/ikonki/a\\b",
                          "/ikonki/a\nb", "/ikonki/\xC3", "/ikonki/\xFFz", "/ikonki/\xC0\xAF", "/sloty/a/programy/x", "/sloty"})
        z(s, P::Sciezka, "sciezka");
    z("/ikonki/" + std::string(56, 'a'), P::Sciezka, "nazwa 56 B");
    z("/ikonki/" + std::string(200, 'a'), P::Sciezka, "sciezka 208 B");
    CHECK(IP::sciezka_planu_poprawna(("/ikonki/" + std::string(55, 'a')).c_str()) && IP::sciezka_planu_poprawna("/dane/żółć.txt") &&
          IP::sciezka_planu_poprawna("/slotyx") && IP::sciezka_planu_poprawna("/ikonki/..a"));
    // Uszkodzone i brakujace zrodla: caly plan odrzucony, plik nie jest po cichu pominiety.
    g_lista = lista(129); g_lista.push_back({"/programy/kalkulator.cebula/kalkulator.bur", {}, true});
    odrzucony(P::BrakZrodla, "/programy/kalkulator.cebula/kalkulator.bur", "pusty program");
    g_lista.back().dane.assign(blob.begin(), blob.begin() + 10); odrzucony(P::BrakZrodla, nullptr, "uciety naglowek programu");
    g_lista = lista(5); g_po_liscie = [] { blad_zrodla_planu("/cytaty.txt"); }; odrzucony(P::BrakZrodla, "/cytaty.txt", "brak pliku");
    g_po_liscie = [] { (void)planuj_plik("/ikonki/x", nullptr, 7, nullptr); }; odrzucony(P::Nieobslugiwany, "/ikonki/x", "wpis bez danych");
    // Przepelnienie sumy: rozmiary bez dereferencji danych (powyzej 64 KiB plan nie czyta zrodla).
    g_po_liscie = [] { static const char d = 0; for (const char* s : {"/ikonki/a", "/ikonki/b", "/ikonki/c", "/ikonki/d", "/ikonki/e"}) (void)planuj_plik(s, &d, 900000000u, nullptr); };
    odrzucony(P::BrakMiejsca, "/ikonki/e", "suma > 32 bity");
    g_po_liscie = [] { static const char d = 0; (void)planuj_plik("/ikonki/x", &d, 1200000000u, nullptr); };
    odrzucony(P::Nieobslugiwany, "/ikonki/x", "plik ponad limit BSP2");
    g_po_liscie = [] { static const char d = 0; for (const char* s : {"/ikonki/a", "/ikonki/b", "/ikonki/c"}) (void)planuj_plik(s, &d, 900000000u, nullptr); };
    odrzucony(P::BrakMiejsca, nullptr, "za malo miejsca");
    g_po_liscie = nullptr;
    g_po_liscie = [] { pliki_instalacja_ok = false; }; odrzucony(P::BrakZrodla, "(plan)", "odmowa bez podanej przyczyny"); g_po_liscie = nullptr;
    g_ekran_ok = false; odrzucony(P::BrakZrodla, EKRAN_PROGRAM, "brak Ekranu"); g_ekran_ok = true;
    g_tapety_app_ok = false; odrzucony(P::BrakZrodla, nullptr, "brak Tapet"); g_tapety_app_ok = true;
    g_tapety_ok = false; odrzucony(P::BrakZrodla, "tapety.pak", "brak tapety.pak"); g_tapety_ok = true;
    g_lista = lista(640); g_tapety_pliki = 128 + 48; odrzucony(P::BrakWezlow, nullptr, "tablica wezlow"); g_tapety_pliki = 28;
    zamknij();
}

static void geometria() {
    for (uint64_t mib : {3ull, 5ull, 9ull, 11ull, 130ull, 131ull, 514ull, 1026ull, 2049ull, 2050ull}) {
        nowy_dysk(mib);
        for (uint64_t mniej : {0ull, 1ull, 7ull, 8ull, 9ull}) {
            Storage::Partition p = g_bsp; g_bsp.count -= mniej; formatuj();
            PsfStatystyki s{}; IP::Zasoby z{}; CHECK(psf_statystyki(&s) && IP::zasoby_partycji(g_bsp.count, &z));
            CHECK(s.bloki_danych == z.bloki && s.wezly == z.wezly); g_bsp = p;
        }
    }
    IP::Zasoby z{}; CHECK(!IP::zasoby_partycji(0, &z) && !IP::zasoby_partycji(8, &z) && !IP::zasoby_partycji(UINT64_MAX, &z) && !IP::zasoby_partycji(4096, nullptr));
    CHECK(IP::bloki_pliku(0) == 0 && IP::bloki_pliku(1) == 1 && IP::bloki_pliku(490 * 4096) == 490 && IP::bloki_pliku(490 * 4096 + 1) == 492);
    CHECK(IP::bloki_pliku(1002 * 4096) == 1003 && IP::bloki_pliku(1002 * 4096 + 1) == 1006 && IP::bloki_pliku(UINT64_MAX) > (1ull << 51));
    zamknij();
    // Najmniejszy dysk: plan, ktory miesci sie o wlos, i plan o jeden blok za duzy.
    g_lista = lista(129); nowy_dysk(130); CHECK(przygotuj());
    IP::Zasoby p{}, potrz{}; IP::Diagnoza d{}; CHECK(IP::zasoby_partycji(g_bsp.count, &p));
    const IP::Zasoby tap = IP::zasoby_pakietu(g_tapety_bajty, g_tapety_pliki);
    auto proba = [&](uint64_t wiecej) { IP::Zasoby t = tap; t.bloki += wiecej;
        return IP::sprawdz_plan(planowane_pliki.dane, planowane_liczba, KATALOGI_SYSTEMOWE, LICZBA_KATALOGOW_SYSTEMOWYCH, t, g_bsp.count, &potrz, &d); };
    CHECK(proba(0)); const uint64_t zapas = p.bloki - potrz.bloki;
    CHECK(proba(zapas) && !proba(zapas + 1) && d.przyczyna == P::BrakMiejsca && !proba(UINT64_MAX - tap.bloki));
    kernel_zwolnij_plan_instalacji(); zamknij();
    // Kolekcja: granice, brak zmiany zawartosci po nieudanym przydziale.
    IP::Kolekcja<uint64_t> k{}; CHECK(k.zapewnij(1, 100, 64) && k.pojemnosc == 64); k[63] = 77;
    CHECK(!k.zapewnij(101, 100, 64) && !k.zapewnij(65, 100, 0) && !k.zapewnij(UINT32_MAX, 100, 64));
    g_przydzialy = 0; g_blad_przydzialu = 0; CHECK(!k.zapewnij(65, 100, 64) && k.pojemnosc == 64 && k[63] == 77); g_blad_przydzialu = -1;
    CHECK(k.zapewnij(65, 100, 64) && k.pojemnosc == 100 && k[63] == 77 && k[64] == 0 && k[99] == 0);
    k.zwolnij(); k.zwolnij(); CHECK(!k.dane && czysto());
    IP::Kolekcja<uint8_t> g{}; CHECK(g.zapewnij(1, UINT32_MAX, 16) && g.pojemnosc == 16); g.zwolnij();
    std::printf("geometria BSP2, granica miejsca i kolekcja PASS\n");
}

static void bledy(const std::vector<uint8_t>& blob) {
    std::vector<Plik> l = lista(200); l[150] = {"/programy/kalkulator.cebula/kalkulator.bur", blob, true};
    // Kazdy kolejny przydzial planu zawodzi: odmowa przed zapisem, bez wyciekow.
    g_lista = l; nowy_dysk(2048); CHECK(przygotuj()); const long razem = g_przydzialy; kernel_zwolnij_plan_instalacji();
    CHECK(razem >= 6);
    for (long i = 0; i < razem; ++i) { g_blad_przydzialu = i; odrzucony(P::Pamiec, nullptr, "brak pamieci"); }
    g_blad_przydzialu = -1;
    // Bledy zapisu w roznych miejscach planu: diagnoza, brak sukcesu, brak polowicznego pliku, pelne zwolnienie.
    auto przerwij = [&](const std::function<void()>& przed, uint32_t stop, const std::function<void()>& w_trakcie, const char* opis, uint64_t mib = 2048) {
        nowy_dysk(mib); CHECK(przygotuj()); formatuj(); if (przed) przed();
        uint32_t n = 0; bool ok;
        if (w_trakcie) {
            uint64_t r = 0, w = 0; uint32_t wsz = 0; bool k = false; CHECK(rozpocznij(&r)); ok = true;
            while (ok && !k) { if (n >= stop) { w_trakcie(); stop = UINT32_MAX; } ok = kernel_instaluj_system_step(&w, &n, &wsz, &k); }
        } else ok = zapis(&n, stop);
        if (ok || n >= l.size()) std::fprintf(stderr, "%s: ok=%d n=%u\n", opis, ok, n);
        CHECK(!ok && n < l.size());
        const IP::Diagnoza* d = kernel_diagnoza_instalacji(); CHECK(d && d->etap != IP::Etap::Plan && d->etap != IP::Etap::Brak);
        char gui[256]; IP::opisz(*d, gui, sizeof(gui)); for (char* c = gui; *c; ++c) if (*c == '\n') *c = ' ';
        g_dysk->blad_flush = false; g_dysk->blad_zapisu_po = UINT64_MAX;
        CHECK(!weryfikacja());                                      // niepelna instalacja nigdy nie jest sukcesem
        const P p = d->przyczyna; const std::string sciezka = d->sciezka;
        kernel_zwolnij_plan_instalacji(); CHECK(czysto());
        std::printf("przerwany %s: po %u plikach: %s\n", opis, n, gui);
        return std::make_pair(p, sciezka);
    };
    auto w1 = przerwij([] { g_dysk->blad_flush = true; }, UINT32_MAX, nullptr, "FLUSH katalogu"); CHECK((w1.first == P::Flush || w1.first == P::Katalog) && w1.second == KATALOGI_SYSTEMOWE[0]);
    auto w2 = przerwij([] { CHECK(utworz_plik("/ikonki")); }, UINT32_MAX, nullptr, "katalog zajety przez plik"); CHECK(w2.first == P::Katalog && w2.second == "/ikonki");
    auto w3 = przerwij(nullptr, 130, [] { g_dysk->blad_zapisu_po = g_dysk->zapisy + 2; }, "blad zapisu po pliku 130"); CHECK(w3.first == P::Zapis || w3.first == P::Flush);
    auto w4 = przerwij(nullptr, 129, [] { g_dysk->blad_flush = true; }, "FLUSH po pliku 129"); CHECK(w4.first == P::Flush);
    // Po podgladzie plan nie przydziela pamieci: brak sterty podczas zapisu nie przerywa instalacji.
    nowy_dysk(2048); CHECK(przygotuj()); formatuj(); g_przydzialy = 0; g_blad_przydzialu = 0; CHECK(zapis()); g_blad_przydzialu = -1;
    CHECK(weryfikacja()); kernel_zwolnij_plan_instalacji(); CHECK(czysto());
    // Uszkodzona tresc programu (poprawny naglowek): kazde miejsce strumienia, sumy i rozmiar - przed pierwszym zapisem.
    { const std::vector<uint8_t> dobry = l[150].dane; unsigned wykryte = 0;
      auto zly = [&](const std::vector<uint8_t>& d, const char* o) { l[150].dane = d; g_lista = l; nowy_dysk(2048);
          if (przygotuj()) { CHECK(!zrodla() && !kernel_plan_instalacji_gotowy()); uint64_t r = 0; CHECK(!kernel_instaluj_system_start(&r)); }
          const IP::Diagnoza* d2 = kernel_diagnoza_instalacji();
          if (!d2) std::fprintf(stderr, "%s\n", o);
          CHECK(d2 && d2->etap == IP::Etap::Plan && l[150].sciezka == d2->sciezka && g_dysk->zapisy == 0);
          CHECK(d2->przyczyna == P::Rozpakowanie || d2->przyczyna == P::BrakZrodla || d2->przyczyna == P::Pamiec);
          kernel_zwolnij_plan_instalacji(); CHECK(czysto()); ++wykryte; };
      for (size_t i = 4; i < dobry.size(); i += i < 16 ? 1 : dobry.size() / 24) { auto d = dobry; d[i] ^= 0x10; zly(d, "bit"); }
      for (size_t n : {size_t(5), size_t(13), size_t(20), dobry.size() / 2, dobry.size() - 1, dobry.size() - 4}) zly({dobry.begin(), dobry.begin() + long(n)}, "uciety");
      l[150].dane = dobry; g_lista = l; std::printf("uszkodzony program: %u wariantow odrzuconych bez zapisu na dysk\n", wykryte); }
    // Plik surowy zmieniony po podgladzie i Ustawienia o nieznanym SHA-256.
    { nowy_dysk(2048); CHECK(przygotuj()); g_lista[132].dane[0] ^= 1; CHECK(!zrodla() && diagnoza_instalacji.przyczyna == P::ZrodloZmienione && g_dysk->zapisy == 0);
      g_lista = l; auto u = l; u.push_back({"/programy/ustawienia.cebula/ustawienia.bur", bajty(300000, 5), false}); g_lista = u;
      CHECK(przygotuj() && zrodla()); kernel_zwolnij_plan_instalacji();
      g_tozsamosc = false; CHECK(przygotuj() && !zrodla() && diagnoza_instalacji.przyczyna == P::Crc && g_dysk->zapisy == 0); g_tozsamosc = true;
      // Duzy plik surowy (> 64 KiB) zmieniony miedzy kontrola a zapisem.
      kernel_zwolnij_plan_instalacji(); CHECK(przygotuj()); formatuj(); uint64_t r = 0, w = 0; uint32_t n = 0, wsz = 0; bool k = false; CHECK(rozpocznij(&r));
      g_lista.back().dane[200000] ^= 1; bool ok = true; while (ok && !k) ok = kernel_instaluj_system_step(&w, &n, &wsz, &k);
      CHECK(!ok && diagnoza_instalacji.przyczyna == P::ZrodloZmienione); kernel_zwolnij_plan_instalacji(); CHECK(czysto()); g_lista = l; }
    { std::vector<Plik> kopia = l;                                  // uszkodzenie dopiero po kontroli zrodel: druga linia obrony
      auto w6 = przerwij(nullptr, 140, [&] { g_lista[150].dane[g_lista[150].dane.size() / 2] ^= 0x40; }, "program uszkodzony po kontroli"); CHECK(w6.first == P::Rozpakowanie && w6.second == l[150].sciezka); l = kopia; g_lista = l; }
    // Pelny dysk mimo kontroli (obce dane po formacie): blad z plikiem.
    auto w7 = przerwij([] { CHECK(utworz_plik("/wypelniacz")); std::vector<char> m(1u << 20, 'W'); uint64_t o = 0;
        while (psf_wolne_bajty() > (3u << 20) && zapisz_fragment_pliku("/wypelniacz", o, m.data(), uint32_t(m.size()))) o += m.size(); },
        UINT32_MAX, nullptr, "pelny dysk", 130); CHECK(w7.first == P::Zapis || w7.first == P::Utworzenie);
    // Zrodlo zmienione po planowaniu.
    auto w8 = przerwij(nullptr, 131, [&] { g_lista[132].dane[0] ^= 1; }, "zrodlo zmienione"); CHECK(w8.first == P::ZrodloZmienione && w8.second == l[132].sciezka);
    g_lista = l;
    // Anulowanie w trakcie rozpakowywania pliku i przed zapisem; ponowny plan od zera dziala.
    nowy_dysk(2048); CHECK(przygotuj()); formatuj();
    { uint64_t r, w; uint32_t n = 0, wsz; bool k; CHECK(!kernel_instaluj_system_start(&r)); CHECK(rozpocznij(&r)); while (!planowane_surowe) CHECK(kernel_instaluj_system_step(&w, &n, &wsz, &k)); CHECK(n == 150); }
    kernel_zwolnij_plan_instalacji(); CHECK(czysto());
    { uint64_t w; uint32_t n, wsz; bool k; CHECK(!kernel_instaluj_system_step(&w, &n, &wsz, &k) && !k); }
    CHECK(przygotuj() && przygotuj()); kernel_zwolnij_plan_instalacji(); CHECK(czysto());   // ponowny podglad nie gubi pamieci
    // Uszkodzenie na nosniku po zapisie: plik nr 180 wykryty w VERIFY.
    CHECK(przygotuj()); formatuj(); CHECK(zapis());
    uint64_t lba = 0; CHECK(psf_flush_cache() && psf_lba_bloku_pliku(l[179].sciezka.c_str(), 0, &lba));
    { char b[512]; CHECK(pread(g_dysk->fd, b, 512, off_t(lba * 512)) == 512); b[3] ^= 1; CHECK(pwrite(g_dysk->fd, b, 512, off_t(lba * 512)) == 512); }
    CHECK(!weryfikacja() && diagnoza_instalacji.przyczyna == P::Crc && l[179].sciezka == diagnoza_instalacji.sciezka && diagnoza_instalacji.liczba_plikow == 200);
    // Brakujacy wpis kontrolny (plik niezapisany) nie przechodzi weryfikacji.
    --liczba_plikow_kontrolnych; { uint64_t r; CHECK(!kernel_weryfikuj_system_start(&r)); }
    kernel_zwolnij_plan_instalacji(); CHECK(czysto()); zamknij();
    std::printf("bledy zapisu, anulowanie i weryfikacja PASS\n");
}

int main(int c, char** v) {
    CHECK(c == 5);
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::ifstream f(v[2], std::ios::binary); std::vector<uint8_t> blob((std::istreambuf_iterator<char>(f)), {});
    g_kat = v[3];
    ::unlink((g_kat + "/pojemnosc.img").c_str());                    // pozostalosc przerwanego przebiegu tego testu
    psf_ustaw_partycje(nullptr); inicjalizuj_psf(g_ram.data(), uint32_t(g_ram.size()));
    uint32_t n = 0; CHECK(BlobZ::rozmiar_surowy(blob.data(), blob.data() + blob.size(), &n));
    std::vector<uint8_t> surowy(n); static BlobZ::Strumien s; CHECK(BlobZ::rozpakuj(s, blob.data(), blob.data() + blob.size(), surowy.data(), n));
    nowy_dysk(130); formatuj(); CHECK(utworz_plik("/x") && zapisz_fragment_pliku("/x", 0, "x", 1) && psf_flush_cache()); zamknij();
    g_stale = g_zywe.size(); CHECK(g_stale <= 4);
    const int czesc = std::atoi(v[4]);
    if (czesc == 0) { geometria(); odrzucenia(blob); }
    if (czesc == 1) bledy(blob);
    if (czesc == 2) for (uint32_t k : {1u, 127u, 128u, 129u, 256u, 512u, 640u}) {
        auto l = lista(k); if (k > 1) l[k / 2] = {"/programy/kalkulator.cebula/kalkulator.bur", blob, true};
        if (k == 640) g_tapety_pliki = 128;                       // granica takze przy najwiekszym pakiecie tapet
        pelna_instalacja(l, 2050, "plan", &surowy);
    }
    if (czesc == 3) {
        std::vector<Plik> l; std::ifstream m(v[1]); CHECK(m.good()); std::string w;
        while (std::getline(m, w)) { std::istringstream x(w); std::string r, sc, p; std::getline(x, r, '\t'); std::getline(x, sc, '\t'); std::getline(x, p, '\t');
            if (r != "SYSTEM") continue;
            std::ifstream d(p, std::ios::binary); CHECK(d.good()); l.push_back({sc, std::vector<uint8_t>(std::istreambuf_iterator<char>(d), {}), false}); }
        CHECK(l.size() >= 128);
        pelna_instalacja(l, 130, "manifest produkcyjny, najmniejszy dysk");
        for (const auto& e : lista(20)) l.push_back(e);
        pelna_instalacja(l, 2050, "manifest produkcyjny + 20 plikow");
    }
    CHECK(czysto());
    std::printf("test_instalator_pojemnosc czesc %d: %u sprawdzen PASS\n", czesc, checks);
}
