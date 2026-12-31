// Faza 5: testy hosta parsera BRB.CFG (rozruch/brb/wspolne/konfiguracja.cpp) - ASan + UBSan.
// Uzycie: test-brb-konfiguracja [plik_BRB.CFG_z_generatora ...]  (pliki: musza sie sparsowac bez bledu)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "rozruch/brb/uefi/plik_jadra.h"
#include "rozruch/brb/wspolne/informacje_mb2.h"
#include "rozruch/brb/wspolne/konfiguracja.h"

using namespace brb;

static int g_spr = 0, g_bledy = 0;
#define SPRAWDZ(w)                                                                     \
    do {                                                                               \
        ++g_spr;                                                                       \
        if (!(w)) {                                                                    \
            ++g_bledy;                                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #w);                 \
        }                                                                              \
    } while (0)

static KonfiguracjaBrb g_k;

static WynikKonfiguracji parsuj(const std::string& s) {
    return parsuj_konfiguracje(reinterpret_cast<const uint8_t*>(s.data()), s.size(), &g_k);
}

static bool rowna_wbudowanej(const KonfiguracjaBrb& k) {
    static KonfiguracjaBrb w;
    static bool gotowa = false;
    if (!gotowa) { konfiguracja_wbudowana(&w); gotowa = true; }   // wzorzec raz (fuzzing: koszt memset ~290 KB)
    if (!k.wbudowana || std::strcmp(k.jadro, w.jadro) || std::strcmp(k.linia, w.linia) ||
        k.liczba_modulow != w.liczba_modulow)
        return false;
    for (uint32_t i = 0; i < k.liczba_modulow; ++i)
        if (std::strcmp(k.moduly[i].sciezka, w.moduly[i].sciezka) ||
            std::strcmp(k.moduly[i].etykieta, w.moduly[i].etykieta) || k.moduly[i].wymagany != w.moduly[i].wymagany)
            return false;
    return true;
}

static const char* BAZA =
    "wersja = 1\n"
    "jadro = \\boot\\system_operacyjny.bin\n"
    "linia = bursztyn.refresh=60 bursztyn.video=1280x720\n"
    "modul = \\boot\\tapety.pak tapety.pak wymagany\n";

static void oczekuj_blad(const std::string& s, BladKonfiguracji b, uint32_t wiersz, int linia) {
    const WynikKonfiguracji w = parsuj(s);
    ++g_spr;
    if (w.blad != b || w.wiersz != wiersz || !rowna_wbudowanej(g_k)) {
        ++g_bledy;
        std::printf("FAIL %s:%d: oczekiwano %s (wiersz %u), jest %s (wiersz %u)\n", __FILE__, linia,
                    opis_bledu_konfiguracji(b), wiersz, opis_bledu_konfiguracji(w.blad), w.wiersz);
    }
}
#define BLAD_CFG(s, b, w) oczekuj_blad((s), BladKonfiguracji::b, (w), __LINE__)

static void test_wbudowana() {
    std::printf("[test] konfiguracja wbudowana = dotychczasowe zachowanie BRB\n");
    KonfiguracjaBrb k;
    konfiguracja_wbudowana(&k);
    SPRAWDZ(k.wbudowana && k.wersja == 1);
    SPRAWDZ(std::strcmp(k.jadro, SCIEZKA_JADRA_ASCII) == 0);
    SPRAWDZ(std::u16string(k.jadro16) == std::u16string(reinterpret_cast<const char16_t*>(SCIEZKA_JADRA)));
    SPRAWDZ(std::strcmp(k.linia, LINIA_POLECEN_DOMYSLNA) == 0 && k.liczba_parametrow == 2);
    SPRAWDZ(k.liczba_modulow == LICZBA_MODULOW_DOMYSLNYCH);
    for (uint32_t i = 0; i < LICZBA_MODULOW_DOMYSLNYCH; ++i) {
        SPRAWDZ(std::strcmp(k.opisy[i].sciezka_ascii, MODULY_DOMYSLNE[i].sciezka_ascii) == 0);
        SPRAWDZ(std::u16string(k.opisy[i].sciezka) == std::u16string(MODULY_DOMYSLNE[i].sciezka));
        SPRAWDZ(std::strcmp(k.opisy[i].etykieta, MODULY_DOMYSLNE[i].etykieta) == 0);
        SPRAWDZ(k.opisy[i].wymagany == MODULY_DOMYSLNE[i].wymagany);
    }
    SPRAWDZ(waliduj_opisy(k.opisy, k.liczba_modulow) == BladModulu::Brak);
}

