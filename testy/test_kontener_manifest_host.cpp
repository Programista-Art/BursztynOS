// Testy hosta: parser kontener.cfg (jadro/kontener/kontener_manifest.h).
// Walidacja jest fail-closed: kazdy blad = wyzerowany wynik, wiec testy sprawdzaja i kod bledu, i to, ze
// struktura pozostala wyzerowana. dodatkowo: granice nazewnictwa (sciezka startowa <= 63, nazwa wpisu
// BZP3 <= 63 bez '/'), walidacja warstw i kontrakt ostrosci (skala_logiczna).
#include "../jadro/kontener/kontener_manifest.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace KontenerManifest;

static int g_ok = 0, g_fail = 0;
#define CHECK(c)                                                        \
    do {                                                                \
        if (c) {                                                        \
            ++g_ok;                                                     \
        } else {                                                        \
            ++g_fail;                                                   \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);   \
        }                                                               \
    } while (0)

static Blad parsuj_tekst(const std::string& s, Dane* d, size_t* linia = nullptr) {
    return parsuj(s.c_str(), s.size(), d, linia);
}

static bool odmowa(const std::string& s, Blad oczekiwany) {
    Dane d{};
    d.id[0] = 'X';   // sprawdzamy, ze parser nadpisuje cala strukture rowniez przy odmowie
    size_t linia = 0;
    const Blad b = parsuj_tekst(s, &d, &linia);
    if (b != oczekiwany) {
        std::printf("  dostalem %s, oczekiwalem %s (linia %zu)\n", opis(b), opis(oczekiwany), linia);
        return false;
    }
    if (oczekiwany == Blad::OK) return true;
    return d.id[0] == '\0' && d.wersja_pliku == 0;
}

static const char* N_TIER =
    "kontener = 1\n"
    "id = \"mikro-edytor\"\n"
    "tier = \"N\"\n"
    "uruchom = \"jd/edytor.bur\"\n"
    "warstwy = [ \"app\", \"mikro\", \"zasoby\" ]\n"
    "mapowania = [ \"/dane=uzytkownik\", \"/zasoby=readonly\", \"/profil=readonly\" ]\n"
    "limity = \"pamiec=32MiB,klatki=2,obrot=8s,zaleganie=15s\"\n"
    "zaleznosci = [ \"bursztyn-gui>=2\", \"czcionka-bsf>=2.2\" ]\n";

static const char* S_TIER =
    "kontener = 1\n"
    "id = \"alpine-terminal\"\n"
    "tier = \"S\"\n"
    "host = \"host/serwer.bur\"\n"
    "uruchom = \"gosc/terminal.bur\"\n"
    "skala_logiczna = 1024x640\n"
    "warstwy = [ \"app\", \"zasoby\" ]\n"
    "mapowania = [ \"/dane=uzytkownik\", \"/zasoby=readonly\" ]\n";

// --- pozytywy ---------------------------------------------------------------

static void test_tier_n() {
    Dane d{};
    size_t linia = 0;
    CHECK(parsuj_tekst(N_TIER, &d, &linia) == Blad::OK);
    CHECK(d.wersja_pliku == WERSJA_PLIKU);
    CHECK(d.tier == Tier::Natywny);
    CHECK(std::strcmp(d.id, "mikro-edytor") == 0);
    CHECK(std::strcmp(d.uruchom, "jd/edytor.bur") == 0);
    CHECK(d.host[0] == '\0');
    CHECK(d.warstwy == (WARSTWA_APP | WARSTWA_MIKRO | WARSTWA_ZASOBY));
    CHECK(d.liczba_mapowan == 3);
    CHECK(std::strcmp(d.mapowania[0].zrodlo, "/dane") == 0 && d.mapowania[0].cel == Cel::Prywatny);
    CHECK(std::strcmp(d.mapowania[2].zrodlo, "/profil") == 0 && d.mapowania[2].cel == Cel::TylkoOdczyt);
    CHECK(d.pamiec_kib == 32u * 1024u);
    CHECK(d.klatki == 2);
    CHECK(d.obrot_ms == 8000);
    CHECK(d.zaleganie_ms == 15000);
    CHECK(d.liczba_zaleznosci == 2);
    CHECK(std::strcmp(d.zaleznosci[1].nazwa, "czcionka-bsf") == 0);
    CHECK(std::strcmp(d.zaleznosci[1].wersja, "2.2") == 0);
    CHECK(d.szer_logiczna == 0);   // tier N nie wymaga kontraktu: okno ustala aplikacja
}

