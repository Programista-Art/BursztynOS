// Host (ASan/UBSan): aktualizacje A/B na dysku uruchamianym przez BPR, na produkcyjnym kodzie jadra (aktualizacja.cpp,
// wykaz_slotu.h, storage_format.cpp, blokowy.cpp, psf.cpp) i na decyzji BPR (rozstrzygnij_ab). To symulacja, nie maszyna:
// firmware i start jadra zastepuja funkcje bpr() i system(), a kazde "uruchomienie" to osobny proces.
// Dysk ma ulotna pamiec podreczna: zapis jest trwaly dopiero po FLUSH. Zanik zasilania gubi, zachowuje albo miesza zapisy
// oczekujace. Niezmiennik: po kazdej usterce najwyzej jeden restart prowadzi do kompletnego, zgodnego slotu.
// Czesc "sterta" idzie cala droga aplikacji Aktualizacje (BWS 84/85: Sprawdz, Pobierz, Zainstaluj) na prawdziwym heap.cpp,
// na 16 MiB zajetych tak jak w dzialajacym systemie, z pakietem wielkosci prawdziwego i podpisem RSA wykazu.
//   test_bpr_ab_host <czesc: przebieg | pelne | usterki | start | zasilanie | sterta | sterta-usterki> [krok] [tryb 1..6]
#include "aktualizacja.h"
#include "aktualizacja_rozruch.h"
#include "wykaz_slotu.h"
#include "storage_format.h"
#include "blokowy.h"
#include "psf.h"
#include "scheduler.h"
#include "siec.h"
#include "heap.h"
#include "bws_ota.h"
#include "../jadro/gui/rozruch_natywny.h"
#include "../rozruch/brb/wspolne/zainstalowany.h"
#include "../sterowniki/czas/zegar-rtc.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>

using Bajty = std::vector<uint8_t>;
static uint64_t SEKTORY = (1 + 512 + 160) * 2048ull + 33;     // czesci "dysk-*": rozmiar obrazu proby
constexpr int RESTART = 42, ZANIK = 77;

enum class Tryb : int { Brak, ZanikGubi, ZanikZachowuje, ZanikMiesza, BladZapisu, BladFlush, BladTrwaly };
struct Wspolne {                                   // widoczne po zakonczeniu procesu "uruchomienia"
    uint64_t zdarzenia, zuzycie_log;
    uint64_t cof_przed;                             // trwale zapisy do chwili rozpoczecia aktualizacji (pakiet juz lezy na dysku)
    size_t szczyt;
    int slot, wersja, wynik, proba;
    bool zamontowany, potwierdzony, wykaz_zgodny;
    unsigned spr;
    char log[1 << 16];
};
static Wspolne* w;
static uint8_t* g_dysk;                            // trwala zawartosc
struct Cofniecie { uint64_t lba; uint8_t stare[512]; };
static Cofniecie* g_cof; static uint64_t* g_cof_n;
constexpr uint64_t COF_MAKS = 1 << 20;
static std::string g_opis;
#define CHECK(x) do { ++w->spr; if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s [%s]\n%s\n", __FILE__, __LINE__, #x, g_opis.c_str(), w->log); std::_Exit(1); } } while (0)

// --- dysk z ulotna pamiecia podreczna ---
static uint8_t* g_widok;                           // to, co widzi uruchomiony system
struct Oczekujacy { uint64_t lba; uint8_t d[512]; };
static std::vector<Oczekujacy> g_ocz;
static Tryb g_tryb = Tryb::Brak; static uint64_t g_kiedy = 0; static uint32_t g_ziarno = 1;
static void utrwal(const Oczekujacy& o) {
    if (*g_cof_n >= COF_MAKS) { std::fprintf(stderr, "za maly dziennik cofania\n"); std::_Exit(1); }
    auto& c = g_cof[(*g_cof_n)++]; c.lba = o.lba; std::memcpy(c.stare, g_dysk + o.lba * 512, 512);
    std::memcpy(g_dysk + o.lba * 512, o.d, 512);
}
static void cofnij_do(uint64_t n) { while (*g_cof_n > n) { const auto& c = g_cof[--*g_cof_n]; std::memcpy(g_dysk + c.lba * 512, c.stare, 512); } }
static bool usterka() { ++w->zdarzenia; return g_tryb != Tryb::Brak && (w->zdarzenia == g_kiedy || (g_tryb == Tryb::BladTrwaly && w->zdarzenia > g_kiedy)); }
static void zanik() {
    std::mt19937 los(g_ziarno);
    if (g_tryb == Tryb::ZanikZachowuje) for (const auto& o : g_ocz) utrwal(o);
    if (g_tryb == Tryb::ZanikMiesza) for (const auto& o : g_ocz) if (los() & 1) utrwal(o);
    std::_Exit(ZANIK);
}
static bool jest_zanik() { return g_tryb == Tryb::ZanikGubi || g_tryb == Tryb::ZanikZachowuje || g_tryb == Tryb::ZanikMiesza; }
static uint64_t g_zly_lba = 0;                     // sektor, ktorego nie da sie odczytac (0 = brak)
static BlockError d_czytaj(BlockDevice*, uint64_t s, uint32_t n, void* b) { if (s + n > SEKTORY || (g_zly_lba && g_zly_lba >= s && g_zly_lba < s + n)) return BlockError::IOError; std::memcpy(b, g_widok + s * 512, size_t(n) * 512); return BlockError::Ok; }
static BlockError d_pisz(BlockDevice*, uint64_t s, uint32_t n, const void* b) {
    if (s + n > SEKTORY) return BlockError::IOError;
    const bool u = usterka();
    if (u && !jest_zanik() && g_tryb != Tryb::BladFlush) return BlockError::IOError;
    for (uint32_t i = 0; i < n; ++i) { Oczekujacy o; o.lba = s + i; std::memcpy(o.d, static_cast<const uint8_t*>(b) + 512 * i, 512); g_ocz.push_back(o); }
    if (u && jest_zanik()) zanik();
    std::memcpy(g_widok + s * 512, b, size_t(n) * 512);
    return BlockError::Ok;
}
static BlockError d_flush(BlockDevice*) {
    if (usterka()) { if (jest_zanik()) zanik(); return BlockError::IOError; }
    for (const auto& o : g_ocz) utrwal(o);
    g_ocz.clear();
    return BlockError::Ok;
}
static BlockError d_rewaliduj(BlockDevice*) { return BlockError::Ok; }
static const BlockOperations g_ops = {d_czytaj, d_pisz, d_flush, d_rewaliduj};
static Storage::Device g_urz, g_klon;
static void podlacz(bool klon = false) {
    for (Storage::Device* d : {&g_urz, &g_klon}) {
        *d = {}; d->ops = &g_ops; d->total_sectors = SEKTORY; d->logical_sector_size = d->physical_sector_size = 512;
        d->max_transfer_sectors = 128; d->device_type = BlockDeviceType::VirtIO; d->sync_state();
    }
    blokowy_inicjalizuj(); CHECK(blokowy_zarejestruj_dysk(&g_urz));
    if (klon) CHECK(blokowy_zarejestruj_dysk(&g_klon));       // ta sama zawartosc = te same GUID
}

