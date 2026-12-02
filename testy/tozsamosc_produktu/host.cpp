#include "tozsamosc_produktu.h"
#include "hooks.h"
#include "expected.h"
#include "jadro/aktualizacja/aktualizacja_klucz.h"
#include <cassert>
#include <cstring>
#include <fstream>
#include <vector>
#include <array>
#include <string>
#include <iostream>
#include <algorithm>
#include <chrono>
#include <functional>
using namespace TozsamoscProduktu;
namespace T=TestIdentity;
static unsigned checks=0;
#define CHECK(x) do{++checks;assert(x);}while(0)
static Bufor buf(const std::vector<uint8_t>& v){return {v.data(),v.size()};}
static std::vector<uint8_t> read(const std::string& p){std::ifstream f(p,std::ios::binary);assert(f);return {std::istreambuf_iterator<char>(f),{}};}
static bool zero(const Tozsamosc& id){const Tozsamosc z{};return std::memcmp(&id,&z,sizeof id)==0;}
static void invariant(const Wynik& r){CHECK(r.rsa<=4);CHECK(r.stan==Stan::Uwierzytelniona||zero(r.tozsamosc));CHECK(T::live==0);}
static std::function<void()> nested;
static void yield_nested(){T::yield_hook=nullptr;nested();}
static std::array<Zakres,32> scopes(const Widok& v){std::array<Zakres,32> out{};Naglowek h;CHECK(v.naglowek(h));for(size_t i=0;i<v.liczba();++i){Wpis e;CHECK(v.wpis(i,e));std::memcpy(out[i].wydawca,h.wydawca,32);std::memcpy(out[i].produkt,h.produkt,32);std::memcpy(out[i].klucz,h.klucz,32);std::memcpy(out[i].komponent,e.komponent,16);}return out;}
static TozsamoscObrazu::Obraz image(const Widok& v,size_t index=0){Wpis e;CHECK(v.wpis(index,e));TozsamoscObrazu::Obraz b{};b.stan=TozsamoscObrazu::USTALONA;b.algorytm=TozsamoscObrazu::SHA256;b.rozmiar=e.rozmiar;b.format_bur=e.format;std::memcpy(b.sha256,e.sha256,32);return b;}
int main(int argc,char** argv){
 CHECK(argc==2);const std::string dir=argv[1];auto valid=read(dir+"/valid.bin"),maximum=read(dir+"/maximum.bin"),next=read(dir+"/next.bin"),channel=read(dir+"/channel.bin"),role=read(dir+"/role.bin"),wrong=read(dir+"/wrong-product.bin"),real=read(dir+"/real.bin");
 Widok view,maxview;CHECK(parsuj(buf(valid),view)==Stan::Ok);CHECK(parsuj(buf(maximum),maxview)==Stan::Ok);CHECK(view.liczba()==2&&maxview.liczba()==16);
 KluczZaufany key{};auto n=read(dir+"/modulus.bin");CHECK(n.size()==256);std::memcpy(key.publiczny.n,n.data(),256);CHECK(identyfikator_klucza(key.publiczny,key.id)==Stan::Ok);CHECK(!std::memcmp(key.id,expected_key,32));
 auto auth=scopes(view);Zaufanie trust;CHECK(waliduj({&key,1,auth.data(),2,37},trust)==Stan::Ok);CHECK(trust.poprawne());
 auto b=image(view);Obraz actual{&b,62,1};Bufor one=buf(valid);
 auto r=rozstrzygnij(&one,1,trust,actual);CHECK(r.stan==Stan::Uwierzytelniona);invariant(r);CHECK(r.tozsamosc.rewizja_zaufania==37&&r.tozsamosc.sekwencja==1&&r.tozsamosc.epoka==0&&r.tozsamosc.kanal==0&&r.tozsamosc.rola_deklarowana==0);
 Naglowek header;CHECK(view.naglowek(header));CHECK(!std::memcmp(r.tozsamosc.wydawca,header.wydawca,32));CHECK(!std::memcmp(r.tozsamosc.produkt,header.produkt,32));CHECK(!std::memcmp(r.tozsamosc.klucz,key.id,32));CHECK(!std::memcmp(r.tozsamosc.komponent,auth[0].komponent,16));CHECK(!std::memcmp(r.tozsamosc.wydanie,expected_valid_release,32));
 uint8_t digest[32]{};CHECK(skrot_dokumentu(view,false,digest)==Stan::Ok&&!std::memcmp(digest,expected_valid_preimage,32));
 // Canonical encoder round-trip, synthetic + actual BUR documents + max N=16.
 for(const auto* blob:{&valid,&maximum,&next,&channel,&role,&real}){
  Widok v;CHECK(parsuj(buf(*blob),v)==Stan::Ok);Naglowek h;CHECK(v.naglowek(h));std::vector<Wpis> entries(v.liczba());for(size_t i=0;i<v.liczba();++i)CHECK(v.wpis(i,entries[i]));
  std::vector<uint8_t> encoded(blob->size(),0xff);CHECK(koduj(h,entries.data(),entries.size(),{v.podpis(),256},encoded.data(),encoded.size())==Stan::Ok);CHECK(encoded==*blob);
 }
 std::vector<Wpis> two(2);view.wpis(0,two[0]);view.wpis(1,two[1]);
 auto malformed=valid;CHECK(koduj(header,two.data(),2,{view.podpis(),256},malformed.data(),malformed.size()-1)==Stan::ZlyArgument);
 CHECK(koduj(header,two.data(),2,{malformed.data()+512,256},malformed.data(),malformed.size())==Stan::ZlyArgument);
 std::swap(two[0],two[1]);CHECK(koduj(header,two.data(),2,{view.podpis(),256},malformed.data(),malformed.size())!=Stan::Ok);CHECK(std::all_of(malformed.begin(),malformed.end(),[](auto x){return x==0;}));
 // Exact 32-byte domain separation constants (including zero padding).
 {const uint8_t exp_sig[32]={'B','U','R','S','Z','T','Y','N',':','A','P','P','-','I','D','E','N','T','I','T','Y',':','1',0,0,0,0,0,0,0,0,0};
  const uint8_t exp_rel[32]={'B','U','R','S','Z','T','Y','N',':','A','P','P','-','R','E','L','E','A','S','E',':','1',0,0,0,0,0,0,0,0,0,0};
  const uint8_t exp_key[32]={'B','U','R','S','Z','T','Y','N',':','A','P','P','-','K','E','Y',':','1',0,0,0,0,0,0,0,0,0,0,0,0,0,0};
  CHECK(!std::memcmp(D_SIGNATURE,exp_sig,32)&&!std::memcmp(D_RELEASE,exp_rel,32)&&!std::memcmp(D_KEY,exp_key,32));}
 // Parser boundaries, every truncation, all reserves/fields and signature coverage.
 for(size_t size=0;size<valid.size();++size){Widok v;CHECK(parsuj({valid.data(),size},v)!=Stan::Ok);CHECK(v.liczba()==0);}
 for(size_t off=0;off<valid.size();++off){auto x=valid;x[off]^=1;Bufor c=buf(x);auto z=rozstrzygnij(&c,1,trust,actual);CHECK(z.stan!=Stan::Uwierzytelniona);invariant(z);}
 for(size_t size:{size_t(0),size_t(639),size_t(2561),SIZE_MAX}){Widok v;CHECK(parsuj({nullptr,size},v)!=Stan::Ok);}
 {auto x=valid;x.push_back(0);Widok v;CHECK(parsuj(buf(x),v)!=Stan::Ok);x=valid;x.insert(x.end(),valid.begin(),valid.end());CHECK(parsuj(buf(x),v)!=Stan::Ok);}
 {auto x=valid;x[18]=0;Widok v;CHECK(parsuj(buf(x),v)!=Stan::Ok);x[18]=17;CHECK(parsuj(buf(x),v)!=Stan::Ok);}
 {auto x=maximum;x.insert(x.end()-256,128,0);x[18]=17;size_t len=x.size();for(int i=0;i<4;++i)x[12+i]=uint8_t(len>>(8*i));auto* e=x.data()+256+16*128;std::memcpy(e,e-128,128);e[15]=17;e[32]^=1;Widok v;CHECK(parsuj(buf(x),v)!=Stan::Ok);}
 // Explicit parser negative invariants: unsorted/dup ComponentId, dup ImageId, zero IDs, reserved, unsupported enums, image size bounds.
 {auto x=valid;std::array<uint8_t,128> tmp;std::memcpy(tmp.data(),x.data()+256,128);std::memcpy(x.data()+256,x.data()+384,128);std::memcpy(x.data()+384,tmp.data(),128);Widok v;CHECK(parsuj(buf(x),v)==Stan::ZlyFormat);}
 {auto x=valid;std::memcpy(x.data()+384,x.data()+256,16);Widok v;CHECK(parsuj(buf(x),v)==Stan::ZlyFormat);}
 {auto x=valid;std::memcpy(x.data()+384+24,x.data()+256+24,40);Widok v;CHECK(parsuj(buf(x),v)==Stan::ZlyFormat);}
 for(size_t off:{size_t(32),size_t(64),size_t(96)}){auto x=valid;std::memset(x.data()+off,0,32);Widok v;CHECK(parsuj(buf(x),v)==Stan::ZlyFormat);}
 {auto x=valid;std::memset(x.data()+136,0,8);Widok v;CHECK(parsuj(buf(x),v)==Stan::ZlyFormat);}
 {auto x=valid;std::memset(x.data()+256,0,16);Widok v;CHECK(parsuj(buf(x),v)==Stan::ZlyFormat);}
 {auto x=valid;x[152]=1;Widok v;CHECK(parsuj(buf(x),v)==Stan::ZlyFormat);}
 {auto x=valid;x[256+68]=1;Widok v;CHECK(parsuj(buf(x),v)==Stan::ZlyFormat);}
 {auto x=valid;x[144]=3;Widok v;CHECK(parsuj(buf(x),v)==Stan::Nieobslugiwane);}
 {auto x=valid;x[256+16]=3;Widok v;CHECK(parsuj(buf(x),v)==Stan::Nieobslugiwane);}
 {auto x=valid;x[256+20]=2;Widok v;CHECK(parsuj(buf(x),v)==Stan::Nieobslugiwane);}
 {auto x=valid;x[256+64]=2;Widok v;CHECK(parsuj(buf(x),v)==Stan::Nieobslugiwane);}
 {auto x=valid;uint64_t badsz=159;std::memcpy(x.data()+256+24,&badsz,8);Widok v;CHECK(parsuj(buf(x),v)==Stan::ZlyFormat);}
 {auto x=valid;uint64_t badsz=59;std::memcpy(x.data()+384+24,&badsz,8);Widok v;CHECK(parsuj(buf(x),v)==Stan::ZlyFormat);}
 {auto x=valid;uint64_t badsz=128ULL*1024*1024+1;std::memcpy(x.data()+256+24,&badsz,8);Widok v;CHECK(parsuj(buf(x),v)==Stan::ZlyFormat);}
 // Cross-protocol signature misuse + signature representative >= N.
 for(const char* name:{"sig-no-domain","sig-release-domain","sig-bur-release","sig-ota-manifest"}){
  auto x=read(dir+"/"+name+".bin");Bufor c=buf(x);auto z=rozstrzygnij(&c,1,trust,actual);CHECK(z.stan==Stan::NiezgodnyPodpis);invariant(z);
 }
 {auto x=valid;std::fill(x.end()-256,x.end(),0xff);Bufor c=buf(x);auto z=rozstrzygnij(&c,1,trust,actual);CHECK(z.stan==Stan::NiezgodnyPodpis);invariant(z);
  std::array<Bufor,2> mix{{one,c}};auto m=rozstrzygnij(mix.data(),2,trust,actual);CHECK(m.stan==Stan::Uwierzytelniona&&(m.diagnostyka&(uint64_t(1)<<uint32_t(Stan::NiezgodnyPodpis))));invariant(m);}
 // Full actual properties, not inferred from metadata.
 auto no=rozstrzygnij(&one,1,trust,{&b,62,2});CHECK(no.stan==Stan::NiezgodnyObraz);invariant(no);
 no=rozstrzygnij(&one,1,trust,{&b,61,1});CHECK(no.stan==Stan::NiezgodnyObraz);invariant(no);
 auto badimage=b;badimage.rozmiar++;no=rozstrzygnij(&one,1,trust,{&badimage,62,1});CHECK(no.stan==Stan::NiezgodnyObraz);badimage=b;badimage.sha256[0]^=1;no=rozstrzygnij(&one,1,trust,{&badimage,62,1});CHECK(no.stan==Stan::NiezgodnyObraz);
 badimage=b;badimage.stan=TozsamoscObrazu::BLAD_SKROTU;no=rozstrzygnij(&one,1,trust,{&badimage,62,1});CHECK(no.stan==Stan::BrakObrazu);invariant(no);
 for(auto* doc:{&channel,&role,&next}){Bufor c=buf(*doc);auto z=rozstrzygnij(&c,1,trust,actual);CHECK(z.stan==Stan::Uwierzytelniona);CHECK(z.tozsamosc.kanal==(doc==&channel?2U:0U));CHECK(z.tozsamosc.rola_deklarowana==(doc==&role?1U:0U));}
 auto worker=image(view,1);CHECK(rozstrzygnij(&one,1,trust,{&worker,62,1}).stan==Stan::Uwierzytelniona);
 auto wrongfmt=b;wrongfmt.format_bur=1;CHECK(rozstrzygnij(&one,1,trust,{&wrongfmt,62,1}).stan==Stan::NiezgodnyObraz);
 auto badv2=worker;badv2.format_bur=2;CHECK(rozstrzygnij(&one,1,trust,{&badv2,62,1}).stan==Stan::BrakObrazu);
 Widok rv;CHECK(parsuj(buf(real),rv)==Stan::Ok);auto realimg=image(rv);auto realbuf=buf(real);CHECK(rozstrzygnij(&realbuf,1,trust,{&realimg,62,1}).stan==Stan::Uwierzytelniona);
 realimg=image(rv,1);CHECK(rozstrzygnij(&realbuf,1,trust,{&realimg,62,1}).stan==Stan::Uwierzytelniona);
 // Empty config, unknown key on non-empty config, exact scopes for ALL components, wrong product, two authorized products conflict.
 Zaufanie empty;CHECK(waliduj({},empty)==Stan::Ok);no=rozstrzygnij(&one,1,empty,actual);CHECK(no.stan==Stan::NieznanyKlucz&&no.rsa==0);invariant(no);
 {auto uk=valid;uk[96]^=1;Bufor ukb=buf(uk);no=rozstrzygnij(&ukb,1,trust,actual);CHECK(no.stan==Stan::NieznanyKlucz&&no.rsa==0);invariant(no);}
 Zaufanie partial;CHECK(waliduj({&key,1,auth.data(),1,1},partial)==Stan::Ok);no=rozstrzygnij(&one,1,partial,actual);CHECK(no.stan==Stan::BrakZakresu&&no.rsa==0);invariant(no);
 auto wp=buf(wrong);CHECK(rozstrzygnij(&wp,1,trust,actual).stan==Stan::BrakZakresu);
 {Widok wv;CHECK(parsuj(wp,wv)==Stan::Ok);auto wsc=scopes(wv);std::array<Zakres,4> both{auth[0],auth[1],wsc[0],wsc[1]};
  Zaufanie twoprod;CHECK(waliduj({&key,1,both.data(),4,37},twoprod)==Stan::Ok);
  std::array<Bufor,2> conflict{{one,wp}};
  for(int order=0;order<2;++order){no=rozstrzygnij(conflict.data(),2,twoprod,actual);CHECK(no.stan==Stan::Niejednoznaczna);invariant(no);std::swap(conflict[0],conflict[1]);}}
 auto all=scopes(maxview);Zaufanie maxtrust;CHECK(waliduj({&key,1,all.data(),16,37},maxtrust)==Stan::Ok);auto maxbuf=buf(maximum);
 for(size_t i=0;i<16;++i){auto img=image(maxview,i);auto z=rozstrzygnij(&maxbuf,1,maxtrust,{&img,62,1});CHECK(z.stan==Stan::Uwierzytelniona);CHECK(!std::memcmp(z.tozsamosc.wydanie,expected_maximum_release,32));invariant(z);}
 // Trust validation, including canonical N/E separation from legacy release.
 Zaufanie invalid;
 auto validate_bad=[&](Konfiguracja c){CHECK(waliduj(c,invalid)!=Stan::Ok);CHECK(!invalid.poprawne());CHECK(T::live==0);};
 auto dupkeys=std::vector<KluczZaufany>{key,key};validate_bad({dupkeys.data(),2,nullptr,0,1});
 auto dupscopes=auth;dupscopes[1]=dupscopes[0];validate_bad({&key,1,dupscopes.data(),2,1});
 auto missing=auth;missing[0].klucz[0]^=1;validate_bad({&key,1,missing.data(),1,1});
 validate_bad({&key,17,nullptr,0,1});validate_bad({nullptr,1,nullptr,0,1});validate_bad({&key,1,auth.data(),33,1});
 auto invalidkey=key;invalidkey.publiczny.e[2]=3;validate_bad({&invalidkey,1,nullptr,0,1});invalidkey=key;invalidkey.publiczny.n[0]=0;validate_bad({&invalidkey,1,nullptr,0,1});invalidkey=key;invalidkey.publiczny.n[255]&=0xfe;validate_bad({&invalidkey,1,nullptr,0,1});invalidkey=key;invalidkey.id[0]^=1;validate_bad({&invalidkey,1,nullptr,0,1});
 invalidkey=key;invalidkey.publiczny.algorytm=2;validate_bad({&invalidkey,1,nullptr,0,1});invalidkey=key;invalidkey.publiczny.kodowanie=2;validate_bad({&invalidkey,1,nullptr,0,1});
 {auto conflictkey=key;conflictkey.publiczny.n[1]^=1;std::array<KluczZaufany,2> ck{key,conflictkey};validate_bad({ck.data(),2,nullptr,0,1});}
 validate_bad({nullptr,0,auth.data(),1,1});
 {auto z=auth[0];std::memset(z.wydawca,0,32);validate_bad({&key,1,&z,1,1});z=auth[0];std::memset(z.produkt,0,32);validate_bad({&key,1,&z,1,1});z=auth[0];std::memset(z.klucz,0,32);validate_bad({&key,1,&z,1,1});z=auth[0];std::memset(z.komponent,0,16);validate_bad({&key,1,&z,1,1});}
 auto releasekey=key;std::memcpy(releasekey.publiczny.n,AKTUALIZACJA_KLUCZ_N,256);CHECK(identyfikator_klucza(releasekey.publiczny,releasekey.id)==Stan::Ok);validate_bad({&releasekey,1,nullptr,0,1});
 // Zero candidates and unvalidated trust config.
 no=rozstrzygnij(nullptr,0,trust,actual);CHECK(no.stan==Stan::BrakDokumentu&&no.rsa==0&&no.unikalne==0);invariant(no);
 no=rozstrzygnij(&one,1,invalid,actual);CHECK(no.stan==Stan::ZlaKonfiguracja&&no.rsa==0);invariant(no);
 // Candidate permutations and diagnostics, no hidden document claims.
 auto bad=valid;std::fill(bad.end()-256,bad.end(),0);Bufor badbuf=buf(bad);
 std::array<Bufor,5> candidates{{one,one,one,one,one}};
 r=rozstrzygnij(candidates.data(),4,trust,actual);CHECK(r.stan==Stan::Uwierzytelniona&&r.unikalne==1&&r.rsa==1);
 no=rozstrzygnij(candidates.data(),5,trust,actual);CHECK(no.stan==Stan::Limit);invariant(no);
 no=rozstrzygnij(nullptr,1,trust,actual);CHECK(no.stan==Stan::ZlyArgument);invariant(no);
 auto nextbuf=buf(next);std::array<Bufor,2> pair{{one,nextbuf}};
 for(int order=0;order<2;++order){no=rozstrzygnij(pair.data(),2,trust,actual);CHECK(no.stan==Stan::Niejednoznaczna);invariant(no);std::swap(pair[0],pair[1]);}
 pair={one,badbuf};uint64_t diag=0;
 for(int order=0;order<2;++order){r=rozstrzygnij(pair.data(),2,trust,actual);CHECK(r.stan==Stan::Uwierzytelniona);CHECK(r.diagnostyka&(uint64_t(1)<<uint32_t(Stan::NiezgodnyPodpis)));if(order)CHECK(r.diagnostyka==diag);diag=r.diagnostyka;std::swap(pair[0],pair[1]);}
 candidates={one,nextbuf,buf(channel),buf(role),one};no=rozstrzygnij(candidates.data(),4,trust,actual);CHECK(no.stan==Stan::Niejednoznaczna&&no.rsa==4);invariant(no);
 // Publish host-only full results for comparison with independent Python oracle.
 {std::ofstream f(dir+"/full-results.json");f<<"{";bool first=true;
  auto hex=[](const uint8_t* p,size_t n){std::string value;const char* h="0123456789abcdef";for(size_t i=0;i<n;++i){value+=h[p[i]>>4];value+=h[p[i]&15];}return value;};
  for(const char* name:{"valid","maximum","next","channel","role","real"}){
   auto data=read(dir+"/"+name+".bin");Widok doc;CHECK(parsuj(buf(data),doc)==Stan::Ok);auto img=image(doc);auto bb=buf(data);const auto result=rozstrzygnij(&bb,1,maxtrust,{&img,62,1});CHECK(result.stan==Stan::Uwierzytelniona);const auto& a=result.tozsamosc;
   if(!first)f<<",";first=false;
   f<<'"'<<name<<"\":{\"publisher\":\""<<hex(a.wydawca,32)<<"\",\"product_local\":\""<<hex(a.produkt,32)<<"\",\"component\":\""<<hex(a.komponent,16)<<"\",\"authorized_key\":\""<<hex(a.klucz,32)<<"\",\"release_id\":\""<<hex(a.wydanie,32)<<"\",\"epoch\":"<<a.epoka<<",\"sequence\":"<<a.sekwencja<<",\"channel\":"<<a.kanal<<",\"role_hint\":"<<a.rola_deklarowana<<",\"trust_revision\":"<<a.rewizja_zaufania<<"}";
  }f<<"}\n";
 }
 // Every actual Mbed allocation and every checked operation: fail exactly once.
 T::reset();CHECK(waliduj({&key,1,auth.data(),2,37},invalid)==Stan::Ok);auto validation_allocs=T::allocations;auto validation_ops=T::operation;
 size_t fault_checks=0;
 for(size_t fail=1;fail<=validation_allocs;++fail){T::reset();T::fail_at=fail;CHECK(waliduj({&key,1,auth.data(),2,37},invalid)==Stan::BrakPamieci);CHECK(!invalid.poprawne());CHECK(T::live==0);++fault_checks;}
 for(unsigned fail=1;fail<=validation_ops;++fail){T::reset();T::operation_fail=fail;CHECK(waliduj({&key,1,auth.data(),2,37},invalid)!=Stan::Ok);CHECK(!invalid.poprawne());CHECK(T::live==0);++fault_checks;}
 T::reset();r=rozstrzygnij(&one,1,trust,actual);CHECK(r.stan==Stan::Uwierzytelniona);size_t allocs=T::allocations,ops=T::operation,peak=T::peak;
 for(size_t fail=1;fail<=allocs;++fail){T::reset();T::fail_at=fail;no=rozstrzygnij(&one,1,trust,actual);CHECK(no.stan==Stan::BrakPamieci);invariant(no);++fault_checks;}
 for(unsigned fail=1;fail<=ops;++fail){T::reset();T::operation_fail=fail;no=rozstrzygnij(&one,1,trust,actual);CHECK(no.stan==Stan::CryptoBlad||no.stan==Stan::CryptoNiedostepne);invariant(no);++fault_checks;}
 // One unresolved candidate must suppress a different successful candidate, in BOTH [indeterminate,valid] and [valid,indeterminate] orders.
 pair={one,nextbuf};
 for(int order=0;order<2;++order){
  T::reset();T::fail_at=1;no=rozstrzygnij(pair.data(),2,trust,actual);CHECK(no.stan==Stan::BrakPamieci);invariant(no);
  T::reset();T::fail_at=allocs+1;no=rozstrzygnij(pair.data(),2,trust,actual);CHECK(no.stan==Stan::BrakPamieci);invariant(no);
  T::reset();T::operation_fail=8;no=rozstrzygnij(pair.data(),2,trust,actual);CHECK(no.stan==Stan::CryptoBlad||no.stan==Stan::CryptoNiedostepne);invariant(no);
  T::reset();T::operation_fail=ops+1;no=rozstrzygnij(pair.data(),2,trust,actual);CHECK(no.stan==Stan::CryptoBlad||no.stan==Stan::CryptoNiedostepne);invariant(no);
  std::swap(pair[0],pair[1]);
 }
 // Nested synchronous resolver at real bignum yield points: distinct ownership.
 T::reset();const auto before=valid;bool invoked=false;
 nested=[&]{invoked=true;auto z=rozstrzygnij(&nextbuf,1,trust,actual);CHECK(z.stan==Stan::Uwierzytelniona);};T::yield_hook=yield_nested;
 r=rozstrzygnij(&one,1,trust,actual);CHECK(invoked&&T::yields>0&&r.stan==Stan::Uwierzytelniona&&valid==before);invariant(r);
 std::cout<<"PASS actual C++ identity: checks="<<checks<<" allocation/crypto faults="<<fault_checks<<" validation_allocations="<<validation_allocs<<" resolve_allocations="<<allocs<<" peak_heap="<<peak<<" zero_outstanding="<<T::live<<"\n";
 // Warm-up + 1000 samples per operation, actual C++ + vendored crypto.
#ifndef BENCH_ENV_LABEL
#define BENCH_ENV_LABEL "host GCC13 -O1 ASan/UBSan/LSan, not guest or hardware"
#endif
#ifndef BENCH_OUT_NAME
#define BENCH_OUT_NAME "benchmark.json"
#endif
 std::ofstream measurements(dir+"/"+BENCH_OUT_NAME);measurements<<"{\"environment\":\"" BENCH_ENV_LABEL "\",\"warmup\":100,\"samples\":1000,\"operations\":{\n";
 auto bench=[&](const char* name,const std::function<void()>& fn,bool last=false){std::vector<uint64_t> times;size_t maxheap=0,maxalloc=0;
  for(size_t i=0;i<1100;++i){T::reset();auto begin=std::chrono::steady_clock::now();fn();auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count();CHECK(T::live==0);if(i>=100){times.push_back(ns);maxheap=std::max(maxheap,T::peak);maxalloc=std::max(maxalloc,T::allocations);}}
  std::sort(times.begin(),times.end());measurements<<'"'<<name<<"\":{\"median_ns\":"<<(times[499]+times[500])/2.0<<",\"p95_ns\":"<<times[949]<<",\"p99_ns\":"<<times[989]<<",\"max_ns\":"<<times.back()<<",\"peak_heap_bytes\":"<<maxheap<<",\"allocations\":"<<maxalloc<<"}"<<(last?"\n":",\n");};
 bench("parse",[&]{Widok v;CHECK(parsuj(buf(maximum),v)==Stan::Ok);});
 bench("metadata_sha256",[&]{CHECK(skrot_dokumentu(maxview,false,digest)==Stan::Ok);});
 bench("lookup_scope",[&]{const KluczZaufany* k=nullptr;CHECK(autoryzuj(maxview,maxtrust,k)==Stan::Ok);});
 bench("rsa_verify_cleanup",[&]{CHECK(weryfikuj(view,key)==Stan::Ok);});
 bench("image_match",[&]{Wpis e;CHECK(dopasuj(view,actual,e)==Stan::Ok);});
 bench("single_resolve",[&]{CHECK(rozstrzygnij(&one,1,trust,actual).stan==Stan::Uwierzytelniona);});
 bench("max_resolve",[&]{CHECK(rozstrzygnij(candidates.data(),4,trust,actual).stan==Stan::Niejednoznaczna);});
 bench("invalid_signature_cleanup",[&]{CHECK(rozstrzygnij(&badbuf,1,trust,actual).stan==Stan::NiezgodnyPodpis);});
 bench("oom_cleanup",[&]{T::fail_at=3;CHECK(rozstrzygnij(&one,1,trust,actual).stan==Stan::BrakPamieci);},true);
 measurements<<"}}\n";
}
