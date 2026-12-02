#include "tozsamosc_produktu.h"
#include "hooks.h"
#include <vector>
#include <string>
#include <fstream>
#include <cassert>
#include <cstring>
#include <algorithm>
#include <iostream>
using namespace TozsamoscProduktu;
extern uint8_t identity_coverage[65536];void identity_coverage_reset_path();
static uint64_t random_state=0x5b025b02ULL;
static uint64_t rnd(){random_state^=random_state<<13;random_state^=random_state>>7;return random_state^=random_state<<17;}
static std::vector<uint8_t> read(const std::string& p){std::ifstream f(p,std::ios::binary);assert(f);return {std::istreambuf_iterator<char>(f),{}};}
static Bufor buf(const std::vector<uint8_t>& b){return {b.data(),b.size()};}
static size_t covered(){return std::count(identity_coverage,identity_coverage+65536,uint8_t(1));}
int main(int argc,char** argv){assert(argc==2);std::string dir=argv[1];
 std::vector<std::vector<uint8_t>> corpus;
 for(auto name:{"valid","maximum","next","channel","role","wrong-product"})corpus.push_back(read(dir+"/"+name+".bin"));
 KluczZaufany key;auto n=read(dir+"/modulus.bin");std::memcpy(key.publiczny.n,n.data(),256);assert(identyfikator_klucza(key.publiczny,key.id)==Stan::Ok);
 Widok max;assert(parsuj(buf(corpus[1]),max)==Stan::Ok);Naglowek h;max.naglowek(h);std::vector<Zakres> scopes(16);
 for(size_t i=0;i<16;++i){Wpis e;max.wpis(i,e);std::memcpy(scopes[i].wydawca,h.wydawca,32);std::memcpy(scopes[i].produkt,h.produkt,32);std::memcpy(scopes[i].klucz,key.id,32);std::memcpy(scopes[i].komponent,e.komponent,16);}
 Zaufanie trust;assert(waliduj({&key,1,scopes.data(),16,37},trust)==Stan::Ok);Widok v;parsuj(buf(corpus[0]),v);Wpis e;v.wpis(0,e);TozsamoscObrazu::Obraz b{};b.stan=TozsamoscObrazu::USTALONA;b.algorytm=TozsamoscObrazu::SHA256;b.rozmiar=e.rozmiar;b.format_bur=e.format;std::memcpy(b.sha256,e.sha256,32);
 size_t accepted=0,retained=0,iterations=100000,peak=0,maxrsa=0,crypto_iterations=5000,previous_coverage=covered();
 for(size_t i=0;i<iterations;++i){std::vector<uint8_t> data;
  if(i%3==0){data.resize(rnd()%2700);for(auto& x:data)x=uint8_t(rnd());}
  else {data=corpus[rnd()%corpus.size()];unsigned edits=1+rnd()%4;while(edits--){auto op=rnd()%4;if(op==0&&!data.empty())data[rnd()%data.size()]^=uint8_t(1+rnd()%255);else if(op==1&&!data.empty())data.resize(rnd()%data.size());else if(op==2&&data.size()<2700)data.push_back(uint8_t(rnd()));else if(!data.empty())data[rnd()%data.size()]=0;}}
  identity_coverage_reset_path();Widok view;const auto state=parsuj(buf(data),view);
  if(state==Stan::Ok){++accepted;Naglowek header;assert(view.naglowek(header));std::vector<Wpis> entries(view.liczba());for(size_t j=0;j<view.liczba();++j)assert(view.wpis(j,entries[j]));std::vector<uint8_t> out(data.size());assert(koduj(header,entries.data(),entries.size(),{view.podpis(),256},out.data(),out.size())==Stan::Ok&&out==data);}
  else assert(view.liczba()==0);
  const auto current=covered();if(current>previous_coverage&&corpus.size()<1024){corpus.push_back(data);++retained;previous_coverage=current;}
 }
 const auto parsercoverage=covered();
 for(size_t i=0;i<crypto_iterations;++i){TestIdentity::reset();auto data=corpus[i%6];
  if(i%4==0)data[256+(rnd()%(data.size()-256))]^=uint8_t(1+rnd()%255);
  if(i%23==0)TestIdentity::fail_at=1+rnd()%18;
  Bufor candidates[4]={buf(data),buf(corpus[0]),buf(corpus[2]),buf(corpus[3])};
  auto r=rozstrzygnij(candidates,1+rnd()%4,trust,{&b,62,uint16_t(i%37==0?2:1)});
  assert(r.rsa<=4);maxrsa=std::max(maxrsa,size_t(r.rsa));peak=std::max(peak,TestIdentity::peak);assert(TestIdentity::live==0);
  if(r.stan!=Stan::Uwierzytelniona){const Tozsamosc zero{};assert(!std::memcmp(&zero,&r.tozsamosc,sizeof zero));}
 }
 std::cout<<"{\"seed\":\"0x5b025b02\",\"mechanism\":\"GCC13 trace-pc edge-bitmap feedback, ASan/UBSan/LSan\",\"raw_structured_iterations\":"<<iterations<<",\"parser_accepted\":"<<accepted<<",\"new_corpus_entries\":"<<retained<<",\"parser_bitmap_slots\":"<<parsercoverage<<",\"final_bitmap_slots\":"<<covered()<<",\"crypto_iterations\":"<<crypto_iterations<<",\"max_rsa_calls\":"<<maxrsa<<",\"peak_heap_bytes\":"<<peak<<",\"outstanding\":"<<TestIdentity::live<<",\"crashes\":0}\n";
 // Retain every feedback-selected reproduction input, no private keys.
 for(size_t i=6;i<corpus.size();++i){std::ofstream f(dir+"/corpus/"+std::to_string(i)+".bin",std::ios::binary);f.write(reinterpret_cast<const char*>(corpus[i].data()),corpus[i].size());}
}
