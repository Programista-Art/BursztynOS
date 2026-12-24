#include "menu_rozruchu.h"

#include "../wspolne/utf8.h"
#include "../wspolne/wersja.h"

namespace brb {

namespace {

constexpr UINT32 MAKS_OPROZNIANIE_BUFORA = 32;
constexpr uint32_t POJEMNOSC = 160;              // CHAR16 na jeden wiersz (z CR LF i NUL)
constexpr uint32_t MAKS_TEKST = 120;             // najdluzszy wiersz menu
constexpr uint32_t PRZED_NAZWA = 7;              // " > 1  " + odstep
constexpr uint32_t PO_NAZWIE = 2;
constexpr uint32_t MIN_PANEL = 44;

// Tlo: tylko kolory 0-7 (UEFI 12.4). Ciemnoszary pomijamy: na czarnym tle jest prawie niewidoczny w EDK II.
constexpr UINTN KOLOR_TYTUL = EFI_TEXT_ATTR(EFI_YELLOW, EFI_BLACK);
constexpr UINTN KOLOR_AKCENT = EFI_TEXT_ATTR(EFI_BROWN, EFI_BLACK);
constexpr UINTN KOLOR_POZYCJA = EFI_TEXT_ATTR(EFI_WHITE, EFI_BLACK);
constexpr UINTN KOLOR_WYBRANA = EFI_TEXT_ATTR(EFI_BLACK, EFI_BROWN);
constexpr UINTN KOLOR_TEKST = EFI_TEXT_ATTR(EFI_LIGHTGRAY, EFI_BLACK);

const char TYTUL[] = "BURSZTYN OS";
const char PODTYTUL[] = "Bursztynowy Program Rozruchowy";
const char STOPKA[] = "BRB " BRB_WERSJA_TEKST "  |  x86-64  |  UEFI";
const char STOPKA_KROTKA[] = "BRB " BRB_WERSJA_TEKST;

// Wiersz skladany w UCS-2 juz po transliteracji: n = liczba kolumn na ekranie.
struct Wiersz {
    char16_t b[POJEMNOSC];
    uint32_t n = 0;
    Wiersz() { b[0] = 0; }
    void znak(char16_t c) {
        if (n < MAKS_TEKST) { b[n++] = c; b[n] = 0; }
    }
    void ascii(const char* t) { while (*t) znak(char16_t(static_cast<unsigned char>(*t++))); }
    void liczba(uint32_t v) {
        if (v >= 10) liczba(v / 10);
        znak(char16_t(u'0' + v % 10));
    }
    void dopelnij(uint32_t do_ilu) { while (n < do_ilu && n < MAKS_TEKST) znak(u' '); }
    // Tekst UTF-8 w najwyzej 'maks' kolumnach; dluzszy konczy sie wielokropkiem "...".
    void utf8(const char* t, uint32_t maks, bool translit) {
        char16_t x[POJEMNOSC];
        const WynikUtf8 w = utf8_na_ucs2(t, dlugosc_tekstu(t, POJEMNOSC * 4), x, POJEMNOSC);
        if (translit) transliteruj_ascii(x, POJEMNOSC);
        const uint32_t m = uint32_t(w.zapisane);
        const bool skrot = m > maks || w.obciete;
        const uint32_t ile = !skrot ? m : (maks > 3 ? maks - 3 : maks);
        for (uint32_t i = 0; i < ile && i < m; ++i) znak(x[i]);
        if (skrot && maks > 3) ascii("...");
    }
};

struct Rysownik {
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* wy;
    const OpisMenu& opis;
    bool translit;
    PlanEkranu p;
    uint32_t wybrana;
    uint32_t pierwsza;       // pierwsza widoczna pozycja (przewijanie)
    bool wstrzymane;         // odliczanie zatrzymane strzalka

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

