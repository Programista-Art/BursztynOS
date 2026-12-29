// Okno Aktualizacji z prawdziwymi czcionkami TTF (BSF + DejaVu Sans), jak w systemie. Wady zgloszone przez wlasciciela
// (uciete teksty, za niskie wiersze) nie byly widoczne z bitmapowa czcionka hosta o wysokosci 16 px.
// Kazdy stan jest sprawdzany w kilku rozmiarach okna, przy 100 i 150 %, w motywie ciemnym i jasnym: nic nie jest uciete,
// teksty sie nie nakladaja, przyciski pasuja do stanu, a podpis, suma i postep pochodza wylacznie z danych jadra.
//   test <czesc> [katalog]   czesc: uklad-ciemny, uklad-jasny, przebieg, stabilnosc-ciemny, stabilnosc-jasny, motyw; z katalogiem uklad zapisuje podglady PPM
#define BSF_NATIVE 1
#include "../bursztyn_ui/bursztyn_ui.h"
#include "bursztyn_ui_host_fixture.h"
#include "bsf_ttf_host_fixture.h"
#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>
#define private public
#include "../programy/aktualizacje/okno.h"
#undef private
using namespace Aktualizacje;

static unsigned g_sprawdzen = 0;
static std::string g_opis;
#define CHECK(x) do { ++g_sprawdzen; if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s [%s]\n", __FILE__, __LINE__, #x, g_opis.c_str()); std::exit(1); } } while (0)

// --- jadro: BWS 84 oddaje g_jadro, BWS 85 zapisuje polecenie i wykonuje przygotowana zmiane stanu ---
static BwsOtaStatus g_jadro{};
static bool g_bws_ok = true;
static unsigned g_odczyty = 0;
static std::vector<uint32_t> g_polecenia;
static std::function<uint64_t(uint32_t)> g_wykonaj;
static uint64_t bws(uint64_t nr, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    if (nr == BWS_OTA_STATUS) { ++g_odczyty; if (!g_bws_ok) return 0; memcpy(reinterpret_cast<void*>(a), &g_jadro, sizeof(g_jadro)); return 1; }
    if (nr == BWS_OTA_POLECENIE) { g_polecenia.push_back(uint32_t(a)); return g_wykonaj ? g_wykonaj(uint32_t(a)) : 0; }
    return ttf_hook(nr, a, b, c, d);
}
static void tekst(char* cel, size_t n, const char* s) { memset(cel, 0, n); strncpy(cel, s, n - 1); }
static BwsOtaStatus stan(uint32_t st, const char* dostepna = "", const char* komunikat = "", uint32_t kod = 0) {
    BwsOtaStatus s{}; s.wersja_abi = 1; s.stan = st; s.kod_bledu = kod; s.nieaktywny_slot = 1; s.slot_oczekujacy = 0xFF; s.slot_potwierdzony = 1;
    tekst(s.biezaca_wersja, 32, "1.0.1"); tekst(s.dostepna_wersja, 32, dostepna); tekst(s.komunikat, 128, komunikat);
    if (*dostepna) { s.podpis_ok = 1; s.rozmiar_pakietu = 9912936; tekst(s.kanal, 32, "stabilny"); tekst(s.plik_pakietu, 64, (std::string("bursztyn-") + dostepna + ".akt").c_str()); }
    return s;
}

struct Oczekiwane { Widok widok; const char* glowny; bool wlaczony; const char* dodatkowy; bool blad; bool postep; };
struct Scena { const char* nazwa; BwsOtaStatus s; Oczekiwane o; bool polaczenie = true; Akcja lokalna = Akcja::Brak; bool po_sprawdzeniu = false; };

