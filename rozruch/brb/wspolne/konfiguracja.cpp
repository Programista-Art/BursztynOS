#include "konfiguracja.h"

#include "informacje_mb2.h"
#include "iso9660.h"
#include "pamiec_podstawowa.h"
#include "zainstalowany.h"

namespace brb {

namespace {

constexpr const char* JADRO_WBUDOWANE = "\\boot\\system_operacyjny.bin";   // = SCIEZKA_JADRA (uefi/plik_jadra.h)
constexpr const char* PREFIKS_SCIEZKI = "\\boot\\";
constexpr const char* PREFIKS_PARAMETRU = "bursztyn.";
static_assert(CFG_MAKS_PARAMETRY_B < MB2_MAKS_LINIA, "linia polecen musi miescic sie w tagu MB2");
static_assert(CFG_MAKS_SCIEZKA < CFG_MAKS_SCIEZKA_ISO, "bufory sciezek");

uint32_t dlugosc(const char* s, uint32_t maks) {
    uint32_t n = 0;
    while (n < maks && s[n]) ++n;
    return n;
}

bool rowne(const char* a, uint32_t na, const char* b) {
    const uint32_t nb = dlugosc(b, 0xFFFF);
    if (na != nb) return false;
    for (uint32_t i = 0; i < na; ++i)
        if (a[i] != b[i]) return false;
    return true;
}

bool zaczyna(const char* a, uint32_t na, const char* p) {
    const uint32_t np = dlugosc(p, 0xFFFF);
    if (na < np) return false;
    for (uint32_t i = 0; i < np; ++i)
        if (a[i] != p[i]) return false;
    return true;
}

void kopiuj(char* cel, const char* zr, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) cel[i] = zr[i];
    cel[n] = 0;
}

bool znak_sciezki(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
           c == '-';
}

// Faza 5: '\boot\' + skladniki [A-Za-z0-9._-]+ rozdzielone '\'; bez pustych, '.' i '..'; bez koncowego '\'.
bool sciezka_poprawna(const char* s, uint32_t n) {
    if (n == 0 || n > CFG_MAKS_SCIEZKA || !zaczyna(s, n, PREFIKS_SCIEZKI)) return false;
    uint32_t i = 1;
    while (i <= n) {
        uint32_t j = i;
        while (j < n && s[j] != '\\') {
            if (!znak_sciezki(s[j])) return false;
            ++j;
        }
        const uint32_t dl = j - i;
        if (dl == 0) return false;
        if (dl == 1 && s[i] == '.') return false;
        if (dl == 2 && s[i] == '.' && s[i + 1] == '.') return false;
        if (j == n) return true;
        i = j + 1;
        if (i == n) return false;
    }
    return false;
}

void na_ucs2(const char* s, char16_t* cel) {
    uint32_t i = 0;
    for (; s[i]; ++i) cel[i] = char16_t(static_cast<unsigned char>(s[i]));
    cel[i] = 0;
}

// ---- Lista dozwolonych parametrow jadra (konsumenci: jadro/rdzen/kernel.cpp, jadro/gui/instalator.cpp) ----
// Jadro dopasowuje parametry PODLANCUCHEM (zadano_automatyczne_testy/akt_tekst_zawiera) - dlatego dozwolone sa
// wylacznie dokladne nazwy i wartosci (np. "bursztyn.abursztyn.installed=1" jest odrzucany).
constexpr uint8_t R_SYSTEM = 1, R_INSTALATOR = 2, R_DIAG = 4;
constexpr uint8_t R_ZAINST = 8;   // wpis rodzaj = zainstalowany
const char* const W_SLOT[] = {"A", "B"};
const char* const W_ODSW[] = {"60", "120", "144", "165", "240"};   // kernel.cpp odczytaj_odswiezanie_klatek
const char* const W_WIDEO[] = {"800x600",   "1024x768",  "1280x720",  "1280x800",  "1366x768",   // startup_modes
                               "1600x900",  "1920x1080", "2560x1440", "3440x1440", "3840x2160"};
const char* const W_JEDEN[] = {"1"};
const char* const W_TEST[] = {
    "automated",
#if defined(BRB_KONFIGURACJA_DIAGNOSTYCZNA)   // testy QEMU (narzedzia/brb/iso_testowe.py); produkcyjny BPR nie zna rodzaju diagnostyczny
    "stack_guard", "hda-tone", "hda-ring3", "hda-pcm",
#endif
};
const char* const W_EKRAN[] = {"host", "observe"};
const char* const W_ZERO[] = {"0"};
struct Dozwolony {
    const char* nazwa;
    const char* const* wartosci;
    uint32_t liczba;
    uint8_t rodzaje;
};
const Dozwolony DOZWOLONE[] = {
    {"bursztyn.refresh", W_ODSW, 5, R_SYSTEM | R_INSTALATOR | R_DIAG | R_ZAINST},
    {"bursztyn.video", W_WIDEO, 10, R_SYSTEM | R_INSTALATOR | R_DIAG | R_ZAINST},
    {"bursztyn.install", W_JEDEN, 1, R_INSTALATOR},
    {"bursztyn.test", W_TEST, sizeof(W_TEST) / sizeof(W_TEST[0]), R_DIAG},   // wylacznie wariant diagnostyczny BRB
#if defined(BRB_KONFIGURACJA_DIAGNOSTYCZNA)
    {"bursztyn.test.diskdestructive", W_JEDEN, 1, R_DIAG},
    {"bursztyn.test.gpu-capture", W_JEDEN, 1, R_DIAG},
    {"bursztyn.installed", W_JEDEN, 1, R_DIAG},
    {"bursztyn.slot", W_SLOT, 2, R_DIAG},
#endif
    {"bursztyn.display", W_EKRAN, 2, R_DIAG},
    {"bursztyn.splash", W_ZERO, 1, R_DIAG},
    {"bursztyn.installed", W_JEDEN, 1, R_ZAINST},   // wymagany w zainstalowany, niedozwolony gdzie indziej
    {"bursztyn.slot", W_SLOT, 2, R_ZAINST},         // opcjonalny; musi byc zgodny ze stanem LBA 2046/2047
};

uint8_t maska_rodzaju(RodzajWpisu r) {
    switch (r) {
        case RodzajWpisu::System: return R_SYSTEM;
        case RodzajWpisu::Instalator: return R_INSTALATOR;
        case RodzajWpisu::Diagnostyczny: return R_DIAG;
        case RodzajWpisu::Zainstalowany: return R_ZAINST;
        default: return 0;
    }
}

bool parametr_dozwolony(const char* t, uint32_t r, uint32_t dl, uint8_t maska) {
    for (const Dozwolony& d : DOZWOLONE) {
        if (!(d.rodzaje & maska) || !rowne(t, r, d.nazwa)) continue;
        for (uint32_t i = 0; i < d.liczba; ++i)
            if (rowne(t + r + 1, dl - r - 1, d.wartosci[i])) return true;
        return false;
    }
    return false;
}

// Linia polecen: 'bursztyn.<nazwa>=<wartosc>' rozdzielone pojedyncza spacja, bez powtorzen nazw, z listy dozwolonych.
BladKonfiguracji waliduj_linie(const char* s, uint32_t n, uint32_t maks_b, uint8_t maska, uint32_t* liczba,
                               bool* instalacja) {
    *liczba = 0;
    if (instalacja) *instalacja = false;
    if (n > maks_b) return BladKonfiguracji::LiniaZaDluga;
    uint32_t poczatki[CFG_MAKS_PARAMETRY];
    uint32_t dl_nazw[CFG_MAKS_PARAMETRY];
    uint32_t i = 0;
    while (i < n) {
        uint32_t j = i;
        while (j < n && s[j] != ' ') ++j;
        const uint32_t dl = j - i;
        if (dl == 0) return BladKonfiguracji::ParametrNiedozwolony;
        if (*liczba >= CFG_MAKS_PARAMETRY) return BladKonfiguracji::ZaDuzoParametrow;
        const char* t = s + i;
        if (!zaczyna(t, dl, PREFIKS_PARAMETRU)) return BladKonfiguracji::ParametrNiedozwolony;
        uint32_t r = 0;
        while (r < dl && t[r] != '=') ++r;
        const uint32_t np = dlugosc(PREFIKS_PARAMETRU, 16);
        if (r == dl || r <= np || dl - r - 1 == 0 || dl - r - 1 > CFG_MAKS_WARTOSC_PARAMETRU)
            return BladKonfiguracji::ParametrNiedozwolony;
        if (!parametr_dozwolony(t, r, dl, maska)) return BladKonfiguracji::ParametrNiedozwolony;
        for (uint32_t p = 0; p < *liczba; ++p) {
            if (dl_nazw[p] != r) continue;
            bool same = true;
            for (uint32_t k = 0; k < r && same; ++k) same = s[poczatki[p] + k] == t[k];
            if (same) return BladKonfiguracji::ParametrPowtorzony;
        }
        if (instalacja && rowne(t, dl, "bursztyn.install=1")) *instalacja = true;
        poczatki[*liczba] = i;
        dl_nazw[*liczba] = r;
        ++*liczba;
        if (j == n) break;
        i = j + 1;
        if (i == n) return BladKonfiguracji::ParametrNiedozwolony;
    }
    return BladKonfiguracji::Brak;
}

// Czy linia (tokeny rozdzielone pojedyncza spacja) zawiera dokladnie token t.
bool token_jest(const char* s, const char* t) {
    const uint32_t n = dlugosc(s, CFG_MAKS_PARAMETRY_B + 1), nt = dlugosc(t, 64);
    uint32_t i = 0;
    while (i < n) {
        uint32_t j = i;
        while (j < n && s[j] != ' ') ++j;
        if (rowne(s + i, j - i, t)) return true;
        i = j + 1;
    }
    (void)nt;
    return false;
}

// Etykieta modulu (specyfikacja-techniczna.md 7): [a-z0-9._/-]{1,63}; po "bsf/" dodatkowo wielkie litery
// (nazwy plikow czcionek). Plus reguly tagu MB2 (etykieta_poprawna).
bool etykieta_cfg(const char* e, uint32_t n) {
    if (n == 0 || n > MODUL_MAKS_ETYKIETA) return false;
    const bool bsf = zaczyna(e, n, "bsf/");
    for (uint32_t i = 0; i < n; ++i) {
        const char c = e[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '/' ||
                        c == '-' || (bsf && i >= 4 && c >= 'A' && c <= 'Z');
        if (!ok) return false;
    }
    return true;
}

bool opcjonalny_dozwolony(const char* e) {
    const uint32_t n = dlugosc(e, MODUL_MAKS_ETYKIETA + 1);
    return rowne(e, n, "zdjecia.pak") || rowne(e, n, "muzyka.pak") || rowne(e, n, "test8k.bmp");
}

// Polityka modulow wpisu: opcjonalne tylko z listy; wymagane zasoby Live obecne i wymagane.
BladKonfiguracji polityka_modulow(const WpisKonfiguracji& w, bool faza5) {
    bool tapety = false, ustawienia = false, czcionka = false, inst_stary = false, inst_jadro = false,
         inst_brb = false, inst_manifest = false;
    for (uint32_t i = 0; i < w.liczba_modulow; ++i) {
        const ModulKonfiguracji& m = w.moduly[i];
        const uint32_t n = dlugosc(m.etykieta, MODUL_MAKS_ETYKIETA + 1);
        if (!m.wymagany && !opcjonalny_dozwolony(m.etykieta)) return BladKonfiguracji::ModulPolityka;
        inst_stary |= rowne(m.etykieta, n, "installer.efi");
        if (!m.wymagany) continue;
        tapety |= rowne(m.etykieta, n, "tapety.pak");
        ustawienia |= rowne(m.etykieta, n, "bsf-settings");
        czcionka |= zaczyna(m.etykieta, n, "bsf/") && n > 4;
        inst_jadro |= rowne(m.etykieta, n, "installer.kernel");
        inst_brb |= rowne(m.etykieta, n, "installer.brb");
        inst_manifest |= rowne(m.etykieta, n, "installer.manifest");
    }
    if (w.rodzaj != RodzajWpisu::System && w.rodzaj != RodzajWpisu::Instalator) return BladKonfiguracji::Brak;
    if (!tapety) return BladKonfiguracji::ModulPolityka;
    if (faza5) return BladKonfiguracji::Brak;        // Faza 5: wymagany wylacznie tapety.pak (profil Fazy 5)
    if (!ustawienia || !czcionka) return BladKonfiguracji::ModulPolityka;
    // Jedyny ladunek instalatora: jadro + BPR + manifest. Inny ladunek (installer.efi) jest odrzucany.
    if (w.rodzaj == RodzajWpisu::Instalator && (!inst_jadro || !inst_brb || !inst_manifest || inst_stary))
        return BladKonfiguracji::ModulPolityka;
    return BladKonfiguracji::Brak;
}

// Pola wiersza rozdzielone pojedyncza spacja (max 3).
uint32_t pola(const char* s, uint32_t n, uint32_t poz[3][2], bool* blad) {
    uint32_t liczba = 0, i = 0;
    *blad = false;
    while (i < n) {
        uint32_t j = i;
        while (j < n && s[j] != ' ') ++j;
        if (j == i || liczba >= 3) { *blad = true; return 0; }
        poz[liczba][0] = i;
        poz[liczba][1] = j - i;
        ++liczba;
        if (j == n) break;
        i = j + 1;
        if (i == n) { *blad = true; return 0; }
    }
    return liczba;
}

// Faza 5: modul = <\boot\sciezka> <etykieta> <wymagany|opcjonalny>
BladKonfiguracji parsuj_modul_f5(const char* s, uint32_t n, ModulKonfiguracji* m) {
    uint32_t p[3][2];
    bool zle;
    if (pola(s, n, p, &zle) != 3 || zle) return BladKonfiguracji::ModulNiepoprawny;
    const char* sc = s + p[0][0];
    if (!sciezka_poprawna(sc, p[0][1])) return BladKonfiguracji::SciezkaNiepoprawna;
    if (p[1][1] > MODUL_MAKS_ETYKIETA) return BladKonfiguracji::EtykietaNiepoprawna;
    char etykieta[MODUL_MAKS_ETYKIETA + 1];
    kopiuj(etykieta, s + p[1][0], p[1][1]);
    if (!etykieta_poprawna(etykieta) || !etykieta_cfg(etykieta, p[1][1])) return BladKonfiguracji::EtykietaNiepoprawna;
    const char* fl = s + p[2][0];
    bool wymagany;
    if (rowne(fl, p[2][1], "wymagany")) wymagany = true;
    else if (rowne(fl, p[2][1], "opcjonalny")) wymagany = false;
    else return BladKonfiguracji::ModulNiepoprawny;
    kopiuj(m->sciezka, sc, p[0][1]);
    na_ucs2(m->sciezka, m->sciezka16);
    kopiuj(m->etykieta, etykieta, p[1][1]);
    m->wymagany = wymagany;
    return BladKonfiguracji::Brak;
}

// Faza 6: modul = </sciezka/iso> <etykieta> [opcjonalny]
BladKonfiguracji parsuj_modul_pelny(const char* s, uint32_t n, ModulKonfiguracji* m) {
    uint32_t p[3][2];
    bool zle;
    const uint32_t lp = pola(s, n, p, &zle);
    if (zle || lp < 2) return BladKonfiguracji::ModulNiepoprawny;
    const char* sc = s + p[0][0];
    if (p[0][1] > CFG_MAKS_SCIEZKA_ISO || !iso_sciezka_poprawna(sc, p[0][1])) return BladKonfiguracji::SciezkaNiepoprawna;
    if (p[1][1] > MODUL_MAKS_ETYKIETA) return BladKonfiguracji::EtykietaNiepoprawna;
    char etykieta[MODUL_MAKS_ETYKIETA + 1];
    kopiuj(etykieta, s + p[1][0], p[1][1]);
    if (!etykieta_poprawna(etykieta) || !etykieta_cfg(etykieta, p[1][1])) return BladKonfiguracji::EtykietaNiepoprawna;
    bool wymagany = true;
    if (lp == 3) {
        if (!rowne(s + p[2][0], p[2][1], "opcjonalny")) return BladKonfiguracji::ModulNiepoprawny;
        wymagany = false;
    }
    kopiuj(m->sciezka, sc, p[0][1]);
    na_ucs2(m->sciezka, m->sciezka16);
    kopiuj(m->etykieta, etykieta, p[1][1]);
    m->wymagany = wymagany;
    return BladKonfiguracji::Brak;
}

bool tytul_poprawny(const char* s, uint32_t n) {
    if (n == 0 || n > CFG_MAKS_TYTUL) return false;
    for (uint32_t i = 0; i < n; ++i)
        if (static_cast<unsigned char>(s[i]) < 0x20 || static_cast<unsigned char>(s[i]) > 0x7E) return false;
    return true;
}

// Scisly UTF-8 (bez nadmiarowych kodowan, surogatow, > U+10FFFF, znakow sterujacych). Zwraca liczbe znakow albo -1.
int32_t utf8_znaki(const char* s, uint32_t n) {
    int32_t znaki = 0;
    uint32_t i = 0;
    while (i < n) {
        const uint8_t c = uint8_t(s[i]);
        uint32_t cp, dl;
        if (c < 0x80) { cp = c; dl = 1; }
        else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; dl = 2; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; dl = 3; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; dl = 4; }
        else return -1;
        if (i + dl > n) return -1;
        for (uint32_t k = 1; k < dl; ++k) {
            const uint8_t d = uint8_t(s[i + k]);
            if ((d & 0xC0) != 0x80) return -1;
            cp = (cp << 6) | (d & 0x3F);
        }
        if ((dl == 2 && cp < 0x80) || (dl == 3 && cp < 0x800) || (dl == 4 && cp < 0x10000)) return -1;
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return -1;
        if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp < 0xA0)) return -1;
        i += dl;
        ++znaki;
    }
    return znaki;
}