static void test_poprawne() {
    std::printf("[test] konfiguracje poprawne\n");
    SPRAWDZ(parsuj(BAZA).blad == BladKonfiguracji::Brak);
    SPRAWDZ(!g_k.wbudowana && std::strcmp(g_k.jadro, "\\boot\\system_operacyjny.bin") == 0);
    SPRAWDZ(std::strcmp(g_k.linia, "bursztyn.refresh=60 bursztyn.video=1280x720") == 0 && g_k.liczba_parametrow == 2);
    SPRAWDZ(g_k.liczba_modulow == 1 && g_k.opisy[0].wymagany && std::strcmp(g_k.opisy[0].etykieta, "tapety.pak") == 0);
    SPRAWDZ(std::u16string(g_k.opisy[0].sciezka) == u"\\boot\\tapety.pak");
    SPRAWDZ(std::strcmp(g_k.tytul, "Bursztyn OS") == 0);   // tytul domyslny
    // CRLF, komentarze, puste wiersze, spacje wokol '=', brak LF na koncu, tytul, modul opcjonalny.
    const std::string s =
        "# komentarz\r\n\r\n   \r\nwersja=1\r\n  tytul = Bursztyn OS (BRB eksperymentalny)  \r\n"
        "jadro    =    \\boot\\jadro.bin\r\nmodul = \\boot\\tapety.pak tapety.pak wymagany\r\n"
        "modul = \\boot\\a\\b-c_d.e zdjecia.pak opcjonalny\r\n# koniec";
    SPRAWDZ(parsuj(s).blad == BladKonfiguracji::Brak);
    SPRAWDZ(std::strcmp(g_k.tytul, "Bursztyn OS (BRB eksperymentalny)") == 0);
    SPRAWDZ(std::strcmp(g_k.jadro, "\\boot\\jadro.bin") == 0 && g_k.linia[0] == 0 && g_k.liczba_parametrow == 0);
    SPRAWDZ(g_k.liczba_modulow == 2 && g_k.opisy[0].wymagany && !g_k.opisy[1].wymagany);
    // Faza 6 (zaostrzenie): bez tapety.pak (wymagany zasob Live) - odrzucenie, nie cicha zgoda.
    SPRAWDZ(parsuj("wersja = 1\njadro = \\boot\\k\n").blad == BladKonfiguracji::ModulPolityka && rowna_wbudowanej(g_k));
    // Granice: 8 modulow, linia 255 B, sciezka 96 B, wiersz 255 B, plik 4096 B.
    std::string m8 = "wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\t tapety.pak wymagany\n";
    for (int i = 0; i < 7; ++i) m8 += "modul = \\boot\\m" + std::to_string(i) + " e" + std::to_string(i) + " wymagany\n";
    SPRAWDZ(parsuj(m8).blad == BladKonfiguracji::Brak && g_k.liczba_modulow == 8);
    std::string sc = "\\boot\\" + std::string(96 - 6, 'a');
    SPRAWDZ(sc.size() == 96 &&
            parsuj("wersja = 1\njadro = " + sc + "\nmodul = \\boot\\t tapety.pak wymagany\n").blad == BladKonfiguracji::Brak);
    std::string kom = "#" + std::string(254, 'k') + "\n";
    SPRAWDZ(parsuj(kom + BAZA).blad == BladKonfiguracji::Brak);
    std::string duzy = BAZA;
    while (duzy.size() + 2 <= 4096) duzy += "#\n";
    duzy.resize(4096, '\n');
    SPRAWDZ(duzy.size() == 4096 && parsuj(duzy).blad == BladKonfiguracji::Brak);
}

static void test_bledy() {
    std::printf("[test] konfiguracje bledne -> konfiguracja wbudowana (bez stanu czesciowego)\n");
    BLAD_CFG("", Pusta, 0);
    std::string za_duzy = BAZA;
    while (za_duzy.size() <= 4096) za_duzy += "#\n";
    BLAD_CFG(za_duzy, ZaDuza, 0);
    BLAD_CFG(std::string(BAZA) + std::string(1, '\0'), ZnakNiedozwolony, 0);
    BLAD_CFG(std::string(BAZA) + "\t\n", ZnakNiedozwolony, 0);
    BLAD_CFG("\xEF\xBB\xBF" + std::string(BAZA), ZnakNiedozwolony, 0);   // BOM UTF-8
    BLAD_CFG(std::string(BAZA) + "tytul = Zażółć\n", ZnakNiedozwolony, 0);
    BLAD_CFG("wersja = 1\rjadro = \\boot\\k\n", ZnakNiedozwolony, 0);      // samotny CR
    BLAD_CFG("#" + std::string(255, 'k') + "\n" + BAZA, ZaDlugiWiersz, 1);
    BLAD_CFG("wersja = 1\njadro\n", BrakRownosci, 2);
    BLAD_CFG("wersja = 1\n = x\n", KluczNiepoprawny, 2);
    BLAD_CFG("wersja = 1\nJadro = \\boot\\k\n", KluczNiepoprawny, 2);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nhaslo = x\n", NieznanyKlucz, 3);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\njadro = \\boot\\k\n", PowtorzonyKlucz, 3);
    BLAD_CFG("wersja = 1\nwersja = 1\njadro = \\boot\\k\n", PowtorzonyKlucz, 2);
    BLAD_CFG("wersja = 1\ntytul = a\ntytul = b\njadro = \\boot\\k\n", PowtorzonyKlucz, 3);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nlinia = bursztyn.refresh=60\nlinia = bursztyn.refresh=60\n", PowtorzonyKlucz, 4);
    BLAD_CFG("wersja = 1\njadro =   \n", PustaWartosc, 2);
    BLAD_CFG("jadro = \\boot\\k\nwersja = 1\n", WersjaNiePierwsza, 1);
    BLAD_CFG("# tylko komentarz\n", WersjaNiePierwsza, 0);
    BLAD_CFG("wersja = 2\njadro = \\boot\\k\n", ZlaWersja, 1);
    BLAD_CFG("wersja = 01\njadro = \\boot\\k\n", ZlaWersja, 1);
    BLAD_CFG("wersja = 1\ntytul = " + std::string(48, 't') + "\njadro = \\boot\\k\n", TytulNiepoprawny, 2);
    BLAD_CFG("wersja = 1\n", BrakJadra, 0);
    // Sciezki: wymagany prefiks \boot\, bez '.', '..', pustych skladnikow, znakow spoza zbioru, > 96 B.
    const char* zle_sciezki[] = {"/boot/k", "\\EFI\\BOOT\\BOOTX64.EFI", "\\boot\\", "\\boot\\..\\k", "\\boot\\.\\k",
                                 "\\boot\\\\k", "\\boot\\k\\", "\\boot\\k k", "\\boot\\k:1", "\\boot\\k*", "\\Boot\\k",
                                 "boot\\k", "\\boot\\k\\..", "\\boot"};
    for (const char* z : zle_sciezki) BLAD_CFG(std::string("wersja = 1\njadro = ") + z + "\n", SciezkaNiepoprawna, 2);
    BLAD_CFG("wersja = 1\njadro = \\boot\\" + std::string(91, 'a') + "\n", SciezkaNiepoprawna, 2);
    // Moduly.
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\m e\n", ModulNiepoprawny, 3);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\m e wymagany x\n", ModulNiepoprawny, 3);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\m e tak\n", ModulNiepoprawny, 3);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\m  e wymagany\n", ModulNiepoprawny, 3);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\..\\m e wymagany\n", SciezkaNiepoprawna, 3);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\m " + std::string(64, 'e') + " wymagany\n",
             EtykietaNiepoprawna, 3);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\m e\x7F wymagany\n", ZnakNiedozwolony, 0);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\a e wymagany\nmodul = \\boot\\b e opcjonalny\n",
             EtykietaPowtorzona, 4);
    std::string m9 = "wersja = 1\njadro = \\boot\\k\n";
    for (int i = 0; i < 9; ++i) m9 += "modul = \\boot\\m" + std::to_string(i) + " e" + std::to_string(i) + " opcjonalny\n";
    BLAD_CFG(m9, ZaDuzoModulow, 11);
    // Linia polecen.
    const char* zle_linie[] = {"init=/bin/sh",          "bursztyn.=1",          "bursztyn.a=",
                               "bursztyn.a",            "bursztyn.a=1  bursztyn.b=2", "bursztyn.A=1",
                               "bursztyn.a=1;reboot",   "bursztyn..a=1",        "bursztyn.a.=1",
                               "bursztyn.a=$(x)",       "bursztyn.a=1 x",       "bursztyn.a=" "123456789012345678901234567890123"};
    for (const char* z : zle_linie)
        BLAD_CFG(std::string("wersja = 1\njadro = \\boot\\k\nlinia = ") + z + "\n", ParametrNiedozwolony, 3);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nlinia = bursztyn.refresh=60 bursztyn.refresh=120\n", ParametrPowtorzony, 3);
    // Faza 6: sam prefiks bursztyn. nie wystarcza - lista dozwolonych (nazwa i wartosc dokladnie).
    const char* nieautoryzowane[] = {"bursztyn.abursztyn.installed=1", "bursztyn.install=1", "bursztyn.installed=1",
                                     "bursztyn.test=automated", "bursztyn.slot=A", "bursztyn.podpis=wymagaj",
                                     "bursztyn.video=1280x7200", "bursztyn.refresh=61", "bursztyn.display=host",
                                     "bursztyn.test.diskdestructive=1", "bursztyn.splash=0", "bursztyn.p=1"};
    for (const char* z : nieautoryzowane)
        BLAD_CFG(std::string("wersja = 1\njadro = \\boot\\k\nlinia = ") + z + "\n", ParametrNiedozwolony, 3);
    std::string dluga;
    for (int i = 0; i < 9; ++i) dluga += (i ? " " : "") + std::string("bursztyn.parametr") + char('a' + i) + "=" + std::string(10, 'w');
    SPRAWDZ(dluga.size() > 255);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nlinia = " + dluga.substr(0, 249) + "\n", ZaDlugiWiersz, 3);
    // Blad po poprawnych wpisach: zaden fragment nie przecieka do wyniku.
    BLAD_CFG("wersja = 1\njadro = \\boot\\inne.bin\nlinia = bursztyn.refresh=60\nmodul = \\boot\\m e wymagany\nzle\n",
             BrakRownosci, 5);
    // Wskaznik pusty.
    SPRAWDZ(parsuj_konfiguracje(nullptr, 10, &g_k).blad == BladKonfiguracji::Pusta && rowna_wbudowanej(g_k));
    SPRAWDZ(parsuj_konfiguracje(reinterpret_cast<const uint8_t*>(BAZA), 0, &g_k).blad == BladKonfiguracji::Pusta);
    // Faza 6: zasoby wymagane nie moga byc oslabione ani pominiete.
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\t tapety.pak opcjonalny\n", ModulPolityka, 0);
    BLAD_CFG("wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\t tapety.pak wymagany\nmodul = \\boot\\x x.y opcjonalny\n",
             ModulPolityka, 0);
    for (int b = 0; b <= int(BladKonfiguracji::ModulPolityka); ++b)
        SPRAWDZ(std::strcmp(opis_bledu_konfiguracji(BladKonfiguracji(b)), "nieznany blad konfiguracji") != 0);
}

