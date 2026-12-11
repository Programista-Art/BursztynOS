#pragma once
#include "bursztyn_ui/usluga_ui_protokol.h"
#include "bursztyn_gui.h"
namespace SettingsUI {
inline void (*informacja_awaryjna)(bool,const char*,void*) = nullptr;
inline void* kontekst_informacji = nullptr;
inline bool powiadom(bool sukces, const char* tekst) {
    using namespace BursztynUI::UslugaUi;
    PowiadomienieZadanie z{};
    wypelnij_naglowek(&z.nag, Rodzaj::PowiadomieniePokaz, 0);
    z.typ = sukces ? 1 : 2;
    z.timeout_ms = 4000;
    const char* t = "Ustawienia";
    for (unsigned i = 0; t[i] && i + 1 < sizeof(z.tytul); ++i) z.tytul[i] = t[i];
    for (unsigned i = 0; tekst && tekst[i] && i + 1 < sizeof(z.tresc); ++i) z.tresc[i] = tekst[i];
    BwsIpcWyslij d{};
    d.wersja = 1; d.dane = reinterpret_cast<uint64_t>(&z); d.rozmiar = sizeof(z);
    const bool przyjeto=ipc_send(ENDPOINT, &d);
    if(!przyjeto && informacja_awaryjna) informacja_awaryjna(sukces,tekst,kontekst_informacji);
    return przyjeto;
}
}
