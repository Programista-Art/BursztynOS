#pragma once
/*
 * Bursztyn OS - Faza 6-S.5a-BOOT-SAFE-R (R-A1): rozliczanie zwalniania ramek i zachowanie wlasnosci.
 *
 * Czysta logika (bez asemblera, bez stanu globalnego, bez blokad) - wspolna dla jadra (pamiec.h, vmm.cpp,
 * bufory_grafiki.cpp, stos_jadra.cpp, shm_obiekty.inc, dma.cpp, sterowniki) i testow hosta.
 *
 * ZASADY:
 *   ZACHOWANA WLASNOSC NIE JEST UDANYM ZWOLNIENIEM. Zasob jest liczony jako zwolniony wylacznie po wyniku ZWOLNIONA.
 *   LOGICZNE ZNISZCZENIE NIE JEST FIZYCZNYM ZWOLNIENIEM. Obiekt moze przestac byc widoczny, a jego ramki - jesli
 *   PMM ich nie przyjal - pozostaja zajete i musza zachowac metadane wlasnosci (wpis tablicy stron, PA w obiekcie).
 *   Obiekt wieloramkowy: kazda ramka rozliczana osobno (bez falszywego wyniku "calosc albo nic"); ciagly zakres PMM
 *   (PmmZwolnijCiagleRamki) pozostaje calosc-albo-nic po stronie PMM - sanityzacja przed publikacja jako wolny.
 *   Brak automatycznych ponowien: zasob z zachowana wlasnoscia przechodzi w stan terminalny wlasciciela.
 *   BOOT-SAFE-R2: LICZNIKI NIE SA METADANYMI WLASNOSCI. ODMOWA NIE JEST DOWODEM WLASNOSCI. NIEZNANE NIE JEST ZWOLNIONE.
 *   Tozsamosc (PA) ramki nieprzyjetej przez PMM pozostaje w metadanych wlasciciela (wpis tablicy stron procesu, PA w
 *   obiekcie, wskaznik, deskryptor albo rekord terminalny zasobu) - nigdy wylacznie w liczniku i nigdy w zaleznosci od
 *   powodzenia ponownego mapowania.
 */
#include <stdint.h>

/*
 * Wynik PmmZwolnijRamke / PmmZwolnijCiagleRamki (Faza 6-S.5a-BOOT-SAFE, H4 - kontrakt w hhdm_kontrakt.h i pmm.cpp
 * "ZWALNIANIE"). Definicja przeniesiona BEZ ZMIAN z pamiec.h (pamiec.h dolacza ten naglowek).
 */
enum class WynikZwolnieniaRamki : uint32_t {
    ZWOLNIONA = 0,                    // wyzerowana i wolna
    ADRES_NIEPOPRAWNY = 1,            // 0, niewyrownany, poza PMM, przepelnienie, liczba 0 / za duza
    PMM_NIEGOTOWY = 2,
    NIE_ZARZADZANA = 3,               // poza pamiecia dostepna albo zarezerwowana na stale (obraz, firmware, MMIO)
    JUZ_WOLNA = 4,                    // powtorne zwolnienie - stan bez zmian
    ODMOWA_STRAZNIKA = 5,             // ramka kodu w stanie != ZWYKLA (Faza 4C-S2)
    ZATRZYMANA_BEZ_SANITYZACJI = 6,   // brak potwierdzonego zapisywalnego aliasu HHDM - ramka pozostaje zajeta
};