static uint64_t g_los = 0x42524235;
static uint32_t los() {
    g_los ^= g_los << 13; g_los ^= g_los >> 7; g_los ^= g_los << 17;
    return uint32_t(g_los);
}

static void test_fuzz(uint32_t iteracje) {
    std::printf("[test] fuzzing mutacyjny (%u iteracji, ziarno deterministyczne)\n", iteracje);
    const std::string zrodla[] = {BAZA, "wersja = 1\njadro = \\boot\\k\nmodul = \\boot\\a b opcjonalny\n# x\r\n"};
    const char alfabet[] = "\\=. #\n\r\tabz09-_\x7F\x80\xFF\0";
    uint32_t poprawne = 0;
    for (uint32_t it = 0; it < iteracje; ++it) {
        std::string s = zrodla[it % 2];
        const uint32_t n = 1 + los() % 8;
        for (uint32_t m = 0; m < n; ++m) {
            const uint32_t op = los() % 4, poz = s.empty() ? 0 : los() % s.size();
            const char c = alfabet[los() % (sizeof(alfabet) - 1)];
            if (op == 0 && !s.empty()) s[poz] = c;
            else if (op == 1) s.insert(s.begin() + poz, c);
            else if (op == 2 && !s.empty()) s.erase(s.begin() + poz);
            else s.insert(poz, std::string(los() % 300, c));
        }
        // Dokladny bufor (ASan wykryje odczyt poza koncem).
        std::vector<uint8_t> b(s.begin(), s.end());
        const WynikKonfiguracji w = parsuj_konfiguracje(b.empty() ? nullptr : b.data(), b.size(), &g_k);
        if (w.blad == BladKonfiguracji::Brak) {
            ++poprawne;
            ++g_spr;
            bool ok = !g_k.wbudowana && g_k.jadro[0] == '\\' && g_k.liczba_modulow <= MODULY_MAKS &&
                      std::strlen(g_k.linia) <= CFG_MAKS_LINIA &&
                      waliduj_opisy(g_k.opisy, g_k.liczba_modulow) == BladModulu::Brak;
            if (!ok) { ++g_bledy; std::printf("FAIL fuzz: niespojny wynik poprawny (it=%u)\n", it); }
        } else if (!rowna_wbudowanej(g_k)) {
            ++g_spr; ++g_bledy;
            std::printf("FAIL fuzz: blad bez konfiguracji wbudowanej (it=%u)\n", it);
        }
    }
    std::printf("  fuzz: poprawne=%u odrzucone=%u\n", poprawne, iteracje - poprawne);
}


