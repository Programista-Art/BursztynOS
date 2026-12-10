#pragma once
#include "support_ui.h"
namespace SettingsUI {
class DevelopersPage : public Panel {
public:
 SupportData::Category* data;
 SupportPane* pane;Etykieta *heading,*subtitle;Przycisk* reload;
 DevelopersPage(){
  ustaw_uklad_automatyczny(false);ustaw_wypelnienie({0,0,0,0});
  data=new SupportData::Category;
  heading=&dodaj<Etykieta>("Programiści");subtitle=&dodaj<Etykieta>("Programiści współtworzący Bursztyn OS");
  heading->ustaw_wypelnienie({0,0,0,0});subtitle->ustaw_wypelnienie({0,0,0,0});
  pane=&dodaj<SupportPane>();pane->rows.category=data;pane->rows.column="Imię i nazwisko";
  reload=&dodaj<Przycisk>("Odśwież");
  reload->przy_kliknieciu([](Przycisk*,void* p){static_cast<DevelopersPage*>(p)->refresh();},this);
 }
 ~DevelopersPage()override{delete data;}
 void refresh(){
  if(!data){pane->status->ustaw_tekst("Nie udało się wczytać listy programistów.");return;}
  // Replace rather than retain stale names after a failed refresh.
  data->count=0;data->loaded=false;
  bool ok=SupportData::reload_path(*data,"/dane/programisci/programisci.txt",pobierz_rozmiar_pliku,
   [](const char* path,char* out,uint32_t bytes,size_t* got){uint32_t n=0;bool ok=czytaj_fragment_pliku(path,0,out,bytes,&n);*got=n;return ok;});
  if(!ok || data->rejected){data->count=0;pane->status->ustaw_tekst("Nie udało się wczytać listy programistów.");}
  else pane->status->ustaw_tekst(data->count?"":"Lista programistów jest obecnie pusta.");
  pane->table->ustaw_dostawce(&pane->rows);pane->table->uniewaznij();
 }
 void rozmiesc(Prostokat r)override{
  Panel::rozmiesc(r);auto s=skala_dpi_;int pad=ContentInset*s,gap=12*s,line=CzcionkaUI::pobierz_wysokosc(s);
  int w=r.szerokosc-2*pad;if(w<0)w=0;
  int button=reload->zmierz({w,r.wysokosc}).wysokosc;if(button<line+12*s)button=line+12*s;
  heading->rozmiesc({pad,pad,w,line});subtitle->rozmiesc({pad,pad+line+gap,w,line});
  int y=pad+2*(line+gap),h=r.wysokosc-pad-y-gap-button;if(h<0)h=0;
  pane->rozmiesc({pad,y,w,h});reload->rozmiesc({pad,y+h+gap,CzcionkaUI::zmierz_tekst("Odśwież",s)+32*s,button});
 }
};
}
