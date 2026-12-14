#pragma once
#include <stdint.h>
#include <stddef.h>

namespace Bezczynnosc {
// Jedyny zapis konfiguracji: istniejący klucz chroniony izolacją aplikacji.
inline constexpr const char* SCIEZKA = "/uzytkownicy/domyslny/Ustawienia/ustawienia/wygaszanie";
inline uint64_t ostatnie_wejscie_ns = 0;
inline bool konfiguracja_zmieniona = true;
inline uint32_t zatwierdzony_prog = UINT32_MAX;
inline bool wygaszony = false;
inline uint8_t przyciski_fizyczne = 0;
inline uint8_t przyciski_wybudzenia = 0;
inline uint64_t klawisze_wybudzenia[12]{};
inline uint64_t klawisze_fizyczne[12]{};
inline uint32_t liczba_klawiszy_fizycznych=0;
inline uint32_t liczba_klawiszy_wybudzenia = 0;
inline void zatwierdz(uint32_t sekundy) {
    __atomic_store_n(&zatwierdzony_prog,sekundy,__ATOMIC_RELEASE);
    __atomic_store_n(&konfiguracja_zmieniona,true,__ATOMIC_RELEASE);
}
inline bool odbierz(uint32_t& sekundy) {
    if(!__atomic_exchange_n(&konfiguracja_zmieniona,false,__ATOMIC_ACQ_REL))return false;
    const uint32_t v=__atomic_exchange_n(&zatwierdzony_prog,UINT32_MAX,__ATOMIC_ACQ_REL);
    if(v==UINT32_MAX)return false;
    sekundy=v;return true;
}
inline bool tlum_tekst() {return __atomic_load_n(&wygaszony,__ATOMIC_ACQUIRE)||__atomic_load_n(&liczba_klawiszy_wybudzenia,__ATOMIC_ACQUIRE);}
inline bool klawisz_wybudzenia(uint32_t indeks,bool down) {
    if(indeks>=768)return false;
    bool tlum=tlum_tekst();uint64_t bit=1ULL<<(indeks%64);auto& slowo=klawisze_wybudzenia[indeks/64];
    auto& fizyczne=klawisze_fizyczne[indeks/64];
    const uint64_t poprzednie=down?__atomic_fetch_or(&fizyczne,bit,__ATOMIC_ACQ_REL):__atomic_fetch_and(&fizyczne,~bit,__ATOMIC_ACQ_REL);
    if(down && !(poprzednie&bit))__atomic_add_fetch(&liczba_klawiszy_fizycznych,1,__ATOMIC_RELEASE);
    if(!down && (poprzednie&bit))__atomic_sub_fetch(&liczba_klawiszy_fizycznych,1,__ATOMIC_RELEASE);
    if(tlum && down && !(__atomic_fetch_or(&slowo,bit,__ATOMIC_ACQ_REL)&bit))__atomic_add_fetch(&liczba_klawiszy_wybudzenia,1,__ATOMIC_RELEASE);
    if(!down && (__atomic_fetch_and(&slowo,~bit,__ATOMIC_ACQ_REL)&bit)){__atomic_sub_fetch(&liczba_klawiszy_wybudzenia,1,__ATOMIC_RELEASE);tlum=true;}
    return tlum;
}
inline bool mysz_wybudzenia(uint8_t buttons) {
    __atomic_store_n(&przyciski_fizyczne,buttons,__ATOMIC_RELEASE);
    bool tlum=__atomic_load_n(&wygaszony,__ATOMIC_ACQUIRE)||przyciski_wybudzenia;
    if(tlum)przyciski_wybudzenia=buttons;
    return tlum;
}
inline void wejscie(uint64_t teraz) {
    __atomic_store_n(&ostatnie_wejscie_ns, teraz, __ATOMIC_RELEASE);
}
inline bool plik_polityki(const char* p) {
    if (!p) return false;
    size_t i = 0;
    while (SCIEZKA[i] && p[i] == SCIEZKA[i]) ++i;
    return !SCIEZKA[i] && !p[i];
}
inline void zmiana_pliku(const char* p) {
    if (plik_polityki(p))
        __atomic_store_n(&konfiguracja_zmieniona, true, __ATOMIC_RELEASE);
}
inline uint32_t parsuj(const char* p, size_t n) {
    if (!p || !n || n > 4) return 0;
    uint32_t v = 0;
    for (size_t i = 0; i < n; ++i) {
        if (p[i] < '0' || p[i] > '9') return 0;
        v = v * 10 + unsigned(p[i] - '0');
    }
    return v == 60 || v == 300 || v == 600 || v == 1800 ? v : 0;
}
inline void po_zapisie(const char* p,size_t n,bool zapisano,bool utrwalono) {
    if(zapisano && utrwalono)zatwierdz(parsuj(p,n));
}
inline bool termin(uint64_t teraz, uint64_t wejscie, uint32_t sekundy) {
    return sekundy && teraz >= wejscie && teraz - wejscie >= uint64_t(sekundy) * 1000000000ULL;
}
}

// PID 0, pod istniejącą blokadą ekranu; nigdy z IRQ.
void grafika_obsluz_bezczynnosc();