// ---------------------------------------------------------------------------------------------- Faza 6 (T-CFG)
static const char* PELNY =
    "# Bursztynowy Program Rozruchowy - Live\n"
    "[globalne]\n"
    "wersja_formatu = 1\n"
    "domyslny = 1\n"
    "limit_czasu = 3\n"
    "grafika = 1280x720\n"
    "\n"
    "[wpis]\n"
    "nazwa = \"Uruchom Bursztyn OS\"\n"
    "rodzaj = system\n"
    "jadro = /BOOT/SYSTEM_OPERACYJNY.BIN\n"
    "parametry = \"bursztyn.refresh=60 bursztyn.video=1280x720\"\n"
    "modul = /BOOT/TAPETY.PAK tapety.pak\n"
    "modul = /BOOT/USTAWIENIA.BUR bsf-settings\n"
    "modul = /CZCIONKI/TTF/DEJAVUSANS.TTF bsf/DejaVuSans.ttf\n"
    "modul = /BOOT/ZDJECIA.PAK zdjecia.pak opcjonalny\n"
    "\n"
    "[wpis]\n"
    "nazwa = Instalator Bursztyn OS\n"
    "rodzaj = instalator\n"
    "jadro = /BOOT/SYSTEM_OPERACYJNY.BIN\n"
    "parametry = bursztyn.install=1 bursztyn.refresh=60 bursztyn.video=1280x720\n"
    "modul = /BOOT/TAPETY.PAK tapety.pak\n"
    "modul = /BOOT/USTAWIENIA.BUR bsf-settings\n"
    "modul = /CZCIONKI/TTF/DEJAVUSANS.TTF bsf/DejaVuSans.ttf\n"
    "modul = /BOOT/INSTALLER/BPRX64.EFI installer.brb\n"
    "modul = /BOOT/INSTALLER/MANIFEST.TXT installer.manifest\n"
    "modul = /BOOT/SYSTEM_OPERACYJNY.BIN installer.kernel\n"
    "\n"
    "[wpis]\n"
    "nazwa = \"Uruchom ponownie\"\n"
    "rodzaj = uruchom_ponownie\n";

static std::string zamien(std::string s, const std::string& a, const std::string& b) {
    const size_t p = s.find(a);
    if (p == std::string::npos) { std::printf("FAIL wzorzec testu nieznaleziony: %s\n", a.c_str()); ++g_bledy; return s; }
    return s.replace(p, a.size(), b);
}

