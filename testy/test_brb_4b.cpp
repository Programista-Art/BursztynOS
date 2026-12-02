/*
 * BRB - Faza 4B: testy hosta (ASan/UBSan, -Werror).
 *
 * Kod PRODUKCYJNY: rozruch/brb/wspolne/{mapa_normalizowana, informacje_mb2, weryfikacja_informacji, acpi_rsdp,
 * grafika_tryb, moduly_rozruchu, kontrakt_natywny, finalizacja_mapy, mapa_pamieci, rejestr_zasobow}.cpp,
 * rozruch/brb/uefi/{faza_4b, ladowanie_natywne, plik_jadra, mapa_uefi}.cpp oraz KOD JADRA: kontrakt_pamieci.h
 * (zbuduj_z_multiboot2, waliduj, przyjmij_kontrakt_natywny, klasyfikuj_wobec_mapy_mb2), obraz_jadra.h,
 * plan_przejscia.h i jadro/mm/pmm.cpp (PrzyjmijKontraktNatywny, InicjalizujPMMZKontraktem, CzyRamkaWolna,
 * PmmZasobyRozruchuTozsamosciowe; BURSZTYN_PMM_HOST_TEST).
 *
 * SYMULOWANE: pamiec fizyczna [0x3C000000, 0x40000000) zamapowana w hoscie POD TYM SAMYM ADRESEM (mmap stale) -
 * PA == adres hosta, wiec produkcyjny odczyt plikow i dostep tozsamosciowy dzialaja bez zmian; uslugi UEFI (ms_abi):
 * AllocatePages/FreePages/GetMemoryMap (mapa odzwierciedla przydzialy jako EfiLoader*), LocateHandleBuffer,
 * HandleProtocol, FreePool, GOP (QueryMode/SetMode), Simple File System. Oczekiwane wartosci sa liczone niezaleznie
 * (stale, symbole linkera jadra z nm), nie przez serializator.
 *
 * Uzycie: test-brb-4b <jadro_okrojone_R1B> <9 symboli hex: kernel_start boot_end text_start text_end rodata_start
 *         rodata_end data_start kernel_dynamic_end kernel_end>
 */
#include "rozruch/brb/uefi/faza_4b.h"
#include "rozruch/brb/uefi/ladowanie_natywne.h"
#include "rozruch/brb/uefi/plik_jadra.h"
#include "rozruch/brb/wspolne/acpi_rsdp.h"
#include "rozruch/brb/wspolne/finalizacja_mapy.h"
#include "rozruch/brb/wspolne/grafika_tryb.h"
#include "rozruch/brb/wspolne/informacje_mb2.h"
#include "rozruch/brb/wspolne/kontrakt_natywny.h"
#include "rozruch/brb/wspolne/ladowanie.h"
#include "rozruch/brb/wspolne/mapa_normalizowana.h"
#include "rozruch/brb/wspolne/mapa_pamieci.h"
#include "rozruch/brb/wspolne/metadane_jadra.h"
#include "rozruch/brb/wspolne/moduly_rozruchu.h"
#include "rozruch/brb/wspolne/weryfikacja_informacji.h"
#include "jadro/mm/kontrakt_pamieci.h"
#include "jadro/mm/obraz_jadra.h"
#include "jadro/mm/pamiec.h"
#include "jadro/mm/plan_przejscia.h"

#include <sys/mman.h>

#include <algorithm>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

bool CzyRamkaWolna(uint64_t adres_fizyczny);
extern "C" char __executable_start[], _end[];

namespace KP = KontraktPamieci;
using namespace brb;

static int g_ok = 0, g_bledy = 0;
#define SPRAWDZ(w) do { if (w) { ++g_ok; } else { ++g_bledy; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #w); } } while (0)

