/*
 * Bursztyn OS - Faza 6-S.5a-FAIL-AUD-R: NIEZALEZNA WYROCZNIA semantyki bitmapy PMM (W-2).
 *
 * Zrodlo prawdy: PRODUKCYJNY jadro/mm/pmm.cpp (ta sama kompilacja co w test-r1a-pamiec-host, BURSZTYN_PMM_HOST_TEST),
 * w osobnej jednostce translacji testy/wyrocznia_pmm_6s5a_dostep.cpp z akcesorami TYLKO DO ODCZYTU surowych bajtow map
 * z anonimowej przestrzeni nazw (mapa_bitowa, mapa_dostepnosci) - bez kopiowania ani reimplementacji logiki PMM.
 * Srodowisko (kontrakt rozruchu, symulowana pamiec informacji) - z testy/test_r1a_pamiec_host.cpp (dolaczony; jego
 * main() przemianowany, nieuzywany).
 *
 * Wyrocznia NIE interpretuje bitow. Dla kazdej migawki zapisuje:
 *   mapa_bitowa.bin, mapa_dostepnosci.bin  - surowe bajty map produkcyjnych (pelne 4 GiB = 131072 B),
 *   wolne.u32 / dostepne.u32               - numery ramek, dla ktorych PRODUKCYJNE predykaty CzyRamkaWolna(pa) /
 *                                            ramka_dostepna(n) zwracaja prawde (lista, nie bitmapa: niezalezna od
 *                                            uporzadkowania bitow),
 *   licznik                                 - pmm_pobierz_wolne_ramki() (produkcja),
 * oraz zdarzenia (przydzial pojedynczy / ciagly, zwolnienie, ramki zarezerwowane). Test Pythona porownuje interpretacje
 * narzedzia z ta wyrocznia; wspolne bledne zalozenie fikstury i narzedzia nie moze tu przejsc.
 *
 * Uzycie: wyrocznia-pmm-6s5a KATALOG_WYJSCIA (nowy, nieistniejacy katalog)
 */
#define main r1a_main_nieuzywany
#include "testy/test_r1a_pamiec_host.cpp"
#undef main

extern "C" const uint8_t* wyrocznia_mapa_bitowa();
extern "C" const uint8_t* wyrocznia_mapa_dostepnosci();
extern "C" uint64_t wyrocznia_rozmiar_mapy();
extern "C" uint64_t wyrocznia_max_ramek();
extern "C" bool wyrocznia_ramka_dostepna(uint64_t n);

#include <sys/stat.h>