static void test_tier_s_i_domyjsly() {
    Dane d{};
    CHECK(parsuj_tekst(S_TIER, &d) == Blad::OK);
    CHECK(d.tier == Tier::Strumien);
    CHECK(std::strcmp(d.host, "host/serwer.bur") == 0);
    CHECK(d.szer_logiczna == 1024 && d.wys_logiczna == 640);
    CHECK(d.pamiec_kib == D_PAMIEC_KIB && d.klatki == D_KLATKI);   // limity nie podane -> domyslne
    CHECK(d.obrot_ms == D_OBROT_MS && d.zaleganie_ms == D_ZALEGANIE_MS);
    CHECK(d.liczba_zaleznosci == 0);
}

static void test_komentarze_i_crlf() {
    std::string t = "; komentarz\n# kolejny\n";
    t += "kontener = 1   # polowe wiersza z # w tekscie: \"# nie komentarz\"\r\n";
    t += "id\t=\t\"edytor\"\r\n";
    t += "\r\n";
    t += "tier = \"N\"\r\nuruchom = \"a.bur\"\r\nwarstwy = [ \"app\" ]\r\n";
    t += "mapowania = []   # pusta lista = blad, ponizej\r\n";
    Dane d{};
    size_t linia = 0;
    CHECK(parsuj_tekst(t, &d, &linia) == Blad::Mapowanie);
    CHECK(linia == 9);
    t = t.substr(0, t.find("mapowania")) + "mapowania = [ \"/dane=uzytkownik\" ]\r\n";
    CHECK(parsuj_tekst(t, &d) == Blad::OK);
    CHECK(std::strcmp(d.id, "edytor") == 0);
    CHECK(d.warstwy == WARSTWA_APP);
}

// --- szesc znanych bledow specyfikacji + reszta -----------------------------

static void test_blady_skladni() {
    const std::string baz = "kontener = 1\nid = \"x\"\ntier = \"N\"\nuruchom = \"a.bur\"\n";
    const std::string ok = std::string(baz) + "warstwy = [ \"app\" ]\nmapowania = [ \"/dane=uzytkownik\" ]\n";
    Dane sanity{};
    CHECK(parsuj_tekst(ok, &sanity) == Blad::OK);   // sanity: ponizej tylko roznice

    // 1. nieznany klucz (literowka, ktora w opis.aplikacji przeszlaby po cichu)
    CHECK(odmowa(ok + "kontenery = 1\n", Blad::NieznanyKlucz));
    // 2. duplikat klucza
    CHECK(odmowa(ok + "id = \"y\"\n", Blad::DuplikatKlucza));
    // 3. wiersz bez separatora
    CHECK(odmowa(ok + "tier\n", Blad::Skladnia));
    // 4. niedomkniety cudzyslow
    CHECK(odmowa(ok + "host = \"a.bur\n", Blad::Skladnia));
    // 5. tekst po domknieciu cudzyslowu
    CHECK(odmowa(ok + "host = \"a.bur\" extra\n", Blad::Skladnia));
    // 6. niedomknieta lista
    CHECK(odmowa("kontener = 1\nid = \"x\"\ntier = \"N\"\nuruchom = \"a.bur\"\nwarstwy = [ \"app\"\n",
                 Blad::Skladnia));
    // pusty plik / null / za duzy
    Dane d{};
    CHECK(parsuj(nullptr, 10, &d, nullptr) == Blad::Pusty);
    CHECK(parsuj("", 0, &d, nullptr) == Blad::Pusty);
    CHECK(parsuj_tekst("", &d) == Blad::Pusty);
    const std::string duzy(MAKS_TEKST + 1, 'a');
    CHECK(parsuj_tekst(duzy, &d) == Blad::ZaDuzy);
    // brak kluczy wymaganych
    CHECK(odmowa("kontener = 1\ntier = \"N\"\n", Blad::Id));
    CHECK(odmowa("kontener = 1\nid = \"x\"\n", Blad::Polityka));
    CHECK(odmowa("kontener = 1\nid = \"x\"\ntier = \"N\"\n", Blad::Sciezka));
    CHECK(odmowa("kontener = 2\nid = \"x\"\ntier = \"N\"\nuruchom = \"a.bur\"\n", Blad::Polityka));
}

