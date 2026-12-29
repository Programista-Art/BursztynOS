// Okno "Aktualizacje Systemu" (tytul laczy okno z wpisem pulpitu, desktop_entries.h). Pokazuje wylacznie stan zwrocony przez jadro (BWS 84) i wysyla polecenia (BWS 85);
// nie ma wlasnego mechanizmu aktualizacji ani wlasnej oceny podpisu, sumy czy postepu.
//
// Polecenia jadra sa synchroniczne: proces czeka do ich konca. Klikniecie ustawia wiec najpierw widok "w toku", a polecenie
// rusza dopiero z petli animacji, w kroku po narysowaniu tego widoku.
//
// Okno sklada sie wylacznie z gotowych kontrolek BursztynUI (Panel, Etykieta, Przycisk, PasekPostepu, WidokPrzewijany). Nie ma tu wlasnych
// kontrolek, wlasnego rysowania ani obslugi myszy; czescia aplikacji jest tylko rozmieszczenie (uloz) i wybor tresci (pokaz).
#pragma once
#include <initializer_list>
#include "../../bursztyn_ui/bursztyn_ui.h"
#include "bws_ota.h"

namespace Aktualizacje {
using namespace BursztynUI;

// Wartosci stan_oczekujacego z rekordu rozruchu (bursztyn_stan_slotu_t).
constexpr uint8_t SLOT_OCZEKUJE = 2, SLOT_POTWIERDZONY = 3, SLOT_NIEUDANY = 4;
constexpr uint64_t OKRES_ODCZYTU_NS = 250000000ULL;        // tylko gdy operacje prowadzi inny proces

enum class Widok : uint8_t { Gotowy, Sprawdzanie, Aktualny, Dostepna, Pobieranie, Weryfikacja, DoInstalacji, Instalacja, Restart,
                             Potwierdzona, Powrot, Blad, Niedostepne, BrakPolaczenia, Uruchamianie };
enum class Akcja : uint8_t { Brak, Sprawdz, Pobierz, Zainstaluj, UruchomPonownie, OdczytajStan };

// --- tekst ---
template <size_t N> struct Napis {
    char t[N]{};
    size_t n = 0;
    Napis& operator<<(const char* s) {
        while (s && *s && n + 1 < N) t[n++] = *s++;
        while (n && (uint8_t(t[n - 1]) & 0xC0) == 0x80 && n + 1 >= N) --n;       // bez ucietego znaku UTF-8 na koncu bufora
        if (n && n + 1 >= N && uint8_t(t[n - 1]) >= 0xC0) --n;
        t[n] = 0;
        return *this;
    }
    Napis& operator<<(uint64_t v) {
        char c[21]; size_t i = sizeof(c); c[--i] = 0;
        do { c[--i] = char('0' + v % 10); v /= 10; } while (v);
        return *this << (c + i);
    }
};
inline Napis<32> rozmiar_tekst(uint64_t b) {
    Napis<32> r;
    if (b < 1024) return r << b << " B";
    if (b < 1024 * 1024) return r << b / 1024 << " KiB";
    return r << b / (1024 * 1024) << "," << (b % (1024 * 1024)) * 10 / (1024 * 1024) << " MiB";
}
inline const char* slot_tekst(uint8_t s) { return s == 0 ? "Slot A" : s == 1 ? "Slot B" : "Brak"; }

// Krotka wskazowka, co zrobic. Sama przyczyna pochodzi z komunikatu jadra.
inline const char* wskazowka_bledu(uint32_t kod) {
    switch (kod) {
        case BWS_OTA_BLAD_BRAK_UPRAWNIEN: return "Aplikacja nie ma uprawnień do aktualizowania systemu.";
        case BWS_OTA_BLAD_BRAK_WYKAZU: return "Wykaz musi trafić na dysk razem z pakietem aktualizacji. Dodaj oba pliki i sprawdź ponownie.";
        case BWS_OTA_BLAD_SCIEZKI: return "System szuka plików aktualizacji w katalogu /aktualizacje. Sprawdź jego zawartość.";
        case BWS_OTA_BLAD_FORMATU_WYKAZU: return "Pobierz pliki aktualizacji jeszcze raz.";
        case BWS_OTA_BLAD_PODPISU: return "Pliki nie pochodzą od zaufanego wydawcy albo zostały zmienione. Nie zostaną zainstalowane.";
        case BWS_OTA_BLAD_WERSJI: return "Potrzebna jest wcześniejsza aktualizacja pośrednia.";
        case BWS_OTA_BLAD_SIECI: return "Sprawdź połączenie z siecią i spróbuj ponownie.";
        case BWS_OTA_BLAD_BRAK_PAKIETU: return "Dodaj pakiet wskazany w wykazie i sprawdź ponownie.";
        case BWS_OTA_BLAD_SHA256: return "Pakiet jest niekompletny albo zmieniony i nie zostanie zainstalowany. Pobierz go jeszcze raz.";
        case BWS_OTA_BLAD_INSTALACJI: return "Obecna wersja działa bez zmian. Sprawdź wolne miejsce na dysku.";
        case BWS_OTA_BLAD_UKLADU_DYSKU: return "Aktualizacja jest zablokowana, aby nie uszkodzić danych rozruchowych.";
        case BWS_OTA_BLAD_STANU_ROZRUCHU: return "Obecna wersja działa bez zmian. Uruchom system ponownie i sprawdź jeszcze raz.";
        case BWS_OTA_BLAD_ODCZYTU: return "Sprawdź stan dysku. Do ponownego uruchomienia system może blokować zapis.";
        case BWS_OTA_BLAD_PAMIECI: return "Zamknij inne programy albo uruchom system ponownie, a potem spróbuj jeszcze raz.";
        default: return "Obecna wersja systemu działa bez zmian.";
    }
}

// --- standardowe kontrolki BursztynUI w ustawieniach tego okna ---
// ustaw_kolor_* zmienia tylko stan "normalny" kontrolki, a kazda kontrolka domyslnie reaguje na wcisniecie. Bez wylaczenia tej reakcji
// klikniecie w tlo albo tekst przelaczalo je na domyslny styl motywu i odrysowywalo caly widok (zgloszone migotanie).
inline Etykieta& nowy_tekst(Kontrolka& rodzic, const char* t = "") {
    auto& e = rodzic.dodaj<Etykieta>(t);
    e.ustaw_wypelnienie(Marginesy(0)); e.ustaw_zawijanie(true); e.ustaw_reagowanie_wizualne_na_wcisniecie(false);
    return e;
}
inline Panel& nowy_panel(Kontrolka& rodzic) {
    auto& p = rodzic.dodaj<Panel>();
    p.ustaw_uklad_automatyczny(false); p.ustaw_wypelnienie(Marginesy(0)); p.ustaw_grubosc_ramki(0); p.ustaw_reagowanie_wizualne_na_wcisniecie(false);
    return p;
}
// Rola koloru zostaje w znaczniku kontrolki: po zmianie motywu ta sama rola daje nowy kolor.
inline void kolor(Etykieta& e, uint32_t rola) { e.ustaw_znacznik(rola); if (e.kolor_tekstu() != motyw_kolor(rola)) e.ustaw_kolor_tekstu(motyw_kolor(rola)); }
inline void ustaw(Etykieta& e, const char* t, uint32_t rola) { e.ustaw_tekst(t); kolor(e, rola); }
inline void kolory_stanu(Przycisk& b, StanWizualny s, uint32_t tlo, uint32_t ramka, uint32_t tekst) {
    b.ustaw_kolor_tla_stanu(s, motyw_kolor(tlo)); b.ustaw_kolor_ramki_stanu(s, motyw_kolor(ramka)); b.ustaw_kolor_tekstu_stanu(s, motyw_kolor(tekst));
}
inline int wysokosc_dla(Kontrolka& k, int szer) { return k.zmierz(Rozmiar(szer, 0)).wysokosc; }

// Wiersze "etykieta - wartosc" na zwyklym panelu.
struct Wiersze {
    static constexpr int MAKS = 11;
    Panel* panel = nullptr;
    Etykieta* etykieta[MAKS]{};
    Etykieta* wartosc[MAKS]{};
    Panel* linia[MAKS]{};
    int n = 0;
    void nowy(const char* e) { linia[n] = &nowy_panel(*panel); linia[n]->ustaw_promien_zaokraglenia(0); etykieta[n] = &nowy_tekst(*panel, e); wartosc[n] = &nowy_tekst(*panel, "—"); kolor(*etykieta[n], MOTYW_KOLOR_TEKST_DRUGI); kolor(*wartosc[n], MOTYW_KOLOR_TEKST_DRUGI); ++n; }
    void ustaw(int i, const char* t, uint32_t rola = MOTYW_KOLOR_TEKST) { Aktualizacje::ustaw(*wartosc[i], t && *t ? t : "—", t && *t ? rola : uint32_t(MOTYW_KOLOR_TEKST_DRUGI)); }
    void pokaz_wiersz(int i, bool w) { etykieta[i]->ustaw_widoczna(w); wartosc[i]->ustaw_widoczna(w); }
};

class PanelAktualizacji : public Panel {
public:
    WidokPrzewijany* widok = &dodaj<WidokPrzewijany>();
    Panel* karta = &nowy_panel(widok->zawartosc());
    Etykieta* znak = &nowy_tekst(*karta);
    Etykieta* tytul = &nowy_tekst(*karta);
    Etykieta* opis = &nowy_tekst(*karta);
    PasekPostepu* postep = &karta->dodaj<PasekPostepu>(0, 100);
    Panel* blad = &nowy_panel(widok->zawartosc());
    Etykieta* naglowek_bledu = &nowy_tekst(*blad);
    Etykieta* przyczyna = &nowy_tekst(*blad);
    Etykieta* wskazowka = &nowy_tekst(*blad);
    Wiersze informacje, szczegoly;
    Przycisk* sekcja = nullptr;
    Panel* linia_stopki = &nowy_panel(*this);
    Przycisk* dodatkowy = &dodaj<Przycisk>("");
    Przycisk* glowny = &dodaj<Przycisk>("");
    enum { ZAINSTALOWANA, DOSTEPNA, ROZMIAR, KANAL, PODPIS, SUMA };
    enum { AKTYWNY, POTWIERDZONY, DOCELOWY, OCZEKUJE, POWROT, MIEJSCE, ALG_PODPISU, ALG_SUMY, PLIK, KOD };

