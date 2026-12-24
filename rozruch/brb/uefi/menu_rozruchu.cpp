#include "ekran_graficzny.h"

namespace brb {

namespace {

constexpr UINT32 MAKS_OPROZNIANIE_BUFORA = 32;
constexpr uint32_t ZNACZNIK = 2;                 // "> " na lewo od tla zaznaczenia
constexpr uint32_t KOLUMNA_NUMERU = 3;           // "1  "
constexpr uint32_t WCIECIE = 2;                  // tlo zaznaczenia po obu stronach tresci
constexpr uint32_t POLE_STARTU = 24;

// Paleta menu graficznego w 16 kolorach konsoli. Tlo: tylko kolory 0-7 (UEFI 12.4), wiec jedyna szarosc zaznaczenia to
// jasnoszary, a ciemnoszary tekst pomijamy: na czarnym tle jest prawie niewidoczny w EDK II.
constexpr UINTN KOLOR_TYTUL = EFI_TEXT_ATTR(EFI_WHITE, EFI_BLACK);
constexpr UINTN KOLOR_ZNACZNIK = EFI_TEXT_ATTR(EFI_YELLOW, EFI_BLACK);     // najblizszy bursztynowi; tylko jeden znak
constexpr UINTN KOLOR_WYBRANA = EFI_TEXT_ATTR(EFI_BLACK, EFI_LIGHTGRAY);
constexpr UINTN KOLOR_TEKST = EFI_TEXT_ATTR(EFI_LIGHTGRAY, EFI_BLACK);

// Znaki spoza ASCII: strzalki naleza do zestawu wymaganego przez UEFI (12.4), kropka srodkowa do Latin-1. Uzywane tylko,
// gdy konsola potwierdza je w TestString; w przeciwnym razie zostaje czytelny odpowiednik ASCII.
bool ma_znaki(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* wy, const char16_t* znaki) {
    return wy->TestString && wy->TestString(wy, znaki) == EFI_SUCCESS;
}

// Teksty jak w menu graficznym. Po zatrzymaniu odliczania wiersz jest pusty.
void zloz_start(Wiersz& w, const StanMenu& s) {
    if (s.wstrzymane) return;
    w.ascii("Start za ");
    w.liczba(s.pozostalo_s);
    w.ascii(" s");
}

void zloz_pomoc(Wiersz& w, uint32_t maks, bool strzalki, bool translit) {
    if (strzalki) w.utf8("↑ ↓", MAKS_TEKST, false); else w.utf8("Góra/dół", MAKS_TEKST, translit);
    w.ascii(maks >= 40 ? "  Wybierz      Enter  Uruchom" : "  Enter");
}

struct Rysownik {
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* wy;
    const StanMenu& s;
    bool translit, strzalki, kropka;
    PlanEkranu p;
    uint32_t pierwsza;       // pierwsza widoczna pozycja (przewijanie)

    void kolor(UINTN a) { if (wy->SetAttribute) (void)wy->SetAttribute(wy, a); }   // brak kolorow: zostaje znacznik '>'
    bool wypisz(const Wiersz& w) { return !EFI_ERROR(wy->OutputString(wy, w.b)); }
    bool wyczysc() {
        kolor(KOLOR_TEKST);
        return wy->ClearScreen && !EFI_ERROR(wy->ClearScreen(wy));
    }
    bool w_miejscu(uint32_t kol, uint32_t wiersz, UINTN a, const Wiersz& w) {
        if (!wy->SetCursorPosition || EFI_ERROR(wy->SetCursorPosition(wy, kol, wiersz))) return false;
        kolor(a);
        return wypisz(w);
    }
    // Wysrodkowany; 'pole' != 0: dopelnienie spacjami do stalej szerokosci (nadpisuje poprzednia tresc).
    bool srodek(uint32_t wiersz, UINTN a, const Wiersz& w, uint32_t pole = 0) {
        if (pole <= w.n) return w_miejscu((p.kolumny - w.n) / 2, wiersz, a, w);
        Wiersz x;
        x.dopelnij((pole - w.n) / 2);
        for (uint32_t i = 0; i < w.n; ++i) x.znak(w.b[i]);
        x.dopelnij(pole);
        return w_miejscu((p.kolumny - x.n) / 2, wiersz, a, x);
    }
    uint32_t pole_tekstu() const {
        const uint32_t m = p.kolumny - 2;
        return m < MAKS_TEKST ? m : MAKS_TEKST;
    }

