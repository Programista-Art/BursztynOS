#include "program.h"

#include "ekran_graficzny.h"
#include "menu_rozruchu.h"
#include "../wspolne/konfiguracja.h"
#include "../wspolne/pamiec_podstawowa.h"
#include "../wspolne/utf8.h"
#include "../wspolne/wersja.h"
#include "cel_zainstalowany.h"
#include "../wspolne/sha256.h"

namespace brb {

namespace {

constexpr EFI_GUID GUID_LOADED_IMAGE = EFI_LOADED_IMAGE_PROTOCOL_GUID;
constexpr size_t POJEMNOSC_LINII = 160;   // jednostek CHAR16 na jedna linie ekranu (z CR LF i NUL)
constexpr UINT32 MAKS_POBUDZEN_BEZ_KLAWISZA = 16;

// Kontrola relokacji: wskaznik bezwzgledny w danych. Konsolidator musi dla niego utworzyc wpis relokacji
// bazowej (IMAGE_REL_BASED_DIR64), a firmware - zastosowac go przy ladowaniu pod inny adres niz ImageBase.
// volatile: kompilator nie moze zwinac porownania do stalej.
const char ZNACZNIK_RELOKACJI[] = "BRB-relokacja";
const char* const volatile WSKAZNIK_RELOKACJI = ZNACZNIK_RELOKACJI;

struct Konsola {
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* wy;
    bool transliteracja;
    UINT32 ostrzezenia;
    // Ekran graficzny (interfejs = grafika | auto). nullptr = konsola tekstowa, zachowanie bez zmian.
    EkranGraficzny* ekran = nullptr;
    bool blad_na_ekranie = false;       // ekran bledu narysowany: kolejne linie sa do niego dopisywane
    bool kursor_ukryty = false;
};

// Linie wypisane w trybie graficznym. Przy przejsciu na konsole tekstowa sa na niej odtwarzane, wiec nic nie ginie.
struct Zapamietane {
    char linia[EKRAN_MAKS_LINII][POJEMNOSC_LINII];
    uint32_t liczba;
};
Zapamietane g_zapamietane;

void zapamietaj(const char* t) {
    Zapamietane& z = g_zapamietane;
    if (z.liczba == EKRAN_MAKS_LINII) {                      // najstarsza wypada; pelny zapis jest w logu
        for (uint32_t i = 1; i < EKRAN_MAKS_LINII; ++i) brb_memcpy(z.linia[i - 1], z.linia[i], POJEMNOSC_LINII);
        --z.liczba;
    }
    size_t n = 0;
    for (; t[n] && n + 1 < POJEMNOSC_LINII; ++n) z.linia[z.liczba][n] = t[n];
    z.linia[z.liczba++][n] = '\0';
}

bool rysuj_blad(Konsola& k) {
    const char* w[EKRAN_MAKS_LINII];
    for (uint32_t i = 0; i < g_zapamietane.liczba; ++i) w[i] = g_zapamietane.linia[i];
    return k.ekran->blad(w, g_zapamietane.liczba);
}

void log_status(LogSzeregowy& log, const char* prefiks, EFI_STATUS s) {
    log.tekst(prefiks);
    log.tekst(" status=");
    log.hex(s);
    log.tekst(" (");
    log.tekst(nazwa_statusu(s));
    log.linia(")");
}

// Wypisuje jedna linie UTF-8 (+ CR LF). Zwraca blad firmware albo EFI_SUCCESS. Ostrzezenie
// EFI_WARN_UNKNOWN_GLYPH nie jest bledem (UEFI 2.10, 12.4 OutputString) - jest liczone.
EFI_STATUS wypisz_tekst(Konsola& k, const char* utf8) {
    char16_t bufor[POJEMNOSC_LINII];
    const WynikUtf8 w = utf8_na_ucs2(utf8, dlugosc_tekstu(utf8, POJEMNOSC_LINII * 4), bufor, POJEMNOSC_LINII - 2);
    size_t n = w.zapisane;
    bufor[n++] = u'\r';
    bufor[n++] = u'\n';
    bufor[n] = 0;
    if (k.transliteracja) transliteruj_ascii(bufor, POJEMNOSC_LINII);
    const EFI_STATUS s = k.wy->OutputString(k.wy, bufor);
    if (s == EFI_WARN_UNKNOWN_GLYPH) { ++k.ostrzezenia; return EFI_SUCCESS; }
    return s;
}

// Konczy tryb graficzny i odtwarza na konsoli tekstowej to, co mialo byc widoczne.
EFI_STATUS przejdz_na_tekst(Konsola& k) {
    k.ekran->zamknij();
    k.ekran = nullptr;
    if (k.wy->SetAttribute) (void)k.wy->SetAttribute(k.wy, EFI_TEXT_ATTR(EFI_LIGHTGRAY, EFI_BLACK));
    if (k.wy->ClearScreen) (void)k.wy->ClearScreen(k.wy);
    if (k.kursor_ukryty && k.wy->EnableCursor) (void)k.wy->EnableCursor(k.wy, 1);
    k.kursor_ukryty = false;
    EFI_STATUS s = wypisz_tekst(k, k.blad_na_ekranie ? "ROZRUCH PRZERWANY" : "BURSZTYN OS");
    for (uint32_t i = 0; i < g_zapamietane.liczba && !EFI_ERROR(s); ++i) s = wypisz_tekst(k, g_zapamietane.linia[i]);
    return s;
}

// Podczas ladowania linie techniczne sa tylko zapamietywane (sa tez w logu); na ekranie bledu - dopisywane.
EFI_STATUS wypisz(Konsola& k, const char* utf8) {
    if (!k.ekran) return wypisz_tekst(k, utf8);
    zapamietaj(utf8);
    if (!k.blad_na_ekranie || rysuj_blad(k)) return EFI_SUCCESS;
    return przejdz_na_tekst(k);
}

void ustaw_kolor(Konsola& k, LogSzeregowy& log, UINTN atrybut) {
    if (k.ekran || !k.wy->SetAttribute) return;
    const EFI_STATUS s = k.wy->SetAttribute(k.wy, atrybut);
    if (EFI_ERROR(s)) log_status(log, "[BRB] konsola: SetAttribute nieudane (kontynuuje)", s);
}

// Polityka polskich znakow na konsoli tekstowej firmware (docs/brb/architektura-uefi.md, sekcja 14.4):
// TestString/EFI_WARN_UNKNOWN_GLYPH nie sa wiarygodne - OVMF 2024.02 zglasza EFI_SUCCESS nawet dla U+4E2D,
// a jego konsola graficzna pomija litery spoza Latin-1 (ą ć ę ł ń ś ź ż). Dlatego domyslnie transliteracja
// ASCII; pelne polskie znaki tylko na jawne zadanie (polskie_znaki_konsoli) i tylko gdy TestString nie
// zaprzecza. Prawdziwe polskie glify wymagaja wlasnej czcionki na GOP (pozniejsza faza).
bool potrzebna_transliteracja(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* wy, LogSzeregowy& log, const Ustawienia& u) {
    if (!u.polskie_znaki_konsoli) {
        log.linia("[BRB] konsola: transliteracja ASCII (czcionka firmware nie gwarantuje polskich liter)");
        return true;
    }
    if (!wy->TestString) {
        log.linia("[BRB] konsola: brak TestString - transliteracja ASCII");
        return true;
    }
    char16_t probka[24];
    utf8_na_ucs2("ąćęłńóśźżĄĆĘŁŃÓŚŹŻ", 36, probka, 24);
    const EFI_STATUS s = wy->TestString(wy, probka);
    if (s == EFI_SUCCESS) return false;
    log_status(log, "[BRB] konsola: brak polskich glifow - transliteracja ASCII", s);
    return true;
}

// Ograniczony bufor tekstu (UTF-8) do skladania linii ekranu; przepelnienie = obciecie, zawsze z NUL.
struct Tekst {
    char b[POJEMNOSC_LINII];
    size_t n = 0;
    Tekst() { b[0] = '\0'; }
    Tekst& dodaj(const char* t) {
        for (size_t i = 0; t && t[i] && n + 1 < sizeof(b); ++i) b[n++] = t[i];
        b[n] = '\0';
        return *this;
    }
    Tekst& dziesietnie(uint64_t v) {
        char c[20];
        int k = 0;
        do { c[k++] = char('0' + v % 10); v /= 10; } while (v && k < 20);
        while (k > 0 && n + 1 < sizeof(b)) b[n++] = c[--k];
        b[n] = '\0';
        return *this;
    }
    Tekst& hex(uint64_t v) {
        static constexpr char cyfry[] = "0123456789ABCDEF";
        dodaj("0x");
        int start = 15;
        while (start > 0 && ((v >> (start * 4)) & 0xF) == 0) --start;
        for (int i = start; i >= 0 && n + 1 < sizeof(b); --i) b[n++] = cyfry[(v >> (i * 4)) & 0xF];
        b[n] = '\0';
        return *this;
    }
};

void wyczysc_ekran(Konsola& k, LogSzeregowy& log) {
    if (!k.wy->ClearScreen) return;
    const EFI_STATUS s = k.wy->ClearScreen(k.wy);
    if (EFI_ERROR(s)) log_status(log, "[BRB] konsola: ClearScreen nieudane (kontynuuje)", s);
}

EFI_STATUS ekran_naglowek(Konsola& k, LogSzeregowy& log) {
    wyczysc_ekran(k, log);
    struct { UINTN kolor; const char* tekst; } const linie[] = {
        {EFI_TEXT_ATTR(EFI_WHITE, EFI_BLACK), "BURSZTYN OS"},
        {EFI_TEXT_ATTR(EFI_LIGHTGRAY, EFI_BLACK), k.transliteracja ? BPR_STOPKA(" - ") : BPR_STOPKA(" · ")},
        {EFI_TEXT_ATTR(EFI_LIGHTGRAY, EFI_BLACK), ""},
    };
    for (const auto& l : linie) {
        ustaw_kolor(k, log, l.kolor);
        const EFI_STATUS s = wypisz(k, l.tekst);
        if (EFI_ERROR(s)) return s;
    }
    return EFI_SUCCESS;
}

// Blad rozruchu na ekranie: naglowek, dotychczasowa linia z kodem BRB-E..., krotkie wyjasnienie. Szczegoly sa w logu.
EFI_STATUS pokaz_blad(Konsola& k, LogSzeregowy& log, const char* linia_z_kodem, const char* wyjasnienie) {
    if (k.ekran) {
        g_zapamietane.liczba = 0;                            // linie ladowania ustepuja przyczynie
        zapamietaj(linia_z_kodem);
        zapamietaj(wyjasnienie);
        k.blad_na_ekranie = true;
        const bool ok = rysuj_blad(k);
        log.linia(ok ? "[BRB] grafika: ekran bledu" : "[BRB] grafika: ekran bledu niedostepny - konsola tekstowa");
        return ok ? EFI_SUCCESS : przejdz_na_tekst(k);
    }
    struct { UINTN kolor; const char* tekst; } const linie[] = {
        {EFI_TEXT_ATTR(EFI_YELLOW, EFI_BLACK), "ROZRUCH PRZERWANY"},
        {EFI_TEXT_ATTR(EFI_WHITE, EFI_BLACK), linia_z_kodem},
        {EFI_TEXT_ATTR(EFI_LIGHTGRAY, EFI_BLACK), wyjasnienie},
    };
    for (const auto& l : linie) {
        ustaw_kolor(k, log, l.kolor);
        const EFI_STATUS s = wypisz(k, l.tekst);
        if (EFI_ERROR(s)) return s;
    }
    return EFI_SUCCESS;
}

const char* wyjasnienie_f4b(BladF4b b) {
    switch (b) {
        case BladF4b::Modul: return "Nie udało się wczytać jednego z plików systemu z nośnika startowego.";
        case BladF4b::Grafika: return "Karta graficzna nie udostępnia trybu obrazu potrzebnego do startu.";
        case BladF4b::Procesor: return "Procesor pracuje w trybie nieobsługiwanym przez program rozruchowy.";
        default: return "Nie udało się przygotować danych potrzebnych do uruchomienia systemu.";
    }
}

EFI_STATUS ekran_stopka(Konsola& k, const Ustawienia& u, bool blad) {
    if (k.ekran && !k.blad_na_ekranie) {                     // komunikat koncowy bez ekranu bledu: tylko tekst
        const EFI_STATUS s = przejdz_na_tekst(k);
        if (EFI_ERROR(s)) return s;
    }
    const char* const linie[] = {
        blad ? "" : "Inicjalizacja programu rozruchowego zakończona.",
        "Naciśnij dowolny klawisz, aby powrócić do oprogramowania układowego.",
    };
    for (const char* linia : linie) {
        const EFI_STATUS s = wypisz(k, linia);
        if (EFI_ERROR(s)) return s;
    }
    Tekst limit;
    limit.dodaj("(Automatyczny powrót po ").dziesietnie(u.limit_czasu_s).dodaj(" s bez naciśnięcia klawisza.)");
    return wypisz(k, limit.b);
}

void log_kod(LogSzeregowy& log, char grupa, uint32_t numer) {
    log.tekst("BRB-E");
    log.znak(grupa);
    log.znak(char('0' + (numer / 10) % 10));
    log.znak(char('0' + numer % 10));
}

void log_plan(LogSzeregowy& log, const PlanLadowania& p) {
    for (uint32_t i = 0; i < p.liczba_segmentow; ++i) {
        const SegmentPlanu& s = p.segmenty[i];
        log.tekst("[BRB] plan: seg");
        log.dziesietnie(i);
        log.tekst(" ph=");
        log.dziesietnie(s.indeks_ph);
        log.tekst(" plik=");
        log.hex(s.przesuniecie_pliku);
        log.tekst(" fiz=");
        log.hex(s.adres_fizyczny);
        log.tekst(" wirt=");
        log.hex(s.adres_wirtualny);
        log.tekst(" z_pliku=");
        log.hex(s.bajty_z_pliku);
        log.tekst(" pamiec=");
        log.hex(s.rozmiar_w_pamieci);
        log.tekst(" zera=");
        log.hex(s.bajty_zerowane);
        log.tekst(" wyr=");
        log.hex(s.wyrownanie);
        log.tekst(" prawa=");
        log.znak((s.prawa & ELF_PF_R) ? 'R' : '-');
        log.znak((s.prawa & ELF_PF_W) ? 'W' : '-');
        log.znak((s.prawa & ELF_PF_X) ? 'X' : '-');
        log.tekst(" strony=");
        log.hex(s.strona_poczatek);
        log.znak('-');
        log.hex(s.strona_koniec);
        log.tekst(" (");
        log.dziesietnie(s.liczba_stron);
        log.linia(")");
    }
    log.tekst("[BRB] plan: zakres_fiz=");
    log.hex(p.zakres_poczatek);
    log.znak('-');
    log.hex(p.zakres_koniec);
    log.tekst(" pamiec_stron=");
    log.dziesietnie(p.pamiec_stron);
    log.tekst(" B z_pliku=");
    log.dziesietnie(p.bajty_z_pliku);
    log.tekst(" B zera=");
    log.dziesietnie(p.bajty_zerowane);
    log.tekst(" B wejscie_wirt=");
    log.hex(p.wejscie_wirtualne);
    log.tekst(" wejscie_fiz=");
    log.hex(p.wejscie_fizyczne);
    log.tekst(" seg_wejscia=");
    log.dziesietnie(p.segment_wejscia);
    log.znak('\n');
    if (p.mb2.obecny) {
        log.tekst("[BRB] plan: multiboot2 plik=");
        log.hex(p.mb2.przesuniecie_pliku);
        log.tekst(" dlugosc=");
        log.dziesietnie(p.mb2.dlugosc);
        log.tekst(" architektura=");
        log.dziesietnie(p.mb2.architektura);
        log.tekst(" tagi=");
        log.dziesietnie(p.mb2.liczba_tagow);
        log.tekst(" segment=");
        if (p.mb2.segment >= 0) log.dziesietnie(uint64_t(p.mb2.segment)); else log.tekst("brak");
        log.znak('\n');
    }
}

// Plik ponad limit: rozmiar i limit w logu i na ekranie (osobna linia, zeby przyczyna z kodem BRB-E miescila sie w calosci).
void pokaz_rozmiar(Konsola& k, LogSzeregowy& log, const WynikPliku& w, uint64_t limit) {
    if (w.blad != BladPliku::ZaDuzyPlik) return;
    Tekst t;
    t.dodaj("Rozmiar pliku: ").dziesietnie(w.rozmiar).dodaj(" B, limit: ").dziesietnie(limit).dodaj(" B.");
    log.tekst("[BRB] ");
    log.linia(t.b);
    (void)wypisz(k, t.b);
}

// Odrzucona konfiguracja: przyczyna, a potem jednoznacznie, czym BRB ja zastapil.
void pokaz_wbudowana(Konsola& k, LogSzeregowy& log, const char* przyczyna, const WynikPliku& w) {
    ustaw_kolor(k, log, EFI_TEXT_ATTR(EFI_YELLOW, EFI_BLACK));
    (void)wypisz(k, przyczyna);
    pokaz_rozmiar(k, log, w, CFG_MAKS_ROZMIAR_PLIKU);
    (void)wypisz(k, "Używana jest konfiguracja wbudowana.");
    ustaw_kolor(k, log, EFI_TEXT_ATTR(EFI_LIGHTGRAY, EFI_BLACK));
}

// Faza 5: konfiguracja BRB.CFG z woluminu BRB. Brak pliku albo jakikolwiek blad -> konfiguracja wbudowana
// (dotychczasowe zachowanie) z jawnym wpisem w logu i na ekranie. Bufor pliku zwalniany na kazdej sciezce.
// Statyczna (BSS): KonfiguracjaBrb ~3,5 KiB i zawiera wskazniki do wlasnych pol (nie kopiowac).
KonfiguracjaBrb g_konfiguracja;

void wczytaj_konfiguracje(EFI_BOOT_SERVICES* bs, EFI_HANDLE urzadzenie, Konsola& k, LogSzeregowy& log) {
    BuforJadra b{0, 0, 0};
    const WynikPliku w = wczytaj_plik_konfiguracji(bs, urzadzenie, &b, log);
    Tekst linia;
    if (w.blad == BladPliku::BrakPliku) {
        konfiguracja_wbudowana(&g_konfiguracja);
        log.linia("[BRB] konfiguracja: brak \\EFI\\BURSZTYN\\BRB.CFG - konfiguracja wbudowana");
        (void)wypisz(k, "Konfiguracja: wbudowana (brak BRB.CFG).");
        return;
    }
    if (w.blad != BladPliku::Brak) {
        konfiguracja_wbudowana(&g_konfiguracja);
        log.tekst("[BRB] konfiguracja: BLAD odczytu BRB.CFG BRB-E2");
        log.dziesietnie(uint32_t(w.blad) / 10);
        log.dziesietnie(uint32_t(w.blad) % 10);
        log.tekst(" ");
        log.tekst(opis_bledu_pliku(w.blad, RodzajPliku::Konfiguracja));
        log.linia(" - konfiguracja wbudowana");
        linia.dodaj("Błąd odczytu BRB.CFG (BRB-E2").dziesietnie(uint32_t(w.blad) / 10).dziesietnie(uint32_t(w.blad) % 10)
            .dodaj("): ").dodaj(opis_bledu_pliku(w.blad, RodzajPliku::Konfiguracja)).dodaj(".");
        pokaz_wbudowana(k, log, linia.b, w);
        return;
    }
    const WynikKonfiguracji wk = parsuj_konfiguracje(b.dane(), b.rozmiar, &g_konfiguracja);
    zwolnij_bufor_jadra(bs, &b);
    if (wk.blad != BladKonfiguracji::Brak) {
        log.tekst("[BRB] konfiguracja: BLAD BRB-E9");
        log.dziesietnie(uint32_t(wk.blad) / 10);
        log.dziesietnie(uint32_t(wk.blad) % 10);
        log.tekst(" wiersz=");
        log.dziesietnie(wk.wiersz);
        log.tekst(" ");
        log.tekst(opis_bledu_konfiguracji(wk.blad));
        log.linia(" - konfiguracja wbudowana");
        linia.dodaj("Błąd BRB.CFG (BRB-E9").dziesietnie(uint32_t(wk.blad) / 10).dziesietnie(uint32_t(wk.blad) % 10)
            .dodaj(", wiersz ").dziesietnie(wk.wiersz).dodaj("): ").dodaj(opis_bledu_konfiguracji(wk.blad)).dodaj(".");
        pokaz_wbudowana(k, log, linia.b, w);
        return;
    }
    log.tekst("[BRB] konfiguracja: BRB.CFG poprawny wersja=");
    log.dziesietnie(g_konfiguracja.wersja);
    log.tekst(" tytul=\"");
    log.tekst(g_konfiguracja.tytul);
    log.tekst("\" jadro=");
    log.tekst(g_konfiguracja.jadro);
    log.tekst(" moduly=");
    log.dziesietnie(g_konfiguracja.liczba_modulow);
    log.tekst(" parametry=");
    log.dziesietnie(g_konfiguracja.liczba_parametrow);
    log.znak('\n');
    for (uint32_t i = 0; i < g_konfiguracja.liczba_modulow; ++i) {
        log.tekst("[BRB] konfiguracja: modul ");
        log.tekst(g_konfiguracja.moduly[i].sciezka);
        log.tekst(" etykieta=");
        log.tekst(g_konfiguracja.moduly[i].etykieta);
        log.linia(g_konfiguracja.moduly[i].wymagany ? " wymagany" : " opcjonalny");
    }
    log.tekst("[BRB] konfiguracja: linia=\"");
    log.tekst(g_konfiguracja.linia);
    log.linia("\"");
}

// Faza 6: nosnik nadrzedny (ISO 9660 przez Block I/O) - otwierany tylko dla wpisu ze sciezkami '/'.
NosnikIso g_nosnik;

static_assert(MENU_MAKS_POZYCJI == CFG_MAKS_WPISOW, "menu miesci kazda poprawna konfiguracje");

EkranGraficzny g_ekran;

// Ekran graficzny dla menu albo nullptr (interfejs = tekst lub ekran sie nie nadaje; przyczyna w logu).
EkranGraficzny* przygotuj_grafike(EFI_BOOT_SERVICES* bs, const EFI_LOADED_IMAGE_PROTOCOL* zaladowany, const DostepFizyczny& pamiec,
                                  InterfejsMenu interfejs, LogSzeregowy& log) {
    if (interfejs == InterfejsMenu::Tekst) return nullptr;
    const bool automat = interfejs == InterfejsMenu::Auto;
    const ZadanieEkranu z{bs, zaladowany, &pamiec, odczytaj_cechy_procesora().bity_fizyczne,
                          automat ? EKRAN_AUTO_SZER : EKRAN_MIN_SZER, automat ? EKRAN_AUTO_WYS : EKRAN_MIN_WYS};
    const BladEkranu b = g_ekran.otworz(z, log);
    if (b == BladEkranu::Brak) return &g_ekran;
    log.tekst("[BRB] grafika: niedostepna - ");
    log.tekst(opis_bledu_ekranu(b));
    if (b == BladEkranu::Bufor) {
        log.tekst(": ");
        log.tekst(opis_bledu_grafiki(g_ekran.blad_bufora()));
    }
    log.linia("; menu tekstowe");
    return nullptr;
}

// Wybor wpisu (menu_rozruchu.cpp). Tylko format pelny, >= 2 wpisy, limit_czasu > 0. Strzalki przesuwaja podswietlenie,
// Enter uruchamia podswietlony wpis (na poczatku domyslny), cyfra 1..9 uruchamia wpis od razu, limit_czasu = domyslny.
void menu_wpisow(EFI_BOOT_SERVICES* bs, EFI_SYSTEM_TABLE* st, const EFI_LOADED_IMAGE_PROTOCOL* zaladowany,
                 const DostepFizyczny& pamiec, KonfiguracjaBrb& cfg, Konsola& k, LogSzeregowy& log, StanProgramu& stan) {
    if (cfg.format != FormatKonfiguracji::Pelny || cfg.liczba_wpisow < 2 || cfg.limit_czasu == 0) {
        log.tekst("[BRB] wpis: ");
        log.tekst(cfg.tytul);
        log.linia(" (bez menu)");
        return;
    }
    OpisMenu opis{};
    for (uint32_t i = 0; i < cfg.liczba_wpisow; ++i) opis.nazwy[i] = cfg.wpisy[i].nazwa;
    opis.liczba = cfg.liczba_wpisow;
    opis.domyslna = cfg.domyslny;
    opis.limit_czasu_s = cfg.limit_czasu;
    EkranGraficzny* ekran = przygotuj_grafike(bs, zaladowany, pamiec, cfg.interfejs, log);
    const WynikMenu w = menu_rozruchu(bs, k.wy, st->ConIn, opis, k.transliteracja, log, ekran);
    stan.watchdog_uzbrojony = w.watchdog_uzbrojony;
    wybierz_wpis(&cfg, w.wybor);
    log.tekst("\n[BRB] wpis wybrany: ");
    log.dziesietnie(w.wybor + 1);
    log.tekst(" \"");
    log.tekst(cfg.tytul);
    log.tekst("\" rodzaj=");
    log.tekst(nazwa_rodzaju(cfg.rodzaj));
    log.tekst(" (");
    log.tekst(opis_przyczyny(w.przyczyna));
    log.linia(")");
    if (w.grafika) {
        k.ekran = ekran;
        k.blad_na_ekranie = false;
        k.kursor_ukryty = w.kursor_ukryty;
        g_zapamietane.liczba = 0;
        if (ekran->uruchamianie(cfg.rodzaj, cfg.tytul)) return;
        log.linia("[BRB] grafika: przerwana po wyborze - konsola tekstowa");
        k.ekran = nullptr;
        ekran->zamknij();
        if (k.kursor_ukryty && k.wy->EnableCursor) (void)k.wy->EnableCursor(k.wy, 1);
    }
    // Dalsze komunikaty ladowania zaczynaja sie na czystym ekranie, nie w srodku menu.
    (void)ekran_naglowek(k, log);
    Wiersz l;
    zloz_uruchamianie(l, cfg.rodzaj, cfg.tytul, k.transliteracja);
    l.ascii("...\r\n");
    (void)k.wy->OutputString(k.wy, l.b);
}

#if !defined(BRB_ZAINSTALOWANY_8R0)
// Kontrola slotu oczekujacego PRZED zuzyciem proby: plik, SHA-256 z rekordu stanu, ELF i metadane wejscia. nullptr = sprawny.
// Wlasciwy start czyta plik jeszcze raz i powtarza te same kontrole.
const char* wada_slotu(EFI_BOOT_SERVICES* bs, EFI_HANDLE esp, uint8_t slot, const uint8_t* oczekiwany, LogSzeregowy& log) {
    if (!oczekiwany) return "brak skrotu jadra w rekordzie stanu";
    BuforJadra bufor{0, 0, 0};
    const WynikPliku wp = wczytaj_plik_jadra(bs, esp, reinterpret_cast<const CHAR16*>(slot ? u"\\boot\\jadro_b.bin" : u"\\boot\\jadro_a.bin"),
                                             ELF_MAKS_ROZMIAR_PLIKU, &bufor, log, 0,
                                             slot ? "\\boot\\jadro_b.bin" : "\\boot\\jadro_a.bin");
    if (wp.blad != BladPliku::Brak) return opis_bledu_pliku(wp.blad, RodzajPliku::Jadro);
    const char* wada = nullptr;
    uint8_t skrot[SHA256_ROZMIAR];
    sha256(bufor.dane(), bufor.rozmiar, skrot);
    PlanLadowania plan;
    MetadaneWejscia meta;
    if (!sha256_rowne(skrot, oczekiwany)) {
        wada = "SHA-256 jadra niezgodny z rekordem stanu";
    } else {
        const WynikElf we = zbuduj_plan_ladowania(bufor.dane(), bufor.rozmiar, POLITYKA_JADRA_BURSZTYN, &plan);
        if (we.blad != BladElf::Brak) {
            wada = opis_bledu_elf(we.blad);
        } else {
            const BladMetadanych bm = znajdz_metadane_wejscia(bufor.dane(), bufor.rozmiar, plan, &meta);
            if (bm != BladMetadanych::Brak) wada = opis_bledu_metadanych(bm);
        }
    }
    zwolnij_bufor_jadra(bs, &bufor);
    return wada;
}

struct KontekstWady { EFI_BOOT_SERVICES* bs; EFI_HANDLE esp; LogSzeregowy* log; };
const char* wada_slotu_ctx(void* ctx, uint8_t slot, const uint8_t* oczekiwany) {
    auto* c = static_cast<KontekstWady*>(ctx);
    return wada_slotu(c->bs, c->esp, slot, oczekiwany, *c->log);
}
#endif

// Fazy 3 i 4A: odczyt i walidacja jadra, plan ladowania, przydzial stron, ladowanie i weryfikacja obrazu.
// Zwraca blad KONSOLI (przerywa program); wynik dotyczacy jadra trafia do stan.status_jadra.
// Wlasnosc bufora pliku: zweryfikowane bajty zyja do konca ladowania i weryfikacji Fazy 4A (plik NIE jest
// czytany ponownie), potem bufor jest zwalniany na kazdej sciezce.
EFI_STATUS sprawdz_jadro(EFI_BOOT_SERVICES* bs, EFI_SYSTEM_TABLE* st, const EFI_LOADED_IMAGE_PROTOCOL* zaladowany,
                         const DostepFizyczny& pamiec, Konsola& k, LogSzeregowy& log, StanProgramu& stan,
                         EFI_HANDLE obraz, const OperacjePrzejscia* przejscie) {
    wczytaj_konfiguracje(bs, zaladowany->DeviceHandle, k, log);
    KonfiguracjaBrb& cfg = g_konfiguracja;
    menu_wpisow(bs, st, zaladowany, pamiec, cfg, k, log, stan);
    if (!wpis_uruchamia_jadro(cfg.rodzaj)) {
        const bool wylacz = cfg.rodzaj == RodzajWpisu::Wylacz;
        log.linia(wylacz ? "[BRB] akcja: wylaczenie (ResetSystem Shutdown)" : "[BRB] akcja: ponowne uruchomienie (ResetSystem Cold)");
        auto* rt = static_cast<EFI_RUNTIME_SERVICES_RESET*>(st->RuntimeServices);
        if (rt && rt->ResetSystem) rt->ResetSystem(wylacz ? EfiResetShutdown : EfiResetCold, EFI_SUCCESS, 0, nullptr);
        stan.status_jadra = EFI_UNSUPPORTED;
        return pokaz_blad(k, log, "Akcja niedostępna (brak ResetSystem).",
                          "Oprogramowanie układowe nie wykonało polecenia. Użyj przycisku zasilania.");
    }
    EFI_HANDLE urzadzenie_jadra = zaladowany->DeviceHandle;
    // System zainstalowany. Cel tylko do odczytu (zapis wylacznie stanu A/B, wybierz_slot_ab); jadro z ESP celu (SFS,
    // tryb READ), skrot calego pliku sprawdzany przed ELF. Kazda niezgodnosc = odmowa, bez wyboru domyslnego.
    const uint8_t* oczekiwany_skrot = nullptr;
    if (cfg.rodzaj == RodzajWpisu::Zainstalowany) {
        const WpisKonfiguracji& e = cfg.wpisy[cfg.wybrany];
        Guid gd, ge, gb;
        brb_memcpy(gd.b, e.cel_dysk, 16);
        brb_memcpy(ge.b, e.cel_esp, 16);
        brb_memcpy(gb.b, e.cel_bsp, 16);
        static CelZainstalowany cel;
        const BladCelu bc = znajdz_cel_zainstalowany(bs, zaladowany->DeviceHandle, gd, ge, gb, log, &cel, e.skroty_ze_stanu);
        Tekst l8;
        if (bc != BladCelu::Brak) {
            stan.status_jadra = EFI_NOT_FOUND;
            l8.dodaj("Błąd dysku systemowego: ").dodaj(opis_bledu_celu(bc)).dodaj(".");
            const EFI_STATUS sc = pokaz_blad(k, log, l8.b, "Nie można jednoznacznie wskazać dysku zainstalowanego systemu.");
            if (EFI_ERROR(sc)) return sc;
            return wypisz(k, "Jądro nie zostało uruchomione.");
        }
        uint8_t slot = cel.stan.slot;
        const int w_linii = slot_w_linii(cfg.linia);
        const char* odmowa = nullptr;
        const uint8_t* skrot_slotu = slot <= 1 && e.sha256_jest[slot] ? e.sha256_slotu[slot] : nullptr;
#if !defined(BRB_ZAINSTALOWANY_8R0)
        if (e.skroty_ze_stanu) {
            if (w_linii >= 0) {
                odmowa = "bursztyn.slot niedozwolony przy wyborze slotu ze stanu";
            } else {
                KontekstWady kontekst{bs, cel.esp_sfs, &log};
                const WyborSlotu wybor = wybierz_slot_ab(&cel, wada_slotu_ctx, &kontekst, log);
                slot = wybor.slot;
                stan.proba_slotu = wybor.proba;
                if (wybor.proba) (void)wypisz(k, "Pierwsze uruchomienie po aktualizacji systemu.");
                else if (wybor.odrzucony)
                    (void)wypisz(k, "Aktualizacja nie uruchomiła się poprawnie. Uruchamianie poprzedniej wersji systemu.");
                skrot_slotu = rozruch_skrot_slotu(&cel.ab.stan, slot);
                if (!skrot_slotu) odmowa = "brak skrotu SHA-256 slotu w rekordzie stanu LBA 2046/2047";
            }
        }
#endif
        if (!odmowa && !skrot_slotu) odmowa = "brak przypietego skrotu SHA-256 dla slotu ze stanu";
        else if (!odmowa && w_linii >= 0 && w_linii != slot) odmowa = "bursztyn.slot niezgodny ze stanem LBA 2046/2047";
        if (!odmowa && w_linii < 0) {
            uint32_t n = 0;
            while (n <= CFG_MAKS_PARAMETRY_B && cfg.linia[n]) ++n;
            const char* dopisek = slot ? " bursztyn.slot=B" : " bursztyn.slot=A";
            if (n + 16 > CFG_MAKS_PARAMETRY_B) {
                odmowa = "linia polecen za dluga na bursztyn.slot";
            } else {
                for (uint32_t q = 0; q <= 16; ++q) cfg.linia[n + q] = dopisek[q];
                ++cfg.liczba_parametrow;
            }
        }
#if !defined(BRB_ZAINSTALOWANY_8R0)
        // Jadro montuje dokladnie te partycje BSP2, ktora BPR znalazl na dysku startowym (a nie pierwsza kompletna).
        // Parametr dodaje wylacznie BPR: w BRB.CFG jest niedozwolony.
        if (!odmowa) {
            static const char klucz[] = " bursztyn.bsp=";
            uint32_t n = 0;
            while (n <= CFG_MAKS_PARAMETRY_B && cfg.linia[n]) ++n;
            if (n + sizeof(klucz) - 1 + GUID_TEKST > CFG_MAKS_PARAMETRY_B) {
                odmowa = "linia polecen za dluga na bursztyn.bsp";
            } else {
                for (uint32_t q = 0; klucz[q]; ++q) cfg.linia[n++] = klucz[q];
                guid_na_tekst(cel.bsp_partycja.unikalny, cfg.linia + n);
                ++cfg.liczba_parametrow;
            }
        }
#endif
        if (odmowa) {
            log.tekst(ZAINST_LOG "ODMOWA - ");
            log.linia(odmowa);
            stan.status_jadra = EFI_NOT_FOUND;
            l8.dodaj("Błąd systemu zainstalowanego: ").dodaj(odmowa).dodaj(".");
            const EFI_STATUS so = pokaz_blad(k, log, l8.b, "Konfiguracja nie pasuje do stanu zainstalowanego systemu.");
            if (EFI_ERROR(so)) return so;
            return wypisz(k, "Jądro nie zostało uruchomione.");
        }
        const char* sciezka = slot ? "\\boot\\jadro_b.bin" : "\\boot\\jadro_a.bin";
        uint32_t q = 0;
        for (; sciezka[q]; ++q) {
            cfg.jadro[q] = sciezka[q];
            cfg.jadro16[q] = char16_t(sciezka[q]);
        }
        cfg.jadro[q] = 0;
        cfg.jadro16[q] = 0;
        cfg.zrodlo_iso = false;
        oczekiwany_skrot = skrot_slotu;
        urzadzenie_jadra = cel.esp_sfs;
        log.tekst(ZAINST_LOG "slot=");
        log.znak(slot ? 'B' : 'A');
        log.tekst(" jadro=");
        log.tekst(cfg.jadro);
        log.tekst(" (ESP celu, SFS tylko odczyt) linia=\"");
        log.tekst(cfg.linia);
        log.linia("\"");
    }
    if (cfg.zrodlo_iso) {
        // Faza 6: jadro i moduly z ISO 9660 urzadzenia nadrzednego. Brak jednoznacznej identyfikacji = odmowa
        // (bez przeszukiwania innych urzadzen i bez powrotu do konfiguracji wbudowanej).
        const BladNosnika bn = otworz_nosnik_rodzica(bs, zaladowany->DeviceHandle, log, &g_nosnik);
        if (bn != BladNosnika::Brak) {
            stan.status_jadra = EFI_NOT_FOUND;
            stan.blad_pliku = BladPliku::NosnikIso;
            Tekst ln;
            ln.dodaj("Błąd nośnika ISO (BRB-E10").dziesietnie(uint32_t(bn) / 10).dziesietnie(uint32_t(bn) % 10).dodaj("): ")
                .dodaj(opis_bledu_nosnika(bn)).dodaj(".");
            const EFI_STATUS sn = pokaz_blad(k, log, ln.b, "Nośnik startowy jest niedostępny, uszkodzony albo nieobsługiwany.");
            if (EFI_ERROR(sn)) return sn;
            return wypisz(k, "Jądro nie zostało uruchomione.");
        }
    }
    BuforJadra bufor{0, 0, 0};
    const WynikPliku wp = cfg.zrodlo_iso
        ? wczytaj_plik_iso(g_nosnik, cfg.jadro, ELF_MAKS_ROZMIAR_PLIKU, &bufor, log)
        : wczytaj_plik_jadra(bs, urzadzenie_jadra, reinterpret_cast<const CHAR16*>(cfg.jadro16),
                             ELF_MAKS_ROZMIAR_PLIKU, &bufor, log, 0, cfg.jadro);
    stan.blad_pliku = wp.blad;
    Tekst linia;
    if (wp.blad != BladPliku::Brak) {
        stan.status_jadra = wp.status;
        log.tekst("[BRB] blad pliku: ");
        log_kod(log, '2', uint32_t(wp.blad));
        log.tekst(" ");
        log.tekst(opis_bledu_pliku(wp.blad, RodzajPliku::Jadro));
        log_status(log, "", wp.status);
        linia.dodaj("Błąd pliku jądra (BRB-E2").dziesietnie(uint32_t(wp.blad) / 10).dziesietnie(uint32_t(wp.blad) % 10)
            .dodaj("): ").dodaj(opis_bledu_pliku(wp.blad, RodzajPliku::Jadro)).dodaj(".");
        const EFI_STATUS sp = pokaz_blad(k, log, linia.b, "Nie udało się odczytać pliku jądra z nośnika startowego.");
        if (EFI_ERROR(sp)) return sp;
        pokaz_rozmiar(k, log, wp, ELF_MAKS_ROZMIAR_PLIKU);
        if (cfg.wbudowana) {
            // Bez BRB.CFG jadro jest szukane tylko pod sciezka wbudowana, wiec jego brak bywa skutkiem bledu konfiguracji.
            linia = Tekst();
            linia.dodaj("Szukano pliku ").dodaj(cfg.jadro).dodaj(" z konfiguracji wbudowanej (bez BRB.CFG).");
            log.tekst("[BRB] ");
            log.linia(linia.b);
            const EFI_STATUS sw = wypisz(k, linia.b);
            if (EFI_ERROR(sw)) return sw;
        }
        return wypisz(k, "Jądro nie zostało uruchomione.");
    }
    stan.rozmiar_jadra = bufor.rozmiar;
    log.tekst("[BRB] plik: odczytano ");
    log.dziesietnie(bufor.rozmiar);
    log.tekst(" B, wywolania Read=");
    log.dziesietnie(wp.odczyty);
    log.tekst(", bufor fiz=");
    log.hex(bufor.adres);
    log.tekst(" strony=");
    log.dziesietnie(bufor.strony);
    log.linia(" (EfiLoaderData, tymczasowy)");
    if (oczekiwany_skrot) {
        uint8_t skrot[SHA256_ROZMIAR];
        sha256(bufor.dane(), bufor.rozmiar, skrot);
        static const char H[] = "0123456789abcdef";
        char hx[2 * SHA256_ROZMIAR + 1];
        for (uint32_t q = 0; q < SHA256_ROZMIAR; ++q) {
            hx[2 * q] = H[skrot[q] >> 4];
            hx[2 * q + 1] = H[skrot[q] & 15];
        }
        hx[2 * SHA256_ROZMIAR] = 0;
        log.tekst(ZAINST_LOG "SHA-256 jadra (caly plik) = ");
        log.linia(hx);
        if (!sha256_rowne(skrot, oczekiwany_skrot)) {
            zwolnij_bufor_jadra(bs, &bufor);
            stan.bufor_zwolniony = true;
            stan.status_jadra = EFI_BLAD(26);   // EFI_SECURITY_VIOLATION
            log.linia(ZAINST_LOG "ODMOWA - skrot jadra niezgodny z przypietym (przed parsowaniem ELF)");
            const EFI_STATUS ss = pokaz_blad(k, log, "Skrót SHA-256 jądra jest niezgodny z zapisanym przy instalacji.",
                                             "Plik jądra na dysku jest uszkodzony albo podmieniony.");
            if (EFI_ERROR(ss)) return ss;
            return wypisz(k, "Jądro nie zostało uruchomione.");
        }
        log.linia(ZAINST_LOG "skrot jadra zgodny z przypietym - dalej walidacja ELF i kontrakt natywny");
    }

    PlanLadowania plan;
    const WynikElf we = zbuduj_plan_ladowania(bufor.dane(), bufor.rozmiar, POLITYKA_JADRA_BURSZTYN, &plan);
    stan.blad_elf = we.blad;
    auto zwolnij_bufor = [&]() {
        zwolnij_bufor_jadra(bs, &bufor);
        stan.bufor_zwolniony = true;
        log.linia("[BRB] plik: bufor tymczasowy zwolniony");
    };
    linia.dodaj("Jądro: ").dodaj(cfg.jadro).dodaj(" (").dziesietnie(stan.rozmiar_jadra).dodaj(" B)");
    EFI_STATUS s = wypisz(k, linia.b);
    if (EFI_ERROR(s)) { zwolnij_bufor(); return s; }
    Tekst wynik_linia;
    if (we.blad != BladElf::Brak) {
        zwolnij_bufor();
        stan.status_jadra = EFI_LOAD_ERROR;
        log.tekst("[BRB] blad ELF: ");
        log_kod(log, '1', uint32_t(we.blad));
        log.tekst(" ");
        log.tekst(opis_bledu_elf(we.blad));
        if (we.indeks_ph >= 0) {
            log.tekst(" ph=");
            log.dziesietnie(uint64_t(we.indeks_ph));
        }
        log.znak('\n');
        wynik_linia.dodaj("Błąd weryfikacji ELF64 (BRB-E1").dziesietnie(uint32_t(we.blad) / 10)
            .dziesietnie(uint32_t(we.blad) % 10).dodaj("): ").dodaj(opis_bledu_elf(we.blad)).dodaj(".");
        s = pokaz_blad(k, log, wynik_linia.b, "Plik jądra jest uszkodzony albo ma nieobsługiwany format.");
        if (EFI_ERROR(s)) return s;
        return wypisz(k, "Jądro nie zostało uruchomione.");
    }
    stan.segmenty = plan.liczba_segmentow;
    log.tekst("[BRB] etap 3: ELF64 poprawny (ET_EXEC, x86-64), PT_LOAD=");
    log.dziesietnie(plan.liczba_segmentow);
    log.tekst(" wejscie=");
    log.hex(plan.wejscie_wirtualne);
    log.znak('\n');
    log_plan(log, plan);
    log.linia("[BRB] etap 3: plan ladowania gotowy (zweryfikowany opis ladowania)");
    wynik_linia.dodaj("Weryfikacja ELF64: poprawna, segmenty: ").dziesietnie(plan.liczba_segmentow)
        .dodaj(", wejście: ").hex(plan.wejscie_wirtualne);
    s = wypisz(k, wynik_linia.b);
    if (EFI_ERROR(s)) { zwolnij_bufor(); return s; }
    Tekst plan_linia;
    plan_linia.dodaj("Plan ładowania: ").hex(plan.zakres_poczatek).dodaj("-").hex(plan.zakres_koniec).dodaj(" (")
        .dziesietnie(plan.pamiec_stron / 1024).dodaj(" KiB).");
    s = wypisz(k, plan_linia.b);
    if (EFI_ERROR(s)) { zwolnij_bufor(); return s; }

    // ---- Faza R2: metadane natywnego wejscia na zwalidowanym planie (bez drugiego parsera ELF) ----
    MetadaneWejscia meta;
    brb_memset(&meta, 0, sizeof(meta));
    const BladMetadanych bm = znajdz_metadane_wejscia(bufor.dane(), bufor.rozmiar, plan, &meta);
    stan.blad_metadanych = bm;
    if (bm == BladMetadanych::Brak) {
        log.tekst("[BRB] metadane: BRBJADRO plik=");
        log.hex(meta.przesuniecie_pliku);
        log.tekst(" segment=");
        log.dziesietnie(meta.segment);
        log.tekst(" kontrakt=");
        log.dziesietnie(meta.kontrakt_wejscia);
        log.tekst(" baza_wirt=");
        log.hex(meta.baza_wirtualna);
        log.tekst(" wejscie64=");
        log.hex(meta.wejscie64);
        log.tekst(" (segment ");
        log.dziesietnie(meta.segment_wejscia);
        log.tekst(") wyrownanie=");
        log.hex(meta.wyrownanie_podkladu);
        log.tekst(" cechy=");
        log.hex(meta.wymagane_cechy);
        log.znak('\n');
        log.tekst("[BRB] metadane: e_entry (wejscie MB2) ");
        log.hex(plan.wejscie_wirtualne);
        log.linia(" NIE jest uzywane przez sciezke natywna");
        RaportR2 r2;
        RaportF4b r4b;
        brb_memset(&r4b, 0, sizeof(r4b));
#ifdef BRB_PROFIL_MINIMALNY
        KontekstF4b k4b{st, zaladowany->DeviceHandle, MODULY_MINIMALNE, LICZBA_MODULOW_MINIMALNYCH, &r4b};
        log.linia("[BRB] 4B: PROFIL MINIMALNY (wariant diagnostyczny) - tapety.pak opcjonalny");
#else
        // Faza 5: moduly z BRB.CFG albo konfiguracji wbudowanej (= MODULY_DOMYSLNE).
        KontekstF4b k4b{st, zaladowany->DeviceHandle, cfg.opisy, cfg.liczba_modulow, &r4b};
#endif
        k4b.linia_polecen = cfg.linia;
        k4b.iso = cfg.zrodlo_iso ? &g_nosnik : nullptr;
        if (cfg.grafika_szer && cfg.grafika_wys)
            k4b.grafika = PreferencjeGrafiki{cfg.grafika_szer, cfg.grafika_wys,
                                             cfg.grafika_szer > 1920 ? cfg.grafika_szer : 1920,
                                             cfg.grafika_wys > 1080 ? cfg.grafika_wys : 1080};
        k4b.obraz = obraz;
#if defined(BRB_TRYB_DIAG_4B)
        (void)przejscie;   // wariant diagnostyczny 4B: pakiet weryfikowany, powrot do firmware (bez EBS)
        log.linia("[BRB] tryb diagnostyczny 4B (BRB_TRYB_DIAG_4B): bez ExitBootServices i bez skoku do jadra");
#else
        k4b.przejscie = przejscie;   // Faza 4C: przekazanie sterowania (nullptr w testach bez operacji procesora)
#endif
        const CechyProcesora cpu = odczytaj_cechy_procesora();
        // Faza 4B jako kontynuacja transakcji R2: wspolny rejestr wlasnosci i wspolne sprzatanie.
        const EFI_STATUS s2 = faza_r2_zaladuj_natywnie(bs, zaladowany, bufor, plan, meta, cpu, pamiec, log, &r2,
                                                       faza_4b_kontynuacja, &k4b);
        zwolnij_bufor();
        stan.status_r2 = s2;
        stan.blad_r2 = r2.blad;
        stan.etap_r2 = r2.etap;
        stan.baza_r2 = r2.umiejscowienie.baza;
        stan.bledy_sprzatania_r2 = r2.bledy_sprzatania;
        stan.status_jadra = s2;
        stan.blad_4b = r4b.blad;
        stan.etap_4b = r4b.etap;
        Tekst l2;
        const char* wyjasnienie = nullptr;
        if (r2.blad == BladR2::Kontynuacja && r4b.blad != BladF4b::Brak) {
            l2.dodaj("Błąd fazy 4B (BRB-E8").dziesietnie(uint32_t(r4b.blad) / 10).dziesietnie(uint32_t(r4b.blad) % 10)
                .dodaj("): ").dodaj(opis_bledu_f4b(r4b.blad));
            if (r4b.blad == BladF4b::Modul)
                l2.dodaj(" - ").dodaj(r4b.blad_modulu == BladModulu::Odczyt ? opis_bledu_pliku(r4b.blad_pliku, RodzajPliku::Modul)
                                                                          : opis_bledu_modulu(r4b.blad_modulu));
            l2.dodaj(". Wszystkie zasoby zwolnione.");
            wyjasnienie = wyjasnienie_f4b(r4b.blad);
        } else if (r2.blad != BladR2::Brak) {
            l2.dodaj("Błąd fazy R2 (BRB-E6").dziesietnie(uint32_t(r2.blad) / 10).dziesietnie(uint32_t(r2.blad) % 10)
                .dodaj("): ").dodaj(opis_bledu_r2(r2.blad)).dodaj(".");
            wyjasnienie = "Nie udało się przygotować pamięci dla jądra.";
        } else {
            l2.dodaj("Faza 4B: jądro pod adresem fizycznym ").hex(r2.umiejscowienie.baza)
                .dodaj(", informacje rozruchu i kontrakt zweryfikowane (mapa = migawka); pamięć zwolniona.");
        }
        s = wyjasnienie ? pokaz_blad(k, log, l2.b, wyjasnienie) : wypisz(k, l2.b);
        if (EFI_ERROR(s)) return s;
        return wypisz(k, "Jądro nie zostało uruchomione.");
    }
    log.tekst("[BRB] metadane: ");
    log_kod(log, '7', uint32_t(bm));
    log.tekst(" ");
    log.linia(opis_bledu_metadanych(bm));
#ifdef BRB_DIAG_STARY_4A
    if (bm != BladMetadanych::NieZnaleziono) {
#endif
        // Jadro bez poprawnych metadanych natywnych: brak przydzialu i brak jakiejkolwiek proby adresu stalego.
        zwolnij_bufor();
        stan.status_jadra = EFI_LOAD_ERROR;
        Tekst lm;
        lm.dodaj("Błąd metadanych wejścia natywnego (BRB-E7").dziesietnie(uint32_t(bm) / 10).dziesietnie(uint32_t(bm) % 10)
            .dodaj("): ").dodaj(opis_bledu_metadanych(bm)).dodaj(". Brak próby ładowania pod stały adres.");
        s = pokaz_blad(k, log, lm.b, "Ten plik jądra nie jest przeznaczony dla tej wersji programu rozruchowego.");
        if (EFI_ERROR(s)) return s;
        return wypisz(k, "Jądro nie zostało uruchomione.");
#ifdef BRB_DIAG_STARY_4A
    }
    log.linia("[BRB] TRYB DIAGNOSTYCZNY 4A (wariant brb-x64-diag-4a.efi): jadro bez metadanych - historyczna sciezka adresu stalego");
#endif

    // ---- Faza 4A (historyczna sciezka diagnostyczna adresu stalego; tylko BRB_DIAG_STARY_4A) ----
#ifdef BRB_TEST_KONFLIKT_STRONA
    BlokadaTestowa blokada{};
    zajmij_strone_testowa(bs, BRB_TEST_KONFLIKT_STRONA, pamiec, &blokada, log);
#endif
    RaportFazy4A r4;
    const EFI_STATUS s4 = faza4a_zaladuj_i_zweryfikuj(bs, zaladowany, bufor, plan, pamiec, log, &r4);
#ifdef BRB_TEST_KONFLIKT_STRONA
    zwolnij_strone_testowa(bs, pamiec, &blokada, log);
#endif
    zwolnij_bufor();
    stan.status_4a = s4;
    stan.blad_4a = r4.blad;
    stan.etap_4a = r4.etap;
    stan.strony_4a = r4.zakresy.strony_lacznie;
    stan.bledy_sprzatania_4a = r4.bledy_sprzatania;
    stan.status_jadra = s4;
    Tekst l4;
    if (r4.blad != BladPrzydzialu::Brak) {
        l4.dodaj("Błąd fazy 4A (BRB-E5").dziesietnie(uint32_t(r4.blad) / 10).dziesietnie(uint32_t(r4.blad) % 10)
            .dodaj("): ").dodaj(opis_bledu_przydzialu(r4.blad)).dodaj(".");
    } else {
        l4.dodaj("Faza 4A: segmenty załadowane i zweryfikowane (stron: ").dziesietnie(r4.zakresy.strony_lacznie)
            .dodaj("), pamięć zwolniona.");
    }
    s = wypisz(k, l4.b);
    if (EFI_ERROR(s)) return s;
    return wypisz(k, "Jądro nie zostało uruchomione.");
}

// Tryb awaryjny bez zdarzen: Stall (oczekiwanie firmware, nie aktywna petla na CPU) + ReadKeyStroke,
// ograniczone do limitu czasu.
WynikKlawisza czekaj_awaryjnie(EFI_BOOT_SERVICES* bs, EFI_SIMPLE_TEXT_INPUT_PROTOCOL* we, const Ustawienia& u,
                               EFI_STATUS* status) {
    const UINT32 krok = u.krok_awaryjny_ms ? u.krok_awaryjny_ms : 100;
    const UINT64 kroki = (UINT64(u.limit_czasu_s) * 1000u + krok - 1) / krok;
    for (UINT64 i = 0; i < kroki; ++i) {
        EFI_INPUT_KEY klawisz{};
        const EFI_STATUS s = we->ReadKeyStroke(we, &klawisz);
        if (s == EFI_SUCCESS) return WynikKlawisza::Klawisz;
        if (s != EFI_NOT_READY) { *status = s; return WynikKlawisza::BladUrzadzenia; }
        bs->Stall(UINTN(krok) * 1000u);
    }
    return WynikKlawisza::LimitCzasu;
}

WynikKlawisza czekaj_na_klawisz(EFI_BOOT_SERVICES* bs, EFI_SIMPLE_TEXT_INPUT_PROTOCOL* we, const Ustawienia& u,
                                LogSzeregowy& log, StanProgramu& stan, EFI_STATUS* status) {
    *status = oproznij_klawiature(we);
    if (EFI_ERROR(*status)) return WynikKlawisza::BladUrzadzenia;

    EFI_EVENT zegar = nullptr;
    EFI_STATUS s = we->WaitForKey ? bs->CreateEvent(EVT_TIMER, TPL_CALLBACK, nullptr, nullptr, &zegar)
                                  : EFI_UNSUPPORTED;
    if (s == EFI_SUCCESS && !zegar) s = EFI_DEVICE_ERROR;
    if (s == EFI_SUCCESS) {
        // TriggerTime w jednostkach 100 ns (7.1 SetTimer).
        s = bs->SetTimer(zegar, TimerRelative, UINT64(u.limit_czasu_s) * 10000000ull);
    }
    if (EFI_ERROR(s)) {
        log_status(log, "[BRB] klawiatura: zdarzenia niedostepne - tryb awaryjny Stall", s);
        if (zegar) bs->CloseEvent(zegar);
        stan.tryb_awaryjny_klawiatury = true;
        *status = EFI_SUCCESS;
        return czekaj_awaryjnie(bs, we, u, status);
    }
    log.tekst("[BRB] klawiatura: oczekiwanie (WaitForEvent, limit ");
    log.dziesietnie(u.limit_czasu_s);
    log.linia(" s)");

    WynikKlawisza wynik = WynikKlawisza::LimitCzasu;
    EFI_EVENT zdarzenia[2] = {we->WaitForKey, zegar};
    bool awaryjnie = false;
    for (UINT32 proba = 0; proba < MAKS_POBUDZEN_BEZ_KLAWISZA; ++proba) {
        UINTN indeks = ~UINTN(0);
        s = bs->WaitForEvent(2, zdarzenia, &indeks);
        if (EFI_ERROR(s) || indeks > 1) {
            log_status(log, "[BRB] klawiatura: WaitForEvent nieudane - tryb awaryjny Stall", s);
            awaryjnie = true;
            break;
        }
        if (indeks == 1) { wynik = WynikKlawisza::LimitCzasu; break; }
        EFI_INPUT_KEY klawisz{};
        s = we->ReadKeyStroke(we, &klawisz);
        if (s == EFI_SUCCESS) { wynik = WynikKlawisza::Klawisz; break; }
        if (s != EFI_NOT_READY) { *status = s; wynik = WynikKlawisza::BladUrzadzenia; break; }
        // Pobudzenie bez klawisza (dopuszczalne) - kolejna proba, liczba prob ograniczona.
    }
    bs->SetTimer(zegar, TimerCancel, 0);
    bs->CloseEvent(zegar);
    if (awaryjnie) {
        stan.tryb_awaryjny_klawiatury = true;
        *status = EFI_SUCCESS;
        return czekaj_awaryjnie(bs, we, u, status);
    }
    return wynik;
}

EFI_STATUS blad_kontrolowany(Konsola* k, LogSzeregowy& log, const char* opis_pl, const char* opis_log,
                             EFI_STATUS s) {
    log.tekst("[BRB] blad kontrolowany: ");
    log_status(log, opis_log, s);
    if (k) {
        ustaw_kolor(*k, log, EFI_TEXT_ATTR(EFI_YELLOW, EFI_BLACK));
        (void)wypisz(*k, opis_pl);
        ustaw_kolor(*k, log, EFI_TEXT_ATTR(EFI_LIGHTGRAY, EFI_BLACK));
    }
    log_status(log, "[BRB] zakonczenie: powrot do firmware", s);
    return s;
}

}  // namespace

const char* opis_bledu_firmware(BladFirmware blad) {
    switch (blad) {
        case BladFirmware::Brak: return "brak";
        case BladFirmware::BrakUchwytuObrazu: return "brak uchwytu obrazu";
        case BladFirmware::BrakTablicySystemowej: return "brak tablicy systemowej";
        case BladFirmware::ZlaSygnaturaTablicy: return "zla sygnatura tablicy systemowej";
        case BladFirmware::ZaMalaTablica: return "za maly rozmiar tablicy systemowej";
        case BladFirmware::ZaStaraRewizja: return "rewizja UEFI ponizej 2.0";
        case BladFirmware::BrakUslugRozruchowych: return "brak uslug rozruchowych";
        case BladFirmware::ZlaSygnaturaUslug: return "zla sygnatura uslug rozruchowych";
        case BladFirmware::ZaMaleUslugi: return "za maly rozmiar tablicy uslug rozruchowych";
        case BladFirmware::BrakFunkcjiUslug: return "brak wymaganej funkcji uslug rozruchowych";
        case BladFirmware::BrakKonsoliWyjscia: return "brak konsoli tekstowej (ConOut)";
    }
    return "nieznany";
}

const char* nazwa_statusu(EFI_STATUS s) {
    switch (s) {
        case EFI_SUCCESS: return "EFI_SUCCESS";
        case EFI_WARN_UNKNOWN_GLYPH: return "EFI_WARN_UNKNOWN_GLYPH";
        case EFI_LOAD_ERROR: return "EFI_LOAD_ERROR";
        case EFI_INVALID_PARAMETER: return "EFI_INVALID_PARAMETER";
        case EFI_UNSUPPORTED: return "EFI_UNSUPPORTED";
        case EFI_BAD_BUFFER_SIZE: return "EFI_BAD_BUFFER_SIZE";
        case EFI_BUFFER_TOO_SMALL: return "EFI_BUFFER_TOO_SMALL";
        case EFI_NOT_READY: return "EFI_NOT_READY";
        case EFI_DEVICE_ERROR: return "EFI_DEVICE_ERROR";
        case EFI_OUT_OF_RESOURCES: return "EFI_OUT_OF_RESOURCES";
        case EFI_NOT_FOUND: return "EFI_NOT_FOUND";
        case EFI_TIMEOUT: return "EFI_TIMEOUT";
        case EFI_ABORTED: return "EFI_ABORTED";
        case EFI_INCOMPATIBLE_VERSION: return "EFI_INCOMPATIBLE_VERSION";
        default: return EFI_ERROR(s) ? "inny blad" : "inne ostrzezenie";
    }
}

WynikWalidacji waliduj_firmware(EFI_HANDLE obraz, const EFI_SYSTEM_TABLE* st) {
    if (!obraz) return {EFI_INVALID_PARAMETER, BladFirmware::BrakUchwytuObrazu};
    if (!st) return {EFI_INVALID_PARAMETER, BladFirmware::BrakTablicySystemowej};
    // Najpierw naglowek (24 B), dopiero potem pola zalezne od HeaderSize.
    if (st->Hdr.Signature != EFI_SYSTEM_TABLE_SIGNATURE)
        return {EFI_INCOMPATIBLE_VERSION, BladFirmware::ZlaSygnaturaTablicy};
    if (st->Hdr.HeaderSize < sizeof(EFI_SYSTEM_TABLE))
        return {EFI_INCOMPATIBLE_VERSION, BladFirmware::ZaMalaTablica};
    if (st->Hdr.Revision < MIN_REWIZJA_UEFI)
        return {EFI_INCOMPATIBLE_VERSION, BladFirmware::ZaStaraRewizja};
    if (!st->ConOut || !st->ConOut->OutputString)
        return {EFI_UNSUPPORTED, BladFirmware::BrakKonsoliWyjscia};
    const EFI_BOOT_SERVICES* bs = st->BootServices;
    if (!bs) return {EFI_UNSUPPORTED, BladFirmware::BrakUslugRozruchowych};
    if (bs->Hdr.Signature != EFI_BOOT_SERVICES_SIGNATURE)
        return {EFI_INCOMPATIBLE_VERSION, BladFirmware::ZlaSygnaturaUslug};
    if (bs->Hdr.HeaderSize < MIN_ROZMIAR_USLUG)
        return {EFI_INCOMPATIBLE_VERSION, BladFirmware::ZaMaleUslugi};
    if (!bs->CreateEvent || !bs->SetTimer || !bs->WaitForEvent || !bs->CloseEvent || !bs->HandleProtocol ||
        !bs->Stall)
        return {EFI_UNSUPPORTED, BladFirmware::BrakFunkcjiUslug};
    return {EFI_SUCCESS, BladFirmware::Brak};
}

bool sprawdz_obraz(const EFI_LOADED_IMAGE_PROTOCOL* obraz, const EFI_SYSTEM_TABLE* st) {
    if (!obraz || obraz->Revision < EFI_LOADED_IMAGE_PROTOCOL_REVISION || obraz->SystemTable != st) return false;
    const uintptr_t baza = reinterpret_cast<uintptr_t>(obraz->ImageBase);
    const UINT64 rozmiar = obraz->ImageSize;
    if (baza == 0 || rozmiar == 0 || rozmiar > UINT64(~uintptr_t(0)) - baza) return false;
    const uintptr_t kod = reinterpret_cast<uintptr_t>(&sprawdz_obraz);
    const uintptr_t dane = reinterpret_cast<uintptr_t>(ZNACZNIK_RELOKACJI);
    if (kod < baza || kod - baza >= rozmiar) return false;
    if (dane < baza || dane - baza >= rozmiar) return false;
    return reinterpret_cast<uintptr_t>(WSKAZNIK_RELOKACJI) == dane;
}

EFI_STATUS uruchom(EFI_HANDLE obraz, EFI_SYSTEM_TABLE* st, LogSzeregowy& log, const Ustawienia& u,
                   const DostepFizyczny& pamiec, StanProgramu* stan_wy) {
    StanProgramu stan_lokalny;
    StanProgramu& stan = stan_wy ? *stan_wy : stan_lokalny;
    log.linia("[BRB] etap 1: wejscie UEFI");
    log.linia("[BRB] wersja " BRB_WERSJA_TEKST " (rozwojowa), architektura x86-64, tryb UEFI");

    const WynikWalidacji wal = waliduj_firmware(obraz, st);
    if (EFI_ERROR(wal.status)) {
        log.tekst("[BRB] kontrola firmware: BLAD - ");
        log.linia(opis_bledu_firmware(wal.blad));
        // ConOut jest sprawdzane zaraz po naglowku tablicy systemowej, wiec konsoli wolno uzyc tylko przy bledach
        // wykrytych pozniej (w tablicy uslug rozruchowych). Tekst bez polskich znakow (TestString niesprawdzone).
        Konsola k{st ? st->ConOut : nullptr, true, 0};
        const bool konsola_ok = wal.blad == BladFirmware::BrakUslugRozruchowych ||
                                wal.blad == BladFirmware::ZlaSygnaturaUslug ||
                                wal.blad == BladFirmware::ZaMaleUslugi || wal.blad == BladFirmware::BrakFunkcjiUslug;
        return blad_kontrolowany(konsola_ok ? &k : nullptr, log,
                                 "Błąd: oprogramowanie układowe UEFI nie spełnia wymagań programu rozruchowego.",
                                 "kontrola firmware", wal.status);
    }
    log.tekst("[BRB] kontrola firmware: OK rewizja=");
    log.dziesietnie(st->Hdr.Revision >> 16);
    log.znak('.');
    log.dziesietnie(st->Hdr.Revision & 0xFFFFu);
    log.tekst(" tablica=");
    log.dziesietnie(st->Hdr.HeaderSize);
    log.tekst(" uslugi=");
    log.dziesietnie(st->BootServices->Hdr.HeaderSize);
    log.linia(" B");

    EFI_BOOT_SERVICES* bs = st->BootServices;
    Konsola k{st->ConOut, false, 0};

    EFI_LOADED_IMAGE_PROTOCOL* zaladowany = nullptr;
    EFI_STATUS s = bs->HandleProtocol(obraz, &GUID_LOADED_IMAGE, reinterpret_cast<VOID**>(&zaladowany));
    if (EFI_ERROR(s) || !zaladowany) {
        k.transliteracja = true;
        return blad_kontrolowany(&k, log, "Błąd: brak protokołu EFI_LOADED_IMAGE dla programu rozruchowego.",
                                 "LoadedImage", EFI_ERROR(s) ? s : EFI_NOT_FOUND);
    }
    stan.relokacja_ok = sprawdz_obraz(zaladowany, st);
    log.tekst("[BRB] obraz: baza=");
    log.hex(reinterpret_cast<uintptr_t>(zaladowany->ImageBase));
    log.tekst(" rozmiar=");
    log.dziesietnie(zaladowany->ImageSize);
    log.linia(stan.relokacja_ok ? " relokacja=OK" : " relokacja=BLAD");
    if (!stan.relokacja_ok) {
        k.transliteracja = true;
        return blad_kontrolowany(&k, log, "Błąd: obraz programu rozruchowego został załadowany niepoprawnie.",
                                 "kontrola obrazu/relokacji", EFI_LOAD_ERROR);
    }

    k.transliteracja = potrzebna_transliteracja(k.wy, log, u);
    stan.transliteracja = k.transliteracja;
    s = ekran_naglowek(k, log);
    if (EFI_ERROR(s)) return blad_kontrolowany(nullptr, log, "", "konsola: OutputString", s);
    log.tekst("[BRB] konsola: gotowa, polskie znaki=");
    log.linia(k.transliteracja ? "transliteracja ASCII" : "tak");

    s = sprawdz_jadro(bs, st, zaladowany, pamiec, k, log, stan, obraz, u.przejscie);
    if (stan.watchdog_uzbrojony) wylacz_watchdog_menu(bs, log);   // system nie wystartowal: BRB wraca do firmware
    if (stan.proba_slotu) {
        // Slot oczekujacy nie wystartowal, a proba jest juz zapisana: ponowny start uruchomi slot potwierdzony.
        log.linia(ZAINST_LOG "slot oczekujacy nie wystartowal - ponowne uruchomienie do slotu potwierdzonego");
        (void)wypisz(k, "Komputer uruchomi się ponownie z poprzednią wersją systemu.");
        for (UINT32 i = 0; i < 30; ++i) bs->Stall(100000);   // 3 s na odczytanie komunikatu bledu
        auto* rt = static_cast<EFI_RUNTIME_SERVICES_RESET*>(st->RuntimeServices);
        if (rt && rt->ResetSystem) rt->ResetSystem(EfiResetCold, EFI_SUCCESS, 0, nullptr);
    }
    if (EFI_ERROR(s)) return blad_kontrolowany(nullptr, log, "", "konsola: OutputString", s);
    s = ekran_stopka(k, u, EFI_ERROR(stan.status_jadra));
    if (EFI_ERROR(s)) return blad_kontrolowany(nullptr, log, "", "konsola: OutputString", s);
    stan.ostrzezenia_glifow = k.ostrzezenia;

    EFI_SIMPLE_TEXT_INPUT_PROTOCOL* we = st->ConIn;
    if (!we || !we->ReadKeyStroke) {
        log.linia("[BRB] klawiatura: brak ConIn - powrot po krotkim oczekiwaniu");
        (void)wypisz(k, "Klawiatura UEFI jest niedostępna. Powrót do oprogramowania układowego.");
        for (UINT32 i = 0; i < u.czekanie_bez_klawiatury_s * 10u; ++i) bs->Stall(100000);
        const EFI_STATUS st_bez = EFI_ERROR(stan.status_jadra) ? stan.status_jadra : EFI_UNSUPPORTED;
        log_status(log, "[BRB] zakonczenie: powrot do firmware", st_bez);
        return st_bez;
    }

    // Status powrotu: blad jadra (Faza 3) ma pierwszenstwo przed wynikiem oczekiwania na klawisz.
    EFI_STATUS status_klawiatury = EFI_SUCCESS;
    stan.klawisz = czekaj_na_klawisz(bs, we, u, log, stan, &status_klawiatury);
    switch (stan.klawisz) {
        case WynikKlawisza::Klawisz: {
            log.linia("[BRB] klawiatura: klawisz odebrany");
            (void)wypisz(k, "Powrót do oprogramowania układowego.");
            const EFI_STATUS st_k = EFI_ERROR(stan.status_jadra) ? stan.status_jadra : EFI_SUCCESS;
            log_status(log, "[BRB] zakonczenie: powrot do firmware", st_k);
            return st_k;
        }
        case WynikKlawisza::LimitCzasu: {
            log.linia("[BRB] klawiatura: limit czasu bez klawisza");
            (void)wypisz(k, "Upłynął limit czasu. Powrót do oprogramowania układowego.");
            const EFI_STATUS st_l = EFI_ERROR(stan.status_jadra) ? stan.status_jadra : EFI_TIMEOUT;
            log_status(log, "[BRB] zakonczenie: powrot do firmware", st_l);
            return st_l;
        }
        case WynikKlawisza::BladUrzadzenia:
            break;
    }
    return blad_kontrolowany(&k, log, "Błąd klawiatury UEFI. Powrót do oprogramowania układowego.",
                             "klawiatura: ReadKeyStroke", status_klawiatury);
}

}  // namespace brb
