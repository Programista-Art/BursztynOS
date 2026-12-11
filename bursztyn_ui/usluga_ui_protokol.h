#pragma once

// Protokół usług UI. IPC powiadomień trafia do istniejącej kolejki systemowej;
// toasty renderuje wyłącznie menedżer pulpitu w Ring 3. Dialogi są zarezerwowane.
// Nie jest wciągane przez bursztyn_ui.h, żeby hostowe testy kontrolek nie
// zależały od nagłówków BWS.

#include <stdint.h>

namespace BursztynUI {
namespace UslugaUi {

static constexpr uint64_t ENDPOINT = 0x4255534900000001ULL;

static constexpr uint32_t PROTOKOL_WERSJA = 1;
static constexpr uint32_t MAGIA = 0x42555349u; // 'BUSI'
static constexpr uint32_t MAX_IPC_DANYCH = 512U; // == BWS_IPC_MAX_DANYCH

enum class Rodzaj : uint32_t {
    PowiadomieniePokaz = 1,
    PowiadomienieZamknij = 2,
    DialogOtworz = 3,
    DialogZapisz = 4,
    DialogFolder = 5,
    DialogWiadomosc = 6,
    Odpowiedz = 100,
};

enum class KodOdpowiedzi : uint32_t {
    Ok = 0,
    Anulowano = 1,
    Blad = 2,
    Nieobslugiwane = 3,
};

#pragma pack(push, 1)
struct Naglowek {
    uint32_t magia;
    uint32_t wersja;
    uint32_t rodzaj;
    uint32_t request_id;
};

struct PowiadomienieZadanie {
    Naglowek nag;
    uint32_t typ;
    uint32_t timeout_ms;
    char tytul[64];
    char tresc[256];
};

struct DialogZadanie {
    Naglowek nag;
    uint32_t flagi;
    char tytul[64];
    char sciezka_start[256];
};

struct OdpowiedzWiadomosc {
    Naglowek nag;
    uint32_t kod;
    char sciezka[256];
};
#pragma pack(pop)

static_assert(sizeof(PowiadomienieZadanie) <= MAX_IPC_DANYCH,
              "notification IPC payload must fit BWS IPC message");
static_assert(sizeof(DialogZadanie) <= MAX_IPC_DANYCH,
              "dialog IPC payload must fit BWS IPC message");
static_assert(sizeof(OdpowiedzWiadomosc) <= MAX_IPC_DANYCH,
              "reply IPC payload must fit BWS IPC message");

inline void wypelnij_naglowek(Naglowek* n, Rodzaj rodzaj, uint32_t id) {
    if (!n) return;
    n->magia = MAGIA;
    n->wersja = PROTOKOL_WERSJA;
    n->rodzaj = static_cast<uint32_t>(rodzaj);
    n->request_id = id;
}

inline bool naglowek_poprawny(const Naglowek* n) {
    return n && n->magia == MAGIA && n->wersja == PROTOKOL_WERSJA;
}

// Pełne, ograniczone UTF-8; nie akceptujemy urwanych ani nadmiarowych sekwencji.
inline bool tekst_utf8(const char* p, uint32_t cap) {
    for (uint32_t i=0;i<cap;) {
        uint8_t c=uint8_t(p[i]);if(!c)return true;
        uint32_t n=1,v=c;
        if(c>=0xC2 && c<=0xDF){n=2;v=c&31;}
        else if(c>=0xE0 && c<=0xEF){n=3;v=c&15;}
        else if(c>=0xF0 && c<=0xF4){n=4;v=c&7;}
        else if(c>=0x80)return false;
        if(i+n>=cap)return false;
        for(uint32_t k=1;k<n;++k){uint8_t b=uint8_t(p[i+k]);if((b&0xC0)!=0x80)return false;v=(v<<6)|(b&63);}
        if((n==2 && v<0x80)||(n==3 && v<0x800)||(n==4 && v<0x10000)||
           (v>=0xD800 && v<=0xDFFF)||v>0x10FFFF)return false;
        i+=n;
    }
    return false;
}
inline bool koperta_poprawna(uint32_t wersja,uint32_t flagi,uint32_t rezerwa,uint64_t shm,uint32_t rozmiar) {
    return wersja==1 && !flagi && !rezerwa && !shm && rozmiar==sizeof(PowiadomienieZadanie);
}

inline bool powiadomienie_poprawne(const PowiadomienieZadanie& z) {
    if (!naglowek_poprawny(&z.nag) || z.nag.rodzaj != uint32_t(Rodzaj::PowiadomieniePokaz) ||
        z.typ > 3 || z.timeout_ms < 1000 || z.timeout_ms > 10000 || !z.tytul[0]) return false;
    return tekst_utf8(z.tytul,sizeof(z.tytul)) && tekst_utf8(z.tresc,sizeof(z.tresc));
}

} // namespace UslugaUi
} // namespace BursztynUI
