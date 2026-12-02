#include "podpis_paczki.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <chrono>
#include <algorithm>
#include <fstream>
#include <iterator>
static volatile uint64_t consumed=0;
int main(int argc,char** argv){
 printf("{");
 for(int f=1;f<argc;++f){std::ifstream input(argv[f],std::ios::binary);std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)),{});assert(!bytes.empty());
  std::vector<uint64_t> samples;uint8_t digest[32]{};
  for(unsigned i=0;i<288;++i){auto t=std::chrono::steady_clock::now();assert(podpis_sha256(bytes.data(),bytes.size(),digest));auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-t).count();consumed+=digest[0];if(i>=32)samples.push_back(ns);}
  std::sort(samples.begin(),samples.end());printf("%s\"%s\":{\"bytes\":%zu,\"warmup\":32,\"n\":256,\"min\":%lu,\"median\":%.1f,\"p95\":%lu,\"p99\":%lu,\"max\":%lu}",f==1?"":",",argv[f],bytes.size(),samples[0],(double(samples[127])+samples[128])/2,samples[243],samples[253],samples.back());
 }printf("}\n");
}
