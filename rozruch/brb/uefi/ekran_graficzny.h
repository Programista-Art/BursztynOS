/*
 * BRB - ekran graficzny: menu i blad rozruchu rysowane w BIEZACYM trybie GOP (interfejs = grafika | auto).
 *
 * BRB nie zmienia tu trybu i nie uzywa Blt: rysuje tylko po liniowym buforze ramki, ktory przeszedl te sama walidacje
 * co bufor dla jadra (grafika_tryb.h) oraz kontrole mapy pamieci. Kazda watpliwosc = powrot do konsoli tekstowej.
 * Przed kazdym rysowaniem sprawdzane jest, czy firmware nie zmienilo trybu, adresu ani geometrii.
 * Ekran niczego nie przydziela na stale i nie jest uzywany po rozpoczeciu ladowania jadra, poza ekranem bledu.
 */
#ifndef BRB_UEFI_EKRAN_GRAFICZNY_H
#define BRB_UEFI_EKRAN_GRAFICZNY_H

#include "menu_widok.h"
#include "../wspolne/grafika_tryb.h"
#include "../wspolne/konfiguracja.h"
#include "../wspolne/ladowanie.h"
#include "../wspolne/plotno.h"

namespace brb {

constexpr uint32_t EKRAN_MIN_SZER = 480, EKRAN_MIN_WYS = 360;       // interfejs = grafika
constexpr uint32_t EKRAN_AUTO_SZER = 800, EKRAN_AUTO_WYS = 600;     // interfejs = auto
constexpr uint32_t EKRAN_MAKS_UCHWYTOW = 64;
constexpr uint32_t EKRAN_MAKS_LINII = 8;                            // linie ekranu bledu

enum class BladEkranu : uint8_t {
    Brak = 0,
    Zasoby,              // wkompilowane maski uszkodzone
    BrakUslug,           // firmware bez LocateHandleBuffer/HandleProtocol/FreePool
    BrakGop,
    WieleEkranow,        // nie wiadomo, na ktory patrzy uzytkownik
    ZlyTryb,             // niepoprawna struktura Mode/Info
    Bufor,               // szczegol: BladGrafiki
    NiewyrownanyAdres,
    ZaMalyEkran,
    MapaPamieci,         // brak wiarygodnej mapy
    KolizjaPamieci,      // bufor ramki nachodzi na pamiec operacyjna albo obraz BRB
    BrakDostepu,
    TrybZmieniony,       // w trakcie pracy
    BrakMiejsca,         // menu nie miesci sie na ekranie
};
const char* opis_bledu_ekranu(BladEkranu b);   // ASCII, do logu

struct PlanGrafiki {
    bool ok;
    uint32_t skala;                       // powiekszenie czcionek
    bool mala_pozycja;                    // pozycje mala czcionka
    int32_t y_logo; uint32_t wys_logo;    // 0 = bez logo
    int32_t y_tytul;                      // linia bazowa
    int32_t x_panel, y_panel;             // tlo zaznaczenia, wspolne dla wszystkich pozycji
    int32_t x_tresc;                      // kolumna numerow; nazwy zaczynaja sie KOLUMNA_NUMERU dalej
    uint32_t szer_nazwy;                  // miejsce na nazwe
    uint32_t szer_panel, wys_pozycji, krok_pozycji, widoczne;
    int32_t y_start, y_pomoc, y_stopka;   // linie bazowe
};
// Czyste obliczenie ukladu; srednia, mala = szerokosc najszerszej nazwy kazda z czcionek pozycji przy skali 1.
PlanGrafiki zaplanuj_grafike(uint32_t szer, uint32_t wys, uint32_t liczba, uint32_t srednia, uint32_t mala);

struct ZadanieEkranu {
    EFI_BOOT_SERVICES* bs;
    const EFI_LOADED_IMAGE_PROTOCOL* obraz;
    const DostepFizyczny* pamiec;
    unsigned bity_fizyczne;
    uint32_t min_szer, min_wys;
};

class EkranGraficzny {
public:
    BladEkranu otworz(const ZadanieEkranu& z, LogSzeregowy& log);
    bool aktywny() const { return gop_ != nullptr; }
    BladGrafiki blad_bufora() const { return blad_bufora_; }
    const OpisFramebuffera& bufor() const { return fb_; }
    const PlanGrafiki& plan() const { return plan_; }

    // Kazda operacja: false = nic nie narysowano, wywolujacy przechodzi na tekst.
    bool menu(const StanMenu& s);
    bool przenies(const StanMenu& s, uint32_t poprzednia);
    bool start(const StanMenu& s);                                  // tylko wiersz odliczania (po zatrzymaniu pusty)
    bool uruchamianie(RodzajWpisu rodzaj, const char* nazwa);
    bool blad(const char* const* linie, uint32_t liczba);           // [0] = linia z kodem BRB-E...
    // Czerni ekran (jesli wciaz wolno po nim pisac) i konczy tryb graficzny.
    void zamknij();

private:
    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop_ = nullptr;
    OpisFramebuffera fb_{};
    Plotno p_{};
    PlanGrafiki plan_{};
    uint32_t pierwsza_ = 0;               // pierwsza widoczna pozycja
    BladGrafiki blad_bufora_ = BladGrafiki::Brak;

    bool sprawny() const;
    void tekst(const Czcionka& c, uint32_t skala, int32_t y, const Wiersz& w, uint32_t kolor);
    void naglowek(const PlanGrafiki& u, const char* tytul, uint32_t kolor);   // tlo, logo, tytul, stopka
    void pomoc();
    void pozycja(const StanMenu& s, uint32_t i);
    void pozycje(const StanMenu& s);
    void odliczanie(const StanMenu& s);
    void okno(const StanMenu& s);
};

}  // namespace brb

#endif
