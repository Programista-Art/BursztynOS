#include "bursztyn_ui/usluga_ui_protokol.h"
#include "jadro/gui/bezczynnosc.h"
#include "jadro/bws/pzb_wejscie.h"
#include "jadro/gui/instalator_format.h"
#include "jadro/bws/powiadomienia.h"
#include "jadro/bws/zasobnik_jadro.h"
#include <cassert>
#include <cstring>
#include <cstdio>
int main() {
    using namespace BursztynUI::UslugaUi;
    PowiadomienieZadanie z{};
    wypelnij_naglowek(&z.nag,Rodzaj::PowiadomieniePokaz,0);
    z.timeout_ms=4000;std::strcpy(z.tytul,"Zażółć");
    assert(powiadomienie_poprawne(z));
    z.nag.wersja=2;assert(!powiadomienie_poprawne(z));z.nag.wersja=1;
    std::strcpy(z.tresc,"\xED\xA0\x80");assert(!powiadomienie_poprawne(z));
    assert(!koperta_poprawna(1,1,0,0,sizeof(z)));
    assert(!koperta_poprawna(1,0,1,0,sizeof(z)));
    assert(!koperta_poprawna(1,0,0,0,sizeof(z)-1));
    assert(!Bezczynnosc::termin(0,UINT64_MAX,60));
    assert(!Bezczynnosc::termin(0,60000000000ULL,60));
    assert(!Bezczynnosc::termin(UINT64_MAX,0,0));
    assert(Bezczynnosc::termin(UINT64_MAX,UINT64_MAX-60000000000ULL,60));
    assert(!Bezczynnosc::parsuj("6000",4));
    Bezczynnosc::zatwierdzony_prog=60;Bezczynnosc::konfiguracja_zmieniona=false;
    Bezczynnosc::po_zapisie("300",3,true,false);
    assert(Bezczynnosc::zatwierdzony_prog==60 && !Bezczynnosc::konfiguracja_zmieniona);
    Bezczynnosc::po_zapisie("300",3,false,true);
    assert(Bezczynnosc::zatwierdzony_prog==60 && !Bezczynnosc::konfiguracja_zmieniona);
    Bezczynnosc::po_zapisie("300",3,true,true);
    assert(Bezczynnosc::zatwierdzony_prog==300 && Bezczynnosc::konfiguracja_zmieniona);
    Bezczynnosc::po_zapisie("6000",4,true,true);assert(Bezczynnosc::zatwierdzony_prog==0);
    uint32_t runtime=60;assert(Bezczynnosc::odbierz(runtime) && runtime==0);
    Bezczynnosc::zatwierdz(300);assert(Bezczynnosc::odbierz(runtime) && runtime==300);
    Bezczynnosc::konfiguracja_zmieniona=true; // spóźnione powiadomienie bez nowej publikacji
    Bezczynnosc::po_zapisie("600",3,true,false);
    assert(!Bezczynnosc::odbierz(runtime) && runtime==300);
    Bezczynnosc::wygaszony=true;assert(Bezczynnosc::klawisz_wybudzenia(1,true));
    Bezczynnosc::wygaszony=false;assert(Bezczynnosc::klawisz_wybudzenia(1,true));
    assert(Bezczynnosc::klawisz_wybudzenia(1,false));assert(!Bezczynnosc::tlum_tekst());
    assert(!Bezczynnosc::liczba_klawiszy_fizycznych);
    // Router operatora widzi fizyczny make/break nawet gdy gest wybudzenia
    // jest pochloniety; kolejny make ma byc nowa akcja, repeat nigdy nie.
    PzbWejscie::Router router;
    Bezczynnosc::wygaszony=true;
    assert(router.klawisz(28,true) && Bezczynnosc::klawisz_wybudzenia(28,true));
    Bezczynnosc::wygaszony=false;
    assert(!router.klawisz(28,true) && Bezczynnosc::klawisz_wybudzenia(28,true));
    assert(!router.klawisz(28,false) && Bezczynnosc::klawisz_wybudzenia(28,false));
    assert(router.klawisz(28,true) && !Bezczynnosc::klawisz_wybudzenia(28,true));
    assert(!router.klawisz(28,false) && !Bezczynnosc::klawisz_wybudzenia(28,false));
    Bezczynnosc::klawisz_wybudzenia(2,true);Bezczynnosc::klawisz_wybudzenia(2,true);assert(Bezczynnosc::liczba_klawiszy_fizycznych==1);
    Bezczynnosc::klawisz_wybudzenia(2,false);assert(!Bezczynnosc::liczba_klawiszy_fizycznych);
    PopupAutoryzacja::Wywolujacy ordinary{PRAWO_GUI,PZB_UZYTKOWNIK,"/menedzer_okien.bur",64,false};
    assert(ZasobnikJadro::moze_zglaszac(ordinary));assert(!ZasobnikJadro::menedzer_okien(ordinary));
    ordinary.prawa=0;assert(!ZasobnikJadro::moze_zglaszac(ordinary));
    Powiadomienia::Kolejka q;
    for(unsigned i=0;i<3;++i)assert(q.dodaj_aplikacji(1,"probe",0,"t",2,"",1,100,nullptr,4000,1)==BWS_ZAS_OK);
    q.posprzataj_proces(1);assert(!q.liczba());
    assert(q.dodaj_aplikacji(1,"probe",0,"t",2,"",1,101,nullptr,4000,2)==BWS_ZAS_LIMIT);
    Powiadomienia::Kolejka flood;
    for(unsigned i=0;i<10000;++i){auto pid=1+i%15;auto r=flood.dodaj_aplikacji(pid,"probe",0,"t",2,"",1,100,nullptr,4000,i+1);
        assert(r==(i<24?BWS_ZAS_OK:BWS_ZAS_LIMIT));flood.posprzataj_proces(pid);assert(!flood.liczba());}
    assert(instalator_postep_nowy(92,100,false)==99);
    assert(!instalator_etap_postepu_poprawny(POSTEP_GALERIA,POSTEP_TAPETY));
    std::puts("Stage 2B core PASS; 10000 flood cycles, PID generation, UTF-8, wake gesture, timer boundaries, progress");
}
