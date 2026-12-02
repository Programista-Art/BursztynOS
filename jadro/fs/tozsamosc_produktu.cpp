#include "tozsamosc_produktu.h"
#include "../aktualizacja/aktualizacja_klucz.h"
namespace TozsamoscProduktu {
namespace {
bool rowne(const uint8_t* a,const uint8_t* b,size_t n){uint8_t d=0;for(size_t i=0;i<n;++i)d|=a[i]^b[i];return !d;}
bool zera(const uint8_t* p,size_t n){uint8_t d=0;for(size_t i=0;i<n;++i)d|=p[i];return !d;}
void kopiuj(uint8_t* a,const uint8_t* b,size_t n){for(size_t i=0;i<n;++i)a[i]=b[i];}
uint64_t le(const uint8_t* p,size_t n){uint64_t v=0;for(size_t i=0;i<n;++i)v|=uint64_t(p[i])<<(8*i);return v;}
void zapisz(uint8_t* p,uint64_t v,size_t n){for(size_t i=0;i<n;++i)p[i]=uint8_t(v>>(8*i));}
bool zakres(const void* p,size_t n){return p&&n<=UINTPTR_MAX-reinterpret_cast<uintptr_t>(p);}
bool naklada(const void* a,size_t an,const void* b,size_t bn){return reinterpret_cast<uintptr_t>(a)<reinterpret_cast<uintptr_t>(b)+bn&&reinterpret_cast<uintptr_t>(b)<reinterpret_cast<uintptr_t>(a)+an;}
bool mniej(const uint8_t* a,const uint8_t* b,size_t n){for(size_t i=0;i<n;++i)if(a[i]!=b[i])return a[i]<b[i];return false;}
Stan crypto(KryptoWeryfikacja::Stan s){using C=KryptoWeryfikacja::Stan;switch(s){case C::Ok:return Stan::Ok;case C::NiezgodnyPodpis:return Stan::NiezgodnyPodpis;case C::BrakPamieci:return Stan::BrakPamieci;case C::Niedostepne:return Stan::CryptoNiedostepne;case C::ZlyKlucz:return Stan::ZlaKonfiguracja;default:return Stan::CryptoBlad;}}
bool profil(const Klucz& k){return k.algorytm==1&&k.kodowanie==1&&(k.n[0]&0x80)&&(k.n[255]&1)&&k.e[0]==1&&k.e[1]==0&&k.e[2]==1;}
bool dostepny_obraz(const Obraz& b){return b.id&&b.id->stan==TozsamoscObrazu::USTALONA&&b.id->algorytm==TozsamoscObrazu::SHA256&&
    (b.id->format_bur==1||b.id->format_bur==2)&&b.id->rozmiar>=(b.id->format_bur==1?60U:160U)&&b.id->rozmiar<=128ULL*1024*1024;}
}
Stan parsuj(Bufor b,Widok& out){
    out={};
    if(b.rozmiar<640||b.rozmiar>MAKS_DOKUMENT||!zakres(b.dane,b.rozmiar))return Stan::ZlyFormat;
    const auto* p=b.dane;
    static constexpr uint8_t magic[8]={'B','S','T','A','I','D','0','1'};
    if(!rowne(p,magic,8))return Stan::ZlyFormat;
    if(le(p+8,2)!=1)return Stan::Nieobslugiwane;
    const size_t count=size_t(le(p+18,2));
    if(le(p+10,2)!=256||le(p+16,2)!=128||le(p+26,2)!=256||!count||count>MAKS_KOMPONENTOW)return Stan::ZlyFormat;
    // count juz ograniczony do 16, mnozenie i wszystkie offsety sa ograniczone.
    if(le(p+12,4)!=b.rozmiar||b.rozmiar!=512+128*count)return Stan::ZlyFormat;
    if(le(p+20,2)!=1||le(p+22,2)!=1||le(p+24,2)!=1||le(p+28,4))return Stan::Nieobslugiwane;
    if(zera(p+32,32)||zera(p+64,32)||zera(p+96,32)||!le(p+136,8))return Stan::ZlyFormat;
    if(le(p+144,4)>2||le(p+148,4)!=0x3e)return Stan::Nieobslugiwane;
    if(!zera(p+152,104))return Stan::ZlyFormat;
    for(size_t i=0;i<count;++i){
        const auto* e=p+256+i*128;
        if(zera(e,16)||(i&&!mniej(e-128,e,16)))return Stan::ZlyFormat;
        const auto fmt=le(e+16,2);const auto size=le(e+24,8);
        if((fmt!=1&&fmt!=2)||le(e+18,2)!=0x3e||le(e+20,2)!=1||le(e+22,2)!=1||le(e+64,4)>1)return Stan::Nieobslugiwane;
        if(size<(fmt==1?60U:160U)||size>128ULL*1024*1024||!zera(e+68,60))return Stan::ZlyFormat;
        for(size_t j=0;j<i;++j){const auto* a=p+256+j*128;
            if(le(a+24,8)==size&&rowne(a+32,e+32,32))return Stan::ZlyFormat;}
    }
    out.bufor_=b;out.liczba_=uint16_t(count);return Stan::Ok;
}
bool Widok::naglowek(Naglowek& h)const {
    h={};if(!liczba_)return false;const auto* p=bufor_.dane;
    kopiuj(h.wydawca,p+32,32);kopiuj(h.produkt,p+64,32);kopiuj(h.klucz,p+96,32);
    h.epoka=le(p+128,8);h.sekwencja=le(p+136,8);h.kanal=uint32_t(le(p+144,4));h.architektura=uint32_t(le(p+148,4));return true;
}
bool Widok::wpis(size_t i,Wpis& e)const {
    e={};if(i>=liczba_)return false;const auto* p=bufor_.dane+256+i*128;
    kopiuj(e.komponent,p,16);e.format=uint16_t(le(p+16,2));e.architektura=uint16_t(le(p+18,2));e.abi=uint16_t(le(p+20,2));
    e.algorytm=uint16_t(le(p+22,2));e.rozmiar=le(p+24,8);kopiuj(e.sha256,p+32,32);e.rola_deklarowana=uint32_t(le(p+64,4));return true;
}
Stan koduj(const Naglowek& h,const Wpis* entries,size_t n,Bufor sig,uint8_t* out,size_t bytes){
    if(!n||n>MAKS_KOMPONENTOW||bytes!=512+128*n||sig.rozmiar!=256||!zakres(out,bytes)||!zakres(entries,n*sizeof(Wpis))||!zakres(sig.dane,256))return Stan::ZlyArgument;
    if(naklada(out,bytes,&h,sizeof h)||naklada(out,bytes,entries,n*sizeof(Wpis))||naklada(out,bytes,sig.dane,256))return Stan::ZlyArgument;
    for(size_t i=0;i<bytes;++i)out[i]=0;
    const uint8_t magic[8]={'B','S','T','A','I','D','0','1'};kopiuj(out,magic,8);
    zapisz(out+8,1,2);zapisz(out+10,256,2);zapisz(out+12,bytes,4);zapisz(out+16,128,2);zapisz(out+18,n,2);
    zapisz(out+20,1,2);zapisz(out+22,1,2);zapisz(out+24,1,2);zapisz(out+26,256,2);
    kopiuj(out+32,h.wydawca,32);kopiuj(out+64,h.produkt,32);kopiuj(out+96,h.klucz,32);
    zapisz(out+128,h.epoka,8);zapisz(out+136,h.sekwencja,8);zapisz(out+144,h.kanal,4);zapisz(out+148,h.architektura,4);
    for(size_t i=0;i<n;++i){auto* p=out+256+128*i;const auto& e=entries[i];kopiuj(p,e.komponent,16);
        zapisz(p+16,e.format,2);zapisz(p+18,e.architektura,2);zapisz(p+20,e.abi,2);zapisz(p+22,e.algorytm,2);zapisz(p+24,e.rozmiar,8);
        kopiuj(p+32,e.sha256,32);zapisz(p+64,e.rola_deklarowana,4);}
    kopiuj(out+bytes-256,sig.dane,256);Widok v;const auto s=parsuj({out,bytes},v);
    if(s!=Stan::Ok)for(size_t i=0;i<bytes;++i)out[i]=0;
    return s;
}
Stan identyfikator_klucza(const Klucz& k,uint8_t out[32]){
    if(!out)return Stan::ZlyArgument;
    for(size_t i=0;i<32;++i)out[i]=0;
    if(!profil(k))return Stan::ZlaKonfiguracja;
    const uint8_t profile[4]={1,0,1,0};
    const KryptoWeryfikacja::Fragment f[]={{D_KEY,32},{profile,4},{k.n,256},{k.e,3}};
    return crypto(KryptoWeryfikacja::sha256(f,4,out));
}
Stan waliduj(const Konfiguracja& c,Zaufanie& out){
    out={};
    static_assert(AKTUALIZACJA_KLUCZ_ROZMIAR==256U&&AKTUALIZACJA_KLUCZ_E==65537U,
                  "Niespojny profil klucza release przy kontroli separacji");
    if(c.liczba_kluczy>MAKS_KLUCZY||c.liczba_zakresow>MAKS_ZAKRESOW||
       (c.liczba_kluczy&&!zakres(c.klucze,c.liczba_kluczy*sizeof(KluczZaufany)))||
       (c.liczba_zakresow&&!zakres(c.zakresy,c.liczba_zakresow*sizeof(Zakres))))return Stan::ZlaKonfiguracja;
    for(size_t i=0;i<c.liczba_kluczy;++i){const auto& k=c.klucze[i];
        if(!profil(k.publiczny)||zera(k.id,32))return Stan::ZlaKonfiguracja;
        // Parametry RSA sa kanoniczne i stalej dlugosci: porownujemy N i E, NIE fingerprinty.
        static constexpr uint8_t release_e[3]={1,0,1};
        if(rowne(k.publiczny.n,AKTUALIZACJA_KLUCZ_N,256)&&rowne(k.publiczny.e,release_e,3))return Stan::ZlaKonfiguracja;
        for(size_t j=0;j<i;++j)if(rowne(c.klucze[j].id,k.id,32))return Stan::ZlaKonfiguracja;
        auto s=crypto(KryptoWeryfikacja::sprawdz_klucz(k.publiczny.n,256,k.publiczny.e,3));if(s!=Stan::Ok)return s;
        uint8_t digest[32]{};s=identyfikator_klucza(k.publiczny,digest);if(s!=Stan::Ok)return s;
        if(!rowne(digest,k.id,32))return Stan::ZlaKonfiguracja;
    }
    for(size_t i=0;i<c.liczba_zakresow;++i){const auto& r=c.zakresy[i];
        if(zera(r.wydawca,32)||zera(r.produkt,32)||zera(r.klucz,32)||zera(r.komponent,16))return Stan::ZlaKonfiguracja;
        bool found=false;for(size_t k=0;k<c.liczba_kluczy;++k)found|=rowne(r.klucz,c.klucze[k].id,32);
        if(!found)return Stan::ZlaKonfiguracja;
        for(size_t j=0;j<i;++j){const auto& a=c.zakresy[j];if(rowne(a.wydawca,r.wydawca,32)&&rowne(a.produkt,r.produkt,32)&&rowne(a.klucz,r.klucz,32)&&rowne(a.komponent,r.komponent,16))return Stan::ZlaKonfiguracja;}
    }
    out.cfg_=c;out.poprawne_=true;return Stan::Ok;
}
uint64_t rewizja(const Zaufanie& t){return t.poprawne_?t.cfg_.rewizja:0;}
Stan autoryzuj(const Widok& v,const Zaufanie& t,const KluczZaufany*& out){
    out=nullptr;if(!t.poprawne_)return Stan::ZlaKonfiguracja;
    Naglowek h;if(!v.naglowek(h))return Stan::ZlyFormat;
    const KluczZaufany* key=nullptr;
    for(size_t i=0;i<t.cfg_.liczba_kluczy;++i)if(rowne(t.cfg_.klucze[i].id,h.klucz,32))key=&t.cfg_.klucze[i];
    if(!key)return Stan::NieznanyKlucz;
    for(size_t i=0;i<v.liczba();++i){Wpis e;v.wpis(i,e);bool found=false;
        for(size_t j=0;j<t.cfg_.liczba_zakresow;++j){const auto& r=t.cfg_.zakresy[j];
            found|=rowne(r.wydawca,h.wydawca,32)&&rowne(r.produkt,h.produkt,32)&&rowne(r.klucz,h.klucz,32)&&rowne(r.komponent,e.komponent,16);}
        if(!found)return Stan::BrakZakresu;
    }
    out=key;return Stan::Ok;
}
Stan skrot_dokumentu(const Widok& v,bool release,uint8_t out[32]){
    if(!out)return Stan::ZlyArgument;
    for(size_t i=0;i<32;++i)out[i]=0;
    const auto b=v.body();if(!b.rozmiar)return Stan::ZlyFormat;
    const KryptoWeryfikacja::Fragment f[]={{release?D_RELEASE:D_SIGNATURE,32},{b.dane,b.rozmiar}};
    return crypto(KryptoWeryfikacja::sha256(f,2,out));
}
Stan weryfikuj(const Widok& v,const KluczZaufany& key){
    if(!profil(key.publiczny))return Stan::ZlaKonfiguracja;
    uint8_t digest[32]{};auto s=skrot_dokumentu(v,false,digest);if(s!=Stan::Ok)return s;
    return crypto(KryptoWeryfikacja::rsa_sha256(key.publiczny.n,256,key.publiczny.e,3,digest,v.podpis()));
}
Stan dopasuj(const Widok& v,const Obraz& image,Wpis& out){
    out={};if(!dostepny_obraz(image))return Stan::BrakObrazu;
    for(size_t i=0;i<v.liczba();++i){Wpis e;v.wpis(i,e);
        if(e.rozmiar==image.id->rozmiar&&e.algorytm==image.id->algorytm&&e.format==image.id->format_bur&&
           e.architektura==image.architektura&&e.abi==image.abi&&rowne(e.sha256,image.id->sha256,32)){out=e;return Stan::Ok;}}
    return Stan::NiezgodnyObraz;
}
namespace {
Stan jeden(Bufor b,const Zaufanie& t,const Obraz& image,Tozsamosc& out,uint32_t& rsa,
           EtapAutoryzacji& auth_out,EtapPodpisu& sig_out){
    out={};auth_out=EtapAutoryzacji::Brak;sig_out=EtapPodpisu::NieSprawdzono;
    Widok v;auto s=parsuj(b,v);if(s!=Stan::Ok)return s;
    const KluczZaufany* key=nullptr;s=autoryzuj(v,t,key);
    if(s!=Stan::Ok){
        if(s==Stan::NieznanyKlucz)auth_out=EtapAutoryzacji::NieznanyKlucz;
        else if(s==Stan::BrakZakresu)auth_out=EtapAutoryzacji::BrakZakresu;
        return s;
    }
    auth_out=EtapAutoryzacji::Upowazniony;
    ++rsa;s=weryfikuj(v,*key);
    if(s!=Stan::Ok){
        sig_out=(s==Stan::NiezgodnyPodpis)?EtapPodpisu::Niezgodny:EtapPodpisu::BladCrypto;
        return s;
    }
    sig_out=EtapPodpisu::Poprawny;
    Wpis e;s=dopasuj(v,image,e);if(s!=Stan::Ok)return s;
    uint8_t release[32]{};s=skrot_dokumentu(v,true,release);
    if(s!=Stan::Ok){sig_out=EtapPodpisu::BladCrypto;return s;}
    Naglowek h;v.naglowek(h);
    kopiuj(out.wydawca,h.wydawca,32);kopiuj(out.produkt,h.produkt,32);kopiuj(out.klucz,h.klucz,32);kopiuj(out.komponent,e.komponent,16);kopiuj(out.wydanie,release,32);
    out.epoka=h.epoka;out.sekwencja=h.sekwencja;out.kanal=h.kanal;out.rola_deklarowana=e.rola_deklarowana;out.rewizja_zaufania=rewizja(t);
    return Stan::Uwierzytelniona;
}
bool niepewny(Stan s){return s==Stan::BrakPamieci||s==Stan::CryptoNiedostepne||s==Stan::CryptoBlad||s==Stan::ZlaKonfiguracja;}
// Priorytet staly, niezalezny od kolejnosci, bledy nierozstrzygniete dominują.
unsigned priorytet(Stan s){switch(s){case Stan::ZlaKonfiguracja:return 100;case Stan::BrakPamieci:return 99;case Stan::CryptoBlad:return 98;case Stan::CryptoNiedostepne:return 97;
    case Stan::Niejednoznaczna:return 90;case Stan::NiezgodnyPodpis:return 80;case Stan::BrakZakresu:return 70;case Stan::NieznanyKlucz:return 60;case Stan::Nieobslugiwane:return 50;case Stan::ZlyFormat:return 40;case Stan::NiezgodnyObraz:return 30;default:return 0;}}
}
Wynik rozstrzygnij(const Bufor* candidates,size_t n,const Zaufanie& trust,const Obraz& image){
    Wynik r{};
    if(n>MAKS_KANDYDATOW){r.stan=Stan::Limit;return r;}
    if(n&&!zakres(candidates,n*sizeof(Bufor))){r.stan=Stan::ZlyArgument;return r;}
    if(!trust.poprawne()){r.stan=Stan::ZlaKonfiguracja;return r;}
    if(!dostepny_obraz(image)){r.stan=Stan::BrakObrazu;return r;}
    Stan worst=Stan::BrakDokumentu;EtapAutoryzacji worst_auth=EtapAutoryzacji::Brak;EtapPodpisu worst_sig=EtapPodpisu::NieSprawdzono;
    bool uncertain=false;unsigned valid=0;
    for(size_t i=0;i<n;++i){const auto& b=candidates[i];bool duplicate=false;
        // Nie dereferencjuj nieprawidlowych rozmiarow przy deduplikacji.
        if(b.rozmiar>=640&&b.rozmiar<=MAKS_DOKUMENT&&zakres(b.dane,b.rozmiar))
            for(size_t j=0;j<i;++j)if(candidates[j].rozmiar==b.rozmiar&&zakres(candidates[j].dane,b.rozmiar)&&rowne(candidates[j].dane,b.dane,b.rozmiar))duplicate=true;
        if(duplicate)continue;
        ++r.unikalne;Tozsamosc identity{};EtapAutoryzacji ca=EtapAutoryzacji::Brak;EtapPodpisu cs=EtapPodpisu::NieSprawdzono;
        const auto s=jeden(b,trust,image,identity,r.rsa,ca,cs);
        r.diagnostyka|=uint64_t(1)<<uint32_t(s);uncertain|=niepewny(s);
        if(priorytet(s)>priorytet(worst)){worst=s;worst_auth=ca;worst_sig=cs;}
        if(s==Stan::Uwierzytelniona){++valid;if(valid==1)r.tozsamosc=identity;}
    }
    if(uncertain)r.stan=worst;
    else if(valid>1)r.stan=Stan::Niejednoznaczna;
    else if(valid==1)r.stan=Stan::Uwierzytelniona;
    else r.stan=worst;
    if(r.stan!=Stan::Uwierzytelniona)r.tozsamosc={};
    if(uncertain){r.stan_autoryzacji=EtapAutoryzacji::Brak;
        r.stan_podpisu=(worst==Stan::ZlaKonfiguracja)?EtapPodpisu::NieSprawdzono:EtapPodpisu::BladCrypto;}
    else if(valid>=1){r.stan_autoryzacji=EtapAutoryzacji::Upowazniony;r.stan_podpisu=EtapPodpisu::Poprawny;}
    else {r.stan_autoryzacji=worst_auth;r.stan_podpisu=worst_sig;}
    return r;
}
}
