/*
 * Bursztyn OS - Faza M1 (kontenery): test hosta dla ZaalokujRamkeUzytkownika.
 *
 * Testowany kod PRODUKCYJNY: jadro/mm/pmm.cpp z -DBURSZTYN_PMM_HOST_TEST.
 * Inicjalizacja idzie ta sama sciezka co na sprzecie: kontrakt pamieci ->
 * InicjalizujPMMZKontraktem (adapter Multiboot2 jest tylko jego budowniczym,
 * wiec reczny MBI nie jest tu niezbedny).
 *
 * Kontrakt do sprawdzenia:
 *   1. strony Ring 3 pochodza znad puli DMA (>= 1 GiB), o ile jest tam RAM,
 *   2. alokator DMA (ZaalokujRamke) nie wchodzi w zakres uzytkownika,
 *   3. kazda ramka Ring 3 jest zerowana PRZED pokazaniem jej wywolujacemu,
 *      a zerowanie dzieje sie pod BlokadaPMM (okno "wolna a niezerowa" = 0),
 *   4. po wyczerpaniu gornego zakresu alokator schodzi do zakresu niskiego,
 *      dzieki czemu minimalne konfiguracje QEMU odpala proces.
 */
#include "jadro/mm/adresy.h"
#include "jadro/mm/obraz_jadra.h"
#include "jadro/mm/kontrakt_pamieci.h"
#include "jadro/mm/pamiec.h"
#include "jadro/mm/pmm_diagnostics.h"

#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>

// Publiczne API PMM spoza pamiec.h (jak w testy/test_r1a_pamiec_host.cpp).
bool CzyRamkaWolna(uint64_t adres_fizyczny);

using namespace Adresy;
namespace OJ = ObrazJadra;
namespace KP = KontraktPamieci;

namespace {

constexpr uint64_t PULA_DMA_POWYZEJ = 0x40000000ULL;  // 1 GiB = MAX_RAMEK_ALOKOWALNYCH
constexpr uint64_t PULA_DMA_PONIZEJ = 0x00100000ULL;  // 1 MiB = GRANICA_NISKIEJ_PAMIECI

// Uklad obrazu z Fazy R1A (produkcyjne konce segmentow PT_LOAD).
constexpr uint64_t K_START = 0x100000, K_TEXT = 0x101000, K_RODATA = 0x22B000,
                   K_DATA = 0x2AA000, K_END = 0xD6F000;
constexpr uint64_t K_ROZMIAR = 0xC6F000;
constexpr KP::SymboleObrazu SYMBOLE = {K_START, 0x100050, K_TEXT, 0x22AD70,
                                       K_RODATA, 0x2A9030, K_DATA, 0xD6ED10,
                                       K_END};

void segmenty(OJ::Segment* s) {
    s[0] = {0x100000, 0x1000, 0x50, OJ::ODCZYT, 0};
    s[1] = {0x101000, 0x12A000, 0x129D70, OJ::ODCZYT | OJ::WYKONANIE, 0};
    s[2] = {0x22B000, 0x7F000, 0x7E030, OJ::ODCZYT, 0};
    s[3] = {0x2AA000, 0xAC5000, 0xAC4D10, OJ::ODCZYT | OJ::ZAPIS, 0};
}

/* Symulowana pamiec fizyczna: poza zarejestrowanymi zakresami nic nie jest czytalne. */
struct Region {
    uint64_t pa;
    std::vector<uint8_t> dane;
};
std::vector<Region> pamiec;

const uint8_t* dostep_sym(uint64_t pa, uint64_t n) {
    for (const Region& r : pamiec) {
        if (n && pa >= r.pa && pa - r.pa <= r.dane.size() &&
            n <= r.dane.size() - (pa - r.pa)) {
            return r.dane.data() + (pa - r.pa);
        }
    }
    return nullptr;
}

/* Zeroowania przez "HHDM" hosta: licznik + ostatni zakres + czy pod blokada. */
struct Zerowania {
    uint64_t liczba = 0;
    uint64_t ost_pa = 0;
    uint64_t ost_bajty = 0;
    bool ost_pod_blokada = false;
};
Zerowania zerowania;

void zeruj_host(uint64_t pa, uint64_t bajty) {
    ++zerowania.liczba;
    zerowania.ost_pa = pa;
    zerowania.ost_bajty = bajty;
    zerowania.ost_pod_blokada = pmm_diagnostic_lock_state() != 0;
}

/*
 * Pelny tag 6 mapy pamieci MB2 (naglowek tagu + entry_size + version + wpisy
 * 24-bajtowe). Kontrakt wskazuje mapa_adres/mapa_rozmiar na CALY tag, tak jak
 * czyni adapter Multiboot2 na sprzecie.
 */
std::vector<uint8_t> tag_mapy(const std::vector<WpisMapyPamieciMB2>& wpisy) {
    const uint32_t typ = 6, rozmiar = 8 + 8 + 24 * static_cast<uint32_t>(wpisy.size());
    const uint32_t wpis = 24, wersja = 0;
    std::vector<uint8_t> d(16 + 24 * wpisy.size(), 0);
    std::memcpy(&d[0], &typ, 4);
    std::memcpy(&d[4], &rozmiar, 4);
    std::memcpy(&d[8], &wpis, 4);
    std::memcpy(&d[12], &wersja, 4);
    if (!wpisy.empty()) {
        std::memcpy(&d[16], wpisy.data(), 24 * wpisy.size());
    }
    return d;
}

/*
 * Kontrakt z mapa: RAM 0..1 GiB, ACPI reclaim 1..1 GiB+64 KiB, RAM dalej do 2 GiB.
 * Taka mapa daje niepodwazalnie dwa zakresy alokacji: pule DMA (<1 GiB) i RAM
 * Ring 3 (>1 GiB), w tym dziure ACPI, ktorej alokator nie ma prawa dotknac.
 */
KP::KontraktV1 kontrakt_z_mapa(const std::vector<WpisMapyPamieciMB2>& mapa) {
    const std::vector<uint8_t> t = tag_mapy(mapa);
    std::vector<uint8_t> info(0x1000, 0);
    std::memcpy(&info[8], t.data(), t.size());
    pamiec = {{0x20000000, info}};

    KP::KontraktV1 k{};
    k.sygnatura = KP::SYGNATURA;
    k.wersja = KP::WERSJA;
    k.rozmiar = sizeof(KP::KontraktV1);
    k.zrodlo = KP::ZRODLO_MB2_ZGODNOSC;
    k.flagi = KP::FLAGA_TOZSAMOSC_4GIB_PRZED_VMM;
    k.model_podkladu = KP::PODKLAD_CIAGLY;
    k.jadro_baza_wirtualna = K_START;
    k.jadro_baza_fizyczna = K_START;
    k.jadro_rozmiar = K_ROZMIAR;
    k.liczba_segmentow = 4;
    segmenty(k.segmenty);
    k.informacje_adres = 0x20000000;
    k.informacje_rozmiar = 0x1000;
    k.mapa_adres = 0x20000008;
    k.mapa_rozmiar = t.size();
    k.mapa_format = KP::MAPA_MB2_TAG6;
    k.mapa_rozmiar_wpisu = 24;
    k.cr3_rozruchu = 0;
    k.liczba_zakresow = 2;
    k.zakresy[0] = {K_START, K_ROZMIAR, KP::RODZAJ_OBRAZ_JADRA, KP::ZYCIE_TRWALE, 0,
                    0};
    k.zakresy[1] = {0x20000000, 0x1000, KP::RODZAJ_INFORMACJE_ROZRUCHU,
                    KP::ZYCIE_TRWALE, KP::ZAKRES_DOSTEP_TOZSAMOSCIOWY, 0};
    return k;
}

void* pokaz(const char* nazwa, void* p) {
    std::printf("  %-10s = %p\n", nazwa, p);
    return p;
}

}  // namespace