namespace WlasnoscRamek {

/*
 * Skutek dla WLASCICIELA ramki (BOOT-SAFE-R2: cztery rozlaczne klasy, kolejnosc sprawdzen w pmm.cpp "ZWALNIANIE"):
 *   ZWOLNIONA         - potwierdzone zwolnienie: ramka wyzerowana i wolna; wlasciciel usuwa metadane i rozlicza.
 *   ZACHOWANA         - potwierdzony zasob zatrzymany: PMM sprawdzil, ze ramka jest zarzadzana, zajeta i nie jest ramka
 *                       strefy kodu, ale nie zwolnil jej (ZATRZYMANA_BEZ_SANITYZACJI). Wlasciciel zachowuje metadane.
 *   ANOMALIA          - wykryta anomalia wlasnosci: PMM potwierdzil, ze ramka NIE jest zajeta ramka zarzadzana
 *                       (JUZ_WOLNA, NIE_ZARZADZANA, ADRES_NIEPOPRAWNY). Metadane wlasciciela byly niespojne; ramka nie
 *                       jest jego wlasnoscia - nie wolno jej zwalniac ponownie ani mapowac. Liczona osobno.
 *   NIEROZSTRZYGNIETA - wlasnosc nierozstrzygnieta: PMM odmowil BEZ potwierdzenia, ze ramka nalezy do wolajacego
 *                       (PMM_NIEGOTOWY - nic nie sprawdzono; ODMOWA_STRAZNIKA - ramka w stanie strefy kodu != ZWYKLA,
 *                       czyli pod wladza strefy kodu) albo wynik spoza kontraktu. NIEZNANE NIE JEST ZWOLNIONE: wlasciciel
 *                       zachowuje tozsamosc jak dla ZACHOWANA (zasob terminalny, bez ponowien), ale ODMOWA NIE JEST
 *                       DOWODEM WLASNOSCI - tozsamosc jest wylacznie diagnostyczna: nie uprawnia do ponownego mapowania,
 *                       dostepu ani zwalniania.
 */
enum class Skutek : uint8_t { ZWOLNIONA = 0, ZACHOWANA = 1, ANOMALIA = 2, NIEROZSTRZYGNIETA = 3 };

constexpr Skutek skutek(WynikZwolnieniaRamki w) {
    return w == WynikZwolnieniaRamki::ZWOLNIONA ? Skutek::ZWOLNIONA
         : w == WynikZwolnieniaRamki::ZATRZYMANA_BEZ_SANITYZACJI ? Skutek::ZACHOWANA
         : (w == WynikZwolnieniaRamki::JUZ_WOLNA || w == WynikZwolnieniaRamki::NIE_ZARZADZANA ||
            w == WynikZwolnieniaRamki::ADRES_NIEPOPRAWNY) ? Skutek::ANOMALIA
         : Skutek::NIEROZSTRZYGNIETA;   // PMM_NIEGOTOWY, ODMOWA_STRAZNIKA, wartosc spoza kontraktu
}

/* Czy wlasciciel MUSI zachowac tozsamosc ramki (nie zerowac PA/wpisu/wskaznika/deskryptora). */
constexpr bool tozsamosc_zachowana(Skutek s) { return s == Skutek::ZACHOWANA || s == Skutek::NIEROZSTRZYGNIETA; }

/* Bilans operacji zwalniania (per obiekt / per wywolanie). */
struct Bilans {
    uint64_t zwolnione = 0;           // ramki przyjete przez PMM
    uint64_t zachowane = 0;           // ramki pozostawione wlascicielowi (metadane zachowane)
    uint64_t anomalie = 0;            // ramki odrzucone jako nie-wlasne (metadane niespojne)
    uint64_t nierozstrzygniete = 0;   // ramki z odmowa bez potwierdzenia wlasnosci (tozsamosc zachowana diagnostycznie)
    void dolicz(Skutek s) {
        if (s == Skutek::ZWOLNIONA) ++zwolnione;
        else if (s == Skutek::ZACHOWANA) ++zachowane;
        else if (s == Skutek::ANOMALIA) ++anomalie;
        else ++nierozstrzygniete;
    }
    /* Ramki, ktorych tozsamosc wlasciciel zachowal (nie zwolnione i nie anomalne). */
    uint64_t utrzymane() const { return zachowane + nierozstrzygniete; }
    /* Obiekt mozna fizycznie zakonczyc (usunac metadane) tylko wtedy, gdy kazda ramka zostala zwolniona. */
    bool calkowite() const { return zachowane == 0 && anomalie == 0 && nierozstrzygniete == 0; }
};

/*
 * Wskaznik wlasnosci pojedynczej ramki (np. statyczne pole sterownika): ZWOLNIONA albo ANOMALIA -> wskaznik zerowany
 * (ramka nie jest juz wlasnoscia), ZACHOWANA/NIEROZSTRZYGNIETA -> wskaznik pozostaje (jedyne metadane ramki).
 * Zwolnij: WynikZwolnieniaRamki(uint64_t pa).
 */
template <class Zwolnij>
Skutek zwolnij_wskaznik(void*& ramka, Zwolnij zwolnij, Bilans* b = nullptr) {
    if (!ramka) return Skutek::ZWOLNIONA;
    const Skutek s = skutek(zwolnij(reinterpret_cast<uint64_t>(ramka)));
    if (!tozsamosc_zachowana(s)) ramka = nullptr;
    if (b) b->dolicz(s);
    return s;
}

/*
 * BOOT-SAFE-R2: tozsamosc ramki zasobu stronicowanego jadra, ktorej PMM nie przyjal (albo pierwszej anomalii).
 * WYLACZNIE metadane wlasnosci/diagnostyki - zaden kod nie uzywa jej do mapowania, dostepu ani zwalniania.
 */
struct ZatrzymanaStrona {
    uint64_t va = 0;
    uint64_t pa = 0;                  // 0 = brak rekordu
    WynikZwolnieniaRamki wynik = WynikZwolnieniaRamki::ZWOLNIONA;
    Skutek skutek = Skutek::ZWOLNIONA;
    bool obecna() const { return pa != 0; }
};

/*
 * Rekord terminalny zasobu stronicowanego (slot bufora grafiki, slot stosu Ring 0) - metadane LOKALNE wlasciciela,
 * jeden na zasob (bez globalnej kwarantanny). terminalny = zasob nigdy nie wraca do puli i nie jest ponownie
 * przetwarzany (brak ponowien).
 *   wlasnosc    - DOKLADNA tozsamosc (VA slotu, PA, wynik PMM) ramki, ktorej PMM nie przyjal (ZACHOWANA albo
 *                 NIEROZSTRZYGNIETA). Strona jest juz odmapowana i NIE jest mapowana ponownie (zadne przywracanie
 *                 mapowania, ktore mogloby sie nie udac).
 *   anomalia    - pierwsza anomalia (diagnostyka; ramka nie jest wlasnoscia zasobu).
 *   pozostawione - liczba stron za ramka nieprzyjeta, ktorych NIE dotknieto: ich istniejace mapowania (VA -> PA w
 *                 tablicy stron slotu) pozostaja nienaruszone i dalej sa ich metadanymi.
 */
struct RekordZasobu {
    bool terminalny = false;
    ZatrzymanaStrona wlasnosc{};
    ZatrzymanaStrona anomalia{};
    uint64_t pozostawione = 0;
};

/*
 * Zwolnienie `liczba` stron zmapowanych od `va` co `krok` (BOOT-SAFE-R2, zastepuje zwolnij_strone_zmapowana z R).
 * Dla kazdej strony: odmapowanie (ramka wolna w PMM nigdy nie ma mapowania niebezposredniego) -> zwolnienie:
 *   ZWOLNIONA          - rozliczona, nastepna strona,
 *   ANOMALIA           - liczona; pierwsza zapisana w r.anomalia (diagnostyka); zasob terminalny; nastepna strona
 *                        (ramka nie jest wlasnoscia - nie mapujemy jej ponownie ani nie zwalniamy),
 *   ZACHOWANA / NIEROZSTRZYGNIETA - tozsamosc do r.wlasnosc, zasob terminalny, STOP: pozostale strony nie sa
 *                        dotykane (ich mapowania = metadane). Jeden rekord na zasob wystarcza, bo po pierwszej odmowie
 *                        nic wiecej nie jest odmapowywane.
 * Zasob juz terminalny: nic nie robi (brak automatycznego ponowienia). Zwraca true, gdy kazda strona zostala zwolniona.
 * Ops:
 *   uint64_t odmapuj(uint64_t va);                  // PA albo 0 (brak liscia)
 *   WynikZwolnieniaRamki zwolnij(uint64_t pa);
 */
template <class Ops>
bool zwolnij_strony_zmapowane(Ops& o, uint64_t va, uint64_t liczba, uint64_t krok, Bilans& b, RekordZasobu& r) {
    if (r.terminalny) return false;
    for (uint64_t k = 0; k < liczba; ++k) {
        const uint64_t v = va + k * krok;
        const uint64_t pa = o.odmapuj(v);
        if (pa == 0) continue;
        const WynikZwolnieniaRamki w = o.zwolnij(pa);
        const Skutek s = skutek(w);
        b.dolicz(s);
        if (tozsamosc_zachowana(s)) {
            r.wlasnosc = ZatrzymanaStrona{v, pa, w, s};
            r.pozostawione = liczba - k - 1;
            r.terminalny = true;
            return false;
        }
        if (s == Skutek::ANOMALIA) {
            if (!r.anomalia.obecna()) r.anomalia = ZatrzymanaStrona{v, pa, w, s};
            r.terminalny = true;
        }
    }
    return !r.terminalny;
}

/* Bity wpisow tablic stron x86-64 uzywane przez zniszczenie hierarchii (vmm.cpp sprawdza zgodnosc static_assert). */
inline constexpr uint64_t BIT_P = 1ULL << 0;
inline constexpr uint64_t BIT_U = 1ULL << 2;
inline constexpr uint64_t BIT_PS = 1ULL << 7;
inline constexpr uint64_t BIT_WSPOLDZIELONA = 1ULL << 9;   // PTE_SHARED (SHM BWS)
inline constexpr uint64_t MASKA_ADRESU = 0x000FFFFFFFFFF000ULL;

/* Bilans zniszczenia prywatnej hierarchii procesu. */
struct BilansHierarchii {
    Bilans liscie;                    // ramki prywatne (nie SHM, nie kod)
    Bilans tablice;                   // ramki tablic stron
    uint64_t odwolania_kodu = 0;      // liscie ramek kodu przekazane do strefy kodu
    uint64_t liscie_wspoldzielone = 0;
};

/*
 * Zniszczenie prywatnej hierarchii procesu z zachowaniem wlasnosci (vmm.cpp: zniszcz_hierarchie_procesu).
 * Poziom PT (1), dla kazdego obecnego liscia U:
 *   - SHM (BIT_WSPOLDZIELONA): tylko usuniecie liscia (zywotnosc prowadzi tabela obiektow BWS),
 *   - ramka kodu: usuniecie liscia + odwolanie w strefie kodu (strefa kodu sama zachowuje metadane, kwarantanna),
 *   - ramka prywatna: usuniecie liscia -> zwolnienie -> ZACHOWANA/NIEROZSTRZYGNIETA: lisc wraca do tablicy jako
 *     przypisanie lokalnej kopii `wpis` (nie moze sie nie udac - bez alokacji i bez VMM; przestrzen niezarejestrowana,
 *     nieaktywna, pod BlokadaVMM - zaden obserwator nie widzi chwili bez liscia) i tablica zostaje zatrzymana;
 *     ANOMALIA: lisc pozostaje usuniety (ramka nie jest wlasnoscia procesu - nie wolno jej mapowac ani zwalniac).
 * Wyzsze poziomy: dziecko zwolnione w calosci -> wpis rodzica zerowany (ponowne wywolanie nie dotknie go drugi raz);
 * dziecko zatrzymane -> wpis rodzica zostaje (metadane), rodzic tez zostaje zatrzymany.
 * PML4: wpisy jadra (wpis_jadra) nigdy nie sa przegladane; liscie huge-page nie sa zwalniane (jak dotad).
 * Tablica jest zwalniana tylko wtedy, gdy nic pod nia nie zostalo zatrzymane; tablica zatrzymana przez PMM zostaje
 * w rodzicu. ANOMALIA tablicy: wpis rodzica jest zerowany (ramka nie nalezy do przestrzeni).
 * Zwraca true, gdy tabela (wraz z poddrzewem) przestala byc wlasnoscia przestrzeni (zwolniona albo anomalia);
 * tablica ZACHOWANA/NIEROZSTRZYGNIETA zostaje we wpisie rodzica (tozsamosc).
 * Ops:
 *   uint64_t* tabela_z_wpisu(uint64_t wpis);        // wskaznik tablicy dziecka (HHDM) albo nullptr
 *   bool wpis_jadra(size_t indeks_pml4);
 *   bool ramka_kodu(uint64_t pa);                  // stan strefy kodu != ZWYKLA
 *   void zwolnij_odwolanie_kodu(uint64_t pa);
 *   WynikZwolnieniaRamki zwolnij_ramke(uint64_t pa);
 *   WynikZwolnieniaRamki zwolnij_tablice(const uint64_t* tabela);
 */
template <class Ops>
bool zniszcz_hierarchie(Ops& o, uint64_t* tabela, int poziom, BilansHierarchii& b) {
    if (!tabela || poziom < 1 || poziom > 4) return false;
    bool zatrzymana = false;
    for (unsigned i = 0; i < 512; ++i) {
        if (poziom == 4 && o.wpis_jadra(i)) continue;
        const uint64_t wpis = tabela[i];
        if ((wpis & BIT_P) == 0) continue;
        if (poziom == 1) {
            if ((wpis & BIT_U) == 0) continue;   // liscie nadzorcy: wspoldzielone mapowania jadra
            if ((wpis & BIT_WSPOLDZIELONA) != 0) { tabela[i] = 0; ++b.liscie_wspoldzielone; continue; }
            const uint64_t pa = wpis & MASKA_ADRESU;
            if (o.ramka_kodu(pa)) { tabela[i] = 0; o.zwolnij_odwolanie_kodu(pa); ++b.odwolania_kodu; continue; }
            tabela[i] = 0;                       // lisc przed ramka
            if (pa == 0) continue;
            const Skutek s = skutek(o.zwolnij_ramke(pa));
            b.liscie.dolicz(s);
            if (tozsamosc_zachowana(s)) { tabela[i] = wpis; zatrzymana = true; }
            continue;
        }
        if ((poziom == 3 || poziom == 2) && (wpis & BIT_PS) != 0) continue;
        uint64_t* dziecko = o.tabela_z_wpisu(wpis);
        if (!dziecko) continue;
        if (zniszcz_hierarchie(o, dziecko, poziom - 1, b)) tabela[i] = 0;
        else zatrzymana = true;
    }
    if (zatrzymana) return false;
    const Skutek s = skutek(o.zwolnij_tablice(tabela));
    b.tablice.dolicz(s);
    return !tozsamosc_zachowana(s);
}

} // namespace WlasnoscRamek