WynikKonfiguracji porazka(KonfiguracjaBrb* wy, BladKonfiguracji b, uint32_t wiersz) {
    konfiguracja_wbudowana(wy);
    return WynikKonfiguracji{b, wiersz};
}

// Wspolny podzial na wiersze: [a, b) bez spacji brzegowych; zwraca false przy przekroczeniu dlugosci.
struct Wiersz {
    uint32_t a, b, nr;
};
bool nastepny_wiersz(const char* t, uint32_t n, uint32_t* i, uint32_t maks, Wiersz* w, bool* za_dlugi) {
    *za_dlugi = false;
    if (*i >= n) return false;
    ++w->nr;
    uint32_t j = *i;
    while (j < n && t[j] != '\n') ++j;
    uint32_t k = j;
    if (k > *i && t[k - 1] == '\r') --k;
    if (k - *i > maks) { *za_dlugi = true; return true; }
    uint32_t a = *i, b = k;
    while (a < b && t[a] == ' ') ++a;
    while (b > a && t[b - 1] == ' ') --b;
    w->a = a;
    w->b = b;
    *i = j + 1;
    return true;
}

// ---------------------------------------------------------------------------------------- podzbior Fazy 5
WynikKonfiguracji parsuj_faza5(const char* t, uint32_t n, KonfiguracjaBrb* wy) {
    if (n > CFG_FAZA5_MAKS_ROZMIAR) return porazka(wy, BladKonfiguracji::ZaDuza, 0);
    for (uint32_t i = 0; i < n; ++i) {
        const uint8_t c = uint8_t(t[i]);
        if (c == '\n' || (c >= 0x20 && c <= 0x7E)) continue;
        if (c == '\r' && i + 1 < n && t[i + 1] == '\n') continue;
        return porazka(wy, BladKonfiguracji::ZnakNiedozwolony, 0);
    }
    brb_memset(wy, 0, sizeof(*wy));
    WpisKonfiguracji& e = wy->wpisy[0];
    e.rodzaj = RodzajWpisu::System;
    bool jest_wersja = false, jest_tytul = false, jest_jadro = false, jest_linia = false;
    uint32_t i = 0;
    Wiersz w{0, 0, 0};
    bool za_dlugi;
    while (nastepny_wiersz(t, n, &i, CFG_MAKS_WIERSZ, &w, &za_dlugi)) {
        if (za_dlugi) return porazka(wy, BladKonfiguracji::ZaDlugiWiersz, w.nr);
        const uint32_t wiersz = w.nr;
        if (w.a == w.b || t[w.a] == '#') continue;
        uint32_t r = w.a;
        while (r < w.b && t[r] != '=') ++r;
        if (r == w.b) return porazka(wy, BladKonfiguracji::BrakRownosci, wiersz);
        uint32_t kk = r;
        while (kk > w.a && t[kk - 1] == ' ') --kk;
        uint32_t v = r + 1;
        while (v < w.b && t[v] == ' ') ++v;
        const char* klucz = t + w.a;
        const uint32_t nk = kk - w.a;
        const char* wart = t + v;
        const uint32_t nw = w.b - v;
        if (nk == 0) return porazka(wy, BladKonfiguracji::KluczNiepoprawny, wiersz);
        for (uint32_t q = 0; q < nk; ++q)
            if (!((klucz[q] >= 'a' && klucz[q] <= 'z') || klucz[q] == '_'))
                return porazka(wy, BladKonfiguracji::KluczNiepoprawny, wiersz);
        if (nw == 0) return porazka(wy, BladKonfiguracji::PustaWartosc, wiersz);
        if (!jest_wersja && !rowne(klucz, nk, "wersja")) return porazka(wy, BladKonfiguracji::WersjaNiePierwsza, wiersz);
        if (rowne(klucz, nk, "wersja")) {
            if (jest_wersja) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, wiersz);
            if (!rowne(wart, nw, "1")) return porazka(wy, BladKonfiguracji::ZlaWersja, wiersz);
            jest_wersja = true;
            wy->wersja = CFG_WERSJA;
        } else if (rowne(klucz, nk, "tytul")) {
            if (jest_tytul) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, wiersz);
            if (!tytul_poprawny(wart, nw)) return porazka(wy, BladKonfiguracji::TytulNiepoprawny, wiersz);
            kopiuj(e.nazwa, wart, nw);
            jest_tytul = true;
        } else if (rowne(klucz, nk, "jadro")) {
            if (jest_jadro) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, wiersz);
            if (!sciezka_poprawna(wart, nw)) return porazka(wy, BladKonfiguracji::SciezkaNiepoprawna, wiersz);
            kopiuj(e.jadro, wart, nw);
            na_ucs2(e.jadro, e.jadro16);
            jest_jadro = true;
        } else if (rowne(klucz, nk, "linia")) {
            if (jest_linia) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, wiersz);
            uint32_t lp = 0;
            const BladKonfiguracji bl = waliduj_linie(wart, nw, CFG_MAKS_LINIA, R_SYSTEM, &lp, nullptr);
            if (bl != BladKonfiguracji::Brak) return porazka(wy, bl, wiersz);
            kopiuj(e.linia, wart, nw);
            e.liczba_parametrow = lp;
            jest_linia = true;
        } else if (rowne(klucz, nk, "modul")) {
            if (e.liczba_modulow >= LICZBA_MODULOW_FAZY5) return porazka(wy, BladKonfiguracji::ZaDuzoModulow, wiersz);
            ModulKonfiguracji& m = e.moduly[e.liczba_modulow];
            const BladKonfiguracji bm = parsuj_modul_f5(wart, nw, &m);
            if (bm != BladKonfiguracji::Brak) return porazka(wy, bm, wiersz);
            for (uint32_t p = 0; p < e.liczba_modulow; ++p) {
                const char* et = e.moduly[p].etykieta;
                if (rowne(et, dlugosc(et, MODUL_MAKS_ETYKIETA + 1), m.etykieta))
                    return porazka(wy, BladKonfiguracji::EtykietaPowtorzona, wiersz);
            }
            ++e.liczba_modulow;
        } else {
            return porazka(wy, BladKonfiguracji::NieznanyKlucz, wiersz);
        }
    }
    if (!jest_wersja) return porazka(wy, BladKonfiguracji::WersjaNiePierwsza, 0);
    if (!jest_jadro) return porazka(wy, BladKonfiguracji::BrakJadra, 0);
    if (!jest_tytul) kopiuj(e.nazwa, "Bursztyn OS", 11);
    const BladKonfiguracji bp = polityka_modulow(e, true);
    if (bp != BladKonfiguracji::Brak) return porazka(wy, bp, 0);
    wy->format = FormatKonfiguracji::Faza5;
    wy->wbudowana = false;
    wy->limit_czasu = 0;
    wy->port_szeregowy = true;
    wy->liczba_wpisow = 1;
    wy->domyslny = 0;
    wybierz_wpis(wy, 0);
    if (waliduj_opisy(wy->opisy, wy->liczba_modulow) != BladModulu::Brak)
        return porazka(wy, BladKonfiguracji::EtykietaNiepoprawna, 0);
    return WynikKonfiguracji{BladKonfiguracji::Brak, 0};
}

