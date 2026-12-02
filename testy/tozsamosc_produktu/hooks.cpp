#include "hooks.h"
#include <cassert>
#include <cstdlib>
#include <cstdint>
#include "mbedtls/rsa.h"
#include "mbedtls/error.h"
#include "mbedtls/sha256.h"
namespace TestIdentity {
size_t allocations=0,live=0,peak=0,fail_at=0,yields=0;
unsigned operation=0,operation_fail=0,operation_kind=0;
void (*yield_hook)()=nullptr;
void reset(){assert(live==0);allocations=peak=fail_at=yields=0;operation=operation_fail=operation_kind=0;yield_hook=nullptr;}
bool fail(unsigned kind){return ++operation==operation_fail&&(!operation_kind||operation_kind==kind);}
}
struct alignas(16) Header {size_t size;uint64_t magic;};
extern "C" void* identity_test_calloc(size_t n,size_t size){
    using namespace TestIdentity;++allocations;
    if(allocations==fail_at||!size||n>(SIZE_MAX-sizeof(Header))/size)return nullptr;
    auto* h=static_cast<Header*>(std::calloc(1,sizeof(Header)+n*size));if(!h)return nullptr;
    h->size=n*size;h->magic=0x5b025b025b025b02ULL;live+=h->size;if(live>peak)peak=live;return h+1;
}
extern "C" void identity_test_free(void* ptr){if(!ptr)return;auto* h=static_cast<Header*>(ptr)-1;assert(h->magic==0x5b025b025b025b02ULL);TestIdentity::live-=h->size;h->magic=0;std::free(h);}
extern "C" void bursztyn_crypto_yield_point(){++TestIdentity::yields;if(TestIdentity::yield_hook)TestIdentity::yield_hook();}
extern "C" {
int __real_mbedtls_sha256_starts_ret(mbedtls_sha256_context*,int);
int __real_mbedtls_sha256_update_ret(mbedtls_sha256_context*,const unsigned char*,size_t);
int __real_mbedtls_sha256_finish_ret(mbedtls_sha256_context*,unsigned char[32]);
int __wrap_mbedtls_sha256_starts_ret(mbedtls_sha256_context* c,int b){return TestIdentity::fail(1)?MBEDTLS_ERR_MD_FEATURE_UNAVAILABLE:__real_mbedtls_sha256_starts_ret(c,b);}
int __wrap_mbedtls_sha256_update_ret(mbedtls_sha256_context* c,const unsigned char* p,size_t n){return TestIdentity::fail(2)?MBEDTLS_ERR_MD_FEATURE_UNAVAILABLE:__real_mbedtls_sha256_update_ret(c,p,n);}
int __wrap_mbedtls_sha256_finish_ret(mbedtls_sha256_context* c,unsigned char out[32]){return TestIdentity::fail(3)?MBEDTLS_ERR_MD_FEATURE_UNAVAILABLE:__real_mbedtls_sha256_finish_ret(c,out);}
int __real_mbedtls_rsa_import_raw(mbedtls_rsa_context*,const unsigned char*,size_t,const unsigned char*,size_t,const unsigned char*,size_t,const unsigned char*,size_t,const unsigned char*,size_t);
int __wrap_mbedtls_rsa_import_raw(mbedtls_rsa_context* c,const unsigned char* n,size_t nb,const unsigned char* p,size_t pb,const unsigned char* q,size_t qb,const unsigned char* d,size_t db,const unsigned char* e,size_t eb){return TestIdentity::fail(4)?MBEDTLS_ERR_ERROR_CORRUPTION_DETECTED:__real_mbedtls_rsa_import_raw(c,n,nb,p,pb,q,qb,d,db,e,eb);}
int __real_mbedtls_rsa_complete(mbedtls_rsa_context*);
int __wrap_mbedtls_rsa_complete(mbedtls_rsa_context* c){return TestIdentity::fail(5)?MBEDTLS_ERR_ERROR_CORRUPTION_DETECTED:__real_mbedtls_rsa_complete(c);}
int __real_mbedtls_rsa_check_pubkey(const mbedtls_rsa_context*);
int __wrap_mbedtls_rsa_check_pubkey(const mbedtls_rsa_context* c){return TestIdentity::fail(6)?MBEDTLS_ERR_ERROR_CORRUPTION_DETECTED:__real_mbedtls_rsa_check_pubkey(c);}
int __real_mbedtls_rsa_rsassa_pkcs1_v15_verify(mbedtls_rsa_context*,int (*)(void*,unsigned char*,size_t),void*,int,mbedtls_md_type_t,unsigned int,const unsigned char*,const unsigned char*);
int __wrap_mbedtls_rsa_rsassa_pkcs1_v15_verify(mbedtls_rsa_context* c,int (*rng)(void*,unsigned char*,size_t),void* ctx,int mode,mbedtls_md_type_t md,unsigned int len,const unsigned char* h,const unsigned char* sig){
    // Tylko fixture: wykonaj MPI multiplication, aby prawdziwy makro-hook
    // BURSZTYN_CRYPTO_YIELD zadzialal przy zywych kontekstach dwoch resolverow.
    // Publiczne RSA e=65537 samo nie musi przechodzic przez mpi_mul_mpi.
    if(TestIdentity::yield_hook){
        mbedtls_mpi a,b,z;mbedtls_mpi_init(&a);mbedtls_mpi_init(&b);mbedtls_mpi_init(&z);
        assert(mbedtls_mpi_lset(&a,7)==0&&mbedtls_mpi_lset(&b,11)==0);
        assert(mbedtls_mpi_mul_mpi(&z,&a,&b)==0);
        mbedtls_mpi_free(&z);mbedtls_mpi_free(&b);mbedtls_mpi_free(&a);
    }
    return TestIdentity::fail(7)?MBEDTLS_ERR_ERROR_CORRUPTION_DETECTED:__real_mbedtls_rsa_rsassa_pkcs1_v15_verify(c,rng,ctx,mode,md,len,h,sig);
}
}
