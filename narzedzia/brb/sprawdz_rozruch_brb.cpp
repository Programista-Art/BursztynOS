// Host: czy BPR doczyta z tego ISO wszystko, co potrzebne do uruchomienia jadra? Bez QEMU, produkcyjnym kodem BPR:
// parser BRB.CFG, czytnik ISO 9660, polityka modulow i kontrola ELF. Obraz jest otwierany tylko do odczytu.
//   sprawdz_rozruch_brb <obraz.iso> <BRB.CFG wyjety z efi.img> <limit odczytu BRB.CFG w bajtach>
// Nie obejmuje firmware, przydzialu pamieci ani samego jadra.
#include "rozruch/brb/wspolne/elf64.h"
#include "rozruch/brb/wspolne/iso9660.h"
#include "rozruch/brb/wspolne/konfiguracja.h"
#include "rozruch/brb/wspolne/moduly_rozruchu.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
using namespace brb;

static BladIso czytaj(void* k, uint64_t lba, uint32_t sektory, uint8_t* b) {
    auto& f = *static_cast<std::ifstream*>(k);
    f.clear();
    f.seekg(std::streamoff(lba * ISO_SEKTOR));
    return f.read(reinterpret_cast<char*>(b), std::streamsize(sektory) * ISO_SEKTOR) ? BladIso::Brak : BladIso::Odczyt;
}
static int blad(const char* gdzie, const char* co) { std::printf("BLAD %s: %s\n", gdzie, co); return 1; }

int main(int c, char** v) {
    if (c != 4) return blad("uzycie", "<obraz.iso> <BRB.CFG> <limit>");
    std::ifstream cf(v[2], std::ios::binary);
    const std::vector<char> cfg((std::istreambuf_iterator<char>(cf)), {});
    const uint64_t limit = std::strtoull(v[3], nullptr, 10);
    if (cfg.size() > limit) {
        std::printf("BLAD BRB.CFG: %zu B, BPR czyta najwyzej %llu B (BRB-E210) i uzylby konfiguracji wbudowanej\n", cfg.size(),
                    static_cast<unsigned long long>(limit));
        return 1;
    }
    static KonfiguracjaBrb k;
    const WynikKonfiguracji wk = parsuj_konfiguracje(reinterpret_cast<const uint8_t*>(cfg.data()), cfg.size(), &k);
    if (wk.blad != BladKonfiguracji::Brak || k.wbudowana) { std::printf("wiersz %u: ", wk.wiersz); return blad("BRB.CFG", opis_bledu_konfiguracji(wk.blad)); }
    std::ifstream iso(v[1], std::ios::binary | std::ios::ate);
    if (!iso) return blad(v[1], "nie mozna otworzyc");
    uint8_t s[ISO_SEKTOR];
    WoluminIso w{};
    BladIso bi = iso_otworz(UrzadzenieIso{&iso, czytaj, uint64_t(iso.tellg()) / ISO_SEKTOR}, s, &w);
    if (bi != BladIso::Brak) return blad(v[1], opis_bledu_iso(bi));
    std::vector<uint8_t> dane;
    auto wczytaj = [&](const char* sciezka, uint64_t maks, PlikIso* p) {
        bi = iso_znajdz(w, sciezka, s, p);
        if (bi == BladIso::Brak && (p->rozmiar == 0 || p->rozmiar > maks)) bi = BladIso::BuforZaMaly;   // pusty albo ponad limit BPR
        if (bi == BladIso::Brak) { dane.resize((size_t(p->rozmiar) + ISO_SEKTOR - 1) / ISO_SEKTOR * ISO_SEKTOR); bi = iso_czytaj(w, *p, dane.data(), dane.size()); }
        return bi == BladIso::Brak;
    };
    uint32_t uruchamiane = 0;
    for (uint32_t i = 0; i < k.liczba_wpisow; ++i) {
        if (!wpis_uruchamia_jadro(k.wpisy[i].rodzaj)) continue;
        if (!wybierz_wpis(&k, i) || !k.zrodlo_iso) return blad(k.wpisy[i].nazwa, "wpis nie wskazuje plikow ISO");
        PlikIso p{};
        if (!wczytaj(k.jadro, ELF_MAKS_ROZMIAR_PLIKU, &p)) return blad(k.jadro, opis_bledu_iso(bi));
        static PlanLadowania plan;
        const WynikElf we = zbuduj_plan_ladowania(dane.data(), p.rozmiar, POLITYKA_JADRA_BURSZTYN, &plan);
        if (we.blad != BladElf::Brak) return blad(k.jadro, opis_bledu_elf(we.blad));
        BladModulu bm = waliduj_opisy(k.opisy, k.liczba_modulow);
        if (bm != BladModulu::Brak) return blad(k.tytul, opis_bledu_modulu(bm));
        const uint32_t jadro = p.rozmiar;
        uint64_t suma = 0;
        for (uint32_t m = 0; m < k.liczba_modulow; ++m) {
            const ModulKonfiguracji& o = k.moduly[m];
            if (!wczytaj(o.sciezka, MODUL_MAKS_ROZMIAR, &p)) {
                if (!o.wymagany && bi == BladIso::NieZnaleziono) continue;
                return blad(o.sciezka, opis_bledu_iso(bi));
            }
            bm = waliduj_zaladowany(0x40000000, p.rozmiar, suma, 0, 0);   // adres umowny: liczy sie rozmiar i suma
            if (bm == BladModulu::Brak) bm = waliduj_tresc(o.etykieta, dane.data(), p.rozmiar);
            if (bm != BladModulu::Brak) return blad(o.sciezka, opis_bledu_modulu(bm));
            suma += p.rozmiar;
        }
        std::printf("OK wpis \"%s\": jadro %u B, moduly %u z %u, razem %llu B\n", k.tytul, jadro, k.liczba_modulow, MODULY_MAKS,
                    static_cast<unsigned long long>(suma));
        ++uruchamiane;
    }
    if (!uruchamiane) return blad("BRB.CFG", "zaden wpis nie uruchamia jadra");
    std::printf("OK BRB.CFG: %zu z %llu B, wpisy uruchamiajace jadro: %u\n", cfg.size(), static_cast<unsigned long long>(limit), uruchamiane);
    return 0;
}