    PanelAktualizacji() {
        ustaw_uklad_automatyczny(false); ustaw_wypelnienie(Marginesy(0)); ustaw_grubosc_ramki(0); ustaw_reagowanie_wizualne_na_wcisniecie(false);
        widok->ustaw_tryb_paska_poziomego(TrybPaskaPrzewijania::Nigdy); widok->ustaw_grubosc_ramki(0);
        widok->ustaw_reagowanie_wizualne_na_wcisniecie(false); widok->zawartosc().ustaw_reagowanie_wizualne_na_wcisniecie(false);
        znak->ustaw_zawijanie(false); znak->ustaw_wyrownanie_tekstu(WyrownaniePoziome::Srodek); znak->ustaw_promien_zaokraglenia(64);
        postep->ustaw_reagowanie_wizualne_na_wcisniecie(false);
        blad->ustaw_uklad_automatyczny(true); blad->ustaw_wypelnienie(Marginesy(18, 14, 18, 14)); blad->ustaw_odstep(6); blad->ustaw_grubosc_ramki(1);
        informacje.panel = &nowy_panel(widok->zawartosc());
        sekcja = &widok->zawartosc().dodaj<Przycisk>("");
        szczegoly.panel = &nowy_panel(widok->zawartosc());
        for (const char* e : {"Zainstalowana wersja", "Dostępna wersja", "Rozmiar pakietu", "Kanał aktualizacji", "Podpis cyfrowy", "Integralność pakietu"}) informacje.nowy(e);
        for (const char* e : {"Aktywny slot", "Potwierdzony slot", "Slot docelowy", "Oczekująca aktualizacja", "Powrót do poprzedniej wersji", "Miejsce stanu rozruchu",
                              "Algorytm podpisu", "Algorytm integralności", "Plik pakietu", "Kod diagnostyczny"}) szczegoly.nowy(e);
        szczegoly.panel->ustaw_widoczna(false); sekcja->ustaw_tekst(tekst_sekcji(false));
        kolor(*tytul, MOTYW_KOLOR_TEKST); kolor(*opis, MOTYW_KOLOR_TEKST_DRUGI);
        kolor(*naglowek_bledu, MOTYW_KOLOR_BLAD); kolor(*przyczyna, MOTYW_KOLOR_TEKST); kolor(*wskazowka, MOTYW_KOLOR_TEKST_DRUGI);
        sekcja->przy_kliknieciu([](Przycisk*, void* d) { static_cast<PanelAktualizacji*>(d)->przelacz_szczegoly(); }, this);
        sekcja->przy_uzyskaniu_skupienia([](Kontrolka* k, void* d) { static_cast<PanelAktualizacji*>(d)->widok->przewin_do_kontrolki(k); }, this);
        glowny->przy_kliknieciu([](Przycisk*, void* d) { auto* p = static_cast<PanelAktualizacji*>(d); p->wykonaj(p->akcja_glowna_); }, this);
        dodatkowy->przy_kliknieciu([](Przycisk*, void* d) { auto* p = static_cast<PanelAktualizacji*>(d); p->wykonaj(p->akcja_dodatkowa_); }, this);
        odczytaj_stan();
        zastosuj_kolory();
    }
    Widok aktualny_widok() const { return biezacy_; }
    const BwsOtaStatus& status() const { return s_; }
    Akcja akcja_glowna() const { return akcja_glowna_; }
    Akcja akcja_dodatkowa() const { return akcja_dodatkowa_; }