// ---------------------------------------------------------------------------------------- pelna gramatyka
bool tak_nie(const char* w, uint32_t n, bool* wy) {
    if (rowne(w, n, "tak")) { *wy = true; return true; }
    if (rowne(w, n, "nie")) { *wy = false; return true; }
    return false;
}

bool liczba_dziesietna(const char* w, uint32_t n, uint32_t maks, uint32_t* wy) {
    if (n == 0 || n > 4 || (n > 1 && w[0] == '0')) return false;
    uint32_t v = 0;
    for (uint32_t i = 0; i < n; ++i) {
        if (w[i] < '0' || w[i] > '9') return false;
        v = v * 10 + uint32_t(w[i] - '0');
    }
    if (v > maks) return false;
    *wy = v;
    return true;
}

WynikKonfiguracji parsuj_pelny(const char* t, uint32_t n, KonfiguracjaBrb* wy) {
    if (n > CFG_MAKS_ROZMIAR_PLIKU) return porazka(wy, BladKonfiguracji::ZaDuza, 0);
    // Znaki: ASCII 0x20..0x7E, LF, CR przed LF, UTF-8 (sprawdzany scisle w nazwach; poza nazwa - blad nizej).
    for (uint32_t i = 0; i < n; ++i) {
        const uint8_t c = uint8_t(t[i]);
        if (c == '\n' || (c >= 0x20 && c <= 0x7E) || c >= 0x80) continue;
        if (c == '\r' && i + 1 < n && t[i + 1] == '\n') continue;
        return porazka(wy, BladKonfiguracji::ZnakNiedozwolony, 0);
    }
    brb_memset(wy, 0, sizeof(*wy));
    wy->limit_czasu = 3;
    wy->port_szeregowy = true;
    wy->grafika_szer = 1280;
    wy->grafika_wys = 720;
    enum class Sekcja { Brak, Globalne, Wpis } sekcja = Sekcja::Brak;
    bool jest_globalna = false, jest_wersja = false;
    bool g_dom = false, g_lim = false, g_graf = false, g_asc = false, g_port = false, g_int = false;
    char domyslny[CFG_MAKS_NAZWA_B + 1] = {0};
    uint32_t dl_domyslny = 0, wiersz_domyslny = 0;
    bool w_nazwa = false, w_rodzaj = false, w_jadro = false, w_param = false;
    bool w_dysk = false, w_esp = false, w_bsp = false, w_sha[2] = {false, false}, w_skroty = false;
    uint32_t i = 0;
    Wiersz w{0, 0, 0};
    bool za_dlugi;
    auto zamknij_wpis = [&](uint32_t nr) -> WynikKonfiguracji {
        WpisKonfiguracji& e = wy->wpisy[wy->liczba_wpisow - 1];
        if (!w_nazwa || !w_rodzaj) return WynikKonfiguracji{BladKonfiguracji::BrakWymaganegoPola, nr};
        const bool uruchamia = wpis_uruchamia_jadro(e.rodzaj);
        const bool zainst = e.rodzaj == RodzajWpisu::Zainstalowany;
        if (!zainst && (w_dysk || w_esp || w_bsp || w_sha[0] || w_sha[1] || w_skroty))
            return WynikKonfiguracji{BladKonfiguracji::PoleZakazane, nr};
        if (zainst) {
            // Sciezki jader stale (\boot\jadro_a.bin / jadro_b.bin), zadnych modulow (system zainstalowany nie
            // potrzebuje zasobow Live), wymagane identyfikatory celu i co najmniej jeden przypiety skrot.
            if (w_jadro || e.liczba_modulow) return WynikKonfiguracji{BladKonfiguracji::PoleZakazane, nr};
            // Jedno zrodlo skrotow: przypiete w pliku albo rekord stanu, nigdy oba.
            if (w_skroty && (w_sha[0] || w_sha[1])) return WynikKonfiguracji{BladKonfiguracji::PoleZakazane, nr};
            if (!w_dysk || !w_esp || !w_bsp || (!w_sha[0] && !w_sha[1] && !w_skroty) || !w_param)
                return WynikKonfiguracji{BladKonfiguracji::BrakWymaganegoPola, nr};
            if (!brb_memcmp(e.cel_dysk, e.cel_esp, 16) || !brb_memcmp(e.cel_dysk, e.cel_bsp, 16) ||
                !brb_memcmp(e.cel_esp, e.cel_bsp, 16))
                return WynikKonfiguracji{BladKonfiguracji::GuidNiepoprawny, nr};
            uint32_t lp = 0;
            const BladKonfiguracji bl = waliduj_linie(e.linia, dlugosc(e.linia, CFG_MAKS_PARAMETRY_B + 1),
                                                      CFG_MAKS_PARAMETRY_B, R_ZAINST, &lp, nullptr);
            if (bl != BladKonfiguracji::Brak) return WynikKonfiguracji{bl, nr};
            if (!token_jest(e.linia, "bursztyn.installed=1"))
                return WynikKonfiguracji{BladKonfiguracji::ParametrNiedozwolony, nr};
            e.liczba_parametrow = lp;
        }
        if (uruchamia && !zainst && !w_jadro) return WynikKonfiguracji{BladKonfiguracji::BrakJadra, nr};
        if (!uruchamia && (w_jadro || w_param || e.liczba_modulow))
            return WynikKonfiguracji{BladKonfiguracji::PoleZakazane, nr};
        if (uruchamia && !zainst) {
            bool instalacja = false;
            uint32_t lp = 0;
            const BladKonfiguracji bl = waliduj_linie(e.linia, dlugosc(e.linia, CFG_MAKS_PARAMETRY_B + 1),
                                                      CFG_MAKS_PARAMETRY_B, maska_rodzaju(e.rodzaj), &lp, &instalacja);
            if (bl != BladKonfiguracji::Brak) return WynikKonfiguracji{bl, nr};
            if ((e.rodzaj == RodzajWpisu::Instalator) != instalacja)
                return WynikKonfiguracji{BladKonfiguracji::ParametrNiedozwolony, nr};
            const BladKonfiguracji bp = polityka_modulow(e, false);
            if (bp != BladKonfiguracji::Brak) return WynikKonfiguracji{bp, nr};
        }
        for (uint32_t p = 0; p + 1 < wy->liczba_wpisow; ++p)
            if (rowne(wy->wpisy[p].nazwa, dlugosc(wy->wpisy[p].nazwa, CFG_MAKS_NAZWA_B + 1), e.nazwa))
                return WynikKonfiguracji{BladKonfiguracji::NazwaPowtorzona, nr};
        return WynikKonfiguracji{BladKonfiguracji::Brak, 0};
    };
    while (nastepny_wiersz(t, n, &i, CFG_PELNY_MAKS_WIERSZ, &w, &za_dlugi)) {
        if (za_dlugi) return porazka(wy, BladKonfiguracji::ZaDlugiWiersz, w.nr);
        const uint32_t nr = w.nr;
        if (w.a == w.b || t[w.a] == '#') continue;
        if (t[w.a] == '[') {
            const char* s = t + w.a;
            const uint32_t ns = w.b - w.a;
            if (rowne(s, ns, "[globalne]")) {
                if (jest_globalna) return porazka(wy, BladKonfiguracji::SekcjaNiepoprawna, nr);
                jest_globalna = true;
                sekcja = Sekcja::Globalne;
            } else if (rowne(s, ns, "[wpis]")) {
                if (!jest_globalna) return porazka(wy, BladKonfiguracji::BrakSekcjiGlobalnej, nr);
                if (sekcja == Sekcja::Globalne && !jest_wersja) return porazka(wy, BladKonfiguracji::ZlaWersja, nr);
                if (sekcja == Sekcja::Wpis) {
                    const WynikKonfiguracji z = zamknij_wpis(nr);
                    if (z.blad != BladKonfiguracji::Brak) return porazka(wy, z.blad, z.wiersz);
                }
                if (wy->liczba_wpisow >= CFG_MAKS_WPISOW) return porazka(wy, BladKonfiguracji::ZaDuzoWpisow, nr);
                ++wy->liczba_wpisow;
                sekcja = Sekcja::Wpis;
                w_nazwa = w_rodzaj = w_jadro = w_param = false;
                w_dysk = w_esp = w_bsp = w_sha[0] = w_sha[1] = w_skroty = false;
            } else {
                return porazka(wy, BladKonfiguracji::SekcjaNiepoprawna, nr);
            }
            continue;
        }
        if (sekcja == Sekcja::Brak) return porazka(wy, BladKonfiguracji::BrakSekcjiGlobalnej, nr);
        uint32_t r = w.a;
        while (r < w.b && t[r] != '=') ++r;
        if (r == w.b) return porazka(wy, BladKonfiguracji::BrakRownosci, nr);
        uint32_t kk = r;
        while (kk > w.a && t[kk - 1] == ' ') --kk;
        uint32_t v = r + 1;
        while (v < w.b && t[v] == ' ') ++v;
        const char* klucz = t + w.a;
        const uint32_t nk = kk - w.a;
        const char* wart = t + v;
        uint32_t nw = w.b - v;
        if (nk == 0) return porazka(wy, BladKonfiguracji::KluczNiepoprawny, nr);
        for (uint32_t q = 0; q < nk; ++q)
            if (!((klucz[q] >= 'a' && klucz[q] <= 'z') || klucz[q] == '_'))
                return porazka(wy, BladKonfiguracji::KluczNiepoprawny, nr);
        // Wartosc cytowana: "..." bez '"' wewnatrz; niecytowana: bez '"' i '#'.
        if (nw && wart[0] == '"') {
            if (nw < 2 || wart[nw - 1] != '"') return porazka(wy, BladKonfiguracji::CudzyslowNiepoprawny, nr);
            ++wart;
            nw -= 2;
            for (uint32_t q = 0; q < nw; ++q)
                if (wart[q] == '"') return porazka(wy, BladKonfiguracji::CudzyslowNiepoprawny, nr);
        } else {
            for (uint32_t q = 0; q < nw; ++q)
                if (wart[q] == '"' || wart[q] == '#') return porazka(wy, BladKonfiguracji::CudzyslowNiepoprawny, nr);
        }
        if (nw == 0) return porazka(wy, BladKonfiguracji::PustaWartosc, nr);
        const bool nazwa_klucz = sekcja == Sekcja::Wpis && rowne(klucz, nk, "nazwa");
        if (!nazwa_klucz)                  // UTF-8 spoza ASCII wylacznie w nazwie wpisu
            for (uint32_t q = 0; q < nw; ++q)
                if (uint8_t(wart[q]) >= 0x80) return porazka(wy, BladKonfiguracji::ZnakNiedozwolony, nr);
        if (sekcja == Sekcja::Globalne) {
            if (!jest_wersja && !rowne(klucz, nk, "wersja_formatu")) return porazka(wy, BladKonfiguracji::WersjaNiePierwsza, nr);
            if (rowne(klucz, nk, "wersja_formatu")) {
                if (jest_wersja) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
                if (!rowne(wart, nw, "1")) return porazka(wy, BladKonfiguracji::ZlaWersja, nr);
                jest_wersja = true;
                wy->wersja = CFG_WERSJA;
            } else if (rowne(klucz, nk, "domyslny")) {
                if (g_dom) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
                if (nw > CFG_MAKS_NAZWA_B) return porazka(wy, BladKonfiguracji::DomyslnyNiepoprawny, nr);
                kopiuj(domyslny, wart, nw);
                dl_domyslny = nw;
                wiersz_domyslny = nr;
                g_dom = true;
            } else if (rowne(klucz, nk, "limit_czasu")) {
                if (g_lim) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
                if (!liczba_dziesietna(wart, nw, CFG_MAKS_LIMIT_CZASU, &wy->limit_czasu))
                    return porazka(wy, BladKonfiguracji::WartoscPozaZakresem, nr);
                g_lim = true;
            } else if (rowne(klucz, nk, "grafika")) {
                if (g_graf) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
                g_graf = true;
                if (rowne(wart, nw, "auto")) {
                    wy->grafika_szer = wy->grafika_wys = 0;
                } else {
                    bool ok = false;
                    for (const char* m : W_WIDEO)
                        if (rowne(wart, nw, m)) ok = true;
                    if (!ok) return porazka(wy, BladKonfiguracji::WartoscPozaZakresem, nr);
                    uint32_t x = 0;
                    while (wart[x] != 'x') ++x;
                    uint32_t sz = 0, wysok = 0;
                    liczba_dziesietna(wart, x, 9999, &sz);
                    liczba_dziesietna(wart + x + 1, nw - x - 1, 9999, &wysok);
                    wy->grafika_szer = sz;
                    wy->grafika_wys = wysok;
                }
            } else if (rowne(klucz, nk, "tekst_ascii")) {
                if (g_asc) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
                if (!tak_nie(wart, nw, &wy->tekst_ascii)) return porazka(wy, BladKonfiguracji::WartoscPozaZakresem, nr);
                g_asc = true;
            } else if (rowne(klucz, nk, "port_szeregowy")) {
                if (g_port) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
                if (!tak_nie(wart, nw, &wy->port_szeregowy)) return porazka(wy, BladKonfiguracji::WartoscPozaZakresem, nr);
                g_port = true;
            } else if (rowne(klucz, nk, "interfejs")) {
                if (g_int) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
                if (rowne(wart, nw, "tekst")) wy->interfejs = InterfejsMenu::Tekst;
                else if (rowne(wart, nw, "grafika")) wy->interfejs = InterfejsMenu::Grafika;
                else if (rowne(wart, nw, "auto")) wy->interfejs = InterfejsMenu::Auto;
                else return porazka(wy, BladKonfiguracji::WartoscPozaZakresem, nr);
                g_int = true;
            } else {
                return porazka(wy, BladKonfiguracji::NieznanyKlucz, nr);
            }
            continue;
        }
        WpisKonfiguracji& e = wy->wpisy[wy->liczba_wpisow - 1];
        if (nazwa_klucz) {
            if (w_nazwa) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
            const int32_t zn = utf8_znaki(wart, nw);
            if (zn < 1 || uint32_t(zn) > CFG_MAKS_NAZWA_ZNAKI || nw > CFG_MAKS_NAZWA_B)
                return porazka(wy, zn < 0 ? BladKonfiguracji::Utf8Niepoprawny : BladKonfiguracji::NazwaNiepoprawna, nr);
            kopiuj(e.nazwa, wart, nw);
            w_nazwa = true;
        } else if (rowne(klucz, nk, "rodzaj")) {
            if (w_rodzaj) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
            if (rowne(wart, nw, "system")) e.rodzaj = RodzajWpisu::System;
            else if (rowne(wart, nw, "instalator")) e.rodzaj = RodzajWpisu::Instalator;
            else if (rowne(wart, nw, "uruchom_ponownie")) e.rodzaj = RodzajWpisu::UruchomPonownie;
            else if (rowne(wart, nw, "wylacz")) e.rodzaj = RodzajWpisu::Wylacz;
            else if (rowne(wart, nw, "zainstalowany")) e.rodzaj = RodzajWpisu::Zainstalowany;
            else if (rowne(wart, nw, "diagnostyczny")) {
#if defined(BRB_KONFIGURACJA_DIAGNOSTYCZNA)
                e.rodzaj = RodzajWpisu::Diagnostyczny;
#else
                return porazka(wy, BladKonfiguracji::RodzajNieobslugiwany, nr);   // wylacznie wariant diagnostyczny
#endif
            } else if (rowne(wart, nw, "awaryjny")) {
                return porazka(wy, BladKonfiguracji::RodzajNieobslugiwany, nr);   // P-07 nierozstrzygniete
            } else {
                return porazka(wy, BladKonfiguracji::RodzajNiepoprawny, nr);
            }
            w_rodzaj = true;
        } else if (rowne(klucz, nk, "jadro")) {
            if (w_jadro) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
            if (nw > CFG_MAKS_SCIEZKA_ISO || !iso_sciezka_poprawna(wart, nw)) return porazka(wy, BladKonfiguracji::SciezkaNiepoprawna, nr);
            kopiuj(e.jadro, wart, nw);
            na_ucs2(e.jadro, e.jadro16);
            w_jadro = true;
        } else if (rowne(klucz, nk, "parametry")) {
            if (w_param) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
            if (nw > CFG_MAKS_PARAMETRY_B) return porazka(wy, BladKonfiguracji::LiniaZaDluga, nr);
            kopiuj(e.linia, wart, nw);
            w_param = true;
        } else if (rowne(klucz, nk, "modul")) {
            if (e.liczba_modulow >= MODULY_MAKS) return porazka(wy, BladKonfiguracji::ZaDuzoModulow, nr);
            ModulKonfiguracji& m = e.moduly[e.liczba_modulow];
            const BladKonfiguracji bm = parsuj_modul_pelny(wart, nw, &m);
            if (bm != BladKonfiguracji::Brak) return porazka(wy, bm, nr);
            for (uint32_t p = 0; p < e.liczba_modulow; ++p) {
                const char* et = e.moduly[p].etykieta;
                if (rowne(et, dlugosc(et, MODUL_MAKS_ETYKIETA + 1), m.etykieta))
                    return porazka(wy, BladKonfiguracji::EtykietaPowtorzona, nr);
            }
            ++e.liczba_modulow;
        } else if (rowne(klucz, nk, "dysk_guid") || rowne(klucz, nk, "esp_guid") || rowne(klucz, nk, "bsp_guid")) {
            const int ktory = rowne(klucz, nk, "dysk_guid") ? 0 : rowne(klucz, nk, "esp_guid") ? 1 : 2;
            bool& jest = ktory == 0 ? w_dysk : ktory == 1 ? w_esp : w_bsp;
            if (jest) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
            Guid g;
            if (!guid_z_tekstu(wart, nw, &g)) return porazka(wy, BladKonfiguracji::GuidNiepoprawny, nr);
            brb_memcpy(ktory == 0 ? e.cel_dysk : ktory == 1 ? e.cel_esp : e.cel_bsp, g.b, 16);
            jest = true;
        } else if (rowne(klucz, nk, "skrot_a") || rowne(klucz, nk, "skrot_b")) {
            const int s = rowne(klucz, nk, "skrot_a") ? 0 : 1;
            if (w_sha[s]) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
            if (!skrot_z_tekstu(wart, nw, e.sha256_slotu[s])) return porazka(wy, BladKonfiguracji::SkrotNiepoprawny, nr);
            e.sha256_jest[s] = true;
            w_sha[s] = true;
#if !defined(BRB_ZAINSTALOWANY_8R0)
        } else if (rowne(klucz, nk, "skroty")) {
            if (w_skroty) return porazka(wy, BladKonfiguracji::PowtorzonyKlucz, nr);
            if (!rowne(wart, nw, "stan")) return porazka(wy, BladKonfiguracji::SkrotNiepoprawny, nr);
            e.skroty_ze_stanu = w_skroty = true;
#endif
        } else if (rowne(klucz, nk, "slot")) {
            return porazka(wy, BladKonfiguracji::RodzajNieobslugiwany, nr);       // system zainstalowany: Faza 8
        } else {
            return porazka(wy, BladKonfiguracji::NieznanyKlucz, nr);
        }
    }
    if (!jest_globalna) return porazka(wy, BladKonfiguracji::BrakSekcjiGlobalnej, 0);
    if (!jest_wersja) return porazka(wy, BladKonfiguracji::ZlaWersja, 0);
    if (wy->liczba_wpisow == 0) return porazka(wy, BladKonfiguracji::BrakWpisow, 0);
    const WynikKonfiguracji z = zamknij_wpis(w.nr);
    if (z.blad != BladKonfiguracji::Brak) return porazka(wy, z.blad, z.wiersz);
    // Domyslny: nazwa wpisu albo numer 1..liczba; musi wskazywac wpis uruchamiajacy jadro.
    uint32_t dom = 0;
    if (g_dom) {
        uint32_t numer = 0;
        bool ok = false;
        if (liczba_dziesietna(domyslny, dl_domyslny, CFG_MAKS_WPISOW, &numer) && numer >= 1 && numer <= wy->liczba_wpisow) {
            dom = numer - 1;
            ok = true;
        } else {
            for (uint32_t p = 0; p < wy->liczba_wpisow; ++p)
                if (rowne(domyslny, dl_domyslny, wy->wpisy[p].nazwa)) { dom = p; ok = true; }
        }
        if (!ok) return porazka(wy, BladKonfiguracji::DomyslnyNiepoprawny, wiersz_domyslny);
    }
    if (!wpis_uruchamia_jadro(wy->wpisy[dom].rodzaj)) return porazka(wy, BladKonfiguracji::DomyslnyNiepoprawny, wiersz_domyslny);
    wy->domyslny = dom;
    wy->format = FormatKonfiguracji::Pelny;
    wy->wbudowana = false;
    wybierz_wpis(wy, dom);
    for (uint32_t p = 0; p < wy->liczba_wpisow; ++p) {
        // Kazda lista modulow przez walidator fazy 4B (ten sam kod co przy ladowaniu).
        OpisModulu tmp[MODULY_MAKS];
        const WpisKonfiguracji& e = wy->wpisy[p];
        for (uint32_t q = 0; q < e.liczba_modulow; ++q)
            tmp[q] = OpisModulu{e.moduly[q].sciezka16, e.moduly[q].sciezka, e.moduly[q].etykieta, e.moduly[q].wymagany};
        if (waliduj_opisy(tmp, e.liczba_modulow) != BladModulu::Brak)
            return porazka(wy, BladKonfiguracji::EtykietaNiepoprawna, 0);
    }
    return WynikKonfiguracji{BladKonfiguracji::Brak, 0};
}

}  // namespace