static void test_blady_nazewnictwa() {
    // Bez "id" i bez "uruchom": kazdy test podaje je sam (duplikat klucza jest bledem, nie nadpisaniem).
    const std::string baz = "kontener = 1\ntier = \"N\"\nwarstwy = [ \"app\" ]\nmapowania = [ \"/dane=uzytkownik\" ]\n";
    // id: sam krok, pusty, spacja, za dlugi
    CHECK(odmowa(baz + "id = \"..\"\n", Blad::Id));
    CHECK(odmowa(baz + "id = \"\"\n", Blad::Id));
    CHECK(odmowa(baz + "id = \"edytor aplikacji\"\n", Blad::Id));
    CHECK(odmowa(baz + "id = \"" + std::string(MAKS_ID, 'a') + "\"\n", Blad::Id));
    CHECK(odmowa(baz + "id = \"" + std::string(MAKS_ID - 1, 'a') + "\"\nuruchom = \"a.bur\"\n", Blad::OK));
    // sciezka wewnetrzna: granica loadera to 63 znaki LACZNIE z przedrostkiem /kontenery/<id>.uak/
    const std::string w_63 = std::string(59, 'a') + ".bur";
    CHECK(w_63.size() == 63);
    CHECK(!miesci_sie_w_limitcie_startu("x", w_63.c_str()));
    CHECK(odmowa(baz + "id = \"x\"\nuruchom = \"" + std::string(60, 'a') + ".bur\"\n", Blad::Sciezka));
    // ucieczka, sciezka absolutna, pusty segment, kropka, koncowy ukosnik
    CHECK(odmowa(baz + "id = \"x\"\nuruchom = \"../jadro/x.bur\"\n", Blad::Sciezka));
    CHECK(odmowa(baz + "id = \"x\"\nuruchom = \"/jd/x.bur\"\n", Blad::Sciezka));
    CHECK(odmowa(baz + "id = \"x\"\nuruchom = \"jd/./x.bur\"\n", Blad::Sciezka));
    CHECK(odmowa(baz + "id = \"x\"\nuruchom = \"jd//x.bur\"\n", Blad::Sciezka));
    CHECK(odmowa(baz + "id = \"x\"\nuruchom = \"jd/x.bur/\"\n", Blad::Sciezka));
    CHECK(odmowa(baz + "id = \"x\"\nuruchom = \"\"\n", Blad::Sciezka));
    // tier (osobna baza: tam gdzie testujemy tier, "tier" nie moze juz istniec)
    const std::string bt = "kontener = 1\nwarstwy = [ \"app\" ]\nmapowania = [ \"/dane=uzytkownik\" ]\n";
    CHECK(odmowa(bt + "id = \"x\"\nuruchom = \"a.bur\"\ntier = \"X\"\n", Blad::Tier));
    CHECK(odmowa(bt + "id = \"x\"\nuruchom = \"a.bur\"\ntier = \"Natywny\"\n", Blad::Tier));
    // warstwy
    const std::string bw = "kontener = 1\nmapowania = [ \"/dane=uzytkownik\" ]\n";
    CHECK(odmowa(bw + "id = \"x\"\ntier = \"N\"\nuruchom = \"a.bur\"\nwarstwy = [ \"app\", \"siatka\" ]\n", Blad::Warstwa));
    CHECK(odmowa(bw + "id = \"x\"\ntier = \"N\"\nuruchom = \"a.bur\"\nwarstwy = [ \"mikro\" ]\n", Blad::Warstwa));
    CHECK(odmowa(bw + "id = \"x\"\ntier = \"N\"\nuruchom = \"a.bur\"\nwarstwy = [ ]\n", Blad::Warstwa));
}