    void odczytaj_stan() { polaczenie_ = bws_ota_pobierz_status(&s_); if (!polaczenie_) s_ = BwsOtaStatus{}; pokaz(); }

    void wykonaj(Akcja a) {
        if (w_toku_ != Akcja::Brak || a == Akcja::Brak) return;
        if (a == Akcja::OdczytajStan) { odczytaj_stan(); return; }
        if (!polaczenie_ || s_.dostepnosc != OTA_AVAILABLE) return;
        w_toku_ = a; widok_na_ekranie_ = false; odmowa_ = 0;
        pokaz();
    }

    bool czy_wymaga_animacji() const override { return w_toku_ != Akcja::Brak || operacja_jadra(); }
    void krok_animacji(uint64_t teraz) override {
        Panel::krok_animacji(teraz);
        if (w_toku_ != Akcja::Brak) {
            if (!widok_na_ekranie_) { widok_na_ekranie_ = true; return; }          // petla rysuje przed kazdym krokiem: polecenie rusza w nastepnym
            const Akcja a = w_toku_;
            const uint32_t cmd = a == Akcja::Sprawdz ? BWS_OTA_CMD_SPRAWDZ : a == Akcja::Pobierz ? BWS_OTA_CMD_POBIERZ
                               : a == Akcja::Zainstaluj ? BWS_OTA_CMD_INSTALUJ : BWS_OTA_CMD_REBOOT;
            const uint64_t kod = bws_ota_wykonaj_polecenie(cmd);
            w_toku_ = Akcja::Brak;
            sprawdzono_ = a == Akcja::Sprawdz && !kod;
            odmowa_ = uint32_t(kod);
            odczytaj_stan();
        } else if (operacja_jadra() && teraz - odczyt_ns_ >= OKRES_ODCZYTU_NS) { odczyt_ns_ = teraz; odczytaj_stan(); }
    }

    // Standardowa droga zmiany motywu: Okno -> kontrolki. Style wracaja do domyslnych, wiec role kolorow sa nadawane ponownie.
    void zaktualizuj_motyw() override { Panel::zaktualizuj_motyw(); zastosuj_kolory(); }
    void ustaw_skale_dpi(SkalaUI s) override {
        Panel::ustaw_skale_dpi(s);
        for (Etykieta* e : {tytul, znak}) e->ustaw_skale_dpi(SkalaUI::procent(uint32_t(s.procent()) * 140 / 100));     // wieksze pismo: tytul i znak
    }
    void rozmiesc(Prostokat r) override { Panel::rozmiesc(r); uloz(); }
    void obsluz_wcisniecie_klawisza(ZdarzenieKlawiatury& e) override { przewin_klawiszem(e); if (!e.obsluzone) Panel::obsluz_wcisniecie_klawisza(e); }

private:
    BwsOtaStatus s_{};
    bool polaczenie_ = false, sprawdzono_ = false, widok_na_ekranie_ = false;
    Akcja w_toku_ = Akcja::Brak, akcja_glowna_ = Akcja::Brak, akcja_dodatkowa_ = Akcja::Brak;
    uint32_t odmowa_ = 0;                  // kod zwrocony przez polecenie
    uint64_t odczyt_ns_ = 0;
    Widok biezacy_ = Widok::Gotowy;

