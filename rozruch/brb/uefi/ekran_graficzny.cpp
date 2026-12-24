#include "ekran_graficzny.h"

#include "mapa_uefi.h"
#include "../wspolne/pamiec_podstawowa.h"

namespace brb {

namespace {

constexpr EFI_GUID GUID_GOP_EKRANU = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
constexpr EFI_GUID GUID_SCIEZKI = EFI_DEVICE_PATH_PROTOCOL_GUID;

// Grafit i neutralny jasny tekst. Bursztyn logotypu (jadro/gui/ekran_powitalny.h, AKCENT) tylko tam, gdzie cos znaczy:
// logo, znacznik wybranej pozycji, tytul ekranu bledu.
constexpr uint32_t K_TLO = 0x17181B, K_WYBOR = 0x282A2F, K_BURSZTYN = 0xFF8A00, K_BIEL = 0xF2F2F3, K_TEKST = 0xC9CBCF,
                   K_SZARY = 0x9DA0A6, K_CICHY = 0x82868D, K_TOR = 0x2E3035;

// Wymiary przy skali 1 [px].
constexpr uint32_t MARGINES = 20, STREFA_STOPKI = 56, POD_LOGO = 20, WYS_TYTULU = 34, BAZA_TYTULU = 28, WYS_LINII = 24,
                   BAZA_LINII = 18, ODSTEP = 32, ODSTEP_BLEDU = 24, ODSTEP_LINII = 12, WCIECIE = 24, KOLUMNA_NUMERU = 30,
                   ZNACZNIK = 3;

bool istnieje(const EFI_BOOT_SERVICES* bs) { return bs->LocateHandleBuffer && bs->HandleProtocol && bs->FreePool; }

// Jeden ekran sprzetowy (uchwyt ze sciezka urzadzenia) albo, bez takich, jedyny uchwyt w ogole.
BladEkranu znajdz_gop(EFI_BOOT_SERVICES* bs, EFI_GRAPHICS_OUTPUT_PROTOCOL** wynik) {
    UINTN n = 0;
    EFI_HANDLE* uchwyty = nullptr;
    const EFI_STATUS st = bs->LocateHandleBuffer(ByProtocol, &GUID_GOP_EKRANU, nullptr, &n, &uchwyty);
    if (EFI_ERROR(st) || !uchwyty) return BladEkranu::BrakGop;
    EFI_GRAPHICS_OUTPUT_PROTOCOL *sprzet = nullptr, *inny = nullptr;
    uint32_t sprzetowe = 0, inne = 0;
    for (UINTN i = 0; i < n && i < EKRAN_MAKS_UCHWYTOW; ++i) {
        VOID *g = nullptr, *sc = nullptr;
        if (EFI_ERROR(bs->HandleProtocol(uchwyty[i], &GUID_GOP_EKRANU, &g)) || !g) continue;
        if (!EFI_ERROR(bs->HandleProtocol(uchwyty[i], &GUID_SCIEZKI, &sc)) && sc) {
            ++sprzetowe;
            sprzet = static_cast<EFI_GRAPHICS_OUTPUT_PROTOCOL*>(g);
        } else {
            ++inne;
            inny = static_cast<EFI_GRAPHICS_OUTPUT_PROTOCOL*>(g);
        }
    }
    (void)bs->FreePool(uchwyty);
    if (n > EKRAN_MAKS_UCHWYTOW || sprzetowe > 1 || (sprzetowe == 0 && inne > 1)) return BladEkranu::WieleEkranow;
    *wynik = sprzetowe ? sprzet : inny;
    return *wynik ? BladEkranu::Brak : BladEkranu::BrakGop;
}

bool odczytaj_tryb(const EFI_GRAPHICS_OUTPUT_PROTOCOL* g, TrybGop* t) {
    const EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE* m = g->Mode;
    if (!m || !m->Info || m->SizeOfInfo < sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION) || m->Mode >= m->MaxMode) return false;
    const EFI_GRAPHICS_OUTPUT_MODE_INFORMATION& i = *m->Info;
    *t = TrybGop{m->Mode, i.HorizontalResolution, i.VerticalResolution, i.PixelFormat, i.PixelInformation.RedMask,
                 i.PixelInformation.GreenMask, i.PixelInformation.BlueMask, i.PixelInformation.ReservedMask,
                 i.PixelsPerScanLine};
    return true;
}

// Bufor ramki moze lezec tylko w MMIO, pamieci zarezerwowanej albo poza mapa. Kazdy inny typ to czyjas pamiec.
void szukaj_kolizji(void* k, const WpisMapy& w) {
    if (w.klasa != KlasaPamieci::Mmio && w.klasa != KlasaPamieci::Zarezerwowana) *static_cast<bool*>(k) = true;
}

BladEkranu sprawdz_mape(EFI_BOOT_SERVICES* bs, uint64_t od, uint64_t do_) {
    MigawkaMapy m;
    brb_memset(&m, 0, sizeof(m));
    const WynikMapy w = pobierz_migawke_mapy(bs, &m);
    bool kolizja = false;
    if (w.blad == BladPobraniaMapy::Brak) (void)wpisy_w_zakresie(m.widok, od, do_, szukaj_kolizji, &kolizja);
    const EFI_STATUS z = zwolnij_migawke_mapy(bs, &m);
    if (w.blad != BladPobraniaMapy::Brak || EFI_ERROR(z)) return BladEkranu::MapaPamieci;
    return kolizja ? BladEkranu::KolizjaPamieci : BladEkranu::Brak;
}

uint32_t px(const Czcionka& c, uint32_t skala, const Wiersz& w) { return szerokosc_tekstu(c, skala, w.b, w.n); }

// Skraca wiersz do 'maks' pikseli; skrocony konczy sie wielokropkiem.
void zmiesc(Wiersz& w, const Czcionka& c, uint32_t skala, uint32_t maks) {
    if (px(c, skala, w) <= maks) return;
    while (w.n > 1) {
        --w.n;
        w.b[w.n - 1] = u'\u2026';
        if (px(c, skala, w) <= maks) break;
    }
    w.b[w.n] = 0;
}

// Podzial na wiersze po spacjach; slowo dluzsze od wiersza jest dzielone. Wywoluje f(poczatek, dlugosc).
template <typename F>
void zawijaj(const Czcionka& c, uint32_t skala, const char16_t* t, uint32_t n, uint32_t maks, F f) {
    uint32_t od = 0;
    while (od < n) {
        uint32_t koniec = od, spacja = 0;
        while (koniec < n && szerokosc_tekstu(c, skala, t + od, koniec - od + 1) <= maks) {
            if (t[koniec] == u' ') spacja = koniec;
            ++koniec;
        }
        if (koniec == od) ++koniec;                                    // zawsze postep
        if (koniec < n && t[koniec] != u' ' && spacja > od) koniec = spacja;
        f(od, koniec - od);
        od = koniec;
        while (od < n && t[od] == u' ') ++od;
    }
}

}  // namespace

