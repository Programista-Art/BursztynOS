// Diagnostyczna aplikacja PZB 4. Tylko GUI; bez praw systemowych.
#include "bursztyn_gui.h"
#include "bursztyn_ui/bursztyn_ui.h"
#include "bursztyn_ui/usluga_ui_protokol.h"
#include "jadro/bws/zasobnik_api.h"
#include "jadro/bws/pcm_api.h"
using namespace BursztynUI;
using namespace BursztynUI::UslugaUi;
extern "C" { volatile uint32_t wyniki_powiadomien[24]{}; }
extern "C" { volatile uint64_t ciagly_test[9]{}; Przycisk* przycisk_ciagly; }
extern "C" { Przycisk* przycisk_flood; Przycisk* przycisk_matrix; }
#ifdef BURSZTYN_DIAG_MANUAL_MATRIX
static bool matrix_gotowa;
#endif
static AplikacjaGUI* aplikacja_probe;
static uint64_t ostatnie_ciagle_zgloszenie;
static void sprawdz(void* okno);
static void uruchom_ciagly(Przycisk*,void* okno) {
    if(ciagly_test[0])return;
    BwsPcmFormat f{BWS_PCM_V1,sizeof(BwsPcmFormat),48000,2,1,0};
    const int64_t h=int64_t(bws_wywolaj(BWS_PCM,PCM_OPEN,reinterpret_cast<uint64_t>(&f),sizeof(f),BWS_PCM_V1));
    if(h>0)ciagly_test[5]=uint64_t(h);else ++ciagly_test[8];
    ciagly_test[0]=1;ciagly_test[1]=gui_czas_monotoniczny_ns();
    ostatnie_ciagle_zgloszenie=ciagly_test[1];
    aplikacja_probe->ustaw_zadanie_okresowe(1,sprawdz,okno);
}
static PowiadomienieZadanie zadanie() {
    PowiadomienieZadanie z{};wypelnij_naglowek(&z.nag,Rodzaj::PowiadomieniePokaz,0);
    z.timeout_ms=4000;
    const char* t="System";for(unsigned i=0;t[i];++i)z.tytul[i]=t[i];
    t="Test izolowanej aplikacji: Zażółć gęślą jaźń";
    for(unsigned i=0;t[i];++i)z.tresc[i]=t[i];return z;
}
static bool wyslij(PowiadomienieZadanie& z,uint32_t version=1,uint32_t size=sizeof(PowiadomienieZadanie),uint32_t flags=0,uint32_t reserved=0) {
    BwsIpcWyslij d{};d.wersja=version;d.dane=reinterpret_cast<uint64_t>(&z);d.rozmiar=size;d.flagi=flags;d.zarezerwowane=reserved;
    return ipc_send(ENDPOINT,&d);
}
static void powtorz_flood(Przycisk*,void*) {
    auto z=zadanie();unsigned rejected=0;
    for(unsigned i=0;i<5000;++i)rejected+=!wyslij(z);
    wyniki_powiadomien[19]=rejected;++wyniki_powiadomien[20];
}
static void sprawdz(void* okno) {
    static unsigned etap=0;
#ifdef BURSZTYN_DIAG_MANUAL_MATRIX
    if(!matrix_gotowa)return;
#endif
    auto z=zadanie();
    if(ciagly_test[0]==1) {
        const uint64_t now=gui_czas_monotoniczny_ns();++ciagly_test[2];
        if(ciagly_test[5]) {
            static int16_t samples[1024];static unsigned phase;
            for(unsigned batch=0;batch<2;++batch) {
                BwsPcmState state{};
                if(int64_t(bws_wywolaj(BWS_PCM,PCM_QUERY,ciagly_test[5],reinterpret_cast<uint64_t>(&state),sizeof(state)))!=PCM_OK){++ciagly_test[8];break;}
                unsigned frames=state.capacity>=state.queued?state.capacity-state.queued:0;
                if(frames>512)frames=512;if(!frames)break;
                for(unsigned i=0;i<frames;++i){int16_t v=phase<24?5000:-5000;phase=(phase+1)%48;samples[2*i]=samples[2*i+1]=v;}
                const int64_t n=int64_t(bws_wywolaj(BWS_PCM,PCM_WRITE,ciagly_test[5],reinterpret_cast<uint64_t>(samples),frames));
                if(n<0){++ciagly_test[8];break;}ciagly_test[6]+=uint64_t(n);
            }
        }
        // First request after the 60 s inactivity deadline. The initial matrix
        // already retained three notifications in the existing per-PID queue.
        if(now-ostatnie_ciagle_zgloszenie>=61000000000ULL) {
            ostatnie_ciagle_zgloszenie=now;++ciagly_test[3];ciagly_test[4]+=wyslij(z);
        }
        static uint64_t ostatnie_statystyki;
        if(ciagly_test[5] && now-ostatnie_statystyki>=1000000000ULL) {
            ostatnie_statystyki=now;BwsPcmStats stats{};
            if(int64_t(bws_wywolaj(BWS_PCM,PCM_QUERY_STATS,ciagly_test[5],reinterpret_cast<uint64_t>(&stats),sizeof(stats)))==PCM_OK)ciagly_test[7]=stats.consumed;else ++ciagly_test[8];
        }
        if(now-ciagly_test[1]>=130000000000ULL) {
            if(ciagly_test[5])(void)bws_wywolaj(BWS_PCM,PCM_FINISH,ciagly_test[5]);
            ciagly_test[0]=2;aplikacja_probe->ustaw_zadanie_okresowe(8000,sprawdz,okno);
        }
        return;
    }
    if(!etap++) {
        unsigned i=0;
        wyniki_powiadomien[i++]=!wyslij(z,2);
        wyniki_powiadomien[i++]=!wyslij(z,1,sizeof(z)-1);
        wyniki_powiadomien[i++]=!wyslij(z,1,sizeof(z)+1);
        wyniki_powiadomien[i++]=!wyslij(z,1,sizeof(z),1);
        wyniki_powiadomien[i++]=!wyslij(z,1,sizeof(z),0,1);
        z.nag.wersja=2;wyniki_powiadomien[i++]=!wyslij(z);z=zadanie();
        for(auto& c:z.tytul)c='x';wyniki_powiadomien[i++]=!wyslij(z);z=zadanie();
        z.tresc[0]=char(0xC0);z.tresc[1]=char(0xAF);wyniki_powiadomien[i++]=!wyslij(z);z=zadanie();
        z.typ=4;wyniki_powiadomien[i++]=!wyslij(z);z=zadanie();
        z.timeout_ms=0;wyniki_powiadomien[i++]=!wyslij(z);z=zadanie();
        for(unsigned type=0;type<3;++type){z.typ=type;wyniki_powiadomien[i++]=wyslij(z);}
        unsigned odrzucone=0;for(unsigned n=0;n<5000;++n)odrzucone+=!wyslij(z);
        wyniki_powiadomien[i++]=odrzucone;
        BwsPowiadomieniaListaV1 lista{};
        wyniki_powiadomien[15]=bws_wywolaj(BWS_POWIADOMIENIA,BWS_POW_POL_POBIERZ,reinterpret_cast<uint64_t>(&lista),sizeof(lista),0)==BWS_ZAS_BRAK_UPRAWNIEN;
        wyniki_powiadomien[16]=!gui_ustaw_dymek_systemowy(true,0,0,100,100);
        wyniki_powiadomien[17]=!ipc_close(ENDPOINT);
        wyniki_powiadomien[23]=1;
        static_cast<Okno*>(okno)->ustaw_tytul("Testpowiadomien - etap 1");
        aplikacja_probe->ustaw_zadanie_okresowe(8000,sprawdz,okno);
    } else if(etap==2) {
        z.typ=3;wyniki_powiadomien[14]=wyslij(z);wyniki_powiadomien[23]=2;
        static_cast<Okno*>(okno)->ustaw_tytul("Testpowiadomien - etap 2");
    }
}
extern "C" __attribute__((noreturn)) void _start() {
    AplikacjaGUI app;Okno okno("Testpowiadomien",600,260);
    aplikacja_probe=&app;
    auto* panel=new Panel(Orientacja::Pionowa);
    panel->dodaj<Etykieta>("Diagnostyka IPC powiadomień. Wyniki odczytuje test QEMU.");
    przycisk_flood=&panel->dodaj<Przycisk>("Wyślij 5000 żądań");
    przycisk_flood->przy_kliknieciu(powtorz_flood);
#ifdef BURSZTYN_DIAG_MANUAL_MATRIX
    przycisk_matrix=&panel->dodaj<Przycisk>("Uruchom macierz IPC");
    przycisk_matrix->przy_kliknieciu([](Przycisk* p,void* w){
        matrix_gotowa=true;aplikacja_probe->ustaw_zadanie_okresowe(1,sprawdz,w);
        (void)p;
    },&okno);
#endif
    przycisk_ciagly=&panel->dodaj<Przycisk>("Test ciągły: powiadomienia i dźwięk");
    przycisk_ciagly->przy_kliknieciu(uruchom_ciagly,&okno);
    okno.ustaw_kontrolke_glowna(panel);
    app.ustaw_zadanie_okresowe(
#ifdef BURSZTYN_DIAG_MANUAL_MATRIX
        8000,
#else
        1,
#endif
        sprawdz,&okno);
    (void)app.uruchom(okno);bws_zakoncz_proces();
}
