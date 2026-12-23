#include "sha256.h"

namespace brb {

namespace {

constexpr uint32_t K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

inline uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

void kompresuj(uint32_t h[8], const uint8_t* b) {
    uint32_t w[64];
    for (uint32_t i = 0; i < 16; ++i)
        w[i] = (uint32_t(b[4 * i]) << 24) | (uint32_t(b[4 * i + 1]) << 16) | (uint32_t(b[4 * i + 2]) << 8) |
               uint32_t(b[4 * i + 3]);
    for (uint32_t i = 16; i < 64; ++i) {
        const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (uint32_t i = 0; i < 64; ++i) {
        const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const uint32_t ch = (e & f) ^ (~e & g);
        const uint32_t t1 = hh + S1 + ch + K[i] + w[i];
        const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const uint32_t maj = (a & bb) ^ (a & c) ^ (bb & c);
        const uint32_t t2 = S0 + maj;
        hh = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = bb;
        bb = a;
        a = t1 + t2;
    }
    h[0] += a; h[1] += bb; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

}  // namespace

void sha256_poczatek(Sha256* s) {
    static constexpr uint32_t H0[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                                       0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    for (uint32_t i = 0; i < 8; ++i) s->h[i] = H0[i];
    s->dlugosc = 0;
    s->w_bloku = 0;
    for (uint32_t i = 0; i < 64; ++i) s->blok[i] = 0;
}

void sha256_dodaj(Sha256* s, const uint8_t* dane, uint64_t n) {
    s->dlugosc += n;
    while (n) {
        if (s->w_bloku == 0 && n >= 64) {
            kompresuj(s->h, dane);
            dane += 64;
            n -= 64;
            continue;
        }
        const uint32_t wolne = 64 - s->w_bloku;
        const uint32_t k = n < wolne ? uint32_t(n) : wolne;
        for (uint32_t i = 0; i < k; ++i) s->blok[s->w_bloku + i] = dane[i];
        s->w_bloku += k;
        dane += k;
        n -= k;
        if (s->w_bloku == 64) {
            kompresuj(s->h, s->blok);
            s->w_bloku = 0;
        }
    }
}

void sha256_koniec(Sha256* s, uint8_t wynik[SHA256_ROZMIAR]) {
    const uint64_t bity = s->dlugosc * 8;
    s->blok[s->w_bloku++] = 0x80;
    if (s->w_bloku > 56) {
        while (s->w_bloku < 64) s->blok[s->w_bloku++] = 0;
        kompresuj(s->h, s->blok);
        s->w_bloku = 0;
    }
    while (s->w_bloku < 56) s->blok[s->w_bloku++] = 0;
    for (uint32_t i = 0; i < 8; ++i) s->blok[56 + i] = uint8_t(bity >> (56 - 8 * i));
    kompresuj(s->h, s->blok);
    for (uint32_t i = 0; i < 8; ++i) {
        wynik[4 * i] = uint8_t(s->h[i] >> 24);
        wynik[4 * i + 1] = uint8_t(s->h[i] >> 16);
        wynik[4 * i + 2] = uint8_t(s->h[i] >> 8);
        wynik[4 * i + 3] = uint8_t(s->h[i]);
    }
}

void sha256(const uint8_t* dane, uint64_t n, uint8_t wynik[SHA256_ROZMIAR]) {
    Sha256 s;
    sha256_poczatek(&s);
    sha256_dodaj(&s, dane, n);
    sha256_koniec(&s, wynik);
}

bool sha256_rowne(const uint8_t a[SHA256_ROZMIAR], const uint8_t b[SHA256_ROZMIAR]) {
    uint8_t r = 0;
    for (uint32_t i = 0; i < SHA256_ROZMIAR; ++i) r = uint8_t(r | (a[i] ^ b[i]));
    return r == 0;
}

}  // namespace brb
