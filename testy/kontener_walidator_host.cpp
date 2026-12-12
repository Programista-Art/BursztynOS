// Narzedzie hosta: walidacja katalogu bundli kontenera TEJ SAMEJ glowy, ktorej uzyje jadro
// (jadro/kontener/kontener_manifest.h). Towarzyszy narzedzia/kontener_pak.py, zeby pakiet nie mogl
// dac archiwum, ktore parser jadrowy odrzuci. Wypisuje jedna linie raportu i zwraca 0/2.
//
//   kontener-walidator <katalog-bundli>            # raport
//   kontener-walidator --print <katalog-bundli>    # raport + pola po parse'owaniu
#include "../jadro/kontener/kontener_manifest.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace KontenerManifest;

static bool czytaj_plik(const std::filesystem::path& p, std::string* out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

static bool plik_istnieje(const std::filesystem::path& katalog, const std::string& sciezka) {
    std::filesystem::path p = katalog;
    size_t start = 0;
    for (size_t i = 0; i <= sciezka.size(); ++i) {
        if (i != sciezka.size() && sciezka[i] != '/') continue;
        p /= sciezka.substr(start, i - start);
        start = i + 1;
    }
    std::error_code ec;
    return std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec);
}

int main(int argc, char** argv) {
    bool print = false;
    int i = 1;
    if (i < argc && std::strcmp(argv[i], "--print") == 0) { print = true; ++i; }
    if (i + 1 != argc) {
        std::printf("uzycie: kontener-walidator [--print] <katalog-bundli>\n");
        return 2;
    }
    const std::filesystem::path katalog = argv[i];
    std::error_code ec;
    if (!std::filesystem::is_directory(katalog, ec)) {
        std::printf("BLAD: nie ma katalogu %s\n", argv[i]);
        return 2;
    }

    std::string cfg;
    if (!czytaj_plik(katalog / "kontener.cfg", &cfg)) {
        std::printf("BLAD: brak kontener.cfg\n");
        return 2;
    }
    Dane d{};
    size_t linia = 0;
    const Blad b = parsuj(cfg.c_str(), cfg.size(), &d, &linia);
    if (b != Blad::OK) {
        std::printf("BLAD: kontener.cfg: %s (linia %zu)\n", opis(b), linia);
        return 2;
    }
    std::string opis_aplikacji;
    if (!czytaj_plik(katalog / "opis.aplikacji", &opis_aplikacji) || opis_aplikacji.empty()) {
        std::printf("BLAD: brak opis.aplikacji (to on wnosi polityke startu)\n");
        return 2;
    }
    // Realny limit loadera: jadro czyta opis.aplikacji do bufora 2048 B i odczytuje sizeof-1 = 2047
    // (jadro/fs/loader.cpp:2005), a reszte wiersza po prostu traci. 4096 z dokumentacji F1 bylo za luzne.
    constexpr size_t OPIS_MAKS = 2047;
    if (opis_aplikacji.size() > OPIS_MAKS) {
        std::printf("BLAD: opis.aplikacji %zu B > %zu B (bufor loadera)\n", opis_aplikacji.size(), OPIS_MAKS);
        return 2;
    }
    if (opis_aplikacji.find("plik_startowy") == std::string::npos) {
        std::printf("BLAD: opis.aplikacji bez plik_startowy\n");
        return 2;
    }

    // Pliki archiwum: nazwa wpisu BZP3 (separator '~') i rozszerzenie z tej samej glowy co jadro.
    std::vector<std::string> wpisy;
    for (const auto& e : std::filesystem::recursive_directory_iterator(katalog)) {
        if (!e.is_regular_file()) continue;
        std::string rel = std::filesystem::relative(e.path(), katalog, ec).generic_u8string();
        std::string nazwa;
        for (char c : rel) nazwa += (c == '/') ? '~' : c;
        if (!nazwa_wpisu_poprawna(nazwa.c_str(), nazwa.size())) {
            std::printf("BLAD: nazwa wpisu poza dozwolona: %s\n", nazwa.c_str());
            return 2;
        }
        if (!rozszerzenie_dozwolone(nazwa.c_str(), nazwa.size())) {
            std::printf("BLAD: rozszerzenie niedozwolone: %s\n", nazwa.c_str());
            return 2;
        }
        if (std::filesystem::file_size(e.path(), ec) == 0) {
            std::printf("BLAD: plik pusty (kontener BZP3 nie niesie zerowych wpism): %s\n", rel.c_str());
            return 2;
        }
        wpisy.push_back(rel);
    }
    if (wpisy.empty() || wpisy.size() > 256) {
        std::printf("BLAD: %zu plikow (dozwolone 1..256)\n", wpisy.size());
        return 2;
    }

    if (!plik_istnieje(katalog, d.uruchom)) {
        std::printf("BLAD: uruchom = \"%s\" nie istnieje w bundli\n", d.uruchom);
        return 2;
    }
    if (d.host[0] && !plik_istnieje(katalog, d.host)) {
        std::printf("BLAD: host = \"%s\" nie istnieje w bundli\n", d.host);
        return 2;
    }
    if (!miesci_sie_w_limitcie_startu(d.id, d.uruchom)) {
        std::printf("BLAD: /kontenery/%s.uak/%s = %zu znakow > 63\n", d.id, d.uruchom,
                    dlugosc_startu(d.id, d.uruchom));
        return 2;
    }

    const char* tier = d.tier == Tier::Natywny ? "N" : (d.tier == Tier::Strumien ? "S" : "V");
    std::printf("OK: id=%s tier=%s start=/kontenery/%s.uak/%s warstwy=0x%x mapowan=%u limity=%uKiB/%uk/%ums/%ums\n",
                d.id, tier, d.id, d.uruchom, d.warstwy, d.liczba_mapowan, d.pamiec_kib, d.klatki, d.obrot_ms,
                d.zaleganie_ms);
    if (print) {
        std::printf("  skala_logiczna = %ux%u (%llu B/klatke)\n", d.szer_logiczna, d.wys_logiczna,
                    (unsigned long long)rozmiar_klatki(d.szer_logiczna, d.wys_logiczna));
        for (uint32_t k = 0; k < d.liczba_mapowan; ++k)
            std::printf("  mapowanie %u: %s -> %s\n", k, d.mapowania[k].zrodlo,
                        d.mapowania[k].cel == Cel::Prywatny ? "uzytkownik" : "readonly");
        for (uint32_t k = 0; k < d.liczba_zaleznosci; ++k)
            std::printf("  zaleznosc %u: %s>=%s\n", k, d.zaleznosci[k].nazwa, d.zaleznosci[k].wersja);
    }
    return 0;
}