// --- otoczenie jadra ---
int aktualny_pid = 1;
static long g_przydzialy = 0, g_zly_przydzial = -1, g_zywe = 0;
// Zwykle czesci: malloc pod ASan. Aktualizacja nie ma prawa trzymac pakietu ani jadra w pamieci, wiec limit jest staly,
// niezalezny od ich wielkosci. Czesc "sterta": prawdziwy alokator jadra (heap.cpp) na 16 MiB.
static size_t g_sterta = 0, g_szczyt = 0; static bool g_limit = false, g_prawdziwa = false;
constexpr size_t LIMIT_AKTUALIZACJI = 576u << 10, NAGL = 16, STERTA = 16u << 20;
void* sterta_kmalloc(uint64_t); void sterta_kfree(void*);              // heap.cpp z przemianowanymi symbolami
uint64_t host_memory_irq_save() { return 0; }
void host_memory_irq_restore(uint64_t) {}
static uint64_t g_najwiekszy = 0, g_odmowa = 0, g_wolny_przy_odmowie = 0, g_szczyt_sterty = 0;
void* kmalloc(size_t n) {
    if (++g_przydzialy == g_zly_przydzial) return nullptr;
    if (g_prawdziwa) {
        void* p = sterta_kmalloc(n);
        if (p) { std::memset(p, 0xCC, n); ++g_zywe; } else { g_odmowa = n; g_wolny_przy_odmowie = heap_najwiekszy_wolny(); }
        g_najwiekszy = std::max<uint64_t>(g_najwiekszy, n); g_szczyt_sterty = std::max(g_szczyt_sterty, heap_zajete_bajty());
        return p;
    }
    if (g_limit && g_sterta + n > LIMIT_AKTUALIZACJI) return nullptr;
    auto* p = static_cast<uint8_t*>(std::malloc(n + NAGL)); std::memcpy(p, &n, sizeof(n)); std::memset(p + NAGL, 0xCC, n);
    ++g_zywe; if (g_limit) { g_sterta += n; if (g_sterta > g_szczyt) g_szczyt = g_sterta; }
    return p + NAGL;
}
void kfree(void* p) {
    if (!p) return;
    --g_zywe;
    if (g_prawdziwa) return sterta_kfree(p);
    auto* b = static_cast<uint8_t*>(p) - NAGL; size_t n; std::memcpy(&n, b, sizeof(n)); if (g_limit) g_sterta -= n; std::free(b);
}
void wypisz_log(const char* s) { const size_t n = std::strlen(w->log), k = std::strlen(s); if (n + k + 2 < sizeof(w->log)) { std::memcpy(w->log + n, s, k); w->log[n + k] = '\n'; w->log[n + k + 1] = 0; } }
void klog_serial(const char* s) { wypisz_log(s); }
void klog_serial(const char* s, uint32_t) { wypisz_log(s); }
bool acpi_wykonaj_restart() { return false; }
bool pobierz_czas_rtc_bezpiecznie(czas_rtc*) { return false; }
bool hpet_dostepny() { return false; }
uint64_t czas_monotoniczny_ns() { return 0; }
bool instalator_tryb() { return false; }
bool instalator_system_zainstalowany() { return true; }
static uint8_t g_guid_bsp[16];
const uint8_t* instalator_bsp_wymagany() { return g_guid_bsp; }
// Pamiec programu: jedyny dozwolony adres to bufor stanu aplikacji (granica Ring 3 jest tu atrapa, SMAP nie jest badany).
static BwsOtaStatus g_status_aplikacji;
bool skopiuj_string_z_uzytkownika(char*, const char*, size_t) { return false; }
bool czy_bezpieczny_zakres_uzytkownika_do_zapisu(void* p, size_t n) { return p == &g_status_aplikacji && n == sizeof(g_status_aplikacji); }
bool skopiuj_do_przestrzeni_uzytkownika(void* p, const void* z, size_t n) { if (!czy_bezpieczny_zakres_uzytkownika_do_zapisu(p, n)) return false; std::memcpy(p, z, n); return true; }
extern "C" {
void* identity_test_calloc(size_t n, size_t s) { return std::calloc(n, s); }
void identity_test_free(void* p) { std::free(p); }
bool kernel_siec_dns(const char*, uint8_t*) { return false; }
bool kernel_siec_pobierz_http(uint8_t*, const char*, const char*, char*, uint32_t, const char*) { return false; }
bool kernel_siec_pobierz_https(uint8_t*, const char*, const char*, char*, uint32_t, const char*) { return false; }
void bursztyn_crypto_yield_point(void) {}
}
uint32_t tcp_zapisano_bajtow = 0;
[[noreturn]] void akt_test_restart() { std::_Exit(RESTART); }
static bool log_ma(const char* s) { return std::strstr(w->log, s) != nullptr; }

// --- wydania testowe: wersja 1.0.N, jadro ELF z numerem w tresci, program i konfiguracja tej samej wersji ---
static size_t g_jadro = 0;                        // czesc "pelne": jadro wielkosci prawdziwego
static Bajty jadro(int wersja) {
    Bajty d(g_jadro + 40000 + wersja * 4096);
    for (size_t i = 0; i < d.size(); ++i) d[i] = uint8_t(i * 31 + wersja * 7);
    std::memset(d.data(), 0, 128);
    std::memcpy(d.data(), "\177ELF\2\1\1", 7);
    auto le = [&](size_t o, uint64_t v, int n) { for (int i = 0; i < n; ++i) d[o + i] = uint8_t(v >> (8 * i)); };
    le(32, 64, 8); le(54, 56, 2); le(56, 1, 2); le(64, 1, 4); le(72, 4096, 8); le(96, d.size() - 4096, 8); le(104, d.size() - 4096, 8);
    le(124, uint64_t(wersja), 4);
    return d;
}
static int wersja_jadra(const Bajty& d) { return d.size() < 128 ? -1 : d[124] | d[125] << 8; }
static size_t g_duzy = 0;                         // AB_DUZE=1: program z podwojna tablica posrednia i wymiana calego cache BSP2
static Bajty program(int wersja) { Bajty d((wersja < 50 ? g_duzy : 0) + 9000 + wersja * 10); for (size_t i = 0; i < d.size(); ++i) d[i] = uint8_t(i * 13 + wersja); return d; }
struct Wpis { std::string kat, sciezka; Bajty d; };
static Bajty pakiet(const std::vector<Wpis>& p, int wersja, akt_wykaz_t* wyk) {
    Bajty b(16 + 256 * p.size()); std::memcpy(b.data(), "BAKT", 4); b[4] = 1; b[8] = uint8_t(p.size());
    for (size_t i = 0; i < p.size(); ++i) {
        const uint64_t off = b.size(), n = p[i].d.size(); b.insert(b.end(), p[i].d.begin(), p[i].d.end());
        uint8_t* e = b.data() + 16 + 256 * i; std::memcpy(e, p[i].kat.data(), p[i].kat.size()); std::memcpy(e + 32, p[i].sciezka.data(), p[i].sciezka.size());
        std::memcpy(e + 160, &off, 8); std::memcpy(e + 168, &n, 8); CHECK(aktualizacja_sha256(p[i].d.data(), n, e + 176));
    }
    *wyk = {}; wyk->wersjaformatu = 1; wyk->wersjasystemu = {1, 1, uint32_t(wersja)}; wyk->minimalnawersja = {0, 1, 0}; wyk->rozmiar = b.size();
    CHECK(aktualizacja_sha256(b.data(), b.size(), wyk->sumasha256));
    return b;
}
static std::vector<Wpis> wydanie(int v) { return {{"jadro", "system_operacyjny.bin", jadro(v)}, {"aplikacje", "nowy.bur", program(v)}, {"konfig", "wydanie.cfg", program(v + 100)}}; }