static std::vector<Scena> sceny() {
    std::vector<Scena> v;
    v.push_back({"gotowy", stan(BWS_OTA_STAN_BEZCZYNNA, "", "System gotowy do sprawdzenia aktualizacji."), {Widok::Gotowy, "Sprawdź aktualizacje", true, nullptr, false, false}});
    v.push_back({"sprawdzanie", v[0].s, {Widok::Sprawdzanie, "Sprawdź aktualizacje", false, nullptr, false, true}, true, Akcja::Sprawdz});
    { auto s = stan(BWS_OTA_STAN_BEZCZYNNA, "1.0.1", "System jest w pełni zaktualizowany."); v.push_back({"aktualny", s, {Widok::Aktualny, "Sprawdź aktualizacje", true, nullptr, false, false}, true, Akcja::Brak, true}); }
    const auto dostepna = stan(BWS_OTA_STAN_DOSTEPNA, "1.0.2", "Dostępna nowa wersja systemu.");
    v.push_back({"dostepna", dostepna, {Widok::Dostepna, "Pobierz aktualizację", true, "Sprawdź ponownie", false, false}});
    v.push_back({"pobieranie", dostepna, {Widok::Pobieranie, "Pobierz aktualizację", false, nullptr, false, true}, true, Akcja::Pobierz});
    { auto s = stan(BWS_OTA_STAN_POBIERANIE, "1.0.2"); s.postep_procent = 37; v.push_back({"pobieranie-jadro-37", s, {Widok::Pobieranie, "Pobierz aktualizację", false, nullptr, false, true}}); }
    { auto s = stan(BWS_OTA_STAN_WERYFIKACJA, "1.0.2"); v.push_back({"weryfikacja", s, {Widok::Weryfikacja, "Zainstaluj aktualizację", false, nullptr, false, true}}); }
    auto pobrana = stan(BWS_OTA_STAN_POBRANA, "1.0.2", "Pakiet pobrany."); pobrana.sha256_ok = 1; pobrana.postep_procent = 100;
    v.push_back({"gotowa-do-instalacji", pobrana, {Widok::DoInstalacji, "Zainstaluj aktualizację", true, nullptr, false, false}});
    v.push_back({"instalacja", pobrana, {Widok::Instalacja, "Zainstaluj aktualizację", false, nullptr, false, true}, true, Akcja::Zainstaluj});
    auto restart = pobrana; restart.stan = BWS_OTA_STAN_WYMAGA_RESTARTU; restart.restart_wymagany = 1; restart.slot_oczekujacy = 1; restart.stan_oczekujacego = SLOT_OCZEKUJE;
    v.push_back({"restart", restart, {Widok::Restart, "Uruchom ponownie", true, nullptr, false, false}});
    v.push_back({"uruchamianie", restart, {Widok::Uruchamianie, "Uruchom ponownie", false, nullptr, false, true}, true, Akcja::UruchomPonownie});
    { auto s = stan(BWS_OTA_STAN_BEZCZYNNA, "1.0.2", "System jest w pełni zaktualizowany."); tekst(s.biezaca_wersja, 32, "1.0.2"); s.aktywny_slot = 1; s.nieaktywny_slot = 0; s.slot_potwierdzony = 2; s.stan_oczekujacego = SLOT_POTWIERDZONY;
      v.push_back({"potwierdzona", s, {Widok::Potwierdzona, "Sprawdź aktualizacje", true, nullptr, false, false}}); }
    { auto s = stan(BWS_OTA_STAN_ROLLBACK_WYKRYTY, "1.0.3", "Poprzedni rozruch nie powiódł się."); tekst(s.biezaca_wersja, 32, "1.0.2"); s.rollback_wykryty = 1; s.aktywny_slot = 1; s.nieaktywny_slot = 0; s.slot_potwierdzony = 2; s.stan_oczekujacego = SLOT_NIEUDANY;
      v.push_back({"powrot", s, {Widok::Powrot, "Sprawdź aktualizacje", true, nullptr, false, false}}); }
    static char nazwy[16][24];
    const char* kom[] = {"", "", "", "Na dysku nie ma pliku wykazu aktualizacji.", "Plik wykazu aktualizacji jest uszkodzony albo ma nieznany format.", "Podpis cyfrowy wykazu aktualizacji jest niepoprawny.",
        "Zainstalowany system jest za stary na bezpośrednią aktualizację do tej wersji.", "Nie udało się połączyć z serwerem aktualizacji.", "Wykaz jest poprawny, ale na dysku nie ma pliku pakietu aktualizacji.",
        "Pakiet aktualizacji nie zgadza się z podpisanym wykazem (SHA-256).", "Błąd zapisu plików do slotu docelowego lub błąd stanu rozruchu.", "Ta instalacja nie ma slotów A/B. System bez zmian.", "Błąd stanu rozruchu.",
        "Po błędzie dysku zapis jest wyłączony. Uruchom system ponownie i spróbuj jeszcze raz.", "Brak pamięci jądra na aktualizację. System bez zmian.", "Brak katalogu aktualizacji albo w miejscu wykazu nie ma zwykłego pliku."};
    for (uint32_t k = 3; k <= 15; ++k) {
        std::snprintf(nazwy[k], 24, "blad-%02u", k);
        const bool jest = k == 8 || k == 9 || k == 10 || k == 14;       // wykaz odczytany i podpisany, blad dotyczy pakietu
        auto s = stan(BWS_OTA_STAN_BLAD, jest ? "1.0.2" : "", kom[k], k); s.postep_procent = k == 9 ? 100 : 0;    // nawet gdyby jadro zostawilo 100
        v.push_back({nazwy[k], s, {Widok::Blad, "Sprawdź ponownie", true, k == 13 ? "Uruchom ponownie" : nullptr, true, false}});
    }
    { auto s = stan(BWS_OTA_STAN_BLAD, "1.0.2", "", 10);      // 127 bajtow: najdluzszy komunikat, jaki miesci ABI, z nielamliwym slowem i Unicode
      tekst(s.komunikat, 128, "Zażółć gęślą jaźń — nieprawdopodobniejszewydłużonesłowobezspacji „/aktualizacje/bursztyn-1.0.2.akt” ąćęłńóśźż ÄÖÜ 漢");
      v.push_back({"blad-dlugi", s, {Widok::Blad, "Sprawdź ponownie", true, nullptr, true, false}}); }
    const auto nied = [&](const char* n, uint32_t d, uint32_t st, uint32_t kod, bool blad) { auto s = stan(st, "", "Układ dysku jest niezgodny z wymaganiami bezpiecznych aktualizacji A/B.", kod); s.dostepnosc = d; v.push_back({n, s, {Widok::Niedostepne, nullptr, false, nullptr, blad, false}}); };
    nied("live", OTA_UNAVAILABLE_LIVE_ENVIRONMENT, BWS_OTA_STAN_BEZCZYNNA, 0, false); nied("bez-slotow", OTA_UNAVAILABLE_LEGACY_LAYOUT, BWS_OTA_STAN_BEZCZYNNA, 0, false);
    nied("zly-uklad", OTA_INVALID_DISK_LAYOUT, BWS_OTA_STAN_BLAD, 11, true); nied("blad-dysku", OTA_BACKEND_ERROR, BWS_OTA_STAN_BLAD, 12, true);
    v.push_back({"brak-polaczenia", BwsOtaStatus{}, {Widok::BrakPolaczenia, "Spróbuj ponownie", true, nullptr, true, false}, false});
    return v;
}