static void test_pelny() {
    std::printf("[test] pelna gramatyka: konfiguracja poprawna, wiele wpisow, wybor\n");
    WynikKonfiguracji w = parsuj(PELNY);
    SPRAWDZ(w.blad == BladKonfiguracji::Brak);
    if (w.blad != BladKonfiguracji::Brak) std::printf("  blad: %s wiersz %u\n", opis_bledu_konfiguracji(w.blad), w.wiersz);
    SPRAWDZ(g_k.format == FormatKonfiguracji::Pelny && !g_k.wbudowana && g_k.liczba_wpisow == 3 && g_k.domyslny == 0);
    SPRAWDZ(g_k.limit_czasu == 3 && g_k.grafika_szer == 1280 && g_k.grafika_wys == 720 && g_k.port_szeregowy);
    SPRAWDZ(g_k.wybrany == 0 && g_k.zrodlo_iso && g_k.rodzaj == RodzajWpisu::System);
    SPRAWDZ(std::strcmp(g_k.tytul, "Uruchom Bursztyn OS") == 0 && std::strcmp(g_k.jadro, "/BOOT/SYSTEM_OPERACYJNY.BIN") == 0);
    SPRAWDZ(g_k.liczba_modulow == 4 && g_k.liczba_parametrow == 2 && !g_k.opisy[3].wymagany && g_k.opisy[0].wymagany);
    SPRAWDZ(std::strcmp(g_k.opisy[2].etykieta, "bsf/DejaVuSans.ttf") == 0 && std::strcmp(g_k.opisy[2].sciezka_ascii, "/CZCIONKI/TTF/DEJAVUSANS.TTF") == 0);
    SPRAWDZ(wybierz_wpis(&g_k, 1) && g_k.rodzaj == RodzajWpisu::Instalator && g_k.liczba_modulow == 6 &&
            g_k.liczba_parametrow == 3 && std::strcmp(g_k.opisy[5].etykieta, "installer.kernel") == 0);
    SPRAWDZ(wybierz_wpis(&g_k, 2) && g_k.rodzaj == RodzajWpisu::UruchomPonownie && !wpis_uruchamia_jadro(g_k.rodzaj) &&
            g_k.liczba_modulow == 0);
    SPRAWDZ(!wybierz_wpis(&g_k, 3) && g_k.wybrany == 2);
    // Domyslny po nazwie, grafika auto, UTF-8 w nazwie, CRLF, wartosci cytowane.
    std::string s = zamien(PELNY, "domyslny = 1", "domyslny = \"Instalator Bursztyn OS\"");
    s = zamien(s, "grafika = 1280x720", "grafika = auto\r\ntekst_ascii = tak\r\nport_szeregowy = nie");
    s = zamien(s, "nazwa = \"Uruchom ponownie\"", "nazwa = \"Uruchom ponownie – zażółć gęślą jaźń\"");
    SPRAWDZ(parsuj(s).blad == BladKonfiguracji::Brak && g_k.domyslny == 1 && g_k.rodzaj == RodzajWpisu::Instalator &&
            g_k.grafika_szer == 0 && g_k.tekst_ascii && !g_k.port_szeregowy);
    // interfejs: brak klucza = tekst; trzy wartosci; powtorzenie i inna wartosc odrzucone.
    SPRAWDZ(parsuj(PELNY).blad == BladKonfiguracji::Brak && g_k.interfejs == InterfejsMenu::Tekst);
    const struct { const char* t; InterfejsMenu i; } wyglad[] = {{"tekst", InterfejsMenu::Tekst}, {"grafika", InterfejsMenu::Grafika}, {"auto", InterfejsMenu::Auto}};
    for (const auto& x : wyglad)
        SPRAWDZ(parsuj(zamien(PELNY, "domyslny = 1", std::string("domyslny = 1\ninterfejs = ") + x.t)).blad == BladKonfiguracji::Brak &&
                g_k.interfejs == x.i);
    for (const char* x : {"Grafika", "tak", "1", "grafikaa"})
        SPRAWDZ(parsuj(zamien(PELNY, "domyslny = 1", std::string("domyslny = 1\ninterfejs = ") + x)).blad == BladKonfiguracji::WartoscPozaZakresem);
    SPRAWDZ(parsuj(zamien(PELNY, "domyslny = 1", "domyslny = 1\ninterfejs = auto\ninterfejs = auto")).blad == BladKonfiguracji::PowtorzonyKlucz);
    // Limit 0, jeden wpis, 16 wpisow, 32 moduly.
    std::string m32 = PELNY;
    for (int i = 0; i < 28; ++i)
        m32 = zamien(m32, "modul = /BOOT/ZDJECIA.PAK zdjecia.pak opcjonalny\n",
                     "modul = /BOOT/ZDJECIA.PAK zdjecia.pak opcjonalny\nmodul = /M/X" + std::to_string(i) + ".BIN m" + std::to_string(i) + "\n");
    w = parsuj(m32);
    SPRAWDZ(w.blad == BladKonfiguracji::Brak && g_k.liczba_modulow == 32);
    std::string m33 = zamien(m32, "modul = /M/X0.BIN m0\n", "modul = /M/X0.BIN m0\nmodul = /M/Y.BIN y\n");
    w = parsuj(m33);
    SPRAWDZ(w.blad == BladKonfiguracji::ZaDuzoModulow);
    std::string w16 = PELNY;
    for (int i = 3; i < 16; ++i) w16 += "[wpis]\nnazwa = Akcja " + std::to_string(i) + "\nrodzaj = wylacz\n";
    SPRAWDZ(parsuj(w16).blad == BladKonfiguracji::Brak && g_k.liczba_wpisow == 16);
    SPRAWDZ(parsuj(w16 + "[wpis]\nnazwa = X\nrodzaj = wylacz\n").blad == BladKonfiguracji::ZaDuzoWpisow);
    // Pelny format: samotny CR i rozmiar pliku (granica CFG_MAKS_ROZMIAR_PLIKU; komentarze dopelniaja rozmiar).
    SPRAWDZ(parsuj(zamien(PELNY, "limit_czasu = 3\n", "limit_czasu = 3\r# x\n")).blad == BladKonfiguracji::ZnakNiedozwolony);
    SPRAWDZ(parsuj(zamien(PELNY, "limit_czasu = 3\n", "limit_czasu = 3\r\n")).blad == BladKonfiguracji::Brak);
    {
        std::string duzy = PELNY;
        while (duzy.size() + 64 <= CFG_MAKS_ROZMIAR_PLIKU) duzy += "# " + std::string(60, 'k') + "\n";
        while (duzy.size() < CFG_MAKS_ROZMIAR_PLIKU) duzy += "\n";
        SPRAWDZ(duzy.size() == CFG_MAKS_ROZMIAR_PLIKU && parsuj(duzy).blad == BladKonfiguracji::Brak);
        SPRAWDZ(parsuj(duzy + "\n").blad == BladKonfiguracji::ZaDuza);
        // Granice pliku: bufor ma dokladnie tyle bajtow (ASan), bez NUL i z ostatnim wierszem bez LF.
        for (size_t n : {4095u, 4096u, 4097u, 4293u, 16383u, 16384u, 16385u}) {
            std::string plik = PELNY;
            while (plik.size() + 64 < n) plik += "# " + std::string(60, 'k') + "\n";
            plik += std::string(n - plik.size(), '#');
            const std::vector<uint8_t> b(plik.begin(), plik.end());
            const bool ok = n <= CFG_MAKS_ROZMIAR_PLIKU;
            SPRAWDZ(b.size() == n && parsuj_konfiguracje(b.data(), b.size(), &g_k).blad == (ok ? BladKonfiguracji::Brak : BladKonfiguracji::ZaDuza));
            SPRAWDZ(ok ? !g_k.wbudowana : rowna_wbudowanej(g_k));
        }
    }
    // Faza 6-R (P8b): pelny rozmiar wejscia (uint64_t) sprawdzany PRZED zawezeniem do uint32_t. Rozmiar 2^32 + k
    // po obcieciu dalby k (krotki, poprawny prefiks) - musi byc odrzucony jako ZaDuza bez czytania danych (bufor ma
    // tylko k bajtow; poprawna implementacja nie siega poza nie, bo odrzuca przed parsowaniem).
    for (const std::string& prefiks : {std::string(PELNY), std::string(BAZA)}) {
        const uint8_t* d = reinterpret_cast<const uint8_t*>(prefiks.data());
        for (uint64_t gorne : {1ULL << 32, 1ULL << 33, 0xFFFFFFFF00000000ULL}) {
            const WynikKonfiguracji wy = parsuj_konfiguracje(d, gorne + prefiks.size(), &g_k);
            SPRAWDZ(wy.blad == BladKonfiguracji::ZaDuza && rowna_wbudowanej(g_k));
        }
        SPRAWDZ(parsuj_konfiguracje(d, uint64_t(CFG_MAKS_ROZMIAR_PLIKU) + 1, &g_k).blad == BladKonfiguracji::ZaDuza);
    }
    // Zgodnosc z Faza 5: wygenerowany BRB.CFG Fazy 5 nadal przyjmowany (format Faza5, sciezki SFS).
    SPRAWDZ(parsuj(BAZA).blad == BladKonfiguracji::Brak && g_k.format == FormatKonfiguracji::Faza5 && !g_k.zrodlo_iso);

    std::printf("[test] pelna gramatyka: bledy -> konfiguracja wbudowana\n");
    struct P { std::string a, b; BladKonfiguracji ocz; };
    const P bledy[] = {
        {"[globalne]\n", "[globalne]\n[globalne]\n", BladKonfiguracji::SekcjaNiepoprawna},
        {"[globalne]\n", "[global]\n", BladKonfiguracji::SekcjaNiepoprawna},
        {"wersja_formatu = 1\n", "wersja_formatu = 2\n", BladKonfiguracji::ZlaWersja},
        {"wersja_formatu = 1\ndomyslny = 1\n", "domyslny = 1\nwersja_formatu = 1\n", BladKonfiguracji::WersjaNiePierwsza},
        {"limit_czasu = 3", "limit_czasu = 31", BladKonfiguracji::WartoscPozaZakresem},
        {"limit_czasu = 3", "limit_czasu = 03", BladKonfiguracji::WartoscPozaZakresem},
        {"grafika = 1280x720", "grafika = 1280x721", BladKonfiguracji::WartoscPozaZakresem},
        {"grafika = 1280x720", "grafika = 1280x720\ngrafika = auto", BladKonfiguracji::PowtorzonyKlucz},
        {"domyslny = 1", "domyslny = 3", BladKonfiguracji::DomyslnyNiepoprawny},          // akcja, nie system
        {"domyslny = 1", "domyslny = 9", BladKonfiguracji::DomyslnyNiepoprawny},
        {"domyslny = 1", "domyslny = Brak", BladKonfiguracji::DomyslnyNiepoprawny},
        {"domyslny = 1", "haslo = x", BladKonfiguracji::NieznanyKlucz},
        {"rodzaj = system", "rodzaj = diagnostyczny", BladKonfiguracji::RodzajNieobslugiwany},   // BRB niediagnostyczny
        {"rodzaj = system", "rodzaj = awaryjny", BladKonfiguracji::RodzajNieobslugiwany},
        {"rodzaj = system", "rodzaj = powloka", BladKonfiguracji::RodzajNiepoprawny},
        {"rodzaj = system", "rodzaj = system\nslot = auto", BladKonfiguracji::RodzajNieobslugiwany},
        {"rodzaj = uruchom_ponownie", "rodzaj = uruchom_ponownie\njadro = /BOOT/X.BIN", BladKonfiguracji::PoleZakazane},
        {"nazwa = \"Uruchom Bursztyn OS\"\n", "", BladKonfiguracji::BrakWymaganegoPola},
        {"nazwa = Instalator Bursztyn OS", "nazwa = Uruchom Bursztyn OS", BladKonfiguracji::NazwaPowtorzona},
        {"nazwa = \"Uruchom Bursztyn OS\"", "nazwa = \"Uruchom\"Bursztyn\"", BladKonfiguracji::CudzyslowNiepoprawny},
        {"nazwa = \"Uruchom Bursztyn OS\"", "nazwa = \"Uruchom", BladKonfiguracji::CudzyslowNiepoprawny},
        {"nazwa = \"Uruchom Bursztyn OS\"", "nazwa = Uruchom #1", BladKonfiguracji::CudzyslowNiepoprawny},
        {"nazwa = \"Uruchom Bursztyn OS\"", "nazwa = \"\xC3\x28\"", BladKonfiguracji::Utf8Niepoprawny},
        {"nazwa = \"Uruchom Bursztyn OS\"", "nazwa = \"\xED\xA0\x80\"", BladKonfiguracji::Utf8Niepoprawny},  // surogat
        {"nazwa = \"Uruchom Bursztyn OS\"", "nazwa = \"\xC0\xAF\"", BladKonfiguracji::Utf8Niepoprawny},      // nadmiarowe
        {"nazwa = \"Uruchom Bursztyn OS\"", "nazwa = " + std::string(65, 'n'), BladKonfiguracji::NazwaNiepoprawna},
        {"jadro = /BOOT/SYSTEM_OPERACYJNY.BIN\nparametry", "jadro = /BOOT/../X.BIN\nparametry", BladKonfiguracji::SciezkaNiepoprawna},
        {"jadro = /BOOT/SYSTEM_OPERACYJNY.BIN\nparametry", "jadro = \\boot\\x\nparametry", BladKonfiguracji::SciezkaNiepoprawna},
        {"jadro = /BOOT/SYSTEM_OPERACYJNY.BIN\nparametry", "jadro = /boot/żółw\nparametry", BladKonfiguracji::ZnakNiedozwolony},
        {"rodzaj = system\njadro = /BOOT/SYSTEM_OPERACYJNY.BIN\n", "rodzaj = system\n", BladKonfiguracji::BrakJadra},
        // Parametry: lista dozwolonych wg rodzaju.
        {"parametry = \"bursztyn.refresh=60 bursztyn.video=1280x720\"", "parametry = \"bursztyn.refresh=60 bursztyn.install=1\"", BladKonfiguracji::ParametrNiedozwolony},
        {"parametry = \"bursztyn.refresh=60 bursztyn.video=1280x720\"", "parametry = bursztyn.test=automated", BladKonfiguracji::ParametrNiedozwolony},
        {"parametry = \"bursztyn.refresh=60 bursztyn.video=1280x720\"", "parametry = bursztyn.abursztyn.installed=1", BladKonfiguracji::ParametrNiedozwolony},
        {"parametry = bursztyn.install=1 bursztyn.refresh=60", "parametry = bursztyn.refresh=60", BladKonfiguracji::ParametrNiedozwolony},
        // Moduly: polityka i skladnia.
        {"modul = /BOOT/TAPETY.PAK tapety.pak\nmodul = /BOOT/USTAWIENIA.BUR bsf-settings\nmodul = /CZCIONKI/TTF/DEJAVUSANS.TTF bsf/DejaVuSans.ttf\nmodul = /BOOT/ZDJECIA",
         "modul = /BOOT/TAPETY.PAK tapety.pak opcjonalny\nmodul = /BOOT/USTAWIENIA.BUR bsf-settings\nmodul = /CZCIONKI/TTF/DEJAVUSANS.TTF bsf/DejaVuSans.ttf\nmodul = /BOOT/ZDJECIA",
         BladKonfiguracji::ModulPolityka},
        {"modul = /BOOT/USTAWIENIA.BUR bsf-settings\nmodul = /CZCIONKI/TTF/DEJAVUSANS.TTF bsf/DejaVuSans.ttf\nmodul = /BOOT/ZDJECIA",
         "modul = /CZCIONKI/TTF/DEJAVUSANS.TTF bsf/DejaVuSans.ttf\nmodul = /BOOT/ZDJECIA", BladKonfiguracji::ModulPolityka},
        {"modul = /CZCIONKI/TTF/DEJAVUSANS.TTF bsf/DejaVuSans.ttf\nmodul = /BOOT/ZDJECIA",
         "modul = /CZCIONKI/TTF/DEJAVUSANS.TTF bsf/DejaVuSans.ttf opcjonalny\nmodul = /BOOT/ZDJECIA", BladKonfiguracji::ModulPolityka},
        {"modul = /BOOT/INSTALLER/BPRX64.EFI installer.brb\n", "", BladKonfiguracji::ModulPolityka},
        {"modul = /BOOT/INSTALLER/MANIFEST.TXT installer.manifest\n", "", BladKonfiguracji::ModulPolityka},
        {"modul = /BOOT/SYSTEM_OPERACYJNY.BIN installer.kernel\n", "", BladKonfiguracji::ModulPolityka},
        {"modul = /BOOT/ZDJECIA.PAK zdjecia.pak opcjonalny", "modul = /BOOT/ZDJECIA.PAK zdjecia.pak wymagany", BladKonfiguracji::ModulNiepoprawny},
        {"modul = /BOOT/ZDJECIA.PAK zdjecia.pak opcjonalny", "modul = /BOOT/ZDJECIA.PAK tapety.pak opcjonalny", BladKonfiguracji::EtykietaPowtorzona},
        {"modul = /BOOT/ZDJECIA.PAK zdjecia.pak opcjonalny", "modul = /BOOT/ZDJECIA.PAK Zdjecia.pak", BladKonfiguracji::EtykietaNiepoprawna},
        {"modul = /BOOT/ZDJECIA.PAK zdjecia.pak opcjonalny", "modul = /BOOT/ZDJECIA.PAK", BladKonfiguracji::ModulNiepoprawny},
        {"modul = /BOOT/ZDJECIA.PAK zdjecia.pak opcjonalny", "modul = /BOOT/ZDJ-ECIA.PAK zdjecia.pak opcjonalny", BladKonfiguracji::SciezkaNiepoprawna},
        {"[globalne]\n", "\xEF\xBB\xBF[globalne]\n", BladKonfiguracji::ZnakNiedozwolony},  // BOM -> format Fazy 5 -> znak
        // Pierwszy wiersz nie jest sekcja -> wykrycie formatu Fazy 5 -> blad Fazy 5 (i tak konfiguracja wbudowana).
        {"[globalne]\nwersja_formatu = 1\n", "wersja_formatu = 1\n[globalne]\n", BladKonfiguracji::WersjaNiePierwsza},
    };
    for (const P& b : bledy) {
        const std::string t = zamien(PELNY, b.a, b.b);
        const WynikKonfiguracji r = parsuj(t);
        ++g_spr;
        if (r.blad != b.ocz || !rowna_wbudowanej(g_k)) {
            ++g_bledy;
            std::printf("FAIL pelny: '%s' -> oczekiwano '%s', jest '%s' (wiersz %u)\n", b.b.substr(0, 50).c_str(),
                        opis_bledu_konfiguracji(b.ocz), opis_bledu_konfiguracji(r.blad), r.wiersz);
        }
    }
    // Ladunek instalatora: wylacznie natywny (BPR + manifest); modul GRUB odrzucany sam, w zastepstwie i obok kompletu.
    {
        const std::string grub = "modul = /BOOT/INSTALLER/BOOTX64.EFI installer.efi\n", bpr = "modul = /BOOT/INSTALLER/BPRX64.EFI installer.brb\n",
                          man = "modul = /BOOT/INSTALLER/MANIFEST.TXT installer.manifest\n", jadro = "modul = /BOOT/SYSTEM_OPERACYJNY.BIN installer.kernel\n";
        SPRAWDZ(parsuj(PELNY).blad == BladKonfiguracji::Brak);
        for (const std::string& z : {std::string(), grub, bpr, man, grub + bpr, grub + man, grub + bpr + man})
            SPRAWDZ(parsuj(zamien(PELNY, bpr + man, z)).blad == BladKonfiguracji::ModulPolityka);
        SPRAWDZ(parsuj(zamien(PELNY, jadro, "")).blad == BladKonfiguracji::ModulPolityka);
    }
    // Limity rozmiaru: plik > 16 KiB, wiersz > 256 B, brak wpisow, klucz przed sekcja.
    std::string duzy = PELNY;
    while (duzy.size() <= 16384) duzy += "# wypelnienie\n";
    SPRAWDZ(parsuj(duzy).blad == BladKonfiguracji::ZaDuza);
    SPRAWDZ(parsuj(std::string(PELNY) + "# " + std::string(256, 'k') + "\n").blad == BladKonfiguracji::ZaDlugiWiersz);
    SPRAWDZ(parsuj("[globalne]\nwersja_formatu = 1\n").blad == BladKonfiguracji::BrakWpisow);
    SPRAWDZ(parsuj("[wpis]\nnazwa = x\n").blad == BladKonfiguracji::BrakSekcjiGlobalnej);
}