// --- "uruchomienia" w osobnych procesach ---
static int proces(const std::function<int()>& f) {
    std::fflush(stdout); w->log[0] = 0; w->zdarzenia = 0;
    const pid_t p = fork();
    if (!p) {
        std::_Exit(f());
    }
    int st = 0; waitpid(p, &st, 0);
    if (!WIFEXITED(st) || WEXITSTATUS(st) == 1 || WEXITSTATUS(st) > 100) { std::fprintf(stderr, "FAIL proces: status %d [%s]\n%s\n", st, g_opis.c_str(), w->log); std::exit(1); }
    return WEXITSTATUS(st);
}
static int g_memfd;
static void otworz_widok() { g_widok = static_cast<uint8_t*>(mmap(nullptr, SEKTORY * 512, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_NORESERVE, g_memfd, 0)); CHECK(g_widok != MAP_FAILED); g_ocz.clear(); }
static uint8_t g_ram[16 * 1024 * 1024];
static Storage::Partition g_esp, g_bsp;
static bool montuj(bool klon = false) {
    podlacz(klon);
    uint32_t ile = 0;
    if (!blokowy_znajdz_bsp_guid(g_guid_bsp, &g_bsp, &ile)) return false;
    psf_ustaw_partycje(&g_bsp); inicjalizuj_psf(g_ram, sizeof(g_ram));
    return psf_weryfikuj_dysk() && blokowy_esp_systemowy(&g_esp);
}
// BPR: ta sama kolejnosc co wybierz_slot_ab() w rozruch/brb/uefi/program.cpp (tam badana przez test_brb_8r0_host).
static bool zgodne_jadro(const bursztyn_rozruch_stan& s, uint8_t slot, Bajty* wy) {
    const uint8_t* h = rozruch_skrot_slotu(&s, slot); uint8_t j[32]; uint32_t n = 0; wy->assign(16u << 20, 0);
    if (!h || !Storage::esp_odczytaj_jadro_slotu(g_esp, slot, wy->data(), uint32_t(wy->size()), &n)) return false;
    wy->resize(n); return aktualizacja_sha256(wy->data(), n, j) && !std::memcmp(j, h, 32);
}
static int bpr() {
    podlacz(); if (!blokowy_esp_systemowy(&g_esp)) return 2;
    brb::StanAb a = brb::rozstrzygnij_ab(g_widok + 2046 * 512, g_widok + 2047 * 512);
    if (a.blad != brb::BladStanu::Brak) return 3;
    Bajty j; w->proba = 0;
    uint8_t slot = a.stan.slot_potwierdzony; bursztyn_rozruch_stan n = a.stan;
    if (a.kandydat <= 1 || a.wyczerpany) {
        if (!a.wyczerpany && zgodne_jadro(a.stan, a.kandydat, &j)) {
            if (rozruch_zuzyj_probe(&n) && Storage::rozruch_zapisz_sektory(&g_urz, &n)) { slot = a.kandydat; w->proba = 1; }
        } else if (rozruch_wykonaj_rollback(&n)) (void)Storage::rozruch_zapisz_sektory(&g_urz, &n);
    }
    if (!zgodne_jadro(a.stan, slot, &j)) return 4;
    w->slot = slot; w->wersja = wersja_jadra(j);
    return 0;
}
static bool plik_rowny(const std::string& s, const Bajty& d) {
    Bajty b(d.size() + 1); uint32_t got = 0, n = rozmiar_pliku(s.c_str()); if (n != d.size()) return false;
    for (uint32_t i = 0; i < n; i += 4096) { const uint32_t k = std::min(4096u, n - i); if (!czytaj_fragment_pliku(s.c_str(), i, reinterpret_cast<char*>(b.data() + i), k, &got) || got != k) return false; }
    return !std::memcmp(b.data(), d.data(), n);
}
static bool zapisz_plik(const std::string& s, const Bajty& d) {
    (void)usun_twor(s.c_str()); if (!utworz_plik(s.c_str())) return false;
    for (uint32_t i = 0; i < d.size(); i += 4096) if (!zapisz_fragment_pliku(s.c_str(), i, reinterpret_cast<const char*>(d.data() + i), std::min<uint32_t>(4096, uint32_t(d.size()) - i))) return false;
    return true;
}
static uint32_t* mbi(int slot) {
    static uint32_t m[32]; std::memset(m, 0, sizeof(m)); m[0] = sizeof(m); m[2] = 1; m[3] = 8 + 40;
    std::snprintf(reinterpret_cast<char*>(m + 4), 40, "bursztyn.installed=1 bursztyn.slot=%c", slot ? 'B' : 'A'); m[14] = 0; m[15] = 8; return m;
}
// Jadro: montaz, kontrola slotu, przepisanie wbudowanych programow, pulpit, potwierdzenie.
static int system_start(bool pulpit) {
    w->zamontowany = montuj(); if (!w->zamontowany) return 5;
    aktualizacja_sprawdz_rozruch(uint64_t(uintptr_t(mbi(w->slot))));
    const std::string s = w->slot ? "/sloty/b" : "/sloty/a";
    // Program i konfiguracja musza pochodzic z tego samego wydania co uruchomione jadro.
    w->wykaz_zgodny = plik_rowny(s + "/programy/nowy.bur", program(w->wersja)) && plik_rowny(s + "/system/konfig/wydanie.cfg", program(w->wersja + 100)) &&
                      plik_rowny(s + "/programy/podkatalog/tylko-iso.cebula", program(55)) && plik_rowny("/dane/dokument.txt", program(77));
    if (!pulpit) return 0;
    (void)zapisz_plik("/programy/wbudowany.bur", program(w->wersja + 200)); (void)psf_flush_cache();
    w->potwierdzony = aktualizacja_potwierdz_rozruch();
    return 0;
}
struct Wynik { int slot, wersja, restarty; bool ok; std::string powod; };
// Uruchamia dysk az do pulpitu; najwyzej `maks` restartow.
static Wynik uruchom(bool pulpit = true) {
    Wynik r{-1, -1, 0, false, ""};
    for (; r.restarty < 3; ++r.restarty) {
        int k = proces([] { otworz_widok(); return bpr(); });
        if (k) { r.powod = "BPR kod " + std::to_string(k); return r; }
        k = proces([&] { otworz_widok(); return system_start(pulpit); });
        if (k == RESTART) continue;
        r.slot = w->slot; r.wersja = w->wersja;
        if (k) { r.powod = "jadro kod " + std::to_string(k); return r; }
        r.ok = w->wykaz_zgodny && (!pulpit || w->potwierdzony); if (!r.ok) r.powod = "pliki slotu niezgodne z jadrem"; return r;
    }
    r.powod = "petla restartow"; return r;
}
static const char* const PLIK_PAKIETU = "/aktualizacje/pobieranie.tmp";
// Instalacja aktualizacji w dzialajacym systemie `slot`. 0 = przyjeta, 10 = odrzucona.
static int zainstaluj(int slot, const std::vector<Wpis>& p, int v, const std::function<void()>& przed = {}, bool klon = false) {
    return proces([&] {
        otworz_widok(); w->zamontowany = montuj(klon); if (!w->zamontowany) return 5;
        psf_ustaw_aktywny_slot(uint8_t(slot));
        akt_wykaz_t wyk; const Bajty b = pakiet(p, v, &wyk);
        CHECK(zapisz_plik(PLIK_PAKIETU, b) && psf_flush_cache()); w->cof_przed = *g_cof_n;
        g_przydzialy = 0; w->zdarzenia = 0; const long zywe = g_zywe;
        if (przed) przed();
        g_szczyt = g_sterta = 0; g_limit = true;
        const bool ok = aktualizacja_zainstaluj_plik(PLIK_PAKIETU, &wyk);
        g_limit = false; w->szczyt = g_szczyt; g_tryb = Tryb::Brak; w->proba = int(g_przydzialy); CHECK(g_zywe == zywe);
        w->wynik = ok; return ok ? 0 : 10;
    });
}
static bursztyn_rozruch_stan stan() { const auto a = brb::rozstrzygnij_ab(g_dysk + 2046 * 512, g_dysk + 2047 * 512); CHECK(a.blad == brb::BladStanu::Brak); return a.stan; }
static void psuj(uint64_t lba, unsigned b = 100) { Oczekujacy o; o.lba = lba; std::memcpy(o.d, g_dysk + lba * 512, 512); o.d[b] ^= 0x10; utrwal(o); }
static uint64_t lba_jadra(int slot) { const uint8_t* p = g_dysk + 2048 * 512; uint32_t fat; std::memcpy(&fat, p + 36, 4); return 2048 + 32 + 2ull * fat + ((slot ? Storage::EspObszarB : Storage::EspObszarA) - 2) * 8ull; }

static void zbuduj_dysk() {
    CHECK(proces([] {
        otworz_widok(); podlacz(); blokowy_zezwol_instalatorowi(0, true);
        Storage::Device* d = blokowy_dysk(0); Storage::Layout l; CHECK(Storage::plan(d, &l));
        uint8_t dysk[16], esp[16], bsp[16]; for (int i = 0; i < 16; ++i) dysk[i] = uint8_t(i * 17 + 3); dysk[7] = 0x44; dysk[8] = 0x88;
        CHECK(Storage::gpt_write(d, l, dysk)); Storage::gpt_guid_partycji(dysk, 0, esp); Storage::gpt_guid_partycji(dysk, 1, bsp);
        static char cfg[RozruchNatywny::KONFIGURACJA_MAKS]; const uint32_t n = RozruchNatywny::konfiguracja(dysk, esp, bsp, cfg, sizeof(cfg)); CHECK(n);
        const Bajty j = jadro(0), efi = program(300);
        static Storage::FatInstallState f{}; CHECK(Storage::fat_install_start_natywny(l.esp, {efi.data(), uint32_t(efi.size())}, {j.data(), uint32_t(j.size())}, {reinterpret_cast<uint8_t*>(cfg), n}, &f));
        while (!f.complete) CHECK(Storage::fat_install_step(&f));
        psf_ustaw_partycje(nullptr); inicjalizuj_psf(g_ram, sizeof(g_ram));     // instalator dziala z PSF w RAM
        CHECK(psf_formatuj_instalacje(l.bsp)); psf_ustaw_aktywny_slot(0);
        for (const char* k : {"/sloty", "/sloty/a", "/sloty/b", "/sloty/a/programy", "/sloty/a/system", "/sloty/b/programy", "/sloty/b/system", "/sloty/a/system/konfig", "/sloty/a/programy/podkatalog", "/aktualizacje", "/dane"}) CHECK(zapewnij_katalog(k));
        CHECK(zapisz_plik("/programy/nowy.bur", program(0)) && zapisz_plik("/system/konfig/wydanie.cfg", program(100)) && zapisz_plik("/programy/podkatalog/tylko-iso.cebula", program(55)) && zapisz_plik("/dane/dokument.txt", program(77)));
        CHECK(psf_flush_cache() && psf_znacznik_instalacji(dysk, true));
        bursztyn_rozruch_stan s{}; rozruch_stan_poczatkowy(&s, 0, 1, 0); CHECK(aktualizacja_sha256(j.data(), j.size(), s.sha256_jadro_a)); rozruch_podpisz_rekord(&s);
        CHECK(Storage::rozruch_zapisz_sektory(d, &s) && d->flush() == BlockError::Ok);
        return 0;
    }) == 0);
    std::memcpy(g_guid_bsp, g_dysk + 2 * 512 + 128 + 16, 16);
}