const char* opis_bledu_ekranu(BladEkranu b) {
    switch (b) {
        case BladEkranu::Brak: return "brak bledu";
        case BladEkranu::Zasoby: return "uszkodzone zasoby graficzne";
        case BladEkranu::BrakUslug: return "firmware bez uslug wyszukiwania protokolow";
        case BladEkranu::BrakGop: return "brak protokolu GOP";
        case BladEkranu::WieleEkranow: return "wiecej niz jeden ekran GOP";
        case BladEkranu::ZlyTryb: return "niepoprawny opis biezacego trybu GOP";
        case BladEkranu::Bufor: return "bufor ramki odrzucony";
        case BladEkranu::NiewyrownanyAdres: return "niewyrownany adres bufora ramki";
        case BladEkranu::ZaMalyEkran: return "za maly ekran";
        case BladEkranu::MapaPamieci: return "brak wiarygodnej mapy pamieci";
        case BladEkranu::KolizjaPamieci: return "bufor ramki nachodzi na uzywana pamiec";
        case BladEkranu::BrakDostepu: return "bufor ramki niedostepny";
        case BladEkranu::TrybZmieniony: return "firmware zmienilo tryb obrazu";
        case BladEkranu::BrakMiejsca: return "menu nie miesci sie na ekranie";
    }
    return "?";
}

