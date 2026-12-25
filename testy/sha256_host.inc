// SHA-256 dla testow hosta (FIPS 180-4): kontener BZP3 sprawdza skrot tabeli, a biblioteka jadra nie jest tu linkowana.
static void sha256_host(const uint8_t* d, uint64_t n, uint8_t w[32]) {
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    std::vector<uint8_t> m(d, d + n); m.push_back(0x80); while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; --i) m.push_back(uint8_t((n * 8) >> (8 * i)));
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    auto r = [](uint32_t x, int k) { return (x >> k) | (x << (32 - k)); };
    for (size_t b = 0; b < m.size(); b += 64) {
        uint32_t s[64], v[8];
        for (int i = 0; i < 16; ++i) s[i] = uint32_t(m[b + 4 * i]) << 24 | uint32_t(m[b + 4 * i + 1]) << 16 | uint32_t(m[b + 4 * i + 2]) << 8 | m[b + 4 * i + 3];
        for (int i = 16; i < 64; ++i) s[i] = s[i - 16] + (r(s[i - 15], 7) ^ r(s[i - 15], 18) ^ (s[i - 15] >> 3)) + s[i - 7] + (r(s[i - 2], 17) ^ r(s[i - 2], 19) ^ (s[i - 2] >> 10));
        std::memcpy(v, h, 32);
        for (int i = 0; i < 64; ++i) {
            const uint32_t a = v[7] + (r(v[4], 6) ^ r(v[4], 11) ^ r(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + s[i];
            const uint32_t c = (r(v[0], 2) ^ r(v[0], 13) ^ r(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            for (int j = 7; j > 0; --j) v[j] = v[j - 1];
            v[4] += a; v[0] = a + c;
        }
        for (int i = 0; i < 8; ++i) h[i] += v[i];
    }
    for (int i = 0; i < 32; ++i) w[i] = uint8_t(h[i / 4] >> (24 - 8 * (i % 4)));
}
