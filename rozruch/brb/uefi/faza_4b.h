/*
 * BRB - Faza 4B: przygotowanie i niezalezna weryfikacja pakietu przekazania (diagnostycznie, bez EBS).
 *
 * Uruchamiana jako kontynuacja transakcji R2 (ladowanie_natywne.h: KontynuacjaR2) na zywych zasobach R2:
 *   1. zasoby 4B przez AllocateMaxAddress < 4 GiB w rejestrze R2: strona kontraktu, GDT/TSS, IDT, stosy IST
 *      (z niemapowanymi stronami straznika), bufor mapy firmware i obszar roboczy (pojemnosc z planuj_pojemnosc),
 *   2. moduly rozruchu z woluminu BRB (moduly_rozruchu.h), < 4 GiB,
 *   3. GOP: wybor trybu (grafika_tryb.h), SetMode tylko gdy potrzebny - tryb pierwotny przywracany przed powrotem,
 *   4. migawka mapy do bufora wstepnie przydzielonego + normalizacja + kontrola wlasnosci (zasoby na ladowarce,
 *      zaden na NVS),
 *   5. RSDP z tablicy konfiguracji (odczyt tylko w opisanej pamieci, bez MMIO),
 *   6. MBI (informacje_mb2.h) w buforze InformacjeRozruchu R2,
 *   7. tablice przejscia przebudowane w puli R2 z pelna lista tozsamosci; niezalezna weryfikacja,
 *   8. kontrakt KontraktV1 w stronie kontraktu; weryfikacja KODEM JADRA (przyjmij_kontrakt_natywny z tlumaczeniem
 *      przez zbudowane tablice, klasyfikacja wobec mapy, tozsamosc po VMM),
 *   9. niezalezna weryfikacja MBI wzgledem surowej mapy firmware, GOP, RSDP i rejestru,
 *  10. proba finalizacji mapy bez alokacji (stan MIGAWKA - nigdy "koncowa" w 4B), ponowna weryfikacja,
 *  11. przywrocenie trybu GOP; zwolnienie wszystkiego wykonuje R2.
 * Nie ma: ExitBootServices, skoku, aktywacji tablic, GDT/IDT/TSS, zmian CR0/CR3/CR4/EFER.
 */
#ifndef BRB_UEFI_FAZA_4B_H
#define BRB_UEFI_FAZA_4B_H

#include "ladowanie_natywne.h"
#include "blok_iso.h"
#include "plik_jadra.h"
#include "../wspolne/acpi_rsdp.h"
#include "../wspolne/finalizacja_mapy.h"
#include "../wspolne/grafika_tryb.h"
#include "../wspolne/informacje_mb2.h"
#include "../wspolne/kontrakt_natywny.h"
#include "../wspolne/mapa_normalizowana.h"
#include "../wspolne/moduly_rozruchu.h"
#include "../wspolne/weryfikacja_informacji.h"
#include "../wspolne/srodowisko_przejscia.h"
#include "../wspolne/wyjscie_uslug.h"
#include "przejscie_4c.h"