    static const char* tekst_sekcji(bool rozwinieta) { return rozwinieta ? "▾  Szczegóły techniczne" : "▸  Szczegóły techniczne"; }
    bool operacja_jadra() const {
        return polaczenie_ && (s_.stan == BWS_OTA_STAN_SPRAWDZANIE || s_.stan == BWS_OTA_STAN_POBIERANIE || s_.stan == BWS_OTA_STAN_WERYFIKACJA || s_.stan == BWS_OTA_STAN_INSTALACJA);
    }
    uint32_t kod() const { return s_.stan == BWS_OTA_STAN_BLAD && s_.kod_bledu ? s_.kod_bledu : odmowa_; }

    void zastosuj_kolory() {
        ustaw_kolor_tla(motyw_kolor(MOTYW_KOLOR_OKNOTLO));
        widok->zawartosc().ustaw_kolor_tla(0);
        blad->ustaw_kolor_ramki(motyw_kolor(MOTYW_KOLOR_BLAD));
        linia_stopki->ustaw_kolor_tla(motyw_kolor(MOTYW_KOLOR_RAMKA));
        for (Etykieta* e : {tytul, opis, naglowek_bledu, przyczyna, wskazowka}) kolor(*e, uint32_t(e->znacznik()));
        kolor_znaku(uint32_t(znak->znacznik()));
        for (Wiersze* w : {&informacje, &szczegoly}) for (int i = 0; i < w->n; ++i) {
            w->linia[i]->ustaw_kolor_tla(motyw_kolor(MOTYW_KOLOR_RAMKA));
            kolor(*w->etykieta[i], uint32_t(w->etykieta[i]->znacznik())); kolor(*w->wartosc[i], uint32_t(w->wartosc[i]->znacznik()));
        }
        // Przycisk glowny: akcent motywu. Wylaczony bywa tylko na czas operacji i wyglada wtedy jak wcisniety, bez blysku szarosci.
        kolory_stanu(*glowny, StanWizualny::Normalny, MOTYW_KOLOR_AKCENT, MOTYW_KOLOR_AKCENT, MOTYW_KOLOR_TEKST_AKCENTU);
        kolory_stanu(*glowny, StanWizualny::Najechany, MOTYW_KOLOR_AKCENT_NAJECHANY, MOTYW_KOLOR_AKCENT_NAJECHANY, MOTYW_KOLOR_TEKST_AKCENTU);
        kolory_stanu(*glowny, StanWizualny::Wcisniety, MOTYW_KOLOR_AKCENT_AKTYWNY, MOTYW_KOLOR_AKCENT_AKTYWNY, MOTYW_KOLOR_TEKST_AKCENTU);
        kolory_stanu(*glowny, StanWizualny::Wylaczony, MOTYW_KOLOR_AKCENT_AKTYWNY, MOTYW_KOLOR_AKCENT_AKTYWNY, MOTYW_KOLOR_TEKST_AKCENTU);
        kolory_stanu(*glowny, StanWizualny::Fokus, MOTYW_KOLOR_AKCENT, MOTYW_KOLOR_TEKST, MOTYW_KOLOR_TEKST_AKCENTU);
        // Naglowek sekcji: ten sam przycisk bez tla; ramka tylko jako znak fokusu.
        kolory_stanu(*sekcja, StanWizualny::Normalny, MOTYW_KOLOR_OKNOTLO, MOTYW_KOLOR_OKNOTLO, MOTYW_KOLOR_TEKST);
        kolory_stanu(*sekcja, StanWizualny::Najechany, MOTYW_KOLOR_PODNIESIONY, MOTYW_KOLOR_PODNIESIONY, MOTYW_KOLOR_TEKST);
        kolory_stanu(*sekcja, StanWizualny::Wcisniety, MOTYW_KOLOR_PODNIESIONY, MOTYW_KOLOR_AKCENT, MOTYW_KOLOR_TEKST);
        kolory_stanu(*sekcja, StanWizualny::Fokus, MOTYW_KOLOR_OKNOTLO, MOTYW_KOLOR_AKCENT, MOTYW_KOLOR_TEKST);
        for (Przycisk* b : {glowny, sekcja}) b->styl_stanu(StanWizualny::Fokus).grubosc_ramki = 2;
    }
    void kolor_znaku(uint32_t rola) {
        znak->ustaw_znacznik(rola);
        const uint32_t tlo = motyw_kolor(rola), tekst = motyw_kolor(rola == MOTYW_KOLOR_TEKST_DRUGI ? MOTYW_KOLOR_PANEL : MOTYW_KOLOR_TEKST_AKCENTU);
        if (znak->kolor_tla() != tlo) znak->ustaw_kolor_tla(tlo);
        if (znak->kolor_tekstu() != tekst) znak->ustaw_kolor_tekstu(tekst);
    }

    // --- rozmieszczenie ---
    // Kontrolka jest odrysowywana tylko wtedy, gdy naprawde zmienila miejsce albo rozmiar.
    static void umiesc(Kontrolka& k, Prostokat r) { if (k.obszar() == r) return; k.uniewaznij(); k.rozmiesc(r); k.uniewaznij(); }

