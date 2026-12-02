#pragma once
// Wspolny prymityw istniejacej weryfikacji BUR/OTA i metadanych.
// Tylko klucze PUBLICZNE; brak I/O, polityki, cache i mutowalnego scratch.
#include <stddef.h>
#include <stdint.h>
#include "mbedtls/rsa.h"
#include "mbedtls/sha256.h"
namespace KryptoWeryfikacja {
enum class Stan : uint32_t { Ok, NiezgodnyPodpis, BrakPamieci, ZlyKlucz, Niedostepne, Blad, ZlyArgument };
struct Fragment { const uint8_t* dane; size_t rozmiar; };
inline bool oom(int rc) { return rc<0 && (((0U-unsigned(rc))&0x7fU)==unsigned(-MBEDTLS_ERR_MPI_ALLOC_FAILED)); }
inline Stan blad(int rc) {
    if(!rc)return Stan::Ok;
    if(oom(rc))return Stan::BrakPamieci;
    if(rc==MBEDTLS_ERR_RSA_UNSUPPORTED_OPERATION || rc==MBEDTLS_ERR_MD_FEATURE_UNAVAILABLE)return Stan::Niedostepne;
    return Stan::Blad;
}
// Do 4 fragmentow, wynik publikowany tylko po calkowitym sukcesie.
inline Stan sha256(const Fragment* f,size_t n,uint8_t out[32]) {
    if(!out)return Stan::ZlyArgument;
    for(size_t i=0;i<32;++i)out[i]=0;
    if(!f||!n||n>4)return Stan::ZlyArgument;
    for(size_t i=0;i<n;++i)if(!f[i].dane&&f[i].rozmiar)return Stan::ZlyArgument;
    mbedtls_sha256_context c;mbedtls_sha256_init(&c);
    uint8_t hash[32]{};int rc=mbedtls_sha256_starts_ret(&c,0);
    for(size_t i=0;i<n&&rc==0;++i)if(f[i].rozmiar)rc=mbedtls_sha256_update_ret(&c,f[i].dane,f[i].rozmiar);
    if(!rc)rc=mbedtls_sha256_finish_ret(&c,hash);
    mbedtls_sha256_free(&c);
    if(!rc)for(size_t i=0;i<32;++i)out[i]=hash[i];
    for(size_t i=0;i<32;++i)hash[i]=0;
    return blad(rc);
}
// Import i check wykorzystuja ten sam profil co historyczne BUR/OTA.
inline Stan importuj(mbedtls_rsa_context& c,const uint8_t* n,size_t nb,const uint8_t* e,size_t eb) {
    int rc=mbedtls_rsa_import_raw(&c,n,nb,nullptr,0,nullptr,0,nullptr,0,nullptr,0);
    if(!rc)rc=mbedtls_rsa_import_raw(&c,nullptr,0,nullptr,0,nullptr,0,nullptr,0,e,eb);
    if(!rc)rc=mbedtls_rsa_complete(&c);
    if(!rc)rc=mbedtls_rsa_check_pubkey(&c);
    if(!rc)return Stan::Ok;
    if(oom(rc))return Stan::BrakPamieci;
    if(rc==MBEDTLS_ERR_RSA_KEY_CHECK_FAILED || rc==MBEDTLS_ERR_RSA_BAD_INPUT_DATA || rc==MBEDTLS_ERR_MPI_BAD_INPUT_DATA)return Stan::ZlyKlucz;
    return blad(rc);
}
inline Stan sprawdz_klucz(const uint8_t* n,size_t nb,const uint8_t* e,size_t eb) {
    if(!n||!nb||!e||!eb)return Stan::ZlyArgument;
    mbedtls_rsa_context c;mbedtls_rsa_init(&c,MBEDTLS_RSA_PKCS_V15,0);
    const auto r=importuj(c,n,nb,e,eb);mbedtls_rsa_free(&c);return r;
}
inline Stan rsa_sha256(const uint8_t* n,size_t nb,const uint8_t* e,size_t eb,
                      const uint8_t hash[32],const uint8_t sig[256]) {
    if(!n||nb!=256||!e||!eb||!hash||!sig)return Stan::ZlyArgument;
    mbedtls_rsa_context c;mbedtls_rsa_init(&c,MBEDTLS_RSA_PKCS_V15,0);
    auto result=importuj(c,n,nb,e,eb);
    if(result==Stan::Ok){
        // Vendored 2.28.8 exp_mod ignoruje blad get_mont_r2_unsafe.
        // Przygotuj RN tymi samymi MPI z kontrola kazdego wyniku PRZED verify;
        // exp_mod dostanie gotowy RN, a nie niezabezpieczona sciezke alokacji.
        int rc=mbedtls_mpi_lset(&c.RN,1);
        if(!rc)rc=mbedtls_mpi_shift_l(&c.RN,c.N.n*2*sizeof(mbedtls_mpi_uint)*8);
        if(!rc)rc=mbedtls_mpi_mod_mpi(&c.RN,&c.RN,&c.N);
        if(!rc)rc=mbedtls_mpi_shrink(&c.RN,c.N.n);
        result=blad(rc);
    }
    if(result==Stan::Ok){
        mbedtls_rsa_set_padding(&c,MBEDTLS_RSA_PKCS_V15,MBEDTLS_MD_SHA256);
        const int rc=mbedtls_rsa_rsassa_pkcs1_v15_verify(&c,nullptr,nullptr,MBEDTLS_RSA_PUBLIC,MBEDTLS_MD_SHA256,32,hash,sig);
        // Signature representative >= N jest rowniez rozstrzygajaco niepoprawny.
        if(rc==MBEDTLS_ERR_RSA_VERIFY_FAILED || rc==MBEDTLS_ERR_RSA_PUBLIC_FAILED+MBEDTLS_ERR_MPI_BAD_INPUT_DATA)
            result=Stan::NiezgodnyPodpis;
        else result=blad(rc);
    }
    mbedtls_rsa_free(&c);return result;
}
}