static void przebieg() {
    g_opis = "instalacja A, potem naprzemienne aktualizacje";
    Wynik r = uruchom(); CHECK(r.ok && r.slot == 0 && r.wersja == 0 && !r.restarty);
    const Bajty a(g_dysk + lba_jadra(0) * 512, g_dysk + lba_jadra(0) * 512 + 64 * 1024);
    for (int v = 1; v <= 6; ++v) {
        const int z = (v - 1) & 1, cel = v & 1;
        CHECK(zainstaluj(z, wydanie(v), v) == 0); CHECK(stan().stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY && stan().slot_potwierdzony == z && stan().licznik_prob == 0);
        if (v == 1) CHECK(!std::memcmp(a.data(), g_dysk + lba_jadra(0) * 512, a.size()));
        r = uruchom(); CHECK(r.ok && r.slot == cel && r.wersja == v && !r.restarty && log_ma("potwierdzony."));
        CHECK(stan().slot_potwierdzony == cel && stan().slot_oczekujacy == BURSZTYN_SLOT_NIEZNANY);
        r = uruchom(); CHECK(r.ok && r.slot == cel);
        std::printf("aktualizacja %d: slot %c -> %c, wersja 1.1.%d potwierdzona\n", v, z ? 'B' : 'A', cel ? 'B' : 'A', v);
    }
    if (const char* p = std::getenv("AB_OBRAZ")) { FILE* f = std::fopen(p, "wb"); CHECK(f); static const uint8_t zera[4096]{};   // do fsck.fat, plik rzadki
        for (uint64_t i = 0; i < SEKTORY * 512 / 4096; ++i) if (std::memcmp(g_dysk + i * 4096, zera, 4096)) { std::fseek(f, long(i * 4096), SEEK_SET); std::fwrite(g_dysk + i * 4096, 1, 4096, f); }
        CHECK(!ftruncate(fileno(f), off_t(SEKTORY * 512)) && !std::fclose(f)); }
    g_opis = "pakiet bez jadra"; CHECK(zainstaluj(0, {{"konfig", "inne.cfg", program(9)}}, 7) == 0); r = uruchom(false); CHECK(w->slot == 1 && w->wersja == 6);
}

static void usterki() {
    const uint64_t p0 = *g_cof_n; unsigned n = 0;
    auto start_a = [&](const char* co, int restarty = 0) { const Wynik r = uruchom(); if (!r.ok) std::fprintf(stderr, "%s: %s\n", co, r.powod.c_str()); CHECK(r.ok && r.slot == 0 && r.wersja == 0 && r.restarty == restarty); };
    auto koniec = [&](const char* co) {                 // po usterce nowa aktualizacja musi sie udac
        CHECK(zainstaluj(0, wydanie(2), 2) == 0); const Wynik r = uruchom(); CHECK(r.ok && r.slot == 1 && r.wersja == 2);
        std::printf("usterka: %s: system A dziala, kolejna aktualizacja udana\n", co); cofnij_do(p0); ++n; };
    auto oczekuje = [&](const char* co) { g_opis = co; CHECK(zainstaluj(0, wydanie(1), 1) == 0); };

    oczekuje("uszkodzone jadro oczekujace"); psuj(lba_jadra(1) + 20); start_a(g_opis.c_str()); CHECK(stan().stan_oczekujacego == BURSZTYN_STAN_NIEUDANY); koniec(g_opis.c_str());
    oczekuje("uszkodzony plik systemowy slotu oczekujacego");
    { uint64_t lba = 0; const Bajty d = program(1); for (uint64_t s = (1 + 512) * 2048; s < SEKTORY && !lba; s += 8) if (!std::memcmp(g_dysk + s * 512, d.data(), 4096)) { // kopia robocza lub slot
            CHECK(!lba); if (proces([&] { otworz_widok(); if (!montuj()) return 5; uint64_t x = 0; return psf_lba_bloku_pliku("/sloty/b/programy/nowy.bur", 0, &x) && x == s ? 0 : 10; }) == 0) lba = s; }
      CHECK(lba); psuj(lba); }
    start_a(g_opis.c_str(), 1); koniec(g_opis.c_str());
    oczekuje("brakujacy plik slotu"); CHECK(proces([] { otworz_widok(); if (!montuj()) return 5; return usun_twor("/sloty/b/system/konfig/wydanie.cfg") && psf_flush_cache() ? 0 : 10; }) == 0); start_a(g_opis.c_str(), 1); koniec(g_opis.c_str());
    oczekuje("brak wykazu slotu"); CHECK(proces([] { otworz_widok(); if (!montuj()) return 5; return usun_twor("/sloty/b/system/pliki.slotu") && psf_flush_cache() ? 0 : 10; }) == 0); start_a(g_opis.c_str(), 1); koniec(g_opis.c_str());
    oczekuje("system oczekujacy zawiesil sie przed pulpitem"); { const Wynik r = uruchom(false); CHECK(r.slot == 1 && r.wersja == 1); } start_a(g_opis.c_str()); CHECK(stan().stan_oczekujacego == BURSZTYN_STAN_NIEUDANY); start_a(g_opis.c_str()); koniec(g_opis.c_str());
    for (int k = 0; k < 2; ++k) { oczekuje(k ? "uszkodzona druga kopia stanu" : "uszkodzona pierwsza kopia stanu"); psuj(2046 + k); const Wynik r = uruchom(); CHECK(r.ok && r.slot == 1 && r.wersja == 1); CHECK(brb::rozstrzygnij_ab(g_dysk + 2046 * 512, g_dysk + 2047 * 512).kopie_poprawne == 3); std::printf("usterka: %s: slot B uruchomiony, obie kopie naprawione\n", g_opis.c_str()); cofnij_do(p0); ++n; }
    g_opis = "obie kopie stanu uszkodzone"; psuj(2046); psuj(2047); { const Wynik r = uruchom(); CHECK(!r.ok && r.powod == "BPR kod 3"); CHECK(zainstaluj(0, wydanie(1), 1) == 10); } std::printf("usterka: %s: odmowa startu i aktualizacji, bez zgadywania\n", g_opis.c_str()); cofnij_do(p0); ++n;

    // Odmowy: nic nie moze zostac zapisane.
    auto odmowa = [&](const char* co, const char* log, int slot, const std::vector<Wpis>& p, int v, const std::function<void()>& przed = {}, bool klon = false) {
        g_opis = co; const uint64_t c = w->cof_przed = *g_cof_n; CHECK(zainstaluj(slot, p, v, przed, klon) == (klon ? 5 : 10)); CHECK(*g_cof_n == w->cof_przed && (klon || w->zdarzenia == 0)); if (log) CHECK(log_ma(log)); cofnij_do(c);
        std::printf("odmowa bez zapisu: %s\n", co); ++n; };
    odmowa("dwa dyski z tym samym GUID", nullptr, 0, wydanie(1), 1, {}, true);
    odmowa("drugi dysk podlaczony w trakcie pracy", "nie jest jednoznaczny", 0, wydanie(1), 1, [] { CHECK(blokowy_zarejestruj_dysk(&g_klon)); });
    odmowa("inny GUID partycji systemowej", "nie jest jednoznaczny", 0, wydanie(1), 1, [] { g_guid_bsp[3] ^= 1; });
    odmowa("dzialajacy slot nie jest potwierdzony", "", 1, wydanie(1), 1);
    { auto p = wydanie(1); p[0].d[3] = 'X'; odmowa("jadro bez naglowka ELF", "jadro w pakiecie", 0, p, 1); p = wydanie(1); p.push_back({"boot", "drugie.bin", jadro(2)}); odmowa("dwa jadra w pakiecie", "jadro w pakiecie", 0, p, 1); }
    { g_opis = "brak miejsca"; CHECK(proces([] { otworz_widok(); if (!montuj()) return 5; PsfStatystyki s{}; const Bajty d(4096, 1);
          for (int i = 0; i < 40; ++i) { const std::string f = "/dane/wypelniacz" + std::to_string(i); if (!utworz_plik(f.c_str())) break; for (uint32_t o = 0; o < 6u << 20; o += 4096) { if ((o & 0xFFFFF) == 0 && (!psf_statystyki(&s) || s.wolne_bajty < (3u << 20))) return psf_flush_cache() ? 0 : 10; if (!zapisz_fragment_pliku(f.c_str(), o, reinterpret_cast<const char*>(d.data()), 4096)) break; } }
          return psf_flush_cache() ? 0 : 10; }) == 0);
      odmowa("brak miejsca na partycji systemowej", "za malo miejsca", 0, wydanie(1), 1); start_a("brak miejsca"); cofnij_do(p0); }

    // Kazdy przydzial pamieci w aktualizacji.
    g_opis = "liczba przydzialow"; CHECK(zainstaluj(0, wydanie(1), 1) == 0); const int przydzialy = w->proba; cofnij_do(p0);
    for (int i = 1; i <= przydzialy; ++i) { g_opis = "brak pamieci, przydzial " + std::to_string(i); const int k = zainstaluj(0, wydanie(1), 1, [&] { g_zly_przydzial = i; }); const Wynik r = uruchom(); CHECK(r.ok && r.slot == (k ? 0 : 1) && r.wersja == (k ? 0 : 1)); cofnij_do(p0); }
    std::printf("brak pamieci: %d przydzialow, za kazdym razem dziala kompletny slot\n", przydzialy);
    std::printf("usterki: %u scenariuszy\n", n);
}