    // Uklad wierszy jest po stronie aplikacji, bo Siatka mierzy komorki bez szerokosci kolumny, wiec ucinalaby zawiniety tekst.
    int uloz_wiersze(Wiersze& t, int szer, bool licz) {
        const auto s = skala_dpi_;
        const int px = 18 * s, py = 8 * s, odstep = 24 * s, w = szer - 2 * px;
        int kol = 0;
        for (int i = 0; i < t.n; ++i) if (t.etykieta[i]->czy_widoczna()) { const int e = CzcionkaUI::zmierz_tekst(t.etykieta[i]->tekst(), s); if (e > kol) kol = e; }
        if (kol > w * 45 / 100) kol = w * 45 / 100;
        const int wart = w - kol - odstep > 1 ? w - kol - odstep : 1;
        int y = 6 * s;
        for (int i = 0; i < t.n; ++i) {
            const bool widoczny = t.etykieta[i]->czy_widoczna();
            if (!licz) { t.linia[i]->ustaw_widoczna(widoczny && y > 6 * s); if (widoczny) umiesc(*t.linia[i], Prostokat(px, y, w, 1)); }
            if (!widoczny) continue;
            const int he = wysokosc_dla(*t.etykieta[i], kol), hw = wysokosc_dla(*t.wartosc[i], wart);
            if (!licz) { umiesc(*t.etykieta[i], Prostokat(px, y + py, kol, he)); umiesc(*t.wartosc[i], Prostokat(px + kol + odstep, y + py, wart, hw)); }
            y += (he > hw ? he : hw) + 2 * py;
        }
        return y + 6 * s;
    }
    // Karta ma zawsze miejsce na dwa wiersze opisu i na pasek postepu, wiec rozpoczecie operacji nie przesuwa reszty okna.
    int uloz_karte(int szer, bool licz) {
        const auto s = skala_dpi_;
        const int p = 18 * s, d = 44 * s, x = p + d + 16 * s, w = szer - x - p > 1 ? szer - x - p : 1, dwa = 2 * CzcionkaUI::pobierz_wysokosc(s);
        const int ht = wysokosc_dla(*tytul, w), ho = wysokosc_dla(*opis, w), tekst = ht + 4 * s + (ho > dwa ? ho : dwa), wys = 2 * p + (tekst > d ? tekst : d);
        if (!licz) {
            umiesc(*znak, Prostokat(p, p, d, d)); umiesc(*tytul, Prostokat(x, p, w, ht)); umiesc(*opis, Prostokat(x, p + ht + 4 * s, w, ho));
            umiesc(*postep, Prostokat(p, wys - 13 * s, szer - 2 * p, 8 * s));
        }
        return wys;
    }
    int uloz_tresc(int szer, bool licz) {
        const auto s = skala_dpi_;
        const int p = 16 * s, odstep = 12 * s;
        int w = szer - 2 * p;
        if (w > 860 * s) w = 860 * s;                                       // bardzo szerokie okno: czytelna dlugosc wiersza
        if (w < 1) w = 1;
        const int x = (szer - w) / 2;
        int y = p, h = uloz_karte(w, true);
        if (!licz) { umiesc(*karta, Prostokat(x, y, w, h)); (void)uloz_karte(w, false); }
        y += h + odstep;
        if (blad->czy_widoczna()) {
            h = wysokosc_dla(*blad, w);
            if (!licz) { umiesc(*blad, Prostokat(x, y, w, h)); if (blad->czy_brudna()) { blad->rozmiesc(blad->obszar()); blad->uniewaznij(); } }     // nowy tekst mogl przesunac nastepne wiersze
            y += h + odstep;
        }
        h = uloz_wiersze(informacje, w, true);
        if (!licz) { umiesc(*informacje.panel, Prostokat(x, y, w, h)); (void)uloz_wiersze(informacje, w, false); }
        y += h + odstep;
        h = CzcionkaUI::pobierz_wysokosc(s) + 16 * s;
        if (!licz) { const int ws = CzcionkaUI::zmierz_tekst(tekst_sekcji(true), s) + 28 * s; umiesc(*sekcja, Prostokat(x, y, ws < w ? ws : w, h)); }
        y += h;
        if (szczegoly.panel->czy_widoczna()) {
            h = uloz_wiersze(szczegoly, w, true);
            if (!licz) { umiesc(*szczegoly.panel, Prostokat(x, y + 6 * s, w, h)); (void)uloz_wiersze(szczegoly, w, false); }
            y += 6 * s + h;
        }
        return y + p;
    }
    void uloz() {
        if (obszar_.szerokosc <= 0) return;
        const auto s = skala_dpi_;
        const int szer = obszar_.szerokosc, p = 16 * s, odstep = 12 * s, h = CzcionkaUI::pobierz_wysokosc(s) + 16 * s;
        const bool g = glowny->czy_widoczna(), d = dodatkowy->czy_widoczna();
        const auto szer_przycisku = [&](Przycisk* b) { const int w = b->zmierz(Rozmiar(szer, h)).szerokosc; return w < 140 * s ? 140 * s : w; };
        const int pasek = g || d ? h + 24 * s : 0, y = obszar_.wysokosc - pasek, miejsce = szer - 2 * p - (g && d ? odstep : 0), wys = y > 0 ? y : 0;
        int wg = g ? szer_przycisku(glowny) : 0, wd = d ? szer_przycisku(dodatkowy) : 0, x = szer - p;
        if (wg + wd > miejsce && wg + wd > 0) { wg = wg * miejsce / (wg + wd); wd = d ? miejsce - wg : 0; }
        linia_stopki->ustaw_widoczna(pasek > 0);
        if (pasek) umiesc(*linia_stopki, Prostokat(0, y, szer, 1));
        if (g) { x -= wg; umiesc(*glowny, Prostokat(x, y + odstep, wg, h)); x -= odstep; }
        if (d) { x -= wd; umiesc(*dodatkowy, Prostokat(x, y + odstep, wd, h)); }
        int w = szer, ht = uloz_tresc(w, true);
        if (ht > wys) { w -= 14 * s; if (w < 1) w = 1; ht = uloz_tresc(w, true); }
        const Rozmiar tresc(w, ht < wys ? wys : ht);
        if (widok->rozmiar_zawartosci() != tresc) widok->ustaw_rozmiar_zawartosci(tresc);
        umiesc(*widok, Prostokat(0, 0, szer, wys));
        (void)uloz_tresc(w, false);
        widok->pasek_pionowy().ustaw_maly_krok(CzcionkaUI::pobierz_wysokosc(s));
    }
    void przelacz_szczegoly() {
        const bool r = !szczegoly.panel->czy_widoczna();
        szczegoly.panel->ustaw_widoczna(r); sekcja->ustaw_tekst(tekst_sekcji(r));
        uloz();
        if (r) { widok->przewin_do_kontrolki(szczegoly.panel); widok->przewin_do_kontrolki(sekcja); }
    }
    // WidokPrzewijany nie obsluguje klawiatury; klawisz dociera tu od kontrolki z fokusem.
    void przewin_klawiszem(ZdarzenieKlawiatury& e) {
        const int strona = widok->prostokat_widoku().wysokosc * 9 / 10, wiersz = 2 * CzcionkaUI::pobierz_wysokosc(skala_dpi_);
        const int o = e.kod_klawisza == 0x48 ? -wiersz : e.kod_klawisza == 0x50 ? wiersz : e.kod_klawisza == 0x49 ? -strona : e.kod_klawisza == 0x51 ? strona : 0;
        if (o) { widok->przewin_o(0, o); e.obsluzone = true; }
    }

