from pathlib import Path
p=Path('jadro/bws/pzb_domeny.h');s=p.read_text()
s=s.replace('uint64_t epoka=1;};','uint64_t epoka=1;uint64_t blokada=0;};')
s=s.replace('if(!d||!d->czlonkowie){','const auto* a=domena(c.domena);\n            if(!d||!d->czlonkowie||!a||!a->czlonkowie){')
s=s.replace('if(domena(r->domena)->rewizja==UINT64_MAX)return false;','if(domena(r->domena)->rewizja==UINT64_MAX||domena(r->domena)->blokada)return false;')
s=s.replace('p->wlasne|p->dziedziczone|d->ograniczenia:DOZWOLONE','p->wlasne|p->dziedziczone|d->ograniczenia|d->blokada:DOZWOLONE')
s=s.replace('if(d.epoka==UINT64_MAX||d.rewizja==UINT64_MAX)return false;','if(d.epoka==UINT64_MAX||d.rewizja==UINT64_MAX||d.blokada)return false;')
s=s.replace('    bool przekazanie_argumentu(','''    uint64_t blokada(Tozsamosc t)const {const auto* p=proces(t);const auto* d=p?domena(p->domena):nullptr;return d?d->blokada:0;}
    bool rozpocznij_zmiane(uint64_t id){for(auto& d:domeny_)if(d.id==id){if(d.blokada||d.rewizja==UINT64_MAX||d.epoka==UINT64_MAX)return false;d.blokada=DOZWOLONE;return true;}return false;}
    void zakoncz_zmiane(uint64_t id){for(auto& d:domeny_)if(d.id==id)d.blokada=0;}
    const Delegacja* blokujaca(uint64_t id,uint64_t zakres=DOZWOLONE)const {for(const auto& c:delegacje_)if(c.id&&c.domena==id&&(c.zakres&zakres))return &c;return nullptr;}
    uint32_t liczba_rezerwacji()const {uint32_t n=0;for(const auto& c:delegacje_)if(c.id)++n;return n;}
    bool przekazanie_argumentu(''')
s=s.replace('if(a->domena==b->domena || !zakres)return true;','if(blokada(od)||blokada(do_))return false;\n        if(a->domena==b->domena || !zakres)return true;')
p.write_text(s)
p=Path('jadro/bws/pzb_delegacja.cpp');s=p.read_text().replace('return wazny(p)?prawa:prawa&~PzbDomeny::DOZWOLONE;','const PzbDomeny::Tozsamosc t{uint32_t(p.pid),scheduler_generacja_procesu(int(p.pid))};return (wazny(p)?prawa:prawa&~PzbDomeny::DOZWOLONE)&~PzbDomeny::tabela.blokada(t);');p.write_text(s)
p=Path('jadro/bws/pzb_domeny.cpp');s=p.read_text().replace('uint64_t rewizja){','uint64_t rewizja,bool (*autoryzacja)(void*),void* kontekst){')
s=s.replace('if(d->rewizja==UINT64_MAX)return BLAD;','if(d->rewizja==UINT64_MAX||d->epoka==UINT64_MAX)return BLAD;')
s=s.replace('struct Straznik {bool& b;Straznik(bool&v):b(v){b=true;}~Straznik(){b=false;}} straznik(trwa);','''if(!tabela.rozpocznij_zmiane(id))return ZAJETY;
    struct Straznik {bool& b;uint64_t id;Straznik(bool&v,uint64_t i):b(v),id(i){b=true;}~Straznik(){tabela.zakoncz_zmiane(id);b=false;}} straznik(trwa,id);''')
s=s.replace('if(!d||d->rewizja!=oczekiwana)return NIEAKTUALNE;','''const bool po_cleanup=(maska&PRAWO_SIEC)!=0;
    const auto stan=__atomic_load_n(&tablica_procesow[cel.pid].stan,__ATOMIC_ACQUIRE);
    if(!d||d->rewizja!=oczekiwana||scheduler_generacja_procesu(int(cel.pid))!=cel.generacja||stan==PROCES_PUSTY||stan==PROCES_KONCZACY||stan==PROCES_ZABLOKOWANY)
        return po_cleanup?NIEAKTUALNE_PO_COFNIECIU:NIEAKTUALNE;
    if(autoryzacja&&!autoryzacja(kontekst))return po_cleanup?AUTORYZACJA_PO_COFNIECIU:BRAK_UPRAWNIEN;''')
p.write_text(s)
p=Path('jadro/bws/pzb_domeny.h');s=p.read_text().replace('uint64_t maska,uint64_t rewizja);','uint64_t maska,uint64_t rewizja,bool (*autoryzacja)(void*)=nullptr,void* kontekst=nullptr);');p.write_text(s)
p=Path('jadro/bws/pzb_polityka_api.h');s=p.read_text().replace('COFNIECIE_NIEUDANE=13','COFNIECIE_NIEUDANE=13,NIEAKTUALNE_PO_COFNIECIU=14,AUTORYZACJA_PO_COFNIECIU=15')
s=s.replace('Trwa operacja sieciowa lub przekazanie do innej aplikacji. Zakończ procesy domeny odbiorcy delegacji i ponów.','Zasób zajęty: trwa operacja sieciowa lub zachowane przekazanie. Sprawdź domenę odbiorcy; zwolnienie może wymagać działania operatora.')
s=s.replace('Nie udało się zwolnić zasobu. Ograniczenie nie zostało zatwierdzone.','Cleanup nieukończony. Polityka bez zmian; część połączeń TCP mogła zostać zamknięta.')
s=s.replace('    case BRAK_INTERAKCJI:', '    case NIEAKTUALNE_PO_COFNIECIU:return "Cel lub skład domeny zmienił się podczas cleanup. Polityka bez zmian; TCP mogły zostać zamknięte.";\n    case AUTORYZACJA_PO_COFNIECIU:return "Autoryzacja lub fokus wygasły podczas cleanup. Polityka bez zmian; TCP mogły zostać zamknięte.";\n    case BRAK_INTERAKCJI:')
s=s.replace('enum Operacja :', '''struct Blokada {uint64_t domena_nadawcy,domena_odbiorcy,zakres;uint32_t czlonkowie,flagi;};
// 113 v3: identyczna migawka v2 + jeden autorytatywny blokujacy odbiorca na proces.
struct MigawkaV3 {MigawkaV2 v2;Blokada blokady[MAKS];};
static_assert(sizeof(Blokada)==32&&sizeof(MigawkaV3)==1824,"ABI 113 v3");
enum Operacja :''')
p.write_text(s)
# Invalid clipboard index must not retain anything.
p=Path('jadro/bws/syscalls.cpp');s=p.read_text().replace('if(schowek_plikow.operacja!=BWS_SCHOWEK_PUSTY) {','if(schowek_plikow.operacja!=BWS_SCHOWEK_PUSTY) {\n            if(index>=schowek_plikow.zarezerwowane)return 0;').replace('            if(index>=schowek_plikow.zarezerwowane)return 0;\n            copy=schowek_elementy[index];','            copy=schowek_elementy[index];');p.write_text(s)