bool wpis_uruchamia_jadro(RodzajWpisu r) {
    if (r == RodzajWpisu::Zainstalowany) return true;
    return r == RodzajWpisu::System || r == RodzajWpisu::Instalator || r == RodzajWpisu::Diagnostyczny;
}

int slot_w_linii(const char* linia) {
    if (!linia) return -1;
    if (token_jest(linia, "bursztyn.slot=A")) return 0;
    if (token_jest(linia, "bursztyn.slot=B")) return 1;
    return -1;
}

void uzupelnij_opisy(KonfiguracjaBrb* k) {
    for (uint32_t i = 0; i < MODULY_MAKS; ++i) {
        ModulKonfiguracji& m = k->moduly[i];
        k->opisy[i] = OpisModulu{m.sciezka16, m.sciezka, m.etykieta, m.wymagany};
    }
}

bool wybierz_wpis(KonfiguracjaBrb* k, uint32_t indeks) {
    if (indeks >= k->liczba_wpisow) return false;
    const WpisKonfiguracji& e = k->wpisy[indeks];
    k->wybrany = indeks;
    k->rodzaj = e.rodzaj;
    k->zrodlo_iso = e.jadro[0] == '/';
    brb_memcpy(k->tytul, e.nazwa, sizeof(k->tytul));
    brb_memcpy(k->jadro, e.jadro, sizeof(k->jadro));
    brb_memcpy(k->jadro16, e.jadro16, sizeof(k->jadro16));
    brb_memcpy(k->linia, e.linia, sizeof(k->linia));
    k->liczba_parametrow = e.liczba_parametrow;
    if (wpis_uruchamia_jadro(e.rodzaj) && k->format == FormatKonfiguracji::Pelny) {
        uint32_t lp = 0;
        (void)waliduj_linie(k->linia, dlugosc(k->linia, CFG_MAKS_PARAMETRY_B + 1), CFG_MAKS_PARAMETRY_B,
                            maska_rodzaju(e.rodzaj), &lp, nullptr);
        k->liczba_parametrow = lp;
    }
    k->liczba_modulow = e.liczba_modulow;
    brb_memset(k->moduly, 0, sizeof(k->moduly));
    for (uint32_t i = 0; i < e.liczba_modulow; ++i) k->moduly[i] = e.moduly[i];
    uzupelnij_opisy(k);
    return true;
}