namespace {

std::string g_kat;
std::string g_zdarzenia;

void zapisz(const std::string& nazwa, const void* dane, size_t n) {
    FILE* f = std::fopen((g_kat + "/" + nazwa).c_str(), "wbx");
    if (!f || std::fwrite(dane, 1, n, f) != n || std::fclose(f) != 0) {
        std::fprintf(stderr, "zapis %s nieudany\n", nazwa.c_str());
        std::exit(3);
    }
}

void migawka(const char* nazwa) {
    const uint64_t rozmiar = wyrocznia_rozmiar_mapy(), max_ramek = wyrocznia_max_ramek();
    if (rozmiar != 0x20000 || max_ramek != rozmiar * 8) {   // 4 GiB / 4 KiB / 8
        std::fprintf(stderr, "domena PMM: rozmiar %llu, ramek %llu\n", (unsigned long long)rozmiar, (unsigned long long)max_ramek);
        std::exit(5);
    }
    std::vector<uint32_t> wolne, dostepne;
    for (uint64_t n = 0; n < max_ramek; ++n) {
        if (CzyRamkaWolna(n * 0x1000)) wolne.push_back(static_cast<uint32_t>(n));     // produkcyjne API
        if (wyrocznia_ramka_dostepna(n)) dostepne.push_back(static_cast<uint32_t>(n));   // produkcyjny predykat
    }
    const std::string p = nazwa;
    zapisz(p + ".mapa_bitowa.bin", wyrocznia_mapa_bitowa(), rozmiar);
    zapisz(p + ".mapa_dostepnosci.bin", wyrocznia_mapa_dostepnosci(), rozmiar);
    zapisz(p + ".wolne.u32", wolne.data(), wolne.size() * 4);
    zapisz(p + ".dostepne.u32", dostepne.data(), dostepne.size() * 4);
    char b[160];
    std::snprintf(b, sizeof b, "{\"migawka\": \"%s\", \"licznik\": %llu, \"wolne\": %zu, \"dostepne\": %zu}", nazwa,
                  static_cast<unsigned long long>(pmm_pobierz_wolne_ramki()), wolne.size(), dostepne.size());
    if (!g_zdarzenia.empty()) g_zdarzenia += ",\n ";
    g_zdarzenia += b;
}

void zdarzenie(const char* rodzaj, uint64_t pa, uint64_t strony, int wynik) {
    char b[200];
    std::snprintf(b, sizeof b, "{\"zdarzenie\": \"%s\", \"pa\": %llu, \"strony\": %llu, \"wynik\": %d}", rodzaj,
                  static_cast<unsigned long long>(pa), static_cast<unsigned long long>(strony), wynik);
    if (!g_zdarzenia.empty()) g_zdarzenia += ",\n ";
    g_zdarzenia += b;
}

void zeruj_wyrocznia(uint64_t, uint64_t) {}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2 || mkdir(argv[1], 0755) != 0) {
        std::fprintf(stderr, "uzycie: %s NOWY_KATALOG\n", argv[0]);
        return 2;
    }
    g_kat = argv[1];
    const uint64_t pa0 = 0x3000000;
    przygotuj_srodowisko_pmm(SYMBOLE_PRODUKCYJNE);
    // RAM ponizej 640 KiB, RAM 1 MiB..1 GiB, ACPI reclaimable (typ 3) 64 KiB, RAM do 2 GiB.
    const std::vector<WpisMapyPamieciMB2> mapa = {{0x0, 0x9F000, 1, 0}, {0x100000, 0x3FF00000, 1, 0},
                                                  {0x40000000, 0x10000, 3, 0}, {0x40010000, 0x3FFF0000, 1, 0}};
    KP::KontraktV1 k = kontrakt_z_mapa(pa0, mapa, KP::ZRODLO_BRB_NATYWNE_PRZYSZLE);   // jak artefakty BRB
    if (!InicjalizujPMMZKontraktem(&k, sizeof k) || PmmStatusRozruchu().kod != 0) {
        std::fprintf(stderr, "PMM: inicjalizacja nieudana: %s\n", PmmStatusRozruchu().opis);
        return 4;
    }
    PmmUstawDirectMapAktywny();                 // publikacja HHDM: zwolnienia sanityzowane (zerowanie atrapa)
    PmmHost::zeruj = zeruj_wyrocznia;
    zdarzenie("zarezerwowana-obraz", pa0, 1, 0);
    zdarzenie("niedostepna-acpi", 0x40000000, 1, 0);
    zdarzenie("informacje-rozruchu", 0x20000000, 1, 0);
    migawka("m0-po-inicjalizacji");

    const uint64_t a = reinterpret_cast<uint64_t>(ZaalokujRamke());
    zdarzenie("przydzial-pojedynczy", a, 1, a != 0);
    migawka("m1-po-przydziale");
    const uint64_t c = reinterpret_cast<uint64_t>(ZaalokujCiagleRamki(3));   // jak dma_allocate (wielostronicowy)
    zdarzenie("przydzial-ciagly", c, 3, c != 0);
    migawka("m2-po-przydziale-ciaglym");
    const int wa = static_cast<int>(PmmZwolnijRamke(a));
    zdarzenie("zwolnienie-pojedyncze", a, 1, wa);
    migawka("m3-po-zwolnieniu");
    const int wc = static_cast<int>(PmmZwolnijCiagleRamki(c, 3));
    zdarzenie("zwolnienie-ciagle", c, 3, wc);
    migawka("m4-po-zwolnieniu-ciaglym");

    const std::string j = "{\"format\": \"bursztyn-wyrocznia-pmm-6s5a\", \"wersja\": 1, \"zwolniona\": " +
                          std::to_string(static_cast<int>(WynikZwolnieniaRamki::ZWOLNIONA)) +
                          ", \"zapisy\": [\n " + g_zdarzenia + "\n]}\n";
    zapisz("wyrocznia.json", j.data(), j.size());
    przywroc_srodowisko_pmm();
    std::printf("WYROCZNIA PMM: OK (%s)\n", g_kat.c_str());
    return 0;
}