    void zloz_pozycje(Wiersz& w, uint32_t i, uint32_t szer) {
        w.ascii(i == wybrana ? " > " : "   ");
        if (i < 9) w.liczba(i + 1); else w.znak(u' ');   // skroty tylko 1-9
        w.ascii("  ");
        w.utf8(opis.nazwy[i], szer > w.n + 1 ? szer - w.n - 1 : 1, translit);
    }
    bool pozycja(uint32_t i) {
        Wiersz w;
        zloz_pozycje(w, i, p.szerokosc);
        w.dopelnij(p.szerokosc);
        return w_miejscu(p.lewy, p.w_pozycje + (i - pierwsza) * p.odstep, i == wybrana ? KOLOR_WYBRANA : KOLOR_POZYCJA, w);
    }
    bool pozycje() {
        for (uint32_t i = pierwsza; i < pierwsza + p.widoczne; ++i)
            if (!pozycja(i)) return false;
        return true;
    }
    void zloz_start(Wiersz& w, uint32_t maks) {
        if (wstrzymane) {
            w.utf8(maks >= 30 ? "Automatyczny start zatrzymany" : "Start: Enter", maks, translit);
            return;
        }
        Wiersz k;
        k.ascii(maks >= 50 ? "Automatyczny start zaznaczonej pozycji po " : "Automatyczny start: ");
        k.liczba(opis.limit_czasu_s);
        k.ascii(" s");
        w = k;
    }
    void zloz_pomoc(Wiersz& w, uint32_t maks) {
        const uint32_t cyfry = opis.liczba < 9 ? opis.liczba : 9;
        if (maks >= 66) {
            w.utf8("Strzałki góra/dół: wybór   Enter: uruchom   1-", MAKS_TEKST, translit);
            w.liczba(cyfry);
            w.utf8(": uruchom od razu", MAKS_TEKST, translit);
        } else if (maks >= 34) {
            w.utf8("Góra/dół: wybór  Enter: uruchom", MAKS_TEKST, translit);
        } else {
            w.utf8("Góra/dół, Enter", MAKS_TEKST, translit);
        }
    }

    void dopasuj_okno() {
        if (wybrana < pierwsza) pierwsza = wybrana;
        if (wybrana >= pierwsza + p.widoczne) pierwsza = wybrana - p.widoczne + 1;
    }

    bool ekran() {
        if (!wyczysc()) return false;
        const uint32_t pole = pole_tekstu();
        Wiersz w;
        w.ascii(TYTUL);
        if (!srodek(p.w_tytul, KOLOR_TYTUL, w)) return false;
        if (p.uklad != UkladMenu::Minimalny) {
            Wiersz pod, kreska, st;
            pod.utf8(PODTYTUL, pole, translit);
            while (kreska.n < p.szerokosc && kreska.n < MAKS_TEKST) kreska.znak(u'-');
            st.ascii(pole >= sizeof(STOPKA) ? STOPKA : STOPKA_KROTKA);
            if (!srodek(p.w_tytul + 1, KOLOR_AKCENT, pod) || !srodek(p.w_tytul + 2, KOLOR_AKCENT, kreska) ||
                !srodek(p.w_stopka, KOLOR_AKCENT, st) || !start()) return false;
        }
        Wiersz pom;
        zloz_pomoc(pom, pole);
        return srodek(p.w_pomoc, KOLOR_TEKST, pom) && pozycje();
    }
    bool start() {
        if (p.uklad == UkladMenu::Minimalny) return true;
        Wiersz w;
        zloz_start(w, pole_tekstu());
        return srodek(p.w_start, KOLOR_TEKST, w, pole_tekstu() < 52 ? pole_tekstu() : 52);
    }

