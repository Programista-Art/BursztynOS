#define BURSZTYN_UI_CZCIONKA_SYSTEMOWA 1
#include "bursztyn_gui.h"
#include "../../bursztyn_ui/bursztyn_ui.h"
#include "bws_api.h"
#include "okno.h"
// Liczniki czasu samego odswiezenia (BWS + model), bez czasu renderowania.
// Sluzą pomiarowi QEMU przez istniejacy obserwator procesu, bez nowego ABI jadra.
extern "C" {
uint64_t tarcza_odswiezanie_ns=0;
uint64_t tarcza_odswiezanie_probki=0;
uint64_t tarcza_odswiezanie_pomiary[128]{};
}
extern "C" __attribute__((noreturn)) void _start(){
    BursztynUI::AplikacjaGUI app;
    auto* okno=new TarczaUI::OknoTarczy;
    okno->init();
    app.ustaw_zadanie_okresowe(250,[](void* p){
        uint64_t start=gui_czas_monotoniczny_ns();
        static_cast<TarczaUI::OknoTarczy*>(p)->odswiez();
        uint64_t koniec=gui_czas_monotoniczny_ns();
        tarcza_odswiezanie_ns=start&&koniec>=start?koniec-start:0;
        tarcza_odswiezanie_pomiary[tarcza_odswiezanie_probki++%128]=tarcza_odswiezanie_ns;
    },okno);
    (void)app.uruchom(*okno);
    delete okno;
    bws_zakoncz_proces();
}
