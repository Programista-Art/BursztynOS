from pathlib import Path
p=Path('jadro/bws/syscalls.cpp');s=p.read_text()
a=s.index('void Tarcza::rejestruj(');b=s.index('\nextern "C" bool loader_tarcza',a)
s=s[:a]+'''void Tarcza::rejestruj_polityke(const proces_t& p,uint32_t kategoria,uint32_t powod,uint32_t cel,uint64_t generacja){
    ZdarzenieV2 e{};e.pid=uint32_t(p.pid);e.generacja=scheduler_generacja_procesu(int(p.pid));
    e.pzb=p.poziom_zaufania;e.bws=uint32_t(g_ostatni_bws);e.kategoria=kategoria;e.decyzja=decyzja(kategoria);e.powod=powod;
    e.ostatni_czas=hpet_dostepny()?czas_monotoniczny_ns():scheduler_pobierz_tick();e.flagi=hpet_dostepny()?CZAS_NS:CZAS_TICK;
    const auto* a=PzbDomeny::tabela.proces({e.pid,e.generacja});if(a)e.domena=a->domena;
    const auto* t=PzbDomeny::tabela.proces({cel,generacja});
    if(t&&scheduler_generacja_procesu(int(cel))==generacja){e.pid_celu=cel;e.generacja_celu=generacja;e.domena_celu=t->domena;e.flagi|=CEL_ZWERYFIKOWANY;
        const auto* d=PzbDomeny::tabela.domena(t->domena);if(d)e.rewizja=d->rewizja;}
    dziennik.dodaj(e);
}
void Tarcza::rejestruj(const proces_t& p,uint32_t kategoria){
    if((kategoria==PLIKI||kategoria==JAWNE_OGRANICZENIE)&&!PzbDelegacja::wazny(p))kategoria=DELEGACJA;
    rejestruj_polityke(p,kategoria,0);
}
''' +s[b:]
s=s.replace('    auto odmowa=[&](uint64_t r)', '    Zadanie z{};bool dane_celu=false;\n    auto odmowa=[&](uint64_t r)')
s=s.replace('        Tarcza::rejestruj(p,k);return r;','        Tarcza::rejestruj_polityke(p,k,uint32_t(r),dane_celu?z.pid:0,dane_celu?z.generacja:0);return r;')
s=s.replace('    Zadanie z{};\n    if(rezerwa', '    if(rezerwa')
s=s.replace('    if(!d->zarzadzalna)return odmowa(CHRONIONY);','    dane_celu=true;\n    if(!d->zarzadzalna)return odmowa(CHRONIONY);')
s=s.replace('    Tarcza::rejestruj(p,przygotowane.operacja==PRZYGOTUJ_DOMYSLNE?Tarcza::PRZYWROCENIE:Tarcza::ZMIANA_POLITYKI);','    Tarcza::rejestruj_polityke(p,przygotowane.operacja==PRZYGOTUJ_DOMYSLNE?Tarcza::PRZYWROCENIE:Tarcza::ZMIANA_POLITYKI,uint32_t(OK),z.pid,z.generacja);')
s=s.replace('if(arg3==2){\n            if(!arg1||arg2<sizeof(PzbPolityka::MigawkaV2))', 'if(arg3==2||arg3==3){\n            if(!arg1||arg2<(arg3==3?sizeof(PzbPolityka::MigawkaV3):sizeof(PzbPolityka::MigawkaV2)))')
s=s.replace('            static PzbPolityka::MigawkaV2 v;v={};v.wersja=2;', '            static PzbPolityka::MigawkaV3 pelna;pelna={};auto& v=pelna.v2;v.wersja=uint32_t(arg3);')
s=s.replace('auto& w=v.wpisy[v.liczba++];w.p=', '''auto& info=pelna.blokady[v.liczba];const auto* blok=PzbDomeny::tabela.blokujaca(d->id);
                if(blok){const auto* rd=PzbDomeny::tabela.domena(blok->odbiorca_domena);info={d->id,blok->odbiorca_domena,blok->zakres,rd?rd->czlonkowie:0,1};}
                auto& w=v.wpisy[v.liczba++];w.p=''')
s=s.replace('reinterpret_cast<void*>(arg1),&v,sizeof v)', 'reinterpret_cast<void*>(arg1),&pelna,arg3==3?sizeof pelna:sizeof v)')
s=s.replace('        if (arg3 != Tarcza::WERSJA) return Tarcza::ZLA_WERSJA;', '''        if(arg3==Tarcza::WERSJA_V2){
            if(!arg1||arg2<sizeof(Tarcza::MigawkaV2))return Tarcza::ZLY_BUFOR;
            static Tarcza::MigawkaV2 v2;Tarcza::dziennik.pobierz(v2);
            return skopiuj_do_przestrzeni_uzytkownika(reinterpret_cast<void*>(arg1),&v2,sizeof v2)?Tarcza::OK:Tarcza::ZLY_BUFOR;
        }
        if (arg3 != Tarcza::WERSJA) return Tarcza::ZLA_WERSJA;''')
# Actual denial paths receive actor domain/time via common logger.
a=s.index('        Tarcza::dziennik.dodaj(static_cast<uint32_t>(proces.pid),',s.index('if (nr_funkcji != BWS_SOCKET_CLOSE'))
b=s.index('        return 0;',a)
old=s[a:b];new=old[old.index('            (PzbDomeny::'):].strip();new=new[:new.rfind(');')]
s=s[:a]+'        Tarcza::rejestruj(proces,\n'+new+');\n'+s[b:]
a=s.index('            Tarcza::dziennik.dodaj(static_cast<uint32_t>(proces.pid),',s.index('if (nr_funkcji == BWS_TARCZA_ZDARZENIA)'))
b=s.index('            return Tarcza::BRAK_UPRAWNIEN;',a)
s=s[:a]+'            Tarcza::rejestruj(proces,Tarcza::INSPEKCJA);\n'+s[b:]
p.write_text(s)
# Optional BWS103 flag; existing v2 full-memory default untouched.
p=Path('jadro/bws/procesy_migawka.h');s=p.read_text().replace('inline constexpr uint32_t BWS_PROCESY_V2_ABI = 2U;', 'inline constexpr uint32_t BWS_PROCESY_V2_ABI = 2U;\ninline constexpr uint64_t BWS_PROCESY_BEZ_POMIARU_PAMIECI = 1U; // arg4: liczniki, bez przejścia tablic stron');p.write_text(s)
p=Path('jadro/bws/bws_nowoczesne.cpp');s=p.read_text().replace('uint64_t rozmiar, uint64_t wersja) {\n    if (!wolno_zarzadzac_procesami', 'uint64_t rozmiar, uint64_t wersja,uint64_t opcje=0) {\n    if(opcje&~BWS_PROCESY_BEZ_POMIARU_PAMIECI)return BWS_MIGAWKA_ZLY_BUFOR;\n    if (!wolno_zarzadzac_procesami')
s=s.replace('if (s.stan != PROCES_ZABLOKOWANY && zmierz_pamiec', 'if (!(opcje&BWS_PROCESY_BEZ_POMIARU_PAMIECI) && s.stan != PROCES_ZABLOKOWANY && zmierz_pamiec')
s=s.replace('procesy_migawka(*proces, a1, a2, a3);','procesy_migawka(*proces, a1, a2, a3,a4);');p.write_text(s)
