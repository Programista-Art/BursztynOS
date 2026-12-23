#include "graphics_perf.h"
#include "bufory_grafiki.h"
#include "pamiec.h"
namespace {
size_t rozmiary[BUFORY_GRAFIKI_SLOTOW]{};
uint64_t zajete=0, alokacje=0;
bool gotowe=false;
WlasnoscRamek::RekordZasobu rekordy[BUFORY_GRAFIKI_SLOTOW]{};   // R2: rekord terminalny slotu (metadane lokalne)
BuforyGrafikiStatystyki statystyki{};
constexpr uint64_t LIMIT=512ULL*1024*1024;
}
bool bufory_grafiki_inicjalizuj() {
    if(gotowe) return true;
    // Pierwsza strona tworzy wspolna galaz przed klonowaniem CR3 procesow.
    void* pa=ZaalokujRamke();
    if(!pa) return false;
    if(!VmmMapujNowaStroneJadra(reinterpret_cast<void*>(BUFORY_GRAFIKI_BAZA),pa)) {
        ZwolnijRamke(pa); return false;
    }
    rozmiary[0]=4096; zajete=4096; gotowe=true; GraphicsPerf::allocated(4096); return true;
}
void* bufor_grafiki_alokuj(size_t n) {
    if(!gotowe||!n||n>BUFORY_GRAFIKI_SLOT||n>SIZE_MAX-4095) return nullptr;
    n=(n+4095)&~size_t(4095);
    if(n>LIMIT-zajete) return nullptr;
    unsigned i=1;
    for(;i<BUFORY_GRAFIKI_SLOTOW&&rozmiary[i];++i) {}
    if(i==BUFORY_GRAFIKI_SLOTOW) return nullptr;
    const uint64_t va=BUFORY_GRAFIKI_BAZA+uint64_t(i)*BUFORY_GRAFIKI_SLOT;
    rozmiary[i]=n; zajete+=n;
    size_t off=0;
    for(;off<n;off+=4096) {
        void* pa=ZaalokujRamke();
        if(!pa) break;
        if(!VmmMapujNowaStroneJadra(reinterpret_cast<void*>(va+off),pa)) { ZwolnijRamke(pa); break; }
    }
    if(off!=n) {
        rozmiary[i]=off; zajete-=n-off;
        if(off)GraphicsPerf::allocated(off);
        bufor_grafiki_zwolnij(reinterpret_cast<void*>(va));
        return nullptr;
    }
    ++alokacje;
    GraphicsPerf::allocated(n);
    return reinterpret_cast<void*>(va);
}
void* bufor_grafiki_alokuj_strony(size_t n, void** out_ramki, size_t max_ramek, size_t* out_liczba_ramek) {
    if(!gotowe || !n || n > BUFORY_GRAFIKI_SLOT || n > SIZE_MAX - 4095 || !out_ramki || !out_liczba_ramek) return nullptr;
    n = (n + 4095) & ~size_t(4095);
    const size_t pages = n / 4096;
    if(pages > max_ramek) return nullptr;
    if(n > LIMIT - zajete) return nullptr;
    unsigned i = 1;
    for(; i < BUFORY_GRAFIKI_SLOTOW && rozmiary[i]; ++i) {}
    if(i == BUFORY_GRAFIKI_SLOTOW) return nullptr;
    const uint64_t va = BUFORY_GRAFIKI_BAZA + uint64_t(i) * BUFORY_GRAFIKI_SLOT;
    rozmiary[i] = n; zajete += n;
    size_t off = 0;
    size_t page_idx = 0;
    for(; off < n; off += 4096) {
        void* pa = ZaalokujRamke();
        if(!pa) break;
        if(!VmmMapujNowaStroneJadra(reinterpret_cast<void*>(va + off), pa)) {
            ZwolnijRamke(pa);
            break;
        }
        out_ramki[page_idx++] = pa;
    }
    if(off != n) {
        rozmiary[i] = off; zajete -= (n - off);
        if(off)GraphicsPerf::allocated(off);
        bufor_grafiki_zwolnij(reinterpret_cast<void*>(va));
        return nullptr;
    }
    *out_liczba_ramek = page_idx;
    ++alokacje;
    GraphicsPerf::allocated(n);
    return reinterpret_cast<void*>(va);
}
/*
 * BOOT-SAFE-R (R-A1) / R2: kazda strona rozliczana osobno (WlasnoscRamek::zwolnij_strony_zmapowane): `zajete` i
 * GraphicsPerf::freed tylko o strony przyjete przez PMM. Ramka nieprzyjeta (ZACHOWANA/NIEROZSTRZYGNIETA) NIE jest
 * mapowana ponownie - jej dokladna tozsamosc (VA, PA, wynik) zostaje w rekordzie terminalnym slotu, a strony za nia
 * nie sa dotykane (ich mapowania pozostaja metadanymi); anomalia nie jest mapowana ani zwalniana ponownie. Slot z
 * jakakolwiek strona niezwolniona jest TERMINALNY: rozmiary[i] bez zmian (slot nigdy nie wraca do puli), kolejne
 * wywolania nic nie robia (brak automatycznego ponowienia). false = nie wszystko zwolniono.
 */
bool bufor_grafiki_zwolnij_sprawdzone(void* p) {
    const uint64_t va=reinterpret_cast<uint64_t>(p);
    if(va<=BUFORY_GRAFIKI_BAZA||va>=BUFORY_GRAFIKI_BAZA+uint64_t(BUFORY_GRAFIKI_SLOTOW)*BUFORY_GRAFIKI_SLOT||
        (va-BUFORY_GRAFIKI_BAZA)%BUFORY_GRAFIKI_SLOT) return false;
    const unsigned i=(va-BUFORY_GRAFIKI_BAZA)/BUFORY_GRAFIKI_SLOT;
    WlasnoscRamek::RekordZasobu& r=rekordy[i];
    if(r.terminalny) return false;
    const size_t n=rozmiary[i];
    struct Ops {
        uint64_t odmapuj(uint64_t v) { return reinterpret_cast<uint64_t>(VmmOdmapujBuforGrafiki(reinterpret_cast<void*>(v))); }
        WynikZwolnieniaRamki zwolnij(uint64_t pa) { return PmmZwolnijRamke(pa); }
    } o;
    WlasnoscRamek::Bilans b{};
    const bool ok=WlasnoscRamek::zwolnij_strony_zmapowane(o, va, n/4096U, 4096U, b, r);
    const uint64_t zwolnione=b.zwolnione*4096U;
    zajete-=zwolnione;
    if(zwolnione)GraphicsPerf::freed(zwolnione);
    statystyki.ramki_zwolnione+=b.zwolnione;
    statystyki.ramki_zatrzymane+=b.zachowane;
    statystyki.ramki_anomalne+=b.anomalie;
    statystyki.ramki_nierozstrzygniete+=b.nierozstrzygniete;
    if(!ok) { ++statystyki.sloty_zatrzymane; return false; }
    rozmiary[i]=0;
    return true;
}
void bufor_grafiki_zwolnij(void* p){(void)bufor_grafiki_zwolnij_sprawdzone(p);}
BuforyGrafikiStatystyki bufory_grafiki_statystyki(){return statystyki;}
bool bufory_grafiki_rekord(unsigned slot, WlasnoscRamek::RekordZasobu* out){
    if(slot>=BUFORY_GRAFIKI_SLOTOW||!out) return false;
    *out=rekordy[slot]; return true;
}
uint64_t bufory_grafiki_bajty(){return zajete;}
uint64_t bufory_grafiki_alokacje(){return alokacje;}
