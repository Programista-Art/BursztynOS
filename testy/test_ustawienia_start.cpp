// Prawdziwy programy/ustawienia/ustawienia.cpp: _start() z oknem na stercie. Sprawdza wlasnosc okna (jedna alokacja,
// zwolnienie dokladnie raz, takze z otwartym dialogiem), odmowe alokacji oraz inicjalizacje i przelaczanie wszystkich stron.
// Kompilowany z -fno-access-control (odczyt pol prywatnych okna) i -fcheck-new (jak Ring 3).
#define BSF_NATIVE 1
#include "../bursztyn_ui/bursztyn_ui.h"
#include "bursztyn_ui_host_fixture.h"
#include <csetjmp>
#include <cstddef>
#include <new>
#include <string>
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x); abort(); } } while(0)
static std::string dziennik, zapisy;
static jmp_buf koniec;
static unsigned zakonczen;
[[noreturn]] static void host_zakoncz() { ++zakonczen; longjmp(koniec, 1); }
static void host_wypisz(const char* t) { dziennik += t; }
bool uruchom_program_uzytkownika(const char*) { return false; }
bool ustawienia_zapisz(const char*, const char* k, const char* v) { zapisy += std::string(k) + "=" + v + ";"; return true; }
bool ustawienia_wczytaj(const char*, const char*, char*, uint32_t) { return false; }
// System plikow i warstwy: brak danych (strony maja dzialac na wartosciach domyslnych).
bool czytaj_fragment_pliku(const char*, uint64_t, char*, uint32_t, uint32_t* n) { if (n) *n = 0; return false; }
bool czytaj_plik(const char*, char*, uint32_t) { return false; }
bool zapisz_plik(const char*, const char*, uint32_t) { return true; }
bool utworz(const char*) { return true; }
void wypisz(const char*) {}
int bws_utworz_warstwe(int, int, int, int, int) { return 0; }

// Sterta: rozmiar okna liczony osobno; odmowa = kontrakt Ring 3 (gui_malloc -> nullptr, -fcheck-new).
static size_t rozmiar_okna = SIZE_MAX;
static bool odmowa;
static void* okno_ptr;
static unsigned alokacji_okna, zwolnien_okna;
void* operator new(size_t n) {
    if (n == rozmiar_okna) { ++alokacji_okna; if (odmowa) return nullptr; return okno_ptr = malloc(n); }
    return malloc(n ? n : 1);
}
void operator delete(void* p) noexcept { if (p && p == okno_ptr) { ++zwolnien_okna; okno_ptr = nullptr; } free(p); }
void operator delete(void* p, size_t) noexcept { operator delete(p); }

#define _start ustawienia_start
#define bws_zakoncz_proces host_zakoncz
#define wypisz host_wypisz
#include "../programy/ustawienia/ustawienia.cpp"

static void cykl_okna(Settings& s) {
    CHECK(s.body && s.themes && s.themes_view && s.font_page && s.system_page && s.support_page && s.developers && s.testers);
    CHECK(SettingsUI::kontekst_informacji == &s && SettingsUI::informacja_awaryjna);
    CHECK(s.families->liczba_elementow() > 0 && s.size->liczba_elementow() == 6);
    BursztynUI::Kontrolka* strony[] = {s.system_page, s.power_page, s.themes_view, s.font_page, s.support_page, s.developers, s.testers};
    for (unsigned i = 0; i < 7; ++i) {
        s.show(i);
        CHECK(s.body->active_category == i);
        for (unsigned j = 0; j < 7; ++j) if (strony[j]) CHECK(strony[j]->czy_widoczna() == (i == j));
    }
    s.show(0);
}
int main() {
    rozmiar_okna = sizeof(Settings);
    std::printf("sizeof(Settings)=%zu\n", sizeof(Settings));
    CHECK(sizeof(Settings) > 6144);               // powod przeniesienia: sam obiekt przekracza limit ramki
    for (int tryb = 0; tryb < 2; ++tryb) {            // 0: zwykle, 1: z otwartym dialogiem nalezacym do okna
        auto* s = new Settings;
        CHECK(s && s == okno_ptr);
        s->init(); cykl_okna(*s);
        if (tryb == 1) {
            s->zarzadca_popupow().ustaw_geometrie_wlasciciela({0,0,1920,1080},{0,0,1920,1000});
            SettingsUI::informacja_awaryjna(true, "Zapisano ustawienia czcionki.", s);
            CHECK(s->zarzadca_popupow().czy_otwarty());
        }
        delete s;
        CHECK(!okno_ptr && !SettingsUI::kontekst_informacji && !SettingsUI::informacja_awaryjna);
    }
    CHECK(alokacji_okna == 2 && zwolnien_okna == 2);
    odmowa = true;                                // prawdziwe _start(): brak pamieci konczy proces bez dotykania okna
    if (!setjmp(koniec)) ustawienia_start();
    CHECK(zakonczen == 1 && alokacji_okna == 3 && zwolnien_okna == 2 && !okno_ptr);
    CHECK(dziennik.find("[USTAWIENIA] Brak pamieci") != std::string::npos);
    std::printf("Ustawienia _start: %u checks PASS (ASan/UBSan)\n", checks);
}