// --- uklad ---
static void liscie(Kontrolka* k, std::vector<Kontrolka*>& v) {
    if (!k || !k->czy_widoczna()) return;
    if (dynamic_cast<Etykieta*>(k) || dynamic_cast<Przycisk*>(k) || dynamic_cast<PasekPostepu*>(k)) { v.push_back(k); return; }
    for (size_t i = 0; i < k->liczba_dzieci(); ++i) liscie(k->dziecko(i), v);
}
static bool zawiera(Prostokat a, Prostokat b) { return b.x >= a.x && b.y >= a.y && b.prawy() <= a.prawy() && b.dolny() <= a.dolny(); }
static void uklad(OknoAktualizacji& o) {
    auto& p = *o.panel; auto& t = p.widok->zawartosc();
    std::vector<Kontrolka*> v; liscie(&t, v); CHECK(v.size() >= 6);
    const Prostokat obszar = t.obszar_ekranu();
    for (size_t i = 0; i < v.size(); ++i) {
        const Prostokat r = v[i]->obszar_ekranu();
        CHECK(!r.czy_pusty() && zawiera(obszar, r));
        for (size_t j = i + 1; j < v.size(); ++j) CHECK(r.przeciecie(v[j]->obszar_ekranu()).czy_pusty());
        if (auto* e = dynamic_cast<Etykieta*>(v[i])) {                 // caly tekst miesci sie w swoim prostokacie
            const Rozmiar z = e->zmierz(Rozmiar(r.szerokosc, 0));
            if (z.szerokosc > r.szerokosc || z.wysokosc > r.wysokosc) std::fprintf(stderr, "uciety: \"%s\" %dx%d w %dx%d\n", e->tekst(), z.szerokosc, z.wysokosc, r.szerokosc, r.wysokosc);
            CHECK(z.szerokosc <= r.szerokosc && z.wysokosc <= r.wysokosc);
            CHECK(zawiera(e->rodzic()->obszar_ekranu(), r));
        }
    }
    for (Wiersze* b : {&p.informacje, &p.szczegoly}) for (int i = 0; b->panel->czy_widoczna() && i < b->n; ++i) {
        if (!b->etykieta[i]->czy_widoczna()) continue;
        CHECK(b->etykieta[i]->obszar_ekranu().y == b->wartosc[i]->obszar_ekranu().y);        // wspolna linia bazowa pierwszego wiersza
        CHECK(b->wartosc[i]->x() == b->wartosc[0]->x() && b->etykieta[i]->x() == b->etykieta[0]->x() && b->wartosc[i]->tekst()[0]);
        CHECK(b->etykieta[i]->wysokosc() >= CzcionkaUI::pobierz_wysokosc(o.skala_dpi()));
    }
    const Prostokat klient = p.obszar_ekranu();
    for (Przycisk* b : {p.glowny, p.dodatkowy}) if (b->czy_widoczna()) {      // przyciski zawsze widoczne, poza przewijaniem
        const Prostokat r = b->obszar_ekranu();
        CHECK(zawiera(klient, r) && r.y >= p.widok->obszar_ekranu().dolny() && r.wysokosc >= CzcionkaUI::pobierz_wysokosc(o.skala_dpi()) + 8);
        CHECK(CzcionkaUI::zmierz_tekst(b->tekst(), o.skala_dpi()) + 8 <= r.szerokosc);
    }
    if (p.glowny->czy_widoczna() && p.dodatkowy->czy_widoczna()) CHECK(p.glowny->obszar_ekranu().przeciecie(p.dodatkowy->obszar_ekranu()).czy_pusty());
    // Domyslne okno miesci kazdy stan bez przewijania (szczegoly techniczne zwiniete, wszystko poza najdluzszym komunikatem).
    if (o.szerokosc() == 760 && o.wysokosc() == 640 && !p.szczegoly.panel->czy_widoczna() && p.blad->wysokosc() < 130) {
        if (p.widok->pasek_pionowy().czy_widoczna()) std::fprintf(stderr, "tresc %d px, widok %d px\n", t.wysokosc(), p.widok->wysokosc());
        CHECK(!p.widok->pasek_pionowy().czy_widoczna()); }
    // Tresc wyzsza niz okno jest osiagalna: ostatnia kontrolka po przewinieciu lezy w widoku.
    const Prostokat w = p.widok->obszar_ekranu(); const int64_t bylo = p.widok->offset_y();
    p.widok->przewin_do(0, 1 << 20); CHECK(t.obszar_ekranu().dolny() <= w.dolny()); p.widok->przewin_do(0, 0); CHECK(t.obszar_ekranu().y == w.y); p.widok->przewin_do(0, bylo);
}

static void ustaw_scene(OknoAktualizacji& o, const Scena& c) {
    auto& p = *o.panel; g_jadro = c.s; g_bws_ok = c.polaczenie;
    p.w_toku_ = Akcja::Brak; p.odmowa_ = 0; p.sprawdzono_ = c.po_sprawdzeniu; p.odczytaj_stan();
    if (c.lokalna != Akcja::Brak) p.wykonaj(c.lokalna);
    if (p.postep->czy_tryb_nieokreslony()) for (int i = 0; i < 12; ++i) p.postep->krok_animacji(0);
}
static void sprawdz_stan(OknoAktualizacji& o, const Scena& c) {
    auto& p = *o.panel; auto& i = p.informacje; const auto& s = c.s;
    CHECK(p.aktualny_widok() == c.o.widok);
    CHECK(p.glowny->czy_widoczna() == (c.o.glowny != nullptr) && (!c.o.glowny || !strcmp(p.glowny->tekst(), c.o.glowny)) && p.glowny->czy_wlaczona() == c.o.wlaczony);
    CHECK(p.dodatkowy->czy_widoczna() == (c.o.dodatkowy != nullptr) && (!c.o.dodatkowy || !strcmp(p.dodatkowy->tekst(), c.o.dodatkowy)));
    CHECK(p.blad->czy_widoczna() == c.o.blad && p.postep->czy_widoczna() == c.o.postep);
    if (c.o.blad) CHECK(!p.postep->czy_widoczna() && p.postep->wartosc() == 0 && p.znak->znacznik() == MOTYW_KOLOR_BLAD && p.przyczyna->tekst()[0] && p.wskazowka->tekst()[0]);
    if (c.o.blad && s.stan == BWS_OTA_STAN_BLAD) CHECK(!strcmp(p.przyczyna->tekst(), s.komunikat));      // przyczyna slowo w slowo z jadra
    if (c.o.postep) CHECK(p.postep->czy_tryb_nieokreslony() == !(c.lokalna == Akcja::Brak && s.postep_procent) && p.postep->wartosc() == (p.postep->czy_tryb_nieokreslony() ? 0 : int64_t(s.postep_procent)));
    // Zielony kolor i slowa o powodzeniu tylko z pol jadra.
    const bool dost = c.polaczenie && s.dostepnosc == OTA_AVAILABLE;
    CHECK((i.wartosc[PanelAktualizacji::PODPIS]->znacznik() == MOTYW_KOLOR_SUKCES) == (dost && s.podpis_ok && s.kod_bledu != 5) && !strcmp(i.wartosc[PanelAktualizacji::PODPIS]->tekst(), "Poprawny") == (dost && s.podpis_ok && s.kod_bledu != 5));
    CHECK((i.wartosc[PanelAktualizacji::SUMA]->znacznik() == MOTYW_KOLOR_SUKCES) == (dost && s.sha256_ok && s.kod_bledu != 9) && !strcmp(i.wartosc[PanelAktualizacji::SUMA]->tekst(), "Potwierdzona") == (dost && s.sha256_ok && s.kod_bledu != 9));
    CHECK((p.znak->znacznik() == MOTYW_KOLOR_SUKCES) == (c.o.widok == Widok::Aktualny || c.o.widok == Widok::Potwierdzona));
    CHECK(c.polaczenie == !strcmp(i.wartosc[PanelAktualizacji::ZAINSTALOWANA]->tekst(), *s.biezaca_wersja ? s.biezaca_wersja : "-"));
}