static void test_blady_widoku_i_umow() {
    const std::string baz = "kontener = 1\nid = \"x\"\ntier = \"N\"\nuruchom = \"a.bur\"\nwarstwy = [ \"app\" ]\n";
    // mapowania: zrodlo musi byc sciezka logiczna, cel znany, zrodlo unikalne
    CHECK(odmowa(baz + "mapowania = [ \"dane=uzytkownik\" ]\n", Blad::Mapowanie));
    CHECK(odmowa(baz + "mapowania = [ \"/=uzytkownik\" ]\n", Blad::Mapowanie));
    CHECK(odmowa(baz + "mapowania = [ \"/..=uzytkownik\" ]\n", Blad::Mapowanie));
    CHECK(odmowa(baz + "mapowania = [ \"/dane=/uzytkownicy/root\" ]\n", Blad::Mapowanie));
    CHECK(odmowa(baz + "mapowania = [ \"/dane=uzytkownik\", \"/dane=readonly\" ]\n", Blad::Mapowanie));
    CHECK(odmowa(baz + "mapowania = [ \"/dane=uzytkownik\", \"\" ]\n", Blad::Mapowanie));
    std::string nieza_malo = baz + "mapowania = [ ";
    for (uint32_t i = 0; i <= MAKS_MAPOWAN; ++i)
        nieza_malo += (i ? ", " : "") + std::string("\"/d") + std::to_string(i) + "=readonly\"";
    nieza_malo += " ]\n";
    CHECK(odmowa(nieza_malo, Blad::Mapowanie));
    std::string dokladnie = baz + "mapowania = [ ";
    for (uint32_t i = 0; i < MAKS_MAPOWAN; ++i)
        dokladnie += (i ? ", " : "") + std::string("\"/d") + std::to_string(i) + "=readonly\"";
    dokladnie += " ]\n";
    CHECK(odmowa(dokladnie, Blad::OK));   // dokladnie limit przechodzi

    // kontrakt ostrosci
    const std::string n = baz + "mapowania = [ \"/dane=uzytkownik\" ]\n";
    CHECK(odmowa(n + "skala_logiczna = 1024\n", Blad::Skala));
    CHECK(odmowa(n + "skala_logiczna = 63x640\n", Blad::Skala));
    CHECK(odmowa(n + "skala_logiczna = 9999x640\n", Blad::Skala));
    CHECK(odmowa(n + "skala_logiczna = \"1024x640\"\n", Blad::Skala));   // kontrakt jest liczbami, nie tekst
    CHECK(odmowa(n + "skala_logiczna = 1024x640 extra\n", Blad::Skladnia));
    CHECK(odmowa(n + "skala_logiczna = 1024X640\n", Blad::OK));   // duze X dozwolone
    // limity
    CHECK(odmowa(n + "limity = \"pamiec=32MB\"\n", Blad::Limity));
    CHECK(odmowa(n + "limity = \"pamiec=256MiB\"\n", Blad::Limity));
    CHECK(odmowa(n + "limity = \"klatki=9\"\n", Blad::Limity));
    CHECK(odmowa(n + "limity = \"pamiec=32MiB,klatki=2,obrot=8s\"\n", Blad::Limity));
    CHECK(odmowa(n + "limity = \"pamiec=32MiB,klatki=2,obrot=20s,zaleganie=15s\"\n", Blad::Limity));
    CHECK(odmowa(n + "limity = \"pamiec=32MiB,klatki=2,obrot=8s,zaleganie=15s,bajt=1\"\n", Blad::Limity));
    CHECK(odmowa(n + "limity = pamiec=32MiB,klatki=2,obrot=8s,zaleganie=15s\n", Blad::Skladnia));
    CHECK(odmowa(n + "limity = \"pamiec=32MiB,klatki=2,obrot=500ms,zaleganie=15s\"\n", Blad::OK));
    // zaleznosci
    CHECK(odmowa(n + "zaleznosci = [ \"gui 2\" ]\n", Blad::Zaleznosc));
    CHECK(odmowa(n + "zaleznosci = [ \"gui>2\" ]\n", Blad::Zaleznosc));
    CHECK(odmowa(n + "zaleznosci = [ \"gui>=\"\n", Blad::Zaleznosc));
    CHECK(odmowa(n + "zaleznosci = [ \"../gui>=2\" ]\n", Blad::Zaleznosc));
    CHECK(odmowa(n + "zaleznosci = [ \"gui>=2x\" ]\n", Blad::Zaleznosc));
    CHECK(odmowa(n + "zaleznosci = [ \"gui>=2\" ]\n", Blad::OK));
}