// Usterka w kazdym zdarzeniu zapisu/FLUSH aktualizacji, a potem startu slotu oczekujacego.
static void zasilanie(uint64_t krok, int tylko) {
    const uint64_t p0 = *g_cof_n;
    static const char* nazwy[] = {"", "zanik: zapisy oczekujace zgubione", "zanik: zachowane", "zanik: wymieszane", "blad zapisu", "blad FLUSH", "blad trwaly urzadzenia"};
    const Tryb tryby[] = {Tryb::ZanikGubi, Tryb::ZanikZachowuje, Tryb::ZanikMiesza, Tryb::BladZapisu, Tryb::BladFlush, Tryb::BladTrwaly};
    g_opis = "liczba zdarzen"; CHECK(zainstaluj(0, wydanie(1), 1) == 0); const uint64_t ile = w->zdarzenia; std::printf("aktualizacja: %llu zdarzen zapisu i FLUSH, krok %llu\n", (unsigned long long)ile, (unsigned long long)krok); cofnij_do(p0);
    for (Tryb t : tryby) {
        if (tylko && int(t) != tylko) continue;
        unsigned stary = 0, nowy = 0, bez_startu = 0, razem = 0; std::string pierwszy;
        for (uint64_t k = 1; k <= ile; k += (k + 40 > ile ? 1 : krok)) {
            g_opis = std::string("aktualizacja, ") + nazwy[int(t)] + ", zdarzenie " + std::to_string(k);
            const int kod = zainstaluj(0, wydanie(1), 1, [&] { g_tryb = t; g_kiedy = k; g_ziarno = uint32_t(k * 7919); }); ++razem;
            const Wynik r = uruchom();
            if (!r.ok) { if (std::getenv("AB_POWODY")) { std::string l = w->log; std::replace(l.begin(), l.end(), '\n', '|'); std::printf("%llu %s\n", (unsigned long long)k, l.c_str()); } ++bez_startu; if (pierwszy.empty()) pierwszy = g_opis + ": " + r.powod; }
            else { CHECK((r.slot == 0 && r.wersja == 0) || (r.slot == 1 && r.wersja == 1)); if (kod == 0) CHECK(r.slot == 1); (r.slot ? nowy : stary)++; }
            cofnij_do(p0);
        }
        std::printf("%s: %u prob, stary slot %u, nowy slot %u, BEZ STARTU %u%s%s\n", nazwy[int(t)], razem, stary, nowy, bez_startu, pierwszy.empty() ? "" : " - ", pierwszy.c_str()); std::fflush(stdout);
        CHECK(!bez_startu);
    }
}

// Usterka w kazdym zdarzeniu pierwszego startu slotu oczekujacego: zapis proby w BPR, montaz, potwierdzenie.
static void start_oczekujacego() {
    CHECK(zainstaluj(0, wydanie(1), 1) == 0); const uint64_t p0 = *g_cof_n; unsigned stary = 0, nowy = 0, prob = 0;
    for (int etap = 0; etap < 2; ++etap) for (int t = 1; t <= 6; ++t) for (uint64_t k = 1;; ++k) {
        g_opis = std::string(etap ? "start systemu" : "BPR") + ", tryb " + std::to_string(t) + ", zdarzenie " + std::to_string(k);
        if (etap) CHECK(proces([] { otworz_widok(); return bpr(); }) == 0);
        const int kod = proces([&] { otworz_widok(); g_tryb = Tryb(t); g_kiedy = k; g_ziarno = uint32_t(k * 104729 + t); return etap ? system_start(true) : bpr(); });
        const bool koniec = w->zdarzenia < k, potw = etap && kod == 0 && w->potwierdzony;
        if (!etap && kod == 0 && w->slot == 1) CHECK(stan().licznik_prob == 1);          // slot oczekujacy tylko po trwalym zapisie proby
        const Wynik r = uruchom(); if (!r.ok) std::fprintf(stderr, "%s\n", r.powod.c_str());
        CHECK(r.ok && r.wersja == r.slot); if (potw) CHECK(r.slot == 1);
        (r.slot ? nowy : stary)++; ++prob; cofnij_do(p0); if (koniec) break;
    }
    std::printf("usterki pierwszego startu: %u prob, stary slot %u, nowy slot %u, bez startu 0\n", prob, stary, nowy);
}

// Jadro wielkosci prawdziwego: pakiet z jadrem i pakiet bez jadra (kopia miedzy slotami ESP) i stalym limicie pamieci.
static void pelne() {
    g_opis = "jadro 9,6 MiB"; Wynik r = uruchom(); CHECK(r.ok && r.slot == 0);
    CHECK(zainstaluj(0, wydanie(1), 1) == 0); std::printf("pakiet z jadrem %zu KiB: dodatkowa sterta %zu KiB\n", jadro(1).size() >> 10, w->szczyt >> 10);
    r = uruchom(); CHECK(r.ok && r.slot == 1 && r.wersja == 1);
    CHECK(zainstaluj(1, {{"konfig", "wydanie.cfg", program(102)}}, 2) == 0); std::printf("pakiet bez jadra: dodatkowa sterta %zu KiB\n", w->szczyt >> 10);
    uruchom(false); CHECK(w->slot == 0 && w->wersja == 1);
    CHECK(!std::memcmp(g_dysk + lba_jadra(0) * 512, g_dysk + lba_jadra(1) * 512, jadro(1).size()));
}

