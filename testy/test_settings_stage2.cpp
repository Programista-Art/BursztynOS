#include "bursztyn_ui_host_fixture.h"
#include "../programy/ustawienia/power_ui.h"
#include "../bsf/runtime.h"
#include "../programy/ustawienia/layout.h"
#include "../jadro/gui/bezczynnosc.h"
#include "../jadro/bws/powiadomienia.h"
#include "../jadro/gui/zasobnik_toast.h"
#include <string>
#include <limits>

static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x); abort(); } } while(0)
struct DialogProbe : BursztynUI::OknoDialogowe {
    using OknoDialogowe::OknoDialogowe;
    size_t lines()const{return liczba_linii_;}
    const char* line(size_t i)const{return linie_[i].tekst;}
};
static bool zapis_ok = true;
static std::string zapis;
static BursztynUI::UslugaUi::PowiadomienieZadanie ostatnie{};
bool ustawienia_zapisz(const char* app,const char* key,const char* value) {
    CHECK(!strcmp(app,"ustawienia")); CHECK(!strcmp(key,"wygaszanie"));
    if (zapis_ok) zapis=value;
    return zapis_ok;
}
bool ustawienia_wczytaj(const char*,const char*,char*,uint32_t){return false;}
static uint64_t transport(uint64_t nr,uint64_t endpoint,uint64_t msg,uint64_t,uint64_t) {
    CHECK(nr==BWS_IPC_SEND);CHECK(endpoint==BursztynUI::UslugaUi::ENDPOINT);
    auto& d=*reinterpret_cast<const BwsIpcWyslij*>(msg);
    CHECK(d.wersja==1&&!d.flagi&&!d.shm_handle&&d.rozmiar==sizeof(ostatnie));
    memcpy(&ostatnie,reinterpret_cast<const void*>(d.dane),sizeof(ostatnie));
    CHECK(BursztynUI::UslugaUi::powiadomienie_poprawne(ostatnie));return 1;
}
int main() {
    {
        using namespace BursztynUI;
        DialogProbe dialog("Ustawienia","",PrzyciskiDialogu::TylkoOk);
        ZarzadcaPopupow popup;
        // Reuse the same early-created native dialog after multiple DPI changes.
        for(unsigned scale:{100U,125U,150U,200U,100U}) {
            SkalaUI dpi=SkalaUI::procent(scale);
            popup.ustaw_skale_dpi(dpi);
            popup.ustaw_geometrie_wlasciciela({0,0,1920,1080},{0,0,1920,1000});
            SettingsUI::przygotuj_informacje(dialog,dpi,true,"Przywrócono domyślne ustawienia energii.");
            CHECK(dialog.pokaz(popup));CHECK(dialog.lines()>0);
            for(size_t i=0;i<dialog.lines();++i)
                CHECK(CzcionkaUI::zmierz_tekst(dialog.line(i),dpi)<=dialog.szerokosc()-84*dpi);
            CHECK(strstr(dialog.line(dialog.lines()-1),"energii.")!=nullptr);
            popup.zamknij();
        }
    }
    BursztynUI::Przycisk selected("Energia"),other("System");
    SettingsUI::zaznacz_nawigacje(selected,true);
    SettingsUI::zaznacz_nawigacje(other,false);
    for(auto state:{BursztynUI::StanWizualny::Normalny,BursztynUI::StanWizualny::Najechany,BursztynUI::StanWizualny::Wcisniety,BursztynUI::StanWizualny::Fokus}) {
        CHECK(selected.styl_stanu(state).tekst==motyw_kolor(MOTYW_KOLOR_AKCENT));
        CHECK(other.styl_stanu(state).tekst==motyw_kolor(MOTYW_KOLOR_TEKST));
    }
    using namespace Bezczynnosc;
    CHECK(parsuj("60",2)==60);CHECK(parsuj("1800",4)==1800);
    const char* bad[]={"", "-60", "60x", "6000", "999999999", "30", " 60", "60\n"};
    for(auto* s:bad)CHECK(parsuj(s,strlen(s))==0);
    CHECK(!termin(60000000000ULL,0,0));CHECK(!termin(59999999999ULL,0,60));
    CHECK(termin(60000000000ULL,0,60));CHECK(!termin(0,1,60));
    CHECK(termin(UINT64_MAX,UINT64_MAX-60000000000ULL,60));
    wejscie(123);CHECK(ostatnie_wejscie_ns==123);
    konfiguracja_zmieniona=false;zmiana_pliku("/tmp/wygaszanie");CHECK(!konfiguracja_zmieniona);
    zmiana_pliku(SCIEZKA);CHECK(konfiguracja_zmieniona);
    g_test_bws_hook=transport;
    {
        SettingsUI::PowerPage page;
        CHECK(!page.sleep_choice->czy_wlaczona());
        page.dim_choice->ustaw_wybrany_indeks(1);page.zapisz();
        CHECK(zapis=="60");CHECK(ostatnie.typ==1);CHECK(strstr(ostatnie.tresc,"Zapisano"));
        zapis_ok=false;page.dim_choice->ustaw_wybrany_indeks(2);page.zapisz();
        CHECK(zapis=="60");CHECK(ostatnie.typ==2);CHECK(strstr(ostatnie.tresc,"Nie udało"));
        zapis_ok=true;page.przywroc_domyslne();
        CHECK(zapis=="0");CHECK(strstr(ostatnie.tresc,"Przywrócono"));
    }
    g_test_bws_hook=nullptr;
    auto z=ostatnie;
    z.nag.wersja=2;CHECK(!BursztynUI::UslugaUi::powiadomienie_poprawne(z));
    z=ostatnie;memset(z.tytul,'x',sizeof(z.tytul));CHECK(!BursztynUI::UslugaUi::powiadomienie_poprawne(z));
    z=ostatnie;z.timeout_ms=UINT32_MAX;CHECK(!BursztynUI::UslugaUi::powiadomienie_poprawne(z));
    z=ostatnie;z.typ=4;CHECK(!BursztynUI::UslugaUi::powiadomienie_poprawne(z));
    Powiadomienia::Kolejka q;
    uint64_t id=0;
    CHECK(q.dodaj_aplikacji(2,"ustawienia",1,"Zapisano",8,"Zażółć",16,1,&id,5000)==BWS_ZAS_OK);
    BwsPowiadomieniaListaV1 l{};q.migawka(l);
    CHECK(l.liczba==1&&l.wpisy[0].pid==2&&l.wpisy[0].zrodlo==BWS_POW_ZRODLO_APLIKACJA);
    auto tekst=Zasobnik::tekst_toastu(l.wpisy[0]);
    CHECK(!strcmp(tekst.tytul,"Aplikacja: Ustawienia"));
    auto spoof=l.wpisy[0];strcpy(spoof.tytul,"System");
    tekst=Zasobnik::tekst_toastu(spoof);CHECK(!strcmp(tekst.tytul,"Aplikacja: Ustawienia"));
    CHECK(strstr(tekst.tresc,"System: "));
    CHECK((l.wpisy[0].flagi>>16)==5000);q.oznacz_przeczytane(id);q.migawka(l);
    CHECK((l.wpisy[0].flagi>>16)==5000&&(l.wpisy[0].flagi&BWS_POW_PRZECZYTANE));
    for(unsigned i=0;i<1000;++i) {
        const uint64_t r=q.dodaj_aplikacji(2,"ustawienia",0,"Test",5,"Test",5,2);
        CHECK(r==(i<2?BWS_ZAS_OK:BWS_ZAS_LIMIT));CHECK(q.liczba()<=3);
    }
    // Pelna koperta IPC, nie tylko typ wiadomosci.
    using namespace BursztynUI::UslugaUi;
    CHECK(koperta_poprawna(1,0,0,0,sizeof(z)));
    CHECK(!koperta_poprawna(2,0,0,0,sizeof(z)));
    CHECK(!koperta_poprawna(1,1,0,0,sizeof(z)));
    CHECK(!koperta_poprawna(1,0,1,0,sizeof(z)));
    CHECK(!koperta_poprawna(1,0,0,1,sizeof(z)));
    for(unsigned n=0;n<512;++n) CHECK(koperta_poprawna(1,0,0,0,n)==(n==sizeof(z)));
    const char* invalid[]={"\xC0\xAF","\xED\xA0\x80","\xF4\x90\x80\x80","\xF0\x80\x80\x80","\x80","\xE2\x82"};
    for(auto* t:invalid){z=ostatnie;strcpy(z.tresc,t);CHECK(!powiadomienie_poprawne(z));}
    z=ostatnie;strcpy(z.tresc,"Zażółć gęślą jaźń");CHECK(powiadomienie_poprawne(z));
    wygaszony=true;CHECK(klawisz_wybudzenia(42,true));CHECK(tlum_tekst());
    wygaszony=false;CHECK(klawisz_wybudzenia(42,true));CHECK(klawisz_wybudzenia(42,false));CHECK(!tlum_tekst());
    CHECK(!klawisz_wybudzenia(42,true));CHECK(!klawisz_wybudzenia(42,false));
    wygaszony=true;CHECK(mysz_wybudzenia(1));wygaszony=false;CHECK(mysz_wybudzenia(1));CHECK(mysz_wybudzenia(0));CHECK(!mysz_wybudzenia(0));
    zatwierdz(300);CHECK(zatwierdzony_prog==300&&konfiguracja_zmieniona);
    Powiadomienia::Kolejka recycled;
    for(unsigned i=0;i<3;++i)CHECK(recycled.dodaj_aplikacji(5,"test",0,"t",2,"",1,100,nullptr,4000,1)==BWS_ZAS_OK);
    recycled.posprzataj_proces(5);CHECK(recycled.liczba()==0);
    CHECK(recycled.dodaj_aplikacji(5,"test",0,"t",2,"",1,101,nullptr,4000,2)==BWS_ZAS_LIMIT);
    CHECK(recycled.dodaj_aplikacji(5,"test",0,"t",2,"",1,30100,nullptr,4000,2)==BWS_ZAS_OK);
    CHECK(recycled.dodaj_aplikacji(5,"test",0,"t",2,"",1,30101,nullptr,4000,3)==BWS_ZAS_OK);
    CHECK(recycled.liczba()==1); // stare pokolenie nie moze przypisac toasta nowemu procesowi
    Powiadomienia::Kolejka flood;
    for(unsigned i=0;i<10000;++i){
        unsigned pid=1+i%15;
        auto r=flood.dodaj_aplikacji(pid,"test",0,"t",2,"",1,100,nullptr,4000,i+1);
        CHECK(r==(i<24?BWS_ZAS_OK:BWS_ZAS_LIMIT));
        flood.posprzataj_proces(pid);CHECK(flood.liczba()==0);
    }
    printf("Settings Stage 2: %u assertions PASS (ASan/UBSan/LSan)\n",checks);
}
