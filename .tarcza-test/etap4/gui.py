from pathlib import Path
p=Path('programy/tarcza/okno.h');s=p.read_text()
s=s.replace('Tarcza::Migawka* zdarzenia = nullptr;','Tarcza::Migawka* zdarzenia = nullptr;\n    Tarcza::MigawkaV2* zdarzenia2 = nullptr;\n    bool tylko_domena=false;uint32_t wynik=0;')
pos=s.index('    const Tarcza::Zdarzenie* zdarzenie(')
s=s[:pos]+'''    bool pasuje(const Tarcza::ZdarzenieV2& e)const {
        const auto* w=model.wybrany();const auto* p=polityka(w);
        return (!kategoria||e.kategoria==kategoria)&&(!wynik||e.decyzja==wynik)&&
            (!tylko_wybrany||(w&&((e.pid==w->pid&&e.generacja==w->generacja)||
                ((e.flagi&Tarcza::CEL_ZWERYFIKOWANY)&&e.pid_celu==w->pid&&e.generacja_celu==w->generacja))))&&
            (!tylko_domena||(p&&(e.domena==p->domena||((e.flagi&Tarcza::CEL_ZWERYFIKOWANY)&&e.domena_celu==p->domena))));
    }
    const Tarcza::ZdarzenieV2* zdarzenie2(size_t r)const {
        if(zdarzenia2)for(uint32_t i=0;i<zdarzenia2->liczba&&i<Tarcza::POJEMNOSC_V2;++i)if(pasuje(zdarzenia2->wpisy[i])){if(!r--)return &zdarzenia2->wpisy[i];}return nullptr;
    }
''' +s[pos:]
s=s.replace('size_t n=0;if(zdarzenia)', 'size_t n=0;if(zdarzenia2){for(uint32_t i=0;i<zdarzenia2->liczba&&i<Tarcza::POJEMNOSC_V2;++i)if(pasuje(zdarzenia2->wpisy[i]))++n;return n;}if(zdarzenia)')
s=s.replace('rodzaj==2?2:6;', 'rodzaj==2?2:zdarzenia2?12:6;')
s=s.replace('        return k<liczba_kolumn()', '        static const char* e2[]={"Sekwencja pierwsza / ostatnia","Inicjator PID / generacja","Domena inicjatora","Cel PID / generacja","Domena celu","Operacja","Wynik","Powód jądra","Wystąpienia","Pierwszy / ostatni czas","Rewizja","BWS"};\n        return k<liczba_kolumn()')
s=s.replace('rodzaj==2?d[k]:e[k]', 'rodzaj==2?d[k]:zdarzenia2?e2[k]:e[k]')
s=s.replace('        else {const auto* e=zdarzenie(r);', '''        else if(zdarzenia2){const auto* e=zdarzenie2(r);if(!e)return "";
            switch(k){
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
                return e->kategoria==Tarcza::DELEGACJA?"Kontekst delegacji niedozwolony lub nieaktualny":
                    e->kategoria==Tarcza::ZASOB_CHRONIONY?"Obowiązkowa ochrona zasobu PZB":
                    e->kategoria==Tarcza::WLASNOSC?"Inny właściciel zasobu":
                    e->kategoria==Tarcza::JAWNE_OGRANICZENIE?"Aktywne ograniczenie domeny":"Brak wymaganego prawa";
            case 8:t.liczba(e->wystapienia);break;
            case 9:t.liczba(e->pierwszy_czas);t.dodaj(" / ");t.liczba(e->ostatni_czas);t.dodaj(e->flagi&Tarcza::CZAS_NS?" ns":e->flagi&Tarcza::CZAS_TICK?" tick":" — czas niedostępny");break;
            case 10:t.liczba(e->rewizja);break;case 11:t.liczba(e->bws);break;
            }
        }
        else {const auto* e=zdarzenie(r);''')
