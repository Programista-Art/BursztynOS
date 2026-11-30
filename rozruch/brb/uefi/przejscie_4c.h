/*
 * BRB - Faza 4C.2: przejscie procesora do srodowiska jadra (po ExitBootServices) i skok do wejscie_jadra64.
 *
 * Kod przejscia i procedury obslugi wyjatkow tworza JEDEN blok niezalezny od polozenia (wylacznie adresowanie
 * wzgledem RIP), kopiowany do strony kod-przejscia (EfiLoaderCode, w kontrakcie jako ODZYSKIWALNY_ROZRUCHU,
 * tozsamosc RX w tablicach przejscia). Obraz BRB po EBS jest zwykla pamiecia typu 1 dla jadra - nic, co dziala po
 * przekazaniu sterowania (procedury wyjatkow az do InicjalizujIDT jadra), nie moze w nim lezec.
 *
 * Kolejnosc w bloku (przerwania wylaczone, CR3 firmware - tozsamosc calej pamieci):
 *   1. cli, cld; lgdt (strona deskryptorow BRB), lretq -> CS = 0x08; DS/ES/SS = 0x10; FS/GS = 0,
 *   2. ltr 0x18 (procesor ustawia bit busy w GDT - strona deskryptorow zapisywalna pod obydwoma CR3),
 *   3. lidt (procedury w stronie kod-przejscia; IST1 #DF, IST2 NMI, IST3 pozostale) - od tej chwili kazdy
 *      wyjatek trafia do procedury BRB dostepnej pod OBYDWOMA CR3,
 *   4. odczyt wszystkich parametrow do rejestrow (struktura parametrow lezy na stosie firmware - po zmianie RSP
 *      i CR3 nie jest juz czytana), RSP := szczyt stosu przejscia (tozsamosc RW pod obydwoma CR3),
 *   5. EFER.NXE := 1 (gdy NX) PRZED zaladowaniem CR3 z bitem 63 w tablicach,
 *   6. mov CR3 (tablice przejscia, bity 11..0 = 0),
 *   7. CR4.PCIDE 1 -> 0 (dozwolone, bo CR3[11:0] = 0; uniewaznia caly TLB), CR4.PGE 1 -> 0 -> 1 (usuwa globalne
 *      wpisy TLB firmware), CR0.WP := 1,
 *   8. RDI = magic, RSI = PA kontraktu, RBP = 0, skok `jmp` (nie `call`) do VA wejscie_jadra64; RSP ≡ 0 (mod 16).
 * Kazda instrukcja po kroku 6 pochodzi ze strony kod-przejscia, a kazdy dostep do stosu - ze stosu przejscia;
 * obie sa zmapowane tozsamosciowo w tablicach przejscia (weryfikator R2) i w tablicach firmware (kontrola przed EBS).
 */
#ifndef BRB_PRZEJSCIE_4C_H
#define BRB_PRZEJSCIE_4C_H

#include <stdint.h>

#include "../wspolne/srodowisko_przejscia.h"

namespace brb {

// Uklad zgodny z odczytami w bloku asemblera (przesuniecia staly - static_assert w .cpp).
struct ParametryPrzejscia {
    uint8_t gdtr[16];     // 0: limit (2 B) + baza (8 B)
    uint8_t idtr[16];     // 16
    uint64_t cr3;         // 32
    uint64_t rsp;         // 40
    uint64_t wejscie;     // 48 VA wejscie_jadra64
    uint64_t kontrakt;    // 56 PA kontraktu (RSI)
    uint64_t magic;       // 64 (RDI)
    uint64_t flagi;       // 72: bit0 NXE, bit1 PCIDE->0, bit2 przelacz PGE, bit3 WP
    uint64_t test;        // 80: akcja diagnostyczna (wylacznie warianty BRB_TEST_4C; w normalnym bloku ignorowane)
    uint64_t test_adres;  // 88
};

constexpr uint64_t PRZEJSCIE_NXE = 1, PRZEJSCIE_PCIDE = 2, PRZEJSCIE_PGE = 4, PRZEJSCIE_WP = 8;

uint64_t rozmiar_bloku_przejscia();
// Kopiuje blok do strony kod-przejscia i wypelnia adresy procedur (tozsamosc = pa_kodu + przesuniecie).
bool kopiuj_blok_przejscia(uint8_t* cel, uint64_t pa_kodu, uint64_t pojemnosc, OczekiwaniaSrodowiska* o,
                           uint64_t* wejscie_pa);
StanProcesora odczytaj_stan_procesora();
// Skok do kopii bloku (wejscie_pa). Nie wraca.
[[noreturn]] void wykonaj_przejscie(uint64_t wejscie_pa, const ParametryPrzejscia* p);
// Terminalne zatrzymanie po EBS (bez uslug firmware): cli; hlt w petli.
[[noreturn]] void zatrzymaj_terminalnie();

}  // namespace brb

#endif
