#define BURSZTYN_PZB_MODEL_TEST
#include "pzb_operator.h"
#include <cassert>
#include <cstdio>
int main(){
 using namespace PzbPolityka;using PzbDomeny::Tozsamosc;
 PzbOperator::Bramka b;Tozsamosc a{2,20};Zadanie z{1,PRZYGOTUJ,3,0,30,1,2,4,0},out{};
 assert(b.przygotuj(a,z,1,true)==BRAK_INTERAKCJI);
 b.wejscie(a,10);assert(b.przygotuj(a,z,10,false)==BRAK_INTERAKCJI);
 auto token=b.przygotuj(a,z,10,true);assert(token>=PIERWSZE_POTWIERDZENIE);
 z.operacja=ZATWIERDZ;z.potwierdzenie=token;
 assert(b.zatwierdz(a,z,11,true,out)==BRAK_INTERAKCJI);
 b.wejscie(a,12);assert(b.zatwierdz(a,z,12,true,out)==ZLE_POTWIERDZENIE);
 auto przygotuj=[&](uint64_t t){b.wejscie(a,t);auto q=z;q.operacja=PRZYGOTUJ;q.potwierdzenie=0;z.potwierdzenie=b.przygotuj(a,q,t,true);assert(z.potwierdzenie>=PIERWSZE_POTWIERDZENIE);};
 przygotuj(20);b.wejscie(a,21);assert(b.zatwierdz(a,z,21,true,out)==OK);
 assert(out.domena==1&&out.ograniczenia==4);
 assert(b.zatwierdz(a,z,21,true,out)==ZLE_POTWIERDZENIE);
 przygotuj(30);b.wejscie(a,31);++z.domena;assert(b.zatwierdz(a,z,31,true,out)==ZLE_POTWIERDZENIE);--z.domena;
 przygotuj(40);b.wejscie(a,41);assert(b.zatwierdz({2,21},z,41,true,out)==ZLE_POTWIERDZENIE);
 przygotuj(50);b.wejscie(a,51);assert(b.zatwierdz({3,20},z,51,true,out)==ZLE_POTWIERDZENIE);
 przygotuj(60);b.wejscie(a,61);b.anuluj(a);assert(b.zatwierdz(a,z,61,true,out)==ZLE_POTWIERDZENIE);
 przygotuj(70);b.wejscie(a,8000);assert(b.zatwierdz(a,z,8000,true,out)==ZLE_POTWIERDZENIE);
 b.wejscie(a,10000);assert(b.przygotuj(a,z,12000,true)==BRAK_INTERAKCJI);
 assert(b.przygotuj({0,1},z,1,true)==BRAK_INTERAKCJI);
 // Zdarzenie utworzone przed przygotowaniem, lecz odebrane pozniej, nie jest potwierdzeniem.
 b.wejscie(a,13000,100);auto q=z;q.operacja=PRZYGOTUJ;q.potwierdzenie=0;
 z.potwierdzenie=b.przygotuj(a,q,13000,true,200);assert(z.potwierdzenie>=PIERWSZE_POTWIERDZENIE);
 b.wejscie(a,13001,150);assert(b.zatwierdz(a,z,13001,true,out)==BRAK_INTERAKCJI);
 PzbDomeny::Tabela t;const auto base=PRAWO_SIEC|PRAWO_PLIKI_CZYTAJ;
 assert(t.dodaj({1,1},{0,0},base,true,true));auto id=t.proces({1,1})->domena;auto rev=t.domena(id)->rewizja;
 assert(t.dodaj({2,2},{0,0},base,true,true));
 assert(!t.zarejestruj_delegacje({1,9},{2,2},PRAWO_SIEC));
 assert(t.zarejestruj_delegacje({1,1},{2,2},PRAWO_SIEC));assert(t.ma_delegacje(id,PRAWO_SIEC));
 assert(!t.ustaw_domeny({1,1},id,PRAWO_SIEC));assert(t.ustaw_domeny({1,1},id,PRAWO_PLIKI_CZYTAJ));
 assert(t.domena(id)->rewizja>rev);
 t.usun({1,1});assert(!t.domena(id)&&t.liczba_rezerwacji()==0);
 assert(t.dodaj({1,3},{0,0},base,true,true));assert(t.proces({1,3})->domena!=id);
 t.usun({2,99});assert(t.proces({2,2}));t.usun({2,2});assert(!t.domena(id));
 // Odbiorca z potomkiem i zagniezdzona delegacja nie zwalniaja ograniczenia za wczesnie.
 PzbDomeny::Tabela n;for(uint32_t p=1;p<=3;++p)assert(n.dodaj({p,1},{0,0},base,true,true));
 auto orig=n.proces({1,1})->domena;assert(n.zarejestruj_delegacje({1,1},{2,1},PRAWO_SIEC));
 assert(n.dodaj({4,1},{2,1},base,false,true));
 assert(n.zarejestruj_delegacje({2,1},{3,1},PRAWO_SIEC));n.usun({2,1});assert(n.ma_delegacje(orig));
 n.usun({4,1});assert(n.ma_delegacje(orig));assert(!n.ustaw_domeny({1,1},orig,PRAWO_SIEC));
 n.usun({3,1});assert(!n.ma_delegacje(orig));assert(n.ustaw_domeny({1,1},orig,PRAWO_SIEC));
 PzbDomeny::Tabela cykl;assert(cykl.dodaj({1,1},{0,0},base,true,true));assert(cykl.dodaj({2,1},{0,0},base,true,true));
 auto c1=cykl.proces({1,1})->domena,c2=cykl.proces({2,1})->domena;
 assert(cykl.zarejestruj_delegacje({1,1},{2,1},PRAWO_SIEC));assert(cykl.zarejestruj_delegacje({2,1},{1,1},PRAWO_SIEC));
 cykl.usun({1,1});cykl.usun({2,1});assert(!cykl.domena(c1)&&!cykl.domena(c2));
 // Zatrzymane obce zadania zajmuja domeny bez procesu pierwotnego. Limit jest fail-closed.
 PzbDomeny::Tabela pelna;assert(pelna.dodaj({2,1},{0,0},base,true,false));
 for(uint64_t g=1;g<=1000;++g){assert(pelna.dodaj({1,g},{0,0},base,true,true));assert(pelna.zarejestruj_delegacje({1,g},{2,1},PRAWO_SIEC));pelna.usun({1,g});}
 assert(pelna.liczba_rezerwacji()==0&&pelna.wolne_domeny()==15);
 assert(pelna.dodaj({1,1001},{0,0},base,true,true));pelna.usun({2,1});assert(pelna.proces({1,1001}));
 // Wyczerpanie 32 rezerwacji nie publikuje czesciowej delegacji.
 PzbDomeny::Tabela limit;for(uint32_t pid=1;pid<16;++pid)assert(limit.dodaj({pid,1},{0,0},base,true,true));
 unsigned ile=0;bool odrzucono=false;
 for(uint32_t a=1;a<16&&!odrzucono;++a)for(uint32_t c=1;c<16;++c)if(a!=c){
  bool ok=limit.zarejestruj_delegacje({a,1},{c,1},PRAWO_SIEC);if(!ok){assert(ile==32);odrzucono=true;break;}++ile;
 }
 assert(odrzucono);
 // Utrata i odzyskanie fokusu nie ożywia potwierdzenia. Repeat nie jest nowym make.
 przygotuj(14000);b.wejscie(a,14001);assert(b.zatwierdz(a,z,14001,true,out,3)==ZLE_POTWIERDZENIE);
 PzbWejscie::Router input;assert(input.klawisz(28,true));assert(!input.klawisz(28,true));assert(!input.klawisz(28,false));assert(input.klawisz(28,true));
 assert(input.klawisz(0x10028,true));assert(!input.klawisz(UINT32_MAX,true));
 auto epoch=input.epoka();input.zmiana_fokusu(77);input.zmiana_fokusu(78);assert(input.epoka()==epoch+2&&input.od()==78);
 puts("PASS: nowa interakcja, fokus, potwierdzenia, anulowanie, TTL, PID reuse, obca delegacja i zycie domeny");
}
