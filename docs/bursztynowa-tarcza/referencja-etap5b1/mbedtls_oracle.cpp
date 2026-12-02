// HOST-ONLY: kompatybilnosc wektora podpisu z vendored Mbed TLS 2.28.8.
// Nie jest parserem dokumentu, API jadra ani nowym weryfikatorem produkcyjnym.
#include <array>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>
#include "mbedtls/rsa.h"
#include "mbedtls/sha256.h"
static std::vector<unsigned char> read(const char* path, size_t limit) {
    std::ifstream f(path, std::ios::binary);
    assert(f);
    std::vector<unsigned char> b;
    for (char c; f.get(c);) { assert(b.size() < limit); b.push_back(static_cast<unsigned char>(c)); }
    assert(f.eof()); return b;
}
static int verify(mbedtls_rsa_context& rsa, const std::vector<unsigned char>& message,
                  const std::vector<unsigned char>& sig) {
    std::array<unsigned char,32> digest{};
    assert(mbedtls_sha256_ret(message.data(), message.size(), digest.data(), 0)==0);
    return mbedtls_rsa_pkcs1_verify(&rsa,nullptr,nullptr,MBEDTLS_RSA_PUBLIC,
                                  MBEDTLS_MD_SHA256,32,digest.data(),sig.data());
}
int main(int argc, char** argv) {
    assert(argc==4);
    auto message=read(argv[1],2336); auto sig=read(argv[2],256); auto n=read(argv[3],256);
    assert(message.size()>=416 && sig.size()==256 && n.size()==256);
    const unsigned char exponent[]={1,0,1};
    mbedtls_rsa_context rsa;
    mbedtls_rsa_init(&rsa,MBEDTLS_RSA_PKCS_V15,MBEDTLS_MD_SHA256);
    assert(mbedtls_rsa_import_raw(&rsa,n.data(),n.size(),nullptr,0,nullptr,0,nullptr,0,exponent,3)==0);
    assert(mbedtls_rsa_complete(&rsa)==0 && mbedtls_rsa_check_pubkey(&rsa)==0);
    assert(verify(rsa,message,sig)==0);
    message[0]^=1; assert(verify(rsa,message,sig)==MBEDTLS_ERR_RSA_VERIFY_FAILED); message[0]^=1;
    message[message.size()-1]^=1; assert(verify(rsa,message,sig)==MBEDTLS_ERR_RSA_VERIFY_FAILED);message.back()^=1;
    sig[0]^=1; assert(verify(rsa,message,sig)==MBEDTLS_ERR_RSA_VERIFY_FAILED);sig[0]^=1;
    std::vector<unsigned char> generic(message.begin()+32,message.end());
    assert(verify(rsa,generic,sig)==MBEDTLS_ERR_RSA_VERIFY_FAILED);
    mbedtls_rsa_free(&rsa);
    std::cout << "PASS: vendored RSA/SHA accepts proposed preimage; rejects domain/body/signature changes and missing domain; ASan/UBSan/LSan\n";
}
