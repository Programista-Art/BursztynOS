/*
 * BRB - SHA-256 (FIPS 180-4) dla eksperymentalnej Fazy 8-R0: weryfikacja CALEGO pliku jadra zainstalowanego
 * systemu przed jakimkolwiek parsowaniem ELF. Czysty kod (bez alokacji, bez SSE: BRB kompiluje z
 * -mgeneral-regs-only), wspolny dla UEFI i testow hosta. Nie jest to mechanizm Secure Boot ani podpisu.
 */
#ifndef BRB_SHA256_H
#define BRB_SHA256_H

#include <stddef.h>
#include <stdint.h>

namespace brb {

constexpr uint32_t SHA256_ROZMIAR = 32;

struct Sha256 {
    uint32_t h[8];
    uint64_t dlugosc;      // bajty przetworzone (lacznie)
    uint8_t blok[64];
    uint32_t w_bloku;
};

void sha256_poczatek(Sha256* s);
void sha256_dodaj(Sha256* s, const uint8_t* dane, uint64_t n);
void sha256_koniec(Sha256* s, uint8_t wynik[SHA256_ROZMIAR]);
void sha256(const uint8_t* dane, uint64_t n, uint8_t wynik[SHA256_ROZMIAR]);
// Porownanie skrotow bez wczesnego wyjscia (stalo-czasowe co do zawartosci).
bool sha256_rowne(const uint8_t a[SHA256_ROZMIAR], const uint8_t b[SHA256_ROZMIAR]);

}  // namespace brb

#endif