static void test_polityka_tierow() {
    const std::string n = "kontener = 1\nid = \"x\"\nwarstwy = [ \"app\" ]\nmapowania = [ \"/dane=uzytkownik\" ]\n";
    CHECK(odmowa(n + "tier = \"N\"\nuruchom = \"a.bur\"\nhost = \"h.bur\"\n", Blad::Polityka));
    CHECK(odmowa(n + "tier = \"S\"\nuruchom = \"a.bur\"\n", Blad::Polityka));
    CHECK(odmowa(n + "tier = \"S\"\nuruchom = \"a.bur\"\nhost = \"h.bur\"\n", Blad::Skala));
    CHECK(odmowa(n + "tier = \"V\"\nuruchom = \"a.bur\"\n", Blad::Polityka));
    // host = "" to nie host (tier N nadal poprawny)
    Dane d{};
    CHECK(parsuj_tekst(n + "tier = \"N\"\nuruchom = \"a.bur\"\nhost = \"\"\n", &d) == Blad::OK);
    CHECK(d.host[0] == '\0');
    // tier V jest syntaktycznie przyjety (bundla moze istniec), ale polityka startu go odmowi pozniej
    CHECK(parsuj_tekst(n + "tier = \"V\"\nuruchom = \"a.bur\"\nhost = \"h.bur\"\nskala_logiczna = 640x480\n", &d) == Blad::OK);
    CHECK(d.tier == Tier::Wirtualny);
}

// --- granice pomocnicze -----------------------------------------------------

static void test_nazwy_wpisow_bzp3() {
    auto ok = [](const std::string& s) { return nazwa_wpisu_poprawna(s.c_str(), s.size()); };
    CHECK(ok("kontener.cfg"));
    CHECK(ok("jd~edytor.bur"));
    CHECK(ok("mikro~naklad~a.bur"));
    CHECK(!ok("jd/edytor.bur"));      // GaleriaPak::nazwa_poprawna odrzuca '/'
    CHECK(!ok("jd\\edytor.bur"));
    CHECK(!ok("../x"));
    CHECK(!ok("a~..~b"));             // ucieczka po rozwinieciu separatora
    CHECK(!ok("~a"));                 // pusty segment
    CHECK(!ok("a~"));
    CHECK(!ok(std::string(64, 'a')));
    CHECK(ok(std::string(63, 'a')));
    CHECK(!ok("a~b c"));              // spacja nie jest znakiem segmentu
    CHECK(!ok(""));
}

static void test_rozszerzenia_i_sciezki() {
    auto ext = [](const char* s) { return rozszerzenie_dozwolone(s, std::strlen(s)); };
    CHECK(ext("jd/edytor.bur"));
    CHECK(ext("opis.aplikacji"));
    CHECK(ext("X.PNG"));              // bez rozroznienia wielkosci liter
    CHECK(!ext("libc.so"));           // kontener nie daje hoscie zadnych bibliotek
    CHECK(!ext("edytor.elf"));        // obcy format nie wejdzie do bundli
    CHECK(!ext("README"));
    CHECK(!ext(".bur"));
    CHECK(!ext("x.bur~"));

    CHECK(sciezka_logiczna("/dane", 5));
    CHECK(sciezka_logiczna("/uzytkownik/profil", 18));
    CHECK(!sciezka_logiczna("/", 1));
    CHECK(!sciezka_logiczna("dane", 4));
    CHECK(!sciezka_logiczna("/dane/", 6));
    CHECK(!sciezka_logiczna("/..", 3));
    CHECK(!sciezka_logiczna("/a\\b", 4));
    const std::string dluga = "/" + std::string(63, 'a');
    CHECK(!sciezka_logiczna(dluga.c_str(), dluga.size()));

    CHECK(sciezka_wewnetrzna("jd/edytor.bur", 13));
    CHECK(!sciezka_wewnetrzna("../x", 4));
    CHECK(sciezka_wewnetrzna("a/.ukryty", 9));   // ".ukryty" jest poprawnym segmentem
    CHECK(!sciezka_wewnetrzna(std::string(64, 'a').c_str(), 64));

    CHECK(rozmiar_klatki(1024, 640) == 1024ull * 640ull * 4ull);
    CHECK(rozmiar_klatki(63, 640) == 0);
    CHECK(rozmiar_klatki(4097, 64) == 0);
    CHECK(rozmiar_klatki(4096, 4096) == 4096ull * 4096ull * 4ull);
}

int main() {
    test_tier_n();
    test_tier_s_i_domyjsly();
    test_komentarze_i_crlf();
    test_blady_skladni();
    test_blady_nazewnictwa();
    test_blady_widoku_i_umow();
    test_polityka_tierow();
    test_nazwy_wpisow_bzp3();
    test_rozszerzenia_i_sciezki();
    std::printf("kontener_manifest: %d PASS, %d FAIL\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