    // Tryb zapasowy: bez pozycjonowania kursora i bez zalozen o rozmiarze. Bledy pomijane - wybor nadal dziala.
    void lista() {
        const uint32_t maks = p.kolumny >= 8 && p.kolumny < 79 ? p.kolumny - 1 : 78;
        auto linia = [&](Wiersz& w, UINTN a) {
            kolor(a);
            if (w.n > maks) w.n = maks;
            w.b[w.n] = u'\r';
            w.b[w.n + 1] = u'\n';
            w.b[w.n + 2] = 0;
            (void)wypisz(w);
        };
        if (!wyczysc()) { Wiersz pusty; linia(pusty, KOLOR_TEKST); }
        Wiersz t, s, m;
        t.ascii(TYTUL);
        linia(t, KOLOR_TYTUL);
        for (uint32_t i = 0; i < opis.liczba; ++i) {
            Wiersz w;
            zloz_pozycje(w, i, maks);
            linia(w, i == wybrana ? KOLOR_WYBRANA : KOLOR_POZYCJA);
        }
        zloz_start(s, maks);
        linia(s, KOLOR_TEKST);
        zloz_pomoc(m, maks);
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
    void przenies(uint32_t nowa, bool zatrzymano_teraz) {
        const uint32_t stara = wybrana;
        const uint32_t okno = pierwsza;
        wybrana = nowa;
        if (p.uklad == UkladMenu::Lista) { lista(); return; }
        dopasuj_okno();
        // Bez czyszczenia ekranu (brak migotania): tylko zmienione wiersze.
        const bool ok = (pierwsza != okno ? pozycje() : (pozycja(stara) && pozycja(nowa))) && (!zatrzymano_teraz || start());
        if (!ok) { p.uklad = UkladMenu::Lista; lista(); }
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

bool ustaw_watchdog(EFI_BOOT_SERVICES* bs, UINTN sekundy) {
    if (bs->Hdr.HeaderSize < offsetof(EFI_BOOT_SERVICES, SetWatchdogTimer) + sizeof(EFI_SET_WATCHDOG_TIMER) ||
        !bs->SetWatchdogTimer) return false;
    return !EFI_ERROR(bs->SetWatchdogTimer(sekundy, 0, 0, nullptr));
}

}  // namespace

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
    p.odstep = 1;
    p.widoczne = liczba;
    // Minimalny: tytul, co najmniej jedna pozycja, pomoc. Ostatni wiersz ekranu zostaje pusty (brak przewijania).
    if (kolumny < MENU_MIN_KOLUMNY || wiersze < 4 || liczba == 0) return p;
    const uint32_t uzyteczne = wiersze - 1;
    uint32_t szer = najdluzsza + PRZED_NAZWA + PO_NAZWIE;
    if (szer < MIN_PANEL) szer = MIN_PANEL;
    if (szer > kolumny - 2) szer = kolumny - 2;
    if (szer > MAKS_TEKST) szer = MAKS_TEKST;
    p.szerokosc = szer;
    p.lewy = (kolumny - szer) / 2;
    // Stale wiersze ukladu pelnego: tytul, podtytul, kreska, odstep | pozycje | odstep, start, pomoc, odstep, stopka.
    constexpr uint32_t NAD = 4, POD = 5;
    const uint32_t luzne = 2 * liczba - 1;
    if (uzyteczne >= NAD + POD + (liczba < 3 ? liczba : 3)) {
        const uint32_t miejsce = uzyteczne - NAD - POD;
        p.uklad = miejsce >= luzne ? UkladMenu::Pelny : UkladMenu::Zwarty;
        p.odstep = p.uklad == UkladMenu::Pelny ? 2 : 1;
        p.widoczne = p.uklad == UkladMenu::Pelny || miejsce >= liczba ? liczba : miejsce;
        const uint32_t wys = p.uklad == UkladMenu::Pelny ? luzne : p.widoczne;
        // Stopka zawsze na dole; reszta (naglowek .. pomoc) wysrodkowana nad nia.
        const uint32_t blok = NAD + wys + 3;
        p.w_stopka = uzyteczne - 1;
        p.w_tytul = (p.w_stopka - 1 - blok) / 2;
        p.w_pozycje = p.w_tytul + NAD;
        p.w_start = p.w_pozycje + wys + 1;
        p.w_pomoc = p.w_start + 1;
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
                        const OpisMenu& opis, bool transliteracja, LogSzeregowy& log) {
    uint32_t najdluzsza = 0;
    for (uint32_t i = 0; i < opis.liczba; ++i) {
        Wiersz w;
        w.utf8(opis.nazwy[i], MAKS_TEKST, transliteracja);
        if (w.n > najdluzsza) najdluzsza = w.n;
    }
    uint32_t kolumny, wiersze;
    rozmiar_konsoli(wy, &kolumny, &wiersze);
    Rysownik r{wy, opis, transliteracja, zaplanuj_ekran(kolumny, wiersze, opis.liczba, najdluzsza), opis.domyslna, 0, false};
    const bool kursor = wy->Mode && wy->Mode->CursorVisible;
    if (kursor && wy->EnableCursor) (void)wy->EnableCursor(wy, 0);

    const bool klawiatura = we && we->ReadKeyStroke && we->WaitForKey;
    if (klawiatura) (void)oproznij_klawiature(we);   // przed rysowaniem: klawisz nacisniety po pokazaniu menu nie ginie
    r.rysuj();
    // Konsola firmware bywa powielana na port szeregowy: znak konca wiersza oddziela log od sekwencji ekranu.
    log.znak('\n');
    log.tekst("[BRB] menu: konsola=");
    log.dziesietnie(kolumny);
    log.znak('x');
    log.dziesietnie(wiersze);
    log.tekst(" uklad=");
    log.linia(nazwa_ukladu(r.p.uklad));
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
            !EFI_ERROR(bs->SetTimer(zegar, TimerRelative, UINT64(opis.limit_czasu_s) * 10000000ull))) {
            EFI_EVENT zd[2] = {we->WaitForKey, zegar};
            przyczyna = PrzyczynaWyboru::BladKlawiatury;
            uint32_t puste = 0;
            while (puste < MENU_MAKS_PUSTYCH) {
                UINTN idx = ~UINTN(0);
                if (EFI_ERROR(bs->WaitForEvent(nawigacja ? 1 : 2, zd, &idx))) break;
                if (idx == 1 && !nawigacja) { przyczyna = PrzyczynaWyboru::LimitCzasu; break; }
                if (idx != 0) break;
                EFI_INPUT_KEY kl{};
                if (we->ReadKeyStroke(we, &kl) != EFI_SUCCESS) { ++puste; continue; }
                if (kl.UnicodeChar == u'\r') { przyczyna = PrzyczynaWyboru::Enter; break; }
                const uint32_t cyfra = uint32_t(kl.UnicodeChar) - u'1';
                if (cyfra < 9 && cyfra < opis.liczba) {
                    if (cyfra != r.wybrana) r.przenies(cyfra, false);
                    przyczyna = PrzyczynaWyboru::Cyfra;
                    break;
                }
                if (kl.UnicodeChar == 0 && (kl.ScanCode == SCAN_UP || kl.ScanCode == SCAN_DOWN)) {
                    const bool pierwszy_raz = !nawigacja;
                    if (pierwszy_raz) {
                        // Od tej chwili decyduje uzytkownik: bez odliczania, a watchdog firmware (5 min) nie moze
                        // zresetowac komputera podczas zastanawiania sie nad wyborem.
                        nawigacja = true;
                        r.wstrzymane = true;
                        (void)bs->SetTimer(zegar, TimerCancel, 0);
                        watchdog = ustaw_watchdog(bs, 0);
                    }
                    puste = 0;
                    const uint32_t n = opis.liczba;
                    r.przenies(kl.ScanCode == SCAN_DOWN ? (r.wybrana + 1) % n : (r.wybrana + n - 1) % n, pierwszy_raz);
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
        if (przyczyna == PrzyczynaWyboru::BladKlawiatury && r.wybrana != opis.domyslna) r.przenies(opis.domyslna, false);
    }
    if (watchdog) (void)ustaw_watchdog(bs, MENU_WATCHDOG_S);   // ladowanie jadra znow pod ochrona watchdoga
    r.kolor(KOLOR_TEKST);
    if (kursor && wy->EnableCursor) (void)wy->EnableCursor(wy, 1);
    return WynikMenu{r.wybrana, przyczyna, nawigacja, r.p};
}

}  // namespace brb