// --- cala droga aplikacji na prawdziwej stercie ---
struct Podpisany { std::string wersja; Bajty akt, wykaz; int v; };
static Bajty z_pliku(const std::string& s) { FILE* f = std::fopen(s.c_str(), "rb"); CHECK(f); std::fseek(f, 0, SEEK_END); Bajty b(size_t(std::ftell(f))); std::rewind(f); CHECK(std::fread(b.data(), 1, b.size(), f) == b.size()); std::fclose(f); return b; }
static uint8_t g_arena[STERTA] __attribute__((aligned(4096)));
constexpr uint64_t MIGAWKA_HDA = 2392480;          // sizeof(HdaDiagSnapshot): trzy bufory zostaja na stale takze bez karty HDA
// Stan sterty dzialajacego systemu: pamiec podreczna BSP2 (prawdziwa, z montazu) i bufory hda_diag_inicjalizuj().
// `dziury`: do tego rozdrobnienie - male trwale bloki co 700 KiB, wiec suma wolnego miejsca nic nie znaczy.
static bool uruchom_na_stercie(bool dziury) {
    inicjalizuj_sterte_jadra(g_arena, sizeof(g_arena)); g_prawdziwa = true;
    if (!montuj()) return false;
    for (int i = 0; i < 3; ++i) CHECK(kmalloc(MIGAWKA_HDA));
    if (dziury) { std::vector<void*> tymczasowe; for (;;) { void* d = kmalloc(700u << 10); if (!d) break; tymczasowe.push_back(d); CHECK(kmalloc(256)); } for (void* d : tymczasowe) kfree(d); }
    g_odmowa = 0; psf_ustaw_aktywny_slot(uint8_t(w->slot));
    return true;
}
static proces_t* aplikacja() { static proces_t p; p.poziom_zaufania = PZB_USLUGI; p.uprawnienia = PRAWO_SIEC | PRAWO_PLIKI_CZYTAJ | PRAWO_PLIKI_ZAPISZ | PRAWO_SYSTEM_CONFIG; return &p; }
static const BwsOtaStatus& status() {              // odczyt stanu nie liczy sie do przydzialow, w ktore celuja usterki
    const long n = g_przydzialy, zly = g_zly_przydzial; g_zly_przydzial = -1; std::memset(&g_status_aplikacji, 0xEE, sizeof(g_status_aplikacji));
    CHECK(aktualizacja_bws_status(aplikacja(), uint64_t(uintptr_t(&g_status_aplikacji))) == 1); g_przydzialy = n; g_zly_przydzial = zly; return g_status_aplikacji;
}
static uint64_t polecenie(uint32_t c) { return aktualizacja_bws_polecenie(aplikacja(), c, 0); }
static Podpisany g_podpisany;
static void wgraj_podpisany() {                    // to samo robi narzedzie proby na wylaczonej maszynie
    CHECK(proces([] { otworz_widok(); if (!montuj()) return 5; return zapisz_plik("/aktualizacje/bursztyn-" + g_podpisany.wersja + ".akt", g_podpisany.akt) && zapisz_plik("/aktualizacje/wykazaktualizacji.wykaz", g_podpisany.wykaz) && psf_flush_cache() ? 0 : 10; }) == 0);
}
static void opisz(const char* co, uint64_t przed) {
    std::printf("%s: zajete przed %llu B, najwiekszy pojedynczy przydzial %llu B, szczyt %llu B (+%llu B), najwiekszy wolny blok %llu B\n", co, (unsigned long long)przed, (unsigned long long)g_najwiekszy,
                (unsigned long long)g_szczyt_sterty, (unsigned long long)(g_szczyt_sterty - przed), (unsigned long long)heap_najwiekszy_wolny());
}
// Sprawdz -> Pobierz -> Zainstaluj, z kontrola stanu, ktory widzi aplikacja. 0 = przyjeta, 10 = odmowa Pobierz, 11 = odmowa Zainstaluj.
static int klikaj(bool opis, bool pierwszy_raz = true) {
    const long zywe = g_zywe; const uint64_t przed = heap_zajete_bajty(); g_najwiekszy = 0; g_szczyt_sterty = przed;
    CHECK(polecenie(BWS_OTA_CMD_SPRAWDZ) == BWS_OTA_BLAD_BRAK);
    { const auto& s = status(); CHECK(s.stan == BWS_OTA_STAN_DOSTEPNA && s.podpis_ok && (!s.sha256_ok || !pierwszy_raz) && s.rozmiar_pakietu == g_podpisany.akt.size()); }   // zgodnosc dopiero po sprawdzeniu
    uint64_t k = polecenie(BWS_OTA_CMD_POBIERZ); int kod = 0;
    { const auto& s = status(); if (k) { CHECK(s.stan == BWS_OTA_STAN_BLAD && s.kod_bledu == k && s.komunikat[0] && !s.sha256_ok); kod = 10; } else CHECK(s.stan == BWS_OTA_STAN_POBRANA && s.sha256_ok); }
    if (!kod) { k = polecenie(BWS_OTA_CMD_INSTALUJ); const auto& s = status(); if (k) { CHECK(s.stan == BWS_OTA_STAN_BLAD && s.kod_bledu == k && s.komunikat[0]); kod = 11; } else CHECK(s.stan == BWS_OTA_STAN_WYMAGA_RESTARTU && s.restart_wymagany); }
    if (opis) opisz(kod ? "aktualizacja odrzucona" : "aktualizacja przyjeta", przed);
    if (kod && opis) std::printf("  odmowa: przydzial %llu B przy najwiekszym wolnym bloku %llu B; komunikat: %s\n", (unsigned long long)g_odmowa, (unsigned long long)g_wolny_przy_odmowie, g_status_aplikacji.komunikat);
    CHECK(g_zywe == zywe && heap_zajete_bajty() == przed);                  // zadnych wyciekow, takze po odmowie
    return kod;
}
static void przygotuj_podpisany() {
    const char* kat = std::getenv("AB_PODPISANY"); CHECK(kat); const char* v = std::getenv("AB_PODPISANY_WERSJA"); g_podpisany.wersja = v ? v : "1.0.2";
    g_podpisany.akt = z_pliku(std::string(kat) + "/bursztyn-" + g_podpisany.wersja + ".akt"); g_podpisany.wykaz = z_pliku(std::string(kat) + "/" + g_podpisany.wersja + ".wykaz");
    std::printf("pakiet %s: %zu B\n", g_podpisany.wersja.c_str(), g_podpisany.akt.size());
    const Wynik r = uruchom(); CHECK(r.ok && r.slot == 0); wgraj_podpisany();
}
static bool slot_a_nietkniety() {                  // A nadal startuje, a stan nie wskazuje oczekujacego slotu
    const bool bez = stan().slot_oczekujacy == BURSZTYN_SLOT_NIEZNANY || stan().stan_oczekujacego != BURSZTYN_STAN_OCZEKUJACY; const Wynik r = uruchom(); return bez && r.ok && r.slot == 0 && r.wersja == 0;
}
static bool jadro_b_z_pakietu() {                  // jadro na ESP = bajty z pakietu (wpis "jadro" z tabeli)
    const Bajty& a = g_podpisany.akt;
    for (uint32_t i = 0; i < a[8]; ++i) { const uint8_t* e = a.data() + 16 + 256 * i; uint64_t off, n; std::memcpy(&off, e + 160, 8); std::memcpy(&n, e + 168, 8); if (!std::strcmp(reinterpret_cast<const char*>(e), "jadro")) return !std::memcmp(g_dysk + lba_jadra(1) * 512, a.data() + off, n); }
    return false;
}
static void sterta() {
    przygotuj_podpisany(); const uint64_t p0 = *g_cof_n; const Bajty a(g_dysk + lba_jadra(0) * 512, g_dysk + lba_jadra(0) * 512 + 64 * 1024);
    for (int dziury = 0; dziury < 2; ++dziury) {
        g_opis = dziury ? "sterta rozdrobniona" : "sterta dzialajacego systemu";
        const int kod = proces([&] { otworz_widok(); w->slot = 0; if (!uruchom_na_stercie(dziury)) return 5; std::printf("%s\n", g_opis.c_str()); const int k = klikaj(true); std::fflush(stdout); return k; });
        CHECK(kod == 0); CHECK(stan().slot_oczekujacy == BURSZTYN_SLOT_B && stan().stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY && stan().slot_potwierdzony == 0);
        CHECK(jadro_b_z_pakietu() && !std::memcmp(a.data(), g_dysk + lba_jadra(0) * 512, a.size()));
        CHECK(proces([] { otworz_widok(); return bpr(); }) == 0 && w->slot == 1); cofnij_do(p0);
    }
    g_opis = "powtorki po nieudanych probach"; CHECK(proces([] {      // ta sama sesja: najpierw odmowy, na koncu udana instalacja
        otworz_widok(); w->slot = 0; if (!uruchom_na_stercie(true)) return 5; const uint64_t przed = heap_zajete_bajty();
        for (int i = 0; i < 6; ++i) { g_przydzialy = 0; g_zly_przydzial = 2 + i; const int k = klikaj(false, false); g_zly_przydzial = -1; CHECK(k); CHECK(heap_zajete_bajty() == przed); if (i & 1) (void)polecenie(BWS_OTA_CMD_RESETUJ_STAN); }
        return klikaj(false, false); }) == 0);
    CHECK(proces([] { otworz_widok(); return bpr(); }) == 0 && w->slot == 1); cofnij_do(p0);
    std::printf("6 odmow z braku pamieci i udana instalacja w tej samej sesji, bez wycieku\n");
    // Podmiana pakietu miedzy Pobierz a Zainstaluj oraz uszkodzony pakiet zrodlowy.
    g_opis = "podmiana pobranego pakietu"; CHECK(proces([] {
        otworz_widok(); w->slot = 0; if (!uruchom_na_stercie(false)) return 5;
        CHECK(!polecenie(BWS_OTA_CMD_SPRAWDZ) && !polecenie(BWS_OTA_CMD_POBIERZ) && status().sha256_ok);
        const char x = 'X'; CHECK(zapisz_fragment_pliku(PLIK_PAKIETU, g_podpisany.akt.size() / 2, &x, 1) && psf_flush_cache()); w->zdarzenia = 0;
        CHECK(polecenie(BWS_OTA_CMD_INSTALUJ) == BWS_OTA_BLAD_SHA256 && !status().sha256_ok); CHECK(w->zdarzenia == 0);
        return klikaj(false); }) == 0);                              // ponowne Pobierz naprawia kopie ze zrodla
    cofnij_do(p0);
    g_opis = "uszkodzony pakiet zrodlowy"; CHECK(proces([] {
        otworz_widok(); w->slot = 0; if (!uruchom_na_stercie(false)) return 5; const char x = 'X';
        CHECK(zapisz_fragment_pliku(("/aktualizacje/bursztyn-" + g_podpisany.wersja + ".akt").c_str(), 5000, &x, 1)); const int k = klikaj(false); CHECK(rozmiar_pliku(PLIK_PAKIETU) == 0); return psf_flush_cache() ? k : 1; }) == 10);
    CHECK(slot_a_nietkniety()); cofnij_do(p0); std::printf("podmieniony i uszkodzony pakiet odrzucone, slot A dziala\n");
}
// Kazdy przydzial w calej sesji oraz przerwanie w wybranych zdarzeniach zapisu (co `krok`).
static void sterta_usterki(uint64_t krok, int tylko) {        // tylko: 0 = przydzialy, 1..6 = tryb przerwania, -1 = wszystko
    przygotuj_podpisany(); const uint64_t p0 = *g_cof_n; uint64_t zdarzenia = 0;
    g_opis = "liczba przydzialow"; CHECK(proces([] { otworz_widok(); w->slot = 0; if (!uruchom_na_stercie(false)) return 5; g_przydzialy = 0; w->zdarzenia = 0; const int k = klikaj(false); w->proba = int(g_przydzialy); return k; }) == 0);
    const int ile = w->proba; zdarzenia = w->zdarzenia; cofnij_do(p0); unsigned odmowy = 0, przyjete = 0, stary = 0, nowy = 0;
    if (tylko <= 0) for (int i = 2; i <= ile; ++i) { // 1 = wykaz w Sprawdz, bez wplywu na aktualizacje
        g_opis = "brak pamieci, przydzial " + std::to_string(i);
        const int k = proces([&] { otworz_widok(); w->slot = 0; if (!uruchom_na_stercie(false)) return 5; const long zywe = g_zywe; g_przydzialy = 0; g_zly_przydzial = i;
            (void)polecenie(BWS_OTA_CMD_SPRAWDZ); (void)polecenie(BWS_OTA_CMD_POBIERZ); const uint64_t x = polecenie(BWS_OTA_CMD_INSTALUJ); g_zly_przydzial = -1; CHECK(g_zywe == zywe); return x ? 10 : 0; });
        if (k) { CHECK(slot_a_nietkniety()); ++odmowy; } else { CHECK(jadro_b_z_pakietu()); ++przyjete; }
        cofnij_do(p0);
    }
    if (tylko <= 0) std::printf("brak pamieci w kazdym z %d przydzialow: odmowy %u (slot A dziala), przyjete %u (kompletny slot B)\n", ile, odmowy, przyjete);
    if (tylko) for (int t = tylko < 0 ? 1 : tylko; t <= (tylko < 0 ? 6 : tylko); ++t) for (uint64_t k = 1 + uint64_t(t) * krok / 7; k <= zdarzenia; k += krok) {
        g_opis = "przerwanie, tryb " + std::to_string(t) + ", zdarzenie " + std::to_string(k);
        (void)proces([&] { otworz_widok(); w->slot = 0; if (!uruchom_na_stercie(false)) return 5; w->zdarzenia = 0; g_tryb = Tryb(t); g_kiedy = k; g_ziarno = uint32_t(k * 31 + t); (void)polecenie(BWS_OTA_CMD_SPRAWDZ); (void)polecenie(BWS_OTA_CMD_POBIERZ); (void)polecenie(BWS_OTA_CMD_INSTALUJ); return 0; });
        const bool oczekuje = stan().slot_oczekujacy == BURSZTYN_SLOT_B && stan().stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY;
        if (oczekuje) { CHECK(jadro_b_z_pakietu()); CHECK(proces([] { otworz_widok(); return bpr(); }) == 0 && w->slot == 1); ++nowy; } else { CHECK(slot_a_nietkniety()); ++stary; }
        cofnij_do(p0);
    }
    if (tylko) std::printf("przerwania co %llu z %llu zdarzen: slot A %u, kompletny slot B %u, bez startu 0\n", (unsigned long long)krok, (unsigned long long)zdarzenia, stary, nowy);
}

