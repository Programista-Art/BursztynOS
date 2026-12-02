// Real PSF with installer fixture boundaries, and real device model. No sanitizers.
#define main storage_fixture_unused_main
#include "../narzedzia/instalator/test_storage.cpp"
#undef main
#include "../programy/menedzer_zadan/urzadzenia.h"
#include <chrono>
#include <algorithm>
using Clock=std::chrono::steady_clock;
template<class Op> void measure(const char* name,Op op,unsigned batch){
 std::vector<uint64_t> times;
 for(unsigned i=0;i<288;++i){auto t=Clock::now();for(unsigned k=0;k<batch;++k)op();auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-t).count()/batch;if(i>=32)times.push_back(ns);}
 std::sort(times.begin(),times.end());
 printf("{\"test\":\"%s\",\"n\":256,\"warmup\":32,\"batch\":%u,\"min\":%lu,\"median\":%.1f,\"p95\":%lu,\"p99\":%lu,\"max\":%lu}\n",name,batch,times[0],(double(times[127])+times[128])/2,times[243],times[253],times.back());
}
int main(){
 std::vector<uint8_t> ram(16*1024*1024);psf_ustaw_partycje(nullptr);inicjalizuj_psf(ram.data(),ram.size());CHECK(psf_czy_gotowy());
 CHECK(utworz_katalog("/a")&&utworz_katalog("/b")&&utworz_plik("/a/f"));
 auto initial=backup_allocations;
 measure("PSF-move-pair",[]{CHECK(przenies_twor("/a/f","/b"));CHECK(przenies_twor("/b/f","/a"));},1);
 printf("{\"PSF-backup-allocations\":%zu,\"outstanding\":%zu,\"payload-per-allocation\":%zu}\n",backup_allocations-initial,backup_live,2*sizeof(wezel_indeksowy));
 MenedzerZadan::ModelUrzadzen m;BwsUrzadzeniaOdpowiedz o{};auto& h=o.naglowek;
 h.wersja=BWS_URZADZENIA_V1_ABI;h.rozmiar_naglowka=sizeof h;h.rozmiar_dysku=sizeof(BwsDyskInfoV1);h.rozmiar_sieci=sizeof(BwsSiecInfoV1);h.rozmiar_grafiki=sizeof(BwsGrafikaInfoV1);h.liczba_dyskow=8;h.liczba_sieci=8;h.flagi=BWS_URZ_ZEGAR;h.czas_ns=1;
 for(unsigned i=0;i<8;++i){o.dyski[i].id=i;o.sieci[i].id=i;}
 measure("device-model-8-plus-8",[&]{h.czas_ns+=1000000000;for(unsigned i=0;i<8;++i){o.dyski[i].bajty_odczytane+=2048;o.sieci[i].rx_bajty+=4096;}CHECK(m.zastosuj(o));},16);
}
