#include <cstddef>
#include <cstdio>
#include "bursztyn_ui/bursztyn_ui.h"
#define private public
#include "programy/tarcza/okno.h"
#undef private
int main(){
 std::printf("{\"OknoTarczy.zdarzenia2\":%zu,\"OknoTarczy.polityki2\":%zu,\"ZdarzenieV2.size\":%zu}\n",offsetof(TarczaUI::OknoTarczy,zdarzenia2),offsetof(TarczaUI::OknoTarczy,polityki2),sizeof(Tarcza::ZdarzenieV2));
}
