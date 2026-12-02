#pragma once
// Wspolna, tylko odczytowa tozsamosc bajtow BUR. Nie nadaje praw ani ProductId.
#include <stdint.h>
#include <stddef.h>
namespace TozsamoscObrazu {
enum Stan : uint32_t { NIEUSTALONA=0, USTALONA=1, BLAD_SKROTU=2 };
enum Algorytm : uint32_t { BRAK_ALGORYTMU=0, SHA256=1 };
enum Pochodzenie : uint32_t { NIEZNANE=0, ZAKRES_SYSTEMOWY=1, POZA_ZAKRESEM_SYSTEMOWYM=2 };
enum Podpis : uint32_t { NIE_SPRAWDZANO=0, RELEASE_POPRAWNY=1, PODPIS_BRAK_PLIKU=2, PODPIS_BLAD_ODCZYTU=3, PODPIS_ZLY_ROZMIAR=4, PODPIS_NIEZGODNY=5, PODPIS_BRAK_CRYPTO=6 };
enum Systemowa : uint32_t { NIE_POTWIERDZONO=0, WBUDOWANY_SKROT=1, RELEASE_LOADER=2 };
enum Rola : uint32_t { BRAK_ROLI=0, KOMPONENT_WBUDOWANY=1, TARCZA_DOKLADNY_OBRAZ=2 };
enum Produkt : uint32_t { BRAK_UWIERZYTELNIONEGO_PRODUKTU=0 };
struct Obraz {
    uint32_t stan,algorytm;
    uint64_t rozmiar;
    uint8_t sha256[32];
    uint32_t format_bur,pochodzenie,podpis,systemowa,rola,produkt;
};
static_assert(sizeof(Obraz)==72 && offsetof(Obraz,sha256)==16,"ABI tozsamosci obrazu");
// BWS 117: arg1=bufor wejscia/wyjscia, arg2=dokladny rozmiar,
// arg3=wersja 1, arg4=0. Wejscie: wersja,rozmiar,pid,rezerwa=0,generacja;
// obraz musi byc wyzerowany. Sukces zwraca te same PID/generacje i sidecar.
constexpr uint32_t WERSJA=1;
struct Inspekcja {
    uint32_t wersja,rozmiar,pid,rezerwa;
    uint64_t generacja;
    Obraz obraz;
};
static_assert(sizeof(Inspekcja)==96 && offsetof(Inspekcja,obraz)==24,"ABI BWS 117 v1");
enum Wynik : uint64_t { OK=1,BRAK_UPRAWNIEN=2,ZLY_BUFOR=3,ZLA_WERSJA=4,
    BRAK_CELU=5,NIEAKTUALNE=6,ZLY_ARGUMENT=7 };
inline void szesnastkowo_bajty(const uint8_t* dane,size_t len,char* out,size_t cap) {
    if(!out||!cap)return;
    out[0]=0;if(!dane||!len||cap<len*2+1)return;
    constexpr char cyfry[]="0123456789abcdef";
    for(size_t i=0;i<len;++i){out[2*i]=cyfry[dane[i]>>4];out[2*i+1]=cyfry[dane[i]&15];}
    out[len*2]=0;
}
inline void szesnastkowo(const Obraz& o,char* out,size_t n) {
    if(!out||!n)return;
    out[0]=0;if(n<65||o.stan!=USTALONA||o.algorytm!=SHA256)return;
    szesnastkowo_bajty(o.sha256,32,out,n);
}

// BWS 117 v2 (320 B): rozszerzenie tylko do odczytu o uwierzytelniona tozsamosc produktu (B08).
// Zachowuje dokladny uklad v1 (96 B) w prefiksie; pole Obraz.produkt pozostaje 0.
constexpr uint32_t WERSJA_V2=2;
enum IdentityStatus : uint32_t {
    ID_BRAK_DOKUMENTU=0, ID_UWIERZYTELNIONA=1, ID_ZLY_FORMAT=2, ID_NIEZGODNY_OBRAZ=3,
    ID_NIEZNANY_KLUCZ=4, ID_BRAK_UPOWAZNIENIA=5, ID_NIEZGODNOSC_PODPISU=6, ID_BLAD_CRYPTO=7,
    ID_NIEJEDNOZNACZNA=8, ID_LIMIT_OOM_IO=9, ID_NIEDOSTEPNY_IMAGE_ID=10, ID_NIEOBSLUGIWANE=11
};
enum SignatureStatus : uint32_t {
    SIG_NIE_SPRAWDZONO=0, SIG_POPRAWNY=1, SIG_NIEZGODNY=2, SIG_BLAD_CRYPTO=3
};
enum AuthorityStatus : uint32_t {
    AUTH_BRAK=0, AUTH_UPOWAZNIONY=1, AUTH_NIEZNANY_KLUCZ=2, AUTH_BRAK_ZAKRESU=3
};
enum DiscoveryStatus : uint32_t {
    DISC_BRAK=0, DISC_DETACHED=1, DISC_BROKER=2
};
struct ProduktV2 {
    uint32_t identity_status;
    uint32_t signature_status;
    uint32_t authority_status;
    uint32_t role_hint;              // Deklaracja wydawcy; nigdy nie nadaje roli ani PZB
    uint8_t  publisher_id[32];
    uint8_t  product_local_id[32];
    uint8_t  release_id[32];
    uint8_t  signing_key_id[32];
    uint8_t  component_id[16];
    uint64_t epoch;
    uint64_t sequence;
    uint32_t channel;
    uint32_t rezerwa2;
    uint64_t trust_build_revision;   // Diagnostyka; 0 poza ID_UWIERZYTELNIONA
    uint32_t discovery_status;
    uint32_t document_bytes;         // 0 albo zaakceptowany rozmiar 640..2560
    uint8_t  rezerwa3[24];
};
static_assert(sizeof(ProduktV2)==224,"Ogon BWS 117 v2 musi miec 224 B");
struct InspekcjaV2 {
    uint32_t wersja,rozmiar,pid,rezerwa;
    uint64_t generacja;
    Obraz obraz;
    ProduktV2 produkt;
};
static_assert(sizeof(InspekcjaV2)==320,"ABI BWS 117 v2 musi miec dokladnie 320 B");
static_assert(offsetof(InspekcjaV2,obraz)==24,"ABI v2 obraz offset");
static_assert(offsetof(InspekcjaV2,produkt)==96,"ABI v2 produkt offset");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,identity_status)==96,"ABI v2 identity_status");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,signature_status)==100,"ABI v2 signature_status");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,authority_status)==104,"ABI v2 authority_status");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,role_hint)==108,"ABI v2 role_hint");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,publisher_id)==112,"ABI v2 publisher_id");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,product_local_id)==144,"ABI v2 product_local_id");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,release_id)==176,"ABI v2 release_id");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,signing_key_id)==208,"ABI v2 signing_key_id");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,component_id)==240,"ABI v2 component_id");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,epoch)==256,"ABI v2 epoch");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,sequence)==264,"ABI v2 sequence");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,channel)==272,"ABI v2 channel");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,rezerwa2)==276,"ABI v2 rezerwa2");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,trust_build_revision)==280,"ABI v2 trust_build_revision");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,discovery_status)==288,"ABI v2 discovery_status");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,document_bytes)==292,"ABI v2 document_bytes");
static_assert(offsetof(InspekcjaV2,produkt)+offsetof(ProduktV2,rezerwa3)==296,"ABI v2 rezerwa3");
inline void wyzeruj_autorytatywne(ProduktV2& p) {
    p.role_hint=0;
    for(size_t i=0;i<32;++i){p.publisher_id[i]=0;p.product_local_id[i]=0;p.release_id[i]=0;p.signing_key_id[i]=0;}
    for(size_t i=0;i<16;++i)p.component_id[i]=0;
    p.epoch=0;p.sequence=0;p.channel=0;p.rezerwa2=0;p.trust_build_revision=0;
    for(size_t i=0;i<24;++i)p.rezerwa3[i]=0;
}
}