PlanGrafiki zaplanuj_grafike(uint32_t szer, uint32_t wys, uint32_t liczba, uint32_t srednia, uint32_t mala) {
    PlanGrafiki p{};
    if (szer < EKRAN_MIN_SZER || wys < EKRAN_MIN_WYS || szer > GOP_MAKS_WYMIAR || wys > GOP_MAKS_WYMIAR || liczba == 0 ||
        liczba > MENU_MAKS_POZYCJI)
        return p;
    // Od najladniejszego do najciasniejszego; 'min' = ile pozycji musi byc widac naraz (0 = wszystkie).
    struct Wariant { uint32_t logo; bool mala; uint32_t min; };
    static constexpr Wariant WARIANTY[] = {{124, false, 0}, {96, false, 0}, {72, false, 0}, {72, true, 0}, {0, false, 0},
                                           {0, true, 0},    {72, false, 6}, {0, false, 4},  {0, true, 1}};
    uint32_t s = wys / 700 < szer / 1000 ? wys / 700 : szer / 1000;
    if (s < 1) s = 1;
    if (s > PLOTNO_MAKS_SKALA) s = PLOTNO_MAKS_SKALA;
    const uint32_t dostepne = wys - (MARGINES + STREFA_STOPKI) * s;
    for (const Wariant& w : WARIANTY) {
        const uint32_t wiersz = w.mala ? 32 : 44, krok = w.mala ? 34 : 48;
        uint32_t logo = w.logo * s;
        if (logo > zasoby::LOGO.wys) logo = zasoby::LOGO.wys;
        const uint32_t stale = (logo ? logo + POD_LOGO * s : 0) + (WYS_TYTULU + 2 * ODSTEP + 2 * WYS_LINII + ODSTEP_LINII) * s;
        if (stale + wiersz * s > dostepne) continue;
        uint32_t widoczne = (dostepne - stale - wiersz * s) / (krok * s) + 1;
        if (widoczne > liczba) widoczne = liczba;
        if (widoczne < (w.min && w.min < liczba ? w.min : liczba)) continue;
        const uint32_t pozycje = ((widoczne - 1) * krok + wiersz) * s;
        uint32_t y = MARGINES * s + (dostepne - stale - pozycje) / 2;
        p.skala = s;
        p.mala_pozycja = w.mala;
        p.wys_logo = logo;
        p.y_logo = int32_t(y);
        if (logo) y += logo + POD_LOGO * s;
        p.y_tytul = int32_t(y + BAZA_TYTULU * s);
        y += (WYS_TYTULU + ODSTEP) * s;
        p.y_panel = int32_t(y);
        p.wys_pozycji = wiersz * s;
        p.krok_pozycji = krok * s;
        p.widoczne = widoczne;
        y += pozycje + ODSTEP * s;
        p.y_start = int32_t(y + BAZA_LINII * s);
        p.y_pomoc = int32_t(y + (WYS_LINII + ODSTEP_LINII + BAZA_LINII) * s);
        p.y_stopka = int32_t(wys - (MARGINES + 5) * s);
        // Lista to jeden blok: numer i najszersza nazwa lezy na osi ekranu, a tlo zaznaczenia wystaje po rowno.
        const uint32_t maks = szer - 2 * (MARGINES + WCIECIE) * s - KOLUMNA_NUMERU * s;
        const uint32_t nazwa = w.mala ? mala : srednia;
        p.szer_nazwy = nazwa < maks / s ? nazwa * s : maks;
        p.szer_panel = p.szer_nazwy + (KOLUMNA_NUMERU + 2 * WCIECIE) * s;
        p.x_panel = int32_t((szer - p.szer_panel) / 2);
        p.x_tresc = p.x_panel + int32_t(WCIECIE * s);
        p.ok = true;
        return p;
    }
    return p;
}

