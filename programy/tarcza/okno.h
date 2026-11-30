#pragma once
#include "../menedzer_zadan/model.h"
#include "tarcza.h"
#include "pzb_polityka_api.h"
namespace TarczaUI {
using namespace BursztynUI;
using MenedzerZadan::Tekst;
using MenedzerZadan::Wiersz;
inline const char* poziom(uint32_t p) {
    static const char* n[] = {"0 — Jądro", "1 — Sterowniki", "2 — Usługi systemowe",
        "3 — Aplikacje zaufane", "4 — Aplikacje użytkownika", "5 — Piaskownica"};
    return p < 6 ? n[p] : "Nieznany";
}
struct Prawo { uint64_t bit; const char* nazwa; const char* opis; };
inline constexpr Prawo prawa[] = {
    {PRAWO_PLIKI_CZYTAJ,"Odczyt plików","Odczyt, listowanie i metadane; zasoby czcionek mają osobne wyjątki GUI."},
    {PRAWO_PLIKI_ZAPISZ,"Zapis plików","Zapis, tworzenie, usuwanie i przenoszenie; nadal obowiązuje ochrona zasobów."},
    {PRAWO_SIEC,"Sieć","DNS, ping, HTTP, HTTPS i gniazda TCP; nadal obowiązuje własność gniazda."},
    {PRAWO_GUI,"Interfejs graficzny","Okna i operacje graficzne; nie nadaje uprawnień systemowych."},
    {PRAWO_URUCHOM_PROGRAM,"Uruchamianie programów","Żądanie uruchomienia; loader osobno sprawdza zaufanie i obraz."},
    {PRAWO_SYSTEM_CONFIG,"Konfiguracja systemu","Operacje systemowe dodatkowo ograniczone poziomem PZB."},
    {PRAWO_STEROWNIK,"Sterowniki","Bit uprzywilejowany; nie jest ogólną zgodą na sprzęt."},
    {PRAWO_DEBUG,"Diagnostyka uprzywilejowana","Bit uprzywilejowany; nie oznacza dostępu do pamięci innych procesów."},
    {PRAWO_USTAWIENIA_APLIKACJI,"Własne ustawienia","Zapis w katalogu ustawień własnej aplikacji według reguł jądra."},
    {PRAWO_OKNO_PODRZEDNE,"Okno informacyjne","Ograniczone okno potomne według BWS 101."},
    {PRAWO_ZARZADZANIE_PROCESAMI,"Zarządzanie procesami","Migawki i kończenie procesów z kontrolą generacji i ochrony."},
    {PRAWO_INSPEKCJA_BEZPIECZENSTWA,"Inspekcja bezpieczeństwa","Odczyt procesów i ograniczonego dziennika; bez zmiany praw."}
};
class Dane : public DostawcaDanychTabeli {
public:
    MenedzerZadan::Model& model;
    int rodzaj;
    Tarcza::Migawka* zdarzenia = nullptr;
    PzbPolityka::Migawka* polityki = nullptr;
    const PzbPolityka::Wpis* polityka(const Wiersz* w) const {
        if(w&&polityki)for(uint32_t i=0;i<polityki->liczba&&i<PzbPolityka::MAKS;++i)
            if(polityki->wpisy[i].pid==w->pid&&polityki->wpisy[i].generacja==w->generacja)return &polityki->wpisy[i];
        return nullptr;
    }
    bool tylko_wybrany = false;
    uint32_t kategoria = 0;
    Dane(MenedzerZadan::Model& m, int r):model(m),rodzaj(r){}
    bool pasuje(const Tarcza::Zdarzenie& e) const {
        const auto* w = model.wybrany();
        return (!kategoria || e.kategoria == kategoria) && (!tylko_wybrany ||
            (w && e.pid == w->pid && e.generacja == w->generacja));
    }
    const Tarcza::Zdarzenie* zdarzenie(size_t r) const {
        if (!zdarzenia) return nullptr;
        for (uint32_t i=0;i<zdarzenia->liczba;++i) if(pasuje(zdarzenia->wpisy[i])) {
            if(!r--)return &zdarzenia->wpisy[i];
        }
        return nullptr;
    }
    size_t liczba_wierszy() override {
        if(rodzaj==0)return model.liczba();
        if(rodzaj==1)return model.wybrany()?sizeof(prawa)/sizeof(prawa[0]):0;
        if(rodzaj==2)return model.wybrany()?10:0;
        size_t n=0;if(zdarzenia)for(uint32_t i=0;i<zdarzenia->liczba;++i)if(pasuje(zdarzenia->wpisy[i]))++n;
        return n;
    }
    size_t liczba_kolumn() override { return rodzaj==0?6:rodzaj==1?7:rodzaj==2?2:6; }
    const char* naglowek_kolumny(size_t k) override {
        static const char* a[]={"Aplikacja / proces","PID","Generacja","PZB","Stan","Rodzaj"};
        static const char* p[]={"Prawo","Efektywne","Bazowe","Własne ograniczenie","Dziedziczone","Wspólna domena","Znaczenie i ograniczenia"};
        static const char* d[]={"Właściwość","Wartość"};
        static const char* e[]={"Sekwencja","PID","Generacja","PZB","BWS","Zdarzenie / powód"};
        return k<liczba_kolumn()?(rodzaj==0?a[k]:rodzaj==1?p[k]:rodzaj==2?d[k]:e[k]):"";
    }
    int szerokosc_kolumny(size_t k) override {
        return rodzaj==1?(k==6?650:k==0?260:180):rodzaj==2?(k==0?220:630):k==0?230:k==5?300:150;
    }
    const char* pobierz_komorke(size_t r,size_t k,char* b,size_t cap) override {
        if(r>=liczba_wierszy()||k>=liczba_kolumn())return "";
        Tekst t(b,cap);const auto* w=rodzaj==0?model.wiersz(r):model.wybrany();
        if(rodzaj==0){switch(k){
            case 0:return w->nazwa;case 1:t.liczba(w->pid);break;case 2:t.liczba(w->generacja);break;
            case 3:return poziom(w->poziom);case 4:return MenedzerZadan::nazwa_stanu(w->stan,w->wywolujacy());
            case 5:return w->pid==0?"Jądro":(w->flagi&BWS_PROC_MENEDZER_OKIEN)?"Pulpit — chroniony":w->poziom<3?"Usługa systemowa":w->poziom==3?"Aplikacja zaufana":"Aplikacja użytkownika";}}
        else if(rodzaj==1){
            if(k==0)return prawa[r].nazwa;
            if(k==1)return (w->uprawnienia&prawa[r].bit)?"Przyznane przez jądro":"Brak prawa";
            if(k==6)return prawa[r].opis;
            const auto* p=polityka(w);if(!p)return "Niedostępne";
            uint64_t maska=k==2?p->bazowe:k==3?p->wlasne:k==4?p->dziedziczone:p->domenowe;
            return maska&prawa[r].bit?(k==2?"Przyznane":"Ograniczone"):"—";
        }
        else if(rodzaj==2){
            static const char* kl[]={"Ścieżka obrazu","PID","Generacja","Poziom PZB","Stan","Czas CPU","Pamięć procesu","Rodzic","Polityka skonfigurowana","Prawa domyślne / pułap"};
            if(k==0)return kl[r];
            switch(r){case 0:return w->sciezka;case 1:t.liczba(w->pid);break;case 2:t.liczba(w->generacja);break;
                case 3:return poziom(w->poziom);case 4:return MenedzerZadan::nazwa_stanu(w->stan,w->wywolujacy());
                case 5:MenedzerZadan::format_czasu(w->cpu_ns,b,cap);break;
                case 6:if(!w->pamiec_zmierzona())return "Niedostępna";MenedzerZadan::format_pamieci(w->pamiec(),b,cap);break;
                default:return "Niedostępne w interfejsie jądra";}}
        else {const auto* e=zdarzenie(r);if(!e)return "";switch(k){
            case 0:t.liczba(e->sekwencja);break;case 1:t.liczba(e->pid);break;case 2:t.liczba(e->generacja);break;
            case 3:return poziom(e->pzb);case 4:t.liczba(e->bws);break;
            case 5:switch(e->kategoria){
                case Tarcza::SIEC:return "Brak prawa dostępu do sieci";
                case Tarcza::INSPEKCJA:return "Brak prawa inspekcji bezpieczeństwa";
                case Tarcza::PLIKI:return "Brak prawa dostępu do plików";
                case Tarcza::ZASOB_CHRONIONY:return "Obowiązkowa ochrona zasobu PZB";
                case Tarcza::JAWNE_OGRANICZENIE:return "Jawne ograniczenie PZB";
                case Tarcza::DELEGACJA:return "Odrzucone przekazanie operacji";
                case Tarcza::ZMIANA_POLITYKI:return "Zmiana polityki przez jądro";
                default:return "Nieznana kategoria zdarzenia";
            }}}
        return b;
    }
};
class StronaTekstowa : public WidokPrzewijany {
    Etykieta* wiersze[16]{};size_t liczba=0;
public:
    explicit StronaTekstowa(const char* tekst){
        // Etykieta ma ograniczony bufor. Podzial zaufanego opisu na granicach slow.
        while(*tekst && liczba<16){
            while(*tekst=='\n'||*tekst==' ')++tekst;if(!*tekst)break;
            size_t n=0,spacja=0;while(tekst[n]&&tekst[n]!='\n'&&n<220){if(tekst[n]==' ')spacja=n;++n;}
            if(n==220&&spacja)n=spacja;
            char czesc[224]{};for(size_t i=0;i<n;++i)czesc[i]=tekst[i];
            auto& e=dodaj<Etykieta>(czesc);e.ustaw_zawijanie(true);wiersze[liczba++]=&e;tekst+=n;
        }
    }
    void rozmiesc(Prostokat r) override {
        WidokPrzewijany::rozmiesc(r);
        int pad=10*skala_dpi_,w=r.szerokosc-2*pad-20*skala_dpi_,y=pad;if(w<1)w=1;
        for(size_t i=0;i<liczba;++i){int h=wiersze[i]->zmierz({w,4096*skala_dpi_}).wysokosc;
            wiersze[i]->rozmiesc({pad,y,w,h});y+=h+8*skala_dpi_;}
        ustaw_rozmiar_zawartosci({w+2*pad,y+pad});
    }
};
class OknoTarczy : public Okno {
public:
    OknoTarczy():Okno("Bursztynowa Tarcza",1000,620),aplikacje(model,0),uprawnienia(model,1),szczegoly(model,2),log(model,3){ustaw_minimalny_rozmiar(640,420);}
    ~OknoTarczy() override {auto* p=kontrolka_glowna();ustaw_kontrolke_glowna(nullptr);delete p;}
    void init(){
        auto& root=dodaj<PanelDokowany>();root.ustaw_wypelnienie(Marginesy(8));root.ustaw_odstep(6);
        stan=&root.dodaj<Etykieta>(Dokowanie::Gora,"Odczyt danych z jądra…");
        auto& btn=root.dodaj<Przycisk>(Dokowanie::Dol,"Odśwież");
        btn.przy_kliknieciu([](Przycisk*,void* p){static_cast<OknoTarczy*>(p)->odswiez();},this);
        auto& k=root.dodaj<Karty>(Dokowanie::Wypelnij);
        tekst(k,"Przegląd","Bursztynowa Tarcza — inspekcja PZB\n\nDane procesów i praw pochodzą z jądra. Wybierz proces na karcie Aplikacje.\n\nPoziomy zaufania: 0 — jądro, 1 — sterowniki, 2 — usługi systemowe, 3 — aplikacje zaufane, 4 — aplikacje użytkownika, 5 — piaskownica.\n\nMaska procesu nie jest zgodą na każdy zasób: obowiązują też PZB, własność i ochrona obiektów.\n\nTa wersja udostępnia inspekcję. Domeny ograniczeń działają w jądrze. Publiczne zarządzanie i przywracanie praw pozostaje wyłączone do zatwierdzenia autoryzacji operatora.");
        tabela(k,"Aplikacje",aplikacje);
        tabele[0]->przy_zmianie_wyboru([](TabelaWirtualna*,size_t r,void* p){auto* o=static_cast<OknoTarczy*>(p);if(!o->synchronizacja){o->model.wybierz_indeks(r);o->odrysuj();}},this);
        auto* panel=new PanelDokowany();
        auto& opis=panel->dodaj<Etykieta>(Dokowanie::Gora,"Tylko odczyt. Maska przyznana procesowi; dostęp do zasobu zależy też od PZB i własności.");
        wybor=&opis;opis.ustaw_zawijanie(true);opis.ustaw_preferowany_rozmiar({-1,64});
        tabela_w_panelu(*panel,uprawnienia,1);k.dodaj_karte("Uprawnienia",panel);
        auto* events=new PanelDokowany();
        auto& opis_log=events->dodaj<Etykieta>(Dokowanie::Gora,"Zakres częściowy: sieć, inspekcja, wybrane odmowy plikowe i delegowanie. Brak pełnego audytu wszystkich usług.");
        opis_log.ustaw_zawijanie(true);opis_log.ustaw_preferowany_rozmiar({-1,52});
        auto& filtr=events->dodaj<Przycisk>(Dokowanie::Gora,"Filtr procesu: wszystkie");
        filtr.przy_kliknieciu([](Przycisk* b,void* p){auto* o=static_cast<OknoTarczy*>(p);o->log.tylko_wybrany=!o->log.tylko_wybrany;b->ustaw_tekst(o->log.tylko_wybrany?"Filtr procesu: zaznaczony PID i generacja":"Filtr procesu: wszystkie");o->odrysuj();},this);
        auto& kat=events->dodaj<Przycisk>(Dokowanie::Gora,"Kategoria: wszystkie");
        kat.przy_kliknieciu([](Przycisk* b,void* p){auto* o=static_cast<OknoTarczy*>(p);o->log.kategoria=(o->log.kategoria+1)%8;static const char* nazwy[]={"Kategoria: wszystkie","Kategoria: sieć","Kategoria: inspekcja","Kategoria: pliki","Kategoria: zasoby chronione","Kategoria: jawne ograniczenia","Kategoria: delegowanie","Kategoria: zmiana polityki"};b->ustaw_tekst(nazwy[o->log.kategoria]);o->odrysuj();},this);
        licznik=&events->dodaj<Etykieta>(Dokowanie::Dol,"");
        tabela_w_panelu(*events,log,3);k.dodaj_karte("Zdarzenia bezpieczeństwa",events);
        tabela(k,"Szczegóły procesu",szczegoly);
        tekst(k,"Ustawienia","Odświeżanie: raz na około sekundę, z uśpieniem między odczytami.\n\nDziennik: ostatnie 64 zdarzenia, wyłącznie w pamięci RAM. Po restarcie jest pusty. Licznik nadpisanych wpisów jest widoczny na karcie zdarzeń.\n\nZmiana poziomu PZB i praw jest niedostępna. Brak trwałej polityki Tarczy. Nie ma ustawień wymagających zapisu.\n\nZamknięcie tego okna nie zmienia decyzji bezpieczeństwa jądra.");
        odswiez();
    }
    void odswiez(){
        uint64_t r=bws_wywolaj(BWS_PROCESY_MIGAWKA,reinterpret_cast<uint64_t>(&bufor),sizeof(bufor),BWS_PROCESY_V2_ABI);
        if(r!=BWS_MIGAWKA_OK||!model.zastosuj(bufor.n,bufor.w)){
            model=MenedzerZadan::Model{};stan->ustaw_tekst("Dane procesów niedostępne — odczyt odrzucony. Zaznaczenie usunięto.");
        }else stan->ustaw_tekst("Dane z jądra. Inspekcja bez możliwości zmiany polityki.");
        r=bws_wywolaj(BWS_TARCZA_ZDARZENIA,reinterpret_cast<uint64_t>(&zdarzenia),sizeof(zdarzenia),Tarcza::WERSJA);
        if(r!=Tarcza::OK||zdarzenia.wersja!=Tarcza::WERSJA||zdarzenia.liczba>Tarcza::POJEMNOSC){zdarzenia={};licznik->ustaw_tekst("Dziennik niedostępny — błąd odczytu.");}
        else {char b[128];Tekst t(b,sizeof b);t.dodaj("Wpisy: ");t.liczba(zdarzenia.liczba);t.dodaj(" / 64; nadpisane: ");t.liczba(zdarzenia.nadpisane);licznik->ustaw_tekst(b);}
        log.zdarzenia=&zdarzenia;
        r=bws_wywolaj(BWS_PZB_POLITYKA_MIGAWKA,reinterpret_cast<uint64_t>(&polityki),sizeof(polityki),PzbPolityka::WERSJA);
        if(r!=Tarcza::OK||polityki.wersja!=PzbPolityka::WERSJA||polityki.liczba>PzbPolityka::MAKS)polityki={};
        uprawnienia.polityki=&polityki;
        synchronizacja=true;int i=model.indeks_wyboru();if(i>=0)tabele[0]->ustaw_wybrany_wiersz(i);else tabele[0]->wyczysc_wybor();synchronizacja=false;
        odrysuj();
    }
private:
    MenedzerZadan::Model model;
    Dane aplikacje,uprawnienia,szczegoly,log;
    struct {BwsProcesyNaglowek n;BwsProcesInfoV2 w[BWS_PROCESY_V2_MAKS];} bufor{};
    Tarcza::Migawka zdarzenia{};
    PzbPolityka::Migawka polityki{};
    Etykieta* wybor{};
    TabelaWirtualna* tabele[4]{};Etykieta* stan{};Etykieta* licznik{};bool synchronizacja=false;
    void odrysuj(){
        if(wybor){char b[256];Tekst t(b,sizeof b);const auto* w=model.wybrany();
            if(w){t.dodaj(w->nazwa);t.dodaj(" — PID ");t.liczba(w->pid);t.dodaj(", generacja ");t.liczba(w->generacja);
                const auto* p=uprawnienia.polityka(w);if(p){t.dodaj(", domena ");t.liczba(p->domena);t.dodaj(" (");t.liczba(p->czlonkowie);t.dodaj(" procesów)");}}
            else t.dodaj("Wybierz proces na karcie Aplikacje.");
            t.dodaj("\nObowiązkowe reguły zasobów PZB nadal obowiązują. Zarządzanie wyłączone.");wybor->ustaw_tekst(b);}
        for(auto* t:tabele)if(t)t->uniewaznij();
    }
    void tabela_w_panelu(PanelDokowany& p,Dane& d,int i){auto& t=p.dodaj<TabelaWirtualna>(Dokowanie::Wypelnij);t.ustaw_dostawce(&d);t.ustaw_przewijanie_poziome(true);t.ustaw_szerokosc_wg_naglowkow(true);tabele[i]=&t;}
    void tabela(Karty& k,const char* nazwa,Dane& d){auto* p=new PanelDokowany();tabela_w_panelu(*p,d,d.rodzaj);k.dodaj_karte(nazwa,p);}
    void tekst(Karty& k,const char* nazwa,const char* tresc){k.dodaj_karte(nazwa,new StronaTekstowa(tresc));}
};
}