    // --- tresc ---
    Widok wyznacz() const {
        switch (w_toku_) {
            case Akcja::Sprawdz: return Widok::Sprawdzanie;
            case Akcja::Pobierz: return Widok::Pobieranie;
            case Akcja::Zainstaluj: return Widok::Instalacja;
            case Akcja::UruchomPonownie: return Widok::Uruchamianie;
            default: break;
        }
        if (!polaczenie_) return Widok::BrakPolaczenia;
        if (s_.dostepnosc != OTA_AVAILABLE) return Widok::Niedostepne;
        if (odmowa_ && s_.stan != BWS_OTA_STAN_BLAD) return Widok::Blad;     // odmowa bez wpisu w stanie (np. uprawnienia)
        switch (s_.stan) {
            case BWS_OTA_STAN_SPRAWDZANIE: return Widok::Sprawdzanie;
            case BWS_OTA_STAN_DOSTEPNA: return Widok::Dostepna;
            case BWS_OTA_STAN_POBIERANIE: return Widok::Pobieranie;
            case BWS_OTA_STAN_POBRANA: return s_.sha256_ok ? Widok::DoInstalacji : Widok::Dostepna;
            case BWS_OTA_STAN_WERYFIKACJA: return Widok::Weryfikacja;
            case BWS_OTA_STAN_INSTALACJA: return Widok::Instalacja;
            case BWS_OTA_STAN_WYMAGA_RESTARTU: return Widok::Restart;
            case BWS_OTA_STAN_ROLLBACK_WYKRYTY: return Widok::Powrot;
            case BWS_OTA_STAN_BLAD: return Widok::Blad;
            default: break;
        }
        if (sprawdzono_) return Widok::Aktualny;
        return s_.stan_oczekujacego == SLOT_POTWIERDZONY ? Widok::Potwierdzona : Widok::Gotowy;
    }

    struct OpisPrzycisku { Akcja akcja; const char* tekst; bool wlaczony; };
    static void ustaw_przycisk(Przycisk& b, Akcja& pole, const OpisPrzycisku& o) {
        pole = o.akcja;
        if (o.tekst) b.ustaw_tekst(o.tekst);
        b.ustaw_widoczna(o.tekst != nullptr);
        b.ustaw_wlaczona(o.tekst && o.wlaczony);
    }

