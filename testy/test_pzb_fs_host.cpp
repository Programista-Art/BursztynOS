#define BURSZTYN_ROZLICZANIE_IO_HOST 1
#include "../jadro/bws/rozliczanie_io.h"
// Host nie wykonuje CLI/STI. Decyzje dostepu pozostaja rzeczywistym kodem BWS.
inline void rozliczanie_io_pliku(int pid,RozliczanieIo::Rodzaj r,uint64_t n){
    RozliczanieIo::dodaj(RozliczanieIo::g_tabela,pid,1,1,r,n);
}
#include "pzb_fs_harness.h"
int main(){
    std::vector<uint8_t> ram(16*1024*1024);inicjalizuj_psf(ram.data(),ram.size());
    CHECK(utworz_katalog_z_pzb("/uzytkownicy",4));CHECK(utworz_katalog_z_pzb("/uzytkownicy/ala",4));
    CHECK(utworz_katalog_z_pzb("/uzytkownicy/ala/docelowy",4));
    CHECK(utworz_katalog_z_pzb("/uzytkownicy/ala/Ustawienia",4));CHECK(utworz_katalog_z_pzb("/uzytkownicy/ala/Ustawienia/proba",4));
    const char* path="/uzytkownicy/ala/tekst.txt";CHECK(utworz_plik_z_pzb(path,4));CHECK(zapisz_do_pliku(path,"abc",3));
    proces_t p{};p.pid=2;p.poziom_zaufania=4;strcpy(p.sciezka_pliku,"/programy/proba.cebula/proba.bur");
    uint64_t base=PRAWO_GUI|PRAWO_PLIKI_CZYTAJ|PRAWO_PLIKI_ZAPISZ|PRAWO_USTAWIENIA_APLIKACJI;
    CHECK(PzbDomeny::tabela.dodaj({2,1},{0,0},base,true,true));auto id=PzbDomeny::tabela.proces({2,1})->domena;
    p.uprawnienia=PzbDomeny::tabela.efektywne({2,1});char buf[256]{};BwsMetadanePliku meta{};
    CHECK(bws_czytaj_plik(p,(uint64_t)path,(uint64_t)buf,sizeof buf));CHECK(bws_pobierz_metadane(p,(uint64_t)path,(uint64_t)&meta));
    CHECK(PzbDomeny::tabela.ustaw_domeny({2,1},id,PRAWO_PLIKI_ZAPISZ));p.uprawnienia=PzbDomeny::tabela.efektywne({2,1});
    CHECK(!bws_zapisz_plik(p,(uint64_t)path,(uint64_t)"x",1));
    CHECK(!bws_zapisz_fragment_pliku(p,(uint64_t)path,0,(uint64_t)"x",1));
    CHECK(!bws_utworz_plik(p,(uint64_t)"/uzytkownicy/ala/nowy.txt"));
    CHECK(!bws_utworz_katalog(p,(uint64_t)"/uzytkownicy/ala/nowy"));
    CHECK(!bws_usun_twor(p,(uint64_t)path));CHECK(!bws_zmien_nazwe(p,(uint64_t)path,(uint64_t)"inny.txt"));
    CHECK(!bws_przenies(p,(uint64_t)path,(uint64_t)"/uzytkownicy/ala/docelowy"));
    CHECK(!bws_kopiuj_twor(p,(uint64_t)path,(uint64_t)"/uzytkownicy/ala/docelowy"));CHECK(content(path)=="abc");
    // Osobne prawo ustawien pozostaje celowo aktywne przy cofnieciu samego zapisu ogolnego.
    CHECK(bws_utworz_plik(p,(uint64_t)"/uzytkownicy/ala/Ustawienia/proba/config"));
    CHECK(PzbDomeny::tabela.ustaw_domeny({2,1},id,PRAWO_PLIKI_ZAPISZ|PRAWO_USTAWIENIA_APLIKACJI));p.uprawnienia=PzbDomeny::tabela.efektywne({2,1});
    CHECK(!bws_zapisz_plik(p,(uint64_t)"/uzytkownicy/ala/Ustawienia/proba/config",(uint64_t)"x",1));
    CHECK(bws_czytaj_plik(p,(uint64_t)path,(uint64_t)buf,sizeof buf));
    CHECK(PzbDomeny::tabela.ustaw_domeny({2,1},id,PRAWO_PLIKI_CZYTAJ));p.uprawnienia=PzbDomeny::tabela.efektywne({2,1});
    CHECK(!bws_czytaj_plik(p,(uint64_t)path,(uint64_t)buf,sizeof buf));
    CHECK(!bws_czytaj_fragment_pliku(p,(uint64_t)path,0,(uint64_t)buf,1));
    CHECK(!bws_pobierz_metadane(p,(uint64_t)path,(uint64_t)&meta));
    CHECK(!bws_rozmiar_pliku(p,(uint64_t)path));CHECK(!bws_wylistuj_katalog(p,(uint64_t)"/uzytkownicy/ala",(uint64_t)buf,sizeof buf));
    for(int i=0;i<2000;++i)CHECK(!bws_czytaj_plik(p,(uint64_t)path,(uint64_t)buf,sizeof buf));
    Tarcza::Migawka log;Tarcza::dziennik.pobierz(log);CHECK(log.liczba==64&&log.nadpisane>0);
    CHECK(PzbDomeny::tabela.ustaw_domeny({2,1},id,0));p.uprawnienia=PzbDomeny::tabela.efektywne({2,1});
    CHECK(bws_czytaj_plik(p,(uint64_t)path,(uint64_t)buf,sizeof buf));CHECK(bws_zapisz_fragment_pliku(p,(uint64_t)path,0,(uint64_t)"Z",1));CHECK(content(path)=="Zbc");
    // Rzeczywisty schowek plikow: nadawca, rewizja przy odbiorze i bariera po wydaniu danych.
    proces_t odbiorca=p;odbiorca.pid=3;
    CHECK(PzbDomeny::tabela.dodaj({3,1},{0,0},base,true,false));
    CHECK(bws_ustaw_schowek_plikow(p,(uint64_t)path,BWS_SCHOWEK_COPY,1));
    CHECK(PzbDomeny::tabela.ustaw_domeny({2,1},id,PRAWO_PLIKI_CZYTAJ));
    BwsSchowekPlikow sch{};CHECK(!bws_pobierz_schowek_plikow(odbiorca,(uint64_t)&sch,0,0));
    CHECK(PzbDomeny::tabela.ustaw_domeny({2,1},id,0));
    CHECK(!bws_pobierz_schowek_plikow(odbiorca,(uint64_t)&sch,0,0)); // przywrocenie nie ozywia starego zadania
    CHECK(bws_ustaw_schowek_plikow(p,(uint64_t)path,BWS_SCHOWEK_COPY,1));
    for(unsigned i=0;i<1000;++i)CHECK(bws_pobierz_schowek_plikow(odbiorca,(uint64_t)&sch,0,0,1));
    CHECK(sch.sciezka[0]==0&&sch.generacja&&sch.zarezerwowane==1&&sch.operacja==BWS_SCHOWEK_COPY);
    CHECK(!PzbDomeny::tabela.ma_delegacje(id));
    CHECK(!bws_pobierz_schowek_plikow(odbiorca,(uint64_t)&sch,9,0));CHECK(!PzbDomeny::tabela.ma_delegacje(id));
    CHECK(!bws_pobierz_schowek_plikow(odbiorca,(uint64_t)&sch,0,0,2));CHECK(!PzbDomeny::tabela.ma_delegacje(id));
    CHECK(bws_pobierz_schowek_plikow(odbiorca,(uint64_t)&sch,0,0));CHECK(!strcmp(sch.sciezka,path));
    CHECK(!PzbDomeny::tabela.ustaw_domeny({2,1},id,PRAWO_PLIKI_ZAPISZ)); // wydana delegacja: brak falszywego sukcesu
    CHECK(PzbDomeny::tabela.ma_delegacje(id,PRAWO_PLIKI_ZAPISZ));
    PzbDomeny::tabela.usun({3,1});CHECK(PzbDomeny::tabela.ustaw_domeny({2,1},id,PRAWO_PLIKI_ZAPISZ));
    CHECK(!bws_ustaw_schowek_plikow(p,(uint64_t)path,BWS_SCHOWEK_COPY,1));
    CHECK(PzbDomeny::tabela.ustaw_domeny({2,1},id,0));PzbDomeny::tabela.usun({2,1});
    CHECK(PzbDomeny::tabela.dodaj({2,2},{0,0},base,true,true));
    CHECK(!bws_pobierz_schowek_plikow(odbiorca,(uint64_t)&sch,0,0));
    printf("PASS: rzeczywiste BWS plikowe + domena, %u asercji, prywatne ustawienia, odczyt/zapis/przywracanie, pelny dziennik\n",checks);
}