static void test_fuzz_pelny(uint64_t iteracje) {
    std::printf("[test] fuzzing pelnej gramatyki: %llu wykonan, ziarno 0x%llx\n", (unsigned long long)iteracje, (unsigned long long)g_los);
    const std::string baza = PELNY;
    const char alfabet[] = "[]\"=/ #\n\r\tabz09-_.\x7F\x80\xC3\xA0\xFF\0";
    uint64_t poprawne = 0;
    for (uint64_t it = 0; it < iteracje; ++it) {
        std::string s = baza;
        const uint32_t n = 1 + los() % 6;
        for (uint32_t m = 0; m < n; ++m) {
            const uint32_t op = los() % 5, poz = s.empty() ? 0 : los() % s.size();
            const char c = alfabet[los() % (sizeof(alfabet) - 1)];
            if (op == 0 && !s.empty()) s[poz] = c;
            else if (op == 1) s.insert(s.begin() + poz, c);
            else if (op == 2 && !s.empty()) s.erase(s.begin() + poz);
            else if (op == 3) s.insert(poz, std::string(los() % 40, c));
            else { const size_t a = los() % s.size(), b = los() % s.size(); if (a < b) s.erase(a, b - a); }
        }
        std::vector<uint8_t> b(s.begin(), s.end());
        const WynikKonfiguracji w = parsuj_konfiguracje(b.empty() ? nullptr : b.data(), b.size(), &g_k);
        if (w.blad == BladKonfiguracji::Brak) {
            ++poprawne;
            bool ok = !g_k.wbudowana && g_k.liczba_wpisow >= 1 && g_k.liczba_wpisow <= CFG_MAKS_WPISOW &&
                      g_k.domyslny < g_k.liczba_wpisow && wpis_uruchamia_jadro(g_k.wpisy[g_k.domyslny].rodzaj);
            for (uint32_t i = 0; ok && i < g_k.liczba_wpisow; ++i) {
                const WpisKonfiguracji& e = g_k.wpisy[i];
                ok &= e.liczba_modulow <= MODULY_MAKS;
                if (wpis_uruchamia_jadro(e.rodzaj)) {
                    ok &= e.jadro[0] == '/' || e.jadro[0] == '\\';
                    // zadnego parametru spoza listy (podlancuchy niebezpieczne dla jadra)
                    ok &= std::strstr(e.linia, "installed") == nullptr && std::strstr(e.linia, "test") == nullptr &&
                          std::strstr(e.linia, "slot") == nullptr;
                    if (e.rodzaj != RodzajWpisu::Instalator) ok &= std::strstr(e.linia, "install") == nullptr;
                    bool tapety = false;
                    for (uint32_t q = 0; q < e.liczba_modulow; ++q)
                        tapety |= std::strcmp(e.moduly[q].etykieta, "tapety.pak") == 0 && e.moduly[q].wymagany;
                    ok &= tapety;
                }
            }
            ++g_spr;
            if (!ok) { ++g_bledy; std::printf("FAIL fuzz pelny: niespojny wynik poprawny (it=%llu)\n", (unsigned long long)it); }
        } else if (!rowna_wbudowanej(g_k)) {
            ++g_spr; ++g_bledy;
            std::printf("FAIL fuzz pelny: blad bez konfiguracji wbudowanej (it=%llu)\n", (unsigned long long)it);
        }
    }
    std::printf("  fuzz pelny: poprawne=%llu odrzucone=%llu\n", (unsigned long long)poprawne, (unsigned long long)(iteracje - poprawne));
}

