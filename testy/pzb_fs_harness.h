#pragma once
// Production BWS authorization (jadro/bws/syscalls.cpp) + native PSF on a RAM disk:
// ordinary processes must not modify trusted system executables, and a replaced
// executable must never run with privileged rights. Guest pointers are host pointers.
#include "../jadro/bws/syscalls.cpp"
#include "../jadro/fs/tozsamosc_systemowa.h"
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
proces_t tablica_procesow[MAKS_PROCESOW]{};
void* kmalloc(size_t n) {return std::malloc(n);}
void kfree(void* p) {std::free(p);}
void wypisz_log(const char*) {}
bool instalator_tryb() {return false;}
bool pobierz_czas_rtc_bezpiecznie(czas_rtc*) {return false;}
bool blokowy_zapis_instalatora() {return false;}
bool skopiuj_string_z_uzytkownika(char* dst,const char* src,size_t n) {if(std::strlen(src)>=n)return false;std::strcpy(dst,src);return true;}
bool skopiuj_z_przestrzeni_uzytkownika(void* dst,const void* src,size_t n) {memcpy(dst,src,n);return true;}
bool skopiuj_do_przestrzeni_uzytkownika(void* dst,const void* src,size_t size) {memcpy(dst,src,size);return true;}
bool czy_bezpieczny_zakres_uzytkownika_do_zapisu(void* p,size_t) {return p!=nullptr;}
bool czy_bezpieczny_zakres_uzytkownika_do_odczytu(const void* p,size_t) {return p!=nullptr;}
bool bws_vmm_sprawdz_zakres_uzytkownika(const void*,size_t,bool) {return true;}
bool scheduler_dodaj_zdarzenie(int,const bws_zdarzenie*) {return true;}
// syscalls.cpp liczy I/O plikow procesu (rozliczanie_io.h, BWS 106); -O0 nie usuwa wywolania.
extern "C" uint64_t scheduler_generacja_procesu(int pid){return pid>0?1:0;}
uint64_t scheduler_pobierz_tick() {return 1;}
extern "C" void bws_powiadom_zmiane_pliku(const char*,uint32_t) {}
// ---- loader stubs: record what the syscall would hand to the real loader
struct Launch {int calls=0;std::string path;uint8_t level=0;uint64_t rights=0;bool require_identity=false;};
static Launch launch;
static bool launch_result=true;
extern "C" bool bws_uruchom_program_z_pliku(const char* p,uint8_t l,uint64_t r,bool){launch={launch.calls+1,p,l,r,false};return launch_result;}
extern "C" bool bws_uruchom_program_z_pliku_z_argumentem(const char* p,uint8_t l,uint64_t r,bool,const char*){launch={launch.calls+1,p,l,r,false};return launch_result;}
extern "C" bool bws_uruchom_program_wbudowany(const char* p,uint8_t l,uint64_t r,bool,const char*){launch={launch.calls+1,p,l,r,true};return launch_result;}
extern "C" int loader_przekaz_argument_uruchomionemu(const char*,const char*) {return 0;}
extern "C" uint8_t loader_ostatni_blad(void) {return 0;}
static PakietManifest g_manifest;static bool g_has_manifest=false;
extern "C" bool pakiet_wczytaj_manifest(const char*,PakietManifest* m) {if(g_has_manifest)*m=g_manifest;return g_has_manifest;}
static unsigned checks=0;
#define CHECK(x) do {++checks;if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);abort();}}while(0)
static bool exists(const char* p) {psf_metadane m{};return pobierz_metadane_tworu(p,&m);}
static std::string content(const char* p) {uint32_t n=rozmiar_pliku(p);std::string s(n,'\0');uint32_t got=0;if(n)czytaj_fragment_pliku(p,0,s.data(),n,&got);return s;}
static const char GOOD[]="TRUSTED-BYTES";
static const char EVIL[]="EVIL-REPLACEMENT-BYTES";
static uint64_t write_all(proces_t& p,const char* path,const char* data){return bws_zapisz_plik(p,(uint64_t)path,(uint64_t)data,strlen(data));}
static uint64_t launch_path(proces_t& p,const char* path) {return bws_uruchom(p,(uint64_t)path,0);}

#ifndef BURSZTYN_PZB_ZEGAR
bool hpet_dostepny(){return false;}
uint64_t czas_monotoniczny_ns(){return 0;}
#endif
