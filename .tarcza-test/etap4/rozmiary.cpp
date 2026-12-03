#define BURSZTYN_PZB_MODEL_TEST
#include "pzb_delegacja.h"
#include "pzb_operator.h"
#include "tarcza.h"
#include <cstdio>
int main(){printf("{\"domeny_rezerwacje\":%zu,\"konteksty\":%zu,\"operator\":%zu,\"router\":%zu,\"dziennik\":%zu,\"migawka112v2\":%zu}\n",sizeof(PzbDomeny::Tabela),sizeof(PzbDelegacja::Tabela),sizeof(PzbOperator::Bramka),sizeof(PzbWejscie::Router),sizeof(Tarcza::Dziennik),sizeof(Tarcza::MigawkaV2));}
