// EKSPERYMENTALNA Faza 8-R0: testy hosta (ASan/UBSan) rozruchu zainstalowanego systemu przez BRB.
//  - SHA-256 (wektory FIPS 180-4, porcjowanie, opcjonalnie plik z oczekiwanym skrotem),
//  - GUID / skrot tekstowy, naglowek i tablica GPT (mutacje kazdej kontroli), partycje celu,
//  - stan rozruchu LBA 2046/2047 (obie kopie, CRC, wersja, generacja, konflikt, slot oczekujacy),
//  - konfiguracja: wpis rodzaj = zainstalowany i reguly parametrow (bursztyn.installed / bursztyn.slot),
//  - sciezki urzadzenia i wezel Media/HD,
//  - identyfikacja celu przez atrape firmware (cel_zainstalowany.cpp): wiele dyskow, nosnik BRB, ESP na innym dysku,
//    BSP2, sentinel, MediaId, blok 4096 B, ograniczony zbior LBA odczytow i zakaz zapisu,
//  - ograniczony fuzzing GPT, stanu i konfiguracji.
// Uzycie: test-brb-8r0 [ITERACJE_FUZZ] [PLIK=SHA256HEX]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "jadro/aktualizacja/aktualizacja_rozruch.h"
#include "rozruch/brb/uefi/cel_zainstalowany.h"
#include "rozruch/brb/wspolne/konfiguracja.h"
#include "rozruch/brb/wspolne/sha256.h"
#include "rozruch/brb/wspolne/zainstalowany.h"

using namespace brb;

static int g_spr = 0, g_bledy = 0;
#define SPRAWDZ(w)                                                                        \
    do {                                                                                  \
        ++g_spr;                                                                          \
        if (!(w)) { ++g_bledy; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #w); } \
    } while (0)

static uint64_t g_ziarno = 0x3852304252420001ull;
static uint32_t los() {
    g_ziarno ^= g_ziarno << 13;
    g_ziarno ^= g_ziarno >> 7;
    g_ziarno ^= g_ziarno << 17;
    return uint32_t(g_ziarno);
}

static std::string hexs(const uint8_t* b, size_t n) {
    static const char H[] = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) { s += H[b[i] >> 4]; s += H[b[i] & 15]; }
    return s;
}

