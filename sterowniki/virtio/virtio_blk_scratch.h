#pragma once
#include "storage_format.h"
#include "heap.h"

// Metadane CPU diagnostycznego nosnika; nie sa buforem DMA. Wlascicielem
// jest pojedyncze wywolanie, takze przy zagniezdzonym probe na innym nosniku.
namespace VirtioBlkScratch {
enum class Gpt { BrakPamieci, NieWykryto, Wykryto };
inline Gpt sprawdz_gpt(Storage::Device* device) {
    struct Owner { Storage::Table* p; ~Owner() { if(p) kfree(p); } };
    Owner table{static_cast<Storage::Table*>(kmalloc(sizeof(Storage::Table)))};
    if(!table.p)return Gpt::BrakPamieci;
    auto* bytes=reinterpret_cast<volatile uint8_t*>(table.p);
    for(size_t i=0;i<sizeof(Storage::Table);++i)bytes[i]=0;
    return Storage::gpt_read(device,table.p)?Gpt::Wykryto:Gpt::NieWykryto;
}
}
