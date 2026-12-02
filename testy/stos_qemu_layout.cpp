// Host-only layout observer. Offsets and rectangles; no guest code changes.
#include <cstdio>
#include <cstddef>
#include <cstdlib>
#include <new>
#define BSF_NATIVE 1
#define private public
#define protected public
#define AKTOWKA_HOST_TEST 1
#include "bursztyn_ui/bursztyn_ui.h"
#include "programy/eksplorator/eksplorator-plikow.cpp"
#include "programy/menedzer_zadan/okno.h"
#include "jadro/gui/zasobnik_panele.h"
#undef private
#undef protected
int main(int argc,char** argv){
 if(argc==5){AktowkaWindow w;w.x=atoi(argv[1]);w.y=atoi(argv[2]);w.w=atoi(argv[3]);w.h=atoi(argv[4]);auto l=calculate_layout(w);printf("{");bool first=true;
  auto r=[&](const char* n,Rect q){printf("%s\"%s\":[%d,%d,%d,%d]",first?"":",",n,q.x,q.y,q.w,q.h);first=false;};
  r("path",l.path);r("new_folder",l.new_folder);r("new_file",l.new_file);r("move",l.move);r("rename",l.rename);r("list",l.list_body);printf(",\"row\":%d}\n",ROW_H);return 0;}
 printf("{\"model_size\":%zu,\"model_path\":%zu,\"model_status\":%zu,\"entries\":%zu,\"order\":%zu,\"count\":%zu,\"scroll\":%zu,\"entry_size\":%zu,\"entry_name\":%zu,\"entry_dir\":%zu,",sizeof(AktowkaModel),offsetof(AktowkaModel,path_),offsetof(AktowkaModel,status_),offsetof(AktowkaModel,entries_),offsetof(AktowkaModel,order_),offsetof(AktowkaModel,visible_count_),offsetof(AktowkaModel,scroll_),sizeof(Entry),offsetof(Entry,name),offsetof(Entry,directory));
 printf("\"devices\":%zu,\"device_count\":%zu,\"device_samples\":%zu,",offsetof(MenedzerZadan::OknoMenedzera,urzadzenia_),offsetof(MenedzerZadan::ModelUrzadzen,liczba_dyskow_),offsetof(MenedzerZadan::ModelUrzadzen,probki_));
 printf("\"tray_layout\":%zu,\"tray_count\":%zu,\"tray_slots\":%zu,\"tray_rects\":%zu,\"tray_list_ok\":%zu,\"tray_list\":%zu}\n",offsetof(Zasobnik::Kontroler,uklad),offsetof(Zasobnik::Uklad,liczba),offsetof(Zasobnik::Uklad,sloty),offsetof(Zasobnik::Uklad,prostokaty),offsetof(Zasobnik::Kontroler,dane)+offsetof(Zasobnik::Dane,lista_ok),offsetof(Zasobnik::Kontroler,dane)+offsetof(Zasobnik::Dane,lista));
}