// ---------------------------------------------------------------------------------------------------------------
static void test_sha256(const char* plik_skrotu) {
    struct W { std::string dane; const char* oczek; };
    const W wektory[] = {
        {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
        {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
         "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
        {"abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
         "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1"},
    };
    for (const W& w : wektory) {
        uint8_t s[32];
        sha256(reinterpret_cast<const uint8_t*>(w.dane.data()), w.dane.size(), s);
        SPRAWDZ(hexs(s, 32) == w.oczek);
    }
    std::vector<uint8_t> milion(1000000, 'a');
    uint8_t s[32];
    sha256(milion.data(), milion.size(), s);
    SPRAWDZ(hexs(s, 32) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    // Porcjowanie dowolne == jednorazowe (granice 55/56/63/64 B).
    std::vector<uint8_t> d(4099);
    for (auto& x : d) x = uint8_t(los());
    for (size_t n : {0u, 1u, 55u, 56u, 57u, 63u, 64u, 65u, 119u, 120u, 128u, 4099u}) {
        uint8_t a[32], b[32];
        sha256(d.data(), n, a);
        Sha256 st;
        sha256_poczatek(&st);
        size_t o = 0;
        while (o < n) {
            const size_t k = std::min<size_t>(n - o, 1 + los() % 70);
            sha256_dodaj(&st, d.data() + o, k);
            o += k;
        }
        sha256_koniec(&st, b);
        SPRAWDZ(std::memcmp(a, b, 32) == 0);
        SPRAWDZ(sha256_rowne(a, b));
        b[31] ^= 1;
        SPRAWDZ(!sha256_rowne(a, b));
    }
    if (plik_skrotu) {
        std::string arg(plik_skrotu);
        const size_t r = arg.rfind('=');
        SPRAWDZ(r != std::string::npos);
        std::ifstream f(arg.substr(0, r), std::ios::binary);
        std::vector<uint8_t> p((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        SPRAWDZ(!p.empty());
        sha256(p.data(), p.size(), s);
        SPRAWDZ(hexs(s, 32) == arg.substr(r + 1));
        std::printf("SHA-256 pliku (%zu B): %s\n", p.size(), hexs(s, 32).c_str());
        // Uszkodzenie jednego bajtu w dowolnym miejscu zmienia skrot.
        for (int i = 0; i < 4; ++i) {
            const size_t poz = los() % p.size();
            p[poz] ^= 0x01;
            uint8_t t[32];
            sha256(p.data(), p.size(), t);
            SPRAWDZ(!sha256_rowne(s, t));
            p[poz] ^= 0x01;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
static const char* T_DYSK = "adcae0d5-5829-4bda-bd88-f255010002a3";
static const char* T_ESP = "adcae0d4-5829-4bda-bd88-f255010002a3";
static const char* T_BSP = "adcae0d7-5829-4bda-bd88-f255010002a3";
static Guid G(const char* t) {
    Guid g{};
    if (!guid_z_tekstu(t, uint32_t(std::strlen(t)), &g)) std::abort();
    return g;
}

static void test_guid() {
    Guid g;
    SPRAWDZ(guid_z_tekstu(T_DYSK, 36, &g));
    // Postac dyskowa: d5 e0 ca ad 29 58 da 4b bd 88 f2 55 01 00 02 a3 (pola 1-3 little-endian).
    const uint8_t oczek[16] = {0xd5, 0xe0, 0xca, 0xad, 0x29, 0x58, 0xda, 0x4b, 0xbd, 0x88, 0xf2, 0x55, 0x01, 0x00, 0x02, 0xa3};
    SPRAWDZ(std::memcmp(g.b, oczek, 16) == 0);
    char t[37];
    guid_na_tekst(g, t);
    SPRAWDZ(std::string(t) == T_DYSK);
    SPRAWDZ(!guid_z_tekstu("ADCAE0D5-5829-4bda-bd88-f255010002a3", 36, &g));   // wielkie litery
    SPRAWDZ(!guid_z_tekstu("adcae0d5-5829-4bda-bd88-f255010002a", 35, &g));
    SPRAWDZ(!guid_z_tekstu("adcae0d5-5829-4bda-bd88-f255010002a33", 37, &g));
    SPRAWDZ(!guid_z_tekstu("adcae0d5_5829-4bda-bd88-f255010002a3", 36, &g));
    SPRAWDZ(!guid_z_tekstu("adcae0d55829-4bda-bd88-f255010002a3-", 36, &g));
    SPRAWDZ(!guid_z_tekstu("adcae0dg-5829-4bda-bd88-f255010002a3", 36, &g));
    SPRAWDZ(!guid_z_tekstu("00000000-0000-0000-0000-000000000000", 36, &g));
    char esp[37];
    guid_na_tekst(GUID_TYP_ESP, esp);
    SPRAWDZ(std::string(esp) == "c12a7328-f81f-11d2-ba4b-00a0c93ec93b");
    guid_na_tekst(GUID_TYP_BSP, esp);
    SPRAWDZ(std::string(esp) == "b21fe73c-0414-4585-bd07-8ab4980f9c88");
    uint8_t sk[32];
    const char* h = "75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9";
    SPRAWDZ(skrot_z_tekstu(h, 64, sk) && sk[0] == 0x75 && sk[31] == 0xb9);
    SPRAWDZ(!skrot_z_tekstu(h, 63, sk));
    SPRAWDZ(!skrot_z_tekstu("75668E080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9", 64, sk));
    SPRAWDZ(!skrot_z_tekstu(std::string(64, '0').c_str(), 64, sk));
    SPRAWDZ(!skrot_z_tekstu(std::string(64, 'g').c_str(), 64, sk));
}

// ---------------------------------------------------------------------------------------------------------------
// Dysk syntetyczny w ukladzie instalatora (kvm1): 4 GiB, ESP 2048-1050623, BSP2 1050624-5244927.
struct DyskGpt {
    uint64_t ostatni = 8388607;
    uint8_t naglowek[512]{};
    uint8_t wpisy[GPT_MAKS_TABLICA]{};
    uint8_t stan[2][512]{};
    void wpis(int i, const Guid& typ, const Guid& uni, uint64_t a, uint64_t b) {
        uint8_t* e = wpisy + i * 128;
        std::memset(e, 0, 128);
        std::memcpy(e, typ.b, 16);
        std::memcpy(e + 16, uni.b, 16);
        std::memcpy(e + 32, &a, 8);
        std::memcpy(e + 40, &b, 8);
    }
    void podpisz(bool crc_wpisow = true) {
        uint8_t* h = naglowek;
        if (crc_wpisow) {
            const uint32_t c = rozruch_oblicz_crc32(wpisy, 128 * 128);
            std::memcpy(h + 88, &c, 4);
        }
        std::memset(h + 16, 0, 4);
        uint32_t rozmiar;
        std::memcpy(&rozmiar, h + 12, 4);
        const uint32_t c = rozruch_oblicz_crc32(h, rozmiar > 512 ? 512 : rozmiar);
        std::memcpy(h + 16, &c, 4);
    }
    void stan_ustaw(int k, uint64_t gen, uint8_t potw, uint8_t oczek = 0xFF, uint8_t st = 0) {
        bursztyn_rozruch_stan s;
        rozruch_stan_poczatkowy(&s, 1, 0, 0);
        s.generacja = gen;
        s.slot_potwierdzony = potw;
        s.slot_oczekujacy = oczek;
        s.stan_oczekujacego = st;
        if (st == BURSZTYN_STAN_OCZEKUJACY) {
            s.oczekujaca_major = 2;
            (oczek == 0 ? s.sha256_jadro_a : s.sha256_jadro_b)[0] = 1;
        }
        rozruch_podpisz_rekord(&s);
        std::memcpy(stan[k], &s, 512);
    }
    DyskGpt() {
        uint8_t* h = naglowek;
        std::memcpy(h, "EFI PART", 8);
        const uint32_t rev = 0x00010000, rozm = 92, liczba = 128, rw = 128;
        const uint64_t my = 1, pierwszy = 34, ost_uz = 8388574, lba_w = 2;
        std::memcpy(h + 8, &rev, 4);
        std::memcpy(h + 12, &rozm, 4);
        std::memcpy(h + 24, &my, 8);
        std::memcpy(h + 32, &ostatni, 8);
        std::memcpy(h + 40, &pierwszy, 8);
        std::memcpy(h + 48, &ost_uz, 8);
        std::memcpy(h + 56, G(T_DYSK).b, 16);
        std::memcpy(h + 72, &lba_w, 8);
        std::memcpy(h + 80, &liczba, 4);
        std::memcpy(h + 84, &rw, 4);
        wpis(0, GUID_TYP_ESP, G(T_ESP), 2048, 1050623);
        wpis(1, GUID_TYP_BSP, G(T_BSP), 1050624, 5244927);
        podpisz();
        stan_ustaw(0, 1, 0);
        stan_ustaw(1, 1, 0);
    }
};

static BladGpt analizuj(DyskGpt& d, PartycjaGpt* e = nullptr, PartycjaGpt* b = nullptr) {
    NaglowekGpt n;
    BladGpt w = waliduj_naglowek_gpt(d.naglowek, 512, d.ostatni, &n);
    if (w != BladGpt::Brak) return w;
    PartycjaGpt pe{}, pb{};
    w = znajdz_partycje_celu(d.wpisy, sizeof(d.wpisy), n, G(T_ESP), G(T_BSP), e ? e : &pe, b ? b : &pb);
    return w;
}

static void test_gpt() {
    {
        DyskGpt d;
        PartycjaGpt e{}, b{};
        SPRAWDZ(analizuj(d, &e, &b) == BladGpt::Brak);
        SPRAWDZ(e.pierwszy == 2048 && e.ostatni == 1050623 && e.indeks == 0);
        SPRAWDZ(b.pierwszy == 1050624 && b.ostatni == 5244927 && b.indeks == 1);
        NaglowekGpt n;
        SPRAWDZ(waliduj_naglowek_gpt(d.naglowek, 4096, d.ostatni, &n) == BladGpt::RozmiarBloku);
        SPRAWDZ(waliduj_naglowek_gpt(d.naglowek, 512, 4095, &n) == BladGpt::ZaMalyDysk);
        SPRAWDZ(waliduj_naglowek_gpt(d.naglowek, 512, d.ostatni + 1, &n) == BladGpt::AlternateLba);
        SPRAWDZ(znajdz_partycje_celu(d.wpisy, 100, n, G(T_ESP), G(T_BSP), &e, &b) == BladGpt::TablicaWpisow);
    }
    struct M { const char* nazwa; BladGpt oczek; std::function<void(DyskGpt&)> f; bool podpisz; };
    auto u64 = [](uint8_t* p, uint64_t v) { std::memcpy(p, &v, 8); };
    auto u32 = [](uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); };
    const M mutacje[] = {
        {"sygnatura", BladGpt::Sygnatura, [](DyskGpt& d) { d.naglowek[0] = 'X'; }, true},
        {"rewizja", BladGpt::Rewizja, [&](DyskGpt& d) { u32(d.naglowek + 8, 0x00020000); }, true},
        {"rozmiar naglowka 91", BladGpt::RozmiarNaglowka, [&](DyskGpt& d) { u32(d.naglowek + 12, 91); }, true},
        {"rozmiar naglowka 513", BladGpt::RozmiarNaglowka, [&](DyskGpt& d) { u32(d.naglowek + 12, 513); }, false},
        {"zarezerwowane", BladGpt::Zarezerwowane, [](DyskGpt& d) { d.naglowek[20] = 1; }, true},
        {"crc naglowka", BladGpt::CrcNaglowka, [](DyskGpt& d) { d.naglowek[60] ^= 1; }, false},
        {"MyLBA", BladGpt::MyLba, [&](DyskGpt& d) { u64(d.naglowek + 24, 2); }, true},
        {"AlternateLBA", BladGpt::AlternateLba, [&](DyskGpt& d) { u64(d.naglowek + 32, 100); }, true},
        {"pierwszy > ostatni", BladGpt::ZakresUzytkowy, [&](DyskGpt& d) { u64(d.naglowek + 40, 9000000); }, true},
        {"ostatni uzytkowy w kopii", BladGpt::ZakresUzytkowy, [&](DyskGpt& d) { u64(d.naglowek + 48, 8388600); }, true},
        {"tablica na LBA 1", BladGpt::TablicaWpisow, [&](DyskGpt& d) { u64(d.naglowek + 72, 1); }, true},
        {"tablica w zakresie uzytkowym", BladGpt::ZakresUzytkowy, [&](DyskGpt& d) { u64(d.naglowek + 72, 20); }, true},
        {"tablica przepelnienie", BladGpt::TablicaWpisow, [&](DyskGpt& d) { u64(d.naglowek + 72, ~0ull - 3); }, true},
        {"rozmiar wpisu 256", BladGpt::RozmiarWpisu, [&](DyskGpt& d) { u32(d.naglowek + 84, 256); }, true},
        {"liczba 0", BladGpt::LiczbaWpisow, [&](DyskGpt& d) { u32(d.naglowek + 80, 0); }, true},
        {"liczba 129", BladGpt::LiczbaWpisow, [&](DyskGpt& d) { u32(d.naglowek + 80, 129); }, true},
        {"dysk GUID zerowy", BladGpt::WpisNiepoprawny, [](DyskGpt& d) { std::memset(d.naglowek + 56, 0, 16); }, true},
        {"crc wpisow", BladGpt::CrcWpisow, [](DyskGpt& d) { d.wpisy[200] ^= 1; }, false},
        {"brak ESP", BladGpt::BrakEsp, [](DyskGpt& d) { std::memset(d.wpisy, 0, 128); }, true},
        {"brak BSP", BladGpt::BrakBsp, [](DyskGpt& d) { std::memset(d.wpisy + 128, 0, 128); }, true},
        {"typ ESP", BladGpt::TypEsp, [](DyskGpt& d) { d.wpis(0, GUID_TYP_BSP, G(T_ESP), 2048, 1050623); }, true},
        {"typ BSP", BladGpt::TypBsp, [](DyskGpt& d) { d.wpis(1, GUID_TYP_ESP, G(T_BSP), 1050624, 5244927); }, true},
        {"GUID powtorzony", BladGpt::GuidPowtorzony,
         [](DyskGpt& d) { d.wpis(5, GUID_TYP_ESP, G(T_ESP), 6000000, 6000100); }, true},
        {"nakladanie", BladGpt::Nakladanie,
         [](DyskGpt& d) { d.wpis(5, GUID_TYP_BSP, G("11111111-2222-3333-4444-555555555555"), 1050000, 1060000); }, true},
        {"kolizja stanu", BladGpt::KolizjaStanu,
         [](DyskGpt& d) { d.wpis(0, GUID_TYP_ESP, G(T_ESP), 2000, 1050623); }, true},
        {"kolizja stanu (inny wpis)", BladGpt::KolizjaStanu,
         [](DyskGpt& d) { d.wpis(3, GUID_TYP_BSP, G("11111111-2222-3333-4444-555555555555"), 2046, 2046); }, true},
        {"wpis poza zakresem", BladGpt::WpisNiepoprawny,
         [](DyskGpt& d) { d.wpis(1, GUID_TYP_BSP, G(T_BSP), 1050624, 8388600); }, true},
        {"wpis przed zakresem", BladGpt::WpisNiepoprawny,
         [](DyskGpt& d) { d.wpis(3, GUID_TYP_BSP, G("11111111-2222-3333-4444-555555555555"), 10, 20); }, true},
        {"poczatek > koniec", BladGpt::WpisNiepoprawny, [](DyskGpt& d) { d.wpis(1, GUID_TYP_BSP, G(T_BSP), 5244927, 1050624); }, true},
        {"GUID unikalny zerowy", BladGpt::WpisNiepoprawny,
         [](DyskGpt& d) { std::memset(d.wpisy + 128 + 16, 0, 16); }, true},
    };
    for (const M& m : mutacje) {
        DyskGpt d;
        m.f(d);
        if (m.podpisz) d.podpisz();
        const BladGpt w = analizuj(d);
        if (w != m.oczek) std::printf("  mutacja GPT '%s': %s\n", m.nazwa, opis_bledu_gpt(w));
        SPRAWDZ(w == m.oczek);
    }
    {
        DyskGpt d;
        NaglowekGpt n;
        SPRAWDZ(waliduj_naglowek_gpt(d.naglowek, 512, d.ostatni, &n) == BladGpt::Brak);
        PartycjaGpt e{}, b{};
        SPRAWDZ(znajdz_partycje_celu(d.wpisy, sizeof(d.wpisy), n, G(T_ESP), G(T_ESP), &e, &b) == BladGpt::GuidyCeluRowne);
        SPRAWDZ(znajdz_partycje_celu(d.wpisy, sizeof(d.wpisy), n, G(T_DYSK), G(T_BSP), &e, &b) == BladGpt::BrakEsp);
    }
}

// ---------------------------------------------------------------------------------------------------------------
static void test_stan() {
    {
        DyskGpt d;
        WynikStanu w = rozstrzygnij_stan(d.stan[0], d.stan[1]);
        SPRAWDZ(w.blad == BladStanu::Brak && w.slot == 0 && w.kopie_poprawne == 3 && w.generacja == 1);
    }
    {   // potwierdzony B
        DyskGpt d;
        d.stan_ustaw(0, 7, 1);
        d.stan_ustaw(1, 7, 1);
        WynikStanu w = rozstrzygnij_stan(d.stan[0], d.stan[1]);
        SPRAWDZ(w.blad == BladStanu::Brak && w.slot == 1);
    }
    {   // jedna kopia uszkodzona (CRC) - semantyka wyboru kopii: poprawna
        DyskGpt d;
        d.stan[0][30] ^= 1;
        WynikStanu w = rozstrzygnij_stan(d.stan[0], d.stan[1]);
        SPRAWDZ(w.blad == BladStanu::Brak && w.kopie_poprawne == 2 && w.slot == 0);
        DyskGpt d2;
        d2.stan[1][508] ^= 1;
        w = rozstrzygnij_stan(d2.stan[0], d2.stan[1]);
        SPRAWDZ(w.blad == BladStanu::Brak && w.kopie_poprawne == 1);
    }
    {   // obie uszkodzone: CRC / wersja / magic / zero
        DyskGpt d;
        d.stan[0][30] ^= 1;
        d.stan[1][30] ^= 1;
        SPRAWDZ(rozstrzygnij_stan(d.stan[0], d.stan[1]).blad == BladStanu::ObieKopieUszkodzone);
        for (int k = 0; k < 2; ++k) {
            bursztyn_rozruch_stan s;
            std::memcpy(&s, d.stan[k], 512);
            s.wersja_formatu = 2;
            rozruch_podpisz_rekord(&s);
            std::memcpy(d.stan[k], &s, 512);
        }
        SPRAWDZ(rozstrzygnij_stan(d.stan[0], d.stan[1]).blad == BladStanu::ObieKopieUszkodzone);
        uint8_t zero[512] = {};
        SPRAWDZ(rozstrzygnij_stan(zero, zero).blad == BladStanu::ObieKopieUszkodzone);
    }
    {   // rowna generacja, rozne potwierdzone sloty: NIE wybieramy A
        DyskGpt d;
        d.stan_ustaw(0, 5, 0);
        d.stan_ustaw(1, 5, 1);
        SPRAWDZ(rozstrzygnij_stan(d.stan[0], d.stan[1]).blad == BladStanu::Niejednoznaczny);
        SPRAWDZ(rozstrzygnij_stan(d.stan[1], d.stan[0]).blad == BladStanu::Niejednoznaczny);
    }
    {   // rozne generacje: wyzsza (takze przez zawiniecie)
        DyskGpt d;
        d.stan_ustaw(0, 5, 0);
        d.stan_ustaw(1, 6, 1);
        WynikStanu w = rozstrzygnij_stan(d.stan[0], d.stan[1]);
        SPRAWDZ(w.blad == BladStanu::Brak && w.slot == 1 && w.generacja == 6);
        d.stan_ustaw(0, ~0ull, 0);
        d.stan_ustaw(1, 1, 1);   // 1 - (2^64-1) = 2 > 0 -> kopia 1
        w = rozstrzygnij_stan(d.stan[0], d.stan[1]);
        SPRAWDZ(w.blad == BladStanu::Brak && w.slot == 1);
    }
    {   // slot oczekujacy (OCZEKUJACY albo NIEUDANY) - nieobslugiwany
        DyskGpt d;
        d.stan_ustaw(0, 3, 0, 1, BURSZTYN_STAN_OCZEKUJACY);
        d.stan_ustaw(1, 3, 0, 1, BURSZTYN_STAN_OCZEKUJACY);
        SPRAWDZ(rozstrzygnij_stan(d.stan[0], d.stan[1]).blad == BladStanu::SlotOczekujacy);
        d.stan_ustaw(0, 4, 0, 1, BURSZTYN_STAN_NIEUDANY);
        d.stan_ustaw(1, 4, 0, 1, BURSZTYN_STAN_NIEUDANY);
        SPRAWDZ(rozstrzygnij_stan(d.stan[0], d.stan[1]).blad == BladStanu::SlotOczekujacy);
        // nowsza kopia z oczekujacym przewaza nad starsza stabilna -> odmowa (bez cofania do starszej)
        d.stan_ustaw(0, 4, 0);
        d.stan_ustaw(1, 5, 0, 1, BURSZTYN_STAN_OCZEKUJACY);
        SPRAWDZ(rozstrzygnij_stan(d.stan[0], d.stan[1]).blad == BladStanu::SlotOczekujacy);
    }
    {   // POTWIERDZONY bez slotu oczekujacego - poprawny rekord, obsluzony
        DyskGpt d;
        d.stan_ustaw(0, 9, 1, 0xFF, BURSZTYN_STAN_POTWIERDZONY);
        d.stan_ustaw(1, 9, 1, 0xFF, BURSZTYN_STAN_POTWIERDZONY);
        WynikStanu w = rozstrzygnij_stan(d.stan[0], d.stan[1]);
        SPRAWDZ(w.blad == BladStanu::Brak && w.slot == 1);
    }
}

// ---------------------------------------------------------------------------------------------------------------
static const std::string WPIS_OK =
    "[globalne]\nwersja_formatu = 1\nlimit_czasu = 0\n[wpis]\nnazwa = \"Bursztyn OS (zainstalowany, 8-R0)\"\n"
    "rodzaj = zainstalowany\ndysk_guid = adcae0d5-5829-4bda-bd88-f255010002a3\n"
    "esp_guid = adcae0d4-5829-4bda-bd88-f255010002a3\nbsp_guid = adcae0d7-5829-4bda-bd88-f255010002a3\n"
    "skrot_a = 75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9\n"
    "parametry = \"bursztyn.installed=1\"\n";

static WynikKonfiguracji parsuj(const std::string& s, KonfiguracjaBrb* k) {
    return parsuj_konfiguracje(reinterpret_cast<const uint8_t*>(s.data()), s.size(), k);
}
static std::string zamien(std::string s, const std::string& a, const std::string& b) {
    const size_t p = s.find(a);
    if (p == std::string::npos) { std::printf("brak '%s'\n", a.c_str()); std::abort(); }
    return s.replace(p, a.size(), b);
}

static KonfiguracjaBrb g_k;

static void test_konfiguracja() {
    static_assert(CFG_MAKS_ROZMIAR_PLIKU == 16384 && CFG_MAKS_WPISOW == 16 && CFG_MAKS_PARAMETRY == 16 &&
                  CFG_MAKS_PARAMETRY_B == 1023 && MODULY_MAKS == 32, "limity parsera bez zmian");
    WynikKonfiguracji w = parsuj(WPIS_OK, &g_k);
    SPRAWDZ(w.blad == BladKonfiguracji::Brak);
    SPRAWDZ(g_k.rodzaj == RodzajWpisu::Zainstalowany && wpis_uruchamia_jadro(g_k.rodzaj));
    SPRAWDZ(std::string(nazwa_rodzaju(g_k.rodzaj)) == "zainstalowany");
    SPRAWDZ(g_k.liczba_modulow == 0 && !g_k.zrodlo_iso && g_k.jadro[0] == 0);
    const WpisKonfiguracji& e = g_k.wpisy[0];
    SPRAWDZ(std::memcmp(e.cel_dysk, G(T_DYSK).b, 16) == 0 && std::memcmp(e.cel_esp, G(T_ESP).b, 16) == 0 &&
            std::memcmp(e.cel_bsp, G(T_BSP).b, 16) == 0);
    SPRAWDZ(e.sha256_jest[0] && !e.sha256_jest[1] && e.sha256_slotu[0][0] == 0x75);
    SPRAWDZ(slot_w_linii(g_k.linia) == -1);
    SPRAWDZ(slot_w_linii("bursztyn.installed=1 bursztyn.slot=B") == 1);
    SPRAWDZ(slot_w_linii("bursztyn.slot=A bursztyn.installed=1") == 0);
    SPRAWDZ(slot_w_linii("bursztyn.slot=AB") == -1);
    // Dozwolone warianty.
    SPRAWDZ(parsuj(zamien(WPIS_OK, "\"bursztyn.installed=1\"", "\"bursztyn.installed=1 bursztyn.slot=A bursztyn.refresh=60\""),
                   &g_k).blad == BladKonfiguracji::Brak);
    SPRAWDZ(slot_w_linii(g_k.linia) == 0 && g_k.liczba_parametrow == 3);
    SPRAWDZ(parsuj(zamien(WPIS_OK, "skrot_a", "skrot_b"), &g_k).blad == BladKonfiguracji::Brak);
    SPRAWDZ(!g_k.wpisy[0].sha256_jest[0] && g_k.wpisy[0].sha256_jest[1]);
    struct N { const char* nazwa; std::string cfg; BladKonfiguracji oczek; };
    const std::string sys_live =
        "[globalne]\nwersja_formatu = 1\n[wpis]\nnazwa = Live\nrodzaj = system\njadro = /BOOT/SYSTEM_OPERACYJNY.BIN\n"
        "modul = /BOOT/TAPETY.PAK tapety.pak\nmodul = /BOOT/USTAWIENIA.BUR bsf-settings\n"
        "modul = /CZCIONKI/TTF/DEJAVUSANS.TTF bsf/DejaVuSans.ttf\n";
    const N neg[] = {
        {"brak dysk_guid", zamien(WPIS_OK, "dysk_guid = adcae0d5-5829-4bda-bd88-f255010002a3\n", ""), BladKonfiguracji::BrakWymaganegoPola},
        {"brak esp_guid", zamien(WPIS_OK, "esp_guid = adcae0d4-5829-4bda-bd88-f255010002a3\n", ""), BladKonfiguracji::BrakWymaganegoPola},
        {"brak bsp_guid", zamien(WPIS_OK, "bsp_guid = adcae0d7-5829-4bda-bd88-f255010002a3\n", ""), BladKonfiguracji::BrakWymaganegoPola},
        {"brak skrotu", zamien(WPIS_OK, "skrot_a = 75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9\n", ""),
         BladKonfiguracji::BrakWymaganegoPola},
        {"brak parametrow", zamien(WPIS_OK, "parametry = \"bursztyn.installed=1\"\n", ""), BladKonfiguracji::BrakWymaganegoPola},
        {"powtorzony dysk_guid", WPIS_OK + "dysk_guid = adcae0d5-5829-4bda-bd88-f255010002a3\n", BladKonfiguracji::PowtorzonyKlucz},
        {"powtorzony skrot_a", WPIS_OK + "skrot_a = 75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9\n",
         BladKonfiguracji::PowtorzonyKlucz},
        {"GUID wielkie litery", zamien(WPIS_OK, "adcae0d5-5829", "ADCAE0D5-5829"), BladKonfiguracji::GuidNiepoprawny},
        {"GUID zerowy", zamien(WPIS_OK, "adcae0d5-5829-4bda-bd88-f255010002a3", "00000000-0000-0000-0000-000000000000"),
         BladKonfiguracji::GuidNiepoprawny},
        {"dysk == esp", zamien(WPIS_OK, "adcae0d5-5829", "adcae0d4-5829"), BladKonfiguracji::GuidNiepoprawny},
        {"esp == bsp", zamien(WPIS_OK, "adcae0d7-5829", "adcae0d4-5829"), BladKonfiguracji::GuidNiepoprawny},
        {"skrot krotki", zamien(WPIS_OK, "681afb9\n", "681afb\n"), BladKonfiguracji::SkrotNiepoprawny},
        {"skrot zerowy", zamien(WPIS_OK, "75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9", std::string(64, '0')),
         BladKonfiguracji::SkrotNiepoprawny},
#if defined(BRB_ZAINSTALOWANY_8R0)
        {"skroty = stan w wariancie 8-R0", zamien(WPIS_OK, "skrot_a = 75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9\n", "skroty = stan\n"),
         BladKonfiguracji::NieznanyKlucz},
#else
        {"skroty = stan i skrot_a", WPIS_OK + "skroty = stan\n", BladKonfiguracji::PoleZakazane},
        {"skroty = inne", zamien(WPIS_OK, "skrot_a = 75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9\n", "skroty = inne\n"),
         BladKonfiguracji::SkrotNiepoprawny},
        {"powtorzone skroty", zamien(WPIS_OK, "skrot_a = 75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9\n", "skroty = stan\nskroty = stan\n"),
         BladKonfiguracji::PowtorzonyKlucz},
        {"system ze skroty", zamien(sys_live, "rodzaj = system\n", "rodzaj = system\nskroty = stan\n"), BladKonfiguracji::PoleZakazane},
#endif
        {"klucz jadro", WPIS_OK + "jadro = /BOOT/JADRO_A.BIN\n", BladKonfiguracji::PoleZakazane},
        {"modul", WPIS_OK + "modul = /BOOT/TAPETY.PAK tapety.pak\n", BladKonfiguracji::PoleZakazane},
        {"bez bursztyn.installed=1", zamien(WPIS_OK, "\"bursztyn.installed=1\"", "\"bursztyn.refresh=60\""),
         BladKonfiguracji::ParametrNiedozwolony},
        {"bursztyn.installed=0", zamien(WPIS_OK, "bursztyn.installed=1", "bursztyn.installed=0"), BladKonfiguracji::ParametrNiedozwolony},
        {"bursztyn.slot=C", zamien(WPIS_OK, "\"bursztyn.installed=1\"", "\"bursztyn.installed=1 bursztyn.slot=C\""),
         BladKonfiguracji::ParametrNiedozwolony},
        {"bursztyn.slot podwojny", zamien(WPIS_OK, "\"bursztyn.installed=1\"", "\"bursztyn.installed=1 bursztyn.slot=A bursztyn.slot=B\""),
         BladKonfiguracji::ParametrPowtorzony},
        {"bursztyn.installed podwojny", zamien(WPIS_OK, "\"bursztyn.installed=1\"", "\"bursztyn.installed=1 bursztyn.installed=1\""),
         BladKonfiguracji::ParametrPowtorzony},
        {"bursztyn.install=1", zamien(WPIS_OK, "\"bursztyn.installed=1\"", "\"bursztyn.installed=1 bursztyn.install=1\""),
         BladKonfiguracji::ParametrNiedozwolony},
        {"bursztyn.test", zamien(WPIS_OK, "\"bursztyn.installed=1\"", "\"bursztyn.installed=1 bursztyn.test=automated\""),
         BladKonfiguracji::ParametrNiedozwolony},
        {"parametr dowolny", zamien(WPIS_OK, "\"bursztyn.installed=1\"", "\"bursztyn.installed=1 bursztyn.root=/dev/sda\""),
         BladKonfiguracji::ParametrNiedozwolony},
        {"klucz slot", WPIS_OK + "slot = A\n", BladKonfiguracji::RodzajNieobslugiwany},
        {"system z bursztyn.installed", zamien(sys_live, "rodzaj = system\n", "rodzaj = system\nparametry = bursztyn.installed=1\n"),
         BladKonfiguracji::ParametrNiedozwolony},
        {"system z bursztyn.slot", zamien(sys_live, "rodzaj = system\n", "rodzaj = system\nparametry = bursztyn.slot=A\n"),
         BladKonfiguracji::ParametrNiedozwolony},
        {"system z dysk_guid", zamien(sys_live, "rodzaj = system\n", "rodzaj = system\ndysk_guid = adcae0d5-5829-4bda-bd88-f255010002a3\n"),
         BladKonfiguracji::PoleZakazane},
        {"system z skrot_a", zamien(sys_live, "rodzaj = system\n",
                                     "rodzaj = system\nskrot_a = 75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9\n"),
         BladKonfiguracji::PoleZakazane},
        {"wylacz z bsp_guid", sys_live + "[wpis]\nnazwa = W\nrodzaj = wylacz\nbsp_guid = adcae0d7-5829-4bda-bd88-f255010002a3\n", BladKonfiguracji::PoleZakazane},
    };
    for (const N& n : neg) {
        const WynikKonfiguracji r = parsuj(n.cfg, &g_k);
        if (r.blad != n.oczek) std::printf("  konfiguracja '%s': %s\n", n.nazwa, opis_bledu_konfiguracji(r.blad));
        SPRAWDZ(r.blad == n.oczek);
    }
    // Regresja: wpisy Live / instalatora w wariancie 8-R0 dzialaja jak dotad.
    SPRAWDZ(parsuj(sys_live, &g_k).blad == BladKonfiguracji::Brak && g_k.rodzaj == RodzajWpisu::System);
    SPRAWDZ(parsuj(zamien(sys_live, "rodzaj = system\n", "rodzaj = system\nparametry = \"bursztyn.refresh=60 bursztyn.video=1280x720\"\n"),
                   &g_k).blad == BladKonfiguracji::Brak);
    SPRAWDZ(parsuj(zamien(sys_live, "modul = /BOOT/TAPETY.PAK tapety.pak\n", ""), &g_k).blad == BladKonfiguracji::ModulPolityka);
    const std::string mieszana = sys_live + "[wpis]\nnazwa = Inst\n" + WPIS_OK.substr(WPIS_OK.find("rodzaj"));
    SPRAWDZ(parsuj(mieszana, &g_k).blad == BladKonfiguracji::Brak && g_k.liczba_wpisow == 2 &&
            g_k.wpisy[1].rodzaj == RodzajWpisu::Zainstalowany && g_k.rodzaj == RodzajWpisu::System);
    SPRAWDZ(wybierz_wpis(&g_k, 1) && g_k.rodzaj == RodzajWpisu::Zainstalowany && g_k.liczba_modulow == 0);
}

// ---------------------------------------------------------------------------------------------------------------
static void wezel(std::vector<uint8_t>& v, uint8_t t, uint8_t st, const std::vector<uint8_t>& dane) {
    const size_t dl = 4 + dane.size();
    v.push_back(t); v.push_back(st); v.push_back(uint8_t(dl)); v.push_back(uint8_t(dl >> 8));
    v.insert(v.end(), dane.begin(), dane.end());
}
static void koniec(std::vector<uint8_t>& v) { wezel(v, 0x7F, 0xFF, {}); }
static std::vector<uint8_t> sciezka_pci(uint8_t urz) {   // PciRoot(0)/Pci(urz,0)
    std::vector<uint8_t> v;
    wezel(v, 0x02, 0x01, {0xD0, 0x41, 0x03, 0x0A, 0, 0, 0, 0});
    wezel(v, 0x01, 0x01, {0x00, urz});
    return v;
}
static std::vector<uint8_t> hd(uint32_t nr, uint64_t start, uint64_t rozmiar, const Guid& g, uint8_t mbr = 2, uint8_t typ = 2) {
    std::vector<uint8_t> d(38, 0);
    std::memcpy(&d[0], &nr, 4);
    std::memcpy(&d[4], &start, 8);
    std::memcpy(&d[12], &rozmiar, 8);
    std::memcpy(&d[20], g.b, 16);
    d[36] = mbr;
    d[37] = typ;
    std::vector<uint8_t> v;
    wezel(v, 0x04, 0x01, d);
    return v;
}
static std::vector<uint8_t> polacz(std::vector<uint8_t> a, const std::vector<uint8_t>& b, bool kon = true) {
    a.insert(a.end(), b.begin(), b.end());
    if (kon) koniec(a);
    return a;
}

static void test_sciezki() {
    const auto dysk = sciezka_pci(4), inny = sciezka_pci(5);
    const auto esp = polacz(dysk, hd(1, 2048, 1048576, G(T_ESP)));
    SciezkaUrzadzenia s;
    SPRAWDZ(sciezka_przejdz(esp.data(), uint32_t(esp.size()), &s) && s.wezly == 3 && s.dlugosc_bez_konca == esp.size() - 4);
    SPRAWDZ(dopasuj_hd(esp.data(), uint32_t(esp.size()), dysk.data(), uint32_t(dysk.size()), G(T_ESP), 2048, 1050623) ==
            DopasowanieHd::Pasuje);
    SPRAWDZ(dopasuj_hd(esp.data(), uint32_t(esp.size()), dysk.data(), uint32_t(dysk.size()), G(T_BSP), 2048, 1050623) ==
            DopasowanieHd::InnyGuid);
    SPRAWDZ(dopasuj_hd(esp.data(), uint32_t(esp.size()), inny.data(), uint32_t(inny.size()), G(T_ESP), 2048, 1050623) ==
            DopasowanieHd::TenGuidInnyDysk);
    SPRAWDZ(dopasuj_hd(esp.data(), uint32_t(esp.size()), dysk.data(), uint32_t(dysk.size()) - 6, G(T_ESP), 2048, 1050623) ==
            DopasowanieHd::TenGuidInnyDysk);   // krotszy prefiks nie wystarcza
    SPRAWDZ(dopasuj_hd(esp.data(), uint32_t(esp.size()), dysk.data(), uint32_t(dysk.size()), G(T_ESP), 2048, 1050624) ==
            DopasowanieHd::TenGuidInnyZakres);
    SPRAWDZ(dopasuj_hd(esp.data(), uint32_t(esp.size()), dysk.data(), uint32_t(dysk.size()), G(T_ESP), 2049, 1050623) ==
            DopasowanieHd::TenGuidInnyZakres);
    SPRAWDZ(dopasuj_hd(esp.data(), uint32_t(esp.size()), dysk.data(), uint32_t(dysk.size()), G(T_ESP), 2049, 1050624) ==
            DopasowanieHd::TenGuidInnyZakres);   // ten sam rozmiar, inny poczatek
    const auto mbr = polacz(dysk, hd(1, 2048, 1048576, G(T_ESP), 1, 2));
    SPRAWDZ(dopasuj_hd(mbr.data(), uint32_t(mbr.size()), dysk.data(), uint32_t(dysk.size()), G(T_ESP), 2048, 1050623) ==
            DopasowanieHd::NieHd);
    std::vector<uint8_t> cd = dysk;
    wezel(cd, 0x04, 0x02, std::vector<uint8_t>(20, 0));
    koniec(cd);
    SPRAWDZ(dopasuj_hd(cd.data(), uint32_t(cd.size()), dysk.data(), uint32_t(dysk.size()), G(T_ESP), 2048, 1050623) ==
            DopasowanieHd::NieHd);
    // Uszkodzone sciezki.
    std::vector<uint8_t> bez_konca = polacz(dysk, hd(1, 2048, 1048576, G(T_ESP)), false);
    SPRAWDZ(!sciezka_przejdz(bez_konca.data(), uint32_t(bez_konca.size()), &s));
    std::vector<uint8_t> krotki = esp;
    krotki[2] = 3;
    SPRAWDZ(!sciezka_przejdz(krotki.data(), uint32_t(krotki.size()), &s));
    std::vector<uint8_t> dlugi = esp;
    dlugi[2] = 0xFF;
    dlugi[3] = 0x0F;
    SPRAWDZ(!sciezka_przejdz(dlugi.data(), uint32_t(dlugi.size()), &s));
    std::vector<uint8_t> wiele = dysk;
    wezel(wiele, 0x7F, 0x01, {});
    wiele.insert(wiele.end(), dysk.begin(), dysk.end());
    koniec(wiele);
    SPRAWDZ(!sciezka_przejdz(wiele.data(), uint32_t(wiele.size()), &s));
    std::vector<uint8_t> zly_koniec = dysk;
    wezel(zly_koniec, 0x7F, 0xFF, {0, 0});
    SPRAWDZ(!sciezka_przejdz(zly_koniec.data(), uint32_t(zly_koniec.size()), &s));
    std::vector<uint8_t> za_wiele;
    for (int i = 0; i < 40; ++i) wezel(za_wiele, 0x01, 0x01, {0, uint8_t(i)});
    koniec(za_wiele);
    SPRAWDZ(!sciezka_przejdz(za_wiele.data(), uint32_t(za_wiele.size()), &s));
    std::vector<uint8_t> pusta;
    koniec(pusta);
    SPRAWDZ(sciezka_przejdz(pusta.data(), 4, &s) && s.ostatni == ~0u);
    SPRAWDZ(dopasuj_hd(pusta.data(), 4, dysk.data(), uint32_t(dysk.size()), G(T_ESP), 2048, 1050623) == DopasowanieHd::Niepoprawna);
    // Prefiksy w granicach wezlow.
    SPRAWDZ(sciezka_prefiks(dysk.data(), uint32_t(dysk.size()), esp.data(), uint32_t(esp.size()) - 4));
    SPRAWDZ(sciezka_prefiks(dysk.data(), uint32_t(dysk.size()), dysk.data(), uint32_t(dysk.size())));
    SPRAWDZ(!sciezka_prefiks(inny.data(), uint32_t(inny.size()), esp.data(), uint32_t(esp.size()) - 4));
    SPRAWDZ(!sciezka_prefiks(esp.data(), uint32_t(esp.size()) - 4, dysk.data(), uint32_t(dysk.size())));
    SPRAWDZ(!sciezka_prefiks(dysk.data(), 3, esp.data(), uint32_t(esp.size()) - 4));   // nie na granicy wezla
}

// ---------------------------------------------------------------------------------------------------------------
// Atrapa firmware dla cel_zainstalowany.cpp.
struct AtrapaDysku {
    DyskGpt gpt;
    bool ma_gpt = true;
    std::vector<uint8_t> losowe;      // sentinel: losowe dane zamiast GPT
    EFI_BLOCK_IO_MEDIA media{};
    EFI_BLOCK_IO_PROTOCOL bio{};
    std::vector<uint8_t> sciezka;
    std::set<uint64_t> lba_czytane;
    int zmiana_media_od = -1;
    bool firmware_bez_media_id = false;   // wadliwe firmware: ReadBlocks nie porownuje MediaId
    int odczyty = 0;
    EFI_BLOCK_IO_MEDIA media_part{};      // partycje (PartitionDxe): LogicalPartition = 1
    EFI_BLOCK_IO_PROTOCOL bio_part{};
};
struct Uchwyt {
    int id;
    AtrapaDysku* dysk;           // != nullptr: Block I/O calego nosnika
    EFI_BLOCK_IO_PROTOCOL* bio;  // Block I/O (dysk albo partycja)
    EFI_BLOCK_IO_MEDIA media;
    bool sfs;
    std::vector<uint8_t> sciezka;
};
static std::vector<Uchwyt> g_uch;
static std::vector<AtrapaDysku*> g_dyski;
static bool g_zapis = false;
static int g_free_pool = 0, g_locate = 0;
static const EFI_GUID G_DP = EFI_DEVICE_PATH_PROTOCOL_GUID, G_BIO = EFI_BLOCK_IO_PROTOCOL_GUID,
                      G_SFS = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
static bool rowne_guid(const EFI_GUID* a, const EFI_GUID& b) { return std::memcmp(a, &b, sizeof(b)) == 0; }
static EFI_HANDLE uch(int v) { return reinterpret_cast<EFI_HANDLE>(static_cast<uintptr_t>(v)); }
static int partycja_sfs_dummy;

extern "C" EFI_STATUS EFIAPI f_czytaj(EFI_BLOCK_IO_PROTOCOL* t, UINT32 media, EFI_LBA lba, UINTN rozmiar, VOID* buf) {
    AtrapaDysku* d = nullptr;
    for (AtrapaDysku* x : g_dyski)
        if (&x->bio == t) d = x;
    if (!d) return EFI_DEVICE_ERROR;
    if (d->zmiana_media_od >= 0 && d->odczyty >= d->zmiana_media_od) d->media.MediaId = 77;
    ++d->odczyty;
    if (media != d->media.MediaId && !d->firmware_bez_media_id) return EFI_MEDIA_CHANGED;
    if (rozmiar % d->media.BlockSize || lba + rozmiar / d->media.BlockSize - 1 > d->media.LastBlock) return EFI_INVALID_PARAMETER;
    uint8_t* b = static_cast<uint8_t*>(buf);
    for (UINTN k = 0; k < rozmiar / 512; ++k) {
        const uint64_t l = lba + k;
        d->lba_czytane.insert(l);
        uint8_t* s = b + k * 512;
        std::memset(s, 0, 512);
        if (!d->ma_gpt) {
            for (int i = 0; i < 512; ++i) s[i] = d->losowe[(l * 512 + i) % d->losowe.size()];
        } else if (l == 1) {
            std::memcpy(s, d->gpt.naglowek, 512);
        } else if (l >= 2 && l < 34) {
            std::memcpy(s, d->gpt.wpisy + (l - 2) * 512, 512);
        } else if (l == 2046 || l == 2047) {
            std::memcpy(s, d->gpt.stan[l - 2046], 512);
        }
    }
    return EFI_SUCCESS;
}
extern "C" void EFIAPI f_zapis() { g_zapis = true; }
extern "C" EFI_STATUS EFIAPI f_handle(EFI_HANDLE h, const EFI_GUID* g, VOID** wy) {
    for (Uchwyt& u : g_uch) {
        if (uch(u.id) != h) continue;
        if (rowne_guid(g, G_DP) && !u.sciezka.empty()) { *wy = u.sciezka.data(); return EFI_SUCCESS; }
        if (rowne_guid(g, G_BIO) && u.bio) { *wy = u.bio; return EFI_SUCCESS; }
        if (rowne_guid(g, G_SFS) && u.sfs) { *wy = &partycja_sfs_dummy; return EFI_SUCCESS; }
        return EFI_UNSUPPORTED;
    }
    return EFI_INVALID_PARAMETER;
}
extern "C" EFI_STATUS EFIAPI f_locate_buf(EFI_LOCATE_SEARCH_TYPE t, const EFI_GUID* g, VOID*, UINTN* n, EFI_HANDLE** buf) {
    ++g_locate;
    if (t != ByProtocol) return EFI_INVALID_PARAMETER;
    std::vector<EFI_HANDLE> v;
    for (Uchwyt& u : g_uch)
        if ((rowne_guid(g, G_BIO) && u.bio) || (rowne_guid(g, G_SFS) && u.sfs)) v.push_back(uch(u.id));
    if (v.empty()) { *n = 0; *buf = nullptr; return EFI_NOT_FOUND; }
    *buf = static_cast<EFI_HANDLE*>(std::malloc(v.size() * sizeof(EFI_HANDLE)));
    std::memcpy(*buf, v.data(), v.size() * sizeof(EFI_HANDLE));
    *n = v.size();
    return EFI_SUCCESS;
}
extern "C" EFI_STATUS EFIAPI f_free(VOID* p) { ++g_free_pool; std::free(p); return EFI_SUCCESS; }

static EFI_BOOT_SERVICES g_bs;
static std::vector<AtrapaDysku*> g_wlasne;
static const int H_BRB = 10;

#if !defined(BRB_ZAINSTALOWANY_8R0)
// Dysk zapisywalny tylko w sektorach stanu; kazdy inny zapis to blad testu (g_zapis).
static int g_zdarzenie = 0, g_awaria_od = -1, g_awaria_do = -1; static bool g_gubi = false; static std::vector<int> g_kolejnosc;
static bool awaria() { const int n = g_zdarzenie++; return n >= g_awaria_od && n < g_awaria_do; }
extern "C" EFI_STATUS EFIAPI f_pisz_stan(EFI_BLOCK_IO_PROTOCOL* t, UINT32 media, EFI_LBA lba, UINTN rozmiar, VOID* buf) {
    for (AtrapaDysku* d : g_dyski) if (&d->bio == t) {
        if (media != d->media.MediaId) return EFI_MEDIA_CHANGED;
        if (rozmiar != 512 || (lba != 2046 && lba != 2047)) { g_zapis = true; return EFI_DEVICE_ERROR; }
        g_kolejnosc.push_back(int(lba - 2046));
        if (awaria()) return g_gubi ? EFI_SUCCESS : EFI_DEVICE_ERROR;
        std::memcpy(d->gpt.stan[lba - 2046], buf, 512); return EFI_SUCCESS;
    }
    g_zapis = true; return EFI_DEVICE_ERROR;
}
extern "C" EFI_STATUS EFIAPI f_flush_stan(EFI_BLOCK_IO_PROTOCOL*) { g_kolejnosc.push_back(9); return awaria() ? EFI_DEVICE_ERROR : EFI_SUCCESS; }
#endif

static AtrapaDysku* nowy_dysk(int id, uint8_t pci, std::function<void(AtrapaDysku&)> f = nullptr, bool partycje = true) {
    AtrapaDysku* d = new AtrapaDysku();
    g_wlasne.push_back(d);
    d->media.MediaId = 1;
    d->media.MediaPresent = 1;
    d->media.BlockSize = 512;
    d->media.LastBlock = d->gpt.ostatni;
    d->bio.Media = &d->media;
    d->bio.ReadBlocks = f_czytaj;
    d->bio.WriteBlocks = reinterpret_cast<EFI_NIEUZYWANE>(f_zapis);
    d->bio.FlushBlocks = reinterpret_cast<EFI_NIEUZYWANE>(f_zapis);
    d->sciezka = sciezka_pci(pci);
    d->media_part = d->media;
    d->media_part.LogicalPartition = 1;
    d->bio_part = d->bio;
    d->bio_part.Media = &d->media_part;
    if (f) f(*d);
    g_dyski.push_back(d);
    std::vector<uint8_t> pelna = d->sciezka;
    koniec(pelna);
    g_uch.push_back(Uchwyt{id, d, &d->bio, {}, false, pelna});
    if (partycje && d->ma_gpt) {
        // Partycje wg tablicy wpisow (jak PartitionDxe): uchwyt Block I/O + (dla ESP) SFS.
        for (int i = 0; i < 128; ++i) {
            const uint8_t* e = d->gpt.wpisy + i * 128;
            Guid typ, uni;
            std::memcpy(typ.b, e, 16);
            std::memcpy(uni.b, e + 16, 16);
            if (guid_zerowy(typ)) continue;
            uint64_t a, b;
            std::memcpy(&a, e + 32, 8);
            std::memcpy(&b, e + 40, 8);
            Uchwyt p{id * 10 + i + 1, nullptr, &d->bio_part, {}, guid_rowne(typ, GUID_TYP_ESP), polacz(d->sciezka, hd(i + 1, a, b - a + 1, uni))};
            g_uch.push_back(p);
        }
    }
    return d;
}

static void reset_atrapy() {
    for (AtrapaDysku* d : g_wlasne) delete d;
    g_wlasne.clear();
    g_dyski.clear();
    g_uch.clear();
    g_zapis = false;
    g_free_pool = g_locate = 0;
    std::memset(&g_bs, 0, sizeof(g_bs));
    g_bs.HandleProtocol = f_handle;
    g_bs.LocateHandleBuffer = f_locate_buf;
    g_bs.FreePool = f_free;
}

// Nosnik BRB: osobny dysk (pci 2), wolumin FAT jako partycja HD z innym GUID (bez GPT celu).
static void dodaj_nosnik_brb(bool z_gpt_celu = false) {
    if (z_gpt_celu) {
        nowy_dysk(H_BRB + 1, 2, nullptr, false);
    } else {
        nowy_dysk(H_BRB + 1, 2, [](AtrapaDysku& d) { d.ma_gpt = false; d.losowe.assign(4096, 0); }, false);
    }
    g_uch.push_back(Uchwyt{H_BRB, nullptr, nullptr, {}, true,
                           polacz(sciezka_pci(2), hd(1, 2048, 65536, G("99999999-0000-4000-8000-000000000001")))});
}

static BladCelu uruchom(CelZainstalowany* c, int start = H_BRB) {
    LogSzeregowy log;
    return znajdz_cel_zainstalowany(&g_bs, uch(start), G(T_DYSK), G(T_ESP), G(T_BSP), log, c);
}

#if !defined(BRB_ZAINSTALOWANY_8R0)
// Program produkcyjny: BPR startuje z ESP dysku celu (uchwyt 401). Kazde inne powiazanie to odmowa.
static void test_cel_uefi() {
    CelZainstalowany c{};
    const int ESP = 401;
    struct S { const char* nazwa; int start; BladCelu oczek; std::function<void()> f; };
    const S scen[] = {
        {"jeden dysk", ESP, BladCelu::Brak, [] { nowy_dysk(40, 4); }},
        {"dysk celu po innych dyskach i ISO", ESP, BladCelu::Brak, [] {
             nowy_dysk(20, 3, [](AtrapaDysku& d) { d.ma_gpt = false; d.losowe.assign(65536, 7); });
             nowy_dysk(30, 6, [](AtrapaDysku& d) { d.media.BlockSize = 2048; }, false);
             nowy_dysk(40, 4);
         }},
        {"inny dysk systemowy przed celem", ESP, BladCelu::Brak, [] {
             nowy_dysk(50, 2, [](AtrapaDysku& d) { d.gpt.naglowek[56] ^= 0x10; d.gpt.wpisy[16] ^= 0x10; d.gpt.wpisy[144] ^= 0x10; d.gpt.podpisz(); });
             nowy_dysk(40, 4);
         }},
        {"BPR z osobnego nosnika", H_BRB, BladCelu::DyskNieStartowy, [] { dodaj_nosnik_brb(); nowy_dysk(40, 4); }},
        {"BPR z innej partycji tego dysku", 402, BladCelu::EspNieStartowa, [] { nowy_dysk(40, 4); }},
        {"klon przed dyskiem startowym", ESP, BladCelu::WieleDyskow, [] { nowy_dysk(50, 2); nowy_dysk(40, 4); }},
        {"klon za dyskiem startowym", ESP, BladCelu::WieleDyskow, [] { nowy_dysk(40, 4); nowy_dysk(50, 5); }},
        {"dysk o innym GUID niz w BRB.CFG", ESP, BladCelu::BrakDysku, [] { nowy_dysk(40, 4, [](AtrapaDysku& d) { d.gpt.naglowek[56] ^= 1; d.gpt.podpisz(); }); }},
        {"stan rozruchu niezapisany (instalacja przerwana)", ESP, BladCelu::Stan,
         [] { nowy_dysk(40, 4, [](AtrapaDysku& d) { std::memset(d.gpt.stan, 0, sizeof(d.gpt.stan)); }); }},
        {"tablica wpisow uszkodzona", ESP, BladCelu::Gpt, [] { nowy_dysk(40, 4, [](AtrapaDysku& d) { d.gpt.wpisy[300] ^= 1; }); }},
        {"ta sama BSP2 na innym dysku", ESP, BladCelu::BspNiejednoznaczna, [] {
             nowy_dysk(40, 4);
             g_uch.push_back(Uchwyt{91, nullptr, &g_dyski.back()->bio_part, {}, false, polacz(sciezka_pci(9), hd(2, 1050624, 4194304, G(T_BSP)))});
         }},
        {"brak partycji BSP2", ESP, BladCelu::BrakBsp, [] {
             nowy_dysk(40, 4);
             for (auto it = g_uch.begin(); it != g_uch.end(); ++it) if (it->id == 402) { g_uch.erase(it); break; }
         }},
    };
    for (const S& s : scen) {
        reset_atrapy();
        s.f();
        const BladCelu w = uruchom(&c, s.start);
        if (w != s.oczek) std::printf("  cel '%s': %s\n", s.nazwa, opis_bledu_celu(w));
        SPRAWDZ(w == s.oczek && !g_zapis && g_free_pool == g_locate);
        if (w == BladCelu::Brak) SPRAWDZ(c.dysk == uch(40) && c.esp_sfs == uch(ESP) && c.bsp == uch(402) && guid_rowne(c.bsp_partycja.unikalny, G(T_BSP)));
    }
    reset_atrapy();
}

// Aktualizacje A/B: wybor slotu, zuzycie jednej proby, powrot i usterki zapisu na prawdziwej funkcji wybierz_slot_ab().
static const char* g_wada = nullptr; static int g_kontrole = 0;
static const char* kontrola(void*, uint8_t slot, const uint8_t* skrot) { ++g_kontrole; return !skrot ? "brak skrotu" : skrot[0] == 0x50 + slot ? g_wada : "zly skrot"; }
static void test_ab() {
    struct Start { WyborSlotu w; BladCelu blad; bursztyn_rozruch_stan s; };
    AtrapaDysku* d = nullptr;
    auto przygotuj = [&](uint8_t potw, bool aktualizacja) {
        reset_atrapy(); d = nowy_dysk(40, 4); g_wada = nullptr; g_kontrole = 0; g_awaria_od = g_awaria_do = -1; g_gubi = false;
        d->bio.WriteBlocks = reinterpret_cast<EFI_NIEUZYWANE>(f_pisz_stan); d->bio.FlushBlocks = reinterpret_cast<EFI_NIEUZYWANE>(f_flush_stan);
        bursztyn_rozruch_stan s{}; rozruch_stan_poczatkowy(&s, 0, 1, 0); s.slot_potwierdzony = potw; uint8_t nowy[32]{};
        for (int i = 0; i < 32; ++i) (potw ? s.sha256_jadro_b : s.sha256_jadro_a)[i] = uint8_t(0x50 + potw);
        nowy[0] = uint8_t(0x50 + (potw ^ 1));
        rozruch_podpisz_rekord(&s); if (aktualizacja) SPRAWDZ(rozruch_ustaw_oczekujacy(&s, bursztyn_slot_t(potw ^ 1), 1, 0, 0, nowy));
        std::memcpy(d->gpt.stan[0], &s, 512); std::memcpy(d->gpt.stan[1], &s, 512); };
    auto start = [&] {
        Start r{}; CelZainstalowany c{}; LogSzeregowy log; g_zdarzenie = 0; g_kolejnosc.clear();
        r.blad = znajdz_cel_zainstalowany(&g_bs, uch(401), G(T_DYSK), G(T_ESP), G(T_BSP), log, &c, true);
        if (r.blad == BladCelu::Brak) { r.w = wybierz_slot_ab(&c, kontrola, nullptr, log); r.s = c.ab.stan; }
        SPRAWDZ(!g_zapis); return r; };
    for (uint8_t p = 0; p < 2; ++p) {
        const uint8_t n = p ^ 1;
        przygotuj(p, false); Start r = start(); SPRAWDZ(r.w.slot == p && !r.w.proba && !r.w.odrzucony && g_kolejnosc.empty() && !g_kontrole);
        // Pierwszy start: proba trwale zapisana, w obu kopiach, z FLUSH po kazdej. Drugi bez potwierdzenia: powrot. Trzeci: bez zapisow.
        przygotuj(p, true); r = start(); SPRAWDZ(r.w.slot == n && r.w.proba && r.s.licznik_prob == 1 && g_kolejnosc.size() == 4 && g_kolejnosc[1] == 9 && g_kolejnosc[3] == 9);
        SPRAWDZ(!std::memcmp(d->gpt.stan[0], d->gpt.stan[1], 512));
        r = start(); SPRAWDZ(r.w.slot == p && !r.w.proba && r.w.odrzucony && r.s.stan_oczekujacego == BURSZTYN_STAN_NIEUDANY && g_kontrole == 1);
        r = start(); SPRAWDZ(r.w.slot == p && !r.w.odrzucony && g_kolejnosc.empty());
        // Potwierdzenie przez jadro miedzy startami.
        przygotuj(p, true); r = start(); { bursztyn_rozruch_stan s = r.s; SPRAWDZ(rozruch_potwierdz_sukces(&s, bursztyn_slot_t(n))); std::memcpy(d->gpt.stan[0], &s, 512); std::memcpy(d->gpt.stan[1], &s, 512); }
        r = start(); SPRAWDZ(r.w.slot == n && !r.w.proba && g_kolejnosc.empty() && rozruch_skrot_slotu(&r.s, n)[0] == 0x50 + n);
        // Uszkodzone jadro oczekujace: powrot od razu, bez zuzycia proby.
        przygotuj(p, true); g_wada = "uszkodzone"; r = start(); SPRAWDZ(r.w.slot == p && !r.w.proba && r.s.stan_oczekujacego == BURSZTYN_STAN_NIEUDANY);
        // Kazda usterka zapisu: slot potwierdzony, a nastepny start nadal rozstrzygalny.
        for (int t = 0; t < 2; ++t) for (int i = 0; i < 4; ++i) for (int dl : {1, 99}) {
            przygotuj(p, true); g_awaria_od = i; g_awaria_do = i + dl; g_gubi = t; r = start();
            SPRAWDZ(r.w.slot == p && !r.w.proba && r.w.odrzucony);   // zapis zgubiony po cichu wykrywa odczyt kontrolny
            g_awaria_od = g_awaria_do = -1; r = start(); SPRAWDZ(r.blad == BladCelu::Brak && (r.w.slot == p || (r.w.slot == n && r.w.proba)));
            r = start(); SPRAWDZ(r.w.slot == p);
        }
        // Uszkodzona kopia jest nadpisywana jako pierwsza; druga pozostaje wazna.
        for (int k = 0; k < 2; ++k) { przygotuj(p, true); d->gpt.stan[k][30] ^= 1; r = start(); SPRAWDZ(r.w.slot == n && g_kolejnosc[0] == k); }
        przygotuj(p, true); d->gpt.stan[0][30] ^= 1; d->gpt.stan[1][30] ^= 1; SPRAWDZ(start().blad == BladCelu::Stan && g_kolejnosc.empty());
        przygotuj(p, true); d->media.ReadOnly = 1; r = start(); SPRAWDZ(r.w.slot == p && !r.w.proba && g_kolejnosc.empty());
    }
    // Rozne tresci o tej samej generacji: odmowa.
    przygotuj(0, false); { bursztyn_rozruch_stan s; std::memcpy(&s, d->gpt.stan[1], 512); s.slot_potwierdzony = 1; rozruch_podpisz_rekord(&s); std::memcpy(d->gpt.stan[1], &s, 512); } SPRAWDZ(start().blad == BladCelu::Stan);
    reset_atrapy();
}
#else
static void test_ab() {}
static void test_cel_uefi() {
    CelZainstalowany c{};
    {   // poprawny: nosnik BRB + sentinel (losowe dane) + dysk 4K + dysk celu
        reset_atrapy();
        dodaj_nosnik_brb();
        nowy_dysk(20, 3, [](AtrapaDysku& d) { d.ma_gpt = false; d.losowe.resize(65536); for (auto& x : d.losowe) x = uint8_t(los()); });
        nowy_dysk(30, 6, [](AtrapaDysku& d) { d.media.BlockSize = 4096; }, false);
        AtrapaDysku* cel = nowy_dysk(40, 4);
        SPRAWDZ(uruchom(&c) == BladCelu::Brak);
        SPRAWDZ(c.dysk == uch(40) && c.esp_sfs == uch(40 * 10 + 1) && c.bsp == uch(40 * 10 + 2));
        SPRAWDZ(c.stan.slot == 0 && c.stan.kopie_poprawne == 3 && c.dyski_gpt == 1 && c.dyski_zbadane == 3);
        SPRAWDZ(!g_zapis && g_free_pool == g_locate);
        std::set<uint64_t> dozwolone{1, 2046, 2047};
        for (uint64_t l = 2; l < 34; ++l) dozwolone.insert(l);
        bool tylko = true;
        for (uint64_t l : cel->lba_czytane) tylko &= dozwolone.count(l) > 0;
        SPRAWDZ(tylko && cel->lba_czytane.count(2046) && cel->lba_czytane.count(2047));
    }
    {   // slot B potwierdzony
        reset_atrapy();
        dodaj_nosnik_brb();
        nowy_dysk(40, 4, [](AtrapaDysku& d) { d.gpt.stan_ustaw(0, 3, 1); d.gpt.stan_ustaw(1, 3, 1); });
        SPRAWDZ(uruchom(&c) == BladCelu::Brak && c.stan.slot == 1);
    }
    struct S { const char* nazwa; BladCelu oczek; std::function<void()> f; };
    const S scen[] = {
        {"brak dysku", BladCelu::BrakDysku, [] { dodaj_nosnik_brb(); }},
        {"klon dysku (ten sam GUID)", BladCelu::WieleDyskow, [] { dodaj_nosnik_brb(); nowy_dysk(40, 4); nowy_dysk(50, 5); }},
        {"dysk celu = nosnik BRB", BladCelu::DyskJestNosnikiemBrb, [] { dodaj_nosnik_brb(true); nowy_dysk(40, 4); }},
        {"GPT celu uszkodzony", BladCelu::BrakDysku,
         [] { dodaj_nosnik_brb(); nowy_dysk(40, 4, [](AtrapaDysku& d) { d.gpt.naglowek[60] ^= 1; }); }},
        {"tablica wpisow uszkodzona", BladCelu::Gpt,
         [] { dodaj_nosnik_brb(); nowy_dysk(40, 4, [](AtrapaDysku& d) { d.gpt.wpisy[300] ^= 1; }); }},
        {"brak BSP2 w GPT", BladCelu::Gpt, [] {
             dodaj_nosnik_brb();
             nowy_dysk(40, 4, [](AtrapaDysku& d) { std::memset(d.gpt.wpisy + 128, 0, 128); d.gpt.podpisz(); });
         }},
        {"stan uszkodzony", BladCelu::Stan,
         [] { dodaj_nosnik_brb(); nowy_dysk(40, 4, [](AtrapaDysku& d) { d.gpt.stan[0][9] ^= 1; d.gpt.stan[1][9] ^= 1; }); }},
        {"stan oczekujacy", BladCelu::Stan, [] {
             dodaj_nosnik_brb();
             nowy_dysk(40, 4, [](AtrapaDysku& d) {
                 d.gpt.stan_ustaw(0, 2, 0, 1, BURSZTYN_STAN_OCZEKUJACY);
                 d.gpt.stan_ustaw(1, 2, 0, 1, BURSZTYN_STAN_OCZEKUJACY);
             });
         }},
        {"zmiana nosnika", BladCelu::Odczyt,
         [] { dodaj_nosnik_brb(); nowy_dysk(40, 4, [](AtrapaDysku& d) { d.zmiana_media_od = 1; }); }},
        {"zmiana nosnika, firmware bez kontroli MediaId", BladCelu::Odczyt, [] {
             dodaj_nosnik_brb();
             nowy_dysk(40, 4, [](AtrapaDysku& d) { d.zmiana_media_od = 1; d.firmware_bez_media_id = true; });
         }},
        {"brak SFS ESP", BladCelu::BrakEsp, [] {
             dodaj_nosnik_brb();
             nowy_dysk(40, 4);
             for (Uchwyt& u : g_uch) if (u.id == 401) u.sfs = false;
         }},
        {"ESP z tym GUID na innym dysku", BladCelu::EspNiejednoznaczna, [] {
             dodaj_nosnik_brb();
             nowy_dysk(40, 4);
             g_uch.push_back(Uchwyt{90, nullptr, nullptr, {}, true, polacz(sciezka_pci(9), hd(1, 2048, 1048576, G(T_ESP)))});
         }},
        {"ESP z innym zakresem", BladCelu::EspNiejednoznaczna, [] {
             dodaj_nosnik_brb();
             nowy_dysk(40, 4);
             for (Uchwyt& u : g_uch) if (u.id == 401) u.sciezka = polacz(sciezka_pci(4), hd(1, 2048, 4096, G(T_ESP)));
         }},
        {"dwa SFS ESP", BladCelu::WieleEsp, [] {
             dodaj_nosnik_brb();
             nowy_dysk(40, 4);
             for (Uchwyt u : std::vector<Uchwyt>(g_uch)) if (u.id == 401) { u.id = 499; g_uch.push_back(u); }
         }},
        {"brak partycji BSP2 w firmware", BladCelu::BrakBsp, [] {
             dodaj_nosnik_brb();
             nowy_dysk(40, 4);
             for (auto it = g_uch.begin(); it != g_uch.end(); ++it) if (it->id == 402) { g_uch.erase(it); break; }
         }},
        {"BSP2 na innym dysku", BladCelu::BspNiejednoznaczna, [] {
             dodaj_nosnik_brb();
             nowy_dysk(40, 4);
             g_uch.push_back(Uchwyt{91, nullptr, &g_dyski.back()->bio_part, {}, false,
                                    polacz(sciezka_pci(9), hd(2, 1050624, 4194304, G(T_BSP)))});
         }},
        {"brak sciezki BRB", BladCelu::SciezkaBrb, [] {
             dodaj_nosnik_brb();
             nowy_dysk(40, 4);
             for (Uchwyt& u : g_uch) if (u.id == H_BRB) u.sciezka.clear();
         }},
        {"klon 4K z partycja ESP o tym GUID", BladCelu::EspNiejednoznaczna, [] {
             dodaj_nosnik_brb();
             nowy_dysk(30, 6, [](AtrapaDysku& d) { d.media.BlockSize = 4096; });
             nowy_dysk(40, 4);
         }},
        {"brak FreePool", BladCelu::Firmware, [] { dodaj_nosnik_brb(); nowy_dysk(40, 4); g_bs.FreePool = nullptr; }},
    };
    for (const S& s : scen) {
        reset_atrapy();
        s.f();
        const BladCelu w = uruchom(&c);
        if (w != s.oczek) std::printf("  cel '%s': %s\n", s.nazwa, opis_bledu_celu(w));
        SPRAWDZ(w == s.oczek);
        SPRAWDZ(!g_zapis);
        if (g_bs.FreePool) SPRAWDZ(g_free_pool == g_locate);
    }
    reset_atrapy();
}
#endif

// ---------------------------------------------------------------------------------------------------------------
static void fuzz(long n) {
    long gpt_ok = 0, stan_ok = 0, cfg_ok = 0;
    for (long i = 0; i < n; ++i) {
        DyskGpt d;
        const int k = 1 + int(los() % 4);
        for (int j = 0; j < k; ++j) {
            const uint32_t r = los();
            if (r & 1) d.naglowek[(r >> 1) % 92] ^= uint8_t(1u << ((r >> 9) & 7));
            else d.wpisy[(r >> 1) % 512] ^= uint8_t(1u << ((r >> 12) & 7));
        }
        if (los() & 1) d.podpisz();
        PartycjaGpt e{}, b{};
        if (analizuj(d, &e, &b) == BladGpt::Brak) {
            ++gpt_ok;
            SPRAWDZ(e.pierwszy <= e.ostatni && b.pierwszy <= b.ostatni && guid_rowne(e.typ, GUID_TYP_ESP) &&
                    guid_rowne(b.typ, GUID_TYP_BSP) && (e.ostatni < b.pierwszy || b.ostatni < e.pierwszy) &&
                    !(e.pierwszy <= 2047 && 2046 <= e.ostatni));
        }
        DyskGpt s;
        for (int j = 0; j < k; ++j) {
            const uint32_t r = los();
            s.stan[r & 1][(r >> 1) % 512] ^= uint8_t(1u << ((r >> 10) & 7));
        }
        if (los() % 3 == 0) {
            for (int q = 0; q < 2; ++q) {
                bursztyn_rozruch_stan t;
                std::memcpy(&t, s.stan[q], 512);
                rozruch_podpisz_rekord(&t);
                std::memcpy(s.stan[q], &t, 512);
            }
        }
        const WynikStanu w = rozstrzygnij_stan(s.stan[0], s.stan[1]);
        if (w.blad == BladStanu::Brak) {
            ++stan_ok;
            SPRAWDZ(w.slot <= 1 && w.kopie_poprawne != 0);
        }
        if (i % 4 == 0) {
            std::string c = WPIS_OK;
            const int m = 1 + int(los() % 3);
            for (int j = 0; j < m; ++j) {
                const uint32_t r = los();
                const size_t p = r % c.size();
                switch ((r >> 20) % 3) {
                    case 0: c[p] = char(0x20 + (r >> 8) % 95); break;
                    case 1: c.erase(p, 1); break;
                    default: c.insert(p, 1, "=\n\" #[]-a0"[(r >> 8) % 10]); break;
                }
            }
            if (parsuj(c, &g_k).blad == BladKonfiguracji::Brak) {
                ++cfg_ok;
                if (g_k.rodzaj == RodzajWpisu::Zainstalowany) {
                    const WpisKonfiguracji& e2 = g_k.wpisy[g_k.wybrany];
                    std::string l(g_k.linia);
                    SPRAWDZ(e2.liczba_modulow == 0 && (e2.sha256_jest[0] || e2.sha256_jest[1] || e2.skroty_ze_stanu) &&
                            (" " + l + " ").find(" bursztyn.installed=1 ") != std::string::npos &&
                            std::memcmp(e2.cel_esp, e2.cel_bsp, 16) != 0);
                }
            }
        }
    }
    std::printf("fuzz: iteracje=%ld GPT_ok=%ld stan_ok=%ld cfg_ok=%ld\n", n, gpt_ok, stan_ok, cfg_ok);
}

int main(int argc, char** argv) {
    const long n = argc > 1 ? std::atol(argv[1]) : 20000;
    test_sha256(argc > 2 && argv[2][0] ? argv[2] : nullptr);
    test_guid();
    test_gpt();
    test_stan();
    test_konfiguracja();
    test_sciezki();
    test_cel_uefi();
    test_ab();
    fuzz(n);
    if (argc > 3 && argv[3][0]) {   // konfiguracja nosnika eksperymentalnego: musi byc poprawna, 1 wpis zainstalowany
        std::FILE* f = std::fopen(argv[3], "rb");
        std::string s;
        if (f) { char b[4096]; size_t r; while ((r = std::fread(b, 1, sizeof(b), f)) > 0) s.append(b, r); std::fclose(f); }
        KonfiguracjaBrb k{};
        const WynikKonfiguracji w = parsuj(s, &k);
        SPRAWDZ(f != nullptr && w.blad == BladKonfiguracji::Brak);
        SPRAWDZ(k.liczba_wpisow == 1 && k.wpisy[0].rodzaj == RodzajWpisu::Zainstalowany && k.wpisy[0].sha256_jest[0]);
        std::printf("konfiguracja nosnika %s: blad=%d wiersz=%u wpisy=%u linia_jadra='%s'\n", argv[3], int(w.blad),
                    unsigned(w.wiersz), unsigned(k.liczba_wpisow), k.liczba_wpisow ? k.wpisy[0].linia : "");
    }
    std::printf("system zainstalowany (host): %d PASS, %d FAIL\n", g_spr - g_bledy, g_bledy);
    return g_bledy ? 1 : 0;
}
