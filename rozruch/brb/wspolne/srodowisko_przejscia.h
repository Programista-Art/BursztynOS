/*
 * BRB - Faza 4C.2: srodowisko procesora na czas przejscia (GDT, TSS, IDT, IST) i ocena stanu procesora.
 *
 * Zrodla: Intel SDM t. 3A: 3.4.5 (deskryptory segmentow), 7.2.3 (deskryptor TSS w trybie 64-bit, 16 B),
 * 7.7 (TSS 64-bit: RSP0..2, IST1..7, I/O map base), 6.14.1 (bramka przerwania 64-bit, 16 B, pole IST),
 * 6.14.5 (Interrupt Stack Table), 6.15 (wyjatki 0..31; kod bledu: 8, 10..14, 17, 21, 29, 30),
 * 2.5 (CR0/CR4), 4.10.4 (uniewaznianie TLB: mov CR3 nie usuwa wpisow globalnych; zmiana CR4.PGE albo
 * CR4.PCIDE 1->0 uniewaznia wszystkie), 4.10.1 (PCID: mov do CR4 zerujacy PCIDE wymaga CR3[11:0]=0 - inaczej #GP),
 * 2.2.1 / AMD APM t. 2 3.1.7 (EFER.NXE), 4.1.1 (LA57 - zmiana tylko przy wylaczonym stronicowaniu => odmowa).
 *
 * Uklad strony deskryptorow (jedna strona 4 KiB, tozsamosc RW w tablicach przejscia - ltr ustawia bit busy):
 *   0x00 null | 0x08 kod 64-bit DPL0 (accessed) | 0x10 dane DPL0 (accessed) | 0x18..0x27 TSS 64-bit (dostepny),
 *   0x80 TSS (104 B): IST1 = #DF, IST2 = NMI, IST3 = pozostale wektory (w tym #PF - przepelnienie stosu w strone
 *   straznika nie moze uzyc tego samego stosu). Selektory zgodne z GDT wejscia jadra (0x08 kod, 0x10 dane), wiec
 *   bramki IDT BRB pozostaja poprawne po `lgdt` jadra az do jego InicjalizujIDT; TR (cache) wskazuje TSS BRB az do
 *   `ltr` jadra.
 * IDT: 256 bramek przerwania (typ 0xE, DPL 0, selektor 0x08) = dokladnie jedna strona; wektory 0..31 -> osobne
 * procedury, 32..255 -> wspolna procedura "nieoczekiwane przerwanie". Adresy procedur = tozsamosc strony
 * kod-przejscia (wazne pod CR3 firmware i pod CR3 tablic przejscia).
 */
#ifndef BRB_SRODOWISKO_PRZEJSCIA_H
#define BRB_SRODOWISKO_PRZEJSCIA_H

#include <stdint.h>

#include "weryfikacja_tablic.h"

