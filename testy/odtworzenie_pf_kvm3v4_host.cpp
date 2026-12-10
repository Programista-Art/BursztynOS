/*
 * Bursztyn OS - Faza 6-S.5a-KVM3-V4: odtworzenie (host) kroku InicjalizujVMM -> przygotuj_mapowania_jadra ->
 * ObrazJadra::zbuduj_dolne_4gib dla RZECZYWISTYCH artefaktow (symbole linkera z nm, baza fizyczna z logu BRB).
 *
 * Wolany jest KOD PRODUKCYJNY bez zmian (jadro/mm/obraz_jadra.h, jadro/mm/kontrakt_pamieci.h): te same funkcje,
 * ktorych uzywa vmm.cpp. Pula PT okna obrazu = 8 (jak MAKS_PT_OKNA_OBRAZU w vmm.cpp - wartosc podawana argumentem
 * i porownywana przez wywolujacego ze zrodlem). Program nie dotyka zadnego stanu jadra; tylko liczy plan tablic.
 *
 * Uzycie: odtworzenie_pf_kvm3v4_host POOL PA0 kernel_start boot_end text_start text_end rodata_start rodata_end
 *                                     data_start kernel_dynamic_end kernel_end      (liczby szesnastkowe)
 * Wyjscie (jedna linia JSON): uklad (blad ukladu), wynik zbuduj_dolne_4gib przy puli POOL, liczba PT potrzebnych
 * (przebieg z pula 64), lista regionow 2 MiB wymagajacych PT 4 KiB.
 */
#include "jadro/mm/obraz_jadra.h"
#include "jadro/mm/kontrakt_pamieci.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace OJ = ObrazJadra;
namespace KP = KontraktPamieci;

static uint64_t h(const char* s) { return std::strtoull(s, nullptr, 16); }

int main(int argc, char** argv) {
    if (argc != 12) {
        std::fprintf(stderr, "uzycie: POOL PA0 + 9 symboli (hex)\n");
        return 2;
    }
    const size_t pula = static_cast<size_t>(std::strtoull(argv[1], nullptr, 10));
    const uint64_t pa0 = h(argv[2]);
    const KP::SymboleObrazu sym = {h(argv[3]), h(argv[4]), h(argv[5]), h(argv[6]), h(argv[7]),
                                   h(argv[8]), h(argv[9]), h(argv[10]), h(argv[11])};
    const KP::OczekiwanyObraz o = KP::oczekiwany_z_symboli(sym);
    OJ::Uklad u{};
    const OJ::BladUkladu b = OJ::zbuduj_uklad(o.va_poczatek, o.rozmiar, pa0, o.segmenty, o.liczba_segmentow, &u);
    if (b != OJ::BladUkladu::OK) {
        std::printf("{\"uklad\": \"%s\"}\n", OJ::opis_bledu_ukladu(b));
        return 3;
    }
    static uint64_t pd[4][512], pt0[512], duza[64][512];
    std::vector<uint64_t> mala(pula * 512 + 512);
    auto pa_tabeli = [](const uint64_t* t) { return (reinterpret_cast<uint64_t>(t) + 0xFFFULL) & ~0xFFFULL; };
    // pa_tabeli: dowolny niezerowy, wyrownany adres (plan nie zalezy od wartosci; vmm.cpp: pa_tabeli_statycznej)
    OJ::TabliceDolne4GiB t1{pd, pt0, reinterpret_cast<uint64_t(*)[512]>(mala.data()), pula, 0};
    const bool ok = OJ::zbuduj_dolne_4gib(u, t1, pa_tabeli, 0);
    OJ::TabliceDolne4GiB t2{pd, pt0, duza, 64, 0};
    const bool ok64 = OJ::zbuduj_dolne_4gib(u, t2, pa_tabeli, 0);
    std::printf("{\"uklad\": \"OK\", \"va\": [\"0x%llx\", \"0x%llx\"], \"pa\": [\"0x%llx\", \"0x%llx\"], \"pula\": %zu, "
                "\"zbuduj_dolne_4gib\": %s, \"potrzebne_pt\": %zu, \"ok_przy_64\": %s, \"regiony_pt\": [",
                (unsigned long long)u.va_poczatek, (unsigned long long)u.va_koniec, (unsigned long long)u.pa_poczatek,
                (unsigned long long)u.pa_koniec, pula, ok ? "true" : "false", t2.uzyte_pt, ok64 ? "true" : "false");
    bool pierwszy = true;
    for (uint64_t r = 0x200000; r < 0x100000000ULL; r += 0x200000) {
        if (OJ::zaplanuj_region_2m(u, r).rodzaj == OJ::RodzajRegionu::TABLICA_4K) {
            std::printf("%s\"0x%llx\"", pierwszy ? "" : ", ", (unsigned long long)r);
            pierwszy = false;
        }
    }
    std::printf("]}\n");
    return ok ? 0 : 1;
}
