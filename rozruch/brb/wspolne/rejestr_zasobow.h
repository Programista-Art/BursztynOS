/*
 * BRB - Faza R2: rejestr wlasnosci zasobow ladowania (kazdy zapisywalny cel musi nalezec do przydzialu firmware).
 *
 * Rejestr przechowuje WYLACZNIE zakresy zwrocone przez AllocatePages (adres i liczba stron dokladnie tak, jak
 * firmware je przydzielilo - takze z dopelnieniem wyrownania), z rodzajem zasobu i stanem wlasnosci. Obraz BRB
 * (LoadedImage) i bufor zrodla sa rejestrowane jako zakresy CHRONIONE (nie do zwolnienia przez rejestr).
 * Kontrole: wyrownanie, zero stron, przepelnienie, nakladanie z kazdym zywym zakresem. Zwalnianie: odwrotna
 * kolejnosc, kazdy zakres najwyzej raz; blad FreePages = zakres porzucony i zaraportowany (ponowne zwolnienie
 * mogloby trafic w pamiec przydzielona komus innemu).
 */
#ifndef BRB_REJESTR_ZASOBOW_H
#define BRB_REJESTR_ZASOBOW_H

#include <stdint.h>

namespace brb {

enum class RodzajZasobu : uint8_t {
    Nieznany = 0,
    ObrazBrb,           // chroniony: obraz BRB zaladowany przez firmware
    BuforZrodla,        // chroniony w rejestrze R2: bufor pliku jadra (zwalnia go plik_jadra)
    PodkladJadra,       // obraz jadra + dopelnienie wyrownania (EfiLoaderData)
    TabliceStron,       // pula ramek tablic przejscia (EfiLoaderData)
    StosPrzejscia,      // stos przejscia (EfiLoaderData)
    KodPrzejscia,       // strona kodu przejscia (EfiLoaderCode; tresc w 4C)
    InformacjeRozruchu, // bufor informacji rozruchu w formacie MB2 (Faza 4B: MBI)
    TestowyStraznik,    // wylacznie warianty testowe: strona ze wzorcem straznika
    // ---- Faza 4B ----
    KontraktNatywny,    // strona kontraktu KontraktV1 (RSI natywnego wejscia)
    Deskryptory,        // rezerwa GDT + TSS przejscia (aktywacja dopiero w 4C)
    TablicaIdt,         // rezerwa IDT przejscia (aktywacja dopiero w 4C)
    StosyIst,           // stosy IST (#DF, NMI, #MC) przeplatane stronami straznika
    BuforMapyFirmware,  // wstepnie przydzielony bufor GetMemoryMap (finalizacja w 4C bez nowych alokacji)
    ObszarRoboczy,      // mapa znormalizowana i bufory robocze BRB (nieprzekazywane jadru)
    ModulRozruchu,      // modul rozruchu (np. tapety.pak), < 4 GiB (pola 32-bit tagu MB2)
    Framebuffer,        // ZEWNETRZNY (chroniony, nie wlasny): bufor ramki GOP - nigdy FreePages
    TabliceAcpi,        // ZEWNETRZNY (chroniony, nie wlasny): strona z RSDP firmware - nigdy FreePages
};

constexpr uint32_t REJESTR_MAKS = 64;   // Faza 6: 32 -> 64 (do 32 modulow + zasoby BRB; test 4B: 7 + 6 + MODULY_MAKS + 1)

/*
 * Dostep wirtualny zamierzony dla zasobu w tablicach przejscia - niezalezny od wlasnosci fizycznej (czesc 7):
 * zasob wlasny moze byc niemapowany (bufor mapy), a zasob zewnetrzny (framebuffer) - wlasnoscia firmware.
 */
enum class MapowanieZasobu : uint8_t {
    Niemapowany = 0,    // tylko BRB przed przekazaniem
    OknoJadra,          // podklad: VA okna -> PA (uprawnienia z segmentow)
    TozsamoscR,         // PA == VA, R+NX
    TozsamoscRW,        // PA == VA, RW+NX
    TozsamoscRX,        // PA == VA, R+X (wylacznie kod przejscia)
    PoVmm,              // mapowany dopiero przez VMM jadra (framebuffer, tablice ACPI)
};

struct WpisZasobu {
    uint64_t adres;
    uint64_t strony;
    RodzajZasobu rodzaj;
    bool chroniony;     // nie zwalniany przez rejestr
    bool wlasny;        // true dopoki BRB posiada przydzial
    bool porzucony;     // FreePages zwrocil blad
    MapowanieZasobu mapowanie;
};

enum class BladRejestru : uint8_t {
    Brak = 0,
    Pelny,
    ZakresNiepoprawny,  // niewyrownany, zero stron, przepelnienie, powyzej dolnej polowy
    Nakladanie,         // nachodzi na zywy zakres (wlasny albo chroniony)
};

struct RejestrZasobow {
    uint32_t liczba;
    WpisZasobu wpisy[REJESTR_MAKS];
    uint32_t zwolnione;
    uint32_t bledy_zwalniania;
};

void rejestr_inicjalizuj(RejestrZasobow* r);
// Sprawdzenie bez dodawania (przed AllocatePages nie znamy adresu; po - weryfikujemy, co firmware zwrocilo).
BladRejestru rejestr_sprawdz(const RejestrZasobow& r, uint64_t adres, uint64_t strony, int32_t* kolizja);
BladRejestru rejestr_dodaj(RejestrZasobow* r, uint64_t adres, uint64_t strony, RodzajZasobu rodzaj, bool chroniony,
                           int32_t* kolizja);
// Czy [adres, adres+dlugosc) lezy w calosci w JEDNYM wlasnym zakresie danego rodzaju.
bool rejestr_posiada(const RejestrZasobow& r, uint64_t adres, uint64_t dlugosc, RodzajZasobu rodzaj);

// Zwolnienie wszystkich wlasnych, niechronionych zakresow w odwrotnej kolejnosci. zwolnij(ctx, adres, strony)
// zwraca true przy sukcesie. Wynik: liczba bledow (zakresy porzucone).
uint32_t rejestr_zwolnij_wszystko(RejestrZasobow* r, bool (*zwolnij)(void* ctx, uint64_t adres, uint64_t strony), void* ctx);
uint32_t rejestr_wlasne(const RejestrZasobow& r);   // liczba wciaz posiadanych niechronionych zakresow

// Ustawia zamierzone mapowanie wpisu zaczynajacego sie dokladnie pod adres (false = brak wpisu).
bool rejestr_ustaw_mapowanie(RejestrZasobow* r, uint64_t adres, MapowanieZasobu m);
// Indeks wpisu zaczynajacego sie pod adres albo -1.
int32_t rejestr_znajdz(const RejestrZasobow& r, uint64_t adres);

const char* nazwa_zasobu(RodzajZasobu r);
const char* nazwa_mapowania(MapowanieZasobu m);

}  // namespace brb

#endif
