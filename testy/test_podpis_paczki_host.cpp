// Execute the production signature verifier against real RSA/SHA-256.
#include "mbedtls/sha256.h"
static unsigned identity_hash_calls=0;
static bool identity_hash_fail=false;
static int observed_sha(const unsigned char* input,size_t n,unsigned char out[32],int sha224){
    ++identity_hash_calls;
    return identity_hash_fail?-1:mbedtls_sha256_ret(input,n,out,sha224);
}
#define mbedtls_sha256_ret observed_sha
#include "../jadro/fs/podpis_paczki.cpp"
#undef mbedtls_sha256_ret
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

static std::vector<char> signature;
static bool missing;
bool czytaj_fragment_pliku(const char*, uint64_t offset, char* out,
                          uint32_t size, uint32_t* got) {
    assert(offset == 0);
    if (missing) return false;
    *got = signature.size() < size ? signature.size() : size;
    std::memcpy(out, signature.data(), *got);
    return true;
}
int main(int argc, char** argv) {
    assert(argc == 3);
    std::ifstream payload_file(argv[1], std::ios::binary);
    std::vector<uint8_t> payload(std::istreambuf_iterator<char>(payload_file), {});
    std::ifstream signature_file(argv[2], std::ios::binary);
    signature.assign(std::istreambuf_iterator<char>(signature_file), {});
    assert(!payload.empty() && signature.size() == 256);
    {   // podpis_sha256: FIPS 180-4 vector "abc" and rejection of empty/oversized input
        const uint8_t abc[] = {'a','b','c'};
        const uint8_t expected[32] = {0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
                                      0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad};
        uint8_t got[32]{};
        assert(podpis_sha256(abc, 3, got) && std::memcmp(got, expected, 32) == 0);
        assert(!podpis_sha256(abc, 0, got) && !podpis_sha256(nullptr, 3, got) && !podpis_sha256(abc, 3, nullptr));
        assert(!podpis_sha256(abc, 129ULL * 1024 * 1024, got));
    }
    auto verify = [&] { return podpis_paczki_weryfikuj("/test.bur", payload.data(), payload.size()); };
    assert(verify() == PodpisPaczkiWynik::Ok);
    signature.push_back(0);
    assert(verify() == PodpisPaczkiWynik::ZlyRozmiar);
    signature.pop_back();
    payload[0] ^= 1;
    assert(verify() == PodpisPaczkiWynik::Niezgodnosc);
    payload[0] ^= 1;
    signature[0] ^= 1;
    assert(verify() == PodpisPaczkiWynik::Niezgodnosc);
    signature.pop_back();
    assert(verify() == PodpisPaczkiWynik::ZlyRozmiar);
    missing = true;
    assert(verify() == PodpisPaczkiWynik::BrakPliku);
    char out[PODPIS_MAKS_SCIEZKI];
    for (size_t length = 0; length < 520; ++length) {
        std::string path(length, 'x');
        assert(sciezka_podpisu(path.c_str(), out, sizeof(out)) ==
               (length + sizeof(".podpis") <= sizeof(out)));
    }
    {   // System identity: built-in SHA-256 table OR release signature, over the same bytes.
        using TozsamoscSystemowa::Wpis;
        signature.assign(256, 0);  // restore size (contents invalid below unless re-read)
        Wpis entry{"/test.bur", {}, static_cast<uint32_t>(payload.size())};
        assert(podpis_sha256(payload.data(), payload.size(), entry.skrot));
        auto ident = [&](const Wpis* t, size_t n, const char* path = "/test.bur") {
            return tozsamosc_systemowa_zweryfikuj_tablica(t, n, path, payload.data(), payload.size());
        };
        missing = true;  // no .podpis file at all: only the table can authenticate
        assert(ident(&entry, 1));
        assert(!ident(nullptr, 0) && !ident(&entry, 0));
        assert(!ident(&entry, 1, "/test.bur/") && !ident(&entry, 1, "/other.bur") && !ident(&entry, 1, nullptr));
        Wpis shorter = entry; shorter.rozmiar += 1; assert(!ident(&shorter, 1));
        for (int i = 0; i < 32; ++i) { Wpis bad = entry; bad.skrot[i] ^= 1; assert(!ident(&bad, 1)); }
        payload[payload.size() / 2] ^= 1;               // tampered bytes: table no longer matches
        assert(!ident(&entry, 1));
        payload[payload.size() / 2] ^= 1;
        // Valid release signature authenticates an updated binary absent from the table.
        std::ifstream sf(argv[2], std::ios::binary);
        signature.assign(std::istreambuf_iterator<char>(sf), {});
        missing = false;
        assert(ident(nullptr, 0));                       // signature only
        Wpis other = entry; other.skrot[0] ^= 1;
        assert(ident(&other, 1));                        // stale table entry, valid signature (update)
        // Signature-only update does not authenticate the role Tarcza.
        uint8_t digest[32]{};assert(podpis_sha256(payload.data(),payload.size(),digest));
        Wpis role[]={entry};assert(TozsamoscSystemowa::skrot_wbudowany_zgodny(role,"/test.bur",digest,payload.size()));
        role[0]=other;assert(!TozsamoscSystemowa::skrot_wbudowany_zgodny(role,"/test.bur",digest,payload.size()));
        role[0]=entry;assert(!TozsamoscSystemowa::skrot_wbudowany_zgodny(role,"/programy/tarcza.cebula/tarcza.bur",digest,payload.size()));
        payload[0] ^= 1;
        assert(!ident(&other, 1) && !ident(nullptr, 0)); // tampered + stale signature: refused
        payload[0] ^= 1;
    }
    { // One private, immutable buffer: reuse only successful complete-buffer SHA.
        WeryfikacjaObrazu context{reinterpret_cast<const uint8_t*>(payload.data()),payload.size()};
        const auto count=identity_hash_calls;
        assert(context.skrot());assert(identity_hash_calls==count+1);
        assert(podpis_paczki_weryfikuj_kontekst("/different-name.bur",context)==PodpisPaczkiWynik::Ok);
        assert(context.skrot()&&identity_hash_calls==count+1&&context.podpis_ok&&context.podpis_sprawdzony);
        assert(!context.systemowa_ok&&!context.wbudowany); // generic signature is no role/product
        uint8_t original[32];memcpy(original,context.sha256,32);
        std::vector<size_t> offsets{0,3,159,2048,payload.size()/2,payload.size()-1};
        if(payload.size()>160 && payload[3]==2){uint64_t offset=0;memcpy(&offset,payload.data()+0x70,8);if(offset<payload.size())offsets.push_back(offset);}
        for(auto offset:offsets){auto changed=payload;changed[offset]^=1;uint8_t digest[32];
            assert(podpis_sha256(reinterpret_cast<const uint8_t*>(changed.data()),changed.size(),digest));
            assert(memcmp(original,digest,32));}
        identity_hash_fail=true;
        WeryfikacjaObrazu failure{reinterpret_cast<const uint8_t*>(payload.data()),payload.size()};
        assert(!failure.skrot()&&!failure.skrot_ok);
        assert(podpis_paczki_weryfikuj_kontekst("/test.bur",failure)==PodpisPaczkiWynik::BrakSrodowiska);
        assert(!failure.podpis_ok&&!failure.systemowa_ok&&!failure.wbudowany);
        for(auto byte:failure.sha256)assert(byte==0);
        identity_hash_fail=false;assert(failure.skrot()); // failures are not cached as valid empty digests
    }
    std::puts("Package signature: valid RSA, altered payload/signature, missing/short signature and 520 path boundaries PASS");
}