    void pokaz() {
        const Widok w = biezacy_ = wyznacz();
        const bool dostepne = polaczenie_ && s_.dostepnosc == OTA_AVAILABLE, blad_widoku = w == Widok::Blad || w == Widok::BrakPolaczenia ||
            (w == Widok::Niedostepne && (s_.dostepnosc == OTA_INVALID_DISK_LAYOUT || s_.dostepnosc == OTA_BACKEND_ERROR));
        const bool wlasne = w_toku_ != Akcja::Brak;
        const bool nowa = s_.dostepna_wersja[0] && (w == Widok::Dostepna || w == Widok::Pobieranie || w == Widok::Weryfikacja || w == Widok::DoInstalacji ||
                                                    w == Widok::Instalacja || w == Widok::Restart || w == Widok::Uruchamianie || w == Widok::Blad || w == Widok::Powrot);
        Napis<256> opis_t;
        const char* tytul_t = "";
        const char* znak_t = "…";
        uint32_t rola = MOTYW_KOLOR_AKCENT;
        bool trwa = false;
        const char* czekaj = " Okno odpowie po zakończeniu operacji.";
        OpisPrzycisku g{Akcja::Sprawdz, "Sprawdź aktualizacje", true}, d{Akcja::Brak, nullptr, true};
        switch (w) {
            case Widok::Gotowy:
                tytul_t = "Sprawdź dostępność aktualizacji"; opis_t << "Bursztyn OS " << s_.biezaca_wersja << " działa prawidłowo."; rola = MOTYW_KOLOR_TEKST_DRUGI; break;
            case Widok::Sprawdzanie:
                tytul_t = "Sprawdzanie aktualizacji"; opis_t << "Trwa odczyt wykazu i sprawdzanie jego podpisu." << czekaj; trwa = true;
                g = {Akcja::Brak, "Sprawdź aktualizacje", false};
                if (wlasne) { g.tekst = glowny->tekst(); if (dodatkowy->czy_widoczna()) d = {Akcja::Brak, dodatkowy->tekst(), false}; }   // krotkie sprawdzenie nie przestawia przyciskow
                break;
            case Widok::Aktualny:
                tytul_t = "Masz najnowszą wersję"; opis_t << "W wykazie nie ma wersji nowszej niż " << s_.biezaca_wersja << "."; znak_t = "✓"; rola = MOTYW_KOLOR_SUKCES; break;
            case Widok::Dostepna:
                tytul_t = "Dostępna aktualizacja"; opis_t << "Możesz pobrać Bursztyn OS " << s_.dostepna_wersja << ". Obecna wersja pozostanie na dysku."; znak_t = "↓";
                g = {Akcja::Pobierz, "Pobierz aktualizację", true}; d = {Akcja::Sprawdz, "Sprawdź ponownie", true}; break;
            case Widok::Pobieranie:
                tytul_t = "Pobieranie i sprawdzanie pakietu"; opis_t << "Pakiet jest kopiowany i porównywany z podpisanym wykazem." << czekaj; trwa = true; znak_t = "↓";
                g = {Akcja::Brak, "Pobierz aktualizację", false}; break;
            case Widok::Weryfikacja:
                tytul_t = "Weryfikacja pakietu"; opis_t << "Trwa porównywanie pakietu z podpisanym wykazem." << czekaj; trwa = true;
                g = {Akcja::Brak, "Zainstaluj aktualizację", false}; break;
            case Widok::DoInstalacji:
                tytul_t = "Aktualizacja gotowa do instalacji"; opis_t << "Pakiet wersji " << s_.dostepna_wersja << " jest pobrany i sprawdzony. Instalacja zajmie nieużywany slot, a obecna wersja zostanie bez zmian.";
                znak_t = "↓"; g = {Akcja::Zainstaluj, "Zainstaluj aktualizację", true}; break;
            case Widok::Instalacja:
                tytul_t = "Instalowanie aktualizacji"; opis_t << "Nowa wersja trafia do nieużywanego slotu. Nie wyłączaj komputera." << czekaj; trwa = true; znak_t = "↓";
                g = {Akcja::Brak, "Zainstaluj aktualizację", false}; break;
            case Widok::Restart:
                tytul_t = "Uruchom system ponownie"; opis_t << "Wersja " << (s_.dostepna_wersja[0] ? s_.dostepna_wersja : "docelowa")
                     << " jest zainstalowana. Zapisz pracę i uruchom system ponownie. Jeśli nowa wersja nie ruszy, wróci obecna.";
                znak_t = "↺"; g = {Akcja::UruchomPonownie, "Uruchom ponownie", true}; break;
            case Widok::Uruchamianie:
                tytul_t = "Ponowne uruchamianie"; opis_t << "System zaraz uruchomi się ponownie."; trwa = true; znak_t = "↺";
                g = {Akcja::Brak, "Uruchom ponownie", false}; break;
            case Widok::Potwierdzona:
                tytul_t = "Aktualizacja zakończona"; opis_t << "Bursztyn OS " << s_.biezaca_wersja << " uruchomił się poprawnie i jest wersją potwierdzoną."; znak_t = "✓"; rola = MOTYW_KOLOR_SUKCES; break;
            case Widok::Powrot:
                tytul_t = "Przywrócono poprzednią wersję"; opis_t << "Nowa wersja nie uruchomiła się poprawnie, więc system wrócił do wersji " << s_.biezaca_wersja << ". Twoje pliki są bez zmian.";
                znak_t = "↺"; rola = MOTYW_KOLOR_OSTRZEZENIE; break;
            case Widok::Blad: {
                tytul_t = "Operacja nie powiodła się"; opis_t << "Działa nadal wersja " << s_.biezaca_wersja << "."; znak_t = "!"; rola = MOTYW_KOLOR_BLAD;
                g = {Akcja::Sprawdz, "Sprawdź ponownie", true};
                if (kod() == BWS_OTA_BLAD_ODCZYTU) d = {Akcja::UruchomPonownie, "Uruchom ponownie", true};
                break; }
            case Widok::BrakPolaczenia:
                tytul_t = "Nie można odczytać stanu aktualizacji"; opis_t << "Jądro nie udostępniło stanu aktualizacji."; znak_t = "!"; rola = MOTYW_KOLOR_BLAD;
                g = {Akcja::OdczytajStan, "Spróbuj ponownie", true}; break;
            case Widok::Niedostepne:
                g = {Akcja::Brak, nullptr, true}; rola = blad_widoku ? MOTYW_KOLOR_BLAD : MOTYW_KOLOR_TEKST_DRUGI; if (blad_widoku) znak_t = "!";
                tytul_t = "Aktualizacje są niedostępne";
                opis_t << (s_.dostepnosc == OTA_UNAVAILABLE_LIVE_ENVIRONMENT ? "System działa z nośnika instalacyjnego. Zainstaluj Bursztyn OS na dysku, aby go aktualizować."
                         : s_.dostepnosc == OTA_UNAVAILABLE_LEGACY_LAYOUT ? "Ta instalacja nie ma dwóch slotów systemu, więc nie da się jej bezpiecznie aktualizować."
                         : "Aktualizacja jest zablokowana, a system działa bez zmian.");
                break;
        }
        ustaw_przycisk(*glowny, akcja_glowna_, g);
        ustaw_przycisk(*dodatkowy, akcja_dodatkowa_, d);
        // Procent tylko wtedy, gdy podalo go jadro. Wlasne polecenie nie zna postepu, a po bledzie paska nie ma.
        const bool procent = trwa && !wlasne && s_.postep_procent > 0 && s_.postep_procent <= 100;
        Napis<96> tytul_n; tytul_n << tytul_t;
        if (procent) tytul_n << " (" << uint64_t(s_.postep_procent) << "%)";
        znak->ustaw_tekst(znak_t); kolor_znaku(rola);
        tytul->ustaw_tekst(tytul_n.t); opis->ustaw_tekst(opis_t.t);
        postep->ustaw_widoczna(trwa);
        postep->ustaw_tryb_nieokreslony(trwa && !procent);
        postep->ustaw_wartosc(procent ? s_.postep_procent : 0);
        // Wlasne polecenie dopiero rusza: dane i ewentualny poprzedni blad zostaja na miejscu do odpowiedzi jadra.
        if (wlasne) { naglowek_bledu->ustaw_tekst("Poprzedni błąd"); uloz(); return; }

        blad->ustaw_widoczna(blad_widoku);
        if (blad_widoku) {
            naglowek_bledu->ustaw_tekst("Przyczyna");
            przyczyna->ustaw_tekst(!polaczenie_ ? "Brak odpowiedzi podsystemu aktualizacji (BWS)." : s_.stan == BWS_OTA_STAN_BLAD && s_.komunikat[0] ? s_.komunikat
                                   : odmowa_ == BWS_OTA_BLAD_BRAK_UPRAWNIEN ? "Jądro odmówiło wykonania polecenia." : "Jądro nie wykonało polecenia.");
            wskazowka->ustaw_tekst(!polaczenie_ ? "Zamknij okno i otwórz je ponownie. Jeśli to nie pomoże, uruchom system ponownie." : wskazowka_bledu(kod()));
        }

        Wiersze& i = informacje;
        const bool bez_nowszej = w == Widok::Aktualny || w == Widok::Potwierdzona;
        for (int n = DOSTEPNA; n <= SUMA; ++n) i.pokaz_wiersz(n, dostepne);          // bez kolumny samych kresek
        i.pokaz_wiersz(ROZMIAR, dostepne && !bez_nowszej); i.pokaz_wiersz(SUMA, dostepne && !bez_nowszej);
        i.ustaw(ZAINSTALOWANA, s_.biezaca_wersja);
        i.ustaw(DOSTEPNA, !dostepne ? "" : nowa ? s_.dostepna_wersja : bez_nowszej ? "Brak nowszej" : w == Widok::Blad ? "Nieustalona" : "Jeszcze niesprawdzona",
                nowa ? MOTYW_KOLOR_TEKST : MOTYW_KOLOR_TEKST_DRUGI);
        i.ustaw(ROZMIAR, dostepne && nowa && s_.rozmiar_pakietu ? rozmiar_tekst(s_.rozmiar_pakietu).t : "");
        i.ustaw(KANAL, dostepne ? s_.kanal : "");
        const bool zly_podpis = s_.stan == BWS_OTA_STAN_BLAD && s_.kod_bledu == BWS_OTA_BLAD_PODPISU, zla_suma = s_.stan == BWS_OTA_STAN_BLAD && s_.kod_bledu == BWS_OTA_BLAD_SHA256;
        // "Poprawny" i "Potwierdzona" wylacznie z pol ustawionych przez jadro po rzeczywistej weryfikacji.
        i.ustaw(PODPIS, !dostepne ? "" : zly_podpis ? "Niepoprawny" : s_.podpis_ok ? "Poprawny" : w == Widok::Blad ? "Niepotwierdzony" : "Jeszcze niesprawdzony",
                zly_podpis ? MOTYW_KOLOR_BLAD : s_.podpis_ok ? MOTYW_KOLOR_SUKCES : MOTYW_KOLOR_TEKST_DRUGI);
        i.ustaw(SUMA, !dostepne ? "" : zla_suma ? "Niezgodna z wykazem" : s_.sha256_ok ? "Potwierdzona" : nowa ? "Sprawdzana przy pobieraniu" : "",
                zla_suma ? MOTYW_KOLOR_BLAD : s_.sha256_ok ? MOTYW_KOLOR_SUKCES : MOTYW_KOLOR_TEKST_DRUGI);

        Wiersze& sz = szczegoly;
        const bool czeka = s_.stan_oczekujacego == SLOT_OCZEKUJE;
        sz.ustaw(AKTYWNY, polaczenie_ ? slot_tekst(s_.aktywny_slot) : "");
        sz.ustaw(POTWIERDZONY, dostepne ? s_.slot_potwierdzony ? slot_tekst(uint8_t(s_.slot_potwierdzony - 1)) : "Nieznany" : "");
        sz.ustaw(DOCELOWY, dostepne ? slot_tekst(s_.nieaktywny_slot) : "");
        sz.ustaw(OCZEKUJE, !dostepne ? "" : !czeka ? "Brak" : s_.slot_oczekujacy == 1 ? "Slot B czeka na pierwszy start" : "Slot A czeka na pierwszy start");
        sz.ustaw(POWROT, !dostepne ? "" : s_.rollback_wykryty ? "Wykonany po nieudanym starcie" : czeka ? "Gotowy, jeśli nowa wersja nie ruszy" : "Nie był potrzebny",
                s_.rollback_wykryty ? MOTYW_KOLOR_OSTRZEZENIE : MOTYW_KOLOR_TEKST);
        sz.ustaw(MIEJSCE, dostepne ? "Sektory 2046 i 2047 dysku, dwie kopie" : "");
        sz.ustaw(ALG_PODPISU, "RSA-2048 z SHA-256");
        sz.ustaw(ALG_SUMY, "SHA-256");
        sz.ustaw(PLIK, dostepne ? s_.plik_pakietu : "");
        Napis<48> k; k << kod() << (kod() ? " (szczegóły w dzienniku jądra)" : "");
        sz.ustaw(KOD, k.t);
        sz.pokaz_wiersz(KOD, blad_widoku && kod());
        uloz();
    }
};

class OknoAktualizacji : public Okno {
public:
    static constexpr int SZER = 760, WYS = 640, MIN_SZER = 480, MIN_WYS = 380;
    PanelAktualizacji* panel;
    OknoAktualizacji() : Okno("Aktualizacje Systemu", SZER, WYS) {
        ustaw_minimalny_rozmiar(MIN_SZER, MIN_WYS);
        panel = new PanelAktualizacji;
        ustaw_kontrolke_glowna(panel);
        ustaw_fokus(panel->glowny->czy_moze_miec_fokus() ? panel->glowny : panel->sekcja);
    }
    ~OknoAktualizacji() override { delete panel; }          // Okno zwalnia tylko wlasny, domyslny korzen
};
} // namespace Aktualizacje
