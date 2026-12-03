from pathlib import Path
p=Path('jadro/bws/tarcza.h');s=p.read_text();i=s.index('constexpr bool uprawniony')
s=s[:i]+'''// V2: 512 rekordów, z czego 64 zarezerwowane dla zmian polityki i ich wyników.
constexpr uint32_t WERSJA_V2=2,POJEMNOSC_V2=512,ZNACZACE=64;
enum Decyzja:uint32_t {ODMOWA=1,SUKCES=2,ZAJETE=3,BLAD_OPERACJI=4,STARE_ZLECENIE=5};
enum Flagi:uint32_t {CZAS_NS=1,CZAS_TICK=2,CZAS_KALENDARZOWY=4,CEL_ZWERYFIKOWANY=8};
struct ZdarzenieV2 {
    uint64_t sekwencja,ostatnia_sekwencja,pierwszy_czas,ostatni_czas,pierwszy_kalendarz,ostatni_kalendarz;
    uint64_t generacja,domena,generacja_celu,domena_celu,rewizja,wystapienia;
    uint32_t pid,pid_celu,pzb,bws,kategoria,decyzja,powod,flagi;
};
struct MigawkaV2 {
    uint32_t wersja,liczba,pojemnosc,rozmiar_wpisu;
    uint64_t nadpisane,utracone_wystapienia,odrzucone,ostatnia_sekwencja;
    ZdarzenieV2 wpisy[POJEMNOSC_V2];
};
static_assert(sizeof(ZdarzenieV2)==128&&sizeof(MigawkaV2)==65584,"ABI dziennika 112 v2");
constexpr uint32_t decyzja(uint32_t kat){return kat==ZMIANA_POLITYKI||kat==PRZYWROCENIE?SUKCES:
    kat==ZASOB_ZAJETY?ZAJETE:kat==BLAD_POLITYKI||kat==COFNIECIE_ZASOBU_NIEUDANE||kat==NIEPOPRAWNE_ZADANIE?BLAD_OPERACJI:
    kat==DELEGACJA||kat==NIEAKTUALNA_POLITYKA?STARE_ZLECENIE:ODMOWA;}
inline const char* opis_operacji(uint32_t bws){switch(bws){
    case 2:return "Odczyt pliku";case 3:return "Zapis pliku";case 5:return "Lista plików";
    case 6:return "Utworzenie pliku";case 7:return "Usunięcie pliku";case 8:return "Utworzenie katalogu";
    case 10:return "Uruchomienie aplikacji";case 11:return "DNS";case 12:return "HTTP";case 13:return "Pobranie do pliku";
    case 69:return "Wysłanie IPC";case 70:case 114:return "Odbiór IPC";case 79:return "Utworzenie TCP";
    case 80:return "Połączenie TCP";case 81:return "Wysłanie TCP";case 82:return "Odczyt TCP";case 83:return "Zamknięcie TCP";
    case 94:return "HTTP 64";case 95:return "HTTPS 64";case 98:return "Kopiowanie pliku";
    case 103:return "Inspekcja procesów";case 112:return "Odczyt dziennika";case 113:return "Inspekcja domen";
    case 115:return "Zarządzanie polityką";case 116:return "Zakończenie zlecenia";default:return "Operacja BWS";
}}
''' +s[i:]
s=s.replace('''        if (sekwencja_ == UINT64_MAX) return;''','''        ZdarzenieV2 e{};e.pid=pid;e.generacja=gen;e.pzb=pzb;e.bws=bws;e.kategoria=kat;e.decyzja=decyzja(kat);
        dodaj(e);
    }
    void dodaj(ZdarzenieV2 e) {
        if (sekwencja_ == UINT64_MAX) {nasyc(odrzucone_,1);return;}''')
s=s.replace('wpisy_[nastepny_] = {++sekwencja_, gen, pid, pzb, bws, kat};','wpisy_[nastepny_] = {++sekwencja_, e.generacja, e.pid, e.pzb, e.bws, e.kategoria};')
s=s.replace('if (liczba_ < POJEMNOSC) ++liczba_; else ++nadpisane_;','''if (liczba_ < POJEMNOSC) ++liczba_; else nasyc(nadpisane_,1);
        const bool wazne=e.bws==115||e.kategoria==ZMIANA_POLITYKI||e.kategoria==PRZYWROCENIE;
        const uint32_t start=wazne?POJEMNOSC_V2-ZNACZACE:0,cap=wazne?ZNACZACE:POJEMNOSC_V2-ZNACZACE;
        auto& next=wazne?nastepny_wazny_:nastepny_zwykly_;
        // Od najnowszego slotu; pełny koszt jest ograniczony do 448 porównań.
        for(uint32_t n=0;n<cap;++n){auto& a=v2_[start+(next+cap-1-n)%cap];
            if(a.wystapienia&&rownowazne(a,e)){
                a.ostatnia_sekwencja=sekwencja_;a.ostatni_czas=e.ostatni_czas;a.ostatni_kalendarz=e.ostatni_kalendarz;nasyc(a.wystapienia,1);return;
            }
        }
        auto& a=v2_[start+next];
        if(a.wystapienia){nasyc(nadpisane_v2_,1);nasyc(utracone_,a.wystapienia);}
        e.sekwencja=e.ostatnia_sekwencja=sekwencja_;e.pierwszy_czas=e.ostatni_czas;
        e.pierwszy_kalendarz=e.ostatni_kalendarz;e.wystapienia=1;a=e;
        next=(next+1)%cap;''')
s=s.replace('private:\n    Zdarzenie wpisy_', '''    void pobierz(MigawkaV2& out)const {
        out={};out.wersja=WERSJA_V2;out.pojemnosc=POJEMNOSC_V2;out.rozmiar_wpisu=sizeof(ZdarzenieV2);
        out.nadpisane=nadpisane_v2_;out.utracone_wystapienia=utracone_;out.odrzucone=odrzucone_;out.ostatnia_sekwencja=sekwencja_;
        // Kolejnosc pierwszego wystapienia, najnowsze wystapienie pozostaje jawne.
        for(const auto& e:v2_)if(e.wystapienia){uint32_t j=out.liczba++;while(j&&out.wpisy[j-1].sekwencja>e.sekwencja){out.wpisy[j]=out.wpisy[j-1];--j;}out.wpisy[j]=e;}
    }
private:
    static void nasyc(uint64_t& a,uint64_t b){a=b>UINT64_MAX-a?UINT64_MAX:a+b;}
    static bool rownowazne(const ZdarzenieV2& a,const ZdarzenieV2& b){
        return a.pid==b.pid&&a.generacja==b.generacja&&a.domena==b.domena&&a.pid_celu==b.pid_celu&&
            a.generacja_celu==b.generacja_celu&&a.domena_celu==b.domena_celu&&a.pzb==b.pzb&&a.bws==b.bws&&
            a.kategoria==b.kategoria&&a.decyzja==b.decyzja&&a.powod==b.powod&&a.rewizja==b.rewizja&&a.flagi==b.flagi;
    }
    ZdarzenieV2 v2_[POJEMNOSC_V2]{};
    uint64_t nadpisane_v2_=0,utracone_=0,odrzucone_=0;
    uint32_t nastepny_wazny_=0,nastepny_zwykly_=0;
    Zdarzenie wpisy_''')
s=s.replace('void rejestruj(const proces_t& proces,uint32_t kategoria);','void rejestruj(const proces_t& proces,uint32_t kategoria);\nvoid rejestruj_polityke(const proces_t& proces,uint32_t kategoria,uint32_t powod,uint32_t cel=0,uint64_t generacja=0);')
p.write_text(s)