namespace brb {

constexpr uint16_t SEL_KOD = 0x08;
constexpr uint16_t SEL_DANE = 0x10;
constexpr uint16_t SEL_TSS = 0x18;
constexpr uint16_t GDT_LIMIT = 0x27;
constexpr uint32_t TSS_PRZESUNIECIE = 0x80;
constexpr uint32_t TSS_ROZMIAR = 104;
constexpr uint16_t IDT_LIMIT = 256 * 16 - 1;
constexpr uint32_t IST_DF = 1, IST_NMI = 2, IST_INNE = 3;

struct OczekiwaniaSrodowiska {
    uint64_t deskryptory_pa;     // strona GDT + TSS
    uint64_t idt_pa;
    uint64_t kod_pa;             // strona kod-przejscia (procedury obslugi)
    uint64_t kod_dlugosc;
    uint64_t ist_szczyty[3];     // szczyty stosow IST1..3 (wyrownane do 16)
    uint64_t adresy_wyjatkow[32];
    uint64_t adres_innych;
};

enum class BladSrodowiska : uint8_t {
    Brak = 0,
    BrakDanych,
    GdtNull,
    GdtKod,
    GdtDane,
    GdtTss,
    Tss,
    IstNiewyrownany,
    BramkaNieobecna,
    BramkaTyp,
    BramkaSelektor,
    BramkaAdres,
    BramkaIst,
};

// Budowa (zapis do stron wstepnie przydzielonych; nie przydziela niczego).
bool buduj_deskryptory(uint8_t* strona, const OczekiwaniaSrodowiska& o);
bool buduj_idt(uint8_t* strona, const OczekiwaniaSrodowiska& o);
// Niezalezny dekoder: odczytuje bajty i porownuje z oczekiwaniami (nie korzysta z funkcji budujacych).
BladSrodowiska weryfikuj_srodowisko(const uint8_t* deskryptory, const uint8_t* idt, const OczekiwaniaSrodowiska& o,
                                    uint32_t* wektor_bledu);
const char* opis_bledu_srodowiska(BladSrodowiska b);
uint32_t ist_dla_wektora(uint32_t wektor);
bool wektor_ma_kod_bledu(uint32_t wektor);

// ---- Stan procesora przed przejsciem ----
struct StanProcesora {
    uint64_t cr0, cr3, cr4, efer;
    uint16_t cs;
    uint32_t cpuid_1_edx;
    uint32_t cpuid_max_rozszerzony;
    uint32_t cpuid_80000001_edx;
    uint32_t cpuid_80000008_eax;
    uint32_t cpuid_7_ecx;        // bit 16 = LA57 dostepne (informacyjnie)
};

enum class BladProcesora : uint8_t {
    Brak = 0,
    NieIa32e,          // CR0.PE/PG, CR4.PAE, EFER.LME/LMA
    CplNieZero,
    BrakLongMode,
    BrakPae,
    La57Aktywne,       // 5 poziomow aktywne: przejscie na 4 poziomy wymagaloby wylaczenia stronicowania - odmowa
    CetAktywne,        // CR4.CET: shadow stack firmware - nieobslugiwane w przejsciu (odmowa)
    NxNiezgodne,       // tablice z bitem NX, a procesor bez NX
    SzerokoscFizyczna,
};

struct PlanRejestrow {
    bool ustaw_nxe;        // EFER.NXE := 1 przed zaladowaniem CR3 z bitem 63 w tablicach
    bool wyczysc_pcide;    // CR4.PCIDE 1 -> 0 PO zaladowaniu CR3 z bitami 11..0 = 0 (uniewaznia caly TLB)
    bool przelacz_pge;     // CR4.PGE 1 -> 0 -> 1 po zaladowaniu CR3 (usuwa globalne wpisy TLB firmware)
    bool ustaw_wp;         // CR0.WP := 1 po zaladowaniu CR3 (kontrakt R1B wymaga WP=1)
    unsigned bity_fizyczne;
};

BladProcesora ocen_stan_przed_przejsciem(const StanProcesora& s, bool tablice_z_nx, PlanRejestrow* plan);
const char* opis_bledu_procesora(BladProcesora b);
// Stan oczekiwany PO przejsciu (dla kontroli zgodnosci z kontraktem R1B w testach).
StanProcesora stan_po_przejsciu(const StanProcesora& przed, const PlanRejestrow& plan, uint64_t cr3_nowy);

// ---- Tlumaczenie VA przez dowolne tablice 4-poziomowe (takze firmware: strony 1 GiB / 2 MiB) ----
struct WynikTlumaczenia {
    bool obecna;
    bool zapis;
    bool wykonanie;
    bool uzytkownik;
    uint64_t pa;
    uint64_t rozmiar_strony;
};
// Kazda ramka tablicy czytana przez DostepTablic; niedostepna ramka => nieobecna. nxe = EFER.NXE.
WynikTlumaczenia tlumacz_va(const DostepTablic& d, uint64_t cr3, uint64_t va, bool nxe, unsigned bity_fizyczne);

}  // namespace brb

#endif
