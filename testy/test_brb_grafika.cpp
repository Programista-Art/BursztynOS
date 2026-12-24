/*
 * BRB - testy hosta menu graficznego (make test-brb-grafika; ASan + UBSan, bez QEMU).
 * Bufor ramki lezy miedzy pasami ochronnymi, a dopelnienie wiersza (pitch > szerokosc) jest znakowane, wiec kazdy zapis
 * poza widocznym obszarem jest wykrywany. Rysuje ten sam kod, ktory trafia do EFI.
 *   test-brb-grafika                    testy
 *   test-brb-grafika --podglad KATALOG  obrazy PPM do dokumentacji
 *   test-brb-grafika --efi PLIK SYMBOLE te same klatki rysowane kodem z produkcyjnego obrazu EFI (make test-brb-grafika-efi);
 *                                       z trzecim argumentem KATALOG: podglad narysowany przez ten obraz
 */
#include "rozruch/brb/uefi/ekran_graficzny.h"
#include "testy/brb_obraz_efi.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <random>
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
            if (++g_bledy < 40) std::printf("  BLAD %s:%d [%s]: %s\n", __FILE__, __LINE__, g_opis.c_str(), #w); \
        }                                                                                       \
    } while (0)

constexpr uint32_t STRAZ = 0xDEADBEEF, TLO = 0x17181B, WYBOR = 0x282A2F, BURSZTYN = 0xFF8A00,
                   BIEL = 0xF2F2F3, TEKST = 0xC9CBCF, SZARY = 0x9DA0A6, CICHY = 0x82868D;
constexpr size_t PAS = 4096;

struct Bufor {
    uint32_t szer, wys, krok;
    std::vector<uint32_t> d;
    Bufor(uint32_t s, uint32_t w, uint32_t k) : szer(s), wys(w), krok(k), d(PAS * 2 + size_t(k) * w, STRAZ) {}
    uint32_t* p() { return d.data() + PAS; }
    uint32_t px(uint32_t x, uint32_t y) const { return d[PAS + size_t(y) * krok + x]; }
    Plotno plotno() { return Plotno{p(), szer, wys, krok}; }
    bool straz() const {
        for (size_t i = 0; i < PAS; ++i) if (d[i] != STRAZ || d[d.size() - 1 - i] != STRAZ) return false;
        for (uint32_t y = 0; y < wys; ++y)
            for (uint32_t x = szer; x < krok; ++x) if (px(x, y) != STRAZ) return false;
        return true;
    }
    std::vector<uint32_t> obraz() const {
        std::vector<uint32_t> o;
        for (uint32_t y = 0; y < wys; ++y) o.insert(o.end(), d.begin() + long(PAS + size_t(y) * krok), d.begin() + long(PAS + size_t(y) * krok + szer));
        return o;
    }
    void ppm(const std::string& plik) const {
        FILE* f = std::fopen(plik.c_str(), "wb");
        if (!f) { std::perror(plik.c_str()); std::exit(1); }
        std::fprintf(f, "P6 %u %u 255\n", szer, wys);
        for (uint32_t v : obraz()) { std::fputc(int(v >> 16 & 255), f); std::fputc(int(v >> 8 & 255), f); std::fputc(int(v & 255), f); }
        std::fclose(f);
    }
};

// ---- Model firmware: GOP, mapa pamieci, konsola tekstowa, klawiatura, zegar ----------------------------------------
constexpr uint64_t FB = 0x80000000;
constexpr EFI_INPUT_KEY GORA{SCAN_UP, 0}, DOL{SCAN_DOWN, 0}, ENTER{0, u'\r'};
struct WpisM { uint32_t typ; uint64_t od, strony; };

struct Firmware {
    Bufor b;
    EFI_BOOT_SERVICES bs{};
    EFI_LOADED_IMAGE_PROTOCOL obraz{};
    EFI_GRAPHICS_OUTPUT_PROTOCOL gop[3]{};
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE tryb{};
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION info{};
    int sprzetowe = 1, wirtualne = 0;
    int uchwyty[3]{};
    EFI_HANDLE lista[3]{};
    int pule = 0, strony = 0;
    std::vector<WpisM> mapa{{7, 0, 0x1000}, {4, 0x1000000, 0x100}, {0, 0xFFC00000, 0x400}};
    EFI_STATUS st_mapa = 0;
    bool brak_dostepu = false;
    unsigned bity = 39;
    // Konsola tekstowa i zdarzenia
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL wy{};
    SIMPLE_TEXT_OUTPUT_MODE tryb_tekstu{};
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL we{};
    std::u16string tekst;
    std::vector<EFI_INPUT_KEY> klawisze;   // {0xFFFF, 0} = takt zegara
    size_t i = 0;
    bool jest = false;
    int zegar = 0, waity = 0;
    std::function<void(int)> przy_wait;    // podglad i psucie stanu przed kolejnym oczekiwaniem
    std::vector<UINTN> watchdog;

    Firmware(uint32_t s, uint32_t w, uint32_t krok);
    ZadanieEkranu zadanie(uint32_t ms = EKRAN_MIN_SZER, uint32_t mw = EKRAN_MIN_WYS);
    DostepFizyczny dostep{[](void* k, uint64_t a, uint64_t d) -> uint8_t* {
        auto* f = static_cast<Firmware*>(k);
        if (f->brak_dostepu || a != FB || d != uint64_t(f->b.krok) * f->b.wys * 4) return nullptr;
        return reinterpret_cast<uint8_t*>(f->b.p());
    }, this};
};
Firmware* F = nullptr;
constexpr EFI_INPUT_KEY TAKT{0xFFFF, 0};