BladEkranu EkranGraficzny::otworz(const ZadanieEkranu& z, LogSzeregowy& log) {
    gop_ = nullptr;
    pierwsza_ = 0;
    blad_bufora_ = BladGrafiki::Brak;
    if (!zasoby_grafiki_poprawne()) return BladEkranu::Zasoby;
    if (!istnieje(z.bs)) return BladEkranu::BrakUslug;
    EFI_GRAPHICS_OUTPUT_PROTOCOL* g = nullptr;
    BladEkranu b = znajdz_gop(z.bs, &g);
    if (b != BladEkranu::Brak) return b;
    TrybGop t;
    if (!odczytaj_tryb(g, &t)) return BladEkranu::ZlyTryb;
    blad_bufora_ = waliduj_framebuffer(t, g->Mode->FrameBufferBase, g->Mode->FrameBufferSize, z.bity_fizyczne, &fb_);
    if (blad_bufora_ != BladGrafiki::Brak) return BladEkranu::Bufor;
    if (fb_.adres & 3) return BladEkranu::NiewyrownanyAdres;
    if (fb_.szerokosc < z.min_szer || fb_.wysokosc < z.min_wys) return BladEkranu::ZaMalyEkran;
    const uint64_t koniec = fb_.adres + fb_.rozmiar_widoczny;              // bez przepelnienia: waliduj_framebuffer
    const uint64_t obraz = reinterpret_cast<uintptr_t>(z.obraz->ImageBase);
    if (fb_.adres < obraz + z.obraz->ImageSize && obraz < koniec) return BladEkranu::KolizjaPamieci;
    b = sprawdz_mape(z.bs, fb_.adres, koniec);
    if (b != BladEkranu::Brak) return b;
    uint8_t* wsk = z.pamiec->wskaznik ? z.pamiec->wskaznik(z.pamiec->kontekst, fb_.adres, fb_.rozmiar_widoczny) : nullptr;
    if (!wsk) return BladEkranu::BrakDostepu;
    p_ = Plotno{reinterpret_cast<volatile uint32_t*>(wsk), fb_.szerokosc, fb_.wysokosc, fb_.pitch / 4};
    gop_ = g;
    log.tekst("[BRB] grafika: GOP tryb ");
    log.dziesietnie(fb_.numer_trybu);
    log.znak(' ');
    log.dziesietnie(fb_.szerokosc);
    log.znak('x');
    log.dziesietnie(fb_.wysokosc);
    log.tekst(" pitch=");
    log.dziesietnie(fb_.pitch);
    log.tekst(" FB=");
    log.hex(fb_.adres);
    log.linia(" (tryb biezacy, bez SetMode)");
    return BladEkranu::Brak;
}

bool EkranGraficzny::sprawny() const {
    TrybGop t;
    if (!gop_ || !odczytaj_tryb(gop_, &t)) return false;
    return t.numer == fb_.numer_trybu && t.szerokosc == fb_.szerokosc && t.wysokosc == fb_.wysokosc &&
           t.format == fb_.format_gop && format_zgodny(t) == BladGrafiki::Brak && t.piksele_na_linie == fb_.pitch / 4 &&
           gop_->Mode->FrameBufferBase == fb_.adres && gop_->Mode->FrameBufferSize == fb_.rozmiar_firmware;
}

void EkranGraficzny::tekst(const Czcionka& c, uint32_t skala, int32_t y, const Wiersz& w, uint32_t kolor) {
    rysuj_tekst(p_, c, skala, (int32_t(p_.szer) - int32_t(px(c, skala, w))) / 2, y, w.b, w.n, kolor, K_TLO);
}

void EkranGraficzny::naglowek(const PlanGrafiki& u, const char* tytul, uint32_t kolor) {
    rysuj_prostokat(p_, 0, 0, int32_t(p_.szer), int32_t(p_.wys), K_TLO);
    if (u.wys_logo)
        rysuj_maske(p_, zasoby::LOGO,
                    int32_t((p_.szer - szerokosc_maski(zasoby::LOGO, u.wys_logo)) / 2), u.y_logo,
                    u.wys_logo, K_BURSZTYN, K_TLO);
    Wiersz t, st;
    t.utf8(tytul, MAKS_TEKST, false);
    tekst(zasoby::DUZA, u.skala, u.y_tytul, t, kolor);
    st.utf8(BPR_STOPKA(" · "), MAKS_TEKST, false);
    tekst(zasoby::MALA, u.skala, u.y_stopka, st, K_CICHY);
}

void EkranGraficzny::okno(const StanMenu& s) {
    if (s.wybrana < pierwsza_) pierwsza_ = s.wybrana;
    if (s.wybrana >= pierwsza_ + plan_.widoczne) pierwsza_ = s.wybrana - plan_.widoczne + 1;
}

