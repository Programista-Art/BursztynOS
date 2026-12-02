#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
void* identity_test_calloc(size_t,size_t);
void identity_test_free(void*);
#ifdef __cplusplus
}
#endif
#define MBEDTLS_BIGNUM_C
#define MBEDTLS_RSA_C
#define MBEDTLS_PKCS1_V15
#define MBEDTLS_SHA256_C
#define MBEDTLS_MD_C
#define MBEDTLS_OID_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_CALLOC_MACRO identity_test_calloc
#define MBEDTLS_PLATFORM_FREE_MACRO identity_test_free
#define BURSZTYN_CRYPTO_YIELD