EFI_STATUS EFIAPI f_locate(EFI_LOCATE_SEARCH_TYPE, const EFI_GUID*, VOID*, UINTN* n, EFI_HANDLE** l) {
    *n = UINTN(F->sprzetowe + F->wirtualne);
    if (*n == 0) return EFI_NOT_FOUND;
    for (int i = 0; i < int(*n); ++i) F->lista[i] = &F->uchwyty[i];
    *l = F->lista;
    ++F->pule;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_handle(EFI_HANDLE h, const EFI_GUID* g, VOID** w) {
    const EFI_GUID gg = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
    const int i = int(static_cast<int*>(h) - F->uchwyty);
    if (std::memcmp(g, &gg, sizeof gg) == 0) { *w = &F->gop[i]; return EFI_SUCCESS; }
    if (i < F->wirtualne) return EFI_UNSUPPORTED;      // wirtualne sa pierwsze na liscie
    *w = h;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_free_pool(VOID*) { --F->pule; return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_alloc(EFI_ALLOCATE_TYPE, EFI_MEMORY_TYPE, UINTN n, EFI_PHYSICAL_ADDRESS* a) {
    *a = reinterpret_cast<uintptr_t>(std::aligned_alloc(4096, n * 4096));
    ++F->strony;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_free(EFI_PHYSICAL_ADDRESS a, UINTN) { std::free(reinterpret_cast<void*>(uintptr_t(a))); --F->strony; return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_mapa(UINTN* r, EFI_MEMORY_DESCRIPTOR* m, UINTN* k, UINTN* krok, UINT32* wer) {
    if (F->st_mapa) return F->st_mapa;
    *k = 1; *krok = 48; *wer = 1;
    const UINTN n = F->mapa.size() * 48;
    if (*r < n) { *r = n; return EFI_BUFFER_TOO_SMALL; }
    auto* b = reinterpret_cast<uint8_t*>(m);
    std::memset(b, 0, n);
    for (size_t i = 0; i < F->mapa.size(); ++i) {
        std::memcpy(b + i * 48, &F->mapa[i].typ, 4);
        std::memcpy(b + i * 48 + 8, &F->mapa[i].od, 8);
        std::memcpy(b + i * 48 + 24, &F->mapa[i].strony, 8);
    }
    *r = n;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_out(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*, const CHAR16* s) { F->tekst += s; return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_query(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*, UINTN, UINTN* k, UINTN* w) { *k = 100; *w = 31; return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_attr(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*, UINTN) { return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_clear(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*) { F->tekst.clear(); return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_pos(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*, UINTN, UINTN) { F->tekst += u'\n'; return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_kursor(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*, BOOLEAN v) { F->tryb_tekstu.CursorVisible = v; return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_klawisz(EFI_SIMPLE_TEXT_INPUT_PROTOCOL*, EFI_INPUT_KEY* k) {
    if (!F->jest) return EFI_NOT_READY;
    F->jest = false;
    *k = F->klawisze[F->i++];
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_create(UINT32, EFI_TPL, EFI_EVENT_NOTIFY, VOID*, EFI_EVENT* e) { *e = &F->zegar; return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_timer(EFI_EVENT, EFI_TIMER_DELAY, UINT64) { return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_close(EFI_EVENT) { return EFI_SUCCESS; }
EFI_STATUS EFIAPI f_wait(UINTN n, EFI_EVENT*, UINTN* idx) {
    if (F->przy_wait) F->przy_wait(F->waity);
    ++F->waity;
    while (F->i < F->klawisze.size() && F->klawisze[F->i].ScanCode == TAKT.ScanCode) {
        ++F->i;
        if (n == 2) { *idx = 1; return EFI_SUCCESS; }
    }
    if (F->i >= F->klawisze.size()) { *idx = 1; return n == 2 ? EFI_SUCCESS : EFI_DEVICE_ERROR; }
    F->jest = true;
    *idx = 0;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI f_watchdog(UINTN s, UINT64, UINTN, CHAR16*) { F->watchdog.push_back(s); return EFI_SUCCESS; }

Firmware::Firmware(uint32_t s, uint32_t w, uint32_t krok) : b(s, w, krok) {
    bs.Hdr.HeaderSize = sizeof(bs);
    bs.LocateHandleBuffer = f_locate; bs.HandleProtocol = f_handle; bs.FreePool = f_free_pool;
    bs.AllocatePages = f_alloc; bs.FreePages = f_free; bs.GetMemoryMap = f_mapa;
    bs.CreateEvent = f_create; bs.SetTimer = f_timer; bs.WaitForEvent = f_wait; bs.CloseEvent = f_close;
    bs.SetWatchdogTimer = f_watchdog;
    wy.OutputString = f_out; wy.QueryMode = f_query; wy.SetAttribute = f_attr; wy.ClearScreen = f_clear;
    wy.SetCursorPosition = f_pos; wy.EnableCursor = f_kursor; wy.Mode = &tryb_tekstu;
    tryb_tekstu.CursorVisible = 1;
    we.ReadKeyStroke = f_klawisz; we.WaitForKey = &we;
    obraz.ImageBase = reinterpret_cast<void*>(uintptr_t(0x7000000));
    obraz.ImageSize = 0x50000;
    info = {0, s, w, GOP_FORMAT_BGRX, {}, krok};
    tryb = {4, 2, &info, sizeof(info), FB, UINT64(krok) * w * 4};
    for (auto& g : gop) g.Mode = &tryb;
    F = this;
}
ZadanieEkranu Firmware::zadanie(uint32_t ms, uint32_t mw) { return ZadanieEkranu{&bs, &obraz, &dostep, bity, ms, mw}; }

const char* const NAZWY[] = {"Uruchom Bursztyn OS", "Instalator Bursztyn OS", "Uruchom ponownie"};
OpisMenu opis(uint32_t n = 3, uint32_t domyslna = 0, uint32_t limit = 3) {
    static std::vector<std::string> wiele;
    if (wiele.empty()) for (int i = 0; i < 16; ++i) wiele.push_back("Wpis konfiguracji numer " + std::to_string(i + 1));
    OpisMenu o{};
    for (uint32_t i = 0; i < n; ++i) o.nazwy[i] = n == 3 ? NAZWY[i] : wiele[i].c_str();
    o.liczba = n; o.domyslna = domyslna; o.limit_czasu_s = limit;
    return o;
}
WynikMenu graj(Firmware& f, const OpisMenu& o, EkranGraficzny* e) {
    F = &f;
    LogSzeregowy log;
    return menu_rozruchu(&f.bs, &f.wy, &f.we, o, false, log, e);
}
bool w_tekscie(const Firmware& f, const char16_t* t) { return f.tekst.find(t) != std::u16string::npos; }

// Bursztynowy znacznik przy lewej krawedzi pozycji: numer podswietlonej pozycji albo -1.
int podswietlona(const Bufor& b, const PlanGrafiki& p) {
    int w = -1;
    for (uint32_t i = 0; i < p.widoczne; ++i) {
        const uint32_t y = uint32_t(p.y_panel) + i * p.krok_pozycji + 2;
        if (b.px(uint32_t(p.x_panel) + 2, y) == BURSZTYN) { if (w >= 0) return -1; w = int(i); }
    }
    return w;
}

// ---- Testy ---------------------------------------------------------------------------------------------------------
void test_plotno() {
    std::printf("[test] plotno: przycinanie zgodne z obrazem odniesienia, brak zapisow poza ekranem\n");
    std::mt19937 los(20261224);
    auto r = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(los); };
    const char16_t T[] = u"Zażółć gęślą jaźń ŻÓŁW „1–2” …";
    const uint32_t n = uint32_t(std::char_traits<char16_t>::length(T));
    for (int k = 0; k < 500; ++k) {
        const uint32_t s = uint32_t(r(1, 90)), w = uint32_t(r(1, 70)), kr = s + uint32_t(r(0, 9));
        Bufor maly(s, w, kr);
        constexpr int M = 260;
        Bufor duzy(s + 2 * M, w + 2 * M, s + 2 * M);
        Plotno pm = maly.plotno(), pd = duzy.plotno();
        rysuj_prostokat(pm, 0, 0, int32_t(s), int32_t(w), TLO);
        rysuj_prostokat(pd, 0, 0, int32_t(duzy.szer), int32_t(duzy.wys), TLO);
        const int x = r(-200, int(s) + 20), y = r(-150, int(w) + 60), a = r(0, 150), b = r(0, 150);
        const uint32_t skala = uint32_t(r(1, 4)), od = uint32_t(r(0, int(n) - 1));
        const int co = k % 3;
        g_opis = "plotno " + std::to_string(k);
        for (int i = 0; i < 2; ++i) {
            const Plotno& p = i ? pd : pm;
            const int dx = i ? M : 0;
            if (co == 0) rysuj_prostokat(p, x + dx, y + dx, a, b, 0x123456);
            if (co == 1) rysuj_tekst(p, zasoby::SREDNIA, skala, x + dx, y + dx, T + od, 1, 0xFFFFFF, TLO);
            if (co == 2) rysuj_maske(p, zasoby::LOGO, x + dx, y + dx, uint32_t(a), BURSZTYN, TLO);
        }
        SPRAWDZ(maly.straz() && duzy.straz());
        bool zgodne = true;
        for (uint32_t py = 0; py < w; ++py)
            for (uint32_t px = 0; px < s; ++px) zgodne &= maly.px(px, py) == duzy.px(px + M, py + M);
        SPRAWDZ(zgodne);
    }
    g_opis = "wspolrzedne skrajne";
    Bufor m(40, 30, 41);
    const Plotno p = m.plotno();
    for (int32_t x : {INT32_MIN, -1, 0, 39, 40, INT32_MAX})
        for (int32_t y : {INT32_MIN, -1, 0, 29, 30, INT32_MAX}) {
            rysuj_prostokat(p, x, y, INT32_MAX, INT32_MAX, 1);
            rysuj_prostokat(p, x, y, -5, INT32_MIN, 2);
            rysuj_tekst(p, zasoby::MALA, 4, x, y, T, n, 3, 4);
            rysuj_maske(p, zasoby::LOGO, x, y, UINT32_MAX, 5, 6);
        }
    rysuj_prostokat(p, INT32_MIN, INT32_MIN, INT32_MAX, INT32_MAX, 7);
    SPRAWDZ(m.straz());
}

void test_zasoby() {
    std::printf("[test] zasoby: granice masek, polskie znaki, logo\n");
    g_opis = "zasoby";
    SPRAWDZ(zasoby_grafiki_poprawne());
    for (const Czcionka* c : {&zasoby::MALA, &zasoby::SREDNIA})
        for (char16_t z : std::u16string(u"ĄĆĘŁŃÓŚŹŻąćęłńóśźż–—„”…")) SPRAWDZ(znajdz_glif(*c, z) != nullptr);
    for (char16_t s : {u'\u2191', u'\u2193', u'·'}) SPRAWDZ(znajdz_glif(zasoby::MALA, s) != nullptr);
    for (const char* t : {TYTUL_MENU, "Rozruch przerwany"})
        for (; *t; ++t) SPRAWDZ(znajdz_glif(zasoby::DUZA, char16_t(*t)) != nullptr);
    // Znaki polskie roznia sie od liter podstawowych, a znak spoza czcionki to '?'.
    auto rys = [](const char16_t* t) { Bufor b(60, 50, 60); rysuj_prostokat(b.plotno(), 0, 0, 60, 50, 0);
        rysuj_tekst(b.plotno(), zasoby::SREDNIA, 1, 10, 35, t, 1, 0xFFFFFF, 0); return b.obraz(); };
    const char16_t* const pary[][2] = {{u"ą", u"a"}, {u"ć", u"c"}, {u"ę", u"e"}, {u"ł", u"l"}, {u"ń", u"n"}, {u"ó", u"o"}, {u"ś", u"s"}, {u"ź", u"z"}, {u"ż", u"ź"}, {u"Ł", u"L"}, {u"Ż", u"Ź"}};
    for (const auto& x : pary) SPRAWDZ(rys(x[0]) != rys(x[1]));
    SPRAWDZ(rys(u"\u0416") == rys(u"?") && rys(u"\uFFFF") == rys(u"?"));
    // Uszkodzona czcionka jest odrzucana.
    Czcionka z = zasoby::MALA;
    z.rozmiar -= 1; SPRAWDZ(!czcionka_poprawna(z));
    z = zasoby::MALA; z.liczba = 5; SPRAWDZ(!czcionka_poprawna(z));             // bez '?'
    z = zasoby::MALA; z.liczba = 0; SPRAWDZ(!czcionka_poprawna(z));
    std::vector<uint16_t> zle(zasoby::MALA.znaki, zasoby::MALA.znaki + zasoby::MALA.liczba); zle[7] = zle[6];
    z = zasoby::MALA; z.znaki = zle.data(); SPRAWDZ(!czcionka_poprawna(z));
    std::vector<Glif> g(zasoby::MALA.glify, zasoby::MALA.glify + zasoby::MALA.liczba); g[50].poczatek = UINT32_MAX;
    z = zasoby::MALA; z.glify = g.data(); SPRAWDZ(!czcionka_poprawna(z));
}

void test_uklad() {
    std::printf("[test] uklad: wymiary ekranu, liczba pozycji, brak nakladania\n");
    std::vector<std::pair<uint32_t, uint32_t>> w{{800, 600}, {1024, 768}, {1280, 720}, {1280, 800}, {1366, 768}, {1920, 1080}, {2560, 1440}, {3840, 2160}, {7680, 4320}, {480, 360}, {16384, 360}, {480, 16384}, {16384, 16384}, {1080, 1920}};
    for (uint32_t s = 480; s < 2100; s += 131) for (uint32_t h = 360; h < 1700; h += 97) w.push_back({s, h});
    for (auto [s, h] : w)
        for (uint32_t n : {1u, 2u, 3u, 5u, 9u, 16u})
            for (uint32_t d : {50u, 300u, 1500u, UINT32_MAX}) {
                g_opis = std::to_string(s) + "x" + std::to_string(h) + " n=" + std::to_string(n);
                const uint32_t mala = d == UINT32_MAX ? d : d * 3 / 4;
                const PlanGrafiki p = zaplanuj_grafike(s, h, n, d, mala);
                SPRAWDZ(p.ok);
                if (!p.ok) continue;
                const int k = int(p.skala);
                SPRAWDZ(k >= 1 && k <= 4 && p.widoczne >= 1 && p.widoczne <= n && p.y_logo >= 20 * k);
                SPRAWDZ(p.y_logo + int(p.wys_logo) <= p.y_tytul - 28 * k && p.y_tytul + 9 * k < p.y_panel);
                const int dol = p.y_panel + int((p.widoczne - 1) * p.krok_pozycji + p.wys_pozycji);
                SPRAWDZ(dol < p.y_start - 18 * k && p.y_start + 6 * k <= p.y_pomoc - 17 * k && p.y_pomoc + 5 * k < p.y_stopka - 17 * k);
                SPRAWDZ(p.y_stopka + 5 * k <= int(h) && p.wys_pozycji < p.krok_pozycji);
                SPRAWDZ(p.x_panel >= 20 * k && p.x_panel + int(p.szer_panel) + 12 * k <= int(s));
                // Blok na osi ekranu: numer + najszersza nazwa w srodku, tlo zaznaczenia po rowno z obu stron.
                const int tresc = 30 * k + int(p.szer_nazwy), prawy = p.x_panel + int(p.szer_panel) - p.x_tresc - tresc;
                SPRAWDZ(p.x_tresc - p.x_panel == 24 * k && prawy == 24 * k);
                const int skos = 2 * p.x_tresc + tresc - int(s);
                SPRAWDZ(skos >= -1 && skos <= 0);
                const uint32_t nazwa = p.mala_pozycja ? mala : d;
                SPRAWDZ(p.szer_nazwy == uint64_t(nazwa) * p.skala || (p.szer_nazwy < uint64_t(nazwa) * p.skala && p.x_panel <= 20 * k + 1));
            }
    g_opis = "odmowy";
    SPRAWDZ(!zaplanuj_grafike(479, 600, 3, 100, 75).ok && !zaplanuj_grafike(800, 359, 3, 100, 75).ok && !zaplanuj_grafike(0, 0, 3, 0, 0).ok);
    SPRAWDZ(!zaplanuj_grafike(16385, 800, 3, 100, 75).ok && !zaplanuj_grafike(800, 600, 0, 1, 1).ok && !zaplanuj_grafike(800, 600, 17, 1, 1).ok);
    SPRAWDZ(zaplanuj_grafike(1280, 800, 3, 260, 195).wys_logo == 124 && zaplanuj_grafike(3840, 2160, 3, 260, 195).skala == 3);
}

void test_otwarcie() {
    std::printf("[test] walidacja GOP i bufora ramki: kazda watpliwosc = tekst, bez zapisu do pamieci\n");
    using B = BladEkranu;
    struct P { const char* opis; B b; std::function<void(Firmware&)> psuj; };
    const P t[] = {
        {"poprawny BGRX", B::Brak, [](Firmware&) {}},
        {"PixelBitMask XRGB", B::Brak, [](Firmware& f) { f.info.PixelFormat = GOP_FORMAT_MASKA; f.info.PixelInformation = {0xFF0000, 0xFF00, 0xFF, 0xFF000000}; }},
        {"sprzetowy obok wirtualnego", B::Brak, [](Firmware& f) { f.wirtualne = 1; f.gop[0].Mode = nullptr; }},
        {"jedyny wirtualny", B::Brak, [](Firmware& f) { f.sprzetowe = 0; f.wirtualne = 1; }},
        {"bufor w MMIO z mapy", B::Brak, [](Firmware& f) { f.mapa.push_back({11, FB, 0x4000}); }},
        {"brak GOP", B::BrakGop, [](Firmware& f) { f.sprzetowe = 0; }},
        {"brak LocateHandleBuffer", B::BrakUslug, [](Firmware& f) { f.bs.LocateHandleBuffer = nullptr; }},
        {"dwa ekrany", B::WieleEkranow, [](Firmware& f) { f.sprzetowe = 2; }},
        {"dwa wirtualne", B::WieleEkranow, [](Firmware& f) { f.sprzetowe = 0; f.wirtualne = 2; }},
        {"Mode NULL", B::ZlyTryb, [](Firmware& f) { f.gop[0].Mode = nullptr; }},
        {"Info NULL", B::ZlyTryb, [](Firmware& f) { f.tryb.Info = nullptr; }},
        {"SizeOfInfo", B::ZlyTryb, [](Firmware& f) { f.tryb.SizeOfInfo -= 1; }},
        {"Mode >= MaxMode", B::ZlyTryb, [](Firmware& f) { f.tryb.Mode = 4; }},
        {"RGBX", B::Bufor, [](Firmware& f) { f.info.PixelFormat = GOP_FORMAT_RGBX; }},
        {"BltOnly", B::Bufor, [](Firmware& f) { f.info.PixelFormat = GOP_FORMAT_BLT; }},
        {"maski obce", B::Bufor, [](Firmware& f) { f.info.PixelFormat = GOP_FORMAT_MASKA; f.info.PixelInformation = {0xFF, 0xFF00, 0xFF0000, 0}; }},
        {"wymiar 0", B::Bufor, [](Firmware& f) { f.info.HorizontalResolution = 0; }},
        {"wymiar ogromny", B::Bufor, [](Firmware& f) { f.info.VerticalResolution = 0xFFFFFFFF; }},
        {"pitch < szerokosc", B::Bufor, [](Firmware& f) { f.info.PixelsPerScanLine = f.info.HorizontalResolution - 1; }},
        {"bufor za maly", B::Bufor, [](Firmware& f) { f.tryb.FrameBufferSize -= 4; }},
        {"adres 0", B::Bufor, [](Firmware& f) { f.tryb.FrameBufferBase = 0; }},
        {"adres ponad MAXPHYADDR", B::Bufor, [](Firmware& f) { f.bity = 31; }},
        {"przepelnienie adresu", B::Bufor, [](Firmware& f) { f.tryb.FrameBufferBase = ~0ull - 0xFFF; }},
        {"adres niewyrownany", B::NiewyrownanyAdres, [](Firmware& f) { f.tryb.FrameBufferBase = FB + 2; }},
        {"pamiec operacyjna", B::KolizjaPamieci, [](Firmware& f) { f.mapa.push_back({7, FB + 0x100000, 1}); }},
        {"ostatnia strona w RAM", B::KolizjaPamieci, [](Firmware& f) { f.mapa.push_back({4, (FB + f.tryb.FrameBufferSize - 1) & ~0xFFFull, 1}); }},
        {"obraz BRB", B::KolizjaPamieci, [](Firmware& f) { f.obraz.ImageBase = reinterpret_cast<void*>(uintptr_t(FB + 0x1000)); }},
        {"brak mapy", B::MapaPamieci, [](Firmware& f) { f.st_mapa = EFI_DEVICE_ERROR; }},
        {"brak dostepu", B::BrakDostepu, [](Firmware& f) { f.brak_dostepu = true; }},
    };
    for (const P& p : t) {
        g_opis = p.opis;
        Firmware f(1024, 768, 1040);
        p.psuj(f);
        EkranGraficzny e;
        LogSzeregowy log;
        const BladEkranu b = e.otworz(f.zadanie(), log);
        SPRAWDZ(b == p.b && e.aktywny() == (p.b == B::Brak));
        SPRAWDZ(f.pule == 0 && f.strony == 0);
        SPRAWDZ(std::strlen(opis_bledu_ekranu(b)) > 3);
        SPRAWDZ(std::all_of(f.b.d.begin(), f.b.d.end(), [](uint32_t v) { return v == STRAZ; }));   // otwarcie nic nie rysuje
        // Menu z odrzuconym ekranem dziala jak tekstowe.
        f.klawisze = {DOL, ENTER};
        const WynikMenu w = graj(f, opis(), &e);
        SPRAWDZ(w.wybor == 1 && w.grafika == (p.b == B::Brak) && w_tekscie(f, u"BURSZTYN OS") == (p.b != B::Brak));
    }
    g_opis = "prog auto";
    for (auto [s, h, ok] : {std::tuple{800u, 600u, true}, {799u, 600u, false}, {800u, 599u, false}}) {
        Firmware f(s, h, s);
        EkranGraficzny e;
        LogSzeregowy log;
        SPRAWDZ((e.otworz(f.zadanie(EKRAN_AUTO_SZER, EKRAN_AUTO_WYS), log) == B::Brak) == ok);
    }
}

void test_menu() {
    std::printf("[test] menu: podswietlenie, odliczanie, rysowanie przyrostowe zgodne z pelnym\n");
    struct R { uint32_t s, w, k; };
    for (R r : {R{480, 360, 480}, R{640, 480, 640}, R{800, 600, 832}, R{1024, 768, 1024}, R{1280, 800, 1280}, R{1366, 768, 1376}, R{1920, 1080, 1920}, R{2560, 1440, 2560}, R{1080, 1920, 1088}})
        for (uint32_t n : {3u, 16u}) {
            g_opis = std::to_string(r.s) + "x" + std::to_string(r.w) + " n=" + std::to_string(n);
            Firmware f(r.s, r.w, r.k);
            EkranGraficzny e;
            LogSzeregowy log;
            SPRAWDZ(e.otworz(f.zadanie(), log) == BladEkranu::Brak);
            f.klawisze = {TAKT, DOL, DOL, GORA, GORA, GORA, GORA, ENTER};
            const uint32_t kolej[] = {0, 0, 1, 2, 1, 0, n - 1, n - 2};
            std::vector<uint32_t> pierwszy;
            bool brzegi = true;
            const OpisMenu o = opis(n);
            f.przy_wait = [&](int i) {
                if (i == 0) pierwszy = f.b.obraz();
                if (i == 1) SPRAWDZ(f.b.obraz() != pierwszy);                       // odliczanie widoczne na zywo
                const PlanGrafiki& p = e.plan();
                const int pod = podswietlona(f.b, p);
                SPRAWDZ(pod >= 0 && (p.widoczne < n || uint32_t(pod) == kolej[i]));
                for (uint32_t y = 0; y < r.w; ++y) brzegi &= f.b.px(0, y) == TLO && f.b.px(r.s - 1, y) == TLO;
                // Ten sam stan narysowany od zera daje ten sam obraz.
                const StanMenu s{o, kolej[i], i == 0 ? 3u : 2u, i > 1};
                const auto przyrostowy = f.b.obraz();
                if (p.widoczne == n) { SPRAWDZ(e.menu(s) && f.b.obraz() == przyrostowy); }
            };
            const WynikMenu w = graj(f, o, &e);
            SPRAWDZ(w.grafika && w.wybor == n - 2 && w.przyczyna == PrzyczynaWyboru::Enter && w.watchdog_uzbrojony);
            SPRAWDZ(brzegi && f.b.straz() && f.tekst.empty() && w.kursor_ukryty);
            SPRAWDZ((f.watchdog == std::vector<UINTN>{0, MENU_WATCHDOG_S}));
            SPRAWDZ(e.uruchamianie(RodzajWpisu::System, "Wpis") && f.b.straz());
        }
    {
        g_opis = "odliczanie = termin startu";
        Firmware f(1280, 800, 1280);
        EkranGraficzny e;
        LogSzeregowy log;
        (void)e.otworz(f.zadanie(), log);
        std::vector<std::vector<uint32_t>> klatki;
        f.przy_wait = [&](int) { klatki.push_back(f.b.obraz()); };
        const WynikMenu w = graj(f, opis(3, 1, 10), &e);
        SPRAWDZ(w.wybor == 1 && w.przyczyna == PrzyczynaWyboru::LimitCzasu && f.waity == 10 && klatki.size() == 10);
        for (size_t i = 1; i < klatki.size(); ++i) SPRAWDZ(klatki[i] != klatki[i - 1]);
        SPRAWDZ(f.watchdog.empty() && !w.watchdog_uzbrojony);
    }
    {
        g_opis = "dluga nazwa";
        std::string d;
        for (int i = 0; i < 64; ++i) d += "Ż";
        OpisMenu o = opis();
        o.nazwy[0] = d.c_str();
        for (uint32_t s : {480u, 800u, 1280u}) {
            Firmware f(s, 600, s);
            EkranGraficzny e;
            LogSzeregowy log;
            (void)e.otworz(f.zadanie(), log);
            f.przy_wait = [&](int) {
                const PlanGrafiki& p = e.plan();
                bool czyste = true;                                                 // prawy margines pozycji bez liter
                for (uint32_t y = 0; y < p.wys_pozycji; ++y)
                    for (uint32_t x = p.szer_panel - 22; x < p.szer_panel; ++x)
                        czyste &= f.b.px(uint32_t(p.x_panel) + x, uint32_t(p.y_panel) + y) == WYBOR;
                SPRAWDZ(czyste);
            };
            f.klawisze = {ENTER};
            SPRAWDZ(graj(f, o, &e).grafika && f.b.straz());
        }
    }
}

void test_zgodnosc_widokow() {
    std::printf("[test] te same klawisze = ten sam wynik w tekscie i w grafice\n");
    std::mt19937 los(7);
    const EFI_INPUT_KEY K[] = {DOL, GORA, TAKT, ENTER, {0, u'2'}, {0, u'9'}, {0, u'x'}, {0, 0x1B}, {0x17, 0}, DOL, GORA, TAKT};
    for (int k = 0; k < 150; ++k) {
        g_opis = "sekwencja " + std::to_string(k);
        std::vector<EFI_INPUT_KEY> s;
        for (int i = int(los() % 14); i > 0; --i) s.push_back(K[los() % 12]);
        const OpisMenu o = opis(k % 2 ? 3 : 7, uint32_t(k % 3), 1 + uint32_t(k % 6));
        Firmware t(640, 480, 640), g(640, 480, 640);
        t.klawisze = g.klawisze = s;
        const WynikMenu a = graj(t, o, nullptr);
        EkranGraficzny e;
        LogSzeregowy log;
        F = &g;
        (void)e.otworz(g.zadanie(), log);
        const WynikMenu b = graj(g, o, &e);
        SPRAWDZ(a.wybor == b.wybor && a.przyczyna == b.przyczyna && a.nawigacja == b.nawigacja && t.waity == g.waity);
        SPRAWDZ(t.watchdog == g.watchdog && !a.grafika && b.grafika);
    }
}

void test_przejscie_na_tekst() {
    std::printf("[test] awaria grafiki w trakcie: tekst przejmuje pozycje, czas i zatrzymanie\n");
    struct P { const char* opis; std::function<void(Firmware&)> psuj; bool czern; };
    const P t[] = {
        {"rozdzielczosc", [](Firmware& f) { f.info.HorizontalResolution = 800; }, false},
        {"wysokosc", [](Firmware& f) { f.info.VerticalResolution = 600; }, false},
        {"numer trybu", [](Firmware& f) { f.tryb.Mode = 1; }, false},
        {"adres", [](Firmware& f) { f.tryb.FrameBufferBase += 0x1000; }, false},
        {"rozmiar", [](Firmware& f) { f.tryb.FrameBufferSize -= 4096; }, false},
        {"pitch", [](Firmware& f) { f.info.PixelsPerScanLine += 8; }, false},
        {"format", [](Firmware& f) { f.info.PixelFormat = GOP_FORMAT_BLT; }, false},
        {"Info NULL", [](Firmware& f) { f.tryb.Info = nullptr; }, false},
        {"Mode NULL", [](Firmware& f) { f.gop[0].Mode = nullptr; }, false},
    };
    for (const P& p : t)
        for (int kiedy = 0; kiedy < 4; ++kiedy) {
            g_opis = std::string(p.opis) + " przy " + std::to_string(kiedy);
            Firmware f(1024, 768, 1024);
            EkranGraficzny e;
            LogSzeregowy log;
            (void)e.otworz(f.zadanie(), log);
            std::vector<uint32_t> przed;
            f.przy_wait = [&](int i) { if (i == kiedy) { p.psuj(f); przed = f.b.obraz(); } };
            // 0, 1: takty; 2, 3: strzalki
            f.klawisze = {TAKT, TAKT, DOL, DOL};
            if (kiedy < 2) f.klawisze.resize(size_t(kiedy) + 1);                      // potem juz tylko limit czasu
            else f.klawisze.push_back(ENTER);
            std::u16string po;
            auto stary = f.przy_wait;
            f.przy_wait = [&](int i) { stary(i); if (i == kiedy + 1) po = f.tekst; };
            const WynikMenu w = graj(f, opis(3, 0, 5), &e);
            SPRAWDZ(!w.grafika && !e.aktywny() && f.tryb_tekstu.CursorVisible && f.b.straz());
            SPRAWDZ(f.b.obraz() == przed);                                            // po zmianie trybu ani jednego zapisu
            if (kiedy < 2) {
                SPRAWDZ(w.wybor == 0 && w.przyczyna == PrzyczynaWyboru::LimitCzasu && f.waity == 5);
                SPRAWDZ(po.find(kiedy == 0 ? u"Start za 4 s" : u"Start za 3 s") != std::u16string::npos);   // pozostaly, nie pelny czas
            } else {
                SPRAWDZ(w.wybor == 2 && w.przyczyna == PrzyczynaWyboru::Enter && po.rfind(u"Start za") == std::u16string::npos);
                SPRAWDZ(po.find(kiedy == 2 ? u">   2  Instalator" : u">   3  Uruchom ponownie") != std::u16string::npos);
            }
        }
    g_opis = "zamkniecie czerni ekran";
    Firmware f(640, 480, 650);
    EkranGraficzny e;
    LogSzeregowy log;
    (void)e.otworz(f.zadanie(), log);
    const OpisMenu o = opis();
    SPRAWDZ(e.menu(StanMenu{o, 0, 3, false}));
    e.zamknij();
    const auto ob = f.b.obraz();
    SPRAWDZ(std::all_of(ob.begin(), ob.end(), [](uint32_t v) { return v == 0; }) && f.b.straz());
    SPRAWDZ(!e.menu(StanMenu{o, 0, 3, false}) && !e.start(StanMenu{o, 0, 3, false}) && !e.uruchamianie(RodzajWpisu::System, "x"));
}

const char* const LINIE_BLEDU[] = {"Błąd nośnika ISO (BRB-E1003): nie znaleziono nośnika rozruchowego",
                                   "Nośnik startowy jest niedostępny, uszkodzony albo nieobsługiwany.", "Jądro nie zostało uruchomione.", "",
                                   "Naciśnij dowolny klawisz, aby powrócić do oprogramowania układowego."};
void test_blad() {
    std::printf("[test] ekran bledu: zawijanie, limity, ponowne rysowanie\n");
    std::string dluga = "BRB-E9999 ";
    for (int i = 0; i < 150; ++i) dluga += "W";
    const char* zle[EKRAN_MAKS_LINII];
    for (auto& z : zle) z = dluga.c_str();
    for (auto [s, h] : {std::pair{480u, 360u}, {800u, 600u}, {1280u, 800u}, {1920u, 1080u}, {2560u, 1440u}}) {
        g_opis = "blad " + std::to_string(s);
        Firmware f(s, h, s + 16);
        EkranGraficzny e;
        LogSzeregowy log;
        (void)e.otworz(f.zadanie(), log);
        SPRAWDZ(!e.blad(LINIE_BLEDU, 5));                                             // bez planu menu: odmowa
        const OpisMenu o = opis();
        (void)e.menu(StanMenu{o, 0, 3, false});
        SPRAWDZ(e.blad(LINIE_BLEDU, 5) && f.b.straz());
        bool brzegi = true;
        for (uint32_t y = 0; y < h; ++y) brzegi &= f.b.px(1, y) == TLO && f.b.px(s - 2, y) == TLO;
        SPRAWDZ(brzegi);
        SPRAWDZ(!e.blad(LINIE_BLEDU, 0) && !e.blad(zle, EKRAN_MAKS_LINII + 1));
        // Komplet najdluzszych linii: miesci sie albo odmowa (wtedy tekst), nigdy uciecie.
        SPRAWDZ(e.blad(zle, EKRAN_MAKS_LINII) == (s == 1920u) && f.b.straz());
        f.tryb.Mode = 0;
        SPRAWDZ(!e.blad(LINIE_BLEDU, 5));
    }
}

// ---- Tresc ekranu: kazdy wiersz porownany piksel w piksel z oczekiwanym napisem ------------------------------------
struct Czesc { const char16_t* t; uint32_t kolor; };
uint32_t dl(const char16_t* t) { return uint32_t(std::char_traits<char16_t>::length(t)); }

// Caly pas ekranu wokol linii bazowej zawiera wylacznie podane czesci (x < 0: razem wysrodkowane) - zadnego innego znaku.
bool wiersz(const Bufor& b, const Czcionka& c, uint32_t k, int32_t baza, const std::vector<Czesc>& cz) {
    const int32_t gora = c.gora * int32_t(k), wys = gora + c.dol * int32_t(k);
    Bufor w(b.szer, uint32_t(wys), b.szer);
    rysuj_prostokat(w.plotno(), 0, 0, int32_t(b.szer), wys, TLO);
    uint32_t szer = 0;
    for (const Czesc& x : cz) szer += szerokosc_tekstu(c, k, x.t, dl(x.t));
    int32_t x = (int32_t(b.szer) - int32_t(szer)) / 2;
    for (const Czesc& s : cz) x += int32_t(rysuj_tekst(w.plotno(), c, k, x, gora, s.t, dl(s.t), s.kolor, TLO));
    for (int32_t y = 0; y < wys; ++y)
        for (uint32_t px = 0; px < b.szer; ++px)
            if (b.px(px, uint32_t(baza - gora + y)) != w.px(px, uint32_t(y))) return false;
    return true;
}
// Pozycja menu: tlo, znacznik, cyfra i nazwa od wspolnej lewej krawedzi; poza nia puste tlo ekranu.
bool pozycja_ok(const Bufor& b, const PlanGrafiki& p, uint32_t i, const char16_t* nazwa, bool wybrana) {
    const uint32_t k = p.skala, tlo = wybrana ? WYBOR : TLO;
    const Czcionka& c = p.mala_pozycja ? zasoby::MALA : zasoby::SREDNIA;
    const int32_t baza = int32_t((p.mala_pozycja ? 22 : 31) * k);
    Bufor w(b.szer, p.wys_pozycji, b.szer);
    const Plotno r = w.plotno();
    rysuj_prostokat(r, 0, 0, int32_t(b.szer), int32_t(p.wys_pozycji), TLO);
    rysuj_prostokat(r, p.x_panel, 0, int32_t(p.szer_panel), int32_t(p.wys_pozycji), tlo);
    if (wybrana) rysuj_prostokat(r, p.x_panel, 0, int32_t(3 * k), int32_t(p.wys_pozycji), BURSZTYN);
    const char16_t cyfra = char16_t(u'1' + i);
    rysuj_tekst(r, c, k, p.x_tresc, baza, &cyfra, 1, SZARY, tlo);
    rysuj_tekst(r, c, k, p.x_tresc + int32_t(30 * k), baza, nazwa, dl(nazwa), wybrana ? BIEL : TEKST, tlo);
    for (uint32_t y = 0; y < p.wys_pozycji; ++y)
        for (uint32_t x = 0; x < b.szer; ++x)
            if (b.px(x, uint32_t(p.y_panel) + i * p.krok_pozycji + y) != w.px(x, y)) return false;
    return true;
}
double kontrast(uint32_t a, uint32_t b) {
    auto l = [](uint32_t v) {
        double s = 0;
        const double wagi[] = {0.0722, 0.7152, 0.2126};
        for (int i = 0; i < 3; ++i) {
            const double x = double(v >> (8 * i) & 255) / 255;
            s += wagi[i] * (x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4));
        }
        return s + 0.05;
    };
    return l(a) > l(b) ? l(a) / l(b) : l(b) / l(a);
}

void test_tresc() {
    std::printf("[test] tresc: naglowek, pozycje, odliczanie, klawisze, stopka i ekran startu znak po znaku\n");
    const char16_t* const N[] = {u"Uruchom Bursztyn OS", u"Instalator Bursztyn OS", u"Uruchom ponownie"};
    const std::vector<Czesc> pomoc{{u"↑ ↓", TEKST}, {u"  Wybierz", SZARY}, {u"      Enter", TEKST}, {u"  Uruchom", SZARY}};
    std::string wersja = "BPR " + std::to_string(BRB_WERSJA_GLOWNA) + "." + std::to_string(BRB_WERSJA_POBOCZNA) + "." + std::to_string(BRB_WERSJA_POPRAWKA);
    std::u16string stopka(wersja.begin(), wersja.end());
    stopka += u" · UEFI";
    for (auto [s, h] : {std::pair{480u, 360u}, {640u, 480u}, {800u, 600u}, {1024u, 768u}, {1280u, 720u}, {1280u, 800u}, {1366u, 768u}, {1920u, 1080u}, {2560u, 1440u}, {3840u, 2160u}, {1080u, 1920u}}) {
        g_opis = "tresc " + std::to_string(s) + "x" + std::to_string(h);
        Firmware f(s, h, s + 8);
        EkranGraficzny e;
        LogSzeregowy log;
        (void)e.otworz(f.zadanie(), log);
        const OpisMenu o = opis(3, 0, 12);
        f.klawisze = {TAKT, TAKT, TAKT, DOL, DOL, ENTER};
        const char16_t* const START[] = {u"Start za 12 s", u"Start za 11 s", u"Start za 10 s", u"Start za 9 s", u"", u""};
        const uint32_t wybrana[] = {0, 0, 0, 0, 1, 2};
        f.przy_wait = [&](int i) {
            const PlanGrafiki& p = e.plan();
            const uint32_t k = p.skala;
            SPRAWDZ(wiersz(f.b, zasoby::DUZA, k, p.y_tytul, {{u"BURSZTYN OS", BIEL}}));
            SPRAWDZ(wiersz(f.b, zasoby::MALA, k, p.y_start, {{START[i], TEKST}}));
            SPRAWDZ(wiersz(f.b, zasoby::MALA, k, p.y_pomoc, pomoc));
            SPRAWDZ(wiersz(f.b, zasoby::MALA, k, p.y_stopka, {{stopka.c_str(), CICHY}}));
            for (uint32_t n = 0; n < 3; ++n) SPRAWDZ(pozycja_ok(f.b, p, n, N[n], n == wybrana[i]));
            // Widoczne piksele listy (bez tla i znacznika) maja srodek na osi ekranu.
            uint32_t lewy = s, prawy = 0;
            for (uint32_t y = uint32_t(p.y_panel); y < uint32_t(p.y_panel) + 2 * p.krok_pozycji + p.wys_pozycji; ++y)
                for (uint32_t x = 0; x < s; ++x) {
                    const uint32_t v = f.b.px(x, y);
                    if (v != TLO && v != WYBOR && v != BURSZTYN) { lewy = std::min(lewy, x); prawy = std::max(prawy, x + 1); }
                }
            SPRAWDZ(std::abs(int(lewy + prawy) - int(s)) <= int(6 * k));
            // Miedzy tytulem a lista nie ma juz podtytulu.
            bool puste = true;
            for (uint32_t y = uint32_t(p.y_tytul) + 9 * k; y < uint32_t(p.y_panel); ++y)
                for (uint32_t x = 0; x < s; ++x) puste &= f.b.px(x, y) == TLO;
            SPRAWDZ(puste);
        };
        const WynikMenu w = graj(f, o, &e);
        SPRAWDZ(w.wybor == 2 && f.waity == 6);
        struct S { RodzajWpisu r; const char* nazwa; const char16_t* oczekiwany; };
        const S starty[] = {{RodzajWpisu::System, "Uruchom Bursztyn OS", u"Uruchamianie Bursztyn OS…"},
                            {RodzajWpisu::Instalator, "Instalator Bursztyn OS", u"Uruchamianie instalatora…"},
                            {RodzajWpisu::Diagnostyczny, "Żółw testowy", u"Uruchamianie Żółw testowy…"},
                            {RodzajWpisu::System, "Uruchom ", u"Uruchamianie Uruchom …"},
                            {RodzajWpisu::System, "Uruch", u"Uruchamianie Uruch…"},
                            {RodzajWpisu::System, "", u"Uruchamianie …"},
                            {RodzajWpisu::UruchomPonownie, "Uruchom ponownie", u"Ponowne uruchamianie…"},
                            {RodzajWpisu::Wylacz, "Wyłącz", u"Wyłączanie…"}};
        for (const S& x : starty) {
            SPRAWDZ(e.uruchamianie(x.r, x.nazwa));
            const PlanGrafiki& p = e.plan();
            SPRAWDZ(wiersz(f.b, zasoby::DUZA, p.skala, p.y_tytul, {{u"BURSZTYN OS", BIEL}}));
            SPRAWDZ(wiersz(f.b, zasoby::SREDNIA, p.skala, p.y_panel + int32_t(31 * p.skala), {{x.oczekiwany, TEKST}}));
            SPRAWDZ(wiersz(f.b, zasoby::MALA, p.skala, p.y_stopka, {{stopka.c_str(), CICHY}}));
        }
        SPRAWDZ(f.b.straz());
    }
    g_opis = "kontrast";
    for (uint32_t k : {BIEL, TEKST, SZARY, CICHY, BURSZTYN}) SPRAWDZ(kontrast(k, TLO) >= 4.5);
    for (uint32_t k : {BIEL, SZARY, BURSZTYN}) SPRAWDZ(kontrast(k, WYBOR) >= 4.5);
}

// ---- Ten sam przebieg w kodzie zrodlowym i w produkcyjnym obrazie EFI ----------------------------------------------
struct Kod {   // funkcje BRB: skompilowane z testem albo z obrazu .efi (ta sama konwencja wywolan)
    BladEkranu (*otworz)(EkranGraficzny*, const ZadanieEkranu&, LogSzeregowy&);
    WynikMenu (*menu)(EFI_BOOT_SERVICES*, EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*, EFI_SIMPLE_TEXT_INPUT_PROTOCOL*, const OpisMenu&, bool, LogSzeregowy&, EkranGraficzny*);
    bool (*uruchamianie)(EkranGraficzny*, RodzajWpisu, const char*);
    bool (*blad)(EkranGraficzny*, const char* const*, uint32_t);
};
const Kod ZRODLA{[](EkranGraficzny* e, const ZadanieEkranu& z, LogSzeregowy& l) { return e->otworz(z, l); }, menu_rozruchu,
                 [](EkranGraficzny* e, RodzajWpisu r, const char* n) { return e->uruchamianie(r, n); },
                 [](EkranGraficzny* e, const char* const* l, uint32_t n) { return e->blad(l, n); }};

using Klatki = std::vector<std::pair<std::string, std::vector<uint32_t>>>;
struct Przebieg { Klatki klatki; std::u16string tekst; uint32_t wybor; bool straz; };

Przebieg przebieg(const Kod& kod, uint32_t s, uint32_t h, uint32_t n, bool grafika) {
    Przebieg p{};
    Firmware f(s, h, s + 16);
    EkranGraficzny e;
    LogSzeregowy log;
    if (grafika && kod.otworz(&e, f.zadanie(), log) != BladEkranu::Brak) return p;
    f.klawisze = {TAKT, TAKT, DOL, DOL, GORA, GORA, GORA, ENTER};
    const OpisMenu o = opis(n);
    f.przy_wait = [&](int i) {
        p.tekst += f.tekst;
        if (grafika) p.klatki.push_back({"menu, krok " + std::to_string(i), f.b.obraz()});
    };
    p.wybor = kod.menu(&f.bs, &f.wy, &f.we, o, false, log, grafika ? &e : nullptr).wybor;
    if (grafika) {
        for (auto r : {RodzajWpisu::System, RodzajWpisu::Instalator, RodzajWpisu::UruchomPonownie, RodzajWpisu::Wylacz}) {
            if (!kod.uruchamianie(&e, r, NAZWY[0])) return p;
            p.klatki.push_back({"uruchamianie " + std::to_string(int(r)), f.b.obraz()});
        }
        if (!kod.blad(&e, LINIE_BLEDU, 5)) return p;
        p.klatki.push_back({"blad", f.b.obraz()});
    }
    p.straz = f.b.straz();
    return p;
}

bool z_obrazu(ObrazEfi& o, Kod* k) {
    return o.funkcja("brb::EkranGraficzny::otworz(brb::ZadanieEkranu const&, brb::LogSzeregowy&)", &k->otworz) &&
           o.funkcja("brb::menu_rozruchu(EFI_BOOT_SERVICES*, EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL*, EFI_SIMPLE_TEXT_INPUT_PROTOCOL*, "
                     "brb::OpisMenu const&, bool, brb::LogSzeregowy&, brb::EkranGraficzny*)", &k->menu) &&
           o.funkcja("brb::EkranGraficzny::uruchamianie(brb::RodzajWpisu, char const*)", &k->uruchamianie) &&
           o.funkcja("brb::EkranGraficzny::blad(char const* const*, unsigned int)", &k->blad);
}

int podglad(const std::string& kat, const Kod& kod);

int test_efi(const char* plik, const char* symbole, const char* kat) {
    std::printf("[test] obraz EFI %s: klatki i teksty zgodne z testowanymi zrodlami\n", plik);
    ObrazEfi o;
    Kod efi{};
    if (!o.wczytaj(plik, symbole) || !z_obrazu(o, &efi)) { std::printf("BLAD: %s\n", o.blad.c_str()); return 1; }
    if (kat) return podglad(kat, efi);
    test_tresc();                                                         // zrodla wobec napisow zapisanych w tescie
    for (auto [s, h] : {std::pair{480u, 360u}, {800u, 600u}, {1280u, 800u}, {1920u, 1080u}, {2560u, 1440u}})
        for (uint32_t n : {3u, 16u})
            for (bool grafika : {true, false}) {
                g_opis = std::to_string(s) + "x" + std::to_string(h) + " n=" + std::to_string(n) + (grafika ? " grafika" : " tekst");
                const Przebieg a = przebieg(ZRODLA, s, h, n, grafika), b = przebieg(efi, s, h, n, grafika);
                SPRAWDZ(a.straz && b.straz && a.wybor == b.wybor && a.klatki.size() == (grafika ? 13u : 0u) && a.klatki.size() == b.klatki.size());
                SPRAWDZ(a.tekst == b.tekst && a.tekst.empty() == grafika);
                for (size_t i = 0; i < a.klatki.size() && i < b.klatki.size(); ++i) {
                    if (a.klatki[i].second != b.klatki[i].second) std::printf("  rozna klatka: %s\n", a.klatki[i].first.c_str());
                    SPRAWDZ(a.klatki[i].second == b.klatki[i].second);
                }
            }
    std::printf("BRB menu w obrazie EFI: sprawdzenia=%d bledy=%d\n", g_sprawdzenia, g_bledy);
    return g_bledy == 0 ? 0 : 1;
}

// Obrazy do dokumentacji: pelny przebieg menu_rozruchu(), nie pojedyncze wywolania rysowania.
int podglad(const std::string& kat, const Kod& kod) {
    struct R { uint32_t s, w; };
    for (R r : {R{800, 600}, R{1280, 800}, R{1920, 1080}, R{480, 360}}) {
        const std::string roz = "-" + std::to_string(r.s) + "x" + std::to_string(r.w) + ".ppm";
        Firmware f(r.s, r.w, r.s);
        EkranGraficzny e;
        LogSzeregowy log;
        if (kod.otworz(&e, f.zadanie(), log) != BladEkranu::Brak) return 1;
        f.klawisze = {TAKT, DOL, ENTER};
        const char* const etapy[] = {"/menu-3s", "/menu", "/menu-strzalka"};
        f.przy_wait = [&](int i) { f.b.ppm(kat + etapy[i] + roz); };
        (void)kod.menu(&f.bs, &f.wy, &f.we, opis(), false, log, &e);
        (void)kod.uruchamianie(&e, RodzajWpisu::System, NAZWY[0]);
        f.b.ppm(kat + "/uruchamianie" + roz);
        (void)kod.uruchamianie(&e, RodzajWpisu::Instalator, NAZWY[1]);
        f.b.ppm(kat + "/uruchamianie-instalatora" + roz);
        (void)kod.blad(&e, LINIE_BLEDU, 5);
        f.b.ppm(kat + "/blad" + roz);
        Firmware g(r.s, r.w, r.s);
        EkranGraficzny e16;
        if (kod.otworz(&e16, g.zadanie(), log) != BladEkranu::Brak) return 1;
        g.klawisze = {{0, u'9'}};
        g.przy_wait = [&](int) { g.b.ppm(kat + "/menu-16" + roz); };
        (void)kod.menu(&g.bs, &g.wy, &g.we, opis(16, 11, 9), false, log, &e16);
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::strcmp(argv[1], "--podglad") == 0) return podglad(argv[2], ZRODLA);
    if ((argc == 4 || argc == 5) && std::strcmp(argv[1], "--efi") == 0) return test_efi(argv[2], argv[3], argc == 5 ? argv[4] : nullptr);
    test_plotno();
    test_zasoby();
    test_uklad();
    test_otwarcie();
    test_menu();
    test_tresc();
    test_zgodnosc_widokow();
    test_przejscie_na_tekst();
    test_blad();
    std::printf("BRB menu graficzne: sprawdzenia=%d bledy=%d\n", g_sprawdzenia, g_bledy);
    return g_bledy == 0 ? 0 : 1;
}