void EkranGraficzny::pozycja(const StanMenu& s, uint32_t i) {
    const bool wybrana = i == s.wybrana;
    const uint32_t k = plan_.skala, tlo = wybrana ? K_WYBOR : K_TLO;
    const Czcionka& c = plan_.mala_pozycja ? zasoby::MALA : zasoby::SREDNIA;
    const int32_t y = plan_.y_panel + int32_t((i - pierwsza_) * plan_.krok_pozycji);
    const int32_t baza = y + int32_t((plan_.mala_pozycja ? 22 : 31) * k);
    rysuj_prostokat(p_, plan_.x_panel, y, int32_t(plan_.szer_panel), int32_t(plan_.wys_pozycji), tlo);
    if (wybrana) rysuj_prostokat(p_, plan_.x_panel, y, int32_t(ZNACZNIK * k), int32_t(plan_.wys_pozycji), K_BURSZTYN);
    const int32_t x = plan_.x_tresc;
    if (i < 9) {                                                          // skroty tylko 1-9
        const char16_t cyfra = char16_t(u'1' + i);
        rysuj_tekst(p_, c, k, x, baza, &cyfra, 1, K_SZARY, tlo);
    }
    Wiersz n;
    n.utf8(s.opis.nazwy[i], MAKS_TEKST, false);
    zmiesc(n, c, k, plan_.szer_nazwy);
    rysuj_tekst(p_, c, k, x + int32_t(KOLUMNA_NUMERU * k), baza, n.b, n.n, wybrana ? K_BIEL : K_TEKST, tlo);
}

void EkranGraficzny::pozycje(const StanMenu& s) {
    for (uint32_t i = pierwsza_; i < pierwsza_ + plan_.widoczne; ++i) pozycja(s, i);
    if (plan_.widoczne < s.opis.liczba) {                                 // pasek polozenia obok listy
        const uint32_t wys = (plan_.widoczne - 1) * plan_.krok_pozycji + plan_.wys_pozycji;
        const int32_t x = plan_.x_panel + int32_t(plan_.szer_panel + 8 * plan_.skala), sz = int32_t(4 * plan_.skala);
        rysuj_prostokat(p_, x, plan_.y_panel, sz, int32_t(wys), K_TOR);
        rysuj_prostokat(p_, x, plan_.y_panel + int32_t(wys * pierwsza_ / s.opis.liczba), sz,
                        int32_t(wys * plan_.widoczne / s.opis.liczba), K_SZARY);
    }
}

// Wiersz znika, gdy uzytkownik przejmie wybor: brak odliczania mowi to samo co napis o zatrzymaniu.
void EkranGraficzny::odliczanie(const StanMenu& s) {
    const uint32_t k = plan_.skala;
    rysuj_prostokat(p_, 0, plan_.y_start - int32_t(BAZA_LINII * k), int32_t(p_.szer), int32_t(WYS_LINII * k), K_TLO);
    if (s.wstrzymane) return;
    Wiersz w;
    w.ascii("Start za ");
    w.liczba(s.pozostalo_s);
    w.ascii(" s");
    tekst(zasoby::MALA, k, plan_.y_start, w, K_TEKST);
}

// Nazwy klawiszy jasniejsze od opisu czynnosci.
void EkranGraficzny::pomoc() {
    static constexpr struct { const char* t; uint32_t kolor; } CZESCI[] = {
        {"↑ ↓", K_TEKST}, {"  Wybierz", K_SZARY}, {"      Enter", K_TEKST}, {"  Uruchom", K_SZARY}};
    const uint32_t k = plan_.skala;
    Wiersz w[4];
    uint32_t szer = 0;
    for (uint32_t i = 0; i < 4; ++i) {
        w[i].utf8(CZESCI[i].t, MAKS_TEKST, false);
        szer += px(zasoby::MALA, k, w[i]);
    }
    int32_t x = (int32_t(p_.szer) - int32_t(szer)) / 2;
    for (uint32_t i = 0; i < 4; ++i)
        x += int32_t(rysuj_tekst(p_, zasoby::MALA, k, x, plan_.y_pomoc, w[i].b, w[i].n, CZESCI[i].kolor, K_TLO));
}

bool EkranGraficzny::menu(const StanMenu& s) {
    if (!sprawny()) return false;
    uint32_t srednia = 0, mala = 0;
    for (uint32_t i = 0; i < s.opis.liczba; ++i) {
        Wiersz w;
        w.utf8(s.opis.nazwy[i], MAKS_TEKST, false);
        const uint32_t a = px(zasoby::SREDNIA, 1, w), b = px(zasoby::MALA, 1, w);
        if (a > srednia) srednia = a;
        if (b > mala) mala = b;
    }
    plan_ = zaplanuj_grafike(p_.szer, p_.wys, s.opis.liczba, srednia, mala);
    if (!plan_.ok) return false;
    okno(s);
    naglowek(plan_, TYTUL_MENU, K_BIEL);
    pozycje(s);
    odliczanie(s);
    pomoc();
    return true;
}

