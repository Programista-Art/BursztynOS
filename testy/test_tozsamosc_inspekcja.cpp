// Actual BWS117 handler; only user memory and scheduler are fixture boundaries.
#include "../jadro/bws/syscalls.cpp"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <chrono>
#include <vector>
proces_t tablica_procesow[MAKS_PROCESOW]{};
static uint64_t generations[MAKS_PROCESOW]{};
extern "C" uint64_t scheduler_generacja_procesu(int pid){return pid>0&&pid<MAKS_PROCESOW?generations[pid]:0;}
static uintptr_t memory_begin=0,memory_end=0;
static uintptr_t write_end=UINTPTR_MAX;
static bool readable=true,writable=true,copy_in=true,copy_out=true;
static unsigned reads=0,writes=0,walks=0;
static bool range(const void* p,size_t n){auto a=reinterpret_cast<uintptr_t>(p);return a>=memory_begin&&a<=memory_end&&n<=memory_end-a;}
bool czy_bezpieczny_zakres_uzytkownika_do_odczytu(const void* p,size_t n){return range(p,n);}
bool czy_bezpieczny_zakres_uzytkownika_do_zapisu(void* p,size_t n){return range(p,n)&&uintptr_t(p)<=write_end&&n<=write_end-uintptr_t(p);}
extern "C" bool bws_vmm_sprawdz_zakres_uzytkownika(const void* p,size_t n,bool write){++walks;return range(p,n)&&(write?(writable&&uintptr_t(p)<=write_end&&n<=write_end-uintptr_t(p)):readable);}
bool skopiuj_z_przestrzeni_uzytkownika(void* d,const void* s,size_t n){++reads;if(!copy_in)return false;assert(range(s,n));memcpy(d,s,n);return true;}
bool skopiuj_do_przestrzeni_uzytkownika(void* d,const void* s,size_t n){++writes;if(!copy_out)return false;assert(range(d,n));memcpy(d,s,n);return true;}
int main(){
 using namespace TozsamoscObrazu;
 proces_t caller{};caller.pid=1;caller.poziom_zaufania=3;caller.uprawnienia=PRAWO_INSPEKCJA_BEZPIECZENSTWA;
 tablica_procesow[2].pid=2;tablica_procesow[2].stan=PROCES_GOTOWY;generations[2]=9;
 Obraz image{};image.stan=USTALONA;image.algorytm=SHA256;image.rozmiar=4097;image.sha256[0]=0xab;image.sha256[31]=0xef;image.format_bur=2;
 tabela.zapisz(2,9,image);
 Inspekcja q{};
 auto reset=[&](){q={1,sizeof q,2,0,9,{}};memory_begin=uintptr_t(&q);memory_end=memory_begin+sizeof q;};
 auto call=[&](uint64_t size=sizeof(Inspekcja),uint64_t version=1,uint64_t flags=0){return bws_tozsamosc_obrazu(caller,uint64_t(&q),size,version,flags);};
 reset();assert(call()==OK);assert(!memcmp(&q.obraz,&image,sizeof image));
 assert(q.pid==2&&q.generacja==9&&q.obraz.produkt==BRAK_UWIERZYTELNIONEGO_PRODUKTU&&q.obraz.rola==BRAK_ROLI);
 reset();const auto pristine=q;const auto before=reads+walks;
 caller.uprawnienia=0;assert(call()==BRAK_UPRAWNIEN&&reads+walks==before);caller.uprawnienia=PRAWO_INSPEKCJA_BEZPIECZENSTWA;
 caller.poziom_zaufania=4;assert(call()==BRAK_UPRAWNIEN);caller.poziom_zaufania=3;
 assert(call(sizeof q,3)==ZLA_WERSJA);assert(call(sizeof q,2)==ZLY_BUFOR);assert(call(sizeof q,1,1)==ZLY_ARGUMENT);
 for(uint64_t n:std::initializer_list<uint64_t>{0ULL,1ULL,uint64_t(sizeof(q)-1),uint64_t(sizeof(q)+1),UINT64_MAX})assert(call(n)==ZLY_BUFOR);
 for(uint64_t p:std::initializer_list<uint64_t>{0ULL,1ULL,0x100000ULL,0xffff800000000000ULL,0x800000000000ULL,UINT64_MAX})assert(bws_tozsamosc_obrazu(caller,p,sizeof q,1,0)==ZLY_BUFOR);
 memory_end--;assert(call()==ZLY_BUFOR);memory_end++;
 write_end=memory_end-1;const auto before_write=writes;assert(call()==ZLY_BUFOR&&writes==before_write);write_end=UINTPTR_MAX;
 readable=false;assert(call()==ZLY_BUFOR);readable=true;writable=false;assert(call()==ZLY_BUFOR);writable=true;
 copy_in=false;assert(call()==ZLY_BUFOR);copy_in=true;
 assert(!memcmp(&q,&pristine,sizeof q));
 q.wersja=2;assert(call()==ZLA_WERSJA);reset();q.rozmiar--;assert(call()==ZLA_WERSJA);reset();
 q.pid=0;assert(call()==ZLY_ARGUMENT);reset();q.pid=16;assert(call()==ZLY_ARGUMENT);reset();q.generacja=0;assert(call()==ZLY_ARGUMENT);reset();q.rezerwa=1;assert(call()==ZLY_ARGUMENT);reset();
 q.obraz.sha256[31]=1;assert(call()==ZLY_ARGUMENT);reset();
 q.generacja=8;assert(call()==NIEAKTUALNE);reset();
 for(int state:{PROCES_PUSTY,PROCES_ZABLOKOWANY,PROCES_KONCZACY}){tablica_procesow[2].stan=state;assert(call()==BRAK_CELU);}
 tablica_procesow[2].stan=PROCES_GOTOWY;generations[2]=10;assert(call()==NIEAKTUALNE);q.generacja=10;assert(call()==BRAK_CELU);generations[2]=9;reset();
 copy_out=false;assert(call()==ZLY_BUFOR);copy_out=true;assert(!memcmp(&q,&pristine,sizeof q));
 tabela.usun(2);assert(call()==BRAK_CELU);tabela.zapisz(2,9,image);assert(call()==OK);
 char digest[65];szesnastkowo(q.obraz,digest,sizeof digest);assert(strlen(digest)==64&&digest[0]=='a'&&digest[1]=='b'&&digest[62]=='e'&&digest[63]=='f');
 image.stan=BLAD_SKROTU;szesnastkowo(image,digest,sizeof digest);assert(!digest[0]);
 // Read-only handler leaves all existing rights and process state unchanged.
 assert(caller.uprawnienia==PRAWO_INSPEKCJA_BEZPIECZENSTWA&&caller.poziom_zaufania==3);
 assert(tablica_procesow[2].stan==PROCES_GOTOWY);
#ifdef BURSZTYN_BENCH_TOZSAMOSC
 std::vector<uint64_t> times;
 for(unsigned i=0;i<288;++i){auto start=std::chrono::steady_clock::now();for(unsigned j=0;j<128;++j){reset();assert(call()==OK);}auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count()/128;if(i>=32)times.push_back(ns);}
 std::sort(times.begin(),times.end());printf("{\"inspection-host\":{\"n\":256,\"warmup\":32,\"batch\":128,\"min\":%lu,\"median\":%.1f,\"p95\":%lu,\"p99\":%lu,\"max\":%lu}}\n",times[0],(double(times[127])+times[128])/2,times[243],times[253],times.back());
#else
 puts("PASS: actual BWS117 authorization, full range R/W, versions/sizes, zeroed request, PID/generation, lifecycle and read-only state");
#endif
}
