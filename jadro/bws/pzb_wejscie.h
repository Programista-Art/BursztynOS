#pragma once
#include <stdint.h>
// Sidecar routera sprzętowego, jeden CPU. Nigdy nie przyjmuje danych IPC.
namespace PzbWejscie {
class Router {
    uint64_t epoka_=1,od_=0;
    uint64_t klawisze_[12]{}; // PS/2, PS/2 E0 i USB: po 256 kodów.
public:
    uint64_t epoka()const{return epoka_;}
    uint64_t od()const{return od_;}
    void zmiana_fokusu(uint64_t czas){od_=czas;if(epoka_==UINT64_MAX)epoka_=0;else if(epoka_)++epoka_;}
    bool klawisz(uint32_t kod,bool down){
        if(kod&~uint32_t(0x101ff))return false;
        const uint32_t i=(kod&255U)+((kod&(1U<<16))?512U:(kod&(1U<<8))?256U:0U);
        auto& slowo=klawisze_[i/64];const uint64_t bit=UINT64_C(1)<<(i%64);
        const bool stary=(slowo&bit)!=0;if(down)slowo|=bit;else slowo&=~bit;
        return down&&!stary;
    }
};
inline Router router;
}
