// Isolated replacement for the existing trusted Display Settings executable.
// Uses its unchanged manifest/path and the existing display service. No kernel
// hook, new service, privileges for ordinary applications or guest-memory writes.
#include "bursztyn_gui.h"
#include "bursztyn_ui/bursztyn_ui.h"
#include "bursztyn_ui/usluga_ui_protokol.h"
#include "programy/ekran/klient.h"
using namespace BursztynUI;
extern "C" {
volatile uint64_t geometry_results[16]{};
Przycisk* geometry_now;
Przycisk* geometry_delayed;
Przycisk* geometry_single;
}
static uint64_t endpoint, deadline;
static unsigned step;
static void notify() {
    using namespace UslugaUi;
    PowiadomienieZadanie z{};
    wypelnij_naglowek(&z.nag,Rodzaj::PowiadomieniePokaz,0);
    z.timeout_ms=10000;
    const char* t="Próba geometrii";
    for(unsigned i=0;t[i];++i)z.tytul[i]=t[i];
    t="Powiadomienie podczas zmiany ekranu";
    for(unsigned i=0;t[i];++i)z.tresc[i]=t[i];
    BwsIpcWyslij d{};d.wersja=1;d.dane=uint64_t(&z);d.rozmiar=sizeof(z);
    geometry_results[3]=ipc_send(ENDPOINT,&d);
}
static void begin(Przycisk*,void* delayed) {
    if(geometry_results[0]==1)return;
    step=0;geometry_results[1]=0;geometry_results[2]=0;
    geometry_results[0]=1;
    geometry_results[9]=delayed==reinterpret_cast<void*>(2)?1:3;
    deadline=gui_czas_monotoniczny_ns()+(delayed?65000000000ULL:1000000000ULL);
    geometry_results[4]=deadline;
}
static void tick(void*) {
    if(geometry_results[0]!=1 || gui_czas_monotoniczny_ns()<deadline)return;
    if(step!=1)notify();
    EkranZadanie r{};r.operacja=EKRAN_ZASTOSUJ;r.bpp=32;
    r.szerokosc=step==0?1024:1280;r.wysokosc=step==0?768:720;
    r.skala=step==0?125:step==1?150:100;
    EkranOdpowiedz s{};
    if(!ekran_zapytaj(endpoint,r,&s) || (s.status!=EKRAN_OK && s.status!=EKRAN_OCZEKUJE)) {
        geometry_results[2]=1+s.status;geometry_results[0]=3;return;
    }
    if(s.transakcja) {
        r={};r.operacja=EKRAN_ZACHOWAJ;r.transakcja=s.transakcja;
        if(!ekran_zapytaj(endpoint,r,&s)||s.status!=EKRAN_OK) {
            geometry_results[2]=100+s.status;geometry_results[0]=3;return;
        }
    }
    geometry_results[5]=s.aktywny.szerokosc;geometry_results[6]=s.aktywny.wysokosc;
    geometry_results[7]=s.skala;geometry_results[8]=s.generacja;
    geometry_results[1]=++step;
    deadline=gui_czas_monotoniczny_ns()+3000000000ULL;
    if(step==geometry_results[9])geometry_results[0]=2;
}
extern "C" __attribute__((noreturn)) void _start() {
    AplikacjaGUI app;Okno win("Próba integracji ekranu",600,260);
    endpoint=ipc_create();
    auto* p=new Panel(Orientacja::Pionowa);
    p->dodaj<Etykieta>("Osobny obraz diagnostyczny — istniejąca usługa ekranu.");
    geometry_now=&p->dodaj<Przycisk>("Toast i zmiany geometrii");
    geometry_delayed=&p->dodaj<Przycisk>("Zmiany po 65 sekundach");
    geometry_single=&p->dodaj<Przycisk>("Jedna zmiana po 65 sekundach");
    geometry_now->przy_kliknieciu(begin,nullptr);
    geometry_delayed->przy_kliknieciu(begin,reinterpret_cast<void*>(1));
    geometry_single->przy_kliknieciu(begin,reinterpret_cast<void*>(2));
    win.ustaw_kontrolke_glowna(p);app.ustaw_zadanie_okresowe(1,tick,nullptr);
    (void)app.uruchom(win);gui_zakoncz_aplikacje();
}