static void rysuj(OknoAktualizacji& o) { test_surface_width = o.szerokosc(); test_surface_height = o.wysokosc(); test_surface.assign(size_t(o.szerokosc()) * o.wysokosc(), 0); o.ustaw_pozycje(0, 0); KontekstRysowania c; o.rysuj(c, true); }
static void zapisz(const std::string& kat, const std::string& n) {
    FILE* f = std::fopen((kat + "/" + n + ".ppm").c_str(), "wb"); CHECK(f); std::fprintf(f, "P6\n%d %d\n255\n", test_surface_width, test_surface_height);
    for (uint32_t p : test_surface) { const uint8_t b[3] = {uint8_t(p >> 16), uint8_t(p >> 8), uint8_t(p)}; std::fwrite(b, 1, 3, f); } CHECK(!std::fclose(f));
}
static double jasnosc(uint32_t c) { double w = 0; const double m[] = {0.2126, 0.7152, 0.0722}; for (int i = 0; i < 3; ++i) { double x = ((c >> (16 - 8 * i)) & 255) / 255.0; w += m[i] * (x <= 0.03928 ? x / 12.92 : __builtin_pow((x + 0.055) / 1.055, 2.4)); } return w; }
static double kontrast(uint32_t a, uint32_t b) { const double x = jasnosc(a), y = jasnosc(b); return (x > y ? x + 0.05 : y + 0.05) / (x > y ? y + 0.05 : x + 0.05); }
static BursztynMotyw jasny() { BursztynMotyw m{}; CHECK(motyw_parsuj(PLIK_BURSZTYN_JASNY, sizeof(PLIK_BURSZTYN_JASNY) - 1, &m)); return m; }     // motyw systemowy z motyw.cpp

// Klawiatura USB (kody HID), ta sama droga co w systemie: zdarzenie fizyczne -> okno -> kontrolka z fokusem.
enum { ENTER = 40, SPACJA = 44, PG_UP = 75, PG_DOWN = 78, W_DOL = 81, TAB = 43 };
static void klawisz(OknoAktualizacji& o, uint32_t kod) { bws_zdarzenie e{}; e.typ = BWS_ZDARZENIE_KLAWISZ_FIZYCZNY; e.kod = kod | BWS_KEY_SOURCE_USB; e.x = 1; o.obsluz_zdarzenie(e); e.x = 0; o.obsluz_zdarzenie(e); }

// --- stabilnosc obrazu: prawdziwe zdarzenia myszy przechodza przez Okno, a ekran jest wspoldzielony miedzy klatkami ---
// Kazde przyrostowe odrysowanie jest porownywane z pelnym: rozne piksele to artefakt, zbedne piksele to migotanie.
static size_t roznica(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    if (a.size() != b.size()) return a.size() + b.size();
    size_t r = 0, w = size_t(test_surface_width), x0 = w, y0 = a.size(), x1 = 0, y1 = 0;
    for (size_t i = 0; i < a.size(); ++i) if (a[i] != b[i]) { ++r; x0 = std::min(x0, i % w); x1 = std::max(x1, i % w); y0 = std::min(y0, i / w); y1 = std::max(y1, i / w); }
    if (r) std::fprintf(stderr, "roznica: %zu px w (%zu,%zu)-(%zu,%zu) [%s]\n", r, x0, y0, x1, y1, g_opis.c_str());
    return r;
}
struct Ekran {
    OknoAktualizacji& o; KontekstRysowania c; uint64_t czas = 1000000000ULL;
    explicit Ekran(OknoAktualizacji& okno) : o(okno) { rysuj(o); }
    uint64_t klatka() { const uint64_t p = o.liczba_brudnych_pikseli(); if (o.czy_wymaga_odrysowania()) o.rysuj(c); return o.liczba_brudnych_pikseli() - p; }
    uint64_t mysz(uint32_t typ, Punkt q, uint32_t przyciski = 0) { bws_zdarzenie e{}; e.typ = typ; e.x = q.x + o.x(); e.y = q.y + o.y(); e.przyciski = przyciski; e.timestamp = czas += 1000000000ULL; o.obsluz_zdarzenie(e); return klatka(); }
    void zgodny() { const auto a = test_surface; rysuj(o); CHECK(!roznica(a, test_surface)); }
};
static Punkt srodek(Kontrolka* k) { const Prostokat r = k->obszar_ekranu(); return Punkt(r.x + r.szerokosc / 2, r.y + r.wysokosc / 2); }
static uint64_t pole(Kontrolka* k) { const Prostokat r = k->obszar_ekranu(); return uint64_t(r.szerokosc + 8) * uint64_t(r.wysokosc + 8); }
static std::vector<Kontrolka*> bierne(OknoAktualizacji& o) {        // wszystko poza przyciskami i paskiem przewijania
    std::vector<Kontrolka*> v, stos{o.panel};
    while (!stos.empty()) { Kontrolka* k = stos.back(); stos.pop_back(); if (!k->czy_widoczna() || dynamic_cast<Przycisk*>(k) || dynamic_cast<PasekPrzewijania*>(k)) continue; v.push_back(k); for (size_t i = 0; i < k->liczba_dzieci(); ++i) stos.push_back(k->dziecko(i)); }
    return v;
}