namespace brb {

constexpr UINTN F4B_STRONY_IST = 6;        // [straznik, stos IST1 #DF, straznik, stos IST2 NMI, straznik, stos IST3 reszta]
constexpr uint32_t F4B_MAKS_TRYBOW = 128;  // limit enumeracji trybow GOP
// Zasoby kontraktu: 7 bazowych (pula, stos, kod, kontrakt, GDT, IDT, IST) + moduly + framebuffer.
constexpr uint32_t F4B_MAKS_ZASOBOW = 8 + MODULY_MAKS;

enum class EtapF4b : uint8_t {
    Start = 0, Zasoby, Moduly, Grafika, Mapa, Acpi, Informacje, Tablice, Kontrakt, Weryfikacja, Finalizacja, Gotowe,
};

enum class BladF4b : uint8_t {   // BRB-E8nn (nn = wartosc)
    Brak = 0,
    BrakDanych = 1,
    Przydzial = 2,            // AllocatePages zasobu 4B
    Rejestr = 3,
    Modul = 4,                // szczegol: blad_modulu / blad_pliku
    Grafika = 5,              // szczegol: blad_grafiki
    Mapa = 6,                 // pobranie migawki do bufora
    Normalizacja = 7,
    Wlasnosc = 8,             // zasob poza ladowarka albo na NVS
    Acpi = 9,
    Informacje = 10,          // serializacja MBI
    Pojemnosc = 11,           // MBI / mapa nie zmiesci sie w przewidzianej pojemnosci
    Kolizja = 12,             // zasob tozsamosciowy pod VA okna jadra
    Tablice = 13,             // PlanPrzejscia (szczegol: blad_planu)
    WeryfikacjaTablic = 14,
    Straznik = 15,            // strona straznika IST zmapowana
    Kontrakt = 16,            // budowa / walidacja kontraktu
    WeryfikacjaKontraktu = 17,  // kod jadra odrzucil kontrakt
    WeryfikacjaInformacji = 18,
    SpojnoscPakietu = 19,     // kontrakt vs MBI vs rejestr
    Finalizacja = 20,
    PrzywrocenieTrybu = 21,
    TestowyBladPozny = 22,    // wylacznie wariant testowy 13
    // Faza 4C (przekazanie sterowania). Bledy 23..27 wystepuja PRZED pierwsza proba EBS - wycofanie i powrot.
    Procesor = 23,            // stan procesora nieobslugiwany (LA57, CET, NX, tryb) - szczegol: blad_procesora
    Srodowisko = 24,          // GDT/TSS/IDT/blok przejscia - szczegol: blad_srodowiska
    DostepnoscPrzejscia = 25, // zasob przejscia niedostepny pod CR3 firmware albo pod CR3 tablic przejscia
    WejscieJadra = 26,        // VA wejscie_jadra64 nie tlumaczy sie na podklad / nie jest wykonywalny
    ExitBootServices = 27,    // maszyna stanow EBS zakonczona bledem PRZED pierwsza proba EBS
};

// Operacje procesora Fazy 4C (UEFI: przejscie_4c.cpp przez efi_main.cpp; testy hosta: rejestrator).
struct OperacjePrzejscia {
    StanProcesora (*stan)(void* k);
    bool (*kopiuj_blok)(void* k, uint8_t* cel, uint64_t pa, uint64_t pojemnosc, OczekiwaniaSrodowiska* o, uint64_t* wejscie_pa);
    void (*wykonaj)(void* k, uint64_t wejscie_pa, const ParametryPrzejscia* p);   // UEFI: nie wraca
    void (*zatrzymaj)(void* k);                                                   // UEFI: nie wraca
    void* kontekst;
};

struct RaportF4c {
    bool wlaczone;
    WynikWyjscia ebs;
    BladProcesora blad_procesora;
    BladSrodowiska blad_srodowiska;
    uint32_t wektor_bledu;
    StanProcesora stan_przed;
    PlanRejestrow plan;
    uint64_t wejscie_va, wejscie_pa, blok_pa, rozmiar_bloku;
    uint64_t niedostepny_adres;    // DostepnoscPrzejscia: pierwszy adres niespelniajacy wymagan
    bool mapa_ostateczna;          // KoncowaPoEbs z kluczem udanego EBS
    bool weryfikacja_po_ebs;
    bool przekazano;               // host: wykonaj() wywolane (UEFI: nigdy nie wraca)
    bool zatrzymano_terminalnie;
    ParametryPrzejscia parametry;
};

struct RaportF4b {
    EtapF4b etap;
    BladF4b blad;
    EFI_STATUS status;
    BladModulu blad_modulu;
    BladPliku blad_pliku;
    BladGrafiki blad_grafiki;
    BladAcpi blad_acpi;
    BladNormalizacji blad_normalizacji;
    BladMapy blad_mapy;
    BladInformacji blad_informacji;
    uint32_t blad_planu;
    BladTablic blad_tablic;
    BladKontraktu blad_kontraktu;
    KontraktPamieci::Blad blad_kontraktu_jadra;
    BladWeryfikacjiInformacji blad_weryfikacji_informacji;
    BladFinalizacji blad_finalizacji;
    uint64_t adres_bledu;
    // Zasoby.
    uint64_t kontrakt_pa, deskryptory_pa, idt_pa, ist_pa, bufor_mapy_pa, obszar_pa;
    uint64_t bufor_mapy_bajty;
    uint32_t pojemnosc_zakresow;
    ZaladowanyModul moduly[MODULY_MAKS];
    uint32_t liczba_modulow;
    uint32_t moduly_pominiete;
    // GOP.
    OpisFramebuffera framebuffer;
    uint32_t tryb_pierwotny;
    bool tryb_zmieniony;
    bool tryb_przywrocony;
    uint32_t trybow;
    // ACPI / EFI.
    WynikAcpi acpi;
    uint64_t tablica_systemowa;   // 0 = tag 12 nieopublikowany
    // Mapa / MBI.
    uint32_t deskryptory;
    uint32_t zakresy_znormalizowane;
    uint32_t zakresy_ram_mb2;
    uint32_t luki;
    uint64_t klucz_migawki;
    UkladInformacji informacje;
    uint64_t informacje_pa;
    // Tablice / kontrakt.
    uint64_t cr3;
    uint32_t ramki_tablic;
    RaportTablic tablice;
    uint32_t zakresy_kontraktu;
    RaportWeryfikacjiInformacji weryfikacja;
    // Finalizacja.
    StanMapy stan_mapy;
    bool gotowy_do_przekazania;   // 4B: zawsze false; 4C: true dopiero po udanym EBS (mapa ostateczna)
    uint32_t proby_finalizacji;
    RaportF4c f4c;
};

struct KontekstF4b {
    EFI_SYSTEM_TABLE* st;
    EFI_HANDLE urzadzenie;        // wolumin BRB (LoadedImage->DeviceHandle)
    const OpisModulu* moduly;     // domyslnie MODULY_DOMYSLNE
    uint32_t liczba_modulow;
    RaportF4b* raport;
    EFI_HANDLE obraz = nullptr;                  // ImageHandle (ExitBootServices)
    const OperacjePrzejscia* przejscie = nullptr; // nullptr = diagnostyczne 4B (powrot do firmware)
    const char* linia_polecen = nullptr;          // Faza 5: z BRB.CFG; nullptr = LINIA_POLECEN_DOMYSLNA
    NosnikIso* iso = nullptr;                     // Faza 6: sciezki '/' -> ISO 9660 nosnika nadrzednego; nullptr = tylko SFS
    PreferencjeGrafiki grafika = PREFERENCJE_GRAFIKI;   // Faza 6: klucz 'grafika' z BRB.CFG
};

// hidden: adres funkcji pobierany w program.cpp - bez GOT (dozwolone tylko relokacje RIP-wzgledne, BRB-OBJ).
__attribute__((visibility("hidden"))) EFI_STATUS faza_4b_kontynuacja(void* kontekst, const StanR2& stan);
const char* opis_bledu_f4b(BladF4b b);
// Kontrola strony straznika: czy VA jest zmapowany w tablicach przejscia. Ramka tablicy spoza puli
// [pula_pa, pula_pa + pula_bajty) NIE jest czytana - wynik "zmapowany" (fail-closed). Niezalezna od weryfikatora R2.
bool straznik_zmapowany(const DostepFizyczny& d, uint64_t cr3, uint64_t pula_pa, uint64_t pula_bajty, uint64_t va);

}  // namespace brb

#endif