s=s.replace('        licznik=&events->dodaj', '''        auto& fd=events->dodaj<Przycisk>(Dokowanie::Gora,"Domena: wszystkie");
        fd.przy_kliknieciu([](Przycisk* b,void* p){auto* o=static_cast<OknoTarczy*>(p);o->log.tylko_domena=!o->log.tylko_domena;b->ustaw_tekst(o->log.tylko_domena?"Domena: zaznaczona":"Domena: wszystkie");o->odrysuj();},this);
        auto& fw=events->dodaj<Przycisk>(Dokowanie::Gora,"Wynik: wszystkie");
        fw.przy_kliknieciu([](Przycisk* b,void* p){auto* o=static_cast<OknoTarczy*>(p);o->log.wynik=(o->log.wynik+1)%6;static const char* n[]={"Wynik: wszystkie","Wynik: odmowa dostępu","Wynik: zatwierdzono","Wynik: zasób zajęty","Wynik: błąd operacji","Wynik: nieaktualne zlecenie"};b->ustaw_tekst(n[o->log.wynik]);o->odrysuj();},this);
        licznik=&events->dodaj''')
s=s.replace('Dziennik: ostatnie 64 zdarzenia,','Dziennik v2: 512 agregatów (64 zarezerwowane dla zarządzania),')
s=s.replace('BWS_PROCESY_V2_ABI);','BWS_PROCESY_V2_ABI,BWS_PROCESY_BEZ_POMIARU_PAMIECI);')
a=s.index('        r=bws_wywolaj(BWS_TARCZA_ZDARZENIA,');b=s.index('        polityki={};',a)
s=s[:a]+'''        r=bws_wywolaj(BWS_TARCZA_ZDARZENIA,reinterpret_cast<uint64_t>(&zdarzenia2),sizeof zdarzenia2,Tarcza::WERSJA_V2);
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
''' +s[b:]
s=s.replace('uprawnienia.polityki=&polityki;szczegoly.polityki=&polityki;', 'uprawnienia.polityki=&polityki;szczegoly.polityki=&polityki;log.polityki=&polityki;')
s=s.replace('if(zdarzenia.wersja==1)sum.liczba(zdarzenia.liczba);', 'if(log.zdarzenia2)sum.liczba(zdarzenia2.liczba);else if(zdarzenia.wersja==1)sum.liczba(zdarzenia.liczba);')
s=s.replace('    Tarcza::Migawka zdarzenia{};', '    Tarcza::Migawka zdarzenia{};\n    Tarcza::MigawkaV2 zdarzenia2{};\n    PzbPolityka::MigawkaV3 polityki3{};')
s=s.replace('o->informacja->ustaw_tekst(w==WynikDialogu::OK?PzbPolityka::komunikat(r):"Anulowano. Polityka bez zmian.");','o->wynik_mutacji(w==WynikDialogu::OK?r:PzbPolityka::OK,w!=WynikDialogu::OK);')
pos=s.index('    void przygotuj(bool przywroc)')
s=s[:pos]+'''    void wynik_mutacji(uint64_t r,bool anulowano=false){
        if(anulowano){informacja->ustaw_tekst("Anulowano. Polityka bez zmian.");return;}
        char b[640];Tekst t(b,sizeof b);t.dodaj(PzbPolityka::komunikat(r));
        if(r==PzbPolityka::ZAJETY&&polityki3.v2.wersja==3){for(uint32_t i=0;i<polityki3.v2.liczba&&i<PzbPolityka::MAKS;++i){const auto& z=polityki3.v2.wpisy[i];const auto& a=polityki3.blokady[i];
            if(z.p.domena==oczekujace.domena&&a.flagi){t.dodaj(" Rezerwacja w domenie ");t.liczba(a.domena_odbiorcy);t.dodaj(" (");t.liczba(a.czlonkowie);t.dodaj(" procesów). Zakres:");
                if(a.zakres&PRAWO_SIEC)t.dodaj(" sieć");if(a.zakres&PRAWO_PLIKI_CZYTAJ)t.dodaj(" odczyt");if(a.zakres&PRAWO_PLIKI_ZAPISZ)t.dodaj(" zapis");if(a.zakres&PRAWO_USTAWIENIA_APLIKACJI)t.dodaj(" ustawienia");
                t.dodaj(". Odbiorca może przechowywać pracę; potrzebna decyzja operatora. Brak automatycznego zakończenia.");break;}}
        }
        informacja->ustaw_tekst(b);
    }
''' +s[pos:]
s=s.replace('informacja->ustaw_preferowany_rozmiar({-1,48})','informacja->ustaw_preferowany_rozmiar({-1,72})')
p.write_text(s)
