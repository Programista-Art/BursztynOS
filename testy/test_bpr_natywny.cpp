// Host (ASan/UBSan): czyste elementy instalacji natywnej BPR. Manifest ladunku i generator BRB.CFG z jadra wobec
// PRODUKCYJNEGO parsera BPR; plan i zapis natywnej ESP, odczyt kontrolny z wstrzykiwaniem uszkodzen kazdego obszaru.
#include "jadro/gui/rozruch_natywny.h"
#include "rozruch/brb/wspolne/konfiguracja.h"
#include "rozruch/brb/wspolne/zainstalowany.h"
#include "storage_format.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>
namespace RN = RozruchNatywny;
static unsigned g_spr = 0;
#define CHECK(x) do { ++g_spr; if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

static bool manifest(const std::string& s, RN::Manifest* m) { return RN::czytaj_manifest(reinterpret_cast<const uint8_t*>(s.data()), uint32_t(s.size()), m); }
static void test_manifest() {
    const std::string h1(64, 'a'), h2 = std::string(62, '0') + "1f";
    const std::string ok = "BURSZTYN-ROZRUCH 1\nbpr 303104 " + h1 + "\njadro 9871424 " + h2 + "\n";
    RN::Manifest m;
    CHECK(manifest(ok, &m) && m.bpr.rozmiar == 303104 && m.jadro.rozmiar == 9871424 && m.bpr.skrot[0] == 0xAA && m.jadro.skrot[31] == 0x1F);
    for (size_t i = 0; i < ok.size(); ++i) CHECK(!manifest(ok.substr(0, i), &m));            // kazde uciecie
    for (const std::string& z : {ok + "\n", ok + "x", " " + ok, std::string()}) CHECK(!manifest(z, &m));
    auto zam = [&](const std::string& a, const std::string& b) { std::string s = ok; const size_t p = s.find(a); CHECK(p != s.npos); return s.replace(p, a.size(), b); };
    CHECK(!manifest(zam("aaaa", "AAAA"), &m) && !manifest(zam("aaaa", "aaag"), &m) && !manifest(zam("303104", "0303104"), &m));
    CHECK(!manifest(zam("303104", "0"), &m) && !manifest(zam("303104", "4294967297"), &m) && !manifest(zam("303104", "-1"), &m));
    CHECK(!manifest(zam("ROZRUCH 1", "ROZRUCH 2"), &m) && !manifest(zam("bpr", "efi"), &m) && !manifest(zam("\n", "\r\n"), &m));
}

static void test_konfiguracja(int n) {
    std::mt19937 los(20261226);
    static brb::KonfiguracjaBrb k;
    for (int i = 0; i < n; ++i) {
        uint8_t dysk[16], esp[16], bsp[16];
        for (auto& b : dysk) b = uint8_t(los());
        dysk[7] = uint8_t((dysk[7] & 15) | 0x40); dysk[8] = uint8_t((dysk[8] & 63) | 0x80);
        Storage::gpt_guid_partycji(dysk, 0, esp); Storage::gpt_guid_partycji(dysk, 1, bsp);
        char t[RN::KONFIGURACJA_MAKS];
        const uint32_t dl = RN::konfiguracja(dysk, esp, bsp, t, sizeof(t));
        CHECK(dl && dl < sizeof(t) && dl < brb::CFG_MAKS_ROZMIAR_PLIKU);
        CHECK(!RN::konfiguracja(dysk, esp, bsp, t, dl - 1) && RN::konfiguracja(dysk, esp, bsp, t, dl) == dl);
        const auto w = brb::parsuj_konfiguracje(reinterpret_cast<const uint8_t*>(t), dl, &k);
        CHECK(w.blad == brb::BladKonfiguracji::Brak && !k.wbudowana && k.liczba_wpisow == 3 && k.domyslny == 0 && k.limit_czasu == 3);
        CHECK(k.rodzaj == brb::RodzajWpisu::Zainstalowany && k.interfejs == brb::InterfejsMenu::Auto && k.liczba_modulow == 0);
        CHECK(k.wpisy[1].rodzaj == brb::RodzajWpisu::UruchomPonownie && k.wpisy[2].rodzaj == brb::RodzajWpisu::Wylacz);
        const auto& e = k.wpisy[0];
        CHECK(!std::memcmp(e.cel_dysk, dysk, 16) && !std::memcmp(e.cel_esp, esp, 16) && !std::memcmp(e.cel_bsp, bsp, 16));
        CHECK(e.skroty_ze_stanu && !e.sha256_jest[0] && !e.sha256_jest[1] && std::string(e.linia) == "bursztyn.installed=1");
        // Ten sam zapis GUID w jadrze i w BPR (parametr bursztyn.bsp).
        brb::Guid g; std::memcpy(g.b, bsp, 16);
        char bpr[brb::GUID_TEKST + 1], jadro[RN::GUID_ZNAKI]; uint8_t z[16];
        brb::guid_na_tekst(g, bpr); RN::guid_tekst(bsp, jadro);
        CHECK(!std::memcmp(bpr, jadro, 36) && RN::guid_z_tekstu(bpr, 36, z) && !std::memcmp(z, bsp, 16));
        CHECK(!RN::guid_z_tekstu(bpr, 35, z)); bpr[8] = 'a'; CHECK(!RN::guid_z_tekstu(bpr, 36, z));
    }
}

