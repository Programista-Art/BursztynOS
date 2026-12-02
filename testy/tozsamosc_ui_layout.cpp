#include <cstdio>
#include <cstddef>
#define BSF_NATIVE 1
#define private public
#define protected public
#include "bursztyn_ui/bursztyn_ui.h"
#include "jadro/bws/bws_api.h"
#include "programy/tarcza/okno.h"
#undef private
#undef protected
int main(){printf("{\"identity\":%zu,\"details\":%zu,\"details_identity\":%zu}\n",offsetof(TarczaUI::OknoTarczy,tozsamosc),offsetof(TarczaUI::OknoTarczy,szczegoly),offsetof(TarczaUI::Dane,tozsamosc));}