bool EkranGraficzny::przenies(const StanMenu& s, uint32_t poprzednia) {
    if (!sprawny() || !plan_.ok) return false;
    const uint32_t okno_przed = pierwsza_;
    okno(s);
    if (pierwsza_ != okno_przed) {
        pozycje(s);
    } else {
        pozycja(s, poprzednia);
        pozycja(s, s.wybrana);
    }
    return true;
}

bool EkranGraficzny::start(const StanMenu& s) {
    if (!sprawny() || !plan_.ok) return false;
    odliczanie(s);
    return true;
}

bool EkranGraficzny::uruchamianie(RodzajWpisu rodzaj, const char* nazwa) {
    if (!sprawny() || !plan_.ok) return false;
    naglowek(plan_, TYTUL_MENU, K_BIEL);
    const uint32_t k = plan_.skala;
    Wiersz w;
    zloz_uruchamianie(w, rodzaj, nazwa, false);
    w.znak(u'\u2026');
    zmiesc(w, zasoby::SREDNIA, k, p_.szer - 2 * MARGINES * k);
    tekst(zasoby::SREDNIA, k, plan_.y_panel + int32_t(31 * k), w, K_TEKST);
    return true;
}

bool EkranGraficzny::blad(const char* const* linie, uint32_t liczba) {
    if (!sprawny() || !plan_.ok || liczba == 0 || liczba > EKRAN_MAKS_LINII) return false;
    const uint32_t k = plan_.skala, krok = 27 * k;
    uint32_t maks = p_.szer - 2 * MARGINES * k;
    if (maks > 860 * k) maks = 860 * k;
    uint32_t wiersze = 0, akapity = 0;
    char16_t b[POJEMNOSC_WIERSZA];                                         // tyle samo co linia konsoli tekstowej
    auto wczytaj = [&](uint32_t i) {
        return uint32_t(utf8_na_ucs2(linie[i], dlugosc_tekstu(linie[i], POJEMNOSC_WIERSZA * 4), b, POJEMNOSC_WIERSZA).zapisane);
    };
    for (uint32_t i = 0; i < liczba; ++i) {
        const uint32_t n = wczytaj(i);
        if (n) ++akapity;
        zawijaj(zasoby::MALA, k, b, n, maks, [&](uint32_t, uint32_t) { ++wiersze; });
    }
    PlanGrafiki u = plan_;
    const uint32_t tresc = (WYS_TYTULU + ODSTEP_BLEDU) * k + wiersze * krok + akapity * 8 * k;
    const uint32_t dostepne = p_.wys - (MARGINES + STREFA_STOPKI) * k;
    u.wys_logo = 96 * k < zasoby::LOGO.wys ? 96 * k : zasoby::LOGO.wys;
    if (u.wys_logo + POD_LOGO * k + tresc > dostepne) u.wys_logo = 0;
    const uint32_t logo = u.wys_logo ? u.wys_logo + POD_LOGO * k : 0;
    if (logo + tresc > dostepne) return false;                            // nie obcinaj przyczyny: pokaze ja tekst
    u.y_logo = int32_t(MARGINES * k + (dostepne - logo - tresc) / 2);
    u.y_tytul = u.y_logo + int32_t(logo + BAZA_TYTULU * k);
    naglowek(u, "Rozruch przerwany", K_BURSZTYN);
    int32_t y = u.y_tytul + int32_t((WYS_TYTULU - BAZA_TYTULU + ODSTEP_BLEDU + BAZA_LINII) * k);
    for (uint32_t i = 0; i < liczba; ++i) {
        const uint32_t n = wczytaj(i);
        if (!n) continue;
        zawijaj(zasoby::MALA, k, b, n, maks, [&](uint32_t od, uint32_t dl) {
            const uint32_t sz = szerokosc_tekstu(zasoby::MALA, k, b + od, dl);
            rysuj_tekst(p_, zasoby::MALA, k, int32_t((p_.szer - sz) / 2), y, b + od, dl, i == 0 ? K_BIEL : K_TEKST, K_TLO);
            y += int32_t(krok);
        });
        y += int32_t(8 * k);
    }
    return true;
}

void EkranGraficzny::zamknij() {
    if (sprawny()) rysuj_prostokat(p_, 0, 0, int32_t(p_.szer), int32_t(p_.wys), 0);
    gop_ = nullptr;
}

}  // namespace brb