    // Znacznik jest osobnym napisem przed tlem zaznaczenia, wiec nie przesuwa tresci.
    void zloz_znacznik(Wiersz& w, uint32_t i) const { w.ascii(i == s.wybrana ? "> " : "  "); }
    // Dopisuje numer i nazwe; tresc konczy sie najdalej przed kolumna 'koniec'.
    void zloz_tresc(Wiersz& w, uint32_t i, uint32_t koniec) const {
        if (i < 9) w.liczba(i + 1); else w.znak(u' ');   // skroty tylko 1-9
        w.ascii("  ");
        w.utf8(s.opis.nazwy[i], koniec > w.n ? koniec - w.n : 1, translit);
    }
    UINTN kolor_pozycji(uint32_t i) const { return i == s.wybrana ? KOLOR_WYBRANA : KOLOR_TEKST; }
    bool pozycja(uint32_t i) {
        Wiersz z, w;
        zloz_znacznik(z, i);
        w.dopelnij(p.wciecie);
        zloz_tresc(w, i, p.szerokosc - p.wciecie);
        w.dopelnij(p.szerokosc);
        if (!w_miejscu(p.lewy - ZNACZNIK, p.w_pozycje + i - pierwsza, KOLOR_ZNACZNIK, z)) return false;
        kolor(kolor_pozycji(i));
        return wypisz(w);
    }
    bool pozycje() {
        for (uint32_t i = pierwsza; i < pierwsza + p.widoczne; ++i)
            if (!pozycja(i)) return false;
        return true;
    }
    void dopasuj_okno() {
        if (s.wybrana < pierwsza) pierwsza = s.wybrana;
        if (s.wybrana >= pierwsza + p.widoczne) pierwsza = s.wybrana - p.widoczne + 1;
    }

    bool ekran() {
        if (!wyczysc()) return false;
        Wiersz w, pom;
        w.ascii(TYTUL_MENU);
        if (!srodek(p.w_tytul, KOLOR_TYTUL, w)) return false;
        if (p.uklad != UkladMenu::Minimalny) {
            Wiersz st;
            st.utf8(kropka ? BPR_STOPKA(" · ") : BPR_STOPKA(" - "), MAKS_TEKST, false);
            if (!srodek(p.w_stopka, KOLOR_TEKST, st) || !start()) return false;
        }
        zloz_pomoc(pom, pole_tekstu(), strzalki, translit);
        return srodek(p.w_pomoc, KOLOR_TEKST, pom) && pozycje();
    }
    bool start() {
        if (p.uklad == UkladMenu::Minimalny) return true;
        Wiersz w;
        zloz_start(w, s);
        return srodek(p.w_start, KOLOR_TEKST, w, POLE_STARTU);   // stale pole: krotsza liczba zaciera dluzsza
    }

    // Tryb zapasowy: bez pozycjonowania kursora i bez zalozen o rozmiarze. Bledy pomijane - wybor nadal dziala.
    void lista() {
        const uint32_t maks = p.kolumny >= 8 && p.kolumny < 79 ? p.kolumny - 1 : 78;
        auto linia = [&](Wiersz& w, UINTN a, uint32_t zajete = 0) {
            kolor(a);
            if (w.n > maks - zajete) w.n = maks - zajete;
            w.b[w.n] = u'\r';
            w.b[w.n + 1] = u'\n';
            w.b[w.n + 2] = 0;
            (void)wypisz(w);
        };
        if (!wyczysc()) { Wiersz pusty; linia(pusty, KOLOR_TEKST); }
        Wiersz t, st, m;
        t.ascii(TYTUL_MENU);
        linia(t, KOLOR_TYTUL);
        for (uint32_t i = 0; i < s.opis.liczba; ++i) {
            Wiersz z, w;
            zloz_znacznik(z, i);
            kolor(KOLOR_ZNACZNIK);
            (void)wypisz(z);
            zloz_tresc(w, i, maks - ZNACZNIK);
            linia(w, kolor_pozycji(i), ZNACZNIK);
        }
        zloz_start(st, s);
        linia(st, KOLOR_TEKST);
        zloz_pomoc(m, maks, strzalki, translit);
        linia(m, KOLOR_TEKST);
    }