static void test_plik(const char* sciezka) {
    std::printf("[test] plik z generatora: %s\n", sciezka);
    FILE* f = std::fopen(sciezka, "rb");
    SPRAWDZ(f != nullptr);
    if (!f) return;
    std::string s;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
    std::fclose(f);
    const WynikKonfiguracji w = parsuj(s);
    SPRAWDZ(w.blad == BladKonfiguracji::Brak);
    if (w.blad != BladKonfiguracji::Brak) std::printf("  blad: %s wiersz %u\n", opis_bledu_konfiguracji(w.blad), w.wiersz);
    std::printf("  jadro=%s moduly=%u parametry=%u linia=\"%s\"\n", g_k.jadro, g_k.liczba_modulow, g_k.liczba_parametrow,
                g_k.linia);
}

#if defined(BRB_KONFIGURACJA_DIAGNOSTYCZNA)
// Wariant testowy (make brb-uefi-testowy): przyjmuje wpisy testow QEMU, ale nie rozluznia pozostalych rodzajow.
int main(int argc, char** argv) {
    const auto cfg = [](const char* rodzaj, const char* parametry) {
        return std::string("[globalne]\nwersja_formatu = 1\ndomyslny = 1\nlimit_czasu = 0\n[wpis]\nnazwa = \"Test\"\nrodzaj = ") + rodzaj +
               "\njadro = /BOOT/JADRO.BIN\nparametry = \"" + parametry + "\"\nmodul = /BOOT/M0.BIN tapety.pak\n";
    };
    for (const char* p : {"bursztyn.test=automated", "bursztyn.test=stack_guard", "bursztyn.test=hda-pcm",
                          "bursztyn.test=automated bursztyn.test.diskdestructive=1", "bursztyn.video=1280x720 bursztyn.test.gpu-capture=1"})
        SPRAWDZ(parsuj(cfg("diagnostyczny", p)).blad == BladKonfiguracji::Brak);
    SPRAWDZ(parsuj(cfg("diagnostyczny", "bursztyn.test=nieznany")).blad != BladKonfiguracji::Brak);
    SPRAWDZ(parsuj(cfg("diagnostyczny", "bursztyn.nieznany=1")).blad != BladKonfiguracji::Brak);
    SPRAWDZ(parsuj(BAZA).blad == BladKonfiguracji::Brak);
    SPRAWDZ(parsuj(cfg("system", "bursztyn.test=automated")).blad != BladKonfiguracji::Brak);
    SPRAWDZ(parsuj(cfg("system", "bursztyn.test.diskdestructive=1")).blad != BladKonfiguracji::Brak);
    for (int i = 1; i < argc; ++i) test_plik(argv[i]);
    std::printf("BRB testy konfiguracji, wariant testowy: sprawdzenia=%d bledy=%d\n", g_spr, g_bledy);
    return g_bledy ? 1 : 0;
}
#else
int main(int argc, char** argv) {
    test_wbudowana();
    test_poprawne();
    test_bledy();
    const char* it_env = std::getenv("BRB_FUZZ_CFG");
    // Inne ziarno pozwala rozlozyc te sama liczbe iteracji na rownolegle procesy.
    if (const char* z = std::getenv("BRB_FUZZ_ZIARNO")) if (const uint64_t v = std::strtoull(z, nullptr, 0)) g_los = v;
    const uint64_t iteracje = it_env ? std::strtoull(it_env, nullptr, 0) : 1000000;
    test_fuzz(uint32_t(iteracje));
    test_pelny();
    test_fuzz_pelny(iteracje);
    for (int i = 1; i < argc; ++i) test_plik(argv[i]);
    std::printf("BRB testy konfiguracji: sprawdzenia=%d bledy=%d\n", g_spr, g_bledy);
    return g_bledy ? 1 : 0;
}
#endif