namespace {

std::vector<uint8_t> wczytaj(const char* p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

struct Jadro {
    std::vector<uint8_t> d;
    PlanLadowania plan{};
    MetadaneWejscia meta{};
    bool ok = false;
    explicit Jadro(std::vector<uint8_t> dane) : d(std::move(dane)) {
        ok = zbuduj_plan_ladowania(d.data(), d.size(), POLITYKA_JADRA_BURSZTYN, &plan).blad == BladElf::Brak &&
             znajdz_metadane_wejscia(d.data(), d.size(), plan, &meta) == BladMetadanych::Brak;
    }
};

/* ===============================================================================================================
 * Pomocnicze: deskryptory EFI (surowe bajty, krok konfigurowalny).
 * ============================================================================================================= */
struct Desk { uint32_t typ; uint64_t pa, strony, atr; };

std::vector<uint8_t> mapa_bajty(const std::vector<Desk>& d, uint64_t krok = 48) {
    std::vector<uint8_t> b(d.size() * krok, 0xEE);   // dopelnienie kroku smieciami (firmware moze tak robic)
    for (size_t i = 0; i < d.size(); ++i) {
        uint8_t e[40] = {};
        std::memcpy(e, &d[i].typ, 4);
        std::memcpy(e + 8, &d[i].pa, 8);
        std::memcpy(e + 24, &d[i].strony, 8);
        std::memcpy(e + 32, &d[i].atr, 8);
        std::memcpy(b.data() + i * krok, e, std::min<uint64_t>(krok, 40));   // krok < 40: celowo obciety (test bledu)
    }
    return b;
}

struct MapaTest {
    std::vector<uint8_t> bajty;
    std::vector<ZakresNormalizowany> bufor = std::vector<ZakresNormalizowany>(1024);
    MapaNormalizowana m{};
    BladMapy bw = BladMapy::Brak;
    BladNormalizacji bn = BladNormalizacji::Brak;
    MapaTest(const std::vector<Desk>& d, uint64_t krok = 48, uint32_t wersja = 1, uint32_t poj = 1024) {
        bajty = mapa_bajty(d, krok);
        m.zakresy = bufor.data();
        m.pojemnosc = poj;
        WidokMapy w{};
        bw = waliduj_mape(bajty.data(), bajty.size(), krok, wersja, &w, nullptr);
        if (bw == BladMapy::Brak) bn = normalizuj_mape(w, 7, &m);
    }
};

const std::vector<Desk> MAPA_OVMF = {
    {7, 0x0, 0xA0, 0},                     // conventional < 640 KiB
    {7, 0x100000, 0x700, 0},
    {10, 0x800000, 0x8, 0},                // NVS (jak OVMF z S3)
    {7, 0x808000, 0x3, 0},
    {10, 0x80B000, 0x1, 0},
    {4, 0x80C000, 0x4, 0},
    {10, 0x810000, 0xF0, 0},
    {4, 0x900000, 0x100, 0},               // BS data
    {7, 0xA00000, 0x1000, 0},
    {2, 0x1A00000, 0x10, 0},               // loader data
    {1, 0x1A10000, 0x10, 0},               // loader code
    {3, 0x1A20000, 0x10, 0},               // BS code
    {6, 0x1A30000, 0x10, 0x8000000000000000ULL},   // runtime data
    {5, 0x1A40000, 0x10, 0x8000000000000000ULL},   // runtime code
    {9, 0x1A50000, 0x10, 0},               // ACPI reclaim
    {0, 0x1A60000, 0x10, 0},               // reserved
    {7, 0x1A70000, 0x10, 0x8000000000000000ULL},   // conventional z RUNTIME -> runtime
    {8, 0x1A80000, 0x10, 0},               // unusable
    {14, 0x1A90000, 0x10, 0},              // persistent
    {15, 0x1AA0000, 0x10, 0},              // unaccepted
    {0x70000001, 0x1AB0000, 0x10, 0},      // OEM - nieznany
    {11, 0xFFC00000, 0x400, 0x8000000000000000ULL},   // MMIO (flash)
    {7, 0x100000000ULL, 0x40000, 0},       // RAM > 4 GiB
};

/* ===============================================================================================================
 * A. Normalizacja mapy.
 * ============================================================================================================= */
void test_normalizacja() {
    std::printf("[4B] A: normalizacja mapy pamieci\n");
    MapaTest t(MAPA_OVMF);
    SPRAWDZ(t.bw == BladMapy::Brak && t.bn == BladNormalizacji::Brak);
    SPRAWDZ(t.m.deskryptory == MAPA_OVMF.size());
    auto klasa = [&](uint64_t pa) {
        KlasaNormalizowana k = KlasaNormalizowana::Nieznana;
        return klasa_zakresu(t.m, pa, 0x1000, &k) ? k : KlasaNormalizowana(0);
    };
    SPRAWDZ(klasa(0x800000) == KlasaNormalizowana::AcpiNvs && klasa(0x810000) == KlasaNormalizowana::AcpiNvs);
    SPRAWDZ(klasa(0x900000) == KlasaNormalizowana::OdzyskiwalnaPoEbs && klasa(0x1A20000) == KlasaNormalizowana::OdzyskiwalnaPoEbs);
    SPRAWDZ(klasa(0x1A00000) == KlasaNormalizowana::Ladowarka && klasa(0x1A10000) == KlasaNormalizowana::Ladowarka);
    SPRAWDZ(klasa(0x1A30000) == KlasaNormalizowana::UslugiRuntime && klasa(0x1A40000) == KlasaNormalizowana::UslugiRuntime);
    SPRAWDZ(klasa(0x1A70000) == KlasaNormalizowana::UslugiRuntime);   // RAM z EFI_MEMORY_RUNTIME
    SPRAWDZ(klasa(0x1A50000) == KlasaNormalizowana::AcpiOdzyskiwalna && klasa(0x1A60000) == KlasaNormalizowana::Zarezerwowana);
    SPRAWDZ(klasa(0x1A80000) == KlasaNormalizowana::Uszkodzona && klasa(0x1A90000) == KlasaNormalizowana::Trwala);
    SPRAWDZ(klasa(0x1AA0000) == KlasaNormalizowana::Niezaakceptowana && klasa(0x1AB0000) == KlasaNormalizowana::Nieznana);
    SPRAWDZ(klasa(0xFFC00000) == KlasaNormalizowana::Mmio && klasa(0x100000000ULL + 0x1000) == KlasaNormalizowana::Dostepna);
    SPRAWDZ(klasa(0xA0000) == KlasaNormalizowana(0));    // luka 640K..1M
    SPRAWDZ(t.m.luki == 2 && t.m.bajty_luk == (0x100000 - 0xA0000) + (0xFFC00000 - 0x1AC0000));
    // Projekcja MB2: kazdy typ wg tabeli (niezaleznie, recznie).
    std::vector<uint8_t> tag(8192);
    uint32_t rozm = 0, ram = 0;
    SPRAWDZ(zapisz_tag_mapy_mb2(t.m, tag.data(), uint32_t(tag.size()), &rozm, &ram) == BladNormalizacji::Brak);
    auto typ_mb2_pod = [&](uint64_t a) -> uint32_t {
        for (uint32_t o = 16; o + 24 <= rozm; o += 24) {
            uint64_t p, n; uint32_t ty;
            std::memcpy(&p, &tag[o], 8); std::memcpy(&n, &tag[o + 8], 8); std::memcpy(&ty, &tag[o + 16], 4);
            if (a >= p && a < p + n) return ty;
        }
        return 0;
    };
    SPRAWDZ(typ_mb2_pod(0x800000) == 4 && typ_mb2_pod(0x80B000) == 4 && typ_mb2_pod(0x808000) == 1);
    SPRAWDZ(typ_mb2_pod(0x900000) == 1 && typ_mb2_pod(0x1A00000) == 1 && typ_mb2_pod(0x1A10000) == 1 && typ_mb2_pod(0x1A20000) == 1);
    SPRAWDZ(typ_mb2_pod(0x1A30000) == 2 && typ_mb2_pod(0x1A40000) == 2 && typ_mb2_pod(0x1A70000) == 2);
    SPRAWDZ(typ_mb2_pod(0x1A50000) == 3 && typ_mb2_pod(0x1A60000) == 2 && typ_mb2_pod(0x1A80000) == 5);
    SPRAWDZ(typ_mb2_pod(0x1A90000) == 2 && typ_mb2_pod(0x1AA0000) == 2 && typ_mb2_pod(0x1AB0000) == 2);
    SPRAWDZ(typ_mb2_pod(0xFFC00000) == 2 && typ_mb2_pod(0x13FFFF000ULL) == 1 && typ_mb2_pod(0xA0000) == 0);
    // Scalanie MB2: [0x900000..0x1A20000+0x10000) = BS + conventional + loader + BS code -> jeden wpis typu 1.
    uint32_t wpisy = (rozm - 16) / 24;
    bool scalony = false;
    for (uint32_t o = 16; o + 24 <= rozm; o += 24) {
        uint64_t p, n; std::memcpy(&p, &tag[o], 8); std::memcpy(&n, &tag[o + 8], 8);
        if (p == 0x900000 && n == 0x1A30000 - 0x900000) scalony = true;
    }
    SPRAWDZ(scalony && wpisy < MAPA_OVMF.size());
    // Kontrola pojemnosci tagu.
    SPRAWDZ(zapisz_tag_mapy_mb2(t.m, tag.data(), 16 + 24 * 3, &rozm, &ram) == BladNormalizacji::BuforMb2ZaMaly);
    // Sortowanie: odwrocona kolejnosc daje identyczny wynik.
    std::vector<Desk> odwr(MAPA_OVMF.rbegin(), MAPA_OVMF.rend());
    MapaTest t2(odwr);
    SPRAWDZ(t2.bn == BladNormalizacji::Brak && t2.m.liczba == t.m.liczba);
    bool rowne = true;
    for (uint32_t i = 0; i < t.m.liczba; ++i)
        rowne &= std::memcmp(&t.m.zakresy[i], &t2.m.zakresy[i], sizeof(ZakresNormalizowany)) == 0;
    SPRAWDZ(rowne);
    // Kroki 40/56/64 - te same zakresy.
    for (uint64_t k : {40ULL, 56ULL, 64ULL, 128ULL}) {
        MapaTest tk(MAPA_OVMF, k);
        SPRAWDZ(tk.bn == BladNormalizacji::Brak && tk.m.liczba == t.m.liczba);
    }
    // Bledy wejscia.
    SPRAWDZ(MapaTest(MAPA_OVMF, 48, 2).bw == BladMapy::ZlaWersja);
    SPRAWDZ(MapaTest(MAPA_OVMF, 44).bw == BladMapy::ZlyRozmiarDeskryptora);
    SPRAWDZ(MapaTest(MAPA_OVMF, 32).bw == BladMapy::ZlyRozmiarDeskryptora);
    SPRAWDZ(MapaTest({{7, 0x100000, 0x10, 0}, {7, 0x108000, 0x10, 0}}).bw == BladMapy::NakladanieWpisow);
    SPRAWDZ(MapaTest({{7, 0x100800, 0x10, 0}}).bw == BladMapy::NiewyrownanyAdres);
    SPRAWDZ(MapaTest({{7, 0x100000, 0, 0}}).bw == BladMapy::ZeroStron);
    SPRAWDZ(MapaTest({{7, 0xFFFFFFFFFFFFF000ULL, 2, 0}}).bw == BladMapy::PrzepelnienieZakresu);
    SPRAWDZ(MapaTest({{7, 1ULL << 52, 1, 0}}).bn == BladNormalizacji::PozaZakresem);
    SPRAWDZ(MapaTest({{7, (1ULL << 52) - 0x1000, 1, 0}}).bn == BladNormalizacji::Brak);
    SPRAWDZ(MapaTest(MAPA_OVMF, 48, 1, 4).bn == BladNormalizacji::ZaMaloMiejsca);
    {   // Rozmiar mapy niepodzielny przez krok.
        std::vector<uint8_t> b = mapa_bajty(MAPA_OVMF);
        WidokMapy w{};
        SPRAWDZ(waliduj_mape(b.data(), b.size() - 8, 48, 1, &w, nullptr) == BladMapy::RozmiarNiewielokrotny);
    }
    {   // > 128 zakresow RAM po scaleniu (limit PMM) - jawny blad.
        std::vector<Desk> d;
        for (int i = 0; i < 130; ++i) { d.push_back({7, 0x1000000ULL + i * 0x20000ULL, 0x10, 0}); d.push_back({0, 0x1010000ULL + i * 0x20000ULL, 0x10, 0}); }
        MapaTest tr(d);
        SPRAWDZ(tr.bn == BladNormalizacji::Brak);
        SPRAWDZ(zapisz_tag_mapy_mb2(tr.m, tag.data(), uint32_t(tag.size()), &rozm, &ram) == BladNormalizacji::ZaDuzoZakresowRam && ram == 130);
    }
    {   // Granica limitu PMM: 127 wpisow typu 1 < 4 GiB - OK; 128 - odmowa; wpisy >= 4 GiB nie licza sie (PMM je pomija).
        auto mapa_n = [](int n, int powyzej) {
            std::vector<Desk> d;
            for (int i = 0; i < n; ++i) { d.push_back({7, 0x1000000ULL + i * 0x20000ULL, 0x10, 0}); d.push_back({0, 0x1010000ULL + i * 0x20000ULL, 0x10, 0}); }
            for (int i = 0; i < powyzej; ++i) { d.push_back({7, 0x100000000ULL + i * 0x20000ULL, 0x10, 0}); d.push_back({0, 0x100010000ULL + i * 0x20000ULL, 0x10, 0}); }
            return d;
        };
        std::vector<uint8_t> tg(64 * 1024);
        uint32_t rz = 0, rm = 0;
        MapaTest a(mapa_n(127, 0)), b(mapa_n(128, 0)), c(mapa_n(127, 60));
        SPRAWDZ(zapisz_tag_mapy_mb2(a.m, tg.data(), uint32_t(tg.size()), &rz, &rm) == BladNormalizacji::Brak && rm == 127);
        SPRAWDZ(zapisz_tag_mapy_mb2(b.m, tg.data(), uint32_t(tg.size()), &rz, &rm) == BladNormalizacji::ZaDuzoZakresowRam && rm == 128);
        SPRAWDZ(zapisz_tag_mapy_mb2(c.m, tg.data(), uint32_t(tg.size()), &rz, &rm) == BladNormalizacji::Brak && rm == 127);
        // Na sucho: ten sam rozmiar i licznik, bez zapisu.
        uint32_t rz2 = 0, rm2 = 0;
        SPRAWDZ(zapisz_tag_mapy_mb2(c.m, nullptr, uint32_t(tg.size()), &rz2, &rm2) == BladNormalizacji::Brak && rz2 == rz && rm2 == rm);
    }
    {   // Scalanie nastepuje tylko przy tej samej klasie, typie i atrybutach.
        MapaTest ts({{7, 0x100000, 0x10, 0xF}, {7, 0x110000, 0x10, 0xF}, {7, 0x120000, 0x10, 0x8}, {2, 0x130000, 0x10, 0x8}});
        SPRAWDZ(ts.bn == BladNormalizacji::Brak && ts.m.liczba == 3 && ts.m.scalone == 1);
    }
    // Zapytania o klase.
    KlasaNormalizowana k{};
    SPRAWDZ(!klasa_zakresu(t.m, 0x7FF000, 0x2000, &k));   // przecina conventional i NVS
    SPRAWDZ(!klasa_zakresu(t.m, 0x9F000, 0x2000, &k));    // przecina luke
    SPRAWDZ(przecina_klase(t.m, 0x7FF000, 0x2000, KlasaNormalizowana::AcpiNvs) && !przecina_klase(t.m, 0x100000, 0x1000, KlasaNormalizowana::AcpiNvs));
}

/* ===============================================================================================================
 * B. GOP: wybor trybu i geometria.
 * ============================================================================================================= */
void test_grafika() {
    std::printf("[4B] B: GOP - wybor trybu i walidacja bufora ramki\n");
    const TrybGop tryby[] = {
        {0, 800, 600, GOP_FORMAT_BGRX, 0, 0, 0, 0, 800},
        {1, 1280, 720, GOP_FORMAT_RGBX, 0, 0, 0, 0, 1280},      // XBGR - pominiety
        {2, 1920, 1080, GOP_FORMAT_BGRX, 0, 0, 0, 0, 1920},
        {3, 1280, 720, GOP_FORMAT_MASKA, 0xFF0000, 0xFF00, 0xFF, 0xFF000000, 1280},
        {4, 2560, 1440, GOP_FORMAT_BGRX, 0, 0, 0, 0, 2560},
        {5, 1280, 720, GOP_FORMAT_BGRX, 0, 0, 0, 0, 1288},
    };
    BladGrafiki b{};
    SPRAWDZ(wybierz_tryb(tryby, 6, 0, PREFERENCJE_GRAFIKI, &b) == 3);    // dokladne 1280x720, najnizszy numer zgodny
    SPRAWDZ(wybierz_tryb(tryby, 3, 0, PREFERENCJE_GRAFIKI, &b) == 2);    // brak 1280x720 zgodnego -> najwiekszy <= 1080p
    const TrybGop duze[] = {{0, 2560, 1440, GOP_FORMAT_BGRX, 0, 0, 0, 0, 2560}, {1, 3840, 2160, GOP_FORMAT_BGRX, 0, 0, 0, 0, 3840}};
    SPRAWDZ(wybierz_tryb(duze, 2, 1, PREFERENCJE_GRAFIKI, &b) == 1);     // tylko tryb biezacy
    SPRAWDZ(wybierz_tryb(duze, 2, 7, PREFERENCJE_GRAFIKI, &b) == -1 && b == BladGrafiki::ZadenTrybNiezgodny);
    const TrybGop xbgr[] = {{0, 1280, 720, GOP_FORMAT_RGBX, 0, 0, 0, 0, 1280}};
    SPRAWDZ(wybierz_tryb(xbgr, 1, 0, PREFERENCJE_GRAFIKI, &b) == -1 && b == BladGrafiki::FormatXbgr);
    SPRAWDZ(wybierz_tryb(nullptr, 0, 0, PREFERENCJE_GRAFIKI, &b) == -1 && b == BladGrafiki::BrakTrybow);
    // Formaty.
    TrybGop t = tryby[0];
    t.format = GOP_FORMAT_BLT; SPRAWDZ(format_zgodny(t) == BladGrafiki::FormatBltOnly);
    t.format = 7; SPRAWDZ(format_zgodny(t) == BladGrafiki::FormatNieznany);
    t = tryby[3]; t.maska_r = 0xFF; t.maska_b = 0xFF0000; SPRAWDZ(format_zgodny(t) == BladGrafiki::MaskiNiezgodne);
    // Geometria.
    OpisFramebuffera f{};
    const TrybGop& g = tryby[5];
    SPRAWDZ(waliduj_framebuffer(g, 0x80000000, 1288ULL * 4 * 720, 39, &f) == BladGrafiki::Brak);
    SPRAWDZ(f.pitch == 1288 * 4 && f.rozmiar_widoczny == 1288ULL * 4 * 720 && f.bpp == 32 && f.poz_r == 16 && f.poz_b == 0);
    SPRAWDZ(waliduj_framebuffer(g, 0x80000000, 1288ULL * 4 * 720 - 1, 39, &f) == BladGrafiki::BuforZaMaly);
    SPRAWDZ(waliduj_framebuffer(g, 0x80000000, 16ULL << 20, 39, &f) == BladGrafiki::Brak && f.rozmiar_widoczny == 1288ULL * 4 * 720 &&
            f.rozmiar_firmware == (16ULL << 20));   // nigdy wiecej niz pitch*wys w zakresie kontraktu
    SPRAWDZ(waliduj_framebuffer(g, 0x4000000000ULL, 16ULL << 20, 39, &f) == BladGrafiki::Brak && f.adres == 0x4000000000ULL);   // > 4 GiB
    SPRAWDZ(waliduj_framebuffer(g, 0x7FFFF00000ULL, 16ULL << 20, 39, &f) == BladGrafiki::AdresNiepoprawny);   // poza MAXPHYADDR
    SPRAWDZ(waliduj_framebuffer(g, 0, 16ULL << 20, 39, &f) == BladGrafiki::AdresNiepoprawny);
    SPRAWDZ(waliduj_framebuffer(g, ~0ULL - 0x1000, 16ULL << 20, 52, &f) == BladGrafiki::AdresNiepoprawny);
    TrybGop zly = g; zly.piksele_na_linie = 1000;
    SPRAWDZ(waliduj_framebuffer(zly, 0x80000000, 16ULL << 20, 39, &f) == BladGrafiki::PitchNiepoprawny);
    zly = g; zly.wysokosc = 32;
    SPRAWDZ(waliduj_framebuffer(zly, 0x80000000, 16ULL << 20, 39, &f) == BladGrafiki::WymiaryNiepoprawne);
    SPRAWDZ(waliduj_framebuffer(tryby[1], 0x80000000, 16ULL << 20, 39, &f) == BladGrafiki::FormatXbgr);
}

/* ===============================================================================================================
 * C. ACPI RSDP.
 * ============================================================================================================= */
struct PamiecAcpi {
    std::map<uint64_t, std::vector<uint8_t>> obszary;
    static const uint8_t* czytaj(void* k, uint64_t pa, uint64_t n) {
        auto* p = static_cast<PamiecAcpi*>(k);
        for (auto& o : p->obszary)
            if (pa >= o.first && n <= o.second.size() && pa - o.first <= o.second.size() - n) return o.second.data() + (pa - o.first);
        return nullptr;
    }
};

std::vector<uint8_t> rsdp(uint8_t rewizja, uint32_t dlugosc, uint64_t xsdt = 0x7F000000, uint32_t rsdt = 0x7F001000) {
    std::vector<uint8_t> r(std::max<uint32_t>(dlugosc, 20), 0);
    std::memcpy(r.data(), "RSD PTR ", 8);
    std::memcpy(&r[9], "BRBTST", 6);
    r[15] = rewizja;
    std::memcpy(&r[16], &rsdt, 4);
    if (dlugosc >= 36) { std::memcpy(&r[20], &dlugosc, 4); std::memcpy(&r[24], &xsdt, 8); }
    uint8_t s = 0;
    for (int i = 0; i < 20; ++i) s = uint8_t(s + r[i]);
    r[8] = uint8_t(-s);
    if (dlugosc >= 36) {
        s = 0;
        for (uint32_t i = 0; i < dlugosc; ++i) s = uint8_t(s + r[i]);
        r[32] = uint8_t(-s);
    }
    return r;
}

std::vector<uint8_t> tablica_konf(const std::vector<std::pair<const uint8_t*, uint64_t>>& w) {
    std::vector<uint8_t> t(w.size() * 24, 0);
    for (size_t i = 0; i < w.size(); ++i) { std::memcpy(&t[i * 24], w[i].first, 16); std::memcpy(&t[i * 24 + 16], &w[i].second, 8); }
    return t;
}

void test_acpi() {
    std::printf("[4B] C: RSDP ACPI\n");
    static const uint8_t inny[16] = {1, 2, 3};
    auto uruchom = [](std::vector<uint8_t> r20, std::vector<uint8_t> r10, bool z20 = true, bool z10 = true) {
        PamiecAcpi p;
        if (!r20.empty()) p.obszary[0x7E000014] = r20;
        if (!r10.empty()) p.obszary[0x7E001000] = r10;
        std::vector<std::pair<const uint8_t*, uint64_t>> w = {{inny, 0x1234}};
        if (z20) w.push_back({GUID_ACPI_20, 0x7E000014});
        if (z10) w.push_back({GUID_ACPI_10, 0x7E001000});
        p.obszary[0x7D000000] = tablica_konf(w);
        WynikAcpi wy{};
        const BladAcpi b = znajdz_rsdp(DostepOdczytu{PamiecAcpi::czytaj, &p}, 0x7D000000, w.size(), &wy);
        return std::make_pair(b, wy);
    };
    auto [b, w] = uruchom(rsdp(2, 36), rsdp(0, 20));
    SPRAWDZ(b == BladAcpi::Brak && w.z_guid_20 && w.rewizja == 2 && w.dlugosc == 36 && w.xsdt == 0x7F000000 && w.adres == 0x7E000014);
    SPRAWDZ(std::memcmp(w.kopia, rsdp(2, 36).data(), 36) == 0 && suma_bajtow(w.kopia, 36) == 0);
    { auto r = rsdp(2, 48); auto [b2, w2] = uruchom(r, {}); SPRAWDZ(b2 == BladAcpi::Brak && w2.dlugosc == 48); }   // pelna Length
    { auto r = rsdp(2, 36); r[30] ^= 1; auto [b2, w2] = uruchom(r, rsdp(0, 20));
      SPRAWDZ(b2 == BladAcpi::Brak && !w2.z_guid_20 && w2.rewizja == 0 && w2.blad_20 == BladAcpi::ZlaSumaRozszerzona); }   // fallback 1.0
    { auto r = rsdp(2, 36); r[30] ^= 1; auto [b2, w2] = uruchom(r, {}, true, false); SPRAWDZ(b2 == BladAcpi::ZlaSumaRozszerzona); }
    { auto r = rsdp(2, 36); r[3] = 'X'; auto [b2, w2] = uruchom(r, {}, true, false); SPRAWDZ(b2 == BladAcpi::ZlaSygnatura); }
    { auto r = rsdp(2, 36); r[9] ^= 1; auto [b2, w2] = uruchom(r, {}, true, false); SPRAWDZ(b2 == BladAcpi::ZlaSumaV1); }
    { auto r = rsdp(1, 20); auto [b2, w2] = uruchom({}, r, false, true); SPRAWDZ(b2 == BladAcpi::NieobslugiwanaRewizja); }
    { auto r = rsdp(0, 20); auto [b2, w2] = uruchom(r, {}, true, false); SPRAWDZ(b2 == BladAcpi::NieobslugiwanaRewizja); }   // 2.0 GUID, rewizja 0
    { auto r = rsdp(2, 300); auto [b2, w2] = uruchom(r, {}, true, false); SPRAWDZ(b2 == BladAcpi::ZlaDlugosc); }
    { auto r = rsdp(2, 30); uint32_t d = 30; std::memcpy(&r[20], &d, 4); r.resize(36);
      auto [b2, w2] = uruchom(r, {}, true, false); SPRAWDZ(b2 == BladAcpi::ZlaDlugosc || b2 == BladAcpi::ZlaSumaV1); }
    { auto r = rsdp(2, 36, 0); auto [b2, w2] = uruchom(r, {}, true, false); SPRAWDZ(b2 == BladAcpi::ZlyAdresTablic); }
    { auto r = rsdp(2, 48); r.resize(40); auto [b2, w2] = uruchom(r, {}, true, false); SPRAWDZ(b2 == BladAcpi::Nieczytelny); }   // Length poza pamiecia
    { auto [b2, w2] = uruchom({}, {}, false, false); SPRAWDZ(b2 == BladAcpi::BrakRsdp); }
    {
        PamiecAcpi p;
        WynikAcpi wy{};
        SPRAWDZ(znajdz_rsdp(DostepOdczytu{PamiecAcpi::czytaj, &p}, 0, 0, &wy) == BladAcpi::BrakTablicyKonfiguracji);
        SPRAWDZ(znajdz_rsdp(DostepOdczytu{PamiecAcpi::czytaj, &p}, 0x7D000000, 5000, &wy) == BladAcpi::ZaDuzoWpisow);
        SPRAWDZ(znajdz_rsdp(DostepOdczytu{PamiecAcpi::czytaj, &p}, 0x7D000000, 3, &wy) == BladAcpi::TablicaPozaZakresem);
        SPRAWDZ(znajdz_rsdp(DostepOdczytu{PamiecAcpi::czytaj, &p}, ~0ULL - 10, 3, &wy) == BladAcpi::TablicaPozaZakresem);
    }
}

/* ===============================================================================================================
 * D. Polityka modulow.
 * ============================================================================================================= */
void test_moduly() {
    std::printf("[4B] D: polityka modulow\n");
    SPRAWDZ(waliduj_opisy(MODULY_DOMYSLNE, LICZBA_MODULOW_DOMYSLNYCH) == BladModulu::Brak);
    SPRAWDZ(MODULY_DOMYSLNE[0].wymagany && !MODULY_DOMYSLNE[1].wymagany);
    const OpisModulu dup[2] = {{u"\\a", "a", "x.pak", true}, {u"\\b", "b", "x.pak", false}};
    SPRAWDZ(waliduj_opisy(dup, 2) == BladModulu::EtykietaPowtorzona);
    const OpisModulu zle[1] = {{u"\\a", "a", "z spacja", true}};
    SPRAWDZ(waliduj_opisy(zle, 1) == BladModulu::EtykietaNiepoprawna);
    {   // Faza 6: MODULY_MAKS = 32 - tablica o rozmiarze MODULY_MAKS + 1 (wczesniej test polegal na limicie 8).
        static OpisModulu duzo[MODULY_MAKS + 1];
        static char etykiety[MODULY_MAKS + 1][8];
        for (uint32_t i = 0; i <= MODULY_MAKS; ++i) {
            std::snprintf(etykiety[i], sizeof(etykiety[i]), "m%u", i);
            duzo[i] = OpisModulu{u"\\m", "\\m", etykiety[i], true};
        }
        SPRAWDZ(waliduj_opisy(duzo, MODULY_MAKS) == BladModulu::Brak);
        SPRAWDZ(waliduj_opisy(duzo, MODULY_MAKS + 1) == BladModulu::ZaDuzoModulow);
    }
    SPRAWDZ(!etykieta_poprawna("") && !etykieta_poprawna(nullptr) && !etykieta_poprawna("\x7F") && etykieta_poprawna("bsf/DejaVuSans.ttf"));
    SPRAWDZ(!etykieta_poprawna(std::string(64, 'a').c_str()) && etykieta_poprawna(std::string(63, 'a').c_str()));
    SPRAWDZ(waliduj_zaladowany(0x3C000000, 1000, 0, 0x100000, 0xC7C000) == BladModulu::Brak);
    SPRAWDZ(waliduj_zaladowany(0x3C000000, 0, 0, 0x100000, 0xC7C000) == BladModulu::PustyModul);
    SPRAWDZ(waliduj_zaladowany(0x3C000000, MODUL_MAKS_ROZMIAR + 1, 0, 0x100000, 0xC7C000) == BladModulu::ZaDuzy);
    SPRAWDZ(waliduj_zaladowany(0x3C000000, 1000, MODULY_MAKS_LACZNIE - 999, 0x100000, 0xC7C000) == BladModulu::ZaDuzoLacznie);
    SPRAWDZ(waliduj_zaladowany(0xFFFFF000ULL, 0x1000, 0, 0x100000, 0xC7C000) == BladModulu::AdresNiereprezentowalny);
    SPRAWDZ(waliduj_zaladowany(0x100000000ULL, 0x1000, 0, 0x100000, 0xC7C000) == BladModulu::AdresNiereprezentowalny);
    SPRAWDZ(waliduj_zaladowany(0x500000, 0x1000, 0, 0x100000, 0xC7C000) == BladModulu::CienOkna);   // pod VA okna
    const uint8_t dobry[32] = {'B', 'T', 'P', 'K', '1'};
    const uint8_t zly[32] = {'B', 'T', 'P', 'K', '2'};
    SPRAWDZ(waliduj_tresc("tapety.pak", dobry, 32) == BladModulu::Brak && waliduj_tresc("tapety.pak", zly, 32) == BladModulu::MagicNiepoprawny);
    SPRAWDZ(waliduj_tresc("tapety.pak", dobry, 31) == BladModulu::MagicNiepoprawny && waliduj_tresc("test8k.bmp", zly, 32) == BladModulu::Brak);
    SPRAWDZ(odcisk_fnv1a64(reinterpret_cast<const uint8_t*>("a"), 1) == 0xAF63DC4C8601EC8CULL);   // wektor FNV-1a 64
}

/* ===============================================================================================================
 * E. MBI: serializacja + niezalezna weryfikacja + mutacje + adapter MB2 jadra.
 * ============================================================================================================= */
struct Pakiet {
    MapaTest mapa{MAPA_OVMF};
    OpisFramebuffera fb{};
    WynikAcpi acpi{};
    std::vector<uint8_t> rsdp_bajty = rsdp(2, 36);
    ModulMb2 mod[2] = {{0x3B000000, 0x3B0A0000, "tapety.pak"}, {0x3B100000, 0x3B100010, "test8k.bmp"}};
    ModulOczekiwany ocz_mod[2] = {{0x3B000000, 0x3B0A0000, "tapety.pak"}, {0x3B100000, 0x3B100010, "test8k.bmp"}};
    ZakresWlasny wlasne[1] = {{0x1A00000, 0x10000}};
    std::vector<uint8_t> mbi = std::vector<uint8_t>(65536, 0xCC);
    UkladInformacji u{};
    Pakiet() {
        const TrybGop t{2, 1280, 720, GOP_FORMAT_BGRX, 0, 0, 0, 0, 1280};
        waliduj_framebuffer(t, 0x80000000, 1280 * 4 * 720, 39, &fb);
        acpi.blad = BladAcpi::Brak;
        acpi.rewizja = 2;
        acpi.dlugosc = 36;
        acpi.adres = 0x7E000014;
        std::memcpy(acpi.kopia, rsdp_bajty.data(), 36);
    }
    DaneInformacji dane() const {
        return DaneInformacji{LINIA_POLECEN_DOMYSLNA, NAZWA_PROGRAMU_ROZRUCHOWEGO, 0x3CA97000, mod, 2, &fb, &acpi, 0x3F5EC018, &mapa.m};
    }
    OczekiwaniaInformacji oczekiwania() const {
        return OczekiwaniaInformacji{mapa.bajty.data(), mapa.bajty.size(), 48, LINIA_POLECEN_DOMYSLNA, NAZWA_PROGRAMU_ROZRUCHOWEGO,
                                     0x3CA97000, ocz_mod, 2, 0x80000000, 1280 * 4 * 720, 1280, 1280, 720,
                                     rsdp_bajty.data(), 36, 2, 0x3F5EC018, wlasne, 1};
    }
    BladInformacji serializuj() {
        BladNormalizacji bm{};
        return serializuj_informacje(dane(), mbi.data(), uint32_t(mbi.size()), &u, &bm);
    }
};

uint32_t r32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }

// Przesuniecie pierwszego tagu danego typu.
int64_t tag(const std::vector<uint8_t>& m, uint32_t typ) {
    for (uint32_t o = 8; o + 8 <= r32(m.data());) {
        if (r32(&m[o]) == typ) return o;
        if (r32(&m[o]) == 0) break;
        o += (r32(&m[o + 4]) + 7) & ~7u;
    }
    return -1;
}

void test_mbi() {
    std::printf("[4B] E: MBI - serializacja, niezalezna weryfikacja, mutacje, adapter MB2 jadra\n");
    Pakiet p;
    SPRAWDZ(p.serializuj() == BladInformacji::Brak);
    const uint32_t calosc = r32(p.mbi.data());
    SPRAWDZ(calosc == p.u.rozmiar && calosc % 8 == 0 && r32(&p.mbi[4]) == 0);
    SPRAWDZ(r32(&p.mbi[calosc - 8]) == 0 && r32(&p.mbi[calosc - 4]) == 8);   // tag koncowy
    SPRAWDZ(tag(p.mbi, 6) == p.u.przes_mapy && r32(&p.mbi[p.u.przes_mapy + 8]) == 24);
    // Kolejnosc i obecnosc: 1, 2, 21, 3, 3, 8, 12, 14, 15, 6, 0.
    std::vector<uint32_t> typy;
    for (uint32_t o = 8; o < calosc; o += (r32(&p.mbi[o + 4]) + 7) & ~7u) typy.push_back(r32(&p.mbi[o]));
    SPRAWDZ((typy == std::vector<uint32_t>{1, 2, 21, 3, 3, 8, 12, 14, 15, 6, 0}));
    SPRAWDZ(std::string(reinterpret_cast<const char*>(&p.mbi[tag(p.mbi, 2) + 8])) == "Bursztynowy Program Rozruchowy");
    SPRAWDZ(r32(&p.mbi[tag(p.mbi, 21) + 8]) == 0x3CA97000);
    SPRAWDZ(r32(&p.mbi[tag(p.mbi, 8) + 4]) == 38 && p.mbi[tag(p.mbi, 8) + 28] == 32 && p.mbi[tag(p.mbi, 8) + 32] == 16);
    SPRAWDZ(r32(&p.mbi[tag(p.mbi, 15) + 4]) == 8 + 36 && r32(&p.mbi[tag(p.mbi, 14) + 4]) == 8 + 20);
    // Bajty poza total_size nietkniete (0xCC).
    SPRAWDZ(p.mbi[calosc] == 0xCC);
    RaportWeryfikacjiInformacji r{};
    const OczekiwaniaInformacji o = p.oczekiwania();
    SPRAWDZ(weryfikuj_informacje(p.mbi.data(), p.mbi.size(), o, &r) == BladWeryfikacjiInformacji::Brak);
    SPRAWDZ(r.tagi == 11 && r.moduly == 2 && r.deskryptory_sprawdzone == MAPA_OVMF.size());

    // Mutacje bajt po bajcie: kazdy pojedynczy bajt struktury (poza znakami danych modulow-linii) musi zostac
    // wykryty - liczymy te, ktore przeszly.
    uint32_t przepuszczone = 0, mutacje = 0;
    for (uint32_t i = 0; i < calosc; ++i) {
        std::vector<uint8_t> m = p.mbi;
        m[i] ^= 0x01;
        ++mutacje;
        if (weryfikuj_informacje(m.data(), m.size(), o, nullptr) == BladWeryfikacjiInformacji::Brak) {
            ++przepuszczone;
            std::printf("  mutacja bajtu %u (tag @%u) przepuszczona\n", i, i);
        }
    }
    SPRAWDZ(przepuszczone == 0);
    std::printf("  mutacje bajtowe MBI: %u, przepuszczone: %u\n", mutacje, przepuszczone);
    // Mutacje strukturalne.
    auto z_mutacja = [&](std::function<void(std::vector<uint8_t>&)> f, BladWeryfikacjiInformacji ocz, const char* opis) {
        std::vector<uint8_t> m = p.mbi;
        f(m);
        const BladWeryfikacjiInformacji b = weryfikuj_informacje(m.data(), m.size(), o, nullptr);
        if (b != ocz) std::printf("  mutacja '%s': %s\n", opis, opis_bledu_weryfikacji_informacji(b));
        SPRAWDZ(b == ocz);
    };
    z_mutacja([&](auto& m) { uint32_t v = calosc - 8; std::memcpy(&m[0], &v, 4); }, BladWeryfikacjiInformacji::BrakKonca, "bez tagu 0");
    z_mutacja([&](auto& m) { uint32_t v = calosc + 8; std::memcpy(&m[0], &v, 4); std::memset(&m[calosc], 0, 8); },
              BladWeryfikacjiInformacji::DaneZaKoncem, "dane za tagiem 0");
    z_mutacja([&](auto& m) { uint32_t v = 16; std::memcpy(&m[tag(m, 21) + 4], &v, 4); }, BladWeryfikacjiInformacji::TagZlyRozmiar, "tag 21 rozmiar");
    z_mutacja([&](auto& m) { uint32_t v = 2; std::memcpy(&m[tag(m, 21)], &v, 4); }, BladWeryfikacjiInformacji::TagPowtorzony, "duplikat tagu 2");
    z_mutacja([&](auto& m) { uint32_t v = 20; std::memcpy(&m[tag(m, 21)], &v, 4); }, BladWeryfikacjiInformacji::TagNieznany, "tag 20 (BS aktywne)");
    z_mutacja([&](auto& m) { m[tag(m, 1) + 8 + 3] = 0x07; }, BladWeryfikacjiInformacji::Lancuch, "znak sterujacy w linii");
    z_mutacja([&](auto& m) { m[tag(m, 2) + 8] = 'b'; }, BladWeryfikacjiInformacji::NazwaNiezgodna, "nazwa");
    z_mutacja([&](auto& m) { m[tag(m, 8) + 38] = 1; }, BladWeryfikacjiInformacji::Dopelnienie, "dopelnienie tagu 8");
    z_mutacja([&](auto& m) { uint32_t v = 0x3B000000 + 0x1000; std::memcpy(&m[tag(m, 3) + 8], &v, 4); },
              BladWeryfikacjiInformacji::ModulNiezgodny, "adres modulu");
    z_mutacja([&](auto& m) { uint32_t v = 0x3CA98000; std::memcpy(&m[tag(m, 21) + 8], &v, 4); }, BladWeryfikacjiInformacji::BazaNiezgodna, "baza");
    z_mutacja([&](auto& m) { m[tag(m, 15) + 8 + 30] ^= 1; m[tag(m, 15) + 8 + 32] ^= 1; },
              BladWeryfikacjiInformacji::AcpiNiezgodne, "RSDP zmieniony z poprawna suma rozszerzona");
    z_mutacja([&](auto& m) { uint32_t v = 4; std::memcpy(&m[p.u.przes_mapy + 16 + 16], &v, 4); },
              BladWeryfikacjiInformacji::MapaNiezgodnaZFirmware, "typ pierwszego wpisu RAM -> NVS");
    {   // Zasob przejmowany przez jadro na pamieci nie-RAM.
        OczekiwaniaInformacji o2 = o;
        const ZakresWlasny nvs[1] = {{0x800000, 0x1000}};
        o2.wlasne = nvs;
        SPRAWDZ(weryfikuj_informacje(p.mbi.data(), p.mbi.size(), o2, nullptr) == BladWeryfikacjiInformacji::ZasobPozaRam);
        o2 = o; o2.tablica_systemowa = 0;
        SPRAWDZ(weryfikuj_informacje(p.mbi.data(), p.mbi.size(), o2, nullptr) == BladWeryfikacjiInformacji::Efi64Niezgodny);
        o2 = o; o2.fb_rozmiar_firmware = 1280 * 4 * 720 - 1;
        SPRAWDZ(weryfikuj_informacje(p.mbi.data(), p.mbi.size(), o2, nullptr) == BladWeryfikacjiInformacji::FramebufferNiezgodny);
        o2 = o; o2.liczba_modulow = 1;
        SPRAWDZ(weryfikuj_informacje(p.mbi.data(), p.mbi.size(), o2, nullptr) == BladWeryfikacjiInformacji::ModulNiezgodny);
    }
    {   // Terminacja i granice petli zasobow wlasnych (regresja M3 / przepelnienie konca zakresu).
        struct Przypadek { uint64_t pa, dl; BladWeryfikacjiInformacji ocz; uint64_t adres; const char* opis; };
        const Przypadek pp[] = {
            {0x1A00000, 0, BladWeryfikacjiInformacji::ZasobPozaRam, 0x1A00000, "dlugosc zero"},
            {0xFFFFFFFFFFFFF000ULL, 0x1000, BladWeryfikacjiInformacji::ZasobPozaRam, 0xFFFFFFFFFFFFF000ULL, "maks. adres (koniec 2^64)"},
            {0xFFFFFFFFFFFFE000ULL, 0x1000, BladWeryfikacjiInformacji::ZasobPozaRam, 0xFFFFFFFFFFFFE000ULL, "pod 2^64, poza mapa"},
            {0x10000, ~0ULL, BladWeryfikacjiInformacji::ZasobPozaRam, 0x10000, "przepelnienie konca"},
            {0x13FFFF000ULL, 0x2000, BladWeryfikacjiInformacji::ZasobPozaRam, 0x140000000ULL, "luka za ostatnim wpisem"},
            {0x9F000, 0x2000, BladWeryfikacjiInformacji::ZasobPozaRam, 0xA0000, "luka miedzy wpisami"},
            {0x1A2F000, 0x2000, BladWeryfikacjiInformacji::ZasobPozaRam, 0x1A30000, "granica RAM -> runtime"},
            {0x1A00000, 0x30000, BladWeryfikacjiInformacji::Brak, 0, "dokladnie do granicy wpisu"},
            {0x1A2F000, 0x1000, BladWeryfikacjiInformacji::Brak, 0, "ostatnia strona przed granica"},
        };
        for (const Przypadek& c : pp) {
            OczekiwaniaInformacji o2 = o;
            const ZakresWlasny z[1] = {{c.pa, c.dl}};
            o2.wlasne = z;
            o2.liczba_wlasnych = 1;
            RaportWeryfikacjiInformacji rw{};
            const BladWeryfikacjiInformacji b = weryfikuj_informacje(p.mbi.data(), p.mbi.size(), o2, &rw);
            if (b != c.ocz || (c.ocz != BladWeryfikacjiInformacji::Brak && rw.adres_bledu != c.adres))
                std::printf("  zasob wlasny '%s': %s adres 0x%llx\n", c.opis, opis_bledu_weryfikacji_informacji(b),
                            static_cast<unsigned long long>(rw.adres_bledu));
            SPRAWDZ(b == c.ocz);
            SPRAWDZ(c.ocz == BladWeryfikacjiInformacji::Brak || rw.adres_bledu == c.adres);
        }
    }
    // Serializator: wejscia niepoprawne.
    {
        Pakiet q;
        DaneInformacji d = q.dane();
        BladNormalizacji bm{};
        d.baza_ladowania = 0x100000000ULL;
        SPRAWDZ(serializuj_informacje(d, q.mbi.data(), 65536, &q.u, &bm) == BladInformacji::BazaNiereprezentowalna);
        d = q.dane();
        ModulMb2 wysoki[1] = {{0xFFFFF000ULL, 0x100000000ULL, "x"}};
        d.moduly = wysoki; d.liczba_modulow = 1;
        SPRAWDZ(serializuj_informacje(d, q.mbi.data(), 65536, &q.u, &bm) == BladInformacji::ModulNiepoprawny);
        d = q.dane(); d.linia_polecen = "zla\nlinia";
        SPRAWDZ(serializuj_informacje(d, q.mbi.data(), 65536, &q.u, &bm) == BladInformacji::LiniaNiepoprawna);
        d = q.dane(); d.nazwa = "";
        SPRAWDZ(serializuj_informacje(d, q.mbi.data(), 65536, &q.u, &bm) == BladInformacji::NazwaNiepoprawna);
        d = q.dane();
        SPRAWDZ(serializuj_informacje(d, q.mbi.data(), 200, &q.u, &bm) == BladInformacji::BrakPojemnosci);
        SPRAWDZ(serializuj_informacje(d, q.mbi.data() + 4, 6000, &q.u, &bm) == BladInformacji::Wyrownanie);
        OpisFramebuffera f = q.fb; f.bpp = 24; d.framebuffer = &f;
        SPRAWDZ(serializuj_informacje(d, q.mbi.data(), 65536, &q.u, &bm) == BladInformacji::FramebufferNiepoprawny);
        d = q.dane(); WynikAcpi a = q.acpi; a.kopia[5] ^= 1; d.acpi = &a;
        SPRAWDZ(serializuj_informacje(d, q.mbi.data(), 65536, &q.u, &bm) == BladInformacji::AcpiNiepoprawne);
        {   // Framebuffer powyzej 4 GiB: pelny adres 64-bit w tagu 8 (bez obcinania).
            Pakiet w;
            const TrybGop t{2, 1280, 720, GOP_FORMAT_BGRX, 0, 0, 0, 0, 1280};
            SPRAWDZ(waliduj_framebuffer(t, 0x4000000000ULL, 1280 * 4 * 720, 39, &w.fb) == BladGrafiki::Brak);
            SPRAWDZ(w.serializuj() == BladInformacji::Brak);
            uint64_t adres_fb = 0;
            std::memcpy(&adres_fb, &w.mbi[tag(w.mbi, 8) + 8], 8);
            SPRAWDZ(adres_fb == 0x4000000000ULL);
            OczekiwaniaInformacji o3 = w.oczekiwania();
            o3.fb_adres = 0x4000000000ULL;
            SPRAWDZ(weryfikuj_informacje(w.mbi.data(), w.mbi.size(), o3, nullptr) == BladWeryfikacjiInformacji::Brak);
        }
        // Najmniejsza pojemnosc mieszczaca strukture: dokladnie calosc.
        d = q.dane();
        SPRAWDZ(serializuj_informacje(d, q.mbi.data(), calosc, &q.u, &bm) == BladInformacji::Brak);
        SPRAWDZ(serializuj_informacje(d, q.mbi.data(), calosc - 8, &q.u, &bm) == BladInformacji::BrakPojemnosci);
    }
}

/* ===============================================================================================================
 * E2. Limit zakresow RAM w PRODUKCYJNYM PMM (pmm.cpp, sciezka adaptera MB2, srodowisko hosta R1A: obraz 1-2 MiB).
 * ============================================================================================================= */
void test_limit_pmm() {
    std::printf("[4B] E2: limit zakresow RAM w produkcyjnym PMM (127 OK, 128 odmowa) - tag 6 z BRB\n");
    auto mapa_n = [](int n) {
        std::vector<Desk> d = {{7, 0x100000, 0x300, 0}};   // obraz 1-2 MiB na RAM (pierwszy zakres typu 1)
        for (int i = 1; i < n; ++i) { d.push_back({7, 0x1000000ULL + i * 0x20000ULL, 0x10, 0}); d.push_back({0, 0x1010000ULL + i * 0x20000ULL, 0x10, 0}); }
        return d;
    };
    auto pmm = [](const std::vector<Desk>& d, bool wymus) -> std::pair<BladNormalizacji, uint32_t> {
        MapaTest t(d);
        std::vector<uint64_t> bufor(16 * 1024, 0);   // wyrownany do 8; PA == adres hosta (PmmHost: dostep = nullptr)
        uint8_t* mbi = reinterpret_cast<uint8_t*>(bufor.data());
        uint32_t rz = 0, ram = 0;
        BladNormalizacji b = zapisz_tag_mapy_mb2(t.m, mbi + 8, 100000, &rz, &ram);
        if (b != BladNormalizacji::Brak && !wymus) return {b, 0};
        if (b != BladNormalizacji::Brak) {   // wymuszenie: tag z pominieciem kontroli BRB (czy PMM rzeczywiscie odmawia)
            rz = 16 + 24 * 0;
            uint32_t off = 16;
            for (uint32_t i = 0; i < t.m.liczba; ++i) {
                const uint64_t p = t.m.zakresy[i].poczatek, n = t.m.zakresy[i].koniec - p;
                const uint32_t ty = typ_mb2(t.m.zakresy[i].klasa), zero = 0;
                std::memcpy(mbi + 8 + off, &p, 8); std::memcpy(mbi + 8 + off + 8, &n, 8);
                std::memcpy(mbi + 8 + off + 16, &ty, 4); std::memcpy(mbi + 8 + off + 20, &zero, 4);
                off += 24;
            }
            const uint32_t h[4] = {6, off, 24, 0};
            std::memcpy(mbi + 8, h, 16);
            rz = off;
        }
        const uint32_t krok = (rz + 7) & ~7u;
        const uint32_t calosc = 8 + krok + 8, koniec[2] = {0, 8}, nag[2] = {calosc, 0};
        std::memcpy(mbi + 8 + krok, koniec, 8);
        std::memcpy(mbi, nag, 8);
        InicjalizujPMM(reinterpret_cast<uintptr_t>(mbi));
        return {b, PmmStatusRozruchu().kod};
    };
    const auto r127 = pmm(mapa_n(127), false);
    SPRAWDZ(r127.first == BladNormalizacji::Brak && r127.second == 0);
    const auto r128 = pmm(mapa_n(128), false);
    SPRAWDZ(r128.first == BladNormalizacji::ZaDuzoZakresowRam);   // BRB odmawia przed publikacja
    const auto r128w = pmm(mapa_n(128), true);
    // Ten sam tag przekazany PMM: 128 miejsc HHDM zajmuja wpisy RAM, wiec rejestracja podkladu obrazu
    // (dodaj_zakres_direct_map) zawodzi -> PMM odmawia startu (ZAKRES_NIEPOPRAWNY dla OBRAZ_JADRA).
    SPRAWDZ(r128w.second == uint32_t(KP::Blad::ZAKRES_NIEPOPRAWNY));
    std::printf("  PMM: 127 zakresow -> kod %u, 128 zakresow (wymuszone) -> kod %u (%s)\n", r127.second, r128w.second,
                KP::opis_bledu(KP::Blad(r128w.second)));
}

}  // namespace

// Faza 4C: testy jednostkowe (maszyna stanow EBS, GDT/TSS/IDT, stan CPU, tlumaczenie VA).
#include "test_brb_4c.inc"

// Czesci F-H (kontrakt, PMM, finalizacja, transakcja na symulowanym UEFI) - test_brb_4b_e2e.inc (+ e2e 4C).
#include "test_brb_4b_e2e.inc"

int main(int argc, char** argv) {
    std::printf("BRB - testy hosta Fazy 4B\n");
    test_normalizacja();
    test_grafika();
    test_acpi();
    test_moduly();
    test_mbi();
    test_limit_pmm();
    t4c::test_4c_jednostkowe();
    uruchom_czesci_e2e(argc, argv);
    std::printf("BRB 4B: sprawdzenia=%d bledy=%d\n", g_ok + g_bledy, g_bledy);
    return g_bledy ? 1 : 0;
}