static void stabilnosc(const std::vector<Scena>& wszystkie, const BursztynMotyw* m) {
    test_ustaw_aktywny_motyw(m);
    auto* o = new OknoAktualizacji; if (m) o->zaktualizuj_motyw(); auto& p = *o->panel; o->ustaw_pozycje(0, 0);
    const std::string motyw = m ? " jasny" : " ciemny";
    // 1. Klikniecie w tlo, karty i teksty: zero odrysowanych pikseli, takze za dziesiatym razem i w kazdym stanie okna.
    for (const auto& c : wszystkie) {
        g_opis = "klikniecia " + std::string(c.nazwa) + motyw; ustaw_scene(*o, c); Ekran e(*o); const auto przed = test_surface;
        const uint64_t pelne = o->liczba_pelnych_odrysowan();
        for (Kontrolka* k : bierne(*o)) {
            const Punkt q = srodek(k); Kontrolka* cel = p.sprawdz_trafienie(q); if (dynamic_cast<Przycisk*>(cel) || dynamic_cast<PasekPrzewijania*>(cel)) continue;
            e.mysz(BWS_ZDARZENIE_MYSZ_RUCH, q);
            for (int i = 0; i < 2; ++i) CHECK(e.mysz(BWS_ZDARZENIE_MYSZ_DOWN, q, 1) == 0 && e.mysz(BWS_ZDARZENIE_MYSZ_UP, q) == 0);
        }
        for (int i = 0; i < 10; ++i) CHECK(e.mysz(BWS_ZDARZENIE_MYSZ_DOWN, Punkt(6, 300), 1) == 0 && e.mysz(BWS_ZDARZENIE_MYSZ_UP, Punkt(6, 300)) == 0);
        CHECK(test_surface == przed && o->liczba_pelnych_odrysowan() == pelne);
    }
    // 2. Ruch myszy po calym oknie: zmieniaja sie tylko przyciski, nigdy cale okno; po wyjsciu obraz wraca do poprzedniego.
    { g_opis = "ruch" + motyw; ustaw_scene(*o, wszystkie[3]); Ekran e(*o); e.mysz(BWS_ZDARZENIE_MYSZ_RUCH, Punkt(6, 300)); const auto przed = test_surface; uint64_t suma = 0, najw = 0;
      const uint64_t prog = pole(p.glowny) + pole(p.dodatkowy) + pole(p.sekcja);
      for (int y = 4; y < o->wysokosc(); y += 9) for (int x = 4; x < o->szerokosc(); x += 23) { const uint64_t d = e.mysz(BWS_ZDARZENIE_MYSZ_RUCH, Punkt(x, y)); suma += d; if (d > najw) najw = d; }
      CHECK(suma > 0 && najw <= prog); e.mysz(BWS_ZDARZENIE_MYSZ_RUCH, Punkt(6, 300)); CHECK(test_surface == przed); e.zgodny();
      std::printf("ruch myszy (%s): najwiecej %llu px na zdarzenie, okno %d px\n", m ? "jasny" : "ciemny", (unsigned long long)najw, o->szerokosc() * o->wysokosc()); }
    // 3. Fokus zmienia obraz tylko dwoch kontrolek: tej, ktora go traci, i tej, ktora go dostaje.
    { g_opis = "fokus" + motyw; Ekran e(*o); Kontrolka* poprz = o->fokus();
      for (int i = 0; i < 12; ++i) { const auto a = test_surface; klawisz(*o, TAB); Kontrolka* k = o->fokus(); CHECK(k && e.klatka() <= pole(poprz) + pole(k));
        for (int y = 0; y < o->wysokosc(); ++y) for (int x = 0; x < o->szerokosc(); ++x) if (a[size_t(y) * o->szerokosc() + x] != test_surface[size_t(y) * o->szerokosc() + x]) CHECK(k->obszar_ekranu().zawiera(Punkt(x, y)) || poprz->obszar_ekranu().zawiera(Punkt(x, y)));
        poprz = k; } e.zgodny(); }
    // 4. Klikniecie przycisku: odrysowany jest przycisk, a po wycofaniu myszy polecenie nie rusza.
    { g_opis = "przycisk" + motyw; Ekran e(*o); const size_t n = g_polecenia.size();
      for (Przycisk* b : {p.glowny, p.dodatkowy}) { const Punkt q = srodek(b); o->ustaw_fokus(b); e.klatka(); e.mysz(BWS_ZDARZENIE_MYSZ_RUCH, q); CHECK(e.mysz(BWS_ZDARZENIE_MYSZ_DOWN, q, 1) <= pole(b)); CHECK(e.mysz(BWS_ZDARZENIE_MYSZ_RUCH, Punkt(6, 300), 1) <= pole(b)); CHECK(e.mysz(BWS_ZDARZENIE_MYSZ_UP, Punkt(6, 300)) <= pole(b)); }
      CHECK(g_polecenia.size() == n && p.aktualny_widok() == wszystkie[3].o.widok); e.zgodny(); }
    // 5. Wielokrotne rozwijanie: obraz po zwinieciu jest identyczny, kontrolki nie sa tworzone na nowo.
    { g_opis = "rozwijanie" + motyw; o->ustaw_rozmiar(760, 940); p.widok->przewin_do(0, 0); o->ustaw_fokus(p.sekcja); Ekran e(*o); const Punkt q = srodek(p.sekcja); e.mysz(BWS_ZDARZENIE_MYSZ_RUCH, q); const auto zwin = test_surface; std::vector<uint32_t> rozw; const size_t ile = bierne(*o).size(); size_t ile_r = 0;
      for (int i = 0; i < 12; ++i) { e.mysz(BWS_ZDARZENIE_MYSZ_DOWN, q, 1); e.mysz(BWS_ZDARZENIE_MYSZ_UP, q); const bool r = !(i & 1); CHECK(p.szczegoly.panel->czy_widoczna() == r); uklad(*o); e.klatka(); if (r && rozw.empty()) { rozw = test_surface; ile_r = bierne(*o).size(); } CHECK(!roznica(test_surface, r ? rozw : zwin) && bierne(*o).size() == (r ? ile_r : ile)); e.zgodny(); } }
    // 6. Przewijanie tam i z powrotem oraz zmiana rozmiaru: bez resztek poprzedniej klatki.
    { g_opis = "przewijanie" + motyw; o->ustaw_rozmiar(480, 380); p.przelacz_szczegoly(); p.widok->przewin_do(0, 0); Ekran e(*o); const auto gora = test_surface;
      for (int i = 0; i < 25; ++i) { klawisz(*o, W_DOL); e.klatka(); e.zgodny(); } CHECK(p.widok->offset_y() > 0); p.widok->przewin_do(0, 0); e.klatka(); CHECK(!roznica(test_surface, gora)); p.przelacz_szczegoly(); }
    { g_opis = "rozmiar" + motyw; for (int i = 0; i < 40; ++i) { o->ustaw_rozmiar(480 + (i * 137) % 900, 380 + (i * 91) % 560); ustaw_scene(*o, wszystkie[size_t(i) % wszystkie.size()]); uklad(*o); }
      o->ustaw_rozmiar(760, 640); ustaw_scene(*o, wszystkie[3]); o->ustaw_fokus(nullptr); { Ekran e(*o); e.mysz(BWS_ZDARZENIE_MYSZ_RUCH, Punkt(6, 300)); } rysuj(*o); const auto a = test_surface; auto* swieze = new OknoAktualizacji; if (m) swieze->zaktualizuj_motyw(); ustaw_scene(*swieze, wszystkie[3]); swieze->ustaw_fokus(nullptr); rysuj(*swieze); CHECK(!roznica(test_surface, a)); delete swieze; }
    // 7. Postep i odczyt stanu: bez zmiany danych nic nie jest rysowane, z nowym procentem tylko karta stanu; pasek nie rusza ukladu.
    { g_opis = "postep" + motyw; auto s = stan(BWS_OTA_STAN_POBIERANIE, "1.0.2"); s.postep_procent = 37; g_jadro = s; p.odczytaj_stan(); Ekran e(*o); CHECK(e.klatka() == 0); p.odczytaj_stan(); CHECK(e.klatka() == 0);
      const Prostokat tab = p.informacje.panel->obszar_ekranu(); for (uint32_t k = 38; k <= 100; k += 7) { g_jadro.postep_procent = k; p.odczytaj_stan(); const uint64_t d = e.klatka(); CHECK(d > 0 && d <= pole(p.karta) && p.postep->wartosc() == int64_t(k)); CHECK(p.informacje.panel->obszar_ekranu() == tab); } e.zgodny(); }
    // 8. Rozpoczecie wlasnego polecenia nie przesuwa ani nie zmienia tabeli, a przycisk zostaje w kolorze akcentu.
    for (size_t k : {size_t(3), size_t(0)}) { g_opis = "start polecenia" + motyw; ustaw_scene(*o, wszystkie[k]); Ekran e(*o); const Prostokat tab = p.informacje.panel->obszar_ekranu(); const auto a = test_surface; p.wykonaj(p.akcja_glowna()); e.klatka(); CHECK(p.aktualny_widok() == (k ? Widok::Pobieranie : Widok::Sprawdzanie) && p.informacje.panel->obszar_ekranu() == tab);
      for (int y = tab.y; y < tab.dolny(); ++y) CHECK(!memcmp(&a[size_t(y) * 760], &test_surface[size_t(y) * 760], 760 * 4));
      const Prostokat b = p.glowny->obszar_ekranu(); CHECK((test_surface[size_t(b.y + 5) * 760 + b.x + b.szerokosc / 2] & 0xFFFFFF) == (motyw_kolor(MOTYW_KOLOR_AKCENT_AKTYWNY) & 0xFFFFFF)); p.w_toku_ = Akcja::Brak; }
    // 9. Bledu poprzedniej operacji nie zdejmuje samo ponowne sprawdzenie, tylko odpowiedz jadra.
    { g_opis = "ponowne sprawdzenie" + motyw; for (const auto& c : wszystkie) if (!strcmp(c.nazwa, "blad-03")) { ustaw_scene(*o, c); const Prostokat tab = p.informacje.panel->obszar_ekranu(); p.wykonaj(Akcja::Sprawdz); CHECK(p.blad->czy_widoczna() && !strcmp(p.naglowek_bledu->tekst(), "Poprzedni błąd") && p.informacje.panel->obszar_ekranu() == tab); p.w_toku_ = Akcja::Brak; g_jadro = wszystkie[3].s; p.odczytaj_stan(); CHECK(!p.blad->czy_widoczna()); } }
    delete o;
}
// Zmiana motywu w dzialajacym oknie (zdarzenie systemowe) daje dokladnie ten sam obraz, co okno otwarte od razu w tym motywie.
static void zmiana_motywu(const std::vector<Scena>& wszystkie, const BursztynMotyw* jm) {
    for (const auto& c : wszystkie) {
        g_opis = "motyw " + std::string(c.nazwa); g_jadro = c.s; g_bws_ok = c.polaczenie; std::vector<uint32_t> wzor[2];
        for (int j = 0; j < 2; ++j) { test_ustaw_aktywny_motyw(j ? jm : nullptr); auto* o = new OknoAktualizacji; o->zaktualizuj_motyw(); ustaw_scene(*o, c); rysuj(*o); wzor[j] = test_surface; delete o; }
        { size_t r = 0; for (size_t i = 0; i < wzor[0].size(); ++i) r += wzor[0][i] != wzor[1][i]; CHECK(r > wzor[0].size() / 2); }
        test_ustaw_aktywny_motyw(nullptr); auto* o = new OknoAktualizacji; o->zaktualizuj_motyw(); ustaw_scene(*o, c);
        for (int i = 1; i < 6; ++i) { test_ustaw_aktywny_motyw(i & 1 ? jm : nullptr); bws_zdarzenie e{}; e.typ = BWS_ZDARZENIE_MOTYW_ZMIENIONY; o->obsluz_zdarzenie(e); rysuj(*o); CHECK(!roznica(test_surface, wzor[i & 1])); }
        delete o;
    }
    test_ustaw_aktywny_motyw(nullptr);
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    CHECK(zaladuj_ttf()); g_test_bws_hook = bws; CHECK(CzcionkaUI::pobierz_wysokosc(1) != 16);
    const std::string czesc = argc > 1 ? argv[1] : "", kat = argc > 2 ? argv[2] : "";
    const auto wszystkie = sceny(); g_jadro = wszystkie[0].s;
    const BursztynMotyw jm = jasny();
    const BursztynMotyw* const m = czesc.find("jasny") != std::string::npos ? &jm : nullptr;
    const auto koniec = [&] { std::printf("KONIEC okno aktualizacji (%s): sprawdzen=%u\n", czesc.c_str(), g_sprawdzen); return 0; };
    if (czesc == "stabilnosc-ciemny" || czesc == "stabilnosc-jasny") { stabilnosc(wszystkie, m); return koniec(); }
    if (czesc == "motyw") { zmiana_motywu(wszystkie, &jm); return koniec(); }
    if (czesc == "uklad-ciemny" || czesc == "uklad-jasny") {
        unsigned uklady = 0;
        test_ustaw_aktywny_motyw(m);
        for (int dpi : {100, 150}) for (const Rozmiar r : {Rozmiar(480, 380), Rozmiar(760, 640), Rozmiar(1280, 680), Rozmiar(1920, 1040)}) for (bool szczegoly : {false, true}) {
            auto* o = new OknoAktualizacji; if (m) o->zaktualizuj_motyw();
            o->ustaw_skale_dpi(SkalaUI::procent(dpi)); o->ustaw_rozmiar(r.szerokosc * dpi / 100, r.wysokosc * dpi / 100); o->przelicz_uklad();
            if (szczegoly) o->panel->przelacz_szczegoly();
            for (const auto& c : wszystkie) {
                g_opis = std::string(c.nazwa) + (m ? " jasny " : " ciemny ") + std::to_string(dpi) + "% " + std::to_string(r.szerokosc) + (szczegoly ? " +szczegoly" : "");
                ustaw_scene(*o, c); sprawdz_stan(*o, c); uklad(*o); ++uklady;
                if (!kat.empty() && dpi == 100 && r.szerokosc == 760 && !szczegoly && (!m || c.o.widok == Widok::Dostepna || c.o.blad)) { rysuj(*o); zapisz(kat, std::string(c.nazwa) + (m ? "-jasny" : "")); }
                if (!kat.empty() && !m && dpi == 100 && szczegoly && r.szerokosc == 760 && c.o.widok == Widok::Restart) { o->ustaw_rozmiar(760, 940); rysuj(*o); zapisz(kat, "szczegoly"); o->ustaw_rozmiar(760, 640); }
                if (!kat.empty() && !m && dpi == 100 && !szczegoly && r.szerokosc == 480 && !strcmp(c.nazwa, "blad-03")) { rysuj(*o); zapisz(kat, "blad-03-male-okno"); }
                if (!kat.empty() && !m && dpi == 150 && !szczegoly && r.szerokosc == 760 && c.o.widok == Widok::Dostepna) { rysuj(*o); zapisz(kat, "dostepna-150"); }
            }
            delete o;
        }
        g_opis = "kontrast";
        for (uint32_t tlo : {MOTYW_KOLOR_PANEL, MOTYW_KOLOR_OKNOTLO}) for (uint32_t k : {MOTYW_KOLOR_TEKST, MOTYW_KOLOR_TEKST_DRUGI}) CHECK(kontrast(motyw_kolor(tlo), motyw_kolor(k)) >= 4.5);
        { const double k = kontrast(motyw_kolor(MOTYW_KOLOR_AKCENT), motyw_kolor(MOTYW_KOLOR_TEKST_AKCENTU)); std::printf("kontrast przycisku glownego (%s): %.1f\n", m ? "jasny" : "ciemny", k); CHECK(k >= 3.0); }
        for (uint32_t k : {MOTYW_KOLOR_SUKCES, MOTYW_KOLOR_BLAD}) std::printf("kontrast %s na panelu (%s): %.1f\n", k == MOTYW_KOLOR_SUKCES ? "zielonego" : "czerwonego", m ? "jasny" : "ciemny", kontrast(motyw_kolor(MOTYW_KOLOR_PANEL), motyw_kolor(k)));
        std::printf("uklad: %u stanow i rozmiarow\n", uklady);
        return koniec();
    }
    if (czesc != "przebieg") { std::fprintf(stderr, "nieznana czesc: %s\n", czesc.c_str()); return 2; }

    // --- przebieg: klawiatura, widok "w toku" przed blokujacym poleceniem, wynik tylko z jadra ---
    g_opis = "przebieg"; g_jadro = wszystkie[0].s; g_bws_ok = true;
    auto* o = new OknoAktualizacji; auto& p = *o->panel; KontekstRysowania ctx; o->rysuj(ctx, true);
    CHECK(o->fokus() == p.glowny && !o->czy_wymaga_animacji()); g_odczyty = 0; o->krok_animacji(test_monotonic_ns); CHECK(!g_odczyty);         // bezczynne okno nie odpytuje jadra
    uint64_t czas = 5000000000ULL;
    const auto uruchom = [&](uint32_t cmd, Widok w_toku, Widok po, const BwsOtaStatus& nowy, uint64_t kod) {
        const size_t n = g_polecenia.size(); const uint64_t klatki = o->liczba_odrysowan(); g_wykonaj = [&, kod](uint32_t) { CHECK(o->liczba_odrysowan() > klatki && p.aktualny_widok() == w_toku); g_jadro = nowy; return kod; };
        klawisz(*o, ENTER); CHECK(p.aktualny_widok() == w_toku && !p.glowny->czy_wlaczona() && o->czy_wymaga_animacji() && g_polecenia.size() == n);
        klawisz(*o, ENTER); o->rysuj(ctx); o->krok_animacji(czas); o->rysuj(ctx); CHECK(g_polecenia.size() == n);                                // jak w petli AplikacjaGUI: najpierw klatka na ekranie
        o->krok_animacji(czas); czas += 1000000000ULL;
        CHECK(g_polecenia.size() == n + 1 && g_polecenia.back() == cmd && p.aktualny_widok() == po); o->rysuj(ctx, true); if (p.glowny->czy_wlaczona()) o->ustaw_fokus(p.glowny);
    };
    const auto znajdz = [&](const char* n) { for (const auto& c : wszystkie) if (!strcmp(c.nazwa, n)) return c.s; std::abort(); };
    uruchom(BWS_OTA_CMD_SPRAWDZ, Widok::Sprawdzanie, Widok::Blad, znajdz("blad-03"), 3);                       // zgloszenie wlasciciela
    CHECK(!strcmp(p.przyczyna->tekst(), "Na dysku nie ma pliku wykazu aktualizacji.") && !p.postep->czy_widoczna());
    uruchom(BWS_OTA_CMD_SPRAWDZ, Widok::Sprawdzanie, Widok::Aktualny, znajdz("aktualny"), 0);
    uruchom(BWS_OTA_CMD_SPRAWDZ, Widok::Sprawdzanie, Widok::Dostepna, znajdz("dostepna"), 0);
    uruchom(BWS_OTA_CMD_POBIERZ, Widok::Pobieranie, Widok::Blad, znajdz("blad-09"), 9); CHECK(p.informacje.wartosc[PanelAktualizacji::SUMA]->znacznik() == MOTYW_KOLOR_BLAD);
    uruchom(BWS_OTA_CMD_SPRAWDZ, Widok::Sprawdzanie, Widok::Dostepna, znajdz("dostepna"), 0);
    uruchom(BWS_OTA_CMD_POBIERZ, Widok::Pobieranie, Widok::DoInstalacji, znajdz("gotowa-do-instalacji"), 0);
    uruchom(BWS_OTA_CMD_INSTALUJ, Widok::Instalacja, Widok::Restart, znajdz("restart"), 0);
    uruchom(BWS_OTA_CMD_REBOOT, Widok::Uruchamianie, Widok::Blad, znajdz("restart"), 1);                       // odmowa restartu bez wpisu w stanie jadra
    CHECK(!strcmp(p.przyczyna->tekst(), "Jądro odmówiło wykonania polecenia."));
    // Jadro twierdzi "pobrana", ale nie potwierdzilo sumy: instalacja nie jest proponowana.
    { auto s = znajdz("gotowa-do-instalacji"); s.sha256_ok = 0; g_jadro = s; p.odmowa_ = 0; p.odczytaj_stan(); CHECK(p.aktualny_widok() == Widok::Dostepna && p.akcja_glowna() == Akcja::Pobierz); }

    // --- fokus: Tab obiega tylko dostepne kontrolki, sekcja otwiera sie spacja, tresc przewija sie z klawiatury ---
    g_opis = "klawiatura"; ustaw_scene(*o, wszystkie[3]); o->ustaw_rozmiar(480, 380); o->przelicz_uklad(); o->ustaw_fokus(p.sekcja);
    std::vector<Kontrolka*> obieg; for (int i = 0; i < 6; ++i) { obieg.push_back(o->fokus()); CHECK(o->fokus()->czy_wlaczona() && o->fokus()->czy_efektywnie_widoczna()); klawisz(*o, TAB); }
    for (Kontrolka* k : {static_cast<Kontrolka*>(p.sekcja), static_cast<Kontrolka*>(p.dodatkowy), static_cast<Kontrolka*>(p.glowny)}) CHECK(std::count(obieg.begin(), obieg.end(), k) >= 1);
    o->ustaw_fokus(p.sekcja); CHECK(zawiera(p.widok->obszar_ekranu(), p.sekcja->obszar_ekranu())); klawisz(*o, SPACJA); CHECK(p.szczegoly.panel->czy_widoczna());
    p.widok->przewin_do(0, 0); klawisz(*o, PG_DOWN); CHECK(p.widok->offset_y() > 0); klawisz(*o, PG_UP); CHECK(p.widok->offset_y() == 0); klawisz(*o, W_DOL); CHECK(p.widok->offset_y() > 0);
    klawisz(*o, SPACJA); CHECK(!p.szczegoly.panel->czy_widoczna());
    // Fokus jest widoczny: obraz przycisku i sekcji z fokusem rozni sie od obrazu bez niego.
    for (Kontrolka* k : {static_cast<Kontrolka*>(p.sekcja), static_cast<Kontrolka*>(p.glowny), static_cast<Kontrolka*>(p.dodatkowy)}) { o->ustaw_fokus(k); p.widok->przewin_do_kontrolki(p.sekcja); rysuj(*o); const auto z = test_surface; o->ustaw_fokus(nullptr); rysuj(*o); size_t r = 0; for (size_t i = 0; i < z.size(); ++i) r += z[i] != test_surface[i]; CHECK(r > 100); }
    int mw = 0, mh = 0; o->minimalny_rozmiar_pikseli(mw, mh); CHECK(mw == 480 && mh >= 380);
    delete o;
    return koniec();
}