    void rysuj() {
        if (p.uklad != UkladMenu::Lista) {
            dopasuj_okno();
            if (ekran()) return;
            p.uklad = UkladMenu::Lista;   // konsola zawiodla w trakcie: dalej juz tylko lista
        }
        lista();
    }
    void przenies(uint32_t stara, bool zatrzymano_teraz) {
        const uint32_t okno = pierwsza;
        if (p.uklad == UkladMenu::Lista) { lista(); return; }
        dopasuj_okno();
        // Bez czyszczenia ekranu (brak migotania): tylko zmienione wiersze.
        const bool ok = (pierwsza != okno ? pozycje() : (pozycja(stara) && pozycja(s.wybrana))) && (!zatrzymano_teraz || start());
        if (!ok) { p.uklad = UkladMenu::Lista; lista(); }
    }
    // Takt zegara: tylko wiersz odliczania. Lista wypisywana wiersz po wierszu zostaje przy napisie poczatkowym.
    void odlicz() {
        if (p.uklad == UkladMenu::Lista || start()) return;
        p.uklad = UkladMenu::Lista;
        lista();
    }
};

void rozmiar_konsoli(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* wy, uint32_t* kolumny, uint32_t* wiersze) {
    *kolumny = 0;
    *wiersze = 0;
    if (!wy->QueryMode || !wy->Mode || wy->Mode->Mode < 0) return;
    UINTN k = 0, w = 0;
    if (EFI_ERROR(wy->QueryMode(wy, UINTN(wy->Mode->Mode), &k, &w))) return;
    if (k == 0 || w == 0 || k > MENU_MAKS_KOLUMNY || w > MENU_MAKS_KOLUMNY) return;
    *kolumny = uint32_t(k);
    *wiersze = uint32_t(w);
}

EFI_STATUS ustaw_watchdog(EFI_BOOT_SERVICES* bs, UINTN sekundy, LogSzeregowy& log, const char* opis) {
    const bool jest = bs->Hdr.HeaderSize >= offsetof(EFI_BOOT_SERVICES, SetWatchdogTimer) + sizeof(EFI_SET_WATCHDOG_TIMER) &&
                      bs->SetWatchdogTimer;
    const EFI_STATUS s = jest ? bs->SetWatchdogTimer(sekundy, MENU_WATCHDOG_KOD, 0, nullptr) : EFI_UNSUPPORTED;
    log.tekst("[BRB] watchdog: ");
    log.tekst(opis);
    if (EFI_ERROR(s)) {
        log.tekst(" - BLAD status=");
        log.hex(s);
    }
    log.znak('\n');
    return s;
}

// Jeden stan, dwa widoki. Widok graficzny, ktory choc raz odmowi, jest zamykany na stale.
struct Widok {
    const StanMenu& s;
    Rysownik& tekst;
    EkranGraficzny* grafika;     // nullptr = tekst
    LogSzeregowy& log;

