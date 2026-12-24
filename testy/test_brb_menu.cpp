/*
 * BRB - testy hosta menu rozruchu (make test-brb-menu; ASan + UBSan, bez QEMU).
 * Model konsoli odtwarza siatke znakow z kolorami, zawijanie wiersza i przewijanie ekranu, wiec wykrywa tekst
 * uciety, zawiniety, napisany poza ekranem oraz podswietlenie niezgodne z wynikiem.
 *   test-brb-menu [BRB.CFG]           testy (z prawdziwa konfiguracja, gdy podana)
 *   test-brb-menu --podglad KOL WIER  obraz menu jako tekst (do dokumentacji)
 */
#include "rozruch/brb/uefi/menu_rozruchu.h"
#include "rozruch/brb/wspolne/konfiguracja.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace brb;

namespace {

int g_sprawdzenia = 0, g_bledy = 0;
std::string g_opis;
#define SPRAWDZ(w)                                                                              \
    do {                                                                                        \
        ++g_sprawdzenia;                                                                        \
        if (!(w)) {                                                                             \
            ++g_bledy;                                                                          \
            std::printf("  BLAD %s:%d [%s]: %s\n", __FILE__, __LINE__, g_opis.c_str(), #w);     \
        }                                                                                       \
    } while (0)

constexpr EFI_INPUT_KEY GORA{SCAN_UP, 0}, DOL{SCAN_DOWN, 0}, ENTER{0, u'\r'};
constexpr EFI_INPUT_KEY znak(char16_t c) { return EFI_INPUT_KEY{0, c}; }

struct Model {
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL wy{};
    SIMPLE_TEXT_OUTPUT_MODE tryb{};
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL we{};
    EFI_BOOT_SERVICES bs{};
    uint32_t kol, wier;
    std::vector<std::u16string> ekran;
    std::vector<std::vector<uint8_t>> kolory;
    uint32_t x = 0, y = 0;
    UINTN atrybut = 7;
    bool zawiniecie = false, przewiniecie = false, poza = false, zle = false;
    std::u16string strumien;              // wszystko, co wypisano
    int czyszczenia = 0, wypisania = 0, blad_wypisania_od = -1, kursor_od = -1, kursory = 0;
    EFI_STATUS st_clear = 0, st_attr = 0, st_query = 0;
    // Scenariusz: kolejne zdarzenia; brak zdarzen = limit czasu (gdy zegar czeka) albo awaria oczekiwania.
    enum Typ { Klawisz, Puste, Zegar, BladWait };
    struct Zdarzenie { Typ t; EFI_INPUT_KEY k; };
    std::vector<Zdarzenie> zd;
    std::vector<uint32_t> podswietlone;   // podswietlenie widoczne przy kazdym oczekiwaniu
    size_t i = 0;
    bool jest_klawisz = false;
    EFI_INPUT_KEY klawisz{};
    std::vector<EFI_INPUT_KEY> stare;     // bufor sprzed menu
    int zegar = 0, waity = 0, anulowane = 0, zamkniete = 0, utworzone = 0;
    EFI_STATUS st_create = 0, st_timer = 0;
    UINT64 trigger = 0;
    std::vector<UINTN> watchdog;

    Model(uint32_t k, uint32_t w);
    void czysc() {
        ekran.assign(wier, std::u16string(kol, u' '));
        kolory.assign(wier, std::vector<uint8_t>(kol, uint8_t(atrybut)));
        x = y = 0;
    }
    void nowy_wiersz() {
        if (++y >= wier) {
            przewiniecie = true;
            y = wier - 1;
            ekran.erase(ekran.begin());
            ekran.push_back(std::u16string(kol, u' '));
            kolory.erase(kolory.begin());
            kolory.push_back(std::vector<uint8_t>(kol, uint8_t(atrybut)));
        }
    }
    std::string wiersz(uint32_t n) const {
        std::string s;
        for (char16_t c : ekran[n]) {
            if (c < 0x80) s += char(c);
            else { s += char(0xC0 | (c >> 6)); s += char(0x80 | (c & 0x3F)); }   // polskie litery: 2 bajty
        }
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s;
    }
    std::string calosc() const {
        std::string s;
        for (uint32_t n = 0; n < wier; ++n) s += wiersz(n) + "\n";
        return s;
    }
    bool jest(const std::string& t) const { return calosc().find(t) != std::string::npos; }
    // Wiersze z podswietleniem (czarny na brazowym); -1 gdy nie dokladnie jeden.
    int wiersz_podswietlony() const {
        int w = -1;
        for (uint32_t n = 0; n < wier; ++n)
            for (uint32_t c = 0; c < kol; ++c)
                if (kolory[n][c] == EFI_TEXT_ATTR(EFI_BLACK, EFI_BROWN)) {
                    if (w >= 0 && w != int(n)) return -1;
                    w = int(n);
                }
        return w;
    }
};
Model* M = nullptr;

EFI_STATUS EFIAPI f_out(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* t, const CHAR16* s) {
    if (t != &M->wy || !s) M->zle = true;
    if (M->blad_wypisania_od >= 0 && M->wypisania++ >= M->blad_wypisania_od) return EFI_DEVICE_ERROR;
    for (; *s; ++s) {
        M->strumien += *s;
        if (*s == u'\r') { M->x = 0; continue; }
        if (*s == u'\n') { M->nowy_wiersz(); continue; }
        if (*s < 0x20) M->zle = true;
        M->ekran[M->y][M->x] = *s;
        M->kolory[M->y][M->x] = uint8_t(M->atrybut);
        if (++M->x >= M->kol) { M->zawiniecie = true; M->x = 0; M->nowy_wiersz(); }
    }
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_query(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* t, UINTN m, UINTN* k, UINTN* w) {
    if (t != &M->wy || m != UINTN(M->tryb.Mode)) M->zle = true;
    if (M->st_query) return M->st_query;
    *k = M->kol;
    *w = M->wier;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_set_mode(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*, UINTN) { M->zle = true; return EFI_SUCCESS; }  // zakazane
EFI_STATUS EFIAPI f_attr(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*, UINTN a) {
    if (a > 0x7F) M->zle = true;
    if (M->st_attr) return M->st_attr;
    M->atrybut = a;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_clear(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*) {
    if (M->st_clear) return M->st_clear;
    ++M->czyszczenia;
    M->czysc();
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_pos(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*, UINTN k, UINTN w) {
    if (M->kursor_od >= 0 && M->kursory++ >= M->kursor_od) return EFI_UNSUPPORTED;
    if (k >= M->kol || w >= M->wier) { M->poza = true; return EFI_UNSUPPORTED; }
    M->x = uint32_t(k);
    M->y = uint32_t(w);
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_kursor(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*, BOOLEAN v) { M->tryb.CursorVisible = v; return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_klawisz(EFI_SIMPLE_TEXT_INPUT_PROTOCOL*, EFI_INPUT_KEY* k) {
    if (!M->stare.empty()) { *k = M->stare.back(); M->stare.pop_back(); return EFI_SUCCESS; }
    if (!M->jest_klawisz) return EFI_NOT_READY;
    M->jest_klawisz = false;
    *k = M->klawisz;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_create(UINT32, EFI_TPL, EFI_EVENT_NOTIFY, VOID*, EFI_EVENT* e) {
    if (M->st_create) return M->st_create;
    ++M->utworzone;
    *e = &M->zegar;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_timer(EFI_EVENT, EFI_TIMER_DELAY t, UINT64 c) {
    if (t == TimerCancel) { ++M->anulowane; return EFI_SUCCESS; }
    M->trigger = c;
    return M->st_timer;
}
EFI_STATUS EFIAPI f_wait(UINTN n, EFI_EVENT* e, UINTN* idx) {
    ++M->waity;
    if (e[0] != M->we.WaitForKey || (n == 2 && e[1] != &M->zegar) || n < 1 || n > 2) M->zle = true;
    if (n == 2 && M->anulowane) M->zle = true;                      // po strzalce zegar nie moze juz decydowac
    if (!M->stare.empty()) { *idx = 0; return EFI_SUCCESS; }        // nieoprozniony bufor budzi natychmiast
    M->podswietlone.push_back(uint32_t(M->wiersz_podswietlony()));
    if (M->i >= M->zd.size()) {
        if (n == 2) { *idx = 1; return EFI_SUCCESS; }
        return EFI_DEVICE_ERROR;   // po zatrzymaniu odliczania samo menu nie moze nic uruchomic z powodu czasu
    }
    const auto z = M->zd[M->i++];
    if (z.t == Model::BladWait) return EFI_INVALID_PARAMETER;
    if (z.t == Model::Zegar) { if (n != 2) M->zle = true; *idx = 1; return EFI_SUCCESS; }
    M->jest_klawisz = z.t == Model::Klawisz;
    M->klawisz = z.k;
    *idx = 0;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_close(EFI_EVENT e) { if (e != &M->zegar) M->zle = true; ++M->zamkniete; return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_watchdog(UINTN s, UINT64 kod, UINTN n, CHAR16* d) {
    if (kod || n || d) M->zle = true;
    M->watchdog.push_back(s);
    return EFI_SUCCESS;
}

Model::Model(uint32_t k, uint32_t w) : kol(k), wier(w) {
    wy.OutputString = f_out;
    wy.QueryMode = f_query;
    wy.SetMode = f_set_mode;
    wy.SetAttribute = f_attr;
    wy.ClearScreen = f_clear;
    wy.SetCursorPosition = f_pos;
    wy.EnableCursor = f_kursor;
    wy.Mode = &tryb;
    tryb.Mode = 3;
    tryb.CursorVisible = 1;
    we.ReadKeyStroke = f_klawisz;
    we.WaitForKey = &we;
    bs.Hdr.HeaderSize = sizeof(bs);
    bs.CreateEvent = f_create;
    bs.SetTimer = f_timer;
    bs.WaitForEvent = f_wait;
    bs.CloseEvent = f_close;
    bs.SetWatchdogTimer = f_watchdog;
    czysc();
    ekran[0].replace(0, 7, u"SMIECI!");   // pozostalosc po firmware
}

struct Wynik { WynikMenu w; };
Wynik graj(Model& m, const OpisMenu& o, bool translit = true) {
    M = &m;
    Wynik r;
    LogSzeregowy log;   // niezainicjowany port = brak zapisu; tresc logu sprawdza test-brb-host
    r.w = menu_rozruchu(&m.bs, &m.wy, &m.we, o, translit, log);
    M = nullptr;
    SPRAWDZ(!m.zle);
    SPRAWDZ(m.utworzone == m.zamkniete);
    SPRAWDZ(m.tryb.CursorVisible);
    return r;
}
void dodaj(Model& m, std::initializer_list<EFI_INPUT_KEY> k) { for (auto x : k) m.zd.push_back({Model::Klawisz, x}); }

const char* const NAZWY[] = {"Uruchom Bursztyn OS", "Instalator Bursztyn OS", "Uruchom ponownie"};
OpisMenu trzy(uint32_t domyslna = 0) {
    OpisMenu o{};
    for (int i = 0; i < 3; ++i) o.nazwy[i] = NAZWY[i];
    o.liczba = 3;
    o.domyslna = domyslna;
    o.limit_czasu_s = 3;
    return o;
}
// Podswietlony wiersz zawiera nazwe wybranej pozycji i znacznik '>', a zadna inna pozycja znacznika nie ma.
void sprawdz_podswietlenie(const Model& m, const OpisMenu& o, uint32_t wybor) {
    const int w = m.wiersz_podswietlony();
    SPRAWDZ(w >= 0);
    if (w < 0) return;
    const std::string s = m.wiersz(uint32_t(w));
    SPRAWDZ(s.find(o.nazwy[wybor]) != std::string::npos && s.find(" > ") != std::string::npos);
    int znaczniki = 0;
    for (uint32_t n = 0; n < m.wier; ++n) znaczniki += m.wiersz(n).find(" > ") != std::string::npos;
    SPRAWDZ(znaczniki == 1);
}

void test_wymiary() {
    std::printf("[test] rozmiary konsoli: wysrodkowanie, brak ucinania, zawijania i przewijania\n");
    for (uint32_t kol = 32; kol <= 250; kol += (kol < 100 ? 1 : 13))
        for (uint32_t wier = 4; wier <= 75; ++wier) {
            g_opis = std::to_string(kol) + "x" + std::to_string(wier);
            Model m(kol, wier);
            dodaj(m, {DOL, DOL, GORA, ENTER});
            const OpisMenu o = trzy();
            const Wynik r = graj(m, o);
            SPRAWDZ(r.w.wybor == 1 && r.w.plan.uklad != UkladMenu::Lista);
            SPRAWDZ(!m.zawiniecie && !m.przewiniecie && !m.poza && !m.jest("SMIECI"));
            SPRAWDZ(m.czyszczenia == 1);                      // strzalki nie czyszcza ekranu
            SPRAWDZ(m.jest("BURSZTYN OS") && m.jest("Enter"));
            SPRAWDZ(m.wiersz(wier - 1).empty());
            sprawdz_podswietlenie(m, o, 1);
            if (r.w.plan.uklad != UkladMenu::Minimalny) {
                SPRAWDZ(m.jest("Bursztynowy Program Rozruchowy") && m.jest("BRB 0.1.0") && m.jest("start zatrzymany"));
                for (const char* n : NAZWY) SPRAWDZ(m.jest(n));
                // Tytul na srodku z dokladnoscia do jednej kolumny.
                const std::string t = m.wiersz(r.w.plan.w_tytul);
                const int lewy = int(t.find("BURSZTYN OS")), prawy = int(kol) - lewy - 11;
                SPRAWDZ(lewy - prawy >= -1 && lewy - prawy <= 1);
            }
        }
    g_opis = "progi";
    SPRAWDZ(zaplanuj_ekran(80, 25, 3, 22).uklad == UkladMenu::Pelny);
    SPRAWDZ(zaplanuj_ekran(80, 14, 3, 22).uklad == UkladMenu::Zwarty);
    SPRAWDZ(zaplanuj_ekran(80, 12, 3, 22).uklad == UkladMenu::Minimalny);
    SPRAWDZ(zaplanuj_ekran(31, 25, 3, 22).uklad == UkladMenu::Lista);
    SPRAWDZ(zaplanuj_ekran(80, 3, 3, 22).uklad == UkladMenu::Lista);
    SPRAWDZ(zaplanuj_ekran(0, 0, 3, 22).uklad == UkladMenu::Lista);
}

void test_klawiatura() {
    std::printf("[test] klawiatura: strzalki, Enter, cyfry, inne klawisze\n");
    using K = std::vector<EFI_INPUT_KEY>;
    struct P { const char* opis; uint32_t dom; K k; uint32_t wybor; PrzyczynaWyboru przyczyna; bool naw; };
    const P t[] = {
        {"limit czasu", 0, {}, 0, PrzyczynaWyboru::LimitCzasu, false},
        {"limit czasu, domyslna 2", 1, {}, 1, PrzyczynaWyboru::LimitCzasu, false},
        {"Enter = domyslna", 2, {ENTER}, 2, PrzyczynaWyboru::Enter, false},
        {"dol Enter", 0, {DOL, ENTER}, 1, PrzyczynaWyboru::Enter, true},
        {"zawiniecie w gore", 0, {GORA, ENTER}, 2, PrzyczynaWyboru::Enter, true},
        {"zawiniecie w dol", 2, {DOL, ENTER}, 0, PrzyczynaWyboru::Enter, true},
        {"cyfra 1", 1, {znak(u'1')}, 0, PrzyczynaWyboru::Cyfra, false},
        {"cyfra 3", 0, {znak(u'3')}, 2, PrzyczynaWyboru::Cyfra, false},
        {"cyfra po strzalce", 0, {DOL, znak(u'3')}, 2, PrzyczynaWyboru::Cyfra, true},
        {"inne klawisze, potem limit", 0, {znak(u'0'), znak(u'4'), znak(u'9'), znak(u'x'), znak(u'\n'), znak(0x1B), {3, 0}, {0x17, 0}, {0, 0}},
         0, PrzyczynaWyboru::LimitCzasu, false},
        {"kod strzalki ze znakiem", 0, {{SCAN_DOWN, u'a'}}, 0, PrzyczynaWyboru::LimitCzasu, false},
        {"inne po strzalce", 0, {DOL, znak(u'x'), znak(u'7'), ENTER}, 1, PrzyczynaWyboru::Enter, true},
    };
    for (const P& p : t) {
        g_opis = p.opis;
        Model m(80, 25);
        for (auto k : p.k) m.zd.push_back({Model::Klawisz, k});
        const OpisMenu o = trzy(p.dom);
        const Wynik r = graj(m, o);
        SPRAWDZ(r.w.wybor == p.wybor && r.w.przyczyna == p.przyczyna && r.w.nawigacja == p.naw);
        sprawdz_podswietlenie(m, o, p.wybor);
        SPRAWDZ(m.trigger == 30000000ull);
        SPRAWDZ(m.anulowane == 1);
        SPRAWDZ(m.jest("po 3 s") == !p.naw);
        // Watchdog firmware: ruszany tylko przy uzyciu strzalek i zawsze przywracany.
        SPRAWDZ(m.watchdog == (p.naw ? std::vector<UINTN>{0, MENU_WATCHDOG_S} : std::vector<UINTN>{}));
        for (uint32_t w : m.podswietlone) SPRAWDZ(int(w) >= 0);
    }
    {
        g_opis = "stare klawisze sprzed menu nie wybieraja";
        Model m(80, 25);
        m.stare = {ENTER, znak(u'3'), DOL};
        SPRAWDZ(graj(m, trzy()).w.przyczyna == PrzyczynaWyboru::LimitCzasu);
    }
    {
        g_opis = "dlugi namysl po strzalce";
        Model m(80, 25);
        dodaj(m, {DOL});
        for (int i = 0; i < 500; ++i) dodaj(m, {i % 2 ? GORA : DOL, znak(u'x')});
        dodaj(m, {ENTER});
        const Wynik r = graj(m, trzy());
        SPRAWDZ(r.w.wybor == 1 && r.w.przyczyna == PrzyczynaWyboru::Enter && m.czyszczenia == 1);
    }
}

void test_awarie_klawiatury() {
    std::printf("[test] awarie klawiatury i zdarzen: ograniczone oczekiwanie, wpis domyslny\n");
    auto sprawdz = [](const char* opis, Model& m, PrzyczynaWyboru p) {
        g_opis = opis;
        const OpisMenu o = trzy();
        const Wynik r = graj(m, o);
        SPRAWDZ(r.w.wybor == 0 && r.w.przyczyna == p);
        sprawdz_podswietlenie(m, o, 0);   // powrot do domyslnej takze na ekranie
        SPRAWDZ(m.waity <= int(MENU_MAKS_PUSTYCH) + 2);
    };
    { Model m(80, 25); m.zd.assign(1000, {Model::Puste, {}}); sprawdz("puste pobudzenia", m, PrzyczynaWyboru::BladKlawiatury); }
    { Model m(80, 25); dodaj(m, {DOL}); m.zd.insert(m.zd.end(), 1000, {Model::Puste, {}});
      sprawdz("puste po strzalce", m, PrzyczynaWyboru::BladKlawiatury); SPRAWDZ(m.watchdog.size() == 2); }
    { Model m(80, 25); m.zd = {{Model::BladWait, {}}}; sprawdz("WaitForEvent", m, PrzyczynaWyboru::BladKlawiatury); }
    { Model m(80, 25); dodaj(m, {DOL, DOL}); m.zd.push_back({Model::BladWait, {}});
      sprawdz("WaitForEvent po strzalce", m, PrzyczynaWyboru::BladKlawiatury); }
    { Model m(80, 25); m.st_create = EFI_OUT_OF_RESOURCES; sprawdz("CreateEvent", m, PrzyczynaWyboru::BrakZdarzen); }
    { Model m(80, 25); m.st_timer = EFI_DEVICE_ERROR; sprawdz("SetTimer", m, PrzyczynaWyboru::BrakZdarzen); }
    { Model m(80, 25); m.we.WaitForKey = nullptr; sprawdz("brak WaitForKey", m, PrzyczynaWyboru::BrakKlawiatury); }
    { Model m(80, 25); m.we.ReadKeyStroke = nullptr; sprawdz("brak ReadKeyStroke", m, PrzyczynaWyboru::BrakKlawiatury); }
    { Model m(80, 25); m.bs.Hdr.HeaderSize = 0x100; dodaj(m, {DOL, ENTER}); g_opis = "krotka tablica uslug";
      SPRAWDZ(graj(m, trzy()).w.wybor == 1 && m.watchdog.empty()); }
    { Model m(80, 25); m.bs.SetWatchdogTimer = nullptr; dodaj(m, {DOL, ENTER}); g_opis = "brak watchdoga";
      SPRAWDZ(graj(m, trzy()).w.wybor == 1); }
}

void test_awarie_konsoli() {
    std::printf("[test] ograniczona konsola: lista bez pozycjonowania, bez kolorow, awaria w trakcie\n");
    struct P { const char* opis; void (*psuj)(Model&); };
    const P t[] = {
        {"brak QueryMode", [](Model& m) { m.wy.QueryMode = nullptr; }},
        {"QueryMode blad", [](Model& m) { m.st_query = EFI_UNSUPPORTED; }},
        {"brak Mode", [](Model& m) { m.wy.Mode = nullptr; }},
        {"Mode ujemny", [](Model& m) { m.tryb.Mode = -1; }},
        {"brak SetCursorPosition", [](Model& m) { m.wy.SetCursorPosition = nullptr; }},
        {"SetCursorPosition blad", [](Model& m) { m.kursor_od = 0; }},
        {"SetCursorPosition psuje sie przy strzalce", [](Model& m) { m.kursor_od = 9; }},
        {"brak ClearScreen", [](Model& m) { m.wy.ClearScreen = nullptr; }},
        {"ClearScreen blad", [](Model& m) { m.st_clear = EFI_DEVICE_ERROR; }},
        {"brak EnableCursor", [](Model& m) { m.wy.EnableCursor = nullptr; }},
    };
    for (const P& p : t) {
        g_opis = p.opis;
        Model m(80, 25);
        p.psuj(m);
        dodaj(m, {DOL, ENTER});
        const OpisMenu o = trzy();
        const Wynik r = graj(m, o);
        SPRAWDZ(r.w.wybor == 1 && r.w.przyczyna == PrzyczynaWyboru::Enter);
        SPRAWDZ(r.w.plan.uklad == (m.wy.EnableCursor ? UkladMenu::Lista : UkladMenu::Pelny));
        // Ostatnia wypisana lista: komplet pozycji, znacznik przy wybranej.
        if (r.w.plan.uklad == UkladMenu::Lista) {
            const size_t pocz = m.strumien.rfind(u"BURSZTYN OS\r");
            const std::u16string koniec = pocz == std::u16string::npos ? u"" : m.strumien.substr(pocz);
            SPRAWDZ(koniec.find(u" > 2  Instalator Bursztyn OS\r\n") != std::u16string::npos);
            SPRAWDZ(koniec.find(u"   1  Uruchom Bursztyn OS\r\n") != std::u16string::npos);
            SPRAWDZ(koniec.find(u"   3  Uruchom ponownie\r\n") != std::u16string::npos);
        }
        SPRAWDZ(!m.zawiniecie);
    }
    for (int brak = 0; brak < 2; ++brak) {
        g_opis = brak ? "brak SetAttribute" : "SetAttribute blad";
        Model m(80, 25);
        if (brak) m.wy.SetAttribute = nullptr; else m.st_attr = EFI_UNSUPPORTED;
        dodaj(m, {DOL, ENTER});
        const Wynik r = graj(m, trzy());
        SPRAWDZ(r.w.wybor == 1 && r.w.plan.uklad == UkladMenu::Pelny);
        SPRAWDZ(m.jest(" > 2  Instalator Bursztyn OS") && !m.jest(" > 1") && !m.jest(" > 3"));   // czytelne bez kolorow
    }
    // OutputString zawodzi od n-tego wywolania: brak zapetlenia, wybor nadal dziala.
    for (int n = 0; n < 30; ++n) {
        g_opis = "OutputString od " + std::to_string(n);
        Model m(80, 25);
        m.blad_wypisania_od = n;
        dodaj(m, {DOL, ENTER});
        SPRAWDZ(graj(m, trzy()).w.wybor == 1);
    }
    for (uint32_t kol : {8u, 12u, 20u, 31u}) {
        g_opis = "waska lista " + std::to_string(kol);
        Model m(kol, 30);
        dodaj(m, {DOL, ENTER});
        const Wynik r = graj(m, trzy());
        SPRAWDZ(r.w.wybor == 1 && r.w.plan.uklad == UkladMenu::Lista && !m.zawiniecie);
        SPRAWDZ(m.jest("...") == (kol != 31));   // 31: nazwy mieszcza sie w calosci
    }
}

void test_wiele_i_dlugie() {
    std::printf("[test] 16 wpisow z przewijaniem, dlugie i polskie nazwy\n");
    std::vector<std::string> n;
    for (int i = 0; i < 16; ++i) n.push_back("Wpis numer " + std::to_string(i + 1) + ".");
    OpisMenu o{};
    for (int i = 0; i < 16; ++i) o.nazwy[i] = n[size_t(i)].c_str();
    o.liczba = 16;
    o.limit_czasu_s = 30;
    for (uint32_t wier : {4u, 8u, 13u, 18u, 25u, 45u})
        for (uint32_t krok = 0; krok <= 33; ++krok) {
            g_opis = "16 wpisow, wiersze " + std::to_string(wier) + ", krok " + std::to_string(krok);
            Model m(80, wier);
            for (uint32_t k = 0; k < krok; ++k) dodaj(m, {krok % 2 ? DOL : GORA});
            dodaj(m, {ENTER});
            const Wynik r = graj(m, o);
            const uint32_t oczek = krok % 2 ? krok % 16 : (16 * 3 - krok) % 16;
            SPRAWDZ(r.w.wybor == oczek && !m.przewiniecie && !m.zawiniecie && !m.poza);
            sprawdz_podswietlenie(m, o, oczek);
        }
    {
        g_opis = "cyfra 9 i znak ':'";
        Model m(80, 25);
        dodaj(m, {znak(u':'), znak(u'9')});
        SPRAWDZ(graj(m, o).w.wybor == 8);
        SPRAWDZ(m.jest(" 9  Wpis numer 9.") && !m.jest("10  Wpis"));
    }
    std::string dluga;
    for (int i = 0; i < 64; ++i) dluga += "ż";
    OpisMenu d = trzy();
    d.nazwy[1] = dluga.c_str();
    for (uint32_t kol : {32u, 40u, 72u, 73u, 74u, 80u, 100u, 240u})
        for (int translit = 0; translit < 2; ++translit) {
            g_opis = "dluga nazwa, kolumny " + std::to_string(kol);
            Model m(kol, 25);
            dodaj(m, {DOL, ENTER});
            SPRAWDZ(graj(m, d, translit != 0).w.wybor == 1);
            const std::string z = translit ? "z" : "ż";
            std::string cala;
            for (int i = 0; i < 64; ++i) cala += z;
            SPRAWDZ(m.jest(cala) == (kol >= 73) && m.jest(z + "...") == (kol < 73));
            SPRAWDZ(!m.zawiniecie && !m.poza && !m.jest("?"));
            SPRAWDZ(m.jest(translit ? "Gora/dol" : "Góra/dół") || m.jest(translit ? "Strzalki gora/dol" : "Strzałki góra/dół"));
        }
    {
        g_opis = "ASCII przy transliteracji";
        Model m(80, 25);
        graj(m, d);
        for (char16_t c : m.strumien) if (c > 0x7E) { SPRAWDZ(false); break; }
    }
}

void test_konfiguracja(const char* plik) {
    std::printf("[test] wpisy z prawdziwego BRB.CFG: %s\n", plik);
    g_opis = plik;
    std::ifstream f(plik, std::ios::binary);
    const std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    static KonfiguracjaBrb k;
    SPRAWDZ(parsuj_konfiguracje(d.data(), d.size(), &k).blad == BladKonfiguracji::Brak && k.liczba_wpisow >= 2);
    if (k.liczba_wpisow < 2) return;
    OpisMenu o{};
    for (uint32_t i = 0; i < k.liczba_wpisow; ++i) o.nazwy[i] = k.wpisy[i].nazwa;
    o.liczba = k.liczba_wpisow;
    o.domyslna = k.domyslny;
    o.limit_czasu_s = k.limit_czasu;
    for (uint32_t i = 0; i < k.liczba_wpisow; ++i) {
        Model m(80, 25);
        for (uint32_t j = 0; j < i; ++j) dodaj(m, {DOL});
        dodaj(m, {ENTER});
        const Wynik r = graj(m, o);
        SPRAWDZ(r.w.wybor == (k.domyslny + i) % k.liczba_wpisow && wybierz_wpis(&k, r.w.wybor));
        SPRAWDZ(m.wiersz(uint32_t(m.wiersz_podswietlony())).find(k.tytul) != std::string::npos);
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 4 && std::strcmp(argv[1], "--podglad") == 0) {
        Model m(uint32_t(std::atoi(argv[2])), uint32_t(std::atoi(argv[3])));
        graj(m, trzy());
        std::printf("%s", m.calosc().c_str());
        return 0;
    }
    test_wymiary();
    test_klawiatura();
    test_awarie_klawiatury();
    test_awarie_konsoli();
    test_wiele_i_dlugie();
    if (argc > 1) test_konfiguracja(argv[1]);
    std::printf("BRB menu: sprawdzenia=%d bledy=%d\n", g_sprawdzenia, g_bledy);
    return g_bledy == 0 ? 0 : 1;
}