void konfiguracja_wbudowana(KonfiguracjaBrb* wy) {
    brb_memset(wy, 0, sizeof(*wy));
    wy->wersja = CFG_WERSJA;
    wy->wbudowana = true;
    wy->format = FormatKonfiguracji::Wbudowana;
    wy->port_szeregowy = true;
    wy->liczba_wpisow = 1;
    WpisKonfiguracji& e = wy->wpisy[0];
    e.rodzaj = RodzajWpisu::System;
    kopiuj(e.nazwa, "Bursztyn OS", 11);
    kopiuj(e.jadro, JADRO_WBUDOWANE, dlugosc(JADRO_WBUDOWANE, CFG_MAKS_SCIEZKA));
    na_ucs2(e.jadro, e.jadro16);
    const uint32_t ll = dlugosc(LINIA_POLECEN_DOMYSLNA, CFG_MAKS_LINIA);
    kopiuj(e.linia, LINIA_POLECEN_DOMYSLNA, ll);
    uint32_t lp = 0;
    (void)waliduj_linie(e.linia, ll, CFG_MAKS_LINIA, R_SYSTEM, &lp, nullptr);
    e.liczba_parametrow = lp;
    e.liczba_modulow = LICZBA_MODULOW_DOMYSLNYCH;
    for (uint32_t i = 0; i < LICZBA_MODULOW_DOMYSLNYCH; ++i) {
        const OpisModulu& o = MODULY_DOMYSLNE[i];
        ModulKonfiguracji& m = e.moduly[i];
        kopiuj(m.sciezka, o.sciezka_ascii, dlugosc(o.sciezka_ascii, CFG_MAKS_SCIEZKA));
        na_ucs2(m.sciezka, m.sciezka16);
        kopiuj(m.etykieta, o.etykieta, dlugosc(o.etykieta, MODUL_MAKS_ETYKIETA));
        m.wymagany = o.wymagany;
    }
    wybierz_wpis(wy, 0);
}