int main() {
    PmmHost::symbole = SYMBOLE;
    PmmHost::dostep = dostep_sym;
    PmmHost::tlumacz = nullptr;  // model PA == VA
    PmmHost::cr3 = 0;
    PmmHost::zeruj = zeruj_host;

    const std::vector<WpisMapyPamieciMB2> mapa = {
        {0x0, 0x9F000, 1, 0},
        {0x100000, 0x3FF00000, 1, 0},
        {0x40000000, 0x10000, 3, 0},
        {0x40010000, 0x3FFF0000, 1, 0},
        {0x100000000ULL, 0x40000000, 1, 0}};
    const KP::KontraktV1 k = kontrakt_z_mapa(mapa);
    if (!InicjalizujPMMZKontraktem(&k, sizeof k)) {
        std::printf("[PMM-USER-HOST] init FAIL: %s\n", PmmStatusRozruchu().opis);
        return 1;
    }
    assert(PmmStatusRozruchu().kod == 0);

    // 1. Dwie strony Ring 3: wolne, rozne, znad puli DMA, kazda zerowana pod blokada.
    const uint64_t zerowania_przed = zerowania.liczba;
    void* user_a = pokaz("user_a", ZaalokujRamkeUzytkownika());
    assert(user_a);
    assert(zerowania.liczba == zerowania_przed + 1);
    assert(zerowania.ost_pod_blokada);
    assert(zerowania.ost_bajty == ROZMIAR_STRONY);
    assert(zerowania.ost_pa == reinterpret_cast<uintptr_t>(user_a));
    assert(!CzyRamkaWolna(reinterpret_cast<uintptr_t>(user_a)));

    void* user_b = pokaz("user_b", ZaalokujRamkeUzytkownika());
    assert(user_b && user_b != user_a);
    assert(reinterpret_cast<uintptr_t>(user_a) >= PULA_DMA_POWYZEJ);
    assert(reinterpret_cast<uintptr_t>(user_b) >= PULA_DMA_POWYZEJ);
    // Dziura ACPI (1 GiB..1 GiB+64 KiB) nie moze zostac wydana Ring 3.
    assert(reinterpret_cast<uintptr_t>(user_a) >=
               PULA_DMA_POWYZEJ + 0x10000 ||
           reinterpret_cast<uintptr_t>(user_b) >= PULA_DMA_POWYZEJ + 0x10000);

    // 2. Pula DMA pozostaje pod 1 GiB i nie nachodzi na strony procesu.
    void* dma = pokaz("dma", ZaalokujRamke());
    assert(dma && reinterpret_cast<uintptr_t>(dma) < PULA_DMA_POWYZEJ);
    assert(dma != user_a && dma != user_b);

    // 3. Gorny zakres jest wyczerpywalny: po nim alokator schodzi pod 1 GiB.
    void* niska = nullptr;
    for (uint64_t i = 0; i < 400000 && !niska; ++i) {
        void* p = ZaalokujRamkeUzytkownika();
        if (!p) break;
        const uint64_t a = reinterpret_cast<uintptr_t>(p);
        assert(a >= PULA_DMA_PONIZEJ && a < PULA_DMA_POWYZEJ * 4);
        if (a < PULA_DMA_POWYZEJ) niska = p;
    }
    pokaz("po wyczerpaniu", niska);
    assert(niska);

    std::printf("[PMM-USER-HOST] PASS (zerowania: %llu)\n",
                static_cast<unsigned long long>(zerowania.liczba - zerowania_przed));
    pamiec.clear();
    PmmHost::dostep = nullptr;
    PmmHost::zeruj = nullptr;
    return 0;
}
