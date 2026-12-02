// Real helper used by the non-HOST diagnostic validator. No hardware code.
#include "../sterowniki/virtio/virtio_blk_scratch.h"
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cstdio>
static bool fail_alloc=false,valid_gpt=false,nest=false;
static unsigned allocations=0,live=0,peak=0,gpt_calls=0;
static void* outer=nullptr;
void* kmalloc(uint64_t n){assert(n==sizeof(Storage::Table));if(fail_alloc)return nullptr;void* p=std::malloc(n);if(p){++allocations;++live;if(live>peak)peak=live;std::memset(p,0xa5,n);}return p;}
void kfree(void* p){assert(p&&live);--live;std::free(p);}
namespace Storage {
bool gpt_read(Device*,Table* t){
 ++gpt_calls;for(size_t i=0;i<sizeof(*t);++i)assert(reinterpret_cast<unsigned char*>(t)[i]==0);
 if(nest){nest=false;assert(t!=outer);auto* old=outer;outer=t;
   assert(VirtioBlkScratch::sprawdz_gpt(nullptr)==VirtioBlkScratch::Gpt::NieWykryto);assert(t==outer);outer=old;
 }
 return valid_gpt;
}
}
int main(){
 using namespace VirtioBlkScratch;
 assert(sprawdz_gpt(nullptr)==Gpt::NieWykryto&&live==0);
 fail_alloc=true;unsigned calls=gpt_calls;assert(sprawdz_gpt(nullptr)==Gpt::BrakPamieci&&live==0&&calls==gpt_calls);fail_alloc=false;
 valid_gpt=true;assert(sprawdz_gpt(nullptr)==Gpt::Wykryto&&live==0);valid_gpt=false;
 nest=true;assert(sprawdz_gpt(nullptr)==Gpt::NieWykryto&&live==0&&peak==2);
 printf("PASS: GPT scratch ownership, zero-init, allocation failure, GPT result, nested independent buffers; allocations=%u peak_bytes=%zu outstanding=%u\n",allocations,peak*sizeof(Storage::Table),live);
}