    void na_tekst() {
        log.linia("[BRB] menu: grafika przerwana - menu tekstowe przejmuje stan");
        grafika->zamknij();
        grafika = nullptr;
        tekst.rysuj();
    }
    void pokaz() {
        if (!grafika) tekst.rysuj();
        else if (!grafika->menu(s)) na_tekst();
    }
    void przenies(uint32_t stara, bool zatrzymano_teraz) {
        if (!grafika) { tekst.przenies(stara, zatrzymano_teraz); return; }
        if (!grafika->przenies(s, stara) || (zatrzymano_teraz && !grafika->start(s))) na_tekst();
    }
    void odlicz() {
        if (!grafika) tekst.odlicz();
        else if (!grafika->start(s)) na_tekst();
    }
};

}  // namespace

void wylacz_watchdog_menu(EFI_BOOT_SERVICES* bs, LogSzeregowy& log) {
    (void)ustaw_watchdog(bs, 0, log, "powrot do firmware - wylaczenie watchdoga uzbrojonego przez BRB");
}

EFI_STATUS oproznij_klawiature(EFI_SIMPLE_TEXT_INPUT_PROTOCOL* we) {
    for (UINT32 i = 0; i < MAKS_OPROZNIANIE_BUFORA; ++i) {
        EFI_INPUT_KEY klawisz{};
        const EFI_STATUS s = we->ReadKeyStroke(we, &klawisz);
        if (s == EFI_NOT_READY) return EFI_SUCCESS;
        if (EFI_ERROR(s)) return s;
    }
    return EFI_SUCCESS;  // ciagly strumien klawiszy - nie blokujemy sie, oczekiwanie i tak ma limit
}

const char* opis_przyczyny(PrzyczynaWyboru p) {
    switch (p) {
        case PrzyczynaWyboru::LimitCzasu: return "limit czasu";
        case PrzyczynaWyboru::Enter: return "Enter";
        case PrzyczynaWyboru::Cyfra: return "klawisz";
        case PrzyczynaWyboru::BrakZdarzen: return "brak zdarzen (domyslny)";
        case PrzyczynaWyboru::BrakKlawiatury: return "brak klawiatury (domyslny)";
        case PrzyczynaWyboru::BladKlawiatury: return "blad oczekiwania na klawisz (domyslny)";
    }
    return "?";
}

const char* nazwa_ukladu(UkladMenu u) {
    switch (u) {
        case UkladMenu::Pelny: return "pelny";
        case UkladMenu::Zwarty: return "zwarty";
        case UkladMenu::Minimalny: return "minimalny";
        case UkladMenu::Lista: return "lista";
    }
    return "?";
}

PlanEkranu zaplanuj_ekran(uint32_t kolumny, uint32_t wiersze, uint32_t liczba, uint32_t najdluzsza) {
    PlanEkranu p{};
    p.uklad = UkladMenu::Lista;
    p.kolumny = kolumny;
    p.wiersze = wiersze;
    p.widoczne = liczba;
    // Minimalny: tytul, co najmniej jedna pozycja, pomoc. Ostatni wiersz ekranu zostaje pusty (brak przewijania).
    if (kolumny < MENU_MIN_KOLUMNY || wiersze < 4 || liczba == 0) return p;
    const uint32_t uzyteczne = wiersze - 1;
    // Lista to jeden blok: szerokosc wynika z najdluzszej nazwy, a tlo zaznaczenia wystaje poza tresc po rowno z obu
    // stron, wiec srodek tresci lezy na osi ekranu. Miejsce na znacznik jest zarezerwowane symetrycznie.
    const uint32_t tresc = KOLUMNA_NUMERU + najdluzsza;
    uint32_t maks = kolumny - 2 * ZNACZNIK;
    if (maks > MAKS_TEKST) maks = MAKS_TEKST;
    p.wciecie = tresc + 2 * WCIECIE <= maks ? WCIECIE : 1;
    p.szerokosc = tresc + 2 * p.wciecie <= maks ? tresc + 2 * p.wciecie : maks;
    p.lewy = (kolumny - p.szerokosc) / 2;
    // Zwarty: tytul, odstep | pozycje | odstep, start, pomoc | odstep, stopka.
    // Pelny: tytul, 2 odstepy | pozycje | odstep, start, odstep, pomoc | odstep, stopka.
    const bool pelny = uzyteczne >= 3 + liczba + 4 + 2;
    if (pelny || uzyteczne >= 2 + (liczba < 3 ? liczba : 3) + 3 + 2) {
        const uint32_t nad = pelny ? 3 : 2, pod = pelny ? 4 : 3;
        const uint32_t miejsce = uzyteczne - nad - pod - 2;
        p.uklad = pelny ? UkladMenu::Pelny : UkladMenu::Zwarty;
        p.widoczne = miejsce >= liczba ? liczba : miejsce;
        const uint32_t blok = nad + p.widoczne + pod;
        // Stopka u dolu, na wyzszych konsolach z wiekszym marginesem; blok (naglowek .. pomoc) wysrodkowany nad nia.
        const uint32_t luz = (uzyteczne - blok - 2) / 2;
        const uint32_t margines = wiersze / 16 < luz ? wiersze / 16 : luz;
        p.w_stopka = uzyteczne - 1 - margines;
        p.w_tytul = (p.w_stopka - blok) / 2;
        p.w_pozycje = p.w_tytul + nad;
        p.w_start = p.w_pozycje + p.widoczne + 1;
        p.w_pomoc = p.w_start + (pelny ? 2 : 1);
        return p;
    }
    p.uklad = UkladMenu::Minimalny;
    p.widoczne = uzyteczne - 2 < liczba ? uzyteczne - 2 : liczba;
    p.w_tytul = 0;
    p.w_pozycje = 1;
    p.w_pomoc = 1 + p.widoczne;
    return p;
}

WynikMenu menu_rozruchu(EFI_BOOT_SERVICES* bs, EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* wy, EFI_SIMPLE_TEXT_INPUT_PROTOCOL* we,
                        const OpisMenu& opis, bool transliteracja, LogSzeregowy& log, EkranGraficzny* grafika) {
    uint32_t najdluzsza = 0;
    for (uint32_t i = 0; i < opis.liczba; ++i) {
        Wiersz w;
        w.utf8(opis.nazwy[i], MAKS_TEKST, transliteracja);
        if (w.n > najdluzsza) najdluzsza = w.n;
    }
    uint32_t kolumny, wiersze;
    rozmiar_konsoli(wy, &kolumny, &wiersze);
    StanMenu stan{opis, opis.domyslna, opis.limit_czasu_s, false};
    Rysownik r{wy, stan, transliteracja, ma_znaki(wy, u"\u2191\u2193"), ma_znaki(wy, u"\u00B7"),
                zaplanuj_ekran(kolumny, wiersze, opis.liczba, najdluzsza), 0};
    Widok v{stan, r, grafika && grafika->aktywny() ? grafika : nullptr, log};
    auto wybierz = [&](uint32_t nowa, bool zatrzymano_teraz) {
        const uint32_t stara = stan.wybrana;
        stan.wybrana = nowa;
        v.przenies(stara, zatrzymano_teraz);
    };
    const bool kursor = wy->Mode && wy->Mode->CursorVisible;
    if (kursor && wy->EnableCursor) (void)wy->EnableCursor(wy, 0);

    const bool klawiatura = we && we->ReadKeyStroke && we->WaitForKey;
    if (klawiatura) (void)oproznij_klawiature(we);   // przed rysowaniem: klawisz nacisniety po pokazaniu menu nie ginie
    v.pokaz();
    // Konsola firmware bywa powielana na port szeregowy: znak konca wiersza oddziela log od sekwencji ekranu.
    log.znak('\n');
    log.tekst("[BRB] menu: konsola=");
    log.dziesietnie(kolumny);
    log.znak('x');
    log.dziesietnie(wiersze);
    log.tekst(" uklad=");
    log.linia(v.grafika ? "graficzny" : nazwa_ukladu(r.p.uklad));
    log.tekst("[BRB] menu: wpisy=");
    log.dziesietnie(opis.liczba);
    log.tekst(" domyslny=");
    log.dziesietnie(opis.domyslna + 1);
    log.tekst(" limit=");
    log.dziesietnie(opis.limit_czasu_s);
    log.linia(" s - oczekiwanie na wybor");

    PrzyczynaWyboru przyczyna = PrzyczynaWyboru::BrakKlawiatury;
    bool nawigacja = false, watchdog = false;
    if (klawiatura) {
        EFI_EVENT zegar = nullptr;
        if (!EFI_ERROR(bs->CreateEvent(EVT_TIMER, TPL_CALLBACK, nullptr, nullptr, &zegar)) && zegar &&
            !EFI_ERROR(bs->SetTimer(zegar, TimerPeriodic, 10000000ull))) {   // 1 s w jednostkach 100 ns
            EFI_EVENT zd[2] = {we->WaitForKey, zegar};
            przyczyna = PrzyczynaWyboru::BladKlawiatury;
            uint32_t puste = 0;
            while (puste < MENU_MAKS_PUSTYCH) {
                UINTN idx = ~UINTN(0);
                if (EFI_ERROR(bs->WaitForEvent(nawigacja ? 1 : 2, zd, &idx))) break;
                if (idx == 1 && !nawigacja) {
                    // Jeden zegar i jeden licznik: start nastepuje dokladnie wtedy, gdy licznik z ekranu dojdzie do 0.
                    if (stan.pozostalo_s > 0) --stan.pozostalo_s;
                    if (stan.pozostalo_s == 0) { przyczyna = PrzyczynaWyboru::LimitCzasu; break; }
                    v.odlicz();
                    continue;
                }
                if (idx != 0) break;
                EFI_INPUT_KEY kl{};
                if (we->ReadKeyStroke(we, &kl) != EFI_SUCCESS) { ++puste; continue; }
                if (kl.UnicodeChar == u'\r') { przyczyna = PrzyczynaWyboru::Enter; break; }
                const uint32_t cyfra = uint32_t(kl.UnicodeChar) - u'1';
                if (cyfra < 9 && cyfra < opis.liczba) {
                    if (cyfra != stan.wybrana) wybierz(cyfra, false);
                    przyczyna = PrzyczynaWyboru::Cyfra;
                    break;
                }
                if (kl.UnicodeChar == 0 && (kl.ScanCode == SCAN_UP || kl.ScanCode == SCAN_DOWN)) {
                    const bool pierwszy_raz = !nawigacja;
                    if (pierwszy_raz) {
                        // Od tej chwili decyduje uzytkownik: bez odliczania, a watchdog firmware (5 min) nie moze
                        // zresetowac komputera podczas zastanawiania sie nad wyborem.
                        nawigacja = true;
                        stan.wstrzymane = true;
                        (void)bs->SetTimer(zegar, TimerCancel, 0);
                        if (!v.grafika) log.znak('\n');   // konsola powielana na port szeregowy: odliczanie nie konczy wiersza
                        watchdog = !EFI_ERROR(ustaw_watchdog(bs, 0, log, "wylaczony na czas wyboru"));
                    }
                    puste = 0;
                    const uint32_t n = opis.liczba;
                    wybierz(kl.ScanCode == SCAN_DOWN ? (stan.wybrana + 1) % n : (stan.wybrana + n - 1) % n, pierwszy_raz);
                    continue;
                }
                // Inny klawisz: bez skutku. Przed uzyciem strzalek liczy sie do dotychczasowego limitu pobudzen.
                if (nawigacja) puste = 0; else ++puste;
            }
            if (!nawigacja) (void)bs->SetTimer(zegar, TimerCancel, 0);
        } else {
            przyczyna = PrzyczynaWyboru::BrakZdarzen;
        }
        if (zegar) (void)bs->CloseEvent(zegar);
        // Awaria klawiatury po uzyciu strzalek: nikt nie zatwierdzil pozycji, wiec wraca domyslna (z podswietleniem).
        if (przyczyna == PrzyczynaWyboru::BladKlawiatury && stan.wybrana != opis.domyslna) wybierz(opis.domyslna, false);
    }
    // Ladowanie jadra znow pod ochrona watchdoga. UEFI nie pozwala odczytac poprzedniego ustawienia, wiec to nie jest
    // "przywrocenie": gdy system nie wystartuje, program.cpp wylacza ten watchdog przed powrotem do firmware.
    const bool uzbrojony = watchdog && !EFI_ERROR(ustaw_watchdog(bs, MENU_WATCHDOG_S, log, "ustawiony na 300 s (poprzedni stan nieznany)"));
    if (!v.grafika) {
        r.kolor(KOLOR_TEKST);
        if (kursor && wy->EnableCursor) (void)wy->EnableCursor(wy, 1);   // w grafice kursor konsoli zostaje ukryty
    }
    return WynikMenu{stan.wybrana, przyczyna, nawigacja, r.p, v.grafika != nullptr, v.grafika && kursor, uzbrojony};
}

}  // namespace brb