// --- ESP na dysku w pamieci: tylko sektory zapisane (rzadko) ---
static std::vector<uint8_t> g_dysk;
static uint64_t g_blad_zapisu = UINT64_MAX, g_zapisy = 0;
static bool g_blad_flush = false, g_gubi = false;
static bool rd(void*, uint64_t s, uint32_t n, void* b) { if ((s + n) * 512 > g_dysk.size()) return false; std::memcpy(b, &g_dysk[s * 512], n * 512ull); return true; }
static bool wr(void*, uint64_t s, uint32_t n, const void* b) {
    if ((s + n) * 512 > g_dysk.size()) return false;
    if (g_zapisy++ == g_blad_zapisu) { if (g_gubi) return true; return false; }       // zapis zgubiony po cichu albo blad urzadzenia
    std::memcpy(&g_dysk[s * 512], b, n * 512ull); return true;
}
static bool fl(void*) { return !g_blad_flush; }
static std::vector<uint8_t> wzor(size_t n, unsigned z) { std::vector<uint8_t> v(n); for (size_t i = 0; i < n; ++i) v[i] = uint8_t(i * 31 + i / 509 + z); return v; }

static void test_esp() {
    using namespace Storage;
    g_dysk.assign(size_t(513) << 20, 0);
    Device d{nullptr, g_dysk.size() / 512, 512, true, rd, wr, fl};
    const Partition p{&d, 2048, EspBytes / 512};
    const auto a = wzor(303104, 1), b = wzor(4096 * 200 + 77, 2), c = wzor(701, 3);
    const BootFile bpr{a.data(), uint32_t(a.size())}, jadro{b.data(), uint32_t(b.size())}, cfg{c.data(), uint32_t(c.size())};
    static FatInstallState s;
    static EspKontrola k;
    auto zapisz = [&] { CHECK(fat_install_start_natywny(p, bpr, jadro, cfg, &s)); while (!s.complete) if (!fat_install_step(&s)) return false; return true; };
    auto sprawdz = [&] { if (!esp_kontrola_start(p, bpr, jadro, cfg, &k)) return false; while (!k.complete) if (!esp_kontrola_step(&k)) return false; return true; };
    // Pojemnosc i braki: sam plan, zero zapisow.
    CHECK(!fat_install_start_natywny(p, bpr, {b.data(), 520u << 20}, cfg, &s) && !fat_install_start_natywny(p, {a.data(), 505u << 20}, {b.data(), 8u << 20}, cfg, &s));
    CHECK(fat_install_start_natywny(p, bpr, {b.data(), 64u << 20}, cfg, &s));                  // najwieksze jadro sie miesci
    CHECK(!fat_install_start_natywny(p, {}, jadro, cfg, &s) && !fat_install_start_natywny(p, bpr, {}, cfg, &s) && !fat_install_start_natywny(p, bpr, jadro, {}, &s));
    CHECK(!fat_install_start_natywny({&d, 2048, EspBytes / 512 - 1}, bpr, jadro, cfg, &s) && g_zapisy == 0);
    CHECK(!esp_natywny(p) && !sprawdz());
    CHECK(zapisz() && sprawdz() && esp_natywny(p) && k.wykonane == k.razem && k.razem == a.size() + b.size() + c.size());
    CHECK(s.completed_units == s.total_units);
    // Dysk bez katalogu BPR (dawny program rozruchowy): nierozpoznany, zadna operacja na slotach niczego nie zapisuje.
    {
        const uint64_t brb = (2048 + s.data_start + (3 - 2) * 8) * 512 + 96;        // wpis \\EFI\\BURSZTYN
        const uint8_t pierwszy = g_dysk[brb]; CHECK(pierwszy == 'B');
        for (uint8_t zmiana : {uint8_t(0xE5), uint8_t('G'), uint8_t(0)}) {
            g_dysk[brb] = zmiana; const auto przed = g_dysk; const uint64_t zapisow = g_zapisy; uint32_t ile = 0; uint8_t bufor[16]; EspZapisSlotu z{};
            CHECK(!esp_natywny(p) && !esp_natywny_ab(p, 0) && !esp_natywny_ab(p, 1) && !sprawdz());
            for (uint8_t slot : {uint8_t(0), uint8_t(1)})
                CHECK(!esp_zapisz_jadro_slotu(p, slot, b.data(), 4096) && !esp_zapis_start(p, slot, 4096, &z) && !z.otwarty && !esp_kopiuj_jadro_slotu(p, slot) &&
                      !esp_odczytaj_jadro_slotu(p, slot, bufor, sizeof(bufor), &ile));
            CHECK(g_zapisy == zapisow && g_dysk == przed);
        }
        g_dysk[brb] = pierwszy; CHECK(sprawdz());
    }
    // Uszkodzenie jednego bajtu po zapisie: kazdy uzywany obszar.
    const uint32_t fat = s.fat_sectors, data = s.data_start;
    const uint64_t esp = 2048;
    auto klaster = [&](uint32_t kl) { return (esp + data + uint64_t(kl - 2) * 8) * 512; };
    std::vector<uint64_t> miejsca = {esp * 512 + 14, esp * 512 + 36, (esp + 6) * 512 + 90, klaster(2) + 1, klaster(3) + 64, klaster(3) + 96, klaster(4) + 65,
                                     klaster(4) + 64 + 28, klaster(5) + 64 + 26, klaster(6) + 64 + 8, klaster(6) + 64 + 28};
    for (unsigned f = 0; f < 3; ++f) for (uint64_t o : {uint64_t(0), uint64_t(s.files[f].size / 2), uint64_t(s.files[f].size - 1), uint64_t(s.file_clusters[f]) * 4096 - 1}) miejsca.push_back(klaster(s.file_start[f]) + o);
    for (unsigned f = 0; f < 3; ++f) for (uint32_t kl : {s.file_start[f], s.file_start[f] + s.file_clusters[f] - 1}) for (uint32_t kopia : {0u, fat}) miejsca.push_back((esp + 32 + kopia) * 512 + kl * 4);
    for (uint64_t m : miejsca) { g_dysk[m] ^= 1; CHECK(!sprawdz()); g_dysk[m] ^= 1; }
    CHECK(sprawdz());
    // Powtorzony wpis katalogu = niejednoznacznosc.
    std::memcpy(&g_dysk[klaster(4) + 96], &g_dysk[klaster(4) + 64], 32); CHECK(!sprawdz()); std::memset(&g_dysk[klaster(4) + 96], 0, 32); CHECK(sprawdz());
    // Petla i skrocenie lancucha jadra w obu kopiach FAT.
    for (uint32_t w : {s.file_start[1], 0x0FFFFFFFu, 0u, 0x0FFFFFF0u}) {
        uint8_t kopia[4]; const uint64_t o = (esp + 32) * 512 + (s.file_start[1] + 5) * 4;
        std::memcpy(kopia, &g_dysk[o], 4); std::memcpy(&g_dysk[o], &w, 4); std::memcpy(&g_dysk[o + fat * 512ull], &w, 4);
        CHECK(!sprawdz()); std::memcpy(&g_dysk[o], kopia, 4); std::memcpy(&g_dysk[o + fat * 512ull], kopia, 4);
    }
    // Blad albo cicha utrata kazdego rodzaju zapisu. Urzadzenie jest czyszczone, wiec utrata zawsze jest widoczna.
    g_zapisy = 0; CHECK(zapisz()); const uint64_t wszystkie = g_zapisy; CHECK(wszystkie > 300);
    for (bool gubi : {false, true}) for (uint64_t i = 0; i < wszystkie; i += i < 40 || i + 30 > wszystkie ? 1 : 29) {
        std::memset(&g_dysk[esp * 512], 0xEE, 4u << 20);
        std::memset(&g_dysk[klaster(EspObszarA)], 0xEE, b.size() + 4096);         // jadro A lezy w osobnym obszarze
        g_zapisy = 0; g_blad_zapisu = i; g_gubi = gubi;
        const bool ok = zapisz(); g_blad_zapisu = UINT64_MAX;
        CHECK(g_zapisy > i && !ok && s.failed && !s.complete && !fat_install_step(&s));
    }
    g_blad_flush = true; CHECK(!zapisz()); g_blad_flush = false; CHECK(zapisz() && sprawdz());

    // Sloty jader: zapis B nie dotyka sektorow A, uszkodzenie B nie wplywa na A, starszy uklad jest odrzucany.
    CHECK(esp_natywny_ab(p, 0) && !esp_natywny_ab(p, 1) && !esp_natywny_ab(p, 2) && s.file_start[1] == EspObszarA);
    std::vector<uint8_t> o(65u << 20); uint32_t n = 0;
    CHECK(esp_odczytaj_jadro_slotu(p, 0, o.data(), uint32_t(o.size()), &n) && n == b.size() && !std::memcmp(o.data(), b.data(), n));
    CHECK(!esp_odczytaj_jadro_slotu(p, 1, o.data(), uint32_t(o.size()), &n));
    const uint64_t pocz_b = klaster(EspObszarB), kon_b = klaster(EspObszarB + EspObszarKlastry), fat_b = EspObszarB / 128, fat_n = EspObszarKlastry / 128;
    auto obce = [&](const std::vector<uint8_t>& stary) {   // zmienione sektory spoza slotu B
        unsigned r = 0;
        for (uint64_t q = 0; q < g_dysk.size() / 512; ++q) {
            if (q * 512 >= pocz_b && q * 512 < kon_b) continue;
            if (!std::memcmp(&stary[q * 512], &g_dysk[q * 512], 512)) continue;
            const uint64_t w = q - esp;
            if ((w >= 32 + fat_b && w < 32 + fat_b + fat_n) || (w >= 32 + fat + fat_b && w < 32 + fat + fat_b + fat_n) || w == 1 || w == 7 || q == klaster(5) / 512 + 1) continue;
            ++r;
        }
        return r; };
    for (size_t dl : {size_t(1), size_t(4096), size_t(4096 * 128), size_t(4096 * 300 + 5), size_t(64) << 20}) {
        const auto stary = g_dysk; const auto j = wzor(dl, unsigned(dl));
        CHECK(esp_zapisz_jadro_slotu(p, 1, j.data(), uint32_t(dl)) && obce(stary) == 0);
        CHECK(esp_odczytaj_jadro_slotu(p, 1, o.data(), uint32_t(o.size()), &n) && n == dl && !std::memcmp(o.data(), j.data(), n));
        CHECK(esp_natywny_ab(p, 0) && esp_natywny_ab(p, 1) && esp_odczytaj_jadro_slotu(p, 0, o.data(), uint32_t(o.size()), &n) && n == b.size() && !std::memcmp(o.data(), b.data(), n));
    }
    CHECK(!esp_zapisz_jadro_slotu(p, 1, o.data(), (64u << 20) + 1) && !esp_odczytaj_jadro_slotu(p, 1, o.data(), 4096, &n));
    const auto j = wzor(4096 * 40, 9); g_zapisy = 0; CHECK(esp_zapisz_jadro_slotu(p, 1, j.data(), uint32_t(j.size()))); const uint64_t zap = g_zapisy;
    const auto stary = g_dysk; const auto j2 = wzor(4096 * 41, 10);
    for (bool gubi : {false, true}) for (uint64_t i = 0; i < zap; ++i) {
        g_dysk = stary; g_zapisy = 0; g_blad_zapisu = i; g_gubi = gubi;
        const bool ok = esp_zapisz_jadro_slotu(p, 1, j2.data(), uint32_t(j2.size())); g_blad_zapisu = UINT64_MAX;
        CHECK(!ok || !gubi || g_dysk != stary); if (!gubi) CHECK(!ok);
        CHECK(obce(stary) == 0 && esp_odczytaj_jadro_slotu(p, 0, o.data(), uint32_t(o.size()), &n) && !std::memcmp(o.data(), b.data(), n));
    }
    g_dysk = stary; g_blad_flush = true; CHECK(!esp_zapisz_jadro_slotu(p, 1, j2.data(), uint32_t(j2.size()))); g_blad_flush = false; g_dysk = stary;
    for (uint64_t m : std::vector<uint64_t>{(esp + 32) * 512 + (EspObszarB + 3) * 4ull, (esp + 32 + fat) * 512 + (EspObszarB + 3) * 4ull, klaster(5) + 512 + 26, klaster(5) + 512 + 31}) {
        g_dysk[m] ^= 1; CHECK(!esp_odczytaj_jadro_slotu(p, 1, o.data(), uint32_t(o.size()), &n)); g_dysk[m] ^= 1; }
    // Starsza instalacja natywna: jadro A tuz za BPR, katalog bez wpisu slotu B.
    const uint8_t start_a[2] = {81, 0}; std::memcpy(&g_dysk[klaster(5) + 64 + 26], start_a, 2); CHECK(!esp_natywny_ab(p, 0) && esp_natywny(p)); g_dysk = stary; CHECK(esp_natywny_ab(p, 0));
}

int main() {
    test_manifest();
    test_konfiguracja(400);
    test_esp();
    std::printf("test_bpr_natywny: PASS (%u sprawdzen)\n", g_spr);
}
