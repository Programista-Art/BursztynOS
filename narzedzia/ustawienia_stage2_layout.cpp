#include <cstdio>
#include <cstddef>
#define BSF_NATIVE 1
#define private public
#define protected public
#include "programy/ustawienia/layout.h"
#include "programy/ekran/ekran_okno.h"
#include "jadro/bws/powiadomienia.h"
#undef private
#undef protected
#define FIELD(t,f) printf("\"" #t "." #f "\":%zu,",offsetof(t,f))
int main(){
 using namespace SettingsUI;using namespace BursztynUI;
 printf("{");FIELD(Kontrolka,obszar_ekranu_);FIELD(Kontrolka,tekst_);FIELD(Kontrolka,czy_wlaczona_);
 FIELD(Kontrolka,skala_dpi_);FIELD(PowierzchniaPopup,zarzadca_);
 printf("\"sizeof_toast\":%zu,",sizeof(Powiadomienie));
 FIELD(SystemPage,tarcza);
 FIELD(Body,nav);FIELD(Body,active_category);FIELD(PowerPage,dim_choice);FIELD(PowerPage,sleep_choice);FIELD(PowerPage,save);FIELD(PowerPage,reset);
 FIELD(DevelopersPage,data);FIELD(DevelopersPage,reload);FIELD(SupportData::Category,loaded);FIELD(SupportData::Category,count);
 FIELD(OknoEkranu,skale_);FIELD(OknoEkranu,pending_skala_);FIELD(OknoEkranu,zastosuj_btn_);FIELD(OknoEkranu,zachowaj_btn_);FIELD(OknoEkranu,panel_potwierdzenia_);FIELD(Kontrolka,czy_widoczna_);
 FIELD(Okno,czy_brudne_);
 FIELD(ThemesPage,list);FIELD(ThemesPage,apply);FIELD(ThemesPage,entries);FIELD(ThemesPage,selected);FIELD(ThemesPage,count);FIELD(BursztynMotyw,id);
 FIELD(Powiadomienie,wiadomosc_);FIELD(Powiadomienie,tytul_);
 FIELD(Powiadomienia::Kolejka,wpisy_);FIELD(Powiadomienia::Kolejka,uzyte_);FIELD(Powiadomienia::Kolejka,globalne_);
 FIELD(Powiadomienia::Kolejka::Limit,w_oknie);FIELD(Powiadomienia::Kolejka::Limit,okno_od);
 FIELD(BwsPowiadomienieV1,pid);FIELD(BwsPowiadomienieV1,zrodlo);
 printf("\"sizeof_powiadomienie\":%zu,",sizeof(BwsPowiadomienieV1));
 printf("\"window_minimized\":%u,\"window_maximized\":%u,",GUI_OKNO_ZMINIMALIZOWANE,GUI_OKNO_ZMAKSYMALIZOWANE);
 printf("\"end\":0}\n");
}
