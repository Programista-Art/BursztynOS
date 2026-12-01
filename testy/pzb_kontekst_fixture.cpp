// Wspolne domyslne zrodla procesu dla starych testow komponentow bez aktywnego zlecenia.
// Mocne definicje konkretnego fixture maja pierwszenstwo. Logika kontekstu jest produkcyjna.
#include "jadro/bws/scheduler.h"
#include "jadro/bws/tarcza.h"
__attribute__((weak)) proces_t tablica_procesow[MAKS_PROCESOW]{};
__attribute__((weak)) int aktualny_pid=1;
extern "C" __attribute__((weak)) uint64_t scheduler_generacja_procesu(int pid){return pid>0&&pid<int(MAKS_PROCESOW)?1:0;}
__attribute__((weak)) uint64_t scheduler_pobierz_tick(){return 1;}
namespace Tarcza {
__attribute__((weak)) Dziennik dziennik;
__attribute__((weak)) void rejestruj(const proces_t& p,uint32_t k){dziennik.dodaj(uint32_t(p.pid),scheduler_generacja_procesu(int(p.pid)),p.poziom_zaufania,0,k);}
}

__attribute__((weak)) bool hpet_dostepny(){return false;}
__attribute__((weak)) uint64_t czas_monotoniczny_ns(){return 0;}
