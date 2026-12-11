#include "bursztyn_gui.h"
#include "bursztyn_ui/usluga_ui_protokol.h"
extern "C" __attribute__((noreturn)) void _start() {
    using namespace BursztynUI::UslugaUi;
    PowiadomienieZadanie z{};wypelnij_naglowek(&z.nag,Rodzaj::PowiadomieniePokaz,0);
    z.timeout_ms=4000;z.tytul[0]='T';
    BwsIpcWyslij d{};d.wersja=1;d.dane=reinterpret_cast<uint64_t>(&z);d.rozmiar=sizeof(z);
    wypisz(ipc_send(ENDPOINT,&d)?"[STAGE2B-NO-GUI] FAIL IPC accepted\n":"[STAGE2B-NO-GUI] IPC denied\n");
    bws_zakoncz_proces();
}
