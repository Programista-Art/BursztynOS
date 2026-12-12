// Testy hosta: ochrona sciezek systemowych + prywatne ustawienia aplikacji = decyzja zapisu zwyklego procesu (PZB 4).
#include "../jadro/bws/ochrona_sciezek.h"
#include "../jadro/bws/ustawienia_aplikacji.h"
#include "../jadro/kontener/kontener_manifest.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>
static int ok = 0, bad = 0;
#define CHECK(c) do { if (c) ++ok; else { ++bad; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
// Dokladnie ta kompozycja co proces_moze_modyfikowac_sciezke() dla procesu PZB >= UZYTKOWNIK.
static bool zapis(const char* proces, const char* sciezka, bool zapisz, bool ustawienia) {
    if (!zapisz && !ustawienia) return false;
    if (!OchronaSciezek::sciezka_kanoniczna(sciezka) || OchronaSciezek::sciezka_chroniona(sciezka)) return false;
    return UstawieniaAplikacji::ocen(proces, sciezka, zapisz, ustawienia) != UstawieniaAplikacji::Decyzja::Odmow;
}
// Sciezka docelowa po tlumaczeniu widoku kontenera: "/kontenery/<id>.uak/" + nazwa wpisu z archiwum.
static const char* do_kontenera(const char* nazwa) {
    static char buf[128];
    std::snprintf(buf, sizeof buf, "/kontenery/mikro-edytor.uak/%s", nazwa);
    return buf;
}
int main() {
    const char* SNAKE = "/gry/snake.cebula/snake.bur";
    const char* NOTATNIK = "/programy/notatnik.cebula/notatnik.bur";
    // Wszystkie warianty drzew systemowych sa niedostepne dla procesu z ogolnym zapisem
    for (const char* p : {"/system/konfig/x", "/system", "/jadro/a", "/programy/notatnik.cebula/notatnik.bur", "/programy/x.cebula/opis.aplikacji",
                          "/gry/snake.cebula/opis.aplikacji", "/gry/snake.cebula/snake.bur", "/menedzer_okien.bur", "/shell.bur",
                          "/aktualizacje/stan_rozruchu.k0", "/aktualizacje/przygotowanie", "/aktualizacje/wykazaktualizacji.wykaz", "/aktualizacje"})
        CHECK(!zapis(NOTATNIK, p, true, false));
    // Aliasy i sztuczki ze sciezka
    for (const char* p : {"/programy/../programy/x", "/tmp/../system/x", "//system/x", "/system//x", "/system/./x", "/uzytkownicy/../jadro/x",
                          "/uzytkownicy/domyslny/Ustawienia/../../../system/konfig", "system/x", ""})
        CHECK(!zapis(NOTATNIK, p, true, false));
    // "System2" i podobne nie sa chronionymi drzewami (prefiks segmentowy), a /aktualizacje2 tez nie
    CHECK(zapis(NOTATNIK, "/system2/plik.txt", true, false) && zapis(NOTATNIK, "/aktualizacje2/x", true, false));
    CHECK(zapis(NOTATNIK, "/uzytkownicy/Pulpit/notatka.txt", true, false) && zapis(NOTATNIK, "/dane/zdjecia/moje.jpg", true, false));
    // Prywatne ustawienia: Snake tylko we wlasnym katalogu, takze po utracie ogolnego zapisu
    CHECK(zapis(SNAKE, "/uzytkownicy/domyslny/Ustawienia/snake/stan", false, true));
    CHECK(!zapis(SNAKE, "/uzytkownicy/domyslny/Ustawienia/ustawienia/czcionka-rozmiar", false, true));
    CHECK(!zapis(NOTATNIK, "/uzytkownicy/domyslny/Ustawienia/snake/stan", true, false));          // Notatnik z ogolnym zapisem nie ruszy ustawien Snake
    CHECK(!zapis(SNAKE, "/uzytkownicy/domyslny/Ustawienia/notatnik/x", true, false));
    CHECK(zapis(NOTATNIK, "/uzytkownicy/domyslny/Ustawienia/notatnik/x", true, false));
    for (const char* p : {"/uzytkownicy/Pulpit/x.txt", "/dane/zdjecia/x.jpg", "/ustawienia/pulpit.cfg", "/tapety/x", "/uzytkownicy/domyslny/Ustawienia"})
        CHECK(!zapis(SNAKE, p, false, true));                                                      // samo prawo ustawien nie daje zapisu poza wlasnym katalogiem
    CHECK(!zapis(SNAKE, "/uzytkownicy/domyslny/Ustawienia/snake/stan", false, false));
    // --- kontenery UAK (P0.3): ten sam zestaw nazw co w tescie archiwum, tu na warstwie decyzji sciezki ---
    // Cel: udowodnic, KTORA warstwa broni. Kanonikacja widzi ".." tylko jako samodzielny segment sciezki,
    // a nazwa wpisu bundli chowa go za separatorem '~' - wiec bron nie moze miescic sie w tlumaczeniu.
    static const char* const ucieczki[] = {
        "zasoby~..~ikona.png", "..~ikona.png", "zasoby~..~..~ikona.png", "a~..~b~c.png"
    };
    for (const char* u : ucieczki) {
        CHECK(OchronaSciezek::sciezka_kanoniczna(do_kontenera(u)));              // warstwa sciezek: jedna poprawna nazwa pliku
        CHECK(!KontenerManifest::nazwa_wpisu_poprawna(u, std::strlen(u)));       // warstwa .uak: segment '..' odrzucony
    }
    // Ucieczka zapisana jako prawy segment sciezki odpada zawsze, takze w drzewie kontenerow.
    for (const char* p : {"/kontenery/mikro-edytor.uak/jd/../jd/edytor.bur", "/kontenery/mikro-edytor.uak/../inny/x",
                          "/kontenery/../system/konfig/x", "//kontenery/x.uak/kontener.cfg",
                          "/kontenery/./x.uak/kontener.cfg", "/kontenery/mikro-edytor.d/../../jadro/x"})
        CHECK(!zapis(NOTATNIK, p, true, false));
    // Ksztalt przyszlego zezwolenia (P1.1): prywatny /dane materializuje sie w /kontenery/<id>.d/ - bez '..'.
    CHECK(OchronaSciezek::sciezka_kanoniczna("/kontenery/mikro-edytor.d/x.txt"));
    CHECK(!OchronaSciezek::segment_prefiksu("/kontenery2/x", "/kontenery"));      // prefiks segmentowy, nie tekstowy
    // Stan dzisiejszy mierzony, nie zalozony: /kontenery NIE jest na liscie chronionej (ochrona_sciezek.h:45-49).
    if (OchronaSciezek::sciezka_chroniona("/kontenery/mikro-edytor.uak/kontener.cfg"))
        std::printf("KONTENERY CHRONIONE: zapis do bundli odrzucany (P1.3 ZAMKNIETE)\n");
    else
        std::printf("R12/P1.3 OTWARTE: /kontenery poza lista chroniona - bundle zapisywalne dla procesu PZB 4\n");
    std::printf("%s test_ochrona_sciezek_host: %d checks, %d failed\n", bad ? "FAIL" : "PASS", ok + bad, bad);
    return bad ? 1 : 0;
}