// Kazda przyczyna odmowy ma wlasny kod, komunikat i wpis w logu, zeruje postep i nie blokuje pozniejszej aktualizacji.
static void odmowa(const char* opis, uint32_t cmd, BwsOtaBlad kod) {
    g_opis = opis; w->log[0] = 0; w->zuzycie_log = 0;
    const uint64_t k = polecenie(cmd); const auto& s = status();
    if (k != kod) std::fprintf(stderr, "%s: kod %llu zamiast %u (%s)\n", opis, (unsigned long long)k, unsigned(kod), s.komunikat);
    CHECK(k == kod && s.stan == BWS_OTA_STAN_BLAD && s.kod_bledu == uint32_t(kod) && s.postep_procent == 0 && !s.restart_wymagany && s.komunikat[0]);
    CHECK(log_ma(("Odmowa, kod " + std::to_string(unsigned(kod)) + ":").c_str()));
    if (cmd != BWS_OTA_CMD_INSTALUJ) CHECK(!s.sha256_ok);   // po udanym pobraniu suma jest juz potwierdzona
    std::printf("  %-46s kod %2u  %s\n", opis, unsigned(kod), s.komunikat);
}
static void bez_pamieci(const char* opis, uint32_t cmd) { g_przydzialy = 0; g_zly_przydzial = 1; odmowa(opis, cmd, BWS_OTA_BLAD_PAMIECI); g_zly_przydzial = -1; }
static void diagnostyka(bool nosnik) {
    przygotuj_podpisany(); const uint64_t p0 = *g_cof_n;
    const std::string W = "/aktualizacje/wykazaktualizacji.wykaz", P = "/aktualizacje/bursztyn-" + g_podpisany.wersja + ".akt";
    // Blad nosnika: osobne uruchomienia, bo PSF wylacza potem zapis do restartu. Sprawny dysk po restarcie aktualizuje sie normalnie.
    const auto blad_nosnika = [&](const std::string& plik, uint32_t cmd, const char* opis) {
        CHECK(proces([&] {
            otworz_widok(); w->slot = 0; if (!uruchom_na_stercie(false)) return 5;
            if (plik == PLIK_PAKIETU) CHECK(!polecenie(BWS_OTA_CMD_SPRAWDZ) && !polecenie(BWS_OTA_CMD_POBIERZ));
            uint64_t lba = 0; CHECK(psf_flush_cache() && psf_porzuc_czyste_bloki_cache() && psf_lba_bloku_pliku(plik.c_str(), 0, &lba) && lba);
            g_zly_lba = lba; odmowa(opis, cmd, BWS_OTA_BLAD_ODCZYTU); g_zly_lba = 0;
            odmowa("  potem: zapis wylaczony do restartu", BWS_OTA_CMD_POBIERZ, BWS_OTA_BLAD_ODCZYTU); CHECK(std::strstr(status().komunikat, "Uruchom system ponownie")); return 0; }) == 0);
        CHECK(stan().slot_potwierdzony == 0 && stan().slot_oczekujacy == 0xFF); cofnij_do(p0); };
    if (nosnik) { blad_nosnika(W, BWS_OTA_CMD_SPRAWDZ, "blad odczytu wykazu z dysku"); blad_nosnika(P, BWS_OTA_CMD_POBIERZ, "blad odczytu pakietu z dysku");
    blad_nosnika(PLIK_PAKIETU, BWS_OTA_CMD_INSTALUJ, "blad odczytu pobranej kopii"); return; }
    CHECK(proces([&] {
        otworz_widok(); w->slot = 0; if (!uruchom_na_stercie(false)) return 5;
        const auto usun = [](const std::string& s) { CHECK(usun_twor(s.c_str())); };
        const auto SPR = BWS_OTA_CMD_SPRAWDZ, POB = BWS_OTA_CMD_POBIERZ, INS = BWS_OTA_CMD_INSTALUJ;
        // Stan z proby proba-20261229-064254: katalog jest, wykazu nie ma.
        usun(W); odmowa("brak pliku wykazu", SPR, BWS_OTA_BLAD_BRAK_WYKAZU);
        CHECK(!std::strcmp(g_status_aplikacji.dostepna_wersja, "") && !g_status_aplikacji.podpis_ok);
        odmowa("brak wykazu przy pobieraniu", POB, BWS_OTA_BLAD_BRAK_WYKAZU); odmowa("brak wykazu przy instalacji", INS, BWS_OTA_BLAD_BRAK_WYKAZU);
        CHECK(utworz_katalog(W.c_str())); odmowa("katalog w miejscu wykazu", SPR, BWS_OTA_BLAD_SCIEZKI); usun(W);
        CHECK(utworz_plik(W.c_str())); odmowa("pusty wykaz", SPR, BWS_OTA_BLAD_FORMATU_WYKAZU);
        CHECK(zapisz_plik(W, Bajty(5000, 'a'))); odmowa("wykaz ponad limit", SPR, BWS_OTA_BLAD_FORMATU_WYKAZU);
        CHECK(zapisz_plik(W, Bajty(700, 'a'))); odmowa("wykaz nieczytelny", SPR, BWS_OTA_BLAD_FORMATU_WYKAZU);
        { Bajty x = g_podpisany.wykaz; const std::string s(x.begin(), x.end()); const size_t i = s.find("podpis=") + 20; x[i] = x[i] == 'a' ? 'b' : 'a'; CHECK(zapisz_plik(W, x)); odmowa("zmieniony podpis", SPR, BWS_OTA_BLAD_PODPISU);
          x = g_podpisany.wykaz; const size_t j = s.find("sumasha256=") + 11; x[j] = x[j] == 'a' ? 'b' : 'a'; CHECK(zapisz_plik(W, x)); odmowa("suma pakietu zmieniona po podpisaniu", SPR, BWS_OTA_BLAD_PODPISU); CHECK(!g_status_aplikacji.podpis_ok); }
        if (const char* st = std::getenv("AB_ZA_STARY")) { CHECK(zapisz_plik(W, z_pliku(st))); odmowa("wykaz wymaga nowszego systemu", SPR, BWS_OTA_BLAD_WERSJI); }
        CHECK(zapisz_plik(W, g_podpisany.wykaz));
        bez_pamieci("brak pamieci na wykaz", SPR);
        usun(P); CHECK(!polecenie(SPR) && status().stan == BWS_OTA_STAN_DOSTEPNA && g_status_aplikacji.podpis_ok && !g_status_aplikacji.sha256_ok);
        odmowa("wykaz poprawny, brak pakietu", POB, BWS_OTA_BLAD_BRAK_PAKIETU); CHECK(g_status_aplikacji.podpis_ok); odmowa("brak pakietu przy instalacji", INS, BWS_OTA_BLAD_BRAK_PAKIETU);
        CHECK(zapisz_plik(P, Bajty(g_podpisany.akt.begin(), g_podpisany.akt.end() - 1))); odmowa("pakiet krotszy niz w wykazie", POB, BWS_OTA_BLAD_SHA256);
        { Bajty x = g_podpisany.akt; x[x.size() / 2] ^= 1; CHECK(zapisz_plik(P, x)); } odmowa("pakiet zmieniony o jeden bit", POB, BWS_OTA_BLAD_SHA256); CHECK(!g_status_aplikacji.sha256_ok);
        CHECK(zapisz_plik(P, g_podpisany.akt));
        g_przydzialy = 0; g_zly_przydzial = 2; odmowa("brak pamieci na sprawdzenie pakietu", POB, BWS_OTA_BLAD_PAMIECI); g_zly_przydzial = -1;
        CHECK(!polecenie(POB) && status().stan == BWS_OTA_STAN_POBRANA && g_status_aplikacji.sha256_ok && g_status_aplikacji.postep_procent == 100);
        g_przydzialy = 0; g_zly_przydzial = 2; odmowa("brak pamieci na instalacje po pobraniu", INS, BWS_OTA_BLAD_PAMIECI); g_zly_przydzial = -1;
        g_opis = "aktualizacja po wszystkich odmowach"; return klikaj(false, false); }) == 0);
    CHECK(jadro_b_z_pakietu() && proces([] { otworz_widok(); return bpr(); }) == 0 && w->slot == 1); cofnij_do(p0);
    g_opis = "brak katalogu aktualizacji"; CHECK(proces([&] {
        otworz_widok(); if (!montuj()) return 5; psf_ustaw_aktywny_slot(0);
        CHECK(usun_twor(W.c_str()) && usun_twor(P.c_str()) && usun_twor("/aktualizacje")); odmowa("brak katalogu aktualizacji", BWS_OTA_CMD_SPRAWDZ, BWS_OTA_BLAD_SCIEZKI); return 0; }) == 0);
}

