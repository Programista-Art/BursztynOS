#pragma once
#include "../menedzer_zadan/model.h"
#include "tarcza.h"
#include "../../jadro/fs/tozsamosc_obrazu.h"
#include "pzb_polityka_api.h"
#include "../../bursztyn_ui/okno_dialogowe.h"
extern "C" {
inline uint64_t tarcza_przygotuj_pomiary[64]{},tarcza_zatwierdz_pomiary[64]{};
inline uint64_t tarcza_przygotuj_liczba=0,tarcza_zatwierdz_liczba=0;
}
namespace TarczaUI {
using namespace BursztynUI;
using MenedzerZadan::Tekst;
using MenedzerZadan::Wiersz;
inline void nazwa_potwierdzenia(Tekst& t,const char* s){
    // Kontrolki nie interpretuja nazwy jako polecenia. Odetnij sterowanie wierszami i bidi w potwierdzeniu.
    for(size_t i=0;s[i];++i){unsigned char c=s[i];
        if(c==0xe2 && s[i+1] && s[i+2] &&
           ((static_cast<unsigned char>(s[i+1])==0x80 && ((static_cast<unsigned char>(s[i+2])>=0xaa&&static_cast<unsigned char>(s[i+2])<=0xae)||s[i+2]=='\x8e'||s[i+2]=='\x8f')) ||
            (static_cast<unsigned char>(s[i+1])==0x81 && static_cast<unsigned char>(s[i+2])>=0xa6&&static_cast<unsigned char>(s[i+2])<=0xa9))){t.dodaj("?");i+=2;continue;}
        char litera[2]={static_cast<char>(c<32||c==127?' ':c),0};t.dodaj(litera);
    }
}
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
    {PRAWO_INSPEKCJA_BEZPIECZENSTWA,"Inspekcja bezpieczeństwa","Odczyt procesów i ograniczonego dziennika; bez zmiany praw."},
    {PRAWO_ZARZADZANIE_POLITYKA,"Zarządzanie polityką","Osobne prawo zweryfikowanej Tarczy; nie pozwala zmieniać poziomu PZB."}
};
class Dane : public DostawcaDanychTabeli {
public:
    MenedzerZadan::Model& model;
    int rodzaj;
    const TozsamoscObrazu::Inspekcja* tozsamosc=nullptr;
    const TozsamoscObrazu::InspekcjaV2* tozsamosc2=nullptr;
    Tarcza::Migawka* zdarzenia = nullptr;
    Tarcza::MigawkaV2* zdarzenia2 = nullptr;
    bool tylko_domena=false;uint32_t wynik=0;
    PzbPolityka::Migawka* polityki = nullptr;
    const PzbPolityka::Wpis* polityka(const Wiersz* w) const {
        if(w&&polityki)for(uint32_t i=0;i<polityki->liczba&&i<PzbPolityka::MAKS;++i)
            if(polityki->wpisy[i].pid==w->pid&&polityki->wpisy[i].generacja==w->generacja)return &polityki->wpisy[i];
        return nullptr;
    }
    void zazadaj_sortowania(size_t k,bool rosnaco) override {if(rodzaj==0)model.ustaw_sortowanie(k==1?MenedzerZadan::Kolumna::Pid:k==4?MenedzerZadan::Kolumna::Stan:MenedzerZadan::Kolumna::Nazwa,rosnaco);}
    bool tylko_wybrany = false;
    uint32_t kategoria = 0;
    Dane(MenedzerZadan::Model& m, int r):model(m),rodzaj(r){}
    bool pasuje(const Tarcza::Zdarzenie& e) const {
        const auto* w = model.wybrany();
        return (!kategoria || e.kategoria == kategoria) && (!tylko_wybrany ||
            (w && e.pid == w->pid && e.generacja == w->generacja));
    }
    bool pasuje(const Tarcza::ZdarzenieV2& e)const {
        const auto* w=model.wybrany();const auto* p=polityka(w);
        return (!kategoria||e.kategoria==kategoria)&&(!wynik||e.decyzja==wynik)&&
            (!tylko_wybrany||(w&&((e.pid==w->pid&&e.generacja==w->generacja)||
                ((e.flagi&Tarcza::CEL_ZWERYFIKOWANY)&&e.pid_celu==w->pid&&e.generacja_celu==w->generacja))))&&
            (!tylko_domena||(p&&(e.domena==p->domena||((e.flagi&Tarcza::CEL_ZWERYFIKOWANY)&&e.domena_celu==p->domena))));
    }
    const Tarcza::ZdarzenieV2* zdarzenie2(size_t r)const {
        if(zdarzenia2){for(uint32_t i=0;i<zdarzenia2->liczba&&i<Tarcza::POJEMNOSC_V2;++i)if(pasuje(zdarzenia2->wpisy[i])){if(!r--)return &zdarzenia2->wpisy[i];}}
        return nullptr;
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
        if(rodzaj==2)return model.wybrany()?(tozsamosc2?26:20):0;
        size_t n=0;if(zdarzenia2){for(uint32_t i=0;i<zdarzenia2->liczba&&i<Tarcza::POJEMNOSC_V2;++i)if(pasuje(zdarzenia2->wpisy[i]))++n;return n;}if(zdarzenia)for(uint32_t i=0;i<zdarzenia->liczba;++i)if(pasuje(zdarzenia->wpisy[i]))++n;
        return n;
    }
    size_t liczba_kolumn() override { return rodzaj==0?6:rodzaj==1?7:rodzaj==2?2:zdarzenia2?12:6; }
    const char* naglowek_kolumny(size_t k) override {
        static const char* a[]={"Aplikacja / proces","PID","Generacja","PZB","Stan","Rodzaj"};
        static const char* p[]={"Prawo","Efektywne","Bazowe","Własne ograniczenie","Dziedziczone","Wspólna domena","Znaczenie i ograniczenia"};
        static const char* d[]={"Właściwość","Wartość"};
        static const char* e[]={"Sekwencja","PID","Generacja","PZB","BWS","Zdarzenie / powód"};
        static const char* e2[]={"Wynik","Operacja","Inicjator PID / generacja","Cel PID / generacja","Wystąpienia","Domena inicjatora","Domena celu","Powód jądra","Rewizja","Pierwszy / ostatni czas","Sekwencja pierwsza / ostatnia","BWS"};
        return k<liczba_kolumn()?(rodzaj==0?a[k]:rodzaj==1?p[k]:rodzaj==2?d[k]:zdarzenia2?e2[k]:e[k]):"";
    }
    int szerokosc_kolumny(size_t k) override {
        if(rodzaj==3&&zdarzenia2)return k==0?190:k==1?220:k==2||k==3?175:k==4?120:260;
        return rodzaj==1?(k==6?650:k==0?260:180):rodzaj==2?(k==0?270:710):k==0?230:k==5?300:150;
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
            static const char* kl_v1[]={"Ścieżka obrazu","PID","Generacja","Poziom PZB","Stan","Czas CPU","Pamięć procesu","Rodzic","Polityka skonfigurowana","Prawa domyślne / pułap","Tożsamość obrazu","SHA-256","Rozmiar obrazu BUR","Format BUR","Pochodzenie obrazu","Stan weryfikacji podpisu","Tożsamość systemowa loadera","Zweryfikowana rola systemowa","Produkt aplikacji","Wydawca aplikacji"};
            static const char* kl_v2[]={"Ścieżka obrazu","PID","Generacja","Poziom PZB","Stan","Czas CPU","Pamięć procesu","Rodzic","Polityka skonfigurowana","Prawa domyślne / pułap","Tożsamość obrazu","SHA-256","Rozmiar obrazu BUR","Format BUR","Pochodzenie obrazu","Stan weryfikacji podpisu","Tożsamość systemowa loadera","Zweryfikowana rola systemowa","Tożsamość produktu","Tożsamość wydawcy","Identyfikator komponentu","Uwierzytelnione wydanie","Skrót wydania (ReleaseId)","Klucz podpisujący","Stan weryfikacji","Deklaracja roli (RoleHint)"};
            if(k==0)return tozsamosc2?kl_v2[r]:kl_v1[r];
            if(r>=10){
                using namespace TozsamoscObrazu;
                const bool ok_v2=tozsamosc2&&tozsamosc2->pid==w->pid&&tozsamosc2->generacja==w->generacja;
                const bool ok_v1=tozsamosc&&tozsamosc->pid==w->pid&&tozsamosc->generacja==w->generacja;
                if(!ok_v2&&!ok_v1)return "Niedostępne — odśwież odczyt tożsamości";
                const auto& id=ok_v2?tozsamosc2->obraz:tozsamosc->obraz;
                switch(r){
                case 10:return id.stan==USTALONA?"Dokładne oryginalne bajty BUR":id.stan==BLAD_SKROTU?"Niedostępna — obliczenie SHA-256 nie powiodło się":"Nieustalona";
                case 11:if(id.stan!=USTALONA)return "SHA-256 niedostępne";szesnastkowo(id,b,cap);return b;
                case 12:t.liczba(id.rozmiar);t.dodaj(" B");return b;
                case 13:return id.format_bur==1?"BUR v1":id.format_bur==2?"BUR v2":"Nieznany";
                case 14:return id.pochodzenie==ZAKRES_SYSTEMOWY?"Zakres systemowy loadera — nie jest to ProductId":id.pochodzenie==POZA_ZAKRESEM_SYSTEMOWYM?"Poza zakresem systemowym loadera":"Nieustalone";
                case 15:switch(id.podpis){case RELEASE_POPRAWNY:return "Poprawny podpis release tych bajtów BUR";
                    case PODPIS_BRAK_PLIKU:return "Brak pliku podpisu przy sprawdzeniu";
                    case PODPIS_BLAD_ODCZYTU:return "Nie udało się odczytać podpisu";
                    case PODPIS_ZLY_ROZMIAR:return "Podpis miał niepoprawny rozmiar";
                    case PODPIS_NIEZGODNY:return "Podpis niezgodny z obrazem";
                    case PODPIS_BRAK_CRYPTO:return "Weryfikacja niedostępna — błąd kryptografii";
                    default:return "Nie sprawdzano podpisu — brak poświadczenia";}
                case 16:return id.systemowa==WBUDOWANY_SKROT?"Dokładny SHA-256 z tabeli jądra":id.systemowa==RELEASE_LOADER?"Bieżący loader zaakceptował podpis release":"Nie potwierdzono tożsamości systemowej";
                case 17:return id.rola==TARCZA_DOKLADNY_OBRAZ?"Tarcza — dokładny obraz przypisany przez jądro":id.rola==KOMPONENT_WBUDOWANY?"Komponent wbudowany — zweryfikowane przypisanie jądra":"Brak odrębnie potwierdzonej roli";
                default:break;
                }
                if(!ok_v2){
                    return r==18?"Brak uwierzytelnionego ProductId":"Brak uwierzytelnionego PublisherId";
                }
                const auto& pr=tozsamosc2->produkt;
                const bool auth=pr.identity_status==ID_UWIERZYTELNIONA;
                switch(r){
                case 18:
                    if(!auth)return "Brak uwierzytelnionego ProductId";
                    szesnastkowo_bajty(pr.product_local_id,32,b,cap);return b;
                case 19:
                    if(!auth)return "Brak uwierzytelnionego PublisherId";
                    szesnastkowo_bajty(pr.publisher_id,32,b,cap);return b;
                case 20:
                    if(!auth)return "Brak uwierzytelnionego komponentu";
                    szesnastkowo_bajty(pr.component_id,16,b,cap);return b;
                case 21:{
                    if(!auth)return "Brak uwierzytelnionego wydania";
                    const char* kan=pr.channel==0?"stabilny":pr.channel==1?"testowy":pr.channel==2?"rozwojowy":"nieznany";
                    t.dodaj("epoka ");t.liczba(pr.epoch);t.dodaj(", sekwencja ");t.liczba(pr.sequence);
                    t.dodaj(", kanał ");t.dodaj(kan);break;}
                case 22:
                    if(!auth)return "Brak uwierzytelnionego ReleaseId";
                    szesnastkowo_bajty(pr.release_id,32,b,cap);return b;
                case 23:
                    if(!auth)return "Brak uwierzytelnionego klucza";
                    szesnastkowo_bajty(pr.signing_key_id,32,b,cap);return b;
                case 24:
                    switch(pr.identity_status){
                    case ID_UWIERZYTELNIONA:
                        t.dodaj("Uwierzytelniona (rewizja zaufania ");t.liczba(pr.trust_build_revision);t.dodaj(")");break;
                    case ID_BRAK_DOKUMENTU:return "Brak uwierzytelnionej tożsamości — brak dokumentu";
                    case ID_ZLY_FORMAT:return "Niepoprawne metadane tożsamości";
                    case ID_NIEOBSLUGIWANE:return "Nieobsługiwane metadane (wersja lub profil)";
                    case ID_NIEZGODNY_OBRAZ:return "Niezgodność obrazu (inny obraz, format lub ABI)";
                    case ID_NIEZNANY_KLUCZ:return "Nieznany wydawca / klucz nieupoważniony (podpis niesprawdzony)";
                    case ID_BRAK_UPOWAZNIENIA:return "Klucz znany — brak upoważnienia zakresu (podpis niesprawdzony)";
                    case ID_NIEZGODNOSC_PODPISU:return "Niezgodność podpisu";
                    case ID_BLAD_CRYPTO:return "Weryfikacja niedostępna — błąd kryptografii lub konfiguracji";
                    case ID_NIEJEDNOZNACZNA:return "Tożsamość niejednoznaczna";
                    case ID_LIMIT_OOM_IO:return "Weryfikacja niedostępna — limit, pamięć lub odczyt";
                    case ID_NIEDOSTEPNY_IMAGE_ID:return "Weryfikacja niedostępna — brak ImageId";
                    default:return "Weryfikacja niedostępna";
                    }break;
                case 25:
                    if(!auth)return "Brak deklaracji — nie nadaje uprawnień ani roli";
                    return pr.role_hint==1
                        ?"Deklarowana rola zarządzania (RoleHint=1) — nie nadaje uprawnień ani bitu 12"
                        :"Brak deklaracji roli (RoleHint=0) — nie nadaje uprawnień";
                }return b;
            }
            switch(r){case 0:return w->sciezka;case 1:t.liczba(w->pid);break;case 2:t.liczba(w->generacja);break;
                case 3:return poziom(w->poziom);case 4:return MenedzerZadan::nazwa_stanu(w->stan,w->wywolujacy());
                case 5:MenedzerZadan::format_czasu(w->cpu_ns,b,cap);break;
                case 6:if(!w->pamiec_zmierzona())return "Niedostępna";MenedzerZadan::format_pamieci(w->pamiec(),b,cap);break;
                case 8:case 9:{const auto* p=polityka(w);if(!p)return "Niedostępne";
                    if(r==8){t.dodaj("Domena ");t.liczba(p->domena);t.dodaj("; maska ograniczeń ");t.liczba(p->domenowe);}
                    else {t.dodaj("Bazowa maska sesji: ");t.liczba(p->bazowe);}break;}
                default:return "Niedostępne w interfejsie jądra";}}
        else if(zdarzenia2){const auto* e=zdarzenie2(r);if(!e)return "";
            static const unsigned kolumny[]={6,5,1,3,8,2,4,7,10,9,0,11};
            switch(kolumny[k]){
            case 0:t.liczba(e->sekwencja);t.dodaj(" / ");t.liczba(e->ostatnia_sekwencja);break;
            case 1:t.liczba(e->pid);t.dodaj(" / ");t.liczba(e->generacja);break;
            case 2:t.liczba(e->domena);break;
            case 3:if(!(e->flagi&Tarcza::CEL_ZWERYFIKOWANY))return "Nieustalony";t.liczba(e->pid_celu);t.dodaj(" / ");t.liczba(e->generacja_celu);break;
            case 4:if(!(e->flagi&Tarcza::CEL_ZWERYFIKOWANY))return "Nieustalona";t.liczba(e->domena_celu);break;
            case 5:return Tarcza::opis_operacji(e->bws);
            case 6:if(e->kategoria==Tarcza::ZARZADZANIE_ODMOWA)return "Nieautoryzowana próba";
                if(e->kategoria==Tarcza::PRZYWROCENIE)return "Przywrócenie uprawnień";
                if(e->kategoria==Tarcza::ZMIANA_POLITYKI)return "Zmiana polityki";
                return e->decyzja==Tarcza::SUKCES?"Zatwierdzono":e->decyzja==Tarcza::ZAJETE?"Zasób zajęty":
                    e->decyzja==Tarcza::BLAD_OPERACJI?"Błąd operacji":e->decyzja==Tarcza::STARE_ZLECENIE?"Nieaktualne zlecenie":"Odmowa dostępu";
            case 7:if(e->bws==115&&e->powod)return PzbPolityka::komunikat(e->powod);
                if(e->kategoria==Tarcza::ZASOB_ZAJETY)return "Trwa zmiana polityki domeny";
                return e->kategoria==Tarcza::DELEGACJA?"Kontekst delegacji niedozwolony lub nieaktualny":
                    e->kategoria==Tarcza::ZASOB_CHRONIONY?"Obowiązkowa ochrona zasobu PZB":
                    e->kategoria==Tarcza::WLASNOSC?"Inny właściciel zasobu":
                    e->kategoria==Tarcza::JAWNE_OGRANICZENIE?"Aktywne ograniczenie domeny":"Brak wymaganego prawa";
            case 8:t.liczba(e->wystapienia);break;
            case 9:t.liczba(e->pierwszy_czas);t.dodaj(" / ");t.liczba(e->ostatni_czas);t.dodaj(e->flagi&Tarcza::CZAS_NS?" ns":e->flagi&Tarcza::CZAS_TICK?" tick":" — czas niedostępny");break;
            case 10:t.liczba(e->rewizja);break;case 11:t.liczba(e->bws);break;
            }
        }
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
                case Tarcza::ZMIANA_POLITYKI:return "Zatwierdzona zmiana polityki";
                case Tarcza::ZARZADZANIE_ODMOWA:return "Odrzucone zarządzanie polityką";
                case Tarcza::NIEAKTUALNA_POLITYKA:return "Nieaktualny proces lub rewizja domeny";
                case Tarcza::ZASOB_ZAJETY:return "Odmowa zmiany: zasób lub delegacja w toku";
                case Tarcza::PRZYWROCENIE:return "Przywrócenie domyślnego dostępu domeny";
                case Tarcza::NIEPOPRAWNE_ZADANIE:return "Niepoprawny argument, bufor lub wersja żądania";
                case Tarcza::POTWIERDZENIE_ODRZUCONE:return "Brak świeżej interakcji lub ważnego potwierdzenia";
                case Tarcza::COFNIECIE_ZASOBU_NIEUDANE:return "Nie udało się cofnąć zasobu — polityka bez zmian";
                case Tarcza::BLAD_POLITYKI:return "Wewnętrzny błąd zastosowania polityki";
                case Tarcza::WLASNOSC:return "Zasób należy do innego procesu lub generacji";
                default:return "Nieznana kategoria zdarzenia";
            }}}
        return b;
    }
};
// Natywny dialog; dopasowanie geometrii bez obcinania informacji o zmianie.
class PotwierdzeniePolityki : public OknoDialogowe {
    int maks_szer_=0,maks_wys_=0;
public:
    using OknoDialogowe::OknoDialogowe;
    bool pokaz(ZarzadcaPopupow& z,Kontrolka* owner=nullptr){
        const auto r=z.obszar_roboczy_ekranu();maks_szer_=r.szerokosc-24;maks_wys_=r.wysokosc-24;
        int w=0,h=0;oblicz_geometrie_dialogu(w,h);
        if(w<=0||h<=0||w>maks_szer_||h>maks_wys_||liczba_linii_>=MAKS_LINII)return false;
        return OknoDialogowe::pokaz(z,owner);
    }
protected:
    void oblicz_geometrie_dialogu(int& w,int& h)override{
        if(!maks_szer_){OknoDialogowe::oblicz_geometrie_dialogu(w,h);return;}
        const SkalaUI s=skala_dpi_;w=780*s;if(w>maks_szer_)w=maks_szer_;
        if(w<200*s){h=0;return;}
        podziel_tekst_na_linie(w-100*s);
        h=116*s+int(liczba_linii_)*(CzcionkaUI::pobierz_wysokosc(s)+4*s);
        if(h<170*s)h=170*s;
    }
};
class StronaTekstowa : public WidokPrzewijany {
    Etykieta* wiersze[16]{};size_t liczba=0;
public:
    explicit StronaTekstowa(const char* tekst){
        // Etykieta ma ograniczony bufor. Podzial zaufanego opisu na granicach slow.
        while(*tekst && liczba<16){
            while(*tekst=='\n'||*tekst==' ')++tekst;
            if(!*tekst)break;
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
    ~OknoTarczy() override {zarzadca_popupow().zamknij();auto* p=kontrolka_glowna();ustaw_kontrolke_glowna(nullptr);delete p;}
    void init(){
        auto& root=dodaj<PanelDokowany>();root.ustaw_wypelnienie(Marginesy(8));root.ustaw_odstep(6);
        stan=&root.dodaj<Etykieta>(Dokowanie::Gora,"Odczyt danych z jądra…");
        podsumowanie=&root.dodaj<Etykieta>(Dokowanie::Gora,"");
        auto& btn=root.dodaj<Przycisk>(Dokowanie::Dol,"Odśwież");
        btn.przy_kliknieciu([](Przycisk*,void* p){static_cast<OknoTarczy*>(p)->odswiez();},this);
        auto& k=root.dodaj<Karty>(Dokowanie::Wypelnij);
        przeglad=&k;
        tekst(k,"Przegląd","Bursztynowa Tarcza — inspekcja PZB\n\nDane procesów i praw pochodzą z jądra. Wybierz proces na karcie Aplikacje.\n\nPoziomy zaufania: 0 — jądro, 1 — sterowniki, 2 — usługi systemowe, 3 — aplikacje zaufane, 4 — aplikacje użytkownika, 5 — piaskownica.\n\nMaska procesu nie jest zgodą na każdy zasób: obowiązują też PZB, własność i ochrona obiektów.\n\nZaufana Tarcza umożliwia lokalnemu operatorowi ograniczenie sieci i praw plikowych domeny oraz przywrócenie jej bazowego dostępu. To nie jest uwierzytelnienie administratora. Ograniczenia nie są trwałe.");
        tabela(k,"Aplikacje",aplikacje);
        tabele[0]->przy_zmianie_wyboru([](TabelaWirtualna*,size_t r,void* p){auto* o=static_cast<OknoTarczy*>(p);if(!o->synchronizacja){o->model.wybierz_indeks(r);o->odswiez_tozsamosc();o->brudne=false;if(o->informacja)o->informacja->ustaw_tekst("Zmiana obejmuje całą domenę. Ogólny zapis nadal pozwala na zapis własnych ustawień; czcionki GUI mają wyjątki odczytu.");o->odrysuj();}},this);
        auto* panel=new PanelDokowany();
        auto& opis=panel->dodaj<Etykieta>(Dokowanie::Gora,"Wybierz proces. Zmiana obejmuje całą domenę, także istniejących potomków.");
        wybor=&opis;opis.ustaw_zawijanie(true);opis.ustaw_preferowany_rozmiar({-1,64});
        auto& akcje=panel->dodaj<Panel>(Dokowanie::Gora,Orientacja::Pozioma);akcje.ustaw_preferowany_rozmiar({-1,36});
        siec=&akcje.dodaj<PoleWyboru>("Ogranicz dostęp do sieci",false);
        siec->przy_przelaczeniu([](PoleWyboru*,bool,void* p){auto* o=static_cast<OknoTarczy*>(p);if(!o->synchronizacja)o->brudne=true;},this);
        zastosuj=&akcje.dodaj<Przycisk>("Zastosuj ograniczenia");
        zastosuj->przy_kliknieciu([](Przycisk*,void* p){static_cast<OknoTarczy*>(p)->przygotuj(false);},this);
        domyslne=&akcje.dodaj<Przycisk>("Przywróć domyślne uprawnienia");
        domyslne->przy_kliknieciu([](Przycisk*,void* p){static_cast<OknoTarczy*>(p)->przygotuj(true);},this);
        auto& pliki=panel->dodaj<Panel>(Dokowanie::Gora,Orientacja::Pozioma);pliki.ustaw_preferowany_rozmiar({-1,36});
        czytanie=&pliki.dodaj<PoleWyboru>("Ogranicz odczyt plików",false);
        zapis=&pliki.dodaj<PoleWyboru>("Ogranicz zapis plików",false);
        ustawienia=&pliki.dodaj<PoleWyboru>("Ogranicz prawo własnych ustawień",false);
        PoleWyboru* opcje_plikow[]={czytanie,zapis,ustawienia};
        for(auto* c:opcje_plikow)c->przy_przelaczeniu([](PoleWyboru*,bool,void* p){auto* o=static_cast<OknoTarczy*>(p);if(!o->synchronizacja)o->brudne=true;},this);
        informacja=&panel->dodaj<Etykieta>(Dokowanie::Gora,"Zapis ogólny i własne ustawienia to osobne prawa. Działające prawo ogólne nadal pozwala zapisywać ustawienia. Czcionki GUI mają wyjątki odczytu.");
        informacja->ustaw_zawijanie(true);informacja->ustaw_preferowany_rozmiar({-1,72});
        tabela_w_panelu(*panel,uprawnienia,1);k.dodaj_karte("Uprawnienia",panel);
        auto* events=new PanelDokowany();
        auto& opis_log=events->dodaj<Etykieta>(Dokowanie::Gora,"Zakres częściowy: sieć, inspekcja, wybrane odmowy plikowe i delegowanie. Brak pełnego audytu wszystkich usług.");
        opis_log.ustaw_zawijanie(true);opis_log.ustaw_preferowany_rozmiar({-1,52});
        auto& filtr=events->dodaj<Przycisk>(Dokowanie::Gora,"Filtr procesu: wszystkie");
        filtr.przy_kliknieciu([](Przycisk* b,void* p){auto* o=static_cast<OknoTarczy*>(p);o->log.tylko_wybrany=!o->log.tylko_wybrany;b->ustaw_tekst(o->log.tylko_wybrany?"Filtr procesu: zaznaczony PID i generacja":"Filtr procesu: wszystkie");o->odrysuj();},this);
        auto& kat=events->dodaj<Przycisk>(Dokowanie::Gora,"Kategoria: wszystkie");
        kat.przy_kliknieciu([](Przycisk* b,void* p){auto* o=static_cast<OknoTarczy*>(p);o->log.kategoria=(o->log.kategoria+1)%17;static const char* nazwy[]={"Kategoria: wszystkie","Kategoria: sieć","Kategoria: inspekcja","Kategoria: pliki","Kategoria: zasoby chronione","Kategoria: jawne ograniczenia","Kategoria: delegowanie","Kategoria: zmiana polityki","Kategoria: odmowa zarządzania","Kategoria: nieaktualna polityka","Kategoria: zasób zajęty","Kategoria: przywrócenie","Kategoria: niepoprawne żądanie","Kategoria: odrzucone potwierdzenie","Kategoria: błąd cofnięcia zasobu","Kategoria: błąd polityki","Kategoria: własność zasobu"};b->ustaw_tekst(nazwy[o->log.kategoria]);o->odrysuj();},this);
        auto& fd=events->dodaj<Przycisk>(Dokowanie::Gora,"Domena: wszystkie");
        fd.przy_kliknieciu([](Przycisk* b,void* p){auto* o=static_cast<OknoTarczy*>(p);o->log.tylko_domena=!o->log.tylko_domena;b->ustaw_tekst(o->log.tylko_domena?"Domena: zaznaczona":"Domena: wszystkie");o->odrysuj();},this);
        auto& fw=events->dodaj<Przycisk>(Dokowanie::Gora,"Wynik: wszystkie");
        fw.przy_kliknieciu([](Przycisk* b,void* p){auto* o=static_cast<OknoTarczy*>(p);o->log.wynik=(o->log.wynik+1)%6;static const char* n[]={"Wynik: wszystkie","Wynik: odmowa dostępu","Wynik: zatwierdzono","Wynik: zasób zajęty","Wynik: błąd operacji","Wynik: nieaktualne zlecenie"};b->ustaw_tekst(n[o->log.wynik]);o->odrysuj();},this);
        licznik=&events->dodaj<Etykieta>(Dokowanie::Dol,"");
        tabela_w_panelu(*events,log,3);k.dodaj_karte("Zdarzenia bezpieczeństwa",events);
        tabela(k,"Szczegóły procesu",szczegoly);
        tekst(k,"Ustawienia","Odświeżanie: raz na około sekundę, z uśpieniem między odczytami. Pełny pomiar pamięci działa na karcie Szczegóły procesu; inne karty pobierają liczniki bez przejścia tablic stron.\n\nDziennik v2: 512 agregatów (64 zarezerwowane dla zarządzania), wyłącznie w pamięci RAM. Po restarcie jest pusty. Licznik nadpisanych wpisów jest widoczny na karcie zdarzeń.\n\nPoziomu PZB nie można zmieniać. Zarządzanie dotyczy runtime, do zakończenia domeny. Restart systemu i przyszłe niezależne uruchomienia nie zachowują masek. Ogólne prawa plikowe i własne ustawienia pozostają odrębne. Ograniczenia nie usuwają danych już odczytanych; nie izolują świadomie współpracujących aplikacji.\n\nZamknięcie tego okna nie zmienia decyzji bezpieczeństwa jądra.");
        k.przy_zmianie_karty([](Karty*,int indeks,void* p){if(indeks==4)static_cast<OknoTarczy*>(p)->odswiez();},this);
        odswiez();
    }
    void odswiez(){
        uint64_t r=bws_wywolaj(BWS_PROCESY_MIGAWKA,reinterpret_cast<uint64_t>(&bufor),sizeof(bufor),BWS_PROCESY_V2_ABI,przeglad&&przeglad->aktywna_karta()==4?0:BWS_PROCESY_BEZ_POMIARU_PAMIECI);
        const bool procesy_dostepne=r==BWS_MIGAWKA_OK&&model.zastosuj(bufor.n,bufor.w);
        if(!procesy_dostepne){
            model.wyzeruj();stan->ustaw_tekst("Dane procesów niedostępne — odczyt odrzucony. Zaznaczenie usunięto.");
        }else stan->ustaw_tekst("Dane z jądra. Model lokalnego operatora; polityka runtime domeny.");
        r=bws_wywolaj(BWS_TARCZA_ZDARZENIA,reinterpret_cast<uint64_t>(&zdarzenia2),sizeof zdarzenia2,Tarcza::WERSJA_V2);
        log.zdarzenia2=nullptr;
        if(r==Tarcza::OK&&zdarzenia2.wersja==2&&zdarzenia2.liczba<=Tarcza::POJEMNOSC_V2&&zdarzenia2.rozmiar_wpisu==sizeof(Tarcza::ZdarzenieV2)){
            log.zdarzenia2=&zdarzenia2;char b[192];Tekst t(b,sizeof b);t.dodaj("Agregaty: ");t.liczba(zdarzenia2.liczba);t.dodaj(" / 512; nadpisane: ");t.liczba(zdarzenia2.nadpisane);
            t.dodaj("; utracone wystąpienia: ");t.liczba(zdarzenia2.utracone_wystapienia);t.dodaj("; odrzucone: ");t.liczba(zdarzenia2.odrzucone);licznik->ustaw_tekst(b);
        }else{
            r=bws_wywolaj(BWS_TARCZA_ZDARZENIA,reinterpret_cast<uint64_t>(&zdarzenia),sizeof zdarzenia,Tarcza::WERSJA);
            if(r!=Tarcza::OK||zdarzenia.wersja!=1||zdarzenia.liczba>Tarcza::POJEMNOSC){zdarzenia={};licznik->ustaw_tekst("Dziennik niedostępny — błąd odczytu.");}
            else {char b[128];Tekst t(b,sizeof b);t.dodaj("Tryb v1; wpisy: ");t.liczba(zdarzenia.liczba);t.dodaj("; nadpisane: ");t.liczba(zdarzenia.nadpisane);licznik->ustaw_tekst(b);}
        }
        log.zdarzenia=&zdarzenia;
        r=bws_wywolaj(BWS_PZB_POLITYKA_MIGAWKA,reinterpret_cast<uint64_t>(&polityki3),sizeof polityki3,3);
        if(r==Tarcza::OK&&polityki3.v2.wersja==3){polityki2=polityki3.v2;polityki2.wersja=2;}
        else {polityki3={};r=bws_wywolaj(BWS_PZB_POLITYKA_MIGAWKA,reinterpret_cast<uint64_t>(&polityki2),sizeof(polityki2),2);}
        polityki={};
        if(r!=Tarcza::OK||polityki2.wersja!=2||polityki2.liczba>PzbPolityka::MAKS)polityki2={};
        else {polityki.wersja=1;polityki.liczba=polityki2.liczba;for(uint32_t i=0;i<polityki.liczba;++i)polityki.wpisy[i]=polityki2.wpisy[i].p;}
        uprawnienia.polityki=&polityki;szczegoly.polityki=&polityki;log.polityki=&polityki;
        if(przeglad&&przeglad->aktywna_karta()==4)odswiez_tozsamosc();
        char info[256];Tekst sum(info,sizeof info);sum.dodaj("Procesy: ");if(procesy_dostepne)sum.liczba(model.liczba());else sum.dodaj("niedostępne");
        uint32_t domen=0,aktywne=0;for(uint32_t i=0;i<polityki.liczba;++i){bool nowa=true;for(uint32_t j=0;j<i;++j)if(polityki.wpisy[j].domena==polityki.wpisy[i].domena)nowa=false;
            if(nowa){++domen;if(polityki.wpisy[i].domenowe)++aktywne;}}
        sum.dodaj("   Domeny: ");if(polityki2.wersja==2){sum.liczba(domen);sum.dodaj("; wolne: ");sum.liczba(polityki2.wolne_domeny);}else sum.dodaj("niedostępne");
        sum.dodaj("   Ograniczone: ");if(polityki2.wersja==2)sum.liczba(aktywne);else sum.dodaj("niedostępne");sum.dodaj("   Zdarzenia: ");if(log.zdarzenia2)sum.liczba(zdarzenia2.liczba);else if(zdarzenia.wersja==1)sum.liczba(zdarzenia.liczba);else sum.dodaj("niedostępne");podsumowanie->ustaw_tekst(info);
        synchronizacja=true;int i=model.indeks_wyboru();if(i>=0)tabele[0]->ustaw_wybrany_wiersz(i);else tabele[0]->wyczysc_wybor();synchronizacja=false;
        odrysuj();
    }
private:
    void odswiez_tozsamosc(){
        tozsamosc={};tozsamosc2={};szczegoly.tozsamosc=nullptr;szczegoly.tozsamosc2=nullptr;
        const auto* w=model.wybrany();if(!w||!w->pid)return;
        tozsamosc2.wersja=TozsamoscObrazu::WERSJA_V2;tozsamosc2.rozmiar=sizeof tozsamosc2;
        tozsamosc2.pid=w->pid;tozsamosc2.generacja=w->generacja;
        const auto r2=bws_wywolaj(BWS_TOZSAMOSC_OBRAZU,reinterpret_cast<uint64_t>(&tozsamosc2),sizeof tozsamosc2,TozsamoscObrazu::WERSJA_V2);
        if(r2==TozsamoscObrazu::OK&&tozsamosc2.wersja==TozsamoscObrazu::WERSJA_V2&&
            tozsamosc2.rozmiar==sizeof tozsamosc2&&tozsamosc2.pid==w->pid&&tozsamosc2.generacja==w->generacja){
            tozsamosc.wersja=TozsamoscObrazu::WERSJA;tozsamosc.rozmiar=sizeof tozsamosc;
            tozsamosc.pid=tozsamosc2.pid;tozsamosc.generacja=tozsamosc2.generacja;tozsamosc.obraz=tozsamosc2.obraz;
            szczegoly.tozsamosc=&tozsamosc;szczegoly.tozsamosc2=&tozsamosc2;
            return;
        }
        tozsamosc2={};
        tozsamosc.wersja=TozsamoscObrazu::WERSJA;tozsamosc.rozmiar=sizeof tozsamosc;
        tozsamosc.pid=w->pid;tozsamosc.generacja=w->generacja;
        const auto r=bws_wywolaj(BWS_TOZSAMOSC_OBRAZU,reinterpret_cast<uint64_t>(&tozsamosc),sizeof tozsamosc,TozsamoscObrazu::WERSJA);
        if(r==TozsamoscObrazu::OK&&tozsamosc.wersja==1&&tozsamosc.rozmiar==sizeof tozsamosc&&
            tozsamosc.pid==w->pid&&tozsamosc.generacja==w->generacja)szczegoly.tozsamosc=&tozsamosc;
        else tozsamosc={};
    }
    TozsamoscObrazu::Inspekcja tozsamosc{};
    TozsamoscObrazu::InspekcjaV2 tozsamosc2{};
    MenedzerZadan::Model model;
    Dane aplikacje,uprawnienia,szczegoly,log;
    struct {BwsProcesyNaglowek n;BwsProcesInfoV2 w[BWS_PROCESY_V2_MAKS];} bufor{};
    Tarcza::Migawka zdarzenia{};
    Tarcza::MigawkaV2 zdarzenia2{};
    PzbPolityka::MigawkaV3 polityki3{};
    PzbPolityka::Migawka polityki{};
    PzbPolityka::MigawkaV2 polityki2{};
    PzbPolityka::Zadanie oczekujace{};
    PoleWyboru* siec{};PoleWyboru* czytanie{};PoleWyboru* zapis{};PoleWyboru* ustawienia{};Przycisk* zastosuj{};Przycisk* domyslne{};Etykieta* informacja{};Karty* przeglad{};Etykieta* podsumowanie{};
    bool brudne=false;
    PotwierdzeniePolityki dialog{"Potwierdzenie zmiany domeny","",PrzyciskiDialogu::OkAnuluj,TypDialogu::Ostrzezenie};
    const PzbPolityka::WpisV2* wybrana_polityka()const{
        const auto* w=model.wybrany();if(w)for(uint32_t i=0;i<polityki2.liczba;++i){const auto& p=polityki2.wpisy[i];if(p.p.pid==w->pid&&p.p.generacja==w->generacja)return &p;}return nullptr;
    }
    void wynik_mutacji(uint64_t r,bool anulowano=false){
        if(anulowano){informacja->ustaw_tekst("Anulowano. Polityka bez zmian.");return;}
        char b[640];Tekst t(b,sizeof b);t.dodaj(PzbPolityka::komunikat(r));
        if(r==PzbPolityka::ZAJETY&&polityki3.v2.wersja==3){for(uint32_t i=0;i<polityki3.v2.liczba&&i<PzbPolityka::MAKS;++i){const auto& z=polityki3.v2.wpisy[i];const auto& a=polityki3.blokady[i];
            if(z.p.domena==oczekujace.domena&&a.flagi){t.dodaj(" Rezerwacja w domenie ");t.liczba(a.domena_odbiorcy);t.dodaj(" (");t.liczba(a.czlonkowie);t.dodaj(" procesów). Zakres:");
                if(a.zakres&PRAWO_SIEC)t.dodaj(" sieć");
                if(a.zakres&PRAWO_PLIKI_CZYTAJ)t.dodaj(" odczyt");
                if(a.zakres&PRAWO_PLIKI_ZAPISZ)t.dodaj(" zapis");
                if(a.zakres&PRAWO_USTAWIENIA_APLIKACJI)t.dodaj(" ustawienia");
                t.dodaj(". Wymagana decyzja operatora; Tarcza nie kończy procesów.");break;}}
        }
        informacja->ustaw_tekst(b);
    }
    static uint64_t mutacja(const PzbPolityka::Zadanie& z){
        const auto start=gui_czas_monotoniczny_ns();
        const auto r=bws_wywolaj(BWS_PZB_ZARZADZANIE,reinterpret_cast<uint64_t>(&z),sizeof z,1);
        const auto koniec=gui_czas_monotoniczny_ns();
        if(start&&koniec>=start){
            if(z.operacja==PzbPolityka::PRZYGOTUJ||z.operacja==PzbPolityka::PRZYGOTUJ_DOMYSLNE)tarcza_przygotuj_pomiary[tarcza_przygotuj_liczba++%64]=koniec-start;
            if(z.operacja==PzbPolityka::ZATWIERDZ)tarcza_zatwierdz_pomiary[tarcza_zatwierdz_liczba++%64]=koniec-start;
        }return r;
    }
    void przygotuj(bool przywroc){
        const auto* p=wybrana_polityka();const auto* w=model.wybrany();if(!p||!w)return;
        oczekujace={1,przywroc?PzbPolityka::PRZYGOTUJ_DOMYSLNE:PzbPolityka::PRZYGOTUJ,p->p.pid,0,p->p.generacja,p->p.domena,p->rewizja,
            (p->p.domenowe&~PzbPolityka::OBSLUGIWANE)|(przywroc?0:(siec->czy_zaznaczone()?uint64_t(PRAWO_SIEC):0)|(czytanie->czy_zaznaczone()?uint64_t(PRAWO_PLIKI_CZYTAJ):0)|(zapis->czy_zaznaczone()?uint64_t(PRAWO_PLIKI_ZAPISZ):0)|(ustawienia->czy_zaznaczone()?uint64_t(PRAWO_USTAWIENIA_APLIKACJI):0)),0};
        auto r=mutacja(oczekujace);
        if(r<PzbPolityka::PIERWSZE_POTWIERDZENIE){informacja->ustaw_tekst(PzbPolityka::komunikat(r));return;}
        oczekujace.potwierdzenie=r;
        char b[1024];Tekst t(b,sizeof b);nazwa_potwierdzenia(t,w->nazwa);t.dodaj("\nPID ");t.liczba(w->pid);t.dodaj("; generacja ");t.liczba(w->generacja);
        t.dodaj("\nDomena ");t.liczba(p->p.domena);t.dodaj("; rewizja ");t.liczba(p->rewizja);t.dodaj("\nProcesy objęte zmianą (PID): ");
        for(uint32_t i=0;i<polityki.liczba;++i)if(polityki.wpisy[i].domena==p->p.domena){t.liczba(polityki.wpisy[i].pid);t.dodaj(" ");}
        t.dodaj(przywroc?"\nPrzywrócenie ograniczeń całej domeny do domyślnych.":"\nZmiana ograniczeń całej domeny.");
        const uint64_t bity[]={PRAWO_SIEC,PRAWO_PLIKI_CZYTAJ,PRAWO_PLIKI_ZAPISZ,PRAWO_USTAWIENIA_APLIKACJI};
        const char* nazwy[]={"Sieć","Odczyt plików","Ogólny zapis","Własne ustawienia"};
        for(unsigned i=0;i<4;++i){t.dodaj("\n");t.dodaj(nazwy[i]);t.dodaj(p->p.domenowe&bity[i]?": zakaz -> ":": bez zakazu -> ");t.dodaj(oczekujace.ograniczenia&bity[i]?"zakaz":"bez zakazu");}
        t.dodaj("\nCofnięcie sieci zamyka TCP. Własne i odziedziczone maski pozostają. Brak nowych praw poza bazą.\nTylko runtime, do końca domeny. Anulowanie nie zmienia polityki.");
        dialog.ustaw_wiadomosc(b);dialog.ustaw_przycisk_domyslny(WynikDialogu::Anuluj);
        dialog.przy_wyniku([](OknoDialogowe*,WynikDialogu w,void* p){auto* o=static_cast<OknoTarczy*>(p);
            auto z=o->oczekujace;z.operacja=w==WynikDialogu::OK?PzbPolityka::ZATWIERDZ:PzbPolityka::ANULUJ;
            const auto r=mutacja(z);
            o->brudne=false;o->odswiez();o->wynik_mutacji(w==WynikDialogu::OK?r:PzbPolityka::OK,w!=WynikDialogu::OK);
        },this);
        if(!dialog.pokaz(zarzadca_popupow(),zastosuj)){
            auto z=oczekujace;z.operacja=PzbPolityka::ANULUJ;
            bws_wywolaj(BWS_PZB_ZARZADZANIE,reinterpret_cast<uint64_t>(&z),sizeof z,1);
            informacja->ustaw_tekst("Potwierdzenie nie mieści się w obszarze roboczym. Zmniejsz czcionkę lub zwiększ rozdzielczość. Polityka bez zmian.");
        }
    }
    Etykieta* wybor{};
    TabelaWirtualna* tabele[4]{};Etykieta* stan{};Etykieta* licznik{};bool synchronizacja=false;
    void odrysuj(){
        if(wybor){char b[256];Tekst t(b,sizeof b);const auto* w=model.wybrany();
            if(w){t.dodaj(w->nazwa);t.dodaj(" — PID ");t.liczba(w->pid);t.dodaj(", generacja ");t.liczba(w->generacja);t.dodaj(", PZB ");t.liczba(w->poziom);
                const auto* p=uprawnienia.polityka(w);if(p){t.dodaj(", domena ");t.liczba(p->domena);t.dodaj(" (");t.liczba(p->czlonkowie);t.dodaj(" procesów)");}}
            else t.dodaj("Wybierz proces na karcie Aplikacje.");
            t.dodaj("\nObowiązkowe reguły zasobów PZB nadal obowiązują.");wybor->ustaw_tekst(b);}
        const auto* p=wybrana_polityka();const bool wolno=p&&polityki2.zarzadzanie_dostepne&&(p->flagi&PzbPolityka::ZARZADZALNA);
        if(informacja&&!wolno)informacja->ustaw_tekst(!p?"Wybierz aktywny proces z domeną.":!polityki2.zarzadzanie_dostepne?"Ta instancja ma tylko inspekcję. Uruchom zweryfikowaną Tarczę z zaufanego pulpitu.":"Chroniona domena systemowa. Zarządzanie niedostępne.");
        if(informacja&&p&&(p->flagi&PzbPolityka::ZLECENIE_UNIEWAZNIONE))informacja->ustaw_tekst("Brak ważnego zlecenia. Operacje zasobów wymagają nowego kontekstu 114 v2; zakończenie starego zakresu nie przywraca praw.");
        if(siec){siec->ustaw_wlaczona(wolno&&(polityki2.obslugiwane&PRAWO_SIEC));zastosuj->ustaw_wlaczona(wolno);domyslne->ustaw_wlaczona(wolno);
            czytanie->ustaw_wlaczona(wolno&&(polityki2.obslugiwane&PRAWO_PLIKI_CZYTAJ));zapis->ustaw_wlaczona(wolno&&(polityki2.obslugiwane&PRAWO_PLIKI_ZAPISZ));ustawienia->ustaw_wlaczona(wolno&&(polityki2.obslugiwane&PRAWO_USTAWIENIA_APLIKACJI));
            if(!brudne){synchronizacja=true;siec->ustaw_zaznaczone(p&&(p->p.domenowe&PRAWO_SIEC));czytanie->ustaw_zaznaczone(p&&(p->p.domenowe&PRAWO_PLIKI_CZYTAJ));zapis->ustaw_zaznaczone(p&&(p->p.domenowe&PRAWO_PLIKI_ZAPISZ));ustawienia->ustaw_zaznaczone(p&&(p->p.domenowe&PRAWO_USTAWIENIA_APLIKACJI));synchronizacja=false;}}
        for(auto* t:tabele)if(t)t->uniewaznij();
    }
    void tabela_w_panelu(PanelDokowany& p,Dane& d,int i){auto& t=p.dodaj<TabelaWirtualna>(Dokowanie::Wypelnij);t.ustaw_dostawce(&d);t.ustaw_przewijanie_poziome(true);t.ustaw_szerokosc_wg_naglowkow(true);tabele[i]=&t;}
    void tabela(Karty& k,const char* nazwa,Dane& d){auto* p=new PanelDokowany();tabela_w_panelu(*p,d,d.rodzaj);k.dodaj_karte(nazwa,p);}
    void tekst(Karty& k,const char* nazwa,const char* tresc){k.dodaj_karte(nazwa,new StronaTekstowa(tresc));}
};
}