WynikKonfiguracji parsuj_konfiguracje(const uint8_t* dane, uint64_t rozmiar, KonfiguracjaBrb* wy) {
    if (!wy) return WynikKonfiguracji{BladKonfiguracji::Pusta, 0};
    if (!dane || rozmiar == 0) return porazka(wy, BladKonfiguracji::Pusta, 0);
    if (rozmiar > CFG_MAKS_ROZMIAR_PLIKU) return porazka(wy, BladKonfiguracji::ZaDuza, 0);
    const char* t = reinterpret_cast<const char*>(dane);
    const uint32_t n = uint32_t(rozmiar);
    // Wykrycie formatu: pierwszy wiersz niebedacy komentarzem ani pustym.
    uint32_t i = 0;
    while (i < n) {
        uint32_t j = i;
        while (j < n && t[j] != '\n') ++j;
        uint32_t a = i, b = j;
        if (b > a && t[b - 1] == '\r') --b;
        while (a < b && t[a] == ' ') ++a;
        if (a < b && t[a] != '#') {
            if (t[a] == '[') return parsuj_pelny(t, n, wy);
            return parsuj_faza5(t, n, wy);
        }
        i = j + 1;
    }
    return parsuj_faza5(t, n, wy);     // same komentarze -> blad Fazy 5 (brak wersji) albo znak niedozwolony
}