// --- dysk prawdziwej proby (kopia obrazu, AB_DYSK): uklad plikow z instalatora, pakiety wgrane narzedziem proby ---
static int start_proby(bool potwierdz) {           // BPR juz wybral w->slot
    otworz_widok(); if (!montuj()) return 5;
    aktualizacja_sprawdz_rozruch(uint64_t(uintptr_t(mbi(w->slot))));
    if (potwierdz) CHECK(aktualizacja_potwierdz_rozruch());
    return 0;
}
static void bpr_wybral(int slot) { const int k = proces([] { otworz_widok(); return bpr(); }); if (k || w->slot != slot) std::fprintf(stderr, "BPR: kod %d, slot %d\n", k, w->slot); CHECK(k == 0 && w->slot == slot); }
static int na_dysku(const std::function<void()>& f) { return proces([&] { otworz_widok(); if (!uruchom_na_stercie(false)) return 5; f(); return psf_flush_cache() ? 0 : 1; }); }
static void dysk_bez_wykazu() {                    // dokladnie to, co zrobiono w probie proba-20261229-064254
    const int slot = stan().slot_potwierdzony; bpr_wybral(slot); CHECK(proces([] { return start_proby(true); }) == 0);
    CHECK(na_dysku([] { const auto& s = status(); CHECK(s.dostepnosc == OTA_AVAILABLE && s.stan == BWS_OTA_STAN_BEZCZYNNA); std::printf("wersja %s, slot %c\n", s.biezaca_wersja, 'A' + s.aktywny_slot);
        odmowa("Sprawdz na dysku proby", BWS_OTA_CMD_SPRAWDZ, BWS_OTA_BLAD_BRAK_WYKAZU); }) == 0);
}
static void dysk_aktualizacja(const std::string& v, bool awaria) {
    const int stary = stan().slot_potwierdzony, nowy = 1 - stary; bpr_wybral(stary); CHECK(proces([] { return start_proby(true); }) == 0);
    const Bajty j(g_dysk + lba_jadra(stary) * 512, g_dysk + lba_jadra(stary) * 512 + 9000000); static char przed[32]; char* wsp = static_cast<char*>(mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
    CHECK(na_dysku([&] {
        g_najwiekszy = 0; const uint64_t zajete = heap_zajete_bajty(); g_szczyt_sterty = zajete; g_opis = "Sprawdz"; const uint64_t k = polecenie(BWS_OTA_CMD_SPRAWDZ); const auto& s = status(); if (k) std::fprintf(stderr, "%s\n", s.komunikat);
        CHECK(!k && s.stan == BWS_OTA_STAN_DOSTEPNA && s.podpis_ok && !s.sha256_ok && v == s.dostepna_wersja && s.postep_procent == 0); std::snprintf(wsp, 32, "%s", s.biezaca_wersja);
        std::printf("Sprawdz: zainstalowana %s, dostepna %s, %llu B, kanal %s, podpis potwierdzony przez jadro\n", s.biezaca_wersja, s.dostepna_wersja, (unsigned long long)s.rozmiar_pakietu, s.kanal);
        g_opis = "Pobierz"; CHECK(!polecenie(BWS_OTA_CMD_POBIERZ) && status().stan == BWS_OTA_STAN_POBRANA && g_status_aplikacji.sha256_ok); std::printf("Pobierz: SHA-256 potwierdzony przez jadro\n");
        g_opis = "Zainstaluj"; const uint64_t i = polecenie(BWS_OTA_CMD_INSTALUJ); if (i) std::fprintf(stderr, "%s\n", status().komunikat); CHECK(!i && status().stan == BWS_OTA_STAN_WYMAGA_RESTARTU);
        opisz("Zainstaluj", zajete); }) == 0);
    std::memcpy(przed, wsp, 32); CHECK(stan().slot_potwierdzony == stary && stan().slot_oczekujacy == nowy && stan().stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY);
    CHECK(!std::memcmp(j.data(), g_dysk + lba_jadra(stary) * 512, j.size())); std::printf("stan rozruchu: potwierdzony %c, oczekuje %c; jadro slotu %c bez zmian\n", 'A' + stary, 'A' + nowy, 'A' + stary);
    bpr_wybral(nowy); CHECK(w->proba == 1); w->log[0] = 0; w->zuzycie_log = 0; CHECK(proces([&] { return start_proby(!awaria); }) == 0); CHECK(log_ma("[ROZRUCH] Pliki slotu zgodne z wykazem."));
    if (awaria) { bpr_wybral(stary); CHECK(proces([] { return start_proby(true); }) == 0); CHECK(stan().slot_potwierdzony == stary && stan().stan_oczekujacego == BURSZTYN_STAN_NIEUDANY); }
    else CHECK(stan().slot_potwierdzony == nowy && stan().stan_oczekujacego == BURSZTYN_STAN_POTWIERDZONY);
    CHECK(na_dysku([&] { const auto& s = status(); std::printf("po restarcie: wersja %s, slot %c, %s\n", s.biezaca_wersja, 'A' + s.aktywny_slot, s.komunikat);
        CHECK(s.aktywny_slot == (awaria ? stary : nowy) && std::string(s.biezaca_wersja) == (awaria ? std::string(przed) : v) && bool(s.rollback_wykryty) == awaria && s.stan == (awaria ? BWS_OTA_STAN_ROLLBACK_WYKRYTY : BWS_OTA_STAN_BEZCZYNNA)); }) == 0);
    bpr_wybral(awaria ? stary : nowy);              // kolejny zimny start, bez ponawiania nieudanego slotu
}

int main(int argc, char** argv) {
    auto wsp = [](size_t n) { void* p = mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); if (p == MAP_FAILED) std::abort(); return p; };
    w = static_cast<Wspolne*>(wsp(sizeof(Wspolne))); g_cof = static_cast<Cofniecie*>(wsp(sizeof(Cofniecie) * COF_MAKS)); g_cof_n = static_cast<uint64_t*>(wsp(8));
    const std::string co = argc > 1 ? argv[1] : "przebieg"; setvbuf(stdout, nullptr, _IOLBF, 0);   // procesy potomne koncza sie przez _Exit
    const bool proba = !co.compare(0, 5, "dysk-");
    if (proba) {                                   // zapisuje w tym pliku, wiec przyjmuje tylko kopie robocza
        const std::string s = std::getenv("AB_DYSK") ? std::getenv("AB_DYSK") : ""; struct stat st{};
        if (s.size() < 14 || s.compare(s.size() - 14, 14, "/cwiczenie.img") || (g_memfd = open(s.c_str(), O_RDWR | O_NOFOLLOW)) < 0 || fstat(g_memfd, &st) || !S_ISREG(st.st_mode)) { std::fprintf(stderr, "AB_DYSK musi wskazywac kopie robocza cwiczenie.img\n"); return 2; }
        SEKTORY = uint64_t(st.st_size) / 512;
    } else { g_memfd = memfd_create("dysk", 0); CHECK(g_memfd >= 0 && !ftruncate(g_memfd, off_t(SEKTORY * 512))); }
    g_dysk = static_cast<uint8_t*>(mmap(nullptr, SEKTORY * 512, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_NORESERVE, g_memfd, 0)); CHECK(g_dysk != MAP_FAILED);
    if (std::getenv("AB_DUZE")) g_duzy = 4300u << 10;
    if (co == "pelne") g_jadro = 9600u << 10;
    if (proba) std::memcpy(g_guid_bsp, g_dysk + 2 * 512 + 128 + 16, 16); else zbuduj_dysk();
    *g_cof_n = 0;
    if (co == "przebieg") przebieg();
    else if (co == "pelne") pelne();
    else if (co == "sterta") sterta();
    else if (co == "sterta-usterki") sterta_usterki(argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 4000, argc > 3 ? std::atoi(argv[3]) : -1);
    else if (co == "usterki") usterki();
    else if (co == "diagnostyka" || co == "diagnostyka-nosnik") diagnostyka(co != "diagnostyka");
    else if (co == "dysk-bez-wykazu") dysk_bez_wykazu();
    else if (co == "dysk-aktualizacja") dysk_aktualizacja(argc > 2 ? argv[2] : "1.0.2", false);
    else if (co == "dysk-awaria") dysk_aktualizacja(argc > 2 ? argv[2] : "1.0.3", true);
    else if (co == "start") start_oczekujacego();
    else zasilanie(argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1, argc > 3 ? std::atoi(argv[3]) : 0);
    std::printf("KONIEC %s: sprawdzen=%u\n", co.c_str(), w->spr);
    return 0;
}