const char* nazwa_rodzaju(RodzajWpisu r) {
    switch (r) {
        case RodzajWpisu::System: return "system";
        case RodzajWpisu::Instalator: return "instalator";
        case RodzajWpisu::Diagnostyczny: return "diagnostyczny";
        case RodzajWpisu::UruchomPonownie: return "uruchom_ponownie";
        case RodzajWpisu::Wylacz: return "wylacz";
        case RodzajWpisu::Zainstalowany: return "zainstalowany";
    }
    return "?";
}

const char* opis_bledu_konfiguracji(BladKonfiguracji b) {
    static_assert(CFG_MAKS_ROZMIAR_PLIKU == 16 * 1024 && CFG_FAZA5_MAKS_ROZMIAR == 4 * 1024, "liczby w opisie ZaDuza");
    switch (b) {
        case BladKonfiguracji::Brak: return "brak bledu";
        case BladKonfiguracji::Pusta: return "plik konfiguracji pusty";
        case BladKonfiguracji::ZaDuza: return "plik BRB.CFG przekracza limit formatu (16 KiB, starszy format 4 KiB)";
        case BladKonfiguracji::ZnakNiedozwolony: return "znak niedozwolony";
        case BladKonfiguracji::ZaDlugiWiersz: return "wiersz za dlugi";
        case BladKonfiguracji::BrakRownosci: return "wiersz bez znaku '='";
        case BladKonfiguracji::KluczNiepoprawny: return "niepoprawny klucz";
        case BladKonfiguracji::NieznanyKlucz: return "nieznany klucz";
        case BladKonfiguracji::PowtorzonyKlucz: return "powtorzony klucz";
        case BladKonfiguracji::PustaWartosc: return "pusta wartosc";
        case BladKonfiguracji::WersjaNiePierwsza: return "pierwszym wpisem musi byc wersja";
        case BladKonfiguracji::ZlaWersja: return "nieobslugiwana albo brakujaca wersja formatu";
        case BladKonfiguracji::TytulNiepoprawny: return "niepoprawny tytul";
        case BladKonfiguracji::SciezkaNiepoprawna: return "niepoprawna sciezka";
        case BladKonfiguracji::BrakJadra: return "brak wpisu 'jadro'";
        case BladKonfiguracji::ModulNiepoprawny: return "niepoprawny wpis 'modul'";
        case BladKonfiguracji::ZaDuzoModulow: return "za duzo modulow";
        case BladKonfiguracji::EtykietaNiepoprawna: return "niepoprawna etykieta modulu";
        case BladKonfiguracji::EtykietaPowtorzona: return "powtorzona etykieta modulu";
        case BladKonfiguracji::LiniaZaDluga: return "linia polecen za dluga";
        case BladKonfiguracji::ParametrNiedozwolony: return "parametr jadra spoza listy dozwolonych";
        case BladKonfiguracji::ZaDuzoParametrow: return "za duzo parametrow";
        case BladKonfiguracji::ParametrPowtorzony: return "powtorzony parametr linii polecen";
        case BladKonfiguracji::Utf8Niepoprawny: return "niepoprawny UTF-8";
        case BladKonfiguracji::SekcjaNiepoprawna: return "niepoprawna albo powtorzona sekcja";
        case BladKonfiguracji::BrakSekcjiGlobalnej: return "brak sekcji [globalne] na poczatku";
        case BladKonfiguracji::ZaDuzoWpisow: return "za duzo wpisow (> 16)";
        case BladKonfiguracji::BrakWpisow: return "brak wpisow";
        case BladKonfiguracji::RodzajNiepoprawny: return "niepoprawny rodzaj wpisu";
        case BladKonfiguracji::RodzajNieobslugiwany: return "rodzaj/klucz nieobslugiwany w tym wariancie BRB";
        case BladKonfiguracji::BrakWymaganegoPola: return "brak wymaganego pola wpisu (nazwa/rodzaj)";
        case BladKonfiguracji::PoleZakazane: return "pole niedozwolone dla rodzaju wpisu";
        case BladKonfiguracji::WartoscPozaZakresem: return "wartosc poza zakresem";
        case BladKonfiguracji::CudzyslowNiepoprawny: return "niepoprawny cudzyslow albo '#' w wartosci";
        case BladKonfiguracji::DomyslnyNiepoprawny: return "niepoprawny wpis domyslny";
        case BladKonfiguracji::NazwaNiepoprawna: return "niepoprawna nazwa wpisu";
        case BladKonfiguracji::NazwaPowtorzona: return "powtorzona nazwa wpisu";
        case BladKonfiguracji::ModulPolityka: return "polityka modulow: brak wymaganego zasobu albo niedozwolony modul opcjonalny";
        case BladKonfiguracji::GuidNiepoprawny: return "niepoprawny albo powtorzony GUID celu";
        case BladKonfiguracji::SkrotNiepoprawny: return "niepoprawny skrot SHA-256";
    }
    return "nieznany blad konfiguracji";
}

}  // namespace brb
